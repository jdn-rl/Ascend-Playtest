#include "CanvasBarrierRows.h"
#include "DailyPlan.h"
#include "FreeplayTraining.h"
#include "MegabyteBot.h"
#include "MegabyteControls.h"
#include "Performance.h"
#include "SaveWriter.h"
#include "../rlbot_harness/GroundGameBot.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#ifdef _WIN32
#include "WinMmControllers.h"
#endif

namespace {
using training::perf::Clock;

template<class Work>
void measure(const char* name, Work work, int samples = 4096)
{
    for (int i = 0; i < 256; ++i) work(i);
    std::vector<double> elapsed;
    elapsed.reserve(samples);
    double checksum = 0;
    for (int i = 0; i < samples; ++i) {
        const auto start = Clock::now();
        checksum += work(i);
        elapsed.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
    }
    training::perf::writeRow(std::cout, name, std::move(elapsed));
    std::cerr << name << " checksum " << checksum << '\n';
}

training::Polygon box(float x, float y, float halfWidth, float halfHeight)
{
    return {{x - halfWidth, y - halfHeight}, {x + halfWidth, y - halfHeight},
            {x + halfWidth, y + halfHeight}, {x - halfWidth, y + halfHeight}};
}

void barrierRows(float width, float height)
{
    const auto outer = box(960, 540, width / 2, height / 2);
    const training::ScreenOcclusion opening{box(960, 540, width / 5, height / 4)};
    struct Mask { std::array<training::ScreenOcclusion, 4> bands; };
    std::array<Mask, 7> masks;
    for (std::size_t i = 0; i < masks.size(); ++i) {
        for (std::size_t band = 0; band < masks[i].bands.size(); ++band) {
            masks[i].bands[band] = training::ScreenOcclusion{
                box(960 - width / 4 + 12 * i, 540 + height / 4, width / 8 - band, height / 8 - band)};
        }
    }
    measure(height > 500 ? "CanvasBarrierRows.close" : "CanvasBarrierRows.far", [&](int) {
        double sum = 0;
        training::canvasBarrierRows(outer, opening, masks, {1920, 1080},
            [&](int, float, float span, int opacity) { sum += span * opacity; });
        return sum;
    });
}
void heatmap()
{
    using Points = std::vector<training::GoalHitPoint>;
    const Points points(320, {0.23f, 0.72f, true, 0, 1, 2});
    const auto snapshot = std::make_shared<const Points>(points);
    Points view;
    std::shared_ptr<const Points> sharedView;
    measure("Heatmap.publish.copy", [&](int) {
        view = points;
        return view.back().z;
    });
    measure("Heatmap.publish.snapshot", [&](int) {
        sharedView = snapshot;
        return sharedView->back().z;
    });

    const auto folder = std::filesystem::temp_directory_path() /
        ("BetterTraining-bench-" + std::to_string(Clock::now().time_since_epoch().count()));
    if (!std::filesystem::create_directory(folder)) throw std::runtime_error("Benchmark folder already exists");
    const auto path = folder / "heatmap.txt";
    const auto stage = folder / "heatmap.tmp";
    const auto serialize = [](std::ostream& file, const Points& hits) {
        for (const auto& pt : hits) {
            file << pt.x << ' ' << pt.z << ' ' << pt.scored << ' ' << pt.exercise << ' ' << pt.tier << ' ' << pt.barrier << '\n';
        }
    };
    measure("SaveHeatmap.synchronous", [&](int) {
        std::ofstream out(stage);
        serialize(out, points);
        out.close();
        if (!out) throw std::runtime_error("Benchmark write failed");
        std::filesystem::rename(stage, path);
        return 1;
    }, 512);
    training::SaveWriter writer;
    measure("SaveHeatmap.enqueue", [&](int i) {
        auto copy = std::make_shared<const Points>(points);
        writer.enqueue(training::SaveFile::heatmap, path, [&, copy, i](std::ostream& out) {
            serialize(out, *copy);
            out << i << '\n';
        });
        return 1;
    }, 512);
    writer.flushAndStop();
    if (writer.takeFailures()) throw std::runtime_error("Benchmark worker write failed");
    std::ifstream saved(path);
    std::string row;
    for (const auto& point : points) std::getline(saved, row);
    if (!std::getline(saved, row) || row != "511")
        throw std::runtime_error("Benchmark worker failed to flush the latest snapshot");
    saved.close();
    std::filesystem::remove(path);
    std::filesystem::remove(folder);
}

void neuralPolicies(const std::filesystem::path& assets)
{
    const auto directory = assets / "bots";
    if (!std::filesystem::is_directory(directory)) return;
    training::neural_bot::Observation obs{};
    obs.team = training::neural_bot::Team::Orange;
    obs.own.onGround = obs.own.hasFlip = true;

    training::neural_bot::Model immortal;
    if (immortal.load(directory / "immortal-v1.bin") == training::neural_bot::LoadError::None) {
        training::neural_bot::NeuralBot policy(immortal, 7);
        int frame = 0;
        measure("Offense.immortalPhysicsFrames", [&](int i) {
            obs.ball.position.y = static_cast<float>(i % 100 * 12);
            const auto action = policy.stepAtFrame(obs, frame++);
            return action.steer + action.throttle + action.boost;
        }, 512);
    }

    training::megabyte::Model megabyte;
    if (megabyte.load(directory / "megabyte.bin")) {
        training::megabyte::Controls controls;
        int frame = 0;
        measure("Offense.megabytePhysicsFrames", [&](int i) {
            obs.ball.position.y = static_cast<float>(i % 100 * 12);
            const auto action = controls.stepAtFrame(frame++, [&](const auto& applied, unsigned slot) {
                return megabyte.decide(obs, {}, applied, slot);
            });
            return action.steer + action.throttle + action.boost;
        }, 512);
    }
}

#ifdef _WIN32
void winMm()
{
    const auto scan = [](DWORD flags) {
        int connected = 0;
        const auto count = joyGetNumDevs();
        for (UINT id = 0; id < count; ++id) {
            JOYINFOEX state{};
            state.dwSize = sizeof(state);
            state.dwFlags = flags;
            if (joyGetPosEx(id, &state) != JOYERR_NOERROR) continue;
            ++connected;
            if (flags != JOY_RETURNPOV) {
                JOYCAPSW caps{};
                joyGetDevCapsW(id, &caps, sizeof(caps));
            }
        }
        return connected;
    };
    measure("WinMM.threeScans", [&](int) {
        return scan(JOY_RETURNX | JOY_RETURNY | JOY_RETURNR | JOY_RETURNBUTTONS)
            + scan(JOY_RETURNPOV) + scan(JOY_RETURNPOV);
    });
    training::WinMmControllers controllers;
    measure("WinMM.cachedSharedSample", [&](int) {
        // 120 Hz virtual clock gives this benchmark the same discovery cadence
        // regardless of how quickly the host machine executes it.
        static auto now = Clock::time_point{};
        now += std::chrono::microseconds(8333);
        int connected = 0;
        controllers.poll(true, now, [&](const JOYINFOEX&, const JOYCAPSW*) { ++connected; });
        return connected;
    });
}
#endif

}

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "Usage: performance_bench <assets directory>\n";
        return 2;
    }
    const std::filesystem::path assets(argv[1]);
    std::ifstream striker(assets / "AscendTraining-packs-066.txt");
    std::ifstream doubles(assets / "DoubleTapShots.txt");
    std::ifstream aerials(assets / "AerialShots.txt");
    const auto goals = training::loadPackCatalog(striker);
    const auto rebounds = training::loadPackCatalog(doubles, false, true);
    const auto air = training::loadPackCatalog(aerials, true, true);
    if (!goals || !rebounds || !air) throw std::runtime_error("Cannot read benchmark catalogs");

    training::perf::writeHeader(std::cout);
    const auto shotSetup = [](const char* label, training::Exercise exercise, const auto& catalog) {
        measure(label, [&](int i) {
            const auto& shots = catalog->at(1 + i % 2);
            const auto index = static_cast<std::size_t>(i) % shots.size();
            const training::ShotSetup setup{index, true};
            auto shot = training::mirrorShot(training::applyScreenedVariation(exercise, 1 + i % 2, setup, shots[index]));
            return shot.ball.z + training::realisticStartBoost(exercise, shot, 1 + i % 2, index);
        });
    };
    shotSetup("ShotSetup.shootingAccuracy", training::Exercise::striker, goals);
    shotSetup("ShotSetup.doubleTaps", training::Exercise::doubleTaps, rebounds);
    shotSetup("ShotSetup.aerial", training::Exercise::aerialShots, air);

    const auto opening = training::targetOpening(training::Difficulty::medium, 0, true, 1);
    const auto keeper = training::keeperBlockerPolygon(training::Difficulty::hard, .6f);
    const auto panel = training::backboardPanelBounds(training::Difficulty::medium, 1, 2.f);
    constexpr training::Position incoming{0, 1800, 0};
    measure("GoalBarrier.staticMidfield", [&](int i) {
        const float x = static_cast<float>(i % 100);
        return training::blockerRebound({x, 2000, 110}, {x, 2015, 110}, incoming,
                                        training::standardRadius, opening).has_value();
    });
    measure("GoalBarrier.staticCrossing", [&](int i) {
        const float x = static_cast<float>(i % 1400 - 700);
        return training::blockerRebound({x, 5000, 110}, {x, 5150, 110}, incoming,
                                        training::standardRadius, opening).has_value();
    });
    measure("GoalBarrier.keeperMidfield", [&](int) {
        return training::keeperRebound({0, 2000, 150}, {0, 2015, 150}, incoming,
                                       training::standardRadius, keeper).has_value();
    });
    measure("GoalBarrier.backboardLowBall", [&](int) {
        return training::backboardPanelRebound({0, 5000, 150}, {0, 5150, 150}, incoming,
                                               training::standardRadius, panel, 5120.f).has_value();
    });
    for (const auto mode : {training::MovingBarrierMode::off, training::MovingBarrierMode::realisticKeeper}) {
        training::freeplay::Session session({training::freeplay::Mode::unlimited, 5, training::Difficulty::hard, mode},
                                            {{{0, 5120}, {0, -5120}}}, 17);
        measure(mode == training::MovingBarrierMode::off ? "Freeplay.staticMidfield" : "Freeplay.keepersMidfield",
            [&](int i) {
                return session.sampleBall({0, static_cast<float>(i % 1200), 240}, incoming,
                                          training::standardRadius, 1.f / 120).has_value();
            });
    }
    measure("BuildDailyPlan", [&](int i) {
        const auto plan = training::buildDailyPlan(20261201 + i % 30, i % 3, i % 2 == 0,
                                                   goals, rebounds, air, 2, 5);
        double sum = 0;
        for (const auto& slot : plan) sum += slot.kind + slot.index + slot.mirrored;
        return sum;
    });

    ground_game::Defender bot;
    ground_game::Observation replay{};
    replay.car = {100, 2500, 17};
    replay.carVelocity = {20, -1200, 0};
    replay.attacker = {650, 100, 17};
    replay.attackerVelocity = {200, 750, 0};
    replay.ballVelocity = {0, 350, 0};
    replay.forward = {0, -1, 0};
    replay.up = {0, 0, 1};
    replay.boost = 30;
    measure("GroundGameBot.stepAtFrame", [&](int i) {
        replay.ball = {800.f - i % 300, 800.f + i % 700, 93};
        const auto input = bot.stepAtFrame(replay, i / 2);
        return input.steer + input.throttle + input.boost;
    });

    ground_game::Defender baseline, lazy;
    int eagerReads = 0, lazyReads = 0;
    for (const int frame : {40, 40, 40, 41, 41, 44, 30, 30, 32}) {
        ++eagerReads;
        const auto expected = baseline.stepAtFrame(replay, frame);
        const auto actual = lazy.stepAtFrame(frame, [&] {
            ++lazyReads;
            return replay;
        });
        if (expected.steer != actual.steer || expected.throttle != actual.throttle ||
            expected.boost != actual.boost || expected.handbrake != actual.handbrake || expected.mode != actual.mode)
            throw std::runtime_error("Lazy observation changed defender input");
    }
    baseline.reset(4);
    lazy.reset(4);
    const auto expected = baseline.stepAtFrame(replay, 32);
    ++eagerReads;
    const auto actual = lazy.stepAtFrame(32, [&] {
        ++lazyReads;
        return replay;
    });
    if (expected.mode != actual.mode || expected.steer != actual.steer || lazyReads != 6)
        throw std::runtime_error("Retry did not invalidate the defender frame");
    std::cerr << "GroundGameBot observation builds " << eagerReads << " -> " << lazyReads << '\n';
    neuralPolicies(assets);
    heatmap();
#ifdef _WIN32
    winMm();
#endif
    barrierRows(480, 175);
    barrierRows(1880, 970);
}
