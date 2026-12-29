#include "RingsGuide.h"
#include "RingsTraining.h"

#include <map>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace {

using namespace training::rings;

void require(bool condition, std::string_view message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

// Flies straight through a ring at offset (0 center, 1 rim) along its normal.
PassResult flyThrough(Session& session, float offset)
{
    const Ring ring = session.next();
    const Vec side = unit(cross(ring.normal, std::abs(ring.normal.z) < .9f ? Vec{0.f, 0.f, 1.f} : Vec{1.f, 0.f, 0.f}));
    const Vec at = ring.center + side * (ring.radius * offset);
    return session.sample(at - ring.normal * 30.f, at + ring.normal * 30.f);
}

void checkCrossing()
{
    const Ring ring{{0.f, 0.f, 1000.f}, {0.f, 1.f, 0.f}, 300.f, 1};
    require(crossing(ring, {0.f, -50.f, 1000.f}, {0.f, 50.f, 1000.f}).value_or(9.f) < .01f, "center pass");
    require(crossing(ring, {0.f, 50.f, 1000.f}, {0.f, -50.f, 1000.f}).has_value(), "either direction counts");
    require(!crossing(ring, {0.f, -50.f, 1350.f}, {0.f, 50.f, 1350.f}), "outside the rim misses");
    require(!crossing(ring, {0.f, -90.f, 1000.f}, {0.f, -10.f, 1000.f}), "short of the plane misses");
    // A supersonic car moves ~20 uu a tick, but a long hitch must not tunnel through either.
    require(crossing(ring, {0.f, -2000.f, 1000.f}, {0.f, 2000.f, 1100.f}).has_value(), "swept test catches long steps");
    const auto off = crossing(ring, {150.f, -10.f, 1000.f}, {150.f, 10.f, 1000.f});
    require(off && std::abs(*off - .5f) < .01f, "off-center share");

    // Flying through with the nose pitched up: the middle of the car decides, not the nose.
    const Vec flight{0.f, 1400.f, 0.f};
    const auto through = [&](float height, Vec nose) {
        const Vec middle{0.f, -170.f, 1000.f + height};
        const Vec lead = middle + nose + flight * passLead;
        return crossing(ring, CarSweep{lead - Vec{0.f, 20.f, 0.f}, lead, middle - Vec{0.f, 20.f, 0.f}, middle, flight});
    };
    require(through(260.f, {0.f, 40.f, 70.f}).has_value(), "the middle is inside though the nose is over the rim");
    require(!through(330.f, {0.f, 40.f, -70.f}).has_value(), "the middle is over the rim though the nose is inside");

    // Turning in after the nose went by outside still counts once the middle goes through.
    require(crossing(ring, CarSweep{{0.f, 60.f, 1400.f}, {0.f, 80.f, 1400.f},
                                    {0.f, -10.f, 1200.f}, {0.f, 10.f, 1200.f}, flight}).has_value(), "late turn counts");

    // Real hitbox (Octane-like half-extents): any part of the hitbox entering the ring counts, even when the center misses
    // or never crosses the plane; and an off-plane corner does not falsely count when the plane slice is outside.
    const Hitbox octane{{0.f, 1.f, 0.f}, {-1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, {59.f, 42.f, 18.f}};
    const Hitbox sideways{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}, {59.f, 42.f, 18.f}};
    // Side of the car clips the right rim while the center passes 335 uu off-center (ring radius 300, half-width 42 -> reaches 293).
    const auto sideClip = crossing(ring, CarSweep{{335.f, -10.f, 1000.f}, {335.f, 10.f, 1000.f},
                                                  {335.f, -10.f, 1000.f}, {335.f, 10.f, 1000.f}, flight, octane});
    require(sideClip.has_value() && *sideClip > 1.f, "side of hitbox clipping the ring counts as non-bullseye");
    // Sideways car: nose/tail extends +-59 in X, so center at 350 reaches 291 inside the rim.
    require(crossing(ring, CarSweep{{350.f, -10.f, 1000.f}, {350.f, 10.f, 1000.f},
                                    {350.f, -10.f, 1000.f}, {350.f, 10.f, 1000.f}, flight, sideways}).has_value(),
            "wide sideways hitbox clipping the ring counts");
    // Front bumper pokes into the ring plane while the car's center stays 30 uu in front of the plane.
    require(crossing(ring, CarSweep{{0.f, -50.f, 1000.f}, {0.f, -30.f, 1000.f},
                                    {0.f, -50.f, 1000.f}, {0.f, -30.f, 1000.f}, {0.f, 0.f, 0.f}, octane}).has_value(),
            "front of hitbox touching the ring counts even if center has not crossed");
    // Pitched 45 degrees up, car center 25 uu past the plane and 353 uu high: the lowest corner is off-plane
    // (bounding reach 54.4 uu would clip 298.6 <= 300), while the actual plane slice sits at z >= 1302.5 (outside 1300).
    constexpr float s45 = .70710678f;
    const Hitbox pitched{{0.f, s45, s45}, {-1.f, 0.f, 0.f}, {0.f, -s45, s45}, {59.f, 42.f, 18.f}};
    require(!crossing(ring, CarSweep{{0.f, 20.f, 1353.f}, {0.f, 25.f, 1353.f},
                                     {0.f, 20.f, 1353.f}, {0.f, 25.f, 1353.f}, {0.f, 0.f, 0.f}, pitched}).has_value(),
            "off-plane corner does not falsely count outside the ring");
}

// The chime takes time to come out (39 ms in XAudio2 alone on the play machine, then Sonar and the headset), so
// a ring has to count that long before the car's nose reaches it.
void checkPassTiming()
{
    constexpr float speed = 1400.f, tick = 1.f / 144.f, output = .07f;
    const Ring ring{{0.f, 0.f, 1000.f}, {0.f, 1.f, 0.f}, 300.f, 1};
    const Vec start{0.f, -1000.f, 1000.f}, forward{0.f, 1.f, 0.f}, velocity = forward * speed;
    const float contact = (-start.y - noseReach) / speed;
    Vec last = passPoint(start, forward, velocity);
    for (float t = tick; t < 1.f; t += tick) {
        const Vec point = passPoint(start + velocity * t, forward, velocity);
        if (crossing(ring, last, point)) {
            std::cout << "ring counts " << (contact - t) * 1000.f << " ms before the nose reaches it\n";
            require(t + output <= contact, "the chime is heard no later than the nose reaching the ring");
            return;
        }
        last = point;
    }
    require(false, "the pass counts");
}

float flatTurn(Vec a, Vec b)
{
    a.z = b.z = 0.f;
    return std::acos(std::clamp(dot(unit(a), unit(b)), -1.f, 1.f)) * 57.29578f;
}

void checkCourseStaysInside()
{
    for (const Arena* volume : {&sky, &wide, &throwback, &octagon, &hexagon, &irregular, &corridor, &donut, &compact}) {
    const auto& arena = *volume;
    for (int difficulty = 0; difficulty < 3; ++difficulty) {
        const auto tuning = presets[difficulty];
        for (std::uint32_t seed = 1; seed <= 200; ++seed) {
            Course course(arena, seed);
            Vec last = course.start().position;
            Vec heading = course.start().forward;
            for (int i = 0; i < 400; ++i) {
                const Ring ring = course.build(tuning);
                const bool inXY = arena.contains(ring.center.x, ring.center.y, -1.f);
                const bool inZ = ring.center.z >= (i < 3 ? tuning.radius + 50.f : arena.boundsMin.z - 1.f)
                    && ring.center.z <= arena.boundsMax.z + 1.f;
                if (!inXY || !inZ) {
                    std::cerr << "arena shape=" << static_cast<int>(arena.shape) << " scale=" << arena.scale
                              << " diff=" << difficulty << " seed=" << seed << " i=" << i
                              << " pos=(" << ring.center.x << "," << ring.center.y << "," << ring.center.z << ")"
                              << " inXY=" << inXY << " inZ=" << inZ << '\n';
                }
                require(inXY && inZ, "ring left the sky");
                if (i > 0) require(arena.segmentClear(last, ring.center, -1.f), "ring path crossed an obstacle");
                require(std::abs(length(ring.normal) - 1.f) < 1e-3f, "unit normal");
                const Vec leg = ring.center - last;
                if (i > 0) {
                    require(length(leg) >= tuning.spacingMin * arena.scale - 1.f && length(leg) <= tuning.spacingMax * arena.scale + 60.f,
                            "spacing within preset");
                    require(std::abs(leg.z) <= length(leg) * std::sin(tuning.maxClimb * .01745329f) + 1.f,
                            "climb within preset");
                }
                // Never back on itself: each leg, and the way each ring faces, stays close to the one before.
                require(flatTurn(heading, leg) <= tuning.maxTurn + .5f, "turn within preset");
                require(dot(ring.normal, unit(leg)) > std::cos(tuning.maxTurn * .01745329f), "the ring faces the way in");
                heading = leg;
                last = ring.center;
            }
        }
    }
    }
    require(&arenaFor("Stadium_P", false) == &sky, "standard map uses sky");
    require(&arenaFor("labs_4v4_arena15_retro_p", true) == &wide, "4v4 map uses wide");
    require(&arenaFor("throwbackstadium_p", true) == &throwback, "throwback uses throwback");
    require(&arenaFor("arc_p", true) == &octagon && &arenaFor("labs_octagon_02_p", true) == &octagon, "octagon maps");
    require(&arenaFor("shattershot_p", true) == &hexagon, "dropshot uses hexagon");
    require(&arenaFor("KO_Quadron_P", true) == &quadron && &arenaFor("ko_carbon_p", true) == &carbon
            && &arenaFor("ko_calavera_p", true) == &calavera, "each knockout map has its own lines");
    require(&arenaFor("labs_corridor_p", true) == &corridor, "corridor uses corridor");
    require(&arenaFor("labs_utopia_p", true) == &donut, "utopia uses donut");
    require(&arenaFor("labs_circlepillars_p", true) == &pillars && &arenaFor("labs_pillarglass_p", true) == &hourglass
            && &arenaFor("labs_pillarheat_p", true) == &barricade && &arenaFor("labs_pillarwings_p", true) == &colossus,
            "each pillar map has its own lines");
    require(&arenaFor("wasteland_p", true) == &irregular && &arenaFor("neotokyo_p", true) == &irregular, "elevated maps");
    require(&arenaFor("hoopsstadium_p", true) == &compact, "hoops uses compact");
    // The blended presets of a long Time Attack stay as gentle.
    Session session({Mode::timeAttack, Difficulty::easy, Boost::unlimited}, 9);
    Vec previous = session.next().center;
    Vec heading = previous - session.start().position;
    for (int i = 0; i < 200; ++i) {
        flyThrough(session, 0.f);
        session.advance(.2);
        const Vec leg = session.next().center - previous;
        require(flatTurn(heading, leg) <= presets[2].maxTurn + .5f, "Time Attack never doubles back");
        heading = leg;
        previous = session.next().center;
    }
}

// Every flight line, however it comes out, keeps its rings and the way between them clear of everything.
void checkRouteMaps()
{
    const std::array<std::pair<const char*, const Arena*>, 7> maps{{{"pillars", &pillars}, {"hourglass", &hourglass},
        {"barricade", &barricade}, {"colossus", &colossus}, {"quadron", &quadron}, {"carbon", &carbon}, {"calavera", &calavera}}};
    int failures = 0;
    for (const auto& [name, arena] : maps)
    for (int difficulty = 0; difficulty < 3; ++difficulty) {
        const auto tuning = presets[difficulty];
        float worstTurn = 0.f, worstClear = 0.f;
        int bad = 0;
        std::string first;
        std::map<std::string, std::pair<int, std::string>> kinds;
        for (std::uint32_t seed = 1; seed <= 120; ++seed) {
            Course course(*arena, seed);
            const Pose start = course.start();
            Vec last = start.position, heading = start.forward;
            const auto fail = [&](const char* what, int i, Vec at, float value) {
                ++bad;
                auto& kind = kinds[what];
                if (++kind.first <= 6) kind.second += "\n      seed " + std::to_string(seed) + " ring " + std::to_string(i + 1) + " at "
                    + std::to_string(int(at.x)) + " " + std::to_string(int(at.y)) + " " + std::to_string(int(at.z)) + " " + std::to_string(value);
                if (first.empty()) first = std::string(what) + " seed " + std::to_string(seed) + " ring " + std::to_string(i + 1)
                    + " at " + std::to_string(int(at.x)) + " " + std::to_string(int(at.y)) + " " + std::to_string(int(at.z))
                    + " value " + std::to_string(value);
            };
            if (!arena->clear(start.position + Vec{0.f, 0.f, 60.f}, 40.f)) fail("start spot inside something", -1, start.position, 0.f);
            for (int i = 0; i < 90; ++i) {
                const Ring ring = course.build(tuning);
                const Vec leg = ring.center - last;
                if (!arena->contains(ring.center.x, ring.center.y)) fail("outside the map", i, ring.center, 0.f);
                if (!arena->clear(ring.center, tuning.radius + 20.f)) fail("ring touches", i, ring.center, 0.f);
                // The way up to the first ring starts on the floor itself.
                if (!arena->segmentClear(i ? last : last + Vec{0.f, 0.f, 150.f}, ring.center, 60.f)) fail("path crosses", i, ring.center, 0.f);
                const float turn = flatTurn(heading, leg);
                if (turn > tuning.maxTurn + .5f) fail("turns too hard", i, ring.center, turn);
                if (i > 0) {
                    // Closer on a tight bend, so that it can be flown.
                    if (length(leg) < tuning.spacingMin * arena->scale * .35f || length(leg) > tuning.spacingMax * arena->scale + 60.f)
                        fail("spacing", i, ring.center, length(leg));
                    if (std::abs(leg.z) > length(leg) * std::sin(tuning.maxClimb * .01745329f) * 1.1f) fail("climb", i, ring.center, leg.z);
                }
                if (dot(ring.normal, unit(leg)) < std::cos(std::max(45.f, tuning.maxTurn) * .01745329f)) fail("faces away", i, ring.center, 0.f);
                heading = leg;
                last = ring.center;
            }
        }
        if (bad) {
            std::cerr << name << " " << difficultyNames[difficulty] << ": " << bad << " faults\n";
            for (const auto& [what, kind] : kinds) std::cerr << "    " << what << " x" << kind.first << kind.second << '\n';
            failures += bad;
        }
    }
    require(failures == 0, "flight lines are clear and flyable");
}

void checkRouteMapsVary()
{
    // A map with a web of flight points is flown a different way every run, and a long run does not settle into a lap.
    for (const Arena* map : {&pillars, &hourglass, &barricade, &colossus, &quadron, &carbon, &calavera}) {
        const auto rings = [&](std::uint32_t seed, int count) {
            Course course(*map, seed);
            std::vector<Vec> out;
            for (int i = 0; i < count; ++i) out.push_back(course.build(presets[1]).center);
            return out;
        };
        std::vector<std::vector<Vec>> runs;
        for (std::uint32_t seed = 1; seed <= 40; ++seed) runs.push_back(rings(seed, 30));
        int alike = 0, pairs = 0;
        for (std::size_t i = 0; i < runs.size(); ++i)
            for (std::size_t j = i + 1; j < runs.size(); ++j, ++pairs) {
                float apart = 0.f;
                for (std::size_t n = 0; n < runs[i].size(); ++n) apart += length(runs[i][n] - runs[j][n]);
                alike += apart / static_cast<float>(runs[i].size()) < 600.f;
            }
        require(alike * 25 < pairs, "runs on a map with flight points differ");

        // Ring 40 to 70 of a long run, against every later stretch of it.
        const auto long_ = rings(7, 400);
        int laps = 0;
        for (std::size_t from = 75; from + 30 < long_.size(); ++from) {
            float apart = 0.f;
            for (std::size_t n = 0; n < 30; ++n) apart += length(long_[40 + n] - long_[from + n]);
            laps += apart / 30.f < 350.f;
        }
        require(laps * 50 < 295, "a long run does not fly the same stretch again and again");
    }
}

void checkTurnsMatchDifficulty()
{
    // Harder presets turn more, and Easy hardly ever turns hard, on special maps too.
    for (const Arena* volume : {&sky, &compact}) {
    const auto& arena = *volume;
    float average[3]{};
    for (int difficulty = 0; difficulty < 3; ++difficulty) {
        int count = 0, sharp = 0;
        for (std::uint32_t seed = 1; seed <= 100; ++seed) {
            Course course(arena, seed);
            Vec last = course.build(presets[difficulty]).center;
            Vec heading = last - course.start().position;
            for (int i = 0; i < 60; ++i) {
                const Ring ring = course.build(presets[difficulty]);
                const float turn = flatTurn(heading, ring.center - last);
                average[difficulty] += turn;
                sharp += turn > 34.f;
                ++count;
                heading = ring.center - last;
                last = ring.center;
            }
        }
        average[difficulty] /= count;
        std::cout << (volume == &sky ? "" : "special ") << difficultyNames[difficulty] << ": average turn " << average[difficulty] << ", sharp "
                  << 100.f * sharp / count << "%\n";
        if (difficulty == 0) require(sharp * (volume == &sky ? 50 : 4) < count, "Easy rarely turns sharply");
    }
    require(average[0] < average[1] && average[1] < average[2], "turns sharpen with difficulty");
    }
    require(presets[0].radius > presets[1].radius && presets[1].radius > presets[2].radius, "rings shrink with difficulty");
    require(ringRefill == 45.f, "every ring gives 45 boost");
}

// How far one ring sits above or below the one before, on every kind of arena.
void checkClimbs()
{
    const std::pair<const char*, const Arena*> rooms[]{{"sky", &sky}, {"compact", &compact}, {"wide", &wide},
        {"pillars", &pillars}, {"colossus", &colossus}, {"quadron", &quadron}, {"calavera", &calavera}};
    for (const auto& [name, arena] : rooms) {
        for (int difficulty = 0; difficulty < 3; ++difficulty) {
            float most = 0.f;
            for (std::uint32_t seed = 1; seed <= 200; ++seed) {
                Course course(*arena, seed);
                float last = course.build(presets[difficulty]).center.z;
                for (int i = 0; i < 40; ++i) {
                    const float z = course.build(presets[difficulty]).center.z;
                    most = std::max(most, std::abs(z - last));
                    last = z;
                }
            }
            std::cout << name << ' ' << difficultyNames[difficulty] << ": biggest step " << most << "\n";
            require(most <= presets[difficulty].step + 1.f, "no ring is a great height above or below the one before");
        }
    }
}

void checkStray()
{
    Session session({Mode::classic, Difficulty::easy, Boost::unlimited}, 5);
    const Vec start = session.start().position;
    const Ring first = session.next();
    require(!session.strayed(start) && !session.strayed((start + first.center) * .5f) && !session.strayed(first.center),
            "the start and the way to the ring are on course");
    require(session.strayed(start + Vec{0.f, -strayDistance - 100.f, 0.f}), "driving away from the ring");
    require(session.strayed(first.center + first.normal * (strayDistance + 100.f)), "flying far past a missed ring");
    require(!session.strayed(first.center + first.normal * 600.f), "a near miss can still loop back");
    flyThrough(session, 0.f);
    require(!session.strayed(first.center), "the last ring is where the next stretch begins");
}

void checkBallCam()
{
    Session session({Mode::sprint, Difficulty::advanced, Boost::unlimited}, 4);
    for (int i = 0; i < sprintRings - 1; ++i) {
        const Ring ring = session.next();
        // Coming in from a distance, at the ring, and slightly off to one side as the car goes through.
        const Vec side = unit(cross(ring.normal, {0.f, 0.f, 1.f}));
        for (const Vec car : {ring.center - ring.normal * 1500.f, ring.center - ring.normal * 100.f + side * 150.f,
                              session.respawnPose().position}) {
            const Vec spot = ballCamSpot(ring, car, session.arena());
            const Vec view = unit(spot - car);
            const bool close = length(ring.center - car) < 700.f; // There it looks out the far side of the ring.
            require(dot(view, close ? ring.normal : unit(ring.center - car)) > (close ? .9f : .999f),
                    "Ball Cam aims at the ring center on approach, and through the ring up close");
            require(std::abs(spot.x) <= 3901.f && std::abs(spot.y) <= 4901.f && spot.z >= 60.f && spot.z <= 2000.f,
                    "the ball stays inside the arena");
        }
        flyThrough(session, 0.f);
    }
    // A new ring at a right angle is a turn over several frames, never a jump.
    Vec aim{1.f, 0.f, 0.f};
    const Vec turned{0.f, 1.f, 0.f};
    for (int frame = 0; frame < 60; ++frame) {
        const Vec next = easeAim(aim, turned, 1.f / 120.f);
        require(std::acos(std::min(1.f, dot(aim, next))) <= 4.5f / 120.f + 1e-3f, "Ball Cam never turns faster than its limit");
        require(dot(next, turned) >= dot(aim, turned) - 1e-4f, "Ball Cam only turns toward the ring");
        aim = next;
    }
    require(dot(aim, turned) > .99f, "Ball Cam has arrived half a second after the ring changes");
    require(dot(easeAim({1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f}, 1.f / 120.f), {1.f, 0.f, 0.f}) < 1.f, "a ring dead behind still turns the view");
    const Ring edge{{3900.f, 0.f, 1250.f}, {1.f, 0.f, 0.f}, 175.f, 1};
    const Vec approach{3800.f, 0.f, 1250.f};
    const Vec overshoot{4100.f, 100.f, 1250.f};
    require(ballCamSpot(edge, approach).x <= sky.ballMax.x, "a nearby wall takes priority over the preferred target distance");
    require(dot(unit(ballCamSpot(edge, overshoot) - overshoot), unit(edge.center - overshoot)) > .9f,
            "Ball Cam still looks back toward an unpassed ring after the car flies past it");
}

// Flies whole courses the way the runtime follows them: off-center through every ring, 120 frames a second.
void checkBallCamFlight()
{
    float worstBack = 0.f, closest = 1e9f;
    int frames = 0, marked = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        Session session({Mode::classic, static_cast<Difficulty>(seed % 3), Boost::unlimited}, seed);
        flyThrough(session, 0.f);
        Vec car = session.start().position + Vec{0.f, 0.f, 400.f}, heading = unit(session.next().center - car);
        std::optional<Vec> aim;
        for (int i = 0; i < 60; ++i) {
            const Ring ring = session.next(), after = session.rings()[1];
            const Vec side = unit(cross(ring.normal, {0.f, 0.f, 1.f}));
            const float off = ring.radius * .8f * ((i * 7 + seed) % 5 / 2.f - 1.f);
            const Vec gate = ring.center + side * off;
            const Vec from = car;
            const float leg = length(gate - from);
            const Vec leave = heading * leg, arrive = ring.normal * leg;
            const int steps = std::max(1, static_cast<int>(leg / 1700.f * 120.f));
            float best = -1.f;
            for (int k = 0; k < steps; ++k) {
                const float t = static_cast<float>(k) / steps, t2 = t * t, t3 = t2 * t;
                car = from * (2 * t3 - 3 * t2 + 1) + leave * (t3 - 2 * t2 + t) + gate * (3 * t2 - 2 * t3) + arrive * (t3 - t2);
                if (dot(ring.center - car, ring.normal) < 60.f) break; // The ring counts a little early.
                const Vec wanted = ballCamAim(ring, car, &after);
                aim = aim ? easeAim(*aim, wanted, 1.f / 120.f) : wanted;
                const Vec ball = ballCamAlong(car, *aim, ballCamReach(ring, car));
                ++frames;
                const float wall = std::min({4096.f - std::abs(ball.x), 5120.f - std::abs(ball.y),
                                             (8064.f - std::abs(ball.x) - std::abs(ball.y)) * .7071f});
                marked += wall < 390.f;
                closest = std::min(closest, length(ball - car));
                // Once the view has started round to the ring after, it must not come back.
                if (length(ring.center - car) > 600.f) continue;
                const float onward = dot(wanted, unit(after.center - car));
                best = std::max(best, onward);
                worstBack = std::max(worstBack, std::acos(std::clamp(onward, -1.f, 1.f)) - std::acos(std::clamp(best, -1.f, 1.f)));
            }
            heading = ring.normal;
            flyThrough(session, 0.f);
        }
    }
    std::cout << "Ball Cam flight: worst swing back " << worstBack * 57.3f << " degrees, ball near a wall in "
              << 100.f * marked / frames << "% of frames, never closer than " << closest << " uu\n";
    require(worstBack < .25f, "just before a ring the view does not flick back to it");
    require(100.f * marked / frames < 1.f, "the walls do not mark the Ball Cam ball");
}

