#pragma once

#include "GoalTarget.h"

#include <map>
#include <ostream>

namespace training::aim {

inline constexpr std::array surfaces{"Goal", "Wall"};
inline constexpr std::array modes{"Unlimited", "Timed"};
inline constexpr std::array distances{"Close", "Medium", "Far"};
inline constexpr std::array sizes{"Large", "Medium", "Small"};
inline constexpr std::array feeds{"Still", "Mixed"};
// Keep the stored values so old Timed and Mixed setups retain their settings and records.
inline constexpr int unlimited = 1, timed = 2, still = 0, mixed = 2;
// Let the game depth clip the blue end wall into the corner ramps and the ceiling.
inline constexpr float wallInset = 28.f, wallDepth = 108.f;
inline constexpr float wallHalfWidth = 4150.f, wallHeight = 2100.f;
inline constexpr float movementRate(int level)
{
    return std::array{.80f, .93f, 1.05f}[level];
}
inline constexpr float targetRadius(int size)
{
    return goalTargetRadius(static_cast<Difficulty>(size)) * std::array{1.f, 1.2f, 1.35f}[size];
}

struct Options {
    int surface = 0, mode = unlimited, level = 0, size = 1, feed = mixed, minutes = 1;
    bool moving = false, bounces = true, weak = false;
    bool operator==(const Options&) const = default;
    bool wall() const { return surface == 1; }
    int startDistance() const { return std::array{2500, 3600, 4500}[level]; }
    int key() const {
        int k = (((surface * 3 + mode) * 3 + level) * 3 + size) * 3 + feed;
        return ((k * 2 + moving) * 2 + bounces) * 2 + weak + (mode == timed ? minutes * 1296 : 0);
    }
};
inline void write(std::ostream& out, const Options& o)
{
    out << ' ' << o.surface << ' ' << o.mode << ' ' << o.level << ' ' << o.size << ' ' << o.feed
        << ' ' << o.minutes << ' ' << o.moving << ' ' << o.bounces << ' ' << o.weak;
}
inline Options read(std::istream& in)
{
    Options o;
    if (!(in >> o.surface >> o.mode >> o.level >> o.size >> o.feed >> o.minutes >> o.moving >> o.bounces >> o.weak)
        || o.surface < 0 || o.surface > 1 || o.mode < 0 || o.mode > 2 || o.level < 0 || o.level > 2
        || o.size < 0 || o.size > 2 || o.feed < 0 || o.feed > 2 || o.minutes < 1 || o.minutes > 60) return {};
    if (o.mode == 0) o.mode = unlimited;
    if (o.feed == 1) o.feed = mixed;
    return o;
}

struct Zone {
    int hits = 0, tries = 0;
    int percent() const { return tries ? static_cast<int>(std::round(100. * hits / tries)) : 0; }
};
struct Records {
    std::array<std::array<Zone, 9>, 2> zones{};
    std::map<int, int> best;
    int record(Options o) const {
        const auto it = best.find(o.key());
        return it == best.end() ? 0 : it->second;
    }
};
inline void write(std::ostream& out, const Records& r)
{
    out << "aim-v1";
    for (const auto& side : r.zones)
        for (const auto& z : side) out << ' ' << z.hits << ' ' << z.tries;
    out << '\n';
    for (const auto& [key, value] : r.best) out << key << ' ' << value << '\n';
}
inline Records readRecords(std::istream& in)
{
    Records r;
    std::string version;
    if (!(in >> version) || version != "aim-v1") return {};
    for (auto& side : r.zones)
        for (auto& z : side)
            if (!(in >> z.hits >> z.tries) || z.hits < 0 || z.tries < z.hits || z.tries > 100000000) return {};
    int key, value;
    while (in >> key >> value)
        if (key >= 0 && key < 61 * 1296 && value > 0) r.best[key] = value;
    return r;
}

// The judge uses +Y down the approach. In the arena both surfaces face the blue end.
inline Position world(Position p, float direction) { return {p.x * direction, p.y * direction, p.z}; }
inline Position local(Position p, float direction) { return world(p, direction); }

struct Target {
    GoalTargetSpot spot{};
    float origin = 0, travel = 0;
    int zone = 0;
    void move(float seconds, int level) { spot.x = origin + travel * std::sin(seconds * movementRate(level)); }
};

enum class Feed { vertical, driftingDrop, crossDrop, angledDrop, towardRoll };
inline bool rolls(Feed f) { return f == Feed::towardRoll; }

struct Attempt {
    PackShot shot{};
    Feed feed = Feed::vertical;
    float pickupTime = .75f;
    Target main{};
    std::optional<Target> bonus;
    float plane = blockerY, center = 0, direction = -1.f, elapsed = 0, previousZSpeed = 0;
    Position previous{};
    bool touched = false, airborne = false, complete = false, hit = false, bull = false, triple = false;
    int gain = 0;
    float speed = 0;
    // Distances are measured to the active surface, including the wall behind its floating targets.
    void place(const Options& o, const Records& records, int hits, int previousZone, float goalX, float goalY, std::mt19937& rng)
    {
        *this = {};
        direction = goalY < 0.f ? -1.f : 1.f;
        center = goalX * direction;
        const float surface = std::abs(goalY) - (o.wall() ? wallInset : 0.f);
        plane = surface - (o.wall() ? wallDepth : 0.f);
        const auto random = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
        const bool mixedFeed = o.feed == mixed;
        const float spawn = center + random(-1.f, 1.f) * (mixedFeed ? 630.f + o.level * 90.f : 390.f);
        const float depth = surface - o.startDistance() + random(-170.f, 110.f);
        shot.car = world({spawn, depth, 17.f}, direction);
        if (mixedFeed) {
            std::discrete_distribution<int> pick({19., 29., 16., 24., 12.});
            feed = static_cast<Feed>(pick(rng));
        }

        const float side = random(0.f, 1.f) < .5f ? -1.f : 1.f;
        const float angle = mixedFeed ? random(-.27f, .27f) : 0.f;
        shot.yaw = static_cast<int>(direction * 16384.f) - static_cast<int>(angle * (65536.f / 6.2831853f));
        shot.carSpeed = random(470.f, 620.f) + 48.f * o.level;
        pickupTime = random(.80f, .96f);
        const float acceleration = 780.f - 18.f * o.level;
        const float approach = 112.f + shot.carSpeed * pickupTime + acceleration * pickupTime * pickupTime;
        const float pickupX = spawn + std::sin(angle) * approach + (mixedFeed ? random(-49.f, 49.f) : 0.f);
        const float pickupY = depth + std::cos(angle) * approach;

        Position velocity{};
        const float extra = 38.f * o.level;
        switch (feed) {
        case Feed::vertical: break;
        case Feed::driftingDrop:
            velocity = {side * random(65.f, 215.f), random(-330.f, -110.f), 0.f};
            break;
        case Feed::crossDrop:
            velocity = {side * (random(320.f, 495.f) + extra), random(-110.f, 80.f), 0.f};
            break;
        case Feed::angledDrop:
            velocity = {side * random(240.f, 405.f), -(random(330.f, 550.f) + extra), 0.f};
            break;
        case Feed::towardRoll:
            velocity = {side * random(55.f, 165.f), -(random(440.f, 665.f) + extra), 0.f};
            break;
        }
        float initialZ = standardRadius + 1.f;
        if (!rolls(feed)) {
            // Give the car a rising ball as it arrives. Wall uses a longer rising window for higher finishes.
            const float postBounce = o.wall() ? random(.13f, .18f) : random(.125f, .18f);
            const float bounceAt = pickupTime - postBounce;
            initialZ = o.wall() ? random(520.f, 640.f)
                : mixedFeed ? random(410.f, 550.f) : random(450.f, 500.f);
            velocity.z = (standardRadius - initialZ) / bounceAt + 325.f * bounceAt;
        }
        // Keep the start clear of the surface even at the short distance.
        velocity.y = std::max(velocity.y, (pickupY - (plane - 235.f)) / pickupTime);
        previous = {pickupX - velocity.x * pickupTime, pickupY - velocity.y * pickupTime, initialZ};
        shot.ball = world(previous, direction);
        shot.velocity = world(velocity, direction);
        std::array<double, 9> weights{};
        for (int i = 0; i < 9; ++i) {
            const auto& z = records.zones[o.surface][i];
            double weight = o.weak ? 1. + 5. * (z.tries - z.hits) / (z.tries + 3.) : 1.;
            const bool tooHigh = rolls(feed) && i >= 3;
            weights[i] = tooHigh || i == previousZone ? 0. : weight;
        }
        const int zone = std::discrete_distribution<int>(weights.begin(), weights.end())(rng);
        const float radius = targetRadius(o.size);
        const auto target = [&](int index, float r) {
            const float side = o.wall() ? 990.f + o.level * 180.f : goalHalfWidth - goalTargetMargin(r);
            const float clear = ascend::freestyle::target::clear;
            const float bottom = r * 1.2f + clear;
            const float top = o.wall() ? 940.f + o.level * 70.f : goalHeight - goalTargetMargin(r);
            const float travel = o.moving ? side * .22f * (random(0, 1) < .5f ? -1.f : 1.f) : 0.f;
            const float x = ((index % 3 - 1) * .87f + random(-.12f, .12f)) * (side - std::abs(travel));
            const float z = rolls(feed) ? bottom
                : bottom + (top - bottom) * (.08f + index / 3 * .42f + random(-.07f, .07f));
            return Target{{x, z, r}, x, travel, index};
        };
        main = target(zone, radius);
        if (o.mode == timed && hits % 5 == 4) {
            // Keep the smaller target fixed in the opposite corner, beyond a whole ball's width of the main disc.
            const float sign = main.origin < 0.f ? 1.f : -1.f;
            const int row = rolls(feed) ? 0 : 6;
            bonus = target(row + (sign > 0.f ? 2 : 0), radius * .62f);
            bonus->travel = 0.f;
            bonus->origin = bonus->spot.x = sign * (o.wall() ? 1180.f + o.level * 180.f
                : goalHalfWidth - goalTargetMargin(bonus->spot.radius));
            const float needed = radius + bonus->spot.radius + 2.f * standardRadius;
            if (std::abs(bonus->spot.x - main.origin) - std::abs(main.travel) < needed)
                bonus.reset();
        }
    }

