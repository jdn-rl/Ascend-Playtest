#include "../src/NeuralBot.h"

#include <iterator>
#include <memory>

using namespace training::neural_bot;

namespace {

Vec3 vec(const float*& p) {
    Vec3 result{p[0], p[1], p[2]};
    p += 3;
    return result;
}

Physics physics(const float*& p) { return {vec(p), vec(p), vec(p)}; }

Car car(const float*& p) {
    Car result{physics(p), vec(p), vec(p), p[0], p[1] != 0, p[2] != 0, p[3] != 0};
    p += 4;
    return result;
}

Observation unpack(const float* p) {
    Observation world;
    world.team = *p++ == 0 ? Team::Blue : Team::Orange;
    world.ball = physics(p);
    world.own = car(p);
    world.opponent = car(p);
    std::copy_n(p, padCount, world.pads.begin());
    return world;
}

std::array<float, 8> pack(Action action) {
    return {action.throttle, action.steer, action.pitch, action.yaw, action.roll,
            static_cast<float>(action.jump), static_cast<float>(action.boost),
            static_cast<float>(action.handbrake)};
}

} // namespace

#ifdef NEURAL_BOT_TEST_BRIDGE

extern "C" {

__declspec(dllexport) Model* make_model(const wchar_t* path) noexcept {
    try {
        auto model = std::make_unique<Model>();
        if (model->load(std::filesystem::path(path)) == LoadError::None) return model.release();
    } catch (...) {}
    return nullptr;
}

__declspec(dllexport) void free_model(Model* model) { delete model; }

__declspec(dllexport) NeuralBot* make_bot(const Model* model, int rank, std::uint32_t seed, int mirror) noexcept {
    try {
        return new NeuralBot(*model, rank, seed, mirror ? MirrorMode::CanonicalOpening : MirrorMode::Upstream);
    } catch (...) {
        return nullptr;
    }
}

__declspec(dllexport) void free_bot(NeuralBot* bot) { delete bot; }

__declspec(dllexport) void bot_step(NeuralBot* bot, int frame, const float* world, float* output) {
    const auto controls = pack(bot->stepAtFrame(frame, [&] { return unpack(world); }));
    std::ranges::copy(controls, output);
}

} // extern "C"

#else

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

template<std::size_t N>
std::array<float, N> readFloats(std::istream& in) {
    std::array<float, N> data;
    check(static_cast<bool>(in.read(reinterpret_cast<char*>(data.data()), sizeof(data))), "Short parity fixture");
    return data;
}

Action action(const std::array<float, 8>& a) {
    return {a[0], a[1], a[2], a[3], a[4], a[5] != 0, a[6] != 0, a[7] != 0};
}

Observation transform(Observation original, bool changeTeam) {
    const auto polar = [changeTeam](Vec3 v) { return Vec3{-v.x, changeTeam ? -v.y : v.y, v.z}; };
    const auto axial = [changeTeam](Vec3 v) { return Vec3{changeTeam ? -v.x : v.x, -v.y, changeTeam ? v.z : -v.z}; };
    const auto body = [&](Physics state) {
        return Physics{polar(state.position), polar(state.velocity), axial(state.angularVelocity)};
    };

    auto world = original;
    world.ball = body(world.ball);
    for (auto* player : {&world.own, &world.opponent}) {
        player->physics = body(player->physics);
        player->forward = polar(player->forward);
        player->up = polar(player->up);
    }
    if (changeTeam) world.team = world.team == Team::Orange ? Team::Blue : Team::Orange;
    for (std::size_t i = 0; i < padCount; ++i) {
        world.pads[i] = original.pads[changeTeam ? padCount - 1 - i : mirrorPads[i]];
    }
    return world;
}

template<std::size_t N>
float error(const std::array<float, N>& a, const std::array<float, N>& b) {
    float max = 0;
    for (std::size_t i = 0; i < N; ++i) {
        check(std::isfinite(a[i]) && std::isfinite(b[i]), "Non-finite parity output");
        max = std::max(max, std::abs(a[i] - b[i]));
    }
    return max;
}

