#pragma once

// Shared pieces for working out Sensei's demonstrations offline: run a controller in RocketSim, score
// the run, and search its settings on every core. Used by LabSolver.cpp. Not part of ctest.

#include "SimArena.h"
#include "../../src/MechanicsLabRuns.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace kit {

using RocketSim::Angle;
using RocketSim::BallState;
using RocketSim::CarControls;
using RocketSim::CarState;
using RocketSim::Vec;

inline constexpr float dt = 1.f / 120.f, pi = 3.14159265f;

struct Start { CarState car; BallState ball; std::uint64_t tick = 0; }; // The tick matters: a hit cools down for one.
struct Sample {              // The state before a tick and the inputs held during it.
    CarState car; BallState ball; CarControls controls;
    bool touched = false;    // The ball was hit during this tick.
};
struct Run { std::vector<Sample> samples; int touches = 0; bool goal = false; int goalTick = -1; };

struct Arena {
    sim::Field field;
    RocketSim::Car* car = field.arena->AddCar(RocketSim::Team::BLUE);
    RocketSim::Arena& arena = *field.arena;

    std::uint64_t began = 0;
    bool hand = true; // Inputs go through a thumb and a button. Off when saved inputs are played back.

    void place(const Start& s)
    {
        // The physics engine remembers old bounds and contacts. Standing apart for a moment clears them, so the
        // same inputs always give the same run.
        car->controls = {};
        RocketSim::CarState away; away.pos = {-2000.f, 3000.f, 600.f};
        RocketSim::BallState high; high.pos = {2000.f, -3000.f, 1000.f};
        car->SetState(away);
        arena.ball->SetState(high);
        arena.Step(3);
        for (int pass = 0; pass < 2; ++pass) {
            car->controls = {};
            car->SetState(s.car);
            arena.ball->SetState(s.ball);
            if (!pass) arena.Step(1);
        }
        arena.tickCount = began = s.tick;
    }
    Start state() { return {car->GetState(), arena.ball->GetState(), arena.tickCount}; }
    bool hit() const // The car has touched the ball since the start.
    {
        const auto& contact = car->GetState().ballHitInfo;
        return contact.isValid && contact.tickCountWhenHit >= began;
    }

    bool justHit() const // And this very tick.
    {
        const auto& contact = car->GetState().ballHitInfo;
        return contact.isValid && contact.tickCountWhenHit >= began && contact.tickCountWhenHit + 1 >= arena.tickCount;
    }

    // `drive` returns the inputs for a tick, or nothing to end the run.
    template <class Drive> Run run(const Start& start, int ticks, Drive&& drive, bool freeBoost = false)
    {
        Run result;
        result.samples.reserve(ticks);
        place(start);
        // A thumb needs about 50 ms to cross the stick, and air roll is a button: on or off, never for an instant.
        constexpr float slew = .16f;
        constexpr int shortest = 7;
        CarControls last = start.car.lastControls;
        int rollTicks = shortest;
        for (int tick = 0; tick < ticks; ++tick) {
            Sample s{car->GetState(), arena.ball->GetState(), {}, false};
            if (freeBoost) { s.car.boost = 100.f; car->SetState(s.car); }
            if (!drive(tick, s, s.controls)) break;
            s.controls.ClampFix();
            if (hand) {
                auto& c = s.controls;
                c.pitch = std::clamp(c.pitch, last.pitch - slew, last.pitch + slew);
                c.yaw = std::clamp(c.yaw, last.yaw - slew, last.yaw + slew);
                c.steer = std::clamp(c.steer, last.steer - slew, last.steer + slew);
                const float ask = std::abs(c.roll) < (last.roll != 0.f && last.roll * c.roll > 0.f ? .12f : .30f) ? 0.f : c.roll > 0.f ? 1.f : -1.f;
                c.roll = rollTicks < shortest ? last.roll : ask;
                rollTicks = c.roll == last.roll ? rollTicks + 1 : 0;
                last = c;
            }
            car->controls = s.controls;
            arena.Step(1);
            const auto& contact = car->GetState().ballHitInfo;
            s.touched = contact.isValid && contact.tickCountWhenHit + 1 >= arena.tickCount;
            result.touches += s.touched;
            if (!result.goal && arena.IsBallScored()) { result.goal = true; result.goalTick = tick; }
            result.samples.push_back(s);
        }
        return result;
    }
};

