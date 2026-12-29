// Offline RocketSim check for Defense's recorded attackers. Not part of ctest: it needs a
// RocketSim source checkout, like MechanicsLabSimulation.cpp. Walls are flat planes here, so
// the arena's curves don't hold the car up. Steering has to.
//
// "frame" steers once per drawn frame without driver input or ball contact, the way Ascend did
// until December 14, 2026. "tick" steers before every physics step with the recorded drive input
// and lets the car hit the recorded ball, which is put back on its path once per drawn frame.
// Both follow the path here, so this does not reproduce the stutter seen in the game.
#include "DefenseTrack.h"
#include "RocketSim.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <random>

namespace rec = defense::recorded;
namespace play = training::bot_playback;

namespace {
void initialize()
{
    std::vector<std::uint8_t> mesh;
    const auto put = [&](auto value) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
        mesh.insert(mesh.end(), bytes, bytes + sizeof(value));
    };
    for (std::int32_t v : {1, 3, 0, 1, 2}) put(v);
    for (float v : {-2.f, -2.f, 180.f, 2.f, -2.f, 180.f, 0.f, 2.f, 180.f}) put(v);
    std::map<RocketSim::GameMode, std::vector<RocketSim::FileData>> meshes;
    meshes[RocketSim::GameMode::SOCCAR].push_back(RocketSim::FileData(mesh.begin(), mesh.end()));
    RocketSim::InitFromMem(meshes, true);
}

training::Position from(RocketSim::Vec v) { return {v.x, v.y, v.z}; }
RocketSim::Vec to(training::Position v) { return {v.x, v.y, v.z}; }

training::Position rotate(const training::QuatSample& q, training::Position v)
{
    const training::Position t{2 * (q.y * v.z - q.z * v.y), 2 * (q.z * v.x - q.x * v.z), 2 * (q.x * v.y - q.y * v.x)};
    return {v.x + q.w * t.x + q.y * t.z - q.z * t.y, v.y + q.w * t.y + q.z * t.x - q.x * t.z,
            v.z + q.w * t.z + q.x * t.y - q.y * t.x};
}

RocketSim::RotMat matrix(const training::QuatSample& q)
{
    RocketSim::RotMat m;
    m.forward = to(rotate(q, {1, 0, 0}));
    m.right = to(rotate(q, {0, 1, 0}));
    m.up = to(rotate(q, {0, 0, 1}));
    return m;
}

training::QuatSample quat(const RocketSim::RotMat& r)
{
    // Columns are forward, right, up.
    const double m[3][3]{{r.forward.x, r.right.x, r.up.x}, {r.forward.y, r.right.y, r.up.y}, {r.forward.z, r.right.z, r.up.z}};
    const double trace = m[0][0] + m[1][1] + m[2][2];
    double w, x, y, z;
    if (trace > 0) { const double s = .5 / std::sqrt(trace + 1); w = .25 / s; x = (m[2][1] - m[1][2]) * s; y = (m[0][2] - m[2][0]) * s; z = (m[1][0] - m[0][1]) * s; }
    else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { const double s = 2 * std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]); w = (m[2][1] - m[1][2]) / s; x = .25 * s; y = (m[0][1] + m[1][0]) / s; z = (m[0][2] + m[2][0]) / s; }
    else if (m[1][1] > m[2][2]) { const double s = 2 * std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]); w = (m[0][2] - m[2][0]) / s; x = (m[0][1] + m[1][0]) / s; y = .25 * s; z = (m[1][2] + m[2][1]) / s; }
    else { const double s = 2 * std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]); w = (m[1][0] - m[0][1]) / s; x = (m[0][2] + m[2][0]) / s; y = (m[1][2] + m[2][1]) / s; z = .25 * s; }
    return {float(w), float(x), float(y), float(z)};
}

play::Motion target(const rec::Scenario& sc, float t)
{
    return rec::carPoseAt(sc.attacker, sc.attackerCount, t, false, false).motion;
}

RocketSim::BallState ballAt(const rec::Scenario& sc, float t)
{
    std::size_t i = 0;
    while (i + 2 < sc.ballCount && sc.ball[i + 1].time <= t) ++i;
    const auto &a = sc.ball[i], &b = sc.ball[i + 1];
    const float u = std::clamp((t - a.time) / (b.time - a.time), 0.f, 1.f);
    RocketSim::BallState s;
    s.pos = to(a.pos) * (1 - u) + to(b.pos) * u;
    s.vel = to(a.vel) * (1 - u) + to(b.vel) * u;
    s.angVel = to(a.angVel) * (1 - u) + to(b.angVel) * u;
    return s;
}

