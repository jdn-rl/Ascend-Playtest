#pragma once

#include "DefenseTrack.h"
#include "DefenseRotation.h"
#include "FocusedShots.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <random>
#include <span>
#include <vector>

// Standalone Defense uses screened possessions. Warmup and Daily retain the
// legacy five-slot rotation and optional shifts in DefenseTakes.h.
namespace defense::recorded {

// Standalone Focused uses one ranked pool, independent of Live and the legacy rotations.
inline constexpr bool focusedAI = false;
inline constexpr std::array focusedLabels{"Mixed", "Double Taps", "Air Dribble Flip Resets", "Flicks", "Ceiling Shots"};

inline int focusedCount(int focus)
{
    return static_cast<int>(std::ranges::count_if(focusedShots, [focus](const Scenario& sc) {
        return focus == 0 || (focus > 0 && focus < static_cast<int>(focusedLabels.size())
            && std::string_view(sc.title) == focusedLabels[focus]);
    }));
}

inline std::vector<Opening> focusedOpenings(int focus)
{
    std::vector<Opening> result;
    for (const auto& sc : focusedShots) {
        if (focus && (focus < 0 || focus >= static_cast<int>(focusedLabels.size())
                      || std::string_view(sc.title) != focusedLabels[focus])) continue;
        result.push_back({0, 0, sc.id, true, false, &sc, sc.tier});
    }
    return result;
}

inline bool matches(const Opening& item, int tier, bool live, int focus)
{
    const int openTier = item.tier >= 0 ? item.tier : item.scenario / scenariosPerTier;
    if (openTier != tier || !(live ? item.live : item.focused)) return false;
    const int slot = item.scenario % scenariosPerTier;
    return focus == 0 || (focus == 1 && (slot == 1 || slot == 4))
        || (focus == 2 && slot == 0) || (focus == 3 && (slot == 2 || (live && slot == 3)))
        || (!live && focus == 4 && slot == 1 && !item.special) || (!live && focus == 5 && slot == 3);
}

inline int openingCount(int tier, bool live, int focus)
{
    return static_cast<int>(std::ranges::count_if(rotation, [=](const Opening& item) {
        return matches(item, tier, live, focus);
    }));
}

inline std::vector<Opening> openings(int tier, bool live, int focus)
{
    std::vector<Opening> pool;
    for (const auto& item : rotation)
        if (matches(item, tier, live, focus)) pool.push_back(item);
    return pool;
}

// Choose once, from the actual approach. A challenge or a prejump brings
// the decision forward. Matching speed goal-side gives the attacker time.
inline int takeoverTick(const Opening& clip, training::Position defender, training::Position velocity,
                        training::Position ball)
{
    const float x = ball.x - defender.x, y = ball.y - defender.y;
    const float distance = std::hypot(x, y);
    const float toward = (x * velocity.x + y * velocity.y) / std::max(1.f, distance);
    const bool press = distance < 1450.f || (toward > 500.f && distance < 800.f + 1.45f * toward)
        || (defender.z > 200.f && distance < 2600.f);
    return press ? clip.pressureTick : clip.patientTick;
}

// Recreate the same order when stepping back across a lap boundary.
// Alternate the side of each individual clip on each pass.
inline std::vector<training::ShotSetup> rotationOrder(std::size_t count, unsigned seed, unsigned lap)
{
    std::mt19937 rng{seed};
    auto order = training::shuffleShots(count, rng);
    std::mt19937 shuffle{seed + lap * 2654435761u};
    std::shuffle(order.begin(), order.end(), shuffle);
    if (lap & 1u) for (auto& entry : order) entry.mirrored = !entry.mirrored;
    return order;
}

// How far a whole play may move and still be the same play: along the goal line, and up or down the field.
struct PlayRoom { float x = 0.f, y = 0.f; };

// Another ranked clip that can be played in the place of `scenarios[scenario]`.
struct Take {
    int scenario;
    PlayRoom room;
    Scenario clip;
};

// One attempt: the clip it uses, with the attacker and ball already moved.
struct Play {
    const Scenario* clip = nullptr;
    int take = 0; // 0 is the shot's first recording.
    training::Position shift{};
    std::vector<Sample> attacker, ball;
    // Copied from the clip, because a play can start later in the recording or further back (DefenseReach.h).
    Sample defenderStart{};
    float eventTime = 0.f, duration = 0.f;

