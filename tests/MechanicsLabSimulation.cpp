// Offline RocketSim check for the Mechanics Lab, and the recorder for Sensei's demonstrations.
// Not part of ctest: it needs a RocketSim source checkout (https://github.com/ZealanL/RocketSim, MIT).
// No game collision meshes are needed. RocketSim supplies the floor and walls as planes, and every
// drill stays clear of the curved corners.
//
//   MechanicsLabSimulation                  checks every drill, both sides, 120 and 60 Hz, good and bad reps
//   MechanicsLabSimulation --air-mesh <arena.cmf>  rehearses the lesson with a local stadium mesh
//   MechanicsLabSimulation --record <file>  also writes src/MechanicsLabDemo.h

#include "MechanicsLabScripts.h"
#include "RocketSim.h"

#include <cstdio>
#include <deque>
#include <fstream>
#include <iostream>
#include <memory>

using namespace ascend::lab;
using scripts::Mistake;
using scripts::Style;

namespace {

ascend::lab::Vec from(RocketSim::Vec v) { return {v.x, v.y, v.z}; }
RocketSim::Vec to(ascend::lab::Vec v) { return {v.x, v.y, v.z}; }

void initialize(const char* arenaFile)
{
    std::vector<std::uint8_t> mesh;
    const auto put = [&](auto value) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
        mesh.insert(mesh.end(), bytes, bytes + sizeof(value));
    };
    for (std::int32_t v : {1, 3, 0, 1, 2}) put(v);
    for (float v : {-2.f, -2.f, 180.f, 2.f, -2.f, 180.f, 0.f, 2.f, 180.f}) put(v); // One triangle far overhead.
    if (arenaFile) {
        std::ifstream file(arenaFile, std::ios::binary);
        if (!file) { std::fprintf(stderr, "Cannot open %s\n", arenaFile); std::exit(1); }
        mesh.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    std::map<RocketSim::GameMode, std::vector<RocketSim::FileData>> meshes;
    meshes[RocketSim::GameMode::SOCCAR].push_back(RocketSim::FileData(mesh.begin(), mesh.end()));
    RocketSim::InitFromMem(meshes, true);
}

Frame observe(const RocketSim::CarState& s, const scripts::Controls& c)
{
    Frame f;
    f.position = from(s.pos); f.velocity = from(s.vel); f.spin = from(s.angVel);
    f.forward = from(s.rotMat.forward); f.right = from(s.rotMat.right); f.up = from(s.rotMat.up);
    f.pitch = c.pitch; f.yaw = c.yaw; f.roll = c.roll; f.throttle = c.throttle; f.steer = c.steer;
    f.jump = c.jump; f.boost = c.boost; f.handbrake = c.handbrake;
    f.grounded = s.isOnGround; f.dodging = s.isFlipping; f.doubleJumped = s.hasDoubleJumped;
    return f;
}

void describe(const Report& report);

struct Pose { float time; Frame frame; unsigned matches; };
struct Run { Report report; std::vector<Pose> poses; Attempt attempt; };

struct Field {
    std::unique_ptr<RocketSim::Arena> arena{RocketSim::Arena::Create(RocketSim::GameMode::SOCCAR, {}, 120)};
    RocketSim::Car* car = arena->AddCar(RocketSim::Team::BLUE);

