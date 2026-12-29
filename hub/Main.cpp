// Ascend.exe: the window, the tray icon, the launcher engine and everything else the app needs from Windows.

#include "Hub.h"
#include "Http.h"
#include "KeyPage.h"

#include "WinMmControllers.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <dwmapi.h>
#include <dxgi1_3.h>
#include <mutex>
#include <ranges>
#include <shellapi.h>
#include <shlobj.h>
#include <string_view>
#include <thread>
#include <tlhelp32.h>
#include <windows.h>
#include <windowsx.h>
#include <xinput.h>

IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

#include "PadButtons.inl"

using namespace ascend::hub;
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t approvedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
#if BT_PLAYTEST_BUILD
constexpr wchar_t ownKey[] = L"Software\\Ascend Playtest\\Launcher"; // The game's menu looks for the app here.
constexpr wchar_t appTitle[] = L"Ascend"; // "Playtest" is written under the wordmark.
constexpr wchar_t appRunName[] = L"Ascend Playtest";
constexpr wchar_t appModelId[] = L"Ascend.Hub.Playtest";
constexpr wchar_t hubMutexName[] = L"Local\\Ascend.Hub.Playtest";
constexpr wchar_t hubTrialMutexName[] = L"Local\\Ascend.Hub.Playtest.Trial";
constexpr wchar_t hubWindowClass[] = L"AscendHubPlaytest";
constexpr wchar_t hubTrialWindowClass[] = L"AscendHubPlaytestTrial";
constexpr wchar_t quitMessageName[] = L"Ascend.Launcher.Playtest.Quit";
#else
constexpr wchar_t ownKey[] = L"Software\\Ascend\\Launcher"; // The game's menu looks for the app here.
constexpr wchar_t appTitle[] = L"Ascend";
constexpr wchar_t appRunName[] = L"Ascend";
constexpr wchar_t appModelId[] = L"Ascend.Hub";
constexpr wchar_t hubMutexName[] = L"Local\\Ascend.Hub";
constexpr wchar_t hubTrialMutexName[] = L"Local\\Ascend.Hub.Trial";
constexpr wchar_t hubWindowClass[] = L"AscendHub";
constexpr wchar_t hubTrialWindowClass[] = L"AscendHubTrial";
constexpr wchar_t quitMessageName[] = L"Ascend.Launcher.Quit";
#endif
constexpr UINT trayMessage = WM_APP + 1, wakeMessage = WM_APP + 2;

// ---- Registry ----

std::wstring readText(const wchar_t* key, const wchar_t* name)
{
    wchar_t text[1024]{};
    DWORD bytes = sizeof(text);
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, text, &bytes) == ERROR_SUCCESS ? text : std::wstring{};
}
DWORD readNumber(const wchar_t* key, const wchar_t* name, DWORD otherwise)
{
    DWORD value = otherwise, bytes = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes);
    return value;
}
void writeText(const wchar_t* key, const wchar_t* name, const std::wstring& text)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, text.c_str(), static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
}
void writeNumber(const wchar_t* key, const wchar_t* name, DWORD value) { RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_DWORD, &value, sizeof(value)); }
void forget(const wchar_t* key, const wchar_t* name) { RegDeleteKeyValueW(HKEY_CURRENT_USER, key, name); }

unsigned savedShortcut(const wchar_t* key)
{
    constexpr DWORD none = 0xFFFFFFFF;
    if (const DWORD keys = readNumber(key, L"ShortcutKeys", none); keys != none) return keys;
    return oldShortcuts[std::min<DWORD>(readNumber(key, L"Shortcut", 1), oldShortcuts.size() - 1)];
}

// Windows never says who holds a shortcut. The one case Ascend can tell is another edition of itself.
std::string shortcutHolderOf(unsigned keys)
{
    struct Edition { const wchar_t *window, *settings; const char* name; };
    for (const auto& other : {Edition{L"AscendHub", L"Software\\Ascend\\Launcher", "Your other Ascend app"},
                              Edition{L"AscendHubPlaytest", L"Software\\Ascend Playtest\\Launcher", "Ascend Playtest"}}) {
        DWORD owner = 0;
        const HWND window = FindWindowW(other.window, nullptr);
        if (window) GetWindowThreadProcessId(window, &owner);
        if (window && owner != GetCurrentProcessId() && savedShortcut(other.settings) == keys) return other.name;
    }
    return {};
}

// Windows' own startup list is the setting, so Task Manager and Ascend never disagree.
bool startsWithWindows(const wchar_t* name)
{
    if (readText(runKey, name).empty()) return false;
    BYTE approved[16]{};
    DWORD bytes = sizeof(approved);
    return RegGetValueW(HKEY_CURRENT_USER, approvedKey, name, RRF_RT_REG_BINARY, nullptr, approved, &bytes) != ERROR_SUCCESS || !(approved[0] & 1);
}

