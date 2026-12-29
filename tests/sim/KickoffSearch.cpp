// Searches the speed flip kickoffs of src/KickoffFlip.h in RocketSim.
//   kickoff_search <arena.cmf> [tries]
//   kickoff_search <arena.cmf> times <kilobyte.bin> <megabyte.bin> [level]   Seconds to the ball, and misses.
//   kickoff_search <arena.cmf> duel <kilobyte.bin> <megabyte.bin> [seeds]   How each contact fares against SSL.
// Prints the plan for each spawn, its time to the ball, and how the ball leaves.

#include "SimArena.h"

#include "TeamBots.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <random>
#include <thread>

namespace kf = training::team_bots::kickoff_flip;

namespace {
struct Spot { float x, y, yaw; };
// Blue's spawns. The corner and back side ones come in a left and a right.
constexpr Spot spots[3][2]{
    {{-2048.f, -2560.f, .7853982f}, {2048.f, -2560.f, 2.3561945f}},
    {{-256.f, -3840.f, 1.5707963f}, {256.f, -3840.f, 1.5707963f}},
    {{0.f, -4608.f, 1.5707963f}, {0.f, -4608.f, 1.5707963f}},
};

struct Outcome { float ticks = 960.f, up = -1.f, away = 0.f, height = 0.f, cost = 1e9f; };

// `late` holds every input back that many ticks, as the game may.
Outcome once(sim::Field& field, RocketSim::Car* car, const kf::Plan& plan, const Spot& spot, int late = 0)
{
    auto& arena = *field.arena;
    auto ball = RocketSim::BallState{};
    ball.pos = {0.f, 0.f, 93.15f};
    arena.ball->SetState(ball);
    auto state = RocketSim::CarState{};
    state.pos = {spot.x, spot.y, 17.f};
    state.rotMat = RocketSim::Angle(spot.yaw, 0.f, 0.f).ToRotMat();
    state.boost = 100.f / 3.f;
    car->SetState(state);
    car->controls = {};
    for (auto* pad : arena.GetBoostPads()) pad->SetState({});

    const auto seen = [&] {
        const auto s = car->GetState();
        training::neural_bot::Car result;
        result.physics = {{s.pos.x, s.pos.y, s.pos.z}, {s.vel.x, s.vel.y, s.vel.z}, {s.angVel.x, s.angVel.y, s.angVel.z}};
        result.forward = {s.rotMat.forward.x, s.rotMat.forward.y, s.rotMat.forward.z};
        result.up = {s.rotMat.up.x, s.rotMat.up.y, s.rotMat.up.z};
        result.boost = s.boost / 100.f;
        result.onGround = s.isOnGround;
        result.hasFlip = s.HasFlipOrJump();
        return result;
    };
    auto driven = plan;
    driven.hand = 0.f; // Time it all the way to the ball.
    kf::Run run(driven, seen(), 1.f);
    std::vector<training::neural_bot::Action> held(late);
    Outcome result;
    for (int tick = 0; tick < 480; ++tick) {
        training::neural_bot::Action a;
        if (!run.step(tick, seen(), {0.f, 0.f, 93.15f}, a)) break;
        if (late) {
            held.push_back(a);
            a = held.front();
            held.erase(held.begin());
        }
        auto& c = car->controls;
        c.throttle = a.throttle; c.steer = a.steer; c.pitch = a.pitch; c.yaw = a.yaw; c.roll = a.roll;
        c.jump = a.jump; c.boost = a.boost; c.handbrake = a.handbrake;
        arena.Step(1);
        const auto moved = arena.ball->GetState();
        if (std::hypot(moved.vel.x, moved.vel.y, moved.vel.z) > 100.f) {
            // A few more ticks, so a flick into the ball has had its say.
            for (int i = 0; i < 24; ++i) {
                training::neural_bot::Action b;
                if (run.step(tick + 1 + i, seen(), {moved.pos.x, moved.pos.y, moved.pos.z}, b)) {
                    c.throttle = b.throttle; c.steer = b.steer; c.pitch = b.pitch; c.yaw = b.yaw; c.roll = b.roll;
                    c.jump = b.jump; c.boost = b.boost;
                }
                arena.Step(1);
            }
            const auto gone = arena.ball->GetState();
            result.ticks = static_cast<float>(tick);
            result.up = car->GetState().rotMat.up.z;
            result.away = gone.vel.y;
            result.height = gone.vel.z;
            // Get there first, send it at their half, keep it low and do not tumble.
            result.cost = result.ticks - result.away * .02f + std::max(0.f, result.height - 500.f) * .03f
                + std::max(0.f, .7f - result.up) * 20.f;
            return result;
        }
    }
    return result;
}

kf::Plan mutate(const kf::Plan& from, std::mt19937& rng, float amount)
{
    std::normal_distribution<float> step(0.f, amount);
    std::uniform_int_distribution<int> which(0, 8);
    kf::Plan p = from;
    for (int n = 0; n < 3; ++n)
        switch (which(rng)) {
        case 0: p.lean = std::clamp(p.lean + step(rng), -1.f, 1.f); break;
        case 1: p.leanTicks = std::clamp(p.leanTicks + static_cast<int>(step(rng) * 40), 0, 90); break;
        case 2: p.jump = std::clamp(p.jump + static_cast<int>(step(rng) * 40), 1, 150); break;
        case 3: p.hold = std::clamp(p.hold + static_cast<int>(step(rng) * 8), 1, 20); break;
        case 4: p.dodge = std::clamp(p.dodge + static_cast<int>(step(rng) * 6), 1, 12); break;
        // A speed flip goes off at an angle. Nearly straight ahead is as quick but does not look like one.
        case 5: p.sideways = std::clamp(p.sideways + step(rng), .6f, 1.f); break;
        case 6: p.cancel = std::clamp(p.cancel + static_cast<int>(step(rng) * 10), 1, 30); break;
        case 7: p.roll = std::clamp(p.roll + step(rng) * 2, -1.f, 1.f); break;
        default: p.rollTicks = std::clamp(p.rollTicks + static_cast<int>(step(rng) * 40), 0, 110); break;
        }
    return p;
}

float score(sim::Field& field, RocketSim::Car* car, const kf::Plan& plan, int spawn)
{
    float total = 0.f;
    for (const auto& spot : spots[spawn])
        for (int late = 0; late < 3; ++late) total += once(field, car, plan, spot, late).cost;
    return total / 6.f;
}
namespace tb = training::team_bots;
training::megabyte::Model ranked, strongest;

// A whole kickoff between two SSL bots, as in a match: 1 when blue scores, -1 when orange does, and otherwise
// how far up the field the ball is after ten seconds. `plans` are blue's kickoffs, or none for the policy's own.
float duel(sim::Field& field, RocketSim::Car* const (&cars)[2], const kf::Plan* plans, const Spot& spot, std::uint32_t seed)
{
    auto& arena = *field.arena;
    auto ball = RocketSim::BallState{};
    ball.pos = {0.f, 0.f, 93.15f};
    arena.ball->SetState(ball);
    for (int i = 0; i < 2; ++i) {
        const float turn = i ? -1.f : 1.f;
        auto state = RocketSim::CarState{};
        state.pos = {spot.x * turn, spot.y * turn, 17.f};
        state.rotMat = RocketSim::Angle(spot.yaw + (i ? 3.1415927f : 0.f), 0.f, 0.f).ToRotMat();
        state.boost = 100.f / 3.f;
        cars[i]->SetState(state);
        cars[i]->controls = {};
    }
    std::array<RocketSim::BoostPad*, 34> pads{};
    for (auto* pad : arena.GetBoostPads()) {
        pad->SetState({});
        for (unsigned i = 0; i < 34; ++i) {
            const auto at = training::neural_bot::boostLocations[i];
            if (std::hypot(pad->config.pos.x - at.x, pad->config.pos.y - at.y) < 60.f) pads[i] = pad;
        }
    }
    tb::Driver drivers[2];
    for (int i = 0; i < 2; ++i) drivers[i].reset((seed * 97u + i + 1u) * 2654435761u, static_cast<int>((seed + i * 3u) % 8u));
    drivers[0].flipWith(plans);
    drivers[1].flipWith(nullptr);
    const auto vec = [](RocketSim::Vec v) { return tb::Vec3{v.x, v.y, v.z}; };
    const std::array<const training::megabyte::Model*, 2> models{&ranked, &strongest};
    bool kickoff = true;
    for (int t = 0; t < 1200; ++t) {
        tb::World world;
        const auto now = arena.ball->GetState();
        world.ball = {vec(now.pos), vec(now.vel), vec(now.angVel)};
        for (auto* car : cars) {
            const auto s = car->GetState();
            tb::World::Player p;
            p.car.physics = {vec(s.pos), vec(s.vel), vec(s.angVel)};
            p.car.forward = vec(s.rotMat.forward); p.car.up = vec(s.rotMat.up);
            p.car.boost = s.boost / 100.f; p.car.onGround = s.isOnGround; p.car.hasFlip = s.HasFlipOrJump(); p.car.isDemoed = s.isDemoed;
            p.hasJumped = s.hasJumped;
            p.team = car->team == RocketSim::Team::ORANGE ? tb::Team::Orange : tb::Team::Blue;
            world.cars.push_back(p);
        }
        for (unsigned i = 0; i < 34; ++i) {
            const auto s = pads[i]->GetState();
            world.pads[i] = s.isActive; world.padTimers[i] = s.cooldown;
        }
        for (int i = 0; i < 2; ++i) {
            const auto a = drivers[i].step(t, world, i, 22, 1, kickoff, models);
            auto& c = cars[i]->controls;
            c.throttle = a.throttle; c.steer = a.steer; c.pitch = a.pitch; c.yaw = a.yaw; c.roll = a.roll;
            c.jump = a.jump; c.boost = a.boost; c.handbrake = a.handbrake;
        }
        arena.Step(1);
        const auto moved = arena.ball->GetState();
        if (std::hypot(moved.vel.x, moved.vel.y, moved.vel.z) > 100.f) kickoff = false;
        if (arena.IsBallScored()) return now.pos.y > 0.f ? 1.f : -1.f;
    }
    return arena.ball->GetState().pos.y / 5120.f * .5f;
}

// Ways for the flip to meet the ball, each played against the policy from both sides of each spawn.
void duels(int seeds)
{
    static const char* names[]{"diagonal", "offset", "middle"};
    const unsigned workers = std::max(1u, std::thread::hardware_concurrency() / 2);
    for (int spawn = 0; spawn < 3; ++spawn) {
        std::vector<kf::Plan> configs;
        for (float aim = -100.f; aim <= 100.f; aim += 25.f)
            for (const float hand : {400.f, 500.f, 600.f, 700.f, 800.f, 900.f, 1100.f, 1400.f}) {
                auto p = kf::plans[spawn]; p.hand = hand, p.aim = aim; configs.push_back(p);
            }
        // And the plan in use, listed last but for the kickoff without a flip.
        configs.push_back(kf::plans[spawn]);
        const int count = static_cast<int>(configs.size()) + 1, each = seeds * 2; // The last one does not flip.
        std::vector<float> values(count * each);
        std::atomic<int> next{0};
        std::vector<std::thread> threads;
        for (unsigned w = 0; w < workers; ++w)
            threads.emplace_back([&] {
                sim::Field field;
                RocketSim::Car* const cars[2]{field.arena->AddCar(RocketSim::Team::BLUE), field.arena->AddCar(RocketSim::Team::ORANGE)};
                for (int n; (n = next++) < count * each;) {
                    const int config = n / each, trial = n % each;
                    kf::Plan plans[3]{kf::plans[0], kf::plans[1], kf::plans[2]};
                    if (config < static_cast<int>(configs.size())) plans[spawn] = configs[config];
                    values[n] = duel(field, cars, config < static_cast<int>(configs.size()) ? plans : nullptr,
                                     spots[spawn][trial % 2], static_cast<std::uint32_t>(trial / 2 + 1));
                }
            });
        for (auto& t : threads) t.join();
        std::vector<std::pair<float, int>> order;
        const auto line = [&](int config) {
            float total = 0.f; int for_ = 0, against = 0;
            for (int i = 0; i < each; ++i) {
                const float v = values[config * each + i];
                total += v; for_ += v == 1.f; against += v == -1.f;
            }
            return std::tuple{total / each, for_, against};
        };
        for (int c = 0; c < count - 1; ++c) order.push_back({std::get<0>(line(c)), c});
        std::sort(order.rbegin(), order.rend());
        const auto [base, baseFor, baseAgainst] = line(count - 1);
        std::printf("%s: no flip %.3f (%d-%d of %d)\n", names[spawn], base, baseFor, baseAgainst, each);
        const auto [used, usedFor, usedAgainst] = line(count - 2);
        std::printf("    in use: %.3f (%d-%d)\n", used, usedFor, usedAgainst);
        for (int i = 0; i < 8; ++i) {
            const auto& p = configs[order[i].second];
            const auto [value, a, b] = line(order[i].second);
            std::printf("    hand %.0f aim %.0f: %.3f (%d-%d)\n", p.hand, p.aim, value, a, b);
        }
        std::fflush(stdout);
    }
}

// Seconds until the SSL driver touches the ball on its own, the way it plays a match: flip, handover, contact.
float reach(sim::Field& field, RocketSim::Car* car, const kf::Plan* plans, const Spot& spot, int level, std::uint32_t seed)
{
    auto& arena = *field.arena;
    auto ball = RocketSim::BallState{};
    ball.pos = {0.f, 0.f, 93.15f};
    arena.ball->SetState(ball);
    auto state = RocketSim::CarState{};
    state.pos = {spot.x, spot.y, 17.f};
    state.rotMat = RocketSim::Angle(spot.yaw, 0.f, 0.f).ToRotMat();
    state.boost = 100.f / 3.f;
    car->SetState(state);
    car->controls = {};
    for (auto* pad : arena.GetBoostPads()) pad->SetState({});
    tb::Driver driver;
    driver.reset(seed * 2654435761u + 1u, static_cast<int>(seed % 8u));
    driver.flipWith(plans);
    const auto vec = [](RocketSim::Vec v) { return tb::Vec3{v.x, v.y, v.z}; };
    const std::array<const training::megabyte::Model*, 2> models{&ranked, &strongest};
    for (int t = 0; t < 600; ++t) {
        tb::World world;
        const auto now = arena.ball->GetState();
        world.ball = {vec(now.pos), vec(now.vel), vec(now.angVel)};
        const auto s = car->GetState();
        tb::World::Player p;
        p.car.physics = {vec(s.pos), vec(s.vel), vec(s.angVel)};
        p.car.forward = vec(s.rotMat.forward); p.car.up = vec(s.rotMat.up);
        p.car.boost = s.boost / 100.f; p.car.onGround = s.isOnGround; p.car.hasFlip = s.HasFlipOrJump();
        p.hasJumped = s.hasJumped;
        p.team = tb::Team::Blue;
        world.cars.push_back(p);
        const auto a = driver.step(t, world, 0, level, 1, true, models);
        auto& c = car->controls;
        c.throttle = a.throttle; c.steer = a.steer; c.pitch = a.pitch; c.yaw = a.yaw; c.roll = a.roll;
        c.jump = a.jump; c.boost = a.boost; c.handbrake = a.handbrake;
        arena.Step(1);
        const auto moved = arena.ball->GetState();
        if (std::hypot(moved.vel.x, moved.vel.y, moved.vel.z) > 100.f) return (t + 1) / 120.f;
    }
    return 5.f;
}

void times(int level)
{
    static const char* names[]{"diagonal", "offset", "middle"};
    sim::Field field;
    auto* car = field.arena->AddCar(RocketSim::Team::BLUE);
    for (int spawn = 0; spawn < 3; ++spawn)
        for (const float hand : {-1.f, 0.f, 150.f, 300.f, 450.f, 600.f, 800.f}) {
            kf::Plan plans[3]{kf::plans[0], kf::plans[1], kf::plans[2]};
            if (hand >= 0.f) plans[spawn].hand = hand;
            float total = 0.f, worst = 0.f, best = 9.f; int misses = 0;
            for (std::uint32_t seed = 1; seed <= 96; ++seed) {
                const float t = reach(field, car, plans, spots[spawn][seed % 2], level, seed);
                total += t, worst = std::max(worst, t), best = std::min(best, t); misses += t > 3.f;
            }
            std::printf("%s hand %.0f: %.2f s (%.2f to %.2f), %d of 96 missed\n", names[spawn], hand, total / 96.f, best, worst, misses);
        }
}
} // namespace

