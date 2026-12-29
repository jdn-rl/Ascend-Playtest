#pragma once

// Chase Your Best: the run being chased, and the one course it was flown on. A saved course keeps the rings
// themselves, so a later change to how courses are laid out cannot break a best. Game-free, like RingsTraining.h.

#include "RingsTraining.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <istream>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace training::rings {

// The car at one moment of a run. Forward and up are unit vectors.
struct GhostSample {
    float at = 0.f; // Seconds from the first ring, where the clock starts.
    Vec position, forward{0.f, 1.f, 0.f}, up{0.f, 0.f, 1.f};
};

struct Ghost {
    std::vector<GhostSample> samples;
    std::array<float, sprintRings> ringTimes{}; // When each ring was passed. The first is always 0.
    float time() const { return ringTimes.back(); }
};

// Writes down the run being flown. A touch starts it over.
class GhostRecorder {
public:
    static constexpr float step = 1.f / 30.f;
    static constexpr float longest = 600.f; // A run this slow keeps its times; its ghost stops here.

    void reset()
    {
        ghost_ = {};
        passed_ = 0;
    }
    void passed(int ring, double seconds)
    {
        if (ring != passed_ + 1 || ring > sprintRings) return;
        ghost_.ringTimes[static_cast<std::size_t>(ring - 1)] = static_cast<float>(seconds);
        passed_ = ring;
    }
    void sample(double seconds, Vec position, Vec forward, Vec up)
    {
        const auto at = static_cast<float>(seconds);
        if (passed_ == 0 || at > longest) return;
        const bool last = passed_ == sprintRings; // The finish is always kept, so the ghost gets there.
        if (!ghost_.samples.empty()) {
            const float since = at - ghost_.samples.back().at;
            if (since <= 0.f || (since < step && !last)) return;
        }
        ghost_.samples.push_back({at, position, forward, up});
    }
    // The finished run, once all of it is in.
    std::optional<Ghost> finished() const
    {
        return passed_ == sprintRings && !ghost_.samples.empty() ? std::optional{ghost_} : std::nullopt;
    }

private:
    Ghost ghost_;
    int passed_ = 0;
};

// Where the ghost is at this moment of the run. Nothing before the clock starts or once it has finished.
inline std::optional<GhostSample> ghostAt(const Ghost& ghost, double seconds)
{
    const auto at = static_cast<float>(seconds);
    const auto& samples = ghost.samples;
    if (samples.empty() || !(at >= samples.front().at) || at > samples.back().at) return std::nullopt;
    const auto after = std::ranges::upper_bound(samples, at, {}, &GhostSample::at);
    if (after == samples.end()) return samples.back();
    const auto& a = *(after - 1);
    const auto& b = *after;
    const float t = (at - a.at) / std::max(1e-5f, b.at - a.at);
    const auto mix = [t](Vec from, Vec to) { return from + (to - from) * t; };
    // Halfway through turning right round there is no direction between the two, so the nearer one is kept.
    const auto turn = [&](Vec from, Vec to) {
        const Vec way = mix(from, to);
        return length(way) > .05f ? unit(way) : t < .5f ? from : to;
    };
    return GhostSample{at, mix(a.position, b.position), turn(a.forward, b.forward), turn(a.up, b.up)};
}

// How far behind the best a run was at a ring, in seconds. Below 0 is ahead.
inline double gapAt(const Ghost& best, int ring, double seconds)
{
    return seconds - best.ringTimes[static_cast<std::size_t>(std::clamp(ring, 1, sprintRings) - 1)];
}

inline std::string gapText(double gap)
{
    // Rounded first, so a hair either way does not read "0.00 behind".
    const int hundredths = static_cast<int>(std::lround(std::abs(gap) * 100.));
    if (hundredths == 0) return "Level";
    char text[32];
    std::snprintf(text, sizeof(text), "%d.%02d %s", hundredths / 100, hundredths % 100, gap < 0. ? "ahead" : "behind");
    return text;
}

