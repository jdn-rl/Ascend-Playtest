#pragma once

// Judges the mechanics Sensei shows with a recorded run. `Moves` keeps an ordered log of what the
// car and ball did (jumps, flips, landings, touches, resets), and `judge` checks that log against the
// way the mechanic is taught. A goal scored some other way does not count.

#include "MechanicsLabRules.h"

namespace ascend::lab {

namespace limits { inline constexpr float backNose = .3f; } // The nose is still up while the car leans back.

struct Move {
    enum class Kind : std::uint8_t { jump, doubleJump, dodge, stall, takeoff, land, reset, touch, board, bounce, goal };
    Kind kind = Kind::jump;
    float at = 0.f;
    Vec position{}, nose{}, up{}, velocity{};
    Vec ball{}, ballBefore{}, ballAfter{};  // Ball position, and its velocity on both sides of a touch.
    float hitSpeed = 0.f;                  // Peak ball speed during the contact.
    float forward = 0.f, side = 0.f;        // Direction of a flip.
    float noseBefore = 0.f;                 // How far the nose pointed up a moment earlier. A landing levels the car.
    float cancelAt = -1.f;                  // Flips: when the stick first pushed against it.
    float spun = 0.f, turned = 0.f, lowest = 0.f, opposed = 0.f; // Since the car left the ground, see below.
    float turnDirection = 0.f;             // Signed turn from the approach at the start of the dodge.
    float ballSpeed = 0.f, ballFastest = 0.f; // Flips: how fast the ball went at the start, and the most in the next moment.
    bool grounded = false, flipping = false;

    float speed() const { return std::hypot(velocity.x, velocity.y); }
    bool onWall() const { return std::abs(up.z) < .5f; }
};

class Moves {
public:
    std::vector<Move> log;
    float at = 0.f;
    float spun = 0.f;        // Radians rolled since takeoff.
    float turned = 0.f;      // Most the nose pointed away from the direction of travel, in degrees.
    float lowest = 1.f;      // Lowest the nose pointed. -1 is straight down.
    float tipped = 1.f;      // How far the roof has leaned back with the nose up. 0 is straight up, below that is past it.
    float opposed = 0.f;     // Longest time with air roll and the stick against each other.
    float carry = 0.f, bestCarry = 0.f, carryTurn = 0.f; // Seconds with the ball on the roof, and degrees turned.
    float firstCarryAt = -1.f; // When the ball first settled on the roof. A bounce before that is only the pickup.
    float arrived = -1.f;      // When the car reached the target circle with the ball on the roof.
    float settled = 0.f;     // Seconds on the floor since the last landing. Zero before the first jump.
    float noseAfterPop = -1.f;
    float closest = 1e6f;    // To the ball's center in the air, leaving out the moment of takeoff. Wheels don't count as a touch.
    float setupSeconds = 0.f, bestSetup = 0.f, liftSeconds = 0.f;
    Check lost = Check::none, miss = Check::none;
    bool rolledUp = false, climbed = false;
    float ballCeilingAt = -1.f; // The ball hit the ceiling.
    float flipRoll = 0.f;       // Seconds with air roll held since the last flip.
    float fastestBall = 0.f; // After the last touch.

