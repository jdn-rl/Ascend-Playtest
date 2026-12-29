// Draws every page of the Ascend app on Windows' software renderer, clicks through it like a player would and saves
// pictures to look at. Nothing here reaches the network, the registry or the player's own files.

#include "../hub/Hub.h"
#include "../hub/KeyPage.h"
#include "ReplayFixtures.h"
#include "ReplayLibrary.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_internal.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <thread>
#include <wincodec.h>

using namespace ascend::hub;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const char* what)
{
    if (ok) return;
    ++failures;
    std::cout << "FAILED: " << what << '\n';
}

bool savePng(const fs::path& path, UINT width, UINT height, const BYTE* pixels, UINT stride)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IWICBitmap> bitmap;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        && SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
        && SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr))
        && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format))
        && SUCCEEDED(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGR, stride, stride * height, const_cast<BYTE*>(pixels), &bitmap))
        && SUCCEEDED(frame->WriteSource(bitmap.Get(), nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

struct Screen {
    static constexpr UINT width = static_cast<UINT>(Hub::width), height = static_cast<UINT>(Hub::height);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> target, copy;
    ComPtr<ID3D11RenderTargetView> view;
    fs::path out;

    explicit Screen(fs::path folder) : out(std::move(folder))
    {
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)))
            throw std::runtime_error("There is no software renderer.");
        D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
        device->CreateTexture2D(&desc, nullptr, &target);
        device->CreateRenderTargetView(target.Get(), nullptr, &view);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        device->CreateTexture2D(&desc, nullptr, &copy);
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {Hub::width, Hub::height};
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.MousePos = {-1.f, -1.f};
        ImGui_ImplDX11_Init(device.Get(), context.Get());
    }
    ~Screen()
    {
        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext();
    }

    void frame(Hub& hub, Input input = {})
    {
        ImGui::GetIO().DeltaTime = 1.f / 30.f;
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        hub.draw(*device.Get(), input);
        ImGui::Render();
        const float black[4]{0, 0, 0, 1};
        context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        context->ClearRenderTargetView(view.Get(), black);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    void frames(Hub& hub, int count, Input input = {}) { while (count-- > 0) frame(hub, input); }
    void shot(Hub& hub, const char* name, Input input = {})
    {
        frames(hub, 30, input); // Everything that moves has settled.
        context->CopyResource(copy.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE pixels{};
        if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &pixels))) return check(false, "The picture can be read back");
        check(savePng(out / name, width, height, static_cast<const BYTE*>(pixels.pData), pixels.RowPitch), "The picture can be saved");
        context->Unmap(copy.Get(), 0);
    }
    void click(Hub& hub, ImVec2 at)
    {
        auto& io = ImGui::GetIO();
        io.MousePos = at;
        frames(hub, 2);
        io.MouseDown[0] = true;
        frames(hub, 2);
        io.MouseDown[0] = false;
        frames(hub, 2);
        io.MousePos = {-1.f, -1.f};
        frames(hub, 2);
    }
    // One press of a controller button.
    void press(Hub& hub, unsigned events)
    {
        frame(hub, {events, true, true});
        frames(hub, 6, {0, true, true});
    }
};

