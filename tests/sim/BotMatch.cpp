// Plays whole matches between the bots, to check team play, the skill scale and the cost.
//   bot_match <arena.cmf> <kilobyte.bin> <megabyte.bin> <blue level> <orange level> <team size> <games> <minutes> [<question folder>]
// Level 0 for orange plays blue against three levels below it. Level 24 is "?", which needs its folder (assets/bots/question)
// with onnxruntime.dll in it.

#include "SimArena.h"
#include "PlayStyle.h"

#include "QuestionBot.h"
#include "TeamBots.h"

#include <chrono>
#include <mutex>
#include <atomic>
#include <thread>

namespace tb = training::team_bots;
namespace mega = training::megabyte;

namespace {
mega::Model ranked, strongest;
tb::Vec3 vec(RocketSim::Vec v) { return {v.x, v.y, v.z}; }
namespace qm = training::question_mark;
qm::Runtime question;
constexpr int questionLevel = 24;

// What the game would report of a car beyond its physics.
struct Reported {
    float dodgeElapsed = 0;
    int doubleTicks = 0;
    bool dodged = false, doubled = false;

    qm::Player read(RocketSim::Car& car) {
        const auto s = car.GetState();
        qm::Player p;
        p.team = car.team == RocketSim::Team::ORANGE;
        p.physics = {vec(s.pos), vec(s.vel), vec(s.angVel)};
        p.forward = vec(s.rotMat.forward); p.up = vec(s.rotMat.up);
        p.boost = s.boost;
        p.demoLeft = s.isDemoed ? s.demoRespawnTimer : -1.f;
        dodgeElapsed = s.hasFlipped && !s.isOnGround ? (dodged ? dodgeElapsed + 1.f / 120.f : 0.f) : 0.f;
        dodged = s.hasFlipped && !s.isOnGround;
        doubleTicks = s.hasDoubleJumped && !doubled ? 13 : std::max(0, doubleTicks - 1);
        doubled = s.hasDoubleJumped;
        p.dodgeElapsed = dodgeElapsed;
        if (dodged) { p.dodgeForward = s.flipRelTorque.y; p.dodgeRight = -s.flipRelTorque.x; }
        p.dodgeTimeout = s.hasJumped && !s.isOnGround && !s.hasFlipped && !s.hasDoubleJumped && s.airTimeSinceJump < 1.25f
            ? 1.25f - s.airTimeSinceJump : -1.f;
        p.airState = s.isJumping ? qm::jumping : s.isFlipping ? qm::dodging : doubleTicks ? qm::doubleJumping
            : s.isOnGround ? qm::onGround : qm::inAir;
        p.supersonic = s.isSupersonic;
        p.hasJumped = s.hasJumped; p.hasDoubleJumped = s.hasDoubleJumped; p.hasDodged = s.hasFlipped;
        const auto& config = car.config;
        p.hitbox = vec(config.hitboxSize); p.hitboxOffset = vec(config.hitboxPosOffset);
        const auto& c = car.controls;
        p.lastInput = {c.throttle, c.steer, c.pitch, c.yaw, c.roll, c.jump, c.boost, c.handbrake};
        return p;
    }
};


struct Tally {
    int goals[2]{}, touches[2]{};
    double crowd = 0, back = 0, speed = 0, boost = 0, cost = 0, worst = 0;
    long samples = 0, decisions = 0, mates = 0, kickoffs = 0, kickoffTouches = 0;
    float firstTouch = 0;
    int firstTo[2]{}, offKickoff[2]{}; // Kickoffs each side touched first, and goals within 8 s of one.
    play_style::Counts style[2];
};

Tally play(const int (&levels)[2], int size, float minutes, unsigned seed)
{
    sim::Field field;
    auto& arena = *field.arena;
    std::vector<RocketSim::Car*> cars;
    for (int team = 0; team < 2; ++team)
        for (int i = 0; i < size; ++i) cars.push_back(arena.AddCar(team ? RocketSim::Team::ORANGE : RocketSim::Team::BLUE));
    std::vector<tb::Driver> drivers(cars.size());
    for (unsigned i = 0; i < drivers.size(); ++i) drivers[i].reset((seed * 97u + i + 1u) * 2654435761u, static_cast<int>(i));
    Tally tally;
    std::vector<std::uint64_t> lastHit(cars.size(), 0);
    std::vector<play_style::Tracker> styles(cars.size());
    int lastTouch[2]{-1, -1};
    bool kickoff = true;
    int kickoffAt = 0;
    arena.ResetToRandomKickoff(static_cast<int>(seed));
    // RocketSim's pads, matched to the bots' order by position.
    std::vector<RocketSim::BoostPad*> pads(34);
    for (auto* pad : arena.GetBoostPads())
        for (unsigned i = 0; i < 34; ++i) {
            const auto at = training::neural_bot::boostLocations[i];
            if (std::hypot(pad->config.pos.x - at.x, pad->config.pos.y - at.y) < 60.f) pads[i] = pad;
        }
    const int end = static_cast<int>(minutes * 60 * 120);
    std::array<qm::Pilot, 2> pilots;
    pilots[1].stagger(qm::interval / 2);
    std::vector<Reported> reported(cars.size());
    for (int t = 0; t < end; ++t) {
        tb::World world;
        const auto ball = arena.ball->GetState();
        world.ball = {vec(ball.pos), vec(ball.vel), vec(ball.angVel)};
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
        const std::array<const mega::Model*, 2> models{&ranked, &strongest};
        const auto began = std::chrono::steady_clock::now();
        std::vector<tb::Action> given(cars.size());
        if (levels[0] == questionLevel || levels[1] == questionLevel) {
            qm::Frame frame;
            frame.ball = {vec(ball.pos), vec(ball.vel), vec(ball.angVel)};
            for (unsigned i = 0; i < cars.size(); ++i) frame.players.push_back(reported[i].read(*cars[i]));
            for (unsigned i = 0; i < 34; ++i) { frame.padTimers[i] = world.padTimers[i]; frame.padActive[i] = world.pads[i] > 0.f; }
            frame.kickoff = kickoff;
            frame.secondsElapsed = t / 120.f; frame.timeRemaining = (end - t) / 120.f;
            frame.blueScore = tally.goals[0]; frame.orangeScore = tally.goals[1];
            for (int team = 0; team < 2; ++team) {
                if (levels[team] != questionLevel) continue;
                std::vector<int> own(size);
                for (int i = 0; i < size; ++i) own[i] = team * size + i;
                pilots[team].tick(question, t, frame, own, std::span(given).subspan(team * size, size));
            }
        }
        for (unsigned i = 0; i < cars.size(); ++i) {
            const int level = levels[i >= static_cast<unsigned>(size)];
            const bool asks = level == questionLevel;
            const auto a = drivers[i].step(t, world, static_cast<int>(i), level, size, kickoff, models, asks ? &given[i] : nullptr);
            if (asks) pilots[i >= static_cast<unsigned>(size)].sent(static_cast<int>(i), a);
            auto& c = cars[i]->controls;
            c.throttle = a.throttle; c.steer = a.steer; c.pitch = a.pitch; c.yaw = a.yaw; c.roll = a.roll;
            c.jump = a.jump; c.boost = a.boost; c.handbrake = a.handbrake;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        tally.cost += ms; tally.worst = std::max(tally.worst, ms);
        arena.Step(1);
        const auto moved = arena.ball->GetState();
        std::vector<char> touched(cars.size());
        for (unsigned i = 0; i < cars.size(); ++i) {
            const auto& h = cars[i]->GetState().ballHitInfo;
            touched[i] = h.isValid && h.tickCountWhenHit > lastHit[i];
        }
        for (unsigned i = 0; i < cars.size(); ++i) {
            const auto state = cars[i]->GetState();
            const bool contact = touched[i];
            bool foe = false;
            for (unsigned j = 0; j < cars.size(); ++j) foe |= touched[j] && cars[j]->team != cars[i]->team;
            styles[i].step(state, ball, moved, contact, foe);
            if (contact) lastTouch[i >= static_cast<unsigned>(size)] = static_cast<int>(i);
            const auto& hit = cars[i]->GetState().ballHitInfo;
            if (!hit.isValid || hit.tickCountWhenHit <= lastHit[i]) continue;
            if (hit.tickCountWhenHit > lastHit[i] + 30) ++tally.touches[i >= static_cast<unsigned>(size)];
            lastHit[i] = hit.tickCountWhenHit;
            if (kickoff) { tally.firstTouch += (t - kickoffAt) / 120.f; ++tally.kickoffTouches; ++tally.firstTo[i >= static_cast<unsigned>(size)]; kickoff = false; }
        }
        if (t % 12 == 0) {
            for (int i = 0; i < size; ++i) {
                const auto& me = world.cars[i].car;
                tally.speed += std::hypot(me.physics.velocity.x, me.physics.velocity.y, me.physics.velocity.z);
                tally.boost += me.boost;
                tally.back += me.physics.position.y < world.ball.position.y; // Blue defends negative Y.
                ++tally.samples;
                for (int j = i + 1; j < size; ++j) {
                    const auto apart = me.physics.position - world.cars[j].car.physics.position;
                    tally.crowd += std::hypot(apart.x, apart.y, apart.z) < 700.f;
                    ++tally.mates;
                }
            }
        }
        if (arena.IsBallScored()) {
            const int scorer = ball.pos.y > 0 ? 0 : 1;
            ++tally.goals[scorer];
            tally.offKickoff[scorer] += t - kickoffAt < 8 * 120;
            if (lastTouch[scorer] >= 0) ++styles[lastTouch[scorer]].counts.goals[styles[lastTouch[scorer]].last];
            for (auto& s : styles) s.reset();
            for (auto& p : pilots) p.reset();
            lastTouch[0] = lastTouch[1] = -1;
            arena.ResetToRandomKickoff(static_cast<int>(seed * 1000 + t));
            kickoff = true; kickoffAt = t; ++tally.kickoffs;
        }
    }
    for (unsigned i = 0; i < cars.size(); ++i) tally.style[i >= static_cast<unsigned>(size)].add(styles[i].counts);
    tally.cost /= end;
    return tally;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 9) { std::puts("bot_match <arena.cmf> <kilobyte.bin> <megabyte.bin> <blue> <orange> <team size> <games> <minutes>"); return 1; }
    sim::initialize(argv[1]);
    if (!ranked.load(argv[2]) || !strongest.load(argv[3])) { std::puts("No weights"); return 1; }
    int levels[2]{std::atoi(argv[4]), std::atoi(argv[5])};
    if (!levels[1]) levels[1] = std::max(1, levels[0] - 3);
    if ((levels[0] == questionLevel || levels[1] == questionLevel) && (argc < 10 || !question.load(argv[9]))) {
        std::puts("No question folder that loads");
        return 1;
    }
    const int size = std::atoi(argv[6]), games = std::atoi(argv[7]);
    const float minutes = static_cast<float>(std::atof(argv[8]));
    std::vector<Tally> results(games);
    std::atomic<int> next{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::min<unsigned>(games, std::max(1u, std::thread::hardware_concurrency() / 2)); ++i)
        threads.emplace_back([&] { for (int n; (n = next++) < games;) results[n] = play(levels, size, minutes, 100u + n); });
    for (auto& t : threads) t.join();
    Tally all;
    int won[3]{};
    for (const auto& r : results) {
        for (int i = 0; i < 2; ++i) { all.goals[i] += r.goals[i]; all.touches[i] += r.touches[i]; all.style[i].add(r.style[i]); }
        ++won[r.goals[0] > r.goals[1] ? 0 : r.goals[1] > r.goals[0] ? 1 : 2];
        all.crowd += r.crowd; all.back += r.back; all.speed += r.speed; all.boost += r.boost; all.samples += r.samples; all.mates += r.mates;
        all.cost += r.cost / games; all.worst = std::max(all.worst, r.worst);
        all.firstTouch += r.firstTouch; all.kickoffTouches += r.kickoffTouches;
        for (int i = 0; i < 2; ++i) { all.firstTo[i] += r.firstTo[i]; all.offKickoff[i] += r.offKickoff[i]; }
    }
    const float total = games * minutes;
    std::printf("%dv%d level %2d v %2d: won %d-%d-%d goals/5min %.1f-%.1f touches/min %.1f-%.1f speed %.0f boost %.0f behind %.0f%% crowded %.0f%% first touch %.1fs | %.3f ms/tick worst %.1f\n",
        size, size, levels[0], levels[1], won[0], won[1], won[2], all.goals[0] * 5 / total, all.goals[1] * 5 / total,
        all.touches[0] / total, all.touches[1] / total, all.speed / all.samples, 100 * all.boost / all.samples, 100 * all.back / all.samples,
        all.mates ? 100 * all.crowd / all.mates : 0., all.kickoffTouches ? all.firstTouch / all.kickoffTouches : 0.f, all.cost, all.worst);
    std::printf("    kickoffs: touched first %d-%d, goals within 8 s %d-%d\n", all.firstTo[0], all.firstTo[1], all.offKickoff[0], all.offKickoff[1]);
    // Per five minutes, for one car.
    for (int i = 0; i < 2; ++i) {
        const auto& s = all.style[i];
        const float share = 5.f / (total * size);
        std::printf("    %s:", i ? "orange" : "blue  ");
        for (int k = play_style::flick; k < play_style::kinds; ++k) std::printf(" %ss %.2f", play_style::names[k], s.made[k] * share);
        std::printf(" carries %.2f (%.0f s) wall %.0f s air %.0f s | goals", s.carries * share, s.carryTicks * share / 120.f, s.wallTicks * share / 120.f, s.airTicks * share / 120.f);
        for (int k = 0; k < play_style::kinds; ++k) std::printf(" %s %d", play_style::names[k], s.goals[k]);
        std::printf(" | after a carry");
        for (int k = 0; k < play_style::afters; ++k) std::printf(" %s %.0f%%", play_style::afterNames[k], s.carries ? 100. * s.after[k] / s.carries : 0.);
        std::puts("");
    }
}