// ---- Processes and windows ----

fs::path ownPath()
{
    wchar_t path[2048]{};
    GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    return path;
}

fs::path pathOf(DWORD process)
{
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    if (!handle) return {};
    wchar_t path[2048]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    const bool read = QueryFullProcessImageNameW(handle, 0, path, &size);
    CloseHandle(handle);
    return read ? fs::path{path} : fs::path{};
}

std::vector<DWORD> processes(std::initializer_list<const wchar_t*> names)
{
    std::vector<DWORD> out;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry))
        for (const auto* name : names)
            if (!_wcsicmp(entry.szExeFile, name)) out.push_back(entry.th32ProcessID);
    CloseHandle(all);
    return out;
}

HWND gameWindow()
{
    struct Search { std::vector<DWORD> ids; HWND found; } search{processes({L"RocketLeague.exe"}), nullptr};
    if (search.ids.empty()) return nullptr;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(data);
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        RECT size{};
        if (std::ranges::find(search.ids, owner) == search.ids.end() || !IsWindowVisible(window) || !GetWindowRect(window, &size)
            || size.right - size.left < 300) return TRUE;
        search.found = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

// Windows only lets the app in front hand over the front, so this borrows its input queue for a moment.
void bringToFront(HWND window)
{
    if (!window) return;
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    const HWND front = GetForegroundWindow();
    if (front == window) return;
    const DWORD self = GetCurrentThreadId(), other = front ? GetWindowThreadProcessId(front, nullptr) : 0;
    const bool joined = other && other != self && AttachThreadInput(self, other, TRUE);
    BringWindowToTop(window);
    SetForegroundWindow(window);
    if (joined) AttachThreadInput(self, other, FALSE);
    if (GetForegroundWindow() != window) {
        FLASHWINFO flash{sizeof(flash), window, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0};
        FlashWindowEx(&flash);
    }
}

void end(const fs::path& exe)
{
    std::error_code error;
    for (const auto id : processes({exe.filename().c_str()}))
        if (fs::equivalent(pathOf(id), exe, error))
            if (const HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, id)) {
                TerminateProcess(process, 0);
                WaitForSingleObject(process, 3000);
                CloseHandle(process);
            }
}

