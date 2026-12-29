// Finds how far each training-pack shot can vary before it stops being the same shot.
// Uses the plugin's own applyShotVariation, so what is checked here is what is played.
//
//   variation_screen <arena.cmf> <assets folder> <out ShotVariationData.h> <out csv>
//   variation_screen <arena.cmf> <assets folder> --verify      checks the table it was built with
//   variation_screen <arena.cmf> <assets folder> --additions <out csv>
//   variation_screen <arena.cmf> <assets folder> --verify-additions
//   variation_screen <arena.cmf> --freestyle <out FreestyleVariationData.h> <out csv>
//
// A varied shot has to keep, on both sides of the field:
//   - the same floor, wall, ceiling and backboard contacts, in order, at about the same time and place
//   - the same unattended result (a feed never starts scoring by itself)
//   - an intercept about as early, as high and as far around from the car's nose as the original
//   - a first touch by the same simple driver, whenever that driver reaches the original
// The driver is only a reachability check. It says nothing about how hard a shot feels.

#include "FreestyleSetups.h"
#include "SimArena.h"
#include "Training.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <numbers>
#include <random>
#include <string>
#include <thread>

using training::Exercise;
using training::PackShot;
using training::Position;
using training::ShotEnvelope;
using training::ShotSetup;

namespace {

constexpr int step = 4, horizon = 560;
constexpr float pi = std::numbers::pi_v<float>;

enum class Touch { floor, side, board, endWall, ceiling, corner, curve };
struct Event { Touch kind; int tick; Position at; };
struct Path { std::vector<RocketSim::BallState> points; std::vector<Event> events; int goal = 0; };
struct Hit { int tick = 0; float z = 0.f; };
struct Result {
    Path path;
    std::vector<Hit> hits;      // First touches the driver managed.
    int meet = 0;               // Tick of the intercept the rest is compared at.
    float meetAngle = 0.f, meetDistance = 0.f, meetHeight = 0.f;
    bool board = false;
};

struct Lab {
    sim::Field open, played;
    RocketSim::Car* car = played.arena->AddCar(RocketSim::Team::BLUE);
};

PackShot grounded(Exercise exercise, PackShot shot)
{
    const bool flat = std::abs(shot.car.x) < 3850 && std::abs(shot.car.y) < 4900;
    const bool inside = exercise == Exercise::aerialShots && std::abs(shot.car.x) < 750 && std::abs(shot.car.y) < 5600;
    if (exercise != Exercise::doubleTaps && shot.car.z < 55 && !shot.pitch && !shot.roll && (flat || inside)) shot.car.z = 17.f;
    return shot;
}

float yawOf(const PackShot& shot) { return static_cast<float>(shot.yaw) * 2.f * pi / 65536.f; }
float wrap(float a) { return std::remainder(a, 2.f * pi); }

RocketSim::BallState ballOf(const PackShot& shot)
{
    RocketSim::BallState b;
    b.pos = {shot.ball.x, shot.ball.y, shot.ball.z};
    b.vel = {shot.velocity.x, shot.velocity.y, shot.velocity.z};
    return b;
}

RocketSim::CarState carOf(const PackShot& shot, float boost)
{
    RocketSim::CarState c;
    c.pos = {shot.car.x, shot.car.y, shot.car.z};
    const float yaw = yawOf(shot), unit = 2.f * pi / 65536.f;
    c.vel = {shot.carSpeed * std::cos(yaw), shot.carSpeed * std::sin(yaw), 0.f};
    c.rotMat = RocketSim::Angle{yaw, shot.pitch * unit, shot.roll * unit}.ToRotMat();
    c.isOnGround = shot.car.z <= 30.f && !shot.pitch && !shot.roll;
    c.boost = boost;
    return c;
}

Path fly(Lab& lab, const PackShot& shot)
{
    Path path;
    auto& arena = *lab.open.arena;
    arena.ball->SetState(ballOf(shot));
    auto last = arena.ball->GetState();
    path.points.push_back(last);
    for (int tick = step; tick <= horizon; tick += step) {
        arena.Step(step);
        const auto now = arena.ball->GetState();
        const RocketSim::Vec push{now.vel.x - last.vel.x, now.vel.y - last.vel.y, now.vel.z - last.vel.z + 650.f * step / 120.f};
        const float size = push.Length();
        if (size > 130.f) {
            const auto p = now.pos;
            const float ax = std::abs(p.x), ay = std::abs(p.y);
            const bool up = push.z > .8f * size;
            Touch kind = up && p.z < 150.f ? Touch::floor
                : p.z > 1850.f && push.z < -.5f * size ? Touch::ceiling
                : ax + ay > 7900.f && ax < 4000.f && ay < 5000.f ? Touch::corner
                : ax > 3650.f && p.z > 330.f ? Touch::side
                : ay > 4700.f && p.z > 600.f ? Touch::board
                : ay > 4700.f && ax > 850.f && p.z > 330.f ? Touch::endWall : Touch::curve;
            if (path.events.empty() || path.events.back().kind != kind || tick - path.events.back().tick > 20)
                path.events.push_back({kind, tick, {p.x, p.y, p.z}});
        }
        if (!path.goal && std::abs(now.pos.y) > 5120.f + 91.f && std::abs(now.pos.x) < 893.f && now.pos.z < 642.f) path.goal = tick;
        path.points.push_back(now);
        last = now;
    }
    return path;
}

RocketSim::Vec ballAt(const Path& path, int tick)
{
    return path.points[std::clamp<std::size_t>(static_cast<std::size_t>(std::max(0, tick) / step), 0, path.points.size() - 1)].pos;
}

// One attempt by a plain driver: chase the predicted ball, jump when it is near enough, boost when lined up.
std::optional<Hit> drive(Lab& lab, Exercise exercise, const PackShot& shot, const Path& path, float lead, float takeoff, int from, bool wantAir)
{
    auto& arena = *lab.played.arena;
    auto* car = lab.car;
    arena.ball->SetState(ballOf(shot));
    auto start = carOf(shot, 100.f);
    start.ballHitInfo = {};
    car->SetState(start);
    car->controls = {};
    int jump = -200;
    for (int tick = 0; tick < horizon - 40; tick += step) {
        const auto c = car->GetState();
        const auto b = arena.ball->GetState();
        if (c.ballHitInfo.isValid) {
            if (tick < from || (wantAir && c.isOnGround)) return {};
            return Hit{tick, b.pos.z};
        }
        const float away = std::hypot(b.pos.x - c.pos.x, b.pos.y - c.pos.y);
        const float ahead = std::clamp(away / 1850.f, .04f, lead);
        const auto target = ballAt(path, std::max(from + 8, tick + static_cast<int>(ahead * 120.f)));
        const float dx = target.x - c.pos.x, dy = target.y - c.pos.y, flat = std::hypot(dx, dy);
        const auto angle = RocketSim::Angle::FromRotMat(c.rotMat);
        const float error = wrap(std::atan2(dy, dx) - angle.yaw);
        const float climb = std::atan2(target.z - c.pos.z - 25.f, std::max(60.f, flat));
        const float low = exercise == Exercise::striker ? 155.f : 134.f;
        if (tick - jump > 82 && c.isOnGround && std::abs(error) < .72f && target.z > low
            && flat < std::clamp(takeoff * target.z, 205.f, 1000.f)) jump = tick;
        const int age = tick - jump;
        auto& u = car->controls;
        u = {};
        u.throttle = 1.f;
        u.steer = std::clamp(3.3f * error, -1.f, 1.f);
        u.yaw = std::clamp(3.f * error - .28f * c.angVel.z, -1.f, 1.f);
        u.pitch = std::clamp(3.1f * (angle.pitch - climb), -1.f, 1.f);
        u.roll = std::clamp(-2.2f * angle.roll, -1.f, 1.f);
        u.jump = (age >= 0 && age < 18) || age == 28;
        u.boost = std::abs(error) < .52f && (c.isOnGround ? flat > 450.f : std::abs(angle.pitch - climb) < .51f && (flat > 75.f || target.z > c.pos.z + 90.f));
        u.handbrake = c.isOnGround && std::abs(error) > 1.15f;
        if (age == 28) u.yaw = u.roll = u.pitch = 0.f;
        arena.Step(step);
    }
    return {};
}

// When a car could first be where the ball is, ignoring turning.
int earliestMeet(const PackShot& shot, const Path& path)
{
    for (int tick = 24; tick < horizon; tick += step) {
        const auto p = ballAt(path, tick);
        const float t = tick / 120.f, ramp = std::min(t, 1.25f);
        const float reach = shot.carSpeed * t * .8f + 700.f * ramp * ramp + 1900.f * std::max(0.f, t - 1.25f) + 120.f;
        const float climb = 120.f + 620.f * t;
        if (std::hypot(p.x - shot.car.x, p.y - shot.car.y) <= reach && p.z - shot.car.z <= climb) return tick;
    }
    return horizon;
}

Result examine(Lab& lab, Exercise exercise, const PackShot& shot, const Result* original)
{
    Result r;
    r.path = fly(lab, shot);
    const auto board = std::ranges::find_if(r.path.events, [](const Event& e) { return e.kind == Touch::board && e.at.y > 0.f; });
    r.board = exercise == Exercise::doubleTaps && board != r.path.events.end() && board->tick < 400;
    const int from = r.board ? board->tick : 0;
    constexpr std::array<std::pair<float, float>, 5> styles{{{.43f, 1.45f}, {.68f, 1.80f}, {.29f, 1.18f}, {.55f, 2.4f}, {.35f, 3.0f}}};
    if (!original || !original->hits.empty())
        for (const auto [lead, takeoff] : styles)
            if (const auto hit = drive(lab, exercise, shot, r.path, lead, takeoff, from, r.board)) r.hits.push_back(*hit);
    r.meet = std::max(from + 12, earliestMeet(shot, r.path));
    // The same moment is compared, so an earlier intercept cannot hide a feed that moved.
    const auto p = ballAt(r.path, original ? original->meet : r.meet);
    r.meetAngle = wrap(std::atan2(p.y - shot.car.y, p.x - shot.car.x) - yawOf(shot));
    r.meetDistance = std::hypot(p.x - shot.car.x, p.y - shot.car.y);
    r.meetHeight = p.z;
    return r;
}

const char* compare(const PackShot& was, const PackShot& now, const Result& a, const Result& b)
{
    const auto clear = [](const PackShot& s) { return std::hypot(std::hypot(s.car.x - s.ball.x, s.car.y - s.ball.y), s.car.z - s.ball.z); };
    if (clear(now) < std::min(clear(was), 190.f) - 1.f) return "starts_in_ball";
    const bool floor = was.car.z < 55.f && !was.pitch && !was.roll;
    if (floor && std::abs(now.car.y) < 5050.f && std::abs(was.car.x) < 3800.f
        && (std::abs(now.car.x) > 3800.f || (std::abs(now.car.y) > 4850.f && std::abs(was.car.y) <= 4850.f)
            || std::abs(now.car.x) + std::abs(now.car.y) > std::max(7650.f, std::abs(was.car.x) + std::abs(was.car.y)))) return "car_in_wall";
    if (std::abs(now.ball.x) > std::max(3990.f, std::abs(was.ball.x))) return "ball_in_wall";
    if (!a.path.goal != !b.path.goal) return "scores_by_itself";
    if (a.board != b.board) return "backboard_feed";
    const int window = std::min(horizon, a.meet + 100);
    const auto inside = [&](const Event& e, int margin) { return e.tick <= window + margin; };
    std::size_t i = 0;
    for (; i < a.path.events.size() && inside(a.path.events[i], 0); ++i) {
        if (i >= b.path.events.size()) return "lost_bounce";
        const auto &x = a.path.events[i], &y = b.path.events[i];
        if (x.kind != y.kind) return "other_surface";
        if (std::abs(x.tick - y.tick) > 26) return "bounce_time";
        const float travel = std::hypot(x.at.x - y.at.x, x.at.y - y.at.y);
        if (travel > 520.f || std::abs(x.at.z - y.at.z) > 190.f) return "bounce_place";
    }
    if (i < b.path.events.size() && inside(b.path.events[i], -26)) return "extra_bounce";
    if (std::abs(a.meet - b.meet) > 34) return "meet_time";
    if (std::abs(a.meetHeight - b.meetHeight) > 170.f) return "meet_height";
    if (std::abs(a.meetDistance - b.meetDistance) > 200.f + .12f * a.meetDistance) return "meet_distance";
    if (a.meetDistance > 350.f && std::abs(wrap(a.meetAngle - b.meetAngle)) > .21f) return "meet_angle";
    if (!a.hits.empty()) {
        const bool same = std::ranges::any_of(b.hits, [&](const Hit& h) {
            return std::ranges::any_of(a.hits, [&](const Hit& k) { return std::abs(h.tick - k.tick) <= 54 && std::abs(h.z - k.z) <= 240.f; });
        });
        if (!same) return "driver_missed";
    }
    return nullptr;
}

// The wider rolls of normal play are meant to look different, so only what breaks a shot is refused:
// starting in a wall or the ball, a feed that scores by itself, or one that no longer reaches a surface it used.
const char* broken(const PackShot& was, const PackShot& now, const Path& a, const Path& b, int meet)
{
    const auto outside = [](Position p, Position from) {
        const bool goalMouth = std::abs(p.x) <= 830.f && std::abs(p.y) <= 5900.f;
        if (goalMouth) return false;
        return std::abs(p.x) > std::max(4000.f, std::abs(from.x)) || std::abs(p.y) > std::max(5020.f, std::abs(from.y))
            || std::abs(p.x) + std::abs(p.y) > std::max(7750.f, std::abs(from.x) + std::abs(from.y));
    };
    if (outside(now.car, was.car) || outside(now.ball, was.ball)) return "wide_in_wall";
    if (std::hypot(now.car.x - now.ball.x, now.car.y - now.ball.y, now.car.z - now.ball.z) < 190.f) return "wide_in_ball";
    if (!a.goal != !b.goal) return "wide_scores";
    for (const auto& e : a.events) {
        if (e.tick > meet + 100) break;
        if (e.kind == Touch::floor || e.kind == Touch::curve || e.kind == Touch::corner) continue;
        if (std::ranges::none_of(b.events, [&](const Event& o) { return o.kind == e.kind; })) return "wide_misses_surface";
    }
    return nullptr;
}

ShotSetup with(const std::array<float, 6>& v, bool mirrored)
{
    ShotSetup s;
    s.mirrored = mirrored;
    s.speedVariation = v[0]; s.angleVariation = v[1]; s.carOffsetVariation = v[2];
    s.carYawVariation = v[3]; s.shiftX = v[4]; s.shiftY = v[5];
    return s;
}

struct Job { Exercise exercise; int tier; std::size_t slot; PackShot shot; };
struct Row { ShotEnvelope bounds{}; int tried = 0; bool driver = false, sound = true, scores = false, board = false; std::string limits; int finalChecks = 0, finalFailures = 0; };

Row screen(Lab& lab, const Job& job, bool additions = false)
{
    Row row;
    std::array<Result, 2> base;
    const auto played = [&](const ShotEnvelope& e, const std::array<float, 6>& v, bool mirrored) {
        auto shot = training::applyShotVariation(e, with(v, mirrored), job.shot);
        if (mirrored) shot = training::mirrorShot(shot);
        return grounded(job.exercise, shot);
    };
    for (int side = 0; side < 2; ++side) base[side] = examine(lab, job.exercise, played({}, {}, side), nullptr);
    row.driver = !base[0].hits.empty() && !base[1].hits.empty();
    // The driver only counts when it repeats its own result on the original shot.
    for (int i = 0; row.driver && i < 6; ++i) {
        const auto same = played({}, {}, i & 1);
        row.driver = !compare(same, same, base[i & 1], examine(lab, job.exercise, same, &base[i & 1]));
    }
    if (!row.driver) base[0].hits.clear(), base[1].hits.clear();
    std::map<std::string, int> reasons;
    const auto holds = [&](const ShotEnvelope& e, const std::array<float, 6>& v, int side) {
        ++row.tried;
        const auto was = played({}, {}, side), now = played(e, v, side);
        const auto* why = compare(was, now, base[side], examine(lab, job.exercise, now, &base[side]));
        if (why) ++reasons[why];
        return !why;
    };
    const bool still = training::dot2(job.shot.velocity) < 1.f;
    const bool onField = std::abs(job.shot.car.x) < 3700.f && job.shot.car.z < 55.f && !job.shot.pitch && !job.shot.roll;
    // Largest change worth making on each axis. Speed is a percentage, the rest are degrees or units.
    std::array<float, 6> most = additions
        ? std::array{still ? 0.f : 3.f, still ? 0.f : 1.5f, onField ? 36.f : 0.f, onField ? 2.f : 0.f, 60.f, 60.f}
        : std::array{still ? 0.f : 9.f, still ? 0.f : 5.f, onField ? 110.f : 0.f, onField ? 6.f : 0.f, 320.f, 320.f};
    // The shipped table never changes the speed of a ball on its way into the ceiling.
    if (training::reachesCeiling(job.shot)) most[0] = 0.f;
    constexpr std::array<float, 8> sizes{1.f, .8f, .6f, .45f, .32f, .22f, .14f, .08f};
    for (int axis = 0; axis < 6; ++axis) {
        float best = 0.f;
        for (const float size : sizes) {
            if (!most[axis]) break;
            std::array<float, 6> full{};
            full[axis] = most[axis] * size;
            const ShotEnvelope e{full[0], full[1], full[2], full[3], full[4], full[5]};
            bool good = true;
            for (const float sign : {-1.f, 1.f, -.5f, .5f}) {
                std::array<float, 6> v{};
                v[axis] = sign;
                if (!(good = holds(e, v, axis % 2))) break;
            }
            if (good) { best = full[axis]; break; }
        }
        most[axis] = best;
    }
    std::mt19937 rng{static_cast<unsigned>(7919 * job.slot + 101 * job.tier + static_cast<int>(job.exercise))};
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    const auto survives = [&](const std::array<float, 6>& full, int samples) {
        const ShotEnvelope e{full[0], full[1], full[2], full[3], full[4], full[5]};
        for (int i = 0; i < 64; ++i) {
            std::array<float, 6> v;
            for (int axis = 0; axis < 6; ++axis) v[axis] = i >> axis & 1 ? 1.f : -1.f;
            if (!holds(e, v, (i ^ i >> 3) & 1)) return false;
        }
        for (int i = 0; i < samples; ++i) {
            std::array<float, 6> v;
            for (auto& x : v) x = unit(rng);
            if (!holds(e, v, i & 1)) return false;
        }
        return true;
    };
    const auto scaled = [](std::array<float, 6> full, float size) { for (auto& x : full) x *= size; return full; };
    std::array<float, 6> kept{};
    for (const float size : {1.f, .85f, .7f, .55f, .42f, .3f, .2f})
        if (survives(scaled(most, size), additions ? 64 : 300)) { kept = scaled(most, size); break; }
    // Together they were too much. Build up one kind of change at a time instead.
    if (std::ranges::all_of(kept, [](float x) { return x == 0.f; }))
        for (const int axis : {4, 5, 0, 2, 1, 3})
            for (const float size : {1.f, .7f, .45f, .25f}) {
                auto more = kept;
                more[axis] = most[axis] * size;
                if (more[axis] > 0.f && survives(more, additions ? 48 : 150)) { kept = more; break; }
            }
    // Fresh starts the search never saw, on both sides. Any failure pulls the bounds in and starts again.
    kept = scaled(kept, .92f); // Stay a little inside what was found.
    std::mt19937 fresh{static_cast<unsigned>(104729 * (job.slot + 1) + 31 * job.tier + static_cast<int>(job.exercise))};
    for (int round = 0;; ++round) {
        if (round == 10) kept = {};
        row.bounds = {kept[0], kept[1], kept[2], kept[3], kept[4], kept[5]};
        row.finalChecks = row.finalFailures = 0;
        if (!row.bounds.any()) break;
        for (int i = 0; i < (additions ? 200 : 1500); ++i) {
            std::array<float, 6> v;
            for (auto& x : v) x = unit(fresh);
            ++row.finalChecks;
            row.finalFailures += !holds(row.bounds, v, i & 1);
        }
        if (!row.finalFailures) break;
        kept = scaled(kept, .85f);
    }
    if (row.bounds.any() && !additions) {
        std::mt19937 wide{static_cast<unsigned>(65537 * (job.slot + 1) + 13 * job.tier + static_cast<int>(job.exercise))};
        const std::array<Path, 2> still{fly(lab, played({}, {}, false)), fly(lab, played({}, {}, true))};
        const auto safe = [&](float reach) {
            for (int i = 0; i < 464; ++i) {
                std::array<float, 6> v;
                for (int axis = 0; axis < 6; ++axis) v[axis] = i < 64 ? (i >> axis & 1 ? 1.f : -1.f) : unit(wide);
                const bool mirrored = (i ^ i >> 3) & 1;
                auto now = training::applyShotVariation(row.bounds, with(v, mirrored), job.shot, 100, reach);
                if (mirrored) now = training::mirrorShot(now);
                now = grounded(job.exercise, now);
                if (const auto* why = broken(played({}, {}, mirrored), now, still[mirrored], fly(lab, now), base[mirrored].meet)) {
                    ++reasons[why];
                    return false;
                }
            }
            return true;
        };
        row.bounds.widest = 1.f;
        for (const float reach : {4.f, 3.f, 2.5f, 2.f, 1.5f})
            if (safe(reach)) { row.bounds.widest = reach; break; }
    }
    row.scores = base[0].path.goal != 0;
    row.board = base[0].board;
    for (const auto& [name, count] : reasons) row.limits += (row.limits.empty() ? "" : " ") + name + "=" + std::to_string(count);
    return row;
}

// Plays the table that ships, through the same call the plugin makes, with starts no search has seen.
std::array<int, 3> verify(Lab& lab, const Job& job, unsigned seed)
{
    std::array<Result, 2> base;
    const auto played = [&](std::optional<ShotSetup> setup, bool mirrored) {
        auto shot = setup ? training::applyScreenedVariation(job.exercise, job.tier, *setup, job.shot) : job.shot;
        return grounded(job.exercise, mirrored ? training::mirrorShot(shot) : shot);
    };
    if (!training::shotEnvelope(job.exercise, job.tier, job.slot, job.shot).any()) return {};
    for (int side = 0; side < 2; ++side) base[side] = examine(lab, job.exercise, played({}, side), nullptr);
    bool driver = !base[0].hits.empty() && !base[1].hits.empty();
    for (int i = 0; driver && i < 6; ++i) {
        const auto same = played({}, i & 1);
        driver = !compare(same, same, base[i & 1], examine(lab, job.exercise, same, &base[i & 1]));
    }
    if (!driver) base[0].hits.clear(), base[1].hits.clear();
    std::mt19937 rng{seed + static_cast<unsigned>(15485863 * (job.slot + 1) + 17 * job.tier + static_cast<int>(job.exercise))};
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    std::array<int, 3> out{1, 0, 0};
    for (int i = 0; i < 200; ++i) {
        std::array<float, 6> v;
        for (auto& x : v) x = unit(rng);
        auto setup = with(v, i & 1);
        setup.index = job.slot;
        const auto now = played(setup, i & 1);
        ++out[1];
        if (const auto* why = compare(played({}, i & 1), now, base[i & 1], examine(lab, job.exercise, now, &base[i & 1]))) {
            if (!out[2]) std::printf("  %s tier %d shot %zu: %s\n", training::exerciseNames[static_cast<int>(job.exercise)], job.tier, job.slot + 1, why);
            ++out[2];
        }
    }
    return out;
}

// Freestyle's setups, screened like Aerial Shots and written beside them.
int screenFreestyle(const char* headerPath, const char* csvPath)
{
    namespace style = ascend::freestyle;
    std::vector<Job> jobs;
    for (std::size_t i = 0; i < style::setupCount; ++i) jobs.push_back({Exercise::aerialShots, 0, i, style::setupShot(i)});
    std::vector<Row> rows(jobs.size());
    std::atomic_size_t next = 0;
    std::vector<std::thread> crew;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() - 2); ++i) crew.emplace_back([&] {
        Lab lab;
        for (std::size_t at; (at = next++) < jobs.size();) {
            rows[at] = screen(lab, jobs[at]);
            auto& e = rows[at].bounds;
            // Too little to see. The car can always start a touch differently: the ball still flies exactly as authored.
            if (e.carOffset < 10.f && e.carYawDeg < 1.f && e.shiftX < 10.f && e.shiftY < 10.f && e.speedPct < 1.f) {
                e.carOffset = 36.f;
                e.carYawDeg = 2.f;
                e.widest = 1.f;
            }
        }
    });
    for (auto& worker : crew) worker.join();

    std::ofstream header(headerPath, std::ios::binary), csv(csvPath, std::ios::binary);
    if (!header || !csv) return 2;
    header << "#pragma once\n\n// Generated by tests/sim/VariationScreen.cpp --freestyle. Do not edit by hand.\n"
              "// How far each Freestyle setup may vary. Included by FreestyleSetups.h.\n\nnamespace ascend::freestyle {\n"
              "inline constexpr std::array<SetupVariation, " << jobs.size() << "> setupVariations{{\n";
    csv << "setup,pack,round,speed_pct,angle_deg,car_offset,car_yaw_deg,shift_x,shift_y,widest_reach,driver_reaches_original,"
           "fresh_checks,fresh_failures,limited_by\n";
    int varied = 0, failed = 0;
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const auto& shot = jobs[i].shot;
        const auto& r = rows[i];
        const auto& e = r.bounds;
        char line[320];
        std::snprintf(line, sizeof line, "    {\"%s\", %d, {%.2ff, %.2ff, %.1ff, %.2ff, %.1ff, %.1ff, %.1ff}},\n",
                      shot.packCode.c_str(), shot.sourceRound, e.speedPct, e.angleDeg, e.carOffset, e.carYawDeg, e.shiftX,
                      e.shiftY, e.widest);
        header << line;
        csv << style::setupPicks[i].id << ',' << shot.packCode << ',' << shot.sourceRound << ',' << e.speedPct << ','
            << e.angleDeg << ',' << e.carOffset << ',' << e.carYawDeg << ',' << e.shiftX << ',' << e.shiftY << ','
            << e.widest << ',' << r.driver << ',' << r.finalChecks << ',' << r.finalFailures << ',' << r.limits << '\n';
        varied += e.speedPct > 0 || e.angleDeg > 0 || e.carOffset > 0 || e.carYawDeg > 0 || e.shiftX > 0 || e.shiftY > 0;
        failed += r.finalFailures;
    }
    header << "}};\n} // namespace ascend::freestyle\n";
    std::printf("%zu setups, %d vary, %d fresh checks failed\n", jobs.size(), varied, failed);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 5 && !std::strcmp(argv[2], "--freestyle")) {
        sim::initialize(argv[1]);
        return screenFreestyle(argv[3], argv[4]);
    }
    const bool checkingAdditions = argc == 4 && !std::strcmp(argv[3], "--verify-additions");
    const bool checking = checkingAdditions || (argc == 4 && !std::strcmp(argv[3], "--verify"));
    const bool additions = argc == 5 && !std::strcmp(argv[3], "--additions");
    if (argc != 5 && !checking) return 2;
    sim::initialize(argv[1]);
    const std::string assets = argv[2];
    std::vector<Job> jobs;
    constexpr std::array files{"/AscendTraining-packs-066.txt", "/DoubleTapShots.txt", "/AerialShots.txt"};
    std::array<std::array<std::size_t, 3>, 3> counts{};
    for (int ex = 0; ex < 3; ++ex) {
        std::ifstream in(assets + files[ex]);
        const auto catalog = training::loadPackCatalog(in, false, ex != 0);
        if (!catalog) { std::printf("Could not read %s\n", files[ex]); return 2; }
        for (int tier = 0; tier < 3; ++tier) {
            counts[ex][tier] = catalog->at(tier).size();
            for (std::size_t i = 0; i < counts[ex][tier]; ++i) {
                auto shot = catalog->at(tier)[i];
                shot.carSpeed = training::startCarSpeed(static_cast<Exercise>(ex), shot, tier);
                if ((!additions && !checkingAdditions) || shot.realisticBoost >= 0)
                    jobs.push_back({static_cast<Exercise>(ex), tier, i, shot});
            }
        }
    }
    if (checking) {
        std::atomic_size_t nextJob = 0;
        std::atomic_int varied = 0, checks = 0, failures = 0, shots = 0;
        std::vector<std::thread> team;
        for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() - 2); ++i) team.emplace_back([&] {
            Lab lab;
            for (std::size_t at; (at = nextJob++) < jobs.size();) {
                const auto [v, c, f] = verify(lab, jobs[at], 20261214u);
                varied += v; checks += c; failures += f; shots += f > 0;
            }
        });
        for (auto& worker : team) worker.join();
        std::printf("%zu shots, %d vary. %d of %d starts changed the shot, in %d shots.\n", jobs.size(), varied.load(), failures.load(), checks.load(), shots.load());
        return failures ? 1 : 0;
    }
    std::vector<Row> rows(jobs.size());
    std::atomic_size_t next = 0;
    std::vector<std::thread> crew;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() - 2); ++i) crew.emplace_back([&] {
        Lab lab;
            for (std::size_t at; (at = next++) < jobs.size();) rows[at] = screen(lab, jobs[at], additions);
    });
    for (auto& worker : crew) worker.join();

    std::ofstream header;
    if (!additions) header.open(argv[3], std::ios::binary);
    std::ofstream csv(argv[4], std::ios::binary);
    if (!csv || (!additions && !header)) return 2;
    header << "#pragma once\n\n// Generated by tests/sim/VariationScreen.cpp. Do not edit by hand.\n"
              "// How far each pack shot may vary, in catalog order. research/SHOT_VARIATION.csv has the checks behind each row.\n"
              "// Each row names its pack and round, so a shot that is replaced later is played unchanged until it is screened.\n\n"
              "#include \"Training.h\"\n\nnamespace training {\n\n"
              "struct ShotVariationRow { const char* pack; int round; ShotEnvelope bounds; };\n\n"
              "inline constexpr std::array<ShotVariationRow, " << jobs.size() << "> shotVariationRows{{\n";
    csv << "playlist,difficulty,shot,pack,round,speed_pct,angle_deg,car_offset,car_yaw_deg,shift_x,shift_y,driver_reaches_original,"
           "simulations,fresh_checks,fresh_failures,widest_reach,scores_alone,backboard_feed,limited_by\n";
    int varied = 0, failed = 0, fresh = 0;
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const auto& j = jobs[i];
        const auto& r = rows[i];
        const auto& e = r.bounds;
        char line[320];
        std::snprintf(line, sizeof line, "    {\"%s\", %d, {%.2ff, %.2ff, %.1ff, %.2ff, %.1ff, %.1ff, %.1ff}},\n", j.shot.packCode.c_str(),
                      j.shot.sourceRound, e.speedPct, e.angleDeg, e.carOffset, e.carYawDeg, e.shiftX, e.shiftY, e.widest);
        header << line;
        const char* tier = j.exercise == Exercise::striker ? training::tierNames[j.tier] : training::mechanicsTierNames[j.tier];
        std::snprintf(line, sizeof line, "%s,%s,%zu,%s,%d,%.2f,%.2f,%.1f,%.2f,%.1f,%.1f,%d,%d,%d,%d,", training::exerciseNames[static_cast<int>(j.exercise)],
                      tier, j.slot + 1, j.shot.packCode.c_str(), j.shot.sourceRound, e.speedPct, e.angleDeg, e.carOffset, e.carYawDeg,
                      e.shiftX, e.shiftY, r.driver, r.tried, r.finalChecks, r.finalFailures);
        csv << line << e.widest << ',' << r.scores << ',' << r.board << ',' << r.limits << '\n';
        varied += e.speedPct > 0 || e.angleDeg > 0 || e.carOffset > 0 || e.carYawDeg > 0 || e.shiftX > 0 || e.shiftY > 0;
        failed += r.finalFailures;
        fresh += r.finalChecks;
    }
    header << "}};\n\ninline constexpr std::size_t shotVariationStart[3][3] = {\n";
    std::size_t at = 0;
    for (int ex = 0; ex < 3; ++ex) {
        header << "    {";
        for (int tier = 0; tier < 3; ++tier) { header << at << (tier < 2 ? ", " : "},\n"); at += counts[ex][tier]; }
    }
    header << "};\n\n} // namespace training\n";
    std::printf("%zu shots, %d vary, %d of %d fresh checks failed\n", jobs.size(), varied, failed, fresh);
}
