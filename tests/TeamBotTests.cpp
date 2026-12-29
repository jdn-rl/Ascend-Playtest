// The match bots: their model, what they see in a team game, how ranks weaken them, and what the menu asks the game for.
#include "../src/BotMatchRules.h"
#include "../src/TeamBots.h"
#include "KilobyteLogits.h"

#include <iostream>

namespace tb = training::team_bots;
namespace mega = training::megabyte;
namespace match = training::bot_match;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::cerr << "FAIL: " << what << "\n"; }
}

static tb::World field(int size) {
    tb::World world;
    world.ball.position = {0, 0, 93};
    world.pads.fill(1.f);
    for (int i = 0; i < size * 2; ++i) {
        tb::World::Player p;
        p.team = i < size ? tb::Team::Blue : tb::Team::Orange;
        p.car.physics.position = {500.f * i - 700.f, i < size ? -3000.f : 3000.f, 17.f};
        p.car.forward = {0, i < size ? 1.f : -1.f, 0};
        p.car.onGround = p.car.hasFlip = true;
        p.car.boost = .33f;
        world.cars.push_back(p);
    }
    return world;
}

int main(int argc, char** argv) {
    mega::Model model;
    if (argc != 2 || !model.load(argv[1])) { std::cerr << "No weights\n"; return 1; }
    for (int k = 0; k < 8; ++k) {
        mega::Features features;
        for (int i = 0; i < 233; ++i) features[i] = ((i * 37 + k * 17) % 113 - 56) / 64.f;
        mega::Logits logits;
        check(model.infer(features, logits), "The model answers.");
        for (unsigned i = 0; i < logits.size(); ++i)
            check(std::abs(logits[i] - expectedLogits[k][i]) < .001f, "The converted model matches the original.");
    }

    // Every car is seen exactly once, teammates in the first two places, and the team sizes are told.
    std::uint32_t random = 5;
    for (int size = 1; size <= 3; ++size) {
        const auto world = field(size);
        for (int self = 0; self < size * 2; ++self)
            for (int repeat = 0; repeat < 20; ++repeat) {
                const auto f = tb::observe(world, self, {}, random);
                int mates = 0, foes = 0;
                for (int slot = 0; slot < 5; ++slot) (slot < 2 ? mates : foes) += f[53 + 30 * (slot + 1) + 29] == 1.f;
                check(mates == size - 1 && foes == size, "Teammates and opponents are in their own places.");
                check(std::abs(f[51] - (size - 1) / 2.f) < 1e-6f && std::abs(f[52] - size / 3.f) < 1e-6f, "The team sizes are given.");
                check(f[53 + 1] < 0.f, "Each bot sees itself on its own half.");
            }
    }
    // The one-on-one view is the one Defense uses.
    {
        const auto world = field(1);
        mega::Observation one;
        one.ball = world.ball; one.own = world.cars[0].car; one.opponent = world.cars[1].car; one.pads = world.pads;
        const auto f = tb::observe(world, 0, {}, random);
        bool same = false;
        for (unsigned slot = 0; slot < 3; ++slot) same |= f == mega::observe(one, {}, {}, slot);
        check(same, "One against one matches the single-opponent view.");
    }

    // Weaker ranks take the best action less often, think slower, and never do something not allowed.
    mega::Logits logits{};
    for (unsigned i = 0; i < logits.size(); ++i) logits[i] = -.05f * i;
    tb::Car car;
    car.onGround = true; // No jump and no boost.
    for (int size = 1; size <= 3; ++size) {
        float lastBest = -1.f;
        int lastTicks = 1000;
        for (int level = 1; level <= 22; ++level) {
            const auto skill = tb::skillFor(level, size);
            check(skill.bestShare >= lastBest && skill.ticks <= lastTicks, "Each level is at least as strong as the one below.");
            lastBest = skill.bestShare; lastTicks = skill.ticks;
            int best = 0;
            constexpr int tries = 4000;
            const auto top = tb::choose(logits, car, tb::skillFor(22, size), random);
            for (int i = 0; i < tries; ++i) {
                const auto a = tb::choose(logits, car, skill, random);
                check(!a.boost && !a.jump, "Nothing the car cannot do is chosen.");
                best += a == top;
            }
            check(std::abs(best / float(tries) - skill.bestShare) < .035f, "The best action is taken as often as the rank says.");
        }
    }

    // From Champion up some possessions go into the air and some stay on the ground. Lower ranks are left alone.
    {
        float lastFly = 0.f;
        for (int level = 1; level <= 23; ++level) {
            std::array<int, 3> plans{};
            for (int i = 0; i < 1000; ++i) ++plans[static_cast<int>(tb::planFor(level, (i + .5f) / 1000.f))];
            check((level >= 16) == (plans[1] > 0) && (level >= 16) == (plans[2] > 0), "Only high ranks have a plan.");
            check(plans[0] >= 190, "A flick stays possible.");
            check(plans[2] >= lastFly, "Higher ranks go up at least as often.");
            lastFly = static_cast<float>(plans[2]);
        }

        // Blue carries the ball at the goal, with the opponent far away.
        auto world = field(1);
        auto& me = world.cars[0].car;
        me.physics.position = {0, -1000, 17};
        me.physics.velocity = world.ball.velocity = {0, 1100, 0};
        me.boost = 1.f;
        world.ball.position = {0, -990, 150};
        check(tb::air_carry::ready(world.ball, me, 1.f), "A carry at the goal can go up.");
        check(!tb::air_carry::ready(world.ball, me, -1.f), "A carry at the own goal cannot.");
        auto rolling = world.ball;
        rolling.position = {0, -800, 93};
        check(!tb::air_carry::ready(rolling, me, 1.f), "A ball in front of the car is not carried.");
        for (int tick = 0; tick < tb::flightTicks; ++tick) {
            auto air = me;
            air.onGround = tick < 2;
            const auto a = tb::air_carry::step(tick, world.ball, air, 1.f);
            check(std::isfinite(a.pitch) && std::abs(a.pitch) <= 1.f && std::abs(a.yaw) <= 1.f && std::abs(a.roll) <= 1.f, "Inputs are in range.");
            if (tick >= tb::air_carry::secondJump && tick < tb::air_carry::secondJumpEnd)
                check(a.jump && a.pitch == 0.f && a.yaw == 0.f && a.roll == 0.f, "The second jump is not a flip.");
            else check(a.jump == (tick < tb::air_carry::jumpTicks), "Jump is let go between the jumps.");
        }

        // The bot really does it, mirrored too, but not with an opponent on top of it and not at a low rank.
        const std::array<const mega::Model*, 2> both{&model, &model};
        const auto takeoffs = [&](const tb::World& w, int self, int level) {
            int count = 0;
            for (int seed = 1; seed <= 200; ++seed) {
                tb::Driver driver;
                driver.reset(seed * 7919u);
                count += driver.step(1000, w, self, level, 1, false, both).jump;
            }
            return count;
        };
        const int up = takeoffs(world, 0, 22);
        check(up > 90 && up < 150, "A Grand Champion takes about six in ten free carries up.");
        check(takeoffs(world, 0, 13) == 0, "A lower rank does not.");
        auto close = world;
        close.cars[1].car.physics.position = {0, -700, 17};
        check(takeoffs(close, 0, 22) == 0, "Nor with an opponent at the ball.");
        auto mirrored = world;
        std::swap(mirrored.cars[0].team, mirrored.cars[1].team);
        for (auto* p : {&mirrored.ball, &mirrored.cars[0].car.physics}) { p->position.y *= -1.f; p->velocity.y *= -1.f; }
        mirrored.cars[0].car.forward.y = -1.f;
        const int down = takeoffs(mirrored, 0, 22);
        check(down > 90 && down < 150, "Orange does the same.");
    }

    // A low rank's closest car drives at the kickoff. The others play as usual.
    {
        auto world = field(2);
        world.cars[0].car.physics.position = {0, -2000, 17};
        world.cars[1].car.physics.position = {200, -4600, 17};
        check(tb::kickoffTaker(world, tb::Team::Blue) == 0 && tb::kickoffTaker(world, tb::Team::Orange) >= 2, "The closest car takes the kickoff.");
        world.cars[1].car.physics.position = {900, -2000, 17};
        world.cars[0].car.physics.position = {-900, -2000, 17};
        check(tb::kickoffTaker(world, tb::Team::Blue) == 1, "The left one goes when both are as close.");
        const std::array<const mega::Model*, 2> models{&model, &model};
        tb::Driver taker;
        taker.reset(3);
        const auto a = taker.step(1000, world, 1, 2, 2, true, models);
        check(a.throttle == 1.f && std::abs(a.steer) > .3f, "The kickoff taker steers at the ball at once.");
        // Cars started together decide on different ticks, whatever the frame count is by then.
        tb::Driver first, second;
        first.reset(1, 0); second.reset(1, 3);
        world.ball.position = {1000, 500, 93};
        int firstAt = 0, secondAt = 0;
        for (int t = 0; t < 20; ++t) {
            if (!firstAt && !(first.step(50000 + t, world, 0, 22, 2, false, models) == tb::Action{})) firstAt = t;
            if (!secondAt && !(second.step(50000 + t, world, 0, 22, 2, false, models) == tb::Action{})) secondAt = t;
        }
        check(firstAt == 7 && secondAt == 10, "Decisions are spread over the ticks.");
    }

    // The higher ranks speed flip at the kickoff, mirrored on the other side, and hand back to the policy by the ball.
    {
        const std::array<const mega::Model*, 2> models{&model, &model};
        const auto dodge = [&](float x) {
            auto world = field(1);
            world.cars[0].car.physics.position = {x, -2560, 17};
            world.cars[0].car.forward = {x < 0 ? .707f : -.707f, .707f, 0};
            tb::Driver driver;
            driver.reset(11);
            for (int t = 0; t < 100; ++t) {
                const auto a = driver.step(t, world, 0, 22, 1, true, models);
                if (a.jump && a.pitch == -1.f) return a.yaw;
            }
            return 0.f;
        };
        check(dodge(-2048) > 0.f && dodge(2048) < 0.f, "A Grand Champion speed flips off either corner.");

        // SSL's controls come from its own policy, except for the speed flip at kickoff.
        auto world = field(1);
        world.cars[0].car.physics.position = {-2048, -2560, 17};
        world.cars[0].car.forward = {.707f, .707f, 0};
        const tb::Action given{.throttle = -1.f, .steer = 1.f};
        tb::Driver driver;
        driver.reset(11);
        check(driver.step(10, world, 0, match::sslLevel, 1, false, models, &given) == given, "Its policy's controls go through.");
        bool flipped = false;
        for (int t = 11; t < 110; ++t) {
            const auto a = driver.step(t, world, 0, match::sslLevel, 1, true, models, &given);
            flipped |= a.jump && a.pitch == -1.f && a.yaw > 0.f;
        }
        check(flipped, "At kickoff it speed flips instead.");

        auto car = field(1).cars[0].car;
        car.physics.position = {-2048, -2560, 17};
        tb::kickoff_flip::Run run(tb::kickoff_flip::plans[tb::kickoff_flip::diagonal], car, 1.f);
        tb::Action a;
        check(run.step(0, car, {0, 0, 93}, a) && a.boost && a.throttle == 1.f && !a.jump, "It sets off on boost.");
        car.physics.position = {-200, -200, 17};
        car.physics.velocity = {1600, 1700, 0};
        check(!run.step(200, car, {0, 0, 93}, a), "Landed by the ball, the policy takes over.");
    }

    check(match::launchCommand("Stadium_P", 2) =="open Stadium_P?Playtest?game=TAGame.GameInfo_Soccar_TA?GameTags=BotsHard,PlayerCount4",
          "The match is asked for with its map and size.");
    check(match::launchCommand("Stadium_P?x | quit", 2).empty() && match::launchCommand("", 1).empty(), "Only plain map names reach the game.");
    check(match::levels(match::grandChampion).low == 22 && match::levels(match::grandChampion).high == tb::skillLevels,
          "Grand Champion plays the two strongest of the ranked bots.");
    check(match::topRank == 7 && match::levels(match::topRank).low == match::sslLevel
              && match::levels(match::topRank).high == match::sslLevel && match::sslLevel > tb::skillLevels,
          "SSL plays the separate bot.");
    for (int rank = 0; rank <= match::topRank; ++rank) {
        const auto range = match::levels(rank);
        check(rank == match::topRank || (range.high <= tb::skillLevels
                  && (!rank || rank == match::grandChampion || range.low == match::levels(rank - 1).high + 1)),
              "Each rank up to Champion follows on from the one before.");
        bool low = false, high = false;
        for (unsigned roll = 0; roll < 30; ++roll) {
            const int level = match::levelFor(rank, roll);
            check(level >= range.low && level <= range.high, "A bot stays within its rank.");
            low |= level == range.low; high |= level == range.high;
        }
        check(low && high, "The whole rank is used.");
    }
    check(match::rangeText(2) == "Gold I to Gold III" && match::rangeText(match::topRank) == "Supersonic Legend", "The range is shown.");
    if (!failures) std::cout << "team bot tests passed\n";
    return failures ? 1 : 0;
}