int main(int argc, char** argv)
{
    if (argc >= 5 && !std::strcmp(argv[2], "duel")) {
        sim::initialize(argv[1]);
        if (!ranked.load(argv[3]) || !strongest.load(argv[4])) { std::puts("No weights"); return 1; }
        duels(argc > 5 ? std::atoi(argv[5]) : 16);
        return 0;
    }
    if (argc >= 5 && !std::strcmp(argv[2], "times")) {
        sim::initialize(argv[1]);
        if (!ranked.load(argv[3]) || !strongest.load(argv[4])) { std::puts("No weights"); return 1; }
        times(argc > 5 ? std::atoi(argv[5]) : 22);
        return 0;
    }
    if (argc < 2) { std::puts("kickoff_search <arena.cmf> [tries] | <arena.cmf> duel <kilobyte.bin> <megabyte.bin> [seeds]"); return 1; }
    sim::initialize(argv[1]);
    const int tries = argc > 2 ? std::atoi(argv[2]) : 3000;
    const unsigned workers = std::max(1u, std::thread::hardware_concurrency() / 2);
    static const char* names[]{"diagonal", "offset", "middle"};
    for (int spawn = 0; spawn < 3; ++spawn) {
        std::vector<kf::Plan> best(workers, kf::plans[spawn]);
        std::vector<float> cost(workers, 1e9f);
        std::vector<std::thread> threads;
        for (unsigned w = 0; w < workers; ++w)
            threads.emplace_back([&, w] {
                sim::Field field;
                auto* car = field.arena->AddCar(RocketSim::Team::BLUE);
                std::mt19937 rng(100u * spawn + w + 1u);
                // Several climbs from different starts: the good flips lie far apart.
                constexpr int climbs = 8;
                for (int climb = 0; climb < climbs; ++climb) {
                    auto at = kf::plans[spawn];
                    at.sideways = std::max(at.sideways, .6f);
                    for (int i = 0; climb && i < 6; ++i) at = mutate(at, rng, .7f);
                    float here = score(field, car, at, spawn);
                    for (int i = 0; i < tries / climbs; ++i) {
                        // Wide jumps at first, then fine steps.
                        const auto next = mutate(at, rng, i < tries / climbs / 2 ? .5f : .1f);
                        const float value = score(field, car, next, spawn);
                        if (value <= here) here = value, at = next;
                    }
                    if (here < cost[w]) cost[w] = here, best[w] = at;
                }
            });
        for (auto& t : threads) t.join();
        const unsigned pick = static_cast<unsigned>(std::min_element(cost.begin(), cost.end()) - cost.begin());
        const auto& p = best[pick];
        std::printf("%s: {%.3ff, %d, %d, %d, %d, %.3ff, %d, %.3ff, %d, %.0f.f, %.0f.f},\n", names[spawn], p.lean, p.leanTicks, p.jump, p.hold,
                    p.dodge, p.sideways, p.cancel, p.roll, p.rollTicks, p.hand, p.aim);
        sim::Field field;
        auto* car = field.arena->AddCar(RocketSim::Team::BLUE);
        for (const auto& spot : spots[spawn])
            for (int late = 0; late < 3; ++late) {
                const auto o = once(field, car, p, spot, late);
                std::printf("    at x %.0f, %d late: %.2f s, ball leaves %.0f toward them and %.0f up, car up %.2f\n", spot.x, late, o.ticks / 120.f, o.away, o.height, o.up);
            }
        // What the same spot takes by driving straight at the ball on boost, for comparison.
        kf::Plan plain = p;
        plain.jump = 10000;
        for (const auto& spot : spots[spawn]) {
            const auto o = once(field, car, plain, spot);
            std::printf("    driving from x %.0f: %.2f s\n", spot.x, o.ticks / 120.f);
        }
    }
}