    void update(const Frame& f, float dt, const World& world)
    {
        at += dt;
        if (!started_) {
            started_ = true;
            last_ = f;
            // The rep starts with the first input, which can be the jump or flip itself.
            last_.jump = last_.dodging = false;
            heading_ = f.forward;
            nose_.fill(f.forward.z);
            ball_.fill(f.ballVelocity);
        }
        const bool seesBall = f.ball.z > -500.f;
        const bool nearBall = seesBall && length(f.ball - f.position) < 178.f;
        // Wheels on the ball high in the air give the flip back.
        const bool onBall = nearBall && f.position.z > 250.f && std::abs(f.position.x) < 3950.f && std::abs(f.position.y) < 4980.f
            && f.up.z * (f.ball.z - f.position.z) < 120.f && ((f.grounded && !last_.grounded) || (f.hasFlip && !last_.hasFlip));
        if (onBall && at - resetAt_ > .25f) { resetAt_ = at; add(Move::Kind::reset, f); }
        const bool grounded = f.grounded && at - resetAt_ > .08f;
        const bool wasGrounded = grounded_;

        if (grounded && !wasGrounded && air_ > .03f) add(Move::Kind::land, f);
        if (f.jump && !last_.jump && (grounded || wasGrounded)) add(Move::Kind::jump, f);
        if (!grounded && wasGrounded) {
            add(Move::Kind::takeoff, f);
            spun = turned = opposed = opposedNow_ = 0.f;
            closest = 1e6f;
            lowest = tipped = 1.f;
            const Vec approach{f.velocity.x, f.velocity.y, 0.f};
            travel_ = length(approach) > 50.f ? unit(approach) : unit({f.forward.x, f.forward.y, 0.f});
        }
        if (f.doubleJumped && !last_.doubleJumped && !f.dodging) add(Move::Kind::doubleJump, f);
        if (f.dodging && !last_.dodging) {
            float forward = f.dodgeForward, side = f.dodgeSide;
            if (std::abs(forward) + std::abs(side) < .1f) {
                forward = -f.pitch;
                side = std::clamp(f.yaw + f.roll, -1.f, 1.f);
            }
            const bool stall = std::hypot(forward, side) < .35f && std::abs(f.roll) > .5f && f.yaw * f.roll < 0.f;
            auto& flip = add(stall ? Move::Kind::stall : Move::Kind::dodge, f);
            flip.forward = forward;
            flip.side = side;
            const Vec nose = unit({f.forward.x, f.forward.y, 0.f});
            flip.turnDirection = cross(travel_, nose).z;
            flip.turned = std::atan2(std::abs(flip.turnDirection), dot(travel_, nose)) * 57.29578f;
            flip.velocity = last_.velocity; // Before the flip's own push.
            flip.ballSpeed = flip.ballFastest = length(f.ballVelocity);
            flip_ = log.size();
            flipRoll = 0.f;
            // A ball resting on the car is one long touch. The flip's own hit on it is a new one.
            touchAt_ = -1.f;
        }
        if (flip_ && log[flip_ - 1].cancelAt < 0.f && !grounded) {
            auto& flip = log[flip_ - 1];
            if (std::abs(flip.forward) > .3f && f.pitch * (flip.forward > 0.f ? 1.f : -1.f) > .6f) flip.cancelAt = at;
        }

        if (flip_ && seesBall && at - log[flip_ - 1].at < .6f && f.ball.y < 5100.f)
            log[flip_ - 1].ballFastest = std::max(log[flip_ - 1].ballFastest, length(f.ballVelocity));
        if (flip_ && !grounded && std::abs(f.roll) > .4f) flipRoll += dt;
        if (seesBall && ballCeilingAt < 0.f && f.ball.z > 1930.f && last_.ballVelocity.z > 20.f && f.ballVelocity.z < 0.f) ballCeilingAt = at;

        if (!grounded) {
            air_ = wasGrounded ? dt : air_ + dt;
            if (seesBall && air_ > .25f) closest = std::min(closest, length(f.ball - f.position));
            spun += std::abs(f.rollRate()) * dt;
            const Vec flat = unit({f.forward.x, f.forward.y, 0.f});
            turned = std::max(turned, std::acos(std::clamp(dot(flat, travel_), -1.f, 1.f)) * 57.29578f);
            lowest = std::min(lowest, f.forward.z);
            if (f.forward.z > limits::backNose && !f.dodging) tipped = std::min(tipped, f.up.z);
            opposedNow_ = std::abs(f.roll) > .4f && f.yaw * f.roll < -.12f ? opposedNow_ + dt : 0.f;
            opposed = std::max(opposed, opposedNow_);
            settled = 0.f;
        } else if (air_ > 0.f && f.up.z > .7f && f.position.z < 60.f) settled += dt;
        if (const auto* pop = last(Move::Kind::jump); pop && at - pop->at < .32f) noseAfterPop = std::max(at - pop->at < dt * 1.5f ? -1.f : noseAfterPop, f.forward.z);

        if (f.touching && seesBall) {
            if (at - touchAt_ > .12f) {
                auto& hit = add(Move::Kind::touch, f);
                hit.ballBefore = ball_[ballNext_];
                fastestBall = 0.f;
                touch_ = log.size();
            }
            touchAt_ = at;
        }
        // The game can spread one hit over a few samples, so the result is read a moment later.
        if (touch_ && at - log[touch_ - 1].at < .06f) {
            auto& hit = log[touch_ - 1];
            hit.ballAfter = f.ballVelocity;
            hit.hitSpeed = std::max(hit.hitSpeed, length(f.ballVelocity));
        }
        if (touch_ && f.ball.y < 5100.f) fastestBall = std::max(fastestBall, length(f.ballVelocity));
        if (seesBall) {
            if (last_.ballVelocity.y > 60.f && f.ballVelocity.y < -20.f && f.ball.y > 4900.f && f.ball.z > 600.f) add(Move::Kind::board, f);
            if (last_.ballVelocity.z < -40.f && f.ballVelocity.z > last_.ballVelocity.z + 60.f && f.ball.z < 110.f) add(Move::Kind::bounce, f);
            trackCarry(f, grounded, dt);
            rolledUp |= grounded && std::abs(f.position.x) > 3800.f && f.position.z > 120.f
                && f.position.x * f.ball.x > 0.f && std::abs(f.ball.x) > 3750.f
                && f.ball.z > f.position.z && f.ballVelocity.z > 100.f && length(f.ball - f.position) < 650.f;
            if (!grounded && f.boost && f.velocity.z > 250.f && f.position.z > 900.f) {
                climbed |= f.position.z > 1450.f;
            }
            if (miss == Check::none && hitNearBackWall(f)) {
                if (f.ball.z > 550.f && std::abs(f.ball.x) < 800.f) miss = Check::shotHigh;
                else if (std::abs(f.ball.x) > 900.f && f.ball.z < 550.f)
                    miss = f.ball.x > 0.f ? Check::shotLeft : Check::shotRight;
            }
            if (world.hasTarget && arrived < 0.f && carry > 0.f && std::hypot(f.position.x - world.target.x, f.position.y - world.target.y) < circleRadius) arrived = at;
        }
        if (world.goal && !goal_) { goal_ = true; add(Move::Kind::goal, f); }

        nose_[noseNext_] = f.forward.z;
        noseNext_ = (noseNext_ + 1) % nose_.size();
        ball_[ballNext_] = f.ballVelocity;
        ballNext_ = (ballNext_ + 1) % ball_.size();
        grounded_ = grounded;
        last_ = f;
    }

