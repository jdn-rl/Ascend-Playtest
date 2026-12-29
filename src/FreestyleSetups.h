#pragma once

// The setups Freestyle can be played on, written into FreestyleShots.h: the player's own Custom Training pack, then
// some psychos. Each go varies a little, within what tests/sim/VariationScreen.cpp found keeps it the same shot.

#include "Training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ascend::freestyle {

struct SetupPick {
    const char* id;   // Saved with the best score. Never change one.
    const char* name;
    int round;
    training::Position car;
    int carYaw;
    float carSpeed;
    training::Position ball;
    float pitch, yaw, speed; // The ball's launch, as the pack stores it.
    const char* pack = nullptr; // Where it is not the player's own.
};

// How far one of them may vary. It names its pack and round, so a replaced shot plays unchanged until it is screened.
struct SetupVariation { const char* pack; int round; training::ShotEnvelope bounds; };

} // namespace ascend::freestyle

#include "FreestyleShots.h"
#include "FreestyleVariationData.h"

namespace ascend::freestyle {

inline constexpr std::size_t setupCount = setupPicks.size();

inline training::PackShot setupShot(std::size_t index)
{
    const auto& pick = setupPicks[index];
    return {pick.car, pick.ball, training::packLaunchVelocity(pick.pitch, pick.yaw, pick.speed), 0, pick.carYaw, 0,
            std::string(pick.pack ? pick.pack : setupPack), pick.round, pick.carSpeed};
}

// How much of its screened bounds a go may use, where the screening found that still safe.
inline constexpr float varianceReach = .75f;

inline training::ShotEnvelope setupEnvelope(std::size_t index)
{
    const auto shot = setupShot(index);
    for (const auto& one : setupVariations)
        if (one.round == shot.sourceRound && shot.packCode == one.pack) return one.bounds;
    return {};
}

// Sideways, a go moves this much of what the rest of its roll would. More had cars turning up where they shouldn't.
inline constexpr float sidewaysShare = .3f;
// A car never starts in a goal mouth: no nearer to the goal line than this.
inline constexpr float goalMouthClear = 4900.f;

// One go at it, as `roll` has it. Unmirrored.
inline training::PackShot variedShot(std::size_t index, training::ShotSetup roll)
{
    const auto bounds = setupEnvelope(index);
    roll.speedVariation *= training::ballSpeedShare;
    roll.shiftX *= sidewaysShare;
    roll.carOffsetVariation *= sidewaysShare;
    auto shot = training::applyShotVariation(bounds, roll, setupShot(index), 100, std::min(varianceReach, bounds.widest));
    if (std::abs(shot.car.x) < 1000.f && std::abs(shot.car.y) > goalMouthClear)
        shot.car.y = std::copysign(goalMouthClear, shot.car.y);
    return shot;
}

// What it is called on screen.
inline std::string displayName(std::size_t index, bool mirrored)
{
    return std::string(setupPicks[index].name) + (mirrored ? ", Mirrored" : "");
}
// The one after or before it in the pack, going round.
inline std::size_t neighbor(std::size_t index, bool forward)
{
    return (index + (forward ? 1 : setupCount - 1)) % setupCount;
}

inline std::size_t setupById(std::string_view id)
{
    for (std::size_t i = 0; i < setupCount; ++i) if (setupPicks[i].id == id) return i;
    return 0;
}

} // namespace ascend::freestyle
