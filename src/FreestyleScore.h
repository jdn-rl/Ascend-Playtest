#pragma once

// Freestyle: one setup, as many mechanics as you can fit in, then a goal. This part watches the car and ball at the
// physics rate and says what each mechanic is worth. It knows nothing about the game, so tests/FreestyleTests.cpp
// and tests/sim/ResetRuns.cpp can drive it. How each named reset is told apart, and the tutorials behind it,
// are in research/named-resets.md.

#include "MechanicsLabRules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ascend::freestyle {

using lab::Frame;
using lab::Vec;
using lab::operator+;
using lab::operator-;
using lab::operator*;

inline constexpr float ballRadius = 91.25f;
inline constexpr float goalPlane = 5120.f, goalHalfWidth = 893.f, goalHeight = 642.f;

// ---- What everything is worth ---------------------------------------------------------

enum class Reset : std::uint8_t {
    plain, arsenal, stall, heli, novice, rapid, frontFlip, pop, waveDash, muirie, muirieCancel, maktuf, maktuf360, jakze, tko, spin,
};
inline constexpr std::array resetNames{"FLIP RESET", "ARSENAL", "STALL RESET", "HELI RESET", "NOVICE RESET", "RAPID RESET", "FRONT FLIP RESET",
    "POP RESET", "WAVE DASH RESET", "MUIRIE", "MUIRIE CANCEL", "MAKTUF", "360 MAKTUF", "JAKZE", "TKO RESET",
    "FLIP RESET"}; // The last is no longer given; saved shots may still hold it.
static_assert(resetNames.size() == static_cast<std::size_t>(Reset::spin) + 1);

enum class Kind : std::uint8_t { airTouch, airRoll, reset, ceiling, flick, musty, resetMusty, ceilingShot, backboard, doubleTap, pogo, airTime, goal, target, noBounce, groundPinch, ceilingPinch };

namespace points {
inline constexpr int airTouch = 20, airTouchStep = 5, airTouchMost = 60;
inline constexpr int halfTurn = 10;
inline constexpr int pogo = 100, pinch = 150;
inline constexpr int backboard = 80, flick = 60, musty = 160, resetMusty = 200, doubleTap = 120;
inline constexpr int named = 40, spinning = 80; // On top of the reset itself. A 360 Maktuf is the harder of the two.
// A goal pays by its speed in km/h: `slowGoal` under `fastFrom`, then `goal` up to 100. `speedPays` is what each 10 above
// that is worth. The first step is 30, and past 110 each one is about 14% bigger than the last, so it runs away
// towards the ball's top speed: 216 km/h.
inline constexpr int slowGoal = 50, goal = 80, fastFrom = 90;
inline constexpr std::array speedPays{110, 140, 170, 210, 260, 310, 370, 430, 510, 590, 690, 800}; // From 101, 111, 121...
inline constexpr int target = 100;
inline constexpr int noBounce = 100; // A goal with the ball never let off to bounce. A bounce the player meant is fine.
// Time in the air: nothing under `airFrom` seconds, then `airPay`, and `airStep` more for each further second.
inline constexpr int airPay = 50, airStep = 60, airFrom = 3;
constexpr int airTime(int tenths) { return tenths < airFrom * 10 ? 0 : airPay + airStep * (tenths / 10 - airFrom); }

// Every reset in a shot is worth more than the one before it: 100, 220, 360, 520, 700...
constexpr int reset(int count) { return count <= 1 ? 100 : reset(count - 1) + 80 + 20 * count; }
// The rest grow by half of the first one each time.
constexpr int repeated(int first, int count) { return first + first / 2 * (count - 1); }
constexpr int touch(int count) { return std::min(airTouchMost, airTouch + airTouchStep * (count - 1)); }
inline int kmh(float speed) { return static_cast<int>(std::lround(speed * .036f)); }
// Priced from the whole number the popup shows, so 100 is still in the 90s' band and 101 is the next.
inline int shot(float speed)
{
    const int at = kmh(speed);
    if (at <= 100) return at < fastFrom ? slowGoal : goal;
    return speedPays[std::min<std::size_t>(static_cast<std::size_t>((at - 101) / 10), speedPays.size() - 1)];
}
}
static_assert(points::reset(1) == 100 && points::reset(2) == 220 && points::reset(3) == 360 && points::reset(4) == 520);

// Air roll stops paying after three full turns, until the ball is hit again.
inline constexpr int mostHalfTurns = 6;

