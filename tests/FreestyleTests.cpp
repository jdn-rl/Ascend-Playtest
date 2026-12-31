#define NOMINMAX // FreestyleTarget.h brings in Windows.
#include "FreestyleRecords.h"
#include "FreestyleScore.h"
#include "FreestyleTarget.h"
#include "FreestyleSetups.h"
#include "MechanicsLabTrack.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

namespace {

using namespace ascend::freestyle;
namespace lab = ascend::lab;

int failures = 0;
void check(bool ok, const std::string& what)
{
    if (ok) return;
    ++failures;
    std::cout << "FAILED: " << what << '\n';
}

constexpr float dt = 1.f / 120.f, pi = 3.14159265f;

std::string told(const Scorer& s)
{
    std::string text;
    for (const auto& a : s.awards()) text += label(a) + " +" + std::to_string(a.points) + ", ";
    return text;
}
int earned(const Scorer& s, Kind kind)
{
    int sum = 0;
    for (const auto& a : s.awards()) sum += a.kind == kind ? a.points : 0;
    return sum;
}
int count(const Scorer& s, Kind kind) { return static_cast<int>(std::ranges::count(s.awards(), kind, &Award::kind)); }
Reset lastReset(const Scorer& s)
{
    Reset found = Reset::plain;
    for (const auto& a : s.awards()) if (a.kind == Kind::reset) found = a.reset;
    return found;
}

// A car in the open air under a ball, told what to do one tick at a time.
struct Stage {
    Attempt attempt;
    Frame f;
    Stage()
    {
        f.position = {0.f, 0.f, 1000.f};
        f.grounded = false;
        f.ball = {0.f, 0.f, 1500.f};
        look({0.f, 1.f, 0.f}, {0.f, 0.f, 1.f});
        run(.3f);
    }
    const Scorer& scorer() const { return attempt.scorer(); }
    void look(Vec forward, Vec up) { f.forward = lab::unit(forward); f.up = lab::unit(up); f.right = lab::cross(f.up, f.forward); }
    End run(float seconds)
    {
        End end = End::none;
        for (int i = 0; i < std::lround(seconds * 120.f); ++i) { end = attempt.step(f, dt); f.touching = false; }
        return end;
    }
    void away() { f.ball = f.position + Vec{0.f, 0.f, 500.f}; f.grounded = false; }
    void touch() { f.ball = f.position + Vec{0.f, 0.f, 150.f}; f.touching = true; run(dt); away(); run(.2f); }
    // Wheels on the ball, whichever way the car is facing.
    void reset()
    {
        f.dodging = false;
        f.ball = f.position - f.up * 120.f;
        f.touching = f.grounded = f.hasFlip = true;
        run(.03f);
        away();
    }
    void flip(float forward, float side) { f.dodging = true; f.hasFlip = false; f.dodgeForward = forward; f.dodgeSide = side; run(dt); }
    void roll(float turns, float direction = 1.f)
    {
        f.spin = f.forward * (-5.5f * direction);
        f.roll = direction;
        run(turns * 2.f * pi / 5.5f + .01f);
        f.spin = {}; f.roll = 0.f;
        run(dt);
    }
    void wheelsUp() { look({0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}); }
};

// A recorded Mechanics Lab run from the real physics, at the physics rate.
Scorer recorded(lab::Drill drill, bool mirrored = false)
{
    Scorer scorer;
    for (float t = 0.f; t < lab::demo::duration(drill); t += dt) {
        const auto pose = lab::demo::sampleRun(drill, t, true, mirrored);
        Frame f;
        f.position = pose.position; f.velocity = pose.velocity; f.spin = pose.spin;
        f.forward = lab::demo::rotate(pose.rotation, {1.f, 0.f, 0.f});
        f.right = lab::demo::rotate(pose.rotation, {0.f, 1.f, 0.f});
        f.up = lab::demo::rotate(pose.rotation, {0.f, 0.f, 1.f});
        f.pitch = -pose.stickY; f.yaw = pose.stickX; f.roll = static_cast<float>(pose.roll);
        f.jump = pose.jump; f.boost = pose.boost;
        f.grounded = pose.grounded; f.dodging = pose.flipping; f.doubleJumped = pose.doubleJumped; f.hasFlip = pose.hasFlip;
        f.touching = pose.touching; f.ball = pose.ball; f.ballVelocity = pose.ballVelocity;
        scorer.step(f, dt);
    }
    return scorer;
}

void checkPoints()
{
    check(points::reset(5) == 700, "a fifth reset is 700");
    for (int n = 1; n < 12; ++n) {
        check(points::reset(n + 1) - points::reset(n) > (n > 1 ? points::reset(n) - points::reset(n - 1) : 0), "each reset adds more than the last");
        check(points::repeated(points::backboard, n + 1) > points::repeated(points::backboard, n), "each backboard is worth more");
        check(points::touch(n + 1) >= points::touch(n), "a touch is never worth less than the one before");
    }
    check(points::touch(1) == 20 && points::touch(3) == 30 && points::touch(50) == 60, "touches go from 20 to 60");
    const auto at = [](float kmh) { return points::shot(kmh / .036f); };
    check(at(0.f) == 50 && at(89.f) == 50 && at(90.f) == 80 && at(100.f) == 80 && at(101.f) == 110 && at(110.f) == 110 && at(111.f) == 140
              && at(120.f) == 140 && at(121.f) == 170 && at(160.f) == 310 && at(216.f) == 800 && at(300.f) == 800,
          "a goal pays by its speed");
    for (std::size_t i = 2; i < points::speedPays.size(); ++i)
        check(points::speedPays[i] - points::speedPays[i - 1] > points::speedPays[i - 1] - points::speedPays[i - 2] - 1,
              "each 10 past 110 is worth a bigger step than the last");
    for (const float along : {0.f, .03f, .3f, .5f, .98f, 1.f}) {
        const auto at = target::place(along);
        check(std::abs(at.x) + target::radius < goalHalfWidth && at.z - target::radius >= goalHeight * .5f && at.z + target::radius < goalHeight,
              "the target is whole and in the top half of the goal");
        // The ball's middle as its front meets the painted face, and the rim that stands out in front of it.
        const float face = goalPlane + target::faceBehindLine - ballRadius;
        const float rim = face + (target::rimFront - target::face) * target::radius;
        check(!target::touches(at, {at.x, face - .5f, at.z}) && target::touches(at, {at.x, face + .5f, at.z}), "its face is where it is drawn");
        const float out = .925f * target::radius;
        check(!target::touches(at, {at.x + out, rim - .5f, at.z}) && target::touches(at, {at.x + out, rim + .5f, at.z}), "and so is its rim");
        const float side = target::middle(at).y, edge = target::radius + ballRadius;
        check(target::touches(at, {at.x + edge - .5f, side, at.z}) && !target::touches(at, {at.x + edge + .5f, side, at.z})
                  && target::touches(at, {at.x, side, at.z - edge + .5f}) && !target::touches(at, {at.x, side, at.z - edge - .5f}),
              "and its edge all round");
        const auto first = target::contact(at, {at.x, goalPlane - 600.f, at.z}, {at.x, goalPlane + 200.f, at.z});
        check(first && std::abs(first->y - face) < 2.5f, "a fast ball is caught where it first touches");
        check(!target::contact(at, {at.x + edge + 5.f, goalPlane - 600.f, at.z}, {at.x + edge + 5.f, goalPlane + 200.f, at.z}),
              "a ball wide of it misses");
    }
    check(target::fallen(0.f) == 0.f && target::fallen(target::fallSeconds * .5f) > 0.f
              && std::abs(target::fallen(target::fallSeconds) - 1.5708f) < .001f && std::abs(target::fallen(9.f) - 1.5708f) < .001f,
          "struck, the target swings from upright to flat and stays");
    for (float age = 0.f; age < 1.f; age += .005f)
        check(target::fallen(age) >= 0.f && target::fallen(age) <= 1.5709f, "and never swings past its stop");
    for (std::size_t i = 0; i < soundFloors.size(); ++i)
        check(soundLevel(soundFloors[i]) == static_cast<int>(i) && (!i || soundLevel(soundFloors[i] - 1) == static_cast<int>(i) - 1),
              "each sound starts at its floor");
    check(soundLevel(points::halfTurn) < soundLevel(points::airTouch) && soundLevel(points::airTouch) < soundLevel(points::backboard)
              && soundLevel(points::backboard) < soundLevel(points::reset(1)) && soundLevel(points::reset(1)) < soundLevel(points::reset(2))
              && soundLevel(points::reset(2)) < soundLevel(points::reset(3)) && soundLevel(5000) == 7,
          "a bigger gain sounds higher");
    check(points::target == 100 && std::abs(target::radius / ballRadius - 1.2f) < .001f, "one price, 120% of the ball");
}

void checkTouches()
{
    Stage s;
    for (int i = 0; i < 4; ++i) s.touch();
    check(count(s.scorer(), Kind::airTouch) == 4 && earned(s.scorer(), Kind::airTouch) == 20 + 25 + 30 + 35, "air hits scale: " + told(s.scorer()));
    Stage hold; // The ball sitting on the car is one touch.
    for (int i = 0; i < 60; ++i) { hold.f.ball = hold.f.position + Vec{0.f, 0.f, 150.f}; hold.f.touching = true; hold.run(dt); }
    hold.away(); hold.run(.3f);
    check(count(hold.scorer(), Kind::airTouch) == 1, "a carried ball is one hit");
    Stage floor;
    floor.f.position.z = 17.f; floor.f.grounded = true; floor.run(.1f);
    floor.f.ball = {0.f, 0.f, 150.f}; floor.f.touching = true; floor.run(.3f);
    check(floor.scorer().total() == 0, "a hit from the floor is worth nothing");
}

void checkAirRoll()
{
    Stage s;
    s.roll(.5f);
    check(s.scorer().total() == 10 && label(s.scorer().awards().back()) == "AIR ROLL", "one half turn: " + told(s.scorer()));
    s.roll(1.f);
    check(s.scorer().total() == 30 && label(s.scorer().awards().back()) == "AIR ROLL x3", "three in a row: " + told(s.scorer()));
    check(s.scorer().awards().front().line == s.scorer().awards().back().line, "a streak is one popup");
    s.roll(4.f);
    check(earned(s.scorer(), Kind::airRoll) == 60, "stops after three full turns");
    s.touch();
    s.roll(4.f);
    check(earned(s.scorer(), Kind::airRoll) == 120, "and starts again after a hit");
    check(s.scorer().awards().front().line != s.scorer().awards().back().line, "with a new popup");
    Stage back;
    back.roll(.9f); back.roll(.45f, -1.f);
    check(earned(back.scorer(), Kind::airRoll) == 10, "two part turns either way are not a half turn: " + told(back.scorer()));
    Stage flip;
    flip.flip(0.f, 1.f); flip.f.spin = flip.f.forward * -5.5f; flip.run(.6f);
    check(flip.scorer().total() == 0, "a side flip is not air roll");
}

void checkResets()
{
    Stage s;
    s.wheelsUp();
    s.reset();
    check(s.scorer().total() == 100 && lastReset(s.scorer()) == Reset::plain, "a flip reset is 100, without the hit on top: " + told(s.scorer()));
    s.run(.05f);
    s.reset();
    check(s.scorer().resets() == 1, "rocking on the ball is the same reset");
    s.run(.3f);
    s.reset();
    check(s.scorer().resets() == 2 && s.scorer().total() == 320, "a second one after leaving the ball: " + told(s.scorer()));
    s.run(.3f); s.reset(); s.run(.3f); s.reset();
    check(s.scorer().total() == 100 + 220 + 360 + 520, "third and fourth");

    // A reset is only worth something if the ball is hit after it.
    const auto land = [](Stage& go) { go.f.grounded = true; go.f.position.z = 17.f; go.run(.2f); };
    Stage wasted;
    wasted.wheelsUp(); wasted.reset(); wasted.run(.3f); wasted.look({0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}); land(wasted);
    check(wasted.scorer().total() == 0 && wasted.scorer().resets() == 0 && wasted.scorer().lost().size() == 1,
          "a reset with no hit after it is taken back: " + told(wasted.scorer()));
    Stage twice; // Only the newest reset is taken back; reaching it was the hit the one before needed.
    twice.wheelsUp(); twice.reset(); twice.run(.3f); twice.reset(); twice.run(.3f);
    twice.look({0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}); land(twice);
    check(twice.scorer().resets() == 1 && twice.scorer().total() == 100 && twice.scorer().lost().size() == 1,
          "only the last reset is taken back: " + told(twice.scorer()));
    Stage used;
    used.wheelsUp(); used.reset(); used.run(.2f); used.touch(); used.look({0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}); land(used);
    check(used.scorer().resets() == 1 && used.scorer().total() >= 100 && used.scorer().lost().empty(),
          "one that is followed by a hit stands: " + told(used.scorer()));

    Stage wall; // Wheels on the side wall with the ball beside the car.
    wall.f.position = {4070.f, 0.f, 800.f};
    wall.look({0.f, 0.f, 1.f}, {-1.f, 0.f, 0.f});
    wall.f.ball = {3920.f, 0.f, 820.f};
    wall.f.grounded = wall.f.hasFlip = true;
    wall.run(.2f);
    check(wall.scorer().resets() == 0, "a wall is not a reset");
    Stage nose; // The nose or roof on the ball gives nothing back.
    nose.f.hasFlip = false;
    nose.touch();
    check(nose.scorer().resets() == 0, "a hit without the wheels is not a reset");

    // The ceiling gives a reset like the ball does: it pays as one and starts the chain.
    Stage roof;
    roof.f.position.z = 2020.f; roof.wheelsUp(); roof.f.grounded = true; roof.f.ball = {0.f, 0.f, 1000.f};
    roof.run(.2f);
    check(roof.scorer().total() == points::reset(1) && roof.scorer().resets() == 1
              && label(roof.scorer().awards().back()) == "CEILING RESET", "the ceiling is a first reset: " + told(roof.scorer()));
    roof.f.grounded = false; roof.run(.1f); roof.f.grounded = true; roof.run(.1f);
    check(roof.scorer().resets() == 1, "a wheel lifting off it is not another: " + told(roof.scorer()));
    roof.f.grounded = false; roof.f.position.z = 1700.f; roof.run(.3f);
    roof.f.position.z = 2020.f; roof.f.grounded = true; roof.run(.1f);
    check(roof.scorer().total() == points::reset(1) + points::reset(2), "and the second time as a second: " + told(roof.scorer()));

    // A ceiling shot is paid with the goal, and only when the flip kept off the ceiling is what sent the ball in.
    for (const bool again : {false, true}) {
        Stage shot;
        shot.f.position.z = 2020.f; shot.wheelsUp(); shot.f.grounded = true; shot.f.ball = {0.f, 0.f, 1000.f}; shot.run(.2f);
        shot.f.grounded = false; shot.f.position.z = 1500.f; shot.away(); shot.run(.3f);
        shot.flip(-1.f, 0.f);
        shot.f.ball = shot.f.position + Vec{0.f, 0.f, 150.f}; shot.f.touching = true; shot.run(dt);
        shot.away(); shot.run(.6f);
        check(count(shot.scorer(), Kind::ceilingShot) == 0 && count(shot.scorer(), Kind::flick) == 1,
              "nothing for the ceiling shot before it scores: " + told(shot.scorer()));
        if (again) { shot.reset(); shot.run(.6f); shot.touch(); }
        shot.f.ball = {0.f, 5000.f, 300.f}; shot.f.ballVelocity = {0.f, 2000.f, 0.f}; shot.run(dt);
        shot.f.ball.y = 5300.f; shot.run(dt);
        check(shot.scorer().scored() && count(shot.scorer(), Kind::ceilingShot) == (again ? 0 : 1)
                  && earned(shot.scorer(), Kind::ceilingShot) == (again ? 0 : points::reset(1)),
              "a ceiling shot only off the ceiling's own flip: " + told(shot.scorer()));
    }
}

// Each named reset by its own signs. tests/sim/ResetRuns.cpp checks the same names against thousands of real flights.
void checkNames()
{
    const auto named = [](Reset want, auto&& fly) {
        Stage s;
        fly(s);
        s.reset();
        const int extra = want == Reset::plain ? 0 : want == Reset::maktuf360 ? points::spinning : points::named;
        check(lastReset(s.scorer()) == want && earned(s.scorer(), Kind::reset) == points::reset(1) + extra,
              std::string(resetNames[static_cast<std::size_t>(want)]) + ", got: " + told(s.scorer()));
    };
    const auto cancel = [](Stage& s, float pitch, float roll, float yaw) {
        s.f.pitch = pitch; s.f.roll = roll; s.f.yaw = yaw;
        s.run(.2f);
        s.f.pitch = s.f.roll = s.f.yaw = 0.f;
        s.wheelsUp();
        s.run(.1f);
    };
    const auto onSide = [](Stage& s) { s.look({0.f, .8f, .6f}, {1.f, 0.f, 0.f}); s.run(dt); };
    named(Reset::plain, [](Stage& s) { s.wheelsUp(); });
    named(Reset::arsenal, [](Stage& s) { s.look({0.f, .5f, .85f}, {0.f, .85f, -.5f}); });
    named(Reset::arsenal, [](Stage& s) { s.f.velocity.z = -400.f; s.look({0.f, .65f, .76f}, {0.f, .76f, -.65f}); }); // Falling counts too.
    named(Reset::arsenal, [](Stage& s) { s.flip(1.f, 0.f); s.run(.3f); s.look({0.f, .5f, .85f}, {0.f, .85f, -.5f}); });
    named(Reset::maktuf, [&](Stage& s) { onSide(s); s.flip(-.8f, .6f); cancel(s, -1.f, 1.f, 0.f); s.look({0.f, .5f, .85f}, {0.f, .85f, -.5f}); });
    named(Reset::plain, [](Stage& s) { s.look({0.f, .82f, .57f}, {0.f, .57f, -.82f}); });
    named(Reset::frontFlip, [&](Stage& s) { s.flip(1.f, 0.f); s.run(.3f); s.wheelsUp(); });
    named(Reset::rapid, [&](Stage& s) { s.flip(1.f, 0.f); cancel(s, 1.f, 0.f, 0.f); });
    named(Reset::rapid, [&](Stage& s) { s.flip(.7f, .7f); cancel(s, 1.f, 1.f, 0.f); });
    named(Reset::tko, [&](Stage& s) {
        s.f.ball = s.f.position + Vec{0.f, 0.f, 150.f}; s.f.touching = true; s.run(.03f); s.away();
        s.flip(.7f, .7f); cancel(s, 1.f, 1.f, 0.f);
    });
    named(Reset::plain, [&](Stage& s) { s.flip(0.f, 1.f); s.run(.3f); s.wheelsUp(); }); // A side flip is nothing special.
    named(Reset::muirie, [&](Stage& s) { s.wheelsUp(); s.run(dt); s.flip(-1.f, 0.f); s.run(.3f); });
    named(Reset::muirieCancel, [&](Stage& s) { s.look({0.f, .5f, .85f}, {0.f, .85f, -.5f}); s.run(dt); s.flip(-1.f, 0.f); cancel(s, -1.f, 0.f, 0.f); });
    named(Reset::maktuf, [&](Stage& s) { onSide(s); s.flip(-.8f, .6f); cancel(s, -1.f, 1.f, 0.f); });
    named(Reset::stall, [](Stage& s) { s.f.roll = 1.f; s.f.yaw = -1.f; s.flip(0.f, 0.f); s.run(.3f); s.f.roll = s.f.yaw = 0.f; s.wheelsUp(); });
    // The game's dodge axes can carry the stick alone, as if it were a side flip.
    named(Reset::stall, [](Stage& s) { s.f.roll = 1.f; s.f.yaw = -1.f; s.run(dt); s.flip(0.f, -1.f); s.run(.3f); s.f.roll = s.f.yaw = 0.f; s.wheelsUp(); });
    {
        Stage s; // The 360 also pays for the air roll on the way.
        s.look({0.f, .8f, .6f}, {1.f, 0.f, 0.f});
        s.roll(1.f);
        s.flip(-.8f, .6f); cancel(s, -1.f, -1.f, 0.f); s.reset();
        check(lastReset(s.scorer()) == Reset::maktuf360 && earned(s.scorer(), Kind::reset) == 180, "360 maktuf: " + told(s.scorer()));
    }
    {
        Stage s; // Flipping off the ball while the wheels are still on it.
        s.wheelsUp();
        s.f.ball = s.f.position - s.f.up * 120.f; s.f.grounded = s.f.hasFlip = true; s.run(.05f);
        s.f.grounded = false; s.f.touching = true; s.flip(0.f, 1.f); s.f.touching = true; s.run(.05f);
        s.f.dodging = false; s.f.grounded = s.f.hasFlip = true; s.f.touching = true; s.run(.05f);
        check(s.scorer().resets() == 2 && lastReset(s.scorer()) == Reset::waveDash, "wave dash: " + told(s.scorer()));
    }
    {
        Stage s; // The flip button in the last moment is not what turned the car over.
        s.wheelsUp(); s.flip(-1.f, 0.f); s.reset();
        check(lastReset(s.scorer()) == Reset::plain, "too late to be a Muirie: " + told(s.scorer()));
    }
}

// Down onto a ball on the floor and thrown back up off it.
void checkPogo()
{
    // Falls onto the ball and leaves at `after`, with the wheels on it or not.
    const auto land = [](Stage& s, float after, bool wheels) {
        s.f.grounded = false; s.f.position = {0.f, 0.f, 600.f}; s.f.ball = {0.f, 0.f, 93.f}; s.run(.3f);
        s.f.position.z = 200.f; s.f.velocity = {0.f, 0.f, -700.f}; s.run(dt);
        s.f.velocity.z = after; s.f.touching = true; s.f.grounded = wheels; s.run(.05f);
        s.f.grounded = false; s.f.position.z = 600.f; s.f.ball.z = 400.f; s.run(.3f);
        s.f.velocity = {};
    };
    for (const bool wheels : {false, true}) {
        Stage s;
        land(s, 400.f, wheels);
        check(earned(s.scorer(), Kind::pogo) == 100 && label(s.scorer().awards().back()) == "POGO", "a pogo: " + told(s.scorer()));
        land(s, 400.f, wheels);
        check(earned(s.scorer(), Kind::pogo) == 250 && label(s.scorer().awards().back()) == "POGO x2", "and again: " + told(s.scorer()));
    }
    Stage through;
    land(through, -500.f, false);
    check(count(through.scorer(), Kind::pogo) == 0, "a hit that doesn't throw the car back up: " + told(through.scorer()));
    Stage driven;
    driven.f.grounded = true; driven.f.position = {0.f, 0.f, 17.f}; driven.f.ball = {0.f, 100.f, 93.f}; driven.run(.3f);
    driven.f.velocity.z = 300.f; driven.f.touching = true; driven.run(.3f);
    check(count(driven.scorer(), Kind::pogo) == 0, "not off a ball met from the floor");

    // A corner on the floor, with the ball nowhere near. `after` is what it leaves with.
    const auto corner = [](Stage& s, float after, bool wheels, bool jumped) {
        s.f.grounded = false; s.f.doubleJumped = false; s.f.position = {0.f, 0.f, 600.f}; s.f.ball = {0.f, 1500.f, 900.f};
        s.f.velocity = {0.f, 0.f, -600.f}; s.run(.3f);
        s.f.position.z = 80.f; s.run(dt);
        s.f.velocity.z = after; s.f.grounded = wheels; s.f.doubleJumped = jumped; s.run(.15f);
        s.f.grounded = false; s.f.position.z = 300.f; s.f.velocity = {}; s.run(.3f);
    };
    Stage floor;
    corner(floor, 200.f, false, false);
    check(earned(floor.scorer(), Kind::pogo) == 100 && !floor.scorer().touched(), "a corner bounce is a pogo: " + told(floor.scorer()));
    corner(floor, 90.f, false, false);
    check(earned(floor.scorer(), Kind::pogo) == 250, "and a small one again: " + told(floor.scorer()));
    Stage wheels, jump, thud;
    corner(wheels, 200.f, true, false);
    corner(jump, 200.f, false, true);
    corner(thud, 20.f, false, false);
    check(count(wheels.scorer(), Kind::pogo) == 0, "not a landing on the wheels: " + told(wheels.scorer()));
    check(count(jump.scorer(), Kind::pogo) == 0, "not a second jump: " + told(jump.scorer()));
    check(count(thud.scorer(), Kind::pogo) == 0, "not a car that stays down: " + told(thud.scorer()));
}

// The ball squeezed against the floor or the ceiling.
void checkPinch()
{
    // The car at `car` closing at `speed` on a ball by the floor or ceiling, which leaves along it at `after`.
    const auto hit = [](Stage& s, float ball, float car, float speed, float after) {
        const float out = ball < 1000.f ? -1.f : 1.f; // Towards the surface.
        s.f.grounded = false; s.f.position = {0.f, -150.f, car}; s.f.velocity = {0.f, speed * .8f, out * speed * .6f};
        s.f.ball = {0.f, 0.f, ball}; s.f.ballVelocity = {}; s.run(.3f);
        s.f.ballVelocity = {0.f, after, 0.f}; s.f.touching = true; s.run(dt);
        s.f.position = {0.f, -900.f, 900.f}; s.f.velocity = {}; s.f.ball.y = 300.f; s.run(.3f);
    };
    Stage floor;
    hit(floor, 93.f, 190.f, 1800.f, 3800.f);
    check(earned(floor.scorer(), Kind::groundPinch) == 150 && label(floor.scorer().awards().back()) == "GROUND PINCH", "a ground pinch: " + told(floor.scorer()));
    hit(floor, 93.f, 190.f, 1800.f, 3800.f);
    check(earned(floor.scorer(), Kind::groundPinch) == 375 && label(floor.scorer().awards().back()) == "GROUND PINCH x2", "and again: " + told(floor.scorer()));
    Stage slow; // Not fast in itself, but far faster than the car came in.
    hit(slow, 93.f, 200.f, 1000.f, 2600.f);
    check(count(slow.scorer(), Kind::groundPinch) == 1, "a squeeze from a slow car: " + told(slow.scorer()));
    Stage roof;
    hit(roof, 1950.f, 1850.f, 1800.f, 3800.f);
    check(earned(roof.scorer(), Kind::ceilingPinch) == 150 && count(roof.scorer(), Kind::groundPinch) == 0, "a ceiling pinch: " + told(roof.scorer()));
    const auto none = [](const Scorer& s) { return count(s, Kind::groundPinch) + count(s, Kind::ceilingPinch) == 0; };
    Stage power;
    hit(power, 93.f, 190.f, 2300.f, 3200.f);
    check(none(power.scorer()), "a hard hit is not a pinch: " + told(power.scorer()));
    Stage level;
    hit(level, 93.f, 100.f, 1800.f, 3800.f);
    check(none(level.scorer()), "nor one from beside the ball: " + told(level.scorer()));
    Stage open;
    hit(open, 700.f, 800.f, 1800.f, 3800.f);
    check(none(open.scorer()), "nor one out in the open: " + told(open.scorer()));

    // Pinched along the floor from far out, it skids and skips into the goal.
    Stage distant;
    distant.f.grounded = false; distant.f.position = {0.f, 0.f, 500.f}; distant.f.ball = {0.f, 100.f, 550.f}; distant.run(.3f);
    distant.f.touching = true; distant.run(dt); // The car is up with the ball, so it may not be left on the floor after this.
    distant.f.position = {0.f, -150.f, 190.f}; distant.f.velocity = {0.f, 1400.f, -1100.f};
    distant.f.ball = {0.f, 0.f, 93.f}; distant.run(.1f);
    distant.f.ballVelocity = {0.f, 3600.f, 0.f}; distant.f.touching = true; distant.run(dt);
    distant.away(); distant.f.ballVelocity = {0.f, 3600.f, 0.f};
    for (float y = 0.f; y < 5260.f && distant.attempt.end() == End::none; y += 3600.f * dt) { distant.f.ball = {0.f, y, 93.f}; distant.run(dt); }
    check(distant.attempt.end() == End::goal && count(distant.scorer(), Kind::groundPinch) == 1, "a long pinch goal counts: " + told(distant.scorer()));
}

// A reset's flip knocks the ball up and another reset catches it.
void checkPop()
{
    // A reset, then its flip into the ball, which leaves it going `after` up or down.
    const auto pop = [](Stage& s, float after) {
        s.wheelsUp(); s.reset(); s.run(.2f);
        s.f.ballVelocity = {0.f, 0.f, -60.f};
        s.flip(1.f, 0.f);
        s.f.ball = s.f.position + Vec{0.f, 0.f, 150.f}; s.f.ballVelocity = {0.f, 0.f, after}; s.f.touching = true; s.run(dt);
        s.away(); s.run(.3f);
    };
    Stage chained;
    pop(chained, 600.f); chained.reset();
    check(lastReset(chained.scorer()) == Reset::pop && label(chained.scorer().awards().back()) == "POP RESET"
              && chained.scorer().awards().back().points == points::reset(2) + points::named,
          "a pop reset: " + told(chained.scorer()));
    chained.run(.3f); chained.reset();
    check(chained.scorer().resets() == 3 && lastReset(chained.scorer()) == Reset::plain, "one pop names one reset: " + told(chained.scorer()));
    Stage driven;
    pop(driven, -700.f); driven.reset();
    check(lastReset(driven.scorer()) != Reset::pop, "a ball hit down is not popped: " + told(driven.scorer()));
    Stage landed;
    pop(landed, 600.f);
    landed.f.grounded = true; landed.f.position.z = 17.f; landed.run(.2f); landed.f.grounded = false; landed.f.position.z = 1000.f; landed.run(.3f);
    landed.reset();
    check(lastReset(landed.scorer()) != Reset::pop, "landing breaks the chain: " + told(landed.scorer()));
}

// A backflip is only a musty from a car tipped well over, with the ball met away from the wheels.
void checkMusty()
{
    // Flips backward from a posture, meeting the ball `toBall` away.
    const auto backflip = [](Stage& s, Vec nose, Vec roof, Vec toBall) {
        s.look(nose, roof); s.run(dt);
        s.flip(-1.f, 0.f);
        s.f.ball = s.f.position + toBall; s.f.touching = true; s.run(.05f); s.away(); s.run(.7f);
    };
    const Vec ahead{0.f, 1.f, 0.f}, sky{0.f, 0.f, 1.f}, behind{0.f, -1.f, 0.f}, above{0.f, 0.f, 150.f};
    {
        Stage s;
        backflip(s, ahead, sky, above);
        check(count(s.scorer(), Kind::musty) == 0 && count(s.scorer(), Kind::airTouch) == 1, "a backflip from a level car is a hit: " + told(s.scorer()));
    }
    {
        Stage s; // Nose to the sky, the ball on the roof's side.
        backflip(s, sky, behind, {0.f, -150.f, 30.f});
        check(earned(s.scorer(), Kind::musty) == 160, "a musty: " + told(s.scorer()));
    }
    {
        Stage s; // The same flip with the ball under the wheels.
        backflip(s, sky, behind, {0.f, 150.f, 30.f});
        check(count(s.scorer(), Kind::musty) == 0, "not off the wheels: " + told(s.scorer()));
    }
    for (const bool tipped : {false, true}) {
        Stage s;
        s.wheelsUp(); s.reset(); s.run(.2f);
        backflip(s, tipped ? sky : ahead, tipped ? behind : sky, tipped ? Vec{0.f, -150.f, 30.f} : above);
        check(earned(s.scorer(), Kind::resetMusty) == (tipped ? 200 : 0) && earned(s.scorer(), Kind::flick) == (tipped ? 0 : 60)
                  && count(s.scorer(), Kind::airTouch) == 0,
              "a backflip into the ball after a reset: " + told(s.scorer()));
    }
    check(label({.kind = Kind::reset, .reset = Reset::rapid, .count = 2}) == "RAPID RESET"
              && label({.kind = Kind::reset, .reset = Reset::rapid, .count = 3}) == "RAPID RESET x2"
              && label({.kind = Kind::reset, .count = 2}) == "FLIP RESET x2"
              && label({.kind = Kind::reset, .count = 4}) == "FLIP RESET x4",
          "a plain reset counts from the second, a named one a chain later");
    check(label({.kind = Kind::goal, .points = points::slowGoal, .detail = 70}) == "GOAL"
              && label({.kind = Kind::goal, .points = points::goal, .detail = 95}) == "GOAL 95 KM/H",
          "the speed is named only where it pays extra");
    {
        // Dribbling low: nose tipped 45 degrees down, the ball resting on the roof as the backflip starts.
        Stage s;
        const Vec nose{0.f, .7f, -.7f}, roof{0.f, .7f, .7f};
        s.f.position.z = 80.f; s.f.ball = {0.f, 0.f, 170.f}; s.look(nose, roof); s.run(.1f);
        s.flip(-1.f, 0.f);
        s.f.ball = s.f.position + roof * 130.f; s.f.touching = true; s.run(.05f); s.away(); s.run(.7f);
        check(earned(s.scorer(), Kind::musty) == 160, "a musty off a low dribble: " + told(s.scorer()));
    }
    for (const bool afterReset : {false, true}) {
        // The ball met twice in one backflip is one musty, even if the flip's flag blinks between.
        Stage s;
        if (afterReset) { s.wheelsUp(); s.reset(); s.run(.2f); }
        s.look(sky, behind); s.run(dt);
        s.flip(-1.f, 0.f);
        const auto meet = [&] { s.f.ball = s.f.position + Vec{0.f, -150.f, 30.f}; s.f.touching = true; s.run(.05f); s.away(); };
        meet(); s.run(.1f);
        s.f.dodging = false; s.run(dt); s.f.dodging = true; s.run(dt);
        meet(); s.run(.7f);
        check(count(s.scorer(), afterReset ? Kind::resetMusty : Kind::musty) == 1 && count(s.scorer(), Kind::airTouch) == 0,
              "one flip, one musty: " + told(s.scorer()));
    }
}

void checkRerun()
{
    Rerun rerun;
    for (int i = 0; i < 400; ++i) rerun.path.push_back({0.f, i * 20.f, 500.f});
    check(!rerun.follow({0.f, -900.f, 500.f}), "a ball not on the path yet");
    check(rerun.follow({0.f, 10.f, 500.f}) && rerun.follow({0.f, 2000.f, 500.f}) == 100u, "the replay is found where the ball is");
    check(rerun.follow({0.f, 0.f, 500.f}) == 100u && rerun.follow({3000.f, 0.f, 500.f}) == 100u, "it only goes forward");
    rerun.restart();
    check(rerun.follow({0.f, 4000.f, 500.f}) == 200u, "a replay may start part way in");
}

void checkRecordedRuns()
{
    for (const bool mirrored : {false, true}) {
        const std::string side = mirrored ? " (mirrored): " : ": ";
        const auto one = recorded(lab::Drill::flipReset, mirrored);
        check(one.resets() == 1 && count(one, Kind::flick) + count(one, Kind::resetMusty) == 1 && one.scored(), "Sensei's flip reset" + side + told(one));
        const auto two = recorded(lab::Drill::doubleReset, mirrored);
        check(two.resets() == 2 && two.scored(), "Sensei's double reset" + side + told(two));
        const auto pop = recorded(lab::Drill::popReset, mirrored);
        check(pop.resets() == 1 && count(pop, Kind::flick) == 1, "Sensei's pop reset" + side + told(pop));
        const auto dribble = recorded(lab::Drill::airDribble, mirrored);
        check(dribble.resets() == 0 && count(dribble, Kind::airTouch) >= 2, "Sensei's air dribble" + side + told(dribble));
        const auto ceiling = recorded(lab::Drill::ceilingShot, mirrored);
        check(ceiling.resets() == 1 && count(ceiling, Kind::ceiling) == 1 && earned(ceiling, Kind::ceiling) == points::reset(1),
              "Sensei's ceiling reset pays as a first reset" + side + told(ceiling));
        const auto tap = recorded(lab::Drill::doubleTap, mirrored);
        check(tap.resets() == 0 && count(tap, Kind::backboard) == 1 && count(tap, Kind::doubleTap) == 1, "Sensei's double tap" + side + told(tap));
        if (std::getenv("FREESTYLE_SHOW"))
            for (const auto* s : {&one, &two, &pop, &dribble, &ceiling, &tap}) std::cout << s->total() << "  " << told(*s) << '\n';
    }
}

void checkEnds()
{
    Stage s;
    s.touch();
    s.f.ball = {0.f, 0.f, 93.f}; s.f.grounded = true; s.f.position.z = 17.f;
    check(s.run(.7f) == End::none, "the ball may touch the floor");
    s.f.ball.z = 160.f; s.run(.1f); s.f.ball.z = 93.f;
    check(s.run(.7f) == End::none, "and a bounce starts the time again");
    check(s.run(.2f) == End::missed && s.attempt.score() == 0 && s.scorer().total() > 0, "staying down ends it for nothing");

    Stage feed;
    feed.f.ball = {0.f, 2000.f, 93.f};
    check(feed.run(7.f) == End::none && feed.run(1.2f) == End::missed, "a setup may roll in for longer");
    Stage rolled; // Nudged along the floor to the wall, every few seconds.
    rolled.f.grounded = true; rolled.f.position = {0.f, 1700.f, 17.f}; rolled.f.ball = {0.f, 2000.f, 93.f};
    bool alive = true;
    for (int i = 0; i < 4; ++i) { rolled.f.touching = true; alive &= rolled.run(6.f) == End::none; }
    check(alive, "a ball being rolled is not dropped");

    // A ball off the floor: down on one step, on its way up the next.
    const auto bounce = [](Stage& go) {
        go.f.ball = {0.f, 0.f, 100.f}; go.f.ballVelocity = {0.f, 0.f, -900.f}; go.run(dt);
        go.f.ballVelocity = {0.f, 0.f, 600.f}; go.run(dt);
        go.f.ball.z = 500.f; go.run(.2f);
    };
    Stage dropped;
    bounce(dropped); bounce(dropped);
    check(dropped.attempt.end() == End::none, "the setup may bounce before the first hit");
    dropped.touch(); bounce(dropped);
    check(dropped.attempt.end() == End::none, "one bounce is played on");
    bounce(dropped);
    check(dropped.attempt.end() == End::missed && dropped.attempt.score() == 0, "a second with no hit between is not");

    // A hit that sends the ball down, as a ground double tap or a pogo does.
    const auto spike = [](Stage& go) {
        go.f.ballVelocity = {}; go.run(.1f);
        go.f.ball = go.f.position + Vec{0.f, 0.f, 150.f}; go.f.ballVelocity = {0.f, 0.f, -900.f}; go.f.touching = true; go.run(dt);
        go.away(); go.run(.1f);
    };
    // Only a goal whose bounces were all meant is one without a bounce.
    const auto finish = [](Stage& go) {
        go.f.ballVelocity = {0.f, 2800.f, 0.f};
        for (float y = 4600.f; y < 5260.f && go.attempt.end() == End::none; y += 2800.f * dt) { go.f.ball = {0.f, y, 460.f}; go.run(dt); }
    };
    Stage tapped;
    spike(tapped); bounce(tapped); spike(tapped); bounce(tapped); finish(tapped);
    check(tapped.attempt.end() == End::goal && count(tapped.scorer(), Kind::noBounce) == 1, "a bounce the player meant is no bounce: " + told(tapped.scorer()));
    Stage let;
    let.touch(); bounce(let); let.touch(); finish(let);
    check(let.attempt.end() == End::goal && count(let.scorer(), Kind::noBounce) == 0, "a ball let bounce scores without it: " + told(let.scorer()));

    // Far from the car and from the goal, and on the way back.
    const auto sent = [](Vec ball, Vec velocity) {
        Stage go;
        go.touch();
        go.f.ball = ball; go.f.ballVelocity = velocity;
        return go.run(.1f);
    };
    check(sent({0.f, -2600.f, 900.f}, {0.f, -1500.f, 0.f}) == End::missed, "a ball sent away is lost");
    check(sent({0.f, -2400.f, 900.f}, {0.f, -1500.f, 0.f}) == End::none, "until then it can be chased");
    check(sent({0.f, 2000.f, 900.f}, {0.f, 3000.f, 0.f}) == End::none, "a long shot is not lost");
    Stage high;
    high.touch();
    high.f.position = {0.f, 4000.f, 17.f}; high.f.ball = {0.f, 1000.f, 900.f}; high.f.ballVelocity = {0.f, -500.f, 0.f};
    check(high.run(.1f) == End::missed, "nor far enough from the goal alone");
    Stage off;
    off.touch();
    off.f.ball = {0.f, 5000.f, 1200.f}; off.f.ballVelocity = {0.f, -2000.f, 0.f}; off.run(dt);
    off.f.ball = {0.f, -1000.f, 900.f};
    check(off.run(.5f) == End::none, "off the backboard it may fly anywhere");
    off.touch();
    off.f.ball = {0.f, -2600.f, 900.f};
    check(off.run(.1f) == End::missed, "until the next hit");

    Stage goal;
    goal.touch();
    const int before = goal.scorer().total();
    goal.f.ballVelocity = {0.f, 2800.f, 0.f};
    End end = End::none;
    for (float y = 4600.f; y < 5260.f && end == End::none; y += 2800.f * dt) { goal.f.ball = {0.f, y, 460.f}; end = goal.run(dt); }
    const int paid = points::shot(2800.f) + points::target + points::noBounce;
    check(end == End::goal && goal.attempt.score() == before + paid, "goal, target and no bounce: " + told(goal.scorer()));

    // Before the car is up there the ball may hop as it likes. A goal straight off the hop gets no extra.
    for (const bool hopped : {false, true}) {
        Stage ground;
        ground.f.grounded = true; ground.f.position.z = 17.f; ground.f.ball = {0.f, 0.f, 150.f};
        ground.f.touching = true; ground.run(dt);
        ground.f.ball.z = 500.f; ground.run(.2f);
        if (hopped) { bounce(ground); bounce(ground); }
        check(ground.attempt.end() == End::none, "a ball hopping about on the ground is still being set up");
        ground.f.ballVelocity = {0.f, 2800.f, 0.f};
        for (float y = 4600.f; y < 5260.f && ground.attempt.end() == End::none; y += 2800.f * dt) { ground.f.ball = {0.f, y, 460.f}; ground.run(dt); }
        check(ground.attempt.end() == End::goal && count(ground.scorer(), Kind::noBounce) == (hopped ? 0 : 1),
              "a goal off a bounce counts, without the extra: " + told(ground.scorer()));
    }

    check(points::airTime(29) == 0 && points::airTime(30) == 50 && points::airTime(39) == 50 && points::airTime(40) == 110
              && points::airTime(55) == 170, "time in the air pays from three seconds");
    const auto shoot = [](Stage& go) {
        go.f.ballVelocity = {0.f, 2800.f, 0.f};
        for (float y = 4600.f; y < 5260.f && go.attempt.end() == End::none; y += 2800.f * dt) { go.f.ball = {0.f, y, 460.f}; go.run(dt); }
    };
    Stage flight; // Already .3 s up.
    flight.run(3.f); flight.touch(); flight.run(2.f); shoot(flight);
    check(earned(flight.scorer(), Kind::airTime) == 50, "up to the last hit, not the fall after it: " + told(flight.scorer()));
    Stage hop;
    hop.run(2.f); hop.f.grounded = true; hop.run(.1f); hop.f.grounded = false; hop.run(2.f); hop.touch(); shoot(hop);
    check(count(hop.scorer(), Kind::goal) == 1 && count(hop.scorer(), Kind::airTime) == 0, "landing starts the time again: " + told(hop.scorer()));

    // The game can call the goal while the ball is still on the line. It pays the same.
    Stage called;
    called.touch();
    const int earlier = called.scorer().total();
    called.f.ballVelocity = {0.f, 2800.f, 0.f};
    for (float y = 4600.f; y < 5110.f; y += 2800.f * dt) { called.f.ball = {0.f, y, 460.f}; called.run(dt); }
    check(called.attempt.end() == End::none && called.attempt.scoredBy(called.f) == End::goal, "the game's goal ends the go");
    check(called.attempt.score() == earlier + paid, "and pays in full: " + told(called.scorer()));
    check(goal.run(.5f) == End::goal && goal.attempt.score() == before + paid, "nothing is added after the goal");

    Stage board;
    board.touch();
    board.f.ball = {500.f, 5000.f, 1200.f}; board.f.ballVelocity = {0.f, 1500.f, 0.f}; board.run(dt);
    board.f.ballVelocity = {0.f, -800.f, 0.f}; board.run(.1f);
    check(earned(board.scorer(), Kind::backboard) == 80, "the backboard is 80: " + told(board.scorer()));
    board.f.ballVelocity = {0.f, 100.f, 0.f}; board.run(dt); board.f.ballVelocity = {0.f, -100.f, 0.f}; board.run(dt);
    check(count(board.scorer(), Kind::backboard) == 1, "once for each hit");

    // Off the underside of the crossbar and still going forward, then hit in.
    Stage bar;
    bar.touch();
    bar.f.ball = {0.f, 5030.f, 570.f}; bar.f.ballVelocity = {0.f, 1500.f, 300.f}; bar.run(dt);
    bar.f.ballVelocity = {0.f, 300.f, -700.f}; bar.run(dt);
    bar.touch();
    bar.f.ballVelocity = {0.f, 2800.f, 0.f};
    for (float y = 4600.f; y < 5260.f && bar.attempt.end() == End::none; y += 2800.f * dt) { bar.f.ball = {0.f, y, 460.f}; bar.run(dt); }
    check(bar.attempt.end() == End::goal && count(bar.scorer(), Kind::doubleTap) == 1, "a double tap off the crossbar: " + told(bar.scorer()));
}

void checkSetups()
{
    std::set<std::string_view> ids;
    // The player's own pack comes first, in its order, then the psychos. D-pad left and right go round all of it.
    std::size_t own = 0;
    while (own < setupCount && !setupPicks[own].pack) ++own;
    check(own == 16 && setupCount > own, "the pack, then some psychos");
    for (std::size_t i = own; i < setupCount; ++i)
        check(setupPicks[i].pack && std::string_view(setupPicks[i].name) == "Psycho " + std::to_string(i - own + 1),
              "the psychos are numbered after the pack");
    std::size_t at = 0;
    for (std::size_t step = 0; step < setupCount; ++step) {
        check(at == step && (step >= own || setupPicks[at].round == static_cast<int>(step) + 1), "the setups keep their order");
        check(neighbor(neighbor(at, true), false) == at, "going back undoes going on");
        at = neighbor(at, true);
    }
    check(at == 0 && neighbor(0, false) == setupCount - 1, "the list comes round");
    check(setupById("own-7") == 6 && setupById("gone") == 0 && setupById("") == 0, "an unknown setup opens the first");
    check(displayName(setupById("own-7"), false) == "Shot 7" && displayName(setupById("own-7"), true) == "Shot 7, Mirrored",
          "a setup is named for its round in the pack");
    for (std::size_t i = 0; i < setupCount; ++i) {
        const auto& pick = setupPicks[i];
        check(ids.insert(pick.id).second && setupById(pick.id) == i, std::string(pick.id) + " has its own id");
        const auto shot = setupShot(i);
        check(shot.packCode == (i < own ? setupPack : std::string_view(pick.pack)) && shot.sourceRound == pick.round,
              std::string(pick.id) + " is its round");
        // Every go is a little different, never by more than the variance allows.
        const auto bounds = setupEnvelope(i);
        check(bounds.any() && setupVariations[i].round == pick.round, std::string(pick.id) + " has been screened");
        const float reach = std::min(varianceReach, bounds.widest);
        const training::ShotSetup still{i, false, 0.f}, most{i, false, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
        const auto same = variedShot(i, still), distant = variedShot(i, most);
        check(same.car.x == shot.car.x && same.ball.y == shot.ball.y && same.velocity.x == shot.velocity.x,
              std::string(pick.id) + " is as authored with nothing rolled");
        check(distant.car.x != shot.car.x || distant.car.y != shot.car.y || distant.yaw != shot.yaw, std::string(pick.id) + " varies");
        for (const auto* go : {&same, &distant})
            check(std::abs(go->car.x) >= 1000.f || std::abs(go->car.y) <= goalMouthClear, std::string(pick.id) + " starts clear of the goal mouth");
        check(std::abs(distant.ball.x - shot.ball.x) <= bounds.shiftX * reach * sidewaysShare + .1f
                  && std::abs(distant.ball.y - shot.ball.y) <= bounds.shiftY * reach + .1f,
              std::string(pick.id) + " stays in its bounds");
        check(std::abs(std::hypot(shot.velocity.x, shot.velocity.y, shot.velocity.z) - pick.speed) < .5f && shot.ball.z >= ballRadius,
              std::string(pick.id) + " starts as the pack has it");
    }
}

void checkRecords()
{
    Records records;
    check(!records.finish("deep-bounce", 0) && records.best("deep-bounce") == 0, "no goal is no record");
    check(records.finish("deep-bounce", 400) && !records.finish("deep-bounce", 300) && records.finish("deep-bounce", 410), "only a higher score is");
    records.finish("wall-left-far", 90);
    std::stringstream file;
    write(file, records);
    const auto back = read(file);
    check(records.finish(recordKey("deep-bounce", true), 50) && records.best("deep-bounce") == 410
              && recordSetup(recordKey("deep-bounce", true)) == std::pair<std::string, bool>{"deep-bounce", true},
          "the mirrored setup has its own best");
    check(back.best("deep-bounce") == 410 && back.best("wall-left-far") == 90 && back.goals("deep-bounce") == 3 && back.top() == 410, "records come back from the file");
    std::stringstream broken("freestyle-v1\ndeep-bounce -5 x\n");
    check(read(broken).top() == 0, "a damaged file is an empty one");

    // The best shots keep what earned the points that matter.
    Records shots;
    shots.keep({"own-1", 0, 1, false, {}});
    check(shots.shots().empty(), "no goal is no shot");
    for (const int score : {300, 900, 500, 100, 700, 800})
        shots.keep({"own-" + std::to_string(score), score, 5, score == 900,
                    {{.kind = Kind::airTouch, .points = 20}, {.kind = Kind::reset, .reset = Reset::maktuf, .points = 140, .count = 1},
                     {.kind = Kind::airRoll, .points = 10}, {.kind = Kind::airTime, .points = 50, .detail = 32},
                     {.kind = Kind::goal, .points = 210, .detail = 134}}});
    check(shots.shots().size() == shotsKept && shots.shots().front().score == 900 && shots.shots().back().score == 300,
          "the five highest, highest first");
    std::stringstream saved;
    write(saved, shots);
    const auto again = read(saved);
    check(again.shots().size() == shotsKept && again.top() == 0, "shots come back without counting as setups");
    const auto& top = again.shots().front();
    check(top.setup == "own-900" && top.score == 900 && top.when == 5 && top.mirrored && top.awards.size() == 2,
          "a shot comes back without its air hits, air roll and air time");
    check(top.awards.size() == 2 && label(top.awards[0]) == "MAKTUF" && top.awards[0].points == 140 && label(top.awards[1]) == "GOAL 134 KM/H",
          "with what earned it");
    std::stringstream odd("freestyle-v1\nshot own-1 200 9 0 99:0:1:5:0 2:99:1:5:0 rubbish 12:0:1:110:105\n");
    const auto kept = read(odd).shots();
    check(kept.size() == 1 && kept.front().awards.size() == 1 && kept.front().awards.front().points == 110, "unknown awards are dropped");
}

} // namespace

int main()
{
    checkPoints();
    checkTouches();
    checkAirRoll();
    checkResets();
    checkNames();
    checkPogo();
    checkPinch();
    checkPop();
    checkMusty();
    checkRerun();
    checkRecordedRuns();
    checkEnds();
    checkSetups();
    checkRecords();
    if (!failures) std::cout << "Freestyle checks passed\n";
    return failures ? 1 : 0;
}
