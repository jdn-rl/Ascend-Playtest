// Flies each named reset the way its tutorial describes it, thousands of times with different starts and timings,
// keeps the tries where the wheels really get the flip back, and shows what src/FreestyleScore.h calls them.
// Usage: reset_runs <arena.cmf> [tries]. Not part of ctest.

#include "LabKit.h"
#include "../../src/FreestyleScore.h"

#include <map>

using namespace kit;
namespace fs = ascend::freestyle;

namespace {

struct Way {
    const char* name;
    std::vector<fs::Reset> right;   // What it may be called.
    float pitch, bank;              // Start pose in degrees: nose up from level, then rolled about the nose. 180 is wheels up.
    float forward, side;            // The flip. Side is to the right.
    float cancel, roll, yaw;        // Held after the flip: against it, air roll and side stick.
    float spin = 0.f, spinYaw = 0.f; // Air roll and side stick held on the way, up to `spinFor` seconds.
    float spinFor = 0.f;
    bool stall = false, preTouch = false;
};

const std::vector<Way> ways{
    {"plain", {fs::Reset::plain}, 0, 180, 0, 0, 0, 0, 0},
    {"arsenal", {fs::Reset::arsenal}, 55, 180, 0, 0, 0, 0, 0},
    {"front flip", {fs::Reset::frontFlip}, 20, 0, 1, 0, 0, 0, 0},
    {"rapid straight", {fs::Reset::rapid}, 20, 0, 1, 0, 1, 0, 0},
    {"rapid diagonal", {fs::Reset::rapid}, 20, 20, .7f, .7f, 1, 1, 0},
    {"tko", {fs::Reset::tko}, 25, -25, .7f, .7f, 1, 1, 0, 0, 0, 0, false, true},
    {"side flip", {fs::Reset::plain}, 0, 90, 0, 1, 0, 0, 0},
    {"muirie", {fs::Reset::muirie}, -20, 180, -1, 0, 0, 0, 0},
    {"muirie cancel", {fs::Reset::muirieCancel}, 50, 180, -1, 0, 1, 0, 0},
    {"maktuf", {fs::Reset::maktuf}, 35, 90, -.8f, .6f, 1, 1, .7f},
    {"360 maktuf", {fs::Reset::maktuf360}, 35, 90, -.8f, .6f, 1, 1, .7f, -1, 0, 1.4f},
    {"stall", {fs::Reset::stall}, 0, 90, 0, 0, 0, 0, 0, 0, 0, 0, true},
    {"novice", {fs::Reset::novice}, 0, 90, 0, 0, 0, 0, 0, -1, 1, 1.5f, true},
    {"heli", {fs::Reset::heli}, 0, 180, 0, 0, 0, 0, 0, 0, 1, 1.1f, true},
    {"jakze", {fs::Reset::jakze}, -20, 40, .9f, .4f, 1, 0, .8f, 1, 1, 1.2f},
};

fs::Frame frameOf(const Sample& s, const CarState& after, const BallState& ballAfter, bool touched)
{
    const auto vec = [](Vec v) { return ascend::lab::Vec{v.x, v.y, v.z}; };
    fs::Frame f;
    f.position = vec(after.pos); f.velocity = vec(after.vel); f.spin = vec(after.angVel);
    f.forward = vec(after.rotMat.forward); f.right = vec(after.rotMat.right); f.up = vec(after.rotMat.up);
    f.pitch = s.controls.pitch; f.yaw = s.controls.yaw; f.roll = s.controls.roll;
    f.jump = s.controls.jump; f.boost = s.controls.boost;
    f.grounded = after.isOnGround; f.dodging = after.isFlipping; f.doubleJumped = after.hasDoubleJumped; f.hasFlip = after.HasFlipOrJump();
    f.touching = touched;
    f.ball = vec(ballAfter.pos); f.ballVelocity = vec(ballAfter.vel);
    return f;
}

// One try. Returns the name it was given, or nothing when the wheels never got the flip back.
std::optional<fs::Reset> fly(Arena& arena, const Way& way, std::mt19937& random, bool& flipFirst, float& noseUp)
{
    std::uniform_real_distribution<float> any(-1.f, 1.f);
    std::uniform_real_distribution<float> part(0.f, 1.f);
    const float mirror = part(random) < .5f ? 1.f : -1.f;
    const float rad = pi / 180.f, pitch = (way.pitch + 20.f * any(random)) * rad, bank = mirror * (way.bank + 22.f * any(random)) * rad;
    Start s;
    s.car.pos = {0.f, 0.f, 1000.f};
    const Vec forward{0.f, std::cos(pitch), std::sin(pitch)}, up0{0.f, -std::sin(pitch), std::cos(pitch)}, right0 = up0.Cross(forward);
    s.car.rotMat.forward = forward;
    s.car.rotMat.up = up0 * std::cos(bank) + right0 * std::sin(bank);
    s.car.rotMat.right = s.car.rotMat.up.Cross(forward);
    s.car.isOnGround = false;
    s.car.hasJumped = false;
    s.car.boost = 100.f;
    s.car.vel = {0.f, 500.f, 420.f};
    s.car.angVel = {any(random), any(random), any(random)};
    const bool flips = way.forward != 0.f || way.side != 0.f;
    const int wait = 22 + static_cast<int>(part(random) * 30.f) + static_cast<int>(way.spinFor * (.85f + .3f * part(random)) * 120.f);
    // The ball drifts in from wherever the wheels are going to be. With both in free flight only the difference matters.
    Vec toward{any(random), any(random), any(random)};
    if (!flips && !way.stall) toward = s.car.rotMat.up * -1.f + toward * .25f;
    else toward = Vec{0.f, .45f, .8f} + toward * .75f;
    toward = unit(toward);
    const float gap = 175.f + 170.f * part(random), closing = way.stall ? 150.f + 350.f * part(random) : 40.f + 300.f * part(random);
    s.ball.pos = s.car.pos + toward * gap;
    s.ball.vel = s.car.vel - toward * closing;
    if (way.spinFor > 0.f || way.stall) { // Kept away until the spin is done.
        const float hold = static_cast<float>(wait) / 120.f;
        s.ball.pos = s.car.pos + toward * (gap + closing * hold);
        s.car.vel.z += 300.f; s.ball.vel.z += 300.f;
    }
    const float cancelAfter = 2.f + 12.f * part(random), cancelFor = 25.f + 50.f * part(random), rollFor = 12.f + 40.f * part(random);
    int flipTick = -1;
    const auto drive = [&](int tick, bool light, CarControls& c) {
        if (way.spinFor > 0.f && flipTick < 0 && tick < wait - 8) { c.roll = way.spin * mirror; c.yaw = way.spinYaw * mirror; }
        bool go = (flips || way.stall) && tick >= wait;
        if (way.preTouch) go = tick >= 20 && light; // The light touch and the flip are one motion.
        if (go && flipTick < 0) {
            flipTick = tick;
            c.jump = true;
            if (way.stall) { c.roll = mirror; c.yaw = -mirror; }
            else { c.pitch = -way.forward; c.yaw = way.side * mirror; }
        } else if (flipTick >= 0) {
            const float since = static_cast<float>(tick - flipTick);
            if (way.stall) { if (since < 60.f) { c.roll = mirror; c.yaw = -mirror; } }
            else {
                if (since > cancelAfter && since < cancelAfter + cancelFor && way.cancel != 0.f) c.pitch = way.forward > 0.f ? 1.f : -1.f;
                if (since > cancelAfter && since < cancelAfter + rollFor) { c.roll = way.roll * mirror; c.yaw = way.yaw * mirror; }
            }
        }
    };
    arena.hand = false;
    if ((flips || way.stall) && !way.preTouch) {
        // Fly it once with the ball far away to see where the wheels end up, then put the ball there.
        const auto real = s.ball;
        s.ball.pos = {3000.f, -4000.f, 100.f}; s.ball.vel = {};
        arena.place(s);
        const int meet = wait + 26 + static_cast<int>(part(random) * 60.f);
        for (int tick = 0; tick < meet; ++tick) { CarControls c; drive(tick, false, c); arena.car->controls = c; arena.arena.Step(1); }
        const auto end = arena.car->GetState();
        const float after = static_cast<float>(meet) / 120.f;
        const Vec off{any(random), any(random), any(random)};
        s.ball = real;
        s.ball.vel = (end.pos - s.car.pos + Vec{0.f, 0.f, 325.f * after * after}) / after + off * 120.f;
        const Vec at = end.pos - end.rotMat.up * 122.f + end.rotMat.forward * 45.f * any(random) + end.rotMat.right * 25.f * any(random);
        s.ball.pos = at - s.ball.vel * after + Vec{0.f, 0.f, 325.f * after * after};
        flipTick = -1;
        if ((s.ball.pos - s.car.pos).Length() < 170.f) return std::nullopt;
    }
    fs::Scorer scorer;
    std::optional<fs::Reset> named;
    arena.place(s);
    for (int tick = 0; tick < 420 && !named; ++tick) {
        Sample now{arena.car->GetState(), arena.arena.ball->GetState(), {}, false};
        drive(tick, arena.justHit(), now.controls);
        arena.car->controls = now.controls;
        arena.arena.Step(1);
        const auto old = scorer.resets();
        scorer.step(frameOf(now, arena.car->GetState(), arena.arena.ball->GetState(), arena.justHit()), dt);
        if (scorer.resets() > old) {
            flipFirst = flipTick >= 0 && tick - flipTick > 7 && tick - flipTick < (way.stall ? 180 : 110); // Any later has nothing to do with the flip.
            for (const auto& a : scorer.awards()) if (a.kind == fs::Kind::reset) named = a.reset;
            noseUp = arena.car->GetState().rotMat.forward.z;
        }
    }
    if ((flips || way.stall) && !flipFirst) return std::nullopt; // Got it before the flip: another reset altogether.
    return named;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    sim::initialize(argv[1]);
    const int tries = argc > 2 ? std::atoi(argv[2]) : 40000;
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    for (const auto& way : ways) {
        std::map<int, int> names;
        std::mutex lock;
        std::vector<std::thread> pool;
        for (unsigned t = 0; t < threads; ++t) pool.emplace_back([&, t] {
            Arena arena;
            std::mt19937 random(71u + t * 977u);
            for (int i = 0; i < tries / static_cast<int>(threads); ++i) {
                bool flipFirst = false;
                float noseUp = 0.f;
                if (const auto named = fly(arena, way, random, flipFirst, noseUp)) {
                    if (way.right.front() == fs::Reset::arsenal && noseUp < fs::limits::noseUp) continue; // Rolled level on the way: a plain one.
                    std::lock_guard guard(lock);
                    ++names[static_cast<int>(*named)];
                }
            }
        });
        for (auto& thread : pool) thread.join();
        int all = 0, good = 0;
        for (const auto& [n, count] : names) {
            all += count;
            for (const auto r : way.right) good += static_cast<int>(r) == n ? count : 0;
            // Any of them can end nose up, and that is an Arsenal by its own rule.
            if (n == static_cast<int>(fs::Reset::arsenal) && way.right.front() != fs::Reset::arsenal) all -= count;
        }
        std::printf("%-15s %5d resets, %5.1f%% right:", way.name, all, all ? 100.f * good / all : 0.f);
        for (const auto& [n, count] : names) std::printf("  %s %d", fs::resetNames[n], count);
        std::printf("\n");
    }
}
