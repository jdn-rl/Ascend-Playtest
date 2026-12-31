#include "AscendTraining.h"
#include "LauncherLink.h"
#include "ScoreGlyphs.h"
#include "ReplayFixtures.h"
#include "ReviewDesk.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <Windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <map>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3d11.lib")

// Test-only stubs for plugin lifecycle methods defined in AscendTraining.cpp.
void AscendTraining::onLoad() {}
void AscendTraining::onUnload() {}
void AscendTraining::SaveBenchmarks() {}
void AscendTraining::LoadLabProgress() {}
std::filesystem::path replayFolderForReview, replayPlayedForReview;
float replayTimeForReview = -1.f;
std::filesystem::path AscendTraining::TagameFolder() { return replayFolderForReview; }
std::string replayPlayerForReview;
void AscendTraining::PlayReplayFile(const std::filesystem::path& file, float seconds, std::string player)
{
    replayPlayerForReview = std::move(player);
    replayPlayedForReview = file;
    replayTimeForReview = seconds;
}

namespace {
// Stand-ins for BakkesMod images: the plugin only asks an ImageWrapper for its path
// and then uploads the PNG itself, so the harness can load the shipped artwork.
std::unordered_map<const void*, std::wstring>& imagePaths()
{
    static std::unordered_map<const void*, std::wstring> paths;
    return paths;
}
void __cdecl stubNoop() {}
// ImageWrapper::GetPathW is a member returning a class: `this` arrives first and the
// return slot second.
std::wstring* __cdecl stubGetPathW(const void* self, std::wstring* result)
{
    const auto found = imagePaths().find(self);
    return ::new (result) std::wstring(found == imagePaths().end() ? std::wstring{} : found->second);
}
}
extern "C" {
void* uiStubNoopPtr = reinterpret_cast<void*>(&stubNoop);
void* uiStubGetPathWPtr = reinterpret_cast<void*>(&stubGetPathW);
}
#pragma comment(linker, "/alternatename:__imp_??1ImageWrapper@@QEAA@XZ=uiStubNoopPtr")
#pragma comment(linker, "/alternatename:__imp_?executeCommand@CVarManagerWrapper@@QEAAXV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@_N@Z=uiStubNoopPtr")
#pragma comment(linker, "/alternatename:__imp_?GetPathW@ImageWrapper@@QEAA?AV?$basic_string@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@std@@XZ=uiStubGetPathWPtr")

namespace {

bool check(bool cond, const char* msg)
{
    if (!cond) {
        std::cerr << "UI Review Check FAILED: " << msg << '\n';
        return false;
    }
    return true;
}

struct SoftwareTexture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

struct HarnessDevice {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    std::map<ImTextureID, SoftwareTexture> textures;

    bool create()
    {
        return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, &device, nullptr, &context));
    }

    // Every texture id the menu draws with is a shader resource view, as in game.
    const SoftwareTexture* read(ImTextureID id)
    {
        if (!id) return nullptr;
        // A freed view's address can be reused by a new one, so each read view is tagged and an untagged view is read again.
        constexpr GUID readSlot{0x1b7e4c2a, 0x5d3f, 0x4a61, {0x8e, 0x22, 0x90, 0x4c, 0x6b, 0x13, 0xa7, 0x5e}};
        auto* view = static_cast<ID3D11ShaderResourceView*>(id);
        std::uint32_t tag = 0;
        UINT tagSize = sizeof(tag);
        const bool tagged = SUCCEEDED(view->GetPrivateData(readSlot, &tagSize, &tag)) && tag == 0xA5CE11D;
        if (const auto found = textures.find(id); found != textures.end()) {
            if (tagged) return &found->second;
            textures.erase(found);
        }
        tag = 0xA5CE11D;
        view->SetPrivateData(readSlot, sizeof(tag), &tag);
        Microsoft::WRL::ComPtr<ID3D11Resource> resource;
        static_cast<ID3D11ShaderResourceView*>(id)->GetResource(&resource);
        Microsoft::WRL::ComPtr<ID3D11Texture2D> source, staging;
        if (FAILED(resource.As(&source))) return nullptr;
        D3D11_TEXTURE2D_DESC desc{};
        source->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) return nullptr;
        context->CopyResource(staging.Get(), source.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return nullptr;
        SoftwareTexture texture{static_cast<int>(desc.Width), static_cast<int>(desc.Height), {}};
        texture.rgba.resize(static_cast<std::size_t>(desc.Width) * desc.Height * 4);
        for (UINT y = 0; y < desc.Height; ++y)
            std::copy_n(static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                        desc.Width * 4, texture.rgba.begin() + static_cast<std::size_t>(y) * desc.Width * 4);
        if (desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM)
            for (std::size_t i = 0; i < texture.rgba.size(); i += 4) std::swap(texture.rgba[i], texture.rgba[i + 2]);
        context->Unmap(staging.Get(), 0);
        return &textures.emplace(id, std::move(texture)).first->second;
    }
};

HarnessDevice harnessDevice;

void rasterizeImGui(const ImDrawData* drawData, int width, int height, std::vector<std::uint8_t>& outRgba)
{
    outRgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
    for (int i = 0; i < width * height; ++i) {
        outRgba[i * 4 + 0] = 28; // B
        outRgba[i * 4 + 1] = 20; // G
        outRgba[i * 4 + 2] = 16; // R
        outRgba[i * 4 + 3] = 255;
    }
    if (!drawData) return;

    // Bilinear, clamped, straight alpha: the same sampling the game's backend uses.
    const auto sample = [](const SoftwareTexture& tex, float u, float v) {
        const float x = u * tex.width - .5f, y = v * tex.height - .5f;
        const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
        const float fx = x - x0, fy = y - y0;
        std::array<float, 4> out{};
        for (int corner = 0; corner < 4; ++corner) {
            const int cx = std::clamp(x0 + (corner & 1), 0, tex.width - 1);
            const int cy = std::clamp(y0 + (corner >> 1), 0, tex.height - 1);
            const float weight = ((corner & 1) ? fx : 1.f - fx) * ((corner >> 1) ? fy : 1.f - fy);
            const auto* texel = &tex.rgba[(static_cast<std::size_t>(cy) * tex.width + cx) * 4];
            for (int channel = 0; channel < 4; ++channel) out[channel] += texel[channel] * weight / 255.f;
        }
        return out;
    };

    for (int n = 0; n < drawData->CmdListsCount; ++n) {
        const ImDrawList* cmdList = drawData->CmdLists[n];
        const ImDrawVert* vtx = cmdList->VtxBuffer.Data;
        const ImDrawIdx* idx = cmdList->IdxBuffer.Data;
        for (int cmdi = 0; cmdi < cmdList->CmdBuffer.Size; ++cmdi) {
            const ImDrawCmd& cmd = cmdList->CmdBuffer[cmdi];
            const int clipX0 = std::max(0, static_cast<int>(std::floor(cmd.ClipRect.x)));
            const int clipY0 = std::max(0, static_cast<int>(std::floor(cmd.ClipRect.y)));
            const int clipX1 = std::min(width, static_cast<int>(std::ceil(cmd.ClipRect.z)));
            const int clipY1 = std::min(height, static_cast<int>(std::ceil(cmd.ClipRect.w)));
            if (cmd.UserCallback || clipX1 <= clipX0 || clipY1 <= clipY0) {
                idx += cmd.ElemCount; // Skipped commands still own their indices.
                continue;
            }

            const SoftwareTexture* texture = harnessDevice.read(cmd.TextureId);
            for (unsigned int ei = 0; ei + 2 < cmd.ElemCount; ei += 3) {
                const ImDrawVert a = vtx[idx[ei + 0]];
                ImDrawVert b = vtx[idx[ei + 1]];
                ImDrawVert c = vtx[idx[ei + 2]];

                const float minXf = std::min({a.pos.x, b.pos.x, c.pos.x});
                const float maxXf = std::max({a.pos.x, b.pos.x, c.pos.x});
                const float minYf = std::min({a.pos.y, b.pos.y, c.pos.y});
                const float maxYf = std::max({a.pos.y, b.pos.y, c.pos.y});
                const int x0 = std::max(clipX0, static_cast<int>(std::floor(minXf)));
                const int x1 = std::min(clipX1, static_cast<int>(std::ceil(maxXf)));
                const int y0 = std::max(clipY0, static_cast<int>(std::floor(minYf)));
                const int y1 = std::min(clipY1, static_cast<int>(std::ceil(maxYf)));
                if (x1 <= x0 || y1 <= y0) continue;

                float area = (b.pos.x - a.pos.x) * (c.pos.y - a.pos.y)
                           - (b.pos.y - a.pos.y) * (c.pos.x - a.pos.x);
                if (std::abs(area) < 1e-4f) continue;
                if (area < 0.f) { std::swap(b, c); area = -area; }
                const float invArea = 1.f / area;
                // Direct3D's top-left rule: a pixel on a shared edge belongs to one triangle,
                // so translucent fills do not double up along their seams.
                const auto owns = [](ImVec2 from, ImVec2 to) {
                    return to.y < from.y || (to.y == from.y && to.x > from.x);
                };
                const bool edge0 = owns(b.pos, c.pos), edge1 = owns(c.pos, a.pos), edge2 = owns(a.pos, b.pos);

                auto unpack = [](ImU32 col) {
                    return std::array<float, 4>{
                        static_cast<float>((col >> IM_COL32_R_SHIFT) & 0xFF),
                        static_cast<float>((col >> IM_COL32_G_SHIFT) & 0xFF),
                        static_cast<float>((col >> IM_COL32_B_SHIFT) & 0xFF),
                        static_cast<float>((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f
                    };
                };
                const auto ca = unpack(a.col);
                const auto cb = unpack(b.col);
                const auto cc = unpack(c.col);

                for (int py = y0; py < y1; ++py) {
                    const float fy = py + 0.5f;
                    for (int px = x0; px < x1; ++px) {
                        const float fx = px + 0.5f;
                        const float e0 = (b.pos.x - fx) * (c.pos.y - fy) - (b.pos.y - fy) * (c.pos.x - fx);
                        const float e1 = (c.pos.x - fx) * (a.pos.y - fy) - (c.pos.y - fy) * (a.pos.x - fx);
                        const float e2 = (a.pos.x - fx) * (b.pos.y - fy) - (a.pos.y - fy) * (b.pos.x - fx);
                        if (e0 < 0.f || (e0 == 0.f && !edge0) || e1 < 0.f || (e1 == 0.f && !edge1)
                            || e2 < 0.f || (e2 == 0.f && !edge2)) continue;
                        const float w0 = e0 * invArea, w1 = e1 * invArea, w2 = e2 * invArea;

                        const float u = w0 * a.uv.x + w1 * b.uv.x + w2 * c.uv.x;
                        const float v = w0 * a.uv.y + w1 * b.uv.y + w2 * c.uv.y;
                        const auto texel = texture ? sample(*texture, u, v) : std::array<float, 4>{1.f, 1.f, 1.f, 1.f};
                        const float alpha = std::clamp((w0 * ca[3] + w1 * cb[3] + w2 * cc[3]) * texel[3], 0.f, 1.f);
                        if (alpha <= 0.004f) continue;

                        const float sr = (w0 * ca[0] + w1 * cb[0] + w2 * cc[0]) * texel[0];
                        const float sg = (w0 * ca[1] + w1 * cb[1] + w2 * cc[1]) * texel[1];
                        const float sb = (w0 * ca[2] + w1 * cb[2] + w2 * cc[2]) * texel[2];
                        std::uint8_t* dst = &outRgba[(static_cast<std::size_t>(py) * width + px) * 4];
                        const float inv = 1.f - alpha;
                        dst[0] = static_cast<std::uint8_t>(std::clamp(sb * alpha + dst[0] * inv, 0.f, 255.f));
                        dst[1] = static_cast<std::uint8_t>(std::clamp(sg * alpha + dst[1] * inv, 0.f, 255.f));
                        dst[2] = static_cast<std::uint8_t>(std::clamp(sr * alpha + dst[2] * inv, 0.f, 255.f));
                        dst[3] = 255;
                    }
                }
            }
            idx += cmd.ElemCount;
        }
    }
}

bool savePng(const std::filesystem::path& path, int width, int height, const std::vector<std::uint8_t>& rgba)
{
    Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateStream(&stream))
        || FAILED(stream->InitializeFromFilename(path.wstring().c_str(), GENERIC_WRITE))
        || FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
        || FAILED(encoder->CreateNewFrame(&frame, nullptr))
        || FAILED(frame->Initialize(nullptr))
        || FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
        return false;
    }
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;
    const UINT stride = static_cast<UINT>(width) * 4;
    return SUCCEEDED(frame->WritePixels(static_cast<UINT>(height), stride, static_cast<UINT>(rgba.size()),
                                         const_cast<BYTE*>(rgba.data())))
        && SUCCEEDED(frame->Commit())
        && SUCCEEDED(encoder->Commit());
}

} // namespace

struct UiReviewRunner {
    // Mirrors the icon loading in AscendTraining::onLoad.
    static void loadArtwork(AscendTraining& plugin, const std::filesystem::path& assets)
    {
        const auto image = [&](const std::filesystem::path& name) -> std::unique_ptr<ImageWrapper> {
            const auto path = assets / name;
            if (!std::filesystem::is_regular_file(path)) return {};
            void* memory = ::operator new(sizeof(ImageWrapper));
            imagePaths()[memory] = path.wstring();
            return std::unique_ptr<ImageWrapper>(static_cast<ImageWrapper*>(memory));
        };
        plugin.strikerIcon_ = image("PowerShotsStriker.png");
        plugin.doubleIcon_ = image("DoubleTaps.png");
        plugin.aerialIcon_ = image("AerialShots.png");
        plugin.groundGameIcon_ = image("GroundGame.png");
        plugin.offenceIcon_ = image("BetterTrainingOffence.png");
        plugin.freeplayIcon_ = image("Freeplay.png");
        plugin.warmupIcon_ = image("BetterTrainingWarmup.png");
        plugin.trainingIcon_ = image("AscendAccent.png");
        plugin.customTrainingIcon_ = image("BetterTrainingCustomTraining.png");
        plugin.settingsIcon_ = image("BetterTrainingSettings.png");
        plugin.statsIcon_ = image("BetterTrainingStats.png");
        plugin.clockIcon_ = image("AscendClock.png");
        plugin.historyIcon_ = image("AscendHistory.png");
        plugin.infoIcon_ = image("AscendInfo.png");
        plugin.labIcon_ = image("BetterTrainingLab.png");
        plugin.ringsIcon_ = image("Rings.png");
        plugin.freestyleIcon_ = image("Freestyle.png");
        plugin.workshopIcon_ = image("Workshop.png");
        plugin.trashIcon_ = image("AscendTrash.png");
        plugin.scoreFont_ = image(training::score::atlas::filename);
        constexpr std::array faces{"Sensei/SenseiNeutral.png", "Sensei/SenseiHappy.png", "Sensei/SenseiFix.png"};
        for (std::size_t i = 0; i < faces.size(); ++i) plugin.senseiFaces_[i] = image(faces[i]);
        plugin.benchmarkIcon_ = image("BetterTrainingBenchmark.png");
        plugin.keyboardIcon_ = image("BetterTrainingKeyboard.png");
        plugin.promptControllerIcon_ = image("AscendController.png");
        plugin.promptKeyboardIcon_ = image("AscendKeyboard.png");
        plugin.mouseIcon_ = image("BetterTrainingMouse.png");
        plugin.trophyIcon_ = image("BetterTrainingTrophy.png");
        plugin.stickIcons_ = {image("BetterTrainingLeftStick.png"), image("BetterTrainingRightStick.png")};
        constexpr std::array playStation{"", "playstation4_button_share.png", "playstation4_button_options.png",
            "playstation_button_l3.png", "playstation_button_r3.png", "dpad_up.png", "dpad_down.png",
            "dpad_left.png", "dpad_right.png", "playstation_trigger_l1.png", "playstation_trigger_r1.png",
            "playstation_button_color_cross.png", "playstation_button_color_circle.png",
            "playstation_button_color_square.png", "playstation_button_color_triangle.png",
            "playstation_trigger_l2.png", "playstation_trigger_r2.png"};
        for (std::size_t i = 1; i < playStation.size(); ++i)
            plugin.playStationIcons_[i] = image(std::filesystem::path(i >= 5 && i <= 8 ? "ControllerDpad"
                                                                      : "KenneyPlayStation") / playStation[i]);
        constexpr std::array ranks{"Bronze3.png", "Platinum3.png", "Diamond3.png", "Champion3.png",
            "Grandchampion3.png", "Gold3.png", "SupersonicLegend.png"};
        for (std::size_t i = 0; i < ranks.size(); ++i)
            plugin.rankIcons_[i] = image(std::filesystem::path("BetterTrainingRanks") / ranks[i]);
        for (std::size_t i = 0; i < plugin.tierIcons_.size(); ++i)
            plugin.tierIcons_[i] = image(std::filesystem::path("BetterTrainingRanks") / training::rankTierFile(static_cast<int>(i) + 1));
    }

    static int run(const std::filesystem::path& outDir)
    {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::filesystem::create_directories(outDir);

        constexpr int W = 1280;
        constexpr int H = 720;
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(W), static_cast<float>(H));
        io.DeltaTime = 1.f / 60.f;
        io.IniFilename = nullptr;