// The target in the goal mouth: a little over half as wide as the ball, somewhere new on the upper frame for every go.
namespace target {
inline constexpr float radius = ballRadius * 1.2f;
inline constexpr float clear = 12.f; // Kept off the posts and the crossbar.
inline constexpr float faceBehindLine = 3.f; // Where its painted face stands.
inline constexpr float hingeDrop = 1.1f;     // How far from its middle, in radii, the bar it hangs on is.
// Depths in radii, toward the net. The painted face sits back from the front of the rim.
inline constexpr float rimFront = -.14f, face = -.08f, rear = .16f;
// Half of its cross section, as far out and how deep, in radii: the face, the rim round it, the side and the back.
// FreestyleTarget.h draws it from these points and a hit is judged against them, so the two cannot differ.
inline constexpr std::array<std::array<float, 2>, 8> outline{{{0.f, face}, {.86f, face}, {.885f, rimFront}, {.965f, rimFront},
                                                             {1.f, rimFront + .05f}, {1.f, rear - .05f}, {.95f, rear}, {0.f, rear}}};
// The middle of its thickness.
inline Vec middle(Vec spot, float size = radius) { return {spot.x, goalPlane + faceBehindLine - face * size, spot.z}; }
// Against the crossbar or the upper half of a post, so its hinge is on the frame and it is never left hanging in the
// middle of the goal. `along` (0 to 1) runs up one post, across under the crossbar and down the other.
inline Vec place(float along)
{
    constexpr float side = goalHalfWidth - radius - clear, low = goalHeight * .5f + radius, high = goalHeight - radius - clear;
    constexpr float post = high - low, bar = side * 2.f;
    float at = std::clamp(along, 0.f, 1.f) * (post * 2.f + bar);
    if (at < post) return {-side, goalPlane, low + at};
    at -= post;
    if (at < bar) return {-side + at, goalPlane, high};
    return {side, goalPlane, high - (at - bar)};
}
// Whether any of the ball is in any of it.
inline bool touches(Vec spot, Vec ball, float size = radius)
{
    const Vec at = middle(spot, size);
    // It is round, so the ball's distance out from its middle and its depth say all there is.
    const float out = std::hypot(ball.x - at.x, ball.z - at.z) / size, deep = (ball.y - at.y) / size;
    bool inside = false;
    float nearest = 1e9f;
    for (std::size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
        const float x = outline[j][0], y = outline[j][1], across = outline[i][0] - x, along = outline[i][1] - y;
        if ((y > deep) != (y + along > deep) && out < x + across * (deep - y) / along) inside = !inside;
        if (x == 0.f && across == 0.f) continue; // The line down its middle is not a side of it.
        const float share = std::clamp(((out - x) * across + (deep - y) * along) / (across * across + along * along), 0.f, 1.f);
        nearest = std::min(nearest, std::hypot(out - x - across * share, deep - y - along * share));
    }
    return inside || nearest * size <= ballRadius;
}
// Where the ball first touches it on its way from one place to the next.
inline std::optional<Vec> contact(Vec spot, Vec from, Vec to, float size = radius)
{
    const int steps = std::clamp(static_cast<int>(lab::length(to - from) / 2.f) + 1, 1, 1024);
    for (int i = 0; i <= steps; ++i)
        if (const Vec at = from + (to - from) * (static_cast<float>(i) / steps); touches(spot, at, size)) return at;
    return {};
}
}

// The sound a gain makes: one of eight, higher and fuller the more it is worth.
inline constexpr std::array soundFloors{0, 15, 30, 60, 100, 140, 220, 300}; // The points each one starts at.
constexpr int soundLevel(int points)
{
    int level = 0;
    while (level + 1 < static_cast<int>(soundFloors.size()) && points >= soundFloors[static_cast<std::size_t>(level) + 1]) ++level;
    return level;
}

// One line of the score popup.
struct Award {
    Kind kind{};
    Reset reset = Reset::plain;
    int points = 0;     // What this award added.
    int count = 1;      // Which one of its kind this is in the shot. For air roll: half turns in this streak.
    int line = 0;       // Awards with the same line belong to one popup, which grows. Only air roll does that.
    int detail = 0;     // Goal: km/h. Air time: tenths of a second.
    bool lost = false;  // A flip reset the ball was never hit after. Its points are taken back.
};

inline std::string label(const Award& award)
{
    const auto times = [&](std::string name) { return award.count > 1 ? name + " x" + std::to_string(award.count) : name; };
    switch (award.kind) {
    case Kind::airTouch: return times("AIR HIT");
    case Kind::airRoll: return times("AIR ROLL");
    case Kind::reset: {
        // The second plain one of a shot reads x2. A named one is chained off a reset by nature, so x2 comes with the third.
        const std::string name = resetNames[static_cast<std::size_t>(award.reset)];
        if (award.reset == Reset::plain || award.reset == Reset::spin) return times(name);
        return award.count > 2 ? name + " x" + std::to_string(award.count - 1) : name;
    }
    case Kind::ceiling: return times("CEILING RESET");
    case Kind::flick: return times("RESET FLICK");
    case Kind::musty: return times("MUSTY");
    case Kind::resetMusty: return times("RESET MUSTY");
    case Kind::ceilingShot: return "CEILING SHOT";
    case Kind::backboard: return times("BACKBOARD");
    case Kind::doubleTap: return "DOUBLE TAP";
    case Kind::pogo: return times("POGO");
    case Kind::airTime: return "AIR TIME " + std::to_string(award.detail / 10) + "." + std::to_string(award.detail % 10) + " S";
    case Kind::goal: // The speed is named where it earned something.
        return award.points > points::slowGoal ? "GOAL " + std::to_string(award.detail) + " KM/H" : "GOAL";
    case Kind::target: return "TARGET";
    case Kind::noBounce: return "NO BOUNCE";
    case Kind::groundPinch: return times("GROUND PINCH");
    case Kind::ceilingPinch: return times("CEILING PINCH");
    }
    return {};
}

// ---- Watching the shot ----------------------------------------------------------------

