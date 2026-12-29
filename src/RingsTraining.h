#pragma once

// Rings: fly through a course of rings without touching anything. Classic is an endless streak,
// Ring Race is a speedrun to 20 rings, Time Attack lasts as long as its clock does, and Chase Your Best is a
// 20 ring race on one course that stays the same (see RingsGhost.h for the run being chased).
// Everything here is game-free so the rules, the course and the scoring can be tested on their own.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace training::rings {

struct Vec {
    float x = 0.f, y = 0.f, z = 0.f;
    friend constexpr Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend constexpr Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend constexpr Vec operator*(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }
    bool operator==(const Vec&) const = default;
};
constexpr float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec v) { return std::sqrt(dot(v, v)); }
inline Vec unit(Vec v)
{
    const float n = length(v);
    return n > 1e-5f ? v * (1.f / n) : Vec{0.f, 1.f, 0.f};
}

enum class Mode { classic, sprint, timeAttack, chase };
enum class Difficulty { easy, intermediate, advanced };
enum class Boost { unlimited, refill };

// Chase Your Best is last, so that leaving it out of the menu is a matter of showing one fewer.
inline constexpr std::array<const char*, 4> modeNames{"Classic", "Ring Race", "Time Attack", "Chase Your Best"};
inline constexpr std::array<const char*, 3> difficultyNames{"Easy", "Intermediate", "Advanced"};
inline constexpr std::array<const char*, 2> boostNames{"Unlimited", "Refill on Ring"};
// Percent of the game's own speed. Only full speed sets records.
inline constexpr int slowestSpeed = 25, speedStep = 5; // As in Freeplay.
constexpr int nearestSpeed(int percent) { return std::clamp((percent + speedStep / 2) / speedStep * speedStep, slowestSpeed, 100); }

// Home tile and the summary's icon slot. Freeplay already uses 8.
inline constexpr int glyph = 11;
inline constexpr int warmupTarget = 7;
inline constexpr int sprintRings = 20;
// Both race to sprintRings against the clock.
constexpr bool isRace(Mode mode) { return mode == Mode::sprint || mode == Mode::chase; }

struct Options {
    Mode mode = Mode::classic;
    Difficulty difficulty = Difficulty::easy;
    Boost boost = Boost::unlimited;
    int speed = 100;
    bool operator==(const Options&) const = default;
};
// Whether Play goes on with the run being flown. Chase Your Best has a course for each setting, so there a new one
// is a new run.
constexpr bool sameRun(const Options& chosen, const Options& flown)
{
    return chosen.mode == flown.mode && (chosen.mode != Mode::chase || chosen == flown);
}

// How hard the course is. Time Attack moves smoothly between the presets as the run goes on.
struct Tuning {
    float radius;      // Ring radius, uu.
    float spacingMin;  // Distance between ring centers, uu.
    float spacingMax;
    float maxTurn;     // Largest change of heading between two rings, degrees.
    float maxClimb;    // Steepest climb or dive of the path, degrees.
    float bend;        // The sharpest turn the path takes by choice, degrees. Walls may ask for a little more.
    float rise;        // How far it climbs and dives around the middle height, uu.
    float sharpness;   // The least of a bend it takes, as a share: above 0 it rarely flies straight and swings faster.
    float weave;       // 0 wanders in long bends; 1 snakes up and down the arena, turning one way and then the other.
    float step;        // The most one ring sits above or below the one before, uu. One tank has to cover the climb.
};

inline constexpr std::array<Tuning, 3> presets{{
    {430.f, 1250.f, 1500.f, 36.f, 14.f, 24.f, 260.f, 0.f, 0.f, 420.f},
    {280.f, 1150.f, 1550.f, 76.f, 24.f, 58.f, 360.f, 0.f, 1.f, 420.f},
    {176.f, 1100.f, 1500.f, 105.f, 44.f, 66.f, 480.f, .65f, 1.f, 450.f},
}};

constexpr Tuning blend(const Tuning& a, const Tuning& b, float t)
{
    const auto mix = [t](float x, float y) { return x + (y - x) * t; };
    return {mix(a.radius, b.radius), mix(a.spacingMin, b.spacingMin), mix(a.spacingMax, b.spacingMax),
            mix(a.maxTurn, b.maxTurn), mix(a.maxClimb, b.maxClimb), mix(a.bend, b.bend),
            mix(a.rise, b.rise), mix(a.sharpness, b.sharpness), mix(a.weave, b.weave), mix(a.step, b.step)};
}