fs::path folderOf(const KNOWNFOLDERID& id)
{
    PWSTR path = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

// ---- The launcher engine ----

class Engine {
public:
    explicit Engine(std::function<void(std::string)> heard) : heard_(std::move(heard)) {}
    ~Engine() { stop(); }

    bool start(const fs::path& exe)
    {
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        HANDLE theirIn = nullptr, theirOut = nullptr;
        if (!CreatePipe(&theirIn, &in_, &inherit, 0) || !CreatePipe(&out_, &theirOut, &inherit, 0)) return false;
        SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = theirIn;
        startup.hStdOutput = startup.hStdError = theirOut;
        PROCESS_INFORMATION process{};
        auto command = L"\"" + exe.wstring() + L"\" --engine";
        const bool started = CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                            exe.parent_path().c_str(), &startup, &process);
        CloseHandle(theirIn);
        CloseHandle(theirOut);
        if (!started) return false;
        CloseHandle(process.hThread);
        process_ = process.hProcess;
        reader_ = std::thread([this] { read(); });
        return true;
    }

    // Safe from any thread.
    void say(const std::string& line)
    {
        std::lock_guard lock(mutex_);
        if (!in_) return;
        const auto text = line + "\n";
        DWORD written = 0;
        WriteFile(in_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    }

    // Closing its input ends it, once it has put back anything it was in the middle of.
    void stop()
    {
        {
            std::lock_guard lock(mutex_);
            if (in_) CloseHandle(std::exchange(in_, nullptr));
        }
        if (process_) {
            WaitForSingleObject(process_, 15000);
            CloseHandle(std::exchange(process_, nullptr));
        }
        if (reader_.joinable()) {
            CancelSynchronousIo(reader_.native_handle());
            reader_.join();
        }
        if (out_) CloseHandle(std::exchange(out_, nullptr));
    }

private:
    void read()
    {
        std::string text;
        char buffer[1024];
        for (DWORD got = 0; ReadFile(out_, buffer, sizeof(buffer), &got, nullptr) && got;) {
            text.append(buffer, got);
            for (std::size_t end; (end = text.find('\n')) != std::string::npos; text.erase(0, end + 1)) {
                auto line = text.substr(0, end);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                heard_(std::move(line));
            }
        }
        heard_("gone");
    }

    std::function<void(std::string)> heard_;
    std::mutex mutex_;
    HANDLE in_ = nullptr, out_ = nullptr, process_ = nullptr;
    std::thread reader_;
};

// ---- The app ----

class App {
public:
    int run(HINSTANCE instance, const std::vector<std::wstring>& arguments);

private:
    struct Later { enum Kind { engine, key, argument } kind; std::string text; };

    static LRESULT CALLBACK route(HWND window, UINT message, WPARAM wide, LPARAM data);
    LRESULT handle(HWND window, UINT message, WPARAM wide, LPARAM data);
    void later(Later::Kind kind, std::string text) // From any thread. Read by the main loop, never in the middle of a frame.
    {
        std::lock_guard lock(mutex_);
        waiting_.push_back({kind, std::move(text)});
        PostMessageW(window_, wakeMessage, 0, 0);
    }
    void catchUp();
    void engineSaid(const std::string& line);
    void asked(const std::string& argument);

    bool createDevice();
    void createTarget();
    void place();
    void fit(UINT dpi);
    void showWindow(bool activate);
    void hideWindow();
    void frame();
    void readPad(std::chrono::steady_clock::time_point now);

    void tray(DWORD action);
    void trayMenu();
    void say(const wchar_t* title, const wchar_t* text);
    void takeIcon(const fs::path& file);
    void retireOldApps();
    void takeShortcut(unsigned keys);
    void readClipboard();

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    bool trial_ = false; // Runs apart from the installed app: its own folders, no launcher engine, nothing in the registry.
    float scale_ = 1.f;
    int wide_ = 0, tall_ = 0;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain1> chain_;
    ComPtr<ID3D11RenderTargetView> target_;

    std::unique_ptr<Saver> saver_;
    std::unique_ptr<Hub> hub_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<KeyPage> keyPage_;
    int engineStarts_ = 0;
    unsigned shortcut_ = 0; // The one Windows was last asked for.
    fs::path engineFile_;

    std::mutex mutex_;
    std::vector<Later> waiting_;
    std::atomic<bool> switching_ = false;
    bool hiddenForSwitch_ = false, quitting_ = false, placed_ = false;

    training::MenuPad pad_;
    Input input_;
    std::chrono::steady_clock::time_point lastInput_{}, padCheck_{};
    POINT lastMouse_{};

    UINT taskbarCreated_ = 0, launcherQuit_ = 0;
    HICON icon_ = nullptr, smallIcon_ = nullptr;
};

App* app = nullptr;

bool App::createDevice()
{
    target_.Reset();
    chain_.Reset();
    context_.Reset();
    device_.Reset();
    for (const auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_)))
            break;
    ComPtr<IDXGIDevice1> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (!device_ || FAILED(device_.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;
    dxgi->SetMaximumFrameLatency(1);
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(wide_);
    desc.Height = static_cast<UINT>(tall_);
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(factory->CreateSwapChainForHwnd(device_.Get(), window_, &desc, nullptr, nullptr, &chain_))) return false;
    factory->MakeWindowAssociation(window_, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    createTarget();
    return target_ != nullptr;
}

void App::createTarget()
{
    ComPtr<ID3D11Texture2D> back;
    if (chain_ && SUCCEEDED(chain_->GetBuffer(0, IID_PPV_ARGS(&back)))) device_->CreateRenderTargetView(back.Get(), nullptr, &target_);
}

// The page is always the same size to draw on. Bigger text in Windows scales the picture, and a small screen shrinks it.
void App::fit(UINT dpi)
{
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const float free_x = static_cast<float>(monitor.rcWork.right - monitor.rcWork.left), free_y = static_cast<float>(monitor.rcWork.bottom - monitor.rcWork.top);
    scale_ = std::min({static_cast<float>(dpi) / 96.f, free_x * .98f / Hub::width, free_y * .98f / Hub::height});
    wide_ = static_cast<int>(std::lround(Hub::width * scale_));
    tall_ = static_cast<int>(std::lround(Hub::height * scale_));
    if (hub_) hub_->sharpen(scale_);
}

void App::place()
{
    if (std::exchange(placed_, true)) return;
    POINT mouse{};
    GetCursorPos(&mouse);
    MONITORINFO monitor{sizeof(monitor)};
    const auto screen = MonitorFromPoint(mouse, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(screen, &monitor);
    // Moving it first gives the window that screen's scale.
    SetWindowPos(window_, nullptr, monitor.rcWork.left + 40, monitor.rcWork.top + 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    fit(GetDpiForWindow(window_));
    SetWindowPos(window_, nullptr, (monitor.rcWork.left + monitor.rcWork.right - wide_) / 2, (monitor.rcWork.top + monitor.rcWork.bottom - tall_) / 2,
                 wide_, tall_, SWP_NOZORDER | SWP_NOACTIVATE);
}

void App::showWindow(bool activate)
{
    place();
    if (!IsWindowVisible(window_)) {
        hub_->opened();
        if (engine_) engine_->say("look"); // For a newer version.
    }
    ShowWindow(window_, IsIconic(window_) ? SW_RESTORE : activate ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (activate) bringToFront(window_);
    lastInput_ = std::chrono::steady_clock::now();
}

void App::hideWindow()
{
    if (hub_) hub_->stopRecording();
    ShowWindow(window_, SW_HIDE);
}

// ---- The keyboard shortcut ----

void App::takeShortcut(unsigned keys)
{
    shortcut_ = keys;
    UnregisterHotKey(window_, 1);
    hub_->shortcutTaken = keys && !RegisterHotKey(window_, 1, keys >> 16 | MOD_NOREPEAT, keys & 0xFFFF);
    hub_->shortcutHolder = hub_->shortcutTaken ? shortcutHolderOf(keys) : std::string{};
}

// ---- Tray ----

void App::tray(DWORD action)
{
    NOTIFYICONDATAW data{sizeof(data)};
    data.hWnd = window_;
    data.uID = 1;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = trayMessage;
    data.hIcon = smallIcon_;
    wcscpy_s(data.szTip, appTitle);
    Shell_NotifyIconW(action, &data);
    if (action == NIM_ADD) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
}

void App::say(const wchar_t* title, const wchar_t* text)
{
    NOTIFYICONDATAW data{sizeof(data)};
    data.hWnd = window_;
    data.uID = 1;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_RESPECT_QUIET_TIME;
    data.hBalloonIcon = icon_;
    wcscpy_s(data.szInfoTitle, title);
    wcscpy_s(data.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void App::trayMenu()
{
    const HMENU menu = CreatePopupMenu();
    enum { open = 1, offline, online, quit };
    const UINT playable = MF_STRING | (switching_ ? MF_GRAYED : 0);
    AppendMenuW(menu, MF_STRING, open, L"Open Ascend");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, playable, offline, L"Play with Ascend");
    AppendMenuW(menu, playable, online, L"Play Online");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, quit, L"Quit");
    SetMenuDefaultItem(menu, open, FALSE);
    POINT at{};
    GetCursorPos(&at);
    SetForegroundWindow(window_); // Otherwise a click elsewhere wouldn't close the menu.
    const int picked = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window_, nullptr);
    DestroyMenu(menu);
    if (picked == open) showWindow(true);
    else if (picked == offline && engine_) engine_->say("offline");
    else if (picked == online && engine_) engine_->say("online");
    else if (picked == quit) quitting_ = true;
}

void App::takeIcon(const fs::path& file)
{
    const auto load = [&](int size) {
        return static_cast<HICON>(LoadImageW(nullptr, file.c_str(), IMAGE_ICON, GetSystemMetrics(size), GetSystemMetrics(size), LR_LOADFROMFILE));
    };
    const HICON large = load(SM_CXICON), small_ = load(SM_CXSMICON);
    if (!large || !small_) {
        if (large) DestroyIcon(large);
        if (small_) DestroyIcon(small_);
        return;
    }
    SendMessageW(window_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large));
    SendMessageW(window_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small_));
    const HICON oldLarge = std::exchange(icon_, large), oldSmall = std::exchange(smallIcon_, small_);
    tray(NIM_MODIFY);
    if (oldLarge) DestroyIcon(oldLarge);
    if (oldSmall) DestroyIcon(oldSmall);
}

// ---- What came in ----

void App::catchUp()
{
    std::vector<Later> now;
    {
        std::lock_guard lock(mutex_);
        now.swap(waiting_);
    }
    for (const auto& one : now) {
        if (one.kind == Later::key) hub_->gotKey(one.text);
        else if (one.kind == Later::argument) asked(one.text);
        else engineSaid(one.text);
    }
}

void App::engineSaid(const std::string& line)
{
    if (line == "gone") {
        if (quitting_) return;
        if (switching_) hub_->heard("failed\tSomething stopped the switch. Try again.");
        switching_ = false;
        engine_->stop();
        // Whatever ended it once may do so again, so this gives up after a few.
        if (++engineStarts_ < 4 && engine_->start(engineFile_)) hub_->engineStarted();
        else hub_->heard("failed\tAscend's launcher stopped. Close Ascend from the tray and open it again.");
        if (engineStarts_ < 4) engine_->say("shortcuts\t" + narrow(ownPath().wstring()));
        return;
    }
    if (line.starts_with("icon\t")) return takeIcon(widen(line.substr(5)));
    hub_->heard(line);
    switching_ = hub_->switching.load();
    // A small card of its own shows how a switch is going, over whatever is on the screen.
    if (line.starts_with("switching")) {
        hiddenForSwitch_ = IsWindowVisible(window_);
        hideWindow();
    } else if (line.starts_with("failed")) showWindow(false);
    else if (line.starts_with("cancelled") && hiddenForSwitch_) showWindow(false);
}

void App::asked(const std::string& argument)
{
    if (argument == "--online" || argument == "--offline") {
        if (engine_) engine_->say(argument.substr(2));
    } else if (argument == "--replays") {
        hub_->show(Page::replays);
        showWindow(true);
    } else if (argument == "--update" || argument == "--look") {
        // From the game's menu: install the newer version, or look for one now.
        if (engine_) engine_->say(argument.substr(2));
    } else if (argument != "--tray") showWindow(true);
}

void App::readClipboard()
{
    if (!keyPage_->reading() || GetForegroundWindow() == window_ || !OpenClipboard(window_)) return;
    std::string code;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(data))) {
            const std::wstring_view all{text};
            if (all.size() < 20000) code = findCode(narrow(all)); // Only the whole page. A bare code could be anything.
            GlobalUnlock(data);
        }
    CloseClipboard();
    if (!code.empty()) later(Later::key, code);
}

