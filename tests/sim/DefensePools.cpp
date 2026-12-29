// Checks the pools in src/DefenseTakes.h the way Ascend plays them. Not part of ctest.
//
//   defense_pools <arena.cmf> <megabyte.bin>
//
// On both sides and moved around at random: does the shot score with nobody home, can it be saved, and
// how well does repeating one memorized save work? The defender is the practice bot. A save shows that
// one exists. It says nothing about how hard it feels.

#include "DefenseSim.h"

#include "DefenseTakes.h"
#include "DefenseSpecials.h"

#include <mutex>

using namespace defense_sim;

// Live plays use only the opening states. Check both sides against an empty net
// and a defender who waits 200 ms before moving.
static bot::Model immortal;
static bool liveTrial(const rec::Play& p, bool mirrored, bool defend, unsigned seed, bool follow = false)
{
    Borrowed pitch;
    auto& arena = *pitch->field.arena;
    for (auto* pad : arena.GetBoostPads()) pad->SetState({});
    auto *a = pitch->attacker, *d = pitch->player;
    RocketSim::CarState start{};
    const float time = follow ? p.clip->duration : 0.f;
    pose(start, p.poseAt(time, false, mirrored).motion);
    start.boost = 100; start.isOnGround = start.pos.z < 30;
    a->SetState(start);
    pose(start, rec::carPoseAt(&p.clip->defenderStart, 1, 0, false, mirrored).motion);
    start.isOnGround = true; start.boost = p.clip->defenderBoost;
    if (!defend) start.pos = {0, 5400, 17};
    d->SetState(start);
    arena.ball->SetState(ballState(p.ball, time, mirrored));
    Driver defender(seed, .4f), advanced(seed, 0);
    bot::NeuralBot attacker(immortal, rec::followUpRank(p.clip->tier), seed, bot::MirrorMode::CanonicalOpening);
    bool touched = false, attacked = follow;
    for (int t = 0; t < 1440; ++t) {
        const auto own = a->GetState(), other = d->GetState();
        const auto b = arena.ball->GetState();
        if (p.clip->tier == 2) a->controls = advanced.step(t, bot::Team::Orange, own, seen(other), other.hasJumped, b);
        else {
            const auto c = attacker.stepAtFrame(t, [&] {
                bot::Observation obs{};
                obs.team = bot::Team::Orange;
                obs.ball = {world(b.pos), world(b.vel), world(b.angVel)};
                obs.own = seen(own); obs.opponent = seen(other); obs.pads.fill(1);
                return obs;
            });
            auto& u = a->controls;
            u.throttle = c.throttle; u.steer = c.steer; u.pitch = c.pitch; u.yaw = c.yaw;
            u.roll = c.roll; u.jump = c.jump; u.boost = c.boost; u.handbrake = c.handbrake;
        }
        if (defend && t >= 24) d->controls = defender.step(t, bot::Team::Blue, other, seen(own), own.hasJumped, b);
        arena.Step(1);
        attacked |= hitNow(arena, a);
        if (arena.IsBallScored()) return defend ? !conceded(arena) && touched : attacked && conceded(arena);
        touched |= hitNow(arena, d);
        if (defend && touched && arena.ball->GetState().pos.y > 0) return true;
    }
    return defend && touched;
}

static int screenLive(const char* weights)
{
    immortal.load(weights);
    if (!immortal.ready()) return 3;
    std::vector<rec::Play> plays;
    for (int i = 0; i < rec::scenarios.size(); ++i)
        for (int n = 0; n < rec::takeCount(i); ++n) plays.push_back(rec::buildPlay(rec::takeAt(i,n), n, {}));
    parallel(static_cast<int>(plays.size()), [&](int i) {
        const auto& p = plays[i];
        int goals[2]{}, saves[2]{}, finishes[2]{};
        for (int m : {0, 1}) for (unsigned seed : {1u, 2u, 3u}) {
            goals[m] += liveTrial(p, m, false, seed);
            saves[m] += liveTrial(p, m, true, seed);
            finishes[m] += liveTrial(p, m, false, seed, true);
        }
        std::printf("%s %d %d %d %d %d %d\n", p.clip->id, goals[0], goals[1], saves[0], saves[1], finishes[0], finishes[1]);
    });
    return 0;
}

#include "DefensePossession.inl"