// Time Attack: 0 at the start, the Intermediate preset at 1 and Advanced at 2.
float timeAttackLevel(int rings, double seconds);
Tuning tuningAt(const Options& options, float level);

// Passing through this share of the radius around the center is a bullseye.
inline constexpr float bullseyeShare = .38f;

struct TimeAttackRules {
    double start = 30.;
    double perRing = 2.5;
    double bullseyeBonus = 1.5;
    double failPenalty = 5.;
};
inline constexpr TimeAttackRules timeAttackRules{};
// Boost a ring gives back in Refill on Ring, out of 100. The first ring of a run fills the tank.
inline constexpr float ringRefill = 45.f;
inline constexpr int classicRingPoints = 100, classicBullseyePoints = 50;

// The air a course is laid in. Every run starts with the car on the floor.
enum class ArenaShape { box, octagon, hexagon, donut };

// Something standing on a map, as a box.
struct Solid { float x0, y0, x1, y1, bottom, top; };
// The web drawn for a map: gates in the air, each with the direction it is flown through, and the ways between them.
// A run picks its own way from gate to gate.
struct Gate { Vec at; float x, y; }; // ...and the unit direction, flat.
// The curve from gate a to gate b: flown through a forward (1) or back (-1), and the same at b. Its handles reach these
// percentages of the flat distance between the two.
struct Way { std::uint8_t a, b; std::int8_t forwardA, forwardB; std::uint8_t handleA, handleB; };
// Where a run can begin: a car on the floor at the spot (its height is not read), behind a gate and facing through it.
struct Start { Vec spot; std::uint8_t gate; std::int8_t forward; };
struct Network {
    std::span<const Gate> gates;
    std::span<const Way> ways;
    std::span<const Start> starts;
};

struct Arena {
    Vec boundsMin, boundsMax;  // Where ring centers may go.
    float floorZ;              // Where a car rests on the floor.
    float minCarZ;             // Mid-run respawns stay above this, clear of the floor.
    float maxCarZ;             // ...and below this, clear of the ceiling.
    float startX;              // How far off the middle the start is, to one side; each course adds up to 200 uu.
    float middleZ;               // The height the course climbs and dives around.
    Vec ballMin, ballMax;        // Where the hidden Ball Cam ball may be parked.
    float scale;                 // Ring spacing, as a share of the preset's. A smaller arena needs closer rings.
    ArenaShape shape = ArenaShape::box;
    float apothem = 0.f;         // Outer half-span for octagon/hexagon, or outer radius for donut.
    float innerRadius = 0.f;     // Exclusion radius for the donut center.
    float ballCorner = 7500.f;   // The ball's |x| + |y| stays under this, clear of the slanted corner walls.
    std::span<const Solid> solids{};
    Network web{};                     // With one, rings find their way through it instead of wandering.
    float corner = 1e9f;              // Ring centers keep |x| + |y| under this.
    float lostZ = -1e9f;              // A car below this has fallen off the map.

    bool contains(float x, float y, float margin = 0.f) const;
    bool segmentClear(Vec a, Vec b, float margin = 0.f) const;
    bool clear(Vec point, float margin) const; // At least this far from everything solid.
};

// Standard stadiums, which all share these sizes.
inline constexpr Arena sky{
    {-3400.f, -4400.f, 560.f}, {3400.f, 4400.f, 1480.f},
    17.05f, 260.f, 1800.f,
    2750.f, 1000.f,
    {-3900.f, -4900.f, 110.f}, {3900.f, 4900.f, 1500.f}, // Kept well under the ceiling, where the game would mark it.
    1.f,
};

// Special maps, whose walls, ceiling and props vary: a tighter, lower course that also fits Hoops
// (about 5,900 wide, 7,100 long and 1,800 high). The ball stays high enough not to drop through a hoop.
inline constexpr Arena compact{
    {-2550.f, -3400.f, 500.f}, {2550.f, 3400.f, 1350.f},
    17.05f, 260.f, 1600.f,
    2150.f, 850.f,
    {-2800.f, -3450.f, 450.f}, {2800.f, 3450.f, 1700.f},
    .78f,
};

