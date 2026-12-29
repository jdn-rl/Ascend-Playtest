#include "GoalBarrierDx11.h"
#include "GoalBarrierShader.h"
#include "Palette.h"
#include "Performance.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <d3dcompiler.h>
#include <numeric>

namespace training {
namespace {
using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

struct alignas(16) Constants {
    Float4 origin, horizontal, vertical, mouth, mouthRadii, opening, openingRadii, tint, depthTransform;
    std::uint32_t keeperCount, openingVisible, enclosed, linearOutput;
    std::uint32_t useDepthSrv, reversedZFlag, solidOval, pad1;
    std::array<Float4, 64> keeper;
};

struct alignas(16) RingConstants {
    Float4 origin, horizontal, vertical, tint, depthTransform;
    std::uint32_t linearOutput, useDepthSrv, reversedZ, pad;
    std::array<Float4, rings::ringLayerCount> shape, soft;
};

struct alignas(16) WallConstants {
    Float4 origin, horizontal, vertical, up, tint, depthTransform;
    std::uint32_t linearOutput, useDepthSrv, reversedZ;
    float steps;
};

struct alignas(16) TrailConstants {
    std::array<Float4, 2 * (trailSteps + 1)> clip, at;
    Float4 tint, depthTransform; // tint: scale, strength, half width.
    std::uint32_t linearOutput, useDepthSrv, reversedZ, pad;
    std::array<Float4, 4> pass; // Width, alpha.
    Float4 ink;
};

struct alignas(16) SolidConstants {
    Float4 depthTransform;
    std::uint32_t linearOutput, useDepthSrv, reversedZ, pad;
};

struct alignas(16) CutConstants {
    Float4 origin, across, up, middle, right, top, normal, forward, tint, depthTransform, size;
    std::uint32_t linearOutput, reversedZ, pad0, pad1;
};

struct SolidPoint {
    Float4 clip;
    std::array<float, 3> normal, surface, toEye;
    Float4 data; // Material, opacity, flash.
    std::array<float, 3> accent;
};
constexpr UINT solidCapacity = 36000; // Vertices. The target and its pieces need a fraction of this.

// Maps an output pixel to its texel in a scene depth of another size.
Float4 depthMapping(const D3D11_VIEWPORT& from, const D3D11_VIEWPORT& to)
{
    const float scaleX = from.Width / to.Width;
    const float scaleY = from.Height / to.Height;
    return {scaleX, scaleY, from.TopLeftX - to.TopLeftX * scaleX, from.TopLeftY - to.TopLeftY * scaleY};
}

bool scaledDepthView(const D3D11_VIEWPORT& depth, const D3D11_VIEWPORT& vp)
{
    return depth.Width > 0 && depth.Height > 0
        && (depth.Width != vp.Width || depth.Height != vp.Height || depth.TopLeftX != vp.TopLeftX || depth.TopLeftY != vp.TopLeftY);
}

DXGI_FORMAT depthSrvFormat(DXGI_FORMAT textureFormat, DXGI_FORMAT dsvFormat)
{
    switch (textureFormat) {
    case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_UNORM;
    default: break;
    }
    switch (dsvFormat) {
    case DXGI_FORMAT_D24_UNORM_S8_UINT: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_D16_UNORM: return DXGI_FORMAT_R16_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool isLinearFormat(DXGI_FORMAT format)
{
    switch (format) {
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return true;
    default:
        return false;
    }
}

Float4 rectangle(Rectangle bounds)
{
    return {bounds.left, bounds.right, bounds.bottom, bounds.top};
}

struct Attachment {
    UINT width, height;
    DXGI_SAMPLE_DESC samples;
};

template<class View>
Attachment attachment(View& view, UINT mip)
{
    ComPtr<ID3D11Resource> resource;
    view.GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return {};
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    return {std::max(1u, desc.Width >> mip), std::max(1u, desc.Height >> mip), desc.SampleDesc};
}

bool compatible(ID3D11RenderTargetView& color, ID3D11DepthStencilView& depth, const D3D11_VIEWPORT& vp)
{
    D3D11_RENDER_TARGET_VIEW_DESC rtv{};
    D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
    color.GetDesc(&rtv);
    depth.GetDesc(&dsv);
    if ((rtv.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D && rtv.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2DMS)
        || (dsv.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2D && dsv.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2DMS))
        return false;
    const auto rgb = attachment(color, rtv.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D ? rtv.Texture2D.MipSlice : 0);
    const auto z = attachment(depth, dsv.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D ? dsv.Texture2D.MipSlice : 0);
    return rgb.samples.Count && rgb.samples.Count == z.samples.Count && rgb.samples.Quality == z.samples.Quality
        && rgb.width == z.width && rgb.height == z.height
        && vp.TopLeftX >= 0 && vp.TopLeftY >= 0 && vp.Width > 0 && vp.Height > 0
        && vp.TopLeftX + vp.Width <= rgb.width && vp.TopLeftY + vp.Height <= rgb.height
        && vp.MinDepth >= 0 && vp.MaxDepth <= 1 && vp.MinDepth < vp.MaxDepth;
}

class ScopedContextState {
public:
    ScopedContextState(ID3D11DeviceContext1& context, ID3DDeviceContextState& state) : context_(context)
    {
        context_.SwapDeviceContextState(&state, &previous_);
    }
    ~ScopedContextState()
    {
        // Clear references to this frame's views before returning to the game.
        context_.OMSetRenderTargets(0, nullptr, nullptr);
        context_.SwapDeviceContextState(previous_.Get(), nullptr);
    }
    ScopedContextState(const ScopedContextState&) = delete;
    ScopedContextState& operator=(const ScopedContextState&) = delete;

private:
    ID3D11DeviceContext1& context_;
    ComPtr<ID3DDeviceContextState> previous_;
};

} // namespace

std::array<float, 4> clipPoint(const GoalBarrierView& view, float sx, float sy,
                               const std::array<float, 3>& d, bool reversedZ, bool offset)
{
    const auto dot3 = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    const float cw = dot3(d, view.forward);
    const float cx = dot3(d, view.right) * sx + cw * view.centerNdcX;
    const float cy = dot3(d, view.up) * sy + cw * view.centerNdcY;
    // Flat-floor depth samples in Rocket League match a forward projection
    // with a 0.999 far asymptote and a 10-unit near plane.
    constexpr float farAsymptote = 0.999f;
    constexpr float nearPlane = 10.f;
    const float cz = reversedZ ? (offset ? nearPlane : 0.f)
                               : farAsymptote * (cw - (offset ? nearPlane : 0.f));
    return {cx, cy, cz, cw};
}

bool GoalBarrierDx11::initialize(ID3D11Device1& device)
{
    const auto level = device.GetFeatureLevel();
    const UINT flags = device.GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED;
    if (FAILED(device.CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION,
                                               __uuidof(ID3D11Device), nullptr, &state_)))
        return false;
    ComPtr<ID3DBlob> vs, ps;
    const auto compile = [](const char* entry, const char* model, ID3DBlob** code) {
        return D3DCompile(goalBarrierShader, sizeof(goalBarrierShader) - 1, "GoalBarrierDx11.hlsl",
                          nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, nullptr);
    };
    if (FAILED(compile("VS", "vs_5_0", &vs)) || FAILED(compile("PS", "ps_5_0", &ps))
        || FAILED(device.CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex_))
        || FAILED(device.CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel_)))
        return false;
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(Constants);
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device.CreateBuffer(&buffer, nullptr, &constants_))) return false;
    // The rings' shaders are apart, so a failure there leaves the goal barriers drawing.
    const auto shaders = [&](const char* vertexEntry, const char* pixelEntry, UINT bytes,
                             ComPtr<ID3D11VertexShader>& vertex, ComPtr<ID3D11PixelShader>& pixel,
                             ComPtr<ID3D11Buffer>& constants) {
        ComPtr<ID3DBlob> vertexCode, pixelCode;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(compile(vertexEntry, "vs_5_0", &vertexCode)) || FAILED(compile(pixelEntry, "ps_5_0", &pixelCode))
            || FAILED(device.CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr, &vertex))
            || FAILED(device.CreatePixelShader(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(), nullptr, &pixel))
            || FAILED(device.CreateBuffer(&desc, nullptr, &constants)))
            constants.Reset();
    };
    shaders("RingVS", "RingPS", sizeof(RingConstants), ringVertex_, ringPixel_, ringConstants_);
    shaders("WallVS", "WallPS", sizeof(WallConstants), wallVertex_, wallPixel_, wallConstants_);
    shaders("TrailVS", "TrailPS", sizeof(TrailConstants), trailVertex_, trailPixel_, trailConstants_);
    shaders("SolidVS", "SolidPS", sizeof(SolidConstants), solidVertex_, solidPixel_, solidConstants_);
    shaders("CutVS", "CutPS", sizeof(CutConstants), cutVertex_, cutPixel_, cutConstants_);
    ComPtr<ID3DBlob> solidCode;
    if (solidConstants_ && SUCCEEDED(compile("SolidVS", "vs_5_0", &solidCode))) {
        const auto element = [](const char* name, UINT index, DXGI_FORMAT format, UINT offset) {
            return D3D11_INPUT_ELEMENT_DESC{name, index, format, 0, offset, D3D11_INPUT_PER_VERTEX_DATA, 0};
        };
        const D3D11_INPUT_ELEMENT_DESC elements[]{
            element("POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(SolidPoint, clip)),
            element("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(SolidPoint, normal)),
            element("TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(SolidPoint, surface)),
            element("TEXCOORD", 1, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(SolidPoint, toEye)),
            element("TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(SolidPoint, data)),
            element("COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, offsetof(SolidPoint, accent))};
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = solidCapacity * sizeof(SolidPoint);
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device.CreateInputLayout(elements, static_cast<UINT>(std::size(elements)), solidCode->GetBufferPointer(),
                                            solidCode->GetBufferSize(), &solidLayout_))
            || FAILED(device.CreateBuffer(&desc, nullptr, &solidVertices_)))
            solidLayout_.Reset();
    }
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD,
                              D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD,
                              D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    raster.MultisampleEnable = TRUE;
    if (FAILED(device.CreateBlendState(&blend, &blend_))
        || FAILED(device.CreateRasterizerState(&raster, &raster_)))
        return false;
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(device.CreateDepthStencilState(&depth, &depth_[0]))) return false;
    depth.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    if (FAILED(device.CreateDepthStencilState(&depth, &depth_[1]))) return false;
    depth.DepthEnable = FALSE;
    return SUCCEEDED(device.CreateDepthStencilState(&depth, &depth_[2]));
}

ID3D11ShaderResourceView* GoalBarrierDx11::depthSrvFor(ID3D11Device& device, ID3D11DepthStencilView& depth)
{
    ComPtr<ID3D11Resource> resource;
    depth.GetResource(&resource);
    if (!resource) return nullptr;
    if (resource.Get() == cachedDepthRes_.Get()) return cachedDepthSrv_.Get();

    cachedDepthRes_.Reset();
    cachedDepthSrv_.Reset();
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return nullptr;
    D3D11_TEXTURE2D_DESC texDesc{};
    texture->GetDesc(&texDesc);
    if ((texDesc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0 || texDesc.SampleDesc.Count != 1)
        return nullptr;
    D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    depth.GetDesc(&dsvDesc);
    const DXGI_FORMAT fmt = depthSrvFormat(texDesc.Format, dsvDesc.Format);
    if (fmt == DXGI_FORMAT_UNKNOWN) return nullptr;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = fmt;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device.CreateShaderResourceView(resource.Get(), &srvDesc, &srv))) return nullptr;
    cachedDepthRes_ = std::move(resource);
    cachedDepthSrv_ = std::move(srv);
    return cachedDepthSrv_.Get();
}

void GoalBarrierDx11::reset()
{
    *this = {};
}

bool GoalBarrierDx11::draw(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color,
                          ID3D11DepthStencilView& depth, const D3D11_VIEWPORT& vp,
                          bool reversedZ, const GoalBarrierFrame& frame)
{
    perf::Scope profile("GoalBarrierDx11.draw");
    if (frame.color < 0 || frame.color >= scoredBlockerIndex + static_cast<int>(blockerFeedbackColors.size()))
        return false;
    Constants constants{};
    if ((!frame.keeper.empty() && frame.keeper.size() < 3) || frame.keeper.size() > constants.keeper.size())
        return false;
    const auto& opening = frame.opening;
    if (!frame.solidPanel && frame.keeper.empty() && opening.left <= goalMouth.left && opening.right >= goalMouth.right
        && opening.bottom <= goalMouth.bottom && opening.top >= goalMouth.top)
        return false;
    if (!prepare(context, color, depth, vp)) return false;

    constants.origin = frame.origin;
    constants.horizontal = frame.horizontal;
    constants.vertical = frame.vertical;
    auto bounds = frame.solidPanel.value_or(goalMouth);
    if (!frame.keeper.empty()) {
        // The keeper's distance field runs once per rasterized pixel. Draw
        // only its local bounds, rather than running the loop across the net.
        const auto first = frame.keeper.front();
        bounds = {first.x, first.x, first.y, first.y};
        for (const auto p : frame.keeper) {
            bounds.left = std::min(bounds.left, p.x);
            bounds.right = std::max(bounds.right, p.x);
            bounds.bottom = std::min(bounds.bottom, p.y);
            bounds.top = std::max(bounds.top, p.y);
        }
    }
    constants.mouth = rectangle(bounds);
    constants.mouthRadii = {goalBottomRadius, goalBottomRadius, goalTopRadius, goalTopRadius};
    constants.solidOval = frame.solidPanel.has_value();
    constants.opening = rectangle(opening);
    constants.openingRadii = {apertureCornerRadius(opening, false, false), apertureCornerRadius(opening, false, true),
                             apertureCornerRadius(opening, true, false), apertureCornerRadius(opening, true, true)};
    const bool feedback = frame.color >= scoredBlockerIndex;
    const auto tint = feedback ? blockerFeedbackColors[frame.color - scoredBlockerIndex]
                               : resolveBlockerColor(frame.color, frame.customColor);
    constants.tint = {tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, feedback ? 1.f : 0.f};
    constants.openingVisible = !frame.solidPanel && frame.keeper.empty()
        && opening.left < opening.right && opening.bottom < opening.top;
    constants.enclosed = constants.openingVisible && openingEnclosed(opening);
    D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
    color.GetDesc(&rtvDesc);
    constants.linearOutput = isLinearFormat(rtvDesc.Format) ? 1u : 0u;
    constants.keeperCount = static_cast<std::uint32_t>(frame.keeper.size());
    for (std::size_t i = 0; i < frame.keeper.size(); ++i)
        constants.keeper[i] = {frame.keeper[i].x, frame.keeper[i].y, 0, 0};

    const bool scaledDepth = scaledDepthView(frame.depthViewport, vp);
    ID3D11ShaderResourceView* depthSrv = scaledDepth ? depthSrvFor(*device_.Get(), depth) : nullptr;
    if (scaledDepth && !depthSrv) return false;
    if (depthSrv) {
        constants.depthTransform = depthMapping(frame.depthViewport, vp);
        constants.useDepthSrv = 1u;
        constants.reversedZFlag = reversedZ ? 1u : 0u;
    }
    context.UpdateSubresource(constants_.Get(), 0, nullptr, &constants, 0, 0);
    const ScopedContextState restore(context, *state_.Get());
    bindTargets(context, color, depth, vp, reversedZ, depthSrv);
    issue(context, {vertex_.Get(), pixel_.Get(), constants_.Get(), 0, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, 6});
    return true;
}

void GoalBarrierDx11::drawRing(ID3D11DeviceContext1& context, const RingFrame& frame, bool linear,
                             const Float4& depthTransform, bool scaledDepth, bool reversedZ)
{
    perf::Scope profile("GoalBarrierDx11.drawRing");
    RingConstants constants{};
    constants.origin = frame.origin;
    constants.horizontal = frame.horizontal;
    constants.vertical = frame.vertical;
    constants.tint = {frame.color[0], frame.color[1], frame.color[2], frame.strength};
    constants.linearOutput = linear;
    for (std::size_t i = 0; i < frame.layers.size(); ++i) {
        const auto& layer = frame.layers[i];
        constants.shape[i] = {layer.inner, layer.outer, layer.alpha, layer.white};
        constants.soft[i] = {layer.feather, 0, 0, 0};
    }
    constants.depthTransform = depthTransform;
    constants.useDepthSrv = scaledDepth;
    constants.reversedZ = reversedZ;
    context.UpdateSubresource(ringConstants_.Get(), 0, nullptr, &constants, 0, 0);
    issue(context, {ringVertex_.Get(), ringPixel_.Get(), ringConstants_.Get(), 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, 6});
}

void GoalBarrierDx11::drawWall(ID3D11DeviceContext1& context, const WallFrame& frame, bool linear,
                             const Float4& depthTransform, bool scaledDepth, bool reversedZ)
{
    perf::Scope profile("GoalBarrierDx11.drawWall");
    const auto& ring = frame.ring;
    const WallConstants constants{ring.origin, ring.horizontal, ring.vertical, frame.up,
                                  {ring.color[0], ring.color[1], ring.color[2], frame.alpha * ring.strength},
                                  depthTransform, linear, scaledDepth, reversedZ, static_cast<float>(wallSteps)};
    context.UpdateSubresource(wallConstants_.Get(), 0, nullptr, &constants, 0, 0);
    issue(context, {wallVertex_.Get(), wallPixel_.Get(), wallConstants_.Get(), 3, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
                    2 * (wallSteps + 1)});
}

void GoalBarrierDx11::drawTrail(ID3D11DeviceContext1& context, const TrailFrame& frame, bool linear,
                              const Float4& depthTransform, bool scaledDepth, bool reversedZ)
{
    perf::Scope profile("GoalBarrierDx11.drawTrail");
    TrailConstants constants{};
    for (std::size_t i = 0; i < frame.strip.size(); ++i) {
        constants.clip[i] = frame.strip[i].clip;
        constants.at[i] = {frame.strip[i].across, frame.strip[i].along, 0, 0};
    }
    constants.tint = {frame.scale, frame.strength, frame.halfWidth, 0};
    constants.ink = {frame.color[0], frame.color[1], frame.color[2], 1};
    constants.linearOutput = linear;
    for (std::size_t i = 0; i < rings::trailPasses.size(); ++i)
        constants.pass[i] = {rings::trailPasses[i].first, rings::trailPasses[i].second, 0, 0};
    constants.depthTransform = depthTransform;
    constants.useDepthSrv = scaledDepth;
    constants.reversedZ = reversedZ;
    context.UpdateSubresource(trailConstants_.Get(), 0, nullptr, &constants, 0, 0);
    issue(context, {trailVertex_.Get(), trailPixel_.Get(), trailConstants_.Get(), 2, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
                    static_cast<UINT>(frame.points)});
}

bool GoalBarrierDx11::prepare(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color,
                              ID3D11DepthStencilView& depth, const D3D11_VIEWPORT& vp)
{
    if (context.GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !compatible(color, depth, vp)) return false;
    ComPtr<ID3D11Device> device;
    context.GetDevice(&device);
    if (FAILED(device->GetDeviceRemovedReason())) {
        reset();
        return false;
    }
    if (device.Get() != device_.Get()) {
        reset();
        if (FAILED(device.As(&device_)) || !initialize(*device_.Get())) {
            // Cache the failure for this device. A replacement device retries.
            constants_.Reset();
        }
    }
    if (!constants_) return false;
    ComPtr<ID3D11Device> owner;
    color.GetDevice(&owner);
    if (owner.Get() != device.Get()) return false;
    depth.GetDevice(owner.ReleaseAndGetAddressOf());
    return owner.Get() == device.Get();
}

void GoalBarrierDx11::bindTargets(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color,
                                ID3D11DepthStencilView& depth, const D3D11_VIEWPORT& vp, bool reversedZ,
                                ID3D11ShaderResourceView* depthSrv)
{
    auto* target = &color;
    context.OMSetRenderTargets(1, &target, depthSrv ? nullptr : &depth);
    context.OMSetBlendState(blend_.Get(), nullptr, ~0u);
    context.OMSetDepthStencilState(depth_[depthSrv ? 2 : (reversedZ ? 1 : 0)].Get(), 0);
    context.RSSetState(raster_.Get());
    context.RSSetViewports(1, &vp);
    context.PSSetShaderResources(0, 1, &depthSrv);
}

void GoalBarrierDx11::issue(ID3D11DeviceContext1& context, const Pass& pass)
{
    auto* buffer = pass.constants;
    context.IASetPrimitiveTopology(pass.topology);
    context.VSSetShader(pass.vertex, nullptr, 0);
    context.VSSetConstantBuffers(pass.slot, 1, &buffer);
    context.PSSetShader(pass.pixel, nullptr, 0);
    context.PSSetConstantBuffers(pass.slot, 1, &buffer);
    context.Draw(pass.vertices, 0);
}

bool GoalBarrierDx11::drawSolids(ID3D11DeviceContext1& context, const GoalBarrierView& view,
                               std::span<const SceneSolid> solids, const D3D11_VIEWPORT& vp, bool reversedZ, bool linear,
                               const Float4& depthTransform, bool scaledDepth)
{
    if (solids.empty() || !solidLayout_) return false;
    perf::Scope profile("GoalBarrierDx11.drawSolids");
    using Vec3 = std::array<float, 3>;
    const auto minus = [](const Vec3& a, const Vec3& b) { return Vec3{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    const auto dot3 = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float aspect = vp.Height > 0 ? (vp.Width / vp.Height) : (16.f / 9.f);
    const float sx = view.scaleX;
    const float sy = view.scaleY > 0.f ? view.scaleY : (sx * aspect);

    std::vector<std::size_t> order(solids.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    const auto distance = [&](std::size_t i) { const auto d = minus(solids[i].center, view.eye); return dot3(d, d); };
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        if (solids[a].layer != solids[b].layer) return solids[a].layer < solids[b].layer;
        return distance(a) > distance(b);
    });

    static thread_local std::vector<SolidPoint> points;
    // An edge of a solid's visible faces, by where its ends are, so that the ones on its outline can be found.
    struct Edge {
        std::array<int, 6> key;
        std::array<SolidPoint, 2> ends;
        Float4 across; // The triangle's third corner.
    };
    static thread_local std::vector<Edge> edges;
    points.clear();
    for (const auto index : order) {
        const auto& solid = solids[index];
        edges.clear();
        for (std::size_t first = 0; first + 3 <= solid.triangles.size(); first += 3) {
            const auto* corner = &solid.triangles[first];
            const auto u = minus(corner[1].at, corner[0].at), v = minus(corner[2].at, corner[0].at);
            Vec3 face{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            if (dot3(face, face) < 1e-3f) continue;
            const Vec3 lean{corner[0].normal[0] + corner[1].normal[0] + corner[2].normal[0],
                            corner[0].normal[1] + corner[1].normal[1] + corner[2].normal[1],
                            corner[0].normal[2] + corner[1].normal[2] + corner[2].normal[2]};
            if (dot3(face, lean) < 0.f) face = {-face[0], -face[1], -face[2]};
            if (dot3(face, minus(view.eye, corner[0].at)) <= 0.f) continue;
            std::array<SolidPoint, 3> made;
            for (int i = 0; i < 3; ++i) {
                const auto from = minus(corner[i].at, view.eye);
                made[static_cast<std::size_t>(i)] = {clipPoint(view, sx, sy, from, reversedZ, true), corner[i].normal,
                    corner[i].surface, {-from[0], -from[1], -from[2]}, {corner[i].material, solid.alpha, solid.flash, 0.f},
                    solid.accent};
            }
            points.insert(points.end(), made.begin(), made.end());
            for (int i = 0; i < 3; ++i) {
                const int j = (i + 1) % 3;
                std::array<int, 6> key{};
                for (int axis = 0; axis < 3; ++axis) {
                    key[static_cast<std::size_t>(axis)] = static_cast<int>(std::lround(corner[i].at[static_cast<std::size_t>(axis)] * 8.f));
                    key[static_cast<std::size_t>(axis + 3)] = static_cast<int>(std::lround(corner[j].at[static_cast<std::size_t>(axis)] * 8.f));
                }
                if (std::lexicographical_compare(key.begin() + 3, key.end(), key.begin(), key.begin() + 3))
                    std::swap_ranges(key.begin(), key.begin() + 3, key.begin() + 3);
                edges.push_back({key, {made[static_cast<std::size_t>(i)], made[static_cast<std::size_t>(j)]},
                                 made[static_cast<std::size_t>((i + 2) % 3)].clip});
            }
        }
        // The scene may not be multisampled, so the outline gets its own soft edge, a pixel wide.
        std::ranges::sort(edges, {}, &Edge::key);
        for (std::size_t i = 0; i < edges.size();) {
            std::size_t next = i + 1;
            while (next < edges.size() && edges[next].key == edges[i].key) ++next;
            const bool outline = next == i + 1;
            const auto& edge = edges[i];
            i = next;
            const auto& [a, b] = edge.ends;
            if (!outline || a.clip[3] < 1.f || b.clip[3] < 1.f || edge.across[3] < 1.f) continue;
            const auto pixel = [&](const Float4& c) {
                return std::array<float, 2>{c[0] / c[3] * vp.Width * .5f, c[1] / c[3] * vp.Height * .5f};
            };
            const auto pa = pixel(a.clip), pb = pixel(b.clip), po = pixel(edge.across);
            std::array<float, 2> out{pa[1] - pb[1], pb[0] - pa[0]};
            const float length = std::hypot(out[0], out[1]);
            if (length < .01f) continue;
            const float side = out[0] * (po[0] - pa[0]) + out[1] * (po[1] - pa[1]) > 0.f ? -1.f : 1.f;
            const auto pushed = [&](SolidPoint point) {
                point.clip[0] += out[0] / length * side * 1.3f * 2.f / vp.Width * point.clip[3];
                point.clip[1] += out[1] / length * side * 1.3f * 2.f / vp.Height * point.clip[3];
                point.data[1] = 0.f;
                return point;
            };
            const SolidPoint fringe[]{a, b, pushed(b), a, pushed(b), pushed(a)};
            points.insert(points.end(), std::begin(fringe), std::end(fringe));
        }
    }
    const auto count = static_cast<UINT>(std::min<std::size_t>(points.size(), solidCapacity) / 3 * 3);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (!count || FAILED(context.Map(solidVertices_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    std::memcpy(mapped.pData, points.data(), count * sizeof(SolidPoint));
    context.Unmap(solidVertices_.Get(), 0);
    const SolidConstants constants{depthTransform, linear, scaledDepth, reversedZ, 0};
    context.UpdateSubresource(solidConstants_.Get(), 0, nullptr, &constants, 0, 0);
    auto* buffer = solidVertices_.Get();
    const UINT stride = sizeof(SolidPoint), offset = 0;
    context.IASetInputLayout(solidLayout_.Get());
    context.IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
    issue(context, {solidVertex_.Get(), solidPixel_.Get(), solidConstants_.Get(), 4, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, count});
    context.IASetInputLayout(nullptr);
    return true;
}

bool GoalBarrierDx11::drawCutout(ID3D11DeviceContext1& context, const GoalBarrierView& view, const SceneCutout& cutout,
                                 const D3D11_VIEWPORT& vp, const D3D11_VIEWPORT& depthViewport, bool reversedZ, bool linear)
{
    perf::Scope profile("GoalBarrierDx11.drawCutout");
    const float aspect = vp.Height > 0 ? (vp.Width / vp.Height) : (16.f / 9.f);
    const float sx = view.scaleX;
    const float sy = view.scaleY > 0.f ? view.scaleY : (sx * aspect);
    const auto wide = [](const std::array<float, 3>& v, float w = 0.f) { return Float4{v[0], v[1], v[2], w}; };
    const auto& [center, across, up, color, reach, fit] = cutout;
    const std::array<float, 3> middle{center[0] - view.eye[0], center[1] - view.eye[1], center[2] - view.eye[2]};
    std::array<float, 3> normal{across[1] * up[2] - across[2] * up[1], across[2] * up[0] - across[0] * up[2],
                                across[0] * up[1] - across[1] * up[0]};
    const auto size = [](const std::array<float, 3>& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
    const float length = size(normal);
    if (length < 1.f) return false;
    for (float& axis : normal) axis /= length;
    const CutConstants constants{
        clipPoint(view, sx, sy, middle, reversedZ, true), clipPoint(view, sx, sy, across, reversedZ, false),
        clipPoint(view, sx, sy, up, reversedZ, false), wide(middle), wide(across), wide(up), wide(normal, reach),
        wide(view.forward, vp.Height / 1080.f), wide(color, fit),
        depthMapping(depthViewport.Width > 0.f ? depthViewport : vp, vp), {size(across), size(up), 0.f, 0.f}, linear, reversedZ, 0, 0};
    context.UpdateSubresource(cutConstants_.Get(), 0, nullptr, &constants, 0, 0);
    issue(context, {cutVertex_.Get(), cutPixel_.Get(), cutConstants_.Get(), 5, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, 4});
    return true;
}

bool GoalBarrierDx11::drawRings(ID3D11DeviceContext1& ctx, ID3D11RenderTargetView& rtv, ID3D11DepthStencilView& dsv,
                                const D3D11_VIEWPORT& vp, bool reversedZ, const GoalBarrierView& view,
                                std::span<const SceneRing> rings, const D3D11_VIEWPORT& depthViewport,
                                std::span<const SceneLine> lines, std::span<const SceneSolid> solids, const SceneCutout* cutout)
{
    if (rings.empty() && lines.empty() && solids.empty() && !cutout) return false;
    perf::Scope profile("GoalBarrierDx11.drawRings");
    if (!prepare(ctx, rtv, dsv, vp) || (!ringConstants_ && !trailConstants_)) return false;
    const bool scaledDepth = scaledDepthView(depthViewport, vp);
    auto* depthSrv = scaledDepth ? depthSrvFor(*device_.Get(), dsv) : nullptr;
    if (scaledDepth && !depthSrv) return false;
    const auto depthTransform = scaledDepth ? depthMapping(depthViewport, vp) : Float4{};
    D3D11_RENDER_TARGET_VIEW_DESC color{};
    rtv.GetDesc(&color);
    const bool linear = isLinearFormat(color.Format);
    const ScopedContextState restore(ctx, *state_.Get());
    bool cut = false;
    if (auto* scene = cutout && cutConstants_ ? depthSrvFor(*device_.Get(), dsv) : nullptr) {
        bindTargets(ctx, rtv, dsv, vp, reversedZ, scene);
        cut = drawCutout(ctx, view, *cutout, vp, depthViewport, reversedZ, linear);
    }
    bindTargets(ctx, rtv, dsv, vp, reversedZ, depthSrv);
    const float aspect = vp.Height > 0 ? (vp.Width / vp.Height) : (16.f / 9.f);
    const float sx = view.scaleX;
    const float sy = view.scaleY > 0.f ? view.scaleY : (sx * aspect);
    using Vec3 = std::array<float, 3>;
    const auto fromEye = [&](const Vec3& p) { return Vec3{p[0] - view.eye[0], p[1] - view.eye[1], p[2] - view.eye[2]}; };
    const float focal = std::max(1.f, sx * vp.Width * .5f); // Pixels per unit, one unit ahead.
    // Two points either side of p, square to both the way the line runs and the line of sight, a fixed width on screen.
    const auto edges = [&](const Vec3& p, const Vec3& along, float halfWidth, float t) {
        const Vec3 toward = fromEye(p);
        Vec3 side{along[1] * toward[2] - along[2] * toward[1], along[2] * toward[0] - along[0] * toward[2],
                  along[0] * toward[1] - along[1] * toward[0]};
        const float length = std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        const float half = halfWidth * std::max(10.f, toward[0] * view.forward[0] + toward[1] * view.forward[1] + toward[2] * view.forward[2]) / focal;
        for (float& axis : side) axis *= length > 1e-4f ? half / length : 0.f;
        std::array<TrailPoint, 2> pair;
        for (int edge = 0; edge < 2; ++edge) {
            const float across = edge ? 1.f : -1.f;
            const Vec3 at{toward[0] + side[0] * across, toward[1] + side[1] * across, toward[2] + side[2] * across};
            pair[static_cast<std::size_t>(edge)] = {clipPoint(view, sx, sy, at, reversedZ, true), across, t};
        }
        return pair;
    };
    bool drew = drawSolids(ctx, view, solids, vp, reversedZ, linear, depthTransform, scaledDepth) || cut;
    for (const auto& ring : rings) {
        const RingFrame frame{
            clipPoint(view, sx, sy, fromEye(ring.center), reversedZ, true),
            clipPoint(view, sx, sy, ring.u, reversedZ, false),
            clipPoint(view, sx, sy, ring.v, reversedZ, false),
            ring.color,
            ring.strength,
            ring.layers,
            depthViewport,
        };
        if (ringConstants_) {
            drawRing(ctx, frame, linear, depthTransform, scaledDepth, reversedZ);
            drew = true;
        }
        if (ring.wall > 0.f && wallConstants_) {
            Vec3 up{ring.u[1] * ring.v[2] - ring.u[2] * ring.v[1], ring.u[2] * ring.v[0] - ring.u[0] * ring.v[2],
                    ring.u[0] * ring.v[1] - ring.u[1] * ring.v[0]};
            const float length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
            for (float& axis : up) axis *= length > 1e-4f ? ring.wall / length : 0.f;
            drawWall(ctx, {frame, clipPoint(view, sx, sy, up, reversedZ, false), ring.wallAlpha}, linear,
                     depthTransform, scaledDepth, reversedZ);
        }
        if (!ring.trail || !trailConstants_) continue;

        TrailFrame trail{};
        trail.strength = ring.trailStrength;
        trail.scale = vp.Height / 1080.f * 1.6f;
        trail.halfWidth = rings::trailPasses.front().first * trail.scale * .5f + 1.f;
        trail.depthViewport = depthViewport;
        for (int i = 0; i <= trailSteps; ++i) {
            const float t = static_cast<float>(i) / trailSteps;
            Vec3 p{}, along{};
            for (int axis = 0; axis < 3; ++axis) {
                p[axis] = ring.center[axis] * (1.f - t) * (1.f - t) + ring.control[axis] * 2.f * (1.f - t) * t
                    + ring.end[axis] * t * t;
                along[axis] = (ring.control[axis] - ring.center[axis]) * (1.f - t) + (ring.end[axis] - ring.control[axis]) * t;
            }
            const auto pair = edges(p, along, trail.halfWidth, t);
            trail.strip[static_cast<std::size_t>(2 * i)] = pair[0];
            trail.strip[static_cast<std::size_t>(2 * i + 1)] = pair[1];
        }
        drawTrail(ctx, trail, linear, depthTransform, scaledDepth, reversedZ);
        drew = true;
    }
    // Lines that look the same go out in one strip, joined by triangles of no area.
    for (std::size_t from = 0; trailConstants_ && from < lines.size();) {
        const auto& look = lines[from];
        TrailFrame strip{};
        strip.strength = look.strength;
        strip.color = look.color;
        strip.scale = vp.Height / 1080.f * 1.6f * look.width;
        strip.halfWidth = rings::trailPasses.front().first * strip.scale * .5f + 1.f;
        strip.depthViewport = depthViewport;
        strip.points = 0;
        for (int n = 0; n < linesPerStrip && from < lines.size(); ++n, ++from) {
            const auto& line = lines[from];
            if (line.color != look.color || line.strength != look.strength || line.width != look.width) break;
            const Vec3 along{line.to[0] - line.from[0], line.to[1] - line.from[1], line.to[2] - line.from[2]};
            // Halfway along everywhere, where a trail is not fading out.
            const auto a = edges(line.from, along, strip.halfWidth, .5f), b = edges(line.to, along, strip.halfWidth, .5f);
            const auto put = [&](const TrailPoint& point) { strip.strip[static_cast<std::size_t>(strip.points++)] = point; };
            if (n) {
                put(strip.strip[static_cast<std::size_t>(strip.points - 1)]);
                put(a[0]);
            }
            for (const auto& point : {a[0], a[1], b[0], b[1]}) put(point);
        }
        drawTrail(ctx, strip, linear, depthTransform, scaledDepth, reversedZ);
        drew = true;
    }
    return drew;
}

} // namespace training
