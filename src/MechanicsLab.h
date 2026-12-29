#pragma once

// Mechanics Lab judging: one rep of any drill, and the saved progress.
// Nothing here touches the game, so every detector can be driven by tests and by
// RocketSim. The lesson flow is in MechanicsLabTutor.h, the words in MechanicsLabText.h.

#include "MechanicsLabMoves.h"

namespace ascend::lab {

// Starting values from RocketSim and the creator's videos. Tune with real attempts.
namespace limits {
inline constexpr float cancelFrom = .18f, cancelTo = .40f;   // Half flip: nose up, not yet over.
inline constexpr float flipTorque = .65f;                    // The flip pushes this long. Let go early and it resumes.
inline constexpr float quickCancelStep = .115f, quickCancelFull = .080f;
inline constexpr float quickFlipStep = .32f, quickFlipFull = .26f;
inline constexpr float longJump = .165f;
inline constexpr float aerialHeight = 600.f, aerialSeconds = 1.25f;
inline constexpr float topSpeed = 2100.f;
// A speed flip only counts if the car keeps going mostly straight and comes out faster. In RocketSim a
// textbook flip drifts 15 degrees with boost and 27 without, and one aimed off to the side 22 and 41.
inline constexpr float driftSlow = 34.f, driftStep = 20.f, driftFull = 18.f; // Degrees off the start line.
inline constexpr float straightStep = 25.f, straightFull = 15.f;
inline constexpr float fastStep = 1900.f;                      // Already this fast counts as enough speed.
inline constexpr float gainStep = 1100.f;                      // Otherwise the flip has to add this much.
inline constexpr float lifted = .8f;                           // Nose 53 degrees up, which takes several taps.
inline constexpr float markerDot = .92f, markerSeconds = 1.f;  // Nose within 23 degrees of the marker.
inline constexpr float kph = .036f;
inline constexpr float noseLoop = 3.05f;                       // Radians climbed with the stick going around: up and over.
}

// Hold the car's origin still but leave all three axes under real air control.
// Each new opening is another quarter roll, with a different nose correction.
struct Cutout {
    static constexpr unsigned count = 3;
    static constexpr float settle = .24f;
    unsigned matched = 0;
    float held = 0.f;
    bool rolled = false;

    struct Pose { Vec nose, roof; };
    Pose target(int side) const
    {
        const float sign = side < 0 ? -1.f : 1.f;
        const Vec nose = unit(matched == 0 ? Vec{0.f, 1.f, .36f}
            : matched == 1 ? Vec{-.34f * sign, 1.f, 0.f} : Vec{0.f, 1.f, -.36f});
        const Vec right = unit(cross({0.f, 0.f, 1.f}, nose));
        return {nose, matched == 1 ? cross(right, nose) : right * (matched == 0 ? sign : -sign)};
    }
    float error(const Frame& f, int side) const
    {
        const auto [nose, roof] = target(side);
        // Rotation angle from the trace of the relative rotation matrix.
        float trace = dot(f.forward, nose) + dot(f.up, roof) + dot(f.right, cross(roof, nose));
        return std::acos(std::clamp(.5f * (trace - 1.f), -1.f, 1.f)) * 57.29578f;
    }
    bool update(const Frame& f, int side, float dt)
    {
        rolled |= std::abs(f.roll) > .4f;
        held = rolled && error(f, side) <= 15.f && length(f.spin) < 1.2f ? held + dt : 0.f;
        if (held < settle) return false;
        held = 0.f;
        rolled = false;
        return ++matched == count;
    }

    // The opening is a copy of the player's own car, this many times its size, standing in a wall.
    static constexpr float scale = 4.2f, wallWidth = 430.f, wallHeight = 330.f; // The wall's are halves.
    static constexpr float reach = 78.f * scale; // A car's farthest corner from its middle.
    static constexpr Vec wall{0.f, 900.f, 215.f}; // From the player's car.
};

// The turn that points a car's nose and roof these ways.
inline training::QuatSample facing(Vec nose, Vec roof)
{
    const Vec right = cross(roof, nose);
    // Unreal keeps forward, right and up as the rows of its matrix.
    const float m[3][3]{{nose.x, nose.y, nose.z}, {right.x, right.y, right.z}, {roof.x, roof.y, roof.z}};
    const float trace = m[0][0] + m[1][1] + m[2][2];
    if (trace > 0.f) {
        const float s = .5f / std::sqrt(trace + 1.f);
        return {.25f / s, (m[1][2] - m[2][1]) * s, (m[2][0] - m[0][2]) * s, (m[0][1] - m[1][0]) * s};
    }
    if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const float s = 2.f * std::sqrt(1.f + m[0][0] - m[1][1] - m[2][2]);
        return {(m[1][2] - m[2][1]) / s, .25f * s, (m[1][0] + m[0][1]) / s, (m[2][0] + m[0][2]) / s};
    }
    if (m[1][1] > m[2][2]) {
        const float s = 2.f * std::sqrt(1.f + m[1][1] - m[0][0] - m[2][2]);
        return {(m[2][0] - m[0][2]) / s, (m[1][0] + m[0][1]) / s, .25f * s, (m[2][1] + m[1][2]) / s};
    }
    const float s = 2.f * std::sqrt(1.f + m[2][2] - m[0][0] - m[1][1]);
    return {(m[0][1] - m[1][0]) / s, (m[2][0] + m[0][2]) / s, (m[2][1] + m[1][2]) / s, .25f * s};
}
inline constexpr float runUpSeconds = 2.2f;
inline constexpr float reboundSeconds = 1.6f; // After Sensei's touch, the player still gets a moment to score.

