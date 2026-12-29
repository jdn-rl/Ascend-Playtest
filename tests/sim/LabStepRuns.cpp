// Works out the shorter demonstrations that no full run contains, and writes src/MechanicsLabStepRuns.h:
//
//   rollCatchRun  a ball rolls at the car, one boost chips it onto the roof, then throttle keeps it there
//   flickSetRun   the same, with the ball settling on the windshield
//   wallRollRun   the ball rolls up the side wall on its way to the goal, and the car follows it
//   wallPopRun    from the ceiling shot's own approach: one touch on the wall, and the car stays on it
//   flickTurnRun  the 45 degree turn on its own, landing on the wheels
//   flickLandRun  the turn, the backward diagonal flip, then air roll onto the wheels
//
//   LabStepRuns <arena mesh> <header>

#include "LabKit.h"

using namespace kit;

namespace {

CarState onGround(Vec position, float yaw, float speed = 0.f)
{
    CarState s;
    s.pos = {position.x, position.y, 17.f};
    s.rotMat = Angle{yaw, 0.f, 0.f}.ToRotMat();
    s.vel = s.rotMat.forward * speed;
    s.isOnGround = true;
    s.boost = 100.f;
    return s;
}
bool tap(int t, int from, int length) { return t >= from && t < from + length; }
bool onCar(const Sample& s)
{
    const Vec gap = s.ball.pos - s.car.pos;
    return s.ball.pos.z > 120.f && s.ball.pos.z < 175.f && flat(gap).Length() < 80.f;
}

struct Job { std::function<Run(Arena&, const Settings&)> play; std::function<float(const Run&)> score; std::size_t size; int rounds, perRound; };

// `front`: settle the ball ahead of the roof's middle, on the windshield, where a flick starts.
Job rollCatch(bool front)
{
    return {[front](Arena& a, const Settings& u) {
        Start start{onGround({-1600.f, -3600.f, 0.f}, pi / 2.f, 500.f), {}};
        start.ball.pos = {-1600.f, -2500.f, 93.f};
        start.ball.vel = {0.f, -350.f, 0.f};
        start.ball.angVel = {350.f / 91.25f, 0.f, 0.f};
        const float early = Range{300.f, 1000.f}.at(u[0]), later = Range{700.f, 1500.f}.at(u[1]);
        const float boostAt = Range{200.f, 560.f}.at(u[2]); // How far off the ball is when the boost starts.
        const int boostFor = static_cast<int>(Range{16, 45}.at(u[3]));
        const float along = (front ? Range{26.f, 44.f} : Range{0.f, 40.f}).at(u[4]), kAlong = Range{8.f, 50.f}.at(u[5]), dAlong = Range{4.f, 25.f}.at(u[6]), kSpeed = Range{-1.f, 5.f}.at(u[7]),
            carrySpeed = Range{750.f, 1200.f}.at(u[8]);
        bool caught = false;
        int boosted = 0;
        return a.run(start, 560, [&](int, const Sample& s, CarControls& c) {
            const Vec gap = s.ball.pos - s.car.pos, slip = s.ball.vel - s.car.vel;
            caught |= a.hit() && gap.y < 120.f && s.ball.pos.z > 118.f;
            if (!caught) {
                holdSpeed(s.car, a.hit() ? later : early, c, false);
                c.boost = (boosted || gap.y < boostAt) && boosted < boostFor;
                boosted += c.boost;
                if (c.boost) c.throttle = 1.f;
            } else {
                const float push = (gap.y - along) * kAlong + slip.y * dAlong + (s.car.vel.y - carrySpeed) * kSpeed;
                c.throttle = std::clamp(push / 700.f, -1.f, 1.f);
                if (c.throttle < -.02f && push > -520.f) c.throttle = 0.f;
                else if (std::abs(c.throttle) < .05f) c.throttle = .05f;
            }
            return gap.y > -140.f;
        });
    }, [front](const Run& r) {
        int held = 0, bounces = 0;
        for (int i = static_cast<int>(r.samples.size()) - 1; i >= 0 && onCar(r.samples[i]); --i) ++held;
        float highest = 0.f, busy = 0.f;
        for (std::size_t i = 1; i < r.samples.size(); ++i) {
            highest = std::max(highest, r.samples[i].ball.pos.z);
            bounces += r.samples[i - 1].ball.vel.z < -60.f && r.samples[i].ball.vel.z > 60.f && r.samples[i].ball.pos.z < 110.f;
            busy += std::abs(r.samples[i].controls.throttle - r.samples[i - 1].controls.throttle);
        }
        const auto& last = r.samples.back();
        const float off = front ? std::abs(last.ball.pos.y - last.car.pos.y - 28.f) : 0.f;
        return -8.f * off + 6.f * held - 250.f * bounces - std::max(0.f, highest - 200.f) - .6f * busy + (r.samples.size() == 560 ? 200.f : 0.f);
    }, 9, 40, 6000};
}

Job wallRoll()
{
    return {[](Arena& a, const Settings& u) {
        const float speed = Range{1700.f, 2050.f}.at(u[0]), gap = Range{280.f, 420.f}.at(u[1]);
        // At the wall and up the field at once, the way a shot starts.
        const float yaw = Range{.62f, .74f}.at(u[4]);
        const Vec way{std::cos(yaw), std::sin(yaw), 0.f};
        Start start{onGround({1500.f, -1700.f, 0.f}, yaw, speed), {}};
        start.ball.pos = Vec(1500.f, -1700.f, 93.f) + way * gap;
        start.ball.vel = way * speed;
        start.ball.angVel = {-way.y * speed / 91.25f, way.x * speed / 91.25f, 0.f};
        const float keep = Range{250.f, 420.f}.at(u[2]), gain = Range{1.f, 6.f}.at(u[3]);
        return a.run(start, 380, [&](int, const Sample& s, CarControls& c) {
            const float away = (s.ball.pos - s.car.pos).Length();
            holdSpeed(s.car, s.ball.vel.Length() + (away - keep) * gain, c, true);
            driveTo(s.car, s.ball.pos + s.car.rotMat.forward * 300.f, c, 2.f);
            return true;
        });
    }, [](const Run& r) {
        float value = 0.f, last = 0.f;
        for (const auto& s : r.samples) {
            const float apart = (s.ball.pos - s.car.pos).Length();
            if (s.touched) value -= 40.f;
            value -= .02f * std::abs(apart - 330.f) + (s.car.isOnGround ? 0.f : 3.f);
            if (s.ball.pos.x < 3000.f) value -= 2.f * std::max(0.f, s.ball.pos.z - 97.f); // It rolls. It never hops.
            last = s.car.pos.z;
        }
        return value + std::min(last, 700.f);
    }, 5, 20, 1500};
}

// One firm touch that lifts the ball off the wall. No jump: the wheels stay on the wall to the end.
Job wallPop()
{
    return {[](Arena& a, const Settings& u) {
        const auto start = poseOf(ascend::lab::demo::ceilingShotRun, 2.16f);
        const float push = Range{900.f, 2000.f}.at(u[0]), after = Range{300.f, 1100.f}.at(u[1]), low = Range{-60.f, 60.f}.at(u[2]), ahead = Range{-80.f, 80.f}.at(u[3]);
        return a.run(start, 190, [&](int, const Sample& s, CarControls& c) {
            if (!a.hit()) {
                holdSpeed(s.car, push, c, true);
                driveTo(s.car, s.ball.pos + Vec(0.f, ahead, low), c, 3.f);
            } else {
                holdSpeed(s.car, after, c, false);
                driveTo(s.car, s.car.pos + Vec(0.f, 700.f, 500.f), c, 1.5f); // On along the wall, towards the goal.
            }
            return true;
        });
    }, [](const Run& r) {
        int hit = -1, touches = 0;
        float value = 0.f, top = 0.f;
        for (int i = 0; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i];
            if (s.touched && hit < 0) hit = i;
            touches += s.touched && hit >= 0 && i > hit + 8;
            value -= s.car.isOnGround ? 0.f : 12.f;
            if (hit >= 0) top = std::max(top, s.ball.pos.z);
        }
        if (hit < 0) return -5000.f + value;
        const auto& gone = r.samples[std::min<std::size_t>(hit + 10, r.samples.size() - 1)].ball.vel;
        // The same pop his full ceiling shot has: about 580 off the wall and up to 1600.
        value -= .5f * std::abs(-gone.x - 580.f) + .8f * std::abs(gone.z - 900.f) + 40.f * touches + .3f * std::abs(gone.y - r.samples[hit].ball.vel.y);
        const auto& end = r.samples.back().car;
        return value - std::max(0.f, 350.f - end.pos.z) - std::max(0.f, end.pos.z - 1300.f) - 2.f * fuss(r);
    }, 4, 30, 3000};
}

