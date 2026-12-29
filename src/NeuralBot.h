#pragma once

#include "Performance.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <string_view>
#include <vector>

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif
#if defined(_M_X64) && defined(_MSC_VER)
#include <immintrin.h>
#include <intrin.h>
#endif

namespace training::neural_bot {

inline constexpr float positionScale = 2300.f;
inline constexpr float angularScale = std::numbers::pi_v<float>;
inline constexpr std::size_t inputDim = 107;
inline constexpr std::size_t actionCount = 126;
inline constexpr std::size_t padCount = 34;
inline constexpr std::array<std::uint32_t, 8> layerWidths{107, 512, 512, 512, 512, 512, 512, 126};

struct Vec3 {
    float x{}, y{}, z{};

    constexpr Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
};

// RLGym common_values.BOOST_LOCATIONS, including its 3310 uu entry at index 27.
// A field adapter should match pads by position (within a few uu), never sort by Y.
inline constexpr std::array<Vec3, padCount> boostLocations{{
    {0, -4240, 70}, {-1792, -4184, 70}, {1792, -4184, 70},
    {-3072, -4096, 73}, {3072, -4096, 73}, {-940, -3308, 70}, {940, -3308, 70},
    {0, -2816, 70}, {-3584, -2484, 70}, {3584, -2484, 70},
    {-1788, -2300, 70}, {1788, -2300, 70}, {-2048, -1036, 70}, {0, -1024, 70}, {2048, -1036, 70},
    {-3584, 0, 73}, {-1024, 0, 70}, {1024, 0, 70}, {3584, 0, 73},
    {-2048, 1036, 70}, {0, 1024, 70}, {2048, 1036, 70}, {-1788, 2300, 70}, {1788, 2300, 70},
    {-3584, 2484, 70}, {3584, 2484, 70}, {0, 2816, 70}, {-940, 3310, 70}, {940, 3308, 70},
    {-3072, 4096, 73}, {3072, 4096, 73}, {-1792, 4184, 70}, {1792, 4184, 70}, {0, 4240, 70},
}};

inline constexpr std::array<std::size_t, padCount> mirrorPads{
    0, 2, 1, 4, 3, 6, 5, 7, 9, 8, 11, 10, 14, 13, 12, 18, 17, 16, 15,
    21, 20, 19, 23, 22, 25, 24, 26, 28, 27, 30, 29, 32, 31, 33,
};

struct Physics {
    Vec3 position, velocity, angularVelocity;
};

struct Car {
    Physics physics;
    Vec3 forward{0, 1, 0}, up{0, 0, 1};
    float boost{}; // Fraction, 0 to 1.
    bool onGround{}, hasFlip{}, isDemoed{};
};

enum class Team { Blue, Orange };

struct Observation {
    Physics ball;
    Car own, opponent;
    std::array<float, padCount> pads{}; // 1 = available. World order as in boostLocations.
    Team team{Team::Blue}; // The controlled car's team.
};

struct Action {
    float throttle{}, steer{}, pitch{}, yaw{}, roll{};
    bool jump{}, boost{}, handbrake{};

