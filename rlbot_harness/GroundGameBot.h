#pragma once

#include "../src/Performance.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ground_game {

constexpr float tickRate = 120.f;
constexpr float maxSteerPerTick = .075f;

struct Vec3 {
    float x{}, y{}, z{};
};

struct Observation {
    Vec3 car, carVelocity, forward, up;
    Vec3 attacker, attackerVelocity;
    Vec3 ball, ballVelocity;
    float yawRate{}, boost{};
    int goalSign{1};  // +1 defends Orange, -1 defends Blue.
    int grounded{1}; // Wheel contact. The up vector also gates wall driving.
};

enum class Mode { Hold, Shadow, FakeChallenge, Challenge, Retreat };

struct Input {
    float throttle{}, steer{};
    int boost{}, handbrake{};
    Mode mode{Mode::Hold};
};

struct Pressure {
    int reactionTicks;
    float spacing, exposure, fakeRange, speed;
};

inline constexpr std::array<Pressure, 8> ranks{{
    {34, 1540, 330,    0,  960}, // Bronze
    {29, 1440, 310,    0, 1040}, // Silver
    {24, 1340, 290,  900, 1120}, // Gold
    {20, 1240, 275, 1000, 1240}, // Platinum
    {16, 1140, 260, 1090, 1360}, // Diamond
    {13, 1050, 245, 1180, 1500}, // Champion
    {10,  970, 230, 1260, 1640}, // Grand Champion
    { 8,  900, 220, 1320, 1760}, // Supersonic Legend
}};

class Defender {
public:
    explicit Defender(int rank = 4) { reset(rank); }

    void reset(int rank) {
        pressure_ = ranks[std::clamp(rank, 0, static_cast<int>(ranks.size()) - 1)];
        mode_ = pending_ = Mode::Hold;
        pendingTicks_ = modeTicks_ = cooldown_ = 0;
        steer_ = 0;
        last_ = {};
        lastFrame_ = -1;
    }

    // Native input and viewport callbacks can observe the same physics frame.
    Input stepAtFrame(const Observation& o, int frame) {
        return stepAtFrame(frame, [&] { return o; });
    }

    template<class Observe>
    Input stepAtFrame(int frame, Observe&& observe) {
        training::perf::Scope profile("stepAtFrame");
        if (frame == lastFrame_) return last_;
        const int elapsed = lastFrame_ >= 0 && frame > lastFrame_ ? frame - lastFrame_ : 1;
        lastFrame_ = frame;
        return step(observe(), elapsed);
    }

