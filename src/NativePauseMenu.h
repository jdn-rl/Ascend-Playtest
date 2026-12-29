#pragma once

#include <chrono>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace training {

// Unpausing the game leaves Rocket League's own pause menu on screen, and the SDK has no call that closes
// it. This decides when to press Escape for the player, which is how the game closes it itself.
// Menus are compared with the one seen during play. In Free Play the game can show its pause menu without calling
// itself paused, so a menu named as one is never taken for play, however long it is on top.
class NativePauseMenu {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto sampleEvery = std::chrono::milliseconds(250);
    static constexpr auto pressEvery = std::chrono::milliseconds(500); // Longer than the menu takes to close.
    static constexpr int pressLimit = 4; // Enough for a page inside the pause menu, such as Settings.

    // Ordinary play only. Opening the pause menu can show its name just before the game pauses, so a name
    // has to last two samples to count.
    void playing(const std::string& top, Clock::time_point now)
    {
        if (presses_ || now < nextSample_ || pauseName(top)) return;
        nextSample_ = now + sampleEvery;
        if (top == candidate_) play_ = top;
        candidate_ = top;
    }
    static bool pauseName(const std::string& top)
    {
        std::string name = top;
        std::ranges::transform(name, name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        return name.find("pause") != std::string::npos || name.find("midgame") != std::string::npos;
    }
    // A page opened from the pause menu, such as game mode selection, sits above it under a name of its own.
    static bool pausedIn(const std::vector<std::string>& stack) { return std::ranges::any_of(stack, pauseName); }
    bool open(const std::string& top) const { return !top.empty() && top != "None" && top != play_; }
    // The game is being unpaused with this menu on top.
    void unpausing(const std::string& top)
    {
        if (!presses_ && open(top)) presses_ = pressLimit;
    }
    void cancel() { presses_ = 0; }
    bool pending() const { return presses_ > 0; }
    // True when Escape should be pressed now.
    bool press(const std::string& top, Clock::time_point now)
    {
        if (!presses_) return false;
        if (!open(top)) { presses_ = 0; return false; }
        if (now < nextPress_) return false;
        nextPress_ = now + pressEvery;
        --presses_;
        return true;
    }

private:
    std::string play_ = "None", candidate_ = "None";
    Clock::time_point nextSample_{}, nextPress_{};
    int presses_ = 0;
};

} // namespace training
