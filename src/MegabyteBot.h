#pragma once

#include "NeuralBot.h"

namespace training::megabyte {
using neural_bot::Action;
using neural_bot::Observation;
using neural_bot::Car;
using neural_bot::Vec3;
using Features = std::array<float, 233>;
using Logits = std::array<float, 90>;

struct Extras {
    std::array<float, 34> padTimers{}; // Seconds remaining, canonical world order.
    bool ownHasJumped{}, opponentHasJumped{};
};

struct SeenCar {
    Car car;
    bool hasJumped{};
};

// Two teammate places, then three opponent places. Empty ones are null.
using Others = std::array<const SeenCar*, 5>;

inline Features observe(const Observation& world, const Extras& extras, Action previous, const Others& others) {
    Features result{};
    auto out = result.begin();
    const bool orange = world.team == neural_bot::Team::Orange;
    const float sign = orange ? -1.f : 1.f;
    const auto append = [&](Vec3 v, float scale, bool absolute) {
        float xy = absolute ? sign : 1.f;
        *out++ = v.x * xy * scale;
        *out++ = v.y * xy * scale;
        *out++ = v.z * scale;
    };

    constexpr float position = 1.f / 5000.f, velocity = 1.f / 2300.f, angular = 1.f / 3.f;
    append(world.ball.position, position, true);
    append(world.ball.velocity, velocity, true);
    append(world.ball.angularVelocity, angular, true);
    for (float axis : {previous.throttle, previous.steer, previous.pitch, previous.yaw, previous.roll,
                       float(previous.jump), float(previous.boost), float(previous.handbrake)})
        *out++ = axis;

    for (unsigned i = 0; i < 34; ++i) {
        unsigned pad = orange ? 33 - i : i;
        unsigned timer = 33 - pad; // ByteObs intentionally indexes the timer in the opposite orientation.
        float duration = neural_bot::boostLocations[timer].z > 72.f ? 10.f : 4.f;
        float seconds = extras.padTimers[timer];
        if (!(seconds > 0 && seconds <= duration + .05f)) seconds = duration;
        if (world.pads[timer] > 0) seconds = 0.f;
        *out++ = world.pads[pad] > 0 ? 1.f : 1.f / (1.f + seconds);
    }
    const auto present = [&](unsigned first, unsigned end) {
        return static_cast<float>(std::count_if(others.begin() + first, others.begin() + end, [](auto* c) { return c != nullptr; }));
    };
    *out++ = present(0, 2) / 2.f;
    *out++ = present(2, 5) / 3.f;

    auto addCar = [&](const Car& c, bool jumped) {
        const auto f = c.forward, u = c.up;
        const Vec3 right{u.y*f.z-u.z*f.y, u.z*f.x-u.x*f.z, u.x*f.y-u.y*f.x};
        auto local = [&](Vec3 v) {
            auto dot = [&](Vec3 axis) { return axis.x*v.x + axis.y*v.y + axis.z*v.z; };
            return Vec3{dot(f), dot(right), dot(u)};
        };
        append(c.physics.position, position, true);
        append(f, 1.f, true);
        append(u, 1.f, true);
        append(c.physics.velocity, velocity, true);
        append(c.physics.angularVelocity, angular, true);
        // Team rotation cancels when projecting both vectors onto the rotated local basis.
        append(local(c.physics.angularVelocity), angular, false);
        append(local(world.ball.position - c.physics.position), position, false);
        append(local(world.ball.velocity - c.physics.velocity), velocity, false);
        for (float value : {c.boost, float(c.onGround), float(c.hasFlip), float(c.isDemoed), float(jumped), 1.f})
            *out++ = value;
    };
    addCar(world.own, extras.ownHasJumped);
    for (const auto* other : others) {
        if (other) addCar(other->car, other->hasJumped);
        else out += 30;
    }
    return result;
}

inline Features observe(const Observation& world, const Extras& extras, Action previous, unsigned opponentSlot) {
    const SeenCar opponent{world.opponent, extras.opponentHasJumped};
    Others others{};
    others[2 + opponentSlot % 3] = &opponent;
    return observe(world, extras, previous, others);
}

inline constexpr auto actions = [] {
    std::array<Action, 90> result{};
    unsigned n = 0;
    for (float t : {-1.f,0.f,1.f})
        for (float s : {-1.f,0.f,1.f})
            for (bool b : {false,true})
                for (bool h : {false,true})
                    if (!b || t == 1) result[n++] = {t,s,0,s,0,false,b,h};
    for (float p : {-1.f,0.f,1.f})
        for (float y : {-1.f,0.f,1.f})
            for (float r : {-1.f,0.f,1.f})
                for (bool j : {false,true})
                    for (bool b : {false,true}) {
                        if ((j && y != 0) || (!j && p == 0 && r == 0)) continue;
                        result[n++] = {float(b),y,p,y,r,j,b,j && (p != 0 || r != 0)};
                    }
    return result;
}();

inline bool allowed(unsigned index, const Car& car) {
    const auto a = actions[index];
    if (a.jump) {
        const bool turtled = !car.isDemoed && !car.onGround && car.up.z < -.9f &&
                             car.physics.position.z >= 0 && car.physics.position.z < 60 &&
                             std::abs(car.physics.velocity.z) < 50;
        // Upstream enables jump actions after boost masking, including boosted jumps on empty.
        return car.hasFlip || turtled;
    }
    if (a.boost && car.boost <= 0) return false;
    constexpr unsigned groundActions = 24;
    if (car.onGround) return index < groundActions;
    return index > groundActions || (index < groundActions && a.throttle == float(a.boost) &&
                                     (a.yaw != 0) == a.handbrake);
}

class Model {
    static constexpr std::array<int,8> widths{233,1024,1024,1024,1024,512,512,90};
    struct Layer { std::vector<float> weights, bias, scale, offset; };
    std::array<Layer,7> layers_;

