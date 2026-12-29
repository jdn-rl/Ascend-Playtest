#include "Dx11BarrierHook.h"
#include "Performance.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <dxgi.h>
#include <optional>
#include <Windows.h>
#include <wrl/client.h>

namespace training {
namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using OMSetRenderTargetsFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT,
                                                      ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);

struct TextureMeta {
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

template <typename View>
TextureMeta describeView(View* view)
{
    TextureMeta meta{};
    if (!view) return meta;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(resource.As(&texture))) {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        meta.width = desc.Width;
        meta.height = desc.Height;
        meta.format = desc.Format;
    }
    return meta;
}

bool isHdrSceneFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R16G16B16A16_FLOAT || format == DXGI_FORMAT_R11G11B10_FLOAT;
}

template <typename Fn>
bool patchVtableSlot(void** vtable, std::size_t slot, Fn replacement, Fn* originalOut)
{
    if (!vtable) return false;
    if (vtable[slot] == reinterpret_cast<void*>(replacement)) return true;
    DWORD oldProtect = 0;
    if (!VirtualProtect(&vtable[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect))
        return false;
    *originalOut = reinterpret_cast<Fn>(vtable[slot]);
    vtable[slot] = reinterpret_cast<void*>(replacement);
    DWORD dummy = 0;
    VirtualProtect(&vtable[slot], sizeof(void*), oldProtect, &dummy);
    return true;
}

template <typename Fn>
void unpatchVtableSlot(void** vtable, std::size_t slot, Fn replacement, Fn original)
{
    if (!vtable || !original) return;
    if (vtable[slot] != reinterpret_cast<void*>(replacement)) return;
    DWORD oldProtect = 0;
    if (VirtualProtect(&vtable[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        vtable[slot] = reinterpret_cast<void*>(original);
        DWORD dummy = 0;
        VirtualProtect(&vtable[slot], sizeof(void*), oldProtect, &dummy);
    }
}

enum class RenderStage { waitingForScene, waitingForDepth, waitingForBackBuffer, drawRejected, drew };

struct HookState {
    std::mutex sceneMutex;
    GoalBarrierScene scene{};
    Clock::time_point published{};
    std::atomic<bool> active{false};
    std::atomic<bool> started{false};
    std::atomic<int> inFlight{0};
    std::atomic<Clock::rep> lastDrawNs{0};
    std::atomic<RenderStage> stage{RenderStage::waitingForScene};

    std::mutex renderMutex;
    GoalBarrierDx11 renderer;
    void** swapVtbl = nullptr;
    void** ctxVtbl = nullptr;
    ID3D11DeviceContext* liveContext = nullptr;
    ID3D11Resource* backBuffer = nullptr;
    GoalBarrierScene frameScene;
    bool sceneLatched = false;
    ComPtr<ID3D11Resource> sceneDepthResource;
    D3D11_VIEWPORT depthViewport{};
    bool reversedZ = false;
    UINT bbWidth = 0;
    UINT bbHeight = 0;
    bool drewThisFrame = false;
    bool triedDrawThisFrame = false;

    PresentFn origPresent = nullptr;
    ResizeBuffersFn origResizeBuffers = nullptr;
    OMSetRenderTargetsFn origOMSetRTV = nullptr;
};

HookState g_state;
thread_local bool drawingBarrier = false;

struct InFlightGuard {
    InFlightGuard() { g_state.inFlight.fetch_add(1, std::memory_order_acq_rel); }
    ~InFlightGuard() { g_state.inFlight.fetch_sub(1, std::memory_order_acq_rel); }
};

float dot3(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

bool drawPlane(const GoalBarrierView& view, const GoalBarrierPlane& goal, ID3D11DeviceContext1& ctx,
               ID3D11RenderTargetView& rtv, ID3D11DepthStencilView& dsv,
               const D3D11_VIEWPORT& vp, bool reversedZ)
{
    const float aspect = vp.Height > 0 ? (vp.Width / vp.Height) : (16.f / 9.f);
    const float sx = view.scaleX;
    const float sy = view.scaleY > 0.f ? view.scaleY : (sx * aspect);
    const std::array<float, 3> originDisp{goal.goalCenterX - view.eye[0], goal.goalPlaneY - view.eye[1], -view.eye[2]};
    const std::array<float, 3> horizDir{goal.fieldSign, 0.f, 0.f};
    const std::array<float, 3> vertDir{0.f, 0.f, 1.f};

    const GoalBarrierFrame frame{
        clipPoint(view, sx, sy, originDisp, reversedZ, true),
        clipPoint(view, sx, sy, horizDir, reversedZ, false),
        clipPoint(view, sx, sy, vertDir, reversedZ, false),
        goal.opening,
        goal.keeper,
        goal.color,
        g_state.depthViewport,
        {},
        goal.customColor,
    };

    bool drew = g_state.renderer.draw(ctx, rtv, dsv, vp, reversedZ, frame);
    if (goal.backboardPanel) {
        auto backboardOrigin = originDisp;
        backboardOrigin[1] = goal.backboardPlaneY - view.eye[1];
        const GoalBarrierFrame backboardFrame{
            clipPoint(view, sx, sy, backboardOrigin, reversedZ, true),
            frame.horizontal,
            frame.vertical,
            {},
            {},
            goal.color,
            g_state.depthViewport,
            goal.backboardPanel,
            goal.customColor,
        };
        drew = g_state.renderer.draw(ctx, rtv, dsv, vp, reversedZ, backboardFrame) || drew;
    }
    return drew;
}

void renderBarrier(const GoalBarrierScene& scene, ID3D11DeviceContext* ctx,
                   ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv,
                   const D3D11_VIEWPORT& vp, bool reversedZ)
{
    ComPtr<ID3D11DeviceContext1> ctx1;
    if (FAILED(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(ctx1.GetAddressOf())))
        || !ctx1) return;

    const auto& [first, second] = scene.goals;
    const float eyeY = scene.view.eye[1];
    const bool secondFarther = first && second
        && std::abs(second->goalPlaneY - eyeY) > std::abs(first->goalPlaneY - eyeY);
    bool drew = false;
    // Both translucent goal planes use the same scene depth. Blend farthest first.
    for (const auto* goal : {secondFarther ? &second : &first, secondFarther ? &first : &second}) {
        if (*goal) drew = drawPlane(scene.view, **goal, *ctx1.Get(), *rtv, *dsv, vp, reversedZ) || drew;
    }
    drew = g_state.renderer.drawRings(*ctx1.Get(), *rtv, *dsv, vp, reversedZ, scene.view, scene.rings,
                                      g_state.depthViewport, scene.lines, scene.solids,
                                      scene.cutout ? &*scene.cutout : nullptr) || drew;
    if (drew) {
        g_state.drewThisFrame = true;
        g_state.lastDrawNs.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    }
}

void STDMETHODCALLTYPE hookOMSetRenderTargets(ID3D11DeviceContext* ctx, UINT numRTVs,
                                              ID3D11RenderTargetView* const* rtvs,
                                              ID3D11DepthStencilView* dsv);

void ensureContextHooked(IDXGISwapChain* sc)
{
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(dev.GetAddressOf()))) || !dev)
        return;
    dev->GetImmediateContext(&ctx);
    if (!ctx) return;
    void** vtbl = *reinterpret_cast<void***>(ctx.Get());
    if (vtbl != g_state.ctxVtbl) {
        if (g_state.ctxVtbl && g_state.origOMSetRTV)
            unpatchVtableSlot(g_state.ctxVtbl, 33, &hookOMSetRenderTargets, g_state.origOMSetRTV);
        g_state.origOMSetRTV = nullptr;
        g_state.ctxVtbl = vtbl;
        patchVtableSlot(g_state.ctxVtbl, 33, &hookOMSetRenderTargets, &g_state.origOMSetRTV);
    } else if (vtbl[33] != reinterpret_cast<void*>(&hookOMSetRenderTargets)) {
        patchVtableSlot(g_state.ctxVtbl, 33, &hookOMSetRenderTargets, &g_state.origOMSetRTV);
    }
    g_state.liveContext = ctx.Get();
}

