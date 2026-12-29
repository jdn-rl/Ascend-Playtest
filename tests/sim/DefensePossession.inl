#include <atomic>
#include "TeamBots.h"
#include "DefenseReach.h"

static mega::Model rankedModel;
// Run with DefensePools <mesh> <megabyte> <immortal> --possessions <kilobyte>.
// The defender sees the full approach. A live takeover must earn its own
// attacking touch after release. A focused shot must finish without a bot rescue.
static bool possession(const rec::Play& p, int tier, bool mirror, int release, bool defend,
                       unsigned seed, unsigned policySeed, float& first, float& goal, bool coast = false, bool* scored = nullptr)
{
    Borrowed pitch;
    auto& arena = *pitch->field.arena;
    for (auto* pad : arena.GetBoostPads()) pad->SetState({});
    auto *a = pitch->attacker, *d = pitch->player;
    RocketSim::CarState start{};
    pose(start, rec::carPoseAt(&p.defenderStart, 1, 0, false, mirror).motion);
    start.isOnGround = true;
    start.boost = p.clip->defenderBoost;
    if (!defend && !coast) { start.pos = {0, 5400, 17}; start.vel = {}; }
    d->SetState(start);
    Driver defender(seed, .45f);
    training::team_bots::Driver match;
    match.reset(policySeed);
    const std::array<const mega::Model*, 2> models{&rankedModel, &model};
    bot::NeuralBot attacker(immortal, rec::followUpRank(tier), policySeed, bot::MirrorMode::CanonicalOpening);
    bool touched = false, attacked = release == 0;
    int active = 0;
    for (int t = 0; t < 120 * 16; ++t) {
        const float time = t * dt;
        const bool recorded = !touched && (release ? t <= release : t <= static_cast<int>(std::ceil(p.duration * 120.f)));
        if (recorded) {
            const float at = std::min(time, p.duration);
            arena.ball->SetState(ballState(p.ball, at, mirror));
            RocketSim::CarState s{};
            pose(s, p.poseAt(at, false, mirror).motion);
            s.boost = 100; s.isOnGround = s.pos.z < 30;
            a->SetState(s);
        }
        const auto own = a->GetState(), other = d->GetState();
        const auto b = arena.ball->GetState();
        if (!recorded || (release && t == release)) {
            if (tier > 0) {
                namespace tb = training::team_bots;
                tb::World w;
                w.ball = {world(b.pos), world(b.vel), world(b.angVel)};
                w.pads.fill(1.f);
                for (const auto* car : {&own, &other}) {
                    tb::World::Player player;
                    player.car = seen(*car);
                    player.hasJumped = car->hasJumped;
                    player.team = car == &own ? tb::Team::Orange : tb::Team::Blue;
                    w.cars.push_back(player);
                }
                const auto c = match.step(active, w, 0, rec::followUpLevel(tier), 1, false, models);
                auto& u = a->controls;
                u.throttle = c.throttle; u.steer = c.steer; u.pitch = c.pitch; u.yaw = c.yaw;
                u.roll = c.roll; u.jump = c.jump; u.boost = c.boost; u.handbrake = c.handbrake;
            } else {
                const auto c = attacker.stepAtFrame(active, [&] {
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
            ++active;
        }
        if (defend && t >= 24) d->controls = defender.step(t, bot::Team::Blue, other, seen(own), own.hasJumped, b);
        arena.Step(1);
        if (t >= release && hitNow(arena, a)) attacked = true;
        if (coast && (hitNow(arena, d) || d->GetState().carContact.cooldownTimer > 0.f)) return true;
        if (hitNow(arena, d) && !touched) { touched = true; first = time; }
        if (arena.IsBallScored()) {
            goal = time;
            if (scored) *scored = conceded(arena);
            return defend ? !conceded(arena) && touched : attacked && conceded(arena);
        }
        if (touched && arena.ball->GetState().pos.y > 0 && arena.ball->GetState().vel.y > 0) return true;
        if (!defend && time > (release ? release * dt + 6.f : p.duration + 4.f)) return false;
        if (touched && time > first + 4.f) return true;
    }
    return defend && touched;
}

static void screenClip(const rec::Opening& e)
{
    auto p = rec::buildPlay(rec::openingClip(e), e.take, {});
    const int tier = e.tier >= 0 ? e.tier : p.clip->tier;
    const bool fair = rec::preparePossession(p, tier);
    const float room = rec::openingSpace(p, p.defenderStart.pos);
    if (!fair) { std::printf("%s no-space\n", e.id); return; }
    auto check = [&](int release, unsigned policySeed) {
        int goals = 0, saves[2]{}, passive = 0, concededCount = 0;
        float first = 20.f, slow = 0.f;
        for (int m : {0,1}) {
            float at = 20.f, goal = 0.f;
            if (possession(p, tier, m, release, false, 1, policySeed, at, goal)
                && (release || fly(ballState(p.ball, p.duration, m), false).good)) ++goals;
            slow = std::max(slow, goal);
        }
        if (goals == 2) for (int m : {0,1}) {
            float at = 20.f, goal = 0.f;
            passive += possession(p, tier, m, release, false, 1, policySeed, at, goal, true);
        }
        if (goals == 2) for (int m : {0,1}) for (unsigned seed = 1; seed <= (e.special && !release ? 9u : 3u); ++seed) {
            float at = 20.f, goal = 0.f;
            bool scored = false;
            saves[m] += possession(p, tier, m, release, true, seed, policySeed, at, goal, false, &scored);
            concededCount += scored;
            first = std::min(at, first);
        }
        std::printf("%s %d %d %d %d %.2f %.2f %.0f %d %u %d\n", e.id, release, goals, saves[0], saves[1], first, slow, room, passive, policySeed, concededCount);
        std::fflush(stdout);
    };
    check(0, 2654435761u);
    for (int tick = 138, last = 0; tick * dt < p.eventTime - .40f; tick += 6) {
        const auto a = p.poseAt(tick * dt, false, false).motion.position;
        const auto b = rec::ballAt(p.ball, tick * dt);
        if (tick - last < 30 || (vec(a) - vec(b)).Length() > 740.f || a.z > 120.f) continue;
        check(tick, 2654435761u);
        if (tier != 1) {
            check(tick, 2u);
            check(tick, 13579u);
        }
        last = tick;
    }
}

static int screenPossessions(bool specialsOnly)
{
    std::vector<rec::Opening> candidates;
    if (!specialsOnly) for (int scenario = 0; scenario < rec::scenarios.size(); ++scenario) {
        for (int take = 0; take < rec::takeCount(scenario); ++take) {
            const auto& clip = rec::takeAt(scenario, take);
            candidates.push_back({scenario, take, clip.id, true, true});
        }
    }
    for (const auto& clip : rec::specials)
        candidates.push_back({0, 0, clip.id, true, true, &clip, clip.tier});
    parallel(static_cast<int>(candidates.size()), [&](int i) { screenClip(candidates[i]); });
    return 0;
}

// Recheck only the shipped windows, with independent defender seeds and real
// contacts. Count concessions separately from a keeper failing to make a save.
static int verifyRotation()
{
    std::atomic<int> failures{0};
    parallel(static_cast<int>(std::size(rec::rotation)), [&](int i) {
        const auto& e = rec::rotation[i];
        auto p = rec::buildPlay(rec::openingClip(e), e.take, {});
        if (!rec::preparePossession(p, e.tier)) { ++failures; return; }
        auto verify = [&](int release, unsigned policySeed) {
            int empty = 0, coast = 0, contacts = 0, goals = 0;
            for (bool mirror : {false, true}) {
                float at = 20.f, goal = 0.f;
                bool scored = false;
                if (possession(p, e.tier, mirror, release, false, 1, policySeed, at, goal, false, &scored)
                    && scored && (release || fly(ballState(p.ball, p.duration, mirror), false).good)) ++empty;
                scored = false;
                if (possession(p, e.tier, mirror, release, false, 1, policySeed, at, goal, true, &scored)) {
                    if (scored) ++coast;
                    else ++contacts;
                }
                for (unsigned seed = 11; seed <= 13; ++seed) {
                    scored = false;
                    possession(p, e.tier, mirror, release, true, seed, policySeed, at, goal, false, &scored);
                    goals += scored;
                }
            }
            if (empty < 2 || coast + contacts < 2) ++failures;
            std::printf("%s %d %d %d %d %d %d\n", e.id, e.tier, release, empty, coast, contacts, goals);
        };
        if (e.focused) verify(0, 2654435761u);
        if (e.live) {
            verify(e.pressureTick, e.pressureSeed);
            if (e.patientTick != e.pressureTick) verify(e.patientTick, e.patientSeed);
        }
    });
    return failures ? 1 : 0;
}
