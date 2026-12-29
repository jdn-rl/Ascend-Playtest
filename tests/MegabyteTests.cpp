#include "../src/MegabyteBot.h"
#include "MegabyteLogits.h"

#include <iostream>

namespace mega = training::megabyte;
int main(int argc, char** argv) {
    mega::Model model;
    if (argc != 2 || !model.load(argv[1])) return 1;
    float worst = 0;
    for (int k = 0; k < 8; ++k) {
        mega::Features features;
        for (int i = 0; i < 233; ++i) features[i] = ((i*37+k*17)%113-56)/64.f;
        mega::Logits logits;
        if (!model.infer(features, logits)) return 2;
        for (unsigned i = 0; i < logits.size(); ++i) {
            float delta = std::abs(logits[i] - expectedLogits[k][i]);
            if (!(delta < .001f)) return 3;
            worst = std::max(worst, delta);
        }
    }
    auto start = std::chrono::steady_clock::now();
    mega::Observation obs{};
    obs.own.onGround = obs.own.hasFlip = true;
    unsigned jumps = 0;
    for (unsigned i = 0; i < 180; ++i) {
        obs.ball.position.y = float(i*11);
        jumps += model.decide(obs, {}, {}, i%3).jump;
    }
    auto elapsed = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start);
    std::cout << "720 logits, max error " << worst << ", mean " << elapsed.count()/180
              << " ms/decision, " << jumps << " jumps\n";
}
