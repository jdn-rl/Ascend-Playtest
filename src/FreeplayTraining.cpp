#include "FreeplayTraining.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace training::freeplay {
namespace {

float side(const Goal& goal)
{
    return goal.planeY < 0.f ? -1.f : 1.f;
}

Position toLocal(Position position, const Goal& goal)
{
    position.x -= goal.centerX;
    return orient(position, side(goal));
}

} // namespace

Session::Session(Options options, std::array<Goal, 2> goals, std::uint32_t seed, int warmupMinutes)
    : options_(options), faces_(goals), rng_(seed)
{
    if (warmupMinutes > 0) duration_ = std::min(warmupMinutes, 15) * 60.;
    else if (options_.mode == Mode::timed) duration_ = clampMinutes(options_.minutes) * 60.;
    resetBarriers();
}

void Session::advance(double seconds, bool playable)
{
    if (!playable || expired() || !std::isfinite(seconds) || seconds <= 0.) return;
    elapsed_ = timed() ? std::min(elapsed_ + seconds, duration_) : elapsed_ + seconds;
}

void Session::extend(int minutes)
{
    if (minutes <= 0) return;
    duration_ = std::max(duration_, elapsed_) + minutes * 60.;
}

bool Session::recordGoal(bool finalFlight, std::optional<Position> ball)
{
    if (goalPending_ || (expired() && !finalFlight)) return false;
    goalCounted_ = true;
    if (hasTargets()) {
        goalCounted_ = false;
        for (auto& target : targets_) {
            if (ball && ball->y * target.sign() < 0.f) continue; // The target in the other goal.
            if (ball && previousBall_ && target.strike(*previousBall_, *ball)) knocked_ = true;
            goalCounted_ |= target.down();
        }
    }
    goalPending_ = true;
    if (goalCounted_) ++goals_;
    resetBallSample();
    return true;
}

void Session::resumeAfterGoal()
{
    if (!goalPending_) return;
    goalPending_ = false;
    moments_.clear();
    moment_ = 0;
    resetBarriers();
}

void Session::setBarrier(Difficulty difficulty, MovingBarrierMode movement)
{
    if (difficulty == options_.barrier && movement == options_.movement) return;
    options_.barrier = difficulty;
    options_.movement = movement;
    barriers_ = {};
    barriersInitialized_ = false;
    resetBarriers();
}

const std::array<Barrier, 2>& Session::replayBarriers(Position ball)
{
    if (moments_.empty()) {
        for (std::size_t i = 0; i < shown_.size(); ++i) shown_[i] = barriers_[i].shape;
        return shown_;
    }
    const auto gap = [&](std::size_t i) {
        const auto& at = moments_[i].ball;
        return std::hypot(at.x - ball.x, at.y - ball.y, at.z - ball.z);
    };
    const auto nearest = [&](std::size_t from, std::size_t to) {
        std::size_t best = from;
        float bestGap = gap(from);
        for (auto i = from + 1; i < to; ++i) {
            const float distance = gap(i);
            if (distance < bestGap) {
                best = i;
                bestGap = distance;
            }
        }
        return std::pair{best, bestGap};
    };
    // A replay runs forward, so look just ahead first. A jump or a fresh replay searches the whole play.
    moment_ = std::min(moment_, moments_.size() - 1);
    const auto [ahead, aheadGap] = nearest(moment_, std::min(moments_.size(), moment_ + 60));
    moment_ = aheadGap < 250.f ? ahead : nearest(0, moments_.size()).first;
    const auto& moment = moments_[moment_];
    for (std::size_t i = 0; i < shown_.size(); ++i) {
        const auto& shape = moment.shapes[i];
        shown_[i].opening = shape.opening;
        updateKeeperBlockerPolygon(shown_[i].keeper, shape.keeperDifficulty, {shape.keeperX, shape.keeperBottom});
    }
    return shown_;
}

void Session::resetBallSample()
{
    previousBall_.reset();
}

void Session::resetBarriers()
{
    resetBallSample();
    if (hasTargets())
        for (std::size_t i = 0; i < targets_.size(); ++i) standTarget(i);
    if (!hasBarriers()) return;

    std::uniform_real_distribution<float> phase(0.f, 5.f);
    std::bernoulli_distribution moveStaticOpening(.35);
    std::uniform_int_distribution<std::size_t> slot(1, 7);
    for (std::size_t i = 0; i < barriers_.size(); ++i) {
        auto& barrier = barriers_[i];
        if (options_.movement == MovingBarrierMode::realisticKeeper) {
            barrier.keeper = startKeeper(options_.barrier, rng_);
        } else if (options_.movement == MovingBarrierMode::movingOpening) {
            barrier.time = phase(rng_);
        } else if (barriersInitialized_ && moveStaticOpening(rng_)) {
            barrier.openingSlot += slot(rng_);
        }
        updateBarrier(i, {}, 0.f);
    }
    barriersInitialized_ = true;
}

