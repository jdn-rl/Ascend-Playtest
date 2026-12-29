#pragma once

// Which setups the developer has played, so a ring in the menu can show what is still untried.
// A key holds the shot itself, so a setup that changes counts as untried again.
#include "Training.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <istream>
#include <ostream>
#include <set>
#include <span>
#include <string>
#include <string_view>

namespace training {

using TestedShots = std::set<std::string, std::less<>>;

// group has no spaces: "bench:<mechanic id>" or "trial:<exercise>".
inline std::string testedKey(std::string_view group, int tier, const PackShot& shot)
{
    std::uint64_t hash = 1469598103934665603ull;
    for (const float value : {shot.car.x, shot.car.y, shot.car.z, shot.ball.x, shot.ball.y, shot.ball.z,
                              shot.velocity.x, shot.velocity.y, shot.velocity.z}) {
        hash ^= static_cast<std::uint64_t>(std::llround(value));
        hash *= 1099511628211ull;
    }
    char tail[96];
    std::snprintf(tail, sizeof(tail), " %d %s %d %016llx", tier, shot.packCode.c_str(), shot.sourceRound,
                  static_cast<unsigned long long>(hash));
    return std::string{group} + tail;
}

struct TestedCount {
    int played = 0, wanted = 0;
    TestedCount& operator+=(const TestedCount& other) { played += other.played, wanted += other.wanted; return *this; }
    float share() const { return wanted > 0 ? static_cast<float>(played) / static_cast<float>(wanted) : 0.f; }
};

// Wants every different shot, or only `limit` of them when there are more.
inline TestedCount testedCount(const TestedShots& tested, std::string_view group, int tier, std::span<const PackShot> shots,
                               int limit)
{
    std::set<std::string> keys;
    for (const auto& shot : shots) keys.insert(testedKey(group, tier, shot));
    TestedCount count;
    count.wanted = std::min(static_cast<int>(keys.size()), std::max(limit, 0));
    for (const auto& key : keys) count.played += tested.contains(key);
    count.played = std::min(count.played, count.wanted);
    return count;
}

inline void readTested(std::istream& in, TestedShots& tested)
{
    std::string line;
    while (tested.size() < 20000 && std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.size() <= 200) tested.insert(line);
    }
}

inline void writeTested(std::ostream& out, const TestedShots& tested)
{
    for (const auto& key : tested) out << key << '\n';
}

} // namespace training
