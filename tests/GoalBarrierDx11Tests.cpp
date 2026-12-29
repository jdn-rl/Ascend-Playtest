#include "GoalBarrierDx11.h"
#include "AimScene.h"
#include "FreestyleTarget.h"
#include "RingsGhost.h"
#include "Palette.h"
#include "MenuPreferences.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>
#include <stdexcept>

namespace {
using Microsoft::WRL::ComPtr;

void check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

void check(HRESULT result, const char* message)
{
    check(SUCCEEDED(result), message);
}

struct Scene {
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    D3D11_VIEWPORT viewport;

    Scene(ID3D11Device& device, UINT size, bool reversed)
        : viewport{0, 0, static_cast<float>(size), static_cast<float>(size), 0, 1}
    {
        D3D11_TEXTURE2D_DESC desc{size, size, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
                                 D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
        check(device.CreateTexture2D(&desc, nullptr, &color), "create color");
        check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "create RTV");
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check(device.CreateTexture2D(&desc, nullptr, &readback), "create readback");

        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        desc.CPUAccessFlags = 0;
        // Left half stands in front of the barrier. Right half stands behind it.
        std::vector<float> distances(size * size);
        for (UINT i = 0; i < distances.size(); ++i) {
            const bool front = i % size < size / 2;
            distances[i] = front != reversed ? .25f : .75f;
        }
        const D3D11_SUBRESOURCE_DATA data{distances.data(), size * sizeof(float), 0};
        check(device.CreateTexture2D(&desc, &data, &depth), "create depth");
        check(device.CreateDepthStencilView(depth.Get(), nullptr, &dsv), "create DSV");
    }
};

void verify(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer,
            UINT size, bool reverse)
{
    Scene scene(device, size, reverse);
    Scene previous(device, size / 2, false);
    auto* rtv = previous.rtv.Get();
    context.OMSetRenderTargets(1, &rtv, previous.dsv.Get());
    context.RSSetViewports(1, &previous.viewport);
    context.IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    constexpr float black[]{0, 0, 0, 1};
    context.ClearRenderTargetView(scene.rtv.Get(), black);
    const training::GoalBarrierFrame frame{{0, -0.8f, 0.5f, 1},
        {1.f / 1100, 0, 0, 0}, {0, 1.f / 400, 0, 0},
        {210, 485, 210, 485}, {}, static_cast<int>(training::blockedBlockerIndex)};
    check(!renderer.draw(context, *scene.rtv.Get(), *previous.dsv.Get(), scene.viewport, reverse, frame),
          "mismatched views should be ignored");
    check(renderer.draw(context, *scene.rtv.Get(), *scene.dsv.Get(), scene.viewport, reverse, frame),
          "draw returned false");
    ComPtr<ID3D11RenderTargetView> restoredColor;
    ComPtr<ID3D11DepthStencilView> restoredDepth;
    context.OMGetRenderTargets(1, &restoredColor, &restoredDepth);
    check(restoredColor.Get() == previous.rtv.Get() && restoredDepth.Get() == previous.dsv.Get(), "restore RTV/DSV");
    D3D11_VIEWPORT restoredViewport{};
    UINT count = 1;
    context.RSGetViewports(&count, &restoredViewport);
    check(count == 1 && restoredViewport.Width == previous.viewport.Width, "restore viewport");
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    context.IAGetPrimitiveTopology(&topology);
    check(topology == D3D11_PRIMITIVE_TOPOLOGY_LINELIST, "restore topology");

    // Simulate the subsequent HUD writing an opaque white patch over the panel.
    const D3D11_RECT hud{static_cast<LONG>(size * 3 / 4), static_cast<LONG>(size / 6),
                         static_cast<LONG>(size * 7 / 8), static_cast<LONG>(size / 4)};
    constexpr float white[]{1, 1, 1, 1};
    context.ClearView(scene.rtv.Get(), white, &hud, 1);
    context.CopyResource(scene.readback.Get(), scene.color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(scene.readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read color");
    const auto pixel = [&](UINT x, UINT y) {
        const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch;
        return std::array{row[x * 4], row[x * 4 + 1], row[x * 4 + 2], row[x * 4 + 3]};
    };
    const auto front = pixel(size / 4, size / 2);
    const auto behind = pixel(size * 3 / 4, size / 2);
    const auto opening = pixel(size * 13 / 20, size / 2);
    const auto hudColor = pixel(size * 4 / 5, size / 5);
    context.Unmap(scene.readback.Get(), 0);
    check(front == std::array<std::uint8_t, 4>{0, 0, 0, 255}, "foreground pixel was tinted");
    check(behind[0] > 70 && behind[0] > behind[1] * 2 && behind[3] == 255, "red behind depth");
    check(opening == front, "opening was tinted");
    check(hudColor == std::array<std::uint8_t, 4>{255, 255, 255, 255}, "HUD pixel was tinted");
    D3D11_TEXTURE2D_DESC depthDesc{};
    scene.depth->GetDesc(&depthDesc);
    depthDesc.Usage = D3D11_USAGE_STAGING;
    depthDesc.BindFlags = 0;
    depthDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> depthReadback;
    check(device.CreateTexture2D(&depthDesc, nullptr, &depthReadback), "create depth readback");
    context.CopyResource(depthReadback.Get(), scene.depth.Get());
    check(context.Map(depthReadback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read depth");
    bool unchanged = true;
    for (UINT y = 0; y < size; ++y) {
        const auto* row = reinterpret_cast<const float*>(static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch);
        for (UINT x = 0; x < size; ++x) {
            const bool frontDepth = x < size / 2;
            unchanged &= row[x] == (frontDepth != reverse ? .25f : .75f);
        }
    }
    context.Unmap(depthReadback.Get(), 0);
    check(unchanged, "the barrier wrote to scene depth");
    auto fullGoal = frame;
    fullGoal.opening = training::goalMouth;
    check(!renderer.draw(context, *scene.rtv.Get(), *scene.dsv.Get(), scene.viewport, reverse, fullGoal),
          "full goal should be hidden");

    auto keeper = frame;
    const training::Polygon shape{{10, 0}, {800, 0}, {800, 400}, {650, 200}, {10, 400}};
    keeper.keeper = shape;
    keeper.color = training::scoredBlockerIndex;
    check(renderer.draw(context, *scene.rtv.Get(), *scene.dsv.Get(), scene.viewport, reverse, keeper),
          "draw concave keeper");

    context.ClearRenderTargetView(scene.rtv.Get(), black);
    const auto rimRow = size / 3;
    const float top = (.9f * size - (rimRow - 1.f)) / (.00125f * size);
    const training::Polygon rimShape{{100, top - 160}, {650, top - 160}, {650, top}, {100, top}};
    keeper.keeper = rimShape;
    check(renderer.draw(context, *scene.rtv.Get(), *scene.dsv.Get(), scene.viewport, reverse, keeper),
          "draw keeper rim");
    context.CopyResource(scene.readback.Get(), scene.color.Get());
    check(context.Map(scene.readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read keeper rim");
    bool continuousRim = true;
    for (UINT x = size * 58 / 100; x < size * 73 / 100; ++x) {
        continuousRim &= pixel(x, rimRow)[1] > 145;
    }
    context.Unmap(scene.readback.Get(), 0);
    check(continuousRim, "the bright keeper rim remains continuous on the inside edge");

    context.ClearRenderTargetView(scene.rtv.Get(), black);
    auto backboard = frame;
    backboard.origin[1] = -1.2f;
    backboard.vertical[1] = .002f;
    backboard.solidPanel = training::Rectangle{200, 600, 650, 850};
    check(renderer.draw(context, *scene.rtv.Get(), *scene.dsv.Get(), scene.viewport, reverse, backboard),
          "draw oval above the goal-mouth bounds");
    context.CopyResource(scene.readback.Get(), scene.color.Get());
    check(context.Map(scene.readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read backboard oval");
    const auto ovalCenter = pixel(size * 68 / 100, size * 35 / 100);
    const auto ovalCorner = pixel(size * 60 / 100, size * 44 / 100);
    const auto clearNet = pixel(size * 3 / 4, size * 65 / 100);
    context.Unmap(scene.readback.Get(), 0);
    // The lowest-resolution target can pick up a little of the antialiased outline.
    check(ovalCenter[0] > 100 && ovalCorner[0] < 48 && clearNet[0] == 0,
          "the solid oval covers its center, leaves its corner clear, and does not cover the goal");

    // Verify linear HDR target handling (DXGI_FORMAT_R16G16B16A16_FLOAT) with a sub-viewport.
    D3D11_TEXTURE2D_DESC hdrDesc{size, size, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0},
                                 D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> hdrColor;
    ComPtr<ID3D11RenderTargetView> hdrRtv;
    check(device.CreateTexture2D(&hdrDesc, nullptr, &hdrColor), "create HDR color");
    check(device.CreateRenderTargetView(hdrColor.Get(), nullptr, &hdrRtv), "create HDR RTV");
    context.ClearRenderTargetView(hdrRtv.Get(), black);
    const D3D11_VIEWPORT subVp{0, 0, static_cast<float>(size * 3 / 4), static_cast<float>(size * 3 / 4), 0, 1};
    check(renderer.draw(context, *hdrRtv.Get(), *scene.dsv.Get(), subVp, reverse, frame),
          "draw HDR sub-viewport");

    // Verify scaled depth SRV sampling (e.g. 85% scene depth inside full-res backbuffer).
    D3D11_TEXTURE2D_DESC typelessDesc{size, size, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0},
                                      D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> scaledDepthTex;
    ComPtr<ID3D11DepthStencilView> scaledDsv;
    check(device.CreateTexture2D(&typelessDesc, nullptr, &scaledDepthTex), "create typeless depth");
    D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    check(device.CreateDepthStencilView(scaledDepthTex.Get(), &dsvDesc, &scaledDsv), "create D24 DSV");
    context.ClearDepthStencilView(scaledDsv.Get(), D3D11_CLEAR_DEPTH, reverse ? 0.f : 1.f, 0);
    // Write foreground depth on the left half of the 3/4 sub-viewport using a pass-through depth draw.
    const D3D11_RECT frontDepthRect{0, 0, static_cast<LONG>(size * 3 / 8), static_cast<LONG>(size * 3 / 4)};
    context.ClearDepthStencilView(scaledDsv.Get(), D3D11_CLEAR_DEPTH, reverse ? .75f : .25f, 0);
    // Clear right half of the 3/4 sub-viewport back to background depth via ClearView on DSV? Use scissor via ClearDepthStencilView?
    // ClearDepthStencilView ignores scissor, so render a normal barrier against full background first, then test foreground clear:
    context.ClearDepthStencilView(scaledDsv.Get(), D3D11_CLEAR_DEPTH, reverse ? 0.f : 1.f, 0);
    context.ClearRenderTargetView(scene.rtv.Get(), black);
    auto scaledFrame = frame;
    scaledFrame.depthViewport = {0.f, 0.f, static_cast<float>(size * 3 / 4), static_cast<float>(size * 3 / 4), 0.f, 1.f};
    check(renderer.draw(context, *scene.rtv.Get(), *scaledDsv.Get(), scene.viewport, reverse, scaledFrame),
          "draw scaled depth SRV background");
    context.CopyResource(scene.readback.Get(), scene.color.Get());
    D3D11_MAPPED_SUBRESOURCE bgMap{};
    check(context.Map(scene.readback.Get(), 0, D3D11_MAP_READ, 0, &bgMap), "map scaled bg");
    const auto* bgPixels = static_cast<const std::uint8_t*>(bgMap.pData);
    const std::size_t midOff = (size / 2) * bgMap.RowPitch + (size / 2) * 4;
    const bool bgTinted = bgPixels[midOff] > 40;
    context.Unmap(scene.readback.Get(), 0);
    check(bgTinted, "scaled depth background was not tinted");

    context.ClearDepthStencilView(scaledDsv.Get(), D3D11_CLEAR_DEPTH, reverse ? .75f : .25f, 0);
    context.ClearRenderTargetView(scene.rtv.Get(), black);
    check(renderer.draw(context, *scene.rtv.Get(), *scaledDsv.Get(), scene.viewport, reverse, scaledFrame),
          "draw scaled depth SRV foreground");
    context.CopyResource(scene.readback.Get(), scene.color.Get());
    D3D11_MAPPED_SUBRESOURCE fgMap{};
    check(context.Map(scene.readback.Get(), 0, D3D11_MAP_READ, 0, &fgMap), "map scaled fg");
    const auto* fgPixels = static_cast<const std::uint8_t*>(fgMap.pData);
    const bool fgClear = fgPixels[midOff] == 0;
    context.Unmap(scene.readback.Get(), 0);
    check(fgClear, "scaled depth foreground was not occluded");
}

// A short course seen from behind, drawn by the game's own path. The right half of the depth is nearer than the
// first ring, standing in for the car. With a file name, the picture is saved as a PPM to look at.
void verifyRings(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer,
                 UINT width, UINT height, bool reverse, const char* picture)
{
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
                              D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    check(device.CreateTexture2D(&desc, nullptr, &color), "ring color");
    check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "ring RTV");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device.CreateTexture2D(&desc, nullptr, &readback), "ring readback");
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.CPUAccessFlags = 0;
    // Clear is "nothing there"; the block to the lower right is 200 units from the eye.
    const float clear = reverse ? 0.f : 1.f;
    const float nearBy = reverse ? 10.f / 200.f : .999f * (200.f - 10.f) / 200.f;
    std::vector<float> depths(static_cast<std::size_t>(width) * height, clear);
    for (UINT y = height * 6 / 10; y < height; ++y)
        for (UINT x = width / 2; x < width; ++x) depths[static_cast<std::size_t>(y) * width + x] = nearBy;
    const D3D11_SUBRESOURCE_DATA data{depths.data(), width * sizeof(float), 0};
    check(device.CreateTexture2D(&desc, &data, &depth), "ring depth");
    check(device.CreateDepthStencilView(depth.Get(), nullptr, &dsv), "ring DSV");

    training::GoalBarrierView view{};
    view.forward = {0.f, 1.f, 0.f};
    view.right = {1.f, 0.f, 0.f};
    view.up = {0.f, 0.f, 1.f};
    view.scaleX = 1.f;
    view.scaleY = static_cast<float>(width) / height;

    std::vector<training::SceneRing> rings;
    const std::array<std::array<float, 3>, 4> centers{{{0, 1100, 0}, {330, 2300, -40}, {420, 3600, -120}, {150, 5000, -160}}};
    constexpr float radius = 430.f;
    for (int i = 3; i >= 0; --i) {
        const bool next = i == 0;
        auto& ring = rings.emplace_back();
        ring.center = centers[i];
        ring.u = {radius, 0.f, 0.f};
        ring.v = {0.f, 0.f, radius};
        ring.color = next ? std::array{.72f, .58f, 1.f} : std::array{.98f, .97f, 1.f};
        ring.strength = training::rings::fadeAhead(i);
        ring.layers = training::rings::ringLayers(next, .4, true);
        if (i < 3) {
            ring.trail = true;
            ring.end = centers[i + 1];
            ring.control = {centers[i][0], (centers[i][1] + centers[i + 1][1]) * .5f, centers[i][2]};
            ring.trailStrength = training::rings::fadeAhead(i + 1);
        }
    }
    const float background[]{20 / 255.f, 28 / 255.f, 48 / 255.f, 1.f};
    context.ClearRenderTargetView(rtv.Get(), background);
    const D3D11_VIEWPORT vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    check(renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, rings, {}), "draw rings");
    context.CopyResource(readback.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read rings");
    const auto pixel = [&](float x, float y) {
        const auto* row = static_cast<const std::uint8_t*>(mapped.pData) + static_cast<UINT>(y) * mapped.RowPitch;
        const auto* at = row + static_cast<UINT>(x) * 4;
        return std::array<int, 3>{at[0], at[1], at[2]};
    };
    if (picture) {
        std::ofstream file(picture, std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        for (UINT y = 0; y < height; ++y)
            for (UINT x = 0; x < width; ++x) {
                const auto p = pixel(static_cast<float>(x), static_cast<float>(y));
                const char rgb[]{static_cast<char>(p[0]), static_cast<char>(p[1]), static_cast<char>(p[2])};
                file.write(rgb, 3);
            }
    }
    // Points across the next ring, level with its center: its radius on screen is radius / distance.
    const float cx = width * .5f, cy = height * .5f, r = radius / 1100.f * width * .5f;
    const auto tube = pixel(cx - r * .935f, cy);
    const auto core = pixel(cx - r * .962f, cy);
    const auto glow = pixel(cx - r * 1.04f, cy);
    const auto haze = pixel(cx - r * .5f, cy - r * .45f);
    const auto outside = pixel(cx - r * 1.4f, cy);
    // The bottom of the tube, on the side the block covers and on the clear side.
    const float low = r * .962f;
    const auto hiddenPart = pixel(cx + low * .5f, cy + low * .866f);
    const auto shownPart = pixel(cx - low * .5f, cy + low * .866f);
    context.Unmap(readback.Get(), 0);
    const std::array<int, 3> sky{20, 28, 48};
    check(outside == sky && haze[0] < 45 && haze[2] < 80, "the view through and beside the ring stays clear");
    check(tube[2] > 230 && tube[0] > 150, "the tube is solid Ring Color");
    check(core[0] > tube[0] + 25 && core[1] > tube[1] + 25, "the tube has a pale core");
    check(glow[0] > sky[0] + 15 && glow[0] < tube[0] - 60, "the glow lets the sky through");
    if (cy + low * .866f > height * .6f) {
        check(hiddenPart == sky, "what is nearer than the ring hides it");
        check(shownPart[2] > 200, "the rest of the ring still shows");
    }
}

// The ghost car, 700 units ahead and turned a little, on its own and in a color. The right side of it is hidden.
void verifyGhost(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer, bool reverse, const char* picture)
{
    constexpr UINT width = 960, height = 540;
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    check(device.CreateTexture2D(&desc, nullptr, &color), "ghost color");
    check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "ghost RTV");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device.CreateTexture2D(&desc, nullptr, &readback), "ghost readback");
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.CPUAccessFlags = 0;
    std::vector<float> depths(width * height, reverse ? 0.f : 1.f);
    for (UINT y = 0; y < height; ++y)
        for (UINT x = width / 2 + 20; x < width; ++x) depths[y * width + x] = reverse ? 10.f / 200.f : .999f * 190.f / 200.f;
    const D3D11_SUBRESOURCE_DATA data{depths.data(), width * sizeof(float), 0};
    check(device.CreateTexture2D(&desc, &data, &depth), "ghost depth");
    check(device.CreateDepthStencilView(depth.Get(), nullptr, &dsv), "ghost DSV");
    training::GoalBarrierView view{};
    view.forward = {0.f, 1.f, 0.f};
    view.right = {1.f, 0.f, 0.f};
    view.up = {0.f, 0.f, 1.f};
    view.scaleX = 2.4f;
    view.scaleY = 2.4f * static_cast<float>(width) / height;
    const auto array = [](training::rings::Vec v) { return std::array{v.x, v.y, v.z}; };
    std::vector<training::SceneLine> lines;
    const std::array ink{.62f, .9f, 1.f};
    for (const auto& [a, b] : training::rings::ghostOutline({0.f, {0.f, 700.f, -40.f}, {-.6f, .8f, 0.f}, {0.f, 0.f, 1.f}}))
        lines.push_back({array(a), array(b), ink, 1.f, 1.6f});
    // One in another look partway shows that each strip only takes lines that match.
    lines.insert(lines.begin() + 5, {{-200.f, 700.f, 120.f}, {-100.f, 700.f, 120.f}, {1.f, 0.f, 0.f}, 1.f});
    const float background[]{20 / 255.f, 28 / 255.f, 48 / 255.f, 1.f};
    context.ClearRenderTargetView(rtv.Get(), background);
    const D3D11_VIEWPORT vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    check(!renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, {}, {}), "nothing to draw");
    check(renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, {}, {}, lines), "draw the ghost without rings");
    context.CopyResource(readback.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the ghost");
    std::vector<std::array<int, 3>> drawn(width * height);
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x) {
            const auto* at = static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch + x * 4;
            drawn[y * width + x] = {at[0], at[1], at[2]};
        }
    context.Unmap(readback.Get(), 0);
    if (picture) {
        std::ofstream file(picture, std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        for (const auto& p : drawn) for (const int c : p) file.put(static_cast<char>(c));
    }
    const auto at = [&](const std::array<float, 3>& p) {
        const auto clip = training::clipPoint(view, view.scaleX, view.scaleY, p, reverse, true);
        return drawn[static_cast<UINT>((.5f - clip[1] / clip[3] * .5f) * height) * width + static_cast<UINT>((clip[0] / clip[3] * .5f + .5f) * width)];
    };
    const std::array<int, 3> sky{20, 28, 48};
    int shown = 0, hidden = 0;
    for (const auto& line : lines) {
        std::array<float, 3> middle{};
        for (int i = 0; i < 3; ++i) middle[i] = (line.from[i] + line.to[i]) * .5f;
        const auto pixel = at(middle);
        const float x = middle[0] / middle[1] * view.scaleX * width * .5f;
        if (line.color != ink) check(pixel[0] > 120 && pixel[0] > pixel[2] + 40, "a line keeps its own color");
        else if (x < 10.f) check(pixel[2] > 110 && pixel[2] > pixel[0], "each line of the ghost is drawn in its color"), ++shown;
        else if (x > 32.f) check(pixel == sky, "what is nearer hides the ghost"), ++hidden;
    }
    check(shown > 5 && hidden > 3, "both sides of the ghost were looked at");
    check(at({0.f, 700.f, 70.f}) == sky && at({-150.f, 700.f, -40.f}) == sky, "nothing is drawn beside it or between lines");

    // The see-through car, close by and turned a little from the camera.
    std::vector<training::SceneSolid> solids;
    for (const auto& part : training::rings::ghostCar({0.f, {-110.f, 430.f, -60.f}, {.8f, .6f, 0.f}, {0.f, 0.f, 1.f}},
                                                      true, {.1f, .32f, .82f})) {
        training::SceneSolid solid;
        solid.center = array(part.center);
        solid.alpha = .5f;
        for (const auto& face : part.faces)
            for (const auto& corner : face.at)
                solid.triangles.push_back({array(corner), array(face.normal), part.color, 4.f});
        solids.push_back(std::move(solid));
    }
    context.ClearRenderTargetView(rtv.Get(), background);
    check(renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, {}, vp, {}, solids), "draw the ghost car");
    context.CopyResource(readback.Get(), color.Get());
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the ghost car");
    int tinted = 0;
    std::vector<std::uint8_t> car;
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x) {
            const auto* p = static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch + x * 4;
            tinted += p[2] > 70 && p[2] > p[0] + 30;
            car.insert(car.end(), p, p + 3);
        }
    context.Unmap(readback.Get(), 0);
    if (picture) {
        std::ofstream file(std::string(picture) + ".car.ppm", std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        file.write(reinterpret_cast<const char*>(car.data()), static_cast<std::streamsize>(car.size()));
    }
    check(tinted > 2000, "the ghost car shows in its color");
}

// The Mechanics Lab's wall with a hole in the shape of the car the game drew at it.
void verifyCutout(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer, bool reverse, const char* picture)
{
    constexpr UINT width = 960, height = 540;
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    check(device.CreateTexture2D(&desc, nullptr, &color), "cutout color");
    check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "cutout RTV");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device.CreateTexture2D(&desc, nullptr, &readback), "cutout readback");
    // A tall box stands at the wall, 800 ahead. Something else is close to the eye on the left, in front of the wall.
    const auto stored = [&](float ahead) { return reverse ? 10.f / ahead : .999f * (1.f - 10.f / ahead); };
    std::vector<float> depths(width * height, reverse ? 0.f : 1.f);
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x) {
            if (x >= 440 && x < 520 && y >= 190 && y < 350) depths[y * width + x] = stored(790.f);
            if (x >= 300 && x < 340 && y >= 190 && y < 350) depths[y * width + x] = stored(300.f);
        }
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    const D3D11_SUBRESOURCE_DATA data{depths.data(), width * sizeof(float), 0};
    check(device.CreateTexture2D(&desc, &data, &depth), "cutout depth");
    const D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{DXGI_FORMAT_D32_FLOAT, D3D11_DSV_DIMENSION_TEXTURE2D};
    check(device.CreateDepthStencilView(depth.Get(), &dsvDesc, &dsv), "cutout DSV");
    training::GoalBarrierView view{};
    view.forward = {0.f, 1.f, 0.f};
    view.right = {1.f, 0.f, 0.f};
    view.up = {0.f, 0.f, 1.f};
    view.scaleX = 1.2f;
    view.scaleY = 1.2f * static_cast<float>(width) / height;
    const training::SceneCutout cutout{{0.f, 800.f, 0.f}, {430.f, 0.f, 0.f}, {0.f, 0.f, 200.f}, {.3f, .8f, 1.f}, 100.f, 0.f};
    const float background[]{200 / 255.f, 40 / 255.f, 40 / 255.f, 1.f};
    context.ClearRenderTargetView(rtv.Get(), background);
    const D3D11_VIEWPORT vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    check(renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, {}, {}, {}, {}, &cutout), "draw the wall on its own");
    context.CopyResource(readback.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the wall");
    const auto at = [&](UINT x, UINT y) {
        const auto* p = static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch + x * 4;
        return std::array<int, 3>{p[0], p[1], p[2]};
    };
    if (picture) {
        std::ofstream file(std::string(picture) + ".cutout.ppm", std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        for (UINT y = 0; y < height; ++y) for (UINT x = 0; x < width; ++x) for (const int c : at(x, y)) file.put(static_cast<char>(c));
    }
    const std::array<int, 3> scene{200, 40, 40};
    check(at(20, 270) == scene && at(480, 20) == scene, "nothing is drawn around the wall");
    check(at(320, 270) == scene, "what stands in front of the wall hides it");
    const auto steel = at(640, 300), hole = at(480, 270), edge = at(440, 270);
    check(steel[0] < 90 && steel[0] <= steel[2], "the wall covers what is behind it");
    check(hole[0] > hole[2] + 20, "the car shows through the hole");
    check(edge[2] > steel[2] + 60 && edge[2] > hole[2] + 60, "the hole has a lit edge");
    context.Unmap(readback.Get(), 0);
}

// The Mechanics Lab's finish circle from a car's camera, with a ball standing between the eye and the far side.
void verifyGroundRing(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer,
                      bool reverse, float distance, const char* picture)
{
    constexpr UINT width = 1280, height = 720;
    constexpr float eyeHeight = 230.f, tilt = .14f, ballRadius = 92.75f, ballX = -150.f;
    training::GoalBarrierView view{};
    view.eye = {0.f, -distance, eyeHeight};
    view.forward = {0.f, std::cos(tilt), -std::sin(tilt)};
    view.right = {1.f, 0.f, 0.f};
    view.up = {0.f, std::sin(tilt), std::cos(tilt)};
    view.scaleX = .7f;
    view.scaleY = .7f * static_cast<float>(width) / height;
    const auto deep = [&](float w) { return reverse ? 10.f / w : .999f * (w - 10.f) / w; };

    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
                             D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    std::vector<std::uint32_t> paint(width * height, 0xff483020u);
    std::vector<float> depths(width * height, reverse ? 0.f : 1.f);
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x) {
            const float a = ((x + .5f) / width * 2.f - 1.f) / view.scaleX, b = (1.f - (y + .5f) / height * 2.f) / view.scaleY;
            const float dx = a, dy = view.forward[1] + view.up[1] * b, dz = view.forward[2] + view.up[2] * b;
            auto& at = depths[y * width + x];
            if (dz < 0.f) at = deep(eyeHeight / -dz), paint[y * width + x] = 0xff2c5a34u;
            const float ox = -ballX, oy = -distance, oz = eyeHeight - ballRadius;
            const float qa = dx * dx + dy * dy + dz * dz, qb = ox * dx + oy * dy + oz * dz;
            const float root = qb * qb - qa * (ox * ox + oy * oy + oz * oz - ballRadius * ballRadius);
            if (root > 0.f) at = deep((-qb - std::sqrt(root)) / qa), paint[y * width + x] = 0xff707070u;
        }
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    const D3D11_SUBRESOURCE_DATA painted{paint.data(), width * 4, 0}, measured{depths.data(), width * 4, 0};
    check(device.CreateTexture2D(&desc, &painted, &color), "ground color");
    check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "ground RTV");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device.CreateTexture2D(&desc, nullptr, &readback), "ground readback");
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.CPUAccessFlags = 0;
    check(device.CreateTexture2D(&desc, &measured, &depth), "ground depth");
    check(device.CreateDepthStencilView(depth.Get(), nullptr, &dsv), "ground DSV");

    constexpr float radius = training::rings::presets[0].radius;
    const std::array circle{training::groundRing(0.f, 0.f, radius, .4)};
    const D3D11_VIEWPORT vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    check(renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, circle, {}), "draw the ground ring");
    context.CopyResource(readback.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the ground ring");
    std::vector<std::uint32_t> drawn(width * height);
    for (UINT y = 0; y < height; ++y)
        std::memcpy(&drawn[y * width], static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch, width * 4);
    context.Unmap(readback.Get(), 0);
    if (picture) {
        std::ofstream file(picture, std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        for (const auto p : drawn) {
            const char rgb[]{static_cast<char>(p), static_cast<char>(p >> 8), static_cast<char>(p >> 16)};
            file.write(rgb, 3);
        }
    }
    const auto index = [&](float x, float y, float z) {
        const std::array d{x, y + distance, z - eyeHeight};
        const auto clip = training::clipPoint(view, view.scaleX, view.scaleY, d, reverse, true);
        const auto px = static_cast<UINT>((clip[0] / clip[3] * .5f + .5f) * width);
        const auto py = static_cast<UINT>((.5f - clip[1] / clip[3] * .5f) * height);
        return static_cast<std::size_t>(py) * width + px;
    };
    const auto red = [&](std::size_t i) { return static_cast<int>(drawn[i] & 255); };
    const float rim = radius * .9625f;
    using training::groundRingLift, training::groundRingTop;
    check(red(index(0.f, -rim, groundRingLift)) > 170, "the near rim is bright white");
    const int low = red(index(0.f, -rim, groundRingLift + 9.f)), high = red(index(0.f, -rim, groundRingTop - 4.f));
    check(low > high + 10 && high >= 0x34, "the glow on it fades with height");
    const auto above = index(0.f, -rim, groundRingTop + 12.f);
    check(red(above) < 0x34 + 40, "and ends at its top");
    // The far rim, straight behind the middle of the ball.
    const auto behind = index(ballX * (distance + rim * .93f) / distance, rim * .93f, groundRingLift);
    check(paint[behind] == 0xff707070u ? drawn[behind] == paint[behind] : distance > 1500.f, "the ball covers the circle");
    check(drawn[index(ballX, 0.f, ballRadius)] == 0xff707070u, "nothing glows through the ball");
}

// The target's hinge is on the part of the goal's frame it stands against, and nothing of it reaches far from it.
void verifyTargetHinge()
{
    namespace target = ascend::freestyle::target;
    using ascend::freestyle::goalHalfWidth, ascend::freestyle::goalHeight, ascend::freestyle::goalPlane;
    const float r = target::radius, side = goalHalfWidth - r - target::clear, high = goalHeight - r - target::clear;
    const float low = r * 1.2f + target::clear;
    const auto hinged = [&](float x, float z, float across, float up) {
        const auto found = target::hingeSide({x, goalPlane, z});
        check(found[0] == across && found[1] == up, "the hinge is on the right side of the target");
        for (const auto down : {std::optional<float>{}, std::optional<float>{.05f}, std::optional<float>{2.f}})
            for (const auto& solid : target::model({x, goalPlane, z}, down))
                for (const auto& vertex : solid.triangles)
                    check(std::abs(vertex.at[0] - x) < r * 1.45f && std::abs(vertex.at[2] - z) < r * 1.45f,
                          "no arm reaches from it to the frame");
    };
    hinged(0.f, high, 0.f, 1.f);      // Under the crossbar.
    hinged(side, high, 0.f, 1.f);     // In a top corner the crossbar has it.
    hinged(-side, 300.f, -1.f, 0.f);  // Against a post.
    hinged(side, 300.f, 1.f, 0.f);
    hinged(0.f, low, 0.f, -1.f);      // On the floor.
    hinged(-side, low, 0.f, -1.f);
    hinged(0.f, 475.f, 0.f, 1.f);     // Clear of them all.
}

// Freestyle's target in a goal mouth, with a ball in front of its right side. `behind` looks at it from inside the net.
void verifyTarget(ID3D11Device& device, ID3D11DeviceContext1& context, training::GoalBarrierDx11& renderer, bool reverse,
                  std::optional<float> down, float aside, const char* picture, bool behind = false,
                  std::optional<bool> aimWall = {})
{
    namespace target = ascend::freestyle::target;
    constexpr UINT width = 1280, height = 720;
    const float distance = aimWall ? (*aimWall ? 5450.f : 2500.f) : 1500.f;
    constexpr float ballX = 150.f, ballZ = 475.f; // The ball is over the right side of the target.
    auto place = target::place(.5f);
    if (aimWall && *aimWall) place.y -= training::aim::wallInset + training::aim::wallDepth;
    training::GoalBarrierView view{};
    // Looking straight down the field, or from off to one side with the target still in the middle.
    const float heading = std::atan2(aside, distance);
    view.eye = {-aside, place.y - distance, 321.f};
    view.forward = {std::sin(heading), std::cos(heading), 0.f};
    view.right = {std::cos(heading), -std::sin(heading), 0.f};
    view.up = {0.f, 0.f, 1.f};
    view.scaleX = 1.f;
    view.scaleY = static_cast<float>(width) / height;
    if (behind) {
        view.eye = {aside, place.y + distance * .5f, 321.f};
        view.forward = {-std::sin(std::atan2(aside, distance * .5f)), -std::cos(std::atan2(aside, distance * .5f)), 0.f};
        view.right = {view.forward[1], -view.forward[0], 0.f};
    }
    std::vector<std::uint32_t> paint(width * height, 0xff483020u);
    std::vector<float> depths(width * height, reverse ? 0.f : 1.f);
    const auto spot = [&](float x, float z, float ahead) {
        return std::array{(x / ahead * .5f + .5f) * width, (.5f - (z - 321.f) / ahead * view.scaleY * .5f) * height};
    };
    const auto ball = spot(ballX, ballZ, distance - 300.f);
    const float ballSize = 92.75f / (distance - 300.f) * width * .5f;
    const auto low = spot(-893.f, 0.f, distance), high = spot(893.f, 642.f, distance);
    for (UINT y = 0; y < height; ++y)
        for (UINT x = 0; x < width; ++x) {
            if (x > low[0] && x < high[0] && y < low[1] && y > high[1]) paint[y * width + x] = 0xff2a2420u;
            if (aimWall || std::hypot(x - ball[0], y - ball[1]) > ballSize) continue;
            paint[y * width + x] = 0xff909090u;
            depths[y * width + x] = reverse ? 10.f / (distance - 300.f) : .999f * (distance - 310.f) / (distance - 300.f);
        }
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> color, depth, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    const D3D11_SUBRESOURCE_DATA painted{paint.data(), width * 4, 0}, measured{depths.data(), width * 4, 0};
    check(device.CreateTexture2D(&desc, &painted, &color), "target color");
    check(device.CreateRenderTargetView(color.Get(), nullptr, &rtv), "target RTV");
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device.CreateTexture2D(&desc, nullptr, &readback), "target readback");
    desc.Format = DXGI_FORMAT_D32_FLOAT;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    desc.CPUAccessFlags = 0;
    check(device.CreateTexture2D(&desc, &measured, &depth), "target depth");
    check(device.CreateDepthStencilView(depth.Get(), nullptr, &dsv), "target DSV");
    training::GoalBarrierScene scene{};
    const auto aimInk = aimWall && *aimWall
        ? training::menuPalette(training::defaultAppearance, 3).accent
        : training::menuPalette(training::defaultAppearance, 0, {true, 116, 238, 146}).accent;
    if (aimWall) {
        training::aim::Attempt attempt;
        attempt.plane = place.y;
        const auto world = [&](std::array<float, 3> p) {
            const auto w = training::aim::world({p[0], p[1], p[2]}, attempt.direction);
            return std::array{w.x, w.y, w.z};
        };
        view.eye = world(view.eye);
        view.forward = world(view.forward);
        view.right = world(view.right);
        if (*aimWall) training::appendAimWall(scene, attempt);
        for (int size = 0; size < 3; ++size) {
            const float x = (size - 1) * (*aimWall ? 1030.f : 550.f);
            const float z = *aimWall ? 465.f : size == 0 ? 205.f : 420.f;
            const float radius = training::aim::targetRadius(*aimWall ? 0 : size);
            scene.solids.push_back(training::aim::targetSolid({x, z, radius}, 0.f, attempt.plane, attempt.direction,
                training::aim::practiceCasing, {}, {aimInk.r, aimInk.g, aimInk.b}));
        }
        training::appendAimMissGlow(scene, attempt, *aimWall, .055f);
    } else {
        scene.solids = target::model(place, down, {view.eye[0], view.eye[1], view.eye[2]});
    }
    const D3D11_VIEWPORT vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const bool drew = renderer.drawRings(context, *rtv.Get(), *dsv.Get(), vp, reverse, view, {}, {}, scene.lines, scene.solids);
    check(drew, "draw the target");
    context.CopyResource(readback.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context.Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read the target");
    std::vector<std::uint32_t> drawn(width * height);
    for (UINT y = 0; y < height; ++y)
        std::memcpy(&drawn[y * width], static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch, width * 4);
    context.Unmap(readback.Get(), 0);
    if (picture) {
        std::ofstream file(picture, std::ios::binary);
        file << "P6\n" << width << ' ' << height << "\n255\n";
        for (const auto p : drawn) {
            const char rgb[]{static_cast<char>(p), static_cast<char>(p >> 8), static_cast<char>(p >> 16)};
            file.write(rgb, 3);
        }
    }
    if (aimWall) {
        const auto isGlow = [](std::uint32_t c) { return (c & 255) > 145 && (c >> 8 & 255) < 110; };
        const float widthEdge = *aimWall ? training::aimWallGlowHalfWidth - 20.f : training::goalHalfWidth;
        const float depthEdge = *aimWall ? distance + training::aim::wallDepth - 24.f : distance - 38.f;
        const auto edge = spot(widthEdge, 350.f, depthEdge);
        const std::size_t row = static_cast<std::size_t>(edge[1]);
        const std::size_t col = static_cast<std::size_t>(edge[0]);
        const auto pixel = drawn.begin() + row * width + col;
        check(std::any_of(pixel - 3, pixel + 4, isGlow), "Aim misses illuminate the surface outline");
        const auto matchesMenuColor = [&](float x, float z, int margin = 0) {
            const auto projected = spot(x, z, distance);
            const int px = static_cast<int>(projected[0]), py = static_cast<int>(projected[1]);
            for (int row = py - margin; row <= py + margin; ++row)
                for (int col = px - margin; col <= px + margin; ++col) {
                    const auto pixel = drawn[static_cast<std::size_t>(row) * width + col];
                    const float tolerance = margin ? 40.f : 5.f; // The thin ring can cover only part of a pixel at long range.
                    if (std::abs(static_cast<float>(pixel & 255) - 255.f * aimInk.r) < tolerance
                        && std::abs(static_cast<float>(pixel >> 8 & 255) - 255.f * aimInk.g) < tolerance
                        && std::abs(static_cast<float>(pixel >> 16 & 255) - 255.f * aimInk.b) < tolerance) return true;
                }
            return false;
        };
        const float right = *aimWall ? 1030.f : 550.f, z = *aimWall ? 465.f : 420.f;
        const float diagonal = .72f * .70710678f * training::aim::targetRadius(*aimWall ? 0 : 2);
        check(matchesMenuColor(right, z) && matchesMenuColor(right + diagonal, z + diagonal, 2),
              "Light Ring's center and segments match Menu Color");
        if (*aimWall) {
            const auto middle = spot(300.f, 680.f, distance + training::aim::wallDepth);
            check(drawn[static_cast<std::size_t>(middle[1]) * width + static_cast<std::size_t>(middle[0])] != 0xff483020u,
                  "Aim wall panels fill the region behind the targets");
            check(matchesMenuColor(-right, z), "Wall stays behind targets even out toward its ends");
        }
        return;
    }
    if (behind) {
        if (down) return; // Only a picture.
        // The boards are wood, not the dark hollow of an open drum.
        // Between the straps: beside the hub, level with it.
        const float ahead = distance * .5f;
        const auto row = static_cast<std::size_t>(height * .5f - (place.z - 321.f) / ahead * view.scaleY * .5f * height);
        const auto column = static_cast<std::size_t>(width * .5f + target::radius * .45f / ahead * width * .5f);
        const auto c = drawn[row * width + column];
        check(static_cast<int>(c & 255) > 60 && static_cast<int>(c & 255) > static_cast<int>(c >> 16 & 255), "the back is boards");
        return;
    }
    if (aside != 0.f) return; // Only a picture.
    // Looked at on the side away from the ball, on the painted face.
    const auto at = [&](float share) {
        const auto p = spot(place.x - target::radius * share, place.z, distance);
        const auto c = drawn[static_cast<std::size_t>(p[1]) * width + static_cast<std::size_t>(p[0])];
        return std::array<int, 3>{static_cast<int>(c & 255), static_cast<int>(c >> 8 & 255), static_cast<int>(c >> 16 & 255)};
    };
    const auto isRed = [](const auto& c) { return c[0] > 90 && c[1] < 70 && c[2] < 70; };
    const std::array<int, 3> net{0x20, 0x24, 0x2a};
    if (down) {
        if (*down < 1.f) return; // Only a picture.
        check(at(0.f) == net && at(.5f) == net, "flat on its back it no longer stands in the goal mouth");
        const auto hinge = spot(place.x - target::radius * .5f, place.z + target::radius * target::hingeDrop, distance);
        check(drawn[static_cast<std::size_t>(hinge[1]) * width + static_cast<std::size_t>(hinge[0])] != 0xff2a2420u,
              "and lies on its hinge");
        return;
    }
    check(at(1.5f) == net, "nothing is drawn beside the target");
    check(at(.5f)[1] > 130 && at(.5f)[2] > 110, "the middle ring is white");
    check(isRed(at(.75f)) && isRed(at(.15f)), "the outer ring and the middle are red");
    const auto rim = at(.93f);
    check(rim != net && !isRed(rim) && std::abs(rim[0] - rim[2]) < 60, "a metal rim goes round it");
    const auto covered = spot(place.x + target::radius * .8f, place.z, distance);
    check(drawn[static_cast<std::size_t>(covered[1]) * width + static_cast<std::size_t>(covered[0])] == 0xff909090u, "the ball covers the target");
}
} // namespace

