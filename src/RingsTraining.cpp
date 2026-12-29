#include "RingsTraining.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <numbers>

namespace training::rings {
namespace {

constexpr float degrees = std::numbers::pi_v<float> / 180.f;
constexpr float firstRingDistance = 1700.f;
constexpr float firstRingY = -600.f;
// The first ring hangs just clear of the floor, so the run takes off from low down and climbs from there.
constexpr float firstRingClear = 90.f;
// Each course sets off its own way, so a new one is told apart from the last at once.
constexpr float firstRingSpread = 30.f;
// The turn the path can always fall back on to get away from a wall: this share of the preset's, and never more.
constexpr float wallShare = .85f, wallTurn = 74.f;
// A weaving path's S-bends: degrees off the line it runs along, the pull back from the sides, and how many closest
// spacings from the end wall it turns back.
constexpr float sAngle = 65.f, centerPull = .25f, turnRoom = .8f;
constexpr int lookAhead = 4;
// Flying a web: how much way is laid ahead of the last ring.
constexpr float wayAhead = 7000.f;

float turnBetween(Vec a, Vec b)
{
    a.z = b.z = 0.f;
    return std::acos(std::clamp(dot(unit(a), unit(b)), -1.f, 1.f)) / degrees;
}

float pointToSegment2D(float px, float py, float ax, float ay, float bx, float by)
{
    const float dx = bx - ax, dy = by - ay;
    const float lenSq = dx * dx + dy * dy;
    const float t = lenSq > 1e-6f ? std::clamp(((px - ax) * dx + (py - ay) * dy) / lenSq, 0.f, 1.f) : 0.f;
    return std::hypot(px - (ax + dx * t), py - (ay + dy * t));
}

} // namespace

bool Arena::contains(float x, float y, float margin) const
{
    if (x - margin < boundsMin.x || x + margin > boundsMax.x
        || y - margin < boundsMin.y || y + margin > boundsMax.y)
        return false;
    if (std::abs(x) + std::abs(y) + 1.41421356f * margin > corner) return false;
    switch (shape) {
    case ArenaShape::box:
        return true;
    case ArenaShape::octagon:
        return std::abs(x) + margin <= apothem && std::abs(y) + margin <= apothem
            && (std::abs(x) + std::abs(y)) * .70710678f + margin <= apothem;
    case ArenaShape::hexagon:
        return std::abs(x) + margin <= apothem
            && .5f * std::abs(x) + .8660254f * std::abs(y) + margin <= apothem;
    case ArenaShape::donut: {
        const float r = std::max(0.f, apothem - margin);
        return x * x + y * y <= r * r;
    }
    }
    return true;
}

bool Arena::segmentClear(Vec a, Vec b, float margin) const
{
    if (shape == ArenaShape::donut) return pointToSegment2D(0.f, 0.f, a.x, a.y, b.x, b.y) >= innerRadius + margin;
    if (solids.empty()) return true;
    const int steps = 1 + static_cast<int>(length(b - a) / 40.f);
    for (int i = 0; i <= steps; ++i)
        if (!clear(a + (b - a) * (static_cast<float>(i) / static_cast<float>(steps)), margin)) return false;
    return true;
}

bool Arena::clear(Vec p, float margin) const
{
    return std::ranges::all_of(solids, [&](const Solid& s) {
        const float x = std::max({s.x0 - p.x, 0.f, p.x - s.x1}), y = std::max({s.y0 - p.y, 0.f, p.y - s.y1}),
                    z = std::max({s.bottom - p.z, 0.f, p.z - s.top});
        return x * x + y * y + z * z >= margin * margin;
    });
}

float timeAttackLevel(int rings, double seconds)
{
    const float bySeconds = static_cast<float>(seconds / 90.);
    const float byRings = static_cast<float>(rings) / 30.f;
    return std::clamp(std::max(bySeconds, byRings), 0.f, 2.f);
}

Tuning tuningAt(const Options& options, float level)
{
    if (options.mode != Mode::timeAttack)
        return presets.at(static_cast<std::size_t>(std::clamp(static_cast<int>(options.difficulty), 0, 2)));
    level = std::clamp(level, 0.f, 2.f);
    return level < 1.f ? blend(presets[0], presets[1], level) : blend(presets[1], presets[2], level - 1.f);
}

Course::Course(const Arena& arena, std::uint32_t seed) : arena_(arena), rng_(seed) { reset(seed); }

void Course::reset(std::uint32_t seed)
{
    seed_ = seed;
    rng_.seed(seed);
    std::uniform_real_distribution<float> roll(0.f, 1.f);
    if (!arena_.web.gates.empty()) {
        // Where this run begins, and the way it will stray from its line.
        const auto& web = arena_.web;
        const auto& begin = web.starts[rng_() % web.starts.size()];
        pick_.seed(seed ^ 0x9e3779b9u);
        gate_ = begin.gate;
        forward_ = begin.forward;
        seen_.assign(web.gates.size(), -1000);
        seen_[begin.gate] = 0;
        visits_ = 1;
        path_.clear();
        marks_.clear();
        spot_ = {begin.spot.x, begin.spot.y, arena_.floorZ};
        for (auto& phase : drift_) phase = roll(rng_) * 2.f * std::numbers::pi_v<float>;
        flown_ = 0.f;
        built_ = 0;
        extend(wayAhead);
        return;
    }
    startX_ = (arena_.startX + 200.f * roll(rng_)) * (roll(rng_) < .5f ? -1.f : 1.f);
    for (auto& phase : phase_) phase = roll(rng_) * 2.f * std::numbers::pi_v<float>;
    firstZ_ = (2.f * roll(rng_) - 1.f) * firstRingSpread;
    // Always toward the middle: the start is already close to a side.
    lean_ = (90.f + std::copysign(18.f * roll(rng_), startX_)) * degrees;
    last_ = start().position;
    heading_ = lean_;
    turn_ = bend_ = travelled_ = 0.f;
    hold_ = built_ = 0;
    side_ = roll(rng_) < .5f ? -1.f : 1.f;
    lane_ = 1.f;
    escape_ = 0.f;
}

namespace {
Vec bezier(Vec a, Vec b, Vec c, Vec d, float t)
{
    const float u = 1.f - t;
    return a * (u * u * u) + b * (3.f * u * u * t) + c * (3.f * u * t * t) + d * (t * t * t);
}
} // namespace

void Course::extend(float distance)
{
    constexpr int steps = 48;
    const auto& web = arena_.web;
    std::uniform_real_distribution<float> roll(0.f, 1.f);
    while (marks_.empty() || marks_.back() < distance) {
        // The next way on, by lot, with the gates not visited for longest far likelier: a run sees the whole map.
        // Each way is listed in the direction it is flown; the same curve backward is a way of its own.
        struct Choice { int gate, forward; float out, in; };
        Choice chosen{};
        float best = std::numeric_limits<float>::max();
        for (const auto& way : web.ways) {
            if (way.a != gate_ || way.forwardA != forward_) continue;
            const float age = static_cast<float>(std::min(visits_ - seen_[way.b], 24));
            // The lowest of these draws goes.
            const float draw = -std::log(std::max(1e-6f, roll(pick_))) / (1.f + age * age);
            if (draw >= best) continue;
            best = draw;
            chosen = {way.b, way.forwardB, way.handleA * .01f, way.handleB * .01f};
        }
        const Gate& from = web.gates[static_cast<std::size_t>(gate_)];
        const Gate& to = web.gates[static_cast<std::size_t>(chosen.gate)];
        const float far = std::hypot(to.at.x - from.at.x, to.at.y - from.at.y);
        const Vec out{from.x * static_cast<float>(forward_), from.y * static_cast<float>(forward_), 0.f};
        const Vec in{to.x * static_cast<float>(chosen.forward), to.y * static_cast<float>(chosen.forward), 0.f};
        // Level through both gates.
        const Vec one = from.at + out * (far * chosen.out), two = to.at - in * (far * chosen.in);
        for (int i = path_.empty() ? 0 : 1; i <= steps; ++i) {
            const Vec p = bezier(from.at, one, two, to.at, static_cast<float>(i) / steps);
            marks_.push_back(path_.empty() ? 0.f : marks_.back() + length(p - path_.back()));
            path_.push_back(p);
        }
        gate_ = chosen.gate;
        forward_ = chosen.forward;
        seen_[static_cast<std::size_t>(gate_)] = visits_++;
    }
}

Vec Course::along(float distance) const
{
    distance = std::clamp(distance, 0.f, marks_.back());
    const auto after = std::upper_bound(marks_.begin(), marks_.end(), distance);
    const auto i = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(after - marks_.begin(), 1,
                                                                        static_cast<std::ptrdiff_t>(marks_.size()) - 1));
    const float share = (distance - marks_[i - 1]) / std::max(1e-3f, marks_[i] - marks_[i - 1]);
    return path_[i - 1] + (path_[i] - path_[i - 1]) * share;
}