// A plain car drawn as lines, sized to a standard hitbox and turned the way the ghost is facing.
using GhostLine = std::pair<Vec, Vec>;
inline std::array<GhostLine, 21> ghostOutline(const GhostSample& car)
{
    struct Corner { float x, z, half; }; // Along the car, up from its origin, and half the width there.
    constexpr std::array<Corner, 7> side{{{73.f, -6.f, 40.f}, {73.f, 9.f, 38.f}, {30.f, 20.f, 38.f}, {8.f, 38.f, 27.f},
                                          {-26.f, 38.f, 27.f}, {-45.f, 24.f, 38.f}, {-45.f, -6.f, 40.f}}};
    const Vec forward = unit(car.forward);
    const Vec right = unit(cross(car.up, forward));
    const Vec up = cross(forward, right);
    const auto at = [&](const Corner& c, float way) {
        return car.position + forward * c.x + right * (c.half * way) + up * c.z;
    };
    std::array<GhostLine, 21> lines{};
    std::size_t n = 0;
    for (std::size_t i = 0; i < side.size(); ++i) {
        const auto& next = side[(i + 1) % side.size()];
        lines[n++] = {at(side[i], -1.f), at(next, -1.f)};
        lines[n++] = {at(side[i], 1.f), at(next, 1.f)};
        lines[n++] = {at(side[i], -1.f), at(side[i], 1.f)};
    }
    return lines;
}

// The ghost as a see-through copy of the player's car: a body, its glass and four wheels, each a convex solid of its
// own. A Fennec is drawn boxy and anything else as an Octane, the two shapes players drive here.
struct GhostFace { std::array<Vec, 3> at; Vec normal; };
struct GhostPart { std::vector<GhostFace> faces; std::array<float, 3> color{}; Vec center; };
inline std::vector<GhostPart> ghostCar(const GhostSample& car, bool fennec, const std::array<float, 3>& paint)
{
    struct Point { float x, z; }; // Along the car and up from its origin.
    const Vec forward = unit(car.forward);
    const Vec right = unit(cross(car.up, forward));
    const Vec up = cross(forward, right);
    const auto at = [&](Point p, float across) { return car.position + forward * p.x + right * across + up * p.z; };
    // A convex outline given thickness across the car.
    const auto solid = [&](const std::vector<Point>& outline, float from, float to, std::array<float, 3> color) {
        GhostPart part;
        part.color = color;
        Point middle{};
        for (const auto& p : outline) middle = {middle.x + p.x / outline.size(), middle.z + p.z / outline.size()};
        part.center = at(middle, (from + to) * .5f);
        for (std::size_t i = 1; i + 1 < outline.size(); ++i) {
            part.faces.push_back({{at(outline[0], from), at(outline[i], from), at(outline[i + 1], from)}, right * -1.f});
            part.faces.push_back({{at(outline[0], to), at(outline[i], to), at(outline[i + 1], to)}, right});
        }
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Point a = outline[i], b = outline[(i + 1) % outline.size()];
            Vec normal = forward * (b.z - a.z) + up * (a.x - b.x);
            const Vec out = forward * ((a.x + b.x) * .5f - middle.x) + up * ((a.z + b.z) * .5f - middle.z);
            if (dot(normal, out) < 0.f) normal = normal * -1.f;
            normal = unit(normal);
            part.faces.push_back({{at(a, from), at(b, from), at(b, to)}, normal});
            part.faces.push_back({{at(a, from), at(b, to), at(a, to)}, normal});
        }
        return part;
    };
    const float half = fennec ? 36.f : 34.f;
    const std::array<float, 3> glass{paint[0] * .3f + .22f, paint[1] * .3f + .28f, paint[2] * .3f + .36f};
    std::vector<GhostPart> parts;
    parts.push_back(solid(fennec
        ? std::vector<Point>{{58.f, -5.f}, {62.f, 9.f}, {42.f, 16.f}, {-48.f, 20.f}, {-52.f, 12.f}, {-52.f, -5.f}}
        : std::vector<Point>{{58.f, -5.f}, {62.f, 3.f}, {44.f, 12.f}, {-45.f, 19.f}, {-52.f, 12.f}, {-52.f, -5.f}},
        -half, half, paint));
    parts.push_back(solid(fennec
        ? std::vector<Point>{{30.f, 17.f}, {15.f, 36.f}, {-44.f, 36.f}, {-48.f, 20.f}}
        : std::vector<Point>{{26.f, 14.f}, {2.f, 31.f}, {-28.f, 31.f}, {-43.f, 19.f}},
        6.f - half, half - 6.f, glass));
    constexpr std::array<float, 3> tyre{.08f, .08f, .1f};
    for (const float x : {39.f, -34.f}) {
        std::vector<Point> wheel;
        for (int i = 0; i < 12; ++i) {
            const float turn = 6.2831853f * i / 12.f;
            wheel.push_back({x + 14.f * std::cos(turn), -3.f + 14.f * std::sin(turn)});
        }
        parts.push_back(solid(wheel, half - 3.f, half + 10.f, tyre));
        parts.push_back(solid(wheel, -half - 10.f, 3.f - half, tyre));
    }
    return parts;
}