// How busy the hands are. Steady inputs look like a person, constant corrections like a machine.
inline float fuss(const Run& r)
{
    float total = 0.f;
    for (std::size_t i = 1; i < r.samples.size(); ++i) {
        const auto &a = r.samples[i - 1].controls, &b = r.samples[i].controls;
        total += 6.f * (a.roll != b.roll) + 1.5f * (std::abs(a.pitch - b.pitch) + std::abs(a.yaw - b.yaw)) + 2.f * (a.boost != b.boost);
    }
    return total;
}

inline float length(Vec v) { return v.Length(); }
inline Vec unit(Vec v) { const float l = v.Length(); return l > 1e-5f ? v / l : Vec(); }
inline Vec flat(Vec v) { return {v.x, v.y, 0.f}; }
inline float degrees(Vec a, Vec b) { return std::acos(std::clamp(unit(a).Dot(unit(b)), -1.f, 1.f)) * 180.f / pi; }

// The state at one moment of a recorded run, the way a rep starts from it: the speeds come from the rows on both sides.
inline Start poseOf(std::span<const ascend::lab::demo::RunRow> rows, float at, Vec ballPush = {}, float ballHeight = 0.f)
{
    const auto next = std::upper_bound(rows.begin() + 1, rows.end() - 1, at, [](float t, const auto& r) { return t < r.time; });
    const auto &a = *(next - 1), &b = *next;
    const float step = b.time - a.time, u = (at - a.time) / step;
    const auto mix = [&](Vec from, Vec to) { return from + (to - from) * u; };
    const auto turned = [](const auto& r) {
        const float w = r.qw, x = r.qx, y = r.qy, z = r.qz;
        return std::array{Vec(1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)), Vec(2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)),
            Vec(2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y))};
    };
    const auto qa = turned(a), qb = turned(b);
    Start s;
    s.car.pos = mix({a.x, a.y, a.z}, {b.x, b.y, b.z});
    s.car.vel = (Vec(b.x, b.y, b.z) - Vec(a.x, a.y, a.z)) / step;
    s.car.rotMat.forward = unit(mix(qa[0], qb[0]));
    s.car.rotMat.up = unit(mix(qa[2], qb[2]) - s.car.rotMat.forward * mix(qa[2], qb[2]).Dot(s.car.rotMat.forward));
    s.car.rotMat.right = s.car.rotMat.up.Cross(s.car.rotMat.forward);
    s.car.isOnGround = a.state & 8;
    s.car.boost = 100.f;
    s.ball.pos = mix({a.bx, a.by, a.bz}, {b.bx, b.by, b.bz});
    s.ball.vel = (Vec(b.bx, b.by, b.bz) - Vec(a.bx, a.by, a.bz)) / step + ballPush;
    if (ballHeight > 0.f) s.ball.pos.z = ballHeight;
    return s;
}

// Where a ball in the air will be, if nothing touches it.
inline Vec ballAt(const BallState& b, float seconds)
{
    Vec p = b.pos, v = b.vel;
    constexpr float step = 1.f / 60.f;
    for (float t = 0.f; t < seconds; t += step) {
        const float h = std::min(step, seconds - t);
        v = v * (1.f - .03f * h) + Vec(0.f, 0.f, -650.f * h);
        p += v * h;
    }
    return p;
}

// Inputs that turn a car in the air to `forward` and `up`.
inline void turnTo(const CarState& s, Vec forward, Vec up, CarControls& c, float stiffness = 9.f)
{
    const auto& m = s.rotMat;
    forward = unit(forward);
    up = unit(up - forward * up.Dot(forward));
    const Vec right = up.Cross(forward);
    // Small-angle error of the whole frame, scaled up near half a turn.
    Vec error = (m.forward.Cross(forward) + m.right.Cross(right) + m.up.Cross(up)) * .5f;
    const float trace = m.forward.Dot(forward) + m.right.Dot(right) + m.up.Dot(up);
    const float angle = std::acos(std::clamp((trace - 1.f) * .5f, -1.f, 1.f));
    if (error.Length() > 1e-4f) error = unit(error) * angle;
    else if (angle > 2.f) error = m.forward * angle;
    const Vec wanted = error * (stiffness * .62f);
    const Vec push = (wanted - s.angVel) * stiffness * 1.6f;
    c.pitch = -push.Dot(m.right) / 12.46f;
    c.yaw = push.Dot(m.up) / 9.11f;
    c.roll = -push.Dot(m.forward) / 38.3f;
    const float most = std::max({1.f, std::abs(c.pitch), std::abs(c.yaw)});
    c.pitch /= most; c.yaw /= most;
    c.roll = std::clamp(c.roll, -1.f, 1.f);
}

