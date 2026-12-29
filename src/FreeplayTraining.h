#pragma once

#include <deque>
#include "GoalTarget.h"
#include "Training.h"

namespace training::freeplay {

// These IDs extend separate existing lists. Warmup itself already uses glyph 6.
inline constexpr int warmupTarget = 6;
inline constexpr int glyph = 8;
inline constexpr std::array<const char*, 2> modeNames{"Unlimited", "Timed"};

enum class Mode { unlimited, timed };

inline constexpr int minimumMinutes = 1;
inline constexpr int maximumMinutes = 60;
constexpr int clampMinutes(int minutes)
{
    return std::clamp(minutes, minimumMinutes, maximumMinutes);
}

constexpr int stepMinutes(int minutes, int direction)
{
    return clampMinutes(minutes + std::clamp(direction, -1, 1));
}

struct Options {
    Mode mode = Mode::unlimited;
    int minutes = timedDurations.front();
    Difficulty barrier = Difficulty::fullGoal;
    MovingBarrierMode movement = MovingBarrierMode::movingOpening;
    bool operator==(const Options&) const = default;
};

// What Play needs to know about the running session and the menu's selection.
struct SessionChoice {
    Options options;
    bool randomArena = false;
};

// Only a new game mode, session length or map starts over. Barriers, speed and
// other options apply to the running clock. Random Favorite keeps the map it
// already rolled. arenaLoaded means the selected map is the one being played.
constexpr bool resumesSession(const SessionChoice& running, const SessionChoice& requested, bool arenaLoaded)
{
    return running.options.mode == requested.options.mode
        && (requested.options.mode != Mode::timed || running.options.minutes == requested.options.minutes)
        && (requested.randomArena ? running.randomArena : arenaLoaded);
}

struct Goal {
    float centerX;
    float planeY;
};

struct Barrier {
    Rectangle opening = goalMouth;
    Polygon keeper;
};

// The game adapter owns server/actor identity, native goals and native respawns.
class Session {
public:
    Session(Options options, std::array<Goal, 2> goals, std::uint32_t seed,
            int warmupMinutes = 0);

    void advance(double seconds, bool playable);
    void extend(int minutes);
    void setBarrier(Difficulty difficulty, MovingBarrierMode movement);
    // A new goal: true once for each. `ball` is where it was when the game reported it.
    bool recordGoal(bool finalFlight = false, std::optional<Position> ball = std::nullopt);
    // Whether that goal counted. With targets up, only one that knocked its target down does.
    bool goalCounted() const { return goalCounted_; }
    void resumeAfterGoal();
    void resetBallSample();
    void resetBarriers();
    std::optional<Rebound> sampleBall(Position position, Position velocity, float radius, float motionSeconds);

    bool timed() const { return duration_ > 0; }
    bool expired() const { return timed() && elapsed_ >= duration_; }
    bool goalPending() const { return goalPending_; }
    bool hasBarriers() const { return barrierUp(options_.barrier, options_.movement); }
    bool hasTargets() const { return targetUp(options_.barrier, options_.movement); }
    GoalTarget& target(std::size_t index) { return targets_.at(index); }
    bool takeKnock() { return std::exchange(knocked_, false); } // A target went down since this was last asked.
    double elapsed() const { return elapsed_; }
    double remaining() const { return timed() ? duration_ - elapsed_ : 0.; }
    int goals() const { return goals_; }
    const std::array<Goal, 2>& goalFaces() const { return faces_; }
    const Barrier& barrier(std::size_t index) const { return barriers_.at(index).shape; }

    // The barriers as they were when the ball was here, for the goal replay. Moves forward through the last play.
    const std::array<Barrier, 2>& replayBarriers(Position ball);

private:
    struct MomentBarrier {
        Rectangle opening;
        Difficulty keeperDifficulty = Difficulty::fullGoal;
        float keeperX = 0.f;
        float keeperBottom = 0.f;
    };
    struct Moment { Position ball; std::array<MomentBarrier, 2> shapes; };
    struct BarrierState {
        Barrier shape;
        KeeperMotion keeper;
        float time = 0.f;
        std::size_t openingSlot = 0;
    };

    void updateBarrier(std::size_t index, Position localBall, float seconds);
    void standTarget(std::size_t index);

    Options options_;
    std::array<Goal, 2> faces_;
    std::mt19937 rng_;
    std::array<BarrierState, 2> barriers_;
    std::array<GoalTarget, 2> targets_;
    bool knocked_ = false;
    bool goalCounted_ = true;
    std::optional<Position> previousBall_;
    std::deque<Moment> moments_; // The last seconds of play, with the barriers in them.
    std::size_t moment_ = 0;
    std::array<Barrier, 2> shown_{};
    double duration_ = 0.;
    bool barriersInitialized_ = false;
    double elapsed_ = 0.;
    int goals_ = 0;
    bool goalPending_ = false;
};

} // namespace training::freeplay