        wchar_t winDir[MAX_PATH]{};
        GetWindowsDirectoryW(winDir, MAX_PATH);
        const auto fontPath = std::filesystem::path(winDir) / "Fonts" / "seguisb.ttf";
        if (std::filesystem::is_regular_file(fontPath)) {
            io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), 15.f);
        } else {
            io.Fonts->AddFontDefault();
        }
        // A WARP device backs the font atlas, so the menu finds a device and uploads the
        // real PNG artwork exactly as it does in game.
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> fontView;
        {
            unsigned char* pixels = nullptr;
            int width = 0, height = 0;
            io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
            if (!check(harnessDevice.create() && pixels, "Create the harness Direct3D device.")) return 1;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width;
            desc.Height = height;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const D3D11_SUBRESOURCE_DATA data{pixels, static_cast<UINT>(width) * 4, 0};
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (!check(SUCCEEDED(harnessDevice.device->CreateTexture2D(&desc, &data, &texture))
                       && SUCCEEDED(harnessDevice.device->CreateShaderResourceView(texture.Get(), nullptr, &fontView)),
                       "Upload the harness font atlas.")) return 1;
            io.Fonts->SetTexID(fontView.Get());
        }

        const auto assets = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
        AscendTraining plugin;
        plugin.menuFontDir_ = assets;
        loadArtwork(plugin, assets);
        {
            std::ifstream aerials(assets / "AerialShots.txt");
            std::ifstream doubles(assets / "DoubleTapShots.txt");
            std::ifstream shooting(assets / "AscendTraining-packs-066.txt");
            plugin.aerialCatalog_ = training::loadPackCatalog(aerials, false, true);
            plugin.doubleTapCatalog_ = training::loadPackCatalog(doubles, false, true);
            plugin.catalog_ = training::loadPackCatalog(shooting);
            if (!check(plugin.aerialCatalog_ && plugin.doubleTapCatalog_ && plugin.catalog_, "Load the shot pools.")) return 1;
            training::benchmark::setPowerPool(*plugin.catalog_);
            training::benchmark::setAerialPool(*plugin.aerialCatalog_);
            training::benchmark::setDoubleTapPool(*plugin.doubleTapCatalog_);
        }
        plugin.menuOpen_ = true;
        plugin.menuInputSuppressed_ = false;
        plugin.settings_.menuAnimations = false; // Layout captures show settled states. Motion is exercised below.
        plugin.settings_.difficulty = training::Difficulty::medium;
        plugin.settings_.movingBarrier = training::MovingBarrierMode::realisticKeeper;
        plugin.settings_.unlimitedBoost.fill(false);
        plugin.settings_.realisticBoost.fill(true);
        plugin.settings_.favorites = 0b00001001;
        plugin.view_.dailyStreak = 4;
        plugin.view_.trainingStreak = 4;
        plugin.view_.trainingStreakBest = 9;
        plugin.view_.trainingStreakToday = 190.;
        plugin.view_.dailyBestStreak = 7;
        plugin.view_.detectedRankTier = 14;
        plugin.view_.dailyPlanKinds = {0, 1, 2, 3, 4};
        plugin.view_.canFlag = true;
        plugin.view_.activeModeLabel = "Striker";
        plugin.view_.activeTierLabel = "Intermediate";
        plugin.view_.activeShotNumber = 4;
        plugin.view_.activePackCode = "DEMO-1234-5678-9012";
        plugin.view_.activeSourceRound = 4;
        plugin.view_.heatmapHits = std::make_shared<const std::vector<training::GoalHitPoint>>(
            std::initializer_list<training::GoalHitPoint>{
                {-0.3f, 0.4f, true, 0, 0, 1},
                {0.4f, 0.5f, false, 0, 0, 1},
                {-1.18f, 0.72f, false, 0, 0, 1},
                {0.25f, 1.25f, false, 0, 0, 1},
            });
        plugin.view_.bestStreak[0][1] = 11;
        plugin.view_.bestTime[0][1] = 42.18;
        plugin.view_.bestTimeAttack[0][1] = 9;
        plugin.view_.bestSurvival[0][1] = 14;
        plugin.view_.timedBestGoals[0][0] = 18;

        bool ok = true;
        auto renderFrames = [&](int count, float scrollY = -1.f) {
            for (int f = 0; f < count; ++f) {
                ImGui::NewFrame();
                plugin.Render();
                if (scrollY >= 0.f) {
                    auto* g = ImGui::GetCurrentContext();
                    for (int wi = 0; wi < g->Windows.Size; ++wi) {
                        ImGuiWindow* w = g->Windows[wi];
                        if ((w->Flags & ImGuiWindowFlags_ChildWindow) && std::string_view(w->Name).find("##menu_content") != std::string_view::npos) {
                            w->Scroll.y = std::min(scrollY, w->ScrollMax.y);
                        }
                    }
                }
                ImGui::EndFrame();
                ImGui::Render();
            }
        };
        const auto click = [&](ImVec2 position) {
            io.MousePos = position;
            io.MouseDown[0] = true;
            renderFrames(1);
            io.MouseDown[0] = false;
            renderFrames(2);
        };

        auto dumpShot = [&](const char* filename) {
            std::vector<std::uint8_t> img;
            rasterizeImGui(ImGui::GetDrawData(), W, H, img);
            ok &= check(savePng(outDir / filename, W, H, img), "Failed to save UI review PNG.");
        };

        const auto windowNamed = [](std::string_view part) -> ImGuiWindow* {
            for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                if (w->Active && std::string_view(w->Name).find(part) != std::string_view::npos) return w;
            return nullptr;
        };
        const auto itemWith = [&](ImGuiID id) -> const training::MenuItem* {
            for (const auto& item : plugin.menuFocus_.items)
                if (item.id == id) return &item;
            return nullptr;
        };
        // An id under PushID(index).
        const auto inScope = [](const char* label, int index, ImGuiID seed) {
            return ImHashStr(label, 0, ImHashData(&index, sizeof(index), seed));
        };
        const auto middleOf = [](const training::MenuItem& item) {
            return ImVec2{(item.left + item.right) * .5f, (item.top + item.bottom) * .5f};
        };

        // 1. Home
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        plugin.view_.summaryReady = false;
        renderFrames(3);
        const ImGuiWindow* mainWin = ImGui::FindWindowByName("Ascend###rl_power_shots_v4");
        ok &= check(mainWin && mainWin->Active, "Main menu window did not render.");
        ok &= check(mainWin && (mainWin->Flags & ImGuiWindowFlags_NoMove), "The main menu cannot be dragged.");
        const float mainW = mainWin ? mainWin->Size.x : 920.f;
        const float mainH = mainWin ? mainWin->Size.y : 720.f;
        ok &= check(mainWin && mainWin->Pos.x >= 0 && mainWin->Pos.y >= 0
                    && mainWin->Pos.x + mainWin->Size.x <= W + 1.f
                    && mainWin->Pos.y + mainWin->Size.y <= H + 1.f,
                    "Main menu overflows viewport.");
        if (std::getenv("ASCEND_UI_REPLAYS")) {
#include "ReplayReview.inl"
            return ok ? 0 : 1;
        }
#if !BT_PLAYTEST_BUILD
        if (std::getenv("ASCEND_UI_AIM")) {
            dumpShot("01_home.png");
#include "AimReview.inl"
            return ok ? 0 : 1;
        }
#endif
        // While working on the Workshop page, its scenes alone.
        if (std::getenv("ASCEND_UI_WORKSHOP")) {
#include "WorkshopReview.inl"
            return ok ? 0 : 1;
        }
        ImGui::SetWindowSize("Ascend###rl_power_shots_v4", {400.f, 350.f}, ImGuiCond_Always);
        renderFrames(1);
        ok &= check(mainWin && (mainWin->Flags & ImGuiWindowFlags_NoResize) != 0
                    && mainWin->Size.x == mainW && mainWin->Size.y == mainH,
                    "Main menu did not retain its fixed size.");
        dumpShot("01_home.png");
        plugin.view_.launcherFound = true;
        renderFrames(2);
        dumpShot("40_play_online.png");
        const float devShift = training::developerFeaturesEnabled() ? 0.f : -122.f;
        click({370.f + devShift, 662.f});
        ok &= check(!plugin.playOnlineRequested_, "A click on Play Online never restarts the game.");
        dumpShot("41_play_online_tap.png");
        const int holdFrames = static_cast<int>(1. / io.DeltaTime);
        io.MouseDown[0] = true;
        renderFrames(holdFrames / 2);
        dumpShot("42_play_online_holding.png");
        ok &= check(!plugin.playOnlineRequested_, "Half a hold isn't enough.");
        renderFrames(holdFrames);
        ok &= check(plugin.playOnlineRequested_.exchange(false), "Holding Play Online hands over to Ascend Launcher.");
        dumpShot("43_play_online_opening.png");
        renderFrames(3 * holdFrames);
        ok &= check(!plugin.playOnlineRequested_, "One hold asks once.");
        io.MouseDown[0] = false;
        renderFrames(8 * holdFrames);
        dumpShot("44_play_online_no_answer.png");
        plugin.padButtonsHeld_ = XINPUT_GAMEPAD_BACK;
        plugin.menuUsingController_ = plugin.playStationGlyphs_ = true;
        renderFrames(holdFrames / 2);
        dumpShot("45_play_online_share.png");
        ok &= check(std::ranges::none_of(plugin.menuFocus_.items, [&](const training::MenuItem& item) {
            return item.top > 640.f && item.left > 300.f + devShift && item.right < 510.f + devShift;
        }), "The D-pad has no Play Online to land on.");
        renderFrames(holdFrames / 2 + 4);
        ok &= check(plugin.playOnlineRequested_.exchange(false), "Holding Share does the same.");
        plugin.padButtonsHeld_ = 0;
        plugin.menuUsingController_ = plugin.playStationGlyphs_ = false;
        renderFrames(2);
        ok &= check(ascend::launcher::newer("0.6.38", "0.6.37") && ascend::launcher::newer("0.10.0", "0.9.9")
            && !ascend::launcher::newer("0.6.37", "0.6.37") && !ascend::launcher::newer("0.6.36", "0.6.37")
            && !ascend::launcher::newer("", "0.6.37") && !ascend::launcher::newer("soon", "0.6.37"), "Only a newer version is an update.");
        plugin.view_.updateVersion = "0.6.99";
        renderFrames(2);
        dumpShot("60_update.png");
        click({500.f + devShift, 662.f});
        ok &= check(!plugin.updateRequested_ && plugin.updatePress_.asked > 0, "One press on Update only asks.");
        dumpShot("61_update_ask.png");
        click({500.f + devShift, 662.f});
        ok &= check(plugin.updateRequested_.exchange(false), "A second press updates.");
        renderFrames(2);
        dumpShot("62_update_sent.png");
        click({500.f + devShift, 662.f});
        ok &= check(!plugin.updateRequested_, "It asks the launcher once.");
        plugin.view_.updateVersion.clear();
        plugin.view_.launcherFound = false;
        renderFrames(2);
        click({60.f, 300.f});
        ok &= check(!plugin.pending_ && plugin.resetArenaScroll_.exchange(false), "A click outside closes the menu.");
        plugin.view_.freePlayPaused = true;
        renderFrames(2);
        click({60.f, 300.f});
        ok &= check(plugin.pending_ == AscendTraining::Action::resume, "A click outside resumes paused training.");
        plugin.pending_.reset();
        plugin.resetArenaScroll_ = false;
        plugin.view_.freePlayPaused = false;
        renderFrames(2);
        if (!training::sharableMode()) {
            click(training::board::enabled ? ImVec2{990.f, 360.f} : ImVec2{419.f, 225.f});
            ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::benchmark, "Open benchmark from its home card.");
            renderFrames(3);
            dumpShot("benchmark.png");
#include "BenchmarkReview.inl"
#include "ProgressReview.inl"
            plugin.menuPage_ = AscendTraining::MenuPage::home;
            renderFrames(3);
            click(training::board::enabled ? ImVec2{290.f, 540.f} : ImVec2{845.f, 225.f});
            ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::lab, "Open lab from its home card.");
        } else {
            plugin.menuPage_ = AscendTraining::MenuPage::home;
            renderFrames(3);
            click(training::board::enabled ? ImVec2{730.f, 360.f} : ImVec2{845.f, 225.f});
            ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::lab, "Open lab from its home card.");
        }
        renderFrames(3);
