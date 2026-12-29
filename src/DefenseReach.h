#pragma once

#include "DefenseTakes.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

// A play has to exist before it can be defended. Many recordings leave the player close enough to stuff the
// ball before the attacker has it. Those plays start later in the recording, or with the player further
// back towards goal, until the attack comes first.
namespace defense::recorded {

inline constexpr float contactReach = 220.f;    // Car center to ball center when they meet.
inline constexpr float attackerContact = 230.f;
inline constexpr float settleSeconds = .5f;     // The attacker gets this long on the ball first.
inline constexpr float leadSeconds = .8f;       // How long before his first touch a trimmed play starts.
inline constexpr float shortestBuildup = 1.6f;  // A trimmed play still leaves this long before the strike.

// A full send: throttle, boost while it lasts, and one flip.
struct FullSend {
    float speed, boost, travelled = 0.f, time = 0.f;
    bool flipped = false;
    void step(float dt)
    {
        const float throttle = speed < 1400.f ? 1600.f - speed * (1440.f / 1400.f) : speed < 1410.f ? 160.f - (speed - 1400.f) * 16.f : 0.f;
        speed += (throttle + (boost > 0.f ? 991.7f : 0.f)) * dt;
        boost -= 33.3f * dt;
        if (!flipped && time > .35f && speed > 900.f) flipped = true, speed += 500.f;
        speed = std::min(speed, 2300.f);
        travelled += speed * dt;
        time += dt;
    }
};

// Seconds until the player could be on the ball. It errs on the fast side, so a play that passes is safe.
inline float earliestReach(const Play& play)
{
    const auto& start = play.defenderStart;
    const auto& q = start.quat;
    const float fx = 1.f - 2.f * (q.y * q.y + q.z * q.z), fy = 2.f * (q.x * q.y + q.w * q.z);
    const float last = play.ball.empty() ? 0.f : play.ball.back().time;
    const float boost = play.clip ? static_cast<float>(play.clip->defenderBoost) : 100.f;
    constexpr float dt = 1.f / 60.f;
    for (float at = 0.f; at <= last; at += dt) {
        const auto target = ballAt(play.ball, at);
        const float dx = target.x - start.pos.x, dy = target.y - start.pos.y, flat = std::hypot(dx, dy);
        const float turn = flat > 1.f ? std::abs(std::atan2(fx * dy - fy * dx, fx * dx + fy * dy)) : 0.f;
        // Backing up into a half flip beats turning all the way round.
        const float around = std::min(turn, std::numbers::pi_v<float> - turn) * .22f + (turn > 1.6f ? .35f : 0.f);
        const float rise = std::max(0.f, target.z - 250.f);
        if (at < (rise > 0.f ? .25f + rise / 1100.f : 0.f)) continue; // Off the ground and up, as in a fast aerial.
        FullSend run{std::max(0.f, flat > 1.f ? (start.vel.x * dx + start.vel.y * dy) / flat : 0.f), boost};
        for (float t = around; t < at; t += dt) run.step(dt);
        if (run.travelled + contactReach >= flat) return at;
    }
    return last;
}

// When the attacker first has the ball. The strike if he never does.
inline float attackBegins(const Play& play)
{
    for (float at = 0.f; at <= play.eventTime; at += 1.f / 60.f) {
        const auto car = play.poseAt(at, false, false).motion.position;
        const auto ball = ballAt(play.ball, at);
        if (std::hypot(ball.x - car.x, ball.y - car.y, ball.z - car.z) <= attackerContact) return at;
    }
    return play.eventTime;
}

// A touch that ends the play before there is one. A recorded attacker has the ball when his recording says so.
// A live bot may take longer, but only so long before a loose ball is anyone's.
inline constexpr float looseBallSeconds = 1.5f;
inline bool tooEarly(float seconds, float attackAt, bool attackerTouched, bool live)
{
    if (attackerTouched) return false;
    return seconds < attackAt + (live ? looseBallSeconds : 0.f);
}

inline bool attackComesFirst(const Play& play)
{
    // A double tap can start with a ball already driven at the backboard.
    // The first contact in the remaining track can be the second touch.
    if (play.clip && std::string_view(play.clip->situation) == "double_tap"
        && !play.ball.empty() && play.ball.front().vel.y < -1800.f)
        return earliestReach(play) >= 1.5f;
    return earliestReach(play) >= std::min(attackBegins(play) + settleSeconds, play.eventTime);
}

// Starts the play this far into its recording.
inline void trimPlay(Play& play, float seconds)
{
    if (seconds <= 0.f) return;
    for (auto* track : {&play.attacker, &play.ball}) {
        const auto next = std::find_if(track->begin(), track->end(), [&](const Sample& s) { return s.time > seconds; });
        if (next == track->begin() || next == track->end()) return;
        const auto a = *(next - 1), b = *next;
        const float dt = std::max(1e-5f, b.time - a.time), u = (seconds - a.time) / dt;
        const auto mix = [u](training::Position p, training::Position r) {
            return training::Position{p.x + (r.x - p.x) * u, p.y + (r.y - p.y) * u, p.z + (r.z - p.z) * u};
        };
        Sample first = a;
        const auto x = sampleCarAxis(a.pos.x, b.pos.x, a.vel.x, b.vel.x, dt, u), y = sampleCarAxis(a.pos.y, b.pos.y, a.vel.y, b.vel.y, dt, u),
                   z = sampleCarAxis(a.pos.z, b.pos.z, a.vel.z, b.vel.z, dt, u);
        if (track == &play.attacker) first.pos = {x.position, y.position, z.position}, first.vel = {x.velocity, y.velocity, z.velocity};
        else first.pos = mix(a.pos, b.pos), first.vel = mix(a.vel, b.vel);
        first.angVel = mix(a.angVel, b.angVel);
        first.quat = training::slerpQuatShortest(a.quat, b.quat, u);
        first.time = seconds;
        *(next - 1) = first;
        track->erase(track->begin(), next - 1);
        for (auto& sample : *track) sample.time -= seconds;
    }
    play.eventTime -= seconds;
    play.duration -= seconds;
}

// Makes the attack come first. False if no start does, and then the play should not be used.
inline bool letAttackComeFirst(Play& play)
{
    if (play.ball.empty() || play.attacker.empty()) return false;
    if (attackComesFirst(play)) return true;
    trimPlay(play, std::min(attackBegins(play) - leadSeconds, play.eventTime - shortestBuildup));
    if (attackComesFirst(play)) return true;
    // Back towards goal, still between the ball and the net, facing the play.
    const auto from = play.defenderStart.pos;
    constexpr float step = 100.f;
    const float deepest = std::min(-4900.f, from.y); // Never forward of where he was recorded.
    for (float y = from.y; y >= deepest - step; y -= step) {
        const float depth = std::clamp((from.y - y) / std::max(1.f, from.y - deepest), 0.f, 1.f);
        auto& start = play.defenderStart;
        start.pos = {from.x + (std::clamp(from.x, -700.f, 700.f) - from.x) * depth, std::max(y, deepest), from.z};
        const auto ball = play.ball.front().pos;
        const float yaw = std::atan2(ball.y - start.pos.y, ball.x - start.pos.x);
        start.quat = {std::cos(yaw / 2.f), 0.f, 0.f, std::sin(yaw / 2.f)};
        start.vel = start.angVel = {};
        if (attackComesFirst(play)) return true;
    }
    return false;
}

// Keep a readable lead into the first action even when the recording has a
// long stretch of loose ball. Use the same start for simulation and Free Play.
inline bool preparePossession(Play& play, int tier)
{
    if (play.ball.empty() || play.attacker.empty() || !play.clip) return false;
    const float cut = std::min(play.clip->initiationTime - 1.55f,
        std::max(attackBegins(play) - leadSeconds, play.eventTime - 4.5f));
    const std::string_view situation = play.clip->situation;
    if (cut > 0.f && situation != "double_tap" && situation != "flip_reset"
        && play.poseAt(cut, false, false).motion.position.z < 80.f) trimPlay(play, cut);
    // Follow the wall reset down the inside lane from our own half.
    if (tier == 1 && situation == "flip_reset") {
        auto& start = play.defenderStart;
        start.pos = {1150.f, -2260.f, 17.f};
        start.vel = {0.f, -1120.f, 0.f};
        start.quat = {.70710678f, 0.f, 0.f, -.70710678f};
        return openingSpace(play, start.pos) >= 0.f && attackComesFirst(play);
    }
    for (int step : {0, 3, 6, 9, 11, 12}) {
        play.defenderStart = recoveryStart(play, tier, step);
        if (openingSpace(play, play.defenderStart.pos) >= 0.f && attackComesFirst(play)) return true;
    }
    return false;
}

// A long carry on rails can be stolen long before its shot, so the attack in the title never happened. Above Beginner
// such a play starts this close to its strike, with the player goal side of the ball.
inline constexpr float longestBuildup = 4.5f;
inline constexpr float goalSideRoom = 2500.f;

inline void shortenBuildup(Play& play)
{
    if (play.ball.empty() || play.attacker.empty() || play.eventTime <= longestBuildup + .5f) return;
    trimPlay(play, play.eventTime - longestBuildup);
    const auto ball = play.ball.front().pos;
    auto& start = play.defenderStart;
    start.pos = {ball.x * .4f, std::min(start.pos.y, std::max(-4900.f, ball.y - goalSideRoom)), start.pos.z};
    const float yaw = std::atan2(ball.y - start.pos.y, ball.x - start.pos.x);
    start.quat = {std::cos(yaw / 2.f), 0.f, 0.f, std::sin(yaw / 2.f)};
    start.vel = start.angVel = {};
}

// Recordings whose own finish a set defender nearly always saves. The attacker stops following them this many seconds
// before the strike and finishes the play himself. Chosen with tests/sim/DefenseThreat.cpp.
struct EarlyFinish { std::string_view id; float seconds; };
inline constexpr EarlyFinish earlyFinishes[]{
    {"intermediate-ground-carry-flick-6", 1.1f}, {"intermediate-direct-shot-2", 1.6f},
    {"intermediate-corner-wall-clear-4", 1.6f}, {"intermediate-corner-wall-clear-5", 1.6f},
    {"intermediate-corner-wall-clear-6", 1.6f}, {"intermediate-corner-wall-clear-7", 1.6f},
    {"intermediate-backboard-rebound-3", .7f}, {"advanced-ground-carry-flick-6", 1.6f},
    {"advanced-ground-carry-flick", 1.1f}, {"advanced-corner-wall-clear-2", .3f},
    {"advanced-corner-wall-clear-7", .7f}, {"advanced-backboard-rebound-5", .3f},
};

inline bool finishesHimself(const Play& play, float seconds)
{
    if (!play.clip) return false;
    const auto known = std::ranges::find(earlyFinishes, std::string_view(play.clip->id), &EarlyFinish::id);
    return known != std::end(earlyFinishes) && seconds >= play.eventTime - known->seconds;
}

// Makes the play for one opening. False if no start of it is fair. `whole` keeps the full recording.
inline bool openingPlay(Play& play, const Opening& opening, int tier, bool whole)
{
    play = buildPlay(openingClip(opening), opening.take, {});
    if (tier > 0 && !whole) shortenBuildup(play);
    return letAttackComeFirst(play);
}

// The openings that can be played, with every one that no start could save left out.
inline std::vector<Opening> fairOpenings(int tier, bool live, int focus)
{
    auto pool = openings(tier, live, focus);
    std::erase_if(pool, [&](const Opening& opening) {
        Play play;
        return !openingPlay(play, opening, tier, live);
    });
    return pool;
}

} // namespace defense::recorded
