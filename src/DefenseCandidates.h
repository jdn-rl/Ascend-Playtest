#pragma once
// Attacks found in new replays that nobody has played yet. tools/replays/pipeline.py writes the file, the developer
// edition plays them in order, and the answers go back to the pipeline. Nothing here is part of a release.
#include "DefenseReach.h"

#include <cmath>
#include <istream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace defense::candidates {

namespace rec = defense::recorded;

inline constexpr const char* fileName = "AscendDefenseCandidates.txt";
inline constexpr const char* verdictFileName = "AscendDefenseVerdicts.txt";
inline constexpr std::array<std::pair<const char*, const char*>, rec::scenariosPerTier> situations{{
    {"ground_carry_flick", "Ground Carry / Flick"}, {"air_dribble", "Air Dribble"}, {"direct_shot", "Direct Shot"},
    {"corner_wall_clear", "Corner / Wall Clear"}, {"backboard_rebound", "Backboard Rebound / Slot Clear"}}};

// Owns what its scenario points at, so it stays where it was made.
struct Clip {
    std::string id, replay;
    std::vector<rec::Sample> attacker, ball;
    rec::Scenario scenario{};
    int slot = 0;
    Clip() = default;
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;
};

struct List {
    std::vector<std::unique_ptr<Clip>> clips;
    std::map<std::string, bool, std::less<>> verdicts; // Kept or not, by id.
    bool damaged = false;

    // What is left to play at one difficulty.
    std::vector<const Clip*> open(int tier) const
    {
        std::vector<const Clip*> left;
        for (const auto& clip : clips) if (clip->scenario.tier == tier && !verdicts.contains(clip->id)) left.push_back(clip.get());
        return left;
    }
};

inline bool readSample(std::istream& in, rec::Sample& s)
{
    std::string line;
    if (!std::getline(in, line)) return false;
    std::istringstream row(line);
    int boosting = 0;
    float* const values[]{&s.time, &s.pos.x, &s.pos.y, &s.pos.z, &s.vel.x, &s.vel.y, &s.vel.z, &s.angVel.x, &s.angVel.y, &s.angVel.z,
                          &s.quat.w, &s.quat.x, &s.quat.y, &s.quat.z};
    for (float* value : values) if (!(row >> *value) || !std::isfinite(*value)) return false;
    if (!(row >> boosting)) return false;
    s.boosting = boosting != 0;
    return true;
}

// Reads up to the first line that makes no sense.
inline List read(std::istream& in)
{
    List list;
    std::string line;
    if (!std::getline(in, line)) return list;
    if (!line.starts_with("ascend-candidates 1")) { list.damaged = true; return list; }
    while (list.clips.size() < 2000 && std::getline(in, line)) {
        auto clip = std::make_unique<Clip>();
        auto& sc = clip->scenario;
        std::istringstream row(line);
        std::string word, situation;
        std::size_t cars = 0, balls = 0;
        int slotRead = 0;
        const bool good = (row >> word >> clip->id >> situation >> sc.tier >> clip->replay >> sc.duration >> sc.eventTime >> sc.initiationTime
            >> slotRead >> sc.defenderBoost >> cars >> balls) && word == "clip" && sc.tier >= 0 && sc.tier <= 2 && cars >= 2 && balls >= 2
            && cars <= 2000 && balls <= 2000 && sc.eventTime > 0.f && sc.eventTime <= sc.duration && sc.duration < 20.f;
        while (clip->slot < static_cast<int>(situations.size()) && situation != situations[static_cast<std::size_t>(clip->slot)].first) ++clip->slot;
        list.damaged = !good || clip->slot == static_cast<int>(situations.size()) || !readSample(in, sc.defenderStart);
        clip->attacker.resize(list.damaged ? 0 : cars);
        clip->ball.resize(list.damaged ? 0 : balls);
        for (auto* track : {&clip->attacker, &clip->ball})
            for (auto& sample : *track) list.damaged = list.damaged || !readSample(in, sample);
        if (list.damaged) break;
        std::tie(sc.situation, sc.title) = situations[static_cast<std::size_t>(clip->slot)];
        sc.slotRead = slotRead != 0;
        sc.id = clip->id.c_str();
        sc.replayId = clip->replay.c_str();
        sc.attacker = clip->attacker.data(), sc.attackerCount = cars;
        sc.ball = clip->ball.data(), sc.ballCount = balls;
        list.clips.push_back(std::move(clip));
    }
    return list;
}

// One "id keep" or "id reject" a line. A later answer replaces an earlier one.
inline void readVerdicts(std::istream& in, List& list)
{
    std::string line, id, verdict;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        if (row >> id >> verdict && (verdict == "keep" || verdict == "reject")) list.verdicts[id] = verdict == "keep";
    }
}

inline std::vector<rec::Opening> openings(const List& list, int tier)
{
    std::vector<rec::Opening> result;
    for (const auto* clip : list.open(tier))
        result.push_back({tier * rec::scenariosPerTier + clip->slot, 0, clip->scenario.id, true, false, &clip->scenario, tier});
    return result;
}

} // namespace defense::candidates
