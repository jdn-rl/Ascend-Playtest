#pragma once
#include "Holiday.h"
#include "Palette.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <type_traits>

namespace training {

// Hold indicators stay hidden for this long, so a tap never flashes one.
constexpr float holdIndicatorDelay = .2f;

// How full a hold indicator looks. It starts empty after the delay and is full when the hold activates.
inline float holdIndicator(float heldSeconds, float holdSeconds)
{
    return std::clamp((heldSeconds - holdIndicatorDelay) / (holdSeconds - holdIndicatorDelay), 0.f, 1.f);
}

class ControllerMenuHold {
public:
    explicit ControllerMenuHold(float holdSeconds = 0.45f) : holdSeconds_(holdSeconds) {}

    bool update(bool down, bool active, std::chrono::steady_clock::time_point now)
    {
        peeked_ = false;
        if (!active) {
            armed_ = false;
            heldSince_.reset();
            triggered_ = false;
            progress_ = 0.f;
            return false;
        }
        if (!armed_) {
            armed_ = !down;
            progress_ = 0.f;
            return false;
        }
        if (!down) {
            // Let go before it opened anything, after holding longer than a tap.
            peeked_ = heldSince_ && !triggered_ && std::chrono::duration<float>(now - *heldSince_).count() >= peekSeconds;
            heldSince_.reset();
            triggered_ = false;
            progress_ = 0.f;
            return false;
        }
        if (triggered_) {
            progress_ = 1.f;
            return false;
        }
        if (!heldSince_) heldSince_ = now;
        const float held = std::chrono::duration<float>(now - *heldSince_).count();
        progress_ = holdIndicator(held, holdSeconds_);
        if (held >= holdSeconds_) {
            triggered_ = true;
            progress_ = 0.f;
            return true;
        }
        return false;
    }

