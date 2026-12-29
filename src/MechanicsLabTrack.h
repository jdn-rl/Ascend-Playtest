#pragma once

// The match replay steers Sensei in the arena. Practice starts and input hints use the lesson's own track.

#include "MechanicsLab.h"
#include "MechanicsLabAirRuns.h"
#include "MechanicsLabDemo.h"
#include "MechanicsLabRuns.h"
#include "MechanicsLabReplayRuns.h"
#include "MechanicsLabStepRuns.h"

namespace ascend::lab::demo {

// The tutor publishes a time once per rendered frame. Use the intervening physics steps too.
struct PlaybackTime {
    float at = -1.f;

    float sample(float presented, float elapsedPhysics)
    {
        at = std::clamp(at + elapsedPhysics, presented, presented + .05f);
        return at;
    }
};

// A flip adds its torque after the 5.5 rad/s clamp, so a flipping car turns this fast between ticks.
inline constexpr float flipSpin = 8.f;

struct Pose {
    Vec position{}, velocity{}, spin{};
    training::QuatSample rotation{};
    float stickX = 0.f, stickY = 0.f; // Right and forward.
    int roll = 0;
    bool jump = false, boost = false;
    // Recorded runs only.
    Vec ball{}, ballVelocity{};
    bool grounded = true, flipping = false, hasFlip = true, touching = false, handbrake = false, doubleJumped = false;
};

inline Drill movementTrack(Drill drill)
{
    if (drill == Drill::speedSnap) return Drill::rollCancel;
    if (drill == Drill::aerialTilt) return Drill::leanBack;
    if (drill == Drill::aerialBoost) return Drill::speedBoost;
    if (drill == Drill::aerialBoth) return Drill::fastAerial;
    if (drill == Drill::beatClock) return Drill::kickoff;
    return drill;
}
inline std::span<const Row> track(Drill drill)
{
    if (drill == Drill::rollFlight) return ringWeave;
    if (airStep(drill)) return airTracks[static_cast<std::size_t>(drill) - static_cast<std::size_t>(Drill::rollSave)];
    auto rows = tracks[static_cast<std::size_t>(movementTrack(drill))];
    if (drill == Drill::aerialBoost) return rows.first(8); // Ground run before the jump.
    if (drill == Drill::speedSnap) return rows.first(std::ranges::lower_bound(rows, .58f, {}, &Row::time) - rows.begin());
    return rows;
}
inline const Marks& marksOf(Drill drill)
{
    static constexpr Marks spin{-1.f, -1.f, -1.f, .15f, 9.f};
    return airStep(drill) ? spin : marks[static_cast<std::size_t>(movementTrack(drill))];
}
#ifdef ASCEND_LAB_STUDIO
// A run from a file, played in place of the air dribble's. Films the Benchmark's previews.
inline std::vector<RunRow> loadedRows;
inline Cut loadedCut{};
#endif
inline const Cut& cutOf(Drill drill, bool replay = false)
{
#ifdef ASCEND_LAB_STUDIO
    if (!loadedRows.empty() && drill == Drill::airDribble) return loadedCut;
#endif
    // Stop before the next action. Practice and the demonstration share the same start.
    static constexpr Cut catchBall{dribbleRun, 0.f, 2.55f};
    static constexpr Cut rollCatch{rollCatchRun, 0.f, 4.00f};
    static constexpr Cut flickSet{flickSetRun, 0.f, 3.40f};
    static constexpr Cut flickJump{flick45Run, 3.36f, 3.94f};
    static constexpr Cut flickTurn{flickTurnRun, 0.f, 2.00f};
    static constexpr Cut flickLand{flickLandRun, 0.f, 2.70f};
    // Starts with the ball about to drop just ahead of the car, so the set up is short.
    static constexpr Cut flick{flick45Run, 2.05f, 5.84f};
    // Each one ends a little after the circle.
    static constexpr Cut carry{dribbleRun, 0.f, 3.75f};
    static constexpr Cut turn{dribbleRun, 1.00f, 5.20f};
    static constexpr Cut dribble{dribbleRun, 0.f, 4.40f};
    static constexpr Cut roll{wallRollRun, 0.f, 2.75f};
    static constexpr Cut pop{wallPopRun, 0.f, 1.55f}; // Begins at 2.16 s of the full shot. He hits it and stays on the wall.
    // The steps start where the player still has the ball to deal with, not where the last one stopped.
    static constexpr Cut jump{ceilingShotRun, 2.16f, 3.32f};
    static constexpr Cut land{ceilingShotRun, 2.16f, 4.62f, {3.08f, 3.70f, 4.36f, -1.f, -1.f}};
    // On the ceiling from the start, for him and for the player. The ball hangs higher than in the full shot and still
    // rises a little, so there is time to let go, fall and flip into it.
    static constexpr Cut finish{ceilingFallRun, 0.f, 2.50f, {.03f, .20f, .78f, -1.f, -1.f}};
    static constexpr Cut climb{ceilingShotRun, 3.30f, 4.10f};
    static constexpr Cut drop{ceilingShotRun, 4.43f, 5.12f};
    static constexpr Cut hoodFlip{frontFlickRun, 4.03f, 6.20f, {4.43f, 4.66f, -1.f, -1.f, -1.f}};
    static constexpr Cut front{frontFlickRun, 2.05f, 6.20f, {2.40f, 4.43f, 4.66f, -1.f, -1.f}};
    static constexpr Cut groundPop{groundAirDribbleRun, 0.f, 1.80f, {.20f, 1.08f, 1.36f, -1.f, -1.f}};
    static constexpr Cut groundCarry{groundAirDribbleRun, 2.10f, 4.40f, {2.20f, 2.98f, 3.33f, 3.58f, -1.f}};
    static constexpr Cut ground{groundAirDribbleRun, 0.f, 5.35f, {.20f, 1.08f, 1.36f, 2.98f, 3.58f}};
    const Drill run = runOf(drill);
    if (replay && versus(drill))
        if (const auto* cut = matchReplay(drill)) return *cut;
    switch (run) {
    case Drill::catchBall: return catchBall;
    case Drill::rollCatch: return rollCatch;
    case Drill::carry: return carry;
    case Drill::dribbleTurn: return turn;
    case Drill::dribble: return dribble;
    case Drill::flickTurn: return flickTurn;
    case Drill::flickFlip:
    case Drill::flickLand: return flickLand;
    case Drill::flick45: return flick;
    case Drill::hoodSet:
    case Drill::mustySet:
    case Drill::flickSet: return flickSet;
    case Drill::hoodFlip: return hoodFlip;
    case Drill::frontFlick: return front;
    case Drill::groundPop: return groundPop;
    case Drill::groundCarry: return groundCarry;
    case Drill::groundAir: return ground;
    case Drill::flickJump: return flickJump;
    case Drill::ceilingRoll: return roll;
    case Drill::ceilingPop: return pop;
    case Drill::ceilingJump: return jump;
    case Drill::ceilingClimb: return climb;
    case Drill::ceilingDrop: return drop;
    case Drill::ceilingLand: return land;
    case Drill::ceilingFlip: return finish;
    default: break;
    }
    if (replay)
        if (const auto* cut = matchReplay(drill)) return *cut;
    return cuts[static_cast<std::size_t>(run) - firstRecorded];
}
static_assert(cuts.size() + firstRecorded == firstLive);
inline float duration(Drill drill, bool replay = false)
{
    if (dashRace(drill)) return 0.f; // Sensei drives that himself.
    return recorded(drill) ? cutOf(drill, replay).to - cutOf(drill, replay).from : track(drill).back().time;
}
// The slow replay ends once the inputs are done. The full speed one before it showed the way down.
inline float slowDuration(Drill drill, bool replay = false)
{
    const float whole = duration(drill, replay);
    return recorded(drill) || dashRace(drill) ? whole : std::min(whole, marksOf(drill).land + .35f);
}

inline Vec rotate(const training::QuatSample& q, Vec v)
{
    const Vec u{q.x, q.y, q.z};
    const Vec t = cross(u, v) * 2.f;
    return v + t * q.w + cross(u, t);
}

// World-space spin that carries one rotation to the next in `step` seconds: b * conjugate(a).
inline Vec spinBetween(const training::QuatSample& qa, const training::QuatSample& qb, float step)
{
    float w = qb.w * qa.w + qb.x * qa.x + qb.y * qa.y + qb.z * qa.z;
    Vec v{-qb.w * qa.x + qb.x * qa.w - qb.y * qa.z + qb.z * qa.y,
          -qb.w * qa.y + qb.x * qa.z + qb.y * qa.w - qb.z * qa.x,
          -qb.w * qa.z - qb.x * qa.y + qb.y * qa.x + qb.z * qa.w};
    if (w < 0.f) { w = -w; v = v * -1.f; }
    const float sine = length(v);
    return v * ((sine > 1e-5f ? 2.f * std::atan2(sine, w) / sine : 2.f) / step);
}

// Ground drills are recorded somewhere else. With a ball they are not moved.
inline Vec laneShift(Drill drill, bool sensei)
{
    const auto& rule = rules(drill);
    if (rule.ball) return {};
    const auto& cut = cutOf(drill);
    const auto first = std::lower_bound(cut.rows.begin(), cut.rows.end(), cut.from, [](const RunRow& r, float t) { return r.time < t; });
    const Vec to = sensei ? rule.sensei.position : playerSpawn(drill).position;
    return {to.x - first->x, to.y - first->y, 0.f};
}

// Swaps left and right around the plane x = middle. A car stays a car once its own sides are swapped back.
inline void mirror(Pose& pose, float middle)
{
    pose.position.x = 2.f * middle - pose.position.x;
    pose.ball.x = 2.f * middle - pose.ball.x;
    pose.velocity.x = -pose.velocity.x;
    pose.ballVelocity.x = -pose.ballVelocity.x;
    pose.spin = {pose.spin.x, -pose.spin.y, -pose.spin.z};
    const auto q = pose.rotation;
    pose.rotation = {q.z, -q.y, -q.x, q.w};
    pose.stickX = -pose.stickX;
    pose.roll = -pose.roll;
}

// One moment of a recorded run. `mirrored` swaps left and right, so the same shot comes off the other wall.
inline Pose sampleRun(Drill drill, float seconds, bool sensei = true, bool mirrored = false, bool replay = false)
{
    const auto& cut = cutOf(drill, sensei && replay);
    const auto rows = cut.rows;
    const float at = std::clamp(cut.from + std::max(0.f, seconds), cut.from, cut.to);
    auto next = std::upper_bound(rows.begin(), rows.end(), at, [](float t, const RunRow& r) { return t < r.time; });
    next = std::clamp(next, rows.begin() + 1, rows.end() - 1);
    const auto& a = *(next - 1);
    const auto& b = *next;
    const float step = std::max(1e-4f, b.time - a.time), u = std::clamp((at - a.time) / step, 0.f, 1.f);
    const training::QuatSample qa{a.qw, a.qx, a.qy, a.qz}, qb{b.qw, b.qx, b.qy, b.qz};
    const auto& held = u < 1.f ? a : b;
    Pose pose;
    const Vec shift = laneShift(drill, sensei);
    pose.position = Vec{a.x, a.y, a.z} * (1.f - u) + Vec{b.x, b.y, b.z} * u + shift;
    pose.ball = Vec{a.bx, a.by, a.bz} * (1.f - u) + Vec{b.bx, b.by, b.bz} * u;
    pose.rotation = training::slerpQuatShortest(qa, qb, u);
    pose.velocity = (Vec{b.x, b.y, b.z} - Vec{a.x, a.y, a.z}) * (1.f / step);
    pose.ballVelocity = (Vec{b.bx, b.by, b.bz} - Vec{a.bx, a.by, a.bz}) * (1.f / step);
    pose.spin = spinBetween(qa, qb, step);
    pose.stickX = held.stickX / 100.f;
    pose.stickY = held.stickY / 100.f;
    pose.roll = held.roll > 40 ? 1 : held.roll < -40 ? -1 : 0;
    pose.jump = held.state & 1;
    pose.boost = held.state & 2;
    pose.handbrake = held.state & 4;
    pose.grounded = held.state & 8;
    pose.flipping = held.state & 16;
    pose.doubleJumped = held.state & 32;
    pose.hasFlip = held.state & 64;
    pose.touching = held.state & 128;
    if ((drill == Drill::catchBall || drill == Drill::dribble) && seconds < 1.20f) {
        // Start with a moving drop that meets Sensei's roof cleanly without pausing.
        const float time = std::max(0.f, seconds);
        const float drop = std::min(.85f, time);
        const float blend = std::clamp((time - .85f) / .35f, 0.f, 1.f);
        const Vec feed{-1609.f, -3420.f + 620.f * time, 385.f - 325.f * drop * drop};
        const Vec speed{0.f, 620.f, time < .85f ? -650.f * time : 0.f};
        const float mix = blend * blend * (3.f - 2.f * blend);
        pose.ballVelocity = speed * (1.f - mix) + pose.ballVelocity * mix
            + (pose.ball - feed) * (6.f * blend * (1.f - blend) / .35f);
        pose.ball = feed * (1.f - mix) + pose.ball * mix;
        pose.touching = time >= .85f && pose.touching;
    }
    // Without a ball both cars keep to their own lane, so the run turns around its own start.
    if (mirrored) mirror(pose, rules(drill).ball ? 0.f : sensei ? rules(drill).sensei.position.x : playerSpawn(drill).position.x);
    return pose;
}

// Whether Sensei can show it rolling the other way. A mirrored flight also mirrors its course.
constexpr bool canMirror(Drill drill) { return rules(drill).kind != Kind::scenario || versus(drill); }

inline Pose sample(Drill drill, float seconds, bool mirrored = false, bool replay = false)
{
    if (recorded(drill)) return sampleRun(drill, seconds, true, mirrored, replay);
    if (dashRace(drill)) {
        Pose waiting;
        waiting.position = rules(drill).sensei.position;
        return waiting;
    }
    const auto rows = track(drill);
    const bool past = seconds >= rows.back().time;
    seconds = std::clamp(seconds, 0.f, rows.back().time);
    auto next = std::upper_bound(rows.begin(), rows.end(), seconds, [](float t, const Row& r) { return t < r.time; });
    next = std::clamp(next, rows.begin() + 1, rows.end() - 1);
    const auto& a = *(next - 1);
    const auto& b = *next;
    const float step = std::max(1e-4f, b.time - a.time), u = std::clamp((seconds - a.time) / step, 0.f, 1.f);
    const training::QuatSample qa{a.qw, a.qx, a.qy, a.qz}, qb{b.qw, b.qx, b.qy, b.qz};
    Pose pose;
    pose.position = Vec{a.x, a.y, a.z} * (1.f - u) + Vec{b.x, b.y, b.z} * u;
    if (drill == Drill::aerialBoost) pose.position = pose.position + rules(drill).sensei.position - rules(Drill::speedBoost).sensei.position;
    pose.rotation = training::slerpQuatShortest(qa, qb, u);
    if (!past) {
        pose.velocity = (Vec{b.x, b.y, b.z} - Vec{a.x, a.y, a.z}) * (1.f / step);
        pose.spin = spinBetween(qa, qb, step);
    }
    const auto& held = u < 1.f ? a : b;
    pose.stickX = held.stickX / 100.f;
    pose.stickY = held.stickY / 100.f;
    pose.roll = held.roll > 40 ? 1 : held.roll < -40 ? -1 : 0;
    pose.jump = held.buttons & 1;
    pose.boost = held.buttons & 2;
    if (mirrored) mirror(pose, rows.front().x);
    return pose;
}

// Demonstrations that start up in the air. The player watches those from beside them, not from the floor.
inline bool watchedFromAir(Drill drill)
{
    return recorded(drill) ? rules(drill).ball && sampleRun(drill, 0.f).position.z > 400.f : rules(drill).launches;
}

// Where to watch one from: beside the flight, a little below it and clear of both the car and the ball.
inline Vec airSeat(Drill drill, bool mirrored, bool replay = false)
{
    Vec low{1e6f, 1e6f, 1e6f}, high{-1e6f, -1e6f, -1e6f};
    const auto each = [&](auto&& use) {
        for (float t = 0.f; t < duration(drill, replay); t += .05f) {
            const auto pose = sample(drill, t, mirrored, replay);
            if (pose.ball.y > 4900.f) break;
            use(pose.position);
            if (rules(drill).ball) use(pose.ball);
        }
    };
    each([&](const Vec& p) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    });
    const Vec middle = (low + high) * .5f;
    Vec best = middle;
    float bestGap = -1.f;
    // The nearest clear seat wins: first towards the middle of the field, then the other side, then behind.
    for (const float away : {650.f, 800.f, 1000.f, 1250.f}) {
        const float in = middle.x > 0.f ? -1.f : 1.f;
        for (const Vec side : {Vec{in, -.35f, 0.f}, Vec{-in, -.35f, 0.f}, Vec{0.f, -1.f, 0.f}}) {
            const Vec seat{middle.x + side.x * away, middle.y + side.y * away, std::clamp(middle.z - 80.f, 200.f, 1700.f)};
            if (std::abs(seat.x) > 3700.f || std::abs(seat.y) > 4700.f) continue;
            float gap = 1e6f;
            each([&](const Vec& p) { gap = std::min(gap, length(p - seat)); });
            if (gap > bestGap) { bestGap = gap; best = seat; }
            if (gap > 420.f) return seat;
        }
    }
    return best;
}