    const Move* first(Move::Kind kind, float from = -1.f) const
    {
        for (const auto& m : log) if (m.kind == kind && m.at >= from) return &m;
        return nullptr;
    }
    const Move* last(Move::Kind kind) const
    {
        for (auto m = log.rbegin(); m != log.rend(); ++m) if (m->kind == kind) return &*m;
        return nullptr;
    }
    // The ball hitting the floor after it had settled on the roof.
    const Move* dropped() const { return firstCarryAt < 0.f ? nullptr : first(Move::Kind::bounce, firstCarryAt); }
    // The first touch up on the wall. The hits that push the ball over to it come before.
    const Move* wallTouch() const
    {
        for (const auto& m : log) if (m.kind == Move::Kind::touch && m.position.z > 180.f && (m.onWall() || !m.grounded)) return &m;
        return nullptr;
    }
    // A touch made with the flip, or in the moment just before it.
    const Move* hitWith(const Move& flip, float within = .6f) const
    {
        for (const auto& m : log) if (m.kind == Move::Kind::touch && m.at >= flip.at - .05f && m.at <= flip.at + within) return &m;
        return nullptr;
    }
    // The flip that hit the ball, or else the first one. The game can miss a touch when the ball never leaves the car,
    // so a ball sent off much faster counts as hit too.
    struct Flick { const Move* flip = nullptr; const Move* touch = nullptr; bool hit = false; float speed = 0.f; };
    Flick flick() const
    {
        Flick found;
        for (const auto& m : log) {
            if (m.kind != Move::Kind::dodge) continue;
            const auto* touch = hitWith(m);
            const bool hit = touch || m.ballFastest > m.ballSpeed + 350.f;
            if (found.flip && !hit) continue;
            found = {&m, touch, hit, touch ? std::max(touch->hitSpeed, m.ballFastest) : m.ballFastest};
            if (hit) break;
        }
        return found;
    }
    unsigned airTouches(float from) const
    {
        unsigned count = 0;
        for (const auto& m : log) count += m.kind == Move::Kind::touch && !m.grounded && m.at >= from;
        return count;
    }
    const Frame& frame() const { return last_; }

private:
    Move& add(Move::Kind kind, const Frame& f)
    {
        Move m;
        m.kind = kind;
        m.at = at;
        m.position = f.position; m.nose = f.forward; m.up = f.up; m.velocity = f.velocity;
        m.ball = f.ball; m.ballBefore = m.ballAfter = f.ballVelocity;
        m.noseBefore = nose_[noseNext_];
        m.spun = spun; m.turned = turned; m.lowest = lowest; m.opposed = opposed;
        m.grounded = grounded_;
        m.flipping = f.dodging;
        log.push_back(m);
        return log.back();
    }

    bool hitNearBackWall(const Frame& f) const
    {
        return f.ball.y > 4990.f && last_.ballVelocity.y > 100.f && f.ballVelocity.y < 0.f;
    }

    void trackCarry(const Frame& f, bool grounded, float dt)
    {
        const Vec gap = f.ball - f.position;
        const bool on = grounded && f.up.z > .9f && std::hypot(gap.x, gap.y) < 110.f && gap.z > 95.f && gap.z < 185.f;
        const float along = dot(gap, f.forward), across = dot(gap, f.right);
        const bool settled = on && along > 5.f && along < 80.f && std::abs(across) < 50.f
            && gap.z < 165.f && std::abs(f.ballVelocity.z) < 240.f;
        setupSeconds = settled ? setupSeconds + dt : 0.f;
        bestSetup = std::max(bestSetup, setupSeconds);
        if (!grounded && air_ < .26f && gap.z > 90.f && gap.z < 180.f
            && std::hypot(gap.x, gap.y) < 115.f && !f.dodging) liftSeconds += dt;
        if (on) lost = Check::none;
        else if (grounded && carry > .2f && lost == Check::none && std::hypot(gap.x, gap.y) > 90.f)
            lost = std::abs(across) > std::abs(along) ? Check::lostSide : along > 0.f ? Check::lostFront : Check::lostBack;
        // A small bounce on the roof is still a carry.
        off_ = on ? 0.f : off_ + dt;
        if (off_ > .25f) { carry = 0.f; return; }
        if (carry <= 0.f) { heading_ = f.forward; carryTurn = 0.f; if (firstCarryAt < 0.f) firstCarryAt = at; }
        carry += dt;
        bestCarry = std::max(bestCarry, carry);
        carryTurn = std::max(carryTurn, std::acos(std::clamp(dot(heading_, f.forward), -1.f, 1.f)) * 57.29578f);
    }