Vec Course::point(float distance, float drift, const Tuning& tuning) const
{
    constexpr float circle = 2.f * std::numbers::pi_v<float>;
    const Vec base = along(distance);
    Vec way = along(distance + 100.f) - along(distance - 100.f);
    way.z = 0.f;
    way = unit(way);
    // Calm off the ground, then the harder the course the wider it weaves about the line.
    const float t = std::clamp(distance / 4000.f, 0.f, 1.f), eased = t * t * (3.f - 2.f * t);
    const auto wave = [&](float length, float other, int phase) {
        return .7f * std::sin(circle * distance / length + drift_[phase]) + .3f * std::sin(circle * distance / other + drift_[phase + 1]);
    };
    const float side = (60.f + 200.f * tuning.weave + 200.f * tuning.sharpness) * wave(6500.f, 3700.f, 0) * eased * drift;
    const float lift = tuning.rise * .5f * wave(5200.f, 2900.f, 2) * eased * drift;
    const float first = arena_.floorZ + tuning.radius + firstRingClear;
    const float z = std::clamp(base.z + (first - path_.front().z) * (1.f - eased) + lift,
        std::min(arena_.boundsMin.z, first), arena_.boundsMax.z);
    return {base.x - way.y * side, base.y + way.x * side, z};
}

