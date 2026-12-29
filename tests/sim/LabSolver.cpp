// Works out the inputs for Sensei's demonstrations in RocketSim and saves each one as a full-rate run.
// Not part of ctest: it needs a RocketSim checkout and the mesh from tests/sim/make_arena_mesh.py.
//
//   LabSolver <mesh> <output folder> <name> [seed]
//
// Every mechanic is a controller with a few timing settings. The search keeps the settings whose run does the
// mechanic the way it is taught: the scores below follow the steps in research/MECHANICS_LAB_REFERENCES.md.

#include "LabKit.h"
#ifdef BENCHMARK_SHOTS
#include "BenchmarkPlan.h"
#endif

#include <array>
#include <string_view>
#include <sstream>
#include <fstream>
#include <cstring>
#include <map>

using namespace kit;

namespace {

Vec side(Vec forward) { return {-forward.y, forward.x, 0.f}; } // Right of a flat heading.

CarState onGround(Vec position, float yaw, float speed = 0.f)
{
    CarState s;
    s.pos = {position.x, position.y, 17.f};
    s.rotMat = Angle{yaw, 0.f, 0.f}.ToRotMat();
    s.vel = s.rotMat.forward * speed;
    s.boost = 100.f;
    return s;
}
BallState away()
{
    BallState b;
    b.pos = {3400.f, 4400.f, 93.f};
    return b;
}

struct Job {
    std::function<Run(Arena&, const Settings&)> play;
    std::function<float(const Run&)> score;
    std::size_t size;
    int rounds = 24, perRound = 4000;
};

float speedOf(const CarState& s) { return flat(s.vel).Length(); }
bool tap(int tick, int from, int length) { return tick >= from && tick < from + length; }

// ---- Wavedash: a short hop, nose up so the back wheels land first, then a front flip as they touch. ----
Job wavedash()
{
    return {[](Arena& a, const Settings& u) {
        const int hop = 60, held = static_cast<int>(Range{3, 9}.at(u[0]));
        const int leanFrom = hop + static_cast<int>(Range{0, 30}.at(u[1])), leanFor = static_cast<int>(Range{6, 50}.at(u[2]));
        const int dash = hop + static_cast<int>(Range{40, 130}.at(u[3]));
        const int levelFrom = leanFrom + leanFor + static_cast<int>(Range{0, 40}.at(u[4]));
        const float level = Range{0.f, 1.f}.at(u[5]);
        return a.run({onGround({0.f, -2400.f, 0.f}, pi / 2.f), away()}, 330, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, hop, held) || tap(t, dash, 4);
            if (t >= leanFrom && t < leanFrom + leanFor) c.pitch = 1.f;
            if (t >= levelFrom && t < dash && s.car.rotMat.forward.z > .05f) c.pitch = -level * .6f;
            if (tap(t, dash, 8)) c.pitch = -1.f;
            return true;
        });
    }, [](const Run& r) {
        float score = 0.f;
        int flip = -1, land = -1, down = -1;
        float before = 0.f, nose = 0.f;
        for (int i = 61; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i].car;
            if (flip < 0) nose = std::max(nose, s.rotMat.forward.z);
            if (flip < 0 && s.isFlipping) { flip = i; before = speedOf(r.samples[i - 1].car); down = r.samples[i - 1].car.pos.z < 60.f; }
            if (flip >= 0 && land < 0 && i > flip + 2 && s.isOnGround) land = i;
            score -= s.rotMat.up.z < .7f ? 2.f : 0.f;
        }
        if (flip < 0 || land < 0) return -1000.f;
        score += speedOf(r.samples[std::min<std::size_t>(land + 20, r.samples.size() - 1)].car) - before;
        const auto& touch = r.samples[flip - 1].car; // Only the back wheels are down when the flip starts.
        const bool back = (touch.wheelsWithContact[2] || touch.wheelsWithContact[3]) && !touch.wheelsWithContact[0] && !touch.wheelsWithContact[1];
        score -= 900.f * std::abs(std::clamp(touch.rotMat.forward.z, .28f, .5f) - touch.rotMat.forward.z) + (back ? 0.f : 250.f);
        score -= 3.f * static_cast<float>(land - flip) + (nose > .6f ? 200.f : 0.f) + (down ? 0.f : 100.f);
        for (std::size_t i = land + 10; i < r.samples.size(); ++i) score -= r.samples[i].car.isOnGround ? 0.f : 8.f;
        return score;
    }, 6};
}

// ---- Zap dash: land on the front wheels, jump as the back wheels come down, then dash straight away. ----
Job zapDash()
{
    return {[](Arena& a, const Settings& u) {
        const int hop = 60, held = static_cast<int>(Range{3, 24}.at(u[0]));
        const int leanFor = static_cast<int>(Range{8, 80}.at(u[1]));
        const int zap = hop + static_cast<int>(Range{60, 220}.at(u[2])), zapHeld = static_cast<int>(Range{2, 8}.at(u[3]));
        const int dash = zap + static_cast<int>(Range{8, 90}.at(u[4]));
        const float hold = Range{0.f, 1.f}.at(u[5]), catchUp = Range{-1.f, 1.f}.at(u[6]);
        return a.run({onGround({0.f, -2600.f, 0.f}, pi / 2.f), away()}, 420, [&](int t, const Sample&, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, hop, held) || tap(t, zap, zapHeld) || tap(t, dash, 4);
            if (t >= hop && t < hop + leanFor) c.pitch = -1.f;
            else if (t >= hop + leanFor && t < zap) c.pitch = -hold;
            else if (t >= zap + zapHeld && t < dash) c.pitch = catchUp;
            if (tap(t, dash, 8)) c.pitch = -1.f;
            return true;
        });
    }, [](const Run& r) {
        int front = -1, back = -1, zap = -1, flip = -1, land = -1;
        float before = 0.f, pop = 0.f, score = 0.f, start = 0.f;
        bool off = false;
        for (int i = 61; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i].car;
            const auto* w = s.wheelsWithContact;
            const bool f = w[0] || w[1], b = w[2] || w[3];
            off |= !f && !b;
            if (off && front < 0 && f) { front = i; if (b) return -900.f; start = speedOf(s); }
            if (front >= 0 && back < 0 && b) back = i;
            if (front >= 0 && zap < 0 && r.samples[i].controls.jump && !r.samples[i - 1].controls.jump) zap = i;
            if (zap >= 0 && flip < 0) pop = std::max(pop, s.rotMat.forward.z);
            if (flip < 0 && s.isFlipping) { flip = i; before = speedOf(r.samples[i - 1].car); }
            if (flip >= 0 && land < 0 && i > flip + 2 && s.isOnGround) land = i;
            if (s.worldContact.hasContact) score -= 4.f; // Sparks: the bumper or floor scraped.
            score -= s.rotMat.up.z < .5f ? 25.f : 0.f;
        }
        if (front < 0) return -1000.f;
        if (r.samples[front - 1].car.rotMat.forward.z > -.2f) return -950.f - 100.f * r.samples[front - 1].car.rotMat.forward.z;
        if (back < 0 || zap < 0) return -800.f;
        if (zap < back) return -700.f - std::abs(zap - back);
        if (flip < 0 || flip < zap) return -600.f;
        if (land < 0) return -500.f;
        score += speedOf(r.samples[std::min<std::size_t>(land + 20, r.samples.size() - 1)].car) - start;
        score -= 3000.f * std::abs(std::clamp(r.samples[front - 1].car.rotMat.forward.z, -.45f, -.22f) - r.samples[front - 1].car.rotMat.forward.z);
        score += 300.f * std::min(pop, .5f) - 4.f * static_cast<float>(land - zap) - 5.f * static_cast<float>(zap - back);
        (void)before;
        for (std::size_t i = land + 10; i < r.samples.size(); ++i) score -= r.samples[i].car.isOnGround ? 0.f : 8.f;
        return score;
    }, 7};
}