struct Folder {
    fs::path path = fs::temp_directory_path() / ("ascend-hub-review-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code error; fs::remove_all(path, error); }
};

void fill(const fs::path& game, const fs::path& data)
{
    fs::create_directories(game / "DemosEpic");
    fs::create_directories(data / "AscendArenaArtwork");
    const std::array maps{"woods_p", "eurostadium_p", "stadium_p", "neotokyo_standard_p", "cs_p"};
    std::error_code ignored;
    if (const wchar_t* installed = _wgetenv(L"APPDATA"))
        for (const auto* map : maps)
            fs::copy_file(fs::path(installed) / "bakkesmod/bakkesmod/data/AscendArenaPreviews" / (std::string{map} + ".png"),
                          data / "AscendArenaArtwork" / (std::string{map} + ".png"), ignored);
    std::ofstream log(data / "Ascend-match-log.txt");
    for (int i = 0; i < 24; ++i) {
        fixtures::File file;
        const int day = 21 - (i / 3) * 2 - (i > 14 ? 1 : 0);
        char date[32];
        std::snprintf(date, sizeof(date), "2026-12-%02d %02d-%02d-00", day, 21 - i % 3, 10 + i);
        file.date = date;
        file.id = "R" + std::to_string(i);
        file.guid = "G" + std::to_string(i);
        file.map = maps[static_cast<std::size_t>(i) % maps.size()];
        file.teamSize = i % 5 == 4 ? 3 : 2;
        file.blue = (i * 7) % 6;
        file.orange = std::max(0, file.blue + (i % 3 == 0 ? -1 : 1));
        std::ofstream(game / "DemosEpic" / (file.id + ".replay"), std::ios::binary) << file.bytes();
        if (day >= 19) log << ascend::replays::formatMatch({20260000 + 1200 + day, 600 + i, 11, i % 3 == 0 ? 1 : -1,
            i % 3 == 0 ? 9.f : -8.f, file.guid, i % 4 == 2 ? 0 : 13 + i % 7}) << '\n';
    }
    std::ofstream(data / "Ascend-arenas.txt") << "woods_p\tDrift Woods\neurostadium_p\tMannfield\nstadium_p\tDFH Stadium\nneotokyo_standard_p\tNeo Tokyo\ncs_p\tChampions Field\n";
}

SaverStatus signedIn()
{
    SaverStatus status;
    status.signedIn = true;
    status.name = "Jdnn";
    status.lastCheck = std::time(nullptr) - 12 * 60;
    const auto record = [&](const char* id, const char* playlist, const char* result, const char* score, const char* kept, const char* reason) {
        Record out;
        out.guid = id, out.playlist = playlist, out.result = result, out.score = score, out.status = kept, out.reason = reason;
        out.playedAt = std::time(nullptr) - 3600 - 600 * static_cast<long long>(status.recent.size());
        status.recent.push_back(out);
    };
    record("A1", "Ranked 2v2", "WIN", "4-2", "saved", "");
    record("A2", "Ranked 2v2", "LOSS", "1-3", "skipped", "Not a win");
    record("A3", "Casual", "WIN", "6-0", "skipped", "Not ranked");
    record("A4", "Ranked 1v1", "WIN", "3-2", "saved", "");
    record("A5", "Ranked 3v3", "LOSS", "0-1", "failed", "Epic has no replay for this match");
    status.saved = 2;
    return status;
}

int run(const fs::path& out, const fs::path& assets)
{
    fs::create_directories(out);
    Folder root;
    const auto game = root.path / "TAGame", data = root.path / "data", shared = root.path / "shared";
    fs::create_directories(shared);
    fill(game, data);
    Saver saver(root.path / "saver", game / "DemosEpic", {[] { return false; }, {}, [] { return static_cast<long long>(std::time(nullptr)); }, {}});
    Screen screen(out);
    std::vector<std::string> sent;
    std::vector<std::wstring> opened;
    int closed = 0;
    bool reading = false;
    Host host;
    host.engine = [&](const std::string& line) { sent.push_back(line); };
    host.keepOptions = [](const Options&) {};
    host.minimize = [] {};
    host.close = [&] { ++closed; };
    host.toFront = host.gameToFront = [] {};
    host.open = [&](const std::wstring& what) { opened.push_back(what); };
    host.readKey = [&](bool on) { reading = on; };
    Hub hub({assets, data, game, shared}, saver, host);
    const auto asked = [&](std::string_view line) { return std::ranges::find(sent, line) != sent.end(); };
    const auto tab = [&](int which) { screen.click(hub, {451.f + 161.f * which, 44.f}); };
    const auto settle = [&] {
        for (int i = 0; i < 40; ++i) screen.frame(hub);
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        screen.frames(hub, 20);
    };
    hub.tick();
    hub.heard("stores\t1\t1");
    hub.heard("mode\tclosed");
    hub.tick();
    screen.shot(hub, "01_play.png");
    hub.heard("update\t0.7.0");
    screen.shot(hub, "01_play_update.png");
    hub.heard("mode\toffline");
    screen.click(hub, {1085.f, 44.f});
    screen.shot(hub, "01_play_update_confirm.png");
    check(!asked("update"), "The header's Update button asks before installing");
    screen.frame(hub, {training::menuBack});
    screen.frames(hub, 4);
    screen.press(hub, training::menuPlay);
    check(!asked("update"), "Backing out installs nothing");
    screen.click(hub, {1085.f, 44.f});
    screen.press(hub, training::menuPlay);
    check(asked("update"), "Confirming asks the engine to install it");
    hub.heard("update\t");
    hub.heard("mode\tclosed");
    sent.clear();

    // Keyboard and controller reach the same things as the mouse.
    screen.click(hub, {330.f, 240.f});
    check(asked("offline"), "Clicking Play with Ascend starts it");
    hub.heard("switching\toffline");
    hub.heard("step\tClosing Rocket League\tWaiting for it to save.");
    check(hub.switching, "A switch counts as the game still running");
    screen.shot(hub, "02_play_switching.png");
    hub.heard("done\tRocket League is starting with Ascend.");
    hub.heard("mode\toffline");
    check(!hub.switching, "A finished switch is over");
    screen.shot(hub, "03_play_done.png");
    sent.clear();
    screen.frames(hub, 4, {0, true, true});
    screen.press(hub, training::menuRight);
    screen.shot(hub, "04_play_controller.png", {0, true, true});
    screen.press(hub, training::menuAccept);
    check(asked("online"), "The controller can pick Play Online");
    hub.heard("mode\tonline");
    screen.press(hub, training::menuSettings);
    screen.shot(hub, "05_setup.png", {0, true, true});
    screen.press(hub, training::menuAccept);
    screen.shot(hub, "06_login.png");
    check(!reading, "Nothing is read before the login is opened");

    // Tabs work with the mouse, and the login page only opens when asked.
    screen.press(hub, training::menuAccept);
    check(isKeyPage(L"www.epicgames.com/id/api/redirect?clientId=0&responseType=code - Google Chrome"), "Epic's key page is recognized");
    check(!isKeyPage(L"Log in | Epic Games - Google Chrome"), "The login page is left alone");
    check(!isKeyPage(L"www.epicgames.com/id/login?redirectUrl=https://www.epicgames.com/id/api/redirect"), "Also while it loads");
    check(opened.size() == 1 && opened[0].starts_with(L"https://www.epicgames.com/") && reading, "Open Epic Games opens Epic's page in the browser");
    screen.shot(hub, "07_login_waiting.png");
    screen.click(hub, {395.f, 368.f});
    screen.shot(hub, "07_learn_more.png");
    screen.frame(hub, {training::menuEscape});
    screen.frames(hub, 4);
    saver.showStatus(signedIn());
    hub.tick();
    screen.frame(hub);
    tab(1);
    settle();
    screen.click(hub, {970.f, 756.f}); // Launch Rocket League and Watch, with the game online
    screen.shot(hub, "08_restart.png");
    check(!asked("offline"), "Restarting the game is asked first");
    screen.press(hub, training::menuPlay);
    check(asked("offline") && fs::exists(shared / "watch.txt"), "Restart and Watch leaves the replay for the game and starts it");
    hub.heard("switching\toffline");
    hub.heard("done\tRocket League is starting with Ascend.");
    hub.heard("mode\tonline");
    screen.frames(hub, 4);
    screen.shot(hub, "08_replays.png");
    tab(2);
    screen.shot(hub, "09_settings.png");
    {
        const auto press = [&](int key, bool alt) {
            auto& io = ImGui::GetIO();
            io.KeyAlt = alt;
            io.KeysDown[key] = true;
            screen.frame(hub);
            io.KeysDown[key] = false;
            io.KeyAlt = false;
            screen.frames(hub, 2);
        };
        screen.click(hub, {630.f, 422.f}); // The shortcut
        screen.shot(hub, "09_settings_shortcut.png");
        press('K', false);
        check(hub.options.shortcut == defaultShortcut, "A letter by itself is no shortcut");
        press('K', true);
        check(hub.options.shortcut == shortcutKeys(0x1, 'K'), "The pressed keys become the shortcut");
        hub.shortcutTaken = true;
        screen.frames(hub, 2);
        screen.shot(hub, "09_settings_taken.png");
        hub.shortcutTaken = false;
        screen.click(hub, {630.f, 422.f});
        press(VK_ESCAPE, false);
        check(hub.options.shortcut == shortcutKeys(0x1, 'K'), "Escape keeps the old shortcut");
        screen.click(hub, {630.f, 422.f});
        press(VK_BACK, false);
        check(hub.options.shortcut == 0, "Backspace turns the shortcut off");
    }
    check(ImGui::GetIO().DisplaySize.x == Hub::width, "The page keeps its size");
    screen.click(hub, {666.f, 751.f}); // Ranked matches
    check(saver.config().filters.rankedOnly, "Ranked matches can be picked");
    screen.shot(hub, "10_settings_ranked.png");
    screen.click(hub, {500.f, 751.f}); // All matches
    check(!saver.config().filters.rankedOnly, "And all matches again");
    tab(1);
    for (auto change : {0, 1, 2}) {
        auto status = signedIn();
        if (change == 0) status.busy = "Saving 3 of 5...";
        if (change == 1) status.error = "Couldn't reach Epic. Trying again in 5 minutes.";
        if (change == 2) status.gameRunning = true, status.unsaved = 4;
        saver.showStatus(status);
        screen.shot(hub, change == 0 ? "11_replays_busy.png" : change == 1 ? "12_replays_error.png" : "13_replays_game_open.png");
    }
    saver.showStatus(signedIn());
    screen.frames(hub, 3);
    screen.click(hub, {536.f, 185.f}); // Calendar
    screen.shot(hub, "18_calendar.png");
    screen.shot(hub, "19_calendar_controller.png", {0, true, true});
    screen.frame(hub, {training::menuEscape});
    screen.frames(hub, 4);
    screen.click(hub, {1215.f, 130.f}); // The account
    screen.shot(hub, "14_account.png");
    screen.frame(hub, {training::menuEscape});
    screen.frames(hub, 4);
    check(ImGui::GetCurrentContext()->OpenPopupStack.empty() && saver.status().signedIn, "Escape leaves the account signed in");
    screen.click(hub, {1080.f, 130.f}); // Recent Matches
    screen.shot(hub, "14_recent.png");
    check(ImGui::GetTopMostPopupModal() || !ImGui::GetCurrentContext()->OpenPopupStack.empty(), "Recent Matches opens");
    screen.frame(hub, {training::menuEscape});
    screen.frames(hub, 4);
    check(ImGui::GetCurrentContext()->OpenPopupStack.empty(), "Escape closes Recent Matches");
    screen.shot(hub, "15_replays_controller.png", {0, true, true});

    // The look is shared with the game: a change made there shows here.
    {
        ascend::MenuLook look;
        look.accent = 3;
        look.christmas = true;
        std::ofstream(shared / "menu.txt") << look.text();
    }
    hub.tick();
    check(hub.look().accent == 3 && hub.look().christmas, "The game's menu look is followed");
    screen.shot(hub, "16_christmas.png");
    hub.show(Page::play);
    screen.shot(hub, "17_christmas_play.png");

    // Closing hides, and Escape on the first page does nothing.
    screen.click(hub, {1267.f, 44.f});
    check(closed == 1, "The X closes the window");
    sent.clear();
    for (int i = 0; i < 18; ++i) {
        auto status = signedIn();
        status.unsaved = i + 1;
        saver.showStatus(status);
        hub.heard("match\tAAAAAAAA-0000-0000-0000-0000000000" + std::to_string(10 + i));
        check(std::ranges::any_of(sent, [](const auto& line) { return line.starts_with("card"); }) == (i >= 17), "The 20-match card starts at 18");
    }
    return failures;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (std::string_view{argv[1]} == "--key") { // By hand, with a browser showing a page like Epic's: is this key found?
        for (int i = 0; i < 20; ++i, Sleep(400)) {
            std::string found;
            EnumWindows([](HWND window, LPARAM out) -> BOOL {
                auto& found = *reinterpret_cast<std::string*>(out);
                if (IsWindowVisible(window)) found = keyOn(window);
                return found.empty();
            }, reinterpret_cast<LPARAM>(&found));
            if (found.empty()) continue;
            std::cout << "after " << i + 1 << " looks: " << (found == argv[2] ? "the right key" : "another key") << '\n';
            return found != argv[2];
        }
        std::cout << "no key found\n";
        return 1;
    }
    try {
        const int failed = run(argv[1], argv[2]);
        if (!failed) std::cout << "The Ascend app's checks and pictures passed\n";
        return failed ? 1 : 0;
    } catch (const std::exception& e) {
        std::cout << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