Ring Course::follow(const Tuning& tuning, int index)
{
    float drift = 1.f;
    if (index == 0) {
        last_ = point(0.f, 0.f, tuning);
        way_ = last_ - spot_;
    } else {
        extend(flown_ + wayAhead);
        std::uniform_real_distribution<float> roll(0.f, 1.f);
        const float spacing = (tuning.spacingMin + (tuning.spacingMax - tuning.spacingMin) * roll(rng_)) * arena_.scale;
        // As far along the line as makes the spacing. Where that would touch something or ask for too hard a turn,
        // this run's weave strays less and the rings come closer together.
        float least = std::numeric_limits<float>::max(), reached = flown_;
        Vec chosen = last_;
        for (const float share : {1.f, .5f, 0.f}) {
            for (const float part : {1.f, .78f, .6f, .45f, .38f}) {
                float distance = flown_;
                Vec at = last_;
                while (length(at - last_) < part * spacing && distance < flown_ + 3.f * spacing) {
                    distance += 20.f;
                    at = point(distance, share, tuning);
                }
                // No steeper than the difficulty climbs, and never a great height at once.
                const float rise = std::min(tuning.step, std::hypot(at.x - last_.x, at.y - last_.y) * std::tan(tuning.maxClimb * degrees));
                at.z = std::clamp(at.z, last_.z - rise, last_.z + rise);
                const bool clear = arena_.clear(at, tuning.radius + 40.f) && arena_.segmentClear(last_, at, 100.f)
                    && arena_.contains(at.x, at.y);
                // Touching anything is far worse than any turn.
                const float fault = (clear ? 0.f : 1000.f) + std::max(0.f, turnBetween(way_, at - last_) - tuning.maxTurn);
                if (fault < least) {
                    least = fault;
                    reached = distance;
                    chosen = at;
                    drift = share;
                }
                if (least <= 0.f) break;
            }
            if (least <= 0.f) break;
        }
        flown_ = reached;
        way_ = chosen - last_;
        last_ = chosen;
    }
    const Vec normal = unit(point(flown_ + 60.f, drift, tuning) - point(flown_ - (index ? 60.f : 0.f), drift, tuning));
    return {last_, normal, tuning.radius, index + 1};
}

Pose Course::start() const
{
    if (!arena_.web.gates.empty()) {
        Vec ahead = path_.front() - spot_;
        ahead.z = 0.f;
        return {spot_, unit(ahead), {}};
    }
    const Vec ahead{std::cos(lean_), std::sin(lean_), 0.f};
    return {{startX_ - ahead.x * firstRingDistance, firstRingY - ahead.y * firstRingDistance, arena_.floorZ}, ahead, {}};
}