// ---- Chain dash: slam down, turn side on, then side flips that each start from the wheels. ----
// Worked out one dash at a time: every dash starts from the state the last one left.
Run chainDash(unsigned seed)
{
    static Arena shared;
    const Job setup{[](Arena& a, const Settings& u) {
        const int hop = 84, lean = static_cast<int>(Range{8, 40}.at(u[0])), slam = static_cast<int>(Range{10, 50}.at(u[1]));
        const int turned = hop + lean + slam, turn = static_cast<int>(Range{16, 80}.at(u[2]));
        const float level = Range{0.f, 1.f}.at(u[3]), tilt = Range{.2f, 1.2f}.at(u[4]);
        Vec facing;
        return a.run({onGround({0.f, -2600.f, 0.f}, pi / 2.f), away()}, 250, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, hop, 4);
            if (t >= hop && t < hop + lean) c.pitch = -1.f;
            c.boost = t < 50 || (t >= hop + lean && t < turned);
            if (t >= turned && t < turned + turn) { c.yaw = 1.f; c.pitch = level; }
            else if (t >= turned + turn) turnTo(s.car, {.95f, .3f, 0.f}, {0.f, -tilt, 1.f}, c); // Side on, trailing wheels low.
            for (bool w : s.car.wheelsWithContact) if (t > hop + 20 && w) return false;
            return true;
        });
    }, [](const Run& r) {
        const auto& s = r.samples.back().car;
        const float turned = degrees(flat(s.rotMat.forward), flat(s.vel));
        return 1000.f - 8.f * std::abs(std::clamp(turned, 60.f, 90.f) - turned) - 1600.f * std::abs(s.rotMat.right.z * (s.rotMat.right.y > 0 ? 1.f : -1.f) - .42f)
            + .3f * speedOf(s) - 500.f * std::abs(s.rotMat.forward.z) - (s.worldContact.hasContact ? 500.f : 0.f) - (r.samples.size() > 248 ? 800.f : 0.f);
    }, 5};
    const auto opened = search(setup.size, [&](Arena& a, const Settings& u) { return setup.score(setup.play(a, u)); }, 16, 1500, seed);
    Run whole = setup.play(shared, opened.settings);
    Start from = shared.state();
    CarControls last = whole.samples.back().controls;
    constexpr int dashes = 2, each = 7;
    const auto play = [&, from, last](Arena& a, const Settings& u) {
        auto start = from;
        start.car.lastControls = last;
        const float way = from.car.rotMat.right.Dot(from.car.vel) > 0.f ? 1.f : -1.f;
        struct Part { int hop, flip, hold, slide; float before, between; } parts[dashes];
        int at = 0;
        for (int i = 0; i < dashes; ++i) {
            const float* p = &u[i * each];
            auto& part = parts[i];
            part.hop = i ? at + 6 + static_cast<int>(Range{0, 34}.at(p[0])) : 0;
            part.flip = i ? part.hop + 3 + static_cast<int>(Range{0, 100}.at(p[1])) : 1 + static_cast<int>(Range{0, 9}.at(p[1]));
            part.before = Range{-1.f, 1.f}.at(p[2]);
            part.between = Range{-1.f, 1.f}.at(p[3]);
            part.hold = static_cast<int>(Range{2, 40}.at(p[4]));
            part.slide = static_cast<int>(Range{0, 30}.at(p[5]));
            at = part.flip;
        }
        return a.run(start, at + 40, [&](int t, const Sample&, CarControls& c) {
            c.throttle = 1.f;
            int now = 0;
            while (now + 1 < dashes && t >= parts[now].flip + parts[now].hold) ++now;
            const auto& p = parts[now];
            const auto& was = parts[std::max(0, now - 1)];
            c.handbrake = t < was.flip + was.slide + (now ? 0 : p.slide);
            for (int i = 0; i < dashes; ++i) c.jump |= (i && tap(t, parts[i].hop, 2)) || tap(t, parts[i].flip, 2);
            c.roll = t < p.hop ? p.before * way : t < p.flip ? p.between * way : t < p.flip + p.hold ? way : 0.f;
            return true;
        });
    };
    const auto score = [&, from](const Run& r) {
        float value = 0.f;
        int flip = -1, landed = 0, count = 0;
        for (int i = 1; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i].car;
            const auto& was = r.samples[i - 1].car;
            if (s.isOnGround && !was.isOnGround) { if (flip > landed) value += 250.f - 8.f * std::max(0, i - flip - 10); landed = i; }
            if (s.isFlipping && !was.isFlipping) {
                int wheels = 0;
                for (bool w : was.wheelsWithContact) wheels += w;
                if (wheels || was.pos.z < 40.f) { ++count; value += 400.f; }
                flip = i;
            }
            if (s.worldContact.hasContact) value -= 10.f;
            if (s.rotMat.up.z < .4f) value -= 12.f;
        }
        const auto& end = r.samples.back().car;
        return value + (speedOf(end) - speedOf(from.car)) - 1.f * r.samples.size() + (end.isOnGround ? 100.f : 0.f);
    };
    const auto found = search(dashes * each, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 50, 12000, seed);
    const auto part = play(shared, found.settings);
    std::printf("score %.0f\n", found.score);
    whole.samples.insert(whole.samples.end(), part.samples.begin(), part.samples.end());
    from = shared.state();
    const auto end = shared.run(from, 170, [&](int, const Sample& s, CarControls& c) {
        c.throttle = 1.f;
        c.handbrake = s.car.isOnGround && degrees(flat(s.car.rotMat.forward), flat(s.car.vel)) > 15.f;
        if (s.car.isOnGround) driveTo(s.car, s.car.pos + flat(s.car.vel), c);
        else turnTo(s.car, flat(s.car.vel), {0.f, 0.f, 1.f}, c);
        return true;
    });
    whole.samples.insert(whole.samples.end(), end.samples.begin(), end.samples.end());
    return whole;
}

// ---- Stall: air roll one way, stick the other way, jump. The car hangs while it keeps spinning. ----
Job stall()
{
    return {[](Arena& a, const Settings& u) {
        const int press = 12 + static_cast<int>(Range{50, 110}.at(u[0]));
        const int spinFrom = press - static_cast<int>(Range{4, 30}.at(u[1]));
        return a.run({onGround({0.f, -1400.f, 0.f}, pi / 2.f), away()}, 420, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, 12, 24) || tap(t, press, 4);
            c.boost = t >= 12 && t < spinFrom;
            if (t >= 12 && t < 40) c.pitch = 1.f;
            if (t >= 40 && t < spinFrom) turnTo(s.car, {0.f, .45f, .9f}, {0.f, -.9f, .45f}, c);
            if (t >= spinFrom && t < press + 50) { c.pitch = 0.f; c.roll = 1.f; c.yaw = -1.f; }
            if (t >= press + 50 && !s.car.isOnGround) turnTo(s.car, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}, c);
            return true;
        });
    }, [](const Run& r) {
        int flip = -1;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) if (r.samples[i].car.isFlipping) { flip = i; break; }
        if (flip < 0) return -1000.f;
        const float z = r.samples[flip].car.pos.z, later = r.samples[std::min<std::size_t>(flip + 40, r.samples.size() - 1)].car.pos.z;
        const auto& end = r.samples.back().car;
        return 600.f - std::abs(z - 560.f) - 2.f * std::abs(later - z) + (end.isOnGround && end.rotMat.up.z > .9f ? 200.f : 0.f);
    }, 2, 6, 600};
}


// ---- Carrying the ball on the car. Shared by the dribble and every flick that starts from one. ----
struct Carry {
    float along = 12.f, across = 0.f; // Where the ball should sit, ahead of and to the right of the car's middle.
    float kAcross = .018f, dAcross = .010f, kAlong = 4.f, dAlong = 3.f, kSpeed = 0.f, speed = 900.f;
    void drive(const Sample& s, CarControls& c, float turn = 0.f) const
    {
        const auto& m = s.car.rotMat;
        const Vec gap = s.ball.pos - s.car.pos, slip = s.ball.vel - s.car.vel;
        c.steer = std::clamp((gap.Dot(m.right) - across) * kAcross + slip.Dot(m.right) * dAcross + turn, -1.f, 1.f);
        const float push = (gap.Dot(m.forward) - along) * kAlong + slip.Dot(m.forward) * dAlong
            + (s.car.vel.Dot(m.forward) - speed) * kSpeed; // Like balancing a stick: speed up first to slow down.
        // Throttle only pushes about 700 uu/s^2 at this speed. Letting go slows the car gently.
        c.throttle = std::clamp(push / 700.f, -1.f, 1.f);
        if (c.throttle < -.02f && push > -520.f) c.throttle = 0.f;
        else if (std::abs(c.throttle) < .05f) c.throttle = .05f;
    }
};
inline bool onCar(const Sample& s)
{
    const Vec gap = s.ball.pos - s.car.pos;
    return s.ball.pos.z > 120.f && s.ball.pos.z < 190.f && flat(gap).Length() < 105.f;
}
Start carrying(Vec position, float yaw, float speed, float along, float across = 0.f)
{
    Start s{onGround(position, yaw, speed), {}};
    s.ball.pos = s.car.pos + s.car.rotMat.forward * along + s.car.rotMat.right * across + Vec(0.f, 0.f, 131.f);
    s.ball.vel = s.car.vel;
    return s;
}

// The way to drive at each moment, in radians from straight ahead. A turn only works with the ball on the
// inside edge of the car, which pushes it round the corner.
float carryHeading(int t) { return t < 200 ? 0.f : t < 720 ? std::max(-1.2f, (200 - t) * .003f) : -1.2f; }
Job dribble()
{
    return {[](Arena& a, const Settings& u) {
        const Carry carry{Range{-25.f, 35.f}.at(u[0]), 0.f, Range{-.02f, .06f}.at(u[1]), Range{.001f, .04f}.at(u[2]), Range{2.f, 50.f}.at(u[3]), Range{1.f, 25.f}.at(u[4]),
            Range{-4.f, 6.f}.at(u[6]), 850.f};
        const float bend = Range{-2.f, 2.f}.at(u[5]);
        return a.run(carrying({-1600.f, -3600.f, 0.f}, pi / 2.f, 800.f, 5.f, 4.f), 960, [&](int t, const Sample& s, CarControls& c) {
            const float off = std::clamp(carryHeading(t) - (std::atan2(s.car.vel.y, s.car.vel.x) - pi / 2.f), -.12f, .12f);
            Carry now = carry;
            now.across = std::clamp(Range{-300.f, 300.f}.at(u[7]) * off, -32.f, 32.f);
            now.drive(s, c, bend * off);
            return onCar(s) || t < 10;
        });
    }, [](const Run& r) {
        float off = 0.f, offset = 0.f, wiggle = 0.f;
        for (std::size_t i = 1; i < r.samples.size(); ++i) {
            const auto& s = r.samples[i];
            off += std::abs(std::atan2(s.car.vel.y, s.car.vel.x) - pi / 2.f - carryHeading(static_cast<int>(i)));
            offset += (s.ball.pos - s.car.pos).Dot(s.car.rotMat.right) * (s.ball.pos - s.car.pos).Dot(s.car.rotMat.right);
            wiggle += std::abs(s.controls.steer - r.samples[i - 1].controls.steer) + .3f * std::abs(s.controls.throttle - r.samples[i - 1].controls.throttle);
        }
        const float n = static_cast<float>(r.samples.size());
        float fast = 0.f;
        for (const auto& s : r.samples) fast += std::abs(speedOf(s.car) - 850.f) * .002f;
        return 2.f * n - 2.f * off - offset / n * .1f - wiggle * .5f - fast - (n < 959.f ? 300.f : 0.f);
    }, 8, 45, 5000};
}

// ---- Flicks: catch a rolling ball, carry it, jump under it, turn the car, then flip into the ball. ----
enum class Flick { diagonal, musty, breezi, front };
constexpr Vec goalMouth{0.f, 5120.f, 320.f};

Carry carrySettings(float along, float across) { return {along, across, .0295f, .0193f, 35.f, 11.2f, 4.2f, 1050.f}; }