    float progress() const { return progress_; }
    bool peeked() const { return peeked_; } // True for the one update that let go early.
    bool pendingTap() const { return heldSince_.has_value() && !triggered_; }
    void reset()
    {
        armed_ = false;
        heldSince_.reset();
        triggered_ = false;
        peeked_ = false;
        progress_ = 0.f;
    }

private:
    static constexpr float peekSeconds = .15f;
    bool peeked_ = false;
    float holdSeconds_;
    bool armed_ = false;
    bool triggered_ = false;
    std::optional<std::chrono::steady_clock::time_point> heldSince_;
    float progress_ = 0.f;
};

// 16x15 pixel heart matching the user-supplied reference sprite.
inline constexpr std::array<const char*, 15> survivalHeartPixels{{
    "...###....###...",
    "..#RRR#..#RRD#..",
    ".#RLWLR##RRRRD#.",
    "#RLWRRRRRRRRRDS#",
    "#RWRRRRRRRRRRDS#",
    "#RLRRRRRRRRRRDS#",
    "#RRRRRRRRRRRRDS#",
    ".#RRRRRRRRRRDS#.",
    ".#RRRRRRRRRRDS#.",
    "..#RRRRRRRRDS#..",
    "...#RRRRRRDS#...",
    "....#RRRRDS#....",
    ".....#RRDS#.....",
    "......#DS#......",
    ".......##.......",
}};

struct UiColor { float r, g, b; };

// The board style: flat charcoal surfaces, one solid Menu Color and Archivo Narrow.
// The earlier gradient style is still compiled. Configure with -DASCEND_CLASSIC_UI=ON to use it.
#ifndef ASCEND_CLASSIC_UI
#define ASCEND_CLASSIC_UI 0
#endif

namespace board {
inline constexpr bool enabled = ASCEND_CLASSIC_UI == 0;
constexpr UiColor rgb(int r, int g, int b) { return {r / 255.f, g / 255.f, b / 255.f}; }
inline constexpr UiColor panel = rgb(23, 24, 26);
inline constexpr UiColor header = rgb(34, 36, 39);
inline constexpr UiColor frame = rgb(58, 60, 63);
inline constexpr UiColor control = rgb(42, 44, 47);
inline constexpr UiColor controlHover = rgb(58, 61, 65);
inline constexpr UiColor divider = rgb(52, 54, 58);
inline constexpr UiColor rowHover = rgb(41, 43, 46);
inline constexpr UiColor text = rgb(243, 241, 234);
inline constexpr UiColor muted = rgb(185, 182, 172);
// Lettering and icons on a solid Menu Color.
inline constexpr UiColor ink = panel;
// The HUD lets a little of the arena through.
inline constexpr float hudOpacity = .82f;
}

struct MenuPalette {
    UiColor background, panel, accent;
    UiColor text{.94f, .97f, 1};
    UiColor secondary{.68f, .74f, .82f};
    float selection = .39f;
    float control = .16f;
    bool festive = false; // The Christmas look: pine surfaces, lights and snow.
};

inline constexpr std::array appearanceNames{"Dark", "Light"};
inline constexpr int defaultAppearance = 0;
// Saved by index, so new colors go on the end.
inline constexpr std::array accentNames{"Blue", "Purple", "Pink", "Orange", "Green", "Cyan", "Red", "Brown", "Yellow", "White"};
inline constexpr int yellowAccent = 8, whiteAccent = 9;
inline constexpr std::array<int, 6> presetAccents{0, 1, 3, 4, yellowAccent, whiteAccent};
inline constexpr int defaultAccent = 0;
inline constexpr char strikerTitle[] = "Striker";

inline constexpr std::array appearancePalettes{
    MenuPalette{{.044f, .051f, .105f}, {.076f, .091f, .162f}, {}},
    MenuPalette{{.80f, .84f, .90f}, {.949f, .965f, .988f}, {},
                {.060f, .090f, .155f}, {.205f, .257f, .346f}, .28f, .095f},
};
struct AccentPalette { UiColor dark, light; };
inline constexpr std::array accentPalettes{
    AccentPalette{{.43f, .64f, 1.f}, {.20f, .36f, .73f}},
    AccentPalette{{.72f, .58f, 1.f}, {.43f, .25f, .72f}},
    AccentPalette{{.98f, .53f, .74f}, {.70f, .20f, .42f}},
    AccentPalette{{1.f, .61f, .38f}, {.69f, .32f, .15f}},
    AccentPalette{{.56f, .84f, .48f}, {.26f, .48f, .23f}},
    AccentPalette{{.39f, .84f, .89f}, {.08f, .43f, .49f}},
    AccentPalette{{202.f / 255, 60.f / 255, 62.f / 255}, {.68f, .16f, .18f}},
    AccentPalette{{.64f, .52f, .46f}, {.38f, .28f, .25f}},
    AccentPalette{{1.f, .69f, 0.f}, {.55f, .38f, 0.f}},
    AccentPalette{{243.f / 255, 241.f / 255, 234.f / 255}, {.35f, .37f, .40f}},
};
static_assert(appearancePalettes.size() == appearanceNames.size());
static_assert(accentPalettes.size() == accentNames.size());

constexpr UiColor blendColor(UiColor a, UiColor b, float amount)
{
    return {a.r + (b.r - a.r) * amount, a.g + (b.g - a.g) * amount, a.b + (b.b - a.b) * amount};
}

inline float srgbLuminance(UiColor c)
{
    const auto channel = [](float value) {
        value = std::clamp(value, 0.f, 1.f);
        return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
    };
    return .2126f * channel(c.r) + .7152f * channel(c.g) + .0722f * channel(c.b);
}

// Dark lettering (board::ink) sits on every Menu Color, so lift dark custom picks to >= 4.5:1 contrast.
constexpr UiColor accessibleBoardAccent(UiColor color)
{
    if (std::is_constant_evaluated()) {
        const float approx = .2126f * color.r * color.r + .7152f * color.g * color.g + .0722f * color.b * color.b;
        return approx >= .22f ? color : blendColor(color, {1.f, 1.f, 1.f}, .45f);
    }
    constexpr float minAccentLuminance = .220f;
    if (srgbLuminance(color) >= minAccentLuminance) return color;
    float lo = 0.f, hi = 1.f;
    for (int i = 0; i < 18; ++i) {
        const float mid = (lo + hi) * .5f;
        if (srgbLuminance(blendColor(color, {1.f, 1.f, 1.f}, mid)) >= minAccentLuminance) hi = mid;
        else lo = mid;
    }
    return blendColor(color, {1.f, 1.f, 1.f}, hi);
}

constexpr UiColor accentColor(int appearance, int accent, const CustomColor& custom = {})
{
    if (custom.enabled) {
        const UiColor raw = board::rgb(std::clamp(custom.r, 0, 255), std::clamp(custom.g, 0, 255), std::clamp(custom.b, 0, 255));
        if (board::enabled && appearance == defaultAppearance) return accessibleBoardAccent(raw);
        return raw;
    }
    const int idx = std::clamp(accent, 0, static_cast<int>(accentPalettes.size()) - 1);
    const auto colors = accentPalettes.at(static_cast<std::size_t>(idx));
    if (board::enabled && appearance == defaultAppearance && idx == 6) return board::rgb(239, 91, 93);
    return appearance == defaultAppearance ? colors.dark : colors.light;
}

// Christmas brings its own colors and leaves the chosen Menu Color saved for afterwards.
constexpr MenuPalette menuPalette(int appearance, int accent, const CustomColor& custom = {}, bool christmas = false)
{
    const int appIdx = std::clamp(appearance, 0, static_cast<int>(appearancePalettes.size()) - 1);
    auto palette = appearancePalettes.at(static_cast<std::size_t>(appIdx));
    palette.accent = accentColor(appIdx, accent, custom);
    if (board::enabled && appIdx == defaultAppearance) {
        // Red is lifted so dark lettering stays readable on it, like every other Menu Color.
        palette = {board::panel, board::panel, palette.accent, board::text, board::muted, 1.f, .13f};
        if (christmas) {
            palette.background = palette.panel = board::rgb(holiday::pine.r, holiday::pine.g, holiday::pine.b);
            palette.accent = board::rgb(holiday::berry.r, holiday::berry.g, holiday::berry.b);
            palette.festive = true;
        }
    }
    return palette;
}

// The goal barrier is always the Menu Color. A color the barrier has a preset for uses it, so that the flash for a
// goal or a block still stands out on a green or red one.
constexpr void followMenuColor(int accent, const CustomColor& customAccent, bool christmas, int& blocker,
                               CustomColor& customBlocker)
{
    const UiColor shade = menuPalette(defaultAppearance, accent, customAccent, christmas).accent;
    const auto byte = [](float v) { return static_cast<int>(v * 255.f + .5f); };
    customBlocker = {true, byte(shade.r), byte(shade.g), byte(shade.b)};
    for (std::size_t i = 0; i < blockerColors.size(); ++i) {
        const auto& preset = blockerColors[i];
        if (preset.r != customBlocker.r || preset.g != customBlocker.g || preset.b != customBlocker.b) continue;
        blocker = static_cast<int>(i);
        customBlocker.enabled = false;
        return;
    }
}

struct MenuAppearance { int mode, accent; };
constexpr MenuAppearance migrateMenuTheme(int theme)
{
    // The legacy selections retain their original palette slots.
    constexpr std::array<MenuAppearance, 7> appearances{{
        {0, 0}, {0, 5}, {0, 1}, {0, 0}, {1, 0}, {0, 3}, {0, 4}
    }};
    if (theme < 0 || theme >= static_cast<int>(appearances.size())) return {defaultAppearance, defaultAccent};
    return appearances[theme];
}

enum class HudCorner { topLeft, topRight, bottomLeft, bottomRight };
constexpr bool hudOnRight(HudCorner corner) { return corner == HudCorner::topRight || corner == HudCorner::bottomRight; }
constexpr bool hudOnBottom(HudCorner corner) { return corner == HudCorner::bottomLeft || corner == HudCorner::bottomRight; }
inline constexpr std::array hudCornerNames{"Top Left", "Top Right", "Bottom Left", "Bottom Right"};

inline constexpr std::array menuKeys{
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "Home", "End", "Insert", "PageUp", "PageDown",
    "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N",
    "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "Space", "Tab", "Enter", "Backspace", "Delete", "Left", "Right", "Up", "Down",
    "Num 0", "Num 1", "Num 2", "Num 3", "Num 4", "Num 5", "Num 6", "Num 7", "Num 8", "Num 9",
    "Num +", "Num -", "Num *", "Num /", "Num .",
    "`", "-", "=", "[", "]", "\\", ";", "'", ",", ".", "/"
};
inline constexpr int defaultMenuKey = 3;
inline constexpr int legacyMenuKeyCount = 17;
inline constexpr std::array controllerButtons{
    "None", "View / Back", "Menu / Start", "Left Stick Click", "Right Stick Click",
    "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "LB", "RB", "A", "B", "X", "Y", "LT", "RT"
};
inline constexpr int defaultControllerButton = 5;

} // namespace training