Ring Course::build(const Tuning& tuning)
{
    const int index = built_++;
    if (!arena_.web.gates.empty()) return follow(tuning, index);
    if (index == 0) {
        firstZ_ += tuning.radius + firstRingClear;
        last_ = {startX_, firstRingY, firstZ_};
        return {last_, {std::cos(lean_), std::sin(lean_), 0.f}, tuning.radius, 1};
    }
    // The bends and the climbing ease in, so the first rings off the ground are calm.
    const float ease = std::clamp(index / 3.f, 0.f, 1.f);
    std::uniform_real_distribution<float> roll(0.f, 1.f);
    const float closest = tuning.spacingMin * arena_.scale;
    const float widest = tuning.spacingMax * arena_.scale;
    const float spacing = closest + (widest - closest) * roll(rng_);

    // A sharper course also climbs and dives more often.
    travelled_ += spacing * (1.f + tuning.sharpness);
    constexpr float circle = 2.f * std::numbers::pi_v<float>;
    const float wave = .7f * std::sin(circle * travelled_ / 7600.f + phase_[0])
        + .3f * std::sin(circle * travelled_ / 3900.f + phase_[1]);
    const float target = firstZ_ + (arena_.middleZ + tuning.rise * wave - firstZ_) * ease;
    const float most = std::min(tuning.step, spacing * std::sin(tuning.maxClimb * degrees));
    // The first stretch climbs up to the course's height from the low first ring.
    const float floor = std::min(arena_.boundsMin.z, firstZ_ + (arena_.boundsMin.z - firstZ_) * ease);
    const float z = std::clamp(std::clamp(target, last_.z - most, last_.z + most), floor, arena_.boundsMax.z);
    const float climbed = z - last_.z;
    const float flat = std::sqrt(std::max(1.f, spacing * spacing - climbed * climbed));
    // The wall turn's circle. A path is safe while that circle, on one side or the other, is still inside the arena.
    // A wall turn goes the closest spacing along the ground, which keeps the circle small and the steps looked ahead
    // the same as the steps flown. After a change to an easier difficulty, the path keeps the tighter circle it was
    // laid for, since a wider one may no longer get clear of the walls.
    const float presetTurn = std::min(tuning.maxTurn * wallShare, wallTurn) * degrees;
    const float presetRadius = closest / (2.f * std::sin(presetTurn * .5f));
    const bool tighter = escape_ > 0.f && escape_ < presetRadius - 1.f;
    const float radius = tighter ? escape_ : presetRadius;
    const float wallFlat = tighter ? escapeStep_ : closest;
    escape_ = radius;
    escapeStep_ = wallFlat;
    const float safeTurn = 2.f * std::asin(std::min(1.f, wallFlat / (2.f * radius)));
    const float wallMost = std::min(tuning.step, wallFlat * std::tan(tuning.maxClimb * degrees) * .99f);
    const float wallZ = std::clamp(z, last_.z - wallMost, last_.z + wallMost);
    const auto fits = [&](Vec at, float heading, float margin, float radius) {
        for (const float side : {1.f, -1.f}) {
            const float x = at.x - std::sin(heading) * radius * side, y = at.y + std::cos(heading) * radius * side;
            if (!arena_.contains(x, y, radius + margin)) continue;
            return true;
        }
        return false;
    };

    const bool weaving = tuning.weave > 0.f && roll(rng_) < tuning.weave;
    if (hold_-- <= 0) {
        const float pick = 2.f * roll(rng_) - 1.f;
        if (weaving) {
            // The next S-bend goes to the other side of the line: how far out, and for how many rings, both vary.
            side_ = -side_;
            const float least = std::max(tuning.sharpness, .35f);
            bend_ = side_ * (least + (1.f - least) * std::abs(pick)) * sAngle * degrees;
            hold_ = static_cast<int>(rng_() % 2);
        } else {
            bend_ = std::copysign(tuning.sharpness + (1.f - tuning.sharpness) * std::abs(pick), pick) * tuning.bend * degrees;
            hold_ = static_cast<int>(rng_() % (tuning.sharpness > .3f ? 2 : 3));
        }
    }
    float heads = bend_;
    if (weaving) {
        // Up the arena and back down it, easing toward the middle when out near a side.
        const float end = lane_ > 0.f ? arena_.boundsMax.y - last_.y : last_.y - arena_.boundsMin.y;
        if (end < turnRoom * closest) lane_ = -lane_;
        const float halfX = (arena_.boundsMax.x - arena_.boundsMin.x) * .5f;
        const float inward = -std::clamp(last_.x / halfX, -1.f, 1.f) * centerPull;
        const float line = std::atan2(lane_, inward);
        const float away = std::remainder(line + bend_ - heading_, 2.f * std::numbers::pi_v<float>);
        const float most = tuning.bend * degrees;
        heads = std::clamp(away, -most, most);
    }
    // A pose is safe if the wall turn's circle fits now, or if a few more rings can reach a pose where it does. Asking
    // for the circle at every ring held the path to one way round the arena.
    const auto within = [&](Vec from, Vec to, float margin) {
        return arena_.contains(to.x, to.y, margin) && arena_.segmentClear(from, to, margin);
    };
    const auto safe = [&](auto&& self, Vec at, float heading, int depth) -> bool {
        if (arena_.shape == ArenaShape::donut) {
            if (depth == 0) return true;
        } else if (fits(at, heading, -.5f, radius)) {
            return true;
        }
        if (depth == 0) return false;
        for (const float next : {safeTurn, 0.f, -safeTurn}) {
            const float chord = heading + next * .5f;
            const Vec to = at + Vec{std::cos(chord) * wallFlat, std::sin(chord) * wallFlat, 0.f};
            if (within(at, to, 0.f) && self(self, to, heading + next, depth - 1)) return true;
        }
        return false;
    };

    const float step = tuning.bend * (.6f + tuning.sharpness) * degrees;
    // A weaving path swings straight over; a wandering one eases from one turn into the next.
    const float wanted = (weaving ? heads : turn_ + std::clamp(heads - turn_, -step, step)) * ease;
    const float wall = safeTurn;
    const float way = turn_ < 0.f ? -1.f : 1.f;
    // What the path would like to do, then ever straighter, then whichever wall turn gets it clear.
    struct Step { float turn, flat, z; bool wall; };
    Step taken{wall * way, wallFlat, wallZ, true};
    bool picked = false;
    for (const auto& option : {Step{wanted, flat, z, false}, Step{wanted * .5f, flat, z, false}, Step{0.f, flat, z, false},
                               Step{0.f, wallFlat, wallZ, true}, Step{wall * way, wallFlat, wallZ, true}, Step{-wall * way, wallFlat, wallZ, true}}) {
        const float chord = heading_ + option.turn * .5f;
        // Following a wall turn stays on the same circle, so it gets a hair of rounding room the others do not.
        const float margin = option.wall ? -.5f : 0.f;
        const Vec to = last_ + Vec{std::cos(chord) * option.flat, std::sin(chord) * option.flat, 0.f};
        if (!within(last_, to, margin) || !safe(safe, to, heading_ + option.turn, lookAhead)) continue;
        taken = option;
        picked = true;
        break;
    }
    if (!picked) {
        // A central island can block the standard lookahead choices; pick any clear step.
        for (const float angle : {wall * way, -wall * way, tuning.maxTurn * degrees * way, -tuning.maxTurn * degrees * way, 0.f}) {
            const float chord = heading_ + angle * .5f;
            const Vec to = last_ + Vec{std::cos(chord) * wallFlat, std::sin(chord) * wallFlat, 0.f};
            if (within(last_, to, -.5f)) {
                taken = {angle, wallFlat, wallZ, true};
                break;
            }
        }
    }
    // A wall ends the bend that ran into it.
    if (taken.turn != wanted) hold_ = 0;

    const float chord = heading_ + taken.turn * .5f;
    const float rise = taken.z - last_.z;
    last_ = {last_.x + std::cos(chord) * taken.flat, last_.y + std::sin(chord) * taken.flat, taken.z};
    heading_ += taken.turn;
    turn_ = taken.turn;
    const Vec normal{std::cos(heading_), std::sin(heading_), rise / std::max(1.f, std::hypot(rise, taken.flat))};
    return {last_, unit(normal), tuning.radius, built_};
}

