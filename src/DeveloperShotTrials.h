#pragma once

#include "BuildConfig.h"
#include "Training.h"
#include <algorithm>
#include <array>
#include <vector>

// The New Shots test: unchanged Custom Training starts waiting for a playtest. Developer builds only.
namespace training {
struct DeveloperTrialRow {
    int exercise, tier, slot;
    PackShot shot;
    const char* source; // Pack name and shot, shown while testing.
    bool suppliedBackboard = false; // The feed reaches the backboard before the player's first touch.
};
} // namespace training

#if BT_DEV_BUILD
#include "DeveloperNewShots.h"
#include "DeveloperKevpertShots.h"
#endif

namespace training {
inline std::vector<const DeveloperTrialRow*> developerTrials([[maybe_unused]] int exercise, [[maybe_unused]] int tier)
{
    std::vector<const DeveloperTrialRow*> shots;
#if BT_DEV_BUILD
    for (const auto& row : developerNewShotRows)
        if (row.exercise == exercise && row.tier == tier) shots.push_back(&row);
    for (const auto& row : developerKevpertRows)
        if (row.exercise == exercise && row.tier == tier) shots.push_back(&row);
#endif
    return shots;
}

inline const char* developerTrialTier(const DeveloperTrialRow& row)
{
    return (row.exercise == 0 ? tierNames : mechanicsTierNames).at(row.tier);
}

// Authoring order, without mirroring or variation, so a repeat is the same shot.
inline std::vector<ShotSetup> developerTrialOrder(std::size_t count)
{
    std::vector<ShotSetup> shots(count);
    for (std::size_t i = 0; i < count; ++i) shots[i].index = i;
    return shots;
}
} // namespace training