// Where the marker sits in the first pointing drill: a little right, a little up.
inline const Vec markerNose = unit({.40f, .85f, .34f});

// Gains found with a RocketSim sweep: every setting that flew all rings with both stick and keys,
// both roll directions and up to 100 ms of extra reaction time, then the middle of that group.
// Nose direction that carries a boosting car through `target`, allowing for gravity and the
// speed it already has. Never points back or straight up: both end the flight.
struct Course {
    Vec nose{};
    float push = 0.f;  // Acceleration still wanted, uu/s^2.
    // Boost only while the nose is near enough to the course to help.
    bool boost(const Frame& f) const { return dot(f.forward, nose) * push > 480.f && dot(f.forward, nose) > .6f; }
};

inline Course aimAt(const Frame& f, Vec target)
{
    const Vec gap = target - f.position;
    const float seconds = std::clamp(gap.y / std::max(f.velocity.y, 700.f), .80f, 1.6f);
    const Vec wanted{gap.x / seconds, 1150.f, gap.z / seconds};
    Vec push = (wanted - f.velocity) * 1.8f + Vec{0.f, 0.f, 650.f};
    push.y = std::max(push.y, 450.f);
    const float flat = std::hypot(push.x, push.y);
    push.z = std::clamp(push.z, -.35f * flat, 1.2f * flat);
    return {unit(push), length(push)};
}

class Attempt {
public:
    explicit Attempt(Drill drill = Drill::backflip, bool mirrored = false) : drill_(drill), mirrored_(mirrored) {}

    float elapsed = 0.f;
    float jumpAt = -1.f, jumpHeld = 0.f, secondAt = -1.f, dodgeAt = -1.f, doubleAt = -1.f;
    float cancelAt = -1.f, cancelGap = 0.f, cancelLostAt = -1.f;
    float rollAt = -1.f, rollLostAt = -1.f, landAt = -1.f;
    float totalRoll = 0.f, rollSeconds = 0.f, airSeconds = 0.f, againstSeconds = 0.f, lineSeconds = 0.f;
    float boostOff = 0.f, boostOffAt = -1.f;
    int rollSide = 0;                   // Side held at the dodge, or first held in the air drills.
    std::size_t ring = 0;
    float savedAt = -1.f;               // Sensei's first touch.
    bool ended = false;
    Frame frame{};
    World world{};
    Moves moves{};                      // Drills with a recorded run only.
    Cutout cutout{};
    float climbed = 0.f;                // Radians the nose has gone up and over.

    Drill drill() const { return drill_; }
    bool dodged() const { return dodgeAt >= 0.f; }
    // How far the flip carried the car off the line it started on, in degrees.
    float driftDegrees() const
    {
        const Vec way = (landAt >= 0.f ? landPosition_ : frame.position) - flipPosition_;
        return std::atan2(std::abs(dot(way, right_)), std::max(1.f, dot(way, ahead_))) * 57.29578f;
    }
    float speedAfter() const { return landSpeed_; }
    float speedGained() const { return landSpeed_ - flipSpeed_; }
    float noseUp() const { return lifted_; }
    // Driving off without jumping is not a failed rep. The lesson just resets the car.
    bool neverTried() const
    {
        const auto& rule = rules(drill_);
        return ended && drill_ != Drill::aerialBoost && rule.kind != Kind::scenario && !rule.launches && !rule.ball && jumpAt < 0.f;
    }