    Run run(Drill drill, const Style& style, int interval = 1, bool sensei = false, float tail = 0.f)
    {
        const auto& rule = rules(drill);
        RocketSim::BallState ball;
        ball.pos = {3400.f, 4000.f, 93.f};
        const bool floating = drill == Drill::highBall || drill == Drill::rollBall;
        if (drill == Drill::kickoff || drill == Drill::beatClock) ball.pos = {0.f, 0.f, 93.f};
        if (drill == Drill::ballRace) ball.pos = to(crossingBall(static_cast<float>(style.side))), ball.vel = to(crossingVelocity(static_cast<float>(style.side)));
        if (drill == Drill::highBall) ball.pos = to(highBallSpot);
        if (drill == Drill::rollBall) ball.pos = to(rollBallSpot);
        arena->ball->SetState(ball);
        RocketSim::CarState state;
        const auto& spawn = sensei ? rule.sensei : playerSpawn(drill);
        const auto launch = launchOf(drill, style.wall);
        state.pos = to(rule.launches ? launch.position : spawn.position);
        state.vel = to(rule.launches ? launch.velocity : ascend::lab::Vec{});
        state.rotMat = RocketSim::Angle{spawn.yaw, 0.f, 0.f}.ToRotMat();
        if (rule.launches) state.rotMat = RocketSim::RotMat{to(launch.nose), to(cross(launch.roof, launch.nose)), to(launch.roof)};
        if (drill == Drill::rollPuzzle) state.vel = {};
        state.isOnGround = !rule.launches;
        state.boost = 100.f;
        car->SetState(state);

        Run result{.attempt = Attempt{drill, style.side < 0}};
        scripts::Controls controls;
        World world;
        float after = 0.f, grounded = 0.f;
        for (int tick = 0; tick < 1300; ++tick) {
            auto live = car->GetState();
            auto frame = observe(live, controls);
            if (drill == Drill::ballRace) frame.ball = from(arena->ball->GetState().pos), frame.ballVelocity = from(arena->ball->GetState().vel);
            controls = sensei && drill == Drill::ballRace ? scripts::Controls{}
                : scripts::script(drill, tick, frame, result.attempt, style);
            if (rule.launches || drill == Drill::highBall) { live.boost = 100.f; car->SetState(live); }
            auto recorded = observe(live, controls);
            result.poses.push_back({tick / 120.f, recorded, result.attempt.cutout.matched});
            car->controls = {};
            car->controls.throttle = controls.throttle; car->controls.steer = controls.steer;
            car->controls.pitch = controls.pitch; car->controls.yaw = controls.yaw; car->controls.roll = controls.roll;
            car->controls.jump = controls.jump; car->controls.boost = controls.boost;
            if (floating && !world.playerTouched) arena->ball->SetState(ball);
            arena->Step(1);
            if (drill == Drill::rollPuzzle) {
                auto pinned = car->GetState();
                pinned.pos = state.pos;
                pinned.vel = {};
                car->SetState(pinned);
            }
            world.playerTouched |= car->GetState().ballHitInfo.isValid;
            if (sensei && drill == Drill::ballRace && tick >= 12) break; // He keeps goal live. Only his starting pose is needed.
            if (sensei && world.playerTouched && drill == Drill::kickoff && result.attempt.ended) break; // He drives live from the first touch.
            const auto p = arena->ball->GetState().pos;
            world.goal |= p.y > 5030.f && std::abs(p.x) < 800.f && p.z < 560.f;
            if ((tick + 1) % interval) continue;
            if (!result.attempt.update(observe(car->GetState(), controls), interval / 120.f, world)) continue;
            after += interval / 120.f;
            // A demonstration carries on until he has landed.
            const auto now = car->GetState();
            const bool down = now.isOnGround || (drill == Drill::flipCancel && now.pos.z < 45.f && now.rotMat.up.z < -.9f);
            grounded = down ? grounded + interval / 120.f : 0.f;
            if (after >= tail && (!sensei || rule.launches || rule.kind == Kind::scenario || grounded >= .3f)) break;
        }
        result.report = result.attempt.report();
        return result;
    }
};

constexpr std::array recordedNames{"backflip", "flipCancel", "rollLanding", "halfFlipBoost", "halfFlip", "frontFlip", "rollFlip", "rollCancel",
    "speedBoost", "speedFlip", "longJump", "leanBack", "tapJump", "fastAerial", "rollOver", "tornado", "rollLift", "rollPoint", "rollSteer", "rollFlight",
    "race", "ballRace", "kickoff", "highBall", "rollBall"};
struct { const char* operator[](std::size_t i) const { return i < recordedNames.size() ? recordedNames[i] : i == static_cast<std::size_t>(Drill::beatClock) ? "beatClock"
        : i == static_cast<std::size_t>(Drill::rollSave) ? "rollSave" : i == static_cast<std::size_t>(Drill::rollPuzzle) ? "rollPuzzle"
        : i == static_cast<std::size_t>(Drill::rollCircle) ? "rollCircle" : i == static_cast<std::size_t>(Drill::ringStraight) ? "ringStraight"
        : i == static_cast<std::size_t>(Drill::ringBend) ? "ringBend" : i == static_cast<std::size_t>(Drill::ringInverted) ? "ringInverted" : "aerialBoth"; } } names;
constexpr std::array airDrills{Drill::rollSave, Drill::rollPuzzle, Drill::rollCircle, Drill::ringStraight, Drill::ringBend, Drill::ringInverted, Drill::rollFlight};

training::QuatSample rotationOf(const Frame& f) { return facing(f.forward, f.up); }

// Writes Sensei's demonstrations at 30 Hz, plus a row wherever an input changes. `air` writes the newer air roll steps
// to src/MechanicsLabAirRuns.h and leaves the other header alone.
void record(Field& field, const char* file, bool air = false)
{
    std::ofstream out(file);
    out << "#pragma once\n\n// Generated by tests/MechanicsLabSimulation.cpp --record. Do not edit by hand.\n"
           "// Simulated car poses, not recorded gameplay: time, position, rotation (w x y z),\n"
           "// stick right/forward, air roll, jump + 2 * boost.\n\n"
           "#include <array>\n#include <span>\n" << (air ? "\n#include \"MechanicsLabDemo.h\"\n" : "") << "\nnamespace ascend::lab::demo {\n\n";
    if (!air) out << "struct Row { float time, x, y, z, qw, qx, qy, qz; signed char stickX, stickY, roll, buttons; };\n"
           "struct Marks { float jump, flip, cancel, roll, land; }; // Seconds, or -1.\n\n";
    char line[220];
    std::string table, marks;
    for (std::size_t n = 0; n < (air ? airDrills.size() : firstRecorded); ++n) {
        const auto drill = air ? airDrills[n] : static_cast<Drill>(n);
        const auto i = static_cast<std::size_t>(drill);
        // Kickoff and races are shown from Sensei's own starting place.
        const auto run = field.run(drill, {}, 1, true, rules(drill).launches ? .3f : .6f);
        if (!run.report.clean() && drill != Drill::ballRace && drill != Drill::race) {
            std::printf("Sensei cannot demonstrate %s cleanly\n", names[i]);
            describe(run.report);
            std::exit(1);
        }
        const auto name = air && drill == Drill::rollFlight ? "ringWeave" : names[i];
        std::snprintf(line, sizeof line, "inline constexpr Row %s[]{\n", name);
        out << line;
        const auto key = [](const Frame& f) {
            const bool air = !f.grounded || std::abs(f.steer) < .1f;
            return std::array<int, 4>{static_cast<int>(std::lround(100.f * (air ? f.yaw : f.steer))), static_cast<int>(std::lround(-100.f * f.pitch)),
                static_cast<int>(std::lround(100.f * f.roll)), (f.jump ? 1 : 0) + (f.boost ? 2 : 0)};
        };
        std::array<int, 4> last{999, 0, 0, 0};
        const bool flown = rules(drill).mechanic == Mechanic::airRoll || rules(drill).mechanic == Mechanic::fastAerial;
        for (std::size_t t = 0; t < run.poses.size(); ++t) {
            const auto& f = run.poses[t].frame;
            auto inputs = key(f);
            // Settling the car after the rep is not part of what he shows.
            if (run.poses[t].time > run.attempt.elapsed && !rules(drill).launches && rules(drill).kind == Kind::step && drill != Drill::flipCancel) inputs[0] = inputs[1] = inputs[2] = 0;
            const bool changed = flown ? inputs[2] != last[2] || inputs[3] != last[3] : inputs != last;
            if (t % 4 && !changed && t + 1 < run.poses.size()) continue;
            last = inputs;
            const auto q = rotationOf(f);
            std::snprintf(line, sizeof line, "{%.4ff,%.1ff,%.1ff,%.1ff,%.4ff,%.4ff,%.4ff,%.4ff,%d,%d,%d,%d},\n", run.poses[t].time,
                f.position.x, f.position.y, f.position.z, q.w, q.x, q.y, q.z, inputs[0], inputs[1], inputs[2], inputs[3]);
            out << line;
        }
        out << "};\n";
        if (air && drill == Drill::rollPuzzle) {
            out << "inline constexpr std::array<float, " << Cutout::count << "> matchTimes{";
            unsigned matched = 0;
            for (const auto& pose : run.poses) if (pose.matches > matched) {
                std::snprintf(line, sizeof line, "%.4ff,", pose.time);
                out << line;
                matched = pose.matches;
            }
            out << "};\n";
        }
        const auto& a = run.attempt;
        std::snprintf(line, sizeof line, "    %s,\n", name);
        table += line;
        const float second = a.dodgeAt >= 0.f ? a.dodgeAt : a.secondAt;
        std::snprintf(line, sizeof line, "    Marks{%.3ff, %.3ff, %.3ff, %.3ff, %.3ff},\n", rules(drill).launches ? -1.f : a.jumpAt, second,
            a.cancelAt, rules(drill).launches ? .15f : rules(drill).mechanic == Mechanic::speedFlip ? a.dodgeAt + .2f : a.rollAt, a.landAt >= 0.f ? a.landAt : a.elapsed);
        marks += line;
    }
    if (air) {
        out << "\ninline constexpr std::array<std::span<const Row>, " << airDrills.size() << "> airTracks{{\n" << table << "}};\n\n} // namespace ascend::lab::demo\n";
        return;
    }
    out << "\ninline constexpr std::array<std::span<const Row>, " << firstRecorded << "> tracks{{\n" << table << "}};\n"
        << "inline constexpr std::array<Marks, " << firstRecorded << "> marks{{\n" << marks << "}};\n\n} // namespace ascend::lab::demo\n";
}

void describe(const Report& report)
{
    for (const auto& r : report.results)
        std::printf("   check %2d %s value %d at %.2f\n", static_cast<int>(r.check), r.pass ? "ok  " : "FAIL", r.value, r.at);
}

} // namespace