Start after(const Start& start, const std::vector<CarControls>& inputs);
Run replay(const Start& start, const std::vector<CarControls>& inputs, int extra);
std::vector<CarControls> inputsOf(const Run& r);

// The player starts off to one side of the goal, and the ball rolls slowly towards the car.
Start rolling()
{
    const Vec from{1350.f, -2700.f, 0.f};
    const Vec way = unit(flat(goalMouth - from));
    Start s{onGround(from, std::atan2(way.y, way.x), 300.f), {}};
    s.ball.pos = s.car.pos + way * 950.f + side(way) * -35.f + Vec(0.f, 0.f, 76.f);
    s.ball.vel = way * -260.f;
    return s;
}
// Drives into the ball so that it rolls up the hood, then settles it there.
std::vector<CarControls> catchBall(unsigned seed)
{
    static Arena shared;
    const auto play = [](Arena& a, const Settings& u) {
        const float fast = Range{450.f, 1400.f}.at(u[0]), slow = Range{150.f, 1100.f}.at(u[1]), when = Range{150.f, 600.f}.at(u[2]);
        Carry carry{Range{-25.f, 35.f}.at(u[3]), 0.f, Range{.005f, .06f}.at(u[4]), Range{.002f, .04f}.at(u[5]), Range{2.f, 50.f}.at(u[6]), Range{1.f, 25.f}.at(u[7]),
            Range{-2.f, 6.f}.at(u[8]), Range{700.f, 1100.f}.at(u[9])};
        const float aside = Range{-25.f, 25.f}.at(u[10]);
        return a.run(rolling(), 420, [&](int, const Sample& s, CarControls& c) {
            const Vec gap = s.ball.pos - s.car.pos;
            if (!a.hit() || s.ball.pos.z < 118.f) {
                driveTo(s.car, s.ball.pos + s.car.rotMat.right * aside, c, 2.f);
                holdSpeed(s.car, length(flat(gap)) < when ? slow : fast, c, false);
            } else carry.drive(s, c);
            return gap.Dot(s.car.rotMat.forward) > -140.f;
        });
    };
    const auto score = [](const Run& r) {
        int held = 0;
        for (int i = static_cast<int>(r.samples.size()) - 1; i >= 0 && onCar(r.samples[i]); --i) ++held;
        const auto& end = r.samples.back();
        const float slip = length(end.ball.vel - end.car.vel), off = length(flat(end.ball.pos - end.car.pos));
        return 4.f * held - (held ? .4f * slip + .5f * off : 900.f) + (r.samples.size() == 420 ? 200.f : 0.f) - 4.f * static_cast<float>(r.samples.size() - held) * (held > 40);
    };
    const auto found = search(11, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 34, 6000, seed);
    const auto run = play(shared, found.settings);
    std::printf("catch score %.0f\n", found.score);
    auto inputs = inputsOf(run);
    // Once it sits still the flick can begin.
    int held = 0, i = static_cast<int>(run.samples.size()) - 1;
    for (; i >= 0 && onCar(run.samples[i]); --i) ++held;
    inputs.resize(std::min<std::size_t>(inputs.size(), i + 1 + std::min(held, 60)));
    return inputs;
}

Run flick(Flick kind, unsigned seed)
{
    auto inputs = catchBall(seed);
    const auto from = after(rolling(), inputs);
    const auto play = [kind, &from](Arena& a, const Settings& u) {
        const int carryFor = 30 + static_cast<int>(Range{0, 90}.at(u[19]));
        const float along = Range{-15.f, 60.f}.at(u[0]), across = Range{-30.f, 30.f}.at(u[1]), bend = Range{-.12f, .12f}.at(u[20]);
        const int held = static_cast<int>(Range{5, 24}.at(u[2]));
        const int first = carryFor + static_cast<int>(Range{kind == Flick::breezi ? 26.f : 4.f, kind == Flick::breezi ? 62.f : 50.f}.at(u[3])), second = first + static_cast<int>(Range{4, 60}.at(u[4]));
        const int dodge = std::max(carryFor + held + 3, second + static_cast<int>(Range{0, 30}.at(u[5])));
        const CarControls none;
        CarControls one, two, three, after;
        const auto any = [&](int i) { return std::clamp(Range{-1.4f, 1.4f}.at(u[i]), -1.f, 1.f); };
        one.pitch = any(6); one.yaw = any(7); one.roll = any(8);
        two.pitch = any(9); two.yaw = any(10); two.roll = any(11);
        three.pitch = any(12); three.yaw = any(13);
        after.pitch = any(14); after.yaw = any(15); after.roll = any(16);
        const int cancel = dodge + 3 + static_cast<int>(Range{0, 40}.at(u[17]));
        const bool boost = u[18] > .5f;
        if (kind == Flick::diagonal) { one.roll = 1.f; one.yaw = std::min(one.yaw, -.4f); three.pitch = 1.f; three.yaw = three.yaw < 0.f ? -1.f : 1.f; }
        if (kind == Flick::musty) { one.yaw = one.roll = two.yaw = two.roll = 0.f; one.pitch = 1.f; two.pitch = std::max(two.pitch, 0.f); three.pitch = 1.f; three.yaw = 0.f; }
        if (kind == Flick::front) { one.yaw = one.roll = two.yaw = two.roll = 0.f; three.pitch = -1.f; three.yaw = 0.f; }
        if (kind == Flick::breezi) { one.roll = 1.f; one.yaw = -1.f; one.pitch = 0.f; two.roll = 0.f; three.pitch = 1.f; three.yaw = 0.f; }
        const auto carry = carrySettings(along, across);
        return a.run(from, carryFor + (kind == Flick::breezi || kind == Flick::musty ? 330 : 250), [&](int t, const Sample& s, CarControls& c) {
            if (t < carryFor) { carry.drive(s, c, bend); return true; }
            c.throttle = 1.f;
            const auto use = [&](const CarControls& k) { c.pitch = k.pitch; c.yaw = k.yaw; c.roll = k.roll; };
            c.jump = tap(t, carryFor, held) || tap(t, dodge, 4);
            if (t < first) use(one); else if (t < second) use(two); else if (t < dodge - 6) use(none);
            else if (t < cancel) use(three); else if (t < dodge + 80) use(after);
            else if (!s.car.isOnGround) turnTo(s.car, flat(s.car.vel), {0.f, 0.f, 1.f}, c);
            c.boost = boost && t >= dodge && t < dodge + 60;
            return true;
        });
    };
    const auto score = [kind](const Run& r) {
        int flip = -1, hit = -1, left = -1;
        float rolled = 0.f;
        for (int i = 30; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i];
            if (left < 0 && !s.car.isOnGround) left = i;
            if (left < 0 && !onCar(s)) return -3000.f + i;
            if (flip < 0 && s.car.isFlipping) flip = i;
            if (left >= 0 && flip < 0) rolled += s.car.angVel.Dot(s.car.rotMat.forward) * -dt;
            if (flip >= 0 && hit < 0 && s.touched) hit = i;
        }
        if (flip < 0) return -2000.f;
        const auto& at = r.samples[flip - 1];
        float score = 0.f;
        if (hit < 0 || hit > flip + 45) score -= 700.f;
        if (r.samples[flip].ball.pos.y > 3000.f) return -1800.f; // Flicked from out here, not carried in.
        const auto& m = at.car.rotMat;
        const Vec ahead = unit(flat(at.car.vel));
        const float turned = std::atan2(m.forward.Dot(side(ahead)), m.forward.Dot(ahead)) * 180.f / pi;
        if (kind == Flick::diagonal) score -= 12.f * std::abs(std::clamp(std::abs(turned), 95.f, 150.f) - std::abs(turned)) + 400.f * std::max(0.f, std::abs(m.forward.z) - .45f);
        if (kind == Flick::musty) {
            // The car is brought back first, nose up and over. Then the tail has to reach the ball early in the flip and lift it.
            score -= 1500.f * std::max(0.f, .40f - m.forward.z) + 1500.f * std::max(0.f, m.up.z - .15f);
            score -= 10.f * std::max(0, flip - left - 80);
            score -= 12.f * std::max(0, (hit < 0 ? 60 : hit - flip) - 14);
            if (hit >= 0) score += .8f * std::clamp(length(r.samples[std::min<std::size_t>(hit + 24, r.samples.size() - 1)].ball.vel) - length(r.samples[flip].ball.vel), -600.f, 1200.f);
        }
        if (kind == Flick::front) score -= 900.f * std::max(0.f, std::abs(m.forward.z) - .30f);
        if (kind == Flick::breezi) score -= 400.f * (m.forward.z > -.5f) + 3000.f * std::max(0.f, m.forward.z + .6f) + 900.f * std::max(0.f, 1.7f - std::abs(rolled)) + 700.f * std::abs(r.samples[flip - 1].controls.yaw);
        // The ball has to leave hard and go in.
        const auto& gone = r.samples[std::min<std::size_t>((hit < 0 ? flip : hit) + 24, r.samples.size() - 1)].ball;
        const Vec toGoal = unit(flat(goalMouth - gone.pos));
        score += std::min(gone.vel.Dot(toGoal), 3000.f) * .6f - std::abs(gone.vel.Dot(side(toGoal))) * .5f + (r.goal ? 600.f : 0.f) + .15f * std::min(gone.vel.z, 900.f);
        const auto& end = r.samples.back().car;
        return score - .6f * fuss(r) + (end.isOnGround && end.rotMat.up.z > .9f ? 150.f : 0.f);
    };
    const auto found = search(21, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 45, 9000, seed);
    std::printf("flick score %.0f\n", found.score);
    static Arena shared;
    {
        const auto run = play(shared, found.settings);
        float before = 0.f, most = 0.f;
        for (const auto& s : run.samples) { if (!before && s.car.isFlipping) before = s.ball.vel.Length(); if (before && s.ball.pos.y < 5000.f) most = std::max(most, s.ball.vel.Length()); }
        std::printf("ball %.0f before the flip, %.0f after\n", before, most);
    }
    const auto flicked = play(shared, found.settings);
    if (kind == Flick::musty) {
        // Its contact is too fine to survive another run from the start. Keep the flick that was scored, after the catch.
        auto whole = replay(rolling(), inputs, 0);
        whole.samples.insert(whole.samples.end(), flicked.samples.begin(), flicked.samples.end());
        whole.goal = flicked.goal;
        return whole;
    }
    for (const auto& c : inputsOf(flicked)) inputs.push_back(c);
    return replay(rolling(), inputs, 0);
}

