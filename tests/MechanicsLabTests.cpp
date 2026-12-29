// Mechanics Lab rules and lesson flow. Passing reps are Sensei's recorded RocketSim tracks;
// failing reps are the same tracks with one input changed. No game or simulator is needed.

#include "../src/MechanicsLabCue.h"
#include "../src/MechanicsLabKeeper.h"
#include "../src/MechanicsLabLines.h"

#include <functional>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace ascend::lab;

namespace {

int failures = 0;
void check(bool ok, const std::string& what)
{
    if (ok) return;
    ++failures;
    std::cout << "FAILED: " << what << '\n';
}

using Change = std::function<void(Frame&, float)>;

Frame frameAt(Drill drill, float t, bool replay = false, bool mirrored = false)
{
    if (drill == Drill::ballRace) drill = Drill::halfFlip; // What the player has to do in it.
    const auto pose = demo::sample(drill, t, mirrored, replay);
    static const demo::Marks none{};
    const auto& marks = !recorded(drill) && !dashRace(drill) ? demo::marksOf(drill) : none;
    Frame f;
    if (dashRace(drill)) { f.throttle = 1.f; f.dodging = t > .2f && t < .6f; return f; }
    f.position = pose.position; f.velocity = pose.velocity; f.spin = pose.spin;
    f.forward = demo::rotate(pose.rotation, {1.f, 0.f, 0.f});
    f.right = demo::rotate(pose.rotation, {0.f, 1.f, 0.f});
    f.up = demo::rotate(pose.rotation, {0.f, 0.f, 1.f});
    f.pitch = -pose.stickY; f.yaw = pose.stickX; f.roll = static_cast<float>(pose.roll);
    f.throttle = 1.f;
    f.jump = pose.jump; f.boost = pose.boost;
    if (recorded(drill)) {
        f.grounded = pose.grounded; f.dodging = pose.flipping; f.doubleJumped = pose.doubleJumped;
        f.hasFlip = pose.hasFlip;
        if (rules(drill).ball) { f.touching = pose.touching; f.ball = pose.ball; f.ballVelocity = pose.ballVelocity; }
        return f;
    }
    f.grounded = pose.position.z < 22.f && f.up.z > .9f;
    const bool aerial = rules(drill).mechanic == Mechanic::fastAerial;
    f.dodging = !aerial && marks.flip >= 0.f && t >= marks.flip && t < marks.flip + .65f;
    f.doubleJumped = aerial && marks.flip >= 0.f && t >= marks.flip;
    return f;
}

Report play(Drill drill, float hertz, const Change& change = {}, World world = {}, float from = 0.f, bool replay = false)
{
    Attempt attempt(drill);
    if (endsInCircle(drill)) world.hasTarget = true, world.target = demo::dribbleCircle(drill, false);
    for (float t = from; t < 12.f; t += 1.f / hertz) {
        auto f = frameAt(drill, t, replay);
        if (change) change(f, t);
        world.goal |= recorded(drill) && rules(drill).ball && f.ball.y > 5130.f;
        if (attempt.update(f, 1.f / hertz, world)) break;
    }
    check(attempt.ended, std::string("rep ends: ") + text::step(drill).title);
    return attempt.report();
}

void expectClean(Drill drill)
{
    for (float hertz : {60.f, 120.f}) {
        const auto report = play(drill, hertz);
        check(report.clean(), std::string("clean rep passes: ") + text::step(drill).title + " at " + std::to_string(static_cast<int>(hertz)));
        if (const auto* fault = report.firstFault()) std::cout << "   " << text::check(fault->check).chip << ' ' << fault->value << '\n';
    }
}

void expectFault(Drill drill, Check expected, const char* what, const Change& change)
{
    for (float hertz : {60.f, 120.f}) {
        const auto report = play(drill, hertz, change);
        const auto* fault = report.firstFault();
        check(fault && fault->check == expected, std::string(what) + " on " + text::step(drill).title
            + ", got " + (fault ? text::check(fault->check).chip : "no fault"));
    }
}

void detectors()
{
    for (auto mechanic : {Mechanic::halfFlip, Mechanic::speedFlip, Mechanic::fastAerial, Mechanic::airRoll})
        for (auto drill : drillsFor(mechanic)) if (rules(drill).kind != Kind::scenario) expectClean(drill);

    const auto& half = demo::marksOf(Drill::halfFlip);
    const Change noDodge = [](Frame& f, float) { f.dodging = false; };
    expectFault(Drill::backflip, Check::flipped, "single jump", noDodge);
    expectFault(Drill::halfFlip, Check::flipped, "single jump", noDodge);
    expectFault(Drill::halfFlip, Check::backFlip, "front flip", [&](Frame& f, float t) { if (t < half.cancel) f.pitch = -1.f; });
    // Holding a diagonal on the second jump is not a backflip. Pure A or D is not one either.
    expectFault(Drill::halfFlip, Check::backFlip, "side flip", [&](Frame& f, float t) { if (t < half.cancel) f.pitch = 0.f, f.yaw = 1.f; });
    expectFault(Drill::halfFlip, Check::cancelled, "no cancel", [&](Frame& f, float t) { if (t >= half.cancel - .02f) f.pitch = 0.f; });
    expectFault(Drill::halfFlip, Check::cancelEarly, "early cancel", [&](Frame& f, float t) { if (t >= half.flip + .08f) f.pitch = -1.f; });
    expectFault(Drill::halfFlip, Check::cancelLate, "late cancel", [&](Frame& f, float t) {
        if (t > half.cancel - .02f) f.pitch = t < half.flip + .45f ? 0.f : -1.f; });
    expectFault(Drill::halfFlip, Check::cancelHeld, "cancel let go", [&](Frame& f, float t) { if (t >= half.cancel + .1f) f.pitch = 0.f; });
    expectFault(Drill::halfFlip, Check::rolled, "no air roll", [](Frame& f, float) { f.roll = 0.f; });
    expectFault(Drill::halfFlipBoost, Check::boosted, "no boost", [](Frame& f, float) { f.boost = false; });

    const auto& speed = demo::marksOf(Drill::speedFlip);
    expectFault(Drill::frontFlip, Check::frontFlip, "backflip", [](Frame& f, float) { f.pitch = 1.f; });
    expectFault(Drill::speedFlip, Check::rollAtFlip, "late air roll", [&](Frame& f, float t) { if (t < speed.flip + .05f) f.roll = 0.f; });
    expectFault(Drill::speedFlip, Check::cancelled, "no cancel", [](Frame& f, float) { f.pitch = std::min(f.pitch, 0.f); });
    expectFault(Drill::speedFlip, Check::cancelFast, "slow cancel", [&](Frame& f, float t) { if (t < speed.flip + .13f) f.pitch = std::min(f.pitch, 0.f); });
    expectFault(Drill::speedFlip, Check::cancelHeld, "cancel let go", [&](Frame& f, float t) { if (t > speed.flip + .25f) f.pitch = 0.f; });
    expectFault(Drill::speedFlip, Check::rollHeld, "roll let go", [&](Frame& f, float t) { if (t > speed.flip + .06f) f.roll = 0.f; });
    expectFault(Drill::speedFlip, Check::boostHeld, "boost gap", [&](Frame& f, float t) { if (t > speed.flip + .2f) f.boost = false; });
    // Right inputs, wrong result: turned off the line, or no faster than before.
    const auto sideways = [&](float degrees) {
        return [=, &speed](Frame& f, float t) {
            const float s = std::sin(degrees / 57.29578f), c = std::cos(degrees / 57.29578f);
            if (t < speed.flip) return;
            const Vec from = demo::sample(Drill::speedFlip, speed.flip).position, way = f.position - from;
            f.position = from + Vec{way.x * c + way.y * s, way.y * c - way.x * s, way.z};
        };
    };
    expectFault(Drill::speedFlip, Check::drift, "flip off to the side", sideways(40.f));
    expectFault(Drill::speedBoost, Check::drift, "flip off to the side", sideways(40.f));
    expectFault(Drill::speedFlip, Check::straight, "landing crooked", [&](Frame& f, float t) {
        if (t > speed.flip + .7f) f.forward = unit(f.forward + f.right * .6f); });
    expectFault(Drill::speedFlip, Check::topSpeed, "slow landing", [&](Frame& f, float t) { if (t > speed.flip + .7f) f.velocity = f.velocity * .8f; });
    expectFault(Drill::speedBoost, Check::gain, "no speed gained", [&](Frame& f, float t) { if (t > speed.flip) f.velocity = f.velocity * .5f; });
    // The advice carries the measured number.
    const auto slow = play(Drill::speedFlip, 120.f, [&](Frame& f, float t) { if (t < speed.flip + .13f) f.pitch = std::min(f.pitch, 0.f); });
    check(slow.firstFault() && std::abs(slow.firstFault()->value - 130) < 20, "slow cancel reports its time");

    // Keyboard players press W plus A or D. The angle that makes is never graded.
    const auto keys = play(Drill::speedFlip, 120.f, [&](Frame& f, float t) { if (t < speed.flip + .02f) f.pitch = -1.f, f.yaw = 1.f; });
    check(keys.clean(), std::string("a 45 degree keyboard flip is accepted, got ") + (keys.firstFault() ? text::check(keys.firstFault()->check).chip : ""));

    const auto& air = demo::marksOf(Drill::fastAerial);
    expectFault(Drill::fastAerial, Check::boostWithJump, "no boost", [](Frame& f, float) { f.boost = false; });
    expectFault(Drill::fastAerial, Check::longJump, "tapped jump", [](Frame& f, float t) { if (t > .06f && t < .2f) f.jump = false; });
    expectFault(Drill::fastAerial, Check::notFlipped, "backflip", [&](Frame& f, float t) { f.dodging = t >= air.flip && t < air.flip + .65f; });
    expectFault(Drill::fastAerial, Check::secondJump, "one jump", [&](Frame& f, float t) {
        f.doubleJumped = false; if (t > air.flip - .03f) f.jump = false; });

    expectFault(Drill::rollOver, Check::oneTurn, "no roll", [](Frame& f, float) { f.roll = 0.f; f.spin = {}; });
    expectFault(Drill::rollSave, Check::rollTurn, "no roll", [](Frame& f, float) { f.roll = 0.f; });
    expectFault(Drill::rollSave, Check::rollTurn, "down on the roof", [](Frame& f, float) { f.up = {0.f, 0.f, -1.f}; f.grounded = false; });
    expectFault(Drill::rollCircle, Check::noseLoop, "nose stays low", [](Frame& f, float) { f.forward = {0.f, 1.f, 0.f}; f.up = {0.f, 0.f, 1.f}; });
    expectFault(Drill::rollCircle, Check::rollKept, "tapped roll", [](Frame& f, float t) { if (std::fmod(t, .5f) > .25f) f.roll = 0.f; });
    expectFault(Drill::ringInverted, Check::inverted, "upright between gates", [](Frame& f, float) {
        if (f.position.y > -1700.f && f.position.y < -1350.f) f.up.z = 1.f;
    });
    expectFault(Drill::ringBend, Check::rings, "cut corner", [](Frame& f, float) { f.position.x = -250.f; });
    expectFault(Drill::rollLift, Check::noseUp, "nose stays low", [](Frame& f, float) { f.forward = {0.f, 1.f, 0.f}; });
    expectFault(Drill::rollPoint, Check::onMarker, "never on the marker", [](Frame& f, float) { f.forward = {0.f, 1.f, 0.f}; f.right = {1.f, 0.f, 0.f}; });
    expectFault(Drill::rollPoint, Check::rollKept, "tapped roll", [](Frame& f, float t) { if (std::fmod(t, .5f) > .25f) f.roll = 0.f; });
    expectFault(Drill::rollFlight, Check::rollKept, "tapped roll", [](Frame& f, float t) { if (std::fmod(t, .5f) > .25f) f.roll = 0.f; });
    expectFault(Drill::rollFlight, Check::rings, "missed ring", [](Frame& f, float) { f.position.x += 900.f; });

    // The path is x-symmetric: rolling the other way is judged the same.
    const auto mirrored = play(Drill::speedFlip, 120.f, [](Frame& f, float) {
        f.roll = -f.roll; f.yaw = -f.yaw; f.position.x = -f.position.x; });
    check(mirrored.clean(), "left and right air roll are judged the same");

    // Driving away without jumping is not a failed rep.
    Attempt idle(Drill::speedFlip);
    Frame driving;
    driving.throttle = 1.f;
    for (int i = 0; i < 400 && !idle.update(driving, 1.f / 120.f); ++i) {}
    check(idle.neverTried(), "no jump is not a rep");

    // Scenarios.
    check(play(Drill::race, 120.f).clean(), "reaching the line first wins the race");
    check(!play(Drill::race, 120.f, {}, {.senseiFinished = true}).clean(), "Sensei first loses the race");
    check(play(Drill::kickoff, 120.f, {}, {.senseiTouched = true}).firstFault() != nullptr, "Sensei's touch loses the kickoff");
    check(play(Drill::highBall, 120.f, {}, {.playerTouched = true}).clean(), "first touch wins the high ball");
}

// The newer mechanics: Sensei's own run passes, and the same run with the key part missing does not.
void moves()
{
    for (std::size_t i = firstRecorded; i < firstLive; ++i) expectClean(static_cast<Drill>(i));

    const Change noFlip = [](Frame& f, float) { f.dodging = false; };
    const Change noTouch = [](Frame& f, float) { f.touching = false; };
    const Change noReset = [](Frame& f, float) { if (f.position.z > 250.f && std::abs(f.position.x) < 3950.f) f.grounded = false, f.hasFlip = false; };
    const Change frontOnly = [](Frame& f, float) { if (f.dodging) f.pitch = -1.f, f.yaw = f.roll = 0.f; };
    const Change backOnly = [](Frame& f, float) { if (f.dodging) f.pitch = 1.f, f.yaw = f.roll = 0.f; };
    for (auto drill : {Drill::waveFlip, Drill::wavedash, Drill::zapDash, Drill::chainSide, Drill::chainDouble, Drill::chainDash, Drill::flickFlip,
                       Drill::mustyFlip, Drill::breeziFlip, Drill::powerFlip, Drill::ceilingFlip}) expectFault(drill, Check::flipped, "no flip", noFlip);
    // The first thing the player presses can be the jump itself. Judging starts a moment later, with it already down.
    // Pop the ball up starts before wheel contact, so its clean replay must include the approach.
    for (auto drill : {Drill::resetUse, Drill::chainFlip, Drill::ceilingFlip, Drill::waveLean, Drill::zapLean,
                       Drill::stallSpin, Drill::chainSide, Drill::flickTurn, Drill::mustyTilt, Drill::breeziSpin}) {
        float press = 0.f;
        while (press < 6.f && !frameAt(drill, press).jump) press += 1.f / 120.f;
        const auto report = play(drill, 120.f, {}, {}, press + 1.f / 60.f);
        check(report.clean(), std::string("starts with the jump: ") + text::step(drill).title);
        if (const auto* fault = report.firstFault()) std::cout << "   " << text::check(fault->check).chip << ' ' << fault->value << '\n';
    }
    for (auto drill : {Drill::resetUse, Drill::popFlip, Drill::chainFlip}) expectFault(drill, Check::resetUsed, "no flip", noFlip);
    expectFault(Drill::wavedash, Check::frontFlip, "backflip", backOnly);
    expectFault(Drill::wavedash, Check::backWheels, "flat landing", [](Frame& f, float) { f.forward.z = std::min(f.forward.z, 0.f); });
    expectFault(Drill::waveLean, Check::backWheels, "flat landing", [](Frame& f, float) { f.forward.z = std::min(f.forward.z, 0.f); });
    expectFault(Drill::wavedash, Check::dashGain, "no speed gained", [](Frame& f, float t) { if (t > 1.27f) f.velocity = f.velocity * .6f; });
    expectFault(Drill::zapLean, Check::frontWheels, "flat landing", [](Frame& f, float) { f.forward.z = std::max(f.forward.z, 0.f); });
    expectFault(Drill::zapDash, Check::landFirst, "second jump in the air", [](Frame& f, float t) { if (t > .9f && t < 1.f) f.dodging = true; });
    expectFault(Drill::zapDash, Check::popUp, "nose stays down", [](Frame& f, float) { f.forward.z = std::min(f.forward.z, .1f); });
    expectFault(Drill::chainDash, Check::sideFlip, "front flip", frontOnly);
    expectFault(Drill::chainDash, Check::dashCount, "one dash", [](Frame& f, float t) { if (t > 1.42f) f.dodging = false; });
    expectFault(Drill::stall, Check::stallRoll, "no air roll", [](Frame& f, float) { f.roll = 0.f; });
    expectFault(Drill::stallPress, Check::stalled, "side flip", [](Frame& f, float) { if (f.dodging) f.yaw = 0.f; });
    expectFault(Drill::carry, Check::carried, "ball dropped", [](Frame& f, float t) { if (t > 1.f) f.ball.z = 93.f; });
    expectFault(Drill::dribble, Check::circle, "never reaches the circle", [](Frame& f, float) { f.position.x -= 1500.f; f.ball.x -= 1500.f; });
    expectFault(Drill::dribble, Check::carried, "ball dropped before the circle", [](Frame& f, float t) { if (t > 1.f) f.ball.z = 93.f; });
    for (auto drill : {Drill::carry, Drill::dribbleTurn})
        expectFault(drill, Check::circle, "never reaches the circle", [](Frame& f, float) { f.position.x -= 1500.f; f.ball.x -= 1500.f; });
    // The lesson opens with the ball above the road ahead. Catching it on the roof is the first thing judged.
    for (const auto drill : {Drill::catchBall, Drill::carry, Drill::dribbleTurn, Drill::dribble}) {
        for (const bool mirrored : {false, true}) {
            const auto car = demo::sampleRun(drill, 0.f, false, mirrored);
            const auto demoStart = demo::sampleRun(drill, 0.f, true, mirrored);
            check(length(car.ball - demoStart.ball) < 1.f, "the player gets the same feed as Sensei");
            if (drill == Drill::catchBall || drill == Drill::dribble) {
                check(car.ball.z > 200.f && car.ball.y - car.position.y > 175.f && car.ballVelocity.y > 600.f,
                      "the catch starts with a moving drop ahead of the car");
            } else check(length(car.ball - car.position) < 160.f, "balance and turning start with a carry");
        }
        if (drill == Drill::catchBall) continue;
        Attempt attempt(drill);
        World world;
        if (endsInCircle(drill)) world.hasTarget = true, world.target = demo::dribbleCircle(drill, false);
        // Falls onto the roof of the moving car after a pickup, then Sensei's carry takes over.
        const float dropFor = .9f;
        for (float t = 0.f; t < 12.f; t += 1.f / 120.f) {
            auto f = frameAt(drill, t);
            if (t < dropFor) f.ball = f.position + Vec{0.f, 0.f, 330.f - 220.f * t / dropFor} + f.forward * 700.f, f.ballVelocity = {0.f, 0.f, -400.f};
            // It hits the floor on the way. That is a pickup, not a drop.
            if (t >= .45f && t < .5f) f.ball.z = 93.f, f.ballVelocity.z = t < .47f ? -300.f : 250.f;
            if (attempt.update(f, 1.f / 120.f, world)) break;
        }
        check(attempt.ended && attempt.report().clean(), std::string("a ball that bounces ahead of the car first still passes once it is carried: ") + text::step(drill).title);
    }
    expectFault(Drill::powerCancel, Check::shotCancel, "no cancel", [](Frame& f, float) { f.pitch = std::min(f.pitch, 0.f); });
    expectFault(Drill::powerShot, Check::shotSpeed, "weak shot", [](Frame& f, float) { f.ballVelocity = f.ballVelocity * .6f; });
    expectFault(Drill::powerShot, Check::shotSide, "straight at the keeper", [](Frame& f, float) { f.ball.x = 0.f; });
    expectFault(Drill::flick45, Check::flickTurned, "no spin", [](Frame& f, float) { f.forward = {0.f, 1.f, 0.f}; });
    expectFault(Drill::flick45, Check::diagonalFlip, "straight backflip", backOnly);
    expectFault(Drill::flickFlip, Check::diagonalFlip, "the diagonal away from the goal",
                [](Frame& f, float) { if (f.dodging) f.pitch = 1.f, f.yaw = -1.f, f.roll = 0.f, f.dodgeForward = -.7f, f.dodgeSide = -.7f; });
    for (const float side : {-1.f, 1.f}) {
        const auto flick = play(Drill::flick45, 120.f, [&](Frame& f, float t) {
            if (t > 2.45f) f.velocity = {0.f, 1500.f, 0.f};
            if (!f.dodging) return;
            f.forward = {side * .7071f, .7071f, 0.f};
            f.up = {0.f, 0.f, 1.f};
            f.dodgeForward = -.7071f;
            f.dodgeSide = side;
        });
        check(flick.clean(), "An opposite diagonal counts even when the dodge itself gives no forward momentum.");
    }
    check(play(Drill::flick45, 120.f, [](Frame& f, float t) {
              if (t < 3.15f) return;
              f.grounded = true;
              f.position.z = 17.f;
              f.up = {0.f, 0.f, 1.f};
              f.ball = {400.f, 5030.f + (t - 3.15f) * 110.f, 100.f};
              f.ballVelocity = {0.f, 110.f, 0.f};
          }).clean(), "A flick can roll in from the goal mouth after the car has landed.");
    const auto justShort = play(Drill::flick45, 120.f, [](Frame& f, float t) {
        if (t >= 2.25f && t < 3.2f) f.ballVelocity = {0.f, limits::flickShot - 1.f, 0.f};
    });
    check(justShort.firstFault() && justShort.firstFault()->check == Check::shotSpeed && justShort.firstFault()->value == 84,
          "A flick just below the speed requirement does not display the passing speed.");
    demo::PlaybackTime clock;
    const float first = clock.sample(1.f, 1.f / 120.f);
    const float betweenFrames = clock.sample(1.f, 1.f / 120.f);
    check(first == 1.f && betweenFrames > first && betweenFrames < 1.02f,
          "The demo advances on physics ticks even when both ticks share the same viewport time.");
    // "45" is a name: a diagonal only a little to the side still counts.
    check(play(Drill::flickFlip, 120.f, [](Frame& f, float) {
              if (!f.dodging) return;
              const float side = f.dodgeSide != 0.f ? f.dodgeSide : f.yaw + f.roll;
              f.dodgeForward = -.97f, f.dodgeSide = side > 0.f ? .25f : -.25f;
          }).clean(), "a flat diagonal still counts as a 45 flick");
    // The musty is taught with the car brought back. The nose-down version is another move and doesn't count here.
    for (auto drill : {Drill::mustyTilt, Drill::mustyFlip, Drill::musty}) {
        expectFault(drill, Check::noseBack, "car stays level", [](Frame& f, float) { f.forward = {0.f, 1.f, 0.f}; f.up = {0.f, 0.f, 1.f}; });
        expectFault(drill, Check::noseBack, "nose down first", [](Frame& f, float) { if (!f.grounded) f.forward = {0.f, .2f, -.98f}, f.up = {0.f, .98f, .2f}; });
    }
    expectFault(Drill::mustyTilt, Check::oneJump, "flips in the lean step", [](Frame& f, float t) { f.dodging = t > 1.2f && t < 1.6f; });
    expectFault(Drill::musty, Check::backFlip, "front flip", frontOnly);
    // Front flick.
    for (auto drill : {Drill::hoodSet, Drill::mustySet, Drill::hoodFlip, Drill::frontFlick, Drill::groundPop, Drill::groundCarry, Drill::groundAir}) expectClean(drill);
    for (auto drill : {Drill::hoodFlip, Drill::frontFlick}) {
        expectFault(drill, Check::flipped, "no flip", noFlip);
        expectFault(drill, Check::frontFlip, "backflip", backOnly);
    }
    expectFault(Drill::frontFlick, Check::flickPosition, "never settles", [](Frame& f, float t) { if (t < 2.5f) f.ball.z += 300.f; });
    for (auto [drill, least] : {std::pair{Drill::frontFlick, limits::frontShot}, {Drill::musty, limits::mustyShot}}) {
        float flipAt = 0.f;
        while (flipAt < 6.f && !frameAt(drill, flipAt).dodging) flipAt += 1.f / 120.f;
        expectFault(drill, Check::shotSpeed, "weak flick", [flipAt, least](Frame& f, float t) { if (t >= flipAt - .02f && length(f.ballVelocity) > least * .8f) f.ballVelocity = unit(f.ballVelocity) * (least * .8f); });
    }
    // Ground air dribble.
    for (auto drill : {Drill::groundPop, Drill::groundAir}) {
        expectFault(drill, Check::hitBall, "never touches the ball", noTouch);
        expectFault(drill, Check::groundPop, "ball stays low", [](Frame& f, float) { f.ballVelocity.z = std::min(f.ballVelocity.z, 100.f); });
        expectFault(drill, Check::jumpWithHit, "jumps too late", [](Frame& f, float t) { if (t < 1.4f) f.jump = false, f.grounded = true, f.doubleJumped = false; });
    }
    expectFault(Drill::groundAir, Check::airTouches, "one touch and a goal", [](Frame& f, float t) { if (t > 2.f) f.touching = false; });
    expectFault(Drill::breezi, Check::spun, "no spin", [](Frame& f, float) { f.spin = {}; });
    for (auto drill : {Drill::powerShot, Drill::flick45, Drill::musty, Drill::breezi}) expectFault(drill, Check::hitBall, "never touches the ball", noTouch);
    for (auto drill : {Drill::wallTouch, Drill::airDribble, Drill::ceilingShot, Drill::flipReset, Drill::popReset, Drill::doubleReset})
        expectFault(drill, Check::wallHit, "never touches the ball", noTouch);
    expectFault(Drill::airDribble, Check::airTouches, "one touch and a goal", [](Frame& f, float t) { if (t > 3.6f) f.touching = false; });
    expectFault(Drill::airDribble, Check::softTouch, "hammered off the wall", [](Frame& f, float) { f.ballVelocity = f.ballVelocity * 2.2f; });
    expectFault(Drill::ceilingShot, Check::onCeiling, "never reaches the ceiling", [](Frame& f, float) { if (f.position.z > 1000.f) f.grounded = false; });
    expectFault(Drill::resetWheels, Check::resetGot, "no reset", noReset);
    expectFault(Drill::flipReset, Check::resetGot, "no reset", noReset);
    expectFault(Drill::resetWheels, Check::reachedBall, "never reaches the ball", [&](Frame& f, float t) { noReset(f, t); f.ball.z += 400.f; });
    // The air roll named in a line and the stick against it come from the way Sensei rolls.
    for (auto drill : {Drill::tornado, Drill::stallSpin, Drill::breeziSpin}) {
        const int side = demo::rollSide(drill);
        bool against = false;
        for (float t = 0.f; t < demo::duration(drill); t += .02f) {
            const auto pose = demo::sample(drill, t);
            against |= static_cast<int>(pose.roll) == side && pose.stickX * static_cast<float>(side) < -.5f;
        }
        check(side && against, std::string("roll and stick are opposite: ") + text::step(drill).title);
        check(demo::rollSide(drill, true) == -side, "the other side rolls the other way");
    }
    expectFault(Drill::popReset, Check::popped, "ball not popped", [](Frame& f, float) { f.ballVelocity.z = -400.f; });
    expectFault(Drill::doubleTap, Check::rebound, "no second touch", [](Frame& f, float t) { if (t > 3.f) f.touching = false; });
    expectFault(Drill::chainFlip, Check::secondReset, "only one reset", noReset);
    expectFault(Drill::doubleReset, Check::secondReset, "only one reset", [](Frame& f, float t) { if (t > 3.6f) f.grounded = false, f.hasFlip = false; });
    // The same run without the goal. A goal some other way is not the mechanic either.
    for (auto drill : {Drill::flick45, Drill::musty, Drill::breezi, Drill::airDribble, Drill::ceilingShot, Drill::flipReset, Drill::doubleTap, Drill::doubleReset, Drill::frontFlick, Drill::groundAir})
        expectFault(drill, Check::scored, "stopped on the line", [](Frame& f, float) { f.ball.y = std::min(f.ball.y, 5050.f); });

    for (auto drill : {Drill::catchBall, Drill::flickSet, Drill::flickJump, Drill::ceilingRoll, Drill::ceilingPop,
                       Drill::ceilingJump, Drill::ceilingClimb, Drill::ceilingDrop}) expectClean(drill);
    for (auto drill : {Drill::flickTurn, Drill::flick45})
        check(!demo::rollSide(drill), "the diagonal flick shows the no-air-roll method");
    check(play(Drill::flickTurn, 120.f, [](Frame& f, float t) {
        if (t > .88f) f.forward = {1.f, 0.f, 0.f};
    }).clean(), "the isolated turn is graded before residual spin carries it past the flick angle");
    expectFault(Drill::flick45, Check::flickTooFar, "turn too far at dodge", [](Frame& f, float) {
        if (f.dodging) f.forward = {.94f, -.34f, 0.f};
    });
    expectFault(Drill::flick45, Check::flickTurned, "turn too little at dodge", [](Frame& f, float) {
        if (f.dodging) f.forward = {.4f, .9165f, 0.f};
    });
    check(play(Drill::ceilingFlip, 120.f, [](Frame& f, float t) {
        if (t > 2.1f) {
            f.grounded = true;
            f.position.z = 17.f;
            f.up = {0.f, 0.f, 1.f};
            f.ball = {0.f, 4800.f + (t - 2.1f) * 400.f, 160.f};
            f.ballVelocity = {0.f, 400.f, 0.f};
        }
    }).clean(), "the ceiling finish waits for a goal after landing");
    expectFault(Drill::ceilingFlip, Check::scored, "ceiling finish misses", [](Frame& f, float) {
        f.ball.y = std::min(f.ball.y, 5050.f);
    });
    // Off the left wall everything is a reflection, so it is judged the same.
    for (std::size_t i = firstRecorded; i < firstLive; ++i) {
        const auto drill = static_cast<Drill>(i);
        if (!rules(drill).ball) continue;
        for (float t = 0.f; t < demo::duration(drill); t += .05f) {
            const auto a = demo::sampleRun(drill, t), b = demo::sampleRun(drill, t, true, true);
            const auto nose = demo::rotate(a.rotation, {1.f, 0.f, 0.f}), other = demo::rotate(b.rotation, {1.f, 0.f, 0.f});
            const auto roof = demo::rotate(a.rotation, {0.f, 0.f, 1.f}), roof2 = demo::rotate(b.rotation, {0.f, 0.f, 1.f});
            check(std::abs(nose.x + other.x) + std::abs(nose.y - other.y) + std::abs(nose.z - other.z) < .01f
                  && std::abs(roof.x + roof2.x) + std::abs(roof.y - roof2.y) + std::abs(roof.z - roof2.z) < .01f
                  && b.position.x == -a.position.x && b.ball.x == -a.ball.x, "the mirrored run is a true reflection");
        }
    }
}

// What a match replay shows, read from the car and ball poses alone. The replay rows carry no flip or touch flags.
struct ReplayFacts {
    int undersides = 0, flipsAfter = 0, touches = 0;
    float airCarry = 0.f, roofCarry = 0.f;
    bool ceiling = false, board = false, goal = false;
};

ReplayFacts replayFacts(const demo::Cut& cut)
{
    ReplayFacts out;
    const auto& rows = cut.rows;
    float lastUnder = -9.f, lastTouch = -9.f, away = 0.f, air = 0.f, roof = 0.f;
    for (std::size_t i = 1; i + 1 < rows.size(); ++i) {
        const auto &a = rows[i - 1], &r = rows[i], &c = rows[i + 1];
        if (r.time < cut.from || r.time > cut.to) continue;
        const ::training::QuatSample q{r.qw, r.qx, r.qy, r.qz}, inverse{r.qw, -r.qx, -r.qy, -r.qz};
        const Vec gap{r.bx - r.x, r.by - r.y, r.bz - r.z};
        const Vec local = demo::rotate(inverse, gap);
        const float dist = length(gap), step = r.time - a.time, next = c.time - r.time;
        if (step < .01f || next < .01f) continue;
        out.goal |= r.by > 5130.f;
        out.board |= r.by > 4990.f;
        out.ceiling |= r.z > 1980.f && demo::rotate(q, {0.f, 0.f, 1.f}).z < -.9f;
        if (dist > 250.f) away = r.time;
        if (dist < 125.f && local.z < -70.f && r.time - lastUnder > .5f && away > lastUnder) {
            ++out.undersides;
            // A reset is only used by flipping. Some tick within a second after it turns the car quickly.
            for (std::size_t j = i + 1; j < rows.size() && rows[j].time < r.time + 1.f; ++j) {
                const float dot = std::abs(rows[j].qw * rows[j - 1].qw + rows[j].qx * rows[j - 1].qx + rows[j].qy * rows[j - 1].qy + rows[j].qz * rows[j - 1].qz);
                if (2.f * std::acos(std::min(1.f, dot)) / std::max(.01f, rows[j].time - rows[j - 1].time) > 5.5f) { ++out.flipsAfter; break; }
            }
        }
        if (dist < 125.f && local.z < -70.f) lastUnder = r.time;
        // A hit changes the ball's speed more than gravity and the 30 Hz sampling can.
        const Vec before{(r.bx - a.bx) / step, (r.by - a.by) / step, (r.bz - a.bz) / step};
        const Vec after{(c.bx - r.bx) / next, (c.by - r.by) / next, (c.bz - r.bz) / next + 650.f * (step + next) * .5f};
        if (dist < 230.f && length(after - before) > 250.f && r.time - lastTouch > .25f) { ++out.touches; lastTouch = r.time; }
        air = dist < 240.f && r.bz > 300.f ? air + step : 0.f;
        out.airCarry = std::max(out.airCarry, air);
        roof = dist < 200.f && local.z > 90.f && std::hypot(local.x, local.y) < 130.f && r.z < 120.f ? roof + step : 0.f;
        out.roofCarry = std::max(out.roofCarry, roof);
    }
    return out;
}

// Wherever a rep has to score, his ball goes into the goal in every demonstration of it, and a lesson lets it.
void goals()
{
    check(inGoalMouth({0.f, 5195.f, 93.f}) && !inGoalMouth({0.f, 5000.f, 93.f}) && !inGoalMouth({900.f, 5195.f, 93.f}), "the goal mouth");
    float y = netLine;
    for (int i = 0; i < 120; ++i) y += netFollowThrough(y, 3500.f) / 120.f;
    check(y > 5189.f && y <= 5190.f && netFollowThrough(5175.f, -200.f) == -200.f,
          "a scored shot carries on without starting a native replay or reversing a rebound");
    check(netPush({0.f, 5195.f, 93.f}, 0.f) == netSpeed, "a ball stopped on the line goes on into the net");
    check(netPush({0.f, 5195.f, 93.f}, 2000.f) == 2000.f && netPush({0.f, 5200.f, 93.f}, -900.f) == -900.f
              && netPush({0.f, 5500.f, 93.f}, 0.f) == 0.f, "a hard shot, a rebound off the net and a ball at the back are left alone");
    unsigned scoring = 0;
    for (std::size_t i = firstRecorded; i < firstLive; ++i) {
        const auto drill = static_cast<Drill>(i);
        if (!rules(drill).ball) continue;
        const auto report = play(drill, 120.f);
        if (std::ranges::none_of(report.results, [](const Result& r) { return r.check == Check::scored; })) continue;
        ++scoring;
        for (const bool replay : {false, true}) {
            if (replay && !demo::matchReplay(drill)) continue;
            bool in = false;
            for (float t = 0.f; t <= demo::duration(drill, replay) + .05f; t += 1.f / 120.f) {
                const auto pose = demo::sample(drill, t, false, replay);
                in |= inGoalMouth(pose.ball) && pose.ballVelocity.y > 0.f;
            }
            check(in, std::string(replay ? "the match replay" : "Sensei's run") + " puts the ball in: " + text::step(drill).title);
        }
    }
    check(scoring >= 6, "the shots that have to score were found");
}

// The match replays are what Sensei shows in lessons. Each one has to perform its mechanic.
void replayDemos()
{
    // The authored run reads as a single reset, so the lessons show the match.
    check(demo::matchReplay(Drill::chainFlip) && demo::matchReplay(Drill::doubleReset), "both double reset lessons show the match");
    for (std::size_t i = firstRecorded; i < firstLive; ++i) {
        const auto drill = static_cast<Drill>(i);
        const auto* cut = demo::matchReplay(drill);
        if (!cut) continue;
        const auto f = replayFacts(*cut);
        bool ok = true;
        switch (drill) {
        case Drill::wallTouch: ok = f.touches >= 1; break;
        case Drill::airCarry: ok = f.airCarry >= 2.f && f.goal; break;
        case Drill::airDribble: ok = f.airCarry >= 2.f && f.touches >= 1 && f.goal; break;
        case Drill::tapBoard: ok = f.board && f.touches >= 1; break;
        case Drill::tapRead: ok = f.board && f.touches >= 1 && f.goal; break;
        case Drill::doubleTap: ok = f.board && f.touches >= 2 && f.goal; break;
        case Drill::ceilingLand: ok = f.ceiling; break;
        case Drill::ceilingFlip: ok = f.ceiling && f.goal; break;
        case Drill::ceilingShot: ok = f.ceiling && f.touches >= 1 && f.goal; break;
        case Drill::resetWheels: ok = f.undersides >= 1; break;
        case Drill::resetUse: case Drill::flipReset: ok = f.undersides >= 1 && f.flipsAfter >= 1 && f.goal; break;
        case Drill::chainFlip: ok = f.undersides >= 2 && f.flipsAfter >= 2; break;
        case Drill::doubleReset: ok = f.undersides >= 2 && f.flipsAfter >= 2 && f.goal; break;
        case Drill::flickTurn: ok = f.roofCarry >= .5f; break;
        case Drill::flickFlip: case Drill::flick45: ok = f.roofCarry >= .5f && f.goal; break;
        default: ok = false; break; // A new replay needs its own rule here.
        }
        std::cout << "replay " << text::step(drill).title << ": under " << f.undersides << " flips " << f.flipsAfter << " touches " << f.touches
                  << " air " << f.airCarry << " roof " << f.roofCarry << " ceiling " << f.ceiling << " board " << f.board << " goal " << f.goal << '\n';
        check(ok, std::string("the match replay performs the mechanic: ") + text::step(drill).title);
    }
}

void guides()
{
    using namespace guide;
    Attempt attempt(Drill::speedFlip);
    auto s = suggest(attempt, {}, false, 1);
    check(s.ready && s.stick.y > .9f && s.roll == 1 && s.boost, "speed flip opens with forward, air roll and boost");
    Frame f = frameAt(Drill::speedFlip, 0.f);
    const auto& marks = demo::marksOf(Drill::speedFlip);
    for (float t = 0.f; t < marks.flip + .02f; t += 1.f / 120.f) { f = frameAt(Drill::speedFlip, t); attempt.update(f, 1.f / 120.f); }
    s = suggest(attempt, f, true, 1);
    check(s.stick.y < -.9f && s.stick.x == 0.f, "after the flip the guide snaps straight back");
    check(toKeys({.2f, -.9f}).y == -1.f && toKeys({.2f, -.9f}).x == 0.f, "keys follow the nearest direction");
    // Ahead and level: nothing to correct. Target to the right: stick right.
    Frame level;
    check(steerNose(level, level.forward, 0.f).size() < .05f, "on line asks for nothing");
    check(steerNose(level, unit(level.forward + level.right * .5f), 0.f).x > .5f, "target right, stick right");
    check(steerNose(level, unit(level.forward + level.up * .5f), 0.f).y < -.5f, "target above, stick back");
    // The push that lifts the nose turns over with the car.
    check(suggest(Attempt{Drill::rollLift}, level, true, 1).stick.y < -.9f, "wheels down, pull back");
    Frame over = level;
    over.up = {0.f, 0.f, -1.f};
    check(suggest(Attempt{Drill::rollLift}, over, true, 1).stick.y > .9f, "roof down, push forward");
    over.up = {1.f, 0.f, 0.f};
    check(suggest(Attempt{Drill::rollLift}, over, true, 1).stick.size() < .1f, "on its side, wait");
    check(suggest(Attempt{Drill::tornado}, {}, true, -1).stick.x == 1.f, "tornado pushes against the roll");
    check(helpFor(Drill::rollFlight, 0) == Help::full && helpFor(Drill::rollFlight, 2) == Help::off, "the guide fades");
}

void samples()
{
    for (std::size_t i = 0; i < drillCount; ++i) {
        const auto drill = static_cast<Drill>(i);
        if (dashRace(drill) || drill == Drill::ballRace) continue; // He drives those himself.
        Vec last = demo::sample(drill, 0.f).position;
        for (float t = 0.f; t < demo::duration(drill); t += 1.f / 120.f) {
            const auto pose = demo::sample(drill, t);
            const auto q = pose.rotation;
            check(std::abs(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z - 1.f) < .01f, "unit rotation");
            check(length(pose.position - last) < 30.f, std::string("no jump in the path: ") + text::step(drill).title);
            check(rules(drill).ball || (std::abs(pose.position.x) < 3600.f && std::abs(pose.position.y) < 4900.f), std::string("Sensei stays off the walls: ") + text::step(drill).title + std::to_string(pose.position.x) + " " + std::to_string(pose.position.y));
            check(recorded(drill) || length(pose.spin) < demo::flipSpin, "spin within the game's limit: " + std::string(text::step(drill).title) + " " + std::to_string(t) + " " + std::to_string(length(pose.spin)));
            last = pose.position;
        }
        check(rules(drill).ball || length(rules(drill).player.position - rules(drill).sensei.position) > 290.f, "the cars never start inside each other");
    }
}

// Runs the tutor the way the plugin does.
struct Lesson {
    Tutor tutor;
    Progress progress;
    Events seen;
    bool answersMisses = true;