    // Advances one physics step and reports whether the rep is over.
    bool update(const Frame& f, float dt, const World& arena = {})
    {
        if (ended) return true;
        world.playerTouched |= arena.playerTouched && !world.senseiTouched;
        world.senseiTouched |= arena.senseiTouched && !world.playerTouched;
        world.goal |= arena.goal;
        if (arena.senseiTouched && savedAt < 0.f) savedAt = elapsed;
        world.senseiFinished |= arena.senseiFinished;
        world.hasTarget = arena.hasTarget;
        world.target = arena.target;
        if (!started_) begin(f);
        elapsed += dt;
        if (drill_ == Drill::rollPuzzle) {
            frame = f;
            if (!rollSide && std::abs(f.roll) > .4f) rollSide = f.roll > 0.f ? 1 : -1;
            return ended = cutout.update(f, rollSide, dt);
        }
        const auto& rule = rules(drill_);
        if (recorded(drill_)) {
            moves.update(f, dt, world);
            if (f.jump && !frame.jump && jumpAt < 0.f) jumpAt = elapsed;
            frame = f;
            return ended = elapsed >= (rule.ball ? rule.seconds : jumpAt < 0.f ? runUpSeconds : jumpAt + rule.seconds)
                || movesFinished(drill_, moves) || (versus(drill_) && savedAt >= 0.f && elapsed - savedAt > reboundSeconds);
        }

        if (f.jump && !frame.jump) {
            if (jumpAt < 0.f) jumpAt = elapsed;
            else if (secondAt < 0.f && !f.grounded) secondAt = elapsed;
        }
        if (f.jump && jumpAt >= 0.f && secondAt < 0.f && !firstReleased_) jumpHeld += dt;
        if (!f.jump && jumpAt >= 0.f) firstReleased_ = true;
        if (f.doubleJumped && doubleAt < 0.f) doubleAt = elapsed;
        if (!f.grounded) { airborne_ += dt; landed_ = 0.f; }

        if (f.dodging && !wasDodging_ && dodgeAt < 0.f) {
            dodgeAt = elapsed;
            if (secondAt < 0.f) secondAt = elapsed;
            flipPosition_ = frame.position;
            flipSpeed_ = std::hypot(frame.velocity.x, frame.velocity.y); // Before the flip's own push.
            dodgeForward_ = f.dodgeForward;
            dodgeSide_ = f.dodgeSide;
            if (std::abs(dodgeForward_) + std::abs(dodgeSide_) < .1f) {
                dodgeForward_ = -f.pitch;
                dodgeSide_ = std::clamp(f.yaw + f.roll, -1.f, 1.f); // A dodge axis never passes full stick.
            }
            rollAtDodge_ = std::abs(f.roll) > .4f;
            if (rollAtDodge_) rollSide = f.roll > 0.f ? 1 : -1;
        }
        wasDodging_ = f.dodging;

        const float since = dodged() ? elapsed - dodgeAt : 0.f;
        if (dodged()) trackFlip(f, dt, since);
        if (!f.grounded) trackAir(f, dt);
        trackBoost(f, dt);
        if (jumpAt >= 0.f && elapsed - jumpAt <= .40f) {
            leanInput_ |= f.pitch > .4f;
            nose_ = std::max(nose_, f.forward.z);
        }
        if (leanInput_ && letGoAt_ < 0.f && std::abs(f.pitch) < .25f) letGoAt_ = elapsed;
        if (highAt_ < 0.f && f.position.z >= limits::aerialHeight) highAt_ = elapsed;

        if (drill_ == Drill::rollSave) {
            // On its roof or its side against the ground or the wall. The wheels ride 17 from it.
            const Vec out = landing(f);
            const float gap = out.z > .5f ? f.position.z : sideWall - std::abs(f.position.x);
            if (!f.grounded && gap < 62.f && dot(f.up, out) < .5f) scraped_ += dt;
        }
        if (airborne_ > .15f && f.grounded && (f.up.z > .7f || drill_ == Drill::rollSave)) {
            if (landAt < 0.f) {
                landAt = elapsed;
                landForward_ = f.forward;
                landPosition_ = f.position;
                landSpeed_ = std::hypot(f.velocity.x, f.velocity.y);
            }
            landed_ += dt;
        }
        if (landAt >= 0.f) boostAtLanding_ |= f.boost;
        frame = f;
        ended = finished(rule);
        return ended;
    }

