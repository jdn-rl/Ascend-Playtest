// Finds one good-looking success for every Benchmark setup, to film as its preview.
//   benchmark_solver <arena.cmf> <megabyte.bin> <out folder> [mechanic id ...]
// The bot plays each shot many times, with slightly different timing. The tidiest run that counts is saved
// in the format of LabKit.h. Not part of ctest.

#include "LabKit.h"

#include "BenchmarkPlan.h"
#include "MegabyteBot.h"
#include "MegabyteControls.h"

#include <filesystem>
#include <string_view>

namespace bot = training::neural_bot;
namespace bench = training::benchmark;
using kit::Sample;

static bot::Vec3 world(RocketSim::Vec v) { return {v.x, v.y, v.z}; }
static bot::Car seen(const RocketSim::CarState& s)
{
    bot::Car c;
    c.physics = {world(s.pos), world(s.vel), world(s.angVel)};
    c.forward = world(s.rotMat.forward); c.up = world(s.rotMat.up);
    c.boost = s.boost / 100.f; c.onGround = s.isOnGround; c.hasFlip = s.HasFlipOrJump();
    return c;
}

static kit::Start startOf(const training::PackShot& shot)
{
    kit::Start start;
    constexpr float unit = 2.f * kit::pi / 65536.f;
    const float yaw = shot.yaw * unit;
    start.car.pos = {shot.car.x, shot.car.y, shot.car.z};
    start.car.vel = {shot.carSpeed * std::cos(yaw), shot.carSpeed * std::sin(yaw), 0.f};
    start.car.rotMat = RocketSim::Angle{yaw, shot.pitch * unit, shot.roll * unit}.ToRotMat();
    start.car.isOnGround = shot.car.z <= 30.f && !shot.pitch && !shot.roll;
    start.car.boost = 100.f;
    start.ball.pos = {shot.ball.x, shot.ball.y, shot.ball.z};
    start.ball.vel = {shot.velocity.x, shot.velocity.y, shot.velocity.z};
    return start;
}

// What the run did, judged the way the Benchmark judges it. Nothing when it doesn't count.
static float judge(const bench::Mechanic& mechanic, const kit::Run& run)
{
    if (!run.goal) return -1.f;
    int air = 0, touches = 0, last = -100, board = -1, floorAfter = -1, finish = -1;
    for (int i = 1; i < run.goalTick; ++i) {
        const auto &a = run.samples[i - 1], &b = run.samples[i];
        if (b.touched) {
            if (i - last > 12) { ++touches; air += !b.car.isOnGround && b.car.pos.z > 45.f; if (board >= 0 && finish < 0) finish = b.car.isOnGround ? -2 : i; }
            last = i;
        }
        if (a.ball.vel.y > 60.f && b.ball.vel.y < -20.f && b.ball.pos.y > 4850.f && b.ball.pos.z > 600.f && board < 0 && (bench::suppliedRebound(mechanic) || touches)) board = i;
        if (board >= 0 && finish < 0 && b.ball.pos.z < 110.f) floorAfter = i;
    }
    if (!touches) return -1.f;
    if (mechanic.category == 1 && (board < 0 || finish < 0 || floorAfter >= 0)) return -1.f;
    if (mechanic.category == 2 && air < bench::airTouchesNeeded(mechanic.id)) return -1.f;
    // A carry is touches that follow each other in the air, as the game counts them: the car off the ground and
    // above 90, the ball above 140. A pop and two hits seconds later on the way in is not a dribble.
    if (bench::airTouchesNeeded(mechanic.id) > 1) {
        std::vector<int> carried;
        for (int i = 1; i < run.goalTick; ++i) {
            const auto& b = run.samples[i];
            if (b.touched && !b.car.isOnGround && b.car.pos.z > 90.f && b.ball.pos.z > 140.f && (carried.empty() || i - carried.back() >= 7))
                carried.push_back(i);
        }
        if (static_cast<int>(carried.size()) < bench::airTouchesNeeded(mechanic.id)) return -1.f;
        for (std::size_t n = 1; n < carried.size(); ++n)
            if (carried[n] - carried[n - 1] > 180) return -1.f; // More than a second and a half between touches.
        for (int i = carried.front(); i < carried.back(); ++i)
            if (run.samples[i].ball.pos.z < 100.f) return -1.f; // The ball came down to the floor.
    }
    const float seconds = run.goalTick * kit::dt, wanted = bench::airTouchesNeeded(mechanic.id) > 1 ? 6.f : 3.f;
    return 1000.f - 120.f * std::abs(seconds - wanted) - 25.f * std::max(0, touches - (mechanic.category ? 4 : 2)) - .05f * kit::fuss(run);
}

