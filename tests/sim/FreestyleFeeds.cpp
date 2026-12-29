// Plays every Freestyle setup in RocketSim with nobody touching the ball, to see what the player gets.
// Usage: freestyle_feeds <arena.cmf>. Not part of ctest.

#include "SimArena.h"
#include "../../src/FreestyleSetups.h"

#include <algorithm>

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    sim::initialize(argv[1]);
    sim::Field field;
    for (std::size_t i = 0; i < ascend::freestyle::setupCount; ++i) {
        const auto& pick = ascend::freestyle::setupPicks[i];
        const auto shot = ascend::freestyle::setupShot(i);
        RocketSim::BallState ball;
        ball.pos = {shot.ball.x, shot.ball.y, std::max(shot.ball.z, 93.f)};
        ball.vel = {shot.velocity.x, shot.velocity.y, shot.velocity.z};
        field.arena->ball->SetState(ball);
        float down = 0.f, longest = 0.f, wallAt = -1.f, wallTop = 0.f, passes = 1e9f, passAt = 0.f;
        std::string heights;
        for (int tick = 0; tick < 720; ++tick) {
            field.arena->Step(1);
            const auto s = field.arena->ball->GetState();
            down = s.pos.z < 103.f ? down + 1.f / 120.f : 0.f;
            longest = std::max(longest, down);
            if (std::abs(s.pos.x) > 3950.f) { if (wallAt < 0.f) wallAt = tick / 120.f; wallTop = std::max(wallTop, s.pos.z); }
            const float gap = std::hypot(s.pos.x - shot.car.x, s.pos.y - shot.car.y);
            if (gap < passes) { passes = gap; passAt = tick / 120.f; }
            if (tick % 60 == 59) heights += " " + std::to_string(static_cast<int>(s.pos.x)) + "," + std::to_string(static_cast<int>(s.pos.y)) + "," + std::to_string(static_cast<int>(s.pos.z));
        }
        std::printf("%-17s feed %4.0f  floor %.1fs  wall at %4.1fs to %4.0f  nearest %4.0f at %.1fs |%s\n", pick.id,
            std::hypot(shot.velocity.x, shot.velocity.y, shot.velocity.z), longest, wallAt, wallTop, passes, passAt, heights.c_str());
    }
}