    Report report() const
    {
        Report r;
        r.seconds = elapsed;
        const auto add = [&](Check check, bool pass, float at, float value = 0.f) {
            r.results.push_back({check, pass, static_cast<int>(std::lround(value)), at});
        };
        if (recorded(drill_)) {
            judge(drill_, moves, add);
            // He got to it. That matters more than where the ball went after.
            if (versus(drill_) && savedAt >= 0.f && !world.goal) std::erase_if(r.results, [](const Result& x) { return x.check == Check::scored; }), add(Check::pastSensei, false, savedAt);
            return r;
        }
        const float flipAt = dodged() ? dodgeAt : elapsed;
        const auto flip = [&](bool back) {
            add(Check::flipped, dodged(), secondAt >= 0.f ? secondAt : elapsed);
            if (!dodged()) return false;
            const float size = std::hypot(dodgeForward_, dodgeSide_);
            const float along = size > 0.f ? dodgeForward_ / size : 0.f;
            // Side input is never graded as an angle. Keyboard keys only make 45 degrees.
            if (back) add(Check::backFlip, along < -.85f, flipAt);
            else add(Check::frontFlip, along > .45f, flipAt);
            return r.results.back().pass;
        };
        const auto wheels = [&] {
            add(Check::wheelsDown, landAt >= 0.f, elapsed);
            return landAt >= 0.f;
        };
        const auto off = [&](float sign) {
            const float c = std::clamp(dot(unit({landForward_.x, landForward_.y, 0.f}), ahead_) * sign, -1.f, 1.f);
            return std::acos(c) * 57.29578f;
        };

        switch (drill_) {
        case Drill::backflip:
            if (flip(true)) add(Check::fullTurn, noseUp_ && roofDown_ && landAt >= 0.f, elapsed);
            break;
        case Drill::flipCancel:
        case Drill::rollLanding:
        case Drill::halfFlipBoost:
        case Drill::halfFlip: {
            if (!flip(true)) break;
            const float time = cancelAt - dodgeAt;
            add(Check::cancelled, cancelAt >= 0.f, dodgeAt + limits::cancelTo);
            if (cancelAt < 0.f) break;
            if (time < limits::cancelFrom) add(Check::cancelEarly, false, cancelAt, time * 1000.f);
            else add(Check::cancelLate, time <= limits::cancelTo, dodgeAt + limits::cancelTo, time * 1000.f);
            add(Check::cancelHeld, cancelLostAt < 0.f, cancelLostAt);
            if (drill_ == Drill::flipCancel) {
                add(Check::roofDown, roofDown_, elapsed);
                break;
            }
            add(Check::rolled, rollAt >= 0.f && std::abs(totalRoll) > 1.6f, cancelAt + .35f);
            if (!wheels()) break;
            const bool full = drill_ == Drill::halfFlip;
            add(Check::turnedAround, off(-1.f) <= (full ? 30.f : 55.f), landAt, off(-1.f));
            if (drill_ != Drill::rollLanding) add(Check::boosted, boostAtLanding_, landAt);
            if (full) add(Check::quickTurn, landAt - jumpAt <= 1.60f, landAt, (landAt - jumpAt) * 1000.f);
            break;
        }
        case Drill::frontFlip:
        case Drill::rollFlip:
        case Drill::speedSnap:
        case Drill::rollCancel:
        case Drill::speedBoost:
        case Drill::speedFlip: {
            if (!flip(false)) break;
            const bool full = drill_ == Drill::speedFlip;
            const float gap = secondAt - jumpAt;
            add(Check::quickFlip, gap <= (full ? limits::quickFlipFull : limits::quickFlipStep), secondAt, gap * 1000.f);
            if (drill_ == Drill::frontFlip) break;
            add(Check::rollAtFlip, rollAtDodge_, dodgeAt);
            if (drill_ == Drill::rollFlip) {
                add(Check::rollHeld, rollLostAt < 0.f || rollLostAt - dodgeAt > .35f, rollLostAt);
                break;
            }
            const float time = cancelAt - dodgeAt;
            add(Check::cancelled, cancelAt >= 0.f, dodgeAt + limits::quickCancelStep);
            if (cancelAt < 0.f) break;
            add(Check::cancelFast, time <= (full ? limits::quickCancelFull : limits::quickCancelStep),
                dodgeAt + limits::quickCancelFull, time * 1000.f);
            if (drill_ == Drill::speedSnap) break;
            add(Check::cancelHeld, cancelLostAt < 0.f, cancelLostAt);
            add(Check::rollHeld, rollLostAt < 0.f || rollLostAt - dodgeAt > .12f, rollLostAt);
            if (drill_ != Drill::rollCancel)
                add(Check::boostHeld, boostOff <= (full ? .085f : .2f), boostOffAt, boostOff * 1000.f);
            if (!wheels()) break;
            if (drill_ == Drill::rollCancel) {
                add(Check::drift, driftDegrees() <= limits::driftSlow, landAt, driftDegrees());
                break;
            }
            add(Check::drift, driftDegrees() <= (full ? limits::driftFull : limits::driftStep), landAt, driftDegrees());
            add(Check::straight, off(1.f) <= (full ? limits::straightFull : limits::straightStep), landAt, off(1.f));
            if (full) add(Check::topSpeed, landSpeed_ >= limits::topSpeed, landAt, landSpeed_ * limits::kph);
            else add(Check::gain, landSpeed_ >= limits::fastStep || speedGained() >= limits::gainStep, landAt,
                     std::max(0.f, speedGained()) * limits::kph);
            break;
        }
        case Drill::aerialBoost:
            add(Check::boostStart, boostRun_ >= .18f && jumpAt < 0.f, elapsed);
            break;
        case Drill::aerialTilt:
        case Drill::longJump:
        case Drill::leanBack:
        case Drill::tapJump:
        case Drill::aerialBoth:
        case Drill::fastAerial: {
            // The jumps are learned first. Boost joins in once they work.
            if (drill_ == Drill::longJump || drill_ == Drill::aerialBoth || drill_ == Drill::fastAerial) add(Check::boostWithJump, boostNearJump_, jumpAt);
            add(Check::longJump, jumpHeld >= limits::longJump, jumpAt + jumpHeld, jumpHeld * 1000.f);
            if (drill_ == Drill::longJump || drill_ == Drill::aerialTilt || drill_ == Drill::leanBack)
                add(Check::oneJump, secondAt < 0.f && doubleAt < 0.f, elapsed);
            if (drill_ == Drill::longJump) break;
            add(Check::leaned, leanInput_ && nose_ > .10f, jumpAt + .1f);
            if (drill_ == Drill::aerialTilt) break;
            if (drill_ == Drill::leanBack) {
                add(Check::letGo, leanInput_ && letGoAt_ >= 0.f && letGoAt_ - jumpAt < .45f, jumpAt + .45f);
                break;
            }
            const bool second = secondAt >= 0.f || doubleAt >= 0.f;
            add(Check::secondJump, second, elapsed);
            if (!second) break;
            add(Check::notFlipped, !dodged(), dodgeAt);
            if (dodged()) break;
            const float gap = (secondAt >= 0.f ? secondAt : doubleAt) - jumpAt;
            add(Check::soon, gap <= (drill_ == Drill::fastAerial ? .45f : .6f), secondAt, gap * 1000.f);
            if (drill_ == Drill::fastAerial)
                add(Check::height, highAt_ >= 0.f && highAt_ - jumpAt <= limits::aerialSeconds, jumpAt + limits::aerialSeconds);
            break;
        }
        case Drill::rollOver:
            add(Check::oneTurn, std::abs(totalRoll) >= 5.5f, elapsed);
            wheels();
            break;
        case Drill::rollSave:
            add(Check::rollTurn, rollSeconds > .05f && landAt >= 0.f && scraped_ < crash, elapsed);
            break;
        case Drill::rollPuzzle:
            add(Check::puzzle, cutout.matched == Cutout::count, elapsed);
            break;
        case Drill::rollCircle:
            add(Check::rollKept, percent(rollSeconds) >= 80, 0.f, static_cast<float>(percent(rollSeconds)));
            add(Check::noseLoop, climbed >= limits::noseLoop, elapsed, std::max(0.f, climbed) * 57.29578f);
            break;
        case Drill::tornado:
            add(Check::rollKept, percent(rollSeconds) >= 80, 0.f, static_cast<float>(percent(rollSeconds)));
            add(Check::against, percent(againstSeconds) >= 55, .1f);
            add(Check::turns, std::abs(totalRoll) >= 12.2f, elapsed);
            break;
        case Drill::rollLift:
            add(Check::rollKept, percent(rollSeconds) >= 80, 0.f, static_cast<float>(percent(rollSeconds)));
            add(Check::noseUp, lifted_ >= limits::lifted, elapsed);
            break;
        case Drill::rollPoint:
            add(Check::rollKept, percent(rollSeconds) >= 80, 0.f, static_cast<float>(percent(rollSeconds)));
            add(Check::onMarker, lineSeconds >= limits::markerSeconds, elapsed);
            break;
        case Drill::rollSteer:
        case Drill::ringStraight:
        case Drill::ringBend:
        case Drill::ringInverted:
        case Drill::rollFlight:
            if (drill_ == Drill::rollSteer || drill_ == Drill::rollFlight)
                add(Check::rollKept, percent(rollSeconds) >= (drill_ == Drill::rollFlight ? 90 : 85), 0.f,
                    static_cast<float>(percent(rollSeconds)));
            add(Check::noTouch, !touched_, elapsed);
            if (drill_ == Drill::ringInverted) add(Check::inverted, !lostInversion_, elapsed);
            if (drill_ == Drill::rollSteer)
                add(Check::noseOnLine, percent(lineSeconds) >= 50, elapsed, static_cast<float>(percent(lineSeconds)));
            else add(Check::rings, ring == route(drill_).size(), elapsed, static_cast<float>(ring));
            break;
        case Drill::race:
            add(Check::inBounds, std::abs(frame.position.x) <= raceHalfWidth, elapsed);
            add(Check::finished, frame.position.y <= raceFinish && !world.senseiFinished, elapsed);
            break;
        case Drill::ballRace: {
            // A goal after turning round some other way is not what this practises.
            const float size = std::hypot(dodgeForward_, dodgeSide_);
            const bool half = dodged() && size > 0.f && dodgeForward_ / size < -.6f && cancelAt >= 0.f && landAt >= 0.f && dot(landForward_, ahead_) < -.3f;
            add(Check::halfFlipped, half, dodged() ? dodgeAt : elapsed - .02f);
            add(savedAt >= 0.f && !world.goal ? Check::pastSensei : Check::scored, world.goal, savedAt >= 0.f ? savedAt : elapsed);
            break;
        }
        case Drill::beatClock: {
            // Driving there in time is not enough. It has to be the speed flip that wins the time.
            if (!flip(false)) break;
            add(Check::rollAtFlip, rollAtDodge_, dodgeAt);
            const float time = cancelAt - dodgeAt;
            add(Check::cancelled, cancelAt >= 0.f, dodgeAt + limits::quickCancelStep);
            if (cancelAt >= 0.f) add(Check::cancelFast, time <= .125f, dodgeAt + limits::quickCancelStep, time * 1000.f);
            add(Check::clock, world.playerTouched, elapsed);
            break;
        }
        case Drill::waveRace:
        case Drill::zapRace:
        case Drill::chainRace:
            add(Check::flipped, dodged(), elapsed - .01f);
            add(Check::firstTouch, world.playerTouched, elapsed);
            break;
        case Drill::kickoff:
            // Boost alone can get there too. The point is to arrive with the flip.
            add(Check::flipped, dodged(), elapsed - .01f);
            [[fallthrough]];
        case Drill::highBall:
            add(Check::firstTouch, world.playerTouched, elapsed);
            break;
        case Drill::rollBall:
            add(Check::rollKept, percent(rollSeconds) >= 80, 0.f, static_cast<float>(percent(rollSeconds)));
            add(Check::hitBall, world.playerTouched, elapsed);
            break;
        default: break;
        }
        return r;
    }