void checkClassic()
{
    Session session({Mode::classic, Difficulty::easy, Boost::unlimited}, 7);
    require(session.rings().size() == Session::lookahead && session.next().number == 1, "lookahead");
    require(session.start().position.z == sky.floorZ && length(session.start().velocity) == 0.f, "starts on the floor");
    require(dot(unit(session.next().center - session.start().position), session.start().forward) > .9f, "facing the first ring");
    const Ring first = session.next();
    require(first.center.z - first.radius > 50.f && first.center.z - first.radius < 150.f, "the first ring hangs just off the floor");
    session.advance(3.);
    require(!session.started() && session.clock() == 0., "the clock waits for the first ring");
    require(flyThrough(session, .1f).event == Event::ring, "no bullseye in Classic");
    require(flyThrough(session, .8f).event == Event::ring, "plain ring off center");
    require(session.passed() == 2 && session.bullseyes() == 0 && session.streak() == 2, "counts");
    require(session.score() == 2 * classicRingPoints, "ring score");
    require(session.next().number == 3 && session.rings().size() == Session::lookahead, "course refills");
    require(session.chimeStep() == 1, "chime climbs");
    session.advance(4.);
    require(std::abs(session.clock() - 4.) < 1e-9, "classic clock counts up");
    Records records;
    require(record(records, session) && records.classicRings[0] == 2, "classic record");
    require(!record(records, session), "same streak is not a new record");
    const Vec before = session.next().center;
    require(session.touch() == Event::respawn && !session.over(), "a touch does not end Classic");
    require(session.passed() == 0 && session.bullseyes() == 0 && session.bestStreak() == 2, "the streak starts over");
    require(!session.airborne() && !session.started(), "back on the floor, the clock waiting");
    require(session.respawnPose().position == session.start().position, "back at the start");
    require(session.next().number == 1 && length(session.next().center - before) > 1.f, "on a new course");
    flyThrough(session, .8f);
    require(session.passed() == 1 && session.airborne(), "and flying again");
}

