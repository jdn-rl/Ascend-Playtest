#pragma once
#include "Training.h"
#include <iomanip>
#include <cmath>
#include <ostream>

namespace training::benchmark {
inline constexpr int glyph = 12;
inline constexpr int warmupTarget = 8;

struct Block {
    int category = 0, tier = 0, minutes = 2;
    std::vector<PackShot> shots;
};
struct Score {
    int goals = 0, attempts = 0;
    int percent() const { return attempts ? int(std::lround(100. * goals / attempts)) : 0; }
};
struct Result {
    long long time = 0;
    std::vector<Score> blocks;
    Score total() const {
        Score sum;
        for (auto score : blocks) {
            sum.goals += score.goals;
            sum.attempts += score.attempts;
        }
        return sum;
    }
};
struct Test {
    unsigned id = 0;
    std::string name;
    std::vector<Block> blocks;
    std::vector<Result> history;
};
using Library = std::vector<Test>;

inline bool qualifies(int category, bool touched, bool airborne, bool followUp) {
    if (!touched) return false;
    if (category == 1) return followUp;
    return category == 0 || airborne;
}

// A native goal the attempt logic has not turned into an after-goal sequence yet must still play its
// replay: do not place the next attempt until the player skips it or the round restarts.
inline bool holdForGoalReplay(bool nativeGoalInFlight, bool playerActed) {
    return nativeGoalInFlight && !playerActed;
}

// A counted goal does not move straight on either. Free Play can put the ball back at kickoff before the
// goal replay has started, so the next attempt waits this long unless the player resets or skips.
inline constexpr float goalWatchSeconds = 5.f;
inline bool holdAfterGoal(bool playerActed, float watched) {
    return !playerActed && watched < goalWatchSeconds;
}

inline void write(std::ostream& out, const Library& library) {
    out << "ASCEND_TESTS 1 " << library.size() << '\n' << std::setprecision(9);
    for (const auto& test : library) {
        out << test.id << ' ' << std::quoted(test.name) << ' ' << test.blocks.size() << ' ' << test.history.size() << '\n';
        for (const auto& block : test.blocks) {
            out << block.category << ' ' << block.tier << ' ' << block.minutes << ' ' << block.shots.size() << '\n';
            for (const auto& s : block.shots) {
                out << s.packCode << ' ' << s.sourceRound << ' ' << s.carSpeed << ' '
                    << s.pitch << ' ' << s.yaw << ' ' << s.roll;
                for (auto v : {s.car, s.ball, s.velocity}) out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
                out << '\n';
            }
        }
        for (const auto& run : test.history) {
            out << run.time;
            for (auto s : run.blocks) out << ' ' << s.goals << ' ' << s.attempts;
            out << '\n';
        }
    }
}
inline bool read(std::istream& in, Library& library) {
    std::string magic;
    unsigned version, count;
    if (!(in >> magic >> version >> count) || magic != "ASCEND_TESTS" || version != 1 || count > 128) return false;
    Library loaded(count);
    for (auto& test : loaded) {
        unsigned blocks, runs;
        if (!(in >> test.id >> std::quoted(test.name) >> blocks >> runs) || !test.id || test.id > 1000000
            || test.name.empty() || test.name.size() > 64 || !blocks || blocks > 9 || runs > 100) return false;
        if (std::count_if(loaded.begin(), loaded.end(), [&](const Test& t){ return t.id == test.id; }) != 1) return false;
        test.blocks.resize(blocks);
        for (auto& b : test.blocks) {
            unsigned shots;
            if (!(in >> b.category >> b.tier >> b.minutes >> shots) || b.category < 0 || b.category > 2
                || b.tier < 0 || b.tier > 2 || b.minutes < 1 || b.minutes > 20 || !shots || shots > 20) return false;
            b.shots.resize(shots);
            for (auto& s : b.shots) {
                if (!(in >> s.packCode >> s.sourceRound >> s.carSpeed >> s.pitch >> s.yaw >> s.roll)
                    || s.packCode.size() > 64 || !std::isfinite(s.carSpeed) || s.carSpeed < 0 || s.carSpeed > 2300) return false;
                for (auto* v : {&s.car, &s.ball, &s.velocity}) {
                    if (!(in >> v->x >> v->y >> v->z) || !std::isfinite(v->x + v->y + v->z)
                        || std::max({std::abs(v->x), std::abs(v->y), std::abs(v->z)}) > 10000) return false;
                }
            }
        }
        test.history.resize(runs);
        for (auto& run : test.history) {
            if (!(in >> run.time)) return false;
            run.blocks.resize(blocks);
            for (auto& s : run.blocks)
                if (!(in >> s.goals >> s.attempts) || s.goals < 0 || s.attempts < s.goals || s.attempts > 100000) return false;
        }
    }
    library = std::move(loaded);
    return true;
}
}
