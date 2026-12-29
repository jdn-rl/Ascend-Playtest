#include "FreeplayTraining.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

namespace {

using namespace training;
using namespace training::freeplay;

constexpr std::array<Goal, 2> goals{{{45.f, 5100.f}, {-65.f, -5130.f}}};

void require(bool condition, std::string_view message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void checkClocks()
{
    Session unlimited({}, goals, 10);
    unlimited.advance(10'000., true);
    require(!unlimited.timed() && !unlimited.expired() && unlimited.elapsed() == 10'000.,
            "Unlimited Freeplay stays active");

    require(stepMinutes(19, 1) == 20 && stepMinutes(20, 1) == 21
            && stepMinutes(25, -1) == 24 && stepMinutes(20, -1) == 19,
            "Freeplay session length uses one-minute steps throughout");
    require(stepMinutes(minimumMinutes, -1) == minimumMinutes && stepMinutes(maximumMinutes, 1) == maximumMinutes,
            "Freeplay session length stays within its supported bounds");
    require(Session({Mode::timed, 17}, goals, 10).remaining() == 17 * 60.
            && Session({Mode::timed, 23}, goals, 10).remaining() == 23 * 60.,
            "Freeplay starts with the chosen custom session length");

    Session timed({Mode::timed, 10}, goals, 10);
    require(timed.remaining() == 600., "Timed duration comes from the selection");
    timed.advance(18., false);
    timed.advance(std::numeric_limits<double>::quiet_NaN(), true);
    timed.advance(-1., true);
    require(timed.remaining() == 600., "Paused, invalid and backwards ticks preserve the clock");
    timed.advance(0.25, true);
    require(timed.recordGoal() && !timed.recordGoal(), "Duplicate native goal callbacks count once");
    timed.advance(5., true);
    timed.setBarrier(Difficulty::easy, MovingBarrierMode::realisticKeeper);
    timed.resetBarriers();
    require(timed.goalPending() && timed.remaining() == 594.75 && timed.goals() == 1
                && timed.hasBarriers() && !timed.barrier(0).keeper.empty(),
            "Time counts through goals and changing the barrier preserves the timer and score");
    timed.resumeAfterGoal();
    require(timed.recordGoal() && timed.goals() == 2, "The next native round accepts another goal");
    timed.resumeAfterGoal();
    timed.advance(650., true);
    require(timed.expired() && timed.remaining() == 0. && timed.elapsed() == 600. && !timed.recordGoal(),
            "Expiration clamps at zero and ignores subsequent goals");
    require(timed.recordGoal(true) && timed.goals() == 3 && !timed.recordGoal(true),
            "An airborne final goal can count once with the clock at zero");

    const WarmupRoutine routine{};
    const auto& block = routine.blocks.at(warmupTarget);
    require(block.target == warmupTarget && !block.enabled && block.minutes == 0
                && block.barrier == Difficulty::fullGoal && block.movingBarrier == MovingBarrierMode::movingOpening,
            "Legacy routines start with a disabled Freeplay block and native open goals");
    Session warmup({Mode::timed, 20}, goals, 10, 1);
    require(warmup.remaining() == 60., "Warmup minutes take priority over standalone duration");
    warmup.advance(60., true);
    require(warmup.expired(), "A Warmup block expires with the active-play clock");
    require(warmup.recordGoal(true) && warmup.goals() == 1, "Goal recorded before extending stays counted");
    warmup.resumeAfterGoal();
    warmup.extend(3);
    require(!warmup.expired() && warmup.remaining() == 180. && warmup.elapsed() == 60. && warmup.goals() == 1,
            "Extending a warmup Freeplay block adds minutes while keeping elapsed time and goals");
}

void checkResume()
{
    const SessionChoice random{{Mode::timed, 10, Difficulty::easy}, true};
    auto changed = random;
    changed.options.barrier = Difficulty::hard;
    changed.options.movement = MovingBarrierMode::realisticKeeper;
    require(resumesSession(random, changed, false) && resumesSession(random, changed, true),
            "Changing the barrier with Random Favorite on resumes the running clock");
    const SessionChoice fixed{random.options, false};
    require(resumesSession(fixed, {changed.options, false}, true), "A fixed map resumes while it is loaded");
    require(!resumesSession(fixed, {changed.options, false}, false), "Picking another map starts over");
    require(resumesSession(random, {changed.options, false}, true)
                && !resumesSession(random, {changed.options, false}, false),
            "Leaving Random Favorite resumes only on the chosen map");
    require(!resumesSession(fixed, changed, true), "Turning Random Favorite on rolls a map");
    changed.options.minutes = 15;
    require(!resumesSession(random, changed, true), "A new session length starts over");
    changed.options.mode = Mode::unlimited;
    require(!resumesSession(random, changed, true), "A new mode starts over");
    require(resumesSession({{Mode::unlimited, 5}, true}, {{Mode::unlimited, 20}, true}, false),
            "The hidden session length doesn't affect Unlimited");
}

void checkMovingOpenings()
{
    Session moving({Mode::unlimited, 5, Difficulty::medium}, goals, 21);
    Session sameSeed({Mode::unlimited, 5, Difficulty::medium}, goals, 21);
    require(moving.barrier(0).opening.left == sameSeed.barrier(0).opening.left,
            "A deterministic seed reproduces the barrier start");
    const auto initial = moving.barrier(0).opening;
    moving.sampleBall({0.f, 0.f, 90.f}, {}, standardRadius, .2f);
    {
        // The replay shows the barriers as they were at each point of the play, then new ones for the next.
        Session played = moving;
        std::array<float, 3> seen{};
        for (int i = 0; i < 3; ++i) {
            played.sampleBall({0.f, 1000.f * (i + 1), 90.f}, {}, standardRadius, .25f);
            seen[i] = played.barrier(0).opening.left;
        }
        played.recordGoal();
        for (int i = 0; i < 3; ++i)
            require(std::abs(played.replayBarriers({40.f, 1000.f * (i + 1), 90.f})[0].opening.left - seen[i]) < .01f, "A goal replay moves the barriers as they moved in the play");
        require(std::abs(played.replayBarriers({0.f, 1000.f, 90.f})[0].opening.left - seen[0]) < .01f, "A replay that starts again finds its place");
    }
    const auto after = moving.barrier(0).opening;
    require(std::abs(after.left - initial.left) > 0.1f && after.left >= -goalHalfWidth
                && after.right <= goalHalfWidth && after.bottom == 0.f,
            "Moving opening travels inside the mouth and keeps a ground lane");
    moving.resetBarriers();
    require(moving.barrier(0).opening.left != initial.left, "A manual reset rolls a fresh opening position");
}

void checkStaticOpenings()
{
    Session session({Mode::unlimited, 5, Difficulty::medium, MovingBarrierMode::off}, goals, 46);
    const auto openingKey = [](const auto& opening) { return std::pair{opening.left, opening.bottom}; };
    int relocations = 0;
    for (int i = 0; i < 60; ++i) {
        const auto prior = openingKey(session.barrier(0).opening);
        session.sampleBall({1000.f, 1500.f, 290.f}, {0.f, 1200.f, 0.f}, standardRadius, .02f);
        require(openingKey(session.barrier(0).opening) == prior, "Static barriers stay put during live play");
        session.resetBarriers();
        relocations += openingKey(session.barrier(0).opening) != prior;
    }
    require(relocations > 0 && relocations < 60, "Some resets give the static barrier a new position");
}

void checkKeepers()
{
    Session keeper({Mode::unlimited, 5, Difficulty::easy, MovingBarrierMode::realisticKeeper}, goals, 32);
    const auto start = keeper.barrier(0).keeper.at(0);
    // The vertex at(0) is the keeper's right edge, so half a width past its middle.
    const float halfWidth = [&] {
        float low = start.x;
        for (const auto& vertex : keeper.barrier(0).keeper) low = std::min(low, vertex.x);
        return (start.x - low) * .5f;
    }();
    for (int i = 0; i < 250; ++i) keeper.sampleBall({2'000.f, 0.f, 1'100.f}, {}, standardRadius, .02f);
    require(std::abs(keeper.barrier(0).keeper.at(0).x - halfWidth) < 60.f,
            "A keeper waits in the middle while the ball is at midfield");
    for (int i = 0; i < 90; ++i) keeper.sampleBall({2'000.f, 3'300.f, 1'100.f}, {}, standardRadius, .02f);
    const auto shaded = keeper.barrier(0).keeper.at(0);
    require(shaded.x > halfWidth + 100.f && shaded.y == start.y,
            "A keeper covers the side of a high ball in its end while staying on the ground");
    const auto targetX = goals[0].centerX + shaded.x - 65.f;
    for (int i = 0; i < 20; ++i) keeper.sampleBall({targetX, 4500.f, 650.f}, {}, standardRadius, .02f);
    require(keeper.barrier(0).keeper.at(0).y > start.y + 100.f,
            "A keeper jumps to meet a reachable high ball");
    Session replay = keeper;
    const Position uniqueBall{targetX, 4976.f, 700.f};
    replay.sampleBall(uniqueBall, {}, standardRadius, .02f);
    const std::array saved{replay.barrier(0).keeper, replay.barrier(1).keeper};
    replay.recordGoal();
    replay.setBarrier(Difficulty::hard, MovingBarrierMode::off);
    const auto& recovered = replay.replayBarriers(uniqueBall);
    for (std::size_t goal = 0; goal < saved.size(); ++goal) {
        require(recovered[goal].keeper.size() == saved[goal].size(), "Replay retains both original keepers after changing settings");
        for (std::size_t point = 0; point < saved[goal].size(); ++point) {
            const auto expected = saved[goal][point];
            const auto actual = recovered[goal].keeper[point];
            require(actual.x == expected.x && actual.y == expected.y, "Replay reconstructs every original keeper vertex");
        }
    }
    for (int i = 0; i < 45; ++i) keeper.sampleBall({targetX, 4500.f, 90.f}, {}, standardRadius, .02f);
    require(keeper.barrier(0).keeper.at(0).y == start.y,
            "The keeper lands after the high ball drops");
    for (std::size_t i = 0; i < goals.size(); ++i) {
        for (const auto& vertex : keeper.barrier(i).keeper) {
            require(std::abs(vertex.x) <= goalHalfWidth && vertex.y >= 0.f && vertex.y <= goalHeight,
                    "Both keepers stay inside their respective goal mouths");
        }
    }

    Session collision({Mode::unlimited, 5, Difficulty::medium, MovingBarrierMode::realisticKeeper}, goals, 32);
    const auto& shape = collision.barrier(0).keeper;
    const float worldX = goals[0].centerX + (shape[0].x + shape[1].x) * .5f;
    const float z = shape[0].y + 175.f;
    collision.sampleBall({worldX, 4950.f, z}, {0.f, 2000.f, 0.f}, standardRadius, 0.f);
    const auto rebound = collision.sampleBall({worldX, 5120.f, z}, {0.f, 2000.f, 0.f}, standardRadius, 0.f);
    require(rebound && rebound->velocity.y < 0.f, "The visible realistic keeper reflects the incoming ball");
}

void checkGoalSides()
{
    Session off({}, goals, 24);
    require(!off.hasBarriers(), "Default Freeplay has open goals");
    for (const auto& face : goals) {
        Session blocked({Mode::unlimited, 5, Difficulty::hard, MovingBarrierMode::off}, goals, 24);
        const auto sign = face.planeY > 0.f ? 1.f : -1.f;
        const Position cameraSide{face.centerX + 550.f * sign, (std::abs(face.planeY) - 180.f) * sign, 260.f};
        const Position goalSide{cameraSide.x, face.planeY + 20.f * sign, cameraSide.z};
        const Position incoming{5.f, 2100.f * sign, 10.f};
        blocked.sampleBall(cameraSide, incoming, standardRadius, 0.f);
        off.sampleBall(cameraSide, incoming, standardRadius, 0.f);
        require(!off.sampleBall(goalSide, incoming, standardRadius, 0.f), "Disabled barriers leave both nets open");
        const auto rebound = blocked.sampleBall(goalSide, incoming, standardRadius, 0.f);
        require(rebound && rebound->velocity.y * sign < 0.f && rebound->velocity.x == incoming.x
                    && rebound->location.y * sign < std::abs(face.planeY) - standardRadius,
                "Both world-space goal faces reflect an incoming ball back into the arena");

        blocked.sampleBall(cameraSide, incoming, standardRadius, 0.f);
        blocked.resetBallSample();
        require(!blocked.sampleBall(goalSide, incoming, standardRadius, 0.f),
                "The first sample after a native teleport never sweeps a false impact");

        const float openX = face.centerX - 600.f * sign;
        blocked.sampleBall({openX, cameraSide.y, 190.f}, incoming, standardRadius, 0.f);
        require(!blocked.sampleBall({openX, goalSide.y, 190.f}, incoming, standardRadius, 0.f),
                "A clean shot passes through either opening");
    }
}

// With targets up the goals are open, and a goal only counts if it knocked its target down.
void checkTargets()
{
    Session session({Mode::unlimited, 5, Difficulty::medium, MovingBarrierMode::target}, goals, 24);
    require(session.hasTargets() && !session.hasBarriers(), "A target stands in place of the barrier");
    for (std::size_t i = 0; i < goals.size(); ++i) {
        const auto sign = goals[i].planeY > 0.f ? 1.f : -1.f;
        auto spot = session.target(i).spot();
        const float aim = goals[i].centerX + spot.x * sign, wide = aim + (spot.x > 0.f ? -500.f : 500.f) * sign;
        const Position in{0.f, 2000.f * sign, 0.f};
        const auto shoot = [&](float x, float z) {
            session.resetBallSample();
            const Position before{x, goals[i].planeY - 500.f * sign, z}, after{x, goals[i].planeY + 30.f * sign, z};
            require(!session.sampleBall(before, in, standardRadius, .02f) && !session.sampleBall(after, in, standardRadius, .02f),
                    "A target never turns the ball back");
        };
        const int scored = session.goals();
        shoot(wide, spot.z);
        require(session.recordGoal() && !session.goalCounted() && session.goals() == scored && !session.takeKnock(),
                "A goal past the target does not count");
        session.resumeAfterGoal();
        spot = session.target(i).spot(); // It stands somewhere new after every goal.
        shoot(goals[i].centerX + spot.x * sign, spot.z);
        require(session.target(i).down() && session.takeKnock() && !session.takeKnock(), "A ball through it knocks it down, once");
        require(session.recordGoal() && session.goalCounted() && session.goals() == scored + 1, "That goal counts");
        session.resumeAfterGoal();
        require(!session.target(i).down(), "It stands again for the next one");
    }
    session.setBarrier(Difficulty::medium, MovingBarrierMode::off);
    require(session.hasBarriers() && !session.hasTargets(), "The barrier takes its place again");
}

} // namespace

int main()
{
    checkClocks();
    checkResume();
    checkMovingOpenings();
    checkStaticOpenings();
    checkKeepers();
    checkGoalSides();
    checkTargets();
    std::cout << "Freeplay core checks passed.\n";
}