void checkSpecialMapBallCam()
{
    // The hidden ball stays inside the smaller volume, where a wall or a hoop would otherwise move it.
    Session session({Mode::timeAttack, Difficulty::easy, Boost::unlimited}, 4, compact);
    for (int i = 0; i < 20; ++i) {
        const Ring ring = session.next();
        const Vec car = ring.center - ring.normal * 900.f;
        const Vec spot = ballCamSpot(ring, car, compact);
        require(dot(unit(spot - car), ring.normal) > .5f, "special map Ball Cam looks along the course");
        require(std::abs(spot.x) <= 2801.f && std::abs(spot.y) <= 3451.f && spot.z >= 400.f && spot.z <= 1701.f,
                "special map ball stays inside");
        flyThrough(session, 0.f);
    }
}

void checkSprint()
{
    Session session({Mode::sprint, Difficulty::advanced, Boost::refill}, 3);
    const PassResult firstPass = flyThrough(session, 0.f); // Starts the clock.
    require(firstPass.event == Event::ring && session.bullseyes() == 0, "Ring Race does not award bullseyes");
    session.advance(10.);
    require(std::abs(session.clock() - 10.) < 1e-9, "a bullseye gives no time back");
    const Vec before = session.next().center;
    require(session.touch() == Event::respawn && !session.over(), "a touch starts the race again");
    require(session.clock() == 0. && session.passed() == 0 && !session.started(), "clock and count go back to nothing");
    require(session.lastClockChange() == 0., "no penalty");
    const auto pose = session.respawnPose();
    require(pose.position == session.start().position && !session.airborne(), "back at the start");
    require(session.next().number == 1 && length(session.next().center - before) > 1.f, "on a new course");
    require(dot(unit(session.next().center - pose.position), pose.forward) > .9f, "respawn faces the ring");
    flyThrough(session, .9f);
    session.advance(13.);
    PassResult last;
    for (int i = 1; i < sprintRings; ++i) {
        require(!session.rings().empty(), "the race has rings left");
        last = flyThrough(session, .9f);
    }
    require(last.event == Event::finished && session.over() && session.passed() == sprintRings, "sprint finishes at 20");
    require(session.rings().empty(), "no ring past the last");
    Records records;
    require(record(records, session) && std::abs(records.sprintSeconds[2] - 13.) < 1e-9, "sprint record");
    Session slower({Mode::sprint, Difficulty::advanced, Boost::refill}, 3);
    flyThrough(slower, .9f);
    slower.advance(20.);
    for (int i = 1; i < sprintRings; ++i) flyThrough(slower, .9f);
    require(!record(records, slower), "slower sprint is not a record");
}