// Ascend Launcher and Ascend Replays are part of this app now.
void App::retireOldApps()
{
#if !BT_PLAYTEST_BUILD
    PostMessageW(HWND_BROADCAST, launcherQuit_, 0, 0);
    // The first launchers don't know that message.
    if (const fs::path launcher = readText(ownKey, L"Path"); !_wcsicmp(launcher.filename().c_str(), L"AscendLauncher.exe")) {
        for (int i = 0; i < 20 && !processes({L"AscendLauncher.exe"}).empty(); ++i) Sleep(100);
        end(launcher);
    }
    const bool started = startsWithWindows(L"AscendLauncher") || startsWithWindows(L"AscendReplays");
    for (const auto* name : {L"AscendLauncher", L"AscendReplays"}) {
        forget(runKey, name);
        forget(approvedKey, name);
    }
    if (started && readText(runKey, appRunName).empty()) writeText(runKey, appRunName, L"\"" + ownPath().wstring() + L"\" --tray");
    const fs::path replays = readText(L"Software\\Ascend\\Replays", L"Path");
    if (!replays.empty()) {
        end(replays);
        forget(L"Software\\Ascend\\Replays", L"Path");
    }
#endif
}

// ---- Input and drawing ----

void App::readPad(std::chrono::steady_clock::time_point now)
{
    const bool focused = GetForegroundWindow() == window_;
    bool xinput = false;
    float stick = 0.f;
    std::uint16_t shot = 0;
    const auto buttons = focused ? pressedControllerButtons(xinput, stick, shot, now) : 0u;
    const auto events = pad_.update(menuPadButtons(buttons), focused, now);
    input_.scroll = focused ? stick : 0.f;
    if (events || stick != 0.f) {
        if (!input_.controller || now - padCheck_ > std::chrono::seconds(5)) {
            input_.playStation = hasPlayStationPad();
            padCheck_ = now;
        }
        input_.controller = true;
        input_.events |= events;
        lastInput_ = now;
    }
}

