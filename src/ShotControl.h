#pragma once

#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace training {

// Controls read while a setup waits for the player.
struct DriveInput {
    float throttle = 0.f, steer = 0.f, pitch = 0.f, yaw = 0.f, roll = 0.f;
    bool jump = false, boost = false, handbrake = false;
    bool grounded = true;
    float groundDrift = 0.f; // Horizontal distance from the held pose.
};

// A Striker shot the player has hit that is now far from the net, and well past the nearest it got, has missed.
// Distances are flat distances from the middle of the goal mouth.
inline bool strayedFromGoal(float distance, float nearest)
{
    return distance > 3500.f && distance > nearest + 2000.f;
}

// The game applies the player's deadzone first, so a light trigger pull is
// deliberate and already moves the car.
inline bool startsPlay(const DriveInput& input)
{
    constexpr float throttleThreshold = .05f, steerThreshold = .15f, airThreshold = .3f;
    constexpr float driftThreshold = 20.f;
    if (input.jump || input.boost || std::abs(input.throttle) > throttleThreshold
        || std::abs(input.steer) > steerThreshold) return true;
    if (!input.grounded && (std::abs(input.pitch) > airThreshold || std::abs(input.yaw) > airThreshold
        || std::abs(input.roll) > airThreshold)) return true;
    // The car must never drive away from a frozen ball.
    return input.grounded && input.groundDrift > driftThreshold && std::abs(input.throttle) > .005f;
}

class FeedStart {
public:
    void observePress(bool pressed) { pressed_ |= pressed; }
    bool pending() const { return pressed_; }
    bool armed() const { return armed_; }

    struct Sample { bool pressed; bool release; };

    Sample sample(bool playable, bool activeInput, bool canArmWithoutInput)
    {
        const bool pressed = std::exchange(pressed_, false) || activeInput;
        const bool release = playable && armed_ && pressed;
        armed_ = playable && (canArmWithoutInput || pressed);
        // A press on the arming tick is still due on the next playable tick.
        pressed_ = armed_ && !release && pressed;
        return {pressed, release};
    }

private:
    bool armed_ = false;
    bool pressed_ = false;
};

// Throttle is sent as a level on every input tick. Boost only starts on a press
// and then continues while held, so a reset that stops it leaves a held button
// dead. This asks for that press again until the boost is burning.
class HeldBoost {
public:
    // Input was blanked, for example behind a menu. Only the live input can resume it.
    void interrupted() { pending_ = true; burning_ = 0; }
    // A setup was placed. The reset may also have cleared the live hold, so the
    // controller's own button latch counts until the boost is back.
    void reset() { interrupted(); trustLatch_ = true; }
    bool pending() const { return pending_; }
    // Runs on every input tick. True means send the press and hold now.
    bool update(bool holding, bool buttonLatch, bool active)
    {
        if (!pending_) return false;
        if (!holding && !(trustLatch_ && buttonLatch)) {
            *this = {};
            return false;
        }
        if (!active) {
            burning_ = 0;
            return true;
        }
        if (!holding) return true; // Keep supplying the hold the reset cleared.
        // Boost can still look active on the tick that resets it.
        if (++burning_ >= settledTicks) *this = {};
        return false;
    }

private:
    static constexpr int settledTicks = 12;
    bool pending_ = false, trustLatch_ = false;
    int burning_ = 0;
};

// BakkesMod finds a key name by scanning every name the game knows. A name the
// game does not have costs a full scan. Indices never change while the game runs.
class KeyIndexCache {
public:
    template<class Lookup>
    int find(const std::string& name, Lookup&& lookup)
    {
        const auto known = indices_.find(name);
        if (known != indices_.end()) return known->second;
        return indices_.emplace(name, lookup(name)).first->second;
    }

private:
    std::unordered_map<std::string, int> indices_;
};

// A bind that only moves the ball about in Freeplay. BakkesMod's own D-pad binds go by the names default_up and so on,
// which stand for lists such as "rollto;sv_training_next".
constexpr bool freePlayOnlyBind(std::string_view bind)
{
    bool any = false;
    while (!bind.empty()) {
        const auto end = bind.find(';');
        auto command = bind.substr(0, end);
        bind = end == std::string_view::npos ? std::string_view{} : bind.substr(end + 1);
        while (!command.empty() && (command.front() == ' ' || command.front() == '\t')) command.remove_prefix(1);
        command = command.substr(0, command.find_first_of(" \t"));
        if (command.empty()) continue;
        bool known = false;
        for (const std::string_view one : {"default_up", "default_down", "default_left", "default_right", "ballontop",
                 "redirect_shoot", "rebound_shoot", "rollto", "ball", "shot_generate", "defender_start",
                 "workshop_shot_random", "defend_shot", "pop_ball", "pass_ball"}) known |= command == one;
        if (!known) return false;
        any = true;
    }
    return any;
}

} // namespace training