#include "MechanicsLabReview.inl"

        click(training::board::enabled ? ImVec2{718.f, 61.f} : ImVec2{594.f, 124.f});
        ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::stats, "Open stats from the navigation bar.");
        renderFrames(3);
        dumpShot("training_time.png");
        io.MousePos = {-100.f, -100.f};

        // 2. Striker (Unlimited, Active Defense On)
        plugin.menuPage_ = AscendTraining::MenuPage::shooting;
        plugin.settings_.exercise = training::Exercise::striker;
        plugin.settings_.tier = 0;
        renderFrames(3);
        dumpShot("02_striker.png");

        // The visible preview must change over time for each moving mode.
        const auto previewMotion = [&](training::MovingBarrierMode mode) {
            plugin.settings_.movingBarrier = mode;
            renderFrames(3);
            std::vector<std::uint8_t> before, after;
            rasterizeImGui(ImGui::GetDrawData(), W, H, before);
            renderFrames(45);
            rasterizeImGui(ImGui::GetDrawData(), W, H, after);
            std::size_t changed = 0;
            const ImVec4 preview = training::board::enabled ? ImVec4{776.f, 372.f, 1072.f, 488.f}
                                                            : ImVec4{580.f, 435.f, 1030.f, 605.f};
            for (int y = static_cast<int>(preview.y); y < preview.w; ++y)
                for (int x = static_cast<int>(preview.x); x < preview.z; ++x) {
                    const auto i = static_cast<std::size_t>((y * W + x) * 4);
                    if (before[i] != after[i] || before[i + 1] != after[i + 1] || before[i + 2] != after[i + 2]) ++changed;
                }
            return changed;
        };
        ok &= check(previewMotion(training::MovingBarrierMode::movingOpening) > 50,
                    "Moving opening preview must animate.");
        ok &= check(previewMotion(training::MovingBarrierMode::realisticKeeper) > 50,
                    "Realistic keeper preview must animate.");
        ok &= check(previewMotion(training::MovingBarrierMode::off) == 0,
                    "Disabled moving barrier preview must remain still.");

        // 2b. Striker (Timed mode selected, with the session length control)
        plugin.settings_.mode = 1;
        plugin.settings_.timedMinutes = 10;
        plugin.settings_.movingBarrier = training::MovingBarrierMode::off;
        renderFrames(3);
        dumpShot("13_striker_clean_run.png");
        plugin.settings_.mode = 0;
        plugin.settings_.movingBarrier = training::MovingBarrierMode::realisticKeeper;

        // 3. Aerial Shots with the Realistic Keeper preview
        plugin.settings_.exercise = training::Exercise::aerialShots;
        plugin.settings_.tier = 1;
        plugin.settings_.mode = 3;
        renderFrames(3);
        ok &= check(plugin.settings_.mode <= 1, "Aerial Shots did not clamp out Time Attack / Survival modes.");
        dumpShot("03_aerial.png");
        if (const auto* options = windowNamed("##shooting_options")) {
            const auto setupId = [&](const char* label) { return ImHashStr(label, 0, options->ID); };
            const auto row = setupId("###aerial_rotation");
            const auto tile = [&](int index) {
                return setupId((std::string("###aerial_setup_") + training::aerialSetupIds[index]).c_str());
            };
            const auto offered = [&](int tier) {
                int bits = 0;
                for (const auto& shot : plugin.aerialCatalog_->at(tier))
                    bits |= 1 << (training::aerialSetupType(shot) - 1);
                return bits;
            };
            const auto noTiles = [&] {
                for (int i = 0; i < training::aerialSetupCount; ++i)
                    if (itemWith(tile(i))) return false;
                return true;
            };
            const auto pad = [&](int event) {
                plugin.menuPadEvents_ = event;
                renderFrames(2);
            };
            ok &= check(plugin.settings_.aerialSetups == 0 && itemWith(row) && noTiles(),
                        "The closed Shot Rotation dropdown plays every shot and lists none.");
            plugin.menuFocus_.id = row;
            plugin.menuUsingController_ = true;
            pad(training::menuAccept);
            ok &= check(plugin.settings_.aerialSetups == training::noAerialSetups,
                        "Opening Shot Rotation starts with nothing picked.");
            for (int tier = 0; tier < 3; ++tier) {
                plugin.settings_.tier = tier;
                renderFrames(3);
                const int bits = offered(tier);
                std::cout << "Aerial setups at tier " << tier << ": " << bits << '\n';
                for (int i = 0; i < training::aerialSetupCount; ++i)
                    ok &= check((itemWith(tile(i)) != nullptr) == ((bits & (1 << i)) != 0),
                                "Shot Rotation offers exactly the setups this difficulty has.");
            }
            plugin.settings_.tier = 1;
            renderFrames(3);
            std::vector<int> shown;
            for (int i = 0; i < training::aerialSetupCount; ++i)
                if (offered(1) & (1 << i)) shown.push_back(i);
            plugin.menuFocus_.id = tile(shown.at(0));
            pad(training::menuAccept);
            ok &= check(plugin.settings_.aerialSetups == (1 << shown.at(0)), "One press picks one setup.");
            const auto* firstTile = itemWith(tile(shown.at(0)));
            const auto* secondTile = itemWith(tile(shown.at(1)));
            pad(firstTile && secondTile && firstTile->top == secondTile->top ? training::menuRight : training::menuDown);
            ok &= check(plugin.menuFocus_.id == tile(shown.at(1)), "The D-pad moves between aerial setup tiles.");
            pad(training::menuAccept);
            ok &= check(plugin.settings_.aerialSetups == ((1 << shown.at(0)) | (1 << shown.at(1)))
                        && plugin.menuFocus_.id == tile(shown.at(1)), "A second pick adds to the first and keeps focus.");
            dumpShot("03_aerial_controller.png");
            for (std::size_t i = 2; i < shown.size(); ++i) {
                plugin.menuFocus_.id = tile(shown[i]);
                pad(training::menuAccept);
            }
            ok &= check(plugin.settings_.aerialSetups == offered(1) && itemWith(tile(shown.at(0))),
                        "Picking every setup leaves the dropdown open.");
            plugin.menuUsingController_ = false;
            if (const auto* closer = itemWith(row)) click(middleOf(*closer));
            ok &= check(plugin.settings_.aerialSetups == 0 && noTiles(), "Closing Shot Rotation brings every shot back.");
            io.MousePos = {-100.f, -100.f};
        } else {
            ok &= check(false, "The Aerial Shots options render in their own column.");
        }

        // Square jumps between the left options and the right preview column on every two-column page.
        for (const auto size : {ImVec2{1280.f, 720.f}, ImVec2{1920.f, 1080.f}, ImVec2{1366.f, 768.f}, ImVec2{1024.f, 768.f}})
        for (const auto exercise : {training::Exercise::striker, training::Exercise::doubleTaps,
                                    training::Exercise::aerialShots}) {
            io.DisplaySize = size;
            plugin.settings_.exercise = exercise;
            plugin.settings_.mode = 0;
            plugin.menuFocus_.id = 0;
            plugin.menuFocus_.sideReturn = 0;
            plugin.menuFocus_.mapReturn = 0;
            renderFrames(3);
            std::uint32_t leftId = 0;
            for (const auto& item : plugin.menuFocus_.items)
                if (!item.popup && item.column == 1) { leftId = item.id; break; }
            ok &= check(leftId != 0, "Two-column page tracks left controls.");
            bool hasRight = false;
            for (const auto& item : plugin.menuFocus_.items) hasRight |= !item.popup && item.column == 2;
            ok &= check(hasRight, "Two-column page tracks right controls.");
            plugin.menuFocus_.id = leftId;
            plugin.menuUsingController_ = true;
            plugin.menuPadEvents_ = training::menuMaps;
            renderFrames(1);
            const auto at = std::ranges::find(plugin.menuFocus_.items, plugin.menuFocus_.id, &training::MenuItem::id);
            ok &= check(at != plugin.menuFocus_.items.end() && at->column == 2, "Square moves to the right column.");
            plugin.menuPadEvents_ = training::menuMaps;
            renderFrames(1);
            ok &= check(plugin.menuFocus_.id == leftId, "Square returns to the control it left.");
            plugin.menuUsingController_ = false;
        }
        io.DisplaySize = ImVec2(static_cast<float>(W), static_cast<float>(H));
        for (const auto exercise : {training::Exercise::striker, training::Exercise::doubleTaps,
                                    training::Exercise::aerialShots}) {
            plugin.settings_.exercise = exercise;
            plugin.menuUsingController_ = true;
            renderFrames(3);
            const auto tracked = plugin.menuFocus_.items;
            for (const auto& item : tracked) {
                if (item.popup) continue;
                plugin.menuFocus_.id = item.id;
                plugin.menuPadEvents_ = training::menuMaps;
                renderFrames(1);
                ok &= check(plugin.menuFocus_.id != item.id, "Square moves focus from every control on a two-column page.");
            }
            plugin.menuUsingController_ = false;
        }
        plugin.settings_.exercise = training::Exercise::aerialShots;
        plugin.menuFocus_.id = 0;

        // 4. Defense
        plugin.menuPage_ = AscendTraining::MenuPage::defense;
        renderFrames(3);
        dumpShot("04_defense.png");
        const auto previousDefense = plugin.settings_;
        plugin.settings_.defenseTier = 2;
        plugin.settings_.defenseFocus = 1;
        renderFrames(3);
        dumpShot("04_double_taps_defense.png");
        plugin.settings_.defenseFocus = 4;
        renderFrames(3);
        dumpShot("04_ceiling_defense.png");
        plugin.settings_.defenseFocus = 2;
        renderFrames(3);
        dumpShot("04_reset_defense.png");
        plugin.settings_ = previousDefense;
        plugin.settings_.defenseMode = 1;
        renderFrames(3);
        dumpShot("04_live_defense.png");
        plugin.settings_.defenseTier = 2;
        plugin.settings_.defenseLiveFocus = 1;
        plugin.menuUsingController_ = true;
        plugin.menuFocus_.id = 0;
        renderFrames(3);
        plugin.menuPadEvents_ = training::menuMaps;
        renderFrames(2);
        const auto defenseFocus = std::ranges::find(plugin.menuFocus_.items, plugin.menuFocus_.id, &training::MenuItem::id);
        ok &= check(defenseFocus != plugin.menuFocus_.items.end() && defenseFocus->column == 2,
                    "Defense controller can reach the opening list.");
        dumpShot("04_live_advanced_pad.png");
        plugin.menuUsingController_ = false;
        plugin.settings_ = previousDefense;
        {
            // New attacks from the replay pipeline, before and while they are reviewed.
            std::istringstream file("ascend-candidates 1\nclip shot-1 direct_shot 0 abc 3 2 1 0 50 2 2\n"
                "0 0 -4000 17 0 0 0 0 0 0 1 0 0 0 0\n0 0 2000 17 0 0 0 0 0 0 1 0 0 0 0\n3 0 0 17 0 0 0 0 0 0 1 0 0 0 0\n"
                "0 0 1800 93 0 0 0 0 0 0 1 0 0 0 0\n3 0 -5000 93 0 0 0 0 0 0 1 0 0 0 0\n");
            const auto kept = plugin.settings_;
            plugin.settings_.defenseTier = 0;
            const auto list = std::make_shared<const defense::candidates::List>(defense::candidates::read(file));
            plugin.candidatesShown_ = list;
            renderFrames(3);
            dumpShot("04_new_attacks.png");
            plugin.view_.reviewedAttack = "1 of 6: Direct Shot";
            renderFrames(3);
            dumpShot("04_new_attacks_review.png");
            plugin.view_.reviewedAttack.clear();
            plugin.candidatesShown_ = std::make_shared<const defense::candidates::List>();
            plugin.settings_ = kept;
        }

        // 5. Ground Game
        plugin.menuPage_ = AscendTraining::MenuPage::groundGame;
        renderFrames(3);
        dumpShot("05_ground_game.png");

        // 6. Match Flow
        plugin.menuPage_ = AscendTraining::MenuPage::matchFlow;
        renderFrames(3);
        dumpShot("06_match_flow.png");

        // 7. Warmup (unscrolled + scrolled sticky header check)
        plugin.menuPage_ = AscendTraining::MenuPage::warmup;
        renderFrames(3);
        dumpShot("07_warmup.png");
        const auto build = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
            [](const training::MenuItem& item) { return item.content && item.right - item.left == 184.f; });
        ok &= check(build == plugin.menuFocus_.items.end(), "Warmup intro shortcut is not a controller focus target.");
        plugin.menuUsingController_ = true;
        plugin.menuPadEvents_ = training::menuAccept;
        renderFrames(3);
        ok &= check(plugin.warmupBuilderOpen_, "Controller accept opens the Warmup builder directly.");
        ok &= check(std::all_of(plugin.settings_.warmupBlocks.begin(), plugin.settings_.warmupBlocks.end(),
                                [](const auto& block) { return block.minutes == 0 && !block.enabled; }),
                    "A new Warmup starts with every mode at zero minutes.");
        plugin.menuPadEvents_ = 0;
        plugin.menuUsingController_ = false;
        const auto* builderPage = windowNamed("##menu_content");
        const training::MenuItem* duration = builderPage ? itemWith(inScope("##warmup_duration", 0, builderPage->ID)) : nullptr;
        ok &= check(duration, "Warmup has one duration focus target per drill.");
        if (duration) {
            const auto durationId = duration->id;
            plugin.menuFocus_.id = durationId;
            plugin.menuUsingController_ = true;
            renderFrames(1);
            ok &= check(plugin.menuFocus_.editingSlider == 0, "Warmup duration focus leaves directional navigation available.");
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(1);
            plugin.menuPadEvents_ = training::menuRight;
            renderFrames(1);
            ok &= check(plugin.settings_.warmupBlocks[0].minutes == 1 && plugin.menuFocus_.id == durationId,
                        "D-pad Right increases the duration without leaving its control.");
            dumpShot("53_stepper_pressed.png");
            plugin.menuPadEvents_ = training::menuLeft;
            renderFrames(1);
            ok &= check(plugin.settings_.warmupBlocks[0].minutes == 0 && !plugin.settings_.warmupBlocks[0].enabled,
                        "D-pad Left returns the duration to zero and disables the drill.");
            plugin.menuUsingController_ = false;
        }
        plugin.warmupKeyboardBlock_ = 0;
        io.KeysDown[VK_OEM_PLUS] = true;
        renderFrames(1);
        ok &= check(plugin.settings_.warmupBlocks[0].minutes == 1, "Keyboard + increases the selected duration.");
        io.KeysDown[VK_OEM_PLUS] = false;
        io.KeysDown[VK_SUBTRACT] = true;
        renderFrames(1);
        ok &= check(plugin.settings_.warmupBlocks[0].minutes == 0, "Keyboard numpad - decreases the selected duration.");
        io.KeysDown[VK_SUBTRACT] = false;
        // The picked drill's options sit beside the list, with no popup.
        {
            const auto* pane = windowNamed("##warmup_options");
            const auto* page = windowNamed("##menu_content");
            ok &= check(pane && page, "The builder shows the picked drill's options.");
            if (pane && page) {
                if (const auto* first = itemWith(inScope("##warmup_duration", 0, page->ID))) {
                    const float edge = first->right;
                    plugin.menuFocus_.id = first->id;
                    plugin.menuUsingController_ = true;
                    renderFrames(1);
                    plugin.menuPadEvents_ = training::menuRight;
                    renderFrames(2);
                    const auto* now = itemWith(plugin.menuFocus_.id);
                    ok &= check(now && now->left > edge, "D-pad Right crosses from a drill to its options.");
                    dumpShot("23b_warmup_options_focus.png");
                }
                const int drill = 0;
                const ImGuiID scope = ImHashStr("warmup_difficulty", 0, ImHashData(&drill, sizeof(drill), pane->ID));
                const auto* hard = itemWith(ImHashStr(training::tierNames[2], 0, scope));
                ok &= check(hard, "Shot difficulty is in the options pane.");
                if (hard) {
                    plugin.menuFocus_.id = hard->id;
                    plugin.menuUsingController_ = true;
                    plugin.menuPadEvents_ = training::menuAccept;
                    renderFrames(3);
                    ok &= check(!ImGui::GetTopMostPopupModal() && plugin.settings_.warmupBlocks[0].tier == 2,
                                "The controller changes the shot difficulty in place.");
                    dumpShot("23_warmup_options.png");
                }
                plugin.menuUsingController_ = false;
            }
        }
        const auto routineCount = plugin.settings_.warmupRoutines.size();
        plugin.warmupDraftName_ = "Unsaved test routine";
        plugin.warmupSavePopupOpen_ = true;
        renderFrames(3);
        click({5.f, 5.f});
        ok &= check(!plugin.warmupSavePopupOpen_ && ImGui::GetTopMostPopupModal() == nullptr
            && plugin.warmupBuilderOpen_ && plugin.settings_.warmupRoutines.size() == routineCount,
            "Clicking outside Save Routine returns to the builder without saving.");
        renderFrames(3, 180.f);
        {
            auto* g = ImGui::GetCurrentContext();
            ImGuiWindow* contentWin = nullptr;
            for (int wi = 0; wi < g->Windows.Size; ++wi) {
                ImGuiWindow* w = g->Windows[wi];
                if (w->Active && (w->Flags & ImGuiWindowFlags_ChildWindow)
                    && std::string_view(w->Name).find("##menu_content") != std::string_view::npos) {
                    contentWin = w;
                    break;
                }
            }
            ok &= check(contentWin != nullptr && (contentWin->ScrollMax.y <= 0.f || contentWin->Scroll.y > 0.f),
                        "Warmup content should scroll when it overflows.");
            if (contentWin) {
                ok &= check(contentWin->Pos.y > (mainWin ? mainWin->Pos.y + 90.f : 90.f),
                            "Sticky sub-page header must reserve space above scrolling ##menu_content.");
            }
        }
        dumpShot("08_warmup_scrolled.png");
        {
            const auto savedBlocks = plugin.settings_.warmupBlocks;
            for (int i : {0, 1, 7, 8, 9}) {
                plugin.settings_.warmupBlocks[i].enabled = true;
                plugin.settings_.warmupBlocks[i].minutes = 2;
            }
            plugin.warmupBuilderDrill_ = 7;
            renderFrames(2);
            ok &= check(windowNamed("##warmup_options") != nullptr, "Rings warmup options render.");
            plugin.warmupBuilderDrill_ = 8;
            renderFrames(2);
            ok &= check(windowNamed("##warmup_options") != nullptr, "Benchmark warmup options render.");
            plugin.warmupBuilderDrill_ = 9;
            renderFrames(2);
            ok &= check(windowNamed("##warmup_options") != nullptr, "Bot Matches warmup options render.");
            plugin.warmupBuilderDrill_ = 0;
            ImGui::GetIO().MousePos = {1085.f, 400.f};
            renderFrames(1);
            ImGui::GetIO().MouseWheel = 30.f;
            renderFrames(1);
            ImGui::GetIO().MouseWheel = 0.f;
            renderFrames(3);
            dumpShot("08_warmup_builder.png");
            plugin.settings_.warmupBlocks = savedBlocks;
            renderFrames(2);
        }
        plugin.settings_.warmupRoutines = {{"Before Ranked", plugin.settings_.warmupBlocks},
                                           {"Aerial Tune-up", plugin.settings_.warmupBlocks}};
        plugin.settings_.warmupRoutines.front().blocks[0].minutes = 3;
        plugin.settings_.warmupRoutines.front().blocks[0].enabled = true;
        plugin.settings_.warmupRoutines.back().favorite = true;
        plugin.settings_.lastWarmupRoutine = 0;
        plugin.warmupBuilderOpen_ = false;
        plugin.menuFocus_ = {};
        renderFrames(3, 0.f);
        dumpShot("31_warmup_recent.png");
        {
            const auto* page = windowNamed("##menu_content");
            const ImGuiID playId = page ? ImHashStr("Play warmup###warmup_recent", 0, page->ID) : 0;
            const auto* recent = itemWith(playId);
            ok &= check(recent, "The most recent saved warmup is directly playable.");
            if (recent) {
                plugin.menuFocus_.id = recent->id;
                plugin.menuUsingController_ = true;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(1);
                ok &= check(plugin.pending_ == AscendTraining::Action::startWarmup &&
                            plugin.settings_.warmupBlocks[0].minutes == 3,
                            "The primary action starts the most recently used routine.");
                plugin.pending_.reset();
                plugin.menuUsingController_ = false;
                plugin.menuOpen_ = true;
            }
            const auto row = [&](int index) {
                const auto* rail = windowNamed("##warmup_rail");
                return rail ? itemWith(inScope("###routine", index, rail->ID)) : nullptr;
            };
            const auto tool = [&](const char* id) {
                const auto* content = windowNamed("##menu_content");
                return content ? itemWith(inScope(id, plugin.warmupSelected_, content->ID)) : nullptr;
            };
            plugin.menuFocus_ = {};
            renderFrames(3);
            ok &= check(row(0) && row(1) && row(1)->top < row(0)->top, "The list shows every routine, favorites first.");
            if (row(1)) {
                plugin.menuUsingController_ = true;
                plugin.menuFocus_.id = row(1)->id;
                renderFrames(2);
                ok &= check(plugin.warmupSelected_ == 0, "Moving through the list does not change the picked routine.");
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(3);
                ok &= check(plugin.warmupSelected_ == 1 && plugin.menuFocus_.id == playId,
                            "Confirm picks a routine and moves on to Play.");
                dumpShot("22_warmup_selected.png");
            }
            const auto* favorite = tool("###favorite");
            ok &= check(favorite, "A routine has a favorite button.");
            if (favorite) {
                plugin.menuFocus_.id = favorite->id;
                plugin.menuUsingController_ = true;
                renderFrames(2);
                dumpShot("22b_warmup_tools_controller.png");
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(2);
                ok &= check(!plugin.settings_.warmupRoutines.back().favorite, "The controller toggles the favorite.");
            }
            plugin.menuUsingController_ = false;
            renderFrames(2);
            if (const auto* first = row(0)) click(middleOf(*first));
            io.MousePos = {-100.f, -100.f};
            renderFrames(2);
            ok &= check(plugin.warmupSelected_ == 0, "A click picks a routine.");
            const auto* bin = tool("###delete_routine");
            ok &= check(bin, "A routine has a delete button.");
            if (bin) {
                const auto at = middleOf(*bin);
                click(at);
                ok &= check(plugin.settings_.warmupRoutines.size() == 2, "A click alone does not delete.");
                io.MousePos = at;
                renderFrames(1);
                io.MouseDown[0] = true;
                renderFrames(2);
                plugin.trashHold_.since = std::chrono::steady_clock::now() - std::chrono::milliseconds(700);
                renderFrames(1);
                io.MouseDown[0] = false;
                renderFrames(3);
                ok &= check(plugin.settings_.warmupRoutines.size() == 1
                            && plugin.settings_.warmupRoutines[0].name == "Aerial Tune-up",
                            "Holding the trash deletes the picked routine.");
                io.MousePos = {-100.f, -100.f};
                renderFrames(2);
            }
            if (const auto* pencil = tool("###edit")) click(middleOf(*pencil));
            ok &= check(plugin.warmupBuilderOpen_ && plugin.warmupEditingSlot_ == 0, "The pencil opens the routine in the builder.");
            plugin.warmupBuilderOpen_ = false;
            io.MousePos = {-100.f, -100.f};
            renderFrames(2);
        }
        plugin.settings_.warmupRoutines.clear();
        plugin.settings_.lastWarmupRoutine = -1;

        // 8. Daily (Objective day including Flip Reset + Race day)
        plugin.menuPage_ = AscendTraining::MenuPage::daily;
        plugin.view_.dailyRace = false;
        plugin.view_.detectedRankTier = 17;
        plugin.view_.dailyPlanKinds = {0, 1, 5, 3, 4};
        renderFrames(3);
        dumpShot("09_daily.png");
        plugin.view_.dailyRace = true;
        plugin.view_.dailyPlanKinds = {0, 1, 2, 3, 4};
        renderFrames(3);
        dumpShot("14_daily_race.png");
        plugin.view_.dailyRace = false;

        // 9. Settings
        plugin.menuPage_ = AscendTraining::MenuPage::settings;
        renderFrames(3);
        dumpShot("10_settings.png");
        for (auto* window : ImGui::GetCurrentContext()->Windows) {
            if (window->Active && std::string_view(window->Name).find("##menu_content") != std::string_view::npos) {
                ImGui::SetScrollY(window, window->ScrollMax.y);
                renderFrames(3);
                dumpShot("10_settings_controls.png");
                if (!training::sharableMode()) {
                    const auto countKeyId = window->GetID("##count_keyboard");
                    const auto dontPadId = window->GetID("##dont_controller");
                    const auto& items = plugin.menuFocus_.items;
                    const auto countKey = std::ranges::find(items, countKeyId, &training::MenuItem::id);
                    const auto dontPad = std::ranges::find(items, dontPadId, &training::MenuItem::id);
                    ok &= check(countKey != items.end() && dontPad != items.end(),
                                "Settings Controls exposes the Benchmark keyboard and controller binds.");
                    if (countKey != items.end() && dontPad != items.end()) {
                        const ImVec2 countPoint{(countKey->left + countKey->right) * .5f,
                                                (countKey->top + countKey->bottom) * .5f};
                        io.MousePos = countPoint;
                        renderFrames(3);
                        ok &= check(std::ranges::none_of(ImGui::GetCurrentContext()->Windows, [](const ImGuiWindow* tooltip) {
                            return tooltip->Active && !tooltip->Hidden && (tooltip->Flags & ImGuiWindowFlags_Tooltip);
                        }), "Hovering a binding raises no popup.");
                        click(countPoint);
                        ok &= check(plugin.bindingCapture_ == AscendTraining::BindingCapture::countKeyboard,
                                    "Count It in Settings uses the Benchmark keyboard capture.");
                        plugin.bindingCapture_ = AscendTraining::BindingCapture::none;
                        io.MousePos = {-100.f, -100.f};
                        renderFrames(1);
                        plugin.menuUsingController_ = true;
                        plugin.menuFocus_.id = dontPadId;
                        plugin.menuPadEvents_ = training::menuAccept;
                        renderFrames(1);
                        ok &= check(plugin.bindingCapture_ == AscendTraining::BindingCapture::dontController,
                                    "Don't Count in Settings uses the Benchmark controller capture.");
                        plugin.bindingCapture_ = AscendTraining::BindingCapture::none;
                        plugin.menuUsingController_ = false;
                        plugin.menuFocus_.id = 0;
                    }
                }
                ImGui::SetScrollY(window, 0.f);
                renderFrames(3);
                break;
            }
        }
        ImGuiID menuColorButtonId = 0;
        for (auto* window : ImGui::GetCurrentContext()->Windows) {
            if (window->Active && std::string_view(window->Name).find("##menu_content") != std::string_view::npos) {
                menuColorButtonId = window->GetID("##accent_color");
                break;
            }
        }
        ok &= check(menuColorButtonId != 0, "Settings Menu Color button is present.");
        if (menuColorButtonId) {
            const auto findPopupPlusId = []() -> ImGuiID {
                const auto& stack = ImGui::GetCurrentContext()->OpenPopupStack;
                if (stack.Size > 0 && stack.back().Window)
                    return stack.back().Window->GetID("##custom_dot");
                return 0;
            };
            plugin.menuUsingController_ = true;
            plugin.menuFocus_.id = menuColorButtonId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            ok &= check(plugin.menuFocus_.popup, "Controller opens the Menu Color dropdown.");
            dumpShot("30_menu_color_dropdown.png");
            const ImGuiID plusId = findPopupPlusId();
            ok &= check(plusId != 0, "Menu Color dropdown has the + color wheel button.");
            if (plusId) {
                plugin.menuFocus_.id = plusId;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(2);
                ok &= check(plugin.menuFocus_.popup, "Selecting + opens the Menu Color custom picker.");
                dumpShot("30_menu_color_picker.png");
            }
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(2);
            ok &= check(!plugin.menuFocus_.popup && plugin.menuPage_ == AscendTraining::MenuPage::settings,
                        "Closing the Menu Color picker leaves focus in Settings.");
            plugin.menuFocus_.id = menuColorButtonId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            if (const ImGuiID plusAgain = findPopupPlusId()) {
                plugin.menuFocus_.id = plusAgain;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(2);
            }
            const auto oldCustomAccent = plugin.settings_.customAccent;
            plugin.menuUsingController_ = false;
            click({5.f, 5.f});
            ok &= check(!plugin.menuFocus_.popup && plugin.settings_.customAccent == oldCustomAccent,
                        "Clicking outside Menu Color picker dismisses it without changing the color.");
            plugin.settings_.savedCustomColors = {{true, 28, 52, 128}, {true, 40, 210, 145}};
            plugin.settings_.customAccent = {true, 28, 52, 128};
            renderFrames(2);
            dumpShot("31_custom_colors.png");
            // Open the Menu Color dropdown and right-click the selected saved color to delete it.
            {
                plugin.menuUsingController_ = true;
                plugin.menuFocus_.id = menuColorButtonId;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(2);
                dumpShot("32_menu_color_saved.png");
                ImVec2 savedPos{};
                bool foundSaved = false;
                const auto& stack = ImGui::GetCurrentContext()->OpenPopupStack;
                if (stack.Size > 0 && stack.back().Window) {
                    const ImGuiID saved0Id = stack.back().Window->GetID("##saved_0");
                    for (const auto& item : plugin.menuFocus_.items) {
                        if (item.id == saved0Id) {
                            savedPos = {(item.left + item.right) * .5f, (item.top + item.bottom) * .5f};
                            foundSaved = true;
                            break;
                        }
                    }
                }
                ok &= check(foundSaved, "Saved custom colors appear in the Menu Color dropdown.");
                if (foundSaved) {
                    plugin.menuUsingController_ = false;
                    io.MousePos = savedPos;
                    renderFrames(1);
                    io.MouseDown[1] = true;
                    renderFrames(1);
                    io.MouseDown[1] = false;
                    renderFrames(2);
                    ok &= check(plugin.settings_.savedCustomColors.size() == 2,
                                "Right-clicking a saved color only offers to delete it.");
                    const auto& offered = ImGui::GetCurrentContext()->OpenPopupStack;
                    if (offered.Size > 0 && offered.back().Window) {
                        const ImGuiID deleteId = offered.back().Window->GetID("###delete_saved");
                        for (const auto& item : plugin.menuFocus_.items)
                            if (item.id == deleteId) {
                                click({(item.left + item.right) * .5f, (item.top + item.bottom) * .5f});
                                break;
                            }
                    }
                    ok &= check(plugin.settings_.savedCustomColors.size() == 1
                                && !plugin.settings_.customAccent.enabled,
                                "Delete Color removes the saved color and clears the matching selection.");
                }
                click({5.f, 5.f});
            }
            plugin.settings_.savedCustomColors.clear();
            plugin.settings_.customAccent = {};
        }

        // Rings: options, ring color and preview on the left, the regular arenas on the right.
        {
            using Arena = AscendTraining::FreeplayArena;
            plugin.freeplayArenas_ = std::make_shared<std::vector<Arena>>(std::initializer_list<Arena>{
                {"Stadium_P", "DFH Stadium", true}, {"CS_P", "Champions Field", true},
                {"Labs_CirclePillars_P", "Pillars", false}, {"Park_P", "Beckwith Park", true},
                {"Underwater_P", "AquaDome", true}, {"Farm_P", "Farmstead", true}});
        }
        plugin.menuPage_ = AscendTraining::MenuPage::rings;
        plugin.settings_.ringsOptions = {training::rings::Mode::classic, training::rings::Difficulty::intermediate,
                                         training::rings::Boost::refill};
        plugin.view_.ringsRecords.classicRings = {12, 31, 7};
        renderFrames(3);
        dumpShot("50_rings_classic.png");
        plugin.settings_.ringsOptions.speed = 50;
        plugin.settings_.ringsStickGuide = true;
        renderFrames(3);
        dumpShot("50b_rings_slow.png");
        plugin.settings_.ringsOptions.speed = 100;
        plugin.settings_.ringsStickGuide = false;
        // A Classic run never ends by itself, so the page offers End Run while one is going.
        plugin.view_.ringsActive = true;
        plugin.view_.applied.ringsOptions = plugin.settings_.ringsOptions;
        plugin.view_.applied.ringsArena = plugin.settings_.ringsArena;
        renderFrames(3);
        dumpShot("54_rings_classic_running.png");
        plugin.view_.ringsActive = false;
        plugin.settings_.ringsOptions.mode = training::rings::Mode::timeAttack;
        plugin.settings_.ringColor = {false, 46, 204, 232};
        plugin.settings_.ringsArena = "Farm_P";
        renderFrames(3);
        dumpShot("51_rings_time_attack.png");
        ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::rings, "The Rings page stays open while its options change.");
        // The same map picker as Freeplay: search, filter, favorites and a side of its own behind Square.
        {
            plugin.menuUsingController_ = plugin.playStationGlyphs_ = true;
            plugin.settings_.ringsFavoriteArenas = {"Park_P", "Labs_CirclePillars_P"};
            plugin.arenaFavoritesTab_ = true;
            plugin.arenaFiltersOpen_ = true;
            renderFrames(3);
            const auto optionsSide = plugin.menuFocus_.id;
            plugin.menuPadEvents_ = training::menuMaps;
            renderFrames(1);
            const auto onMaps = std::ranges::find(plugin.menuFocus_.items, plugin.menuFocus_.id, &training::MenuItem::id);
            ok &= check(onMaps != plugin.menuFocus_.items.end() && onMaps->column == 2, "Square moves to the Rings maps.");
            dumpShot("52_rings_favorite_maps.png");
            plugin.menuPadEvents_ = training::menuMaps;
            renderFrames(1);
            ok &= check(plugin.menuFocus_.id == optionsSide, "Square again returns to the Rings options.");
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(1);
            ok &= check(!plugin.arenaFiltersOpen_ && plugin.menuPage_ == AscendTraining::MenuPage::rings,
                        "Back closes the map filters before leaving Rings.");
            ok &= check(plugin.settings_.freeplayMaps == AscendTraining::MapFilter{}, "Rings keeps Freeplay's own map filter as it was.");
            plugin.arenaFavoritesTab_ = false;
            plugin.settings_.ringsFavoriteArenas.clear();
            // Every page with two sides carries the Square badge on its divider.
            plugin.menuPage_ = AscendTraining::MenuPage::shooting;
            renderFrames(3);
            dumpShot("53_striker_square.png");
            plugin.menuPage_ = AscendTraining::MenuPage::rings;
            renderFrames(3);
            plugin.menuUsingController_ = plugin.playStationGlyphs_ = false;
        }
        // Bot Matches: mode and difficulty on the left, the maps on the right.
        {
            plugin.menuPage_ = AscendTraining::MenuPage::botMatch;
            plugin.settings_.botMatchSize = 2;
            plugin.settings_.botMatchRank = 3;
            renderFrames(3);
            dumpShot("58_bot_match.png");
            plugin.settings_.botMatchSize = 1;
            plugin.settings_.botMatchRank = 7;
            plugin.settings_.botMatchArena = "Labs_CirclePillars_P";
            renderFrames(3);
            dumpShot("58b_bot_match_odd_map.png");
            ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::botMatch, "The Bot Matches page stays open while its options change.");
            plugin.settings_.botMatchArena = "Stadium_P";
            plugin.menuPage_ = AscendTraining::MenuPage::rings;
            renderFrames(3);
        }
        // Freestyle: nothing yet, bests from before shots were kept, the best shots, how points work and the setup picker.
        {
            namespace style = ascend::freestyle;
            using style::Kind;
            using style::Reset;
            auto& records = plugin.view_.freestyleRecords;
            const auto keptSetup = plugin.settings_.freestyleSetup;
            records = {};
            plugin.menuPage_ = AscendTraining::MenuPage::freestyle;
            plugin.menuFocus_ = {};
            renderFrames(3);
            dumpShot("59_freestyle_empty.png");
            records.set("own-1", {1140, 6});
            records.set("own-7", {2385, 3});
            renderFrames(3);
            dumpShot("59b_freestyle_bests.png");
            const long long now = std::time(nullptr);
            records.keep({"own-9", 4215, now, false,
                          {{Kind::reset, Reset::maktuf, 140}, {Kind::reset, Reset::maktuf360, 260, 2}, {Kind::musty, Reset::plain, 160},
                           {Kind::ceilingShot, Reset::plain, 300}, {Kind::reset, Reset::arsenal, 340, 4}, {Kind::doubleTap, Reset::plain, 120},
                           {Kind::goal, Reset::plain, 310, 1, 0, 131}, {Kind::target, Reset::plain, 100}, {Kind::noBounce, Reset::plain, 100}}});
            records.keep({"own-7", 2980, now - 86400 * 2, true,
                          {{Kind::resetMusty, Reset::plain, 200}, {Kind::reset, Reset::tko, 140}, {Kind::reset, Reset::jakze, 240, 2},
                           {Kind::backboard, Reset::plain, 80}, {Kind::goal, Reset::plain, 210, 1, 0, 118}}});
            records.keep({"own-1", 2385, now - 86400 * 9, false,
                          {{Kind::pogo, Reset::plain, 100}, {Kind::reset, Reset::heli, 140}, {Kind::flick, Reset::plain, 60},
                           {Kind::goal, Reset::plain, 170, 1, 0, 112}}});
            records.keep({std::string(style::setupPicks[17].id), 1845, now - 86400 * 20, false,
                          {{Kind::groundPinch, Reset::plain, 150}, {Kind::goal, Reset::plain, 800, 1, 0, 214}}});
            records.keep({"own-3", 640, now - 86400 * 30, false, {{Kind::goal, Reset::plain, 80, 1, 0, 96}}});
            plugin.settings_.freestyleSetup = "own-7";
            plugin.freestyleShot_ = 0;
            renderFrames(3);
            dumpShot("59_freestyle.png");
            const auto* content = windowNamed("##menu_content");
            const auto* second = content ? itemWith(inScope("###shot", 1, content->ID)) : nullptr;
            ok &= check(second, "Each best shot can be picked.");
            if (second) {
                plugin.menuUsingController_ = plugin.playStationGlyphs_ = true;
                plugin.menuFocus_.id = second->id;
                renderFrames(3);
                ok &= check(plugin.freestyleShot_ == 1, "The controller reads a shot by moving onto it.");
                dumpShot("59c_freestyle_second.png");
                plugin.menuUsingController_ = plugin.playStationGlyphs_ = false;
            }
            auto* main = ImGui::FindWindowByName("Ascend###rl_power_shots_v4");
            // The header and footer are scoped by the page they belong to.
            const int shown = static_cast<int>(plugin.menuPage_);
            const ImGuiID pageScope = main ? ImHashData(&shown, sizeof(shown), main->ID) : 0;
            const ImGuiID info = ImHashStr("###points_info", 0, pageScope);
            const auto* button = itemWith(info);
            ok &= check(button, "Freestyle has a button for how points work.");
            if (button) {
                click(middleOf(*button));
                renderFrames(2);
                const auto* popup = ImGui::GetTopMostPopupModal();
                ok &= check(popup && std::string_view(popup->Name) == "How points work", "It opens how points work.");
                io.MousePos = {-100.f, -100.f};
                renderFrames(2);
                dumpShot("59d_freestyle_points.png");
                plugin.menuUsingController_ = true;
                renderFrames(2);
                dumpShot("59e_freestyle_points_controller.png");
                plugin.menuPadEvents_ = training::menuBack;
                renderFrames(3);
                ok &= check(!ImGui::GetTopMostPopupModal() && plugin.menuPage_ == AscendTraining::MenuPage::freestyle,
                            "Back closes it and stays on Freestyle.");
                ok &= check(plugin.menuFocus_.id == info, "Focus returns to the info button.");
                dumpShot("59f_freestyle_info_focus.png");
                plugin.menuUsingController_ = false;
                renderFrames(2);
            }
            const auto* next = itemWith(main ? main->GetID("###freestyle_next") : 0);
            ok &= check(next, "The footer picks the setup to start on.");
            if (next) {
                click(middleOf(*next));
                ok &= check(plugin.settings_.freestyleSetup == "own-8", "Next moves to the next setup.");
                if (const auto* previous = itemWith(main ? main->GetID("###freestyle_previous") : 0)) click(middleOf(*previous));
                ok &= check(plugin.settings_.freestyleSetup == "own-7", "Previous moves back.");
                io.MousePos = {-100.f, -100.f};
                renderFrames(2);
            }
            plugin.view_.freestyleActive = true;
            plugin.menuUsingController_ = plugin.playStationGlyphs_ = true;
            plugin.menuFocus_ = {};
            renderFrames(3);
            dumpShot("59g_freestyle_running.png");
            ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::freestyle, "The Freestyle page stays open during a run.");
            plugin.menuUsingController_ = plugin.playStationGlyphs_ = false;
            plugin.view_.freestyleActive = false;
            plugin.view_.freestyleRecords = {};
            plugin.settings_.freestyleSetup = keptSetup;
            plugin.freestyleShot_ = 0;
            plugin.menuPage_ = AscendTraining::MenuPage::rings;
            renderFrames(3);
        }