// A long run must not fly the same lap again and again.
void checkCourseWanders()
{
    for (const Arena* volume : {&sky, &compact}) {
        for (int difficulty = 0; difficulty < 3; ++difficulty) {
            int repeats = 0, compared = 0;
            float otherWay = 0.f;
            for (std::uint32_t seed = 1; seed <= 100; ++seed) {
                Course course(*volume, seed);
                std::vector<Vec> path;
                int left = 0, right = 0;
                Vec heading = course.start().forward;
                Vec last = course.start().position;
                for (int i = 0; i < 80; ++i) {
                    const Vec at = course.build(presets[difficulty]).center;
                    const float side = cross(heading, at - last).z;
                    left += side > 0.f && flatTurn(heading, at - last) > 8.f;
                    right += side < 0.f && flatTurn(heading, at - last) > 8.f;
                    heading = at - last;
                    last = at;
                    path.push_back(at);
                }
                otherWay += 100.f * std::min(left, right) / std::max(1, left + right);
                // Rings that sit where an earlier stretch already put one.
                for (std::size_t i = 30; i < path.size(); ++i) {
                    ++compared;
                    for (std::size_t j = 0; j + 20 < i; ++j)
                        if (length(path[i] - path[j]) < 250.f) { ++repeats; break; }
                }
            }
            const float repeated = 100.f * repeats / compared;
            std::cout << (volume == &sky ? "" : "special ") << difficultyNames[difficulty] << ": " << repeated
                      << "% of rings revisit an earlier spot, " << otherWay / 100.f << "% of a run's turns go the other way\n";
            // The fixed oval this replaced revisited 48% on Easy and 26% on Intermediate.
            require(repeated < 25.f, "the path does not lap the same loop");
        }
    }
}

