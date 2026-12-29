#pragma once

// Mechanics Lab rules: the mechanic path, the drills and what one rep is checked for.
// The first four mechanics are judged in MechanicsLab.h, the ones added later in MechanicsLabMoves.h.

#include "Training.h"
#include "RingsTraining.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <optional>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace ascend::lab {

using Vec = training::Position;

constexpr Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec a) { return std::sqrt(dot(a, a)); }
inline Vec unit(Vec a) { const float l = length(a); return l > 1e-5f ? a * (1.f / l) : Vec{}; }

// ---- Mechanics and the path they sit on ---------------------------------------------

enum class Mechanic : std::uint8_t {
    halfFlip, speedFlip, fastAerial, airRoll,
    wavedash, zapDash, chainDash, stall, dribble, powerShot, flick45, musty, breezi,
    airDribble, ceilingShot, flipReset, popReset, doubleTap, doubleReset,
    frontFlick, groundAirDribble,
};
inline constexpr std::size_t mechanicCount = 21;

// What a mechanic is for. The path shows one row per branch.
enum class Branch : std::uint8_t { movement, ball, air, wall };
inline constexpr std::array branches{Branch::movement, Branch::ball, Branch::air, Branch::wall};

struct PathNode {
    const char* id;             // Saved in the progress file. Never rename.
    Mechanic mechanic;
    Branch branch;
    int after;                  // Index of the node it builds on, or -1.
    int level;                  // 1 to 4: how hard it is to learn.
};

// In the order a player should meet them, branch by branch.
inline constexpr std::array path{
    PathNode{"half-flip", Mechanic::halfFlip, Branch::movement, -1, 1},
    PathNode{"speed-flip", Mechanic::speedFlip, Branch::movement, 0, 2},
    PathNode{"wave-dash", Mechanic::wavedash, Branch::movement, -1, 1},
    PathNode{"zap-dash", Mechanic::zapDash, Branch::movement, 2, 2},
    PathNode{"chain-dash", Mechanic::chainDash, Branch::movement, 2, 3},
    PathNode{"ground-dribble", Mechanic::dribble, Branch::ball, -1, 1},
    PathNode{"power-shot", Mechanic::powerShot, Branch::ball, -1, 1},
    PathNode{"front-flick", Mechanic::frontFlick, Branch::ball, 5, 2},
    PathNode{"45-flick", Mechanic::flick45, Branch::ball, 5, 3},
    PathNode{"musty-flick", Mechanic::musty, Branch::ball, 5, 3},
    PathNode{"breezi-flick", Mechanic::breezi, Branch::ball, 9, 4},
    PathNode{"fast-aerial", Mechanic::fastAerial, Branch::air, -1, 1},
    PathNode{"air-roll", Mechanic::airRoll, Branch::air, -1, 2},
    PathNode{"stall", Mechanic::stall, Branch::air, 12, 2},
    PathNode{"double-tap", Mechanic::doubleTap, Branch::air, 11, 3},
    PathNode{"ground-air-dribble", Mechanic::groundAirDribble, Branch::air, 11, 3},
    PathNode{"air-dribble", Mechanic::airDribble, Branch::wall, 12, 3},
    PathNode{"ceiling-shot", Mechanic::ceilingShot, Branch::wall, -1, 2},
    PathNode{"flip-reset", Mechanic::flipReset, Branch::wall, 16, 3},
    PathNode{"pop-reset", Mechanic::popReset, Branch::wall, 18, 4},
    PathNode{"double-reset", Mechanic::doubleReset, Branch::wall, 19, 4},
};
static_assert(path.size() == mechanicCount);

constexpr bool onLessonPath(Mechanic mechanic, bool sharable)
{
    if (sharable) {
        return mechanic == Mechanic::speedFlip || mechanic == Mechanic::dribble || mechanic == Mechanic::flick45
            || mechanic == Mechanic::fastAerial || mechanic == Mechanic::ceilingShot;
    }
    return mechanic == Mechanic::halfFlip || mechanic == Mechanic::speedFlip || mechanic == Mechanic::dribble || mechanic == Mechanic::flick45
        || mechanic == Mechanic::fastAerial || mechanic == Mechanic::ceilingShot || mechanic == Mechanic::frontFlick || mechanic == Mechanic::musty
        || mechanic == Mechanic::groundAirDribble || mechanic == Mechanic::airRoll;
}
constexpr bool onLessonPath(Mechanic mechanic)
{
    return onLessonPath(mechanic, !BT_DEV_BUILD || BT_PLAYTEST_BUILD);
}
// Hidden lessons retain their progress and original dependencies for when they return.
constexpr int visibleParent(const PathNode& node, bool sharable = (!BT_DEV_BUILD || BT_PLAYTEST_BUILD))
{
    return node.after >= 0 && onLessonPath(path[static_cast<std::size_t>(node.after)].mechanic, sharable) ? node.after : -1;
}
constexpr std::size_t lessonCountFor(bool sharable)
{
    return static_cast<std::size_t>(std::ranges::count_if(path, [sharable](const auto& node) {
        return onLessonPath(node.mechanic, sharable);
    }));
}
inline constexpr std::size_t lessonCount = lessonCountFor(!BT_DEV_BUILD || BT_PLAYTEST_BUILD);