namespace limits {
inline constexpr float airborne = .15f;       // In the air this long before anything counts as a reset.
inline constexpr float ceilingLeft = 1800.f;  // The car below this has left the ceiling. It rides at about 2030.
inline constexpr float newContact = .12f;     // A gap this long between hits makes the next one a new touch.
inline constexpr float flipIntoReset = .95f;  // A flip leads into the reset if the wheels land this soon after it.
inline constexpr float flipLead = .05f;       // Pressed any later, the wheels were landing anyway.
inline constexpr float stallIntoReset = 1.6f;
inline constexpr float preTouch = .14f;       // TKO: the light touch and the flip are one motion.
inline constexpr float cancelHeld = .06f;     // Stick held against the flip, in seconds.
inline constexpr float twist = .05f;          // Air roll or side stick during the cancel, in seconds.
inline constexpr float fullTurn = 4.9f;       // Radians. A full turn, less the part spent getting in and out of it.
inline constexpr float flatSpin = 3.6f;       // Heli: turned on the spot like a propeller.
inline constexpr float noseUp = .7f;          // Arsenal: more up than level, about 45 degrees.
// Pop: the flip off a reset knocks the ball up, and it is caught with another reset.
inline constexpr float popRise = 250.f, popGain = 250.f; // Upward speed the ball leaves with, and how much the hit added.
inline constexpr float popWindow = .1f, popLead = .15f;  // The hit's push shows within this; the next reset comes after this.
// Pogo: coming down onto a ball lying on the floor and being thrown back up off it. The figures are from RocketSim.
inline constexpr float pogoFall = 250.f;  // Coming down at least this fast as the ball is met.
inline constexpr float pogoUp = 150.f, pogoThrow = 400.f; // Then going up this fast, this much of a change.
inline constexpr float pogoWindow = .25f;
// The other pogo needs no ball: a corner of the car meets the floor and throws it back up before the wheels come down.
// In RocketSim a corner hit turns a fall into anything from nothing to about 450 upward within a sixth of a second.
inline constexpr float bounceHeight = 130.f; // The car's middle this low. Any higher and no corner can reach the floor.
inline constexpr float bounceFall = 250.f, bounceUp = 80.f;
inline constexpr float bounceWindow = .2f;   // From the fall to the rise.
inline constexpr float bounceClear = .08f;   // Then still off its wheels this long.
// Pinch: the ball squeezed against the floor or the ceiling, so that it leaves faster than a hit could send it.
inline constexpr float pinchFloor = 180.f, pinchCeiling = 1860.f; // The ball this close to the surface.
inline constexpr float pinchOver = 40.f;   // The car at least this far out from the surface, on top of it.
inline constexpr float pinchSpeed = 2500.f, pinchGain = 1000.f; // What it leaves with at least, and how much the hit added.
// Then either this fast, or this many times as fast as the car and ball came together.
inline constexpr float pinchSure = 3400.f, pinchRatio = 1.7f;
inline constexpr float pinchWindow = .1f;  // The hit's push shows within this.
// A musty is a backflip from a car tipped well over, the ball met anywhere but on the wheels' side.
inline constexpr float mustyRoof = .85f;      // The most the roof may point up as the flip starts: tipped about 30 degrees.
inline constexpr float mustyNose = .35f;      // And the least the nose points up or down.
}

class Scorer {
public:
    explicit Scorer(Vec spot = target::place(.5f)) : target_(spot) {}
    Vec target() const { return target_; }
    int total() const { return total_; }
    int resets() const { return resets_; }
    bool scored() const { return scored_; }
    bool touched() const { return everTouched_; }
    const std::optional<Vec>& struck() const { return struck_; } // Where the ball was as it hit the target.
    bool pinchShot() const { return pinchShot_; } // A pinch sent the ball, and nothing has hit it since.
    const std::vector<Award>& awards() const { return awards_; }
    // Places in awards() of the flip resets taken back, in the order they were.
    const std::vector<std::size_t>& lost() const { return lost_; }
    // For a goal the go says kept the ball up, which is more than the scorer watches.
    void rewardNoBounce() { add({.kind = Kind::noBounce, .points = points::noBounce}); }

    // One physics step. The awards it earned are at the end of awards().
    void step(const Frame& f, float dt)
    {
        if (scored_ || !(dt > 0.f)) return;
        at_ += dt;
        if (!started_) { started_ = true; last_ = f; grounded_ = f.grounded; since_ = {}; }

        const Vec toBall = f.ball - f.position;
        const float distance = lab::length(toBall);
        const bool wheelsFaceBall = lab::dot(f.up * -1.f, lab::unit(toBall)) > .7f;
        const bool nearBall = distance < 185.f;
        // Three wheels on the ball read as standing on something, and give the flip back.
        // Out in the open nothing else is there to stand on. Beside a wall the wheels have to point at the ball.
        const bool onBall = nearBall && (wheelsFaceBall || inTheOpen(f.position)) && f.position.z > 120.f && f.ball.z > ballRadius + 60.f && air_ > limits::airborne;
        // Wheels on top of a ball that is itself on the floor are not on the ground: a pogo doesn't end the flight.
        const bool wheelsDown = f.grounded && !onBall && !(onBall_ && nearBall) && !(onFloorBall(f) && air_ > limits::airborne);
        const bool gained = (f.grounded && !last_.grounded) || (f.hasFlip && !last_.hasFlip);

        // A streak of touches or the flips are read before the contact they lead to.
        watchFlip(f, dt);
        if (f.touching) {
            everTouched_ = true;
            if (at_ - contactAt_ > limits::newContact) { contact(f); pinchShot_ = false; }
            contactAt_ = at_;
            squeeze();
        }
        watchPinch(f);
        if (poppedAt_ < 0.f && popHit_ >= 0.f && at_ - popHit_ <= limits::popWindow && f.ballVelocity.z >= limits::popRise
            && f.ballVelocity.z - popBefore_ >= limits::popGain) poppedAt_ = popHit_;
        watchPogo(f);
        watchBounce(f, wheelsDown);
        if (onBall && gained) {
            // Rocking on the ball is still the same reset. The next one needs the flip used, or real space in between.
            if (since_.first || since_.flipUsed || since_.apart > .12f) reset(f);
        }
        onBall_ = nearBall && (onBall_ || (onBall && gained)) && (f.grounded || f.touching || distance < 135.f);

        // Down off the ceiling before it can give another reset, so driving along it pays once.
        if (f.position.z < limits::ceilingLeft) offCeiling_ = true;
        if (wheelsDown) {
            const bool ceiling = f.position.z > 1900.f && f.up.z < -.7f;
            const bool fromCeiling = !grounded_ && ceiling && offCeiling_;
            // Counted and paid as a flip reset, so the chain starts here.
            if (fromCeiling) {
                offCeiling_ = false;
                ++resets_;
                ceilingPays_ = points::reset(resets_);
                add({.kind = Kind::ceiling, .points = ceilingPays_, .count = resets_});
            }
            settleTouch();
            forfeit(); // Down without hitting the ball again.
            since_ = {};
            since_.at = at_;
            since_.first = !fromCeiling;
            source_ = ceiling ? Source::ceiling : Source::jump;
            air_ = 0.f;
            flip_.reset();
            popHit_ = poppedAt_ = -1.f; // Down, so the chain is over.
        } else {
            air_ += dt;
            if (distance > 215.f) since_.apart += dt;
            spin(f, dt);
            // Measured to a hit, so that falling afterwards adds nothing. The longest flight of the go counts.
            if (f.touching) flight_ = std::max(flight_, air_);
        }
        grounded_ = wheelsDown;

        // Only a ball the player has played, and only near the goal it hangs in.
        if (!struck_ && everTouched_ && f.ball.y > goalPlane - 400.f) struck_ = target::contact(target_, last_.ball, f.ball);
        ball(f);
        if (pending_ && (at_ > pending_->until || (at_ - pending_->at > .06f && distance > 235.f))) settleTouch();
        last_ = f;
    }

private:
    enum class Source : std::uint8_t { jump, ceiling, reset };

