#pragma once

// Takes a ball that rests on the car up into the air and keeps pushing it at the goal.
// The match bots' policies answer a carry with a flick and almost never with this.
// The numbers were searched for in RocketSim (see research/BOT_MATCH_LADDER.md).

#include "NeuralBot.h"

namespace training::team_bots::air_carry {
using neural_bot::Vec3;

inline constexpr int jumpTicks = 14, secondJump = 18, secondJumpEnd = 22;

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 scaled(Vec3 v, float by) { return {v.x * by, v.y * by, v.z * by}; }
inline Vec3 plus(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline float length(Vec3 v) { return std::hypot(v.x, v.y, v.z); }
inline Vec3 unit(Vec3 v) { return scaled(v, 1.f / std::max(1e-3f, length(v))); }

// `side` is 1 for a car that attacks positive Y and -1 for the other.
inline Vec3 toGoal(Vec3 from, float side) { return {-from.x, side * 5120.f - from.y, 0.f}; }

// The ball rests on a car that is driving at the goal, fast enough to lift it and slow enough to stay under it.
inline bool ready(const neural_bot::Physics& ball, const neural_bot::Car& car, float side)
{
    const auto& v = car.physics.velocity;
    const auto gap = ball.position - car.physics.position, goal = toGoal(ball.position, side);
    const float speed = std::hypot(v.x, v.y), away = length(goal);
    return car.onGround && car.up.z > .95f && gap.z > 100.f && gap.z < 175.f && std::hypot(gap.x, gap.y) < 100.f
        && length(ball.velocity - v) < 300.f && speed > 600.f && speed < 1700.f && away > 1800.f && away < 8000.f
        && goal.x * v.x + goal.y * v.y > .6f * speed * away;
}

// Tick 0 is the takeoff. A second jump without a direction follows the first, as a flip would lose the ball.
inline neural_bot::Action step(int tick, const neural_bot::Physics& ball, const neural_bot::Car& car, float side)
{
    neural_bot::Action result;
    result.throttle = 1.f;
    if (tick < jumpTicks || (tick >= secondJump && tick < secondJumpEnd)) {
        result.jump = result.boost = true;
        result.pitch = tick < jumpTicks && !car.onGround ? .93f : 0.f;
        return result;
    }
    const auto gap = ball.position - car.physics.position, drift = ball.velocity - car.physics.velocity;
    // Which way the ball should be pushed: at the goal, against any sideways drift, and up while it is low or falling.
    const auto goal = unit(toGoal(ball.position, side));
    const auto flat = unit({goal.x + (goal.x * 2890.f - ball.velocity.x) / 1177.f, goal.y + (goal.y * 2890.f - ball.velocity.y) / 1177.f, 0.f});
    const float rise = std::clamp(3.41f + .385f * (127.f - ball.velocity.z) / 1000.f + .872f * (872.f - ball.position.z) / 1000.f, .2f, 1.5f);
    const Vec3 push{flat.x * std::cos(rise), flat.y * std::cos(rise), std::sin(rise)};
    // The car belongs behind the ball on that line. Beside the line it hangs back, so it gets round the ball first.
    const auto beside = gap - scaled(push, dot(gap, push));
    const float reach = 107.f + .19f * length(beside);
    auto pull = plus(scaled(gap - scaled(push, reach), 11.f), scaled(plus(drift, scaled(push, 154.f)), 1.38f));
    pull.z += 650.f;
    const Vec3 left{-flat.y, flat.x, 0.f};
    pull = plus(pull, scaled(left, 1.3f * dot(gap, left) - .24f * dot(drift, left)));

    const auto f = car.forward, u = car.up, right = cross(u, f), nose = unit(pull);
    result.boost = car.boost > 0.f && dot(pull, f) > 1214.f;
    // Roof to the sky, or back at the car's own half when the nose points straight up.
    const float steep = std::max(0.f, f.z);
    const auto aim = cross(f, nose), level = cross(u, unit({-flat.x * steep, -flat.y * steep, 1.f - steep}));
    const float turn = dot(f, nose) < 0.f ? 16.2f : 8.1f;
    const auto input = [&](Vec3 axis, float wanted) { return std::clamp(wanted - .52f * dot(car.physics.angularVelocity, axis), -1.f, 1.f); };
    const auto pitchAxis = scaled(right, -1.f), rollAxis = scaled(f, -1.f);
    result.pitch = input(pitchAxis, turn * dot(aim, pitchAxis));
    result.yaw = input(u, turn * dot(aim, u));
    result.roll = input(rollAxis, 4.5f * dot(level, rollAxis));
    return result;
}

} // namespace training::team_bots::air_carry