// The path drawn as tech trees growing downward, side by side. Trees that train the same thing share a panel: the
// ground moves, the ball, and the air, which runs on up the wall. A node's level is how many it builds on below the
// top of its panel, and its place is where its middle sits across the panel, in columns. Every end of a tree gets a
// column of its own, in path order, and the others sit midway between what they lead to.
inline constexpr std::array<const char*, 3> panelNames{"Movement", "Ball", "Air and Wall"};
inline constexpr int treeLevels = 6, secondTreeLevel = 4; // A panel's second tree starts clear of its first.
struct TreeSpot { int panel = 0, level = 0; float place = 0.f; };
struct Tree {
    std::array<TreeSpot, mechanicCount> spots{};
    std::array<int, panelNames.size()> columns{};
};
constexpr Tree pathTree(bool sharable = (!BT_DEV_BUILD || BT_PLAYTEST_BUILD))
{
    Tree tree{};
    std::array<int, panelNames.size()> trees{};
    std::array<int, mechanicCount> wide{}; // How many columns a node's own tree takes.
    const int size = static_cast<int>(path.size());
    for (int root = 0; root < size; ++root) {
        const auto& top = path[static_cast<std::size_t>(root)];
        if (visibleParent(top, sharable) >= 0 || !onLessonPath(top.mechanic, sharable)) continue;
        const int panel = top.branch == Branch::movement ? 0 : top.branch == Branch::ball ? 1 : 2;
        int ends = 0;
        std::array<bool, mechanicCount> mine{};
        const auto place = [&](auto&& self, int index, int level) -> float {
            float first = -1.f, last = -1.f;
            for (int i = 0; i < size; ++i) {
                const auto& next = path[static_cast<std::size_t>(i)];
                if (next.after != index || !onLessonPath(next.mechanic, sharable)) continue;
                last = self(self, i, level + 1);
                if (first < 0.f) first = last;
            }
            const float at = first < 0.f ? static_cast<float>(ends++) + .5f : (first + last) * .5f;
            tree.spots[static_cast<std::size_t>(index)] = {panel, level, at};
            mine[static_cast<std::size_t>(index)] = true;
            return at;
        };
        // Give independent air skills their own columns. The reset branch needs four rows.
        const bool air = panel == 2;
        const int offset = air ? tree.columns[panel] : 0;
        const int start = air || trees[panel] == 0 ? 0 : secondTreeLevel;
        ++trees[panel];
        place(place, root, start);
        for (std::size_t i = 0; i < mine.size(); ++i)
            if (mine[i]) {
                tree.spots[i].place += static_cast<float>(offset);
                wide[i] = ends;
            }
        auto& columns = tree.columns[static_cast<std::size_t>(panel)];
        columns = std::max(columns, offset + ends);
    }
    // A narrower tree sits in the middle of its panel.
    for (std::size_t i = 0; i < tree.spots.size(); ++i)
        if (tree.spots[i].panel != 2) tree.spots[i].place += static_cast<float>(tree.columns[static_cast<std::size_t>(tree.spots[i].panel)] - wide[i]) * .5f;
    return tree;
}

constexpr const PathNode& nodeOf(Mechanic mechanic)
{
    for (const auto& node : path) if (node.mechanic == mechanic) return node;
    return path[0];
}

// ---- Drills -------------------------------------------------------------------------

enum class Drill : std::uint8_t {
    backflip, flipCancel, rollLanding, halfFlipBoost, halfFlip,
    frontFlip, rollFlip, rollCancel, speedBoost, speedFlip,
    longJump, leanBack, tapJump, fastAerial,
    rollOver, tornado, rollLift, rollPoint, rollSteer, rollFlight,
    race, ballRace, kickoff, highBall, rollBall,
    // Shown with a recorded run (MechanicsLabRuns.h) and judged by MechanicsLabMoves.h.
    waveLean, waveFlip, wavedash, zapLean, zapJump, zapDash, chainSide, chainDouble, chainDash,
    stallSpin, stallPress, stall, carry, dribbleTurn, dribble, powerFlip, powerCancel, powerShot,
    flickTurn, flickFlip, flick45, mustyTilt, mustyFlip, musty, breeziSpin, breeziFlip, breezi,
    wallTouch, airCarry, airDribble, ceilingLand, ceilingFlip, ceilingShot, resetWheels, resetUse, flipReset,
    popWall, popWheels, popFlip, popReset, tapBoard, tapRead, doubleTap, chainFlip, doubleReset,
    // Against Sensei, live. First a race without boost, then the mechanic on a goal he defends.
    waveRace, zapRace, chainRace,
    versusDribble, versusPower, versus45, versusMusty, versusBreezi, versusAir, versusCeiling, versusReset, versusPop, versusTap, versusDouble, versusStall,
    // Append new IDs so editor requests keep pointing at the same step.
    speedSnap, aerialBoost, aerialTilt, catchBall, flickSet, flickJump, ceilingRoll, ceilingPop, ceilingJump, ceilingDrop, ceilingClimb,
    rollCatch, flickLand, beatClock, aerialBoth,
    hoodSet, hoodFlip, frontFlick, versusFront, mustySet, groundPop, groundCarry, groundAir, versusGround,
    rollSave, rollPuzzle, rollCircle, ringStraight, ringBend, ringInverted,
    count
};
inline constexpr std::size_t drillCount = static_cast<std::size_t>(Drill::count), firstRecorded = 25, firstLive = 70;