// How much the path circles: the net change of heading over six rings, averaged, and how often it passes a half turn.
void checkNotCircular()
{
    for (const Arena* volume : {&sky, &wide, &irregular, &compact}) {
        for (int difficulty = 0; difficulty < 3; ++difficulty) {
            float net = 0.f;
            int windows = 0, around = 0;
            for (std::uint32_t seed = 1; seed <= 200; ++seed) {
                Course course(*volume, seed);
                Vec last = course.start().position, heading = course.start().forward;
                std::vector<float> turns;
                for (int i = 0; i < 60; ++i) {
                    const Vec leg = course.build(presets[difficulty]).center - last;
                    if (i > 0) turns.push_back(std::copysign(flatTurn(heading, leg), cross(heading, leg).z));
                    heading = leg;
                    last = last + leg;
                }
                for (std::size_t i = 0; i + 6 <= turns.size(); ++i) {
                    float sum = 0.f;
                    for (std::size_t j = i; j < i + 6; ++j) sum += turns[j];
                    net += std::abs(sum);
                    around += std::abs(sum) > 180.f;
                    ++windows;
                }
            }
            std::cout << "volume " << volume->scale << " " << difficultyNames[difficulty] << ": net turn over six rings "
                      << net / windows << ", half circles " << 100.f * around / windows << "%\n";
            if (volume == &sky && difficulty > 0) require(2 * net < 360.f * windows, "Intermediate and Advanced weave rather than circle");
        }
    }
}

