#pragma once

#include <algorithm>
#include <cmath>
#include <string>

class ImageWrapper;

// The "up next" card shown when training moves to another mode, mechanic or setup.
namespace training::hud {

enum class Icon { striker, doubleTaps, aerial, defense, ground, offense, freeplay, warmup, brand, rings, benchmark, workshop };

// Warmup targets and the training glyphs.
constexpr Icon iconForTarget(int target)
{
    if (target == 7) return Icon::rings;
    if (target == 8) return Icon::benchmark;
    if (target == 9) return Icon::offense;
    if (target == 10) return Icon::workshop;
    if (target == 11) return Icon::brand;
    return static_cast<Icon>(std::clamp(target, 0, 6));
}

struct Announcement {
    Icon icon = Icon::brand;
    std::string title;          // "Double Taps"
    std::string lead;           // Accent text ahead of the detail: "Up next"
    std::string detail;         // "Block 2 of 4  3 min"
    float holdSeconds = 1.6f;   // The next setup waits this long. 0 never holds play.
    float showSeconds = 2.6f;   // Total time on screen. Never shorter than the hold.
    ImageWrapper* image = nullptr; // Optional mechanic icon, used in place of `icon`. Must outlive the card.
};

struct AnnouncementPose {
    float opacity = 0.f;
    float open = 0.f;   // 0 is an icon-sized plate, 1 the full card.
    float text = 0.f;
    float lift = 0.f;   // Offset from rest, in HUD units. Negative is up.
};

inline constexpr float announcementIn = .46f;
inline constexpr float announcementOut = .22f;

constexpr float easeOut(float t)
{
    const float left = 1.f - std::clamp(t, 0.f, 1.f);
    return 1.f - left * left * left * left;
}

// The icon plate drops in, opens into a card, then the text settles. It leaves faster.
constexpr AnnouncementPose announcementPose(float age, float duration)
{
    if (age <= 0.f || age >= duration) return {};
    const float leaving = std::clamp((age - (duration - announcementOut)) / announcementOut, 0.f, 1.f);
    const float arrive = easeOut(age / .24f);
    return {
        std::clamp(age / .12f, 0.f, 1.f) * (1.f - leaving * leaving),
        easeOut((age - .10f) / (announcementIn - .10f)),
        easeOut((age - .24f) / .26f),
        -14.f * (1.f - arrive) - 8.f * leaving * leaving,
    };
}

// Time only passes while `advance` is called, so a card queued during loading, a
// menu or a pause still gets its full time on screen, and a hold cannot be skipped.
class AnnouncementState {
public:
    void show(Announcement next)
    {
        next.holdSeconds = std::max(0.f, next.holdSeconds);
        next.showSeconds = std::max({next.showSeconds, next.holdSeconds, announcementIn + announcementOut});
        card_ = std::move(next);
        age_ = 0.f;
        active_ = true;
    }
    void dismiss() { active_ = false; }
    void advance(float seconds)
    {
        if (!active_) return;
        age_ += std::max(0.f, seconds);
        if (age_ >= card_.showSeconds) active_ = false;
    }
    bool active() const { return active_; }
    bool visible() const { return active_ && age_ > 0.f; }
    bool holding() const { return active_ && age_ < card_.holdSeconds; }
    float holdRemaining() const
    {
        return holding() && card_.holdSeconds > 0.f ? 1.f - age_ / card_.holdSeconds : 0.f;
    }
    const Announcement& card() const { return card_; }
    AnnouncementPose pose() const { return active_ ? announcementPose(age_, card_.showSeconds) : AnnouncementPose{}; }

private:
    Announcement card_;
    float age_ = 0.f;
    bool active_ = false;
};

} // namespace training::hud