void App::frame()
{
    if (!device_ && !createDevice()) return;
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {Hub::width, Hub::height};
    POINT mouse{};
    GetCursorPos(&mouse);
    const bool over = GetCapture() == window_ || WindowFromPoint(mouse) == window_;
    if (mouse.x != lastMouse_.x || mouse.y != lastMouse_.y) {
        lastMouse_ = mouse;
        if (over && GetForegroundWindow() == window_) input_.controller = false;
    }
    ScreenToClient(window_, &mouse);
    io.MousePos = over ? ImVec2{static_cast<float>(mouse.x) / scale_, static_cast<float>(mouse.y) / scale_} : ImVec2{-FLT_MAX, -FLT_MAX};
    // Enter presses what the arrow keys have reached. The Replays page gives Enter its own meaning.
    const bool enter = io.KeysDown[VK_RETURN] && !io.WantTextInput && hub_->page() != Page::replays;
    const bool space = io.KeysDown[VK_SPACE];
    io.KeysDown[VK_SPACE] = space || enter;
    ImGui::NewFrame();
    io.KeysDown[VK_SPACE] = space;
    hub_->draw(*device_.Get(), input_);
    input_.events = 0;
    input_.side = 0;
    ImGui::Render();
    auto& data = *ImGui::GetDrawData();
    if (scale_ != 1.f) {
        for (int i = 0; i < data.CmdListsCount; ++i)
            for (auto& vertex : data.CmdLists[i]->VtxBuffer) vertex.pos = {vertex.pos.x * scale_, vertex.pos.y * scale_};
        data.ScaleClipRects({scale_, scale_});
        data.DisplaySize = {static_cast<float>(wide_), static_cast<float>(tall_)};
    }
    if (!target_) createTarget();
    if (!target_) return;
    const float black[4]{.03f, .03f, .035f, 1.f};
    context_->OMSetRenderTargets(1, target_.GetAddressOf(), nullptr);
    context_->ClearRenderTargetView(target_.Get(), black);
    ImGui_ImplDX11_RenderDrawData(&data);
    const HRESULT shown = chain_->Present(1, 0);
    if (shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET) { // A driver update, or the graphics card went to sleep.
        ImGui_ImplDX11_Shutdown();
        if (createDevice()) ImGui_ImplDX11_Init(device_.Get(), context_.Get());
        else quitting_ = true;
    }
}