void checkTimeAttack()
{
    Session session({Mode::timeAttack, Difficulty::advanced, Boost::refill}, 11);
    require(session.clock() == timeAttackRules.start, "starts with the full clock");
    require(std::abs(session.next().radius - presets[0].radius) < 1.f, "Time Attack ignores the difficulty picker");
    flyThrough(session, .1f);
    session.advance(5.);
    require(std::abs(session.clock() - (timeAttackRules.start - 5. + timeAttackRules.perRing + timeAttackRules.bullseyeBonus)) < 1e-9,
            "rings give time");
    require(session.touch() == Event::respawn && !session.over(), "a touch costs time");
    for (int i = 0; i < 400 && !session.over(); ++i) {
        flyThrough(session, .9f);
        session.advance(1.2);
    }
    require(session.level() > 1.5f, "difficulty ramps up over a long run");
    require(session.next().radius < presets[0].radius, "rings shrink as it ramps");
    Session expiring({Mode::timeAttack, Difficulty::easy, Boost::unlimited}, 2);
    flyThrough(expiring, .9f);
    require(expiring.advance(timeAttackRules.start + timeAttackRules.perRing + 1.) == Event::expired && expiring.over(), "clock runs out");
    Session crashed({Mode::timeAttack, Difficulty::easy, Boost::unlimited}, 2);
    flyThrough(crashed, .9f);
    crashed.advance(timeAttackRules.start + timeAttackRules.perRing - 2.);
    require(crashed.touch() == Event::expired && crashed.over(), "a late touch can end the run");
}