// Steers on a surface towards a point.
inline void driveTo(const CarState& s, Vec target, CarControls& c, float gain = 3.f)
{
    c.steer = std::clamp(unit(target - s.pos).Dot(s.rotMat.right) * gain, -1.f, 1.f);
    if ((target - s.pos).Dot(s.rotMat.forward) < 0.f) c.steer = c.steer < 0.f ? -1.f : 1.f;
}
inline void holdSpeed(const CarState& s, float speed, CarControls& c, bool mayBoost = true)
{
    const float gap = speed - s.vel.Dot(s.rotMat.forward);
    c.throttle = std::clamp(gap / 60.f, -1.f, 1.f);
    if (std::abs(gap) < 25.f) c.throttle = .03f;
    c.boost = mayBoost && gap > 90.f && speed > 1350.f;
}

// ---- Search -------------------------------------------------------------------------------

using Settings = std::vector<float>; // Every entry is 0 to 1. The controller gives each a meaning.
struct Range { float low, high; float at(float u) const { return low + (high - low) * u; } };
struct Found { Settings settings; float score = -1e9f; };

using Judge = std::function<float(Arena&, const Settings&)>;

// Cross-entropy search from many random starts. The best group narrows the next round.
inline Found search(std::size_t size, const Judge& judge, int rounds, int perRound, unsigned seed = 1, const Found* from = nullptr,
                    float spread = .30f, float enough = 1e9f)
{
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    static std::vector<std::unique_ptr<Arena>> arenas;
    while (arenas.size() < threads) arenas.push_back(std::make_unique<Arena>());
    std::vector<Found> elite;
    if (from) elite.push_back(*from);
    Found best = from ? *from : Found{Settings(size, .5f)};
    std::mutex lock;
    for (int round = 0; round < rounds; ++round) {
        std::vector<Found> tried(perRound);
        std::atomic<int> next{0};
        std::vector<std::thread> pool;
        const float width = spread * std::pow(.86f, static_cast<float>(round));
        for (unsigned t = 0; t < threads; ++t) pool.emplace_back([&, t] {
            std::mt19937 random(seed * 7919u + round * 104729u + t * 31u);
            std::uniform_real_distribution<float> any(0.f, 1.f);
            std::normal_distribution<float> near(0.f, 1.f);
            for (int i; (i = next++) < perRound;) {
                Settings s(size);
                const bool fresh = elite.empty() || any(random) < (round < rounds / 3 ? .35f : .05f);
                if (fresh) for (auto& v : s) v = any(random);
                else {
                    const auto& a = elite[static_cast<std::size_t>(any(random) * .999f * elite.size())].settings;
                    const auto& b = elite[static_cast<std::size_t>(any(random) * .999f * elite.size())].settings;
                    const float part = any(random);
                    for (std::size_t k = 0; k < size; ++k) {
                        s[k] = any(random) < .8f ? a[k] : b[k];
                        if (any(random) < part) s[k] = std::clamp(s[k] + near(random) * width, 0.f, 1.f);
                    }
                }
                tried[i] = {s, judge(*arenas[t], s)};
            }
        });
        for (auto& thread : pool) thread.join();
        elite.insert(elite.end(), tried.begin(), tried.end());
        std::ranges::sort(elite, [](const Found& a, const Found& b) { return a.score > b.score; });
        elite.resize(std::min<std::size_t>(elite.size(), std::max(12, perRound / 60)));
        if (elite.front().score > best.score) best = elite.front();
        if (best.score >= enough) break;
    }
    return best;
}

// ---- Saved runs ---------------------------------------------------------------------------

// One line per tick: car position, rotation rows, velocity, spin, ball position, velocity, spin, inputs, flags.
inline void save(const Run& run, const std::string& file)
{
    std::FILE* out = std::fopen(file.c_str(), "w");
    if (!out) { std::printf("Cannot write %s\n", file.c_str()); std::exit(2); }
    const auto put = [&](Vec v) { std::fprintf(out, "%.5f %.5f %.5f ", v.x, v.y, v.z); };
    for (const auto& s : run.samples) {
        put(s.car.pos); put(s.car.rotMat.forward); put(s.car.rotMat.right); put(s.car.rotMat.up); put(s.car.vel); put(s.car.angVel);
        put(s.ball.pos); put(s.ball.vel); put(s.ball.angVel);
        const auto& c = s.controls;
        std::fprintf(out, "%.3f %.3f %.3f %.3f %.3f %d %d %d %d %d %d %d %d\n", c.throttle, c.steer, c.pitch, c.yaw, c.roll, c.jump, c.boost,
            c.handbrake, s.car.isOnGround, s.car.isFlipping, s.car.hasDoubleJumped, s.car.HasFlipOrJump(), s.touched);
    }
    std::fclose(out);
}

} // namespace kit