namespace {
// Minimum distance in the ring's plane from the ring center to the car's hitbox slice, or nullopt if the box
// does not intersect the ring plane.
std::optional<float> obbRingDistance(const Ring& ring, Vec middle, const Hitbox& box)
{
    const float d = dot(middle - ring.center, ring.normal);
    const float proj = box.reach(ring.normal);
    if (!std::isfinite(d) || !std::isfinite(proj) || std::abs(d) > proj + 1e-3f) return std::nullopt;
    if (box.half.x <= 1e-4f && box.half.y <= 1e-4f && box.half.z <= 1e-4f)
        return length((middle - ring.center) - ring.normal * d);

    const Vec rx = unit(cross(ring.normal, std::abs(ring.normal.z) < .95f ? Vec{0.f, 0.f, 1.f} : Vec{1.f, 0.f, 0.f}));
    const Vec ry = cross(ring.normal, rx);
    std::array<Vec, 8> corners{};
    std::array<float, 8> heights{};
    const Vec rel = middle - ring.center;
    for (int idx = 0; idx < 8; ++idx) {
        const float sx = (idx & 1) ? 1.f : -1.f;
        const float sy = (idx & 2) ? 1.f : -1.f;
        const float sz = (idx & 4) ? 1.f : -1.f;
        corners[idx] = rel + box.forward * (sx * box.half.x) + box.right * (sy * box.half.y) + box.up * (sz * box.half.z);
        heights[idx] = dot(corners[idx], ring.normal);
    }

    struct Pt { float x, y; };
    std::array<Pt, 24> poly{};
    int count = 0;
    const auto push = [&](Vec p) {
        if (count < static_cast<int>(poly.size())) poly[count++] = {dot(p, rx), dot(p, ry)};
    };
    for (int idx = 0; idx < 8; ++idx) {
        if (std::abs(heights[idx]) <= 1e-4f) push(corners[idx]);
        for (int bit : {1, 2, 4}) {
            if (idx & bit) continue;
            const int j = idx | bit;
            const float ha = heights[idx], hb = heights[j];
            if ((ha < 0.f) != (hb < 0.f) && ha != hb) {
                const float t = ha / (ha - hb);
                push(corners[idx] + (corners[j] - corners[idx]) * t);
            }
        }
    }
    if (count == 0) return std::nullopt;
    if (count == 1) return std::hypot(poly[0].x, poly[0].y);
    if (count == 2) return pointToSegment2D(0.f, 0.f, poly[0].x, poly[0].y, poly[1].x, poly[1].y);

    float cx = 0.f, cy = 0.f;
    for (int i = 0; i < count; ++i) { cx += poly[i].x; cy += poly[i].y; }
    cx /= static_cast<float>(count);
    cy /= static_cast<float>(count);
    std::sort(poly.begin(), poly.begin() + count, [&](const Pt& a, const Pt& b) {
        return std::atan2(a.y - cy, a.x - cx) < std::atan2(b.y - cy, b.x - cx);
    });
    bool insidePoly = true;
    float best = std::hypot(poly[0].x, poly[0].y);
    for (int i = 0; i < count; ++i) {
        const Pt& a = poly[i];
        const Pt& b = poly[(i + 1) % count];
        best = std::min(best, pointToSegment2D(0.f, 0.f, a.x, a.y, b.x, b.y));
        if ((a.x * b.y - a.y * b.x) < -1e-3f) insidePoly = false;
    }
    return insidePoly ? 0.f : best;
}

std::optional<float> inside(const Ring& ring, Vec middle, const Hitbox& box)
{
    const auto dist = obbRingDistance(ring, middle, box);
    if (!dist || !std::isfinite(*dist) || *dist > ring.radius) return std::nullopt;
    const Vec out = middle - ring.center - ring.normal * dot(middle - ring.center, ring.normal);
    const float off = length(out);
    return std::isfinite(off) ? std::optional{off / ring.radius} : std::nullopt;
}
} // namespace

