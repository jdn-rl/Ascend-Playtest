#pragma once

// Plays Defense's recorded attacks in RocketSim the way Ascend plays them in the game.

#include "SimArena.h"

#include "DefensePlay.h"
#include "MegabyteBot.h"
#include "MegabyteControls.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string_view>
#include <thread>

namespace defense_sim {
namespace rec = defense::recorded;
namespace bot = training::neural_bot;
namespace mega = training::megabyte;
using RocketSim::Vec;

constexpr float dt = 1.f / 120.f;
inline mega::Model model;

inline Vec vec(training::Position p) { return {p.x, p.y, p.z}; }
inline training::Position pos(Vec v) { return {v.x, v.y, v.z}; }
inline bot::Vec3 world(Vec v) { return {v.x, v.y, v.z}; }
inline bool rebounds(const rec::Scenario& sc) { return std::string_view(sc.situation) == "backboard_rebound"; }

inline RocketSim::RotMat rotation(const training::QuatSample& q)
{
    const auto turn = [&](Vec v) {
        const Vec axis{q.x, q.y, q.z};
        const Vec t = axis.Cross(v) * 2.f;
        return v + t * q.w + axis.Cross(t);
    };
    RocketSim::RotMat m;
    m.forward = turn({1, 0, 0}); m.right = turn({0, 1, 0}); m.up = turn({0, 0, 1});
    return m;
}

inline RocketSim::BallState ballState(std::span<const rec::Sample> track, float t, bool mirrored)
{
    std::size_t i = 0;
    while (i + 2 < track.size() && track[i + 1].time <= t) ++i;
    const auto &a = track[i], &b = track[i + 1];
    const float u = std::clamp((t - a.time) / std::max(1e-5f, b.time - a.time), 0.f, 1.f);
    RocketSim::BallState s;
    s.pos = vec(a.pos) * (1 - u) + vec(b.pos) * u;
    s.vel = vec(a.vel) * (1 - u) + vec(b.vel) * u;
    s.angVel = vec(a.angVel) * (1 - u) + vec(b.angVel) * u;
    if (mirrored) { s.pos.x = -s.pos.x; s.vel.x = -s.vel.x; s.angVel.y = -s.angVel.y; s.angVel.z = -s.angVel.z; }
    return s;
}

inline void pose(RocketSim::CarState& s, const training::bot_playback::Motion& m)
{
    s.pos = vec(m.position); s.vel = vec(m.velocity); s.angVel = vec(m.angularVelocity);
    s.rotMat = rotation(m.rotation);
}

inline bot::Car seen(const RocketSim::CarState& s)
{
    bot::Car c;
    c.physics = {world(s.pos), world(s.vel), world(s.angVel)};
    c.forward = world(s.rotMat.forward); c.up = world(s.rotMat.up);
    c.boost = s.boost / 100.f; c.onGround = s.isOnGround; c.hasFlip = s.HasFlipOrJump(); c.isDemoed = s.isDemoed;
    return c;
}

// The same bot as in the game. Above zero heat it sometimes takes its second or third choice.
struct Driver {
    mega::Controls controls;
    std::mt19937 rng;
    float heat;
    Driver(unsigned seed, float heat) : rng(seed), heat(heat) { controls.reset(seed * 2654435761u); }