void Session::standTarget(std::size_t index)
{
    std::uniform_int_distribution<std::size_t> slot(0, 9); // targetOpening's ten places, high and low.
    const auto gap = targetOpening(options_.barrier, slot(rng_), false, 1);
    targets_[index] = GoalTarget(goalTargetSpot(options_.barrier, gap), faces_[index].centerX, faces_[index].planeY);
}

void Session::updateBarrier(std::size_t index, Position localBall, float seconds)
{
    auto& barrier = barriers_[index];
    if (options_.movement == MovingBarrierMode::realisticKeeper) {
        advanceKeeper(barrier.keeper, options_.barrier, localBall, seconds);
        updateKeeperBlockerPolygon(barrier.shape.keeper, options_.barrier, barrier.keeper);
    } else if (options_.movement == MovingBarrierMode::movingOpening) {
        // The existing opening speeds are multiples of 0.05 radians per second.
        constexpr float commonPeriod = 40.f * std::numbers::pi_v<float>;
        barrier.time = std::fmod(barrier.time + seconds, commonPeriod);
        barrier.shape.opening = movingTargetOpening(options_.barrier, 0, false, 1, 0.f, barrier.time);
    } else {
        barrier.shape.opening = targetOpening(options_.barrier, barrier.openingSlot, true, 1);
    }
}

std::optional<Rebound> Session::sampleBall(Position position, Position velocity, float radius, float motionSeconds)
{
    if ((!hasBarriers() && !hasTargets()) || goalPending_) return std::nullopt;
    const float delta = motionSeconds > 0.f ? std::min(motionSeconds, .25f) : 0.f;
    const auto previous = previousBall_;
    previousBall_ = position;
    if (hasTargets()) {
        const auto now = GoalTarget::Clock::now();
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            auto& target = targets_[i];
            // A fast shot can reach the goal between two samples, so look a little ahead on the way in.
            auto reach = position;
            if (velocity.y * target.sign() > 0.f) {
                const float lead = std::clamp(delta * 1.5f, 1.f / 120.f, 1.f / 20.f);
                reach = {position.x + velocity.x * lead, position.y + velocity.y * lead, position.z + velocity.z * lead};
            }
            if (previous && target.strike(*previous, reach, now)) knocked_ = true;
            // Hit, but no goal came of it and the ball has left: stand another.
            else if (target.fallenFor(now).value_or(0.f) > 2.f && position.y * target.sign() < target.plane() - 600.f)
                standTarget(i);
        }
        return std::nullopt;
    }
    if (options_.movement != MovingBarrierMode::off) {
        for (std::size_t i = 0; i < faces_.size(); ++i) updateBarrier(i, toLocal(position, faces_[i]), delta);
    }
    if (delta > 0.f) {
        Moment moment{position, {}};
        for (std::size_t i = 0; i < faces_.size(); ++i) {
            const auto& barrier = barriers_[i];
            moment.shapes[i] = {barrier.shape.opening,
                barrier.shape.keeper.empty() ? Difficulty::fullGoal : options_.barrier,
                barrier.keeper.centerX, barrier.keeper.bottom};
        }
        moments_.push_back(moment);
        if (moments_.size() > 2400) moments_.pop_front();
    }
    if (!previous || radius <= 0.f) return std::nullopt;

    for (std::size_t i = 0; i < faces_.size(); ++i) {
        const auto& face = faces_[i];
        const auto direction = side(face);
        const auto local = toLocal(position, face);
        const float plane = std::abs(face.planeY);
        if (velocity.y * direction <= 0.f || local.y < plane - radius) continue;

        const auto from = toLocal(*previous, face);
        const auto incoming = orient(velocity, direction);
        const auto& shape = barrier(i);
        const auto hit = options_.movement == MovingBarrierMode::realisticKeeper
            ? keeperRebound(from, local, incoming, radius, shape.keeper, plane)
            : blockerRebound(from, local, incoming, radius, shape.opening, plane);
        if (!hit) continue;

        Rebound result{orient(hit->location, direction), orient(hit->velocity, direction)};
        result.location.x += face.centerX;
        previousBall_ = result.location;
        return result;
    }
    return std::nullopt;
}

} // namespace training::freeplay