HRESULT STDMETHODCALLTYPE hookPresent(IDXGISwapChain* sc, UINT syncInterval, UINT flags)
{
    InFlightGuard guard;
    {
        std::lock_guard lock(g_state.renderMutex);
        if (g_state.started.load(std::memory_order_acquire)) {
            ensureContextHooked(sc);
            ComPtr<ID3D11Texture2D> bb;
            if (SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(bb.GetAddressOf()))) && bb) {
                D3D11_TEXTURE2D_DESC desc{};
                bb->GetDesc(&desc);
                g_state.backBuffer = bb.Get();
                g_state.bbWidth = desc.Width;
                g_state.bbHeight = desc.Height;
            }
            if (g_state.active.load(std::memory_order_acquire)) {
                const auto stage = g_state.drewThisFrame ? RenderStage::drew
                    : g_state.triedDrawThisFrame ? RenderStage::drawRejected
                    : g_state.sceneDepthResource ? RenderStage::waitingForBackBuffer
                    : g_state.sceneLatched ? RenderStage::waitingForDepth : RenderStage::waitingForScene;
                g_state.stage.store(stage, std::memory_order_relaxed);
            }
            g_state.drewThisFrame = false;
            g_state.triedDrawThisFrame = false;
            g_state.sceneLatched = false;
            g_state.sceneDepthResource.Reset();
        }
    }
    return g_state.origPresent(sc, syncInterval, flags);
}