#if !BT_PLAYTEST_BUILD
#include "AimReview.inl"
#endif
        plugin.settings_.ringColor = {};
        plugin.settings_.ringsArena = "Stadium_P";
        plugin.settings_.ringsOptions = {};
        plugin.freeplayArenas_.reset();

        plugin.menuPage_ = AscendTraining::MenuPage::freeplay;
        plugin.settings_.freeplayOptions.mode = training::freeplay::Mode::unlimited;
        plugin.settings_.freeplayOptions.barrier = training::Difficulty::medium;
        plugin.settings_.freeplayOptions.movement = training::MovingBarrierMode::off;
        using Arena = AscendTraining::FreeplayArena;
        auto arenaFixture = std::make_shared<std::vector<Arena>>(std::initializer_list<Arena>{
            {"Stadium_P", "DFH Stadium", true}, {"CS_P", "Champions Field", true},
            {"EuroStadium_Night_P", "Mannfield (Night)", true}, {"Park_P", "Beckwith Park", true},
            {"Underwater_P", "AquaDome", true}, {"Labs_CirclePillars_P", "Pillars", false},
            {"NeoTokyo_P", "Neo Tokyo", true}, {"UtopiaStadium_P", "Utopia Coliseum", true},
            {"Stadium_10a_P", "DFH Stadium (10th Anniversary)", true},
            {"Stadium_Winter_P", "DFH Stadium (Snowy)", true},
            {"Park_Snowy_P", "Beckwith Park (Snowy)", true}, {"Farm_P", "Farmstead", true}
        });
        plugin.freeplayArenas_ = arenaFixture;
        plugin.settings_.freeplayArena = "CS_P";
        plugin.settings_.favoriteArenas = {"CS_P"};
        plugin.settings_.recentArenas = {"Park_P", "Underwater_P"};
        renderFrames(3);
        dumpShot("26_freeplay_unlimited.png");
        std::vector<std::uint8_t> beforeScroll, afterScroll;
        rasterizeImGui(ImGui::GetDrawData(), W, H, beforeScroll);
        ImGuiWindow* arenaGrid = nullptr;
        for (auto* window : ImGui::GetCurrentContext()->Windows) {
            if (window->WasActive && std::string_view{window->Name}.find("##arena_grid") != std::string_view::npos) {
                arenaGrid = window;
                break;
            }
        }
        ok &= check(arenaGrid && arenaGrid->ScrollMax.y > 0.f, "The arena grid scrolls inside the Freeplay page.");
        if (arenaGrid && arenaGrid->ScrollMax.y > 0.f) {
            ImGui::SetScrollY(arenaGrid, arenaGrid->ScrollMax.y);
            renderFrames(3);
            rasterizeImGui(ImGui::GetDrawData(), W, H, afterScroll);
            bool sameLeftSide = true;
            bool changedRightSide = false;
            for (int y = 340; y < 570; ++y) {
                const auto left = static_cast<std::size_t>((y * W + 210) * 4);
                const auto right = static_cast<std::size_t>((y * W + 680) * 4);
                sameLeftSide &= std::equal(beforeScroll.begin() + left,
                    beforeScroll.begin() + left + 400 * 4, afterScroll.begin() + left);
                changedRightSide |= !std::equal(beforeScroll.begin() + right,
                    beforeScroll.begin() + right + 355 * 4, afterScroll.begin() + right);
            }
            ok &= check(changedRightSide && sameLeftSide, "Scrolling arenas leaves the barrier preview fixed.");
            ImGui::SetScrollY(arenaGrid, 0.f);
        }
        plugin.settings_.freeplayOptions.mode = training::freeplay::Mode::timed;
        renderFrames(3);
        dumpShot("27_freeplay_timed.png");
        if (arenaGrid) {
            const auto cardId = ImHashStr("##select", 0, ImHashStr("EuroStadium_Night_P", 0, arenaGrid->ID));
            const auto& items = plugin.menuFocus_.items;
            const auto thirdRow = std::ranges::find(items, cardId, &training::MenuItem::id);
            ok &= check(thirdRow != items.end() && thirdRow->top + 10.f < arenaGrid->ClipRect.Max.y,
                        "The third map row is visible with filters collapsed at 720p.");
        }
        plugin.settings_.freeplayOptions.movement = training::MovingBarrierMode::realisticKeeper;
        renderFrames(2);
        dumpShot("39_freeplay_keeper.png");
        plugin.settings_.freeplayOptions.movement = training::MovingBarrierMode::off;
        plugin.arenaFavoritesTab_ = true;
        renderFrames(3);
        dumpShot("35_freeplay_arena_favorites.png");
        plugin.menuUsingController_ = true;
        if (arenaGrid) {
            const auto gridId = arenaGrid->ID;
            const auto arenaId = [&](const char* map, const char* control = "##select") {
                return ImHashStr(control, 0, ImHashStr(map, 0, gridId));
            };
            const auto cardPosition = [&](ImGuiID id) {
                const auto& items = plugin.menuFocus_.items;
                const auto item = std::ranges::find(items, id, &training::MenuItem::id);
                return item != items.end() ? std::pair{item->left, item->top} : std::pair{-1.f, -1.f};
            };
            const auto randomId = ImHashStr("##random_favorite", 0, gridId);
            ok &= check(cardPosition(randomId).first >= 0.f && cardPosition(randomId).first < cardPosition(arenaId("CS_P")).first,
                        "Random Favorite is the first card in Favorites.");
            plugin.menuFocus_.id = randomId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(1);
            ok &= check(plugin.settings_.freeplayRandomFavorite, "Accept selects Random Favorite without starting a run.");
            plugin.arenaFavoritesTab_ = false;
            renderFrames(2);
            const auto optionsWindow = std::ranges::find_if(ImGui::GetCurrentContext()->Windows,
                [](const ImGuiWindow* window) { return std::string_view{window->Name}.find("##freeplay_options") != std::string_view::npos; });
            if (optionsWindow != ImGui::GetCurrentContext()->Windows.end()) {
                const auto speedId = ImHashStr("##freeplay_speed", 0, (*optionsWindow)->ID);
                plugin.menuFocus_.id = speedId;
                plugin.menuPadEvents_ = training::menuRight;
                renderFrames(1);
                ok &= check(plugin.settings_.freeplaySpeedPercent == 100 && plugin.menuFocus_.id == speedId,
                            "D-pad Right stays on the options side without changing the speed.");
                plugin.menuScrollAxis_ = 1.f;
                renderFrames(5);
                plugin.menuScrollAxis_ = 0.f;
                renderFrames(1);
                ok &= check(arenaGrid->Scroll.y > 0.f && plugin.menuFocus_.id == speedId,
                            "Scrolling the maps leaves the focus on the options side.");
                ImGui::SetScrollY(arenaGrid, 0.f);
                renderFrames(2);
                for (const auto direction : {training::menuUp, training::menuDown}) for (int i = 0; i < 25; ++i) {
                    plugin.menuPadEvents_ = direction | (i % 2 ? training::menuRight : 0u);
                    renderFrames(1);
                    plugin.menuPadEvents_ = training::menuRight;
                    renderFrames(1);
                    const auto at = std::ranges::find(plugin.menuFocus_.items, plugin.menuFocus_.id, &training::MenuItem::id);
                    ok &= check(at == plugin.menuFocus_.items.end() || at->column != 2,
                                "The D-pad cannot enter the map side.");
                }
                plugin.menuFocus_.id = speedId;
                plugin.menuPadEvents_ = training::menuMaps;
                renderFrames(1);
                ok &= check(plugin.menuFocus_.id == arenaId("Labs_CirclePillars_P"), "Square moves to the top-left map.");
                dumpShot("41_freeplay_square_maps.png");
                for (int i = 0; i < 4; ++i) {
                    plugin.menuPadEvents_ = training::menuLeft;
                    renderFrames(1);
                }
                const auto onMaps = std::ranges::find(plugin.menuFocus_.items, plugin.menuFocus_.id, &training::MenuItem::id);
                ok &= check(onMaps != plugin.menuFocus_.items.end() && onMaps->column == 2, "The D-pad cannot leave the map side.");
                plugin.menuPadEvents_ = training::menuMaps;
                renderFrames(1);
                ok &= check(plugin.menuFocus_.id == speedId, "Square again returns to the control it left.");
                ok &= check((*optionsWindow)->ScrollMax.y <= 1.f, "The Freeplay options fit without scrolling.");
                plugin.menuFocus_.id = speedId;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(1);
                plugin.menuPadEvents_ = training::menuLeft;
                renderFrames(1);
                ok &= check(plugin.settings_.freeplaySpeedPercent == 95 && plugin.menuFocus_.id == speedId,
                            "Confirming the slider enables controller speed adjustments.");
                dumpShot("40_freeplay_speed_adjust.png");
                plugin.menuPadEvents_ = training::menuRight;
                renderFrames(1);
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(1);
                plugin.menuPadEvents_ = training::menuRight;
                renderFrames(1);
                ok &= check(plugin.settings_.freeplaySpeedPercent == 100 && plugin.menuFocus_.id == speedId,
                            "Confirming again exits speed adjustment.");
            } else {
                ok &= check(false, "Freeplay options contain the game speed slider.");
            }
            const auto aqua = arenaId("Underwater_P");
            const auto aquaPosition = cardPosition(aqua);
            ok &= check(aquaPosition.first >= 0.f && cardPosition(arenaId("Underwater_P", "##arena_star")).first < 0.f,
                        "A map card has controller focus and its star does not.");
            plugin.menuFocus_.id = aqua;
            plugin.menuPadEvents_ = training::menuFavorite;
            renderFrames(2);
            ok &= check(plugin.settings_.favoriteArenas == std::vector<std::string>{"CS_P", "Underwater_P"}
                         && cardPosition(aqua) == aquaPosition && plugin.menuFocus_.id == aqua,
                        "R3 stars the focused card and leaves it in place.");
            plugin.menuFocus_.id = arenaId("Park_P");
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            ok &= check(plugin.settings_.freeplayArena == "Park_P" && !plugin.settings_.freeplayRandomFavorite
                         && cardPosition(aqua).second < aquaPosition.second,
                        "Choosing a different map moves the recently starred card into the favorites group.");

            plugin.menuFocus_.id = aqua;
            plugin.menuScrollAxis_ = 1.f;
            renderFrames(19);
            plugin.menuScrollAxis_ = 0.f;
            renderFrames(1);
            const auto afterStick = plugin.menuFocus_.id;
            const float stickScroll = arenaGrid->Scroll.y;
            const auto focusPosition = cardPosition(afterStick);
            ok &= check(stickScroll > 100.f && afterStick != aqua && focusPosition.second >= arenaGrid->ClipRect.Min.y - 2.f,
                        "Right-stick scrolling brings map focus into the visible grid.");
            dumpShot("36_freeplay_controller_scroll.png");
            plugin.menuPadEvents_ = training::menuDown;
            renderFrames(3);
            ok &= check(plugin.menuFocus_.id != afterStick && arenaGrid->Scroll.y >= stickScroll - 2.f,
                        "D-pad Down continues from the scrolled viewport.");
            plugin.menuPadEvents_ = training::menuEscape | training::menuClose;
            renderFrames(3);
            ok &= check(arenaGrid->Scroll.y == 0.f, "Closing Ascend returns the map list to the top.");
            ImGui::SetScrollY(arenaGrid, 120.f);
            renderFrames(2);
            plugin.menuPadEvents_ = training::menuPlay;
            renderFrames(3);
            ok &= check(plugin.pending_ == AscendTraining::Action::startFreeplayMode && arenaGrid->Scroll.y == 0.f,
                        "Starting Freeplay returns the map list to the top.");
            plugin.pending_.reset();

            const auto filterId = ImHashStr("##arena_filters", 0, arenaGrid->ParentWindow->ID);
            plugin.menuFocus_.id = filterId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            ok &= check(plugin.arenaFiltersOpen_ && !plugin.menuFocus_.popup, "The map filters expand inline.");
            dumpShot("37_freeplay_filters.png");
            const auto pillars = cardPosition(arenaId("Labs_CirclePillars_P")), champions = cardPosition(arenaId("CS_P"));
            ok &= check(pillars.first >= 0.f && std::pair{pillars.second, pillars.first} < std::pair{champions.second, champions.first},
                        "The special maps lead the list, ahead of a starred standard one.");
            const auto boxId = ImHashStr("Standard", 0, arenaGrid->ParentWindow->ID);
            plugin.menuFocus_.id = boxId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            ok &= check(!plugin.settings_.freeplayMaps.standard && plugin.settings_.freeplayMaps.special
                         && plugin.settings_.ringsMaps == AscendTraining::MapFilter{}
                         && cardPosition(arenaId("CS_P")).first < 0.f && cardPosition(arenaId("Labs_CirclePillars_P")).first >= 0.f,
                        "Unticking Standard leaves the special maps, in Freeplay only.");
            dumpShot("37b_freeplay_special_only.png");
            plugin.menuFocus_.id = boxId;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
            ok &= check(plugin.settings_.freeplayMaps.standard && cardPosition(arenaId("CS_P")).first >= 0.f,
                        "Ticking Standard brings the standard maps back.");
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(2);
            ok &= check(!plugin.arenaFiltersOpen_ && plugin.menuPage_ == AscendTraining::MenuPage::freeplay,
                        "Back collapses filters and keeps Freeplay open.");
            // Rings stars maps into a list of its own.
            const auto freeplayStars = plugin.settings_.favoriteArenas;
            plugin.menuPage_ = AscendTraining::MenuPage::rings;
            renderFrames(3);
            ImGuiWindow* ringsGrid = nullptr;
            for (auto* window : ImGui::GetCurrentContext()->Windows)
                if (window->WasActive && std::string_view{window->Name}.find("##arena_grid") != std::string_view::npos)
                    ringsGrid = window;
            ok &= check(ringsGrid != nullptr, "The Rings page has a map list.");
            if (ringsGrid) {
                plugin.menuFocus_.id = ImHashStr("##select", 0, ImHashStr("Park_P", 0, ringsGrid->ID));
                plugin.menuPadEvents_ = training::menuFavorite;
                renderFrames(2);
                ok &= check(plugin.settings_.ringsFavoriteArenas == std::vector<std::string>{"Park_P"}
                             && plugin.settings_.favoriteArenas == freeplayStars,
                            "A map starred in Rings is not starred in Freeplay.");
                dumpShot("52b_rings_own_stars.png");
                plugin.settings_.ringsFavoriteArenas.clear();
            }
            plugin.menuPage_ = AscendTraining::MenuPage::freeplay;
            renderFrames(3);
        }

        training::MenuScrollSpeed scrollSpeed;
        const float beforeAcceleration = scrollSpeed.update(1.f, 1.9f);
        const float afterAcceleration = scrollSpeed.update(1.f, .2f);
        ok &= check(beforeAcceleration == 1.f && afterAcceleration > 1.f && scrollSpeed.update(-1.f, .1f) == -1.f,
                    "Full-speed stick scroll accelerates after two seconds and resets when reversed.");
        plugin.settings_.freeplayArena = "Stadium_P";
        plugin.settings_.lastFreeplayRandomFavorite = false;
        plugin.restoreFreeplaySelectionOnOpen_ = true;
        renderFrames(1);
        ok &= check(plugin.settings_.freeplayArena == "Park_P" && !plugin.settings_.freeplayRandomFavorite,
                    "Reopening Freeplay restores the last played arena over an unplayed selection.");
        plugin.settings_.lastFreeplayRandomFavorite = true;
        plugin.restoreFreeplaySelectionOnOpen_ = true;
        renderFrames(1);
        ok &= check(plugin.settings_.freeplayRandomFavorite && plugin.arenaFavoritesTab_,
                    "Reopening after Random Favorite selects that card again.");
        plugin.menuPadEvents_ = training::menuPlay;
        renderFrames(1);
        ok &= check(plugin.pending_ == AscendTraining::Action::startFreeplayMode && plugin.settings_.freeplayRandomFavorite,
                    "The restored Random Favorite can launch directly.");
        plugin.pending_.reset();
        plugin.arenaFavoritesTab_ = false;
        plugin.settings_.freeplayArena = "CS_P";
        plugin.settings_.freeplayRandomFavorite = false;
        plugin.freeplayArenas_.reset();
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        plugin.view_.showFreePlay = true;
        plugin.view_.freePlayPaused = false;
        plugin.menuUsingController_ = true;
        renderFrames(2);
        plugin.menuPadEvents_ = training::menuFreePlay;
        renderFrames(1);
        ok &= check(plugin.pending_ == AscendTraining::Action::startFreeplayMode
                     && plugin.settings_.freeplayOptions.mode == training::freeplay::Mode::timed
                     && plugin.settings_.freeplayOptions.barrier == training::Difficulty::medium
                     && plugin.settings_.freeplayRandomFavorite,
                    "The home Freeplay shortcut keeps the current options and reuses the last played map mode.");
        for (int row = 0; row < 11; ++row) {
            dumpShot(("61_home_row_" + std::to_string(row) + ".png").c_str());
            plugin.menuPadEvents_ = training::menuDown;
            renderFrames(2);
        }
        plugin.pending_.reset();
        plugin.settings_.freeplayArena.clear();
        plugin.settings_.favoriteArenas.clear();
        plugin.settings_.recentArenas.clear();
        plugin.settings_.freeplayRandomFavorite = false;
        plugin.settings_.lastFreeplayRandomFavorite = false;
        plugin.view_.showFreePlay = false;
        plugin.menuUsingController_ = false;
        plugin.settings_.freeplayOptions = {};
        plugin.menuPage_ = AscendTraining::MenuPage::settings;
        renderFrames(3);
        const auto previousMenuButton = plugin.settings_.controllerButton;
        const auto previousRestartButton = plugin.settings_.restartButton;
        plugin.settings_.controllerButton = 5;
        plugin.settings_.restartButton = 6;
        renderFrames(3, 2000.f);
        dumpShot("25_dpad_bindings.png");
        plugin.settings_.controllerButton = previousMenuButton;
        plugin.settings_.restartButton = previousRestartButton;