void checkRespawnInsideArena()
{
    // A respawn must never put the car at the floor or into the ceiling, where it would touch straight away.
    for (std::uint32_t seed = 1; seed <= 30; ++seed) {
        Session session({Mode::sprint, Difficulty::advanced, Boost::unlimited}, seed);
        for (int i = 0; i < sprintRings - 1; ++i) {
            const auto pose = session.respawnPose();
            require(!session.airborne() || (pose.position.z >= sky.minCarZ && pose.position.z <= sky.maxCarZ),
                    "respawn height");
            flyThrough(session, 0.f);
        }
    }
}

void checkAdjust()
{
    Session session({Mode::sprint, Difficulty::easy, Boost::unlimited}, 21);
    const Vec start = session.start().position;
    session.adjust(Difficulty::advanced, Boost::refill);
    require(session.ranked() && session.start().position == start && session.next().radius == presets[2].radius
                && session.options().boost == Boost::refill, "before the first ring the same start takes the new course");
    flyThrough(session, 0.f);
    session.advance(2.);
    const Vec ahead = session.next().center;
    session.adjust(Difficulty::advanced, Boost::unlimited);
    require(session.ranked(), "Boost alone keeps the run ranked");
    session.adjust(Difficulty::intermediate, Boost::unlimited);
    require(session.passed() == 1 && session.clock() == 2. && session.next().center == ahead
                && session.next().radius == presets[1].radius, "the run goes on where it was");
    for (int i = 1; i < sprintRings; ++i) flyThrough(session, 0.f);
    Records records;
    require(!session.ranked() && !record(records, session), "a mixed run sets no record");
    session.restart(22);
    require(session.ranked(), "a new run is ranked again");
    // Going easier in mid-air must not carry the path out of the arena.
    for (const Arena* volume : {&sky, &compact}) {
        for (std::uint32_t seed = 1; seed <= 200; ++seed) {
            Session run({Mode::classic, Difficulty::advanced, Boost::unlimited}, seed, *volume);
            for (int i = 0; i < 100; ++i) {
                if (i == 1 + static_cast<int>(seed % 30)) run.adjust(Difficulty::easy, Boost::unlimited);
                const Vec at = run.next().center;
                require(at.x >= volume->boundsMin.x - 1.f && at.x <= volume->boundsMax.x + 1.f
                            && at.y >= volume->boundsMin.y - 1.f && at.y <= volume->boundsMax.y + 1.f,
                        "an easier course stays inside");
                flyThrough(run, 0.f);
            }
        }
    }
}

