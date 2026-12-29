// The SSL bot's files load and drive a car. Run with the folder that holds them.

#include "QuestionBot.h"

#include <iostream>

namespace qm = training::question_mark;
using training::neural_bot::Action;

int main(int argc, char** argv)
{
    int failures = 0;
    const auto check = [&](bool passed, const char* what) {
        if (!passed) { std::cout << "failed: " << what << '\n'; ++failures; }
    };
    qm::Runtime runtime;
    check(!runtime.load("no such folder") && !runtime.ready(), "A missing folder is refused.");
    if (argc < 2 || !runtime.load(argv[1])) {
        std::cout << "failed: the policy files load (no onnxruntime.dll? run tools/Get-OnnxRuntime.ps1)\n";
        return 1;
    }
    // A 1v1 kickoff from the corners.
    qm::Frame frame;
    frame.ball.position = {0.f, 0.f, 93.15f};
    frame.players.resize(2);
    for (int i = 0; i < 2; ++i) {
        auto& car = frame.players[i];
        const float side = i ? -1.f : 1.f;
        car.team = i;
        car.physics.position = {-2048.f * side, -2560.f * side, 17.f};
        car.forward = {0.707f * side, 0.707f * side, 0.f};
        car.boost = 33.3f;
    }
    frame.padActive.fill(true);
    frame.kickoff = true;
    frame.timeRemaining = 300.f;
    qm::Pilot pilot;
    const int own[]{0};
    Action out[1];
    int pressed = 0;
    bool ran = true;
    for (int tick = 0; tick < 48; ++tick) {
        ran = ran && pilot.tick(runtime, 100 + tick, frame, own, out);
        pressed += out[0].throttle > 0.f || out[0].boost;
    }
    check(ran, "It runs tick after tick.");
    check(pressed > 24, "It sets off at kickoff.");
    pilot.reset();
    check(pilot.tick(runtime, 900, frame, own, out), "It runs again after a reset.");
    frame.players.resize(9);
    check(!pilot.tick(runtime, 901, frame, own, out), "More cars than it can see are refused.");
    if (!failures) std::cout << "question bot tests passed\n";
    return failures ? 1 : 0;
}