enum class Kind : std::uint8_t { step, full, scenario };

// Where a rep begins. Air drills wait at their launch position until the first input.
struct Spawn { Vec position{}; float yaw = 0.f; Vec launchPosition{}, launchVelocity{}; };

struct DrillRules {
    Mechanic mechanic;
    Kind kind;
    unsigned reps;       // Clean reps before Continue is offered. The full mechanic needs them in a row.
    float seconds;       // Longest a rep can run.
    Spawn player, sensei;
    bool launches = false;
    bool slowStart = false; // The first clean reps are in slow motion. The last one is at full speed.
    bool ball = false;      // The rep needs the ball.
};

inline constexpr float quarterTurn = 1.57079633f;
inline constexpr float laneHalfWidth = 1400.f;
inline constexpr float raceStart = 1400.f, raceFinish = -1400.f, raceHalfWidth = 900.f;
// Beat the clock works like Musty's speed flip pack: the time starts with the first input. In RocketSim a perfect speed
// flip gets there in 1.91 s, one a little outside the usual timing marks in 2.00, and boosting without a flip in 2.06.
// In the game itself the lesson's flip is a little slower than that (about 1.98) and boosting alone takes 2.04. The
// player found 2.05 too easy and then asked for 1.95, faster than the lesson's own flip.
inline constexpr float beatClockSeconds = 1.95f;
inline constexpr Vec highBallSpot{0.f, 900.f, 950.f};
inline constexpr Vec rollBallSpot{0.f, 1500.f, 1150.f};
inline constexpr Vec ballRaceSpot{0.f, 2300.f, 93.f};
// The half flip's last test: the ball rolls in from one side and crosses in front of the goal about when a half flip
// and a short drive get there.
inline constexpr float crossingSpeed = 750.f;
constexpr Vec crossingBall(float side) { return {1800.f * side, 2600.f, 93.f}; }
constexpr Vec crossingVelocity(float side) { return {-crossingSpeed * side, 0.f, 0.f}; }

// The goal mouth past the line. Goal resets are off during a lesson, so a ball that gets here carries on into the net.
inline constexpr float netLine = 5125.f, netSpeed = 500.f, netDepth = 5320.f;
inline bool inGoalMouth(Vec at) { return at.y >= netLine && std::abs(at.x) <= 800.f && at.z <= 549.f; }
// Leave room for the ball radius before the engine's goal explosion. The ball
// keeps moving across the mouth and dropping under gravity until the next rep.
inline float netFollowThrough(float y, float speed)
{
    return std::min(speed, std::max(0.f, 5190.f - y) * 8.f);
}
// The ball's speed towards the net there. A slow one is finished off, so it never sits on the line.
inline float netPush(Vec at, float going) { return at.y < netDepth && going > -100.f && going < netSpeed ? netSpeed : going; }