    int percent(float seconds) const
    {
        return airSeconds > 0.f ? static_cast<int>(std::lround(100.f * seconds / airSeconds)) : 0;
    }

private:
    void begin(const Frame& f)
    {
        started_ = true;
        origin_ = f.position;
        ahead_ = unit({f.forward.x, f.forward.y, 0.f});
        right_ = {-ahead_.y, ahead_.x, 0.f};
    }

    void trackFlip(const Frame& f, float dt, float since)
    {
        const bool back = rules(drill_).mechanic == Mechanic::halfFlip;
        const float opposite = back ? -f.pitch : f.pitch;
        noseUp_ |= f.forward.z > .6f;
        roofDown_ |= f.up.z < -.45f;
        if (cancelAt < 0.f) {
            if (opposite >= .6f) cancelAt = elapsed;
        } else if (since < limits::flipTorque - .03f && !f.grounded) {
            // A short dip from a diagonal stick is fine. Letting go restarts the flip.
            cancelGap = opposite < .35f ? cancelGap + dt : 0.f;
            if (cancelGap > .045f && cancelLostAt < 0.f) cancelLostAt = elapsed - cancelGap;
        }
        if (!back && rollAtDodge_ && rollLostAt < 0.f && f.roll * static_cast<float>(rollSide) < .3f) rollLostAt = elapsed;
        if (back && cancelAt >= 0.f && !f.grounded) {
            if (rollAt < 0.f && std::abs(f.roll) > .4f) rollAt = elapsed;
            totalRoll += std::abs(f.rollRate()) * dt;
        }
    }

