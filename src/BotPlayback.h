#pragma once

#include "Training.h"

#include <algorithm>
#include <cmath>

// Moves a spawned car along a recorded path without teleporting it every frame.
// The car keeps simulating normally and only its velocities are steered, so the
// game renders it like any driven car. A real gap is closed with one placement.
namespace training::bot_playback {

struct Motion {
    Position position, velocity, angularVelocity;
    QuatSample rotation;
};

struct Steering {
    bool place = false; // Submit the whole target pose.
    Position velocity, angularVelocity;
};

inline constexpr float placeDistance = 90.f;
inline constexpr float placeAngle = .6f;
inline constexpr float correctionShare = .5f; // Per update, so errors decay without overshoot.
inline constexpr float maximumSpeed = 2300.f;
inline constexpr float maximumSpin = 5.5f;

inline Position clampLength(Position v, float limit)
{
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (length <= limit || length <= 0.f) return v;
    const float scale = limit / length;
    return {v.x * scale, v.y * scale, v.z * scale};
}

// Shortest world-space rotation from one orientation to another, in radians.
inline Position rotationBetween(const QuatSample& from, const QuatSample& to)
{
    // to * conjugate(from)
    float w = to.w * from.w + to.x * from.x + to.y * from.y + to.z * from.z;
    float x = -to.w * from.x + to.x * from.w - to.y * from.z + to.z * from.y;
    float y = -to.w * from.y + to.x * from.z + to.y * from.w - to.z * from.x;
    float z = -to.w * from.z - to.x * from.y + to.y * from.x + to.z * from.w;
    if (w < 0.f) { w = -w; x = -x; y = -y; z = -z; }
    const float sine = std::sqrt(x * x + y * y + z * z);
    if (sine < 1e-5f) return {2.f * x, 2.f * y, 2.f * z};
    const float scale = 2.f * std::atan2(sine, w) / sine;
    return {x * scale, y * scale, z * scale};
}

// stepSeconds is the physics time since the previous update.
inline Steering steerToTrack(const Motion& current, const Motion& target, float stepSeconds, float spinLimit = maximumSpin)
{
    const Position gap{target.position.x - current.position.x, target.position.y - current.position.y,
                       target.position.z - current.position.z};
    const auto turn = rotationBetween(current.rotation, target.rotation);
    const float distance = std::sqrt(gap.x * gap.x + gap.y * gap.y + gap.z * gap.z);
    const float angle = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z);
    if (!(distance <= placeDistance) || !(angle <= placeAngle))
        return {true, target.velocity, target.angularVelocity};
    const float rate = correctionShare / std::clamp(stepSeconds, 1.f / 120.f, .1f);
    return {false,
        clampLength({target.velocity.x + gap.x * rate, target.velocity.y + gap.y * rate,
                     target.velocity.z + gap.z * rate}, maximumSpeed),
        clampLength({target.angularVelocity.x + turn.x * rate, target.angularVelocity.y + turn.y * rate,
                     target.angularVelocity.z + turn.z * rate}, spinLimit)};
}

// Throttle that matches the recorded motion. A car without throttle brakes itself on the ground.
inline float driveInput(const Motion& target)
{
    const auto& q = target.rotation;
    const Position forward{1.f - 2.f * (q.y * q.y + q.z * q.z), 2.f * (q.x * q.y + q.w * q.z), 2.f * (q.x * q.z - q.w * q.y)};
    const float speed = target.velocity.x * forward.x + target.velocity.y * forward.y + target.velocity.z * forward.z;
    return std::clamp(speed / 200.f, -1.f, 1.f);
}

// Both the ball and car sample the same game clock. An input callback is not a physics step.
struct TickClock {
    float seen = -1.f;

    float advance(float time)
    {
        if (time <= seen) return 0.f;
        const float step = seen < 0.f ? 1.f / 120.f : time - seen;
        seen = time;
        return step;
    }
};

} // namespace training::bot_playback