LRESULT CALLBACK App::route(HWND window, UINT message, WPARAM wide, LPARAM data)
{
    return app ? app->handle(window, message, wide, data) : DefWindowProcW(window, message, wide, data);
}

LRESULT App::handle(HWND window, UINT message, WPARAM wide, LPARAM data)
{
    if (message == taskbarCreated_ && taskbarCreated_) {
        tray(NIM_ADD);
        return 0;
    }
    if (message == launcherQuit_ && launcherQuit_ && !trial_) { // Setup, before it replaces the files. Its own start-up call arrives before the window does.
        quitting_ = true;
        return 0;
    }
    if (ImGui::GetCurrentContext()) ImGui_ImplWin32_WndProcHandler(window, message, wide, data);
    if ((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || (message >= WM_KEYFIRST && message <= WM_KEYLAST)) lastInput_ = std::chrono::steady_clock::now();
    switch (message) {
    case WM_NCHITTEST:
        if (hub_ && hub_->dragging()) return HTCAPTION;
        return HTCLIENT;
    case WM_NCCALCSIZE: return 0; // No frame. The menu draws its own.
    case WM_NCACTIVATE: return DefWindowProcW(window, message, wide, -1);
    case WM_ERASEBKGND: return 1;
    case WM_ACTIVATE: // Keys can't be recorded from another window, so the shortcut goes back.
        if (LOWORD(wide) == WA_INACTIVE && hub_) hub_->stopRecording();
        break;
    case WM_SYSCOMMAND: // Alt on its own would otherwise swallow the next key.
        if ((wide & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_KEYDOWN:
        if (wide == VK_ESCAPE) input_.events |= training::menuEscape;
        if (wide == VK_RETURN) input_.events |= training::menuEnter;
        input_.controller = false;
        break;
    case WM_XBUTTONDOWN:
        input_.side = GET_XBUTTON_WPARAM(wide) == XBUTTON1 ? -1 : 1;
        return TRUE;
    case WM_SETCURSOR:
        if (LOWORD(data) == HTCAPTION) SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return TRUE;
    case WM_SIZE:
        if (chain_ && wide != SIZE_MINIMIZED && LOWORD(data) && HIWORD(data)) {
            target_.Reset();
            context_->OMSetRenderTargets(0, nullptr, nullptr);
            chain_->ResizeBuffers(0, LOWORD(data), HIWORD(data), DXGI_FORMAT_UNKNOWN, 0);
            createTarget();
        }
        return 0;
    case WM_DPICHANGED: {
        const auto& wanted = *reinterpret_cast<const RECT*>(data);
        fit(HIWORD(wide));
        SetWindowPos(window, nullptr, wanted.left, wanted.top, wide_, tall_, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_COPYDATA: {
        const auto& sent = *reinterpret_cast<const COPYDATASTRUCT*>(data);
        if (sent.dwData != 0x41534345 || sent.cbData > 200) return FALSE;
        later(Later::argument, {static_cast<const char*>(sent.lpData), sent.cbData});
        return TRUE;
    }
    case WM_HOTKEY: showWindow(true); return 0;
    case WM_CLIPBOARDUPDATE:
        if (keyPage_) readClipboard();
        return 0;
    case trayMessage:
        if (LOWORD(data) == NIN_SELECT || LOWORD(data) == NIN_KEYSELECT || LOWORD(data) == NIN_BALLOONUSERCLICK) showWindow(true);
        else if (LOWORD(data) == WM_CONTEXTMENU) trayMenu();
        return 0;
    case wakeMessage: return 0;
    case WM_CLOSE: // Closing only puts it away. The tray's Quit ends it.
        hideWindow();
        if (!trial_ && !readNumber(ownKey, L"TrayShown", 0)) {
            writeNumber(ownKey, L"TrayShown", 1);
            say((std::wstring(appTitle) + L" is still running").c_str(), L"Open it again or quit from its icon here.");
        }
        return 0;
    case WM_ENDSESSION:
        if (wide) quitting_ = true;
        return 0;
    case WM_DESTROY: return 0;
    }
    return DefWindowProcW(window, message, wide, data);
}

int App::run(HINSTANCE instance, const std::vector<std::wstring>& arguments)
{
    app = this;
    instance_ = instance;
    fs::path trialFolder;
    std::string argument = arguments.empty() ? "" : narrow(arguments[0]);
    if (argument == "--trial" && arguments.size() > 1) {
        trial_ = true;
        trialFolder = arguments[1];
        argument = arguments.size() > 2 ? narrow(arguments[2]) : "";
    }
    const wchar_t* windowClass = trial_ ? hubTrialWindowClass : hubWindowClass;
    const HANDLE single = CreateMutexW(nullptr, TRUE, trial_ ? hubTrialMutexName : hubMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // The other one may still be opening its window.
        HWND other = nullptr;
        for (int i = 0; i < 50 && !(other = FindWindowW(windowClass, nullptr)); ++i) Sleep(100);
        if (other) {
            DWORD owner = 0;
            GetWindowThreadProcessId(other, &owner);
            AllowSetForegroundWindow(owner);
            COPYDATASTRUCT send{0x41534345, static_cast<DWORD>(argument.size()), argument.data()};
            SendMessageTimeoutW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&send), SMTO_ABORTIFHUNG, 5000, nullptr);
        }
        return 0;
    }
    if (argument == "--look") { // The game's menu asking for updates while Ascend is closed. The engine looks and leaves.
        const auto engine = ownPath().parent_path() / L"AscendEngine.exe";
        auto command = L"\"" + engine.wstring() + L"\" --look";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(engine.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
        return 0;
    }

    launcherQuit_ = RegisterWindowMessageW(quitMessageName);
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    if (!trial_) {
        SetCurrentProcessExplicitAppUserModelID(appModelId);
        retireOldApps();
        writeText(ownKey, L"Path", ownPath().wstring());
        writeText(ownKey, L"Version", L"" ASCEND_VERSION);
    }

    const auto here = ownPath().parent_path();
    const auto tagame = folderOf(FOLDERID_Documents) / L"My Games" / L"Rocket League" / L"TAGame";
    const auto local = folderOf(FOLDERID_LocalAppData);
    const auto bakkesData = folderOf(FOLDERID_RoamingAppData) / L"bakkesmod" / L"bakkesmod" / L"data";
#if BT_PLAYTEST_BUILD
    const auto appDataFolder = bakkesData / L"AscendPlaytest";
    {
        std::error_code dirError;
        fs::create_directories(appDataFolder, dirError);
    }
    Hub::Folders folders{here / L"assets", appDataFolder, tagame, trial_ ? trialFolder : ascend::sharedFolder()};
#else
    Hub::Folders folders{here / L"assets", bakkesData, tagame, trial_ ? trialFolder : ascend::sharedFolder()};
#endif

    icon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    smallIcon_ = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    WNDCLASSEXW kind{sizeof(kind)};
    kind.lpfnWndProc = route;
    kind.hInstance = instance;
    kind.hIcon = icon_;
    kind.hIconSm = smallIcon_;
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.lpszClassName = windowClass;
    RegisterClassExW(&kind);
    wide_ = static_cast<int>(Hub::width);
    tall_ = static_cast<int>(Hub::height);
    window_ = CreateWindowExW(WS_EX_APPWINDOW, windowClass, appTitle, WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, 0, 0, wide_, tall_, nullptr, nullptr, instance, nullptr);
    if (!window_) return 1;
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    const MARGINS shadow{0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(window_, &shadow);
    if (!createDevice()) {
        MessageBoxW(nullptr, L"Ascend couldn't start Windows graphics. Updating your graphics driver usually fixes this.", L"Ascend", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplWin32_Init(window_);
    ImGui_ImplDX11_Init(device_.Get(), context_.Get());
    training::prepareMenuSound(bakkesData);

    Host host;
    host.engine = [this](const std::string& line) {
        if (engine_) engine_->say(line == "desktop" ? "desktop\t" + narrow(ownPath().wstring()) : line);
    };
    host.keepOptions = [this](const Options& options) {
        if (trial_) return;
        if (options.shortcut != shortcut_) takeShortcut(options.shortcut);
        writeNumber(ownKey, L"ShortcutKeys", options.shortcut);
        writeNumber(ownKey, L"ButtonInGame", options.button);
        writeNumber(ownKey, L"PlayThroughSteam", options.steam);
        forget(approvedKey, appRunName);
        if (options.startWithWindows) writeText(runKey, appRunName, L"\"" + ownPath().wstring() + L"\" --tray");
        else forget(runKey, appRunName);
    };
    host.minimize = [this] { ShowWindow(window_, SW_MINIMIZE); };
    host.close = [this] { PostMessageW(window_, WM_CLOSE, 0, 0); };
    host.toFront = [this] { showWindow(true); };
    host.gameToFront = [] { bringToFront(gameWindow()); };
    host.open = [](const std::wstring& what) { ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
    host.recordShortcut = [this](bool on) {
        if (!trial_) takeShortcut(on ? 0 : hub_->options.shortcut);
    };
    host.readKey = [this](bool on) {
        if (on) keyPage_->start();
        else keyPage_->stop();
    };
    Saver::Hooks hooks;
    // A game that is only restarting hasn't been closed for good, and a check would sign it out on its way back up.
    hooks.gameRunning = [this] { return switching_ || !processes({L"RocketLeague.exe", L"RocketLeague_EAC.exe"}).empty(); };
    hooks.savedAfterGame = [this](int count) {
        if (count > 0 && engine_) engine_->say("card\t" + std::to_string(count) + (count == 1 ? " replay saved" : " replays saved") + "\t");
    };
    hooks.now = [] { return static_cast<long long>(std::time(nullptr)); };
    hooks.matchLog = folders.data / L"Ascend-match-log.txt";
    keyPage_ = std::make_unique<KeyPage>([this](std::string code) { later(Later::key, std::move(code)); });
#if BT_PLAYTEST_BUILD
    saver_ = std::make_unique<Saver>(trial_ ? trialFolder / L"saver" : local / L"AscendPlaytestReplays", tagame / L"DemosEpic" / L"AutoSaved", std::move(hooks));
#else
    saver_ = std::make_unique<Saver>(trial_ ? trialFolder / L"saver" : local / L"AscendReplays", tagame / L"DemosEpic" / L"AutoSaved", std::move(hooks));
#endif
    // The earlier app had choices this one doesn't, which must not go on working unseen. The folder is one of them: the
    // game and the Replays tab only list replays kept in the game's own.
    auto config = saver_->config();
    const bool rankedOnly = config.filters.rankedOnly;
    config.filters = {};
    config.filters.rankedOnly = rankedOnly;
    if (const auto inside = config.folder.lexically_relative(tagame); inside.empty() || *inside.begin() == L"..")
        config.folder = tagame / L"DemosEpic" / L"AutoSaved";
    saver_->setConfig(config);
    engineFile_ = here / L"AscendEngine.exe";
    if (!trial_) engine_ = std::make_unique<Engine>([this](std::string line) { later(Later::engine, std::move(line)); });
    hub_ = std::make_unique<Hub>(folders, *saver_, host);
    hub_->options = {readNumber(ownKey, L"ButtonInGame", 1) != 0, readNumber(ownKey, L"PlayThroughSteam", 0) != 0, startsWithWindows(appRunName),
        savedShortcut(ownKey)};
    if (!trial_) takeShortcut(hub_->options.shortcut);
    AddClipboardFormatListener(window_);
    if (!trial_) tray(NIM_ADD);
    if (engine_) {
        ++engineStarts_;
        if (engine_->start(engineFile_)) engine_->say("shortcuts\t" + narrow(ownPath().wstring()));
        else hub_->heard("failed\tAscendEngine.exe is missing from Ascend's folder.");
    }
    hub_->tick();
    saver_->start();
    asked(argument);

    auto ticked = std::chrono::steady_clock::now();
    while (!quitting_) {
        const bool visible = IsWindowVisible(window_) && !IsIconic(window_);
        const auto now = std::chrono::steady_clock::now();
        const bool lively = visible && (hub_->busy() || now - lastInput_ < std::chrono::milliseconds(1500));
        const bool focused = GetForegroundWindow() == window_;
        const DWORD wait = !visible ? 500 : lively && focused ? 0 : focused ? 33 : lively ? 33 : 200;
        if (wait) MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        catchUp();
        const auto later = std::chrono::steady_clock::now();
        if (later - ticked >= std::chrono::milliseconds(300)) {
            hub_->tick();
            ticked = later;
        }
        if (visible && !quitting_) {
            readPad(later);
            frame();
        }
    }

    hideWindow();
    if (!trial_) {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd = window_;
        data.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    RemoveClipboardFormatListener(window_);
    keyPage_->stop();
    if (engine_) engine_->stop();
    const bool idle = saver_->stop();
    training::stopMenuSound();
    if (!idle) ExitProcess(0); // Still in a download. It is fetched again next time.
    engine_.reset();
    hub_.reset();
    saver_.reset();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    app = nullptr;
    DestroyWindow(window_);
    CloseHandle(single);
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    int count = 0;
    std::vector<std::wstring> arguments;
    if (auto** all = CommandLineToArgvW(GetCommandLineW(), &count)) {
        arguments.assign(all + 1, all + count);
        LocalFree(all);
    }
    int result = 0;
    {
        App hub;
        result = hub.run(instance, arguments);
    }
    CoUninitialize();
    return result;
}