    bool operator==(const Action&) const = default;
};

inline constexpr auto immortalActions = [] {
    std::array<Action, actionCount> table{};
    std::size_t count = 0;
    for (float throttle : {-1.f, 0.f, 1.f})
        for (float steer : {-1.f, 0.f, 1.f})
            for (bool boost : {false, true})
                for (bool handbrake : {false, true}) {
                    if (boost && throttle != 1.f) continue;
                    table[count++] = {throttle, steer, 0, steer, 0, false, boost, handbrake};
                }

    for (float pitch : {-1.f, 0.f, 1.f})
        for (float yaw : {-1.f, 0.f, 1.f})
            for (float roll : {-1.f, 0.f, 1.f})
                for (bool jump : {false, true})
                    for (bool boost : {false, true}) {
                        if (pitch == 0 && roll == 0 && !jump) continue;
                        table[count++] = {static_cast<float>(boost), yaw, pitch, yaw, roll, jump, boost, true};
                    }
    return table;
}();

inline Action controllerInput(Action action) {
    // The upstream actor observes the raw action, but the game receives zero yaw on jump.
    if (action.jump) action.yaw = 0;
    return action;
}

inline Action mirrorAction(Action action) {
    action.steer = -action.steer;
    action.yaw = -action.yaw;
    action.roll = -action.roll;
    return action;
}

using Features = std::array<float, inputDim>;
using Logits = std::array<float, actionCount>;

inline Features expandAdvancedObs(const Observation& world, const Action& previous,
                                  bool mirrorX = false) {
    const float team = world.team == Team::Orange ? -1.f : 1.f;
    const float mirror = mirrorX ? -1.f : 1.f;
    Features result{};
    auto out = result.begin();
    const auto polar = [&](Vec3 v, float scale = 1.f) {
        *out++ = v.x * team * mirror / scale;
        *out++ = v.y * team / scale;
        *out++ = v.z / scale;
    };
    const auto axial = [&](Vec3 v) {
        *out++ = v.x * team / angularScale;
        *out++ = v.y * team * mirror / angularScale;
        *out++ = v.z * mirror / angularScale;
    };
    polar(world.ball.position, positionScale);
    polar(world.ball.velocity, positionScale);
    axial(world.ball.angularVelocity);

    const auto action = mirrorX ? mirrorAction(previous) : previous;
    *out++ = action.throttle;
    *out++ = action.steer;
    *out++ = action.pitch;
    *out++ = action.yaw;
    *out++ = action.roll;
    *out++ = static_cast<float>(action.jump);
    *out++ = static_cast<float>(action.boost);
    *out++ = static_cast<float>(action.handbrake);
    for (std::size_t i = 0; i < padCount; ++i) {
        const auto index = mirrorX ? mirrorPads[i] : i;
        *out++ = world.pads[world.team == Team::Orange ? padCount - 1 - index : index];
    }

    const auto addCar = [&](const Car& car) {
        polar(world.ball.position - car.physics.position, positionScale);
        polar(world.ball.velocity - car.physics.velocity, positionScale);
        polar(car.physics.position, positionScale);
        polar(car.forward);
        polar(car.up);
        polar(car.physics.velocity, positionScale);
        axial(car.physics.angularVelocity);
        *out++ = car.boost;
        *out++ = static_cast<float>(car.onGround);
        *out++ = static_cast<float>(car.hasFlip);
        *out++ = static_cast<float>(car.isDemoed);
    };
    addCar(world.own);
    addCar(world.opponent);
    polar(world.opponent.physics.position - world.own.physics.position, positionScale);
    polar(world.opponent.physics.velocity - world.own.physics.velocity, positionScale);
    return result;
}

enum class LoadError { None, Open, Header, Dimensions, Payload, TrailingData, Io };

inline std::string_view describe(LoadError error) {
    switch (error) {
    case LoadError::None: return "Weights loaded";
    case LoadError::Open: return "Could not open Immortal weights";
    case LoadError::Header: return "Invalid or unsupported Immortal weight header";
    case LoadError::Dimensions: return "Incorrect Immortal layer dimensions";
    case LoadError::Payload: return "Truncated or non-finite Immortal weights";
    case LoadError::TrailingData: return "Unexpected data after Immortal weights";
    case LoadError::Io: return "Could not read or allocate Immortal weights";
    }
    return "Unknown Immortal load error";
}

class Model {
public:
    bool ready() const noexcept { return !layers_[0].weights.empty(); }

    LoadError load(const std::filesystem::path& path) noexcept {
        try {
            std::ifstream file(path, std::ios::binary);
            return file ? load(file) : LoadError::Open;
        } catch (...) {
            return LoadError::Io;
        }
    }

    // Reload is transactional. A failed replacement leaves the working model available.
    LoadError load(std::istream& stream) noexcept {
        try {
            return read(stream);
        } catch (...) {
            return LoadError::Io;
        }
    }