// How strongly the ghost is drawn. It clears away when it is on top of the player's car or right by the camera,
// where it would hide the next ring.
inline float ghostStrength(Vec ghost, Vec car, Vec eye)
{
    const auto clear = [](float distance, float none, float full) {
        return std::clamp((distance - none) / (full - none), 0.f, 1.f);
    };
    return std::min(clear(length(ghost - car), 120.f, 420.f), clear(length(ghost - eye), 200.f, 520.f));
}

// Each Difficulty and Boost has a course of its own. So does each shape of arena, since a course laid for one
// may run through the walls of another. Standard arenas all share one.
struct ChaseKey {
    std::string room;
    Difficulty difficulty = Difficulty::easy;
    Boost boost = Boost::unlimited;
    bool operator==(const ChaseKey&) const = default;
};

// The name a course is saved under. These are in the save file, so they must not change.
inline std::string roomName(const Arena& arena)
{
    const std::array<std::pair<const Arena*, const char*>, 16> rooms{{{&sky, "standard"}, {&compact, "compact"},
        {&wide, "wide"}, {&throwback, "throwback"}, {&octagon, "octagon"}, {&hexagon, "hexagon"},
        {&irregular, "irregular"}, {&corridor, "corridor"}, {&donut, "donut"}, {&pillars, "circlepillars"},
        {&hourglass, "hourglass"}, {&barricade, "barricade"}, {&colossus, "colossus"}, {&quadron, "quadron"},
        {&carbon, "carbon"}, {&calavera, "calavera"}}};
    for (const auto& [room, name] : rooms)
        if (room == &arena) return name;
    return "standard";
}

struct ChaseCourse {
    ChaseKey key;
    Layout layout;
    std::optional<Ghost> best;
};

class ChaseBook {
public:
    static constexpr std::size_t maximum = 16 * 3 * 2;

    const std::vector<ChaseCourse>& courses() const { return courses_; }
    const ChaseCourse* find(const ChaseKey& key) const
    {
        const auto at = std::ranges::find(courses_, key, &ChaseCourse::key);
        return at == courses_.end() ? nullptr : &*at;
    }
    // A new course for this setting, in place of any before it. The best goes with the old one.
    void lay(const ChaseKey& key, Layout layout)
    {
        clear(key);
        courses_.push_back({key, std::move(layout), std::nullopt});
    }
    void clear(const ChaseKey& key) { std::erase_if(courses_, [&](const ChaseCourse& c) { return c.key == key; }); }
    // A finished run. It becomes the one to chase if it is the first, or faster.
    bool finish(const ChaseKey& key, Ghost run)
    {
        const auto at = std::ranges::find(courses_, key, &ChaseCourse::key);
        if (at == courses_.end() || (at->best && run.time() >= at->best->time())) return false;
        at->best = std::move(run);
        return true;
    }

private:
    friend ChaseBook readChase(std::istream&);
    std::vector<ChaseCourse> courses_;
};

