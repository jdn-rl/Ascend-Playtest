#pragma once
// The long-term record behind the Stats tab, and every number shown there.
//
// How the counts are defined, for every mode:
//   attempt    the ball was released. A shot reset afterwards still counts.
//   skip       a released shot left for another one before touching the ball. It is not an attempt.
//   first try  the first attempt at a shot since it came up scored. Retries never count as first tries.
//   left out   New Shots tests, filtered Aerial setups, the Daily Challenge and The Benchmark.
// Percentages always come from pooled counts, never from averaging other percentages.
#include "SessionHistory.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <span>
#include <string>
#include <tuple>

namespace training {

struct StatsSession {
    SessionHistoryEntry run;
    int moving = -1;   // MovingBarrierMode. -1 when the run came from the older history.
    int variance = -1; // Shot Variance off or on.
    int seconds = 0;   // Active practice. 0 when it was not recorded.
    std::array<int, 9> goals{}; // Where goals went in, three rows from the top, left to right.
};

inline int goalZone(float x, float z) // Goal mouth coordinates: x from -1 to 1, z from 0 to 1.
{
    const int column = std::clamp(static_cast<int>((x + 1.f) * 1.5f), 0, 2);
    const int row = 2 - std::clamp(static_cast<int>(z * 3.f), 0, 2);
    return row * 3 + column;
}

inline constexpr int statsFileVersion = 1;

inline void writeStats(std::ostream& out, const std::vector<StatsSession>& sessions)
{
    out << "AscendStats " << statsFileVersion << '\n' << std::setprecision(6);
    for (const auto& s : sessions) {
        const auto& r = s.run;
        out << "run " << r.timestamp << ' ' << r.exercise << ' ' << r.tier << ' ' << r.mode << ' ' << r.opening << ' '
            << s.moving << ' ' << s.variance << ' ' << r.goals << ' ' << r.attempts << ' ' << r.firstTryGoals << ' '
            << r.uniqueShots << ' ' << r.bestStreak << ' ' << r.minutes << ' ' << s.seconds << ' '
            << r.boostPerAttempt << ' ' << r.boostRule;
        for (const int count : s.goals) out << ' ' << count;
        out << '\n';
    }
    out << "end " << sessions.size() << '\n';
}

enum class StatsRead { missing, complete, damaged, newer };

// Keeps every readable run from a damaged file. The closing line proves nothing was cut off.
inline StatsRead readStats(std::istream& in, std::vector<StatsSession>& sessions)
{
    std::string word;
    int version = 0;
    if (!(in >> word)) return StatsRead::damaged;
    if (word != "AscendStats" || !(in >> version) || version < 1) return StatsRead::damaged;
    if (version > statsFileVersion) return StatsRead::newer;
    while (in >> word) {
        if (word == "end") {
            std::size_t count = 0;
            return in >> count && count == sessions.size() ? StatsRead::complete : StatsRead::damaged;
        }
        StatsSession s;
        auto& r = s.run;
        if (word != "run" || !(in >> r.timestamp >> r.exercise >> r.tier >> r.mode >> r.opening >> s.moving >> s.variance
              >> r.goals >> r.attempts >> r.firstTryGoals >> r.uniqueShots >> r.bestStreak >> r.minutes >> s.seconds
              >> r.boostPerAttempt >> r.boostRule)) return StatsRead::damaged;
        for (int& count : s.goals) if (!(in >> count)) return StatsRead::damaged;
        sessions.push_back(s);
    }
    return StatsRead::damaged;
}

inline bool usableRun(const SessionHistoryEntry& r)
{
    return r.timestamp > 0 && r.exercise >= 0 && r.exercise <= 5 && r.attempts > 0 && r.goals >= 0 && r.goals <= r.attempts
        && r.firstTryGoals >= 0 && r.firstTryGoals <= std::max(r.uniqueShots, 0);
}

// Adds runs from the 90-day history that the long-term file never saw.
inline int mergeOlderHistory(std::vector<StatsSession>& sessions, const std::vector<SessionHistoryEntry>& history)
{
    std::map<std::tuple<std::int64_t, int, int, int>, int> known;
    for (const auto& s : sessions) ++known[{s.run.timestamp, s.run.exercise, s.run.goals, s.run.attempts}];
    int added = 0;
    for (const auto& run : history) {
        if (!usableRun(run)) continue;
        if (auto& copies = known[{run.timestamp, run.exercise, run.goals, run.attempts}]; copies > 0) { --copies; continue; }
        StatsSession s{run};
        s.seconds = run.minutes * 60;
        sessions.push_back(s);
        ++added;
    }
    if (added) std::ranges::stable_sort(sessions, {}, [](const auto& s) { return s.run.timestamp; });
    return added;
}

struct StatsLoad {
    std::vector<StatsSession> sessions;
    bool readOnly = false;  // Written by a newer version of Ascend. Never overwrite it.
    bool recovered = false; // The main file was cut off or damaged.
};

// Reads the main file and its backup, and keeps whichever holds more.
inline StatsLoad loadStats(const std::filesystem::path& file, const std::filesystem::path& backup)
{
    const auto read = [](const std::filesystem::path& path, std::vector<StatsSession>& sessions) {
        std::ifstream in(path);
        return in ? readStats(in, sessions) : StatsRead::missing;
    };
    StatsLoad load;
    const auto main = read(file, load.sessions);
    load.readOnly = main == StatsRead::newer;
    if (main == StatsRead::complete || load.readOnly) return load;
    std::vector<StatsSession> older;
    const auto saved = read(backup, older);
    if (saved == StatsRead::newer) load.readOnly = true;
    if (older.size() > load.sessions.size()) load.sessions = std::move(older);
    load.recovered = main == StatsRead::damaged || (main == StatsRead::missing && saved == StatsRead::complete);
    if (main == StatsRead::damaged) {
        // Set aside, so the next save can't copy it over the good backup.
        std::error_code error;
        std::filesystem::rename(file, std::filesystem::path{file}.replace_extension(".damaged"), error);
    }
    return load;
}

struct StatsFilter {
    int exercise = 0, mode = -1, tier = -1, opening = -1, moving = -1; // -1 takes everything.
    bool operator==(const StatsFilter&) const = default;
    bool takes(const StatsSession& s) const
    {
        const auto& r = s.run;
        // A still barrier and an open goal have no movement to tell apart, so only barrier runs are split by it.
        return r.exercise == exercise && (mode < 0 || r.mode == mode) && (tier < 0 || r.tier == tier)
            && (opening < 0 || r.opening == opening) && (moving < 0 || s.moving == moving);
    }
};

struct StatsTotals : SessionTotals {
    std::int64_t seconds = 0;
    int untimed = 0; // Runs saved before practice time was recorded.
    std::array<int, 9> placement{};
    int placed = 0;