    struct Flip {
        float at = 0.f, forward = 0.f, side = 0.f;
        Vec nose{}, up{}, right{};
        bool stall = false;
        bool stuck = false;     // The wheels were still on the ball from the reset before.
        Source source = Source::jump;
        float cancel = 0.f, roll = 0.f, yaw = 0.f; // Seconds of each held in the first half second.
        float touchAt = -1.f;   // The light touch that starts a TKO.
        bool flicked = false;   // Its flick or musty has been paid. One flip has one.
        float turned = 0.f, inward = 0.f, outward = 0.f; // The spin on the way to it.
    };
    // What happened since the wheels last had something under them.
    struct Since {
        float at = 0.f;
        bool first = true, flipUsed = false;
        float apart = 0.f;                  // Seconds away from the ball.
        float turned = 0.f;                 // Air roll in one direction, in radians.
        float inward = 0.f, outward = 0.f;  // Radians rolled with the stick the same way as the air roll, and against it.
        float flat = 0.f;                   // Radians turned on the spot, upside down.
        std::optional<Flip> flip, stall;    // The latest of each.
    };
    struct Pending { float at = 0.f, until = 0.f; bool inFlip = false; bool underWheels = false; };

    // The car right on top of a ball that is on the floor.
    static bool onFloorBall(const Frame& f)
    {
        const Vec over = f.position - f.ball;
        return f.ball.z < ballRadius + 60.f && f.position.z > 140.f && lab::length(over) < 230.f && over.z > .6f * lab::length(over);
    }

    // A hit that presses the ball into the floor or the ceiling, from the state just before it.
    void squeeze()
    {
        if (pinchAt_ >= 0.f && at_ - pinchAt_ <= limits::pinchWindow) return;
        const bool floor = last_.ball.z < limits::pinchFloor && last_.position.z - last_.ball.z >= limits::pinchOver;
        const bool ceiling = last_.ball.z > limits::pinchCeiling && last_.ball.z - last_.position.z >= limits::pinchOver;
        if (!floor && !ceiling) return;
        pinchAt_ = at_;
        pinchOn_ = ceiling ? Kind::ceilingPinch : Kind::groundPinch;
        pinchBefore_ = last_.ballVelocity;
        pinchClosing_ = lab::length(last_.velocity - last_.ballVelocity);
    }

    void watchPinch(const Frame& f)
    {
        if (pinchAt_ < 0.f || at_ - pinchAt_ > limits::pinchWindow) return;
        const float speed = lab::length(f.ballVelocity);
        if (speed < limits::pinchSpeed || lab::length(f.ballVelocity - pinchBefore_) < limits::pinchGain
            || (speed < limits::pinchSure && speed < limits::pinchRatio * pinchClosing_)) return;
        int& count = pinchOn_ == Kind::ceilingPinch ? ceilingPinches_ : groundPinches_;
        ++count;
        add({.kind = pinchOn_, .points = points::repeated(points::pinch, count), .count = count});
        pinchShot_ = true;
        pinchAt_ = -1.f;
        pogoAt_ = -1.f; // The ball was thrown, not the car.
    }

    void watchPogo(const Frame& f)
    {
        if (pogoAt_ < 0.f) return;
        if (f.velocity.z >= limits::pogoUp && f.velocity.z - pogoFrom_ >= limits::pogoThrow) {
            paidPogo();
            pogoAt_ = -1.f;
        } else if (at_ - pogoAt_ > limits::pogoWindow || f.position.z < 100.f) pogoAt_ = -1.f;
    }

    void paidPogo()
    {
        ++pogos_;
        add({.kind = Kind::pogo, .points = points::repeated(points::pogo, pogos_), .count = pogos_});
    }

    void watchBounce(const Frame& f, bool wheelsDown)
    {
        // Landed on the wheels, or it was a second jump that lifted the car.
        if (wheelsDown || (f.doubleJumped && !last_.doubleJumped)) { fellAt_ = roseAt_ = -1.f; return; }
        if (f.position.z < limits::bounceHeight && air_ > limits::airborne && last_.velocity.z < -limits::bounceFall) fellAt_ = at_;
        if (fellAt_ >= 0.f && at_ - fellAt_ > limits::bounceWindow) fellAt_ = -1.f;
        if (fellAt_ >= 0.f && f.velocity.z >= limits::bounceUp) { roseAt_ = at_; fellAt_ = -1.f; }
        if (roseAt_ >= 0.f && at_ - roseAt_ >= limits::bounceClear) { paidPogo(); roseAt_ = -1.f; }
    }