// ---- Power shot: drive at the ball, jump, flip through it, and pull back as soon as it is hit. ----
Job powerShot()
{
    return {[](Arena& a, const Settings& u) {
        Start start{onGround({-500.f, -200.f, 0.f}, pi / 2.f, 1300.f), {}};
        start.ball.pos = {Range{-560.f, -440.f}.at(u[0]), 1900.f, 93.f};
        start.ball.vel = {0.f, -250.f, 0.f};
        const int jump = static_cast<int>(Range{70, 140}.at(u[1])), held = static_cast<int>(Range{3, 14}.at(u[2]));
        const int dodge = jump + held + 2 + static_cast<int>(Range{0, 30}.at(u[3])), cancel = dodge + 4 + static_cast<int>(Range{0, 24}.at(u[4]));
        const float yaw = Range{-1.f, 1.f}.at(u[5]), lean = Range{-1.f, 0.f}.at(u[6]), aim = Range{-250.f, 250.f}.at(u[7]);
        return a.run(start, 260, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.boost = t < cancel + 20;
            if (t < jump) driveTo(s.car, s.ball.pos + Vec(aim, 0.f, 0.f), c);
            c.jump = tap(t, jump, held) || tap(t, dodge, 4);
            if (t >= jump && t < dodge) c.pitch = lean;
            if (t >= dodge && t < cancel) { c.pitch = -1.f; c.yaw = yaw; }
            if (t >= cancel && t < dodge + 80) c.pitch = 1.f;
            if (t >= dodge + 80 && !s.car.isOnGround) turnTo(s.car, flat(s.car.vel), {0.f, 0.f, 1.f}, c);
            return true;
        });
    }, [](const Run& r) {
        int flip = -1, hit = -1;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) {
            if (flip < 0 && r.samples[i].car.isFlipping) flip = i;
            if (hit < 0 && r.samples[i].touched) hit = i;
        }
        if (flip < 0 || hit < 0) return -2000.f;
        const auto& gone = r.samples[std::min<std::size_t>(hit + 12, r.samples.size() - 1)].ball;
        float across = 0.f, height = 0.f;
        for (const auto& s : r.samples) if (s.ball.pos.y < 5100.f) { across = std::abs(s.ball.pos.x); height = s.ball.pos.z; }
        const auto& end = r.samples.back().car;
        return length(gone.vel) - 2.f * std::abs(std::clamp(across, 520.f, 740.f) - across) - .5f * std::max(0.f, 250.f - height) + (r.goal ? 700.f : 0.f)
            - 30.f * std::abs(hit - flip - 6) + (end.isOnGround && end.rotMat.up.z > .9f ? 150.f : 0.f);
    }, 8, 30, 5000};
}

const std::map<std::string, std::function<Job()>> jobs{{"dribble", dribble}, {"powerShot", powerShot}, {"wavedash", wavedash}, {"zapDash", zapDash}, {"stall", stall}};

// ---- Off the wall: roll the ball up the side wall, touch it, jump off and fly after it. ----
struct WallTouch { Start start; std::vector<CarControls> inputs; Start after; float score = 0.f; };

struct Wanted { float height, across, along, up; }; // Ball after the touch: height, and speed off the wall, upfield and up.

// The car follows the ball up the wall, touches it, then jumps away after it.
WallTouch touchOffWall(unsigned seed, Wanted want, float startY)
{
    static Arena shared;
    const auto begin = [startY](const Settings& u) {
        // Near the setup, not in it: the ball rolls slowly towards the wall and still has to be hit up there.
        const float yaw = Range{.30f, .95f}.at(u[0]);
        Start s{onGround({700.f, startY, 0.f}, yaw, 500.f), {}};
        const Vec way = s.car.rotMat.forward;
        s.ball.pos = s.car.pos + way * Range{700.f, 1000.f}.at(u[2]) + side(way) * Range{-60.f, 60.f}.at(u[1]) + Vec(0.f, 0.f, 76.f);
        s.ball.vel = way * Range{350.f, 600.f}.at(u[3]);
        return s;
    };
    const auto play = [begin](Arena& a, const Settings& u) {
        const float chase = Range{900.f, 1900.f}.at(u[4]), offset = Range{-60.f, 60.f}.at(u[5]), push = Range{-200.f, 600.f}.at(u[6]);
        const int brake = static_cast<int>(Range{0, 12}.at(u[7])), wait = static_cast<int>(Range{0, 30}.at(u[8])), held = static_cast<int>(Range{3, 24}.at(u[9]));
        const float approach = Range{1000.f, 2000.f}.at(u[10]), aim = Range{-45.f, 45.f}.at(u[11]);
        int hit = -1;
        return a.run(begin(u), 640, [&, hit](int t, const Sample& s, CarControls& c) mutable {
            if (hit < 0 && s.ball.pos.x > 3750.f && s.ball.pos.z > 250.f && a.justHit()) hit = t;
            if (hit < 0 && !a.hit()) {
                driveTo(s.car, s.ball.pos + s.ball.vel * .2f + s.car.rotMat.right * aim, c);
                holdSpeed(s.car, approach, c);
                return true;
            }
            if (hit < 0) {
                const Vec sidestep = s.car.rotMat.right * offset;
                driveTo(s.car, s.ball.pos + s.ball.vel * .12f + sidestep, c);
                const float gap = length(s.ball.pos - s.car.pos);
                holdSpeed(s.car, s.ball.pos.x > 3700.f && gap < 600.f ? s.ball.vel.Dot(s.car.rotMat.forward) + push : chase, c);
                return true;
            }
            const int since = t - hit;
            if (since < brake) c.throttle = -1.f;
            c.jump = tap(since, brake + wait, held);
            return since < brake + wait + held + 6;
        }, true);
    };
    const auto score = [want](const Run& r) {
        const auto& end = r.samples.back();
        if (!r.touches) return -4000.f - length(end.ball.pos - end.car.pos);
        std::size_t hit = 0;
        while (hit < r.samples.size() && !(r.samples[hit].touched && r.samples[hit].ball.pos.x > 3700.f && r.samples[hit].ball.pos.z > 250.f)) ++hit;
        if (hit == r.samples.size()) {
            float nearest = 1e9f;
            for (const auto& s : r.samples) if (s.ball.pos.x > 3700.f && s.ball.pos.z > 250.f) nearest = std::min(nearest, length(s.ball.pos - s.car.pos));
            return nearest < 1e8f ? -2600.f - std::min(nearest, 900.f) : -3600.f;
        }
        const Vec at = r.samples[hit].ball.pos;
        if (at.x < 3900.f) return -2500.f;
        float value = 0.f;
        value -= std::abs(at.z - want.height) * 1.5f;
        value -= std::abs(end.ball.vel.x + want.across) + std::abs(end.ball.vel.y - want.along) * .7f + std::abs(end.ball.vel.z - want.up);
        value -= .6f * std::max(0.f, length(end.ball.pos - end.car.pos) - 220.f);
        if (end.car.isOnGround || end.car.pos.x > 4040.f) value -= 800.f;
        if (!end.car.HasFlipOrJump()) value -= 500.f;
        return value;
    };
    const auto found = search(12, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 34, 6000, seed);
    const auto run = play(shared, found.settings);
    WallTouch result{begin(found.settings), {}, shared.state(), found.score};
    for (const auto& s : run.samples) result.inputs.push_back(s.controls);
    result.after.car.lastControls = result.inputs.back();
    std::printf("wall touch score %.0f: ", found.score);
    const auto& b = result.after.ball;
    std::printf("ball (%.0f %.0f %.0f) v(%.0f %.0f %.0f), car (%.0f %.0f %.0f) v(%.0f %.0f %.0f)\n", b.pos.x, b.pos.y, b.pos.z, b.vel.x, b.vel.y, b.vel.z,
        result.after.car.pos.x, result.after.car.pos.y, result.after.car.pos.z, result.after.car.vel.x, result.after.car.vel.y, result.after.car.vel.z);
    return result;
}

// Plays a list of inputs from a start, so several stages become one unbroken run.
Run replay(const Start& start, const std::vector<CarControls>& inputs, int extra = 0)
{
    static Arena shared;
    shared.hand = false;
    return shared.run(start, static_cast<int>(inputs.size()) + extra, [&](int t, const Sample&, CarControls& c) {
        if (t < static_cast<int>(inputs.size())) c = inputs[t];
        return true;
    }, true);
}
std::vector<CarControls> inputsOf(const Run& r)
{
    std::vector<CarControls> list;
    for (const auto& s : r.samples) list.push_back(s.controls);
    return list;
}

// Flies so that the car meets `target`, moving with `velocity`. Boosts only when the nose is near the wanted push.
void flyTo(const CarState& s, Vec target, Vec velocity, float kp, float kd, Vec upHint, CarControls& c, float lift = 0.f)
{
    Vec push = (target - s.pos) * kp + (velocity - s.vel) * kd + Vec(0.f, 0.f, lift); // The ball falls too, so no push is needed to keep pace.
    const float size = length(push);
    if (size > 2200.f) push = push * (2200.f / size);
    turnTo(s, push, upHint, c);
    const float along = push.Dot(s.rotMat.forward);
    c.boost = along > 500.f && s.rotMat.forward.Dot(unit(push)) > .75f;
    c.throttle = along > 60.f ? 1.f : 0.f;
}