// Bigger 4v4 / Quads arenas (~15% wider, longer and taller than standard): more room and wider ring spacing.
inline constexpr Arena wide{
    {-4000.f, -5100.f, 580.f}, {4000.f, 5100.f, 1750.f},
    17.05f, 260.f, 2050.f,
    3200.f, 1150.f,
    {-4500.f, -5600.f, 110.f}, {4500.f, 5600.f, 1800.f},
    1.12f, ArenaShape::box, 0.f, 0.f, 8700.f,
};

// Throwback Stadium / Hockey: standard width, longer pitch with freestanding goals at y = +-5120 (roof z ~642).
inline constexpr Arena throwback{
    {-3400.f, -5150.f, 720.f}, {3400.f, 5150.f, 1520.f},
    17.05f, 260.f, 1800.f,
    2750.f, 1100.f,
    {-3900.f, -5700.f, 110.f}, {3900.f, 5700.f, 1500.f},
    1.05f,
};

// Starbase ARC & Labs Octagon: wide octagonal arena (~9,600 across flats).
inline constexpr Arena octagon{
    {-3900.f, -3900.f, 560.f}, {3900.f, 3900.f, 1480.f},
    17.05f, 260.f, 1800.f,
    2900.f, 1000.f,
    {-3300.f, -3300.f, 110.f}, {3300.f, 3300.f, 1500.f},
    1.f, ArenaShape::octagon, 3900.f, 0.f,
};

// Dropshot (Core 707): wide hexagonal arena (~9,100 across flats, ~10,500 across points).
inline constexpr Arena hexagon{
    {-3850.f, -4440.f, 560.f}, {3850.f, 4440.f, 1480.f},
    17.05f, 260.f, 1800.f,
    2750.f, 1000.f,
    {-3200.f, -3200.f, 110.f}, {3200.f, 3200.f, 1500.f},
    .96f, ArenaShape::hexagon, 3850.f, 0.f,
};

// Standard-scale non-standard maps with raised sides, ramps, or banked walls
// (Wasteland, Neo Tokyo Underpass, Cosmic, Double Goal, Basin, Galleon, Holyfield).
inline constexpr Arena irregular{
    {-3300.f, -4300.f, 640.f}, {3300.f, 4300.f, 1520.f},
    17.05f, 320.f, 1800.f,
    2650.f, 1060.f,
    {-3800.f, -4800.f, 160.f}, {3800.f, 4800.f, 1500.f},
    1.f,
};

// Labs Corridor: narrower width, long field.
inline constexpr Arena corridor{
    {-2250.f, -4600.f, 560.f}, {2250.f, 4600.f, 1480.f},
    17.05f, 260.f, 1800.f,
    1750.f, 1000.f,
    {-2500.f, -4900.f, 110.f}, {2500.f, 4900.f, 1500.f},
    .65f,
};

// Labs Utopia Retro: circular/donut track around a central wall.
inline constexpr Arena donut{
    {-3400.f, -4200.f, 560.f}, {3400.f, 4200.f, 1480.f},
    17.05f, 260.f, 1800.f,
    2750.f, 1000.f,
    {-3600.f, -4200.f, 110.f}, {3600.f, 4200.f, 1500.f},
    .95f, ArenaShape::donut, 3600.f, 1650.f,
};

} // namespace training::rings

#include "RingsRoutes.h"