    static bool inTheOpen(Vec p)
    {
        return p.z > 200.f && p.z < 1850.f && std::abs(p.x) < 3900.f && std::abs(p.y) < 4920.f && std::abs(p.x) + std::abs(p.y) < 7850.f;
    }

    void add(Award award)
    {
        if (award.points <= 0) return;
        if (!award.line) award.line = ++lines_;
        total_ += award.points;
        awards_.push_back(award);
    }

    void watchFlip(const Frame& f, float dt)
    {
        // One flip's flag can blink. Nothing gives a second flip this soon without a reset or a landing, which forget the first.
        if (f.dodging && !last_.dodging && !(flip_ && at_ - flip_->at < .4f)) {
            Flip flip;
            flip.at = at_;
            flip.forward = f.dodgeForward; flip.side = f.dodgeSide;
            if (std::abs(flip.forward) + std::abs(flip.side) < .1f) {
                flip.forward = -f.pitch;
                flip.side = std::clamp(f.yaw + f.roll, -1.f, 1.f);
            }
            // A stall is read from the controls, as the game does it: air roll one way, the stick the other, so they
            // cancel. The dodge axes above still carry the stick then, and would call it a side flip.
            const auto stalls = [](const Frame& in) {
                return std::abs(in.roll) > .5f && in.yaw * in.roll < 0.f && std::abs(in.yaw + in.roll) < .35f && std::abs(in.pitch) < .35f;
            };
            flip.stall = stalls(last_) || stalls(f); // The press was taken in the step before the flip shows.
            if (const float size = std::hypot(flip.forward, flip.side); size > .1f && !flip.stall) { flip.forward /= size; flip.side /= size; }
            flip.nose = last_.forward; flip.up = last_.up; flip.right = last_.right;
            flip.stuck = onBall_ && at_ - since_.at < .25f;
            flip.source = source_;
            flip.turned = std::abs(since_.turned); flip.inward = since_.inward; flip.outward = since_.outward;
            // A touch in the last moment belongs to this flip, unless it is the reset itself.
            if (contactStart_ > since_.at + limits::newContact && at_ - contactStart_ <= limits::preTouch) flip.touchAt = contactStart_;
            source_ = Source::jump; // The flip is spent.
            since_.flipUsed = true;
            (flip.stall ? since_.stall : since_.flip) = flip;
            flip_ = flip;
            // The flip's own hit is a new touch even if the ball was still on the car.
            contactAt_ = -1.f;
        }
        if (!flip_ || flip_->stall || at_ - flip_->at > .5f) return;
        auto& flip = *since_.flip;
        if (std::abs(flip.forward) > .3f && f.pitch * (flip.forward > 0.f ? 1.f : -1.f) > .5f) flip.cancel += dt;
        if (std::abs(f.roll) > .3f) flip.roll += dt;
        if (std::abs(f.yaw) > .3f) flip.yaw += dt;
    }

    void spin(const Frame& f, float dt)
    {
        const float rate = f.rollRate();
        // A side flip rolls the car too, and that is not air roll. A stall has no turn of its own.
        const bool flipping = f.dodging && !(flip_ && flip_->stall);
        if (!flipping) {
            if (since_.turned * rate < 0.f && std::abs(rate) > .6f) since_.turned = 0.f;
            since_.turned += rate * dt;
            if (std::abs(f.roll) > .3f && std::abs(f.yaw) > .3f) (f.roll * f.yaw > 0.f ? since_.inward : since_.outward) += std::abs(rate) * dt;
        }
        if (f.up.z < -.6f && std::abs(f.forward.z) < .5f) since_.flat += std::abs(lab::dot(f.spin, f.up)) * dt;

        if (flipping || std::abs(rate) < .8f) return;
        if (rolled_ * rate < 0.f) { rolled_ = 0.f; rollLine_ = 0; streak_ = 0; } // Turned back the other way.
        rolled_ += rate * dt;
        while (std::abs(rolled_) >= lab_pi) {
            rolled_ -= std::copysign(lab_pi, rolled_);
            if (halfTurns_ >= mostHalfTurns) continue;
            ++halfTurns_;
            if (!rollLine_) rollLine_ = ++lines_;
            add({.kind = Kind::airRoll, .points = points::halfTurn, .count = ++streak_, .line = rollLine_});
        }
    }

    void contact(const Frame& f)
    {
        settleTouch();
        unhit_.clear(); // The ball was hit again, so the resets before this stand.
        contactStart_ = at_;
        if (!grounded_ && air_ > limits::airborne && onFloorBall(f) && last_.velocity.z < -limits::pogoFall) {
            pogoAt_ = at_;
            pogoFrom_ = last_.velocity.z;
        }
        halfTurns_ = streak_ = rollLine_ = 0;
        rolled_ = 0.f;
        boardReady_ = true;
        const bool inFlip = flip_ && !flip_->stall && at_ - flip_->at < .55f && since_.flip;
        if (inFlip && since_.flip->touchAt < 0.f && at_ - since_.flip->at <= .06f) since_.flip->touchAt = at_;
        if (inFlip && since_.flip->source != Source::jump) { popHit_ = at_; popBefore_ = last_.ballVelocity.z; }
        // A goal off this hit is a ceiling shot. Any later hit of another kind takes that away.
        ceilingShot_ = inFlip && since_.flip->source == Source::ceiling ? ceilingPays_ : 0;
        // A musty off a dribble meets the ball barely off the floor.
        const bool mustyStart = inFlip && since_.flip->forward < -.7f && since_.flip->up.z <= limits::mustyRoof;
        airContact_ = !grounded_ && air_ > .08f && f.ball.z > (mustyStart ? ballRadius + 25.f : 190.f);
        tapped_ = boarded_ && airContact_;
        if (!airContact_) return;
        // Held back for a moment: this can be the start of a reset, which pays on its own.
        pending_ = Pending{at_, inFlip ? std::max(at_ + .14f, flip_->at + .5f) : at_ + .14f, inFlip,
                           lab::dot(f.up, f.ball - f.position) <= 0.f};
    }

