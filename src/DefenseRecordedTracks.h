#pragma once
#include <array>
#include <cstddef>
#include <initializer_list>
#include <span>
#include "Training.h"

namespace defense::recorded {

struct Sample {
    float time;
    training::Position pos, vel, angVel;
    training::QuatSample quat;
    bool boosting;
};

// Sample arrays are filled before main from the binary files in data/, which are built into the program
// (data/AscendData.rc), so their rows stay out of the source.
enum class SampleData { tracks = 101, takes = 102, specials = 103, focused = 104 };
// Fills the arrays, in order. False, leaving them zero, if the program has no such file or its size differs.
bool loadSamples(SampleData data, std::initializer_list<std::span<Sample>> arrays);
// Zero-filled room for the rows. A plain Sample array starts with every quat at identity, which stores the
// whole array in the program file.
template <std::size_t N> union SampleRows { char empty{}; Sample rows[N]; };
#define ASCEND_SAMPLE_ROWS(name, count) \
    inline SampleRows<count> name##Storage; \
    inline constexpr auto& name = name##Storage.rows

struct Scenario {
    const char* id;
    const char* title;
    int tier;
    const char* situation;
    const char* replayId;
    float duration;
    float eventTime;
    float initiationTime;
    bool slotRead;
    Sample defenderStart;
    int defenderBoost;
    const Sample* attacker;
    std::size_t attackerCount;
    const Sample* ball;
    std::size_t ballCount;
};

inline constexpr std::array<const char*, 3> tierLabels{"Beginner", "Intermediate", "Advanced"};
inline constexpr std::array<const char*, 3> rankRanges{"Bronze - Platinum", "Diamond - Champion", "GC - SSL"};
inline constexpr int scenariosPerTier = 5;

// The rows are in data/defense_tracks.bin, in the order declared here.
ASCEND_SAMPLE_ROWS(kAttacker0, 41);
ASCEND_SAMPLE_ROWS(kBall0, 79);
ASCEND_SAMPLE_ROWS(kAttacker1, 92);
ASCEND_SAMPLE_ROWS(kBall1, 195);
ASCEND_SAMPLE_ROWS(kAttacker2, 43);
ASCEND_SAMPLE_ROWS(kBall2, 126);
ASCEND_SAMPLE_ROWS(kAttacker3, 49);
ASCEND_SAMPLE_ROWS(kBall3, 107);
ASCEND_SAMPLE_ROWS(kAttacker4, 69);
ASCEND_SAMPLE_ROWS(kBall4, 219);
ASCEND_SAMPLE_ROWS(kAttacker5, 41);
ASCEND_SAMPLE_ROWS(kBall5, 68);
ASCEND_SAMPLE_ROWS(kAttacker6, 42);
ASCEND_SAMPLE_ROWS(kBall6, 88);
ASCEND_SAMPLE_ROWS(kAttacker7, 38);
ASCEND_SAMPLE_ROWS(kBall7, 77);
ASCEND_SAMPLE_ROWS(kAttacker8, 104);
ASCEND_SAMPLE_ROWS(kBall8, 210);
ASCEND_SAMPLE_ROWS(kAttacker9, 98);
ASCEND_SAMPLE_ROWS(kBall9, 163);
ASCEND_SAMPLE_ROWS(kAttacker10, 35);
ASCEND_SAMPLE_ROWS(kBall10, 78);
ASCEND_SAMPLE_ROWS(kAttacker11, 50);
ASCEND_SAMPLE_ROWS(kBall11, 96);
ASCEND_SAMPLE_ROWS(kAttacker12, 40);
ASCEND_SAMPLE_ROWS(kBall12, 81);
ASCEND_SAMPLE_ROWS(kAttacker13, 36);
ASCEND_SAMPLE_ROWS(kBall13, 80);
ASCEND_SAMPLE_ROWS(kAttacker14, 49);
ASCEND_SAMPLE_ROWS(kBall14, 110);
inline const bool kTracksLoaded = loadSamples(SampleData::tracks, {
    kAttacker0, kBall0, kAttacker1, kBall1, kAttacker2, kBall2,
    kAttacker3, kBall3, kAttacker4, kBall4, kAttacker5, kBall5,
    kAttacker6, kBall6, kAttacker7, kBall7, kAttacker8, kBall8,
    kAttacker9, kBall9, kAttacker10, kBall10, kAttacker11, kBall11,
    kAttacker12, kBall12, kAttacker13, kBall13, kAttacker14, kBall14});

inline constexpr std::array<Scenario, 15> scenarios{{
    {"beginner-ground-carry-flick", "Ground Carry / Flick", 0, "ground_carry_flick", "35b43cf6-2a2d-4564-8b5a-d0c8a2e57be4", 2.811830f, 2.742400f, 2.638260f, false, {0.000000f, {-2797.3896f, -1461.2666f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.61177194f, 0.00000000f, 0.00000000f, 0.79103419f}, false}, 60, kAttacker0, std::size(kAttacker0), kBall0, std::size(kBall0)},
    {"beginner-air-dribble", "Air Dribble", 0, "air_dribble", "35b43cf6-2a2d-4564-8b5a-d0c8a2e57be4", 6.943090f, 5.415680f, 2.638260f, false, {0.000000f, {608.9428f, 1929.5795f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.74434620f, 0.00000000f, 0.00000000f, 0.66779393f}, false}, 60, kAttacker1, std::size(kAttacker1), kBall1, std::size(kBall1)},
    {"beginner-direct-shot", "Direct Shot", 0, "direct_shot", "74e00cc2-f0e4-4e3d-9712-c3de2fa5fc66", 2.985760f, 2.910780f, 2.644180f, false, {0.000000f, {-1231.2213f, -1717.2238f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.66572725f, 0.00000000f, 0.00000000f, 0.74619517f}, false}, 60, kAttacker2, std::size(kAttacker2), kBall2, std::size(kBall2)},
    {"beginner-corner-wall-clear", "Corner / Wall Clear", 0, "corner_wall_clear", "843f0dc2-1352-432a-bb2c-bcd3c041e190", 3.761260f, 2.649680f, 2.649680f, false, {0.000000f, {-3167.9326f, -3082.9369f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.59905336f, 0.00000000f, 0.00000000f, 0.80070910f}, false}, 60, kAttacker3, std::size(kAttacker3), kBall3, std::size(kBall3)},
    {"beginner-backboard-rebound", "Backboard Rebound / Slot Clear", 0, "backboard_rebound", "5e3f0445-46f3-4e0a-8a9f-f16995895ec9", 5.226370f, 4.212620f, 3.487090f, true, {0.000000f, {-1151.8910f, 564.4364f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.69015849f, 0.00000000f, 0.00000000f, 0.72365825f}, false}, 60, kAttacker4, std::size(kAttacker4), kBall4, std::size(kBall4)},
    {"intermediate-ground-carry-flick", "Ground Carry / Flick", 1, "ground_carry_flick", "7f568587-7e58-450e-97d7-b10e2399b621", 2.714830f, 2.675590f, 2.637050f, false, {0.000000f, {-2703.0390f, -699.4672f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.61502044f, 0.00000000f, 0.00000000f, 0.78851116f}, false}, 60, kAttacker5, std::size(kAttacker5), kBall5, std::size(kBall5)},
    {"intermediate-air-dribble", "Air Dribble", 1, "air_dribble", "750d108d-9226-493a-85d9-e30571361ca7", 3.065920f, 2.999270f, 2.632690f, false, {0.000000f, {650.0000f, -5000.0000f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.28391893f, 0.00000000f, 0.00000000f, 0.95884829f}, false}, 60, kAttacker6, std::size(kAttacker6), kBall6, std::size(kBall6)},
    {"intermediate-direct-shot", "Direct Shot", 1, "direct_shot", "721997cd-d8f8-46ac-97de-c58b51861112", 2.699494f, 2.632844f, 2.632844f, false, {0.000000f, {-1386.0805f, -850.1452f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.56730392f, 0.00000000f, 0.00000000f, 0.82350851f}, false}, 60, kAttacker7, std::size(kAttacker7), kBall7, std::size(kBall7)},
    {"intermediate-corner-wall-clear", "Corner / Wall Clear", 1, "corner_wall_clear", "7e56eb79-1ec5-419c-9190-9e0ab4847a48", 7.792670f, 5.106235f, 2.974690f, false, {0.000000f, {650.0000f, -5000.0000f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.31768376f, 0.00000000f, 0.00000000f, 0.94819672f}, false}, 60, kAttacker8, std::size(kAttacker8), kBall8, std::size(kBall8)},
    {"intermediate-backboard-rebound", "Backboard Rebound / Slot Clear", 1, "backboard_rebound", "72ea246b-2786-4f04-bd14-522a614bbca6", 5.903300f, 4.759060f, 3.987880f, true, {0.000000f, {2905.1541f, 2243.1163f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.79388651f, 0.00000000f, 0.00000000f, 0.60806596f}, false}, 60, kAttacker9, std::size(kAttacker9), kBall9, std::size(kBall9)},
    {"advanced-ground-carry-flick", "Ground Carry / Flick", 2, "ground_carry_flick", "0e007ebe-8043-485e-808a-7783027a3c25", 2.687690f, 2.618870f, 2.618870f, false, {0.000000f, {-650.0000f, -5000.0000f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.92094230f, 0.00000000f, 0.00000000f, 0.38969897f}, false}, 60, kAttacker10, std::size(kAttacker10), kBall10, std::size(kBall10)},
    {"advanced-air-dribble", "Air Dribble", 2, "air_dribble", "07ee166c-94dd-4d08-a4fb-593b44c3ee56", 3.301200f, 3.234330f, 2.634200f, false, {0.000000f, {1611.5091f, 1547.1958f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.79892009f, 0.00000000f, 0.00000000f, 0.60143719f}, false}, 60, kAttacker11, std::size(kAttacker11), kBall11, std::size(kBall11)},
    {"advanced-direct-shot", "Direct Shot", 2, "direct_shot", "0e007ebe-8043-485e-808a-7783027a3c25", 2.898150f, 2.830630f, 2.627870f, false, {0.000000f, {-565.2480f, 2073.4845f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.68832129f, 0.00000000f, 0.00000000f, 0.72540596f}, false}, 60, kAttacker12, std::size(kAttacker12), kBall12, std::size(kBall12)},
    {"advanced-corner-wall-clear", "Corner / Wall Clear", 2, "corner_wall_clear", "c5b04ddb-79c4-473a-86e0-40e8480ea5ce", 2.699367f, 2.632717f, 2.632717f, false, {0.000000f, {650.0000f, -5000.0000f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.42737719f, 0.00000000f, 0.00000000f, 0.90407341f}, false}, 60, kAttacker13, std::size(kAttacker13), kBall13, std::size(kBall13)},
    {"advanced-backboard-rebound", "Backboard Rebound / Slot Clear", 2, "backboard_rebound", "c5b04ddb-79c4-473a-86e0-40e8480ea5ce", 3.799115f, 3.632490f, 2.632730f, true, {0.000000f, {-295.4515f, -2158.6200f, 17.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.0000f, 0.0000f, 0.0000f}, {0.69734103f, 0.00000000f, 0.00000000f, 0.71673949f}, false}, 60, kAttacker14, std::size(kAttacker14), kBall14, std::size(kBall14)},
}};

inline const Scenario& scenarioAt(int tier, std::size_t slot)
{
    const int t = tier < 0 ? 0 : tier > 2 ? 2 : tier;
    return scenarios.at(static_cast<std::size_t>(t * scenariosPerTier) + (slot % scenariosPerTier));
}

} // namespace defense::recorded
