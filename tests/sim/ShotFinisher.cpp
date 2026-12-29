// Checks training-pack starts before they go into Striker: what the feed does when nobody plays it, and
// whether a car starting where the pack puts it can score with its first touch.
//
//   shot_finisher <arena.cmf> <shots.txt> <out.csv> [any-goal]
//
// Every input line: name car(x y z) pitch yaw roll ball(x y z) pitch yaw speed, angles in Unreal units,
// and optionally the car's starting speed. With any-goal the search stops at the first goal it finds.
// A goal shows the shot can be scored. It says nothing about how hard it feels.

#include "LabKit.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace kit;

namespace {

struct Shot { std::string name; Start start; };
struct Feed {
    std::vector<BallState> points;
    float wall = -1.f, wallX = 0.f, wallZ = 0.f; // First contact with the end wall on the goal's side.
    bool scores = false;
};
constexpr int horizon = 600;

Feed watch(Arena& a, const Start& start)
{
    Feed f;
    a.place(start);
    auto parked = a.car->GetState();
    parked.pos = {0.f, -5000.f, 17.f};
    a.car->SetState(parked);
    for (int i = 0; i < horizon; ++i) {
        const auto b = a.arena.ball->GetState();
        if (f.wall < 0.f && !f.points.empty() && b.pos.y > 4950.f && f.points.back().vel.y > 100.f && b.vel.y < 0.f) {
            f.wall = i * dt; f.wallX = b.pos.x; f.wallZ = b.pos.z;
        }
        f.points.push_back(b);
        a.arena.Step(1);
        if (a.arena.IsBallScored()) { f.scores = true; break; }
    }
    return f;
}

struct Play { float score = -1e6f, touch = 0.f, speed = 0.f; Vec at; bool goal = false; };

Play attempt(Arena& a, const Start& start, const Feed& feed, const Settings& s)
{
    const int last = static_cast<int>(feed.points.size()) - 2;
    const int meet = std::clamp(static_cast<int>(Range{60.f, 460.f}.at(s[0])), 30, last);
    const auto& ball = feed.points[meet];
    const Vec aim{Range{-780.f, 780.f}.at(s[1]), 5200.f, Range{100.f, 560.f}.at(s[2])};
    Vec behind = unit(aim - ball.pos);
    const Vec side = unit(flat(behind)).Cross(Vec(0.f, 0.f, 1.f));
    const Vec target = ball.pos - unit(behind + side * Range{-.9f, .9f}.at(s[3]) + Vec(0.f, 0.f, Range{-.5f, .7f}.at(s[4]))) * Range{90.f, 170.f}.at(s[5]);
    const bool air = s[6] > .5f || ball.pos.z > 330.f;
    const int jump = meet - static_cast<int>(air ? Range{30.f, 190.f}.at(s[7]) : Range{6.f, 60.f}.at(s[7]));
    const int held = static_cast<int>(Range{4.f, 26.f}.at(s[8]));
    const int flip = meet - static_cast<int>(Range{-2.f, 26.f}.at(s[9]));
    const bool flips = s[10] > .4f, stays = !air && target.z < 60.f && s[11] > .5f;
    int touch = -1;
    Play p;
    float nearest = 1e6f;
    const auto run = a.run(start, meet + 40, [&](int t, Sample& now, CarControls& c) {
        if (touch >= 0) return false;
        const auto& car = now.car;
        nearest = std::min(nearest, length(car.pos - now.ball.pos));
        const float left = std::max(.05f, (meet - t) * dt);
        if (t < jump || stays || (car.isOnGround && t < jump + 3)) {
            driveTo(car, target, c);
            holdSpeed(car, std::min(2300.f, length(flat(target - car.pos)) / left), c);
            c.handbrake = std::abs(c.steer) > .95f && std::abs(car.angVel.z) < 2.5f && unit(flat(target - car.pos)).Dot(car.rotMat.forward) < .2f;
            if (!stays && t >= jump) c.jump = true;
        } else {
            c.jump = t < jump + held;
            c.throttle = 1.f;
            if (air) {
                const Vec drift = car.pos + car.vel * left + Vec(0.f, 0.f, -325.f * left * left);
                const Vec need = target - drift;
                turnTo(car, length(need) > 40.f ? unit(need) : unit(flat(behind)), {0.f, 0.f, 1.f}, c);
                c.boost = length(need) > 60.f && unit(need).Dot(car.rotMat.forward) > .7f;
                if (t >= jump + held + 2 && t < jump + held + 5 && s[12] > .4f) { c.jump = true; c.pitch = c.yaw = c.roll = 0.f; }
            } else if (flips && t >= flip && t > jump + held + 1 && t < flip + 4) {
                const Vec way = unit(flat(now.ball.pos - car.pos));
                c.jump = true;
                c.pitch = -way.Dot(unit(flat(car.rotMat.forward)));
                c.yaw = way.Dot(unit(flat(car.rotMat.right)));
                c.roll = 0.f;
            } else {
                turnTo(car, flat(unit(target - car.pos)), {0.f, 0.f, 1.f}, c);
                c.boost = length(flat(target - car.pos)) / left > length(flat(car.vel)) + 60.f;
            }
        }
        if (now.ball.pos.y > 5200.f) return false;
        if (a.justHit()) { touch = t; return false; }
        return true;
    }, true);
    if (!run.touches && touch < 0) { p.score = -nearest; return p; }
    // The struck ball flies on alone, so a second touch can't earn the goal.
    a.arena.Step(2);
    auto parked = a.car->GetState();
    parked.pos = {0.f, -5000.f, 17.f}; parked.vel = {};
    p.at = a.arena.ball->GetState().pos; p.touch = run.samples.size() * dt; p.speed = length(a.arena.ball->GetState().vel);
    a.car->SetState(parked);
    float miss = 1e5f;
    for (int i = 0; i < 480; ++i) {
        const auto b = a.arena.ball->GetState();
        const Vec gap{std::max(0.f, std::abs(b.pos.x) - 800.f), std::max(0.f, 5200.f - b.pos.y), std::max(0.f, b.pos.z - 540.f)};
        miss = std::min(miss, length(gap));
        a.arena.Step(1);
        if (a.arena.IsBallScored() && a.arena.ball->GetState().pos.y > 0.f) { p.goal = true; break; }
    }
    p.score = p.goal ? 5000.f + p.speed - 200.f * p.touch : 500.f - miss * .1f;
    return p;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 4) { std::cerr << "shot_finisher <arena.cmf> <shots.txt> <out.csv>\n"; return 2; }
    sim::initialize(argv[1]);
    std::ifstream in(argv[2]);
    std::ofstream out(argv[3]);
    out << "name,scores alone,wall time,wall x,wall z,goal,touch time,touch x,touch y,touch z,shot speed\n";
    constexpr float unreal = 2.f * pi / 65536.f;
    Arena first;
    for (std::string line; std::getline(in, line);) {
        std::istringstream row(line);
        Shot shot;
        float cp, cy, cr, bp, by, speed;
        auto& c = shot.start.car; auto& b = shot.start.ball;
        if (!(row >> shot.name >> c.pos.x >> c.pos.y >> c.pos.z >> cp >> cy >> cr >> b.pos.x >> b.pos.y >> b.pos.z >> bp >> by >> speed)) continue;
        c.pos.z = std::min(c.pos.z, 17.05f); // Packs start the car a little above the floor.
        c.rotMat = Angle(cy * unreal, cp * unreal, cr * unreal).ToRotMat();
        c.isOnGround = true; c.boost = 100.f;
        float rolling = 0.f;
        if (row >> rolling) c.vel = c.rotMat.forward * rolling;
        const float flatSpeed = speed * std::cos(bp * unreal);
        b.vel = {flatSpeed * std::cos(by * unreal), flatSpeed * std::sin(by * unreal), speed * std::sin(bp * unreal)};
        const auto feed = watch(first, shot.start);
        Play best;
        if (!feed.scores || feed.points.size() > 120) {
            const auto found = search(13, [&](Arena& a, const Settings& s) { return attempt(a, shot.start, feed, s).score; }, 14, 900, 7, nullptr, .30f, argc > 4 ? 4000.f : 6200.f);
            best = attempt(first, shot.start, feed, found.settings);
        }
        out << shot.name << ',' << feed.scores << ',' << feed.wall << ',' << feed.wallX << ',' << feed.wallZ << ',' << best.goal << ',' << best.touch
            << ',' << best.at.x << ',' << best.at.y << ',' << best.at.z << ',' << best.speed << '\n' << std::flush;
    }
}