namespace detail {
// Ground lanes keep the demonstration ahead of the player's camera and both cars clear of the walls.
inline constexpr Spawn turnPlayer{{-250.f, 0.f, 17.f}, quarterTurn}, turnSensei{{330.f, 1650.f, 17.f}, quarterTurn};
inline constexpr Spawn dashPlayer{{-250.f, -2600.f, 17.f}, quarterTurn}, dashSensei{{330.f, -1750.f, 17.f}, quarterTurn};
inline constexpr Spawn risePlayer{{-250.f, -1400.f, 17.f}, quarterTurn}, riseSensei{{330.f, -600.f, 17.f}, quarterTurn};
inline constexpr Spawn rollPlayer{{-250.f, -3600.f, 17.f}, quarterTurn, {-250.f, -3600.f, 900.f}, {0.f, 750.f, 500.f}};
inline constexpr Spawn rollSensei{{400.f, -3200.f, 17.f}, quarterTurn, {400.f, -3200.f, 900.f}, {0.f, 750.f, 500.f}};
inline constexpr Spawn ringSensei{{-250.f, -3300.f, 17.f}, quarterTurn, {-250.f, -3300.f, 900.f}, {0.f, 750.f, 500.f}};
// Both starts sit in the middle of the area from which RocketSim reaches the ball.
inline constexpr Spawn ballPlayer{{-500.f, -3600.f, 17.f}, quarterTurn, {-500.f, -3600.f, 900.f}, {0.f, 750.f, 500.f}};
inline constexpr Spawn ballSensei{{350.f, -3600.f, 17.f}, quarterTurn, {350.f, -3600.f, 900.f}, {0.f, 750.f, 500.f}};
// Where the player watches from. The recorded run decides where a rep with the ball begins.
inline constexpr Spawn flyPlayer{{0.f, -1400.f, 17.f}, quarterTurn};
// A loose ball with no boost. Sensei is closer and only drives, so the player has to dash past him.
inline constexpr Spawn loosePlayer{{-450.f, -2000.f, 17.f}, quarterTurn}, looseSensei{{450.f, -1700.f, 17.f}, quarterTurn};
inline constexpr Spawn keeper{{0.f, 4700.f, 17.f}, -quarterTurn};
// Thrown at the ground or the side wall on its roof. See launchOf.
inline constexpr Spawn savePlayer{{-700.f, -2600.f, 17.f}, quarterTurn, {330.f, -1900.f, 1150.f}, {0.f, 1500.f, -420.f}};
inline constexpr Spawn saveSensei{{330.f, -1900.f, 17.f}, quarterTurn, {330.f, -1900.f, 1150.f}, {0.f, 1500.f, -420.f}};
// Held still in front of a wall, low enough to watch from the ground.
inline constexpr Spawn wallPlayer{{120.f, -3000.f, 17.f}, quarterTurn, {330.f, -1600.f, 430.f}, {}};
inline constexpr Spawn wallSensei{{330.f, -1600.f, 17.f}, quarterTurn, {330.f, -1600.f, 430.f}, {}};
// Spins without steering need more air time than the guided flights.
inline constexpr Spawn spinPlayer{{-250.f, -2600.f, 17.f}, quarterTurn, {-250.f, -2600.f, 1000.f}, {0.f, 500.f, 750.f}};
inline constexpr Spawn spinSensei{{330.f, -1600.f, 17.f}, quarterTurn, {330.f, -1600.f, 1000.f}, {0.f, 500.f, 750.f}};
}