// Boosts so that the car coasts into `place` in `left` seconds.
void meet(const CarState& s, Vec place, float left, Vec upHint, CarControls& c, float eager)
{
    left = std::max(left, .05f);
    const Vec miss = place - s.pos - s.vel * left + Vec(0.f, 0.f, 325.f * left * left);
    const float push = 2.f * length(miss) / (left * left);
    turnTo(s, miss, upHint, c);
    c.boost = push > eager && s.rotMat.forward.Dot(unit(miss)) > .8f && length(miss) > 12.f;
    c.throttle = c.boost ? 1.f : 0.f;
}

// ---- Air dribble: small touches on the bottom of the ball, all the way to the goal. ----
struct Launch { Start start; std::vector<CarControls> inputs; Start after; }; // The ball is up and the car is under it.
Run carryThroughAir(const Launch& wall, unsigned seed)
{
    const auto play = [&wall](Arena& a, const Settings& u) {
        const float under = Range{.15f, 1.3f}.at(u[0]), reach = Range{140.f, 185.f}.at(u[1]), lead = Range{.0f, .25f}.at(u[2]);
        const float kp = Range{3.f, 30.f}.at(u[3]), kd = Range{2.f, 12.f}.at(u[4]), close = Range{0.f, 260.f}.at(u[5]);
        const float goalHeight = Range{250.f, 900.f}.at(u[6]), pull = Range{.2f, 1.6f}.at(u[7]);
        const float lift = Range{0.f, 700.f}.at(u[8]), eager = Range{150.f, 900.f}.at(u[9]);
        const int first = static_cast<int>(Range{50, 170}.at(u[10])), face = static_cast<int>(Range{5, 50}.at(u[11]));
        bool hit = false;
        return a.run(wall.after, 560, [&, hit](int t, const Sample& s, CarControls& c) mutable {
            hit |= a.hit();
            if (!hit && t < first + 12) {
                const float left = (first - t) * dt;
                const Vec then = ballAt(s.ball, std::max(left, 0.f));
                const Vec n = unit(unit(Vec(0.f, 5200.f, goalHeight) - then) * 1.f + Vec(0.f, 0.f, under * 1.5f));
                if (t < first - face) meet(s.car, then - n * (reach + 12.f), left, Vec(0.f, 0.f, 1.f), c, eager);
                else { turnTo(s.car, n, {0.f, 0.f, 1.f}, c); c.boost = s.car.rotMat.forward.Dot(n) > .9f; }
                return true;
            }
            const Vec ball = ballAt(s.ball, lead);
            // Steers the ball at the goal: contact sits opposite the way the ball has to go.
            const Vec toGoal = unit(Vec(0.f, 5200.f, goalHeight) - ball);
            Vec need = toGoal * 1.f - unit(flat(s.ball.vel)) * (1.f - 1.f / (1.f + pull)) + Vec(0.f, 0.f, under);
            need = unit(need);
            flyTo(s.car, ball - need * reach, s.ball.vel + need * close, kp, kd, Vec(0.f, 0.f, 1.f), c, lift);
            return s.ball.pos.z > 120.f && s.car.pos.z > 60.f;
        }, true);
    };
    const auto score = [](const Run& r) {
        int groups = 0, last = -100;
        float apart = 0.f;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i];
            if (s.touched) { if (i - last > 6) ++groups; last = i; }
            apart += std::max(0.f, length(s.ball.pos - s.car.pos) - 260.f);
        }
        const auto& end = r.samples.back().ball;
        float fastest = 0.f;
        for (const auto& s : r.samples) fastest = std::max(fastest, length(s.ball.vel));
        return 250.f * std::min(groups, 5) - 1.2f * fuss(r) - 1.2f * std::max(0.f, fastest - 1650.f) + (r.goal ? 1500.f : 0.f) + .12f * end.pos.y - .8f * apart / r.samples.size() - (r.goal ? 0.f : .3f * std::abs(end.pos.x));
    };
    const auto found = search(12, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 30, 5000, seed);
    std::printf("air dribble score %.0f\n", found.score);
    static Arena shared;
    auto inputs = wall.inputs;
    for (const auto& c : inputsOf(play(shared, found.settings))) inputs.push_back(c);
    return replay(wall.start, inputs, 20);
}

Run airDribble(unsigned seed)
{
    const auto wall = touchOffWall(seed, {700.f, 420.f, 900.f, 620.f}, -3400.f);
    return carryThroughAir({wall.start, wall.inputs, wall.after}, seed);
}

// ---- From the ground: meet a bouncing ball as it comes up, jump into it with the nose up, and boost after it. ----
Run groundAirDribble(unsigned seed)
{
    const auto start = [] {
        const Vec from{500.f, -2600.f, 0.f}, way = unit(flat(Vec(0.f, 5120.f, 0.f) - from));
        Start s{onGround(from, std::atan2(way.y, way.x), 900.f), {}};
        s.ball.pos = s.car.pos + way * 900.f + Vec(0.f, 0.f, 230.f);
        s.ball.vel = way * 500.f;
        return s;
    };
    const auto play = [&start](Arena& a, const Settings& u) {
        const float speed = Range{900.f, 1700.f}.at(u[0]), aside = Range{-20.f, 20.f}.at(u[1]);
        const int jump = static_cast<int>(Range{70, 260}.at(u[2])), held = static_cast<int>(Range{4, 26}.at(u[3]));
        const int lean = static_cast<int>(Range{4, 60}.at(u[4])), boost = static_cast<int>(Range{0, 40}.at(u[5])), stop = static_cast<int>(Range{4, 90}.at(u[6]));
        const bool twice = u[7] > .5f;
        const int second = jump + held + 3 + static_cast<int>(Range{0, 30}.at(u[8]));
        return a.run(start(), jump + 110, [&](int t, const Sample& s, CarControls& c) {
            if (t < jump) {
                driveTo(s.car, s.ball.pos + s.car.rotMat.right * aside, c, 2.f);
                holdSpeed(s.car, speed, c, false);
                return true;
            }
            c.throttle = 1.f;
            c.jump = tap(t, jump, held) || (twice && tap(t, second, 4));
            if (t < jump + lean && !(twice && t >= second - 5 && t < second + 4)) c.pitch = 1.f;
            else if (t > jump + 8) { turnTo(s.car, s.ball.pos - s.car.pos, {0.f, 0.f, 1.f}, c); if (twice && t >= second - 5 && t < second + 4) c.pitch = c.yaw = c.roll = 0.f; }
            c.boost = t >= jump + boost && t < jump + boost + stop;
            return true;
        });
    };
    const auto score = [](const Run& r) {
        int left = -1, hit = -1;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) {
            if (left < 0 && !r.samples[i].car.isOnGround && r.samples[i].controls.jump) left = i;
            if (hit < 0 && r.samples[i].touched) hit = i;
            if (r.samples[i].car.isFlipping) return -4000.f;
        }
        const auto& end = r.samples.back();
        if (left < 0 || hit < 0) return -3000.f;
        const Vec gap = end.ball.pos - end.car.pos, slip = end.ball.vel - end.car.vel;
        const Vec toGoal = unit(flat(Vec(0.f, 5200.f, 0.f) - end.ball.pos));
        return -std::abs(length(gap) - 220.f) * 1.5f - .6f * length(slip) - 6.f * std::max(0, std::abs(hit - left) - 12)
            + .5f * std::min(end.ball.vel.z, 500.f) + .4f * std::min(end.car.pos.z, 450.f) + .3f * std::min(end.ball.vel.Dot(toGoal), 1100.f)
            - 2.f * std::max(0.f, end.car.pos.z + 40.f - end.ball.pos.z) + 150.f * end.car.rotMat.forward.z;
    };
    const auto found = search(9, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 34, 5000, seed);
    static Arena shared;
    const auto run = play(shared, found.settings);
    std::printf("pop score %.0f\n", found.score);
    const auto inputs = inputsOf(run);
    return carryThroughAir({start(), inputs, after(start(), inputs)}, seed);
}

// ---- Flip resets: meet the ball wheels first, and use the flip that gives back. ----
struct Stage { std::vector<CarControls> inputs; Start after; float score = -1e9f; Settings settings; };

bool gotReset(const Sample& s) { return s.car.isOnGround && s.car.pos.z > 250.f && std::abs(s.car.pos.x) < 3900.f && length(s.ball.pos - s.car.pos) < 160.f; }

Stage finish(const Run& run, Arena& arena, float score, const Settings& settings)
{
    Stage stage{inputsOf(run), arena.state(), score, settings};
    stage.after.car.lastControls = stage.inputs.back();
    return stage;
}

constexpr int clearOfBall = 20;

