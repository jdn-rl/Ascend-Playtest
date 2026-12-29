// Pictures of a play as the review page draws it, from a real replay. Run by hand.
//   clip_sheet <replay> <player or -> <seconds into the replay> <out folder> [frames per second]
#include "ReviewClip.h"

#include "imgui_impl_dx11.h"

#include <chrono>
#include <cstdio>
#include <d3d11.h>
#include <iostream>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using namespace ascend;

int main(int argc, char** argv)
{
    if (argc < 5) return 1;
    std::ifstream in(argv[1], std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    replays::Replay about;
    const auto header = replays::headerBytes(bytes);
    if (!header || !replays::parseHeader(std::string_view{bytes}.substr(8, header), about)) return std::cout << "header\n", 1;
    const auto track = replays::readTrack(bytes, about.goals);
    if (track.players.empty()) return std::cout << "unreadable\n", 1;
    const std::string who = argv[2][0] == '-' ? track.players.front().name : argv[2];
    const review::Clip clip(track, track.offset(0, std::strtof(argv[3], nullptr)), who);
    std::cout << who << ' ' << clip.length << " s, moment " << clip.moment << ", cars " << clip.cars.size() << '\n';

    constexpr UINT width = 960, height = 540;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
    D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> target, copy;
    ComPtr<ID3D11RenderTargetView> shown;
    device->CreateTexture2D(&desc, nullptr, &target);
    device->CreateRenderTargetView(target.Get(), nullptr, &shown);
    desc.Usage = D3D11_USAGE_STAGING, desc.BindFlags = 0, desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&desc, nullptr, &copy);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = {width, height};
    ImGui::GetIO().Fonts->AddFontFromFileTTF("assets/BarlowSemiCondensed-SemiBold.ttf", 24.f);
    ImGui_ImplDX11_Init(device.Get(), context.Get());
    const float fps = argc > 5 ? std::strtof(argv[5], nullptr) : 1.f;
    std::ofstream raw(std::filesystem::path(argv[4]) / "frames.rgb", std::ios::binary);
    double worst = 0.;
    for (float t = 0.f; t < clip.length; t += 1.f / fps) {
        ImGui::GetIO().DeltaTime = 1.f / 30.f;
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        const auto began = std::chrono::steady_clock::now();
        clip.draw(*ImGui::GetBackgroundDrawList(), {0.f, 0.f}, {width, height}, t, {.09f, .10f, .12f, 1.f}, {.98f, .80f, .25f, 1.f});
        worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
        ImGui::Render();
        const float black[4]{0, 0, 0, 1};
        context->OMSetRenderTargets(1, shown.GetAddressOf(), nullptr);
        context->ClearRenderTargetView(shown.Get(), black);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        context->CopyResource(copy.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE pixels{};
        if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &pixels))) return 1;
        for (UINT y = 0; y < height; ++y)
            for (UINT x = 0; x < width; ++x) raw.write(static_cast<const char*>(pixels.pData) + y * pixels.RowPitch + x * 4, 3);
        context->Unmap(copy.Get(), 0);
    }
    std::cout << "worst draw " << worst << " ms\n";
}