namespace training::rings {

// The maps with flight lines of their own. The columns reach the roof on the walled ones.
constexpr Arena columnMap(float scale, std::span<const Solid> solids, const Network& web)
{
    return {.boundsMin = {-3600.f, -3700.f, 500.f}, .boundsMax = {3600.f, 3700.f, 1650.f},
            .floorZ = 17.05f, .minCarZ = 260.f, .maxCarZ = 1850.f, .startX = 2750.f, .middleZ = 1000.f,
            .ballMin = {-3550.f, -3650.f, 110.f}, .ballMax = {3550.f, 3650.f, 1700.f}, .scale = scale,
            .ballCorner = 5900.f, .solids = solids, .web = web, .corner = 6000.f};
}
inline constexpr Arena pillars = columnMap(.8f, routes::pillarsSolids, routes::pillarsWeb);
inline constexpr Arena hourglass = columnMap(.72f, routes::hourglassSolids, routes::hourglassWeb);
inline constexpr Arena barricade = columnMap(.7f, routes::barricadeSolids, routes::barricadeWeb);
inline constexpr Arena colossus = columnMap(.68f, routes::colossusSolids, routes::colossusWeb);

// Knockout: platforms in open air, with no walls or roof. Courses go far past their edges and below them.
// floorZ is where a car rests on the platform the run starts from.
constexpr Arena openMap(float floorZ, float reach, std::span<const Solid> solids, const Network& web)
{
    return {.boundsMin = {-reach, -reach, 400.f}, .boundsMax = {reach, reach, 3500.f},
            .floorZ = floorZ, .minCarZ = 200.f, .maxCarZ = 5000.f, .startX = 2750.f, .middleZ = 1800.f,
            .ballMin = {-reach - 800.f, -reach - 800.f, 200.f}, .ballMax = {reach + 800.f, reach + 800.f, 3800.f},
            .scale = 1.15f, .ballCorner = 4.f * reach, .solids = solids, .web = web, .lostZ = -400.f};
}
inline constexpr Arena quadron = openMap(1041.f, 7600.f, routes::quadronSolids, routes::quadronWeb);
inline constexpr Arena carbon = openMap(1297.f, 7600.f, routes::carbonSolids, routes::carbonWeb);
inline constexpr Arena calavera = openMap(835.f, 8400.f, routes::calaveraSolids, routes::calaveraWeb);

// The volume for a map, by its package name. Standard stadiums take the sky; an unknown special map the tightest.
inline const Arena& arenaFor(std::string_view map, bool special)
{
    if (!special) return sky;
    std::string id;
    for (const char c : map) id += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto starts = [&](std::string_view prefix) { return id.rfind(prefix, 0) == 0; };
    if (starts("labs_4v4_")) return wide;
    if (starts("throwback")) return throwback;
    if (starts("arc_") || starts("labs_octagon")) return octagon;
    if (starts("shattershot")) return hexagon;
    if (starts("ko_quadron")) return quadron;
    if (starts("ko_carbon")) return carbon;
    if (starts("ko_calavera")) return calavera;
    if (starts("labs_corridor")) return corridor;
    if (starts("labs_utopia")) return donut;
    if (starts("labs_circlepillars")) return pillars;
    if (starts("labs_pillarglass")) return hourglass;
    if (starts("labs_pillarheat")) return barricade;
    if (starts("labs_pillarwings")) return colossus;
    if (starts("wasteland") || starts("neotokyo") || starts("labs_underpass") || starts("labs_cosmic")
        || starts("labs_doublegoal") || starts("labs_basin") || starts("labs_galleon") || starts("labs_holyfield"))
        return irregular;
    return compact;
}

// How far the car may get from the stretch of course it is flying before it counts as lost.
inline constexpr float strayDistance = 1500.f;

struct Ring {
    Vec center;
    Vec normal; // The way the course runs through it.
    float radius;
    int number; // 1 for the first ring of the run.
};

// Where a start or respawn puts the car. A respawn is before the ring, facing it and already moving.
struct Pose {
    Vec position;
    Vec forward;
    Vec velocity;
};

// A whole course laid out ahead of time, for a mode that flies the same one again.
struct Layout {
    Pose start;
    std::vector<Ring> rings;
};

enum class Event { none, ring, bullseye, finished, respawn, expired };

struct PassResult {
    Event event = Event::none;
    int ring = 0;          // The ring passed.
    float offCenter = 0.f; // 0 at the center, 1 on the rim.
};

// Rings wander around the arena, bending left and right at random, so no two stretches of a run look alike. Every
// ring keeps the path able to turn away from the walls within the preset's turn, so it never has to double back.
class Course {
public:
    Course(const Arena& arena, std::uint32_t seed);
    void reset(std::uint32_t seed);
    // Builds the next ring with this tuning. The first ring sits straight ahead of the start.
    Ring build(const Tuning& tuning);
    // On the floor behind the first ring, facing it.
    Pose start() const;
    // A seed for the next course of the same sitting.
    std::uint32_t draw() { return static_cast<std::uint32_t>(rng_()); }
    const Arena& arena() const { return arena_; }
    std::uint32_t seed() const { return seed_; }

private:
    Ring follow(const Tuning& tuning, int index);
    void extend(float distance); // For a map with a web: adds to the way through it until it reaches this far.
    Vec along(float distance) const; // A point on that way.
    Vec point(float distance, float drift, const Tuning& tuning) const; // ...strayed from as this run does.

