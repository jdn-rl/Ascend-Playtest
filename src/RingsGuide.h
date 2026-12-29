#pragma once

// The Rings stick guide: the push to suggest, and whether the push the player is making helps. Nothing here touches the game, so tests can fly it.

#include "MechanicsLabGuide.h"

namespace ascend::lab::ringguide {

using guide::Stick;

// Air damping of a released axis, per second, and the car's spin limit (RocketSim).
inline constexpr float pitchDamping = 2.876f, yawDamping = 1.917f, spinLimit = 5.5f;
inline constexpr float reaction = .22f; // Seconds a player takes to move the stick to where they are shown.

// Air roll is held: a roll input, or the powerslide button that turns steering into roll.
inline bool holdingRoll(const Frame& f) { return f.handbrake || std::abs(f.roll) > .1f; }

// The nose's error toward `target` a moment from now with this push held. The roll carries on as it is.
inline float errorAfter(Frame f, Stick push, Vec target, float seconds)
{
    constexpr float step = 1.f / 60.f;
    for (float t = 0.f; t < seconds; t += step) {
        const float pitch = push.y * guide::pitchPower - pitchDamping * (1.f - std::min(1.f, std::abs(push.y))) * dot(f.spin, f.right);
        const float yaw = push.x * guide::yawPower - yawDamping * (1.f - std::min(1.f, std::abs(push.x))) * dot(f.spin, f.up);
        f.spin = f.spin + (f.right * pitch + f.up * yaw) * step;
        if (length(f.spin) > spinLimit) f.spin = unit(f.spin) * spinLimit;
        f.forward = guide::turn(f.forward, f.spin, step);
        f.right = guide::turn(f.right, f.spin, step);
        f.up = guide::turn(f.up, f.spin, step);
    }
    return std::acos(std::clamp(dot(f.forward, target), -1.f, 1.f));
}

// 0 while the player's push leaves the nose no worse than letting go would, 1 when it clearly makes it worse.
inline float harm(const Frame& f, Stick push, Vec target)
{
    const float worse = errorAfter(f, push, target, .2f) - errorAfter(f, {}, target, .2f);
    return std::clamp((worse - .015f) / .045f, 0.f, 1.f);
}

struct Coach {
    Vec change{};          // The turn being asked for, smoothed in the world so the roll never lags it.
    bool speaking = false; // The guide is on screen. Also false means `change` is stale.
};

// The push to show. It turns gently, lets a released stick do the braking, and is shown for the way the car will
// be facing `lead` seconds from now, so the player moves with it. A push too small to have a clear direction is left out.
inline Stick suggest(Coach& coach, const Frame& f, Vec target, float lead, float smoothing, float seconds)
{
    const Vec axis = cross(f.forward, target);
    const float size = length(axis), angle = std::atan2(size, dot(f.forward, target));
    const Vec wanted = size > 1e-4f && angle > .1f ? axis * (angle / size * 2.5f) : Vec{};
    const Vec swing = f.spin - f.forward * dot(f.spin, f.forward);
    Vec change = (wanted - swing) * 4.f;
    if (const float rate = length(swing); rate > 1e-3f) {
        const Vec way = swing * (1.f / rate);
        if (const float against = -dot(change, way); against > 0.f) change = change + way * std::min(against, 2.4f * rate);
    }
    const float blend = coach.speaking ? 1.f - std::exp(-seconds / std::max(smoothing, 1e-3f)) : 1.f;
    coach.change = coach.change + (change - coach.change) * blend;
    Stick stick{dot(coach.change, guide::turn(f.up, f.spin, lead)) / guide::yawPower,
                dot(coach.change, guide::turn(f.right, f.spin, lead)) / guide::pitchPower};
    const float full = stick.size();
    if (full > 1.f) stick = {stick.x / full, stick.y / full};
    return full < .08f ? Stick{} : stick;
}

} // namespace ascend::lab::ringguide
