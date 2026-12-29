#pragma once
// Finds the Ascend app and asks it to switch to online play or to update Ascend. The launcher records where it is each time it starts.
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <windows.h>
#include <shellapi.h>

namespace ascend::launcher {

#if BT_PLAYTEST_BUILD
inline constexpr wchar_t registryKey[] = L"Software\\Ascend Playtest\\Launcher";
#else
inline constexpr wchar_t registryKey[] = L"Software\\Ascend\\Launcher";
#endif

inline std::wstring remembered(const wchar_t* name)
{
    wchar_t text[1024]{};
    DWORD bytes = sizeof(text);
    return RegGetValueW(HKEY_CURRENT_USER, registryKey, name, RRF_RT_REG_SZ, nullptr, text, &bytes)
        == ERROR_SUCCESS ? text : std::wstring{};
}

inline std::filesystem::path location()
{
    const auto path = remembered(L"Path");
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) ? std::filesystem::path(path) : std::filesystem::path{};
}

// The player can turn off switching from inside the game and use the launcher's window instead.
inline bool inGameEnabled()
{
    DWORD enabled = 1, bytes = sizeof(enabled);
    RegGetValueW(HKEY_CURRENT_USER, registryKey, L"ButtonInGame", RRF_RT_REG_DWORD, nullptr, &enabled, &bytes);
    return enabled != 0;
}

inline bool ask(const wchar_t* argument)
{
    const auto path = location();
    return !path.empty() && reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, nullptr, path.c_str(), argument,
        path.parent_path().c_str(), SW_SHOWNOACTIVATE)) > 32;
}

// For both, the launcher closes the game normally, so Ascend saves as it does on any exit.
inline bool playOnline() { return ask(L"--online"); }
inline bool update() { return ask(L"--update"); }


// Whether a version such as 0.6.38 comes after another. Anything unreadable never does.
inline bool newer(const std::string& version, const std::string& than)
{
    const auto parts = [](const std::string& text) {
        std::array<int, 3> n{-1, -1, -1};
        return std::sscanf(text.c_str(), "%d.%d.%d", &n[0], &n[1], &n[2]) == 3 ? n : std::array<int, 3>{-1, -1, -1};
    };
    return parts(version) > parts(than) && parts(than)[0] >= 0;
}

// The newer version the launcher last found, or nothing. It is checked against this plugin because an update may have been installed since.
inline std::string availableUpdate(const char* installed)
{
    const auto wide = remembered(L"Available");
    std::string version;
    for (const wchar_t c : wide) version += static_cast<char>(c); // Digits and dots.
    return newer(version, installed) && !location().empty() ? version : std::string{};
}

// Has the launcher look for a newer version without opening. Launchers that never wrote their version would open instead.
inline void lookForUpdate()
{
    if (!remembered(L"Version").empty()) ask(L"--look");
}

}