    RocketSim::CarControls step(int tick, bot::Team team, const RocketSim::CarState& own, const bot::Car& other,
                                bool otherJumped, const RocketSim::BallState& b)
    {
        const auto cmd = controls.stepAtFrame(tick, [&](const auto& applied, unsigned slot) {
            bot::Observation obs;
            obs.team = team;
            obs.ball = {world(b.pos), world(b.vel), world(b.angVel)};
            obs.own = seen(own); obs.opponent = other;
            obs.pads.fill(1.f);
            mega::Extras extras;
            extras.ownHasJumped = own.hasJumped;
            extras.opponentHasJumped = otherJumped;
            if (heat <= 0.f) return model.decide(obs, extras, applied, slot);
            mega::Logits logits;
            model.infer(mega::observe(obs, extras, applied, slot), logits);
            float best = -1e9f;
            for (unsigned i = 0; i < logits.size(); ++i) if (mega::allowed(i, obs.own)) best = std::max(best, logits[i]);
            std::array<double, 90> weights{};
            for (unsigned i = 0; i < logits.size(); ++i)
                if (mega::allowed(i, obs.own)) weights[i] = std::exp((logits[i] - best) / heat);
            return mega::actions[std::discrete_distribution<int>(weights.begin(), weights.end())(rng)];
        });
        RocketSim::CarControls c;
        c.throttle = cmd.throttle; c.steer = cmd.steer; c.pitch = cmd.pitch; c.yaw = cmd.yaw; c.roll = cmd.roll;
        c.jump = cmd.jump; c.boost = cmd.boost; c.handbrake = cmd.handbrake;
        return c;
    }
};

inline bool hitNow(RocketSim::Arena& arena, RocketSim::Car* car)
{
    const auto& h = car->GetState().ballHitInfo;
    return h.isValid && h.tickCountWhenHit + 1 >= arena.tickCount && h.tickCountWhenHit <= arena.tickCount;
}

inline bool conceded(RocketSim::Arena& arena) { return arena.IsBallScored() && arena.ball->GetState().pos.y < 0.f; }

// Building an arena takes a third of a second, so finished ones are used again.
struct Pitch {
    sim::Field field;
    RocketSim::Car* attacker = field.arena->AddCar(RocketSim::Team::ORANGE);
    RocketSim::Car* player = field.arena->AddCar(RocketSim::Team::BLUE);
    Pitch()
    {
        auto mutators = field.arena->GetMutatorConfig();
        mutators.demoMode = RocketSim::DemoMode::DISABLED;
        field.arena->SetMutatorConfig(mutators);
    }
};

class Borrowed {
    static inline std::mutex lock_;
    static inline std::vector<std::unique_ptr<Pitch>> idle_;
    std::unique_ptr<Pitch> pitch_;
public:
    Borrowed()
    {
        {
            std::lock_guard guard(lock_);
            if (!idle_.empty()) { pitch_ = std::move(idle_.back()); idle_.pop_back(); }
        }
        if (!pitch_) pitch_ = std::make_unique<Pitch>();
        // The physics engine remembers old contacts. Standing apart for a moment clears them.
        for (auto* car : {pitch_->attacker, pitch_->player}) {
            RocketSim::CarState apart;
            apart.pos = {car == pitch_->player ? -2000.f : 2000.f, 3000.f, 600.f};
            car->controls = {};
            car->SetState(apart);
        }
        RocketSim::BallState high;
        high.pos = {0.f, 0.f, 1000.f};
        pitch_->field.arena->ball->SetState(high);
        pitch_->field.arena->Step(3);
        pitch_->field.arena->tickCount = 0;
        for (auto* car : {pitch_->attacker, pitch_->player}) car->SetState(RocketSim::CarState{});
    }
    ~Borrowed() { std::lock_guard guard(lock_); idle_.push_back(std::move(pitch_)); }
    Pitch* operator->() { return pitch_.get(); }
};

// The struck ball flying on alone. A rebound play has to come off the backboard, then score or drop into the slot.
struct Shot { bool good = false, board = false; float after = 0.f, x = 0.f, z = 0.f; };

inline Shot fly(const RocketSim::BallState& start, bool rebound)
{
    Borrowed pitch;
    auto& arena = *pitch->field.arena;
    float aside = 0.f;
    for (auto* car : {pitch->attacker, pitch->player}) { // In the other goal, out of the way.
        auto parked = car->GetState();
        parked.pos = {aside, 5400.f, 17.f};
        car->SetState(parked);
        aside = 400.f;
    }
    arena.ball->SetState(start);
    Shot shot;
    auto last = start;
    for (int t = 1; t <= 120 * 5; ++t) {
        arena.Step(1);
        const auto b = arena.ball->GetState();
        if (b.pos.y < -4950.f && b.pos.z > 650.f && last.vel.y < -50.f && b.vel.y > 0.f) shot.board = true;
        const bool slot = rebound && shot.board && std::abs(b.pos.x) < 1400.f && b.pos.y > -5010.f && b.pos.y < -3150.f
            && b.pos.z < 550.f && b.vel.z < 0.f;
        if (conceded(arena) || slot) {
            shot.good = !rebound || shot.board; shot.after = t * dt; shot.x = b.pos.x; shot.z = b.pos.z;
            return shot;
        }
        last = b;
    }
    return shot;
}

struct Attempt {
    bool conceded = false, touched = false, commit = false;
    float touchAt = -1.f, commitAt = -1.f;
    std::vector<RocketSim::CarControls> inputs; // What the defender did until his first touch.
    bool saved() const { return touched && !conceded; }
};

// `floatsAt` hangs the defender in the air where the ball will be at that time, from a second before it.
// `script` repeats an earlier defender's inputs blindly until he touches the ball.
inline Attempt attempt(const rec::Play& p, bool mirrored, bool reacts, unsigned seed,
                       const std::vector<RocketSim::CarControls>* script = nullptr, float floatsAt = -1.f)
{
    const auto& sc = *p.clip;
    Borrowed pitch;
    auto& arena = *pitch->field.arena;
    auto *attacker = pitch->attacker, *player = pitch->player;
    auto start = player->GetState();
    pose(start, rec::carPoseAt(&sc.defenderStart, 1, 0.f, false, mirrored).motion);
    start.boost = static_cast<float>(sc.defenderBoost); start.isOnGround = true;
    player->SetState(start);
    Driver defender(seed, .6f), follow(seed + 77u, 0.f);
    const auto ballPath = [&](float t) { auto at = rec::ballAt(p.ball, t); if (mirrored) at.x = -at.x; return at; };
    Attempt result;
    bool free = false;
    int attackTick = 0;
    for (int t = 0; t < 120 * 16; ++t) {
        const float now = t * dt;
        const bool live = free || now >= sc.duration;
        if (!live) arena.ball->SetState(ballState(p.ball, now, mirrored));
        if (floatsAt >= 0.f && !result.touched && now >= floatsAt - 1.f && now < floatsAt + .3f) {
            auto s = player->GetState();
            s.pos = vec(ballPath(floatsAt)); s.pos.y -= 60.f;
            s.vel = {}; s.angVel = {}; s.isOnGround = false; s.hasJumped = true;
            s.rotMat = RocketSim::Angle(1.5708f, .5f, 0.f).ToRotMat();
            player->SetState(s);
        }
        const auto own = player->GetState();
        if (reacts && !live && rec::commitsEarly(pos(own.pos), pos(own.vel), !own.isOnGround, pos(attacker->GetState().pos), now, sc.eventTime, ballPath)) {
            result.commit = free = true;
            result.commitAt = now;
        }
        if (!free && now <= p.trackEnd()) {
            auto s = attacker->GetState();
            pose(s, p.poseAt(now, false, mirrored).motion);
            s.boost = 100.f;
            attacker->SetState(s);
            attacker->controls = {};
        } else {
            attacker->controls = follow.step(attackTick++, bot::Team::Orange, attacker->GetState(), seen(own), own.hasJumped,
                                             arena.ball->GetState());
        }
        const auto foe = attacker->GetState();
        if (script && !result.touched && t < static_cast<int>(script->size())) player->controls = (*script)[t];
        else if (t < 24) player->controls = {}; // 200 ms to react.
        else player->controls = defender.step(t, bot::Team::Blue, own, seen(foe), foe.hasJumped, arena.ball->GetState());
        if (!result.touched) result.inputs.push_back(player->controls);
        arena.Step(1);
        if (hitNow(arena, player) && !result.touched) { result.touched = free = true; result.touchAt = now; }
        if (conceded(arena)) { result.conceded = true; break; }
        if (arena.IsBallScored()) break;
        // Enough to see whether the save holds. The follow-up belongs to the next play.
        if (result.touched && now > result.touchAt + 3.f && now > sc.eventTime) break;
    }
    return result;
}

template <class Work> void parallel(int count, Work&& work)
{
    std::atomic<int> next{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::max(2u, std::thread::hardware_concurrency() - 3u); ++i)
        threads.emplace_back([&] { for (int n; (n = next++) < count;) work(n); });
    for (auto& t : threads) t.join();
}

} // namespace defense_sim