    static float dot(const float* a, const float* b, int n) {
        int i = 0;
        float sum = 0;
#if defined(_M_X64) || defined(__SSE2__)
        __m128 first = _mm_setzero_ps(), second = first;
        for (; i + 8 <= n; i += 8) {
            first = _mm_add_ps(first, _mm_mul_ps(_mm_loadu_ps(a+i), _mm_loadu_ps(b+i)));
            second = _mm_add_ps(second, _mm_mul_ps(_mm_loadu_ps(a+i+4), _mm_loadu_ps(b+i+4)));
        }
        float lanes[4];
        _mm_storeu_ps(lanes, _mm_add_ps(first, second));
        sum = (lanes[0] + lanes[2]) + (lanes[1] + lanes[3]);
#endif
        for (; i < n; ++i) sum += a[i] * b[i];
        return sum;
    }

public:
    bool ready() const { return !layers_[0].weights.empty(); }

    bool load(const std::filesystem::path& path) noexcept {
        static_assert(std::endian::native == std::endian::little);
        try {
            std::ifstream file(path, std::ios::binary);
            char magic[8];
            if (!file.read(magic,8) || std::string_view(magic,8) != "ASMEGA01") return false;
            decltype(layers_) next;
            auto read = [&](std::vector<float>& dest, int count) {
                dest.resize(count);
                return file.read(reinterpret_cast<char*>(dest.data()), count * sizeof(float)) &&
                       std::ranges::all_of(dest, [](float f) { return std::isfinite(f); });
            };
            for (unsigned i = 0; i < next.size(); ++i) {
                auto& l = next[i];
                int n = widths[i+1];
                if (!read(l.weights,n*widths[i]) || !read(l.bias,n)) return false;
                if (i+1 < next.size() && (!read(l.scale,n) || !read(l.offset,n))) return false;
            }
            if (file.peek() != std::char_traits<char>::eof() || file.bad()) return false;
            layers_.swap(next);
            return true;
        } catch (...) { return false; }
    }

    bool infer(const Features& features, Logits& logits) const {
        if (!ready()) return false;
        std::array<float,1024> buffers[2];
        const float* input = features.data();
        for (unsigned i = 0; i < layers_.size(); ++i) {
            const auto& l = layers_[i];
            int n = widths[i+1], width = widths[i];
            auto* output = buffers[i%2].data();
            for (int row = 0; row < n; ++row)
                output[row] = dot(input,l.weights.data()+row*width,width) + l.bias[row];
            if (i + 1 == layers_.size()) {
                std::copy_n(output, n, logits.begin());
                break;
            }
            double mean = std::accumulate(output, output+n, 0.) / n;
            double variance = 0;
            for (int row = 0; row < n; ++row) {
                double delta = output[row] - mean;
                variance += delta * delta;
            }
            float inv = static_cast<float>(1. / std::sqrt(variance/n + 1e-5));
            for (int row = 0; row < n; ++row) {
                float centered = output[row] - static_cast<float>(mean);
                output[row] = std::max(0.f, centered * inv * l.scale[row] + l.offset[row]);
            }
            input = output;
        }
        return true;
    }

    Action decide(const Observation& world, const Extras& extras, const Action& applied, unsigned opponentSlot) const {
        Logits logits;
        if (!infer(observe(world, extras, applied, opponentSlot), logits)) return {};
        float best = -std::numeric_limits<float>::infinity();
        Action selected{};
        for (unsigned i = 0; i < actions.size(); ++i) {
            if (allowed(i,world.own) && logits[i] > best) {
                best = logits[i];
                selected = actions[i];
            }
        }
        return selected;
    }
};
} // namespace training::megabyte