// The turn starts with the jump, and the flip goes back towards the other side.
constexpr int leap = 42;
Job flickTurnOnly()
{
    return {[](Arena& a, const Settings& u) {
        BallState far; far.pos = {3400.f, 4400.f, 93.f};
        const int turn = static_cast<int>(Range{16, 60}.at(u[0]));
        return a.run({onGround({0.f, -2600.f, 0.f}, pi / 2.f), far}, 330, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, leap, 20);
            c.yaw = tap(t, leap, turn) ? -1.f : 0.f; // Left, the way the full flick goes.
            if (t > leap + 30 && s.car.isOnGround) { c.handbrake = true; driveTo(s.car, s.car.pos + flat(s.car.vel), c, 1.f); if (degrees(s.car.rotMat.forward, flat(s.car.vel)) < 8.f) c.handbrake = false; }
            return true;
        });
    }, [](const Run& r) {
        float turned = 0.f, value = 0.f;
        for (const auto& s : r.samples) {
            if (!s.car.isOnGround) turned = degrees(flat(s.car.rotMat.forward), flat(s.car.vel));
            value -= s.car.worldContact.hasContact ? 5.f : 0.f;
        }
        return value - std::abs(turned - 52.f) + 50.f * r.samples.back().car.rotMat.up.z;
    }, 1, 8, 200};
}
Job flickAndLand()
{
    return {[](Arena& a, const Settings& u) {
        BallState far; far.pos = {3400.f, 4400.f, 93.f};
        const int turn = static_cast<int>(Range{16, 50}.at(u[0])), dodge = leap + static_cast<int>(Range{34, 66}.at(u[1]));
        const int rollFrom = dodge + static_cast<int>(Range{14, 70}.at(u[2])), rollFor = static_cast<int>(Range{30, 110}.at(u[3]));
        const float way = u[4] > .5f ? 1.f : -1.f;
        const float back = Range{.55f, 1.f}.at(u[5]), turnBack = Range{.4f, .9f}.at(u[6]);
        return a.run({onGround({0.f, -2600.f, 0.f}, pi / 2.f), far}, 420, [&](int t, const Sample& s, CarControls& c) {
            c.throttle = 1.f;
            c.jump = tap(t, leap, 22) || tap(t, dodge, 4);
            if (tap(t, leap, turn)) c.yaw = -1.f;
            if (t >= dodge - 6 && t < dodge + 10) { c.pitch = back; c.yaw = turnBack; }
            if (tap(t, rollFrom, rollFor) && !s.car.isOnGround) c.roll = way;
            if (t > dodge + 30 && s.car.isOnGround) { c.handbrake = degrees(s.car.rotMat.forward, flat(s.car.vel)) > 10.f; driveTo(s.car, s.car.pos + flat(s.car.vel), c, 1.f); }
            return true;
        });
    }, [](const Run& r) {
        int flip = -1, land = -1, rolled = 0;
        float value = 0.f;
        for (int i = 1; i < static_cast<int>(r.samples.size()); ++i) {
            const auto& s = r.samples[i];
            if (flip < 0 && s.car.isFlipping) flip = i;
            if (flip > 0 && land < 0 && s.car.isOnGround && s.car.pos.z < 60.f) land = i;
            if (flip > 0 && land < 0) { rolled += s.controls.roll != 0.f; value -= s.car.worldContact.hasContact ? 30.f : 0.f; }
        }
        if (flip < 0 || land < 0) return -2000.f;
        const auto& at = r.samples[flip - 1].car;
        value -= 3.f * std::abs(degrees(flat(at.rotMat.forward), flat(at.vel)) - 52.f);
        for (int i = land; i < static_cast<int>(r.samples.size()); ++i) value -= r.samples[i].car.rotMat.up.z < .93f ? 6.f : 0.f;
        value -= .5f * std::abs(rolled - 70.f) + .4f * std::max(0, land - flip - 120);
        // Down flat, with every wheel at once.
        value += 200.f * r.samples[land].car.rotMat.up.z - 6.f * r.samples[land].car.angVel.Length();
        return value;
    }, 7, 40, 6000};
}

