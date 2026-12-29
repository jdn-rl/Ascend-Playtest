#pragma once
// Which areas score lowest, for Practice This Next and the weakness benchmark. Game-free.
//
// There is no data on other players, so this only says where the player scores lowest. Harder mechanics rank low more often.
#include "AreaStats.h"
#include "BenchmarkPlan.h"

#include <array>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace training::benchmark {

inline constexpr int weaknessNeeds = 20;   // Attempts before an area can be named.
inline constexpr int weaknessWindow = 50;  // Only about this many of the latest count.
// The Home card is put away for now (player, December 22, 2026). True brings it back.
inline constexpr bool practiceNextOnHome = false;
inline constexpr int weaknessAttempts = 25;
inline constexpr int fewestWeaknesses = 3, mostWeaknesses = 5;

struct AreaScore {
    int entry = -1, tier = 0;
    int made = 0, tried = 0;
    double percent() const { return tried ? 100. * made / tried : 0.; }
    std::string name() const
    {
        const auto& e = entries().at(entry);
        return e.tiers ? e.name + " (" + tierNames[tier] + ")" : e.name;
    }
};

// Every area with attempts, from Benchmark runs and practice together, newest first until the window is full.
// Areas with no setup to play are left out.
inline std::vector<AreaScore> areaScores(const std::vector<Run>& runs, const std::vector<areas::Area>& practice)
{
    struct Chunk { long long time; int made, tried; };
    std::map<std::pair<int, int>, std::vector<Chunk>> found;
    const auto key = [](int entry, int tier) { return std::pair{entry, entries()[entry].tiers ? std::clamp(tier, 0, 2) : 0}; };
    for (const auto& run : runs)
        for (const auto& m : run.mechanics)
            if (const int entry = m.attempts > 0 ? findEntry(m.id) : -1; entry >= 0)
                found[key(entry, m.tier)].push_back({run.time, m.goals, m.attempts});
    for (const auto& area : practice)
        if (const int entry = findEntry(area.id); entry >= 0)
            for (const auto& a : area.latest) found[key(entry, area.tier)].push_back({a.time, a.made, 1});
    std::vector<AreaScore> scores;
    for (auto& [where, chunks] : found) {
        if (shotsFor(entries()[where.first], where.second).empty()) continue;
        std::ranges::stable_sort(chunks, std::greater{}, &Chunk::time);
        AreaScore score{where.first, where.second};
        for (const auto& c : chunks) {
            if (score.tried >= weaknessWindow) break;
            score.made += c.made;
            score.tried += c.tried;
        }
        if (score.tried) scores.push_back(score);
    }
    return scores;
}

// The areas with enough attempts, lowest success rate first. A mechanic appears once, at its lowest difficulty result,
// because a benchmark holds each mechanic once.
inline std::vector<AreaScore> weakest(std::vector<AreaScore> scores)
{
    std::erase_if(scores, [](const AreaScore& s) { return s.tried < weaknessNeeds; });
    std::ranges::stable_sort(scores, [](const AreaScore& a, const AreaScore& b) {
        // Whole numbers, so equal rates really are equal.
        const long long left = 1LL * a.made * b.tried, right = 1LL * b.made * a.tried;
        return left != right ? left < right : a.tried > b.tried;
    });
    std::vector<AreaScore> result;
    for (const auto& s : scores)
        if (std::ranges::none_of(result, [&](const AreaScore& r) { return r.entry == s.entry; })) result.push_back(s);
    return result;
}

// The area nearest to having enough attempts, while none has.
inline std::optional<AreaScore> closest(const std::vector<AreaScore>& scores)
{
    const auto best = std::ranges::max_element(scores, {}, &AreaScore::tried);
    return best == scores.end() ? std::nullopt : std::optional{*best};
}

// A plan of these areas only. Barriers and bounces come from the builder's categories and are then fixed with it.
inline Plan planFor(std::span<const AreaScore> picks, int attempts, const Plan& base = {})
{
    Plan plan;
    plan.barriers = base.barriers;
    plan.bounces = base.bounces;
    for (const auto& pick : picks) {
        auto& choice = plan.choice(pick.entry);
        choice.selected = true;
        choice.attempts = stepAttempts(attempts, 0);
        choice.tier = entries()[pick.entry].tiers ? pick.tier : 1;
    }
    return plan;
}

// The name, or the name with a number after it when something in the list already has it.
inline std::string freeNameIn(const auto& list, const std::string& wanted)
{
    const auto taken = [&](const std::string& name) {
        return std::ranges::any_of(list, [&](const auto& one) { return one.name == name; });
    };
    std::string name = wanted;
    for (int number = 2; taken(name); ++number) {
        const std::string suffix = " (" + std::to_string(number) + ")";
        // Names are limited to 64 bytes. Cut before a whole character, never inside one.
        std::size_t kept = std::min(wanted.size(), 64 - suffix.size());
        while (kept > 0 && kept < wanted.size() && (static_cast<unsigned char>(wanted[kept]) & 0xc0) == 0x80) --kept;
        name = wanted.substr(0, kept) + suffix;
    }
    return name;
}

inline std::string weaknessName(const History& history, std::time_t now)
{
    constexpr std::array months{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::tm local{};
    if (localtime_s(&local, &now) != 0) return freeNameIn(history.saved, "Weakness");
    return freeNameIn(history.saved, std::string("Weakness: ") + months[local.tm_mon] + " " + std::to_string(local.tm_mday));
}

// Saves a new benchmark of the lowest areas and returns its place, or -1 when there are too few areas or no room.
// It is an ordinary saved benchmark, so nothing changes it afterwards but the player.
inline int buildWeakness(History& history, const std::vector<AreaScore>& ranked, int count, int attempts, std::time_t now)
{
    count = std::clamp(count, fewestWeaknesses, mostWeaknesses);
    if (static_cast<int>(ranked.size()) < count || history.saved.size() >= maximumSaved) return -1;
    const std::span picks(ranked.data(), static_cast<std::size_t>(count));
    return history.last = addSaved(history, {weaknessName(history, now), planFor(picks, attempts, history.plan)});
}

} // namespace training::benchmark
