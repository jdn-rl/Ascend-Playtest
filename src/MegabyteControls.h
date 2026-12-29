#pragma once

#include "NeuralBot.h"

namespace training::megabyte {

// Megabyte was trained with eight physics ticks per decision and a seven-tick
// input delay. Feed back the controls the car is applying at observation time.
class Controls {
public:
    void reset(std::uint32_t seed) {
        *this = Controls{};
        random_ = seed;
    }

    template<class Decide>
    neural_bot::Action stepAtFrame(int frame, Decide&& decide) {
        if (frame <= lastFrame_) return applied_;
        lastFrame_ = frame;
        if (applyAt_ >= 0 && frame >= applyAt_) {
            applied_ = pending_;
            applyAt_ = -1;
        }
        if (frame >= decideAt_) {
            random_ = 1664525u * random_ + 1013904223u;
            const auto slot = static_cast<unsigned>((static_cast<std::uint64_t>(random_) * 3u) >> 32);
            pending_ = decide(applied_, slot);
            applyAt_ = static_cast<std::int64_t>(frame) + 7;
            decideAt_ = static_cast<std::int64_t>(frame) + 8;
        }
        return applied_;
    }

private:
    std::int64_t applyAt_{-1}, decideAt_{-1};
    int lastFrame_{-1};
    std::uint32_t random_{};
    neural_bot::Action pending_{}, applied_{};
};

} // namespace training::megabyte