inline void writeChase(std::ostream& out, const ChaseBook& book)
{
    const auto vec = [&](Vec v) { out << ' ' << v.x << ' ' << v.y << ' ' << v.z; };
    out << std::setprecision(9) << "rings-chase-v1 " << book.courses().size() << '\n';
    for (const auto& course : book.courses()) {
        out << course.key.room << ' ' << static_cast<int>(course.key.difficulty) << ' ' << static_cast<int>(course.key.boost);
        vec(course.layout.start.position);
        vec(course.layout.start.forward);
        out << '\n';
        for (const auto& ring : course.layout.rings) {
            out << ring.radius;
            vec(ring.center);
            vec(ring.normal);
            out << '\n';
        }
        out << (course.best ? course.best->samples.size() : 0) << '\n';
        if (!course.best) continue;
        for (const float at : course.best->ringTimes) out << at << ' ';
        out << '\n';
        for (const auto& s : course.best->samples) {
            out << s.at;
            vec(s.position);
            vec(s.forward);
            vec(s.up);
            out << '\n';
        }
    }
}

// Reads what writeChase wrote. A damaged course ends the list there, and the ones before it are kept.
inline ChaseBook readChase(std::istream& in)
{
    ChaseBook book;
    std::string marker;
    std::size_t count = 0;
    if (!(in >> marker >> count) || marker != "rings-chase-v1" || count > ChaseBook::maximum) return book;
    const auto inside = [](float v) { return std::isfinite(v) && std::abs(v) < 20000.f; };
    const auto vec = [&](Vec& v) { return static_cast<bool>(in >> v.x >> v.y >> v.z) && inside(v.x) && inside(v.y) && inside(v.z); };
    const auto way = [&](Vec& v) { return vec(v) && std::abs(length(v) - 1.f) < .05f; };
    for (std::size_t i = 0; i < count; ++i) {
        ChaseCourse course;
        int difficulty = 0, boost = 0;
        if (!(in >> course.key.room >> difficulty >> boost) || difficulty < 0 || difficulty > 2 || boost < 0 || boost > 1
            || !vec(course.layout.start.position) || !way(course.layout.start.forward)) break;
        course.key.difficulty = static_cast<Difficulty>(difficulty);
        course.key.boost = static_cast<Boost>(boost);
        bool good = !book.find(course.key);
        for (int number = 1; good && number <= sprintRings; ++number) {
            Ring ring{{}, {}, 0.f, number};
            good = static_cast<bool>(in >> ring.radius) && ring.radius > 20.f && ring.radius < 2000.f && vec(ring.center) && way(ring.normal);
            course.layout.rings.push_back(ring);
        }
        std::size_t samples = 0;
        constexpr auto most = static_cast<std::size_t>(GhostRecorder::longest / GhostRecorder::step) + 2;
        if (!good || !(in >> samples) || samples > most) break;
        if (samples) {
            Ghost ghost;
            for (std::size_t n = 0; good && n < ghost.ringTimes.size(); ++n)
                good = static_cast<bool>(in >> ghost.ringTimes[n]) && std::isfinite(ghost.ringTimes[n])
                    && (n == 0 ? ghost.ringTimes[n] == 0.f : ghost.ringTimes[n] >= ghost.ringTimes[n - 1]);
            good = good && ghost.time() > 0.f;
            for (std::size_t n = 0; good && n < samples; ++n) {
                GhostSample s;
                good = static_cast<bool>(in >> s.at) && std::isfinite(s.at) && s.at >= 0.f
                    && (ghost.samples.empty() || s.at > ghost.samples.back().at) && vec(s.position) && way(s.forward) && way(s.up);
                ghost.samples.push_back(s);
            }
            if (!good) break;
            course.best = std::move(ghost);
        }
        book.courses_.push_back(std::move(course));
    }
    return book;
}

} // namespace training::rings
