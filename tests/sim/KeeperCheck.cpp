// How often Sensei keeps out a ceiling shot: many shots like a player's, against the keeper of MechanicsLabKeeper.h.
// keeper_check <arena.cmf> [shots]
#include "LabKit.h"
#include "../../src/MechanicsLabKeeper.h"

#include <cstdio>
#include <cstdlib>

using namespace kit;
namespace lab = ascend::lab;

int main(int argc, char** argv)
{
    if (argc < 2) return 1;
    sim::initialize(argv[1]);
    const int shots = argc > 2 ? std::atoi(argv[2]) : 1000;
    Arena a;
    a.hand = false;
    for (const unsigned wins : {0u, 1u, 3u, 5u}) {
        std::mt19937 rng(7);
        const auto pick = [&](float lo, float hi) { return std::uniform_real_distribution<float>{lo, hi}(rng); };
        int in = 0, saved = 0, jumped = 0, reached = 0;
        float ahead = 0.f;
        for (int n = 0; n < shots; ++n) {
            // The ball comes off the side wall towards the middle, then the flip sends it at a spot in the net.
            Start s;
            const float side = n % 2 ? 1.f : -1.f, wait = pick(1.5f, 2.3f), speed = pick(1300.f, 2600.f);
            const Vec hit{side * pick(200.f, 1500.f), pick(1700.f, 3300.f), pick(450.f, 1150.f)};
            const Vec drift{-side * pick(300.f, 800.f), pick(700.f, 1200.f), pick(-450.f, -50.f)};
            s.ball.vel = {drift.x, drift.y, drift.z + 650.f * wait};
            s.ball.pos = {hit.x - drift.x * wait, hit.y - drift.y * wait, hit.z - s.ball.vel.z * wait + 325.f * wait * wait};
            s.ball.pos.x = std::clamp(s.ball.pos.x, -3950.f, 3950.f);
            s.ball.pos.z = std::clamp(s.ball.pos.z, 120.f, 1900.f);
            s.car.pos = {0.f, 4700.f, 17.f};
            s.car.rotMat = Angle{-pi / 2.f, 0.f, 0.f}.ToRotMat();
            s.car.isOnGround = true;
            const Vec target{pick(-720.f, 720.f), 5150.f, pick(110.f, 540.f)};
            bool shot = false, leapt = false, goalWithout = false;
            const auto play = [&](bool keeper) {
                shot = false;
                return a.run(s, 620, [&](int t, const Sample& now, CarControls& c) {
                    if (!shot && t >= static_cast<int>(wait / dt)) {
                        shot = true;
                        auto ball = a.arena.ball->GetState();
                        const Vec gap = target - ball.pos;
                        const float time = std::hypot(gap.x, gap.y) / speed;
                        ball.vel = {gap.x / time, gap.y / time, gap.z / time + 325.f * time};
                        a.arena.ball->SetState(ball);
                    }
                    if (a.arena.IsBallScored() || (shot && now.ball.vel.y < 0.f && !keeper)) return false;
                    if (!keeper) { c.jump = false; return true; }
                    const auto v = [](Vec p) { return lab::Vec{p.x, p.y, p.z}; };
                    const auto move = lab::keepGoal(lab::Drill::versusCeiling, wins, v(now.car.pos), v(now.car.vel), v(now.car.rotMat.forward), v(now.ball.pos), v(now.ball.vel));
                    c.throttle = move.throttle; c.steer = move.steer; c.jump = move.jump;
                    leapt |= move.jump;
                    return true;
                });
            };
            const auto keep = s.car;
            s.car.pos = {-3000.f, -4000.f, 17.f};
            goalWithout = play(false).goal;
            s.car = keep;
            if (!goalWithout) continue;
            const auto r = play(true);
            ++in; saved += !r.goal; jumped += leapt; reached += a.hit();
            ahead += 4700.f - r.samples.back().car.pos.y;
        }
        std::printf("%u goals so far: %d on target, saved %.0f%%, jumped %.0f%%, touched %.0f%%, ends %.0f out\n", wins, in,
            100.f * saved / in, 100.f * jumped / in, 100.f * reached / in, ahead / in);
    }
}