    void trackAir(const Frame& f, float dt)
    {
        if (rules(drill_).mechanic != Mechanic::airRoll) return;
        if (elapsed < .12f) return; // The launch itself.
        airSeconds += dt;
        if (!rollSide && std::abs(f.roll) > .4f) rollSide = f.roll > 0.f ? 1 : -1;
        if (f.roll * static_cast<float>(rollSide) > .4f) rollSeconds += dt;
        if (rollSide && f.yaw * static_cast<float>(rollSide) < -.35f) againstSeconds += dt;
        totalRoll += f.rollRate() * dt;
        lifted_ = std::max(lifted_, f.forward.z);
        // How far the nose has swept up and over. Circling out to the side brings it back to nothing.
        const float around = std::atan2(f.forward.z, dot(f.forward, ahead_));
        climbed += std::remainder(around - around_, 6.2831853f);
        around_ = around;
        if (dot(f.forward, aim(f).nose) > (drill_ == Drill::rollPoint ? limits::markerDot : .84f)) lineSeconds += dt;
        const auto course = route(drill_, mirrored_);
        if (ring >= course.size()) return;
        const auto& gate = course[ring];
        const bool passed = training::rings::crossing(gate, ringPoint(frame.position), ringPoint(f.position)).has_value();
        // Give the player the approach to turn over, then require wheels up even between rings.
        if (drill_ == Drill::ringInverted && (ring > 0 || passed) && f.up.z > -.35f) lostInversion_ = true;
        if (passed) ++ring;
        else if (f.position.y > gate.center.y + 60.f) missedRing_ = true;
    }

    void trackBoost(const Frame& f, float dt)
    {
        if (drill_ == Drill::aerialBoost) boostRun_ = f.boost ? boostRun_ + dt : 0.f;
        if (jumpAt >= 0.f && elapsed - jumpAt <= .10f) boostNearJump_ |= f.boost;
        if (jumpAt < 0.f || landAt >= 0.f) return;
        if (!f.boost) {
            if (boostOffAt < 0.f) boostOffAt = elapsed;
            boostOff += dt;
        }
    }

    bool finished(const DrillRules& rule)
    {
        const float since = dodged() ? elapsed - dodgeAt : 0.f;
        const bool settled = landed_ >= .06f;
        touched_ |= rule.launches && elapsed > .3f && frame.grounded;
        // A run-up before the first jump does not use up the rep.
        const bool runUp = rule.kind != Kind::scenario && !rule.launches;
        if (elapsed >= (!runUp ? rule.seconds : jumpAt < 0.f ? runUpSeconds : jumpAt + rule.seconds)) return true;
        switch (drill_) {
        // Long enough to see the roof come down.
        case Drill::flipCancel: return (dodged() && since >= .72f && (frame.position.z < 45.f || since >= 1.4f)) || (settled && !dodged());
        case Drill::aerialBoost: return boostRun_ >= .18f || jumpAt >= 0.f || elapsed >= rule.seconds;
        case Drill::aerialTilt: return jumpAt >= 0.f && elapsed - jumpAt > .35f;
        case Drill::speedSnap: return (dodged() && since >= .22f) || settled;
        case Drill::rollFlip: return (dodged() && since >= .60f) || settled;
        case Drill::halfFlipBoost:
        case Drill::halfFlip: return landed_ >= .22f;
        case Drill::longJump: return firstReleased_ && elapsed - jumpAt > .45f;
        case Drill::leanBack: return jumpAt >= 0.f && elapsed - jumpAt > .70f;
        case Drill::tapJump: return (secondAt >= 0.f && elapsed - secondAt > .45f) || settled;
        case Drill::aerialBoth: return (secondAt >= 0.f && elapsed - secondAt > .6f) || (dodged() && since > .4f) || settled;
        case Drill::fastAerial: return highAt_ >= 0.f || (dodged() && since > .4f) || settled;
        case Drill::rollOver: return settled || touched_;
        case Drill::rollSave: return settled || scraped_ >= crash;
        case Drill::rollCircle: return touched_ || climbed >= limits::noseLoop + .1f;
        case Drill::tornado: return touched_ || std::abs(totalRoll) >= 12.3f;
        case Drill::rollLift: return touched_ || lifted_ >= limits::lifted + .04f;
        case Drill::rollPoint: return touched_ || lineSeconds >= limits::markerSeconds + .05f;
        case Drill::rollSteer: return touched_;
        case Drill::ringStraight:
        case Drill::ringBend:
        case Drill::ringInverted:
        case Drill::rollFlight: return touched_ || missedRing_ || lostInversion_ || ring == route(drill_).size();
        case Drill::race: return frame.position.y <= raceFinish || world.senseiFinished
                              || std::abs(frame.position.x) > raceHalfWidth;
        case Drill::ballRace: return world.goal || (savedAt >= 0.f && elapsed - savedAt > reboundSeconds);
        case Drill::kickoff:
        case Drill::beatClock:
        case Drill::waveRace:
        case Drill::zapRace:
        case Drill::chainRace:
        case Drill::highBall: return world.senseiTouched || world.playerTouched;
        case Drill::rollBall: return touched_ || world.playerTouched;
        default: return settled;
        }
    }

public:
    // The landing step: the way out of the surface the car is headed for, which its roof has to face.
    static Vec landing(const Frame& f)
    {
        const bool wall = std::abs(f.velocity.x) > 700.f || std::abs(f.position.x) > sideWall - 200.f;
        return wall ? Vec{f.position.x > 0.f ? -1.f : 1.f, 0.f, 0.f} : Vec{0.f, 0.f, 1.f};
    }