int main(int argc, char** argv)
{
    if (argc < 3) { std::puts("defense_pools <arena.cmf> <megabyte.bin>"); return 1; }
    sim::initialize(argv[1]);
    if (!model.load(argv[2])) { std::puts("No bot weights"); return 2; }
    if ((argc == 6 || argc == 7) && std::string_view(argv[4]) == "--possessions") {
        immortal.load(argv[3]);
        if (!immortal.ready()) return 3;
        if (!rankedModel.load(argv[5])) return 3;
        if (argc == 7 && std::string_view(argv[6]) == "--verify") return verifyRotation();
        return screenPossessions(argc == 7 && std::string_view(argv[6]) == "--specials");
    }
    if (argc == 5 && std::string_view(argv[4]) == "--specials") {
        immortal.load(argv[3]);
        if (!immortal.ready()) return 3;
        int bad = 0;
        for (const auto& clip : rec::specials) {
            const auto play = rec::buildPlay(clip, 0, {});
            for (bool mirrored : {false, true}) {
                int goals = 0, saves = 0;
                for (unsigned seed : {1u, 2u, 3u}) {
                    goals += liveTrial(play, mirrored, false, seed, true);
                    saves += attempt(play, mirrored, true, seed).saved();
                }
                std::printf("%s %s finishes %d/3 defenses %d/3\n", clip.id, mirrored ? "mirror" : "original", goals, saves);
                bad += goals != 3 || !saves;
            }
        }
        return bad ? 4 : 0;
    }
    if (argc == 4) return screenLive(argv[3]);
    int bad = 0, plays = 0;
    struct Total { std::atomic<int> learned{0}, again{0}, varied{0}, reacting{0}, reacted{0}, reps{0}, saves{0}, early{0}; } total;
    for (int i = 0; i < static_cast<int>(rec::scenarios.size()); ++i) {
        const int count = rec::takeCount(i);
        std::printf("%s, %d takes\n", rec::scenarios[i].id, count);
        const auto moved = [&](int take, unsigned seed) {
            std::mt19937 rng(seed);
            return rec::choosePlay(i, take, true, rng);
        };
        for (int n = 0; n < count; ++n) for (const bool mirrored : {false, true}) {
            constexpr int shifts = 25, tries = 24;
            const auto& clip = rec::takeAt(i, n);
            const bool feeds = clip.slotRead; // These feeds go to the slot for the next touch.
            std::atomic<int> scored{0}, saves{0}, early{0};
            parallel(shifts, [&](int s) { scored += fly(ballState(moved(n, 900u + s).ball, clip.duration, mirrored), false).good; });
            parallel(tries, [&](int s) {
                const auto a = attempt(moved(n, 500u + s), mirrored, true, 300u + s);
                saves += a.saved();
                early += a.commit;
            });
            total.reps += tries; total.saves += saves; total.early += early;
            const bool fail = (!feeds && scored < shifts) || saves == 0;
            ++plays;
            bad += fail;
            const auto room = rec::roomAt(i, n);
            std::printf("  %d %s %s room %3.0f %3.0f  scores alone %2d/%d  bot saves %2d/%d, read as early %2d%s\n", n, clip.id,
                mirrored ? "mirrored" : "        ", room.x, room.y, scored.load(), shifts, saves.load(), tries, early.load(), fail ? "  <-- FAIL" : "");
        }
        // Memorize a save against the first recording, then repeat its exact inputs.
        std::vector<std::vector<RocketSim::CarControls>> learned;
        std::mutex lock;
        const auto original = rec::buildPlay(rec::scenarios[i], 0, {});
        parallel(60, [&](int s) {
            auto a = attempt(original, false, false, 4000u + s);
            if (a.saved()) { std::lock_guard guard(lock); learned.push_back(std::move(a.inputs)); }
        });
        std::atomic<int> again{0}, varied{0}, reacting{0}, reacted{0};
        parallel(static_cast<int>(learned.size()), [&](int s) {
            // The same start as before, so only the attack differs.
            again += attempt(original, false, false, 9000u + s, &learned[s]).saved();
            const auto p = moved(s % count, 7000u + s);
            varied += attempt(p, false, false, 9000u + s, &learned[s]).saved();
            const auto a = attempt(p, false, true, 9000u + s, &learned[s]);
            reacting += a.saved();
            reacted += a.commit;
        });
        std::printf("  memorized save: %zu learned, works again %d, against the pool %d, with a reacting attacker %d (reacted %d)\n",
            learned.size(), again.load(), varied.load(), reacting.load(), reacted.load());
        if (std::string_view(rec::scenarios[i].situation) == "air_dribble") {
            // Floating where the ball will be half a second before the strike.
            std::array<std::atomic<int>, 2> stopped{}, beaten{};
            std::atomic<int> noticed{0};
            const int reps = 24 * count;
            parallel(reps, [&](int s) {
                const auto p = moved(s % count, 8000u + s);
                for (const bool reacts : {false, true}) {
                    const auto a = attempt(p, s / count % 2, reacts, 8500u + s, nullptr, p.clip->eventTime - .5f);
                    stopped[reacts] += a.touched;
                    beaten[reacts] += a.conceded;
                    noticed += a.commit;
                }
            });
            std::printf("  floating in the path, %d times: reaches the ball %d on rails, %d with a reacting attacker (noticed %d). Goals %d and %d\n",
                reps, stopped[0].load(), stopped[1].load(), noticed.load(), beaten[0].load(), beaten[1].load());
        }
        std::fflush(stdout);
        total.learned += static_cast<int>(learned.size()); total.again += again; total.varied += varied;
        total.reacting += reacting; total.reacted += reacted;
    }
    std::printf("\n%d plays checked, %d failed\n"
                "Memorized saves: %d learned. Repeated against the same recording %d, the pool %d, plus a reacting attacker %d (reacted %d)\n"
                "Bot defender: %d of %d saved, read as early %d\n", plays, bad, total.learned.load(), total.again.load(), total.varied.load(),
                total.reacting.load(), total.reacted.load(), total.saves.load(), total.reps.load(), total.early.load());
    return bad ? 4 : 0;
}
