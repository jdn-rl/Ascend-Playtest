#pragma once

// The best score on each Freestyle setup, kept by the setup's id, and the best shots with what earned them.

#include "FreestyleScore.h"

#include <algorithm>
#include <istream>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ascend::freestyle {

// One goal worth keeping. Air hits, air roll and air time are left out: they are what remains of the score once the
// awards kept here are taken from it.
struct Shot {
    std::string setup;
    int score = 0;
    long long when = 0; // Seconds since 1970.
    bool mirrored = false;
    std::vector<Award> awards; // In the order they were earned.
};
inline constexpr std::size_t shotsKept = 5, awardsKept = 24;
// A mirrored setup keeps a best of its own.
inline constexpr std::string_view mirroredMark = "+mirrored";
inline std::string recordKey(const std::string& setup, bool mirrored) { return mirrored ? setup + std::string(mirroredMark) : setup; }
inline std::pair<std::string, bool> recordSetup(const std::string& key)
{
    if (!key.ends_with(mirroredMark)) return {key, false};
    return {key.substr(0, key.size() - mirroredMark.size()), true};
}
constexpr bool worthShowing(Kind kind) { return kind != Kind::airTouch && kind != Kind::airRoll && kind != Kind::airTime; }

class Records {
public:
    struct Entry { int best = 0, goals = 0; };

    // A go that ended in a goal. True when it is the highest score on this setup.
    bool finish(const std::string& setup, int score)
    {
        if (score <= 0) return false;
        auto& entry = entries_[setup];
        ++entry.goals;
        if (score <= entry.best) return false;
        entry.best = score;
        return true;
    }
    int best(const std::string& setup) const { const auto at = entries_.find(setup); return at == entries_.end() ? 0 : at->second.best; }
    int goals(const std::string& setup) const { const auto at = entries_.find(setup); return at == entries_.end() ? 0 : at->second.goals; }
    int top() const { int most = 0; for (const auto& [id, entry] : entries_) most = std::max(most, entry.best); return most; }
    const std::map<std::string, Entry>& entries() const { return entries_; }
    void set(const std::string& setup, Entry entry) { entries_[setup] = entry; }
    // The best shots, highest first. An equal score stays behind the one already there.
    const std::vector<Shot>& shots() const { return shots_; }
    void keep(Shot shot)
    {
        if (shot.score <= 0 || shot.setup.empty()) return;
        std::erase_if(shot.awards, [](const Award& award) { return award.lost || !worthShowing(award.kind); });
        if (shot.awards.size() > awardsKept) shot.awards.resize(awardsKept);
        const auto at = std::ranges::find_if(shots_, [&](const Shot& other) { return other.score < shot.score; });
        shots_.insert(at, std::move(shot));
        if (shots_.size() > shotsKept) shots_.resize(shotsKept);
    }

private:
    std::map<std::string, Entry> entries_;
    std::vector<Shot> shots_;
};

inline void write(std::ostream& file, const Records& records)
{
    file << "freestyle-v1\n";
    for (const auto& [id, entry] : records.entries()) file << id << ' ' << entry.best << ' ' << entry.goals << '\n';
    // An older Ascend skips these lines: "shot" is not followed by a number.
    for (const auto& shot : records.shots()) {
        file << "shot " << shot.setup << ' ' << shot.score << ' ' << shot.when << ' ' << (shot.mirrored ? 1 : 0);
        for (const auto& award : shot.awards)
            file << ' ' << static_cast<int>(award.kind) << ':' << static_cast<int>(award.reset) << ':' << award.count
                 << ':' << award.points << ':' << award.detail;
        file << '\n';
    }
}

inline Records read(std::istream& file)
{
    Records records;
    std::string line;
    if (!std::getline(file, line) || line.rfind("freestyle-v1", 0) != 0) return records;
    while (std::getline(file, line)) {
        std::istringstream row(line);
        std::string id;
        Records::Entry entry;
        if (!(row >> id)) continue;
        if (id == "shot") {
            Shot shot;
            int mirrored = 0;
            if (!(row >> shot.setup >> shot.score >> shot.when >> mirrored)) continue;
            shot.mirrored = mirrored != 0;
            std::string word;
            while (row >> word) {
                std::istringstream fields(word);
                int kind = 0, reset = 0;
                Award award;
                char a = 0, b = 0, c = 0, d = 0;
                if (!(fields >> kind >> a >> reset >> b >> award.count >> c >> award.points >> d >> award.detail)) continue;
                if (kind < 0 || kind > static_cast<int>(Kind::ceilingPinch) || reset < 0 || reset > static_cast<int>(Reset::spin)) continue;
                award.kind = static_cast<Kind>(kind);
                award.reset = static_cast<Reset>(reset);
                shot.awards.push_back(award);
            }
            records.keep(std::move(shot));
        } else if (row >> entry.best >> entry.goals && entry.best > 0 && entry.goals > 0) records.set(id, entry);
    }
    return records;
}

} // namespace ascend::freestyle