    const Arena& arena_;
    std::uint32_t seed_ = 0;
    std::mt19937 rng_;
    Vec last_{};
    float startX_ = 0.f;
    float firstZ_ = 0.f;  // The first ring's height (before it is built, only its share of chance)...
    float lean_ = 0.f;    // ...and which way the run sets off, radians.
    float heading_ = 0.f; // The way the path points at the last ring, radians.
    float turn_ = 0.f;    // How much it turned there.
    float lane_ = 1.f;    // Which way along the arena a weaving path is heading...
    float side_ = 1.f;    // ...and which side of that line its current S-bend is on.
    float bend_ = 0.f;    // The turn it is drifting toward...
    int hold_ = 0;        // ...for this many more rings.
    std::array<float, 2> phase_{};
    float escape_ = 0.f;     // The tightest wall turn's circle used so far, uu...
    float escapeStep_ = 0.f; // ...and the spacing it was flown at.
    float travelled_ = 0.f;
    int built_ = 0;
    // For a map with a web: this run's way through it, finely stepped, and the distance along it to each step...
    std::vector<Vec> path_;
    std::vector<float> marks_;
    std::mt19937 pick_;           // ...chosen by its own dice, so a seed flies the same way at every difficulty...
    int gate_ = 0, forward_ = 1;  // ...the gate it has reached, and which way through...
    std::vector<int> seen_;       // ...and when each gate was last visited.
    int visits_ = 0;
    Vec spot_{};                  // ...its start spot...
    std::array<float, 4> drift_{}; // ...how this run strays from it...
    float flown_ = 0.f;           // ...how far along it the last ring is...
    Vec way_{};                   // ...and the way there from the one before.
};

// Whether the swept segment from a to b went through the ring, and how close to the center.
inline std::optional<float> crossing(const Ring& ring, Vec a, Vec b)
{
    const float sa = dot(a - ring.center, ring.normal);
    const float sb = dot(b - ring.center, ring.normal);
    // Either way through counts; a car that overshoots may loop back.
    if ((sa < 0.f) == (sb < 0.f) || sa == sb) return std::nullopt;
    const float t = sa / (sa - sb);
    const Vec at = a + (b - a) * t;
    const float off = length(at - ring.center);
    if (!std::isfinite(off) || off > ring.radius) return std::nullopt;
    return off / ring.radius;
}

// When a ring is tested: as the car's nose, run ahead, reaches it, so the chime is heard as the nose gets there.
// The sound alone takes 39 ms in XAudio2 on the play machine, before SteelSeries Sonar and a wireless headset.
inline constexpr float noseReach = 75.f, passLead = .1f;
inline Vec passPoint(Vec position, Vec forward, Vec velocity) { return position + forward * noseReach + velocity * passLead; }

// The car's hitbox around its middle: its axes and half sizes. All zero is a point.
struct Hitbox {
    Vec forward{}, right{}, up{};
    Vec half{};
    // How far the box reaches from its middle in a direction.
    float reach(Vec way) const
    {
        return std::abs(dot(way, forward)) * half.x + std::abs(dot(way, right)) * half.y + std::abs(dot(way, up)) * half.z;
    }
};

// One tick of the car: the pass point (which times a ring) and the middle of the car (which decides it).
struct CarSweep { Vec leadFrom, leadTo, middleFrom, middleTo, velocity; Hitbox box{}; };

// Whether any part of the car's hitbox went through the ring, and how close its middle came to the center (over 1
// when only an edge of the car got in). The ring's edge is the outer edge of the drawn tube.
std::optional<float> crossing(const Ring& ring, const CarSweep& car);

// The pose for a respawn in front of ring, distance uu back along its approach.
Pose approach(const Ring& ring, float distance = 900.f, float speed = 1100.f);

class Session {
public:
    static constexpr int lookahead = 5;