// From the air to four wheels on the ball.
// With `flips`, the car first flips (and cancels) to come back round to the ball: the second reset of a chain.
// With `under`, it arrives below the ball, which is where a pop has to start.
Stage wheelsOnBall(const Start& from, unsigned seed, int soonest, int latest, bool flips = false, bool under = false)
{
    const auto play = [&from, soonest, latest, flips, under](Arena& a, const Settings& u) {
        const auto extra = [&](int i) { return flips ? u[i] : 0.f; };
        const int flip = static_cast<int>(Range{0, 30}.at(extra(7))), cancel = flip + static_cast<int>(Range{3, 30}.at(extra(8)));
        const float way = Range{-pi, pi}.at(extra(9)), curl = Range{-1.3f, 1.3f}.at(extra(11)), twist = Range{-1.3f, 1.3f}.at(extra(12));
        const int steer = flip + static_cast<int>(Range{20, 90}.at(extra(10)));
        const int meetAt = static_cast<int>(Range{float(soonest), float(latest)}.at(u[0])), turn = static_cast<int>(Range{18, 70}.at(u[1]));
        const float low = Range{under ? 1.f : .35f, under ? 1.55f : 1.45f}.at(u[2]), across = Range{-.7f, .7f}.at(u[3]), facing = Range{-pi, pi}.at(u[4]);
        const float eager = Range{100.f, 900.f}.at(u[5]), reach = Range{70.f, 112.f}.at(u[6]);
        const Vec then = ballAt(from.ball, meetAt * dt);
        const Vec toGoal = unit(flat(Vec(0.f, 5120.f, 0.f) - then));
        const Vec behind = unit(toGoal * -1.f + side(toGoal) * across);
        const Vec n = unit(behind * std::cos(low) + Vec(0.f, 0.f, -std::sin(low))); // From the ball to the car.
        const Vec a1 = unit(toGoal - n * toGoal.Dot(n)), a2 = n.Cross(a1);
        const Vec nose = a1 * std::cos(facing) + a2 * std::sin(facing);
        int reset = -1;
        return a.run(from, meetAt + 46, [&, reset](int t, const Sample& s, CarControls& c) mutable {
            if (reset < 0 && gotReset(s)) reset = t;
            // Lets go until the car is clear of the ball, so the next stage starts from a state that can be restored exactly.
            if (reset >= 0) return t < reset + clearOfBall;
            if (t > meetAt + 16) return false;
            const float left = (meetAt - t) * dt;
            if (flips && t < steer) {
                c.jump = tap(t, flip, 4);
                if (t >= flip - 6 && t < cancel) { c.pitch = -std::cos(way); c.yaw = std::sin(way); }
                else if (t >= cancel) { c.pitch = std::cos(way) > 0.f ? 1.f : -1.f; c.yaw = std::clamp(curl, -1.f, 1.f); c.roll = std::clamp(twist, -1.f, 1.f); }
                return true;
            }
            if (t < meetAt - turn) meet(s.car, then + n * reach, left, n, c, eager);
            else turnTo(s.car, nose, n, c, 11.f);
            return true;
        }, true);
    };
    const auto score = [flips](const Run& r, const Start& end) {
        const Vec gap = end.ball.pos - end.car.pos;
        const bool flipped = !flips || std::ranges::any_of(r.samples, [](const Sample& s) { return s.car.isFlipping; });
        const bool reset = end.car.HasFlipReset() && std::ranges::any_of(r.samples, gotReset) && r.samples.size() > 20 && flipped;
        float nearest = 1e9f, facing = 0.f;
        for (const auto& s : r.samples) if (const float d = length(s.ball.pos - s.car.pos); d < nearest) { nearest = d; facing = -unit(s.ball.pos - s.car.pos).Dot(s.car.rotMat.up); }
        if (!reset) return -nearest + 150.f * facing;
        for (std::size_t i = r.samples.size() - 6; i < r.samples.size(); ++i)
            for (bool w : r.samples[i].car.wheelsWithContact) if (w || r.samples[i].touched) return 400.f; // Still rolling along the ball.
        // Keep the ball moving up and at the goal, and stay close.
        const Vec toGoal = unit(flat(Vec(0.f, 5120.f, 0.f) - end.ball.pos));
        // The second reset needs room to be seen: up off the ball, round, and back onto it.
        const float apart = flips ? -6.f * std::max(0.f, 100.f - static_cast<float>(r.samples.size())) : 0.f;
        return 1500.f + apart - 1.f * fuss(r) + .5f * std::min(end.ball.vel.z, 200.f) + .3f * std::min(end.ball.vel.Dot(toGoal), 1300.f) - .3f * length(end.ball.vel - end.car.vel) - .5f * std::max(0.f, length(gap) - 170.f)
            - .4f * std::max(0.f, 700.f - end.ball.pos.z);
    };
    const auto found = search(flips ? 13 : 7, [&](Arena& a, const Settings& u) { const auto r = play(a, u); return score(r, a.state()); }, flips ? 40 : 26, flips ? 12000 : 5000, seed);
    static Arena shared;
    const auto run = play(shared, found.settings);
    return finish(run, shared, found.score, found.settings);
}

// Uses the flip on the ball and scores. The car lines up behind the ball, then flips through it.
using Path = std::vector<Vec>; // Where the ball will be each tick if nobody touches it, bounces included.
Path ballPath(const Start& from, int ticks)
{
    static Arena arena;
    auto alone = from;
    alone.car = onGround({-3600.f, -4600.f, 0.f}, 0.f);
    Path path;
    arena.place(alone);
    for (int i = 0; i < ticks; ++i) { path.push_back(arena.arena.ball->GetState().pos); arena.arena.Step(1); }
    return path;
}
Vec at(const Path& path, int tick) { return path[std::clamp<std::size_t>(tick < 0 ? 0 : tick, 0, path.size() - 1)]; }

struct Use { int soonest = 20, latest = 90; bool flip = true, follow = false; }; // `follow`: no flip left, and the ball is still on its way to the goal.
Stage useFlip(const Start& from, unsigned seed, Use how = {})
{
    const auto path = ballPath(from, 320);
    const auto play = [&from, &path, how](Arena& a, const Settings& u) {
        const int wait = static_cast<int>(Range{0, 24}.at(u[0])), meetAt = wait + static_cast<int>(Range{float(how.soonest), float(how.latest)}.at(u[1]));
        const int early = static_cast<int>(Range{2, 22}.at(u[2])), turn = early + static_cast<int>(Range{4, 45}.at(u[3]));
        const float offSide = Range{-.8f, .8f}.at(u[4]), offUp = Range{-.4f, 1.2f}.at(u[5]), eager = Range{100.f, 900.f}.at(u[6]);
        const float reach = Range{95.f, 175.f}.at(u[7]), pitch = Range{-1.2f, 1.2f}.at(u[8]), yaw = Range{-1.2f, 1.2f}.at(u[9]);
        const int cancel = static_cast<int>(Range{3, 60}.at(u[10]));
        const float lean = Range{-1.6f, 1.6f}.at(u[11]), upX = Range{-1.f, 1.f}.at(u[12]), upZ = Range{-1.f, 1.f}.at(u[13]);
        const Vec then = at(path, meetAt);
        const Vec toGoal = unit(Vec(0.f, 5150.f, 250.f) - then);
        const Vec line = unit(toGoal + side(unit(flat(toGoal))) * offSide + Vec(0.f, 0.f, offUp));
        const Vec upright{upX, 0.f, upZ};
        // Nose on the line through the ball, or leaned off it.
        const Vec nose = unit(line * std::cos(lean) + Vec(0.f, 0.f, 1.f) * std::sin(lean));
        const int flip = meetAt - early;
        return a.run(from, 420, [=](int t, const Sample& s, CarControls& c) {
            if (t < wait) return true;
            if (t < meetAt - turn) meet(s.car, then - line * reach, (meetAt - t) * dt, upright, c, eager);
            else if (t < flip - 6 || !how.flip) { turnTo(s.car, nose, upright, c, 11.f); c.boost = s.car.rotMat.forward.Dot(line) > .7f; c.throttle = 1.f; }
            else if (t < flip + cancel) { c.pitch = std::clamp(pitch, -1.f, 1.f); c.yaw = std::clamp(yaw, -1.f, 1.f); if (std::abs(pitch) + std::abs(yaw) < .6f) c.pitch = -1.f; c.boost = true; }
            else if (t < flip + 80) c.pitch = -std::clamp(pitch, -1.f, 1.f);
            else if (!s.car.isOnGround) turnTo(s.car, flat(s.car.vel), {0.f, 0.f, 1.f}, c);
            c.jump = how.flip && tap(t, flip, 4);
            return s.ball.pos.y < 5500.f;
        }, true);
    };
    const auto score = [how](const Run& r) {
        int flip = -1, hit = -1, early = 0;
        for (int i = 2; i < static_cast<int>(r.samples.size()); ++i) {
            if (flip < 0 && r.samples[i].car.isFlipping && !r.samples[i - 1].car.isFlipping) flip = i;
            if (flip < 0 && i > 14 && r.samples[i].touched) ++early;
            if (flip >= 0 && hit < 0 && r.samples[i].touched) hit = i;
        }
        if (!how.flip) { flip = 0; early = 0; for (int i = 1; i < static_cast<int>(r.samples.size()) && hit < 0; ++i) if (r.samples[i].touched) hit = i; }
        if (flip < 0) return -2000.f;
        if (hit < 0) {
            float nearest = 1e9f;
            for (const auto& s : r.samples) nearest = std::min(nearest, length(s.ball.pos - s.car.pos));
            return -1200.f - nearest;
        }
        if (!how.flip) {
            if (!how.follow && r.samples[hit - 1].ball.vel.y > 0.f) return -1100.f; // It has to come off the backboard first.
            flip = hit;
        }
        const auto& gone = r.samples[std::min<std::size_t>(hit + 10, r.samples.size() - 1)].ball;
        // A clean finish meets the rebound out in front of the goal and drives it straight in.
        const auto& met = r.samples[hit].ball.pos;
        const float clean = how.flip || how.follow ? 0.f : 1.2f * std::min(5027.f - met.y, 900.f) - .4f * std::max(0.f, met.z - 900.f) - 4.f * static_cast<float>(r.goal ? r.goalTick - hit : 150);
        return clean + (r.goal ? 1800.f : -.5f * std::abs(r.samples.back().ball.pos.x) + .1f * r.samples.back().ball.pos.y) + .6f * std::min(length(gone.vel), 2800.f)
            - 10.f * std::max(0, hit - flip - 20) - 15.f * early - 1.f * fuss(r);
    };
    const auto found = search(14, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 34, 8000, seed);
    static Arena shared;
    const auto run = play(shared, found.settings);
    return finish(run, shared, found.score, found.settings);
}

void add(std::vector<CarControls>& list, const Stage& stage) { list.insert(list.end(), stage.inputs.begin(), stage.inputs.end()); }

// The state a list of inputs leads to. Later stages start from this one, so the whole run plays back exactly.
Start after(const Start& start, const std::vector<CarControls>& inputs)
{
    static Arena arena;
    arena.hand = false;
    arena.run(start, static_cast<int>(inputs.size()), [&](int t, const Sample&, CarControls& c) { c = inputs[t]; return true; }, true);
    auto end = arena.state();
    end.car.lastControls = inputs.back();
    return end;
}