std::optional<float> crossing(const Ring& ring, const CarSweep& car)
{
    const float lead = dot(car.leadFrom - ring.center, ring.normal), led = dot(car.leadTo - ring.center, ring.normal);
    if ((lead < 0.f) != (led < 0.f) && lead != led) {
        // The nose is there: judge where the middle will be when it reaches the ring's plane.
        const float side = dot(car.middleTo - ring.center, ring.normal), closing = dot(car.velocity, ring.normal);
        const float wait = closing != 0.f ? -side / closing : 0.f;
        const Vec arrival = wait > 0.f && wait < .4f ? car.middleTo + car.velocity * wait : car.middleTo;
        if (const auto off = inside(ring, arrival, car.box)) return off;
    }
    // Any part of the real hitbox currently intersecting the ring counts (e.g. clipping with a corner, wing or tail).
    if (const auto off = inside(ring, car.middleTo, car.box)) return off;
    // Swept check for fast frames where the center crossed the ring plane between ticks.
    const float sa = dot(car.middleFrom - ring.center, ring.normal), sb = dot(car.middleTo - ring.center, ring.normal);
    if ((sa < 0.f) == (sb < 0.f) || sa == sb) return std::nullopt;
    return inside(ring, car.middleFrom + (car.middleTo - car.middleFrom) * (sa / (sa - sb)), car.box);
}

Pose approach(const Ring& ring, float distance, float speed)
{
    return {ring.center - ring.normal * distance, ring.normal, ring.normal * speed};
}

Session::Session(Options options, std::uint32_t seed, const Arena& arena, std::optional<Layout> layout)
    : options_(options), course_(arena, seed)
{
    if (options_.mode == Mode::chase && layout && layout->rings.size() == static_cast<std::size_t>(sprintRings))
        layout_ = std::move(layout);
    restart(seed);
}

void Session::restart(std::uint32_t seed)
{
    course_.reset(seed);
    if (options_.mode == Mode::chase && !layout_) {
        layout_.emplace();
        layout_->start = course_.start();
        for (int i = 0; i < sprintRings; ++i) layout_->rings.push_back(course_.build(tuning()));
    }
    rings_.clear();
    from_ = start().position;
    elapsed_ = lastClockChange_ = 0.;
    remaining_ = options_.mode == Mode::timeAttack ? timeAttackRules.start : 0.;
    level_ = 0.f;
    passed_ = bullseyes_ = touches_ = streak_ = bestStreak_ = 0;
    started_ = over_ = airborne_ = false;
    ranked_ = options_.speed >= 100;
    fill();
}

void Session::newCourse(std::uint32_t seed)
{
    layout_.reset();
    restart(seed);
}

void Session::backToStart()
{
    if (!layout_) course_.reset(course_.draw());
    rings_.clear();
    from_ = start().position;
    airborne_ = false;
    ranked_ = options_.speed >= 100;
    fill();
}

void Session::adjust(Difficulty difficulty, Boost boost, int speed)
{
    if (layout_) return;
    options_.boost = boost;
    options_.speed = speed;
    ranked_ = speed >= 100 && (ranked_ || !airborne_);
    if (difficulty == options_.difficulty) return;
    options_.difficulty = difficulty;
    if (options_.mode == Mode::timeAttack || over_) return;
    if (!airborne_) {
        // Nothing flown yet: the same start, with the whole course at the new difficulty.
        course_.reset(course_.seed());
        rings_.clear();
        fill();
        return;
    }
    // The rings in sight stay where they are, so the car's line to them holds, and take the new size.
    ranked_ = false;
    for (auto& ring : rings_) ring.radius = tuning().radius;
}

Pose Session::respawnPose() const
{
    if (!airborne_) return start();
    const auto& ring = rings_.front();
    const auto& arena = course_.arena();
    const auto room = [&](Vec p) {
        constexpr float slack = 400.f;
        return p.x >= arena.boundsMin.x - slack && p.x <= arena.boundsMax.x + slack
            && p.y >= arena.boundsMin.y - slack && p.y <= arena.boundsMax.y + slack
            && p.z >= arena.minCarZ && p.z <= arena.maxCarZ && arena.clear(p, 120.f);
    };
    float distance = 900.f;
    while (distance > 150.f && !room(ring.center - ring.normal * distance)) distance -= 100.f;
    return approach(ring, distance);
}

Tuning Session::tuning() const { return tuningAt(options_, level_); }