int main(int argc, char** argv)
{
    if (argc < 4) return 1;
    sim::initialize(argv[1]);
    training::megabyte::Model model;
    if (!model.load(argv[2])) { std::puts("No bot weights"); return 2; }
    const std::filesystem::path out = argv[3];
    std::filesystem::create_directories(out);
    for (const auto& mechanic : bench::mechanics()) {
        if (argc > 4 && std::find(argv + 4, argv + argc, std::string_view(mechanic.id)) == argv + argc) continue;
        const bool carry = bench::airTouchesNeeded(mechanic.id) > 1;
        const int tries = carry ? 960 : 160;
        std::vector<std::pair<float, kit::Run>> best(std::thread::hardware_concurrency() / 2);
        std::atomic<int> next{0}, good{0};
        std::vector<std::thread> pool;
        for (std::size_t w = 0; w < best.size(); ++w) pool.emplace_back([&, w] {
            kit::Arena arena;
            arena.hand = false;
            auto* other = arena.arena.AddCar(RocketSim::Team::ORANGE);
            for (int i; (i = next++) < tries;) {
                RocketSim::CarState away;
                away.pos = {0.f, -5000.f, 17.f};
                training::megabyte::Controls controls;
                controls.reset(static_cast<std::uint32_t>(i) * 2654435761u + 7u);
                const int wait = i / 3 % 8 * (carry ? 3 : 1); // Presses go a tick or two later each time.
                const auto run = arena.run(startOf(mechanic.shots[i % 3]), 120 * (carry ? 15 : 11), [&](int t, const Sample& s, RocketSim::CarControls& c) {
                    other->SetState(away);
                    if (t < wait) { c.throttle = 1.f; return true; }
                    const auto cmd = controls.stepAtFrame(t, [&](const auto& applied, unsigned slot) {
                        bot::Observation obs;
                        obs.team = bot::Team::Blue;
                        obs.ball = {world(s.ball.pos), world(s.ball.vel), world(s.ball.angVel)};
                        obs.own = seen(s.car);
                        obs.opponent = seen(away);
                        obs.pads.fill(1.f);
                        training::megabyte::Extras extras;
                        extras.ownHasJumped = s.car.hasJumped;
                        return model.decide(obs, extras, applied, slot);
                    });
                    c.throttle = cmd.throttle; c.steer = cmd.steer; c.pitch = cmd.pitch; c.yaw = cmd.yaw; c.roll = cmd.roll;
                    c.jump = cmd.jump; c.boost = cmd.boost; c.handbrake = cmd.handbrake;
                    return s.ball.pos.y < 5300.f;
                }, true);
                const float score = judge(mechanic, run);
                good += score > 0.f;
                if (score > best[w].first) best[w] = {score, run};
            }
        });
        for (auto& thread : pool) thread.join();
        const auto top = std::ranges::max_element(best, {}, &std::pair<float, kit::Run>::first);
        std::printf("%-20s %3d of %d count, best %.0f, goal at %.2f s\n", mechanic.id, good.load(), tries, top->first, top->second.goalTick * kit::dt);
        std::fflush(stdout);
        if (top->first > 0.f) kit::save(top->second, (out / (std::string(mechanic.id) + ".run")).string());
    }
}