void testLoad(Model& model, const std::filesystem::path& path) {
    Model unloaded;
    Logits output;
    output.fill(1);
    check(!unloaded.infer({}, output) && output == Logits{}, "Unloaded model did not report failure");
    check(unloaded.load(path.parent_path() / "missing-immortal.bin") == LoadError::Open, "Missing file accepted");
    check(model.load(path) == LoadError::None && model.ready(), "Main weight file failed to load");
    std::ifstream file(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    std::istringstream valid(bytes);
    valid.exceptions(std::ios::failbit | std::ios::badbit);
    check(unloaded.load(valid) == LoadError::None && unloaded.ready(), "Valid stream load failed");

    const auto corrupt = [&](std::string payload, LoadError expected) {
        std::istringstream stream(std::move(payload));
        check(model.load(stream) == expected, "Invalid weights were accepted or misclassified");
        check(model.ready(), "Rejected reload discarded the previous model");
    };
    corrupt("", LoadError::Header);
    auto invalid = bytes;
    invalid[8] = 2;
    corrupt(invalid, LoadError::Header);
    invalid = bytes;
    invalid[24] = 0;
    corrupt(invalid, LoadError::Dimensions);
    invalid = bytes;
    invalid.replace(32, 4, "\x00\x00\x80\x7f", 4);
    corrupt(invalid, LoadError::Payload);
    corrupt(bytes.substr(0, bytes.size() - 1), LoadError::Payload);
    corrupt(bytes + "!", LoadError::TrailingData);

    Logits a, b;
    check(model.infer({}, a) && unloaded.infer({}, b) && a == b, "Failed reload changed the logits");
    std::istringstream throwing("");
    throwing.exceptions(std::ios::failbit);
    check(model.load(throwing) == LoadError::Io, "Stream exception escaped the load API");
}

void testGeometryAndActions(std::istream& fixture) {
    for (std::size_t i = 0; i < padCount; ++i) {
        const auto ref = readFloats<3>(fixture);
        const auto pad = boostLocations[i];
        check(ref == std::array{pad.x, pad.y, pad.z}, "Pad differs from checked-out RLGym order");
        const auto mirror = boostLocations[mirrorPads[i]];
        const auto rotated = boostLocations[padCount - 1 - i];
        check(mirrorPads[mirrorPads[i]] == i && mirror.x == -pad.x && std::abs(mirror.y - pad.y) <= 2
              && mirror.z == pad.z, "Pad mirror order is wrong");
        check(rotated.x == -pad.x && std::abs(rotated.y + pad.y) <= 2 && rotated.z == pad.z,
              "Orange pad order is wrong");
    }

    for (const auto& entry : immortalActions) {
        const auto raw = readFloats<8>(fixture);
        check(raw == pack(entry), "Action differs from upstream action parser");
        auto expectedControls = raw;
        if (raw[5] != 0) expectedControls[3] = 0;
        check(pack(controllerInput(entry)) == expectedControls, "Controller mapping differs from bot.py");
        check(std::ranges::find(immortalActions, mirrorAction(entry)) != immortalActions.end(),
              "Mirrored action absent from lookup table");
    }
}

void testRankProfiles(const Model& model, Observation world) {
    world.own.isDemoed = false;
    world.own.boost = 0; // With no boost possible, observation is needed only on decision frames.
    world.opponent.isDemoed = false;
    const auto rotate = transform(world, true);
    const auto reflected = transform(world, false);
    constexpr int start = 100;
    constexpr int ticks = 210;
    constexpr std::uint32_t seed = 9827;

    for (std::size_t rank = 0; rank < rankProfiles.size(); ++rank) {
        const auto r = static_cast<int>(rank);
        const auto& profile = rankProfiles[rank];
        NeuralBot bot(model, r, seed, MirrorMode::CanonicalOpening);
        NeuralBot orange(model, r, seed, MirrorMode::CanonicalOpening);
        NeuralBot mirror(model, r, seed, MirrorMode::CanonicalOpening);
        NeuralBot upstream(model, r, seed);
        std::array<Action, ticks> trace{};
        int samples = 0;
        const auto observe = [&] { ++samples; return world; };
        for (int tick = 0; tick < ticks; ++tick) {
            const auto controls = bot.stepAtFrame(start + tick, observe);
            trace[tick] = controls;
            const auto duplicate = bot.stepAtFrame(start + tick, observe);
            check(duplicate == controls, "Duplicate frame advanced controls");
            check(bot.stepAtFrame(start + tick - 1, observe) == controls, "Stale sample advanced controls");
            check(orange.stepAtFrame(rotate, start + tick) == controls, "Team inversion changed controls");
            check(mirror.stepAtFrame(reflected, start + tick) == mirrorAction(controls),
                  "Canonical opening did not mirror steer, yaw and roll");
            const auto raw = upstream.stepAtFrame(world, start + tick);
            if (tick < profile.openingDelayTicks) check(controls == Action{}, "Opening delay was ignored");
            if (rank == 7 && tick == 0) {
                Logits logits;
                check(model.infer(expandAdvancedObs(world, {}), logits), "No loaded model");
                const auto index = std::ranges::max_element(logits) - logits.begin();
                check(raw == controllerInput(immortalActions[index]), "Default SSL first action differs from argmax");
            }

            if (!profile.aerialBoost && !world.own.onGround) check(!controls.boost, "Restricted aerial boost");
            if (!profile.aerialRoll) check(controls.roll == 0, "Restricted air roll");
            if (!profile.airDodge && controls.jump) {
                if (world.own.onGround) check(controls.pitch == 0, "Basic hop must launch upright");
                else check(world.own.physics.position.z <= profile.basicDodgeHeight && controls.pitch == -1,
                           "Restricted aerial dodge");
            }
            if (tick > 0) {
                check(std::abs(controls.steer - trace[tick - 1].steer) <= profile.steerSlew + 1e-6f,
                      "Steer slew limit exceeded");
                check(std::abs(controls.throttle - trace[tick - 1].throttle) <= profile.throttleSlew + 1e-6f,
                      "Throttle slew limit exceeded");
            }
        }
        check(samples == 1 + (ticks - 1 - profile.openingDelayTicks) / profile.tickSkip,
              "Decision frame cadence or observation deduplication drifted");
        bot.reset(r, seed, MirrorMode::CanonicalOpening);
        for (int tick = 0; tick < ticks; ++tick) {
            check(bot.stepAtFrame(world, start + tick) == trace[tick], "Exact retry changed the seeded trace");
        }
        bot.reset(r, seed);
        int reads = 0;
        const auto observeOnce = [&] { ++reads; return world; };
        bot.stepAtFrame(0, observeOnce);
        const int prior = reads;
        bot.stepAtFrame(500, observeOnce);
        check(reads == prior + 1, "Dropped frames triggered a decision burst");
    }
    auto demoed = world;
    demoed.own.isDemoed = true;
    NeuralBot bot(model);
    bot.stepAtFrame(world, 0);
    check(bot.stepAtFrame(demoed, 6) == Action{}, "Demo decision did not clear controls");
}

void benchmark(const Model& model, Features sample) {
    using training::perf::Clock;
    Logits logits;
    std::vector<double> samples;
    samples.reserve(1200);
    double checksum = 0;
    for (int i = 0; i < 1220; ++i) {
        sample[0] += .00001f;
        const auto start = Clock::now();
        model.infer(sample, logits);
        const auto end = Clock::now();
        if (i >= 20) samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        checksum += logits[0];
    }
    std::cout << "Warm MSVC x64 inference (checksum " << checksum << "):\n";
    training::perf::writeHeader(std::cout);
    training::perf::writeRow(std::cout, "NeuralBot.infer", std::move(samples));
}

} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Usage: NeuralBotTests <immortal-v1.bin> <numpy reference fixture>");
        Model model;
        testLoad(model, std::filesystem::path(argv[1]));
        std::ifstream fixture(argv[2], std::ios::binary);
        std::array<std::uint32_t, 2> counts{};
        check(static_cast<bool>(fixture.read(reinterpret_cast<char*>(counts.data()), sizeof(counts)))
              && counts[0] >= 16 && counts[1] >= 16, "Invalid parity fixture");
        testGeometryAndActions(fixture);

        float maxLogitError = 0;
        float maxObsError = 0;
        Features benchmarkInput{};
        for (std::uint32_t i = 0; i < counts[0] + counts[1]; ++i) {
            Features features;
            if (i < counts[0]) {
                const auto encoded = readFloats<82>(fixture);
                const auto world = unpack(encoded.data());
                const auto previous = action(readFloats<8>(fixture));
                features = expandAdvancedObs(world, previous);
                maxObsError = std::max(maxObsError, error(features, readFloats<inputDim>(fixture)));
                check(expandAdvancedObs(transform(world, true), previous) == features,
                      "Observation team inversion mismatch");
                check(expandAdvancedObs(transform(world, false), mirrorAction(previous))
                      == expandAdvancedObs(world, previous, true), "Observation X mirror mismatch");
                if (i == 0 || i == 2 || i == 3) testRankProfiles(model, world);
                benchmarkInput = features;
            } else {
                features = readFloats<inputDim>(fixture);
            }
            Logits logits;
            check(model.infer(features, logits), "Could not infer");
            maxLogitError = std::max(maxLogitError, error(logits, readFloats<actionCount>(fixture)));
        }
        std::cout << counts[0] << " game states and " << counts[1] << " random observations, max observation error "
                  << maxObsError << ", max logit error " << maxLogitError << '\n';
        check(maxObsError < 1e-6f, "Observation parity tolerance exceeded");
        check(maxLogitError < 1e-4f, "Logit parity tolerance exceeded");
        check(fixture.peek() == std::char_traits<char>::eof(), "Trailing data in parity fixture");
        std::cout << "Model loading, 34 pads, 126 actions, team and lane symmetry, frame deduplication, "
                     "seeded retries and all eight profiles passed.\n";
        benchmark(model, benchmarkInput);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

#endif