    void wait(float seconds, Buttons buttons = {})
    {
        for (float t = 0.f; t < seconds; t += 1.f / 60.f) { tutor.update(1.f / 60.f, buttons, progress); collect(); }
    }
    void push(Buttons buttons) { wait(.5f); wait(.05f, buttons); wait(.05f); }
    void press(bool yes = true) { push({.confirm = yes, .again = !yes}); }
    void collect()
    {
        const auto e = tutor.takeEvents();
        seen.count |= e.count; seen.go |= e.go;
        seen.reset |= e.reset; seen.save |= e.save; seen.finished |= e.finished; seen.launch |= e.launch;
    }
    bool waiting() const { return tutor.scene() == Scene::ready || tutor.scene() == Scene::countdown; }
    void chooseSide() { while (tutor.scene() == Scene::side) push({.skip = true}); }
    void untilReady()
    {
        for (int i = 0; i < 12000 && !waiting(); ++i) tutor.scene() == Scene::side ? chooseSide() : tutor.scene() == Scene::talk ? press() : wait(1.f / 60.f);
        check(waiting(), std::string("the player gets the car: ") + text::step(tutor.drill()).title + " " + std::to_string(static_cast<int>(tutor.scene())));
    }
    void rep(const Change& change = {}, World world = {})
    {
        untilReady();
        const auto drill = tutor.drill();
        if (tutor.canStart()) {
            wait(5.f);
            check(tutor.scene() == Scene::ready && !tutor.step(frameAt(drill, .5f), 1.f / 120.f, {}, progress), "a race waits for Start");
            press();
        }
        if (tutor.scene() == Scene::countdown) {
            wait(2.5f);
            check(!tutor.step({}, 1.f / 120.f, {}, progress) && tutor.playerHeld(), "nobody goes before the count ends");
            wait(.6f);
        } else {
            wait(.4f);
            for (int i = 0; i < 40; ++i) tutor.step({}, 1.f / 120.f, {}, progress);
        }
        Frame push = frameAt(drill, 0.f);
        if (uprightRoute(drill)) push.boost = true;
        else if (rules(drill).launches) push.roll = 1.f;
        check(tutor.step(push, 1.f / 120.f, {}, progress), "the first input or the count starts the rep");
        for (float t = 0.f; tutor.scene() == Scene::moving && t < 12.f; t += 1.f / 120.f) {
            auto f = frameAt(drill, t);
            if (change) change(f, t);
            world.playerTouched |= (dashRace(drill) || drill == Drill::rollBall) && t > .8f;
            if (endsInCircle(drill)) world.hasTarget = true, world.target = demo::dribbleCircle(drill, false);
            if (drill == Drill::ballRace) world.goal = t > 3.f;
            // The recorded dribble has no shot at the end.
            world.goal |= recorded(drill) && rules(drill).ball && (f.ball.y > 5130.f || (drill == Drill::versusDribble && t > 3.f));
            tutor.step(f, 1.f / 120.f, world, progress);
        }
        collect();
        wait(1.f);
        if (answersMisses && tutor.scene() == Scene::result) wait(tutor.mode() == Mode::horse ? 3.2f : .7f); // A missed shot stays a little longer.
    }
};

// Sensei explains before he drives, waits for the button, and says nothing while he shows it.
void subtitles()
{
    for (std::size_t i = 0; i < drillCount; ++i) {
        const auto drill = static_cast<Drill>(i);
        if (drill == Drill::popReset) continue; // It walks through its steps first. flow() follows that.
        Lesson l;
        l.tutor.begin(Mode::lesson, rules(drill).mechanic, drill, l.progress);
        l.chooseSide();
        const auto first = l.tutor.line().words;
        l.wait(30.f);
        check(l.tutor.scene() == Scene::talk && l.tutor.line().words == first, "a line waits for the button");
        l.press();
        if (*text::step(drill).intro[1]) {
            check(l.tutor.scene() == Scene::talk && l.tutor.line().words == text::step(drill).intro[1], "the button brings the next line");
            l.press();
        }
        check(l.tutor.scene() != Scene::talk, "then the lesson goes on");
        const bool shown = l.tutor.scene() == Scene::demo;
        check(shown == (rules(drill).kind != Kind::scenario), "everything but a race is shown first");
        for (int frame = 0; frame < 6000 && !l.waiting(); ++frame) {
            check(l.tutor.line().words.empty(), "nothing covers the demonstration");
            l.wait(1.f / 60.f);
        }
        check(l.waiting() && l.tutor.line().words == text::step(drill).yourTurn, "then the player hears the inputs again");
    }
}

// The button a mechanic needs, then the side to learn it on.
void setup()
{
    Lesson l;
    l.tutor.hasRoll(false);
    l.tutor.begin(Mode::lesson, Mechanic::speedFlip, {}, l.progress);
    check(l.tutor.scene() == Scene::ready || l.tutor.scene() == Scene::side, "begin assumes a bind until it has read them");
    l.tutor.begin(Mode::lesson, Mechanic::speedFlip, {}, l.progress, false, false);
    check(l.tutor.scene() == Scene::bind && l.tutor.playerHeld(), "a missing air roll button comes first");
    l.wait(5.f);
    check(l.tutor.scene() == Scene::bind, "and waits");
    l.tutor.hasRoll(true);
    l.wait(.1f);
    check(l.tutor.scene() == Scene::side, "binding it moves on by itself");
    l.push({.back = true});
    check(l.tutor.scene() == Scene::talk && l.progress.rollSide == -1 && l.tutor.side() == -1 && l.seen.save, "the side is remembered");
    const auto rolling = [](const Tutor& tutor) { return demo::rollSide(tutor.drill(), tutor.mirrored()); };
    l.tutor.begin(Mode::lesson, Mechanic::speedFlip, Drill::speedFlip, l.progress);
    check(l.tutor.scene() == Scene::talk && rolling(l.tutor) == -1, "Sensei rolls to the player's side");
    l.progress.rollSide = 1;
    l.tutor.begin(Mode::lesson, Mechanic::speedFlip, Drill::speedFlip, l.progress);
    check(rolling(l.tutor) == 1, "either one");
    l.tutor.begin(Mode::lesson, Mechanic::wavedash, {}, l.progress, false, false);
    check(l.tutor.scene() == Scene::talk, "a mechanic without air roll asks for nothing");
    l.tutor.begin(Mode::lesson, Mechanic::stall, {}, l.progress, false, false);
    l.press();
    check(l.tutor.scene() == Scene::talk, "the bind can be skipped");
    // Every mechanic checks the buttons it is played with, one at a time.
    check(bindsFor(Mechanic::wavedash) == (bindJump | bindBoost), "a ground dash needs only jump and boost");
    check((bindsFor(Mechanic::flipReset) & bindCam) && (bindsFor(Mechanic::flipReset) & bindRoll), "a reset needs ball cam and air roll");
    check(bindsFor(Mechanic::dribble) & bindSlide, "a dribble turns with powerslide");
    l.tutor.begin(Mode::lesson, Mechanic::wavedash, {}, l.progress, true, true, bindAll & ~static_cast<unsigned>(bindBoost));
    check(l.tutor.scene() == Scene::bind && l.tutor.missing() == bindBoost, "a missing boost button comes first");
    l.tutor.hasBinds(bindAll);
    l.wait(.1f);
    check(l.tutor.scene() != Scene::bind, "binding it moves on by itself");
    l.tutor.begin(Mode::lesson, Mechanic::halfFlip, {}, l.progress, true, true, bindAll & ~static_cast<unsigned>(bindCam));
    check(l.tutor.scene() == Scene::talk, "ball cam is not needed for a ground move");
    l.tutor.begin(Mode::lesson, Mechanic::flipReset, {}, l.progress, true, true, bindAll & ~static_cast<unsigned>(bindCam));
    check(l.tutor.scene() == Scene::bind && l.tutor.missing() == bindCam, "ball cam is needed for a reset");
    // The stall ends in a real shot, like the others.
    check(drillsFor(Mechanic::stall).back() == Drill::versusStall && versus(Drill::versusStall) && runOf(Drill::versusStall) == Drill::doubleReset,
          "the stall closes with a double reset against Sensei");
    check(!play(Drill::versusStall, 120.f).clean(), "a double reset with flips only is not the stall's shot");
    for (const auto side : {false, true})
        for (float at = 0.f; at < demo::duration(Drill::speedFlip); at += .05f) {
            const auto a = demo::sample(Drill::speedFlip, at), b = demo::sample(Drill::speedFlip, at, true);
            const auto from = demo::sample(Drill::speedFlip, 0.f).position.x;
            check(std::abs(a.position.x - from + b.position.x - from) < .01f && a.roll == -b.roll && a.stickX == -b.stickX, "a mirrored run keeps its lane");
            (void)side;
        }
}

// The steps the lessons are made of, after the first full playtest.
void lessonSteps()
{
    using enum Drill;
    check(drillsFor(Mechanic::speedFlip) == std::vector<Drill>{frontFlip, rollFlip, rollCancel, speedBoost, speedFlip, beatClock, kickoff}, "the speed flip adds one thing at a time");
    check(drillsFor(Mechanic::dribble) == std::vector<Drill>{catchBall, rollCatch, carry, dribbleTurn, dribble, versusDribble}, "a falling ball, a rolling ball, then the carry");
    check(drillsFor(Mechanic::flick45) == std::vector<Drill>{flickSet, flickTurn, flickFlip, flickLand, flick45, versus45}, "the flick lands before it is put together");
    check(drillsFor(Mechanic::fastAerial) == std::vector<Drill>{aerialTilt, tapJump, aerialBoth, fastAerial, highBall}, "boost joins the fast aerial third");

    for (auto drill : {rollCatch, flickLand}) expectClean(drill);
    expectClean(aerialBoth);
    expectFault(aerialBoth, Check::boostWithJump, "no boost", [](Frame& f, float) { f.boost = false; });
    for (auto drill : {aerialTilt, tapJump}) check(play(drill, 120.f, [](Frame& f, float) { f.boost = false; }).clean(), "the first fast aerial steps need no boost");
    expectFault(rollCatch, Check::catchRoof, "the ball rolls away", [](Frame& f, float t) { if (t > 1.3f) f.ball.z = 93.f, f.ball.y = f.position.y + 600.f; });
    expectFault(flickLand, Check::rolled, "no air roll", [](Frame& f, float) { f.roll = 0.f; });
    expectFault(flickLand, Check::wheelsDown, "lands on the roof", [](Frame& f, float t) { if (t > 1.6f) f.up.z = -1.f; });

    // Sensei comes down on his wheels, or on his roof when that is the step.
    for (auto drill : {frontFlip, rollFlip, rollCancel, speedBoost, speedFlip, rollLanding, halfFlipBoost, halfFlip, aerialTilt, tapJump, aerialBoth, fastAerial,
                       flickTurn, flickFlip, flickLand, flick45}) {
        const auto end = demo::sample(drill, demo::duration(drill));
        const auto up = demo::rotate(end.rotation, {0.f, 0.f, 1.f});
        check(end.position.z < 25.f && up.z > .97f, std::string("Sensei lands: ") + text::step(drill).title);
    }
    const auto roof = demo::sample(flipCancel, demo::duration(flipCancel));
    check(roof.position.z < 45.f && demo::rotate(roof.rotation, {0.f, 0.f, 1.f}).z < -.97f, "the cancel on its own ends on the roof");

    // The rolling ball stays on the ground on its way up the wall.
    for (float t = 0.f; t < demo::duration(ceilingRoll); t += .05f)
        if (const auto pose = demo::sampleRun(ceilingRoll, t); pose.ball.x < 3000.f) check(pose.ball.z < 97.f, "the ball rolls to the wall without a bounce");

    // A pop has to leave the wall and stay under the ceiling.
    const auto pop = [](float away, float up) {
        return [=](Frame& f, float t) { if (t > .89f) f.ballVelocity = {-away, f.ballVelocity.y, up}; };
    };
    expectFault(ceilingPop, Check::popHard, "too hard", pop(700.f, 1300.f));
    expectFault(ceilingPop, Check::popHard, "too far out", pop(1600.f, 800.f));
    expectFault(ceilingPop, Check::popSoft, "too soft", pop(400.f, 250.f));
    for (auto drill : {ceilingLand, ceilingShot}) {
        const float hit = drill == ceilingLand ? 1.5f : 3.7f;
        expectFault(drill, Check::ballCeiling, "the ball hits the ceiling", [=](Frame& f, float t) {
            if (t > hit) f.ball.z = 1945.f, f.ballVelocity.z = t < hit + .03f ? 400.f : -300.f; });
    }
    expectFault(ceilingLand, Check::cleanSetup, "the ball is long gone", [](Frame& f, float t) { if (t > 1.9f) f.ball.x -= 1500.f; });

    // The finish begins on the ceiling with a high ball, for Sensei too.
    for (const bool mirrored : {false, true}) {
        const auto start = demo::playerStart(ceilingFlip, mirrored);
        check(start.position.z > 1990.f && start.ball.z > 1700.f && start.ballVelocity.z > 150.f && length(start.ball - start.position) < 500.f, "the finish starts on the ceiling with a high ball");
    }
    // He hits it and stays on the wall. The jump is the next step.
    for (float t = 0.f; t < demo::duration(ceilingPop); t += .02f) {
        const auto pose = demo::sampleRun(ceilingPop, t);
        check(pose.grounded && !pose.jump, "Sensei keeps his wheels on the wall for the pop");
    }
    check(demo::sampleRun(ceilingPop, demo::duration(ceilingPop)).position.z > 600.f, "and is up the wall at the end");
    // He rolls it up the wall on its way to the goal, not straight at the wall.
    const auto rollFrom = demo::sampleRun(ceilingRoll, 0.f).ball, rollTo = demo::sampleRun(ceilingRoll, demo::duration(ceilingRoll)).ball;
    check(rollTo.y - rollFrom.y > 1500.f && rollTo.z > 550.f, "the wall roll heads for the net");

    // Sensei and the player always start a step from the same place, with the ball in the same place.
    for (const auto& node : path) for (const auto drill : drillsFor(node.mechanic)) {
        if (rules(drill).kind == Kind::scenario && !versus(drill)) continue; // A race has two lanes.
        for (const bool mirrored : {false, true}) {
            Tutor tutor;
            Progress progress;
            tutor.begin(Mode::lesson, node.mechanic, drill, progress);
            const auto his = demo::sample(drill, 0.f, mirrored, tutor.replayDemo());
            const auto mine = recorded(drill) ? demo::playerStart(drill, mirrored) : demo::Pose{.position = rules(drill).launches ? playerSpawn(drill).launchPosition : playerSpawn(drill).position};
            check(length(his.position - mine.position) < 25.f && (!rules(drill).ball || length(his.ball - mine.ball) < 1.f), std::string("the same start: ") + text::step(drill).title);
        }
    }

    // The half flip has to be one, and the goal has to follow it.
    const auto racing = [](const Change& change, World world) {
        Attempt attempt(ballRace);
        for (float t = 0.f; t < 12.5f; t += 1.f / 120.f) {
            auto f = frameAt(halfFlip, t);
            if (change) change(f, t);
            world.goal |= t > 3.f && world.playerTouched;
            if (attempt.update(f, 1.f / 120.f, world)) break;
        }
        return attempt.report();
    };
    check(racing({}, {.playerTouched = true}).clean(), "a goal after a half flip counts");
    const auto turned = racing([](Frame& f, float) { f.dodging = false; }, {.playerTouched = true});
    check(turned.firstFault() && turned.firstFault()->check == Check::halfFlipped, "a goal without one does not");
    check(!racing({}, {.playerTouched = false}).clean(), "no goal, no win");

    // Beat the clock: a real speed flip, and the ball in time.
    const auto late = play(beatClock, 120.f);
    check(late.firstFault() && late.firstFault()->check == Check::clock, "a good speed flip that never reaches the ball is out of time");

    // It is about as strict as Musty's pack: a run without a flip never makes it, and there is a tenth to spare on a perfect one.
    check(beatClockSeconds >= 1.95f && beatClockSeconds < 2.04f && rules(beatClock).reps == 3 && !countsDown(beatClock), "the clock starts with the player and asks for a real speed flip");

    // Slow motion is for the hard inputs only.
    for (auto drill : {flipCancel, rollCancel, airCarry, resetWheels, resetUse, chainFlip, aerialBoth}) check(slowDemo(drill), "a hard step is shown again slowly");
    for (auto drill : {ceilingRoll, ceilingPop, ceilingJump, ceilingLand, ceilingFlip}) check(!slowDemo(drill) && repSpeed(drill, 0) == 1.f, "the easy ceiling steps keep their real timing");
    check(repSpeed(ceilingShot, 0) == .75f && repSpeed(ceilingShot, 1) == 1.f, "the first full ceiling shots are in slow motion");

    // The full steps and the easy ones are shown once, at full speed.
    for (auto drill : {frontFlip, backflip, flickTurn, flick45, dribble, carry, ceilingPop, ceilingFlip, ceilingShot}) {
        check(!slowDemo(drill), "no slow replay");
        Lesson l;
        l.tutor.begin(Mode::lesson, rules(drill).mechanic, drill, l.progress);
        l.chooseSide();
        bool slow = false;
        for (int i = 0; i < 12000 && !l.waiting(); ++i) { slow |= l.tutor.slow(); l.tutor.scene() == Scene::talk ? l.press() : l.wait(1.f / 60.f); }
        l.push({.back = true});
        slow |= l.tutor.slow();
        l.untilReady();
        for (int i = 0; i < 3; ++i) l.rep([](Frame& f, float t) { f.dodging = false; f.pitch = 0.f; f.jump = t < .02f; f.forward = {0.f, 1.f, 0.f}; if (t > .5f) f.ball = {0.f, 0.f, 93.f}; });
        slow |= l.tutor.slow();
        check(!slow, std::string("Sensei never slows down for: ") + text::step(drill).title);
    }

    // Beating the clock is not a win against Sensei, so it never speeds up his kickoff.
    Lesson clock;
    clock.tutor.begin(Mode::lesson, Mechanic::speedFlip, beatClock, clock.progress);
    clock.chooseSide();
    clock.untilReady();
    const float before = clock.tutor.senseiDelay();
    for (int i = 0; i < 2; ++i) clock.rep({}, {.playerTouched = false});
    check(clock.progress.of(Mechanic::speedFlip).wins == 0 && clock.tutor.senseiDelay() == before, "the clock counts no wins");

    // The circle is somewhere the player has to steer to, and Sensei drives through it.
    for (auto drill : {carry, dribbleTurn, dribble}) {
        const auto start = demo::sampleRun(drill, 0.f, false).position, circle = demo::dribbleCircle(drill, false);
        check(length(circle - start) > 1500.f && length(circle - start) < 4500.f, "the circle is close enough for a first dribble");
        check(std::abs(demo::dribbleCircle(drill, true).x + circle.x) < 1.f, "and mirrors with the run");
        // Sensei really carries it, so playback can leave the ball on his roof, and the demo stops inside the circle.
        int rides = 0, samples = 0;
        for (float t = drill == dribbleTurn ? 0.f : 1.f; t < demo::circleTime(drill); t += .05f, ++samples) {
            const auto pose = demo::sampleRun(drill, t, true);
            rides += demo::riding(pose.position, pose.ball, pose.ballVelocity);
        }
        check(samples > 20 && rides > samples * 9 / 10, "the ball rides on his car");
        Lesson shown;
        shown.tutor.begin(Mode::lesson, Mechanic::dribble, drill, shown.progress);
        float last = 0.f;
        for (int i = 0; i < 12000 && !shown.waiting(); ++i) {
            if (shown.tutor.scene() == Scene::side) shown.chooseSide();
            else if (shown.tutor.scene() == Scene::talk) shown.press();
            else shown.wait(1.f / 60.f);
            if (shown.tutor.scene() == Scene::demo) last = std::max(last, shown.tutor.senseiTime().value_or(0.f));
        }
        check(last > demo::circleTime(drill) - .1f && last < demo::duration(drill), "the demo ends in the circle");
    }
}

// Sensei in goal for a player trying a mechanic for the first time.
void keeper()
{
    const Vec home{0.f, 4700.f, 17.f}, out{0.f, -1.f, 0.f};
    const auto keep = [&](Drill drill, Vec ball, Vec going = {}, Vec velocity = {}, unsigned wins = 0) { return keepGoal(drill, wins, home, velocity, out, ball, going); };
    check(keep(Drill::versusDribble, {0.f, -2000.f, 150.f}).throttle == 0.f, "he waits while the ball is far away");
    check(keep(Drill::versusDribble, {0.f, 3000.f, 150.f}).throttle > 0.f, "he comes for a dribble");
    check(keep(Drill::versusDribble, {0.f, 3000.f, 150.f}, {}, {0.f, -900.f, 0.f}).throttle < 0.f, "but slowly");
    check(keep(Drill::versusDribble, {0.f, 3000.f, 150.f}, {}, {0.f, -900.f, 0.f}, 4).throttle > 0.f, "and faster once he has lost a few");
    check(keep(Drill::versusDribble, {0.f, 4000.f, 400.f}, {}, {0.f, -700.f, 0.f}).throttle < 0.f, "a flick over him is a goal: he never jumps and stops");
    check(keep(Drill::versusDribble, {0.f, 4900.f, 93.f}, {}, {0.f, -700.f, 0.f}).throttle < 0.f, "so is a ball that is past him");
    // Facing -Y his right is +X, and right is positive steering.
    check(keep(Drill::versus45, {900.f, 3000.f, 93.f}).steer > 0.f && keep(Drill::versus45, {-900.f, 3000.f, 93.f}).steer < 0.f, "he steers at the ball");
    // The ceiling shot: he shades over, goes where it is headed and jumps once it is close and low enough.
    check(keep(Drill::versusCeiling, {2500.f, 1500.f, 1400.f}, {-900.f, 1300.f, 0.f}).throttle > 0.f, "he moves while the ball is still in the air");
    const auto shot = [&](float x, float z) { return keep(Drill::versusCeiling, {x, 3900.f, z}, {0.f, 2200.f, 0.f}); };
    // Side on, he rolls forwards to one side and back to the other.
    const auto across = [&](float x) { return keepGoal(Drill::versusCeiling, 0, home, {}, {1.f, 0.f, 0.f}, {x, 3900.f, 900.f}, {0.f, 2200.f, 0.f}); };
    check(across(700.f).throttle > 0.f && across(-700.f).throttle < 0.f, "he goes to the side it is headed for");
    check(shot(100.f, 330.f).jump && !shot(100.f, 900.f).jump && !shot(700.f, 330.f).jump, "he jumps only for one he can reach");
    for (auto drill : {Drill::ballRace, Drill::versusDribble, Drill::versus45, Drill::versusCeiling, Drill::versusFront, Drill::versusMusty, Drill::versusGround}) check(easyKeeper(drill), "the first goals are against the easy keeper");
    check(!easyKeeper(Drill::versusReset) && !easyKeeper(Drill::kickoff), "the others keep the practice bot");
}

// The bar that shows when to cancel, for Sensei and for the player.
void cue()
{
    using State = CancelCue::State;
    for (auto drill : {Drill::flipCancel, Drill::rollLanding, Drill::halfFlip, Drill::rollCancel, Drill::speedBoost, Drill::speedFlip, Drill::beatClock}) {
        const auto& marks = demo::marksOf(drill);
        bool now = false, good = false;
        float last = -1.f;
        for (float t = 0.f; t < demo::duration(drill); t += 1.f / 120.f) {
            const auto c = cancelCue(drill, t);
            check(c.state != State::early && c.state != State::late, "Sensei cancels on time");
            now |= c.state == State::now;
            good |= c.state == State::good;
            check(c.state == State::none || c.marker >= last - .001f, "the marker only moves forward");
            last = c.state == State::none ? -1.f : c.marker;
            if (c.state == State::good) check(c.marker >= c.from && c.marker <= c.to && t >= marks.cancel - .001f, "the marker stops in the bright part");
        }
        check(now && good, std::string("the cue calls the cancel: ") + text::step(drill).title);
    }
    check(cancelCue(Drill::halfFlip, .2f, .1f, -1.f).state == State::ready && cancelCue(Drill::halfFlip, .4f, .3f, -1.f).state == State::now
          && cancelCue(Drill::halfFlip, .6f, .5f, -1.f).state == State::late, "get ready, now, too late");
    check(cancelCue(Drill::halfFlip, .3f, .2f, .05f).state == State::early && cancelCue(Drill::halfFlip, .5f, .4f, .3f).state == State::good, "the player's own timing");
    check(cancelCue(Drill::speedFlip, .05f, -1.f, -1.f).state == State::ready, "the speed flip's bar starts at the first jump");
    check(cancelCue(Drill::backflip, .2f, .3f, -1.f).state == State::none && cancelCue(Drill::frontFlip, .4f).state == State::none
          && cancelCue(Drill::flick45, .4f).state == State::none, "no cue where nothing is cancelled");
}

void flow()
{
    for (bool high : {false, true}) {
        Lesson shot;
        shot.answersMisses = false;
        shot.tutor.begin(Mode::lesson, Mechanic::flick45, Drill::flick45, shot.progress);
        shot.rep([high](Frame& f, float t) {
            if (t > 3.35f) {
                f.ball = {0.f, high ? 5020.f : 4500.f, high ? 780.f : 100.f};
                f.ballVelocity = {0.f, -900.f, -100.f};
            }
        });
        check(shot.tutor.scene() == Scene::result && !shot.tutor.towards()
            && shot.tutor.line().words.find(high ? "went high" : "right movement") != std::string::npos,
            "a clean flick that misses gets aim feedback and no credit: " + shot.tutor.line().words);
    }
    Lesson l;
    l.tutor.begin(Mode::lesson, Mechanic::halfFlip, {}, l.progress);
    check(l.tutor.scene() == Scene::talk && l.tutor.drill() == Drill::backflip, "the lesson opens on step one");
    check(watchesSensei(l.tutor.scene(), l.tutor.drill()) && watchesSensei(Scene::bind, Drill::backflip)
              && watchesSensei(Scene::side, Drill::backflip) && watchesSensei(Scene::demo, Drill::backflip)
              && watchesSensei(Scene::talk, Drill::flick45) && !watchesSensei(Scene::demo, Drill::flick45)
              && !watchesSensei(Scene::ready, Drill::backflip) && !watchesSensei(Scene::moving, Drill::backflip)
              && !watchesSensei(Scene::talk, Drill::race) && !watchesSensei(Scene::demo, Drill::race),
          "Ball Cam follows Sensei through the briefing and no-ball demo, then returns to the drill camera");
    check(l.tutor.playerHeld() && !l.tutor.canGoBack(), "the first step has nothing before it");
    l.press(); l.press();
    check(l.tutor.scene() == Scene::demo, "Sensei demonstrates after explaining");
    l.wait(.8f);
    check(l.tutor.senseiTime().has_value() && !l.tutor.playerHeld(), "the player can drive while Sensei demonstrates");
    l.press(); l.press(false);
    check(l.tutor.scene() == Scene::demo, "jump and boost never skip the demonstration");
    l.seen = {};
    for (int i = 0; i < 4000 && !l.tutor.slow(); ++i) {
        l.tutor.update(1.f / 60.f, {}, l.progress);
        const auto e = l.tutor.takeEvents();
        if (l.tutor.slow()) check(e.reset, "both cars go back for the slow replay");
    }
    l.push({.skip = true});
    check(l.tutor.scene() == Scene::ready, "Skip ends the demonstration");
    l.untilReady();
    // Input already held when the car is handed over must not start the rep.
    Frame held;
    held.boost = true;
    for (int i = 0; i < 200; ++i) l.tutor.step(held, 1.f / 120.f, {}, l.progress);
    l.wait(.5f);
    check(!l.tutor.step(held, 1.f / 120.f, {}, l.progress), "a held button does not start the rep");
    l.rep();
    check(l.tutor.clean() == 1 && l.tutor.scene() == Scene::ready && l.tutor.line().tone == Tone::good, "one clean rep counts");
    l.rep([](Frame& f, float) { f.dodging = false; });
    check(l.tutor.clean() == 1 && l.tutor.line().tone == Tone::fix, "a miss keeps the count and explains itself");
    l.rep();
    check(l.tutor.asking() && l.tutor.playerHeld(), "enough clean reps bring the choice, with the car held");
    Tutor copy = l.tutor;
    for (int i = 0; i < 120; ++i) copy.update(1.f / 60.f, {.confirm = true}, l.progress);
    // (the first update here is a fresh press that comes too early to count)
    check(copy.asking(), "a press made as the choice appears does not answer it");
    l.press(false);
    check(l.tutor.scene() == Scene::ready && l.tutor.drill() == Drill::backflip, "keep practicing stays on the step");
    l.rep(); l.rep();
    l.press();
    check(l.tutor.drill() == Drill::flipCancel && l.progress.of(Mechanic::halfFlip).steps == 1, "continue moves on and is saved");
    l.push({.back = true});
    check(l.tutor.drill() == Drill::backflip && l.tutor.scene() == Scene::talk, "back opens the previous step");
    check(l.progress.of(Mechanic::halfFlip).steps == 1 && l.tutor.canGoForward(), "going back loses nothing");
    l.push({.skip = true});
    check(l.tutor.drill() == Drill::flipCancel && !l.tutor.canGoForward(), "a finished step can be passed, a new one can't");

    l.untilReady();
    check(l.tutor.canRewatch() && !l.tutor.canGoBack(), "a waiting player can see the step again");
    l.push({.back = true});
    check(l.tutor.scene() == Scene::demo && l.tutor.slow() && l.tutor.drill() == Drill::flipCancel, "and gets the slow replay");
    check(l.tutor.canGoBack(), "from there the same button goes back a step");
    l.untilReady();
    check(l.tutor.gameSpeed() == .5f, "a hard step starts in slow motion");
    l.rep();
    check(l.tutor.gameSpeed() == .75f && l.tutor.line().words == text::faster, "a clean rep speeds it up");
    l.rep();
    check(l.tutor.gameSpeed() == 1.f && l.tutor.line().words == text::fullSpeed, "the last rep is at full speed");
    for (int i = 0; i < 3; ++i) l.rep([](Frame& f, float) { f.dodging = false; });
    check(l.tutor.scene() == Scene::demo && l.tutor.slow(), "three misses bring Sensei back, slowly");
    check(l.tutor.gameSpeed() == 1.f, "demonstrations have their own slow motion");
    l.untilReady();
    check(l.tutor.gameSpeed() == .75f, "and the step slows down again");

    for (int guard = 0; guard < 80 && l.tutor.drill() != Drill::race; ++guard) l.tutor.asking() ? l.press() : l.rep();
    check(l.progress.of(Mechanic::halfFlip).mastered, "the full mechanic in a row lights the node");
    check(l.tutor.drill() == Drill::race, "then a real situation");
    l.untilReady();
    const float first = l.tutor.senseiDelay();
    check(l.tutor.scene() == Scene::ready && l.tutor.canStart() && !l.tutor.count(), "the last line leaves the race waiting for Start");
    l.press();
    check(l.tutor.scene() == Scene::countdown && l.tutor.count() == 3, "pressing Start begins the countdown");
    l.seen = {};
    l.rep();
    check(l.seen.count && l.seen.go, "every number and the start have a sound");
    check(l.progress.raceBest > 1.f && l.tutor.senseiDelay() < first, "winning saves the time and speeds Sensei up");
    l.press();
    check(l.tutor.drill() == Drill::ballRace, "the next situation follows");
    for (int i = 0; i < 2; ++i) l.rep({}, {.playerTouched = true, .goal = true});
    check(l.tutor.asking() && l.tutor.lastDrill(), "the last choice ends the lesson");
    l.seen = {};
    l.press();
    check(l.seen.finished && l.progress.of(Mechanic::halfFlip).steps == 7, "finishing returns to the Lab");

    // A missed shot stays on screen long enough to see, then the next one is ready without a button.
    Lesson miss;
    miss.answersMisses = false;
    miss.tutor.begin(Mode::practice, Mechanic::flipReset, {}, miss.progress);
    const Change neverTouches = [](Frame& f, float) { f.touching = false; };
    miss.rep(neverTouches);
    check(miss.tutor.scene() == Scene::result && miss.tutor.line().tone == Tone::fix, "a miss is shown for a moment");
    miss.wait(.6f);
    check(miss.tutor.scene() == Scene::ready && miss.tutor.line().tone == Tone::fix, "then it goes back to the start by itself, still saying what went wrong");
    miss.wait(30.f);
    check(miss.tutor.scene() == Scene::ready && miss.tutor.line().tone == Tone::fix, "and the player takes as long as they like to start");
    miss.rep(neverTouches);
    miss.tutor.restart();
    miss.wait(.1f);
    check(miss.tutor.scene() == Scene::ready, "so does resetting the car");
    miss.rep();
    check(miss.tutor.scene() == Scene::ready && miss.tutor.clean() == 1, "a clean shot moves on by itself");

    // A finished step opens the next one by itself. The end of a lesson waits, and names what was learned.
    Lesson onward;
    onward.tutor.begin(Mode::lesson, Mechanic::halfFlip, {}, onward.progress);
    for (int i = 0; i < 8 && !onward.tutor.asking(); ++i) onward.rep();
    check(onward.tutor.asking() && onward.tutor.movesOnIn().value_or(0.f) > 2.f, "a finished step counts down");
    onward.wait(Tutor::offerSeconds + .1f);
    check(onward.tutor.drill() == Drill::flipCancel && onward.tutor.scene() == Scene::talk && onward.progress.of(Mechanic::halfFlip).steps == 1, "then the next step opens and is saved");
    onward.tutor.begin(Mode::lesson, Mechanic::flipReset, Drill::versusReset, onward.progress);
    for (int i = 0; i < 6 && !onward.tutor.asking(); ++i) onward.rep();
    check(onward.tutor.lastDrill() && onward.tutor.line().words == "Now you can flip reset. Try it in a real game.", "the last line names the mechanic: " + onward.tutor.line().words);
    onward.wait(60.f);
    check(onward.tutor.asking(), "the end of a lesson waits for the player");
    check(text::closing(Mechanic::ceilingShot) == "Now you can ceiling shot. Try it in a real game." && text::closing(Mechanic::fastAerial) == "Now you can hit a fast aerial. Try it in a real game.", "every mechanic reads right");

    // The full pop reset shows the setup, the reset and the pop before the whole thing.
    Lesson pop;
    pop.tutor.begin(Mode::lesson, Mechanic::popReset, Drill::popReset, pop.progress);
    std::vector<Drill> shown;
    for (int i = 0; i < 12000 && !pop.waiting(); ++i) {
        const auto scene = pop.tutor.scene();
        if (scene == Scene::demo && (shown.empty() || shown.back() != pop.tutor.drill())) shown.push_back(pop.tutor.drill());
        scene == Scene::talk ? pop.press() : pop.wait(1.f / 60.f);
    }
    check(shown == std::vector<Drill>{Drill::popWall, Drill::popWheels, Drill::popFlip, Drill::popReset}
              && pop.tutor.drill() == Drill::popReset && !pop.tutor.walkingThrough(), "the full pop reset shows each step, then all of it");
    Lesson skipping;
    skipping.tutor.begin(Mode::lesson, Mechanic::popReset, Drill::popReset, skipping.progress);
    check(skipping.tutor.drill() == Drill::popWall && !skipping.tutor.canGoBack() && !skipping.tutor.canGoForward(), "it opens on the setup");
    for (int i = 0; i < 12 && skipping.tutor.scene() == Scene::talk; ++i) skipping.press();
    check(skipping.tutor.scene() == Scene::demo, "Sensei shows the setup");
    skipping.push({.skip = true});
    check(skipping.tutor.scene() == Scene::talk && skipping.tutor.drill() == Drill::popWheels, "Skip goes to the next part");

    // Three in a row really means in a row.
    Lesson streak;
    streak.tutor.begin(Mode::lesson, Mechanic::speedFlip, Drill::speedFlip, streak.progress);
    streak.rep(); streak.rep();
    streak.rep([](Frame& f, float) { f.boost = false; });
    check(streak.tutor.clean() == 0 && !streak.progress.of(Mechanic::speedFlip).mastered, "a miss breaks the row");
    for (int i = 0; i < 3; ++i) streak.rep();
    check(streak.progress.of(Mechanic::speedFlip).mastered && streak.tutor.asking(), "three in a row masters it");

    // The lift slows down while the stick is wrong, and asks for three reps at full speed.
    Lesson lift;
    lift.tutor.begin(Mode::lesson, Mechanic::airRoll, Drill::rollLift, lift.progress);
    lift.untilReady();
    check(lift.tutor.waits() && lift.tutor.gameSpeed() == .5f, "the first rep is slow and waits for the player");
    unsigned fast = 0;
    for (int i = 0; i < 5; ++i) { lift.untilReady(); fast += lift.tutor.gameSpeed() == 1.f; check(!lift.tutor.asking(), "five reps"); lift.rep(); }
    check(fast == 3 && lift.tutor.asking(), "three of them at full speed");

    for (auto drill : {Drill::rollPuzzle, Drill::ringInverted, Drill::rollFlight}) {
        Attempt left(drill, true);
        for (float t = 0.f; t < 8.f && !left.ended; t += 1.f / 120.f)
            left.update(frameAt(drill, t, false, true), 1.f / 120.f);
        check(left.ended && left.rollSide < 0 && left.report().clean(), "the mirrored demo solves the left-roll exercise");
    }
    // The car in the wall is turned the way that has to be matched, clear of the player's, and fits in the wall.
    for (int side : {-1, 1}) for (unsigned i = 0; i < Cutout::count; ++i) {
        const auto want = Cutout{.matched = i}.target(side);
        const auto q = facing(want.nose, want.roof);
        const Vec nose{1.f - 2.f * (q.y * q.y + q.z * q.z), 2.f * (q.x * q.y + q.w * q.z), 2.f * (q.x * q.z - q.w * q.y)};
        const Vec roof{2.f * (q.x * q.z + q.w * q.y), 2.f * (q.y * q.z - q.w * q.x), 1.f - 2.f * (q.x * q.x + q.y * q.y)};
        check(length(nose - want.nose) < .001f && length(roof - want.roof) < .001f, "the car in the wall shows the pose to match");
    }
    check(Cutout::wall.y - Cutout::reach > 200.f, "the player's car stays clear of the wall");
    // The landing step takes turns between the ground and the wall, and throws the car by itself.
    Lesson save;
    save.tutor.begin(Mode::practice, Mechanic::airRoll, Drill::rollSave, save.progress);
    save.untilReady();
    check(!save.tutor.atWall() && save.tutor.launch().roof.z < 0.f, "the first rep goes to the ground, roof first");
    save.rep();
    save.untilReady();
    check(save.tutor.atWall() && save.tutor.launch().roof.x > 0.f, "a clean one goes to the wall next");
    // Nobody races for the floating ball, so a clean hit is not praised as a race won.
    Lesson floating;
    floating.tutor.begin(Mode::lesson, Mechanic::airRoll, Drill::rollBall, floating.progress);
    floating.rep();
    check(floating.tutor.clean() == 1, "hitting the floating ball counts");
    for (const auto* line : text::scenarioPraise) check(floating.tutor.line().words.find(line) == std::string::npos, "no race talk for the floating ball");
    // No timer or button-only shortcut. A match needs a roll and a stable nose and roof.
    for (int side : {-1, 1}) {
        Attempt a(Drill::rollPuzzle);
        Frame f;
        f.grounded = false;
        f.roll = static_cast<float>(side);
        for (int i = 0; i < 900; ++i) a.update(f, 1.f / 60.f);
        check(!a.ended && !a.cutout.matched, "unlimited time to find the first opening");
        for (unsigned i = 0; i < Cutout::count; ++i) {
            const auto target = a.cutout.target(side);
            f.forward = target.nose;
            f.up = target.roof;
            f.right = cross(f.up, f.forward);
            f.spin = f.forward * 5.f;
            f.roll = static_cast<float>(side);
            for (int t = 0; t < 20; ++t) a.update(f, 1.f / 60.f);
            check(a.cutout.matched == i, "spinning past the target cannot count");
            f.roll = 0.f;
            f.spin = {};
            for (int t = 0; t < 15; ++t) a.update(f, 1.f / 60.f);
            check(a.cutout.matched == i + 1, "steady alignment accepts either side");
        }
        check(a.ended && a.report().clean(), "three stable matches finish the step");
    }
    check(drillsFor(Mechanic::airRoll) == std::vector<Drill>{Drill::rollSave, Drill::tornado, Drill::ringStraight,
        Drill::ringInverted, Drill::rollPuzzle, Drill::ringBend, Drill::rollBall, Drill::rollFlight}, "air roll lesson order");
    check(repSpeed(Drill::rollCircle, 0) == .5f && repSpeed(Drill::rollCircle, 1) == .75f && repSpeed(Drill::rollCircle, 2) == 1.f, "the circle speeds up");

    Lesson turn;
    turn.tutor.begin(Mode::lesson, Mechanic::flick45, Drill::flickTurn, turn.progress);
    turn.chooseSide();
    for (int i = 0; i < 12 && turn.tutor.scene() == Scene::talk; ++i) turn.press();
    check(turn.tutor.scene() == Scene::demo && !turn.tutor.slow(), "Turn sideways starts with a full-speed demonstration.");
    turn.wait(demo::duration(Drill::flickTurn, turn.tutor.replayDemo()) + 3.f);
    check(turn.tutor.scene() == Scene::ready && turn.tutor.gameSpeed() == 1.f,
          "Turn sideways goes straight from the demonstration to full-speed practice.");
    check(repSpeed(Drill::mustyTilt, 0) == .5f && repSpeed(Drill::mustyTilt, 1) == 1.f,
          "A slow-start step with two reps still ends at full speed.");

    Lesson air;
    air.tutor.begin(Mode::practice, Mechanic::airRoll, {}, air.progress);
    air.rep();
    check(air.seen.launch, "air drills launch when air roll is held");
    for (int i = 0; i < 5; ++i) air.rep();
    check(!air.tutor.asking(), "practice never interrupts");

    // Every new mechanic can be learned from the first line to the last.
    for (std::size_t m = static_cast<std::size_t>(Mechanic::wavedash); m < mechanicCount; ++m) {
        Lesson whole;
        const auto mechanic = static_cast<Mechanic>(m);
        whole.tutor.begin(Mode::lesson, mechanic, {}, whole.progress);
        // The stall's last shot spends every flip but the finishing one on a stall: no direction, rolling against the turn.
        const auto stalling = [](Drill drill) -> Change {
            int total = 0;
            for (float t = 0.f, was = 0.f; t < 20.f; t += 1.f / 120.f) {
                const bool now = frameAt(drill, t).dodging;
                total += now && was == 0.f;
                was = now ? 1.f : 0.f;
            }
            return [total, edges = 0, was = false](Frame& f, float) mutable {
                edges += f.dodging && !was;
                was = f.dodging;
                if (f.dodging && edges < total) f.dodgeForward = f.dodgeSide = f.pitch = 0.f, f.roll = 1.f, f.yaw = -1.f;
            };
        };
        for (int guard = 0; guard < 60 && !whole.seen.finished; ++guard)
            whole.tutor.asking() ? whole.press() : whole.rep(whole.tutor.drill() == Drill::versusStall ? stalling(Drill::versusStall) : Change{});
        check(whole.seen.finished && whole.progress.of(mechanic).mastered && whole.progress.of(mechanic).steps == drillsFor(mechanic).size(),
              std::string("the whole lesson can be finished: ") + text::mechanics[m].name);
    }

    // H-O-R-S-E: match everything, or collect five letters.
    Lesson horse;
    horse.tutor.begin(Mode::horse, Mechanic::flick45, {}, horse.progress);
    check(horse.tutor.scene() == Scene::talk && horse.tutor.shot() == 0, "Sensei calls the first shot");
    horse.press();
    check(horse.tutor.scene() == Scene::demo && !horse.tutor.slow(), "and plays it once at full speed");
    horse.untilReady();
    horse.push({.back = true});
    check(horse.tutor.scene() == Scene::demo, "the player can watch it again");
    horse.rep();
    check(horse.tutor.matched() == 1 && horse.tutor.mirrored() && horse.tutor.letters() == 0, "the first level plays the same flick the other way next");
    for (int i = 0; i < 3; ++i) horse.rep();
    horse.rep([](Frame& f, float) { f.dodging = false; });
    check(horse.tutor.letters() == 1 && horse.tutor.shot() == 5, "a miss costs a letter and the game goes on");
    for (int i = 0; i < 3; ++i) horse.rep();
    check(horse.tutor.horseOver() && horse.progress.horseWins == 1 && horse.progress.horseBest == 7, "eight shots with a letter to spare is a win");
    check(horse.progress.horseLevel == 1, "a win brings harder shots");
    horse.press();
    check(horse.tutor.letters() == 0 && horse.tutor.shot() == 0, "play again starts over");
    horse.rep();
    check(horse.tutor.drill() == Drill::airDribble && !horse.tutor.mirrored(), "with the next level's shots");
    horse.tutor.begin(Mode::horse, Mechanic::flick45, {}, horse.progress);
    for (int i = 0; i < 5; ++i) horse.rep([](Frame& f, float) { f.dodging = false; f.touching = false; });
    check(horse.tutor.horseOver() && horse.progress.horseGames == 2 && horse.progress.horseWins == 1, "five letters is a loss");
    check(horse.progress.horseLevel == 0, "and the next game is easier");
    horse.seen = {};
    horse.press(false);
    check(horse.seen.finished, "and the player can leave");

    // A miss says what was wrong and can be watched before the next shot. Watching costs nothing.
    Lesson review;
    review.answersMisses = false;
    review.tutor.begin(Mode::horse, Mechanic::flick45, {}, review.progress);
    review.rep([](Frame& f, float) { f.dodging = false; });
    check(review.tutor.scene() == Scene::result && review.tutor.letters() == 1 && review.tutor.line().tone == Tone::fix && !review.tutor.line().words.empty(),
          "a missed H-O-R-S-E shot stays up with its reason");
    review.wait(Tutor::resultSeconds + .1f);
    check(review.tutor.canReview(), "Sensei offers to show it");
    review.push({.back = true});
    check(review.tutor.scene() == Scene::demo && review.tutor.shot() == 0, "and plays the shot that was missed");
    for (int i = 0; i < 60 && review.tutor.scene() == Scene::demo; ++i) review.wait(1.f);
    check(review.tutor.scene() == Scene::talk && review.tutor.shot() == 1 && review.tutor.letters() == 1, "then calls the next one");
    review.wait(Tutor::settle + 12.f);
    for (int i = 0; i < 60 && review.tutor.scene() != Scene::ready && review.tutor.scene() != Scene::moving; ++i) { review.press(true); review.wait(1.f); }
    review.rep([](Frame& f, float) { f.dodging = false; });
    const auto missedShot = review.tutor.shot();
    review.wait(1.5f);
    check(review.tutor.canReview() && review.tutor.shot() == missedShot, "the offer stays long enough to take");
    for (int i = 0; i < 10 && review.tutor.scene() == Scene::result; ++i) review.wait(.5f);
    check(review.tutor.scene() != Scene::result, "and a miss left alone moves on by itself");
    for (const auto& game : horseGame)
        for (std::size_t i = 0; i < game.size(); ++i)
            check(game[i] < horseShots.size() && (!i || game[i] != game[i - 1]), "no level repeats a shot straight away");

    Progress high;
    high.of(Mechanic::speedFlip).mastered = true;
    check(nextFor(high) == Mechanic::dribble || nextFor(high) == Mechanic::fastAerial || nextFor(high) == Mechanic::wavedash,
          "learning higher on a branch does not send nextFor back below it");
    high.of(Mechanic::breezi).placed = true;
    check(nextFor(high) == Mechanic::dribble || nextFor(high) == Mechanic::fastAerial,
          "hidden lessons do not change the next visible recommendation");
}

void progressFile()
{
    Progress p;
    p.of(Mechanic::speedFlip) = {.steps = 3, .mastered = true, .placed = false, .clean = 9, .attempts = 20, .wins = 4};
    p.raceBest = 2.6f;
    p.horseGames = 3; p.horseWins = 1; p.horseBest = 6; p.horseLevel = 2;
    std::stringstream file;
    p.write(file);
    Progress back;
    check(back.read(file) && back.of(Mechanic::speedFlip).mastered && back.of(Mechanic::speedFlip).wins == 4 && back.horseBest == 6 && back.horseWins == 1 && back.horseLevel == 2
          && std::abs(back.raceBest - 2.6f) < .001f, "progress survives a round trip");
    std::istringstream old("ascend-mechanics-lab 1\nnode half-flip 1 0\nrace 2.1\n");
    Progress migrated;
    check(migrated.read(old) && migrated.of(Mechanic::halfFlip).placed && !migrated.of(Mechanic::halfFlip).mastered
          && migrated.raceBest == 0.f, "the first lab's progress becomes a placement");
    for (int steps : {0, 1, 4, 6}) {
        std::istringstream saved("ascend-mechanics-lab 6\nnode air-roll " + std::to_string(steps) + " 0 0 2 4 0\n");
        Progress migrated;
        check(migrated.read(saved) && migrated.of(Mechanic::airRoll).steps == (steps == 6 ? 8 : 0),
              "old air roll progress preserves completions and starts the rest over");
    }
    for (int steps : {1, 6, 7}) {
        std::istringstream saved("ascend-mechanics-lab 7\nnode air-roll " + std::to_string(steps) + " 0 0 2 4 0\n");
        Progress migrated;
        check(migrated.read(saved) && migrated.of(Mechanic::airRoll).steps == (steps == 7 ? 8 : 0), "so does progress from the seven-step lesson");
    }
    std::istringstream beforeLevels("ascend-mechanics-lab 6\nhorse 4 1 7\n");
    Progress won;
    check(won.read(beforeLevels) && won.horseWins == 1 && won.horseLevel == 1, "a player who had won keeps the shots they won with");
    std::istringstream v2("ascend-mechanics-lab 2\nnode half-flip 2 0 0 8 12 0\nnode 45-flick 1 0 0 2 4 0\n");
    Progress pilot;
    check(pilot.read(v2) && pilot.of(Mechanic::halfFlip).steps == 2 && pilot.of(Mechanic::flick45).steps == 2,
          "existing turn practice includes the new setup steps and Half Flip keeps its place");
    // Ceiling Shot lost two steps: climb joined the landing, the fall joined the finish.
    for (const auto [before, after] : {std::pair{3, 3}, {4, 3}, {5, 4}, {6, 4}, {7, 5}, {8, 6}, {9, 7}}) {
        std::istringstream v3("ascend-mechanics-lab 3\nnode ceiling-shot " + std::to_string(before) + " 0 0 0 0 0\n");
        Progress ceiling;
        check(ceiling.read(v3) && ceiling.of(Mechanic::ceilingShot).steps == static_cast<unsigned>(after),
              "a ceiling shot place moves to the joined steps: " + std::to_string(before));
    }
    // Version 5 joined and split steps. The saved place moves with them.
    for (const auto& [id, mechanic, before, after] : {std::tuple{"speed-flip", Mechanic::speedFlip, 7, 7}, {"speed-flip", Mechanic::speedFlip, 4, 3}, {"speed-flip", Mechanic::speedFlip, 6, 5},
                                                      {"ground-dribble", Mechanic::dribble, 1, 1}, {"ground-dribble", Mechanic::dribble, 4, 5}, {"45-flick", Mechanic::flick45, 6, 6},
                                                      {"45-flick", Mechanic::flick45, 3, 2}, {"fast-aerial", Mechanic::fastAerial, 7, 5}, {"half-flip", Mechanic::halfFlip, 6, 6}}) {
        std::istringstream v4("ascend-mechanics-lab 4\nnode " + std::string(id) + " " + std::to_string(before) + " 0 0 0 0 0\n");
        Progress moved;
        check(moved.read(v4) && moved.of(mechanic).steps == static_cast<unsigned>(after), std::string("a saved place follows its step: ") + id + " " + std::to_string(before));
    }
    for (const auto& [before, after] : {std::pair{0, 0}, {2, 0}, {4, 5}}) {
        std::istringstream v5("ascend-mechanics-lab 5\nnode musty-flick " + std::to_string(before) + " 1 0 7 9 0\nnode power-shot 4 1 0 3 3 2\n");
        Progress moved;
        check(moved.read(v5) && moved.of(Mechanic::musty).steps == static_cast<unsigned>(after) && moved.of(Mechanic::musty).mastered,
              "a started musty begins again, a finished one stays finished: " + std::to_string(before));
        check(moved.of(Mechanic::powerShot).mastered && moved.of(Mechanic::powerShot).steps == 4, "a hidden lesson keeps its progress");
    }
    std::istringstream junk("something else\n");
    check(!migrated.read(junk) && migrated.of(Mechanic::halfFlip).placed, "an unknown file changes nothing");
}

void words()
{
    // Subtitles stay short enough for two lines, and every token is one the HUD knows.
    const std::array tokens{"{jump}", "{boost}", "{roll}", "{back}", "{forward}", "{against}", "{letgo}", "{confirm}", "{again}"};
    const auto inspect = [&](const std::string& line) {
        check(line.size() <= 100, "short line: " + line);
        for (std::size_t at = line.find('{'); at != std::string::npos; at = line.find('{', at + 1))
            check(std::ranges::any_of(tokens, [&](std::string_view t) { return line.compare(at, t.size(), t) == 0; }), "known token: " + line);
        check(line.find("\xe2\x80\x94") == std::string::npos, "no em dash: " + line);
    };
    for (std::size_t i = 0; i < drillCount; ++i) {
        const auto& s = text::step(static_cast<Drill>(i));
        for (const auto* line : {s.title, s.menu, s.intro[0], s.yourTurn}) { check(*line, "every step has its words"); inspect(line); }
        inspect(s.intro[1]);
    }
    for (int i = 1; i <= static_cast<int>(lastCheck); ++i) {
        const auto c = text::check(static_cast<Check>(i));
        check(*c.chip && *c.advice, "every check has advice: " + std::to_string(i));
        inspect(c.advice);
        check((std::string_view(c.advice).find("%d") != std::string_view::npos) == (c.spoken != nullptr), "a line with a number has a spoken version");
    }
}

// Everything Sensei can say out loud, once each. tools/voice/make_voice.py reads this list.
std::vector<std::string> voiceLines()
{
    std::vector<std::string> lines;
    const auto add = [&](std::string words) {
        words = text::voiced(std::move(words));
        if (!words.empty() && std::ranges::find(lines, words) == lines.end()) lines.push_back(std::move(words));
    };
    for (int m = 0; m < static_cast<int>(mechanicCount); ++m)
        for (const auto drill : drillsFor(static_cast<Mechanic>(m))) {
            const auto& s = text::step(drill);
            for (const auto* line : {s.intro[0], s.intro[1], s.yourTurn}) add(line);
        }
    for (int i = 1; i <= static_cast<int>(lastCheck); ++i) {
        const auto c = text::check(static_cast<Check>(i));
        add(c.spoken ? c.spoken : c.advice);
    }
    for (const auto* line : text::praise) add(line);
    for (const auto* line : text::scenarioPraise) add(line);
    for (const auto* line : text::versusPraise) add(line);
    for (const auto* line : text::horseMatched) add(line);
    for (const auto* line : {text::faster, text::fullSpeed, text::bindLine, text::sideLine, text::sideRollLine, text::offerStep, text::offerFull,
                             text::offerScenario, text::offerLast, text::tooFar,
                             text::horseTurn, text::horseLost, text::horseWon, text::horsePerfect, text::welcome, text::allLearned, text::horseRules}) add(line);
    for (const auto& mechanic : text::mechanics) add(mechanic.why);
    for (const auto& shot : horseShots) add(Tutor::horseCall(shot));
    return lines;
}

// The player's rewritten lines: every spoken line can be found, edits survive, and a failed save says so.
void lineBook()
{
    const auto& all = lineCatalog();
    for (const auto& said : voiceLines())
        check(std::ranges::any_of(all, [&](const LineInfo& line) {
            return text::voiced(line.original) == said || (!line.spoken.empty() && text::voiced(line.spoken) == said);
        }), "editable: " + said);
    for (const auto& line : all) {
        check(std::ranges::count(all, line.id, &LineInfo::id) == 1 && std::ranges::count(all, line.original, &LineInfo::original) == 1, "listed once: " + line.id);
        check(line.group >= 0 && line.group < static_cast<int>(lineGroups().size()), "in a group: " + line.id);
        check(LineBook::problem(line.original, line.original).empty(), "his own words pass: " + line.original);
    }

    const auto folder = std::filesystem::temp_directory_path() / "AscendLineBookTest";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto file = folder / "lines.txt";
    const std::string plain = text::praise[0];
    const auto early = text::check(Check::cancelEarly);
    const std::string mine = "Nice. \"Quoted\" and {jump}.", numbered = "Early by %d. Wait.";
    {
        LineBook book;
        check(book.load(file) && !book.edits() && book.shown(plain) == plain, "no file is no edits");
        check(book.set(plain, mine) && book.set(early.advice, numbered) && book.saved(), "edits are written");
    }
    {
        LineBook book;
        check(book.load(file) && book.edits() == 2 && book.shown(plain) == mine, "edits survive a restart");
        std::string number = early.advice;
        number.replace(number.find("%d"), 2, "90");
        check(book.shown(number) == "Early by 90. Wait.", "the measured number goes into the player's words");
        check(book.forRecording(text::voiced(plain)) == text::voiced(mine), "a rewritten line has no old recording");
        check(book.forRecording(text::voiced(early.spoken)).has_value(), "nor does the spoken version of a numbered line");
        check(!book.forRecording(text::voiced(text::praise[1])), "other lines keep theirs");
        check(book.restore(plain) && book.shown(plain) == plain && !book.forRecording(text::voiced(plain)), "restore brings his line back");
        check(book.restoreAll() && !book.edits(), "everything can be restored");
    }
    {
        LineBook book;
        check(book.load(file) && !book.edits(), "restoring is saved too");
        std::ofstream(file, std::ios::trunc) << "AscendSenseiLines-v1\n\"praise/0\" \"An older default.\" \"Mine.\"\nbroken\n";
        check(!book.load(file) && book.damaged() && book.shown(plain) == "Mine.", "an edit follows its line when the default is rewritten");
        check(book.set(text::praise[1], "Two.") && std::filesystem::exists(folder / "lines.txt.bak"), "a damaged file is kept before it is replaced");
    }
    {
        LineBook book;
        book.load(folder / "no such folder" / "lines.txt");
        check(!book.set(plain, "Kept.") && !book.saved() && !book.retry(), "a failed save is reported");
        check(book.shown(plain) == "Kept.", "and the words still hold until the game closes");
        std::filesystem::create_directories(folder / "no such folder");
        check(book.retry() && book.saved(), "saving again works once it can");
    }
    check(!LineBook::problem(plain, "   ").empty() && !LineBook::problem(plain, std::string(LineBook::longest + 1, 'a')).empty()
          && !LineBook::problem(plain, "Press {nothing}.").empty() && !LineBook::problem(plain, "A { brace").empty()
          && !LineBook::problem(plain, "%d times.").empty() && LineBook::problem(early.advice, "%d. {roll}.").empty(), "bad words are refused");

    // Step requests: add, move, remove and note.
    {
        const int m = static_cast<int>(Mechanic::halfFlip);
        const auto drills = drillsFor(Mechanic::halfFlip);
        const auto first = stepKey(drills[0]), second = stepKey(drills[1]);
        LineBook book;
        book.load(file);
        book.restoreAll();
        const auto built = book.steps(m);
        check(built.size() == drills.size() && built[0] == first && !book.changes(), "the steps start as the lesson has them");
        check(book.moveStep(m, second, -1) && book.steps(m)[0] == second && book.reordered(m), "a step can be moved");
        check(!book.moveStep(m, second, -1), "not past the top");
        check(book.moveStep(m, second, 1) && !book.reordered(m) && !book.changes(), "moving it back is no change");
        const auto fresh = book.addStep(m, first);
        check(book.steps(m)[1] == fresh && !book.reordered(m), "a new step goes behind the one it was added from");
        book.setStepName(fresh, "Land \"clean\"");
        book.setNote(fresh, "Land on all four wheels.");
        book.add(fresh, "Now land it.");
        book.drop(second, true);
        book.moveStep(m, drills.back() == drills[1] ? first : stepKey(drills.back()), -1);
        const auto wanted = book.steps(m);
        LineBook again;
        check(again.load(file) && again.steps(m) == wanted && again.dropped(second) && again.stepName(fresh) == "Land \"clean\""
              && again.note(fresh) == "Land on all four wheels." && again.addedAfter(fresh).size() == 1 && again.reordered(m),
              "step requests survive a restart");
        check(again.addStep(m, {}) != fresh && again.steps(m).front() != fresh, "new steps get their own names");
        check(again.removeStep(fresh) && again.note(fresh).empty() && again.addedAfter(fresh).empty(), "deleting a new step takes its lines");
        check(again.restoreAll() && again.steps(m) == built && !again.changes(), "undo all clears the step requests");
        check(again.undo() && again.changes() && again.canRedo(), "undo all can be taken back");
        check(again.redo() && !again.changes() && !again.canRedo(), "and put back");
    }

    // Lines the player wants cut, and lines of their own.
    const auto drill = fullDrill(Mechanic::halfFlip);
    const std::string intro = text::step(drill).intro[0];
    {
        LineBook book;
        book.load(file);
        book.restoreAll();
        check(book.mark(plain, true) && book.marked(plain) && book.shown(plain) == plain, "a marked line is still his line");
        const auto first = book.add(intro, "Added one.");
        book.add(intro, "Added three.", first);
        book.add(intro, "Added two.", first);
        check(book.addedAfter(intro) == std::vector<std::string>{"Added one.", "Added two.", "Added three."}, "added lines keep their order");
        check(book.isAdded("Added one.") && !book.isAdded(plain) && book.changes() == 4, "added lines are counted");
    }
    {
        LineBook book;
        check(book.load(file) && book.marked(plain) && book.addedAfter(intro).size() == 3, "cuts and new lines survive a restart");
        book.heard("Added one.");
        check(book.recent() == std::vector<std::string>{"Added one."}, "a line of the player's own can be the one just said");
        const auto added = book.additions();
        check(book.setAdded(added[1].number, "Changed.") && book.setAdded(added[2].number, {}), "a new line can be changed or dropped");
        check(book.addedAfter(intro) == std::vector<std::string>{"Added one.", "Changed."}, "and the rest stay");

        Tutor tutor;
        tutor.addedAfter = [&](const std::string& line) { return book.addedAfter(line); };
        Progress progress;
        progress.rollSide = 1;
        const auto press = [&] {
            tutor.update(1.f, {}, progress); // A line takes a moment before it can be answered.
            tutor.update(1.f, {.confirm = true}, progress);
        };
        tutor.begin(Mode::lesson, Mechanic::halfFlip, drill, progress);
        check(tutor.scene() == Scene::talk && tutor.line().words == intro, "the lesson opens on his line");
        press();
        check(tutor.line().words == "Added one.", "then says the line added after it");
        press();
        check(tutor.line().words == "Changed." && tutor.scene() == Scene::talk, "and the one after that");
        press();
        check(tutor.line().words != "Changed.", "then carries on");
        tutor.stop();
        check(static_cast<bool>(tutor.addedAfter), "a new lesson still knows about added lines");
        check(book.restoreAll() && !book.changes() && !book.marked(plain), "everything can be undone");
    }
    std::filesystem::remove_all(folder);
}

} // namespace