    bool infer(const Features& input, Logits& output) const {
        training::perf::Scope profile("NeuralBot.infer");
        if (!ready()) {
            output.fill(0);
            return false;
        }
        // Keep the serialized weights and external tensors in float32. Wider
        // intermediates limit cancellation error across the seven dense layers.
        std::array<double, layerWidths[1]> buffers[2];
        std::ranges::copy(input, buffers[1].begin());
        const double* activations = buffers[1].data();

        for (std::size_t i = 0; i < layers_.size(); ++i) {
            const auto& layer = layers_[i];
            const auto width = layerWidths[i];
            const bool last = i + 1 == layers_.size();
            double* next = buffers[i % 2].data();
            affine(activations, layer.weights.data(), layer.bias.data(), next, width, layerWidths[i + 1]);
            if (last) {
                std::transform(next, next + actionCount, output.begin(),
                               [](double value) { return static_cast<float>(value); });
            } else {
                for (std::size_t row = 0; row < layerWidths[i + 1]; ++row) {
                    if (next[row] < 0.0) next[row] *= static_cast<double>(.01f);
                }
            }
            activations = next;
        }
        return true;
    }

private:
    struct Layer {
        std::vector<float> weights, bias;
    };

    LoadError read(std::istream& stream) {
        static_assert(std::endian::native == std::endian::little);
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        const auto readBytes = [&](auto* data, std::size_t count) {
            return static_cast<bool>(stream.read(reinterpret_cast<char*>(data),
                                                 static_cast<std::streamsize>(count * sizeof(*data))));
        };
        std::array<char, 8> magic{};
        std::array<std::uint32_t, 4> header{};
        if (!readBytes(magic.data(), magic.size()) || std::string_view(magic.data(), magic.size()) != "BTNBOT01"
            || !readBytes(header.data(), header.size())
            || header != std::array<std::uint32_t, 4>{1, layerWidths.front(), layerWidths.back(), 7}) {
            return LoadError::Header;
        }
        decltype(layers_) next;
        for (std::size_t i = 0; i < next.size(); ++i) {
            std::array<std::uint32_t, 2> dims{};
            if (!readBytes(dims.data(), dims.size())
                || dims != std::array{layerWidths[i], layerWidths[i + 1]}) {
                return LoadError::Dimensions;
            }
            next[i].weights.resize(dims[0] * dims[1]);
            next[i].bias.resize(dims[1]);
            for (auto* values : {&next[i].weights, &next[i].bias}) {
                if (!readBytes(values->data(), values->size())
                    || !std::ranges::all_of(*values, [](float value) { return std::isfinite(value); })) {
                    return LoadError::Payload;
                }
            }
        }
        // sgetc distinguishes a clean end even when the caller enables EOF exceptions.
        if (stream.rdbuf()->sgetc() != std::char_traits<char>::eof()) return LoadError::TrailingData;
        layers_.swap(next);
        return LoadError::None;
    }