inline constexpr std::array<DrillRules, drillCount> drills{{
    {Mechanic::halfFlip, Kind::step, 2, 2.6f, detail::turnPlayer, detail::turnSensei},
    {Mechanic::halfFlip, Kind::step, 3, 2.2f, detail::turnPlayer, detail::turnSensei, false, true},
    {Mechanic::halfFlip, Kind::step, 3, 2.6f, detail::turnPlayer, detail::turnSensei, false, true},
    {Mechanic::halfFlip, Kind::step, 2, 2.8f, detail::turnPlayer, detail::turnSensei},
    {Mechanic::halfFlip, Kind::full, 3, 2.8f, detail::turnPlayer, detail::turnSensei},

    {Mechanic::speedFlip, Kind::step, 2, 2.2f, detail::dashPlayer, detail::dashSensei},
    {Mechanic::speedFlip, Kind::step, 2, 2.2f, detail::dashPlayer, detail::dashSensei},
    {Mechanic::speedFlip, Kind::step, 3, 2.4f, detail::dashPlayer, detail::dashSensei, false, true},
    {Mechanic::speedFlip, Kind::step, 3, 2.4f, detail::dashPlayer, detail::dashSensei, false, true},
    {Mechanic::speedFlip, Kind::full, 3, 2.4f, detail::dashPlayer, detail::dashSensei},

    {Mechanic::fastAerial, Kind::step, 2, 1.0f, detail::risePlayer, detail::riseSensei},
    {Mechanic::fastAerial, Kind::step, 2, 1.0f, detail::risePlayer, detail::riseSensei},
    {Mechanic::fastAerial, Kind::step, 3, 1.5f, detail::risePlayer, detail::riseSensei},
    {Mechanic::fastAerial, Kind::full, 3, 1.5f, detail::risePlayer, detail::riseSensei},

    {Mechanic::airRoll, Kind::step, 2, 5.0f, detail::spinPlayer, detail::spinSensei, true},
    {Mechanic::airRoll, Kind::step, 2, 5.0f, detail::spinPlayer, detail::spinSensei, true},
    // Two slow reps, then three at full speed.
    {Mechanic::airRoll, Kind::step, 5, 4.0f, detail::spinPlayer, detail::spinSensei, true, true},
    {Mechanic::airRoll, Kind::step, 5, 5.0f, detail::spinPlayer, detail::spinSensei, true, true},
    {Mechanic::airRoll, Kind::step, 5, 3.2f, detail::rollPlayer, detail::rollSensei, true, true},
    {Mechanic::airRoll, Kind::full, 3, 9.0f, detail::rollPlayer, detail::ringSensei, true, true},

    {Mechanic::halfFlip, Kind::scenario, 1, 5.0f, {{-350.f, raceStart, 17.f}, quarterTurn}, {{350.f, raceStart, 17.f}, quarterTurn}},
    {Mechanic::halfFlip, Kind::scenario, 2, 12.f, {{0.f, -200.f, 17.f}, -quarterTurn}, {{0.f, 4900.f, 17.f}, -quarterTurn}},
    {Mechanic::speedFlip, Kind::scenario, 2, 4.5f, {{-2048.f, -2560.f, 17.f}, .89605538f}, {{2048.f, 2560.f, 17.f}, -2.24553727f}},
    {Mechanic::fastAerial, Kind::scenario, 2, 4.0f, {{-500.f, -700.f, 17.f}, 1.2698f}, {{500.f, -700.f, 17.f}, 1.8718f}},
    {Mechanic::airRoll, Kind::scenario, 2, 6.0f, detail::ballPlayer, detail::ballSensei, true},

    {Mechanic::wavedash, Kind::step, 2, 3.0f, detail::dashPlayer, detail::dashSensei, false, false, false},
    {Mechanic::wavedash, Kind::step, 3, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::wavedash, Kind::full, 3, 3.0f, detail::dashPlayer, detail::dashSensei, false, false, false},

    {Mechanic::zapDash, Kind::step, 2, 3.0f, detail::dashPlayer, detail::dashSensei, false, false, false},
    {Mechanic::zapDash, Kind::step, 3, 3.2f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::zapDash, Kind::full, 3, 3.4f, detail::dashPlayer, detail::dashSensei, false, false, false},

    {Mechanic::chainDash, Kind::step, 3, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::chainDash, Kind::step, 3, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::chainDash, Kind::full, 2, 4.2f, detail::dashPlayer, detail::dashSensei, false, false, false},

    {Mechanic::stall, Kind::step, 2, 3.0f, detail::dashPlayer, detail::dashSensei, false, false, false},
    {Mechanic::stall, Kind::step, 3, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::stall, Kind::full, 3, 3.6f, detail::dashPlayer, detail::dashSensei, false, false, false},

    {Mechanic::dribble, Kind::step, 2, 7.2f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::dribble, Kind::step, 2, 9.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::dribble, Kind::full, 2, 11.5f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::powerShot, Kind::step, 2, 3.6f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::powerShot, Kind::step, 3, 3.6f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::powerShot, Kind::full, 3, 4.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::flick45, Kind::step, 2, 2.6f, detail::dashPlayer, detail::dashSensei},
    {Mechanic::flick45, Kind::step, 2, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::flick45, Kind::full, 2, 9.5f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::musty, Kind::step, 2, 2.6f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::musty, Kind::step, 3, 2.8f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::musty, Kind::full, 2, 9.5f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::breezi, Kind::step, 2, 3.0f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::breezi, Kind::step, 3, 3.2f, detail::dashPlayer, detail::dashSensei, false, true, false},
    {Mechanic::breezi, Kind::full, 2, 9.5f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::airDribble, Kind::step, 2, 5.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::airDribble, Kind::step, 2, 5.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::airDribble, Kind::full, 2, 12.f, detail::flyPlayer, detail::flyPlayer, false, true, true},

    {Mechanic::ceilingShot, Kind::step, 2, 7.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::ceilingShot, Kind::step, 2, 7.0f, detail::flyPlayer, detail::flyPlayer, false, false, true}, // Easy: real timing.
    {Mechanic::ceilingShot, Kind::full, 2, 12.f, detail::flyPlayer, detail::flyPlayer, false, true, true},

    {Mechanic::flipReset, Kind::step, 3, 3.0f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::flipReset, Kind::step, 3, 5.0f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::flipReset, Kind::full, 2, 12.f, detail::flyPlayer, detail::flyPlayer, false, true, true},

    {Mechanic::popReset, Kind::step, 2, 6.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::popReset, Kind::step, 3, 3.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::popReset, Kind::step, 3, 4.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::popReset, Kind::full, 2, 12.f, detail::flyPlayer, detail::flyPlayer, false, true, true},

    {Mechanic::doubleTap, Kind::step, 2, 6.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::doubleTap, Kind::step, 2, 4.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::doubleTap, Kind::full, 2, 8.0f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::doubleReset, Kind::step, 3, 3.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::doubleReset, Kind::full, 1, 12.f, detail::flyPlayer, detail::flyPlayer, false, false, true},

    {Mechanic::wavedash, Kind::scenario, 2, 8.0f, detail::loosePlayer, detail::looseSensei},
    {Mechanic::zapDash, Kind::scenario, 2, 8.0f, detail::loosePlayer, detail::looseSensei},
    {Mechanic::chainDash, Kind::scenario, 2, 8.0f, detail::loosePlayer, detail::looseSensei},
    {Mechanic::dribble, Kind::scenario, 2, 12.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::powerShot, Kind::scenario, 2, 6.0f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::flick45, Kind::scenario, 2, 11.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::musty, Kind::scenario, 2, 11.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::breezi, Kind::scenario, 2, 11.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::airDribble, Kind::scenario, 2, 13.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::ceilingShot, Kind::scenario, 2, 13.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::flipReset, Kind::scenario, 2, 13.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::popReset, Kind::scenario, 2, 13.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::doubleTap, Kind::scenario, 2, 9.0f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::doubleReset, Kind::scenario, 1, 14.f, detail::flyPlayer, detail::keeper, false, false, true},
    // The stall's closing shot: a double reset off the wall, with a stall to get the second one.
    {Mechanic::stall, Kind::scenario, 1, 14.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::speedFlip, Kind::step, 2, 1.6f, detail::dashPlayer, detail::dashSensei, false, true},
    {Mechanic::fastAerial, Kind::step, 1, .7f, detail::risePlayer, detail::riseSensei},
    {Mechanic::fastAerial, Kind::step, 2, 1.f, detail::risePlayer, detail::riseSensei},
    {Mechanic::dribble, Kind::step, 2, 4.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::flick45, Kind::step, 2, 7.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::flick45, Kind::step, 2, 3.f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::ceilingShot, Kind::step, 2, 6.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::ceilingShot, Kind::step, 2, 4.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::ceilingShot, Kind::step, 2, 5.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::ceilingShot, Kind::step, 2, 3.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::ceilingShot, Kind::step, 2, 2.f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::dribble, Kind::step, 2, 6.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::flick45, Kind::step, 2, 3.4f, detail::dashPlayer, detail::dashSensei},
    // Alone from the diagonal kickoff spot. Sensei watches from the side.
    {Mechanic::speedFlip, Kind::scenario, 3, beatClockSeconds, {{-2048.f, -2560.f, 17.f}, .89605538f}, {{1500.f, -1500.f, 17.f}, 2.35619449f}},
    {Mechanic::fastAerial, Kind::step, 2, 1.5f, detail::risePlayer, detail::riseSensei},

    {Mechanic::frontFlick, Kind::step, 2, 7.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::frontFlick, Kind::step, 3, 3.5f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::frontFlick, Kind::full, 2, 9.5f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::frontFlick, Kind::scenario, 2, 11.f, detail::flyPlayer, detail::keeper, false, false, true},
    {Mechanic::musty, Kind::step, 2, 7.f, detail::flyPlayer, detail::flyPlayer, false, false, true},
    {Mechanic::groundAirDribble, Kind::step, 2, 4.f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::groundAirDribble, Kind::step, 2, 5.f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::groundAirDribble, Kind::full, 2, 10.f, detail::flyPlayer, detail::flyPlayer, false, true, true},
    {Mechanic::groundAirDribble, Kind::scenario, 2, 11.f, detail::flyPlayer, detail::keeper, false, false, true},

    {Mechanic::airRoll, Kind::step, 4, 3.0f, detail::savePlayer, detail::saveSensei, true, true},
    {Mechanic::airRoll, Kind::step, 1, 0.f, detail::wallPlayer, detail::wallSensei, true},
    {Mechanic::airRoll, Kind::step, 4, 4.0f, detail::spinPlayer, detail::spinSensei, true, true},
    {Mechanic::airRoll, Kind::step, 1, 8.f, detail::rollPlayer, detail::ringSensei, true},
    {Mechanic::airRoll, Kind::step, 1, 8.f, detail::rollPlayer, detail::ringSensei, true},
    {Mechanic::airRoll, Kind::step, 2, 8.f, detail::rollPlayer, detail::ringSensei, true, true},
}};