int main(int argc, char** argv)
{
    const bool airMesh = argc == 3 && std::string_view(argv[1]) == "--air-mesh";
    initialize(airMesh ? argv[2] : nullptr);
    Field field;
    int failures = 0, checks = 0;
    const auto good = [&](Drill drill, Style style, int interval) {
        ++checks;
        const auto run = field.run(drill, style, interval);
        if (run.report.clean()) return;
        ++failures;
        std::printf("FAILED clean rep %s side %d keys %d at %d Hz\n", names[static_cast<int>(drill)], style.side, style.keyboard, 120 / interval);
        describe(run.report);
    };
    const auto bad = [&](Drill drill, Mistake mistake, std::initializer_list<Check> expected) {
        for (int side : {-1, 1}) for (int interval : {1, 2}) {
            ++checks;
            const auto run = field.run(drill, {.side = side, .mistake = mistake}, interval);
            const auto* fault = run.report.firstFault();
            if (fault && std::ranges::find(expected, fault->check) != expected.end()) continue;
            ++failures;
            std::printf("FAILED mistake %d on %s side %d at %d Hz: got %d\n", static_cast<int>(mistake),
                        names[static_cast<int>(drill)], side, 120 / interval, fault ? static_cast<int>(fault->check) : 0);
            describe(run.report);
        }
    };

    if (airMesh) {
        for (auto drill : drillsFor(Mechanic::airRoll)) {
            const int before = failures;
            for (int side : {-1, 1}) for (int interval : {1, 2}) for (bool keys : {false, true})
                good(drill, {.side = side, .keyboard = keys}, interval);
            std::printf("%s %d/8\n", names[static_cast<int>(drill)], 8 - (failures - before));
        }
        std::printf("%d checks, %d failed\n", checks, failures);
        return failures != 0;
    }

    for (std::size_t i = 0; i < drillCount; ++i) {
        const auto drill = static_cast<Drill>(i);
        if (i >= firstRecorded && drill != Drill::beatClock && drill != Drill::aerialBoth && std::ranges::find(airDrills, drill) == airDrills.end()) continue;
        for (int side : {-1, 1}) for (int interval : {1, 2}) for (bool keys : {false, true}) good(drill, {.side = side, .keyboard = keys}, interval);
        const auto run = field.run(drill, {});
        std::printf("%-14s %.2f s", names[i], run.report.seconds);
        for (const auto& r : run.report.results) if (r.value) std::printf("  [%d] %d", static_cast<int>(r.check), r.value);
        if (rules(drill).mechanic == Mechanic::speedFlip && drill != Drill::frontFlip && drill != Drill::rollFlip)
            std::printf("  drift %.0f deg, +%.0f to %.0f uu/s", run.attempt.driftDegrees(), run.attempt.speedGained(), run.attempt.speedAfter());
        std::printf("\n");
    }
    for (auto drill : {Drill::rollCancel, Drill::speedBoost, Drill::speedFlip})
        for (auto mistake : {Mistake::none, Mistake::sideways, Mistake::crookedRunUp, Mistake::noBoost, Mistake::boostGap, Mistake::lateCancel, Mistake::releasedCancel}) {
            const auto run = field.run(drill, {.mistake = mistake});
            const auto* fault = run.report.firstFault();
            std::printf("%-10s mistake %2d: drift %.0f deg, +%.0f to %.0f uu/s, first fault %d\n", names[static_cast<int>(drill)], static_cast<int>(mistake),
                        run.attempt.driftDegrees(), run.attempt.speedGained(), run.attempt.speedAfter(), fault ? static_cast<int>(fault->check) : 0);
        }
    // A person reacts late. The guide must still hold the line with 150 ms between seeing and pressing.
    for (auto drill : {Drill::rollPoint, Drill::rollSteer, Drill::rollFlight, Drill::rollBall})
        for (int side : {-1, 1}) for (bool keys : {false, true}) good(drill, {.side = side, .keyboard = keys, .reaction = .05f}, 1);

    bad(Drill::backflip, Mistake::singleJump, {Check::flipped});
    bad(Drill::backflip, Mistake::wrongWay, {Check::backFlip});
    for (auto drill : {Drill::flipCancel, Drill::rollLanding, Drill::halfFlipBoost, Drill::halfFlip}) {
        bad(drill, Mistake::singleJump, {Check::flipped});
        bad(drill, Mistake::wrongWay, {Check::backFlip});
        bad(drill, Mistake::noCancel, {Check::cancelled});
        bad(drill, Mistake::earlyCancel, {Check::cancelEarly});
        bad(drill, Mistake::lateCancel, {Check::cancelLate});
        bad(drill, Mistake::releasedCancel, {Check::cancelHeld});
    }
    bad(Drill::rollLanding, Mistake::noRoll, {Check::rolled});
    bad(Drill::halfFlip, Mistake::noRoll, {Check::rolled});
    bad(Drill::halfFlipBoost, Mistake::noBoost, {Check::boosted});
    bad(Drill::frontFlip, Mistake::singleJump, {Check::flipped});
    bad(Drill::frontFlip, Mistake::wrongWay, {Check::frontFlip});
    bad(Drill::frontFlip, Mistake::slowSecondJump, {Check::quickFlip});
    for (auto drill : {Drill::rollFlip, Drill::rollCancel, Drill::speedBoost, Drill::speedFlip}) {
        bad(drill, Mistake::noRoll, {Check::rollAtFlip});
        bad(drill, Mistake::lateRoll, {Check::rollAtFlip});
        bad(drill, Mistake::slowSecondJump, {Check::quickFlip});
        bad(drill, Mistake::releasedRoll, {Check::rollHeld});
    }
    for (auto drill : {Drill::rollCancel, Drill::speedBoost, Drill::speedFlip}) {
        bad(drill, Mistake::noCancel, {Check::cancelled});
        bad(drill, Mistake::lateCancel, {Check::cancelFast});
        bad(drill, Mistake::releasedCancel, {Check::cancelHeld});
    }
    for (auto drill : {Drill::speedBoost, Drill::speedFlip}) {
        bad(drill, Mistake::noBoost, {Check::boostHeld});
        bad(drill, Mistake::boostGap, {Check::boostHeld});
    }
    for (auto drill : {Drill::longJump, Drill::leanBack, Drill::tapJump, Drill::aerialBoth, Drill::fastAerial}) bad(drill, Mistake::shortJump, {Check::longJump});
    for (auto drill : {Drill::longJump, Drill::aerialBoth, Drill::fastAerial}) {
        bad(drill, Mistake::noBoost, {Check::boostWithJump});
    }
    for (auto drill : {Drill::leanBack, Drill::tapJump, Drill::aerialBoth, Drill::fastAerial}) bad(drill, Mistake::noLean, {Check::leaned});
    bad(Drill::leanBack, Mistake::heldLean, {Check::letGo});
    for (auto drill : {Drill::tapJump, Drill::aerialBoth, Drill::fastAerial}) {
        bad(drill, Mistake::heldLean, {Check::notFlipped});
        bad(drill, Mistake::singleJump, {Check::secondJump});
        bad(drill, Mistake::lateSecond, {Check::soon});
    }
    bad(Drill::rollOver, Mistake::noRoll, {Check::oneTurn});
    bad(Drill::rollSave, Mistake::noRoll, {Check::rollTurn});
    bad(Drill::rollSave, Mistake::lateRoll, {Check::rollTurn});
    for (int side : {-1, 1}) for (int interval : {1, 2}) for (float late : {0.f, .15f, .30f})
        good(Drill::rollSave, {.side = side, .reaction = late, .wall = true}, interval), good(Drill::rollSave, {.side = side, .reaction = late}, interval);
    for (auto mistake : {Mistake::noRoll, Mistake::lateRoll}) for (int side : {-1, 1}) {
        ++checks;
        if (field.run(Drill::rollSave, {.side = side, .mistake = mistake, .wall = true}).report.clean()) ++failures, std::puts("FAILED: hitting the wall on the roof passed");
    }
    bad(Drill::rollPuzzle, Mistake::wrongWay, {Check::puzzle});
    bad(Drill::ringInverted, Mistake::noRoll, {Check::inverted});
    for (auto drill : {Drill::ringStraight, Drill::ringBend, Drill::ringInverted})
        bad(drill, Mistake::sloppyFlight, {Check::noTouch, Check::rings, Check::inverted});
    bad(Drill::rollCircle, Mistake::keepsStickNeutral, {Check::noseLoop});
    bad(Drill::rollCircle, Mistake::constantPull, {Check::noseLoop});
    bad(Drill::rollCircle, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::tornado, Mistake::keepsStickNeutral, {Check::against});
    bad(Drill::tornado, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::rollLift, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::rollLift, Mistake::keepsStickNeutral, {Check::noseUp});
    bad(Drill::rollLift, Mistake::constantPull, {Check::noseUp});
    bad(Drill::rollPoint, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::rollPoint, Mistake::keepsStickNeutral, {Check::onMarker});
    for (auto drill : {Drill::rollCancel, Drill::speedBoost, Drill::speedFlip}) bad(drill, Mistake::sideways, {Check::drift});
    bad(Drill::rollSteer, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::rollSteer, Mistake::sloppyFlight, {Check::noseOnLine, Check::noTouch});
    bad(Drill::rollFlight, Mistake::rollTapped, {Check::rollKept});
    bad(Drill::rollFlight, Mistake::sloppyFlight, {Check::noTouch, Check::rings});
    bad(Drill::rollBall, Mistake::keepsStickNeutral, {Check::hitBall});
    bad(Drill::beatClock, Mistake::singleJump, {Check::flipped});
    bad(Drill::beatClock, Mistake::noCancel, {Check::cancelled});
    bad(Drill::beatClock, Mistake::noBoost, {Check::clock});
    std::printf("%d checks, %d failed\n", checks, failures);
    if (!failures && argc > 2 && std::string_view(argv[1]) == "--record") record(field, argv[2]);
    if (!failures && argc > 2 && std::string_view(argv[1]) == "--record-air") record(field, argv[2], true);
    return failures ? 1 : 0;
}
