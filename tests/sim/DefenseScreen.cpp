// Plays every recorded Defense shot to its end in RocketSim with nobody defending.
//   defense_screen <arena.cmf> <megabyte.bin>
// First the ball alone, from the moment it goes live. Then with the attacker taken over by the bot,
// the way Ascend does it, while the player's car stands at its start. Not part of ctest.

#include "SimArena.h"

#include "DefenseTrack.h"
#include "MegabyteBot.h"
#include "MegabyteControls.h"

#include <optional>

namespace rec = defense::recorded;
namespace bot = training::neural_bot;
using RocketSim::Vec;

static Vec vec(training::Position p) { return {p.x, p.y, p.z}; }
static bot::Vec3 world(Vec v) { return {v.x, v.y, v.z}; }

static RocketSim::RotMat rotation(const training::QuatSample& q)
{
    const auto turn = [&](Vec v) {
        const Vec axis{q.x, q.y, q.z};
        const Vec t = axis.Cross(v) * 2.f;
        return v + t * q.w + axis.Cross(t);
    };
    RocketSim::RotMat m;
    m.forward = turn({1, 0, 0}); m.right = turn({0, 1, 0}); m.up = turn({0, 0, 1});
    return m;
}

static RocketSim::CarState carAt(const training::bot_playback::Motion& m, float boost)
{
    RocketSim::CarState s;
    s.pos = vec(m.position); s.vel = vec(m.velocity); s.angVel = vec(m.angularVelocity);
    s.rotMat = rotation(m.rotation);
    s.isOnGround = s.pos.z < 20.f && s.rotMat.up.z > .9f;
    // Ascend moves the car along the recording, so the game still sees an unused flip.
    s.boost = boost;
    return s;
}

static bot::Car seen(const RocketSim::CarState& s)
{
    bot::Car c;
    c.physics = {world(s.pos), world(s.vel), world(s.angVel)};
    c.forward = world(s.rotMat.forward); c.up = world(s.rotMat.up);
    c.boost = s.boost / 100.f; c.onGround = s.isOnGround; c.hasFlip = s.HasFlipOrJump();
    return c;
}

int main(int argc, char** argv)
{
    if (argc < 3) return 1;
    sim::initialize(argv[1]);
    training::megabyte::Model model;
    if (!model.load(argv[2])) { std::puts("No bot weights"); return 2; }
    for (int tier = 0; tier < 3; ++tier)
        for (int slot = 0; slot < rec::scenariosPerTier; ++slot) {
            const auto& sc = rec::scenarioAt(tier, slot);
            for (const bool mirrored : {false, true}) {
                sim::Field field;
                auto& arena = *field.arena;
                const auto& last = sc.ball[sc.ballCount - 1];
                const float flip = mirrored ? -1.f : 1.f;
                RocketSim::BallState ball;
                ball.pos = {last.pos.x * flip, last.pos.y, last.pos.z};
                ball.vel = {last.vel.x * flip, last.vel.y, last.vel.z};
                ball.angVel = {last.angVel.x, last.angVel.y * flip, last.angVel.z * flip};
                arena.ball->SetState(ball);
                float alone = -1.f, lowest = 9999.f;
                Vec cross{};
                for (int t = 0; t < 120 * 8 && alone < 0.f; ++t) {
                    arena.Step(1);
                    const auto b = arena.ball->GetState();
                    if (b.pos.y < lowest) { lowest = b.pos.y; cross = b.pos; }
                    if (arena.IsBallScored()) alone = t / 120.f;
                }
                int goals = 0;
                std::vector<float> times;
                for (int seed = 1; seed <= 12; ++seed) {
                sim::Field field;
                auto& arena = *field.arena;
                auto* attacker = arena.AddCar(RocketSim::Team::ORANGE);
                auto* player = arena.AddCar(RocketSim::Team::BLUE);
                float scored = -1.f;
                attacker->SetState(carAt(rec::carPoseAt(sc.attacker, sc.attackerCount, sc.duration, false, mirrored).motion, 100.f));
                auto start = carAt(rec::carPoseAt(&sc.defenderStart, 1, 0.f, true, mirrored).motion, 50.f);
                player->SetState(start);
                arena.ball->SetState(ball);
                training::megabyte::Controls controls;
                controls.reset(seed * 2654435761u);
                for (int t = 0; t < 120 * 14 && scored < 0.f; ++t) {
                    const auto own = attacker->GetState();
                    const auto cmd = controls.stepAtFrame(t, [&](const auto& applied, unsigned other) {
                        bot::Observation obs;
                        obs.team = bot::Team::Orange;
                        const auto b = arena.ball->GetState();
                        obs.ball = {world(b.pos), world(b.vel), world(b.angVel)};
                        obs.own = seen(own);
                        obs.opponent = seen(player->GetState());
                        obs.pads.fill(1.f);
                        training::megabyte::Extras extras;
                        extras.ownHasJumped = own.hasJumped;
                        return model.decide(obs, extras, applied, other);
                    });
                    RocketSim::CarControls c;
                    c.throttle = cmd.throttle; c.steer = cmd.steer; c.pitch = cmd.pitch; c.yaw = cmd.yaw; c.roll = cmd.roll;
                    c.jump = cmd.jump; c.boost = cmd.boost; c.handbrake = cmd.handbrake;
                    attacker->controls = c;
                    player->SetState(start);
                    arena.Step(1);
                    if (arena.IsBallScored() && arena.ball->GetState().pos.y < 0.f) scored = t / 120.f;
                }
                if (scored >= 0.f) { ++goals; times.push_back(scored); }
                }
                std::ranges::sort(times);
                std::printf("%-34s %s  alone: %s at %.2f (nearest y %.0f: x %.0f z %.0f)  with the bot: %d of 12, %.2f to %.2f s\n", sc.id, mirrored ? "mirrored" : "        ",
                    alone >= 0.f ? "GOAL" : "none", alone, cross.y, cross.x, cross.z, goals, times.empty() ? 0.f : times.front(), times.empty() ? 0.f : times.back());
            }
        }
}