    void settleTouch()
    {
        if (!pending_) return;
        const auto touch = *pending_;
        pending_.reset();
        if (touch.inFlip && since_.flip && touch.at - since_.flip->at < .55f) {
            auto& flip = *since_.flip;
            if (flip.flicked) return; // Meeting the ball again in the same flip is part of that flick.
            // A backflip into the ball from a level car is only a hit.
            const bool back = flip.forward < -.7f && flip.up.z <= limits::mustyRoof
                && std::abs(flip.nose.z) >= limits::mustyNose && !touch.underWheels;
            if (flip.source != Source::jump) { // Off a reset, whether the ball or the ceiling gave it.
                flip.flicked = true;
                if (back) add({.kind = Kind::resetMusty, .points = points::repeated(points::resetMusty, ++resetMusties_), .count = resetMusties_});
                else add({.kind = Kind::flick, .points = points::repeated(points::flick, ++flicks_), .count = flicks_});
                return;
            }
            if (back) {
                flip.flicked = true;
                add({.kind = Kind::musty, .points = points::repeated(points::musty, ++musties_), .count = musties_});
                return;
            }
        }
        ++touches_;
        add({.kind = Kind::airTouch, .points = points::touch(touches_), .count = touches_});
    }

    void reset(const Frame& f)
    {
        const Reset kind = name(f, poppedAt_ >= 0.f && at_ - poppedAt_ > limits::popLead);
        if (pending_) {
            // The hit that gave the reset is not a touch of its own. An earlier light one is.
            if (at_ - pending_->at > .1f) { pending_->inFlip = false; settleTouch(); }
            else pending_.reset();
        }
        ceilingShot_ = 0; // Another reset, so the ceiling's flip was not what scored.
        popHit_ = poppedAt_ = -1.f;
        ++resets_;
        const int extra = kind == Reset::plain ? 0 : kind == Reset::maktuf360 ? points::spinning : points::named;
        add({.kind = Kind::reset, .reset = kind, .points = points::reset(resets_) + extra, .count = resets_});
        // Meeting the ball again for this one settles the ones before it: only the newest can still be taken back.
        unhit_.assign(1, awards_.size() - 1);
        halfTurns_ = streak_ = rollLine_ = 0;
        rolled_ = 0.f;
        since_ = {};
        since_.at = at_;
        since_.first = false;
        source_ = Source::reset;
        flip_.reset();
        contactAt_ = contactStart_ = at_;
    }

    // The most telling sign first. A reset that fits nothing is a plain flip reset.
    Reset name(const Frame& f, bool popped) const
    {
        // Nose up is an Arsenal however the car got there. Only a Maktuf is the bigger thing to have done. Catching
        // a ball popped up off the last reset says more than whatever flip did the popping.
        const Reset move = moveName();
        if (move == Reset::maktuf || move == Reset::maktuf360) return move;
        return f.forward.z >= limits::noseUp ? Reset::arsenal : popped ? Reset::pop : move;
    }

    Reset moveName() const
    {
        const bool intoIt = since_.flip && at_ - since_.flip->at <= limits::flipIntoReset && at_ - since_.flip->at >= limits::flipLead
            && (!since_.stall || since_.stall->at < since_.flip->at);
        if (since_.flip && since_.flip->stuck && at_ - since_.flip->at < .3f && since_.apart <= 0.f) return Reset::waveDash;
        if (intoIt) {
            const auto& flip = *since_.flip;
            const bool cancelled = flip.cancel >= limits::cancelHeld;
            const bool straight = std::abs(flip.side) < .35f;
            if (std::abs(flip.forward) < .35f) return Reset::plain; // Off a side flip it is only a flip reset.
            if (flip.forward < 0.f) {
                if (!cancelled) return Reset::muirie;
                // Both cancel a backflip. A Maktuf starts with the car on its side and twists it flat again.
                const bool onSide = std::abs(flip.right.z) > .42f;
                const bool twisted = flip.roll >= limits::twist || flip.yaw >= limits::twist || !straight;
                if (twisted && flip.turned >= limits::fullTurn) return Reset::maktuf360;
                return onSide && twisted ? Reset::maktuf : Reset::muirieCancel;
            }
            const float touchToWheels = flip.touchAt < 0.f ? 0.f : at_ - flip.touchAt;
            if (touchToWheels > .12f) return Reset::tko;
            if (cancelled && flip.inward >= limits::fullTurn * .75f && flip.inward > flip.outward * 2.f) return Reset::jakze;
            return cancelled || !straight ? Reset::rapid : Reset::frontFlip;
        }
        if (since_.stall && at_ - since_.stall->at <= limits::stallIntoReset) {
            if (since_.flat >= limits::flatSpin) return Reset::heli;
            return since_.stall->outward >= limits::fullTurn && since_.stall->outward > since_.stall->inward * 2.f ? Reset::novice : Reset::stall;
        }
        return Reset::plain;
    }