    // Where the nose should point right now. Shared by the guide, the line score and Sensei.
    Course aim(const Frame& f) const
    {
        if (drill_ == Drill::rollPoint) return {markerNose, 1000.f};
        if (drill_ == Drill::rollCircle) {
            // Always a little further up and over than the nose is now.
            const float now = std::atan2(f.forward.z, dot(f.forward, ahead_)) + .7f;
            return {unit(ahead_ * std::cos(now) + Vec{0.f, 0.f, std::sin(now)}), 0.f};
        }
        Vec target{origin_.x, f.position.y + 2200.f, 1100.f};
        if (const auto gates = route(drill_, mirrored_); ring < gates.size()) {
            target = labPoint(gates[ring].center);
            // Start the next correction before crossing, while there is time for it to take effect.
            if (ring + 1 < gates.size()) {
                const Vec next = labPoint(gates[ring + 1].center);
                target = target + (next - target) * std::clamp(1.f - (target.y - f.position.y) / 1500.f, 0.f, 1.f);
            }
        }
        if (drill_ == Drill::rollBall) target = rollBallSpot;
        return aimAt(f, target);
    }

private:
    Drill drill_;
    bool mirrored_;
    Vec origin_{}, ahead_{0.f, 1.f, 0.f}, right_{-1.f, 0.f, 0.f}, landForward_{0.f, 1.f, 0.f}, landPosition_{}, flipPosition_{};
    float dodgeForward_ = 0.f, dodgeSide_ = 0.f, airborne_ = 0.f, landed_ = 0.f;
    float landSpeed_ = 0.f, flipSpeed_ = 0.f, lifted_ = 0.f, nose_ = 0.f, letGoAt_ = -1.f, highAt_ = -1.f;
    float boostRun_ = 0.f, scraped_ = 0.f, around_ = 0.f;
    static constexpr float crash = .05f;
    bool started_ = false, wasDodging_ = false, firstReleased_ = false, rollAtDodge_ = false;
    bool noseUp_ = false, roofDown_ = false, boostAtLanding_ = false, boostNearJump_ = false, leanInput_ = false;
    bool touched_ = false, missedRing_ = false, lostInversion_ = false;
};

// ---- Saved progress -----------------------------------------------------------------

struct MechanicProgress {
    unsigned steps = 0;        // Tutorial stages finished, in order.
    bool mastered = false;     // The full mechanic, in a row, under the strict rules. Lights the node.
    bool placed = false;       // The player said they already know it.
    unsigned clean = 0, attempts = 0;
    unsigned wins = 0;         // Scenarios won against Sensei.
    bool known() const { return mastered || placed; }
};

inline constexpr unsigned horseLevels = 3;

struct Progress {
    std::array<MechanicProgress, mechanicCount> mechanics{};
    float raceBest = 0.f;
    int rollSide = 0;      // The way the player likes to roll: -1 left, 1 right, 0 not chosen.
    unsigned horseGames = 0, horseWins = 0, horseBest = 0; // Best is the most shots matched in one game.
    unsigned horseLevel = 0; // How hard Sensei's shots are, below horseLevels.

    MechanicProgress& of(Mechanic m) { return mechanics[static_cast<std::size_t>(m)]; }
    const MechanicProgress& of(Mechanic m) const { return mechanics[static_cast<std::size_t>(m)]; }

    // Version 5 joined and split some steps. A place moves to the last new step it covers.
    static constexpr unsigned joinedSteps(Mechanic mechanic, unsigned steps)
    {
        switch (mechanic) {
        case Mechanic::speedFlip: return steps >= 3 && steps <= 6 ? steps - 1 : steps;
        case Mechanic::dribble: return steps >= 2 ? steps + 1 : steps;
        case Mechanic::flick45: return steps >= 2 && steps <= 4 ? steps - 1 : steps;
        case Mechanic::fastAerial: return steps < 3 ? 0 : steps < 5 ? 1 : steps == 5 ? 3 : steps - 2;
        default: return steps;
        }
    }