Run flipReset(unsigned seed)
{
    const auto wall = touchOffWall(seed, {800.f, 480.f, 900.f, 760.f}, -1500.f);
    auto inputs = wall.inputs;
    const auto reset = wheelsOnBall(after(wall.start, inputs), seed, 50, 190);
    std::printf("reset score %.0f\n", reset.score);
    add(inputs, reset);
    const auto use = useFlip(after(wall.start, inputs), seed);
    std::printf("use score %.0f\n", use.score);
    add(inputs, use);
    return replay(wall.start, inputs, 10);
}

// ---- Pop: flip straight after the reset, so the nose comes round under the ball and throws it up. ----
// `again` keeps the ball close for a second reset. Otherwise the pop may go straight in.
struct Pop { Stage stage; bool goal = false; };
Pop popUp(const Start& from, unsigned seed, bool again)
{
    const auto play = [&from](Arena& a, const Settings& u) {
        const int flip = static_cast<int>(Range{0, 18}.at(u[0])), cancel = flip + static_cast<int>(Range{3, 40}.at(u[1]));
        const float way = Range{-pi, pi}.at(u[2]), twist = Range{-1.3f, 1.3f}.at(u[3]), curl = Range{-1.3f, 1.3f}.at(u[4]);
        const bool boost = u[5] > .5f;
        return a.run(from, 480, [=](int t, const Sample& s, CarControls& c) {
            c.jump = tap(t, flip, 4);
            c.boost = boost && t < flip + 50;
            c.throttle = 1.f;
            if (t >= flip - 6 && t < cancel) { c.pitch = -std::cos(way); c.yaw = std::sin(way); }
            else if (t >= cancel && t < flip + 78) { c.pitch = std::cos(way) > 0.f ? 1.f : -1.f; c.roll = std::clamp(twist, -1.f, 1.f); c.yaw = std::clamp(curl, -1.f, 1.f); }
            else if (t >= flip + 78 && !s.car.isOnGround) turnTo(s.car, flat(s.car.vel), {0.f, 0.f, 1.f}, c);
            return s.ball.pos.y < 5500.f;
        }, true);
    };
    const auto score = [again](const Run& r) {
        int flip = -1, hit = -1;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) {
            if (flip < 0 && r.samples[i].car.isFlipping) flip = i;
            if (flip >= 0 && hit < 0 && r.samples[i].touched) hit = i;
        }
        if (flip < 0 || hit < 0) return -2000.f;
        const auto& before = r.samples[hit - 1].ball;
        const auto& gone = r.samples[std::min<std::size_t>(hit + 12, r.samples.size() - 1)];
        // A real pop: clearly up, over whoever is waiting, and down into the goal.
        const float up = gone.ball.vel.z - before.vel.z;
        const float pop = 2.4f * std::min(up, 950.f) + 1.2f * std::min(gone.ball.vel.z, 500.f) - 10.f * std::max(0, hit - flip - 25);
        if (again) {
            const auto& later = r.samples[std::min<std::size_t>(flip + 78, r.samples.size() - 1)];
            const Vec toGoal = unit(flat(Vec(0.f, 5120.f, 0.f) - gone.ball.pos));
            return pop + .6f * std::min(gone.ball.vel.Dot(toGoal), 900.f) - .6f * length(flat(gone.ball.vel - gone.car.vel)) - .5f * length(later.ball.pos - later.car.pos);
        }
        return pop + .15f * std::min(gone.ball.vel.y, 1600.f) + (r.goal ? 900.f : -.3f * std::abs(r.samples.back().ball.pos.x));
    };
    const auto found = search(6, [&](Arena& a, const Settings& u) { return score(play(a, u)); }, 30, 9000, seed);
    static Arena shared;
    const auto run = play(shared, found.settings);
    Pop pop;
    pop.goal = run.goal && !again;
    pop.stage.inputs = inputsOf(run);
    pop.stage.score = found.score;
    int flip = 0;
    while (flip + 1 < static_cast<int>(run.samples.size()) && !run.samples[flip].car.isFlipping) ++flip;
    if (!pop.goal) pop.stage.inputs.resize(std::min<std::size_t>(pop.stage.inputs.size(), flip + 80)); // Out of the flip: on to the next touch.
    std::printf("pop score %.0f%s\n", found.score, pop.goal ? ", straight in" : "");
    return pop;
}

Run popReset(unsigned seed)
{
    const auto wall = touchOffWall(seed, {800.f, 480.f, 900.f, 760.f}, -1500.f);
    auto inputs = wall.inputs;
    const auto reset = wheelsOnBall(after(wall.start, inputs), seed, 50, 190, false, true);
    std::printf("reset score %.0f\n", reset.score);
    add(inputs, reset);
    const auto pop = popUp(after(wall.start, inputs), seed, false);
    add(inputs, pop.stage);
    if (!pop.goal) {
        const auto use = useFlip(after(wall.start, inputs), seed, {20, 190, false, true});
        std::printf("finish score %.0f\n", use.score);
        add(inputs, use);
    }
    return replay(wall.start, inputs, 10);
}

// The first flip pops the ball up, which leaves room to fly under it and get the second reset.
Run doubleReset(unsigned seed)
{
    const auto wall = touchOffWall(seed, {800.f, 480.f, 900.f, 800.f}, -2700.f);
    auto inputs = wall.inputs;
    const auto reset = wheelsOnBall(after(wall.start, inputs), seed, 50, 170, false, true);
    std::printf("reset 1 score %.0f\n", reset.score);
    add(inputs, reset);
    const auto pop = popUp(after(wall.start, inputs), seed, true);
    add(inputs, pop.stage);
    const auto second = wheelsOnBall(after(wall.start, inputs), seed + 1, 30, 200);
    std::printf("reset 2 score %.0f after %.2f s\n", second.score, second.inputs.size() * dt);
    add(inputs, second);
    const auto use = useFlip(after(wall.start, inputs), seed);
    std::printf("use score %.0f\n", use.score);
    add(inputs, use);
    return replay(wall.start, inputs, 10);
}

// ---- Ceiling shot: send the ball up, fly to the ceiling, land on it, drop, and flip into the ball. ----
Run ceilingShot(unsigned seed)
{
    const auto wall = touchOffWall(seed, {1000.f, 620.f, 950.f, 850.f}, -1800.f);
    auto inputs = wall.inputs;
    const auto from = after(wall.start, inputs);
    const auto play = [&from](Arena& a, const Settings& u) {
        const int land = static_cast<int>(Range{70, 170}.at(u[0])), turn = static_cast<int>(Range{25, 70}.at(u[1]));
        const Vec spot{Range{1500.f, 3700.f}.at(u[2]), from.ball.pos.y + Range{0.f, 1800.f}.at(u[3]), 2030.f};
        const float eager = Range{100.f, 900.f}.at(u[4]), heading = Range{-1.2f, 2.2f}.at(u[5]);
        const int drop = static_cast<int>(Range{2, 30}.at(u[6]));
        int down = -1;
        return a.run(from, land + 100, [&, down](int t, const Sample& s, CarControls& c) mutable {
            if (down < 0 && s.car.isOnGround && s.car.pos.z > 1900.f) down = t;
            if (down >= 0) {
                c.throttle = t < down + drop ? 1.f : 0.f;
                c.handbrake = t >= down + drop;
                return t < down + drop + 40;
            }
            if (t < land - turn) meet(s.car, spot, (land - t) * dt, {0.f, 0.f, -1.f}, c, eager);
            else { turnTo(s.car, {std::cos(heading + pi / 2.f), std::sin(heading + pi / 2.f), 0.f}, {0.f, 0.f, -1.f}, c, 11.f); c.throttle = 1.f; }
            return true;
        }, true);
    };
    const auto score = [](const Run& r, const Start& end) {
        bool landed = false;
        float high = 0.f;
        for (const auto& s : r.samples) { landed |= s.car.isOnGround && s.car.pos.z > 1900.f; high = std::max(high, s.car.pos.z); }
        if (!landed) return -2000.f + .3f * high;
        const bool free = !end.car.isOnGround && end.car.HasFlipOrJump() && end.car.pos.z < 2005.f;
        // Above and behind the ball, with the ball still high.
        const Vec gap = end.ball.pos - end.car.pos;
        return (free ? 1500.f : 0.f) - .5f * std::abs(gap.y - 350.f) - .5f * std::abs(gap.x + 200.f) + .5f * std::min(end.ball.pos.z, 1500.f) - 3.f * r.samples.size() + .2f * end.car.vel.y;
    };
    const auto up = search(7, [&](Arena& a, const Settings& u) { const auto r = play(a, u); return score(r, a.state()); }, 26, 5000, seed);
    std::printf("ceiling score %.0f\n", up.score);
    static Arena shared;
    for (const auto& c : inputsOf(play(shared, up.settings))) inputs.push_back(c);
    const auto use = useFlip(after(wall.start, inputs), seed, {25, 150});
    std::printf("use score %.0f\n", use.score);
    add(inputs, use);
    return replay(wall.start, inputs, 10);
}

// The finish on its own: from the ceiling, with the ball where the player's rep has it. Let go, fall, flip into it.
Run ceilingFall(unsigned seed)
{
    const auto start = poseOf(ascend::lab::demo::ceilingShotRun, 4.43f, {0.f, 0.f, 150.f}, 1800.f);
    std::vector<CarControls> inputs(22); // Nothing held: the wheels let go of the ceiling by themselves.
    const auto use = useFlip(after(start, inputs), seed, {25, 120});
    std::printf("use score %.0f\n", use.score);
    add(inputs, use);
    return replay(start, inputs, 10);
}