// The way Sensei first rolls in a demonstration, small corrections aside: -1 left, 1 right, 0 when he never does.
inline int rollSide(Drill drill, bool mirrored = false)
{
    int side = 0, held = 0;
    for (float t = 0.f; t < duration(drill) && held < 4; t += .04f) {
        const int roll = static_cast<int>(sample(drill, t).roll);
        held = roll && roll == side ? held + 1 : roll != 0;
        side = roll;
    }
    if (held < 4) side = 0;
    return mirrored ? -side : side;
}

// How the player starts a rep: always the way Sensei did.
inline Pose playerStart(Drill drill, bool mirrored) { return sampleRun(drill, 0.f, false, mirrored); }

// The ball lies on the car's roof here, instead of falling onto it or bouncing off.
inline bool riding(Vec car, Vec ball, Vec ballVelocity)
{
    const float up = ball.z - car.z;
    return std::hypot(ball.x - car.x, ball.y - car.y) < 90.f && up > 115.f && up < 145.f && std::abs(ballVelocity.z) < 60.f;
}

// The dribble steps end here. Sensei's own run passes through it shortly before its end.
inline float circleTime(Drill drill) { return std::max(0.f, duration(drill) - .35f); }
inline Vec dribbleCircle(Drill drill, bool mirrored)
{
    auto at = sampleRun(drill, circleTime(drill), true, mirrored).position;
    at.z = 0.f;
    return at;
}

} // namespace ascend::lab::demo
