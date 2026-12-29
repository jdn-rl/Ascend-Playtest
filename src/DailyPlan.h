#pragma once

#include "Training.h"

#include <algorithm>
#include <random>

namespace training {

struct DailySlot {
    int kind = 0; // Goal, double tap, aerial, save, ground game, reset, or rebound.
    int tier = 0;
    std::size_t index = 0;
    bool mirrored = false;
};

inline std::vector<DailySlot> buildDailyPlan(int day, int bracket, bool race,
    const std::optional<PackCatalog>& catalog, const std::optional<PackCatalog>& doubleTapCatalog,
    const std::optional<PackCatalog>& aerialCatalog, std::size_t resetCount, std::size_t defenseCount)
{
    std::mt19937 rng{dailyChallengeSeed(day, bracket)};
    std::bernoulli_distribution mirrorDist(.5);
    constexpr std::array rankTiers{1, 4, 6};
    std::vector<DailySlot> plan;
    const auto addFamily = [&](int kind, const std::optional<PackCatalog>& cat, int tier) {
        if (!cat || cat->at(tier).empty()) return false;
        std::uniform_int_distribution<std::size_t> pick(0, cat->at(tier).size() - 1);
        plan.push_back({kind, tier, pick(rng), mirrorDist(rng)});
        return true;
    };
    if (!addFamily(0, catalog, bracket)) return {};
    if (!race && doubleTapCatalog) {
        const auto& doubleTaps = doubleTapCatalog->at(bracket);
        std::vector<std::size_t> eligible;
        for (std::size_t i = 0; i < doubleTaps.size(); ++i) {
            const auto& shot = doubleTaps[i];
            const auto from = [&](const char* code, int round) {
                return shot.packCode == code && shot.sourceRound == round;
            };
            const bool screened = bracket == 0
                ? from("3DBA-229E-745C-429C", 2) || from("3DBA-229E-745C-429C", 6) || from("3075-D01E-A839-8E65", 11)
                : bracket == 1 ? from("2BD2-D14F-ECC9-EF7A", 27) || from("3454-D3F9-62AC-3EC8", 12)
                : from("9B6B-FBF2-4162-3A58", 19);
            if (screened) eligible.push_back(i);
        }
        if (!eligible.empty()) {
            std::uniform_int_distribution<std::size_t> pick(0, eligible.size() - 1);
            plan.push_back({bracket == 0 ? 6 : 1, bracket, eligible[pick(rng)], mirrorDist(rng)});
        }
    }
    if (plan.size() == 1 && (!race || !addFamily(1, doubleTapCatalog, bracket))) {
        addFamily(0, catalog, bracket);
    }
    if (!race && bracket == 2) {
        std::uniform_int_distribution<std::size_t> pick(0, resetCount - 1);
        plan.push_back({5, 2, pick(rng), mirrorDist(rng)});
    }
    if (plan.size() == 2 && !addFamily(2, aerialCatalog, std::max(1, bracket))) {
        addFamily(0, catalog, bracket);
    }
    std::uniform_int_distribution<std::size_t> pickDefense(0, defenseCount - 1);
    std::uniform_int_distribution<std::size_t> pickGround(0, 7);
    plan.push_back({3, bracket, pickDefense(rng), mirrorDist(rng)});
    plan.push_back({4, rankTiers.at(bracket), pickGround(rng), mirrorDist(rng)});
    std::shuffle(plan.begin(), plan.end(), rng);
    return plan;
}

} // namespace training