    void ball(const Frame& f)
    {
        if (f.ball.z < ballRadius + 12.f) { boarded_ = tapped_ = false; }
        // The wall around the goal the player is shooting at.
        const bool offBoard = last_.ballVelocity.y > 60.f && f.ballVelocity.y < 0.f && f.ball.y > 4900.f && f.ball.z > 250.f;
        if (offBoard && boardReady_) {
            boardReady_ = tapped_ = false;
            boarded_ = true;
            settleTouch();
            add({.kind = Kind::backboard, .points = points::repeated(points::backboard, boards_ + 1), .count = ++boards_});
        }
        // The crossbar and posts can turn the ball without sending it back. That is off the frame all the same.
        const bool offFrame = !f.touching && f.ball.y > 4900.f && f.ball.y < goalPlane + 20.f && f.ball.z > 250.f
            && lab::length(f.ballVelocity - last_.ballVelocity) > 250.f;
        if (offFrame && boardReady_) boarded_ = true;
        const float line = goalPlane + 20.f;
        if (last_.ball.y < goalPlane && f.ball.y >= goalPlane) {
            const float part = (goalPlane - last_.ball.y) / std::max(1.f, f.ball.y - last_.ball.y);
            crossed_ = last_.ball + (f.ball - last_.ball) * part;
            crossedSpeed_ = lab::length(last_.ballVelocity);
        }
        if (f.ball.y > line + ballRadius * .9f && std::abs(f.ball.x) < goalHalfWidth && f.ball.z < goalHeight) finish(f);
    }

    // A flip reset is only worth something if the ball is hit again after it.
    void forfeit()
    {
        for (const auto at : unhit_) {
            auto& award = awards_[at];
            award.lost = true;
            total_ -= award.points;
            --resets_;
            lost_.push_back(at);
        }
        unhit_.clear();
    }

    void finish(const Frame& f)
    {
        scored_ = true;
        if (!everTouched_) return;
        settleTouch();
        forfeit();
        if (ceilingShot_) add({.kind = Kind::ceilingShot, .points = ceilingShot_});
        const float speed = crossed_ ? crossedSpeed_ : lab::length(f.ballVelocity);
        if (tapped_) add({.kind = Kind::doubleTap, .points = points::doubleTap});
        const int tenths = static_cast<int>(flight_ * 10.f + .01f);
        add({.kind = Kind::airTime, .points = points::airTime(tenths), .detail = tenths});
        add({.kind = Kind::goal, .points = points::shot(speed), .detail = points::kmh(speed)});
        if (struck_) add({.kind = Kind::target, .points = points::target});
    }

    static constexpr float lab_pi = 3.14159265f;
    Vec target_;
    std::vector<Award> awards_;
    std::vector<std::size_t> unhit_, lost_; // Flip resets waiting for the next hit, and those that never got one.
    Frame last_{};
    Since since_{};
    std::optional<Flip> flip_;
    std::optional<Pending> pending_;
    std::optional<Vec> crossed_, struck_;
    float at_ = 0.f, air_ = 0.f, flight_ = 0.f, contactAt_ = -1.f, contactStart_ = -1.f, rolled_ = 0.f, crossedSpeed_ = 0.f;
    float pogoAt_ = -1.f, pogoFrom_ = 0.f; // A hit down onto a floor ball, until the car is thrown back up or isn't.
    int pogos_ = 0;
    float fellAt_ = -1.f, roseAt_ = -1.f; // A corner of the car coming down on the floor, and being thrown back up.
    float pinchAt_ = -1.f, pinchClosing_ = 0.f; // A squeeze, until the ball has left fast enough or hasn't.
    Vec pinchBefore_{};
    Kind pinchOn_ = Kind::groundPinch;
    int groundPinches_ = 0, ceilingPinches_ = 0;
    bool pinchShot_ = false;
    float popHit_ = -1.f, popBefore_ = 0.f, poppedAt_ = -1.f; // The flip hit off a reset, and whether it sent the ball up.
    int total_ = 0, lines_ = 0, rollLine_ = 0, halfTurns_ = 0, streak_ = 0;
    int touches_ = 0, resets_ = 0, boards_ = 0, flicks_ = 0, musties_ = 0, resetMusties_ = 0;
    int ceilingPays_ = 0, ceilingShot_ = 0; // What the last ceiling reset paid, and the same again if its flip scores.
    bool offCeiling_ = true;
    Source source_ = Source::jump;
    bool started_ = false, grounded_ = true, onBall_ = false, everTouched_ = false, scored_ = false;
    bool airContact_ = false, boardReady_ = false, boarded_ = false, tapped_ = false;
};

// ---- The goal replay ----

// Where a goal replay has got to in the go it is showing, by where the ball is, so each gain can be shown again as it
// happens.
struct Rerun {
    std::vector<Vec> path;  // The ball at each physics step of the go.
    std::size_t at = 0;
    bool found = false;

    void restart() { at = 0; found = false; }
    // The latest step the ball has reached. Nothing until it has been seen on the path.
    std::optional<std::size_t> follow(Vec ball)
    {
        if (!found) {
            for (std::size_t i = 0; i < path.size() && !found; ++i)
                if (lab::length(path[i] - ball) < 150.f) { at = i; found = true; }
            if (!found) return {};
        }
        // Only ever forward, and no further than a few seconds at once.
        float nearest = 300.f;
        std::size_t best = at;
        for (std::size_t i = at, end = std::min(path.size(), at + 600); i < end; ++i)
            if (const float d = lab::length(path[i] - ball); d < nearest) { nearest = d; best = i; }
        at = best;
        return at;
    }
};

// ---- One go at the setup --------------------------------------------------------------

