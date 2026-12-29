#pragma once

#include "BotPlayback.h"
#include "Defense.h"
#include "DefenseRecordedTracks.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace defense::recorded {

struct Pose {
    training::bot_playback::Motion motion{};
    bool boosting = false;
};

// Where a recorded car is at a moment of its track. A held pose keeps the place but not the movement.
inline Pose carPoseAt(const Sample* track, std::size_t count, float seconds, bool held, bool mirrored)
{
    Pose pose{};
    if (!track || count == 0) return pose;
    const auto* end = track + count;
    const auto* next = std::upper_bound(track, end, seconds,
        [](float time, const Sample& sample) { return time < sample.time; });
    const auto& b = count == 1 ? *track : *std::clamp(next, track + 1, end - 1);
    const auto& a = count == 1 ? *track : *(&b - 1);
    const float dt = std::max(1e-5f, b.time - a.time);
    const float u = count == 1 ? 0.f : std::clamp((seconds - a.time) / dt, 0.f, 1.f);
    const float v = 1.f - u;
    const auto x = sampleCarAxis(a.pos.x, b.pos.x, a.vel.x, b.vel.x, dt, u);
    const auto y = sampleCarAxis(a.pos.y, b.pos.y, a.vel.y, b.vel.y, dt, u);
    const auto z = sampleCarAxis(a.pos.z, b.pos.z, a.vel.z, b.vel.z, dt, u);
    auto& m = pose.motion;
    m.position = {x.position, y.position, z.position};
    m.rotation = training::slerpQuatShortest(a.quat, b.quat, u);
    if (!held) {
        m.velocity = {x.velocity, y.velocity, z.velocity};
        m.angularVelocity = {a.angVel.x * v + b.angVel.x * u, a.angVel.y * v + b.angVel.y * u,
                             a.angVel.z * v + b.angVel.z * u};
    }
    if (mirrored) {
        m.position.x = -m.position.x;
        m.velocity.x = -m.velocity.x;
        m.angularVelocity.y = -m.angularVelocity.y;
        m.angularVelocity.z = -m.angularVelocity.z;
        m.rotation = training::mirrorQuatX(m.rotation);
    }
    pose.boosting = !held && (u < 1.f ? a.boosting : b.boosting);
    return pose;
}

// What the attacker's own car should be doing. It only ever follows the recording while
// the recording still describes this play.
enum class Playback { hold, follow, playOn };

inline Playback playbackFor(bool started, bool playerTouchedBall, bool knockedOff, float seconds, float trackEnd)
{
    if (!started) return Playback::hold;
    return playerTouchedBall || knockedOff || seconds > trackEnd ? Playback::playOn : Playback::follow;
}

// Who plays on when the recording ends or the player changes the play: Silver, Platinum, then the strongest.
// Intermediate and Advanced only fall back to it when the match bots are missing.
constexpr int followUpRank(int tier) { return tier <= 0 ? 1 : tier == 1 ? 6 : 7; }

// The match bot (TeamBots.h) that plays on at Intermediate and Advanced. Beginner has none.
constexpr int followUpLevel(int tier) { return tier <= 0 ? 0 : tier == 1 ? 20 : 23; }

// A car pushed off its path by the player stays pushed. Far from the player, a gap means a
// new or misplaced car, which goes back to the recording.
inline constexpr float contestDistance = 400.f;

inline bool knockedOffTrack(bool followedBefore, bool needsPlacement, float playerDistance)
{
    return followedBefore && needsPlacement && playerDistance < contestDistance;
}

// The recorded shot is already struck when the ball goes live, with the attacker still beside it.
// Until the two have parted, a push from the attacker would turn it into a different shot.
inline constexpr float partingSeconds = .4f;

inline bool clearOfSurfaces(training::Position ball)
{
    return ball.z > 110.f && ball.z < 1930.f && std::abs(ball.x) < 3850.f && std::abs(ball.y) < 4950.f
        && std::abs(ball.x) + std::abs(ball.y) < 7700.f;
}

// The speed the ball should have one tick after a known one, or nothing if it already does.
inline std::optional<training::Position> undoSecondHit(training::Position before, training::Position now,
                                                       training::Position ball, float step)
{
    const training::Position free{before.x, before.y, before.z - 650.f * step};
    if (!clearOfSurfaces(ball) || std::hypot(now.x - free.x, now.y - free.y, now.z - free.z) < 25.f) return std::nullopt;
    return free;
}

} // namespace defense::recorded