HRESULT STDMETHODCALLTYPE hookResizeBuffers(IDXGISwapChain* sc, UINT bufferCount, UINT width, UINT height,
                                            DXGI_FORMAT newFormat, UINT swapChainFlags)
{
    InFlightGuard guard;
    {
        std::lock_guard lock(g_state.renderMutex);
        g_state.renderer.reset();
        g_state.sceneLatched = false;
        g_state.sceneDepthResource.Reset();
        g_state.backBuffer = nullptr;
        g_state.lastDrawNs.store(0, std::memory_order_relaxed);
        g_state.bbWidth = 0;
        g_state.bbHeight = 0;
    }
    return g_state.origResizeBuffers(sc, bufferCount, width, height, newFormat, swapChainFlags);
}

void captureSceneDepth(ID3D11DeviceContext& ctx, ID3D11DepthStencilView& sceneDepth)
{
    ComPtr<ID3D11Resource> source;
    sceneDepth.GetResource(&source);
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(source.As(&texture))) return;
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS || desc.SampleDesc.Count != 1
        || desc.MipLevels != 1 || desc.ArraySize != 1) return;
    D3D11_VIEWPORT viewport{};
    UINT count = 1;
    ctx.RSGetViewports(&count, &viewport);
    if (count != 1 || viewport.Width < desc.Width * .5f || viewport.Height < desc.Height * .5f
        || viewport.MinDepth != 0.f || viewport.MaxDepth != 1.f) return;
    ComPtr<ID3D11DepthStencilState> state;
    ctx.OMGetDepthStencilState(&state, nullptr);
    D3D11_DEPTH_STENCIL_DESC depthState{};
    if (state) state->GetDesc(&depthState);
    g_state.reversedZ = depthState.DepthFunc == D3D11_COMPARISON_GREATER
        || depthState.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL;
    g_state.depthViewport = viewport;
    g_state.sceneDepthResource = std::move(source);
}

void latchFrameScene()
{
    std::lock_guard lock(g_state.sceneMutex);
    if (!g_state.active.load(std::memory_order_relaxed)) return;
    if (Clock::now() - g_state.published > std::chrono::milliseconds(500)) {
        g_state.active.store(false, std::memory_order_relaxed);
        return;
    }
    g_state.frameScene = g_state.scene;
    g_state.sceneLatched = true;
}