#if BT_DEV_BUILD
        ok &= check(training::developerFeaturesEnabled(), "Developer features should start enabled.");
        training::sharablePreview.store(true);
        ok &= check(!training::developerFeaturesEnabled(), "Preview must use the sharable feature gates.");
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        renderFrames(3);
        dumpShot("19_sharable_preview.png");
        plugin.menuPage_ = AscendTraining::MenuPage::settings;
        renderFrames(3);
        dumpShot("20_preview_settings.png");
        training::sharablePreview.store(false);
        ok &= check(training::developerFeaturesEnabled(), "Leaving preview must restore developer features.");
#else
        training::sharablePreview.store(false);
        ok &= check(!training::developerFeaturesEnabled(), "Public builds cannot enable developer features.");
#endif

        plugin.menuPage_ = AscendTraining::MenuPage::settings;
        plugin.menuUsingController_ = true;
        plugin.view_.trainingSeconds[0] = 905.;
        plugin.view_.trainingSeconds[6] = 125.;
        const auto shoulderPress = [&](training::MenuInput input, AscendTraining::MenuPage expected, const char* what) {
            plugin.menuUsingController_ = true;
            plugin.menuPadEvents_ = input;
            renderFrames(3);
            ok &= check(plugin.menuPage_ == expected, what);
        };
        using Page = AscendTraining::MenuPage;
        shoulderPress(training::menuTraining, Page::stats, "Left shoulder moves from Settings to Stats.");
        dumpShot("47_training_time.png");
        shoulderPress(training::menuSettings, Page::settings, "Right shoulder moves from Stats to Settings.");
        plugin.menuPadEvents_ = training::menuSettings;
        renderFrames(3);
        ok &= check(!AscendTraining::tabPage(plugin.menuPage_), "Right shoulder on the last tab wraps to Training.");
        plugin.menuPage_ = Page::home;
        renderFrames(3);
        shoulderPress(training::menuTraining, Page::settings, "Left shoulder on the first tab wraps to Settings.");
        shoulderPress(training::menuTraining, Page::stats, "Left shoulder moves from Settings to Stats.");
        shoulderPress(training::menuTraining, Page::replays, "Left shoulder moves from Stats to Replays.");
        shoulderPress(training::menuTraining, Page::home, "Left shoulder on the second tab moves to Training.");
        shoulderPress(training::menuSettings, Page::replays, "Right shoulder moves from Training to the second tab.");
        plugin.menuPage_ = Page::settings;
        plugin.menuUsingController_ = false;
        renderFrames(3);
        click(training::board::enabled ? ImVec2{236.f, 125.f} : ImVec2{260.f, 179.f});
        ok &= check(plugin.menuPage_ == Page::settings, "Settings has no Home button.");
        {
            const auto press = [&](training::MenuInput input) {
                plugin.menuUsingController_ = true;
                plugin.menuPadEvents_ = input;
                renderFrames(3);
            };
            // Closing the menu is what sends the map list back to its top.
            for (const auto page : {Page::settings, Page::stats}) {
                plugin.menuPage_ = page;
                renderFrames(3);
                plugin.resetArenaScroll_ = false;
                press(training::menuBack);
                ok &= check(plugin.menuPage_ == Page::home && !plugin.resetArenaScroll_,
                            "Circle in Settings and Stats goes Home without closing the menu.");
            }
            press(training::menuBack);
            ok &= check(plugin.resetArenaScroll_, "Circle on Home closes the menu.");

            const auto wait = [&] { renderFrames(static_cast<int>(.2 / io.DeltaTime) + 1); };
            for (const auto page : {Page::shooting, Page::freeplay, Page::settings, Page::stats, Page::warmup, Page::benchmark}) {
                plugin.menuPage_ = page;
                wait();
                plugin.resetArenaScroll_ = false;
                press(training::menuEscape);
                press(training::menuEscape); // The same press, reported a second time.
                ok &= check(plugin.menuPage_ == Page::home && !plugin.resetArenaScroll_, "Escape goes back to Home first.");
            }
            wait();
            press(training::menuEscape);
            ok &= check(plugin.resetArenaScroll_, "Escape on Home closes the menu.");
            plugin.menuPage_ = Page::stats;
            wait();
            plugin.resetArenaScroll_ = false;
            press(static_cast<training::MenuInput>(training::menuEscape | training::menuClose));
            ok &= check(plugin.resetArenaScroll_, "The menu keybind closes the menu from any page.");

            plugin.menuPage_ = Page::stats;
            plugin.trainingRange_ = 0;
            renderFrames(3);
            press(training::menuFavoriteArenas);
            ok &= check(plugin.trainingRange_ == 1, "R2 moves to the next Training Time range.");
            press(training::menuAllArenas);
            press(training::menuAllArenas);
            ok &= check(plugin.trainingRange_ == 2, "L2 steps back through the ranges and wraps.");

            // The map tabs answer L2 and R2 only once Square has moved to the map side.
            plugin.arenaFavoritesTab_ = false;
            for (const auto page : {Page::freeplay, Page::rings}) {
                plugin.menuPage_ = page;
                renderFrames(3);
                press(training::menuFavoriteArenas);
                ok &= check(!plugin.arenaFavoritesTab_, "R2 on the settings side leaves the map tabs alone.");
                press(training::menuMaps);
                press(training::menuFavoriteArenas);
                ok &= check(plugin.arenaFavoritesTab_, "R2 on the map side shows Favorites.");
                press(training::menuAllArenas);
                ok &= check(!plugin.arenaFavoritesTab_, "L2 on the map side shows All Maps.");
                press(training::menuMaps);
            }

            const auto previous = plugin.settings_;
            plugin.settings_.exercise = training::Exercise::striker;
            plugin.settings_.trial = false;
            plugin.settings_.mode = 0;
            plugin.menuPage_ = Page::shooting;
            renderFrames(3);
            press(training::menuFavoriteArenas);
            ok &= check(plugin.settings_.mode == 0, "R2 leaves the training mode alone.");
            plugin.menuPage_ = Page::defense;
            plugin.settings_.defenseTier = 0;
            renderFrames(3);
            press(training::menuFavoriteArenas);
            ok &= check(plugin.settings_.defenseTier == 0, "R2 leaves the Defense difficulty alone.");
            plugin.settings_ = previous;
            plugin.trainingRange_ = 0;
            plugin.menuUsingController_ = false;
        }
        {
            // The footer Freeplay shortcut: Home and second-level pages only.
            const auto savedView = plugin.view_;
            plugin.view_.showFreePlay = true;
            const auto offers = [&](Page page) {
                plugin.menuPage_ = page;
                renderFrames(3);
                return plugin.menuFreePlayAllowed_.load();
            };
            for (const auto page : {Page::home, Page::shooting, Page::defense, Page::groundGame, Page::matchFlow,
                                    Page::warmup, Page::settings, Page::stats, Page::benchmark, Page::lab})
                ok &= check(offers(page), "Freeplay is offered on Home and every second-level page.");
            ok &= check(!offers(Page::freeplay), "The Freeplay page keeps its own footer.");
            plugin.warmupBuilderOpen_ = true;
            ok &= check(!offers(Page::warmup), "No Freeplay shortcut inside the Warmup builder.");
            plugin.warmupBuilderOpen_ = false;
            for (const auto view : {AscendTraining::BenchmarkView::plan, AscendTraining::BenchmarkView::history,
                                    AscendTraining::BenchmarkView::summary}) {
                plugin.benchmarkView_ = view;
                ok &= check(!offers(Page::benchmark), "No Freeplay shortcut inside the benchmark's deeper pages.");
            }
            plugin.benchmarkView_ = AscendTraining::BenchmarkView::home;
            plugin.view_.freePlayPaused = true;
            ok &= check(offers(Page::home) && offers(Page::shooting), "Freeplay stays beside Resume in other drills.");
            plugin.menuUsingController_ = true;
            offers(Page::home);
            dumpShot("49_home_resume_freeplay.png");
            offers(Page::shooting);
            dumpShot("50_shooting_freeplay.png");
            const auto walk = [&](const char* name, int presses) {
                for (int i = 0; i < presses; ++i) {
                    plugin.menuPadEvents_ = training::menuDown;
                    renderFrames(2);
                    dumpShot((std::string("62_") + name + "_" + std::to_string(i) + ".png").c_str());
                }
            };
            walk("focus_shooting", 4);
            offers(Page::settings);
            walk("focus_settings", 7);
            plugin.menuFocus_.id = 0;
            offers(Page::shooting);
            plugin.menuUsingController_ = false;
            plugin.view_.ascendFreeplayActive = true;
            ok &= check(!offers(Page::home), "Resume replaces Freeplay while Ascend Freeplay is paused.");
            plugin.view_.freePlayPaused = false;
            plugin.view_.ascendFreeplayActive = false;
            plugin.view_.showFreePlay = false;
            ok &= check(!offers(Page::stats), "No Freeplay shortcut where the game cannot switch to it.");
            plugin.view_.showFreePlay = true;
            plugin.pending_.reset();
            plugin.menuPage_ = Page::warmup;
            plugin.warmupBuilderOpen_ = true;
            plugin.menuUsingController_ = true;
            plugin.menuPadEvents_ = training::menuFreePlay;
            renderFrames(3);
            ok &= check(!plugin.pending_.has_value(), "The Freeplay bind does nothing inside a sub-menu.");
            plugin.warmupBuilderOpen_ = false;
            plugin.menuPage_ = Page::stats;
            renderFrames(3);
            plugin.menuPadEvents_ = training::menuFreePlay;
            renderFrames(1);
            ok &= check(plugin.pending_ == AscendTraining::Action::startFreeplayMode,
                        "The Freeplay bind launches Freeplay from Stats.");
            plugin.pending_.reset();
            plugin.menuUsingController_ = false;
            plugin.view_ = savedView;
        }
        plugin.menuUsingController_ = false;
        plugin.settings_.exercise = training::Exercise::aerialShots;
        plugin.settings_.aerialSetups = (1 << 1) | (1 << 5);
        plugin.settings_.mode = 1;
        plugin.menuPage_ = AscendTraining::MenuPage::shooting;
        renderFrames(3);
        if constexpr (training::board::enabled) {
            const auto* options = windowNamed("##shooting_options");
            const auto* lastSetup = options ? itemWith(ImHashStr("###aerial_setup_corner", 0, options->ID)) : nullptr;
            // Corner is the last setup, and Intermediate has it.
            ok &= check(lastSetup && lastSetup->bottom <= options->ClipRect.Max.y,
                        "The full setup grid fits at the top of the Timed Aerial Shots menu.");
        }
        dumpShot("48_aerial_filter.png");
        ImGui::GetIO().MousePos = {450.f, 400.f};
        ImGui::GetIO().MouseWheel = -30.f;
        renderFrames(1);
        ImGui::GetIO().MouseWheel = 0.f;
        renderFrames(3);
        dumpShot("48_aerial_filter_setups.png");
        plugin.settings_.aerialSetups = training::noAerialSetups;
        renderFrames(3);
        dumpShot("48_aerial_none.png");
        ImGui::GetIO().MousePos = {450.f, 400.f};
        ImGui::GetIO().MouseWheel = -30.f;
        renderFrames(1);
        ImGui::GetIO().MouseWheel = 0.f;
        renderFrames(3);
        dumpShot("48_aerial_none_setups.png");
        plugin.pending_.reset();
        plugin.menuPadEvents_ = training::menuEnter;
        renderFrames(2);
        ok &= check(!plugin.pending_, "Play waits until a setup is chosen.");
        plugin.settings_.aerialSetups = 0;

        // 10. Post-training summaries, which show instead of the main menu.