int main(int argc, char** argv)
{
    try {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               &device, nullptr, &context), "create WARP device");
        ComPtr<ID3D11DeviceContext1> immediate;
        check(context.As(&immediate), "get DX11.1 context");
        training::GoalBarrierDx11 renderer;
        verifyRings(*device.Get(), *immediate.Get(), renderer, 640, 360, false, nullptr);
        verifyRings(*device.Get(), *immediate.Get(), renderer, 1280, 720, true, argc > 1 ? argv[1] : nullptr);
        verifyGroundRing(*device.Get(), *immediate.Get(), renderer, false, 1000.f, argc > 2 ? argv[2] : nullptr);
        verifyGroundRing(*device.Get(), *immediate.Get(), renderer, true, 2200.f, argc > 3 ? argv[3] : nullptr);
        verifyGhost(*device.Get(), *immediate.Get(), renderer, false, argc > 4 ? argv[4] : nullptr);
        verifyGhost(*device.Get(), *immediate.Get(), renderer, true, nullptr);
        verifyCutout(*device.Get(), *immediate.Get(), renderer, false, argc > 4 ? argv[4] : nullptr);
        verifyCutout(*device.Get(), *immediate.Get(), renderer, true, nullptr);
        verifyTargetHinge();
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, {}, 0.f, argc > 14 ? argv[14] : nullptr, false, false);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, {}, 0.f, argc > 15 ? argv[15] : nullptr, false, true);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, {}, 0.f, argc > 5 ? argv[5] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, true, {}, 0.f, nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, true, {}, 900.f, argc > 6 ? argv[6] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, .04f, 0.f, argc > 7 ? argv[7] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, true, .09f, 0.f, argc > 8 ? argv[8] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, .21f, 0.f, argc > 9 ? argv[9] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, 2.f, 0.f, argc > 13 ? argv[13] : nullptr);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, {}, 0.f, argc > 10 ? argv[10] : nullptr, true);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, true, {}, 350.f, argc > 11 ? argv[11] : nullptr, true);
        verifyTarget(*device.Get(), *immediate.Get(), renderer, false, .09f, 250.f, argc > 12 ? argv[12] : nullptr, true);
        verify(*device.Get(), *immediate.Get(), renderer, 96, false);
        verify(*device.Get(), *immediate.Get(), renderer, 128, true);

        ComPtr<ID3D11Device> singleDev;
        ComPtr<ID3D11DeviceContext> singleCtx;
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED,
                                nullptr, 0, D3D11_SDK_VERSION, &singleDev, nullptr, &singleCtx),
              "create single-threaded WARP device");
        ComPtr<ID3D11DeviceContext1> singleImmediate;
        check(singleCtx.As(&singleImmediate), "get single-threaded DX11.1 context");
        verify(*singleDev.Get(), *singleImmediate.Get(), renderer, 64, false);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