    static double dot(const double* a, const float* b, std::size_t count) {
        std::size_t i = 0;
        double sum = 0;
#if defined(_M_X64) || defined(__SSE2__)
        __m128d s0 = _mm_setzero_pd(), s1 = s0, s2 = s0, s3 = s0;
        for (; i + 7 < count; i += 8) {
            const __m128 b0 = _mm_loadu_ps(b + i);
            const __m128 b1 = _mm_loadu_ps(b + i + 4);
            s0 = _mm_add_pd(s0, _mm_mul_pd(_mm_loadu_pd(a + i), _mm_cvtps_pd(b0)));
            s1 = _mm_add_pd(s1, _mm_mul_pd(_mm_loadu_pd(a + i + 2), _mm_cvtps_pd(_mm_movehl_ps(b0, b0))));
            s2 = _mm_add_pd(s2, _mm_mul_pd(_mm_loadu_pd(a + i + 4), _mm_cvtps_pd(b1)));
            s3 = _mm_add_pd(s3, _mm_mul_pd(_mm_loadu_pd(a + i + 6), _mm_cvtps_pd(_mm_movehl_ps(b1, b1))));
        }
        const __m128d total = _mm_add_pd(_mm_add_pd(s0, s1), _mm_add_pd(s2, s3));
        sum = _mm_cvtsd_f64(_mm_add_sd(total, _mm_unpackhi_pd(total, total)));
#endif
        for (; i < count; ++i) sum += a[i] * b[i];
        return sum;
    }

#if defined(_M_X64) && defined(_MSC_VER)
    // Explicit AVX/FMA intrinsics are confined to this function. The DLL can keep
    // its baseline x64 build flags and use the SSE2 kernel on older systems.
    static __forceinline double dotAvx(const double* a, const float* b, std::size_t count) {
        std::size_t i = 0;
        __m256d s0 = _mm256_setzero_pd(), s1 = s0, s2 = s0, s3 = s0;
        for (; i + 15 < count; i += 16) {
            s0 = _mm256_fmadd_pd(_mm256_loadu_pd(a + i), _mm256_cvtps_pd(_mm_loadu_ps(b + i)), s0);
            s1 = _mm256_fmadd_pd(_mm256_loadu_pd(a + i + 4), _mm256_cvtps_pd(_mm_loadu_ps(b + i + 4)), s1);
            s2 = _mm256_fmadd_pd(_mm256_loadu_pd(a + i + 8), _mm256_cvtps_pd(_mm_loadu_ps(b + i + 8)), s2);
            s3 = _mm256_fmadd_pd(_mm256_loadu_pd(a + i + 12), _mm256_cvtps_pd(_mm_loadu_ps(b + i + 12)), s3);
        }
        const __m256d total = _mm256_add_pd(_mm256_add_pd(s0, s1), _mm256_add_pd(s2, s3));
        std::array<double, 4> lanes;
        _mm256_storeu_pd(lanes.data(), total);
        double sum = (lanes[0] + lanes[1]) + (lanes[2] + lanes[3]);
        for (; i < count; ++i) sum += a[i] * b[i];
        return sum;
    }

    static __declspec(noinline) void affineAvx(const double* input, const float* weights,
                                              const float* bias, double* output,
                                              std::size_t width, std::size_t rows) {
        for (std::size_t row = 0; row < rows; ++row)
            output[row] = dotAvx(input, weights + row * width, width) + bias[row];
        _mm256_zeroupper();
    }
#endif

    static void affine(const double* input, const float* weights, const float* bias,
                       double* output, std::size_t width, std::size_t rows) {
#if defined(_M_X64) && defined(_MSC_VER)
        static const bool useAvx = [] {
            int registers[4];
            __cpuid(registers, 1);
            constexpr int avxFmaAndOsXsave = (1 << 28) | (1 << 27) | (1 << 12);
            return (registers[2] & avxFmaAndOsXsave) == avxFmaAndOsXsave && (_xgetbv(0) & 6) == 6;
        }();
        if (useAvx) {
            affineAvx(input, weights, bias, output, width, rows);
            return;
        }
#endif
        for (std::size_t row = 0; row < rows; ++row)
            output[row] = dot(input, weights + row * width, width) + bias[row];
    }

