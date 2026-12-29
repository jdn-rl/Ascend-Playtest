#pragma once

// Bots for whole matches: 1v1, 2v2 and 3v3, from Bronze I to Grand Champion. SSL is the bot in QuestionBot.h, which
// only borrows the kickoff here.
// The skill table, choice rule and kickoffs follow ByteBotpack (MIT, see assets/bots/MEGABYTE_LICENSE.txt).
// Its ranks are the author's estimates, tuned against bots of known strength.

#include "AirCarry.h"
#include "KickoffFlip.h"
#include "MegabyteBot.h"

#include <cmath>
#include <span>

namespace training::team_bots {
using neural_bot::Action;
using neural_bot::Car;
using neural_bot::Physics;
using neural_bot::Team;
using neural_bot::Vec3;

struct World {
    struct Player : megabyte::SeenCar { Team team{}; };
    Physics ball;
    std::vector<Player> cars;
    std::array<float, 34> pads{}, padTimers{}; // As in Observation and Extras.
};

struct Skill {
    float temperature;    // How evenly it picks among the other choices.
    int choices;          // How many choices it considers.
    float minimum;        // Choices this much less likely than the best one are never made.
    float bestShare;      // How often it makes the best choice.
    int ticks;            // Physics ticks between decisions.
};

inline constexpr int skillLevels = 23; // 1 to 18 are Bronze I to Champion III. Bot Matches play Grand Champion at 22 and 23.

inline constexpr std::array<std::array<Skill, 22>, 3> skills{{
    {{ // 1v1
        {2.5f, 13, 0.0125f, 0.115f, 40}, {2.5f, 13, 0.013208f, 0.11925f, 38},
        {2.5f, 13, 0.01368f, 0.12208f, 36}, {2.5f, 12, 0.01416f, 0.12496f, 35},
        {2.5f, 12, 0.015169f, 0.13017f, 32}, {2.5f, 12, 0.016262f, 0.13499f, 30},
        {2.5f, 12, 0.016406f, 0.13563f, 30}, {2.5f, 12, 0.017455f, 0.13982f, 29},
        {2.5f, 12, 0.018082f, 0.14233f, 28}, {2.4759f, 12, 0.021237f, 0.16125f, 26},
        {2.4557f, 12, 0.022277f, 0.17071f, 26}, {2.4152f, 12, 0.024357f, 0.18963f, 25},
        {2.259f, 11, 0.032386f, 0.26268f, 24}, {2.1422f, 11, 0.03839f, 0.3173f, 23},
        {2.0541f, 11, 0.043143f, 0.35641f, 22}, {1.9048f, 10, 0.051591f, 0.41929f, 20},
        {1.8355f, 10, 0.056389f, 0.44062f, 18}, {1.74f, 9, 0.063f, 0.47f, 16},
        {1.3074f, 6, 0.11332f, 0.67206f, 14}, {1.1184f, 3, 0.061547f, 0.85323f, 11},
        {1.0118f, 2, 0.0061547f, 0.97f, 9}, {1.f, 1, 0.f, 1.f, 8},
    }},
    {{ // 2v2
        {2.5f, 12, 0.010136f, 0.11054f, 38}, {2.5f, 12, 0.013068f, 0.12227f, 34},
        {2.5f, 12, 0.014098f, 0.12639f, 33}, {2.5f, 12, 0.015573f, 0.13229f, 31},
        {2.5f, 12, 0.016041f, 0.13417f, 30}, {2.5f, 12, 0.017222f, 0.13889f, 29},
        {2.5f, 12, 0.018097f, 0.14239f, 28}, {2.4756f, 12, 0.02099f, 0.16036f, 26},
        {2.469f, 12, 0.021593f, 0.16449f, 26}, {2.3722f, 12, 0.026566f, 0.20973f, 25},
        {2.2401f, 11, 0.033358f, 0.27153f, 24}, {2.2243f, 11, 0.03417f, 0.27891f, 24},
        {2.177f, 11, 0.036601f, 0.30103f, 23}, {2.0544f, 10, 0.0429f, 0.35833f, 22},
        {1.9018f, 10, 0.051801f, 0.42023f, 20}, {1.8874f, 10, 0.052798f, 0.42466f, 19},
        {1.7683f, 9, 0.06104f, 0.46129f, 17}, {1.4918f, 7, 0.09441f, 0.58147f, 16},
        {1.2908f, 6, 0.12347f, 0.67203f, 15}, {1.1521f, 4, 0.079071f, 0.81144f, 12},
        {1.0771f, 3, 0.040087f, 0.90441f, 10}, {1.f, 1, 0.f, 1.f, 8},
    }},
    {{ // 3v3
        {2.5f, 12, 0.013408f, 0.12045f, 37}, {2.5f, 12, 0.0138f, 0.1228f, 36},
        {2.5f, 12, 0.014555f, 0.12733f, 33}, {2.5f, 12, 0.01625f, 0.135f, 31},
        {2.5f, 12, 0.017519f, 0.14008f, 29}, {2.5f, 12, 0.019296f, 0.14718f, 27},
        {2.4951f, 12, 0.020066f, 0.15154f, 26}, {2.4585f, 12, 0.022135f, 0.16942f, 26},
        {2.4377f, 12, 0.023201f, 0.17912f, 25}, {2.3679f, 12, 0.026786f, 0.21174f, 25},
        {2.2532f, 11, 0.032685f, 0.26541f, 24}, {2.1611f, 11, 0.037418f, 0.30846f, 23},
        {2.1088f, 10, 0.040107f, 0.33292f, 22}, {1.961f, 10, 0.0477f, 0.402f, 21},
        {1.9212f, 10, 0.050457f, 0.41425f, 20}, {1.8293f, 10, 0.056818f, 0.44252f, 18},
        {1.7841f, 9, 0.059948f, 0.45644f, 17}, {1.45f, 7, 0.096f, 0.6f, 16},
        {1.3f, 6, 0.122f, 0.668f, 15}, {1.2158f, 5, 0.11219f, 0.73247f, 13},
        {1.1075f, 3, 0.055914f, 0.86667f, 11}, {1.f, 1, 0.f, 1.f, 8},
    }},
}};

inline Skill skillFor(int level, int teamSize) {
    return skills[std::clamp(teamSize, 1, 3) - 1][std::clamp(level, 1, 22) - 1];
}

inline bool strongestModel(int level) { return level >= skillLevels; }

inline bool atKickoff(const Physics& ball) {
    return std::abs(ball.position.x) < 1.f && std::abs(ball.position.y) < 1.f && ball.position.z > 70.f && ball.position.z < 120.f
        && std::hypot(ball.velocity.x, ball.velocity.y, ball.velocity.z) < 10.f;
}

// The closest car goes. The left one goes when two are equally close.
inline int kickoffTaker(const World& world, Team team) {
    int best = -1;
    float nearest = 0.f, furthestLeft = 0.f;
    for (int i = 0; i < static_cast<int>(world.cars.size()); ++i) {
        const auto& player = world.cars[i];
        if (player.team != team || player.car.isDemoed) continue;
        const auto to = player.car.physics.position - world.ball.position;
        const float distance = std::hypot(to.x, to.y, to.z);
        const float left = team == Team::Blue ? player.car.physics.position.x : -player.car.physics.position.x;
        if (best < 0 || distance < nearest - 1.f || (std::abs(distance - nearest) <= 1.f && left > furthestLeft)) {
            best = i; nearest = distance; furthestLeft = left;
        }
    }
    return best;
}

inline Action driveAt(const Car& car, Vec3 target) {
    const auto f = car.forward, u = car.up;
    const Vec3 right{u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x};
    const auto to = target - car.physics.position;
    const float angle = std::atan2(to.x * right.x + to.y * right.y, to.x * f.x + to.y * f.y);
    Action result;
    result.throttle = 1.f;
    result.steer = std::clamp(angle * 3.f, -1.f, 1.f);
    result.boost = car.onGround && !car.isDemoed && car.boost > 0.f && std::abs(angle) < .35f
        && std::hypot(car.physics.velocity.x, car.physics.velocity.y) < 2200.f;
    return result;
}

// Takes the best action `bestShare` of the time, otherwise one of the next likely ones.
inline Action choose(const megabyte::Logits& logits, const Car& car, const Skill& skill, std::uint32_t& random) {
    std::array<unsigned, 90> order;
    unsigned count = 0;
    for (unsigned i = 0; i < logits.size(); ++i)
        if (megabyte::allowed(i, car)) order[count++] = i;
    if (!count) return {};
    std::sort(order.begin(), order.begin() + count, [&](unsigned a, unsigned b) { return logits[a] > logits[b]; });
    const float best = logits[order[0]];
    unsigned kept = 1;
    while (kept < count && static_cast<int>(kept) < skill.choices
        && (skill.minimum <= 0.f || logits[order[kept]] - best >= std::log(skill.minimum))) ++kept;
    const auto next = [&] {
        random = 1664525u * random + 1013904223u;
        return static_cast<float>(random >> 8) * (1.f / 16777216.f);
    };
    if (kept == 1 || next() < skill.bestShare) return megabyte::actions[order[0]];
    const float second = logits[order[1]];
    float total = 0.f;
    for (unsigned i = 1; i < kept; ++i) total += std::exp((logits[order[i]] - second) / skill.temperature);
    float pick = next() * total;
    for (unsigned i = 1; i < kept; ++i) {
        pick -= std::exp((logits[order[i]] - second) / skill.temperature);
        if (pick < 0.f) return megabyte::actions[order[i]];
    }
    return megabyte::actions[order[kept - 1]];
}

inline megabyte::Features observe(const World& world, int self, Action previous, std::uint32_t& random) {
    neural_bot::Observation own;
    own.ball = world.ball;
    own.own = world.cars[self].car;
    own.team = world.cars[self].team;
    own.pads = world.pads;
    megabyte::Extras extras;
    extras.padTimers = world.padTimers;
    extras.ownHasJumped = world.cars[self].hasJumped;
    // The cars take random places, as in training.
    megabyte::Others others{};
    const auto place = [&](const World::Player& player, unsigned first, unsigned size) {
        random = 1664525u * random + 1013904223u;
        const unsigned offset = static_cast<unsigned>((static_cast<std::uint64_t>(random) * size) >> 32);
        for (unsigned i = 0; i < size; ++i)
            if (auto*& at = others[first + (offset + i) % size]; !at) { at = &player; return; }
    };
    for (int i = 0; i < static_cast<int>(world.cars.size()); ++i) {
        if (i == self) continue;
        const bool mate = world.cars[i].team == own.team;
        place(world.cars[i], mate ? 0 : 2, mate ? 2 : 3);
    }
    return megabyte::observe(own, extras, previous, others);
}

// What a bot has in mind when it gets to the ball. The policy alone flicks nearly every carry it can, so from
// Champion up some possessions keep the ball down and some take it into the air instead.
enum class Plan { open, keep, fly };

inline Plan planFor(int level, float roll) {
    const float fly = level >= 22 ? .6f : level >= 19 ? .45f : level >= 16 ? .25f : 0.f;
    const float keep = level >= 16 ? .2f : 0.f;
    return roll < fly ? Plan::fly : roll < fly + keep ? Plan::keep : Plan::open;
}

inline constexpr float withBall = 260.f;   // Car center to ball center. Further away the possession is over.
inline constexpr float pressured = 500.f;  // An opponent this close to the ball is answered however the policy likes.
inline constexpr int newPossession = 180;  // Ticks away from the ball before the next plan.
inline constexpr int flightTicks = 260;    // Then the policy finishes the play.

inline float opponentGap(const World& world, Team team) {
    float nearest = std::numeric_limits<float>::infinity();
    for (const auto& player : world.cars)
        if (player.team != team && !player.car.isDemoed)
            nearest = std::min(nearest, air_carry::length(player.car.physics.position - world.ball.position));
    return nearest;
}

class Driver {
public:
    void reset(std::uint32_t seed, int stagger = 0) {
        *this = Driver{};
        random_ = seed;
        stagger_ = stagger; // Cars deciding on different ticks spread the work.
    }