    void add(const StatsSession& s)
    {
        SessionTotals::add(s.run);
        seconds += s.seconds;
        untimed += s.seconds <= 0;
        for (std::size_t i = 0; i < placement.size(); ++i) { placement[i] += s.goals[i]; placed += s.goals[i]; }
    }
};

struct StatsPoint {
    std::int64_t start = 0, end = 0;
    SessionTotals totals;
};

struct StatsReport {
    StatsTotals now;
    // Change in percentage points against the period before, over the settings played in both.
    std::optional<float> shootingChange, firstTryChange;
    std::vector<StatsPoint> trend;
    std::vector<StatsSession> recent; // Newest first.
    int everRuns = 0; // Every run in the selected mode, so an empty filter can be told from an empty history.
    float bestShooting = -1.f, bestFirstTry = -1.f;
    int bestStreak = 0, bestTimed = 0, bestTimedMinutes = 0;
};

inline constexpr std::array statsRanges{7, 30, 90, 0}; // Days. 0 is all time.
inline constexpr std::size_t statsRecent = 8;

namespace detail {
// Both periods weighted by the current mix of settings, so playing harder shots isn't read as getting worse.
inline std::optional<float> matchedChange(const std::vector<const StatsSession*>& now, const std::vector<const StatsSession*>& before,
                                          bool firstTry)
{
    struct Cell { int made[2]{}, tried[2]{}; };
    std::map<std::tuple<int, int, int>, Cell> cells;
    const auto pool = [&](const std::vector<const StatsSession*>& runs, int side) {
        for (const auto* s : runs) {
            auto& c = cells[{s->run.tier, s->run.opening, s->run.mode}];
            c.made[side] += firstTry ? s->run.firstTryGoals : s->run.goals;
            c.tried[side] += firstTry ? s->run.uniqueShots : s->run.attempts;
        }
    };
    pool(now, 0);
    pool(before, 1);
    double current = 0., expected = 0.;
    int tries = 0, earlier = 0;
    for (const auto& [key, c] : cells) {
        if (!c.tried[0] || !c.tried[1]) continue;
        current += c.made[0];
        expected += static_cast<double>(c.made[1]) / c.tried[1] * c.tried[0];
        tries += c.tried[0];
        earlier += c.tried[1];
    }
    const int least = firstTry ? 2 * minimumAverageSetups : 2 * minimumAverageShots;
    if (tries < least || earlier < least) return std::nullopt;
    return static_cast<float>(100. * (current - expected) / tries);
}
}

inline StatsReport statsReport(std::span<const StatsSession> sessions, const StatsFilter& filter, int days, std::int64_t now)
{
    constexpr std::int64_t day = 86400;
    StatsReport report;
    std::vector<const StatsSession*> current, earlier;
    const std::int64_t start = days ? now - days * day : 0;
    std::int64_t first = now;
    for (const auto& s : sessions) {
        if (s.run.exercise == filter.exercise) ++report.everRuns;
        if (!filter.takes(s) || s.run.timestamp > now) continue;
        first = std::min(first, s.run.timestamp);
        if (const auto rate = successRate(s.run.goals, s.run.attempts, minimumAverageShots))
            report.bestShooting = std::max(report.bestShooting, *rate);
        if (const auto rate = successRate(s.run.firstTryGoals, s.run.uniqueShots, minimumAverageSetups))
            report.bestFirstTry = std::max(report.bestFirstTry, *rate);
        report.bestStreak = std::max(report.bestStreak, s.run.bestStreak);
        if (s.run.mode == 1 && s.run.goals > report.bestTimed) {
            report.bestTimed = s.run.goals;
            report.bestTimedMinutes = s.run.minutes;
        }
        if (s.run.timestamp >= start) {
            current.push_back(&s);
            report.now.add(s);
        } else if (s.run.timestamp >= start - days * day) earlier.push_back(&s);
    }
    if (days) {
        report.shootingChange = detail::matchedChange(current, earlier, false);
        report.firstTryChange = detail::matchedChange(current, earlier, true);
    }
    // Days for a week, three-day steps for a month, then weeks. All time stretches its steps to stay readable.
    const std::int64_t span = days ? days * day : std::max<std::int64_t>(now - first, 7 * day);
    const int steps = days == 7 ? 7 : days == 30 ? 10 : days == 90 ? 13
        : static_cast<int>(std::clamp<std::int64_t>((span + 7 * day - 1) / (7 * day), 4, 14));
    const std::int64_t from = now - span;
    report.trend.resize(steps);
    for (int i = 0; i < steps; ++i) report.trend[i] = {from + span * i / steps, from + span * (i + 1) / steps, {}};
    for (const auto* s : current) {
        const auto at = std::clamp<std::int64_t>((s->run.timestamp - from) * steps / span, 0, steps - 1);
        report.trend[static_cast<std::size_t>(at)].totals.add(s->run);
    }
    std::ranges::stable_sort(current, std::greater{}, [](const auto* s) { return s->run.timestamp; });
    for (std::size_t i = 0; i < std::min(statsRecent, current.size()); ++i) report.recent.push_back(*current[i]);
    return report;
}

} // namespace training