// ---- Double tap: put the ball on the backboard, follow it, and hit the rebound in before it lands. ----
Run doubleTapFrom(const Start& start, unsigned seed)
{
    const auto path = ballPath(start, 300);
    const auto play = [&](Arena& a, const Settings& u) {
        const int jump = static_cast<int>(Range{5, 120}.at(u[0])), held = static_cast<int>(Range{10, 24}.at(u[1])), meetAt = jump + static_cast<int>(Range{45, 160}.at(u[2]));
        const float under = Range{-.2f, 1.f}.at(u[3]), across = Range{-.5f, .5f}.at(u[4]), eager = Range{100.f, 900.f}.at(u[5]), reach = Range{120.f, 175.f}.at(u[6]);
        const int face = static_cast<int>(Range{4, 40}.at(u[7]));
        const bool run = u[8] > .5f;
        const float lean = Range{0.f, 1.f}.at(u[9]);
        const Vec then = at(path, meetAt);
        const Vec line = unit(unit(Vec(0.f, 5120.f, 1250.f) - then) + Vec(across, 0.f, under));
        int hit = -1;
        return a.run(start, meetAt + 60, [&, hit](int t, const Sample& s, CarControls& c) mutable {
            if (hit < 0 && a.hit()) hit = t;
            c.throttle = 1.f;
            if (t < jump) { driveTo(s.car, then, c); c.boost = run; }
            else if (hit >= 0) { c.boost = false; turnTo(s.car, line, {0.f, 0.f, 1.f}, c); return t < hit + 10; }
            else if (t < jump + held) { c.pitch = lean; c.boost = run; }
            else if (t < meetAt - face) meet(s.car, then - line * reach, (meetAt - t) * dt, {0.f, 0.f, 1.f}, c, eager);
            else { turnTo(s.car, line, {0.f, 0.f, 1.f}, c); c.boost = s.car.rotMat.forward.Dot(line) > .8f; }
            c.jump = tap(t, jump, held);
            return true;
        }, true);
    };
    const auto score = [](Arena& a, const Run& r) {
        if (!r.touches) { float nearest = 1e9f; for (const auto& s : r.samples) nearest = std::min(nearest, length(s.ball.pos - s.car.pos)); return -3000.f - nearest; }
        const auto end = a.state();
        // Follow the ball on its own until it comes off the backboard.
        auto alone = end;
        alone.car = onGround({-3600.f, -4600.f, 0.f}, 0.f);
        a.place(alone);
        if (end.ball.vel.y < 500.f) return -2500.f + end.ball.vel.y;
        const Vec there = ballAt(end.ball, (5027.f - end.ball.pos.y) / end.ball.vel.y);
        const float off = std::abs(std::clamp(there.z, 850.f, 1150.f) - there.z) + .7f * std::max(0.f, std::abs(there.x) - 500.f);
        if (off > 250.f) return -off - .1f * std::abs(end.ball.vel.y - 2000.f);
        for (int t = 0; t < 220; ++t) {
            a.arena.Step(1);
            const auto ball = a.arena.ball->GetState();
            if (ball.vel.y < 0.f) {
                if (ball.pos.y < 4850.f) return -300.f;
                return 1000.f - .8f * std::abs(std::clamp(ball.pos.z, 880.f, 1080.f) - ball.pos.z) - .6f * std::max(0.f, std::abs(ball.pos.x) - 500.f) - .5f * std::max(0.f, ball.vel.z + 250.f)
                    - .3f * std::abs(end.ball.vel.y - 2000.f) - .5f * std::max(0.f, end.car.vel.y - 1100.f);
            }
            if (ball.pos.z < 120.f) return -300.f;
        }
        return -300.f;
    };
    const auto first = search(10, [&](Arena& a, const Settings& u) { const auto r = play(a, u); return score(a, r); }, 26, 5000, seed);
    std::printf("backboard score %.0f\n", first.score);
    static Arena shared;
    auto inputs = inputsOf(play(shared, first.settings));
    const auto finishShot = useFlip(after(start, inputs), seed, {40, 230, false});
    std::printf("finish score %.0f\n", finishShot.score);
    add(inputs, finishShot);
    return replay(start, inputs, 10);
}
Run doubleTap(unsigned seed)
{
    Start start{onGround({-700.f, -250.f, 0.f}, 1.33f, 1150.f), {}};
    start.ball.pos = {-420.f, 1350.f, 300.f};
    start.ball.vel = {50.f, 430.f, 900.f};
    return doubleTapFrom(start, seed);
}

// Mechanics worked out in stages.
const std::map<std::string, std::function<Run(unsigned)>> staged{{"chainDash", chainDash}, {"flick45", [](unsigned seed) { return flick(Flick::diagonal, seed); }},
    {"musty", [](unsigned seed) { return flick(Flick::musty, seed); }}, {"frontFlick", [](unsigned seed) { return flick(Flick::front, seed); }}, {"breezi", [](unsigned seed) { return flick(Flick::breezi, seed); }}, {"airDribble", airDribble}, {"groundAirDribble", groundAirDribble}, {"flipReset", flipReset}, {"doubleReset", doubleReset},
    {"popReset", popReset}, {"ceilingShot", ceilingShot}, {"ceilingFall", ceilingFall}, {"doubleTap", doubleTap}};

void describe(const Run& r)
{
    const Sample* last = nullptr;
    for (std::size_t i = 0; i < r.samples.size(); ++i) {
        const auto& s = r.samples[i];
        const bool event = !last || s.car.isOnGround != last->car.isOnGround || s.car.isFlipping != last->car.isFlipping
            || s.controls.jump != last->controls.jump || (s.touched && !last->touched && !s.car.isOnGround) || s.car.HasFlipOrJump() != last->car.HasFlipOrJump();
        last = &s;
        if (!event) continue;
        std::printf("  %.2f s car (%.0f %.0f %.0f) v%.0f vz%.0f nose %.2f up %.2f wheels %d%d%d%d %s%s%s%s| ball (%.0f %.0f %.0f) v%.0f vz%.0f\n", i * dt,
            s.car.pos.x, s.car.pos.y, s.car.pos.z, s.car.vel.Length(), s.car.vel.z, s.car.rotMat.forward.z, s.car.rotMat.up.z,
            s.car.wheelsWithContact[0], s.car.wheelsWithContact[1], s.car.wheelsWithContact[2], s.car.wheelsWithContact[3],
            s.car.isFlipping ? "flip " : "", s.controls.jump ? "jump " : "", s.touched ? "TOUCH " : "", s.car.HasFlipOrJump() ? "has " : "",
            s.ball.pos.x, s.ball.pos.y, s.ball.pos.z, s.ball.vel.Length(), s.ball.vel.z);
    }
    if (r.goal) std::printf("  goal at %.2f s\n", r.goalTick * dt);
}

} // namespace

// Plays a saved run again and lets go of everything at `seconds`, for a step that stops half way.
int cutShort(const std::string& folder, const std::string& from, const std::string& to, double seconds)
{
    std::ifstream file(folder + "/" + from + ".run");
    Start start;
    std::vector<CarControls> inputs;
    for (std::string line; std::getline(file, line);) {
        std::istringstream row(line);
        std::array<float, 40> v{};
        for (auto& x : v) row >> x;
        const auto at = [&](int i) { return Vec(v[i], v[i + 1], v[i + 2]); };
        if (inputs.empty()) {
            start.car = onGround(at(0), std::atan2(v[4], v[3]), length(at(12)));
            start.ball.pos = at(18); start.ball.vel = at(21); start.ball.angVel = at(24);
        }
        CarControls c;
        c.throttle = v[27]; c.steer = v[28]; c.pitch = v[29]; c.yaw = v[30]; c.roll = v[31];
        c.jump = v[32] > .5f; c.boost = v[33] > .5f; c.handbrake = v[34] > .5f;
        inputs.push_back(c);
    }
    if (inputs.empty()) { std::printf("Cannot read %s\n", from.c_str()); return 2; }
    inputs.resize(std::min<std::size_t>(inputs.size(), static_cast<std::size_t>(seconds * 120.)));
    const auto run = replay(start, inputs, 90);
    describe(run);
    save(run, folder + "/" + to + ".run");
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 4) { std::printf("LabSolver <mesh> <output folder> <name> [seed]\n"); return 2; }
    sim::initialize(argv[1]);
    if (argc > 6 && std::string_view(argv[3]) == "cut") return cutShort(argv[2], argv[4], argv[5], std::atof(argv[6]));
    const unsigned seed = argc > 4 ? static_cast<unsigned>(std::atoi(argv[4])) : 1u;
    if (const auto stage = staged.find(argv[3]); stage != staged.end()) {
        const auto run = stage->second(seed);
        describe(run);
        save(run, std::string(argv[2]) + "/" + argv[3] + ".run");
        return 0;
    }
#ifdef BENCHMARK_SHOTS // LabSolver <mesh> <output folder> <benchmark id> <seed>: double taps for the Benchmark's previews.
    for (const auto& mechanic : training::benchmark::mechanics()) {
        if (std::string_view(mechanic.id) != argv[3]) continue;
        const auto& shot = mechanic.shots[seed % mechanic.shots.size()];
        constexpr float unit = 2.f * pi / 65536.f;
        Start start{onGround({shot.car.x, shot.car.y, 0.f}, shot.yaw * unit, shot.carSpeed), {}};
        if (shot.car.z > 40.f || shot.pitch || shot.roll) {
            start.car.pos.z = shot.car.z;
            start.car.rotMat = Angle{shot.yaw * unit, shot.pitch * unit, shot.roll * unit}.ToRotMat();
            start.car.isOnGround = false;
        }
        start.ball.pos = {shot.ball.x, shot.ball.y, shot.ball.z};
        start.ball.vel = {shot.velocity.x, shot.velocity.y, shot.velocity.z};
        const auto run = doubleTapFrom(start, seed);
        describe(run);
        save(run, std::string(argv[2]) + "/" + argv[3] + ".run");
        return 0;
    }
#endif
    const auto job = jobs.find(argv[3]);
    if (job == jobs.end()) { for (const auto& j : jobs) std::printf("%s ", j.first.c_str()); return 2; }
    const auto made = job->second();
    const auto found = search(made.size, [&](Arena& a, const Settings& s) { return made.score(made.play(a, s)); }, made.rounds, made.perRound,
        seed);
    Arena arena;
    const auto run = made.play(arena, found.settings);
    std::printf("%s score %.1f settings", argv[3], found.score);
    for (float v : found.settings) std::printf(" %.4f", v);
    std::printf("\n");
    describe(run);
    save(run, std::string(argv[2]) + "/" + argv[3] + ".run");
    return 0;
}