    std::array<Layer, layerWidths.size() - 1> layers_;
};

struct RankProfile {
    int tickSkip, openingDelayTicks;
    int topK;
    float temperature;
    float takeoffBallHeight, boostFlightHeight, takeoffDistance;
    float boostReserve, boostSpeedCap;
    float steerSlew, throttleSlew; // Analog units per physics tick.
    bool aerialBoost, aerialRoll, airDodge, wallTakeoff;
    float basicDodgeHeight = 0; // Maximum car height for a straight, low dodge.
    bool unrestricted = false;
};

// Provisional practice targets informed by GROUND_GAME_STUDY.md and
// AERIAL_1V1_2V2_STUDY.md. The duel sample found low-rank dodges, predominantly
// single jumps, and a jump in aerial contact share at Platinum (Gold 8%, Plat
// 23%). The phase data does not measure human input latency or boost reserves.
// Height and distance are in uu, speed is in uu/s.
inline constexpr float unlimited = std::numeric_limits<float>::infinity();
inline constexpr std::array<RankProfile, 8> rankProfiles{{
    {26, 18, 5, .95f,  185,   0,  380, .42f, 1330, .065f, .085f, false, false, false, false, 120}, // Bronze
    {22, 14, 4, .78f,  260,   0,  510, .31f, 1510, .085f, .110f, false, false, false, false, 170}, // Silver
    {18, 10, 4, .57f,  545, 500, 1150, .17f, 1740, .120f, .160f, true,  false, true,  false}, // Gold
    {14,  7, 3, .43f,  740, 680, 1350, .14f, 1900, .170f, .220f, true, true, true, true}, // Platinum
    {11,  5, 3, .29f, unlimited, unlimited, unlimited, .08f, 2090, .260f, .330f, true, true, true, true}, // Diamond
    { 9,  3, 2, .18f, unlimited, unlimited, unlimited, .04f, 2190, .380f, .450f, true, true, true, true}, // Champion
    { 7,  1, 2, .10f, unlimited, unlimited, unlimited, .01f, 2280, .600f, .700f, true, true, true, true}, // Grand Champion
    { 6,  0, 1,   0.f, unlimited, unlimited, unlimited,   0.f, unlimited, 2.f, 2.f, true, true, true, true, 0, true}, // SSL
}};

enum class MirrorMode { Upstream, CanonicalOpening };

class NeuralBot {
public:
    // The caller owns the shared model and must keep it alive for this attempt.
    explicit NeuralBot(const Model& model, int rank = 7, std::uint32_t seed = 0,
                       MirrorMode mirror = MirrorMode::Upstream) : model_(model) {
        reset(rank, seed, mirror);
    }

    void reset(int rank, std::uint32_t seed = 0, MirrorMode mirror = MirrorMode::Upstream) {
        profile_ = rankProfiles[std::clamp(rank, 0, static_cast<int>(rankProfiles.size() - 1))];
        random_ = seed;
        mirrorMode_ = mirror;
        previous_ = target_ = {};
        lastFrame_ = -1;
        nextDecision_ = -1;
        opening_ = true;
        mirrored_ = false;
    }

    Action stepAtFrame(const Observation& world, int frame) {
        return stepAtFrame(frame, [&] { return world; });
    }

    template<class Observe>
    Action stepAtFrame(int frame, Observe&& observe) {
        training::perf::Scope profile("NeuralBot.stepAtFrame");
        // The adapter resets explicitly on attempt change or physics-clock rewind.
        if (frame < 0 || frame <= lastFrame_) return controllerInput(previous_);

        const int elapsed = lastFrame_ < 0 ? 1 : frame - lastFrame_;
        if (lastFrame_ < 0) nextDecision_ = static_cast<std::int64_t>(frame) + profile_.openingDelayTicks;
        lastFrame_ = frame;
        const bool decisionDue = frame >= nextDecision_;
        if (decisionDue) {
            nextDecision_ = static_cast<std::int64_t>(frame) + profile_.tickSkip;
            const auto world = observe();
            if (opening_ && mirrorMode_ == MirrorMode::CanonicalOpening) mirrored_ = openingSide(world);
            opening_ = false;
            target_ = decide(world);
        }

        // A held boost command must respect current wheel contact/boost/height
        // between evaluations as well, for example after a bump or wall exit.
        const bool boost = target_.boost
            && (decisionDue || profile_.unrestricted || boostAllowed(observe().own));

        const auto slew = [elapsed](float from, float to, float perTick) {
            const float distance = perTick * static_cast<float>(elapsed);
            return from + std::clamp(to - from, -distance, distance);
        };
        const float throttle = slew(previous_.throttle, target_.throttle, profile_.throttleSlew);
        const float steer = slew(previous_.steer, target_.steer, profile_.steerSlew);
        previous_ = target_;
        previous_.throttle = throttle;
        previous_.steer = steer;
        previous_.boost = boost;
        return controllerInput(previous_);
    }

private:
    static bool openingSide(const Observation& world) {
        // Hold the initial canonical orientation through the attempt so that later
        // midfield crossings do not swap inputs. Upstream mode retains raw argmax.
        const auto features = expandAdvancedObs(world, {});
        const auto reflected = expandAdvancedObs(world, {}, true);
        return features < reflected;
    }