    // Call once per new observation. Elapsed ticks may include missed samples.
    // Read confirmation counts observed samples only, with no extrapolated input.
    Input step(const Observation& o, int elapsedTicks = 1) {
        if (elapsedTicks <= 0) return last_;
        const int ticks = std::min(elapsedTicks, 8);
        modeTicks_ = std::min(modeTicks_ + ticks, 170);
        cooldown_ = std::max(0, cooldown_ - ticks);

        const bool ground = o.grounded && o.up.z > .55f;
        if (!ground) {
            pending_ = mode_ = Mode::Retreat;
            pendingTicks_ = modeTicks_ = 0;
            steer_ = 0;
            return last_ = {0, 0, 0, 0, mode_};
        }

        const float sign = static_cast<float>(o.goalSign);
        const float distance = planar(o.ball.x - o.car.x, o.ball.y - o.car.y);
        const float attackerGap = planar(o.ball.x - o.attacker.x, o.ball.y - o.attacker.y);
        const float attackerSpeed = planar(o.attackerVelocity.x, o.attackerVelocity.y);
        const float depth = (o.car.y - o.ball.y) * sign;
        const float lead = std::clamp(distance / 4200.f, .07f, .32f);
        const float nextX = std::clamp(o.ball.x + o.ballVelocity.x * lead, -3750.f, 3750.f);
        const float nextY = std::clamp(o.ball.y + o.ballVelocity.y * lead, -4900.f, 4900.f);
        const float nextZ = o.ball.z + o.ballVelocity.z * lead - 325.f * lead * lead;
        const bool rising = (o.ball.z > 132 && o.ballVelocity.z > 205 && nextZ > 200)
                         || (o.ball.z > 255 && nextZ > 210);
        const bool exposed = attackerGap > pressure_.exposure
                          && distance < attackerGap * 1.35f + 225.f
                             - .10f * std::min(attackerSpeed, 1500.f);
        const bool low = o.ball.z < 185 || (o.ballVelocity.z < -100 && nextZ < 163);
        const bool goalside = depth > 60 && depth < pressure_.spacing + 330;
        const float facingBall = (o.ball.x - o.car.x) * o.forward.x
                               + (o.ball.y - o.car.y) * o.forward.y;
        const bool stalled = distance < 2700 && attackerSpeed < 210
                          && planar(o.ballVelocity.x, o.ballVelocity.y) < 240
                          && facingBall > .55f * distance;
        const bool goalThreat = o.ball.y * sign > 4120 && std::abs(o.ball.x) < 1250;
        const bool inFakeRange = goalside && !goalThreat && distance < pressure_.fakeRange
                              && distance > 510 && o.ballVelocity.y * sign > 160
                              && attackerGap < 205;

        Mode read = Mode::Shadow;
        if (rising || depth < -190) {
            read = Mode::Retreat;
        } else if (low && depth > -75 && (exposed || (stalled && depth > 0)
                   || (goalThreat && distance < 620) || (mode_ == Mode::Challenge && distance < 360))) {
            read = Mode::Challenge;
        } else if (inFakeRange && (cooldown_ == 0 || (mode_ == Mode::FakeChallenge && modeTicks_ < 30))) {
            read = Mode::FakeChallenge;
        } else if (mode_ == Mode::FakeChallenge || (mode_ == Mode::Retreat && modeTicks_ < 32)) {
            read = Mode::Retreat;
        }

        if (read != pending_) {
            pending_ = read;
            pendingTicks_ = 0;
        }
        pendingTicks_ = std::min(pendingTicks_ + 1, pressure_.reactionTicks);
        if (read != mode_ && pendingTicks_ >= pressure_.reactionTicks) {
            if (mode_ == Mode::FakeChallenge || read == Mode::FakeChallenge) cooldown_ = 170;
            mode_ = read;
            modeTicks_ = 0;
        }
        if (mode_ == Mode::Hold) return last_ = {};

        const float goalY = sign * 5120.f;
        float targetX = nextX * .75f;
        float targetY = sign * std::clamp(sign * nextY + pressure_.spacing, -4700.f, 4620.f);
        float speed = pressure_.speed * .76f;
        if (mode_ == Mode::Challenge) {
            targetX = nextX;
            targetY = nextY;
            speed = std::min(2250.f, pressure_.speed + 580.f);
        } else if (mode_ == Mode::FakeChallenge) {
            targetX = nextX * .93f;
            targetY = nextY + sign * 290.f;
            speed = pressure_.speed * .88f;
        } else if (mode_ == Mode::Retreat) {
            const float towardGoal = o.ballVelocity.y * sign;
            const float timeToGoal = towardGoal > 200
                ? std::clamp((goalY - o.ball.y) / o.ballVelocity.y, 0.f, .85f) : 0.f;
            targetX = std::clamp((o.ball.x + o.ballVelocity.x * timeToGoal) * .42f, -650.f, 650.f);
            targetY = sign * std::clamp(sign * nextY + pressure_.spacing + 680.f, -4100.f, 4780.f);
            speed = pressure_.speed + 240.f;
        }

        const float dx = targetX - o.car.x;
        const float dy = targetY - o.car.y;
        const float remaining = planar(dx, dy);
        const float forwardSpeed = o.carVelocity.x * o.forward.x + o.carVelocity.y * o.forward.y;
        const float dot = o.forward.x * dx + o.forward.y * dy;
        const float cross = o.forward.x * dy - o.forward.y * dx;
        float error = std::atan2(cross, dot);
        if (dot < 0 && std::abs(cross) < .001f) {
            // At a 180-degree tie, prefer the prior turn or turn toward inside.
            const float side = steer_ != 0 ? steer_ : o.car.x * o.forward.y;
            error = std::copysign(3.14159265f, side != 0 ? side : 1.f);
        }
        const float turn = std::abs(error);
        const float desiredSteer = remaining > 60.f ? unit(2.15f * error - .23f * o.yawRate) : 0.f;
        const float slew = maxSteerPerTick * ticks;
        steer_ += std::clamp(desiredSteer - steer_, -slew, slew);

        // Approach at a speed that leaves room to brake, and slow down before turning.
        const float brakingSpeed = std::sqrt(2000.f * std::max(0.f, remaining - 65.f));
        const float approachSpeed = mode_ == Mode::Challenge ? speed : std::min(speed, brakingSpeed);
        const float desiredSpeed = approachSpeed * std::clamp(1.f - .49f * turn, .22f, 1.f);
        const float throttle = mode_ != Mode::Challenge && remaining < 65 && std::abs(forwardSpeed) < 70
            ? 0.f : unit((desiredSpeed - forwardSpeed) / 430.f);
        const bool boost = (mode_ == Mode::Challenge || mode_ == Mode::Retreat)
                        && o.boost > 8 && turn < .30f && forwardSpeed >= 0
                        && desiredSpeed > forwardSpeed + 250 && remaining > 500;
        const bool handbrake = turn > 1.30f && forwardSpeed > 510 && remaining > 180;
        return last_ = {throttle, steer_, boost, handbrake, mode_};
    }

private:
    static float planar(float x, float y) { return std::hypot(x, y); }
    static float unit(float value) { return std::clamp(value, -1.f, 1.f); }

    Pressure pressure_{};
    Mode mode_{}, pending_{};
    int pendingTicks_{}, modeTicks_{}, cooldown_{};
    int lastFrame_{-1};
    float steer_{};
    Input last_{};
};

} // namespace ground_game
