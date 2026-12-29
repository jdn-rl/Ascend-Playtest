#pragma once

// Reference inputs for every drill, plus deliberate mistakes. Used by the offline RocketSim
// check and to record Sensei's demonstrations.

#include "../src/MechanicsLabGuide.h"

namespace ascend::lab::scripts {

struct Controls {
    float throttle = 0.f, steer = 0.f, pitch = 0.f, yaw = 0.f, roll = 0.f;
    bool jump = false, boost = false, handbrake = false;
};

enum class Mistake {
    none, singleJump, wrongWay, slowSecondJump, noCancel, earlyCancel, lateCancel, releasedCancel, noRoll, lateRoll,
    releasedRoll, noBoost, boostGap, shortJump, noLean, heldLean, lateSecond, keepsStickNeutral, rollTapped, sloppyFlight,
    sideways, crookedRunUp, constantPull,
};

inline int kickoffJump = 44;
inline int kickoffTurn = 12; // Ticks of steering away from the roll before the jump.

struct Style {
    int side = 1;              // Air roll direction.
    Mistake mistake = Mistake::none;
    bool keyboard = false;     // Digital inputs only.
    float reaction = 0.f;      // Seconds between a suggestion and the hand following it.
    bool wall = false;         // The landing step's other start.
};

// Air control that brings the wheels under the car with the nose along `ahead`.
inline void level(Controls& c, const Frame& f, Vec ahead)
{
    const auto stick = guide::steerNose(f, unit({ahead.x, ahead.y, 0.f}), 0.f);
    c.pitch = -stick.y;
    c.yaw = stick.x;
    c.roll = std::clamp(2.5f * std::atan2(f.right.z, f.up.z) - .45f * f.rollRate(), -1.f, 1.f);
}

// Meets a ball crossing in front of the goal from behind it, so it goes in.
inline Controls shootCrossing(const Frame& f)
{
    // Pace himself so they meet once the ball is in front of the goal.
    const float going = f.ball.x * f.ballVelocity.x < 0.f ? std::max(100.f, std::abs(f.ballVelocity.x)) : 0.f;
    float time = going > 0.f ? std::max(0.f, (std::abs(f.ball.x) - 150.f) / going) : 0.f;
    Vec at = f.ball;
    for (int i = 0; i < 4; ++i) {
        at = f.ball + f.ballVelocity * time;
        time = std::max(time, length(at - f.position) / 1700.f);
    }
    const Vec shot = unit(Vec{0.f, 5200.f, 93.f} - at);
    const Vec to = at - shot * 95.f - f.position, gap = unit(to);
    const float wanted = length(to) / std::max(.05f, time), speed = dot(f.velocity, f.forward);
    return {.throttle = std::clamp((wanted - speed) / 200.f, -1.f, 1.f), .steer = std::clamp(dot(gap, f.right) * 4.f, -1.f, 1.f),
            .boost = wanted > speed + 200.f && dot(gap, f.forward) > .9f};
}

// Ticks at 120 Hz from the start of the rep.
inline Controls script(Drill drill, int tick, const Frame& f, const Attempt& attempt, const Style& style)
{
    Controls c;
    const auto m = style.mistake;
    const float side = static_cast<float>(style.side);
    const auto mechanic = rules(drill).mechanic;
    if (drill == Drill::race || drill == Drill::ballRace) {
        const bool turned = f.forward.y * (drill == Drill::race ? -1.f : 1.f) > .5f && attempt.landAt >= 0.f;
        if (turned) {
            c.throttle = 1.f;
            c.boost = true;
            if (drill == Drill::ballRace && f.ball.z > -500.f) return shootCrossing(f);
            const Vec to = drill == Drill::race ? Vec{f.position.x, raceFinish - 1500.f, 0.f} : ballRaceSpot;
            const Vec gap = unit(to - f.position);
            c.steer = std::clamp(dot(gap, f.right) * 3.f, -1.f, 1.f);
            return c;
        }
        drill = Drill::halfFlip;
    }
    if (mechanic == Mechanic::halfFlip) {
        constexpr int first = 6, second = 12;
        const int cancel = second + (m == Mistake::earlyCancel ? 10 : m == Mistake::lateCancel ? 56 : 38);
        const int roll = cancel + 12;
        const bool pulls = m != Mistake::wrongWay;
        c.throttle = -1.f;
        c.jump = tick < first || (m != Mistake::singleJump && tick >= second && tick < second + 3);
        if (tick < cancel) c.pitch = pulls ? 1.f : -1.f;
        if (drill == Drill::backflip) {
            c.pitch = tick < second + 30 ? c.pitch : 0.f;
            return c;
        }
        if (m != Mistake::noCancel && tick >= cancel && tick < second + (m == Mistake::releasedCancel ? 46 : 90)) c.pitch = -1.f;
        if (m == Mistake::noCancel && tick >= second + 30) c.pitch = 0.f;
        if (drill == Drill::flipCancel) {
            // Cancel and nothing else: he comes down on his roof and stays there.
            if (tick >= second) c.throttle = 0.f;
            if (m == Mistake::none && tick >= cancel) c.pitch = f.position.z > 52.f || f.velocity.z > 0.f ? -1.f : 0.f;
            return c;
        }
        // All the way over, until the wheels are under him.
        if (m != Mistake::noRoll && tick >= roll && (tick < roll + 24 || f.up.z < .80f)) c.roll = side;
        if (drill != Drill::rollLanding && m != Mistake::noBoost && tick >= roll + 22) { c.boost = true; c.throttle = 1.f; }
        if (attempt.landAt >= 0.f) c = {.throttle = 1.f, .boost = drill != Drill::rollLanding && m != Mistake::noBoost};
        return c;
    }
    if (mechanic == Mechanic::speedFlip) {
        const bool kickoff = drill == Drill::kickoff || drill == Drill::beatClock;
        const int first = kickoff ? kickoffJump : 30, second = first + (m == Mistake::slowSecondJump ? 50 : 9);
        const bool full = drill == Drill::speedFlip || kickoff;
        const bool boosted = full || drill == Drill::speedBoost;
        c.throttle = 1.f;
        c.boost = boosted && m != Mistake::noBoost && !(m == Mistake::boostGap && tick >= second && tick < second + 30);
        if (kickoff && tick < kickoffTurn) c.steer = -side;
        c.jump = (tick >= first && tick < first + 5) || (m != Mistake::singleJump && tick >= second && tick < second + 3);
        const int cancel = second + (m == Mistake::lateCancel ? 20 : 4);
        const bool rolls = drill != Drill::frontFlip && m != Mistake::noRoll;
        if (tick >= first && tick < cancel) c.pitch = m == Mistake::wrongWay ? 0.f : -1.f;
        // Every input is there, but the flip points off to the side.
        if (m == Mistake::sideways && tick >= first && tick < cancel) { c.pitch = -.75f; c.yaw = side; }
        if (m == Mistake::crookedRunUp && tick > 4 && tick < first) c.steer = side;
        if (m == Mistake::wrongWay && tick >= first && tick < cancel) c.yaw = side;
        const bool lands = m == Mistake::none && attempt.ended && attempt.landAt < 0.f && f.position.z > 20.f;
        if (drill == Drill::frontFlip) { if (tick >= second + 20) c.pitch = 0.f; return c; }
        if (rolls && tick >= (m == Mistake::lateRoll ? second + 6 : first)
            && tick < second + (m == Mistake::releasedRoll ? 8 : 56)) c.roll = side;
        if (drill == Drill::rollFlip) { if (lands) level(c, f, f.velocity); return c; }
        if (m == Mistake::noCancel) { if (tick >= second + 20) c.pitch = 0.f; }
        else if (tick >= cancel && tick < second + (m == Mistake::releasedCancel ? 34 : 82)) c.pitch = 1.f;
        return c;
    }
    if (mechanic == Mechanic::fastAerial) {
        const int hold = m == Mistake::shortJump ? 8 : 24;
        const int second = hold + (m == Mistake::lateSecond ? 70 : 4);
        c.throttle = 1.f;
        // The jumps come first, on their own. Boost joins in after.
        const bool boosts = drill != Drill::leanBack && drill != Drill::aerialTilt && drill != Drill::tapJump;
        c.boost = boosts && m != Mistake::noBoost;
        c.jump = tick < hold;
        if (m != Mistake::noLean && tick < (m == Mistake::heldLean ? 400 : hold)) c.pitch = 1.f;
        if (drill == Drill::longJump) { c.pitch = 0.f; return c; }
        if (attempt.ended) {
            c.boost = false;
            if (!f.grounded) level(c, f, f.velocity);
            return c;
        }
        if (drill == Drill::leanBack || drill == Drill::aerialTilt) return c;
        if (m != Mistake::singleJump && tick >= second && tick < second + 6) c.jump = true;
        if (tick > second + 8 && m != Mistake::heldLean) {
            const Vec gap = highBallSpot - f.position;
            const float left = std::max(.35f, 1.75f - static_cast<float>(tick) / 120.f);
            const Vec push = (gap * (1.f / left) - f.velocity) * (2.f / left) + Vec{0.f, 0.f, 650.f};
            const Vec target = drill == Drill::highBall ? unit(push) : unit(Vec{0.f, .55f, .84f});
            const auto stick = guide::steerNose(f, target, 0.f);
            c.pitch = -stick.y;
            c.yaw = stick.x;
        }
        return c;
    }

    // Air roll drills follow the guide, the way a player would.
    const bool tapped = m == Mistake::rollTapped && tick % 60 > 30;
    c.roll = m == Mistake::noRoll || tapped ? 0.f : side;
    if (drill == Drill::rollSave) {
        const float from = m == Mistake::lateRoll ? 1.15f : style.reaction;
        c.roll = m == Mistake::noRoll || tick < 120.f * from ? 0.f : side * static_cast<float>(std::abs(guide::suggest(attempt, f, true, style.side).roll));
        return c;
    }
    if (drill == Drill::rollOver) {
        if (std::abs(attempt.totalRoll) > 5.6f || (attempt.totalRoll * side > 4.6f && f.up.z > .75f)) c.roll = 0.f;
        return c;
    }
    if (m == Mistake::keepsStickNeutral) return c;
    const auto suggestion = guide::suggest(attempt, f, true, style.side);
    if (uprightRoute(drill) || drill == Drill::ringInverted || drill == Drill::rollPuzzle)
        c.roll = m == Mistake::noRoll ? 0.f : static_cast<float>(suggestion.roll);
    auto stick = suggestion.stick;
    if (m == Mistake::wrongWay) stick = {-stick.x, -stick.y};
    if (m == Mistake::constantPull) stick = {0.f, -1.f};
    if (style.reaction > 0.f && drill != Drill::tornado && drill != Drill::rollLift) stick = guide::steerNose(f, attempt.aim(f).nose, style.reaction);
    if (style.keyboard) stick = guide::toKeys(stick);
    if (m == Mistake::sloppyFlight) stick = {1.f, 0.f};
    c.pitch = -stick.y;
    c.yaw = stick.x;
    c.boost = suggestion.boost && drill != Drill::rollCircle && drill != Drill::tornado && drill != Drill::rollLift;
    c.throttle = c.boost ? 1.f : 0.f;
    return c;
}

} // namespace ascend::lab::scripts