void Session::fill()
{
    while (static_cast<int>(rings_.size()) < lookahead) {
        const int number = passed_ + static_cast<int>(rings_.size()) + 1;
        if (isRace(options_.mode) && number > sprintRings) break;
        rings_.push_back(layout_ ? layout_->rings[static_cast<std::size_t>(number - 1)] : course_.build(tuning()));
        rings_.back().number = number;
    }
}

Event Session::advance(double seconds)
{
    if (over_ || !started_ || !std::isfinite(seconds) || seconds <= 0.) return Event::none;
    elapsed_ += seconds;
    if (options_.mode == Mode::timeAttack) {
        level_ = timeAttackLevel(passed_, elapsed_);
        remaining_ -= seconds;
        if (remaining_ <= 0.) {
            remaining_ = 0.;
            over_ = true;
            return Event::expired;
        }
    }
    return Event::none;
}

void Session::hit(bool bullseye)
{
    started_ = airborne_ = true;
    ++passed_;
    ++streak_;
    bestStreak_ = std::max(bestStreak_, streak_);
    if (bullseye) ++bullseyes_;
    if (options_.mode == Mode::timeAttack) {
        lastClockChange_ = timeAttackRules.perRing + (bullseye ? timeAttackRules.bullseyeBonus : 0.);
        remaining_ += lastClockChange_;
        level_ = timeAttackLevel(passed_, elapsed_);
    }
    from_ = rings_.front().center;
    rings_.pop_front();
    fill();
}

bool Session::strayed(Vec car) const
{
    if (over_ || rings_.empty()) return false;
    const Vec leg = rings_.front().center - from_;
    const float t = std::clamp(dot(car - from_, leg) / std::max(1.f, dot(leg, leg)), 0.f, 1.f);
    return car.z < course_.arena().lostZ || length(car - (from_ + leg * t)) > strayDistance;
}

Vec ballCamAim(const Ring& next, Vec car, const Ring* after)
{
    const Vec toCenter = next.center - car;
    const float reach = length(toCenter);
    // Beside a ring its center is off to the side, however straight the car is flying through. Up close the view looks
    // out the far side instead, or it would swing back to the ring just as the car goes in.
    const float inside = std::clamp((700.f - reach) / 500.f, 0.f, 1.f);
    const Vec through = next.normal * (dot(toCenter, next.normal) < 0.f ? -1.f : 1.f);
    const Vec toAim = toCenter + through * (800.f * inside);
    Vec direction = length(toAim) > 1.f ? unit(toAim) : unit(next.normal);
    if (after && reach > 1.f) {
        // Nothing far out, all of it at the ring. Never so far round that the next ring leaves the screen.
        constexpr float starts = 1400.f, ends = 250.f, widest = .61f; // uu, uu, radians.
        const float near = std::clamp((starts - reach) / (starts - ends), 0.f, 1.f);
        const Vec onward = unit(after->center - car);
        const float apart = std::acos(std::clamp(dot(direction, onward), -1.f, 1.f));
        if (near > 0.f && apart > .01f) {
            const float share = near * near * (3.f - 2.f * near) * std::min(1.f, widest / apart);
            direction = unit(direction * (1.f - share) + onward * share);
        }
    }
    return direction;
}

float ballCamReach(const Ring& next, Vec car)
{
    return std::max(2500.f, length(next.center - car) + 600.f);
}

Vec ballCamSpot(const Ring& next, Vec car, const Arena& arena, const Ring* after)
{
    return ballCamAlong(car, ballCamAim(next, car, after), ballCamReach(next, car), arena);
}

Vec easeAim(Vec from, Vec to, float seconds)
{
    constexpr float settle = .11f, fastest = 4.5f; // Seconds, radians a second.
    const float apart = std::acos(std::clamp(dot(from, to), -1.f, 1.f));
    if (apart < 1e-3f) return to;
    const float step = std::min(apart * (1.f - std::exp(-std::max(0.f, seconds) / settle)), fastest * std::max(0.f, seconds));
    // The part of the target at right angles to the aim is the way to turn. Dead behind, turn level.
    Vec side = to - from * dot(from, to);
    if (length(side) < 1e-4f) side = cross(from, {0.f, 0.f, 1.f});
    if (length(side) < 1e-4f) side = {1.f, 0.f, 0.f};
    return unit(from * std::cos(step) + unit(side) * std::sin(step));
}