// Slowed down, a run is practice: it never sets a record, and going back to full speed only counts from a fresh start.
void checkSpeed()
{
    require(nearestSpeed(50) == 50 && nearestSpeed(75) == 75 && nearestSpeed(100) == 100 && nearestSpeed(0) == 25 && nearestSpeed(63) == 65 && nearestSpeed(400) == 100, "speeds");
    Records records;
    Session slow({Mode::sprint, Difficulty::easy, Boost::unlimited, 50}, 5);
    for (int i = 0; i < sprintRings; ++i) { flyThrough(slow, 0.f); slow.advance(1.); }
    require(slow.over() && !slow.ranked() && !record(records, slow) && records == Records{}, "a slow run sets no record");
    Session session({Mode::classic, Difficulty::easy, Boost::unlimited, 75}, 6);
    require(!session.ranked(), "slow from the start");
    session.adjust(Difficulty::easy, Boost::unlimited, 100);
    require(session.ranked(), "back to full speed before the first ring counts");
    flyThrough(session, 0.f);
    session.adjust(Difficulty::easy, Boost::unlimited, 50);
    session.adjust(Difficulty::easy, Boost::unlimited, 100);
    require(!session.ranked(), "a slow part spoils the run");
    session.touch();
    require(session.ranked() && session.options().speed == 100, "the next run counts");
}

// A car that boosts wherever the stick guide points gets through every ring, one that starts sideways included.
void checkStickGuide()
{
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        Session session({Mode::classic, static_cast<Difficulty>(seed % 3), Boost::unlimited}, seed);
        flyThrough(session, 0.f);
        const auto from = session.respawnPose();
        const auto ring = session.next();
        Vec at = from.position, way = from.velocity + cross(from.velocity, {0.f, 0.f, 1.f}) * .25f;
        float closest = 1e9f;
        for (int i = 0; i < 120 * 6 && closest > ring.radius * .5f; ++i) {
            const Vec nose = noseTo(ring.center, at, way);
            way = way + (nose * 1058.f + Vec{0.f, 0.f, -650.f}) * (1.f / 120.f);
            if (length(way) > 2300.f) way = unit(way) * 2300.f;
            at = at + way * (1.f / 120.f);
            closest = std::min(closest, length(ring.center - at));
        }
        require(closest <= ring.radius * .5f, "the stick guide leads through the ring");
    }
}

// The guide while rolling: a player who follows it a reaction late still comes onto line.
void checkRollGuide()
{
    namespace coach = ascend::lab::ringguide;
    using ascend::lab::Frame;
    using Point = ascend::lab::Vec;
    using ascend::lab::operator*, ascend::lab::operator+, ascend::lab::dot, ascend::lab::unit;
    Frame f;
    f.position = {0.f, 0.f, 1000.f};
    const Point target = unit(f.forward + f.right * .5f + f.up * .3f);
    require(coach::harm(f, {.8f, -.5f}, target) == 0.f, "a push toward the target is green");
    require(coach::harm(f, {-.8f, .5f}, target) == 1.f, "a push away from it is red");

    f.spin = f.forward * -coach::spinLimit;
    coach::Coach state;
    std::vector<coach::Stick> shown;
    constexpr float tick = 1.f / 120.f;
    const std::size_t late = static_cast<std::size_t>(.18f / tick);
    const auto error = [&] { return std::acos(std::clamp(dot(f.forward, target), -1.f, 1.f)); };
    const float start = error();
    float sum = 0.f;
    for (int i = 0; i < 360; ++i) {
        shown.push_back(coach::suggest(state, f, target, coach::reaction, .12f, tick));
        state.speaking = true;
        const coach::Stick u = shown.size() > late ? shown[shown.size() - 1 - late] : coach::Stick{};
        const float pitch = u.y * ascend::lab::guide::pitchPower - coach::pitchDamping * (1.f - std::abs(u.y)) * dot(f.spin, f.right);
        const float yaw = u.x * ascend::lab::guide::yawPower - coach::yawDamping * (1.f - std::abs(u.x)) * dot(f.spin, f.up);
        f.spin = f.spin + (f.right * pitch + f.up * yaw) * tick;
        for (auto* axis : {&f.forward, &f.right, &f.up}) *axis = ascend::lab::guide::turn(*axis, f.spin, tick);
        if (i >= 240) sum += error();
    }
    std::cout << "Rolling guide error: " << start << " to " << sum / 120.f << " rad.\n";
    require(sum / 120.f < start * .5f, "following the guide while rolling closes on the line");
}

void checkFade()
{
    require(fadeAhead(0) == 1.f && fadeAhead(1) < 1.f && fadeAhead(4) > 0.f && fadeAhead(5) == 0.f, "fade");
    for (int i = 1; i < Session::lookahead; ++i) require(fadeAhead(i) < fadeAhead(i - 1), "fade decreases");
    require(!bullseyeMatters(Mode::classic) && bullseyeMatters(Mode::timeAttack) && !bullseyeMatters(Mode::sprint), "bullseye modes");
    require(ringLayers(true, 0., true).back().alpha > 0.f && ringLayers(true, 0.).back().alpha == 0.f
                && ringLayers(false, 0., true).back().alpha == 0.f, "bullseye circle on the next ring only");
    require(clockText(65.) == "1:05" && clockText(65.04, true) == "1:05.0" && clockText(-3.) == "0:00", "clock text");
}

} // namespace

int main()
{
    checkCrossing();
    checkPassTiming();
    checkClimbs();
    checkStray();
    checkBallCam();
    checkBallCamFlight();
    checkSpecialMapBallCam();
    checkRouteMaps();
    checkRouteMapsVary();
    checkCourseStaysInside();
    checkTurnsMatchDifficulty();
    checkCourseWanders();
    checkNotCircular();
    checkClassic();
    checkSprint();
    checkTimeAttack();
    checkRespawnInsideArena();
    checkAdjust();
    checkSpeed();
    checkStickGuide();
    checkRollGuide();
    checkFade();
    std::cout << "Rings checks passed.\n";
}
