#pragma once

// Goal Target: what the drills, Freeplay and the Benchmark can stand in the goal instead of a barrier. It is Freestyle's
// target, bigger or smaller with the difficulty, and a goal only counts once the ball has knocked it down.

#include "FreestyleScore.h"
#include "Training.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

namespace training {

// Medium is the size of Freestyle's.
constexpr float goalTargetRadius(Difficulty difficulty)
{
    constexpr float medium = ascend::freestyle::target::radius;
    return difficulty == Difficulty::easy ? medium * 1.5f : difficulty == Difficulty::hard ? medium * .715f : medium;
}

// Where one stands, as a barrier's gap is given: across from the goal's middle and up, as seen by whoever shoots at it.
struct GoalTargetSpot {
    float x = 0.f, z = 0.f, radius = 0.f;
};

// How far its middle stays from the frame: enough for the ball-sized clearance, and for the hinge bar beside it,
// which on a big one reaches further than that.
constexpr float goalTargetMargin(float radius)
{
    return std::max(radius + ascend::freestyle::target::clear, radius * ascend::freestyle::target::hingeDrop + 6.f);
}

// In the middle of the gap a barrier of that difficulty would have left.
inline GoalTargetSpot goalTargetSpot(Difficulty difficulty, Rectangle gap)
{
    const float radius = goalTargetRadius(difficulty), clear = ascend::freestyle::target::clear;
    const float margin = goalTargetMargin(radius), side = goalHalfWidth - margin;
    // Low ones keep the floor clear of the hinge bar under them.
    return {std::clamp((gap.left + gap.right) * .5f, -side, side),
            std::clamp((gap.bottom + gap.top) * .5f, radius * 1.2f + clear, goalHeight - margin), radius};
}

// The drills and the Benchmark stand it against the goal's frame: `along` (0 to 1) of the way up one post, across under
// the crossbar, down the other and back along the floor. topHalf keeps it to the crossbar and the posts above halfway.
inline GoalTargetSpot goalTargetEdgeSpot(Difficulty difficulty, float along, bool topHalf)
{
    const float radius = goalTargetRadius(difficulty), clear = ascend::freestyle::target::clear;
    const float side = goalHalfWidth - goalTargetMargin(radius), high = goalHeight - goalTargetMargin(radius);
    const float low = topHalf ? goalHeight * .5f : radius * 1.2f + clear;
    const float post = high - low, bar = side * 2.f;
    float at = std::clamp(along, 0.f, 1.f) * (post * 2.f + bar * (topHalf ? 1.f : 2.f));
    if (at < post) return {-side, low + at, radius};
    at -= post;
    if (at < bar) return {-side + at, high, radius};
    at -= bar;
    if (at < post) return {side, high - at, radius};
    return {side - (at - post), low, radius};
}

// A target in one of the goals.
class GoalTarget {
public:
    using Clock = std::chrono::steady_clock;
    GoalTarget() = default;
    GoalTarget(GoalTargetSpot spot, float centerX, float planeY)
        : spot_(spot), centerX_(centerX), plane_(std::abs(planeY)), sign_(planeY < 0.f ? -1.f : 1.f) {}

    const GoalTargetSpot& spot() const { return spot_; }
    float centerX() const { return centerX_; }
    float plane() const { return plane_; } // How far up the field its goal line is, whichever goal it is in.
    float sign() const { return sign_; }   // -1 in the goal at negative Y.
    bool down() const { return hitAt_.has_value(); }
    // How long ago it was struck, while it has been.
    std::optional<float> fallenFor(Clock::time_point now) const
    {
        if (!hitAt_) return std::nullopt;
        return std::chrono::duration<float>(now - *hitAt_).count();
    }

    // Whether the ball, on its way from one place to the next, knocked it down just now.
    bool strike(Position from, Position to, Clock::time_point now = Clock::now())
    {
        if (hitAt_ || !reaches(from, to)) return false;
        hitAt_ = now;
        return true;
    }

    // Call every frame. The goal replay stands it up again, and it goes down again as the ball shown gets there.
    // True when it has just done so.
    bool follow(bool replaying, std::optional<Position> ball, Clock::time_point now = Clock::now())
    {
        if (replaying) {
            if (!replay_) {
                replay_ = Replay{down()};
                hitAt_.reset();
            }
            if (!ball || !replay_->knocked || hitAt_) return false;
            // The replay can open with the ball still in the net, so it has to be seen short of the goal first.
            const float depth = ball->y * sign_ - plane_;
            if (depth < -500.f) replay_->short_ = true;
            // Past the face it has hit it, however far apart the replay's steps were.
            if (!replay_->short_ || (depth < 0.f && !reaches(*ball, *ball))) return false;
            hitAt_ = now;
            return true;
        }
        if (replay_) {
            if (replay_->knocked && !hitAt_) hitAt_ = Clock::time_point{}; // Skipped past it: long since down.
            replay_.reset();
        }
        return false;
    }

private:
    bool reaches(Position from, Position to) const
    {
        namespace shape = ascend::freestyle::target;
        // In the frame of Freestyle's goal: across from its middle and toward its line at goalPlane.
        const auto local = [&](Position p) {
            return ascend::freestyle::Vec{(p.x - centerX_) * sign_, p.y * sign_ - plane_ + ascend::freestyle::goalPlane, p.z};
        };
        // Further than any ball flies in one step: it was put there.
        if (std::hypot(to.x - from.x, to.y - from.y, to.z - from.z) > 2500.f) return false;
        return shape::contact({spot_.x, ascend::freestyle::goalPlane, spot_.z}, local(from), local(to), spot_.radius).has_value();
    }

    struct Replay {
        bool knocked = false, short_ = false;
    };
    GoalTargetSpot spot_{};
    float centerX_ = 0.f, plane_ = ascend::freestyle::goalPlane, sign_ = 1.f;
    std::optional<Clock::time_point> hitAt_;
    std::optional<Replay> replay_;
};

} // namespace training
