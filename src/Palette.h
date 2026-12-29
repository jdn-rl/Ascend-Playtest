#pragma once
#include <algorithm>
#include <array>

namespace training {
struct BlockerColor { const char* name; int r, g, b; };
struct CustomColor {
    bool enabled = false;
    int r = 0, g = 0, b = 0; // 0..255
    constexpr bool operator==(const CustomColor&) const = default;
};
inline constexpr std::array blockerColors{
    // The colors the pickers offer match the Menu Color dots exactly.
    BlockerColor{"Blue", 110, 163, 255}, BlockerColor{"Orange", 255, 156, 97},
    BlockerColor{"Cyan", 60, 188, 200}, BlockerColor{"Purple", 184, 148, 255},
    BlockerColor{"Pink", 225, 114, 165}, BlockerColor{"Yellow", 255, 176, 0},
    BlockerColor{"White", 243, 241, 234},
    // Saved by index, so new colors go on the end.
    BlockerColor{"Green", 143, 214, 122}, BlockerColor{"Red", 205, 55, 76},
    BlockerColor{"Brown", 170, 118, 84}
};
constexpr BlockerColor resolveBlockerColor(int presetIndex, const CustomColor& custom = {})
{
    if (custom.enabled) {
        return {"Custom", std::clamp(custom.r, 0, 255), std::clamp(custom.g, 0, 255), std::clamp(custom.b, 0, 255)};
    }
    const int clamped = std::clamp(presetIndex, 0, static_cast<int>(blockerColors.size()) - 1);
    return blockerColors[static_cast<std::size_t>(clamped)];
}
// The default dots of every color picker: Blue, Purple, Orange, Green, Yellow, White.
inline constexpr std::array<int, 6> presetBlockers{0, 3, 1, 7, 5, 6};
inline constexpr int yellowBlockerIndex = 5, greenBlockerIndex = 7, redBlockerIndex = 8;
inline constexpr auto scoredBlockerIndex = static_cast<int>(blockerColors.size());
inline constexpr auto blockedBlockerIndex = scoredBlockerIndex + 1;
inline constexpr std::array blockerFeedbackColors{
    BlockerColor{"Green", 67, 220, 105},
    BlockerColor{"Red", 233, 62, 67},
    BlockerColor{"Bright green", 190, 255, 205},
    BlockerColor{"Bright red", 255, 150, 138}
};
// A Green or Red barrier already wears that result's color, so its flash is brighter.
constexpr int feedbackBlockerIndex(int tint, int barrier)
{
    if (tint == scoredBlockerIndex && barrier == greenBlockerIndex) return blockedBlockerIndex + 1;
    if (tint == blockedBlockerIndex && barrier == redBlockerIndex) return blockedBlockerIndex + 2;
    return tint;
}
}