void STDMETHODCALLTYPE hookOMSetRenderTargets(ID3D11DeviceContext* ctx, UINT numRTVs,
                                              ID3D11RenderTargetView* const* rtvs,
                                              ID3D11DepthStencilView* dsv)
{
    InFlightGuard guard;
    bool drawAfterBind = false;
    if (!drawingBarrier && g_state.started.load(std::memory_order_acquire)
        && g_state.active.load(std::memory_order_acquire) && numRTVs > 0 && rtvs && rtvs[0]) {
        std::lock_guard lock(g_state.renderMutex);
        if (!g_state.drewThisFrame && ctx == g_state.liveContext) {
            const auto w = g_state.bbWidth;
            const auto h = g_state.bbHeight;
            // Keep the camera used at scene submission throughout the frame.
            // The game thread can publish another view before the HUD target is bound.
            if (!g_state.sceneLatched && dsv) {
                const auto next = describeView(rtvs[0]);
                if (next.width > 0 && next.width == w && next.height == h && isHdrSceneFormat(next.format)) {
                    const auto depth = describeView(dsv);
                    if (depth.width == w && depth.height == h && depth.format == DXGI_FORMAT_R24G8_TYPELESS)
                        latchFrameScene();
                }
            }
            // Identify the scene attachment and its viewport at the HDR-to-postprocess boundary.
            if (g_state.sceneLatched && !dsv && !g_state.sceneDepthResource) {
                const auto next = describeView(rtvs[0]);
                if (next.width > 0 && next.width == w / 2 && next.height == h / 2 && isHdrSceneFormat(next.format)) {
                    ComPtr<ID3D11RenderTargetView> sceneColor;
                    ComPtr<ID3D11DepthStencilView> sceneDepth;
                    ctx->OMGetRenderTargets(1, &sceneColor, &sceneDepth);
                    if (sceneColor && sceneDepth) {
                        const auto color = describeView(sceneColor.Get());
                        const auto depth = describeView(sceneDepth.Get());
                        if (isHdrSceneFormat(color.format) && color.width == w && color.height == h
                            && depth.width == w && depth.height == h) captureSceneDepth(*ctx, *sceneDepth.Get());
                    }
                }
            }
            if (dsv && g_state.sceneDepthResource) {
                ComPtr<ID3D11Resource> target;
                rtvs[0]->GetResource(&target);
                if (target.Get() == g_state.backBuffer) {
                    dsv->GetResource(target.ReleaseAndGetAddressOf());
                    drawAfterBind = target.Get() == g_state.sceneDepthResource.Get();
                }
            }
        }
    }
    g_state.origOMSetRTV(ctx, numRTVs, rtvs, dsv);
    if (drawAfterBind) {
        std::lock_guard lock(g_state.renderMutex);
        if (!g_state.drewThisFrame && g_state.sceneLatched && g_state.active.load(std::memory_order_acquire)) {
            const D3D11_VIEWPORT vp{0.f, 0.f, static_cast<float>(g_state.bbWidth),
                                    static_cast<float>(g_state.bbHeight), 0.f, 1.f};
            drawingBarrier = true;
            g_state.triedDrawThisFrame = true;
            {
                perf::Scope profile("Dx11BarrierHook.render");
                renderBarrier(g_state.frameScene, ctx, rtvs[0], dsv, vp, g_state.reversedZ);
            }
            drawingBarrier = false;
        }
    }
}

} // namespace

void Dx11BarrierHook::start()
{
    if (g_state.started.load(std::memory_order_acquire)) return;

    WNDCLASSEXW wc{sizeof(wc), CS_OWNDC, DefWindowProcW, 0, 0, GetModuleHandleW(nullptr),
                   nullptr, nullptr, nullptr, nullptr, L"RLBT_DX11_HOOK_DUMMY", nullptr};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                                nullptr, nullptr, wc.hInstance, nullptr);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = 64;
    sd.BufferDesc.Height = 64;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    ComPtr<IDXGISwapChain> sc;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL fl{};
    const HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                                     D3D11_SDK_VERSION, &sd, &sc, &dev, &fl, &ctx);
    if (SUCCEEDED(hr) && sc) {
        std::lock_guard lock(g_state.renderMutex);
        g_state.swapVtbl = *reinterpret_cast<void***>(sc.Get());
        if (patchVtableSlot(g_state.swapVtbl, 8, &hookPresent, &g_state.origPresent)
            && patchVtableSlot(g_state.swapVtbl, 13, &hookResizeBuffers, &g_state.origResizeBuffers)) {
            g_state.started.store(true, std::memory_order_release);
        } else {
            unpatchVtableSlot(g_state.swapVtbl, 8, &hookPresent, g_state.origPresent);
            unpatchVtableSlot(g_state.swapVtbl, 13, &hookResizeBuffers, g_state.origResizeBuffers);
            g_state.swapVtbl = nullptr;
            g_state.origPresent = nullptr;
            g_state.origResizeBuffers = nullptr;
        }
    }
    if (hwnd) DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}