    void finish(bool success = false) { complete = true; hit = success; }
    void step(const Options& o, Position at, Position velocity, float dt, bool contact, bool floor)
    {
        if (complete) return;
        elapsed += dt;
        const Position p = local(at, direction), v = local(velocity, direction);
        main.move(elapsed, o.level);
        if (bonus) bonus->move(elapsed, o.level);
        const bool bounce = touched && airborne && p.z < standardRadius + 35.f
            && (floor || (previousZSpeed < -20.f && v.z >= 0.f));
        if (bounce && !o.bounces) return finish();
        touched |= contact;
        airborne = touched && !bounce && (airborne || p.z > standardRadius + 14.f);
        previousZSpeed = v.z;
        if (touched && v.y > 0.f && p.y >= plane - 120.f) {
            const auto strikes = [&](const Target& t) {
                const auto& s = t.spot;
                GoalTarget disc(s, center, plane);
                if (!disc.strike(previous, p)) return false;
                bull = std::hypot(p.x - center - s.x, p.z - s.z) <= s.radius * .38f;
                return true;
            };
            triple = bonus && strikes(*bonus);
            if (triple || strikes(main)) {
                speed = std::hypot(v.x, v.y, v.z) * .036f;
                return finish(true);
            }
        }
        // Never let a return off a wall, post or the goal count as another shot.
        const bool reachedSurface = o.wall() ? p.y >= plane + wallDepth - standardRadius : p.y >= plane;
        if (reachedSurface || elapsed >= 6.f || std::abs(p.x - center) > 3200.f || p.z > 1900.f
            || (touched && (v.y < -40.f || (elapsed > 1.4f && v.y < 80.f)))
            || (!touched && elapsed > 2.6f)) return finish();
        previous = p;
    }
};

struct Run {
    Options options{};
    Attempt attempt{};
    int hits = 0, misses = 0, chain = 0, longest = 0, points = 0, prior = 0;
    float elapsed = 0;
    bool started = false, over = false, newBest = false;
    int score() const { return options.mode == timed ? points : longest; }
    float remaining() const { return std::max(0.f, options.minutes * 60.f - elapsed); }
    void tick(float dt) {
        if (!started || over) return;
        elapsed += dt;
        if (options.mode == timed && remaining() <= 0.f) over = true;
    }
    void count(Records& records) {
        auto& a = attempt;
        auto& zone = records.zones[options.surface][a.triple ? a.bonus->zone : a.main.zone];
        ++zone.tries;
        if (a.hit) {
            ++hits;
            ++zone.hits;
            longest = std::max(longest, ++chain);
            a.gain = (100 + (a.bull ? 50 : 0) + (a.speed >= 90.f ? 25 : 0))
                * (a.triple ? 3 : 1) * std::min(5, 1 + (chain - 1) / 3);
            points += a.gain;
        } else {
            ++misses;
            chain = 0;
        }
        auto& best = records.best[options.key()];
        if (score() > best) { best = score(); newBest = true; }
    }
};

} // namespace training::aim