    // Chase Your Best flies the layout it is given, or lays one out from the seed. The other modes have none.
    Session(Options options, std::uint32_t seed, const Arena& arena = sky, std::optional<Layout> layout = std::nullopt);

    // Runs the clock once the first ring is passed. Returns expired once when Time Attack's clock runs out.
    Event advance(double seconds);
    // The car moved from a to b this tick.
    PassResult sample(const CarSweep& car);
    PassResult sample(Vec a, Vec b) { return sample({a, b, a, b, {}}); } // A point that is its own middle.
    // Whether the car has left the next ring far behind, or gone nowhere near it.
    bool strayed(Vec car) const;
    // The car touched something or left the course. Classic and Ring Race start over from the floor on a new course,
    // losing the count; Ring Race also resets its clock. Chase Your Best does the same but keeps its course.
    // Time Attack costs time.
    Event touch();
    // From the beginning, on a course from this seed. Chase Your Best keeps the course it has.
    void restart(std::uint32_t seed);
    // Chase Your Best: from the beginning on a course of its own from this seed.
    void newCourse(std::uint32_t seed);
    const std::optional<Layout>& layout() const { return layout_; }
    // New Difficulty or Boost for the run being flown. A difficulty changed after the first ring leaves the run
    // unranked until it starts over, and so does any part of it flown slowed down. The mode stays: a new mode is a new
    // session. So is a new Difficulty or Boost in Chase Your Best, which has a course for each.
    void adjust(Difficulty difficulty, Boost boost, int speed = 100);
    bool ranked() const { return ranked_; }

    const Options& options() const { return options_; }
    const Arena& arena() const { return course_.arena(); }
    const std::deque<Ring>& rings() const { return rings_; }
    const Ring& next() const { return rings_.front(); }
    Pose start() const { return layout_ ? layout_->start : course_.start(); }
    // The start after going back to it. Otherwise just before the next ring, pulled closer when the full run-up
    // would start near the floor or ceiling or outside the arena.
    Pose respawnPose() const;
    // Whether a ring has been passed since the car was last on the start spot. Until then wheels may be down.
    bool airborne() const { return airborne_; }

    bool over() const { return over_; }
    // The clock starts at the first ring.
    bool started() const { return started_; }
    int passed() const { return passed_; }
    int bullseyes() const { return bullseyes_; }
    int touches() const { return touches_; }
    int streak() const { return streak_; }
    int bestStreak() const { return bestStreak_; }
    int score() const { return passed_ * classicRingPoints + bullseyes_ * classicBullseyePoints; }
    // Ring Race counts up; Time Attack counts down.
    double clock() const;
    double elapsed() const { return elapsed_; }
    double remaining() const { return remaining_; }
    float level() const { return level_; }
    // Semitones the chime climbs on this streak. Starts at 0 and steps every few rings to a ceiling.
    int chimeStep() const;
    // Last change to the clock, for the HUD: positive for time given, negative for time lost.
    double lastClockChange() const { return lastClockChange_; }

private:
    Tuning tuning() const;
    void fill();
    void hit(bool bullseye);
    void backToStart();