    // For tests/sim/KickoffSearch.cpp: other kickoff plans than the built in ones, one for each spawn, or none.
    void flipWith(const kickoff_flip::Plan* plans) { flips_ = plans; }

    // `models` holds the ranked model, then the strongest one. `kickoff` is true from the reset until a touch.
    // With `given`, another policy drives the car and only the speed flip kickoff is done here.
    Action step(int frame, const World& world, int self, int level, int teamSize, bool kickoff,
                std::span<const megabyte::Model* const, 2> models, const Action* given = nullptr) {
        if (frame <= last_) return applied_;
        if (last_ < 0) decideAt_ = frame + stagger_;
        last_ = frame;
        const auto& me = world.cars[self];
        const bool centered = kickoff && atKickoff(world.ball);
        // Low ranks would wander off at kickoff, so the closest one simply drives at the ball.
        if (centered && !wasCentered_) {
            taker_ = kickoffTaker(world, me.team) == self;
            // Grand Champions and up speed flip every kickoff, Champions every other one or so.
            flipFrom_ = -1;
            if (flips_ && taker_ && level >= 16 && (level >= 19 || roll() < .5f)) {
                // No two go quite alike, or two bots meet the ball as mirror images and stay stuck on it.
                auto flip = flips_[kickoff_flip::spawnOf(me.car.physics.position)];
                // From a corner the policy sails past the ball when it takes over much beyond 700 out, so that one varies less.
                flip.hand += (roll() - .5f) * (kickoff_flip::spawnOf(me.car.physics.position) == kickoff_flip::diagonal ? 80.f : 300.f);
                flip.aim += (roll() - .5f) * 80.f;
                flip_ = {flip, me.car, me.team == Team::Blue ? 1.f : -1.f};
                flipFrom_ = frame + static_cast<int>(roll() * 4.f); // A few ticks to react, as a player takes.
            }
        }
        wasCentered_ = centered;
        if (flipFrom_ >= 0) {
            const int tick = frame - flipFrom_;
            Action action;
            if (centered && !me.car.isDemoed && (tick < 0 || flip_.step(tick, me.car, world.ball.position, action))) {
                applyAt_ = -1;
                decideAt_ = frame + 1;
                return applied_ = action;
            }
            flipFrom_ = -1;
        }
        if (given) {
            applyAt_ = -1;
            decideAt_ = frame + 1;
            return applied_ = *given;
        }
        const auto to = world.ball.position - me.car.physics.position;
        if (level < 7 && centered && taker_ && std::hypot(to.x, to.y, to.z) > 400.f) {
            applyAt_ = -1;
            decideAt_ = frame + 1;
            return applied_ = driveAt(me.car, world.ball.position);
        }
        const float toBall = std::hypot(to.x, to.y, to.z), foe = opponentGap(world, me.team);
        if (toBall < withBall) {
            if (level >= 16 && frame - withBallAt_ > newPossession) plan_ = planFor(level, roll());
            withBallAt_ = frame;
        }
        const float side = me.team == Team::Blue ? 1.f : -1.f;
        if (takeoff_ < 0 && plan_ == Plan::fly && !applied_.jump && me.car.boost > .3f && foe > pressured
            && air_carry::ready(world.ball, me.car, side)) takeoff_ = frame;
        if (takeoff_ >= 0) {
            const int tick = frame - takeoff_;
            if (tick < flightTicks && toBall < withBall + 20.f && foe > withBall && me.car.boost > 0.f && !me.car.isDemoed
                && (tick < 30 || !me.car.onGround)) {
                applyAt_ = -1;
                decideAt_ = frame + 1;
                return applied_ = air_carry::step(tick, world.ball, me.car, side);
            }
            takeoff_ = -1;
        }
        if (applyAt_ >= 0 && frame >= applyAt_) { applied_ = pending_; applyAt_ = -1; }
        if (frame >= decideAt_) {
            auto skill = skillFor(level, teamSize);
            if (centered && level >= 7) {
                const bool gold = level < 10;
                skill = {std::min(skill.temperature, gold ? 1.3f : 1.2f), std::min(skill.choices, 4), std::max(skill.minimum, .12f),
                         std::max(skill.bestShare, gold ? .6f : .7f), gold ? 10 : 8};
                if (level >= 22) skill = skillFor(level, teamSize);
            }
            megabyte::Logits logits;
            const bool ready = models[strongestModel(level)]->infer(observe(world, self, applied_, random_), logits);
            // No flicks when the plan is another one, unless someone is there to be beaten.
            if (plan_ != Plan::open && foe > pressured && toBall < withBall && to.z > 60.f && me.car.physics.position.z < 200.f)
                for (unsigned i = 0; i < logits.size(); ++i)
                    if (const auto& a = megabyte::actions[i]; a.jump && (a.pitch != 0.f || a.roll != 0.f)) logits[i] -= 30.f;
            pending_ = ready ? choose(logits, me.car, skill, random_) : Action{};
            applyAt_ = frame + 7;
            decideAt_ = frame + skill.ticks;
        }
        return applied_;
    }

private:
    float roll() {
        random_ = 1664525u * random_ + 1013904223u;
        return static_cast<float>(random_ >> 8) * (1.f / 16777216.f);
    }

    int last_{-1}, applyAt_{-1}, decideAt_{}, stagger_{};
    std::uint32_t random_{};
    bool wasCentered_{}, taker_{};
    Plan plan_{};
    int withBallAt_{-newPossession - 1}, takeoff_{-1};
    kickoff_flip::Run flip_{};
    const kickoff_flip::Plan* flips_{kickoff_flip::plans};
    int flipFrom_{-1};
    Action pending_{}, applied_{};
};

} // namespace training::team_bots