enum class End : std::uint8_t { none, goal, missed };

// When a go is over, and whether its goal was one without a bounce. Once the player has the ball in the air, two bounces
// off the floor with no hit between end the go. It may not be left on the floor, and it may not get away from both the
// player and the goal unless a wall or the backboard has had it. A goal pays extra if the ball only ever bounced where
// the player sent it, as in a ground double tap or a pogo.
class Attempt {
public:
    Attempt() = default;
    explicit Attempt(Vec target) : scorer_(target) {}

    static constexpr float groundLimit = .8f;
    static constexpr float rollLimit = 8.f; // Untouched, while it is still being rolled to where the freestyle starts.
    static constexpr float fallSpeed = 250.f;             // Coming down any slower than this is a roll, not a bounce.
    static constexpr float driveSpeed = 200.f, driveGain = 150.f, driveTime = .1f; // A hit that sends the ball down.
    static constexpr float lostFromCar = 2500.f, lostFromGoal = 2500.f;
    static constexpr float flyingSpeed = 1000.f; // A pinched ball still this fast towards the goal has not been left.

    End step(const Frame& f, float dt)
    {
        if (end_ != End::none) return end_;
        scorer_.step(f, dt);
        watchHit(f, dt);
        if (scorer_.scored()) {
            if (!scorer_.touched()) return end_ = End::missed;
            if (!bounced_ && !hopped_) scorer_.rewardNoBounce();
            return end_ = End::goal;
        }
        const bool down = f.ball.z < ballRadius + 12.f;
        // A pinch on its way to the goal is a shot, however it skids or skips on the way.
        const bool flying = scorer_.pinchShot() && f.ballVelocity.y > 0.f && lab::length(f.ballVelocity) > flyingSpeed;
        // A ball rolled up to the wall has not been dropped. The rules tighten once the car is up there with it.
        inPlay_ |= f.touching && !down && (f.position.z > 300.f || (!f.grounded && f.position.z > 150.f));
        if (lost(f, down) && !flying) return end_ = End::missed;
        ground_ = down && !f.touching && !flying ? ground_ + dt : 0.f;
        if (ground_ > (inPlay_ ? groundLimit : rollLimit)) end_ = End::missed;
        return end_;
    }

    // The game's own word that it went in, given before the ball was seen far enough behind the line.
    End scoredBy(Frame f)
    {
        const float short_ = goalPlane + 20.f + ballRadius * .9f + 1.f - f.ball.y;
        if (short_ > 0.f) {
            const float time = f.ballVelocity.y > 1.f ? short_ / f.ballVelocity.y : 0.f;
            f.ball.x = std::clamp(f.ball.x + f.ballVelocity.x * time, -goalHalfWidth + 1.f, goalHalfWidth - 1.f);
            f.ball.z = std::clamp(f.ball.z + f.ballVelocity.z * time, ballRadius, goalHeight - 1.f);
            f.ball.y += short_;
        }
        f.touching = false;
        return step(f, 1.f / 120.f);
    }

    const Scorer& scorer() const { return scorer_; }
    End end() const { return end_; }
    // What the go was worth. Nothing without a goal.
    int score() const { return end_ == End::goal ? scorer_.total() : 0; }
    float onGround() const { return ground_; }

private:
    // Whether the latest hit sent the ball down.
    void watchHit(const Frame& f, float dt)
    {
        if (f.touching) {
            if (sinceHit_ > .05f) { beforeHit_ = falling_; drove_ = false; }
            sinceHit_ = 0.f;
        } else sinceHit_ += dt;
        if (sinceHit_ <= driveTime && f.ballVelocity.z < -driveSpeed && f.ballVelocity.z < beforeHit_ - driveGain) drove_ = true;
    }

    // Both of these start with the player's first hit. The setup's own feed may do as it likes until then.
    bool lost(const Frame& f, bool down)
    {
        const bool bounced = falling_ < -fallSpeed && f.ballVelocity.z > 0.f && f.ball.z < ballRadius + 40.f;
        falling_ = f.ballVelocity.z;
        if (!scorer_.touched() || f.ball.y >= goalPlane) return false; // Over the line, it is going in.
        const bool walled = std::abs(f.ball.x) > 3930.f || std::abs(f.ball.y) > 4950.f || std::abs(f.ball.x) + std::abs(f.ball.y) > 7850.f;
        if (f.touching) {
            bounces_ = 0;
            hopped_ = false; // A hop while it was being rolled into place is forgiven by the next hit.
            walled_ = walled;
            return false;
        }
        walled_ |= walled;
        if (bounced && !(scorer_.pinchShot() && f.ballVelocity.y > 0.f)) {
            // One bounce is paid for by the hit that sent it there.
            if (!std::exchange(drove_, false)) (inPlay_ ? bounced_ : hopped_) = true;
            if (inPlay_ && ++bounces_ >= 2) return true;
        }
        // Heading for the goal's end is never lost: that is a shot, or a ball off to the backboard.
        const Vec mouth{std::clamp(f.ball.x, -goalHalfWidth, goalHalfWidth), goalPlane, std::clamp(f.ball.z, 0.f, goalHeight)};
        return (inPlay_ || !down) && !walled_ && f.ballVelocity.y <= 0.f && lab::length(f.ball - f.position) > lostFromCar
            && lab::length(f.ball - mouth) > lostFromGoal;
    }

    Scorer scorer_;
    float ground_ = 0.f, falling_ = 0.f, beforeHit_ = 0.f, sinceHit_ = 1.f;
    int bounces_ = 0;
    bool inPlay_ = false, walled_ = false, drove_ = false, bounced_ = false, hopped_ = false;
    End end_ = End::none;
};

} // namespace ascend::freestyle