    Options options_;
    Course course_;
    std::optional<Layout> layout_;
    std::deque<Ring> rings_;
    Vec from_{}; // The last ring passed, or the start.
    double elapsed_ = 0.;
    double remaining_ = 0.;
    double lastClockChange_ = 0.;
    float level_ = 0.f;
    int passed_ = 0, bullseyes_ = 0, touches_ = 0, streak_ = 0, bestStreak_ = 0;
    bool started_ = false;
    bool over_ = false;
    bool airborne_ = false;
    bool ranked_ = true;
};

// How strongly the ring offset rings ahead of the next one is drawn. The next ring is in the Ring Color and
// the ones after it are white, as in the game's own Aerial Targets, only a little fainter the farther they are.
constexpr float fadeAhead(int offset)
{
    constexpr std::array<float, Session::lookahead> fade{1.f, .9f, .75f, .6f, .45f};
    return offset < 0 || offset >= Session::lookahead ? 0.f : fade[static_cast<std::size_t>(offset)];
}

// Where to park the hidden ball so Ball Cam looks through the next ring: on the line from the car to it, past
// it and inside the arena. Close to the ring it aims a little beyond, so the view does not swing as the car goes through.
// With `after`, the aim drifts from the next ring toward the one behind it as the car closes in.
Vec ballCamSpot(const Ring& next, Vec car, const Arena& arena = sky, const Ring* after = nullptr);
// The same as a direction, and how far along it the ball would like to be.
Vec ballCamAim(const Ring& next, Vec car, const Ring* after = nullptr);
float ballCamReach(const Ring& next, Vec car);
// Taken off the ball's box on every side, so the walls do not mark it. Seen in game on December 21, 2026.
inline constexpr float wallRingInset = 230.f;
// A spot that far from the car along a direction, pulled in to stay inside the arena.
Vec ballCamAlong(Vec car, Vec direction, float distance, const Arena& arena = sky);
// Where the nose should point to fly through a spot: toward it, against the drift the car already has, and up against
// gravity. The stick guide shows the push that gets it there.
Vec noseTo(Vec target, Vec car, Vec velocity);
// One frame of Ball Cam turning from where it aims toward where it wants to, both unit vectors. A new ring, or the
// quick swing as the car goes through one, becomes a short turn and never a jump.
Vec easeAim(Vec from, Vec to, float seconds);

// How a ring looks, from the middle outward, as shares of its radius: a faint haze inside (the next ring's
// breathes, with a soft pulse running in from the rim), a soft glow outside and a thin tube with a pale core.
// The menu preview, the in-game rings and the Canvas fallback all draw from this.
// The player: bullseyes only where they do something, which is Time Attack's extra seconds. There the next ring
// also carries a faint inner circle at its edge.
constexpr bool bullseyeMatters(Mode mode) { return mode == Mode::timeAttack; }
struct RingLayer {
    float inner = 0.f, outer = 0.f;
    float alpha = 0.f;
    float white = 0.f;   // How far its color is pushed toward white.
    float feather = 0.f; // How soft its edges are.
};
inline constexpr int ringLayerCount = 7;
inline std::array<RingLayer, ringLayerCount> ringLayers(bool next, double seconds, bool bullseye = false)
{
    const float breathe = .5f + .5f * static_cast<float>(std::sin(seconds * 3.9));
    const float wave = static_cast<float>(std::fmod(seconds / 1.6, 1.0));
    const float edge = .9f - .36f * wave;
    return {{
        next ? RingLayer{edge - .07f, edge, .12f * (1.f - wave), 0.f, .02f} : RingLayer{.8f, .9f, .02f, 0.f, .02f},
        next ? RingLayer{.74f, .9f, .025f + .04f * breathe, 0.f, .02f} : RingLayer{},
        {.99f, 1.045f, .27f, 0.f, .02f},
        {1.03f, 1.1f, .1f, 0.f, .035f},
        {.925f, 1.f, .92f, 0.f, 0.f},
        {.945f, .98f, .9f, .6f, 0.f},
        next && bullseye ? RingLayer{bullseyeShare - .008f, bullseyeShare + .008f, .24f, .5f, .006f} : RingLayer{},
    }};
}
// The trail between rings, widest pass first: width on the 200 pixel tall preview, and alpha.
inline constexpr std::array<std::pair<float, float>, 4> trailPasses{{{6.f, .05f}, {3.5f, .09f}, {2.f, .18f}, {1.f, .45f}}};

// Ring color follows the Menu Color until the player picks one of their own.
struct RingColor {
    bool followMenu = true;
    int r = 255, g = 176, b = 0;
    bool operator==(const RingColor&) const = default;
};

// Personal bests, by mode and difficulty (Time Attack uses the first slot only).
struct Records {
    std::array<int, 3> classicRings{};     // Best Classic streak.
    std::array<int, 3> classicScore{};
    std::array<double, 3> sprintSeconds{}; // Fastest Ring Race, 0 when none.
    double timeAttackSeconds = 0.;         // Longest Time Attack.
    int timeAttackRings = 0;
    bool operator==(const Records&) const = default;
};

// Updates records with a finished run. Returns true for a new best. Chase Your Best keeps its own with its course.
bool record(Records& records, const Session& session);
std::string clockText(double seconds, bool tenths = false);

} // namespace training::rings
