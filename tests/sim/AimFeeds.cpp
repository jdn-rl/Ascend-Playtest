// Offline reachability check. Build as for FreestyleFeeds.cpp, run aim_feeds <arena.cmf>.
// Check a boosted ground approach and timed single jumps. Record pace and height on first-touch trajectories.
#include "SimArena.h"
#include "../../src/AimTrainer.h"

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    sim::initialize(argv[1]);
    std::mt19937 rng(88);
    int failures = 0;
    sim::Field field;
    auto* car = field.arena->AddCar(RocketSim::Team::BLUE);
    for (int wall : {0, 1}) for (int level : {0, 1, 2}) for (int feed : {training::aim::still, training::aim::mixed}) {
        training::aim::Options options;
        options.surface = wall;
        options.level = level;
        options.feed = feed;
        int touched = 0, hits = 0, fast = 0, lifted = 0, highFinish = 0;
        float latest = 0.f;
        for (int i = 0; i < 100; ++i) {
            training::aim::Attempt setup;
            setup.place(options, {}, i % 21, -1, 0, -5120, rng);
            const auto& shot = setup.shot;
            bool contact = false, target = false;
            float pace = 0.f, height = 0.f, surfaceHeight = 0.f;
            training::Position gap{};
            for (float jumpLead : {-1.f, .12f, .21f, .31f, .4f}) {
                auto a = setup;
                const float yaw = shot.yaw * (6.28318530718f / 65536.f);
                RocketSim::CarState c;
                c.pos = {shot.car.x, shot.car.y, shot.car.z};
                c.rotMat = RocketSim::Angle{yaw, 0.f, 0.f}.ToRotMat();
                c.isOnGround = true;
                c.boost = 100;
                car->SetState(c);
                car->controls = {};
                RocketSim::BallState ball;
                ball.pos = {shot.ball.x, shot.ball.y, shot.ball.z};
                field.arena->ball->SetState(ball);
                field.arena->Step(2);
                c = car->GetState();
                c.vel = {shot.carSpeed * std::cos(yaw), shot.carSpeed * std::sin(yaw), 0.f};
                car->SetState(c);
                car->controls.throttle = 1;
                car->controls.boost = true;
                ball.vel = {shot.velocity.x, shot.velocity.y, shot.velocity.z};
                field.arena->ball->SetState(ball);
                for (int tick = 0; tick < 720 && !a.complete; ++tick) {
                    const float seconds = tick / 120.f;
                    const float intoJump = seconds - (a.pickupTime - jumpLead);
                    car->controls.jump = jumpLead > 0.f && intoJump >= 0.f && intoJump < .125f;
                    field.arena->Step(1);
                    const auto b = field.arena->ball->GetState();
                    if (jumpLead < 0.f && std::abs(seconds - a.pickupTime) < .0042f) {
                        const auto p = car->GetState().pos;
                        gap = training::aim::local({b.pos.x - p.x, b.pos.y - p.y, b.pos.z - p.z}, a.direction);
                    }
                    const bool hit = car->GetState().ballHitInfo.isValid;
                    if (hit) {
                        if (!a.touched) latest = std::max(latest, seconds);
                        const auto outgoing = training::aim::local({b.vel.x, b.vel.y, b.vel.z}, a.direction);
                        if (outgoing.y > 200.f) {
                            pace = std::max(pace, std::hypot(b.vel.x, b.vel.y, b.vel.z) * .036f);
                            height = std::max(height, b.pos.z);
                            if (training::aim::local({b.pos.x, b.pos.y, b.pos.z}, a.direction).y >= a.plane - 150.f)
                                surfaceHeight = std::max(surfaceHeight, b.pos.z);
                        }
                    }
                    a.step(options, {b.pos.x, b.pos.y, b.pos.z}, {b.vel.x, b.vel.y, b.vel.z},
                           1.f / 120.f, hit, b.pos.z < 96.f && b.vel.z > 0.f);
                }
                contact |= a.touched;
                target |= a.hit;
                if (contact && (wall ? surfaceHeight >= 750.f : pace >= 80.f && height >= 290.f)) break;
            }
            touched += contact;
            hits += target;
            fast += pace >= 80.f;
            lifted += height >= 290.f;
            highFinish += surfaceHeight >= 750.f;
            if (!contact) {
                ++failures;
                std::printf("Missed pickup %d, type %d: car %.0f %.0f ball %.0f %.0f %.0f, arrival %.2f, gap %.0f %.0f %.0f\n",
                            i, static_cast<int>(setup.feed), shot.car.x, shot.car.y,
                            shot.ball.x, shot.ball.y, shot.ball.z, setup.pickupTime, gap.x, gap.y, gap.z);
            }
        }
        std::printf("%s %s %s: %d/100 contacts, %d at 80 km/h, %d raised above 2.9 m, %d arriving above 7.5 m, %d target hits, latest contact %.2fs\n",
                    training::aim::surfaces[wall], training::aim::distances[level], training::aim::feeds[feed == training::aim::mixed],
                    touched, fast, lifted, highFinish, hits, latest);
    }
    return failures ? 1 : 0;
}