#include "SummaryReviewScenes.inl"

        // 11. Flag Modal
        plugin.view_.summaryReady = false;
        plugin.menuPage_ = AscendTraining::MenuPage::shooting;
        plugin.view_.canFlag = true;
        plugin.flagModalOpen_ = true;
        plugin.menuUsingController_ = true;
        renderFrames(3);
        dumpShot("12_flag_modal.png");
        const auto flagReason = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
            [](const training::MenuItem& item) { return item.popup && item.bottom - item.top == 32.f; });
        ok &= check(flagReason != plugin.menuFocus_.items.end(), "Flag reason can keep controller focus.");
        if (flagReason != plugin.menuFocus_.items.end()) {
            plugin.menuFocus_.id = flagReason->id;
            plugin.menuPadEvents_ = training::menuPlay;
            renderFrames(1);
            ok &= check(!plugin.flagModalOpen_ && plugin.pendingFlag_.has_value(),
                        "Triangle submits the Flag Shot modal while a reason has focus.");
        }
        plugin.pendingFlag_.reset();
        plugin.menuUsingController_ = false;

        plugin.flagModalOpen_ = false;
        plugin.flagStandalone_ = true;
        plugin.flagModalOpen_ = true;
        renderFrames(3);
        dumpShot("28_standalone_flag.png");
        click({5.f, 5.f});
        ok &= check(!plugin.flagModalOpen_ && !plugin.flagStandalone_ && !plugin.pendingFlag_,
                    "Clicking outside standalone Flag Shot cancels it without submitting.");
        plugin.openFlagModalOnOpen_ = true;
        renderFrames(3);
        ok &= check(plugin.flagModalOpen_ && plugin.flagStandalone_ && plugin.menuFocus_.popup,
                    "Standalone Flag Shot opens and captures popup focus.");
        plugin.OnClose();
        renderFrames(1);
        ok &= check(!plugin.flagModalOpen_ && !plugin.flagStandalone_ && !plugin.ShouldBlockInput(),
                    "OnClose clears standalone Flag Shot state so reopening cannot hide the menu.");
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        const auto notesFixture = outDir / ("notes-fixture-" + std::to_string(GetCurrentProcessId()));
        std::filesystem::create_directory(notesFixture);
        const auto previousSettingsPath = plugin.settingsPath_;
        plugin.settingsPath_ = notesFixture / "settings.txt";
        {
            const auto flagsFile = notesFixture / "BetterTrainingFlags.jsonl";
            training::ShotFlagEntry flag{};
            flag.mode = "Striker";
            flag.tier = "Advanced";
            flag.shotNumber = 4;
            flag.tags = {"Bad Spawn"};
            flag.description = "First line\nKeep \"this\".";
            const auto originalFlag = training::formatShotFlagJson(flag);
            std::ofstream(flagsFile) << originalFlag << '\n';
            plugin.flagModalOpen_ = true;
            renderFrames(3);
            plugin.previousFlagsTab_ = true;
            renderFrames(2);
            dumpShot("53_previous_flags.png");
            ok &= check(plugin.savedFlags_.size() == 1 && plugin.savedFlags_[0].entry
                && plugin.savedFlags_[0].entry->description == flag.description,
                "Previous flags load shot metadata and escaped multiline descriptions.");
            const auto edit = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
                [](const training::MenuItem& item) { return item.popup && item.right - item.left == 58.f; });
            if (edit != plugin.menuFocus_.items.end()) {
                click({(edit->left + edit->right) * .5f, (edit->top + edit->bottom) * .5f});
                const std::string text = "Edited flag with enough text to wrap across the editor. "
                                         "The whole description should still be saved as a single line of input. "
                                         "Soft breaks belong to the editor and never to the saved flag.";
                plugin.flagNote_.text = text;
                renderFrames(2);
                ok &= check(plugin.flagNote_.shown.find('\n') != std::string::npos,
                    "A long flag description wraps in the editor.");
                plugin.menuPadEvents_ = training::menuEnter;
                renderFrames(2);
                ok &= check(!plugin.flagEditing_ && plugin.savedFlags_[0].entry->description == text,
                    "Enter saves the edited flag without introducing soft breaks.");
            } else ok &= check(false, "Previous flags offer an Edit button.");
            plugin.flagModalOpen_ = false;
            renderFrames(2);
        }
        const auto legacyPath = notesFixture / "BetterTraining-ideas.txt";
        {
            std::ofstream legacy(legacyPath);
            legacy << "Try a later jump on the corner rebound.\n\n"
                   << "Check boost usage on aerial setups. Save enough for the recovery after the first touch.\n\n";
        }
        plugin.LoadTrainingNotes();
        ok &= check(plugin.trainingNotes_.size() == 2, "Notes imports both legacy entries.");
        if (plugin.trainingNotes_.size() == 2) {
            ok &= check(plugin.SaveTrainingNotes(), "Notes writes the imported list.");
            plugin.trainingNotes_[0].kind = AscendTraining::NoteKind::fix;
            ok &= check(plugin.SaveTrainingNotes(), "Notes updates the existing notes file.");
            plugin.trainingNotesLoaded_ = false;
            plugin.LoadTrainingNotes();
            ok &= check(plugin.trainingNotes_.size() == 2 && plugin.trainingNotes_[0].kind == AscendTraining::NoteKind::fix
                        && plugin.trainingNotes_[1].kind == AscendTraining::NoteKind::unfinished, "Notes reload categories without duplicating legacy notes.");
        }
        plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::unfinished);
        plugin.ideasModalOpen_ = true;