float distance(training::Position a, training::Position b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

struct Score { int places = 0, frames = 0; float worst = 0, sum = 0, worstTurn = 0, jerk = 0, ball = 0, launch = 0, guarded = 0; };

Score run(const rec::Scenario& sc, bool perTick, int low, int high)
{
    auto arena = std::unique_ptr<RocketSim::Arena>(RocketSim::Arena::Create(RocketSim::GameMode::SOCCAR, {}, 120));
    auto* car = arena->AddCar(RocketSim::Team::ORANGE);
    RocketSim::BallState away; away.pos = {0, 0, 1900}; 
    const auto place = [&](const play::Motion& m) {
        RocketSim::CarState s = car->GetState();
        s.pos = to(m.position); s.vel = to(m.velocity); s.angVel = to(m.angularVelocity); s.rotMat = matrix(m.rotation);
        car->SetState(s);
    };
    Score score;
    std::mt19937 rng{7};
    std::uniform_int_distribution<int> frame{low, high};
    float seconds = 0, last = -1;
    const auto steer = [&](float step) {
        const auto m = target(sc, seconds);
        auto s = car->GetState();
        const auto out = play::steerToTrack({from(s.pos), from(s.vel), from(s.angVel), quat(s.rotMat)}, m, step);
        if (out.place) { ++score.places; place(m); }
        else { s.vel = to(out.velocity); s.angVel = to(out.angularVelocity); car->SetState(s); }
    };
    place(target(sc, 0));
    training::Position shown = target(sc, 0).position;
    while (seconds < sc.attacker[sc.attackerCount - 1].time) {
        const int ticks = frame(rng);
        if (!perTick) { if (last >= 0) steer(seconds - last); last = seconds; }
        if (perTick && seconds < sc.duration) arena->ball->SetState(ballAt(sc, seconds));
        for (int i = 0; i < ticks; ++i) {
            car->controls = {};
            if (perTick) {
                steer(1.f / 120.f);
                const auto c = play::driveInput(target(sc, seconds));
                car->controls.throttle = c;
            }
            if (!perTick) arena->ball->SetState(away);
            arena->Step(1);
            seconds += 1.f / 120.f;
        }
        if (perTick && seconds < sc.duration)
            score.ball = std::max(score.ball, distance(from(arena->ball->GetState().pos), from(ballAt(sc, seconds).pos)));
        const auto m = target(sc, seconds);
        const auto s = car->GetState();
        const float gap = distance(from(s.pos), m.position);
        const auto turn = play::rotationBetween(quat(s.rotMat), m.rotation);
        ++score.frames; score.sum += gap; score.worst = std::max(score.worst, gap);
        score.worstTurn = std::max(score.worstTurn, std::hypot(turn.x, turn.y, turn.z));
        // How far the drawn step differs from the recorded one.
        const auto before = target(sc, seconds - ticks / 120.f);
        const auto p = from(s.pos);
        const training::Position step{p.x - shown.x, p.y - shown.y, p.z - shown.z};
        const training::Position want{m.position.x - before.position.x, m.position.y - before.position.y, m.position.z - before.position.z};
        score.jerk = std::max(score.jerk, distance(step, want));
        shown = p;
    }
    // How much the attacker changes the shot after the ball goes live, with and without the guard.
    if (perTick) for (const bool guard : {false, true}) {
        const float live = sc.duration;
        place(target(sc, live));
        auto ball = ballAt(sc, live);
        arena->ball->SetState(ball);
        auto last = from(ball.vel), free = last;
        auto path = from(ball.pos);
        for (int i = 0; i < 48; ++i) {
            seconds = live + i / 120.f;
            if (seconds <= sc.attacker[sc.attackerCount - 1].time) steer(1.f / 120.f);
            car->controls = {};
            auto now = arena->ball->GetState();
            if (i > 0) {
                if (const auto undo = rec::undoSecondHit(last, from(now.vel), from(now.pos), 1.f / 120.f); guard && undo) {
                    now.vel = to(*undo);
                    arena->ball->SetState(now);
                }
            }
            last = from(now.vel);
            arena->Step(1);
            free.z -= 650.f / 120.f;
            path = {path.x + free.x / 120.f, path.y + free.y / 120.f, path.z + free.z / 120.f};
            if (!rec::clearOfSurfaces(path)) break;
        }
        (guard ? score.guarded : score.launch) = distance(from(arena->ball->GetState().pos), path);
    }
    return score;
}
} // namespace

int main()
{
    initialize();
    struct Rate { const char* name; int low, high; };
    for (const Rate rate : {Rate{"120 fps", 1, 1}, Rate{"60 fps", 2, 2}, Rate{"40-120 fps", 1, 3}, Rate{"20-120 fps", 1, 6}}) {
        for (const bool perTick : {false, true}) {
            std::printf("\n%s, %s\n", rate.name, perTick ? "tick" : "frame");
            for (const auto& sc : rec::scenarios) {
                const auto s = run(sc, perTick, rate.low, rate.high);
                std::printf("  %-34s placed %3d/%3d  gap avg %5.1f max %6.1f  turn max %.2f  step error %6.1f  ball off %5.1f  shot off %5.0f, guarded %5.0f\n", sc.id,
                            s.places, s.frames, s.sum / s.frames, s.worst, s.worstTurn, s.jerk, s.ball, s.launch, s.guarded);
            }
        }
    }
}
