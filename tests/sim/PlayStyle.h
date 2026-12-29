#pragma once

// Names what a car does with the ball in RocketSim: carries, flicks, aerials, air dribbles and flip resets.
// The thresholds are ours. They compare bots with each other and only roughly with the replay studies.

#include "RocketSim.h"

#include <algorithm>
#include <cmath>

namespace play_style {

enum Kind { ground, flick, aerial, airDribble, flipReset, kinds };
inline constexpr const char* names[]{"ground", "flick", "aerial", "air dribble", "reset"};

// What became of a carry: the first of these that happened before the other team had the ball or two seconds passed.
enum After { intoAir, flicked, popped, taken, playedOn, afters };
inline constexpr const char* afterNames[]{"air dribble", "flick", "one aerial touch", "lost", "played on"};

struct Counts {
    int made[kinds]{}, goals[kinds]{}, after[afters]{}, carries = 0;
    long carryTicks = 0, airTicks = 0, wallTicks = 0;
    void add(const Counts& o)
    {
        for (int i = 0; i < kinds; ++i) { made[i] += o.made[i]; goals[i] += o.goals[i]; }
        for (int i = 0; i < afters; ++i) after[i] += o.after[i];
        carries += o.carries; carryTicks += o.carryTicks; airTicks += o.airTicks; wallTicks += o.wallTicks;
    }
};

class Tracker {
public:
    Counts counts;
    Kind last = ground; // How the latest touch was made.

    void reset()
    {
        if (carried_) finishCarry(false); // A goal ended it.
        *this = Tracker{counts};
    }
    Tracker() = default;

    // Before and after are the ball around this tick. `hit` is a contact during it, `foeHit` one by the other team.
    void step(const RocketSim::CarState& car, const RocketSim::BallState& before, const RocketSim::BallState& after, bool hit, bool foeHit)
    {
        ++tick_;
        if (carried_ && (foeHit || tick_ - carriedAt_ > 240)) finishCarry(foeHit);
        const auto gap = after.pos - car.pos;
        const float distance = gap.Length();
        const bool openAir = car.pos.z > 250.f && car.pos.z < 1850.f && std::abs(car.pos.x) < 3850.f && std::abs(car.pos.y) < 4870.f;
        const bool onBall = car.isOnGround && openAir && distance < 190.f;
        const bool airborne = !car.isOnGround || onBall;
        counts.wallTicks += car.isOnGround && !onBall && car.rotMat.up.z < .5f;
        counts.airTicks += airborne && car.pos.z > 250.f;

        const bool carrying = car.isOnGround && car.pos.z < 40.f && after.pos.z > 110.f && after.pos.z < 260.f
            && std::hypot(gap.x, gap.y) < 170.f && (after.vel - car.vel).Length() < 500.f;
        if (carrying) {
            if (tick_ - carriedAt_ > 18) carryStart_ = tick_, counted_ = false;
            carriedAt_ = tick_;
            ++counts.carryTicks;
            if (!counted_ && tick_ - carryStart_ >= 90) { ++counts.carries; counted_ = carried_ = true; flew_ = flicked_ = popped_ = false; }
        }

        if (!airborne) touches_ = 0, firstAir_ = -1, aerial_ = dribbled_ = reset_ = false;
        if (onBall && !reset_) { reset_ = flew_ = true; ++counts.made[flipReset]; }
        if (!hit) return;
        const bool fresh = tick_ - hitAt_ > 12;
        hitAt_ = tick_;
        if (airborne && car.pos.z > 200.f) {
            if (!aerial_) { aerial_ = popped_ = true; ++counts.made[aerial]; }
            if (fresh) ++touches_;
            if (firstAir_ < 0) firstAir_ = tick_;
            if (!dribbled_ && touches_ >= 2 && tick_ - firstAir_ >= 48) { dribbled_ = flew_ = true; ++counts.made[airDribble]; }
            last = reset_ ? flipReset : dribbled_ ? airDribble : aerial;
            return;
        }
        const bool flip = car.isFlipping && tick_ - carriedAt_ < 60 && (after.vel - before.vel).Length() > 350.f;
        if (flip) {
            if (tick_ - flickedAt_ > 60) ++counts.made[flick];
            flickedAt_ = tick_;
            flicked_ = true;
        }
        if (fresh || flip) last = tick_ - flickedAt_ < 12 ? flick : ground;
    }

private:
    explicit Tracker(const Counts& c) : counts(c) {}
    long tick_ = 1000, carriedAt_ = 0, carryStart_ = 0, hitAt_ = 0, firstAir_ = -1, flickedAt_ = 0;
    int touches_ = 0;
    void finishCarry(bool foe)
    {
        ++counts.after[flew_ ? intoAir : flicked_ ? flicked : popped_ ? popped : foe ? taken : playedOn];
        carried_ = false;
    }
    bool carried_ = false, flew_ = false, flicked_ = false, popped_ = false;
    bool counted_ = false, aerial_ = false, dribbled_ = false, reset_ = false;
};

} // namespace play_style
