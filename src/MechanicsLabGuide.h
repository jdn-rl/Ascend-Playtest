#pragma once

// The stick guide: what the player's stick (or keys) should be doing right now, and what comes next.
// Speed flip suggestions come from the flip's own rules. Air roll suggestions come from the same
// torque and damping model RocketSim uses, so following them really does hold the line.

#include "MechanicsLab.h"

namespace ascend::lab::guide {

struct Stick {
    float x = 0.f, y = 0.f; // Right and forward (nose down) are positive, as the thumb moves.
    float size() const { return std::hypot(x, y); }
};

struct Suggestion {
    Stick stick;
    std::array<Stick, 5> next{};  // The same suggestion a little later, so the player can lead the spin.
    int roll = 0;                 // -1 left, 1 right, 0 released.
    bool jump = false, boost = false;
    bool ready = false;           // Nothing has started yet. The guide shows the opening input.
    float timing = -1.f;          // Speed flip: ms taken to cancel, once it happened.
};

// Keys only make eight directions. Each axis is pressed or it isn't.
inline Stick toKeys(Stick stick)
{
    const auto axis = [](float v) { return std::abs(v) < .38f ? 0.f : v > 0.f ? 1.f : -1.f; };
    return {axis(stick.x), axis(stick.y)};
}

inline Vec turn(Vec v, Vec spin, float seconds)
{
    const float angle = length(spin) * seconds;
    if (angle < 1e-5f) return v;
    const Vec axis = unit(spin);
    const float c = std::cos(angle), s = std::sin(angle);
    return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1.f - c));
}

// Full-stick angular acceleration, rad/s^2 (RocketSim CAR_AIR_CONTROL_TORQUE times its torque scale).
inline constexpr float pitchPower = 12.46f, yawPower = 9.11f;

// Stick that swings the nose toward `target`. `lead` covers the time a hand needs to react: the car
// keeps spinning meanwhile, so the answer is worked out for where the car will be.
inline Stick steerNose(const Frame& f, Vec target, float lead)
{
    const Vec forward = turn(f.forward, f.spin, lead);
    const Vec right = turn(f.right, f.spin, lead);
    const Vec up = turn(f.up, f.spin, lead);
    const Vec axis = cross(forward, target);
    const float size = length(axis);
    const float angle = std::atan2(size, dot(forward, target));
    const Vec wanted = size > 1e-4f ? axis * (angle / size * 3.4f) : Vec{};
    // Only the part of the spin that moves the nose. The roll itself is wanted.
    const Vec swing = f.spin - f.forward * dot(f.spin, f.forward);
    const Vec change = (wanted - swing) * (1.f / .14f);
    Stick stick{dot(change, up) / yawPower, dot(change, right) / pitchPower};
    const float full = stick.size();
    if (full > 1.f) stick = {stick.x / full, stick.y / full};
    return stick;
}

// `side` is the roll direction to suggest before the player has picked one.
inline Suggestion suggest(const Attempt& attempt, const Frame& f, bool started, int side)
{
    Suggestion s;
    const auto drill = attempt.drill();
    const int roll = attempt.rollSide ? attempt.rollSide : side;
    s.ready = !started;
    if (rules(drill).mechanic == Mechanic::airRoll) {
        s.roll = roll;
        if (drill == Drill::rollOver) return s;
        if (uprightRoute(drill)) s.roll = 0;
        if (drill == Drill::rollPuzzle || drill == Drill::ringInverted || drill == Drill::rollSave) {
            const auto target = attempt.cutout.target(roll);
            const Vec roof = drill == Drill::rollPuzzle ? target.roof : drill == Drill::rollSave ? Attempt::landing(f) : Vec{0.f, 0.f, -1.f};
            // On release the residual roll dies away at about 4.8/s. Let go before the roof gets there.
            const float left = std::atan2(dot(roof, f.right) * roll, dot(roof, f.up));
            const float coast = f.rollRate() * roll / 4.8f;
            s.roll = !started || left > coast + .08f || left < -.22f ? roll : 0;
            if (drill == Drill::rollSave) return s; // The button alone.
            if (drill == Drill::rollPuzzle) {
                s.stick = steerNose(f, target.nose, .06f);
                s.next.fill(s.stick);
                return s;
            }
        }
        if (drill == Drill::tornado) {
            s.stick = {static_cast<float>(-roll), 0.f};
            s.next.fill(s.stick);
            return s;
        }
        if (drill == Drill::rollLift) {
            // One idea: the push that lifts the nose flips over together with the car.
            const auto push = [](const Vec& up) { return Stick{0.f, up.z > .45f ? -1.f : up.z < -.45f ? 1.f : 0.f}; };
            if (!started) return s;
            const Vec along = f.forward * dot(f.spin, f.forward);
            s.stick = push(turn(f.up, along, .05f));
            for (std::size_t i = 0; i < s.next.size(); ++i) s.next[i] = push(turn(f.up, along, .05f + .06f * static_cast<float>(i + 1)));
            return s;
        }
        if (!started) { s.boost = drill != Drill::rollCircle && drill != Drill::rollPoint; return s; }
        const auto course = attempt.aim(f);
        const Vec target = course.nose;
        s.stick = steerNose(f, target, .06f);
        for (std::size_t i = 0; i < s.next.size(); ++i) s.next[i] = steerNose(f, target, .06f + .07f * static_cast<float>(i + 1));
        s.boost = course.boost(f);
        return s;
    }

    // Speed flip: forward, then straight back the moment the flip starts, held until the wheels face down.
    const bool withRoll = drill != Drill::frontFlip;
    const bool withCancel = withRoll && drill != Drill::rollFlip;
    s.boost = drill == Drill::speedBoost || drill == Drill::speedFlip || drill == Drill::kickoff || drill == Drill::beatClock;
    if (!attempt.dodged()) {
        s.stick = {0.f, 1.f};
        s.jump = started && attempt.jumpAt >= 0.f && !f.jump && !f.grounded;
        s.roll = withRoll ? roll : 0;
        const Stick after = withCancel ? Stick{0.f, -1.f} : s.stick;
        s.next = {Stick{0.f, 1.f}, Stick{0.f, .4f}, Stick{0.f, -.4f}, after, after};
        if (!withCancel) s.next.fill(s.stick);
        return s;
    }
    const float since = attempt.elapsed - attempt.dodgeAt;
    if (attempt.cancelAt >= 0.f) s.timing = (attempt.cancelAt - attempt.dodgeAt) * 1000.f;
    const bool landed = attempt.landAt >= 0.f || since > 1.2f;
    s.roll = withRoll && since < .35f ? roll : 0;
    if (withCancel && !landed && (since < limits::flipTorque || f.up.z < .85f)) s.stick = {0.f, -1.f};
    s.next.fill(s.stick);
    return s;
}

// How far the player's stick is from the suggestion, 0 to 2. Keys are compared with the nearest key.
inline float error(const Suggestion& s, Stick player, bool keyboard)
{
    const Stick want = keyboard ? toKeys(s.stick) : s.stick;
    return std::hypot(want.x - player.x, want.y - player.y);
}

// The air roll guide fades as the player improves: always on, then only when off line, then gone.
enum class Help { full, whenLost, off };
inline Help helpFor(Drill drill, unsigned streak)
{
    if (drill != Drill::rollFlight) return Help::full;
    return streak == 0 ? Help::full : streak == 1 ? Help::whenLost : Help::off;
}

} // namespace ascend::lab::guide
