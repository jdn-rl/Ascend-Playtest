#pragma once

// Sensei as an easy goalkeeper, for the lessons where the player tries a new mechanic on him.
// He waits in the net and drives straight at a ball that comes along the ground. Against the ceiling shot he also
// follows the ball along his line and jumps for it, but he is slow, reads it a little off and has no boost.

#include "MechanicsLabRules.h"

namespace ascend::lab {

// The other mechanics against Sensei keep the practice bot.
constexpr bool easyKeeper(Drill drill)
{
    return drill == Drill::ballRace || drill == Drill::versusDribble || drill == Drill::versus45 || drill == Drill::versusCeiling
        || drill == Drill::versusFront || drill == Drill::versusMusty || drill == Drill::versusGround;
}

struct KeeperMove { float throttle = 0.f, steer = 0.f; bool jump = false; };

// The high ball. He turns side on, slides along his line to where it will cross and goes up for it, with a second jump
// for a high one. tests/sim/KeeperCheck.cpp counts how many he keeps out.
inline KeeperMove guardHigh(unsigned wins, Vec position, Vec velocity, Vec forward, Vec ball, Vec ballVelocity)
{
    const float skill = std::min(1.f, .2f * static_cast<float>(wins));
    const float fastest = 950.f + 350.f * skill, late = 80.f - 60.f * skill; // How far off his read is.
    const float speed = dot(velocity, forward);
    const bool coming = ballVelocity.y > 250.f && ball.y < position.y;
    // Until it is shot he follows the ball across the goal, a little ahead of it. Then he goes for where it is headed.
    const float time = coming ? std::clamp((position.y - ball.y) / ballVelocity.y, 0.f, 2.5f) : 0.f;
    const bool shot = coming && time < 1.6f;
    float to = shot ? ball.x + ballVelocity.x * time : (ball.x + ballVelocity.x * .6f) * .6f;
    to = std::clamp(to - std::copysign(shot ? late : 0.f, to - position.x), -780.f, 780.f);
    const float off = to - position.x;

    KeeperMove move;
    // Where the ball is when a jump begun now gets there, and how high that jump goes.
    const auto heightIn = [&](float t) { return ball.z + ballVelocity.z * t - 325.f * t * t; };
    const bool airborne = position.z > 40.f;
    const float cross = heightIn(time);
    const bool high = cross > 330.f;
    if (shot && !airborne)
        move.jump = time < (high ? .62f : .40f) && std::abs(ball.x + ballVelocity.x * time - position.x) < 380.f && cross > 150.f && cross < 560.f;
    else if (airborne) // The first jump held, then let go and pressed again on the way up.
        move.jump = velocity.z > 0.f && (position.z < 85.f || (high && position.z > 105.f));

    // Side on to the shooter, so that he covers the goal by rolling forwards and back.
    const float ahead = forward.x >= 0.f ? 1.f : -1.f, way = off * ahead >= 0.f ? 1.f : -1.f;
    const bool turned = std::abs(forward.x) > .85f;
    const float home = std::clamp((4860.f - position.y) / 500.f, -.6f, .6f); // Back onto his line as he goes.
    const Vec aim{ahead, home * way, 0.f};
    const float turn = std::atan2(forward.x * aim.y - forward.y * aim.x, forward.x * aim.x + forward.y * aim.y);
    const float wanted = !turned ? 450.f : std::abs(off) < 45.f ? 0.f : way * std::min(fastest, 3.5f * std::abs(off) + 120.f);
    move.throttle = std::clamp((wanted - speed) / 150.f, -1.f, 1.f);
    move.steer = std::clamp(turn * 2.5f, -1.f, 1.f) * (speed < -30.f ? -1.f : 1.f);
    return move;
}

inline KeeperMove keepGoal(Drill drill, unsigned wins, Vec position, Vec velocity, Vec forward, Vec ball, Vec ballVelocity)
{
    if (drill == Drill::versusCeiling) return guardHigh(wins, position, velocity, forward, ball, ballVelocity);
    const bool race = drill == Drill::ballRace;
    // How far out he comes to meet the ball, and how fast. He gets a little quicker with every goal he lets in.
    const float range = race ? 1400.f : 2400.f;
    const float fastest = race ? 700.f : std::min(1200.f, 800.f + 100.f * static_cast<float>(wins));
    const float speed = dot(velocity, forward);
    const auto stop = [&] { return KeeperMove{std::abs(speed) > 60.f ? speed > 0.f ? -1.f : 1.f : 0.f, 0.f}; };

    const Vec gap{ball.x - position.x, ball.y - position.y, 0.f};
    const bool past = ball.y > position.y - 60.f; // He never turns round after it.
    if (past || ball.z > 230.f || length(gap) > range) return stop();
    // Straight at it, a little ahead of where it is going.
    const float ahead = std::min(.5f, length(gap) / 1800.f);
    const Vec to{gap.x + ballVelocity.x * ahead, gap.y, 0.f};
    const float turn = std::atan2(forward.x * to.y - forward.y * to.x, forward.x * to.x + forward.y * to.y);
    return {std::clamp((fastest - speed) / 150.f, -1.f, 1.f), std::clamp(turn * 3.f, -1.f, 1.f)};
}

} // namespace ascend::lab