    float trackEnd() const { return attacker.empty() ? 0.f : attacker.back().time; }
    Pose poseAt(float seconds, bool held, bool mirrored) const
    {
        return carPoseAt(attacker.data(), attacker.size(), seconds, held, mirrored);
    }
};

inline Play buildPlay(const Scenario& clip, int take, training::Position shift)
{
    Play play{&clip, take, shift, {clip.attacker, clip.attacker + clip.attackerCount}, {clip.ball, clip.ball + clip.ballCount},
              clip.defenderStart, clip.eventTime, clip.duration};
    for (auto* track : {&play.attacker, &play.ball})
        for (auto& sample : *track) { sample.pos.x += shift.x; sample.pos.y += shift.y; }
    return play;
}

inline training::Position ballAt(std::span<const Sample> track, float seconds)
{
    if (track.empty()) return {};
    if (seconds <= track.front().time) return track.front().pos;
    for (std::size_t i = 1; i < track.size(); ++i) {
        const auto &a = track[i - 1], &b = track[i];
        if (seconds > b.time) continue;
        const float u = (seconds - a.time) / std::max(1e-5f, b.time - a.time);
        return {a.pos.x + (b.pos.x - a.pos.x) * u, a.pos.y + (b.pos.y - a.pos.y) * u, a.pos.z + (b.pos.z - a.pos.z) * u};
    }
    return track.back().pos;
}

// Reconstruct a last defender recovering inside the attack. A deep ball calls for
// rotation across the goal instead. Screen the route against BOTH moving paths.
inline float openingSpace(const Play& play, training::Position start)
{
    float room = 10000.f;
    for (int frame = 0; frame <= 132; ++frame) {
        const float t = frame / 120.f;
        for (auto p : {ballAt(play.ball, t), play.poseAt(t, false, false).motion.position})
            room = std::min(room, std::hypot(p.x - start.x, p.y - start.y, p.z - start.z)
                - std::max(2000.f, 250.f + 2300.f * t));
    }
    return room;
}

inline Sample recoveryStart(const Play& play, int tier, int firstStep = 0)
{
    const auto ball = ballAt(play.ball, 0.f);
    const auto next = ballAt(play.ball, .65f);
    const float side = next.x < 0 ? -1.f : 1.f;
    const float lane = std::clamp(.70f * next.x, -2550.f, 2550.f);
    const float depth = std::min(ball.y - 2250.f, next.y - 1950.f);
    Sample best{};
    float bestRoom = -10000.f;
    for (int step = firstStep; step < 13; ++step) {
        const float y = std::max(-4870.f, depth - step * 300.f);
        const bool post = y < -4050.f;
        // A fast center already crossing the box can require a wide back-post rotation.
        const float x = post ? -side * (step < 9 ? std::min(1050.f, 550.f + 100.f * step)
                                                  : 1500.f + (step - 9) * 475.f) : lane;
        const training::Position start{x, y, 17.f};
        const float room = openingSpace(play, start);
        if (room > bestRoom) {
            bestRoom = room;
            best.pos = start;
            const float yaw = post ? std::atan2(-4620.f - y, side * 1450.f)
                                   : std::atan2(-5200.f - y, -x * .80f);
            const float speed = post ? 520.f : std::array{900.f, 1120.f, 1370.f}[tier];
            best.vel = {std::cos(yaw) * speed, std::sin(yaw) * speed, 0.f};
            best.quat = {std::cos(yaw * .5f), 0.f, 0.f, std::sin(yaw * .5f)};
        }
        if (room >= 0.f) break;
    }
    return best;
}

// The attacker reads an early commitment the way a person would: the player is either about to reach the
// ball, or already waiting in the air where it is headed. A player shadowing, turning or waiting in net
// is defending honestly, and so is one racing for a ball the attacker does not have yet.
// Positions are as played, so a mirrored play passes its mirrored ball.
inline constexpr float noticeSeconds = .3f; // Nothing to read in the first moments.
inline constexpr float possessionDistance = 650.f;
// How long before the player is on the ball he sees it. .45 s is too late to do anything about it.
constexpr float noticeWithin(int tier) { return tier <= 0 ? .45f : 1.f; }
inline constexpr float strikingSeconds = .35f; // Too close to the strike to change it.

template <class BallAt>
bool commitsEarly(training::Position player, training::Position velocity, bool airborne, training::Position attacker,
                  float seconds, float strikeAt, BallAt&& ball, float within = noticeWithin(0))
{
    if (seconds < noticeSeconds || seconds > strikeAt - strikingSeconds) return false;
    const auto now = ball(seconds);
    if (std::hypot(now.x - attacker.x, now.y - attacker.y, now.z - attacker.z) > possessionDistance) return false;
    const training::Position gap{now.x - player.x, now.y - player.y, now.z - player.z};
    const float distance = std::max(1.f, std::hypot(gap.x, gap.y, gap.z));
    const auto soon = ball(seconds + .1f);
    const training::Position ballSpeed{(soon.x - now.x) * 10.f, (soon.y - now.y) * 10.f, (soon.z - now.z) * 10.f};
    const auto along = [&](training::Position v) { return (v.x * gap.x + v.y * gap.y + v.z * gap.z) / distance; };
    const float own = along(velocity), closing = own - along(ballSpeed);
    if (own > 500.f && closing > 800.f && (distance - 150.f) / closing < within) return true;
    if (!airborne || player.z < 200.f) return false;
    for (float ahead = .1f; ahead <= 2.0f && seconds + ahead <= strikeAt; ahead += .1f) {
        const auto then = ball(seconds + ahead);
        if (std::hypot(then.x - player.x, then.y - player.y, then.z - player.z) < 350.f) return true;
    }
    return false;
}

} // namespace defense::recorded