#if !BT_DEV_BUILD
        plugin.checklistOpen_ = true;
#endif
        renderFrames(3);
        dumpShot("21_notes.png");
#if BT_DEV_BUILD
        plugin.menuUsingController_ = true;
        plugin.playStationGlyphs_ = true;
        renderFrames(3);
        dumpShot("22_notes_controller.png");
        const auto editNote = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
            [](const training::MenuItem& item) { return item.popup && item.right - item.left == 58.f; });
        ok &= check(editNote != plugin.menuFocus_.items.end(), "A note edit button is reachable by controller.");
        if (editNote != plugin.menuFocus_.items.end()) {
            plugin.menuFocus_.id = editNote->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(1);
            ok &= check(plugin.noteEditing_.has_value() && !plugin.ideaNote_.text.empty(),
                        "Edit loads the saved note.");
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(2);
        }
        plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::unfinished);
        renderFrames(2);
        dumpShot("32_notes_unfinished.png");
        const auto trash = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
            [](const training::MenuItem& item) { return item.popup && item.right - item.left == 30.f; });
        ok &= check(trash != plugin.menuFocus_.items.end(), "A note delete button is reachable by controller.");
        if (trash != plugin.menuFocus_.items.end()) {
            plugin.menuFocus_.id = trash->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(1);
            ok &= check(plugin.trainingNotes_.size() == 1, "Selecting trash removes one note.");
            plugin.trainingNotesLoaded_ = false;
            plugin.LoadTrainingNotes();
            ok &= check(plugin.trainingNotes_.size() == 1, "Deleted note stays deleted after reload.");
        }
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(2);
        ok &= check(!plugin.ideasModalOpen_, "Controller Back closes Notes.");
        plugin.openStandaloneNotes_ = true;
        plugin.openIdeasModalOnOpen_ = true;
        renderFrames(3);
        dumpShot("38_notes_standalone.png");
        std::vector<std::uint8_t> standaloneNotes;
        rasterizeImGui(ImGui::GetDrawData(), W, H, standaloneNotes);
        const auto pixel = [&](int x, int y) { return standaloneNotes.begin() + (y * W + x) * 4; };
        ok &= check(plugin.notesStandalone_ && plugin.ideasModalOpen_
                     && std::equal(pixel(220, 360), pixel(220, 360) + 4, pixel(0, 0))
                     && !std::equal(pixel(450, 320), pixel(450, 320) + 4, pixel(0, 0)),
                    "Notes opened from training appear without the parent window behind them.");
        click({5.f, 5.f});
        ok &= check(!plugin.notesStandalone_ && !plugin.ideasModalOpen_, "Clicking outside closes standalone Notes.");
        plugin.menuUsingController_ = true;
        const auto taskSource = notesFixture / "CHECKLIST.md";
        const auto taskLink = notesFixture / "AscendChecklistSource.txt";
        {
            const auto utf8Path = taskSource.u8string();
            std::ofstream(taskLink).write(reinterpret_cast<const char*>(utf8Path.data()), utf8Path.size());
            std::ofstream(taskSource) << "# Ascend playtest checklist\n\n"
                "## Striker new shots\n<!-- id: shooting-test -->\n"
                "<!-- target: shooting -->\n<!-- settings: test=new, difficulty=advanced -->\n"
                "Play the new shots and report any awkward starts or difficulty mismatches.\n\n"
                "## Double Taps new shots\n<!-- id: double-test -->\n"
                "<!-- target: double-taps -->\n<!-- settings: test=new, difficulty=intermediate -->\n"
                "Try a few. Is there room for the first touch and a usable second one?\n\n"
                "## General feedback\n<!-- id: no-target -->\nShare any issues from your last session.\n";
        }
        const auto acceptButton = [&](float width, bool popup) {
            const auto& items = plugin.menuFocus_.items;
            const auto item = std::find_if(items.begin(), items.end(), [&](const training::MenuItem& target) {
                return target.popup == popup && std::abs(target.right - target.left - width) < .01f;
            });
            if (!check(item != items.end(), "Checklist button is reachable by controller.")) {
                ok = false;
                return;
            }
            plugin.menuFocus_.id = item->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(2);
        };
        renderFrames(3);
        dumpShot("41_checklist_home.png");
        acceptButton(112.f, false);
        renderFrames(2);
        ok &= check(plugin.checklistOpen_ && plugin.checklistItems_.size() == 3
            && plugin.checklistItems_[2].target == training::ChecklistTarget::none,
                    "Checklist opens and loads project tasks from the developer home button.");
        dumpShot("42_checklist_active.png");
        plugin.pending_.reset();
        acceptButton(126.f, true);
        ok &= check(!plugin.checklistOpen_ && !plugin.pending_ && plugin.menuPage_ == AscendTraining::MenuPage::shooting
            && plugin.settings_.exercise == training::Exercise::striker && plugin.settings_.trial && plugin.settings_.tier == 2,
            "Take me there opens Striker with the Advanced new shots selected and waits for Play.");
        dumpShot("45_checklist_shooting_destination.png");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(3);
        acceptButton(112.f, false);
        acceptButton(104.f, true);
        acceptButton(122.f, true);
        renderFrames(2);
        ok &= check(plugin.checklistEditing_ == 1, "Comment opens the editor for the remaining item.");
        io.AddInputCharactersUTF8("Second touch feels better.\nKeep this variation.");
        renderFrames(2);
        dumpShot("43_checklist_comment.png");
        acceptButton(158.f, true);
        std::vector<training::ChecklistItem> reloadedTasks;
        std::string loadError;
        ok &= check(training::loadProjectChecklist(notesFixture, reloadedTasks, loadError)
            && reloadedTasks.size() == 3 && reloadedTasks[0].completed && reloadedTasks[0].comment.empty()
            && reloadedTasks[1].completed && reloadedTasks[1].comment == "Second touch feels better.\nKeep this variation.",
            "Bare approval and comment with completion both persist and reload.");
        renderFrames(2);
        dumpShot("44_checklist_open_items.png");
        ok &= check(std::ranges::none_of(plugin.menuFocus_.items, [](const training::MenuItem& target) {
            return target.popup && std::abs(target.right - target.left - 126.f) < .01f;
        }), "Completed items leave the Checklist.");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(3);
        acceptButton(112.f, false);
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(2);
        ok &= check(!plugin.checklistOpen_, "Controller Back closes Checklist.");
        acceptButton(112.f, false);
        acceptButton(122.f, true);
        io.AddInputCharactersUTF8("Unsaved feedback");
        renderFrames(2);
        click({5.f, 5.f});
        ok &= check(!plugin.checklistOpen_ && !plugin.checklistEditing_ && plugin.checklistDraft_.empty()
            && training::loadProjectChecklist(notesFixture, reloadedTasks, loadError) && reloadedTasks[0].comment.empty(),
            "Clicking outside the Checklist comment editor dismisses it without saving the draft.");
        const auto checklistButton = std::find_if(plugin.menuFocus_.items.begin(), plugin.menuFocus_.items.end(),
            [](const training::MenuItem& item) { return !item.popup && item.right - item.left == 112.f; });
        if (checklistButton != plugin.menuFocus_.items.end()) {
            const ImVec2 behindNotes{(checklistButton->left + checklistButton->right) * .5f,
                                     (checklistButton->top + checklistButton->bottom) * .5f};
            plugin.ideasModalOpen_ = true;
            renderFrames(3);
            click(behindNotes);
            ok &= check(!plugin.ideasModalOpen_ && !plugin.checklistOpen_,
                        "Clicking outside Notes dismisses it without opening the Checklist button behind it.");
        } else {
            ok &= check(false, "Checklist button is available for the Notes click-through check.");
        }
        plugin.menuUsingController_ = true;
        plugin.menuPage_ = AscendTraining::MenuPage::settings;
        renderFrames(3);
        acceptButton(112.f, false);
        ok &= check(plugin.checklistOpen_ && plugin.menuPage_ == AscendTraining::MenuPage::settings,
                    "The shared Checklist button opens it from Settings.");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(2);
        plugin.view_.summaryReady = true;
        renderFrames(3);
        dumpShot("46_checklist_summary_button.png");
        acceptButton(112.f, false);
        ok &= check(plugin.checklistOpen_ && plugin.view_.summaryReady, "Checklist can open over a Run Summary.");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(3);
        ok &= check(!plugin.checklistOpen_ && plugin.view_.summaryReady, "Closing Checklist returns to the Run Summary.");
        const auto previousSummary = plugin.view_.lastSummary;
        plugin.view_.lastSummary = {};
        plugin.view_.lastSummary.iconKind = training::rings::glyph;
        plugin.view_.lastSummary.modeLabel = "Rings";
        plugin.settings_.ringsRandomFavorite = true;
        plugin.pending_.reset();
        plugin.menuPadEvents_ = training::menuPlay;
        renderFrames(1);
        ok &= check(plugin.pending_ == AscendTraining::Action::replayRings,
                    "Rings Play Again requests a replay of the completed arena.");
        plugin.pending_.reset();
        plugin.settings_.ringsRandomFavorite = false;
        plugin.view_.lastSummary = previousSummary;
        plugin.menuOpen_ = true;
        plugin.view_.summaryReady = false;
        plugin.menuPage_ = AscendTraining::MenuPage::freeplay;
        plugin.view_.ascendFreeplayActive = true;
        plugin.view_.freePlayPaused = true;
        plugin.openStandaloneChecklist_ = true;
        plugin.openChecklistRequested_ = true;
        renderFrames(3);
        ok &= check(plugin.checklistOpen_ && plugin.checklistStandalone_,
                    "The off-menu shortcut draws the standalone Checklist during Freeplay.");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(2);
        ok &= check(!plugin.checklistOpen_ && !plugin.checklistStandalone_ && !plugin.pending_,
                    "Controller Back closes the standalone Checklist without starting another drill.");
        plugin.view_.ascendFreeplayActive = false;
        plugin.view_.freePlayPaused = false;
        const auto responses = notesFixture / "AscendChecklistResponses";
        std::filesystem::remove(responses / "task-shooting-test.txt");
        std::filesystem::remove(responses / "task-double-test.txt");
        std::filesystem::remove(responses);
        std::filesystem::remove(taskSource);
        std::filesystem::remove(taskLink);
        // Notes: old lines load unchanged, new notes carry where they were written.
        {
            const auto notesFile = notesFixture / "BetterTraining-notes.txt";
            const auto readNotes = [&] {
                std::ifstream in(notesFile);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };
            const std::string oldLines = "0 \"Old active note\"\n1 \"Old \\\"quoted\\\" note\nover two lines\"\n";
            std::ofstream(notesFile, std::ios::trunc) << oldLines;
            plugin.trainingNotesLoaded_ = false;
            plugin.LoadTrainingNotes();
            ok &= check(plugin.trainingNotes_.size() == 1 && plugin.trainingNotes_[0].kind == AscendTraining::NoteKind::unfinished
                        && plugin.trainingNotes_[0].origin.empty() && plugin.SaveTrainingNotes()
                        && readNotes() == "unfinished \"Old active note\"\n",
                        "Legacy active notes migrate and completed notes are dropped.");
            const auto savedView = plugin.view_;
            const auto savedExercise = plugin.settings_.exercise;
            plugin.menuUsingController_ = false;
            plugin.ideasModalOpen_ = true;
            renderFrames(3);
            plugin.ideaNote_.text.clear();
            plugin.focusNote_ = true;
            renderFrames(3);
            const std::string typed = "Does the camera still track the ring? The narrow turn close to the wall is a good place to check. "
                "Keep flying past the same ring before trying to go back through the middle.";
            io.AddInputCharactersUTF8(typed.c_str());
            renderFrames(1);
            ok &= check(plugin.ideaNote_.text == typed && plugin.ideaNote_.shown.find('\n') != std::string::npos,
                        "Typing and wrapping a long note preserves its characters and keeps soft breaks out of the draft.");
            io.AddInputCharactersUTF8(" Try it again?");
            renderFrames(1);
            ok &= check(plugin.ideaNote_.text == typed + " Try it again?", "Typing continues at the wrapped note's caret.");
            dumpShot("54_notes_typing.png");
            plugin.ideasModalOpen_ = false;
            renderFrames(2);
            plugin.ideaNote_.text.clear();
            const auto saveFromMenu = [&](const char* text) {
                plugin.ideasModalOpen_ = true;
                renderFrames(3);
                plugin.ideaNote_.text = text;
                plugin.menuPadEvents_ = training::menuEnter;
                renderFrames(2);
                ok &= check(plugin.ideasModalOpen_, "The press that saves a note keeps Notes open.");
                renderFrames(30);
                plugin.menuPadEvents_ = training::menuEnter;
                renderFrames(2);
                ok &= check(!plugin.ideasModalOpen_, "Enter after saving closes Notes.");
                renderFrames(2);
            };
            plugin.view_.summaryReady = false;
            plugin.view_.activeModeLabel = "Aerial Shots";
            plugin.view_.activeTierLabel = "Gold";
            plugin.view_.activeShotNumber = 12;
            plugin.view_.activeMirrored = false;
            plugin.settings_.exercise = training::Exercise::aerialShots;
            plugin.menuPage_ = AscendTraining::MenuPage::shooting;
            plugin.notesStandalone_ = false;
            plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::fix);
            saveFromMenu("The rebound comes off too fast.");
            plugin.view_.activeModeLabel.clear();
            plugin.menuPage_ = AscendTraining::MenuPage::settings;
            saveFromMenu("Rename this option.");
            plugin.trainingNotesLoaded_ = false;
            plugin.LoadTrainingNotes();
            ok &= check(plugin.trainingNotes_.size() == 3
                        && plugin.trainingNotes_[1].origin == "Aerial Shots menu, during Aerial Shots / Gold / shot 12"
                        && plugin.trainingNotes_[2].origin == "Settings menu"
                        && plugin.trainingNotes_[1].kind == AscendTraining::NoteKind::fix,
                        "New notes keep their category and origin across a reload.");
            // A note completed outside the game must show as completed, not be overwritten.
            std::ofstream(notesFile, std::ios::trunc) << "1 \"Old active note\"\n"
                "0 \"The rebound comes off too fast.\" \"Aerial Shots / Gold / shot 12\"\n";
            plugin.ideasModalOpen_ = true;
            renderFrames(3);
            ok &= check(plugin.trainingNotes_.size() == 1 && plugin.trainingNotes_[0].text.starts_with("The rebound"),
                        "Opening Notes rereads legacy completions made outside the game.");
            dumpShot("51_notes_origin.png");
            plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::unfinished);
            renderFrames(2);
            dumpShot("52_notes_migrated.png");
            // A note checked off stays in the file, struck through, until it is cleaned out.
            plugin.ideasModalOpen_ = false;
            renderFrames(2);
            std::ofstream(notesFile, std::ios::trunc) << "done-fix \"Fixed already, still listed.\" \"Settings menu\"\n"
                "fix \"Still open, with a longer sentence that has to wrap onto a second line in the list.\"\n";
            plugin.ideasModalOpen_ = true;
            plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::fix);
            renderFrames(3);
            ok &= check(plugin.trainingNotes_.size() == 2 && plugin.trainingNotes_[0].done && !plugin.trainingNotes_[1].done
                        && plugin.SaveTrainingNotes() && readNotes().starts_with("done-fix \"Fixed already"),
                        "A checked-off note keeps its mark when saved.");
            dumpShot("53_notes_checked.png");
            plugin.notesTab_ = static_cast<int>(AscendTraining::NoteKind::fix);
            plugin.ideasModalOpen_ = false;
            renderFrames(2);
            plugin.view_ = savedView;
            plugin.settings_.exercise = savedExercise;
        }
        // Checklist: quickest first, and every target opens its page.
        {
            const auto writeTasks = [&](const std::string& body) {
                const auto utf8Path = taskSource.u8string();
                std::ofstream(taskLink).write(reinterpret_cast<const char*>(utf8Path.data()), utf8Path.size());
                std::ofstream(taskSource, std::ios::trunc) << "# Ascend playtest checklist\n\n" << body;
            };
            writeTasks("## Five\n<!-- id: order-five -->\n<!-- minutes: 5 -->\nFive.\n"
                       "## Untagged A\n<!-- id: order-a -->\nA.\n"
                       "## One\n<!-- id: order-one -->\n<!-- minutes: 1 -->\nOne.\n"
                       "## Untagged B\n<!-- id: order-b -->\n<!-- minutes: soon -->\nB.\n"
                       "## Three\n<!-- id: order-three -->\n<!-- minutes: 3 -->\nThree.\n");
            std::vector<training::ChecklistItem> ordered;
            std::string orderError;
            ok &= check(training::loadProjectChecklist(notesFixture, ordered, orderError) && ordered.size() == 5
                        && ordered[0].id == "order-one" && ordered[1].id == "order-three" && ordered[2].id == "order-five"
                        && ordered[3].id == "order-a" && ordered[4].id == "order-b" && ordered[0].instructions == "One.",
                        "Checklist sorts quickest first with untagged items last in their original order.");
            using Page = AscendTraining::MenuPage;
            const auto savedChecklistExercise = plugin.settings_.exercise;
            constexpr std::array<std::pair<const char*, Page>, 13> targets{{
                {"aim", Page::aim},
                {"benchmark", Page::benchmark}, {"mechanics-lab", Page::lab}, {"stats", Page::stats},
                {"settings", Page::settings}, {"warmup", Page::warmup}, {"shooting", Page::shooting},
                {"double-taps", Page::shooting}, {"aerial", Page::shooting}, {"defense", Page::defense},
                {"offense", Page::matchFlow}, {"ground-game", Page::groundGame}, {"freeplay", Page::freeplay}}};
            for (const auto& [name, page] : targets) {
                writeTasks(std::string("## Target\n<!-- id: jump-test -->\n<!-- target: ") + name + " -->\nTry it.\n");
                plugin.menuPage_ = Page::home;
                plugin.menuFocus_ = {};
                plugin.menuUsingController_ = true;
                plugin.openChecklistRequested_ = true;
                renderFrames(3);
                acceptButton(126.f, true);
                ok &= check(!plugin.checklistOpen_ && plugin.menuPage_ == page,
                            (std::string("Take me there works for target ") + name).c_str());
            }
            {
                const auto savedSettings = plugin.settings_;
                const auto jump = [&](const char* target, const char* wanted) {
                    writeTasks(std::string("## Target\n<!-- id: jump-test -->\n<!-- target: ") + target
                        + " -->\n<!-- settings: " + wanted + " -->\nTry it.\n");
                    plugin.menuPage_ = Page::home;
                    plugin.menuFocus_ = {};
                    plugin.menuUsingController_ = true;
                    plugin.openChecklistRequested_ = true;
                    renderFrames(3);
                    acceptButton(126.f, true);
                };
                jump("aerial", "mode=timed, minutes=10, difficulty=advanced, barrier=hard, moving=keeper, setups=own-corner+backwall, junk=1");
                const auto& now = plugin.settings_;
                ok &= check(now.aerial() && now.mode == 1 && now.timedMinutes == 10 && now.tier == 2
                            && now.difficulty == training::Difficulty::hard
                            && now.movingBarrier == training::MovingBarrierMode::realisticKeeper && now.aerialSetups == 48,
                            "Take me there selects the settings an item needs.");
                jump("freeplay", "barrier=medium");
                ok &= check(now.freeplayOptions.barrier == training::Difficulty::medium && now.difficulty == training::Difficulty::hard,
                            "Freeplay settings stay apart from the drills.");
                jump("freeplay", "target=hard");
                ok &= check(now.freeplayOptions.barrier == training::Difficulty::fullGoal
                                && now.freeplayOptions.movement == training::MovingBarrierMode::off,
                            "While targets are Freestyle's alone, asking for one leaves an open goal.");
                plugin.settings_ = savedSettings;
                plugin.menuUsingController_ = false;
            }
            plugin.menuPage_ = Page::home;
            plugin.settings_.exercise = savedChecklistExercise;
            std::filesystem::remove(taskSource);
            std::filesystem::remove(taskLink);
        }
        {
            training::CursorKeeper keeper;
            bool drawn = true;
            float scale = 1.5f;
            keeper.update(drawn, scale, false, 10.);
            ok &= check(scale == 1.5f && drawn, "The drawn cursor shows while Windows shows none.");
            keeper.update(drawn, scale, true, 10.1);
            keeper.update(drawn, scale, false, 10.2);
            ok &= check(scale == 0.f && !drawn, "It hides while Windows shows one, through a missing frame.");
            keeper.update(drawn, scale, false, 11.);
            ok &= check(scale == 1.5f && drawn, "It returns when Windows shows no cursor.");
            keeper.update(drawn, scale, true, 12.);
            keeper.release(drawn, scale);
            ok &= check(scale == 1.5f && drawn, "Closing the menu restores it.");
        }
        training::sharablePreview.store(true);
        plugin.ideasModalOpen_ = true;
        plugin.checklistOpen_ = true;
        renderFrames(2);
        ok &= check(!plugin.ideasModalOpen_, "Notes cannot open in sharable preview.");
        ok &= check(!plugin.checklistOpen_, "Checklist cannot open in sharable preview.");
        training::sharablePreview.store(false);
        plugin.menuUsingController_ = false;