    static float lengthSquared(Vec3 v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

    bool boostAllowed(const Car& car) const {
        return !car.isDemoed && car.boost > profile_.boostReserve
            && lengthSquared(car.physics.velocity) < profile_.boostSpeedCap * profile_.boostSpeedCap
            && (car.onGround ? (profile_.wallTakeoff || car.up.z > .6f)
                             : (profile_.aerialBoost && car.physics.position.z < profile_.boostFlightHeight));
    }

    Action decide(const Observation& world) {
        if (world.own.isDemoed) {
            previous_ = {};
            return {};
        }
        Logits logits;
        if (!model_.infer(expandAdvancedObs(world, previous_, mirrored_), logits)
            || !std::ranges::all_of(logits, [](float value) { return std::isfinite(value); })) {
            previous_ = {};
            return {};
        }

        const bool ground = world.own.onGround;
        const bool lowTakeoff = world.ball.position.z <= profile_.takeoffBallHeight
            && lengthSquared(world.ball.position - world.own.physics.position)
                <= profile_.takeoffDistance * profile_.takeoffDistance;
        const bool canTakeOff = lowTakeoff && (profile_.wallTakeoff || world.own.up.z > .6f);
        const bool lowDodge = lowTakeoff && world.own.physics.position.z <= profile_.basicDodgeHeight
            && world.own.up.z > .6f;
        const bool canJump = ground ? canTakeOff : (world.own.hasFlip && (profile_.airDodge || lowDodge));
        const bool canBoost = boostAllowed(world.own);

        std::array<std::size_t, actionCount> best;
        std::size_t count = 0;
        const auto limit = profile_.temperature > 0
            ? static_cast<std::size_t>(std::clamp(profile_.topK, 1, static_cast<int>(actionCount))) : 1;
        for (std::size_t i = 0; i < logits.size(); ++i) {
            const auto& action = immortalActions[i];
            const bool basicJump = action.yaw == 0 && (ground ? action.pitch == 0 : action.pitch == -1);
            if (!profile_.unrestricted && ((action.boost && !canBoost)
                || (action.jump && (!canJump || (!profile_.airDodge && !basicJump)))
                || (action.roll != 0 && !profile_.aerialRoll))) continue;

            std::size_t slot = 0;
            while (slot < count && logits[best[slot]] >= logits[i]) ++slot;
            if (slot == limit) continue;
            count = std::min(count + 1, limit);
            for (auto pos = count - 1; pos > slot; --pos) best[pos] = best[pos - 1];
            best[slot] = i;
        }

        std::size_t selected = best[0];
        if (count > 1) {
            std::array<float, actionCount> distribution;
            float total = 0;
            for (std::size_t i = 0; i < count; ++i) {
                total += std::exp((logits[best[i]] - logits[best[0]]) / profile_.temperature);
                distribution[i] = total;
            }
            random_ = 1664525u * random_ + 1013904223u;
            const float sample = static_cast<float>(random_ >> 8) * (1.f / 16777216.f) * total;
            const auto end = distribution.begin() + count;
            const auto slot = std::min<std::size_t>(
                std::upper_bound(distribution.begin(), end, sample) - distribution.begin(), count - 1);
            selected = best[slot];
        }
        const auto action = immortalActions[selected];
        return mirrored_ ? mirrorAction(action) : action;
    }

    const Model& model_;
    RankProfile profile_{};
    std::uint32_t random_{};
    MirrorMode mirrorMode_{};
    int lastFrame_{-1};
    std::int64_t nextDecision_{-1};
    bool opening_{true}, mirrored_{};
    Action previous_{}, target_{};
};

} // namespace training::neural_bot
