#pragma once
// The menu's look and sound, kept where both the in-game menu and the Ascend app read it. Whichever one
// changed it last wins, and the other follows within a second.

#include "MenuPreferences.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ascend {

// %LOCALAPPDATA%\Ascend (or Ascend Playtest), made when it is first needed.
inline std::filesystem::path sharedFolder()
{
    wchar_t* local = nullptr;
    std::size_t length = 0;
    if (_wdupenv_s(&local, &length, L"LOCALAPPDATA") || !local) return {};
#if BT_PLAYTEST_BUILD
    const auto folder = std::filesystem::path{local} / L"Ascend Playtest";
#else
    const auto folder = std::filesystem::path{local} / L"Ascend";
#endif
    std::free(local);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    return folder;
}

struct MenuLook {
    int accent = training::defaultAccent;
    training::CustomColor custom;
    std::vector<training::CustomColor> saved;
    bool christmas = false, animations = true;
    int volume = 25;

    bool operator==(const MenuLook&) const = default;

    // With `before`, only what differs from it. The app writes that way until the game has shared its own look once, so
    // it can't put its defaults over colors it has never seen.
    std::string text(const MenuLook* before = nullptr) const
    {
        std::ostringstream out;
        if (before) out << "partial 1\n";
        if (!before || accent != before->accent || custom != before->custom)
            out << "accent " << accent << "\ncustom " << custom.enabled << ' ' << custom.r << ' ' << custom.g << ' ' << custom.b << '\n';
        if (!before || christmas != before->christmas) out << "christmas " << christmas << '\n';
        if (!before || animations != before->animations) out << "animations " << animations << '\n';
        if (!before || volume != before->volume) out << "volume " << volume << '\n';
        for (const auto& color : saved) out << "saved " << color.r << ' ' << color.g << ' ' << color.b << '\n';
        return out.str();
    }

    // Values that are missing or make no sense stay as they were in `look`.
    static std::optional<MenuLook> read(std::istream& in, MenuLook look)
    {
        const auto shade = [](int value) { return std::clamp(value, 0, 255); };
        bool any = false;
        auto known = std::exchange(look.saved, {});
        for (std::string line; std::getline(in, line);) {
            std::istringstream row(line);
            std::string name;
            row >> name;
            int a = 0, r = 0, g = 0, b = 0;
            if (name == "partial") look.saved = known, any = true;
            else if (name == "accent" && row >> a && a >= 0 && a < static_cast<int>(training::accentNames.size())) look.accent = a, any = true;
            else if (name == "custom" && row >> a >> r >> g >> b) look.custom = {a != 0, shade(r), shade(g), shade(b)};
            else if (name == "christmas" && row >> a) look.christmas = a != 0;
            else if (name == "animations" && row >> a) look.animations = a != 0;
            else if (name == "volume" && row >> a) look.volume = std::clamp(a, 0, 100);
            else if (name == "saved" && row >> r >> g >> b && look.saved.size() < 64) {
                if (const training::CustomColor color{true, shade(r), shade(g), shade(b)}; std::ranges::find(look.saved, color) == look.saved.end())
                    look.saved.push_back(color);
            }
        }
        return any ? std::optional{look} : std::nullopt;
    }
};

class SharedMenu {
public:
    explicit SharedMenu(std::filesystem::path file = {}) : file_(std::move(file)) {}

    // What the other side wrote since this was last asked, or nothing.
    std::optional<MenuLook> changed(const MenuLook& now)
    {
        if (file_.empty()) return std::nullopt;
        std::error_code error;
        const auto time = std::filesystem::last_write_time(file_, error);
        if (error || time == seen_) return std::nullopt;
        std::ifstream in(file_);
        auto look = in ? MenuLook::read(in, now) : std::nullopt;
        if (!in.is_open()) return std::nullopt; // Being replaced right now. Asked again next time.
        seen_ = time;
        return look;
    }

    // Whether the game has written its whole look here.
    bool complete() const
    {
        std::ifstream in(file_);
        std::string first;
        return in && std::getline(in, first) && !first.starts_with("partial");
    }

    bool write(const MenuLook& look, const MenuLook* before = nullptr)
    {
        if (file_.empty()) return false;
        auto temporary = file_;
        temporary += L"." + std::to_wstring(reinterpret_cast<std::uintptr_t>(this)) + L".tmp";
        std::error_code error;
        {
            std::ofstream out(temporary, std::ios::trunc);
            out << look.text(before);
            if (!out) return false;
        }
        std::filesystem::rename(temporary, file_, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        seen_ = std::filesystem::last_write_time(file_, error);
        return true;
    }

private:
    std::filesystem::path file_;
    std::filesystem::file_time_type seen_{};
};

} // namespace ascend
