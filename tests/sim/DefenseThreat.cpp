// How dangerous Defense's attacks are, played as Ascend plays them against a defender of a given strength. Not part of ctest.
//
//   defense_threat <arena.cmf> <kilobyte.bin> <megabyte.bin> <immortal-v1.bin> <defender level> <tries> <attackers>
//
// An attacker is its level (0 is Immortal, 1 to 23 as in TeamBots.h) then, after colons, how many seconds before
// the recorded strike it leaves the recording (-1 for as Ascend does) and how early it notices a challenge.
//
// Prints one row for each opening and side with how often it scores, then totals for each tier.
// The defender is a match bot (TeamBots.h) that starts 200 ms late. It is not a measured human rank.

#include "DefenseSim.h"

#include "DefenseReach.h"
#include "TeamBots.h"

using namespace defense_sim;
namespace tb = training::team_bots;

namespace {
mega::Model ranked;
bot::Model immortal;

enum class Attacker { immortal, ranked, strongest };

RocketSim::CarControls controls(const bot::Action& a)
{
    RocketSim::CarControls c;
    c.throttle = a.throttle; c.steer = a.steer; c.pitch = a.pitch; c.yaw = a.yaw; c.roll = a.roll;
    c.jump = a.jump; c.boost = a.boost; c.handbrake = a.handbrake;
    return c;
}

tb::World worldOf(const RocketSim::CarState& defender, const RocketSim::CarState& attacker, const RocketSim::BallState& b)
{
    tb::World w;
    w.ball = {world(b.pos), world(b.vel), world(b.angVel)};
    w.pads.fill(1.f);
    for (const auto* s : {&defender, &attacker}) {
        tb::World::Player p;
        p.car = seen(*s); p.hasJumped = s->hasJumped;
        p.team = s == &defender ? tb::Team::Blue : tb::Team::Orange;
        w.cars.push_back(p);
    }
    return w;
}

struct Result { bool scored = false, untouched = false; };

// `live` skips the recording: the bot attacks from the opening, as in Live 1v1.
Result attack(const rec::Play& p, bool mirrored, bool live, int tier, Attacker who, int attackLevel, int defendLevel, unsigned seed, float lead, float within)
{
    const auto& sc = *p.clip;
    Borrowed pitch;
    auto& arena = *pitch->field.arena;
    auto *attacker = pitch->attacker, *player = pitch->player;
    auto start = player->GetState();
    pose(start, rec::carPoseAt(&p.defenderStart, 1, 0.f, false, mirrored).motion);
    start.boost = static_cast<float>(sc.defenderBoost); start.isOnGround = true;
    player->SetState(start);
    pose(start, p.poseAt(0.f, false, mirrored).motion);
    start.boost = 100.f; start.isOnGround = start.pos.z < 30.f;
    attacker->SetState(start);
    arena.ball->SetState(ballState(p.ball, 0.f, mirrored));
    tb::Driver defender, bots;
    defender.reset(seed * 2654435761u + 7u); bots.reset(seed * 2654435761u + 77u, 1);
    bot::NeuralBot old(immortal, rec::followUpRank(tier), seed, bot::MirrorMode::CanonicalOpening);
    const std::array<const mega::Model*, 2> models{&ranked, &model};
    const int level = who == Attacker::strongest ? tb::skillLevels : attackLevel;
    Result result;
    bool touched = false, boosted = false;
    const auto ballPath = [&](float t) { auto at = rec::ballAt(p.ball, t); if (mirrored) at.x = -at.x; return at; };
    bool free = live;
    float freeAt = live ? 0.f : -1.f;
    for (int t = 0; t < 120 * 14; ++t) {
        const float now = t * dt;
        if (!free && now < p.duration) arena.ball->SetState(ballState(p.ball, now, mirrored));
        const auto own = player->GetState(), foe = attacker->GetState();
        if (!free && now < p.duration
            && rec::commitsEarly(pos(own.pos), pos(own.vel), !own.isOnGround, pos(foe.pos), now, p.eventTime, ballPath, within)) free = true;
        if (!free && (lead >= 0.f ? now >= p.eventTime - lead : rec::finishesHimself(p, now))) free = true;
        const auto w = worldOf(own, foe, arena.ball->GetState());
        if (!free && now <= p.trackEnd()) {
            auto s = foe;
            pose(s, p.poseAt(now, false, mirrored).motion);
            s.boost = 100.f;
            attacker->SetState(s);
            attacker->controls = {};
        } else {
            if (freeAt < 0.f) freeAt = now;
            if (!boosted) { auto s = foe; s.boost = 100.f; attacker->SetState(s); boosted = true; }
            if (who == Attacker::immortal) {
                bot::Observation obs{};
                obs.team = bot::Team::Orange; obs.ball = w.ball; obs.own = w.cars[1].car; obs.opponent = w.cars[0].car; obs.pads.fill(1.f);
                attacker->controls = controls(old.stepAtFrame(t, [&] { return obs; }));
            } else attacker->controls = controls(bots.step(t, w, 1, level, 1, false, models));
        }
        player->controls = t < 24 ? RocketSim::CarControls{} : controls(defender.step(t, w, 0, defendLevel, 1, false, models));
        arena.Step(1);
        if (hitNow(arena, player)) touched = free = true;
        if (conceded(arena)) { result.scored = true; result.untouched = !touched; break; }
        if (arena.IsBallScored()) break;
        // Cleared past midfield after a touch, as Defense counts a save.
        if (touched && arena.ball->GetState().pos.y > 0.f) break;
    }
    return result;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 8) { std::puts("defense_threat <arena.cmf> <kilobyte.bin> <megabyte.bin> <immortal-v1.bin> <defender level> <tries> <attackers>"); return 1; }
    sim::initialize(argv[1]);
    if (!ranked.load(argv[2]) || !model.load(argv[3])) { std::puts("No weights"); return 2; }
    immortal.load(argv[4]);
    if (!immortal.ready()) { std::puts("No Immortal weights"); return 2; }
    const int defendLevel = std::atoi(argv[5]), tries = std::atoi(argv[6]), ways = argc - 7;
    struct Way { int level; float lead = -1.f, within = 0.f; };
    std::vector<Way> attackers;
    for (int i = 7; i < argc; ++i) {
        Way way;
        std::sscanf(argv[i], "%d:%f:%f", &way.level, &way.lead, &way.within);
        attackers.push_back(way);
    }
    for (int tier = 0; tier < 3; ++tier)
        for (const bool live : {false, true}) {
            const auto pool = rec::fairOpenings(tier, live, 0);
            std::vector<int> totals(ways);
            for (const auto& opening : pool) {
                rec::Play play;
                rec::openingPlay(play, opening, tier, live);
                std::vector<std::atomic<int>> scored(ways);
                parallel(tries * 2 * ways, [&](int i) {
                    const auto& way = attackers[i % ways];
                    const int n = i / ways;
                    const auto who = way.level < 1 ? Attacker::immortal : way.level > 22 ? Attacker::strongest : Attacker::ranked;
                    scored[i % ways] += attack(play, n % 2, live, tier, who, way.level, defendLevel, 100u + n, way.lead, way.within > 0.f ? way.within : rec::noticeWithin(tier)).scored;
                });
                std::printf("%d %s %-34s", tier, live ? "live    " : "recorded", opening.id);
                for (int k = 0; k < ways; ++k) { std::printf(" %3.0f%%", 50. * scored[k] / tries); totals[k] += scored[k]; }
                std::puts("");
            }
            std::printf("TIER %d %s, %zu openings against level %d:", tier, live ? "live" : "recorded", pool.size(), defendLevel);
            for (int k = 0; k < ways; ++k) std::printf(" %s %.0f%%", argv[7 + k], 50. * totals[k] / tries / pool.size());
            std::puts("");
            std::fflush(stdout);
        }
}