void write(std::FILE* out, const char* name, const Run& run, int last)
{
    std::fprintf(out, "inline constexpr RunRow %s[]{\n", name);
    std::array<int, 4> before{-1, 0, 0, 0};
    int beforeAt = -9;
    const int size = std::min(last, static_cast<int>(run.samples.size()));
    for (int i = 0; i < size; ++i) {
        const auto& s = run.samples[i];
        const auto& c = s.controls;
        const int bits = c.jump | c.boost << 1 | c.handbrake << 2 | int(s.car.isOnGround) << 3 | s.car.isFlipping << 4 | s.car.hasDoubleJumped << 5 | s.car.HasFlipOrJump() << 6;
        const auto percent = [](float v) { return std::clamp(static_cast<int>(std::lround(100.f * v)), -100, 100); };
        const std::array<int, 4> now{bits, percent(s.car.isOnGround ? c.steer : c.yaw), percent(-c.pitch), percent(c.roll)};
        const bool moved = std::max({std::abs(now[1] - before[1]), std::abs(now[2] - before[2]), std::abs(now[3] - before[3])}) > 60 && i - beforeAt > 1;
        const bool knocked = i && (s.ball.vel - run.samples[i - 1].ball.vel).Length() > 150.f;
        if (i % 4 && now[0] == before[0] && !moved && !knocked && i + 1 != size) continue;
        before = now;
        beforeAt = i;
        // Rotation whose columns are the car's forward, right and up.
        const auto& r = s.car.rotMat;
        const float m[3][3]{{r.forward.x, r.right.x, r.up.x}, {r.forward.y, r.right.y, r.up.y}, {r.forward.z, r.right.z, r.up.z}};
        std::array<float, 4> q{};
        if (const float trace = m[0][0] + m[1][1] + m[2][2]; trace > 0.f) {
            const float k = std::sqrt(trace + 1.f) * 2.f;
            q = {k / 4.f, (m[2][1] - m[1][2]) / k, (m[0][2] - m[2][0]) / k, (m[1][0] - m[0][1]) / k};
        } else {
            const int a = m[0][0] > m[1][1] ? m[0][0] > m[2][2] ? 0 : 2 : m[1][1] > m[2][2] ? 1 : 2, b = (a + 1) % 3, d = (a + 2) % 3;
            const float k = std::sqrt(std::max(0.f, 1.f + m[a][a] - m[b][b] - m[d][d])) * 2.f;
            q[0] = (m[d][b] - m[b][d]) / k; q[a + 1] = k / 4.f; q[b + 1] = (m[b][a] + m[a][b]) / k; q[d + 1] = (m[d][a] + m[a][d]) / k;
        }
        bool touched = false;
        for (int k = std::max(0, i - 3); k <= i; ++k) touched |= run.samples[k].touched;
        std::fprintf(out, "{%.4ff,%.1ff,%.1ff,%.1ff,%.4ff,%.4ff,%.4ff,%.4ff,%.1ff,%.1ff,%.1ff,%d,%d,%d,%d}%s\n", i * dt, s.car.pos.x, s.car.pos.y, s.car.pos.z,
            q[0], q[1], q[2], q[3], s.ball.pos.x, s.ball.pos.y, s.ball.pos.z, now[1], now[2], now[3], bits | touched << 7, i + 1 == size ? "};" : ",");
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 3) { std::printf("LabStepRuns <arena mesh> <header>\n"); return 2; }
    sim::initialize(argv[1]);
    std::FILE* out = std::fopen(argv[2], "w");
    if (!out) return 2;
    std::fprintf(out, "#pragma once\n\n// Generated by tests/sim/LabStepRuns.cpp in RocketSim. Do not edit by hand.\n"
        "// The same columns as MechanicsLabRuns.h.\n\n#include \"MechanicsLabRuns.h\"\n\nnamespace ascend::lab::demo {\n\n");
    const auto solve = [&](const char* name, const Job& job, int last) {
        if (argc > 3 && std::string_view(argv[3]) != name) return; // One on its own, to try a change.
        const auto found = search(job.size, [&](Arena& a, const Settings& s) { return job.score(job.play(a, s)); }, job.rounds, job.perRound, 3);
        Arena arena;
        const auto run = job.play(arena, found.settings);
        std::printf("%s score %.0f, %.2f s, settings", name, found.score, run.samples.size() * dt);
        for (float v : found.settings) std::printf(" %.3f", v);
        std::printf("\n");
        write(out, name, run, last);
    };
    solve("rollCatchRun", rollCatch(false), 560);
    solve("flickSetRun", rollCatch(true), 560);
    solve("wallRollRun", wallRoll(), 380);
    solve("wallPopRun", wallPop(), 190);
    solve("flickTurnRun", flickTurnOnly(), 240);
    solve("flickLandRun", flickAndLand(), 420);
    std::fprintf(out, "\n} // namespace ascend::lab::demo\n");
    std::fclose(out);
    return 0;
}