    Frame last_{};
    Vec heading_{}, travel_{0.f, 1.f, 0.f};
    std::array<float, 6> nose_{};
    std::array<Vec, 4> ball_{};
    std::size_t noseNext_ = 0, ballNext_ = 0, flip_ = 0, touch_ = 0;
    float air_ = 0.f, opposedNow_ = 0.f, resetAt_ = -1.f, touchAt_ = -1.f, off_ = 1.f;
    bool started_ = false, grounded_ = true, goal_ = false;
};

// Starting values from the recorded runs and the tutorials behind them. Tune with real attempts.
namespace limits {
inline constexpr float noseLanding = .08f;                       // About five degrees off level.
inline constexpr float dashStep = .24f, dashFull = .17f;         // Flip to wheels down.
inline constexpr float dashGainStep = 250.f, dashGainFull = 350.f;
inline constexpr float popNose = .30f;
inline constexpr float chainGap = .40f;
inline constexpr float stallSpin = .30f;
inline constexpr float circleCarry = 1.5f; // The least carry that counts as a dribble into the circle.
inline constexpr float hitWindow = .16f, shotCancel = .32f;
inline constexpr float powerShot = 3055.f, flickShot = 85.f / .036f, mustyShot = 80.f / .036f, breeziShot = 2080.f, frontShot = 65.f / .036f; // 110, 85, 80, 75 and 65 km/h.
inline constexpr float postSide = 300.f;
// A 45 degree flick is a name, not a measurement: anything clearly diagonal counts.
inline constexpr float flickTurn = 35.f, flickMax = 95.f, flickDiagonal = .2f; // Degrees of spin, and how much back and to the side.
inline constexpr float reachedBall = 170.f, softTouch = 1850.f, wallPop = 2300.f;
inline constexpr float jumpAfterTouch = .75f;
// The pop off the wall. Sensei's own leaves the wall at 580 and tops out near 1600. Too soft never gets above the car,
// and too hard reaches the ceiling or flies off across the field.
inline constexpr float popAway = 180.f, popAwayMax = 1250.f, popTop = 1250.f, popTopMax = 1940.f;
inline constexpr float setupNear = 1100.f, setupLow = 700.f; // Where the ball still is when the wheels reach the ceiling.
inline constexpr float popUp = 600.f, popRise = 400.f; // Sensei's own pop leaves at about 580 up, a gain of about 770.
inline constexpr float versusCarry = 1.5f;
inline constexpr float backRoof = .35f;                          // Musty: about 70 degrees back or more.
inline constexpr float jumpAtHit = .18f, groundLift = 350.f;     // Ground air dribble: the jump goes with the touch, and the ball goes up.
inline constexpr unsigned groundTouches = 3;
}

// Whether this drill's rep is over, given what has happened so far.
inline bool movesFinished(Drill drill, const Moves& m)
{
    const Drill run = runOf(drill);
    using K = Move::Kind;
    const auto since = [&](const Move* move, float seconds) { return move && m.at - move->at > seconds; };
    if (since(m.first(K::goal), .25f)) return true;
    const auto* hit = m.last(K::touch);
    // A shot that is still on its way gets time to go in.
    const auto& frame = m.frame();
    const bool nearMouth = frame.ball.y >= netLine - 350.f && frame.ball.y < netDepth
        && std::abs(frame.ball.x) < 1050.f && frame.ball.z < 650.f && frame.ballVelocity.y > 40.f;
    const bool flying = (rules(drill).kind != Kind::step || drill == Drill::ceilingFlip) && hit
        && ((m.at - hit->at < 2.f && frame.ball.y < netLine && m.fastestBall > 900.f) || nearMouth);
    // A shot off the wall starts with a drive over to it, so a hop on the way there doesn't end the rep.
    const bool fromWall = run == Drill::airDribble || run == Drill::ceilingShot || run == Drill::flipReset || run == Drill::popReset
        || run == Drill::doubleReset;
    const auto* left = m.last(K::takeoff);
    const bool away = left && (!fromWall || m.wallTouch() || left->position.z > 300.f);
    const bool landed = away && m.settled > .25f && !flying;
    switch (drill) {
    case Drill::zapLean:
    case Drill::zapJump:
    case Drill::zapDash: return m.settled > .40f;
    case Drill::chainDash: return m.settled > .45f;
    case Drill::chainSide: return m.first(K::dodge) && m.settled > .10f;
    case Drill::waveLean: return m.settled > .10f;
    // The ball starts in front of the car, so only a bounce after it first settled on the roof means it was dropped.
    case Drill::catchBall:
    case Drill::rollCatch: return m.bestCarry >= 1.35f || since(m.dropped(), .15f);
    case Drill::hoodSet:
    case Drill::mustySet:
    case Drill::flickSet: return m.bestSetup >= .22f || m.first(K::jump);
    case Drill::flickTurn:
        // Grade at the point where the dodge would start. With no dodge, residual
        // yaw keeps turning the car long after the player centers the stick.
        return landed || (since(m.first(K::jump), .48f) && m.turned >= limits::flickTurn
                           && std::abs(frame.yaw) < .25f);
    case Drill::flickJump: return since(m.first(K::takeoff), .28f) || landed;
    case Drill::ceilingRoll: return m.rolledUp || m.wallTouch();
    case Drill::ceilingPop: return since(m.wallTouch(), .24f);
    case Drill::ceilingJump: return since(m.first(K::takeoff), .16f) || since(m.wallTouch(), .9f);
    case Drill::ceilingClimb: return m.climbed || landed;
    case Drill::ceilingDrop: return since(m.first(K::takeoff), .35f);
    case Drill::carry:
    case Drill::dribbleTurn:
    case Drill::dribble: return (m.arrived >= 0.f && m.at - m.arrived > .1f) || since(m.dropped(), .15f);
    case Drill::powerFlip:
    case Drill::powerCancel: return landed || since(m.first(K::touch), .9f);
    case Drill::powerShot: return landed || since(m.first(K::touch), 2.4f);
    case Drill::wallTouch:
    case Drill::popWall: {
        const auto* touch = m.wallTouch();
        return (touch && since(m.first(K::jump, touch->at), .30f)) || since(touch, 1.2f);
    }
    case Drill::groundPop: return landed || since(m.first(K::touch), .45f);
    case Drill::groundCarry:
    case Drill::airCarry: return landed || since(m.first(K::bounce), .1f) || (m.airTouches(0.f) >= 2 && since(hit, .25f));
    case Drill::ceilingLand: {
        const auto* land = m.last(K::land);
        return landed || (land && land->up.z < -.7f && since(land, .15f)) || (m.ballCeilingAt >= 0.f && m.at - m.ballCeilingAt > .3f);
    }
    case Drill::ceilingFlip: return landed || (!flying && since(m.first(K::dodge), 3.f));
    case Drill::resetWheels:
    case Drill::popWheels: return landed || since(m.first(K::reset), .12f) || since(m.first(K::bounce), .1f);
    case Drill::resetUse:
    case Drill::popFlip: return landed || since(m.first(K::dodge), 1.f);
    case Drill::chainFlip: {
        const auto* flip = m.first(K::dodge);
        return landed || (flip && since(m.first(K::reset, flip->at), .12f)) || since(flip, 1.f);
    }
    case Drill::tapBoard: return landed || since(m.first(K::board), .20f);
    case Drill::tapRead: {
        const auto* board = m.first(K::board);
        return landed || (board && since(m.first(K::touch, board->at), 1.6f));
    }
    // Losing the ball to the floor only ends it once there is no shot left in it.
    case Drill::versusDribble: return since(m.first(K::bounce), 2.5f) && m.fastestBall < 900.f;
    case Drill::popReset:
    case Drill::versusPop:
        // The pop can send the ball high enough to score after the player has landed.
        return landed && (!hit || since(hit, 4.f) || m.frame().ballVelocity.y <= 0.f);
    default: return landed;
    }
}

// Adds every check for the rep, with the time each one was decided. The earliest miss is what Sensei talks about.
template <class Add>
void judgeRun(Drill drill, const Moves& m, const Add& add)
{
    using K = Move::Kind;
    const float end = m.at;
    const auto when = [&](const Move* move) { return move ? move->at : end; };
    const auto ms = [](float seconds) { return seconds * 1000.f; };
    const auto kph = [](float speed) { return speed * .036f; };
    const auto* jump = m.first(K::jump);
    const auto* flip = m.first(K::dodge);
    const auto* goal = m.first(K::goal);
    const auto* reset = m.first(K::reset);

    const auto flipped = [&] { add(Check::flipped, flip != nullptr, when(flip)); return flip != nullptr; };
    const auto wheels = [&](const Move* after) {
        const auto* land = m.first(K::land, after ? after->at : 0.f);
        const bool down = land && land->up.z > .7f;
        add(Check::wheelsDown, down, end);
        return down;
    };
    // From the flip to the wheels touching down. The ground cuts the flip short and keeps its speed.
    const auto dash = [&](const Move& from, float limit) {
        const auto* land = m.first(K::land, from.at);
        const float time = (land ? land->at : end) - from.at;
        add(Check::dashTiming, land && time <= limit, from.at + limit, ms(time));
        return land && time <= limit ? land : nullptr;
    };
    const auto gained = [&](const Move& from, float least) {
        // Measured once the car has settled, so sliding sideways does not count as speed.
        const Vec v = m.frame().velocity;
        const float gain = std::hypot(v.x, v.y) - from.speed();
        add(Check::dashGain, gain >= least, end, kph(std::max(0.f, gain)));
    };
    const auto shot = [&](const Move* hit, float least) {
        add(Check::hitBall, hit != nullptr, flip ? flip->at + .3f : end);
        if (!hit) return;
        add(Check::shotSpeed, m.fastestBall >= least, hit->at + .2f, kph(m.fastestBall));
        add(Check::scored, goal != nullptr, end);
    };
    // Off the wall: up the wall with the ball, a soft touch, then the jump.
    // An air dribble needs the ball close. The others leave the wall with room to fly under it.
    const auto offWall = [&](float hardest = limits::wallPop) {
        const auto* touch = m.wallTouch();
        add(Check::wallHit, touch != nullptr, when(touch ? touch : m.first(K::touch)));
        if (!touch) return false;
        const float speed = length(touch->ballAfter);
        add(Check::softTouch, speed <= hardest, touch->at + .01f, kph(speed));
        const auto* leap = m.first(K::jump, touch->at - .12f);
        add(Check::jumpedOffWall, leap && leap->at - touch->at <= limits::jumpAfterTouch, touch->at + limits::jumpAfterTouch);
        return leap != nullptr;
    };

    // Missing the ball and hitting it with the wrong side of the car need different advice.
    const auto gotReset = [&](float missedAt) {
        const bool reached = reset || m.closest < limits::reachedBall;
        add(Check::reachedBall, reached, missedAt);
        if (reached) add(Check::resetGot, reset != nullptr, missedAt);
        return reset != nullptr;
    };

    // Off the wall and up, but not into the ceiling.
    const auto popped = [&](const Move& touch) {
        const float away = -touch.ballAfter.x * (touch.position.x > 0.f ? 1.f : -1.f), up = touch.ballAfter.z;
        const float top = touch.ball.z + (up > 0.f ? up * up / 1300.f : 0.f);
        const bool lifted = up > 100.f && away > 0.f;
        add(Check::wallPop, lifted, touch.at + .01f);
        if (!lifted) return;
        add(Check::popHard, away <= limits::popAwayMax && top < limits::popTopMax, touch.at + .02f);
        add(Check::popSoft, away >= limits::popAway && top >= limits::popTop, touch.at + .02f);
    };

    // How a flick ended. Placement comes first on a miss. Only coach power on a goal.
    const auto flicked = [&](const Moves::Flick& flick, float least) {
        if (!flick.hit) { add(Check::flickContact, false, flick.flip->at + .6f); return; }
        const float hitAt = flick.touch ? flick.touch->at : flick.flip->at, speed = kph(flick.speed);
        const bool fastEnough = flick.speed >= least;
        add(Check::scored, goal && goal->at >= hitAt, end);
        if (goal) add(Check::shotSpeed, fastEnough, hitAt + .2f, fastEnough ? speed : std::floor(speed));
    };
    // The ball has to be caught and settled before it can be flicked.
    const auto setUp = [&] {
        const bool touched = m.first(K::touch) != nullptr, settled = m.bestCarry >= .12f;
        if (!touched) add(Check::hitBall, false, end);
        else if (!settled) add(Check::flickPosition, false, jump ? jump->at : end);
        return touched && settled;
    };

    switch (drill) {
    case Drill::waveLean:
        add(Check::notFlipped, !flip, when(flip));
        if (!flip && wheels(jump)) {
            const auto* land = m.first(K::land, jump ? jump->at : 0.f);
            add(Check::backWheels, land->noseBefore >= limits::noseLanding, land->at);
        }
        break;
    case Drill::waveFlip:
    case Drill::wavedash: {
        const bool full = drill == Drill::wavedash;
        // Coming down flat without a flip is a lean problem only once the flip itself is there.
        if (!flipped()) break;
        add(Check::frontFlip, flip->forward > .45f, flip->at);
        if (flip->forward <= .45f) break;
        add(Check::backWheels, flip->nose.z >= limits::noseLanding, flip->at);
        if (dash(*flip, full ? limits::dashFull : limits::dashStep)) gained(*flip, full ? limits::dashGainFull : limits::dashGainStep);
        break;
    }
    case Drill::zapLean:
    case Drill::zapJump:
    case Drill::zapDash: {
        const auto* land = m.first(K::land);
        const auto* early = m.first(K::doubleJump);
        if (!early || (flip && flip->at < early->at)) early = flip;
        const bool waited = !early || (land && early->at > land->at);
        add(Check::landFirst, waited, when(early));
        if (!waited) break;
        add(Check::frontWheels, land && land->noseBefore <= -limits::noseLanding, when(land));
        if (!land || drill == Drill::zapLean) break;
        const auto* pop = m.first(K::jump, land->at - .02f);
        const bool popped = pop && pop->at - land->at < .2f && m.noseAfterPop >= limits::popNose;
        add(Check::popUp, popped, pop ? pop->at + .2f : land->at + .2f);
        if (!popped || drill == Drill::zapJump) break;
        if (!flipped()) break;
        add(Check::frontFlip, flip->forward > .45f, flip->at);
        if (dash(*flip, limits::dashStep)) gained(*flip, limits::dashGainFull);
        break;
    }
    case Drill::chainSide:
        if (!flipped()) break;
        add(Check::sideFlip, std::abs(flip->side) > .7f && std::abs(flip->forward) < .6f, flip->at);
        dash(*flip, limits::dashStep);
        break;
    case Drill::chainDouble:
        if (!flipped()) break;
        add(Check::quickFlip, jump && flip->at - jump->at <= .22f, flip->at, jump ? ms(flip->at - jump->at) : 0.f);
        add(Check::sideFlip, std::abs(flip->side) > .7f && std::abs(flip->forward) < .6f, flip->at);
        wheels(flip);
        break;
    case Drill::chainDash: {
        if (!flipped()) break;
        add(Check::sideFlip, std::abs(flip->side) > .7f && std::abs(flip->forward) < .6f, flip->at);
        const auto* land = dash(*flip, limits::dashStep);
        if (!land) break;
        const auto* second = m.first(K::dodge, land->at);
        add(Check::dashCount, second != nullptr, land->at + limits::chainGap + .2f);
        if (!second) break;
        add(Check::dashGap, second->at - land->at <= limits::chainGap, second->at, ms(second->at - land->at));
        wheels(second);
        break;
    }
    case Drill::stallSpin:
        add(Check::stallRoll, m.opposed >= limits::stallSpin, end);
        break;
    case Drill::stallPress:
    case Drill::stall: {
        const auto* stall = m.first(K::stall);
        add(Check::stallRoll, stall || m.opposed > .05f, flip ? flip->at : end);
        add(Check::stalled, stall && (!flip || flip->at > stall->at), flip ? flip->at + .01f : end);
        if (stall && drill == Drill::stall) wheels(stall);
        break;
    }
    case Drill::catchBall:
    case Drill::rollCatch:
        add(Check::catchRoof, m.bestCarry >= 1.3f && m.first(K::touch), end);
        break;
    case Drill::hoodSet:
    case Drill::mustySet:
    case Drill::flickSet:
        add(Check::flickPosition, m.bestSetup >= .2f, end);
        break;
    case Drill::flickJump:
        add(Check::flickLift, jump && m.liftSeconds >= .13f && !flip && !m.first(K::doubleJump), end);
        break;
    case Drill::carry:
    case Drill::dribbleTurn:
    case Drill::dribble: {
        // Pick it up, then bring it to the circle without dropping it.
        add(Check::carried, m.bestCarry >= limits::circleCarry, end, m.bestCarry);
        add(Check::circle, m.arrived >= 0.f, end + .01f);
        break;
    }
    case Drill::powerFlip:
    case Drill::powerCancel:
    case Drill::powerShot: {
        const auto* touch = m.first(K::touch);
        add(Check::hitBall, touch != nullptr, end);
        if (!touch || !flipped()) break;
        add(Check::frontFlip, flip->forward > .45f, flip->at);
        const float apart = std::abs(flip->at - touch->at);
        add(Check::hitInFlip, apart <= limits::hitWindow, flip->at + .01f, ms(apart));
        if (drill == Drill::powerFlip) break;
        add(Check::shotCancel, flip->cancelAt >= 0.f && flip->cancelAt - flip->at <= limits::shotCancel, flip->at + limits::shotCancel);
        if (drill == Drill::powerCancel) break;
        add(Check::shotSpeed, m.fastestBall >= limits::powerShot, touch->at + limits::shotCancel + .1f, kph(m.fastestBall));
        add(Check::scored, goal != nullptr, end);
        if (goal) add(Check::shotSide, std::abs(goal->ball.x) >= limits::postSide, goal->at);
        break;
    }
    case Drill::flickTurn:
    case Drill::flickFlip:
    case Drill::flickLand:
    case Drill::flick45: {
        const auto flick = m.flick();
        const auto* flip = flick.flip; // The one that hit the ball, not a stray one before it.
        const float turned = flip ? flip->turned : m.turned;
        if (drill == Drill::flick45 && !setUp()) break;
        if (drill != Drill::flickTurn) add(Check::flipped, flip != nullptr, when(flip));
        if (drill != Drill::flickTurn && !flip) break;
        if (turned > limits::flickMax) {
            add(Check::flickTooFar, false, flip ? flip->at : end, turned);
            break;
        }
        add(Check::flickTurned, turned >= limits::flickTurn, flip ? flip->at : end, turned);
        if (drill == Drill::flickTurn) {
            add(Check::oneJump, !flip && !m.first(K::doubleJump), end);
            break;
        }
        const bool diagonal = flip->forward < -limits::flickDiagonal && std::abs(flip->side) > limits::flickDiagonal;
        add(Check::diagonalFlip, diagonal && flip->turnDirection * flip->side < 0.f, flip->at + .01f);
        if (drill == Drill::flick45) flicked(flick, limits::flickShot);
        if (drill == Drill::flickLand) {
            add(Check::rolled, m.flipRoll >= .12f, flip->at + .3f);
            wheels(flip);
        }
        break;
    }
    case Drill::mustyTilt:
    case Drill::mustyFlip:
    case Drill::musty: {
        // Taught with the car brought back first: nose up and over, then the backflip whips the tail through the ball.
        const auto flick = m.flick();
        const auto* flip = flick.flip;
        if (drill == Drill::musty && !setUp()) break;
        const bool back = flip ? flip->nose.z >= limits::backNose && flip->up.z <= limits::backRoof : m.tipped <= limits::backRoof;
        add(Check::noseBack, back, flip ? flip->at : end);
        if (drill == Drill::mustyTilt) {
            add(Check::oneJump, !flip && !m.first(K::doubleJump), end);
            break;
        }
        add(Check::flipped, flip != nullptr, when(flip));
        if (!flip) break;
        add(Check::backFlip, flip->forward < -.7f && std::abs(flip->side) < .5f, flip->at + .01f);
        if (drill == Drill::musty) flicked(flick, limits::mustyShot);
        break;
    }
    case Drill::hoodFlip:
    case Drill::frontFlick: {
        const auto flick = m.flick();
        if (drill == Drill::frontFlick && !setUp()) break;
        add(Check::flipped, flick.flip != nullptr, when(flick.flip));
        if (!flick.flip) break;
        add(Check::frontFlip, flick.flip->forward > .45f, flick.flip->at);
        if (drill == Drill::frontFlick) flicked(flick, limits::frontShot);
        else add(Check::flickContact, flick.hit, flick.flip->at + .6f);
        break;
    }
    case Drill::groundPop:
    case Drill::groundAir: {
        const auto* touch = m.first(K::touch);
        add(Check::hitBall, touch != nullptr, end);
        if (!touch) break;
        const auto* leap = m.first(K::jump, touch->at - limits::jumpAtHit);
        add(Check::jumpWithHit, leap && leap->at - touch->at <= limits::jumpAtHit, touch->at + .01f);
        add(Check::groundPop, touch->ballAfter.z >= limits::groundLift, touch->at + .02f);
        if (drill == Drill::groundPop) break;
        const unsigned touches = m.airTouches(touch->at + .2f);
        add(Check::airTouches, touches >= limits::groundTouches, end - .01f, static_cast<float>(touches));
        add(Check::scored, goal != nullptr, end);
        break;
    }
    case Drill::breeziSpin:
    case Drill::breeziFlip:
    case Drill::breezi:
        add(Check::spun, (flip ? flip->spun : m.spun) >= 1.5f, flip ? flip->at : end);
        add(Check::noseDown, (flip ? flip->lowest : m.lowest) <= -.45f, (flip ? flip->at : end) + .005f);
        if (drill == Drill::breeziSpin || !flipped()) break;
        add(Check::backFlip, flip->forward < -.7f && std::abs(flip->side) < .5f, flip->at + .01f);
        if (drill == Drill::breezi) shot(m.hitWith(*flip), limits::breeziShot);
        break;
    case Drill::wallTouch:
        offWall(limits::softTouch);
        break;
    case Drill::groundCarry:
    case Drill::airCarry:
        add(Check::airTouches, m.airTouches(0.f) >= 2, end, static_cast<float>(m.airTouches(0.f)));
        break;
    case Drill::airDribble: {
        if (!offWall(limits::softTouch)) break;
        const unsigned touches = m.airTouches(m.wallTouch()->at + .2f);
        add(Check::airTouches, touches >= 3, end - .01f, static_cast<float>(touches));
        add(Check::scored, goal != nullptr, end);
        break;
    }
    case Drill::ceilingRoll:
        add(Check::wallRoll, m.rolledUp, end);
        break;
    case Drill::ceilingPop: {
        const auto* touch = m.wallTouch();
        add(Check::wallHit, touch != nullptr, end);
        if (touch) popped(*touch);
        break;
    }
    case Drill::ceilingJump:
        if (const auto* touch = m.wallTouch())
            add(Check::wallJump, jump && jump->onWall() && jump->at >= touch->at - .04f
                && jump->at <= touch->at + limits::jumpAfterTouch, end);
        else add(Check::wallHit, false, end);
        break;
    case Drill::ceilingClimb:
        add(Check::ceilingRise, m.climbed, end);
        break;
    case Drill::ceilingDrop: {
        const auto* fall = m.first(K::takeoff);
        add(Check::fallOff, fall && fall->position.z > 1850.f && !jump, end);
        if (fall) add(Check::saveFlip, !flip && m.frame().hasFlip, end);
        break;
    }
    case Drill::ceilingLand:
    case Drill::ceilingFlip:
    case Drill::ceilingShot: {
        const Move* roof = nullptr;
        for (const auto& move : m.log) if (!roof && move.kind == K::land && move.up.z < -.7f) roof = &move;
        if (drill == Drill::ceilingShot && !offWall()) break;
        if (drill != Drill::ceilingFlip) add(Check::ballCeiling, m.ballCeilingAt < 0.f, m.ballCeilingAt);
        if (drill == Drill::ceilingLand) {
            const auto* touch = m.wallTouch();
            add(Check::wallHit, touch != nullptr, 0.f);
            if (!touch) break;
            popped(*touch);
        }
        if (drill != Drill::ceilingFlip) {
            add(Check::onCeiling, roof != nullptr, flip ? flip->at : end);
            if (roof && drill == Drill::ceilingLand) add(Check::cleanSetup, roof->ball.z > limits::setupLow && length(roof->ball - roof->position) < limits::setupNear, roof->at);
            if (!roof || drill == Drill::ceilingLand) break;
        }
        // The finish step starts on the ceiling, so falling off it without a jump is part of the step.
        if (drill == Drill::ceilingFlip && !roof)
            if (const auto* release = m.first(K::takeoff); release && release->at > .05f) { // Not one judged from mid-air.
                const auto* jumped = m.first(K::jump);
                add(Check::fallOff, !jumped || jumped->at > release->at + .03f, release->at);
            }
        const auto* shotFlip = m.first(K::dodge, roof ? roof->at : 0.f);
        add(Check::flipped, shotFlip != nullptr, when(shotFlip));
        if (!shotFlip) break;
        // The full shot is about scoring, so jumping off the ceiling is fine there. The steps teach the drop.
        if (roof && drill != Drill::ceilingShot) {
            const auto* release = m.first(K::takeoff, roof->at);
            const auto* jumped = m.first(K::jump, roof->at);
            add(Check::fallOff, release && (!jumped || jumped->at > release->at + .03f), roof->at);
        }
        const auto* hit = m.hitWith(*shotFlip);
        add(Check::hitBall, hit != nullptr, shotFlip->at + .3f);
        if (hit) add(Check::scored, goal && goal->at >= hit->at, end);
        break;
    }
    case Drill::popWall:
        offWall();
        break;
    case Drill::resetWheels:
    case Drill::popWheels:
        gotReset(when(reset));
        break;
    case Drill::resetUse:
    case Drill::flipReset: {
        if (drill == Drill::flipReset) {
            if (!offWall()) break;
            if (!gotReset(flip ? flip->at : end)) break;
        }
        const auto* used = m.first(K::dodge, reset ? reset->at : 0.f);
        add(Check::resetUsed, used != nullptr, when(used));
        if (!used) break;
        const auto* hit = m.hitWith(*used);
        add(Check::hitBall, hit != nullptr, used->at + .3f);
        if (hit && drill == Drill::flipReset) add(Check::scored, goal != nullptr, end);
        break;
    }
    case Drill::popFlip:
    case Drill::popReset: {
        if (drill == Drill::popReset) {
            if (!offWall()) break;
        }
        if (!gotReset(flip ? flip->at : end)) break;
        const auto* used = m.first(K::dodge, reset->at);
        add(Check::resetUsed, used != nullptr, when(used));
        if (!used) break;
        const auto* hit = m.hitWith(*used);
        add(Check::hitBall, hit != nullptr, used->at + .3f);
        if (!hit) break;
        // Up, not just less down: the ball has to clear whoever is waiting for it.
        add(Check::popped, hit->ballAfter.z - hit->ballBefore.z >= limits::popUp && hit->ballAfter.z >= limits::popRise, hit->at + .06f);
        if (drill == Drill::popReset) add(Check::scored, goal != nullptr, end);
        break;
    }
    case Drill::tapBoard:
    case Drill::tapRead:
    case Drill::doubleTap: {
        const auto* board = m.first(K::board);
        if (drill != Drill::tapRead) {
            const auto* touch = m.first(K::touch);
            add(Check::airHit, touch && !touch->grounded && touch->position.z > 150.f, when(touch));
            if (!touch) break;
            add(Check::board, board != nullptr, end - .01f);
            if (!board || drill == Drill::tapBoard) break;
        }
        const auto* again = board ? m.first(K::touch, board->at) : nullptr;
        const auto* bounce = board ? m.first(K::bounce, board->at) : nullptr;
        const bool clean = again && !again->grounded && (!bounce || bounce->at > again->at);
        add(Check::rebound, clean, again ? again->at : end);
        if (clean) add(Check::scored, goal != nullptr, end);
        break;
    }
    case Drill::chainFlip:
    case Drill::versusStall:
    case Drill::doubleReset: {
        if (drill != Drill::chainFlip) {
            if (!offWall()) break;
            if (!gotReset(flip ? flip->at : end)) break;
        }
        // The stall's version spends the first reset on a stall, not a flip, and still has its flip for the finish.
        const bool stalling = drill == Drill::versusStall;
        const auto* used = stalling ? m.first(K::stall, reset ? reset->at : 0.f) : m.first(K::dodge, reset && drill == Drill::doubleReset ? reset->at : 0.f);
        add(stalling ? Check::stalled : Check::resetUsed, used != nullptr && (!stalling || !flip || flip->at > used->at), when(used));
        if (!used) break;
        const auto* second = m.first(K::reset, used->at);
        add(Check::secondReset, second && second->at - used->at < 1.6f, second ? second->at : end);
        if (!second || drill == Drill::chainFlip) break;
        const auto* finish = m.first(K::dodge, second->at);
        add(Check::flipped, finish != nullptr, when(finish));
        if (!finish) break;
        const auto* hit = m.hitWith(*finish);
        add(Check::hitBall, hit != nullptr, finish->at + .3f);
        if (hit) add(Check::scored, goal != nullptr, end);
        break;
    }
    default: break;
    }
}

template <class Add>
void judge(Drill drill, const Moves& m, const Add& add)
{
    if (!versus(drill)) { judgeRun(drill, m, add); return; }
    if (drill == Drill::versusDribble) {
        add(Check::carried, m.bestCarry >= limits::versusCarry, m.at - .01f, m.bestCarry);
        add(Check::scored, m.first(Move::Kind::goal) != nullptr, m.at);
        return;
    }
    // The same mechanic. How hard or wide it goes is up to the player, as long as it beats him.
    // The stall's closing shot is the double reset with a stall in it, so it is judged as itself.
    judgeRun(drill == Drill::versusStall ? drill : runOf(drill), m, [&](Check check, bool pass, float at, float value = 0.f) {
        if (check != Check::shotSpeed && check != Check::shotSide && check != Check::softTouch) add(check, pass, at, value);
    });
}

} // namespace ascend::lab
