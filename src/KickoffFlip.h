#pragma once

// A speed flip kickoff for the higher ranks, whose policies only front flip or drive into the ball. It flips
// down the field and hands the car back to the policy, which plays the ball itself: a second scripted flip got
// there first and then lost the kickoff. The numbers were searched for with tests/sim/KickoffSearch.cpp.

#include "NeuralBot.h"

#include <algorithm>
#include <cmath>

namespace training::team_bots::kickoff_flip {
using neural_bot::Action;
using neural_bot::Car;
using neural_bot::Vec3;

// Ticks count from the start of the round. Steering and dodging are given for a dodge to the car's right.
struct Plan {
    float lean;       // Steering before the jump.
    int leanTicks;    // How long it lasts, after which the car holds its line.
    int jump;         // When the first jump starts.
    int hold;         // How long the first jump is held.
    int dodge;        // Ticks from letting go to the dodge.
    float sideways;   // The dodge's share to the side.
    int cancel;       // Ticks from the dodge until the stick comes back.
    float roll;       // Air roll while the flip is cancelled.
    int rollTicks;
    float hand;       // Ball distance at which the policy takes the contact.
    float aim;        // How far beside the ball's middle it drives, toward the dodge.
};

// The five spawns as their distance from the middle line: corner, back side and back middle. Driving all the
// way to the ball, these get there in 1.88, 2.15 and 2.47 s, against 2.14, 2.40 and 2.65 s on boost alone.
enum Spawn { diagonal, offset, middle };
inline constexpr Plan plans[3]{
    {-.132f, 60, 44, 2, 5, .6f, 1, -1.f, 94, 650.f, -50.f},
    {-.532f, 43, 50, 6, 5, .619f, 4, 1.f, 33, 1100.f, 75.f},
    {-.307f, 68, 49, 2, 7, .693f, 2, 1.f, 49, 900.f, 25.f},
};

inline Spawn spawnOf(Vec3 car)
{
    return std::abs(car.x) > 1000.f ? diagonal : std::abs(car.x) > 100.f ? offset : middle;
}

// Which way it dodges, one side of the field the mirror of the other. A car in the middle goes right.
inline float sideOf(Vec3 car, float team)
{
    const float right = car.x * team; // Positive for a car on its own right hand side.
    return right > 100.f ? -1.f : 1.f;
}

class Run {
public:
    Run() = default;
    Run(const Plan& plan, const Car& car, float team) : plan_(plan), side_(sideOf(car.physics.position, team)), team_(team) {}

    // `tick` counts physics frames from the start of the round. False once it has nothing left to do and the
    // policy should take over.
    bool step(int tick, const Car& car, Vec3 ball, Action& result)
    {
        const auto& at = car.physics.position;
        auto to = ball - at;
        to.x += plan_.aim * side_ * team_;
        const float distance = std::hypot(to.x, to.y, to.z);
        const auto f = car.forward, u = car.up;
        const Vec3 right{u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x};
        const float angle = std::atan2(to.x * right.x + to.y * right.y + to.z * right.z, to.x * f.x + to.y * f.y + to.z * f.z);
        result = {};
        result.throttle = 1.f;
        const auto& v = car.physics.velocity;
        result.boost = std::hypot(v.x, v.y, v.z) < 2290.f; // At top speed it would only be wasted.

        const int release = plan_.jump + plan_.hold, dodge = release + plan_.dodge;
        if (tick < plan_.jump) {
            result.steer = tick < plan_.leanTicks ? plan_.lean * side_ : std::clamp(angle * 3.f, -1.f, 1.f);
        } else if (tick < release) {
            result.jump = true;
        } else if (tick < dodge) {
        } else if (tick < dodge + 2) {
            result.jump = true;
            result.pitch = -1.f;
            result.yaw = plan_.sideways * side_;
        } else if (!landed_ && !(car.onGround && tick > dodge + 30)) {
            // The stick comes back to stop the flip, then the car rolls onto its wheels facing the ball.
            if (tick < dodge + plan_.cancel) return true;
            if (tick < dodge + plan_.cancel + plan_.rollTicks) {
                result.pitch = 1.f;
                result.roll = plan_.roll * side_;
                return true;
            }
            const auto& w = car.physics.angularVelocity;
            const auto spin = [&](Vec3 axis) { return w.x * axis.x + w.y * axis.y + w.z * axis.z; };
            result.roll = std::clamp(right.z * 3.f + spin(f) * .4f, -1.f, 1.f);
            result.pitch = std::clamp(-f.z * 3.f + spin(right) * .4f, -1.f, 1.f);
            result.yaw = std::clamp(angle * 2.f - spin(u) * .4f, -1.f, 1.f);
        } else {
            landed_ = true;
            result.steer = std::clamp(angle * 3.f, -1.f, 1.f);
            if (car.onGround && distance < plan_.hand) return false;
        }
        return tick < 480;
    }

private:
    Plan plan_{};
    float side_{1.f}, team_{1.f};
    bool landed_{};
};

} // namespace training::team_bots::kickoff_flip