void Dx11BarrierHook::stop()
{
    g_state.active.store(false, std::memory_order_release);
    g_state.started.store(false, std::memory_order_release);
    g_state.lastDrawNs.store(0, std::memory_order_relaxed);
    {
        std::lock_guard lock(g_state.renderMutex);
        unpatchVtableSlot(g_state.ctxVtbl, 33, &hookOMSetRenderTargets, g_state.origOMSetRTV);
        unpatchVtableSlot(g_state.swapVtbl, 8, &hookPresent, g_state.origPresent);
        unpatchVtableSlot(g_state.swapVtbl, 13, &hookResizeBuffers, g_state.origResizeBuffers);
    }
    while (g_state.inFlight.load(std::memory_order_acquire) > 0) Sleep(1);
    std::lock_guard lock(g_state.renderMutex);
    g_state.renderer.reset();
    g_state.frameScene = {};
    g_state.sceneLatched = false;
    g_state.sceneDepthResource.Reset();
    g_state.backBuffer = nullptr;
    g_state.swapVtbl = nullptr;
    g_state.ctxVtbl = nullptr;
    g_state.liveContext = nullptr;
    g_state.origPresent = nullptr;
    g_state.origResizeBuffers = nullptr;
    g_state.origOMSetRTV = nullptr;
}

void Dx11BarrierHook::submit(GoalBarrierScene scene)
{
    std::lock_guard lock(g_state.sceneMutex);
    g_state.scene = std::move(scene);
    g_state.published = Clock::now();
    g_state.active.store(true, std::memory_order_release);
}

void Dx11BarrierHook::updateCamera(const std::array<float, 3>& eye, const std::array<float, 3>& forward,
                                   const std::array<float, 3>& right, const std::array<float, 3>& up,
                                   float cameraFov, std::span<const GoalBarrierShapeView> shapes)
{
    if (!g_state.active.load(std::memory_order_acquire)) return;
    std::lock_guard lock(g_state.sceneMutex);
    if (!g_state.active.load(std::memory_order_relaxed)) return;
    auto& view = g_state.scene.view;
    view.eye = eye;
    view.forward = forward;
    view.right = right;
    view.up = up;
    const float previousFov = view.cameraFov;
    if (cameraFov != previousFov && cameraFov > 0.f && cameraFov < 180.f
        && previousFov > 0.f && previousFov < 180.f) {
        // Keep Canvas projection calibration and apply the relative zoom to both axes.
        constexpr float halfAngle = 0.00872664625997f;
        const float zoom = std::tan(previousFov * halfAngle) / std::tan(cameraFov * halfAngle);
        view.scaleX *= zoom;
        view.scaleY *= zoom;
        view.cameraFov = cameraFov;
    }
    auto& goals = g_state.scene.goals;
    for (std::size_t i = 0; i < std::min(goals.size(), shapes.size()); ++i) {
        if (!goals[i]) continue;
        goals[i]->opening = shapes[i].opening;
        if (shapes[i].keeper) goals[i]->keeper = *shapes[i].keeper;
        else goals[i]->keeper.clear();
    }
    g_state.published = Clock::now();
}

void Dx11BarrierHook::clear()
{
    g_state.active.store(false, std::memory_order_release);
}

bool Dx11BarrierHook::hasActiveScene() const
{
    return g_state.active.load(std::memory_order_acquire);
}

bool Dx11BarrierHook::isActiveRecently() const
{
    const auto ns = g_state.lastDrawNs.load(std::memory_order_relaxed);
    if (!ns) return false;
    const Clock::time_point last{Clock::duration{ns}};
    return Clock::now() - last < std::chrono::milliseconds(150);
}

// Drawing once is no promise for later: a changed graphics setting or another overlay can stop it. The Canvas
// version takes over when nothing has been drawn for a moment.
bool Dx11BarrierHook::isReady() const
{
    return g_state.started.load(std::memory_order_acquire) && isActiveRecently();
}

std::string_view Dx11BarrierHook::stage() const
{
    if (!g_state.started.load(std::memory_order_acquire)) return "hook unavailable";
    switch (g_state.stage.load(std::memory_order_relaxed)) {
    case RenderStage::waitingForScene: return "scene not latched";
    case RenderStage::waitingForDepth: return "depth not captured";
    case RenderStage::waitingForBackBuffer: return "back buffer not matched";
    case RenderStage::drawRejected: return "draw rejected";
    case RenderStage::drew: return "draw submitted";
    }
    return "unknown";
}

} // namespace training