// The tech trees as the Lab draws them: each child a level under what it builds on, nothing on top of anything else.
void tree()
{
    constexpr auto drawn = pathTree();
    Progress oldSave;
    check(lessonCountFor(false) == 10 && onLessonPath(Mechanic::airRoll, false) && onLessonPath(Mechanic::frontFlick, false)
              && onLessonPath(Mechanic::musty, false) && onLessonPath(Mechanic::groundAirDribble, false),
          "the developer tree shows the tuned lessons and the first batch");
    check(lessonCountFor(true) == 5 && onLessonPath(Mechanic::speedFlip, true) && onLessonPath(Mechanic::dribble, true)
              && onLessonPath(Mechanic::flick45, true) && onLessonPath(Mechanic::fastAerial, true)
              && onLessonPath(Mechanic::ceilingShot, true) && !onLessonPath(Mechanic::halfFlip, true)
              && !onLessonPath(Mechanic::airRoll, true),
          "the sharable and playtest tree shows only the first five-tutorial batch");
    check(!onLessonPath(Mechanic::powerShot, false) && !onLessonPath(Mechanic::chainDash, false), "power shots and chain dashes stay hidden");
    check(visibleParent(nodeOf(Mechanic::speedFlip), false) >= 0 && visibleParent(nodeOf(Mechanic::flick45), false) >= 0,
          "visible groundwork is retained in the developer lesson tree");
    check(visibleParent(nodeOf(Mechanic::speedFlip), true) < 0 && visibleParent(nodeOf(Mechanic::flick45), true) >= 0,
          "only visible groundwork is retained in the sharable and playtest lesson tree");
    oldSave.of(Mechanic::doubleTap).steps = 1;
    check(nextFor(oldSave) != Mechanic::doubleTap, "a save partway through Double Tap recommends a current lesson");
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (!onLessonPath(path[i].mechanic)) continue;
        const auto& at = drawn.spots[i];
        const std::string name = path[i].id;
        check(at.level >= 0 && at.level < treeLevels, name + " is within the drawn levels");
        check(at.place >= .5f && at.place <= drawn.columns[static_cast<std::size_t>(at.panel)] - .5f, name + " is inside its panel");
        if (const int after = visibleParent(path[i]); after >= 0) {
            const auto& above = drawn.spots[static_cast<std::size_t>(after)];
            check(above.panel == at.panel && above.level + 1 == at.level, name + " sits under what it builds on");
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (!onLessonPath(path[j].mechanic)) continue;
            const auto& other = drawn.spots[j];
            check(other.panel != at.panel || other.level != at.level || std::abs(other.place - at.place) >= .99f,
                  name + " does not overlap " + path[j].id);
        }
    }
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::string_view(argv[1]) == "--voice-lines") {
        // To the named file, or to the console.
        std::ofstream file;
        if (argc > 2) file.open(argv[2]);
        std::ostream& out = argc > 2 ? file : std::cout;
        for (const auto& line : voiceLines()) out << line << '\n';
        return out.good() ? 0 : 1;
    }
    tree();
    detectors();
    replayDemos();
    goals();
    moves();
    guides();
    samples();
    subtitles();
    setup();
    lessonSteps();
    keeper();
    cue();
    flow();
    progressFile();
    words();
    lineBook();
    if (failures) { std::cout << failures << " Mechanics Lab checks failed.\n"; return 1; }
    std::cout << "Mechanics Lab detection, guide, lesson and progress tests passed.\n";
}