Vec ballCamAlong(Vec car, Vec direction, float distance, const Arena& arena)
{
    // Pulled in where that would leave the arena, where the game would move the ball away.
    const auto room = [&](float inset) {
        float most = distance;
        const auto keep = [&](float from, float way, float low, float high) {
            if (way > 1e-4f) most = std::min(most, (high - from) / way);
            else if (way < -1e-4f) most = std::min(most, (low - from) / way);
        };
        keep(car.x, direction.x, arena.ballMin.x + inset, arena.ballMax.x - inset);
        keep(car.y, direction.y, arena.ballMin.y + inset, arena.ballMax.y - inset);
        keep(car.z, direction.z, arena.ballMin.z, arena.ballMax.z);
        if (inset > 0.f) {
            keep(car.x + car.y, direction.x + direction.y, -arena.ballCorner, arena.ballCorner);
            keep(car.x - car.y, direction.x - direction.y, -arena.ballCorner, arena.ballCorner);
        }
        return most;
    };
    // The game draws a ring on any wall within 390 uu of the ball, however small or hidden the ball is. Keep clear of
    // that, unless the car is so close to the wall that the ball would end up on top of it and throw the view around.
    const float clear = room(wallRingInset);
    distance = clear >= 250.f ? clear : std::min(room(0.f), 250.f);
    // Nor inside a column or a platform, which would push it out and swing the view.
    while (distance > 250.f && !arena.clear(car + direction * distance, 100.f)) distance -= 100.f;
    // A close ring beside a wall can leave less room than the preferred distance.
    // A target anywhere along this ray gives the same bearing.
    const Vec spot = car + direction * std::max(0.f, distance);
    return {std::clamp(spot.x, arena.ballMin.x, arena.ballMax.x),
            std::clamp(spot.y, arena.ballMin.y, arena.ballMax.y),
            std::clamp(spot.z, arena.ballMin.z, arena.ballMax.z)};
}

PassResult Session::sample(const CarSweep& car)
{
    if (over_ || rings_.empty()) return {};
    const auto off = crossing(rings_.front(), car);
    if (!off) return {};
    const bool bullseye = bullseyeMatters(options_.mode) && *off <= bullseyeShare;
    const int number = rings_.front().number;
    hit(bullseye);
    PassResult result{bullseye ? Event::bullseye : Event::ring, number, *off};
    if (isRace(options_.mode) && passed_ >= sprintRings) {
        over_ = true;
        result.event = Event::finished;
    }
    return result;
}

Event Session::touch()
{
    if (over_) return Event::none;
    started_ = true;
    ++touches_;
    streak_ = 0;
    switch (options_.mode) {
    case Mode::sprint:
    case Mode::chase:
        // A speedrun: the clock goes back to nothing with the rings.
        elapsed_ = 0.;
        [[fallthrough]];
    case Mode::classic:
        // The run starts over, not the sitting.
        passed_ = bullseyes_ = 0;
        started_ = false;
        lastClockChange_ = 0.;
        backToStart();
        return Event::respawn;
    case Mode::timeAttack:
        remaining_ -= timeAttackRules.failPenalty;
        lastClockChange_ = -timeAttackRules.failPenalty;
        if (remaining_ <= 0.) {
            remaining_ = 0.;
            over_ = true;
            return Event::expired;
        }
        return Event::respawn;
    }
    return Event::none;
}

double Session::clock() const
{
    switch (options_.mode) {
    case Mode::timeAttack: return remaining_;
    default: return elapsed_;
    }
}

int Session::chimeStep() const
{
    // One step up the scale per ring of a streak, holding at the eighth so it never gets shrill.
    return std::clamp(streak_ - 1, 0, 7);
}

Vec noseTo(Vec target, Vec car, Vec velocity)
{
    const Vec gap = target - car;
    const float seconds = std::clamp(length(gap) / std::max(length(velocity), 900.f), .5f, 1.6f);
    const Vec push = (gap * (1.f / seconds) - velocity) * 1.8f + Vec{0.f, 0.f, 650.f};
    return length(push) > 1.f ? unit(push) : unit(gap);
}

bool record(Records& records, const Session& session)
{
    if (!session.ranked()) return false;
    const auto index = static_cast<std::size_t>(std::clamp(static_cast<int>(session.options().difficulty), 0, 2));
    switch (session.options().mode) {
    case Mode::classic:
        if (session.passed() <= records.classicRings[index]) return false;
        records.classicRings[index] = session.passed();
        records.classicScore[index] = session.score();
        return true;
    case Mode::sprint: {
        if (session.passed() < sprintRings) return false;
        auto& best = records.sprintSeconds[index];
        if (best > 0. && session.clock() >= best) return false;
        best = session.clock();
        return true;
    }
    case Mode::timeAttack:
        if (session.elapsed() <= records.timeAttackSeconds) return false;
        records.timeAttackSeconds = session.elapsed();
        records.timeAttackRings = session.passed();
        return true;
    case Mode::chase:
        return false;
    }
    return false;
}

std::string clockText(double seconds, bool tenths)
{
    seconds = std::max(0., seconds);
    char text[32];
    if (tenths) {
        const int total = static_cast<int>(std::floor(seconds * 10. + 1e-6));
        std::snprintf(text, sizeof(text), "%d:%02d.%d", total / 600, total / 10 % 60, total % 10);
    } else {
        const int total = static_cast<int>(std::ceil(seconds - 1e-6));
        std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    }
    return text;
}

} // namespace training::rings