constexpr const DrillRules& rules(Drill drill) { return drills[static_cast<std::size_t>(drill)]; }
constexpr bool dashRace(Drill drill) { return drill >= Drill::waveRace && drill <= Drill::chainRace; }
constexpr bool versus(Drill drill) { return (drill >= Drill::versusDribble && drill <= Drill::versusStall) || drill == Drill::versusFront || drill == Drill::versusGround; } // Sensei defends, driven by the practice bot.
// The air roll steps with a simulated run of their own (MechanicsLabAirRuns.h).
constexpr bool airStep(Drill drill) { return drill >= Drill::rollSave && drill <= Drill::ringInverted; }
constexpr bool recorded(Drill drill) { return (drill >= Drill::waveLean && drill <= Drill::doubleReset) || versus(drill)
        || (drill >= Drill::catchBall && drill != Drill::beatClock && drill != Drill::aerialBoth && !airStep(drill)); }
// Reps that end by carrying the ball into the circle on the ground.
constexpr bool endsInCircle(Drill drill) { return drill == Drill::carry || drill == Drill::dribbleTurn || drill == Drill::dribble; }
// The player has to cancel a flip in these, so the HUD tells them when.
constexpr bool cancels(Drill drill)
{
    const auto mechanic = rules(drill).mechanic;
    return (mechanic == Mechanic::halfFlip && drill != Drill::backflip)
        || (mechanic == Mechanic::speedFlip && drill != Drill::frontFlip && drill != Drill::rollFlip);
}
// A slow replay follows the demonstration only where the inputs come too fast to read: the same hard steps the player
// starts in slow motion, and the three inputs of a fast aerial. An easy step or a whole mechanic is shown once.
constexpr bool slowDemo(Drill drill)
{
    return (rules(drill).kind == Kind::step && rules(drill).slowStart) || drill == Drill::aerialBoth;
}
// Where the player begins a rep. Without a ball that is where Sensei just showed it. In a race he has his own lane.
constexpr const Spawn& playerSpawn(Drill drill)
{
    const auto& rule = rules(drill);
    return rule.kind != Kind::scenario && !rule.ball ? rule.sensei : rule.player;
}
// How a launched rep begins. Only the landing step starts any other way than level and facing down the lane:
// on its roof, falling to the ground or flying into the side wall, half a roll from its wheels either way.
struct Launch { Vec position, velocity, nose, roof; };
constexpr Launch launchOf(Drill drill, bool wall = false)
{
    const auto& spawn = playerSpawn(drill);
    if (drill != Drill::rollSave) return {spawn.launchPosition, spawn.launchVelocity, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
    if (!wall) return {spawn.launchPosition, spawn.launchVelocity, {0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}};
    return {{2150.f, -1900.f, 900.f}, {1500.f, 650.f, 300.f}, {0.f, 1.f, 0.f}, {1.f, 0.f, 0.f}};
}
inline constexpr float sideWall = 4096.f;
// The recorded run a drill starts from. Against Sensei that is the full mechanic's.
constexpr Drill runOf(Drill drill)
{
    if (!versus(drill)) return drill;
    if (drill == Drill::versusStall) return Drill::doubleReset;
    if (drill == Drill::versusFront) return Drill::frontFlick;
    if (drill == Drill::versusGround) return Drill::groundAir;
    for (std::size_t i = firstRecorded; i < firstLive; ++i)
        if (drills[i].mechanic == rules(drill).mechanic && drills[i].kind == Kind::full) return static_cast<Drill>(i);
    return drill;
}

// Game speed for the next rep. Hard steps start slow and speed up with every clean rep.
constexpr float repSpeed(Drill drill, unsigned clean)
{
    const auto& rule = rules(drill);
    if (!rule.slowStart || clean >= 2 || clean + 1 >= rule.reps) return 1.f;
    if (rule.kind == Kind::full) return clean ? 1.f : .75f; // All of the pieces are known by now.
    return clean == 0 ? .5f : .75f;
}

// Both cars wait for a count of three, then go together.
constexpr bool countsDown(Drill drill) { return rules(drill).kind == Kind::scenario && !rules(drill).launches && !versus(drill) && drill != Drill::beatClock; }

// Drills that use the ball. It stays hidden in the others.
constexpr bool usesBall(Drill drill)
{
    if (recorded(drill)) return rules(drill).ball;
    return rules(drill).kind == Kind::scenario && drill != Drill::race;
}
constexpr bool usesGuide(Drill drill)
{
    const auto mechanic = rules(drill).mechanic;
    return mechanic == Mechanic::speedFlip || mechanic == Mechanic::airRoll;
}

inline std::vector<Drill> drillsFor(Mechanic mechanic, std::optional<Kind> only = {})
{
    using enum Drill;
    std::vector<Drill> result;
    switch (mechanic) {
    case Mechanic::speedFlip: result = {frontFlip, rollFlip, rollCancel, speedBoost, speedFlip, beatClock, kickoff}; break;
    case Mechanic::fastAerial: result = {aerialTilt, tapJump, aerialBoth, fastAerial, highBall}; break;
    case Mechanic::airRoll: result = {rollSave, tornado, ringStraight, ringInverted, rollPuzzle, ringBend, rollBall, rollFlight}; break;
    case Mechanic::dribble: result = {catchBall, rollCatch, carry, dribbleTurn, dribble, versusDribble}; break;
    case Mechanic::flick45: result = {flickSet, flickTurn, flickFlip, flickLand, flick45, versus45}; break;
    case Mechanic::musty: result = {mustySet, mustyTilt, mustyFlip, musty, versusMusty}; break;
    case Mechanic::ceilingShot: result = {ceilingRoll, ceilingPop, ceilingJump, ceilingLand, ceilingFlip, ceilingShot, versusCeiling}; break;
    default:
        for (std::size_t i = 0; i < drillCount; ++i)
            if (drills[i].mechanic == mechanic) result.push_back(static_cast<Drill>(i));
    }
    if (only) std::erase_if(result, [&](Drill drill) { return rules(drill).kind != *only; });
    return result;
}
inline Drill fullDrill(Mechanic mechanic) { return drillsFor(mechanic, Kind::full).front(); }

// The same launch and forward-facing gates throughout. Only one new demand at a time.
constexpr bool uprightRoute(Drill d) { return d == Drill::ringStraight || d == Drill::ringBend; }
constexpr bool ringRoute(Drill d) { return uprightRoute(d) || d == Drill::ringInverted || d == Drill::rollFlight; }
namespace routes {
using training::rings::Ring;
constexpr Ring gate(int n, float x, float z, float radius = training::rings::presets[0].radius)
{
    return {{x, -2100.f + 1300.f * (n - 1), z}, {0.f, 1.f, 0.f}, radius, n};
}
inline constexpr std::array straight{gate(1, -250, 1050), gate(2, -250, 1050), gate(3, -250, 1050)};
inline constexpr std::array bend{gate(1, -250, 1050), gate(2, -200, 1050), gate(3, 20, 1050), gate(4, 420, 1050)};
inline constexpr std::array inverted{gate(1, -250, 1050), gate(2, -250, 1050), gate(3, -250, 1050), gate(4, -250, 1050)};
inline constexpr std::array weave{gate(1, -250, 1080, 360), gate(2, -80, 1000, 360), gate(3, 210, 1150, 360),
                                  gate(4, 130, 1020, 360), gate(5, -180, 1080, 360)};
inline constexpr auto leftWeave = [] {
    auto result = weave;
    for (auto& gate : result) gate.center.x = 2.f * detail::ringSensei.launchPosition.x - gate.center.x;
    return result;
}();
}
constexpr std::span<const training::rings::Ring> route(Drill d, bool mirrored = false)
{
    if (d == Drill::ringStraight) return routes::straight;
    if (d == Drill::ringBend) return routes::bend;
    if (d == Drill::ringInverted) return routes::inverted;
    if (d == Drill::rollFlight) return mirrored ? routes::leftWeave : routes::weave;
    return {};
}
constexpr Vec labPoint(training::rings::Vec p) { return {p.x, p.y, p.z}; }
constexpr training::rings::Vec ringPoint(Vec p) { return {p.x, p.y, p.z}; }

// ---- One physics sample of the player's car -----------------------------------------

struct Frame {
    Vec position{0.f, 0.f, 17.f}, velocity{}, spin{};
    Vec forward{0.f, 1.f, 0.f}, right{-1.f, 0.f, 0.f}, up{0.f, 0.f, 1.f};
    float pitch = 0.f, yaw = 0.f, roll = 0.f;       // Nose up, nose right, roll right.
    float throttle = 0.f, steer = 0.f;
    float dodgeForward = 0.f, dodgeSide = 0.f;      // The game's dodge axes, when it fills them.
    bool jump = false, boost = false, handbrake = false;
    bool grounded = true, dodging = false, doubleJumped = false;
    bool hasFlip = true;                            // A dodge is still available.
    bool touching = false;                          // Hit the ball since the last sample.
    Vec ball{0.f, 0.f, -1000.f}, ballVelocity{};    // Far below the floor when there is no ball.

    float rollRate() const { return -dot(spin, forward); }
    bool anyInput() const
    {
        return jump || boost || handbrake || std::abs(throttle) > .12f || std::abs(steer) > .18f
            || std::abs(pitch) > .25f || std::abs(roll) > .25f;
    }
};

// What the arena did during a scenario.
struct World {
    bool playerTouched = false, senseiTouched = false, goal = false, senseiFinished = false;
    bool hasTarget = false; // Some dribble steps end in a circle on the ground.
    Vec target{};
};
inline constexpr float circleRadius = 430.f; // The finish circle's reach on the ground, the size of an Easy ring in Rings.

// ---- Judging ------------------------------------------------------------------------

enum class Check : std::uint8_t {
    none, flipped, backFlip, frontFlip, fullTurn, quickFlip, rollAtFlip, rollHeld, cancelled, cancelEarly,
    cancelLate, cancelFast, cancelHeld, roofDown, rolled, wheelsDown, turnedAround, straight, boosted, boostHeld,
    topSpeed, quickTurn, boostWithJump, longJump, leaned, letGo, secondJump, notFlipped, soon, height,
    oneTurn, rollKept, against, turns, noTouch, noseOnLine, rings, finished, firstTouch, scored, hitBall, inBounds,
    drift, gain, noseUp, onMarker,
    backWheels, frontWheels, landFirst, popUp, dashTiming, dashGain, sideFlip, dashCount, dashGap, stallRoll, stalled,
    carried, carTurn, hitInFlip, shotCancel, shotSpeed, shotSide, flickTurned, diagonalFlip, noseDown, spun,
    wallHit, softTouch, jumpedOffWall, airTouches, onCeiling, resetGot, resetUsed, popped, airHit, board, rebound, secondReset,
    reachedBall, pastSensei, circle,
    boostStart, oneJump, catchRoof, lostFront, lostBack, lostSide, flickPosition, flickLift, flickTooFar, flickContact,
    wallRoll, wallPop, wallJump, ceilingRise, fallOff, saveFlip, shotHigh, shotLeft, shotRight, flickMiss, ceilingMiss,
    popHard, popSoft, ballCeiling, cleanSetup, halfFlipped, clock,
    noseBack, jumpWithHit, groundPop, rollTurn, puzzle, inverted, noseLoop,
};
inline constexpr Check lastCheck = Check::noseLoop;

struct Result {
    Check check = Check::none;
    bool pass = true;
    int value = 0;       // The measured number, when the advice mentions one.
    float at = 0.f;      // When it went wrong. The earliest broken input is the one worth fixing.
};

struct Report {
    std::vector<Result> results;
    float seconds = 0.f;

    bool clean() const
    {
        return !results.empty() && std::ranges::all_of(results, [](const Result& r) { return r.pass; });
    }
    const Result* firstFault() const
    {
        const Result* worst = nullptr;
        for (const auto& r : results) if (!r.pass && (!worst || r.at < worst->at)) worst = &r;
        return worst;
    }
};

} // namespace ascend::lab
