#pragma once

#include "MenuPreferences.h"

#include <algorithm>
#include <cmath>

// Screen geometry for the canvas HUD. Kept free of game types so every corner,
// aspect ratio and prompt combination can be checked by tests.
namespace training::hud {

struct Box {
    float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
    constexpr float right() const { return x + w; }
    constexpr float bottom() const { return y + h; }
};

constexpr bool overlaps(const Box& a, const Box& b)
{
    return a.w > 0.f && a.h > 0.f && b.w > 0.f && b.h > 0.f
        && a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

inline float hudScale(float screenHeight) { return 1.15f * std::clamp(screenHeight / 930.f, .72f, 2.f); }
inline float promptScale(float screenHeight) { return std::clamp(screenHeight / 900.f, .9f, 1.6f); }

struct Screen {
    float width, height;
    HudCorner corner;
    float scale;

    float gutter() const { return 22.f * scale; }
    // The shot badge always sits at the bottom left. The boost gauge owns the bottom right.
    float badgeHeight() const { return 1.08f * 28.f * scale; }
    float margin(bool badge) const
    {
        if (hudOnBottom(corner) && hudOnRight(corner)) return 140.f * scale;
        return 25.f * scale + (hudOnBottom(corner) && badge ? badgeHeight() + 8.f * scale : 0.f);
    }
    // A box of the given size anchored in the selected HUD corner.
    Box anchored(float w, float h, bool badge) const
    {
        return {hudOnRight(corner) ? width - w - gutter() : gutter(),
                hudOnBottom(corner) ? height - h - margin(badge) : margin(badge), w, h};
    }
    Box badge(float w) const { return {gutter(), height - 25.f * scale - badgeHeight(), w, badgeHeight()}; }
};

// The pause menu launcher takes the top edge, on the side the HUD leaves free.
inline Box launcherBox(float screenWidth, float screenHeight, HudCorner corner, bool paused, float w)
{
    const float scale = promptScale(screenHeight);
    const float x = paused && corner == HudCorner::topRight ? 22.f * scale : screenWidth - w - 22.f * scale;
    return {x, 25.f * scale, w, 41.f * scale};
}

// The hold-menu prompt takes the same edge as the HUD, in the opposite corner.
// Shot badges and the boost gauge keep their usual clearance there.
inline Box promptBox(const Screen& screen, float w, float h)
{
    auto opposite = screen;
    switch (screen.corner) {
    case HudCorner::topLeft: opposite.corner = HudCorner::topRight; break;
    case HudCorner::topRight: opposite.corner = HudCorner::topLeft; break;
    case HudCorner::bottomLeft: opposite.corner = HudCorner::bottomRight; break;
    case HudCorner::bottomRight: opposite.corner = HudCorner::bottomLeft; break;
    }
    return opposite.anchored(w, h, true);
}

constexpr float smooth(float t) { return t * t * (3.f - 2.f * t); }
constexpr float ramp(float value, float from, float to) { return std::clamp((value - from) / (to - from), 0.f, 1.f); }
constexpr Box lerp(const Box& a, const Box& b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t};
}

// Minimize/expand timing. The plate settles before its contents fade in, so text
// never hangs outside a plate that is still growing.
struct Expansion {
    float plate, full, mini;
    explicit constexpr Expansion(float t)
        : plate(smooth(ramp(t, 0.f, .65f))), full(ramp(t, .62f, 1.f)), mini(1.f - ramp(t, 0.f, .28f)) {}
};

inline constexpr float minimizeAfterSeconds = 20.f;
// Only the Freeplay HUD minimizes for now. The other modes keep their small layouts, and the HUD review turns this on.
inline bool minimizeOutsideFreeplay = false;
inline constexpr float expandWhenRemaining = 20.f;
inline constexpr float expansionPerSecond = 3.2f;

// Everything allowed to open a minimized HUD. Shot results are deliberately absent:
// scoring, missing and setting a record tint the HUD and leave its size alone.
// The menu bind only counts when it is let go before the menu opens (menuPeek).
struct ExpandReasons {
    bool paused = false, menuPeek = false, flagPrompt = false, timeNearlyUp = false;
    constexpr bool any() const { return paused || menuPeek || flagPrompt || timeNearlyUp; }
};

// The closing countdown shared by Timed, Time Attack, Warmup and Freeplay.
struct Countdown {
    bool closing = false;
    float pulse = 0.f; // 1 as each second lands, then settles back to 0.
    explicit Countdown(float remaining) : closing(remaining <= 5.f)
    {
        if (!closing || remaining <= 0.f) return;
        const float since = std::ceil(remaining) - remaining;
        const float left = 1.f - std::min(1.f, since / .4f);
        pulse = left * left * left;
    }
};

} // namespace training::hud
