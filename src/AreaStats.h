#pragma once
// How each kind of shot has gone lately in Striker, Double Taps and Aerial Shots, for naming a weakness.
//
// An area is a Benchmark mechanic at one difficulty, so practice and Benchmark runs can be added together. Benchmark
// runs already keep their own results and are never copied here, so nothing is counted twice.
#include "BenchmarkCatalog.h"

#include <cstdint>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace training::areas {

inline constexpr std::size_t kept = 50; // Attempts per area.

struct Attempt {
    std::int64_t time = 0;
    bool made = false;
    bool operator==(const Attempt&) const = default;
};

struct Area {
    std::string id; // A Benchmark mechanic.
    int tier = 0;
    std::vector<Attempt> latest; // Oldest first.
    bool operator==(const Area&) const = default;
};

struct Log {
    std::vector<Area> areas;
    bool readOnly = false; // The file comes from a newer Ascend.
    bool damaged = false;  // Some of the file could not be read.
};

// The mechanic a practice shot counts toward.
inline std::string areaOf(Exercise exercise, const PackShot& shot)
{
    switch (exercise) {
    case Exercise::doubleTaps: return "double-tap";
    case Exercise::aerialShots: return benchmark::setupEntryId(aerialSetupType(shot));
    default: return benchmark::redirectShot(shot) ? "redirects" : "power-shots";
    }
}

inline void add(Log& log, const std::string& id, int tier, Attempt attempt)
{
    auto area = std::ranges::find_if(log.areas, [&](const Area& a) { return a.id == id && a.tier == tier; });
    if (area == log.areas.end()) area = log.areas.insert(area, {id, tier, {}});
    area->latest.push_back(attempt);
    if (area->latest.size() > kept) area->latest.erase(area->latest.begin(), area->latest.end() - kept);
}

inline void write(std::ostream& out, const std::vector<Area>& areas)
{
    out << "ascend-areas 1\n";
    for (const auto& area : areas) {
        out << area.id << ' ' << area.tier << ' ' << area.latest.size();
        for (const auto& a : area.latest) out << ' ' << a.time << ' ' << a.made;
        out << '\n';
    }
}

// Keeps every line that reads cleanly.
inline Log read(std::istream& in)
{
    Log log;
    std::string line, word;
    int version = 0;
    if (!std::getline(in, line)) return log; // No file yet, or an empty one.
    std::istringstream head(line);
    if (!(head >> word >> version) || word != "ascend-areas" || version < 1) {
        log.damaged = true;
        return log;
    }
    if (version > 1) {
        log.readOnly = true;
        return log;
    }
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        Area area;
        std::size_t count = 0;
        bool good = (row >> area.id >> area.tier >> count) && area.id.size() <= 64 && area.tier >= 0 && area.tier <= 2
            && count <= kept;
        for (std::size_t i = 0; good && i < count; ++i) {
            Attempt a;
            good = (row >> a.time >> a.made) && a.time >= 0;
            if (good) area.latest.push_back(a);
        }
        good = good && std::ranges::none_of(log.areas, [&](const Area& a) { return a.id == area.id && a.tier == area.tier; });
        if (good) log.areas.push_back(std::move(area));
        else log.damaged = true;
    }
    return log;
}

} // namespace training::areas