    bool read(std::istream& input)
    {
        std::string line;
        if (!std::getline(input, line)) return false;
        const bool old = line.starts_with("ascend-mechanics-lab 1");
        const bool previous = line == "ascend-mechanics-lab 2";
        const bool splitCeiling = previous || line == "ascend-mechanics-lab 3";
        const bool beforeFeedback = splitCeiling || line == "ascend-mechanics-lab 4";
        const bool oldMusty = beforeFeedback || line == "ascend-mechanics-lab 5";
        const bool beforeRings = oldMusty || line == "ascend-mechanics-lab 6";
        const bool beforeSaves = beforeRings || line == "ascend-mechanics-lab 7";
        if (!old && !beforeSaves && line != "ascend-mechanics-lab 8") return false;
        *this = {};
        while (std::getline(input, line)) {
            std::istringstream row(line);
            std::string kind, id;
            if (!(row >> kind)) continue;
            if (kind == "race") {
                float best = 0.f;
                // The first lab raced a different distance, so its time cannot be compared.
                if (!old && row >> best && std::isfinite(best) && best > 0.f && best < 60.f) raceBest = best;
                continue;
            }
            if (kind == "side") {
                int way = 0;
                if (row >> way && (way == -1 || way == 1)) rollSide = way;
                continue;
            }
            if (kind == "horse") {
                unsigned games = 0, wins = 0, best = 0;
                if (row >> games >> wins >> best && wins <= games) {
                    horseGames = games, horseWins = wins, horseBest = best;
                    // Games saved before levels were all played with the second level's shots.
                    unsigned level = 0;
                    horseLevel = row >> level ? std::min(level, horseLevels - 1) : wins ? 1 : 0;
                }
                continue;
            }
            if (kind != "node" || !(row >> id)) continue;
            for (const auto& node : path) {
                if (id != node.id) continue;
                auto& entry = of(node.mechanic);
                unsigned mastered = 0, placed = 0;
                if (old) {
                    // The first lab's tests used looser and partly wrong timing. Keep the place, not the light.
                    if (row >> mastered >> placed) entry.placed = mastered || placed;
                } else {
                    MechanicProgress next;
                    if (row >> next.steps >> mastered >> placed >> next.clean >> next.attempts >> next.wins) {
                        next.mastered = mastered != 0;
                        next.placed = placed != 0;
                        if (previous && next.steps) {
                            // A completed step includes the smaller actions now taught before it.
                            switch (node.mechanic) {
                            case Mechanic::speedFlip: if (next.steps >= 3) ++next.steps; break;
                            case Mechanic::fastAerial: next.steps += next.steps == 1 ? 1 : 2; break;
                            case Mechanic::dribble: ++next.steps; break;
                            case Mechanic::flick45: next.steps += 2; break;
                            case Mechanic::ceilingShot: next.steps += next.steps == 1 ? 4 : 5; break;
                            default: break;
                            }
                        }
                        // Version 4 joined the ceiling climb with the landing, and the fall with the finish.
                        if (splitCeiling && node.mechanic == Mechanic::ceilingShot)
                            next.steps -= (next.steps >= 4) + (next.steps >= 6);
                        if (beforeFeedback) next.steps = joinedSteps(node.mechanic, next.steps);
                        // The musty and air roll are taught another way now. A finished one stays finished, a started one starts over.
                        if (oldMusty && node.mechanic == Mechanic::musty) next.steps = next.steps >= 4 ? 5 : 0;
                        if (oldMusty && node.mechanic == Mechanic::airRoll) next.steps = next.steps >= 7 ? 6 : 0;
                        // Keep completions. The first step is new and the rest moved, so a started lesson starts over.
                        if (beforeSaves && node.mechanic == Mechanic::airRoll)
                            next.steps = next.steps >= (beforeRings ? 6u : 7u) ? 8 : 0;
                        next.steps = std::min<unsigned>(next.steps, static_cast<unsigned>(drillsFor(node.mechanic).size()));
                        entry = next;
                    }
                }
            }
        }
        return true;
    }

    void write(std::ostream& output) const
    {
        output << "ascend-mechanics-lab 8\n";
        for (const auto& node : path) {
            const auto& e = of(node.mechanic);
            output << "node " << node.id << ' ' << e.steps << ' ' << e.mastered << ' ' << e.placed << ' '
                   << e.clean << ' ' << e.attempts << ' ' << e.wins << '\n';
        }
        if (rollSide) output << "side " << rollSide << '\n';
        if (horseGames) output << "horse " << horseGames << ' ' << horseWins << ' ' << horseBest << ' ' << horseLevel << '\n';
        if (raceBest > 0.f) output << "race " << std::setprecision(6) << raceBest << '\n';
    }
};

// What to learn next: a mechanic already started, or else the easiest unlearned one
// after the highest learned mechanic in each branch (so jumping ahead starts there).
inline Mechanic nextFor(const Progress& progress, bool sharable = (!BT_DEV_BUILD || BT_PLAYTEST_BUILD))
{
    for (const auto& node : path) {
        if (!onLessonPath(node.mechanic, sharable)) continue;
        const auto& entry = progress.of(node.mechanic);
        if (entry.steps && !entry.known() && entry.steps < drillsFor(node.mechanic).size()) return node.mechanic;
    }
    const PathNode* best = nullptr;
    for (const auto branch : branches) {
        int lastKnown = -1;
        for (int i = 0; i < static_cast<int>(path.size()); ++i)
            if (path[i].branch == branch && onLessonPath(path[i].mechanic, sharable) && progress.of(path[i].mechanic).known()) lastKnown = i;
        for (int i = lastKnown + 1; i < static_cast<int>(path.size()); ++i) {
            const auto& node = path[i];
            if (node.branch != branch || !onLessonPath(node.mechanic, sharable) || progress.of(node.mechanic).known()) continue;
            if (!best || node.level < best->level) best = &node;
            break;
        }
    }
    return best ? best->mechanic : (sharable ? Mechanic::speedFlip : Mechanic::halfFlip);
}

} // namespace ascend::lab