#else
        ok &= check(!plugin.ideasModalOpen_, "Notes cannot open in the sharable edition.");
        ok &= check(!plugin.checklistOpen_, "Checklist cannot open in the sharable edition.");
#endif
        plugin.ideasModalOpen_ = false;
        plugin.settingsPath_ = previousSettingsPath;
        std::filesystem::remove(legacyPath);
        std::filesystem::remove(notesFixture / "BetterTraining-notes.txt");
        std::filesystem::remove(notesFixture / "BetterTraining-notes.tmp");
        std::filesystem::remove(notesFixture / "BetterTrainingFlags.jsonl");
        std::filesystem::remove(notesFixture / "BetterTrainingFlags.tmp");
        std::filesystem::remove(notesFixture);
        // A second Menu Color at 1280x720; everything above is Blue.
        plugin.settings_.accent = 3;
        plugin.menuUsingController_ = false;
        plugin.view_.activeModeLabel.clear();
        plugin.view_.freePlayPaused = false;
        plugin.view_.summaryReady = false;
        plugin.settings_.warmupRoutines = {{"Before Ranked", plugin.settings_.warmupBlocks}};
        for (auto& block : plugin.settings_.warmupRoutines.front().blocks) {
            block.minutes = 2;
            block.enabled = true;
        }
        plugin.settings_.lastWarmupRoutine = 0;
        plugin.warmupBuilderOpen_ = false;
        io.MousePos = {-100.f, -100.f};
        for (const auto& [page, name] : std::initializer_list<std::pair<AscendTraining::MenuPage, const char*>>{
                 {AscendTraining::MenuPage::home, "54_orange_home.png"},
                 {AscendTraining::MenuPage::warmup, "55_orange_warmup_seven.png"},
                 {AscendTraining::MenuPage::stats, "56_orange_stats.png"},
                 {AscendTraining::MenuPage::shooting, "57_orange_shooting.png"},
                 {AscendTraining::MenuPage::settings, "58_orange_settings.png"}}) {
            plugin.menuPage_ = page;
            plugin.menuFocus_ = {};
            renderFrames(3, 0.f);
            dumpShot(name);
        }
        if constexpr (training::board::enabled) {
            // Board lettering on a selection is always the dark panel color, so every Menu Color must carry it.
            const auto luminance = [](training::UiColor color) {
                const auto channel = [](float value) {
                    return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
                };
                return .2126f * channel(color.r) + .7152f * channel(color.g) + .0722f * channel(color.b);
            };
            plugin.menuPage_ = AscendTraining::MenuPage::home;
            plugin.settings_.favorites = 0;
            for (int accent = 0; accent < static_cast<int>(training::accentNames.size()); ++accent) {
                const auto fill = training::menuPalette(training::defaultAppearance, accent).accent;
                ok &= check((luminance(fill) + .05f) / (luminance(training::board::ink) + .05f) >= 4.5f,
                            "Dark lettering reads on every Menu Color.");
                plugin.settings_.accent = accent;
                plugin.menuFocus_ = {};
                renderFrames(3, 0.f);
                dumpShot(("board_accent_" + std::string(training::accentNames[accent]) + ".png").c_str());
            }
            // The D-pad goes from the first tile to the last row. Freestyle takes a place in the first one.
            plugin.menuFocus_ = {};
            plugin.menuUsingController_ = true;
            renderFrames(3, 0.f);
            const auto step = [&](training::MenuInput input) {
                plugin.menuPadEvents_ = input;
                renderFrames(1);
                plugin.menuPadEvents_ = 0;
                renderFrames(20);
            };
            step(training::menuDown);
            if (training::developerFeaturesEnabled()) step(training::menuDown);
            else {
                step(training::menuDown);
                if (!training::playtestBuild) step(training::menuRight);
            }
            dumpShot("board_home_controller_last_row.png");
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(3);
            ok &= check(plugin.menuPage_ == (training::developerFeaturesEnabled() ? AscendTraining::MenuPage::lab : AscendTraining::MenuPage::workshop),
                        "The D-pad reaches the last Home tile and Accept opens it.");
            plugin.menuPadEvents_ = 0;
            plugin.menuUsingController_ = false;

            // No control may be stranded: every one on a page is reachable with the D-pad.
            using Page = AscendTraining::MenuPage;
            const auto previousMode = plugin.settings_.mode;
            const auto previousExercise = plugin.settings_.exercise;
            const std::initializer_list<std::tuple<const char*, Page, training::Exercise, int>> pages{
                {"Home", Page::home, training::Exercise::striker, 0},
                {"Striker", Page::shooting, training::Exercise::striker, 0},
                {"Timed Striker", Page::shooting, training::Exercise::striker, 1},
#if !BT_PLAYTEST_BUILD
                {"Aim Trainer", Page::aim, training::Exercise::striker, 0},
                {"Timed Aim Trainer", Page::aim, training::Exercise::striker, 2},
#endif
                {"Double Taps", Page::shooting, training::Exercise::doubleTaps, 0},
                {"Aerial Shots", Page::shooting, training::Exercise::aerialShots, 0},
                {"Defense", Page::defense, training::Exercise::striker, 0},
                {"Ground Game", Page::groundGame, training::Exercise::striker, 0},
                {"Offense", Page::matchFlow, training::Exercise::striker, 0},
                {"Settings", Page::settings, training::Exercise::striker, 0},
                {"Stats", Page::stats, training::Exercise::striker, 0}};
            plugin.menuUsingController_ = true;
            for (const auto& [label, page, exercise, mode] : pages) {
                plugin.settings_.exercise = exercise;
                plugin.settings_.mode = mode;
                if (page == Page::aim) plugin.settings_.aim.mode = mode;
                plugin.menuPage_ = page;
                plugin.menuFocus_ = {};
                renderFrames(4, 0.f);
                auto focus = plugin.menuFocus_;
                std::vector<std::uint32_t> reached{focus.id};
                for (std::size_t next = 0; next < reached.size(); ++next)
                    for (const unsigned direction : {training::menuUp, training::menuDown, training::menuLeft,
                                                     training::menuRight}) {
                        focus.id = reached[next];
                        if (focus.move(direction) && std::ranges::find(reached, focus.id) == reached.end())
                            reached.push_back(focus.id);
                    }
                for (const auto& item : plugin.menuFocus_.items)
                    if (item.content && !item.popup && std::ranges::find(reached, item.id) == reached.end()) {
                        std::cerr << label << ": stranded control at " << item.left << ", " << item.top << '\n';
                        ok &= check(false, "Every control is reachable with the D-pad.");
                    }
            }
            plugin.settings_.mode = previousMode;
            plugin.settings_.exercise = previousExercise;
            plugin.menuUsingController_ = false;
        }
        plugin.settings_.accent = 7;
        plugin.settings_.favorites = 0;
        io.DisplaySize = {1920.f, 1080.f};
        ImGui::SetWindowPos("Ascend###rl_power_shots_v4", {500.f, 120.f}, ImGuiCond_Always);
        ImGui::SetWindowSize("Ascend###rl_power_shots_v4", {920.f, 800.f}, ImGuiCond_Always);
        const auto captureAccent = [&](const char* name) {
            renderFrames(3);
            std::vector<std::uint8_t> img;
            rasterizeImGui(ImGui::GetDrawData(), 1920, 1080, img);
            ok &= check(savePng(outDir / name, 1920, 1080, img), "Failed to save Menu Color review PNG.");
        };
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        captureAccent("19_brown_menu_home.png");
        plugin.settings_.accent = 6;
        plugin.settings_.exercise = training::Exercise::aerialShots;
        plugin.settings_.tier = 1;
        plugin.settings_.mode = 1;
        plugin.settings_.movingBarrier = training::MovingBarrierMode::off;
        plugin.menuPage_ = AscendTraining::MenuPage::shooting;
        captureAccent("20_red_menu_aerial.png");
        {
            const int savedAccent = plugin.settings_.accent = 0;
            plugin.settings_.christmasTheme = true;
            plugin.menuPage_ = AscendTraining::MenuPage::home;
            captureAccent("60_christmas_home.png");
            plugin.menuPage_ = AscendTraining::MenuPage::shooting;
            captureAccent("61_christmas_aerial.png");
            plugin.menuPage_ = AscendTraining::MenuPage::settings;
            captureAccent("62_christmas_settings.png");
            ok &= check(plugin.settings_.accent == savedAccent, "Christmas keeps the chosen Menu Color.");
            plugin.settings_.christmasTheme = false;
            captureAccent("63_christmas_off.png");
        }
#include "StatsReview.inl"
#include "SideScrollReview.inl"
#include "WorkshopReview.inl"

        if constexpr (training::board::enabled) {
            using Page = AscendTraining::MenuPage;
            io.DisplaySize = {static_cast<float>(W), static_cast<float>(H)};
            io.MousePos = {-100.f, -100.f};
            plugin.menuPage_ = Page::home;
            plugin.trainingPage_ = Page::home;
            plugin.menuFocus_ = {};
            plugin.settings_.menuAnimations = true;
            renderFrames(20, 0.f);
            const auto tile = std::ranges::find_if(plugin.menuFocus_.items, [](const auto& item) {
                return item.homeTile;
            });
            ok &= check(tile != plugin.menuFocus_.items.end(), "Home has a tile to exercise with the mouse.");
            if (tile != plugin.menuFocus_.items.end()) {
                const auto bounds = *tile;
                io.MousePos = {bounds.left + 25.f, bounds.top + 25.f};
                renderFrames(3);
                dumpShot("motion_01_hover.png");
                const auto hovered = std::ranges::find(plugin.menuFocus_.items, bounds.id, &training::MenuItem::id);
                ok &= check(hovered != plugin.menuFocus_.items.end() && hovered->left == bounds.left
                    && hovered->top == bounds.top && hovered->right == bounds.right && hovered->bottom == bounds.bottom,
                    "Hover motion leaves the tile's hitbox in place.");
                io.MouseDown[0] = true;
                renderFrames(3);
                ok &= check(plugin.menuPage_ == Page::home, "Press feedback starts before releasing the mouse.");
                dumpShot("motion_02_press.png");
                io.MouseDown[0] = false;
                renderFrames(2);
                ok &= check(plugin.menuPage_ == Page::shooting && ImGui::GetTime() == plugin.menuSurfaceChangedAt_,
                            "Releasing the tile opens Striker and starts the page transition.");
                dumpShot("motion_03_page_entry.png");
                renderFrames(15);
                dumpShot("motion_04_page_settled.png");
            }
            plugin.menuUsingController_ = true;
            plugin.menuPadEvents_ = training::menuTraining;
            renderFrames(1);
            const float midTab = plugin.menuTabPosition_;
            ok &= check(plugin.menuPage_ == Page::settings && midTab > 0.f && midTab < static_cast<float>(AscendTraining::tabOrder().size() - 1),
                        "The Settings tab opens on the same frame the underline starts moving.");
            dumpShot("motion_05_tab_in_transit.png");
            plugin.menuPadEvents_ = training::menuSettings;
            renderFrames(1);
            ok &= check(plugin.menuPage_ == Page::shooting && plugin.menuTabPosition_ > 0.f && plugin.menuTabPosition_ < midTab,
                        "Reversing tabs redirects the underline from its current position.");
            plugin.menuPadEvents_ = training::menuTraining;
            renderFrames(3, 0.f);
            ImGuiID motionToggle = 0;
            for (const auto* window : ImGui::GetCurrentContext()->Windows) {
                if (window->Active && window->ParentWindow == mainWin && std::string_view(window->Name).find("##menu_content") != std::string_view::npos) {
                    motionToggle = ImHashStr("###menu_animations", 0, window->IDStack.back());
                    break;
                }
            }
            const auto toggle = std::ranges::find(plugin.menuFocus_.items, motionToggle, &training::MenuItem::id);
            ok &= check(motionToggle && toggle != plugin.menuFocus_.items.end(), "Menu Animations takes controller focus.");
            if (toggle != plugin.menuFocus_.items.end()) {
                plugin.menuFocus_.id = toggle->id;
                plugin.menuPadEvents_ = training::menuAccept;
                renderFrames(1);
                ok &= check(!plugin.settings_.menuAnimations, "Accept turns off Ascend's saved menu animation preference.");
            }
            plugin.menuPadEvents_ = training::menuSettings;
            renderFrames(1);
            ok &= check(plugin.menuPage_ == Page::shooting && plugin.menuTabPosition_ == 0.f,
                        "With motion disabled, tab selection and the underline update together.");
            plugin.menuPadEvents_ = training::menuTraining;
            renderFrames(3, 0.f);
            dumpShot("motion_06_reduced.png");
            const auto mouseToggle = std::ranges::find(plugin.menuFocus_.items, motionToggle, &training::MenuItem::id);
            if (mouseToggle != plugin.menuFocus_.items.end()) {
                const auto bounds = *mouseToggle;
                click({(bounds.left + bounds.right) * .5f, (bounds.top + bounds.bottom) * .5f});
                ok &= check(plugin.settings_.menuAnimations, "Clicking Menu Animations turns motion back on.");
                dumpShot("motion_07_enabled.png");
            }
        }

#include "ReplayReview.inl"

        ImGui::DestroyContext();
        CoUninitialize();
        if (ok) {
            std::cout << "UI review layout checks and screenshots passed -> " << outDir.string() << '\n';
        }
        return ok ? 0 : 1;
    }
};

int main(int argc, char** argv)
{
    const std::filesystem::path outDir = argc > 1 ? std::filesystem::path(argv[1])
                                                  : std::filesystem::path("ui-review");
    return UiReviewRunner::run(outDir);
}
