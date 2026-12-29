#pragma once
// Saved run history and the rules behind every post-training summary: which earlier runs a
// result is compared with, when there is enough data to show a number, and what counts as a
// record. Plain data and standard library only, so the rules are unit tested directly.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <iterator>
#include <optional>
#include <ostream>
#include <vector>

namespace training {

inline constexpr int warmupHistoryMode = 4; // Follows playModeNames 0..3 in the saved mode column.
inline constexpr int historyDays = 90;

// Percentages from a handful of shots swing too much to be useful.
inline constexpr int minimumRunShots = 5, minimumRunSetups = 3;
inline constexpr int minimumAverageShots = 10, minimumAverageSetups = 5, minimumAverageRuns = 2;

struct SessionKey {
    int exercise = 0, tier = 0, mode = 0, opening = 0;
    bool operator==(const SessionKey&) const = default;
};

struct SessionHistoryEntry {
    std::int64_t timestamp = 0;
    int exercise = 0, tier = 0, mode = 0, opening = 0;
    int goals = 0, attempts = 0, firstTryGoals = 0, uniqueShots = 0;
    // Added in version 5. Earlier runs keep the "not recorded" values.
    int bestStreak = -1;
    int minutes = 0;
    float boostPerAttempt = -1.f; // 100 is one full tank.
    int boostRule = -1;           // 0 unlimited, 1 one full tank, 2 realistic.

    SessionKey key() const { return {exercise, tier, mode, opening}; }
};

inline std::optional<float> successRate(int made, int tries, int minimum)
{
    if (tries < std::max(1, minimum) || made < 0) return std::nullopt;
    return std::min(100.f, 100.f * static_cast<float>(made) / static_cast<float>(tries));
}

struct SessionTotals {
    int runs = 0, goals = 0, attempts = 0, firstTryGoals = 0, uniqueShots = 0;

    void add(const SessionHistoryEntry& run)
    {
        ++runs;
        goals += run.goals;
        attempts += run.attempts;
        firstTryGoals += run.firstTryGoals;
        uniqueShots += run.uniqueShots;
    }
    std::optional<float> shooting() const { return successRate(goals, attempts, minimumAverageShots); }
    std::optional<float> firstTry() const { return successRate(firstTryGoals, uniqueShots, minimumAverageSetups); }
};

struct ComparisonWindow {
    int days = 0;
    SessionTotals totals;
};

// The widest two of 14, 7 and 3 days that hold enough runs. A window is skipped when all of its
// runs also fall inside the next smaller one: "Last 2 weeks" over three days of play would
// repeat the same number under a misleading name.
inline std::vector<ComparisonWindow> comparisonWindows(const std::vector<SessionHistoryEntry>& history,
                                                       const SessionKey& key, std::int64_t now)
{
    constexpr int days[]{14, 7, 3};
    std::vector<ComparisonWindow> result;
    for (std::size_t i = 0; i < std::size(days) && result.size() < 2; ++i) {
        const auto start = now - static_cast<std::int64_t>(days[i]) * 86400;
        const auto smaller = i + 1 < std::size(days) ? now - static_cast<std::int64_t>(days[i + 1]) * 86400 : now + 1;
        ComparisonWindow window{days[i], {}};
        bool ownRuns = false;
        for (const auto& run : history) {
            if (run.key() != key || run.timestamp > now || run.timestamp < start) continue;
            window.totals.add(run);
            ownRuns |= run.timestamp < smaller;
        }
        if (ownRuns && window.totals.runs >= minimumAverageRuns
            && (window.totals.shooting() || window.totals.firstTry())) result.push_back(window);
    }
    return result;
}

inline std::optional<SessionHistoryEntry> previousSession(const std::vector<SessionHistoryEntry>& history,
                                                          const SessionKey& key, std::int64_t now)
{
    const SessionHistoryEntry* latest = nullptr;
    for (const auto& run : history)
        if (run.key() == key && run.timestamp <= now && (!latest || run.timestamp >= latest->timestamp)) latest = &run;
    return latest ? std::optional{*latest} : std::nullopt;
}

struct SessionBests {
    SessionKey key;
    // Negative means no run has qualified yet.
    float shooting = -1.f, firstTry = -1.f;
    int streak = -1;
};

struct BestResult {
    float best = -1.f, previous = -1.f;
    bool isNew = false;
    bool known() const { return best >= 0.f; }
};

// A first qualifying run sets the mark without calling it a new record.
inline BestResult improveBest(float& saved, std::optional<float> current)
{
    BestResult result{saved, saved, false};
    if (current && *current > saved + .001f) {
        result.best = *current;
        result.isNew = saved >= 0.f && *current > 0.f;
        saved = *current;
    }
    return result;
}

struct SummaryHistory {
    std::optional<SessionHistoryEntry> previous;
    std::vector<ComparisonWindow> windows;
    BestResult shooting, firstTry, streak;
};

inline SummaryHistory updateBests(std::vector<SessionBests>& bests, const SessionHistoryEntry& run)
{
    auto found = std::find_if(bests.begin(), bests.end(), [&](const auto& b) { return b.key == run.key(); });
    if (found == bests.end()) found = bests.insert(bests.end(), SessionBests{run.key()});
    SummaryHistory result;
    result.shooting = improveBest(found->shooting, successRate(run.goals, run.attempts, minimumAverageShots));
    result.firstTry = improveBest(found->firstTry, successRate(run.firstTryGoals, run.uniqueShots, minimumAverageSetups));
    float streak = static_cast<float>(found->streak);
    result.streak = improveBest(streak, run.bestStreak >= 0 ? std::optional{static_cast<float>(run.bestStreak)} : std::nullopt);
    found->streak = static_cast<int>(streak);
    return result;
}

inline SummaryHistory previewSession(const std::vector<SessionHistoryEntry>& history,
                                     std::vector<SessionBests> bests,
                                     const SessionHistoryEntry& run)
{
    auto result = updateBests(bests, run);
    result.previous = previousSession(history, run.key(), run.timestamp);
    result.windows = comparisonWindows(history, run.key(), run.timestamp);
    return result;
}

// Compares a finished run with the earlier ones, then saves it with them.
inline SummaryHistory recordSession(std::vector<SessionHistoryEntry>& history, std::vector<SessionBests>& bests,
                                    const SessionHistoryEntry& run)
{
    auto result = updateBests(bests, run);
    result.previous = previousSession(history, run.key(), run.timestamp);
    result.windows = comparisonWindows(history, run.key(), run.timestamp);
    std::erase_if(history, [&](const auto& old) {
        return old.timestamp < run.timestamp - static_cast<std::int64_t>(historyDays) * 86400;
    });
    history.push_back(run);
    return result;
}

inline bool readSessionHistory(std::istream& in, int version, std::vector<SessionHistoryEntry>& history,
                               std::vector<SessionBests>& bests)
{
    if (version < 3) return true;
    std::size_t count = 0;
    if (!(in >> count) || count > 100000) return false;
    bool complete = true;
    for (std::size_t i = 0; i < count; ++i) {
        SessionHistoryEntry run;
        if (!(in >> run.timestamp >> run.exercise >> run.tier >> run.mode >> run.opening
              >> run.goals >> run.attempts >> run.firstTryGoals >> run.uniqueShots)
            || (version >= 5 && !(in >> run.bestStreak >> run.minutes >> run.boostPerAttempt >> run.boostRule))) {
            complete = false;
            break;
        }
        history.push_back(run);
    }
    if (version >= 5 && complete && (in >> count) && count <= 100000) {
        for (std::size_t i = 0; i < count; ++i) {
            SessionBests best;
            if (!(in >> best.key.exercise >> best.key.tier >> best.key.mode >> best.key.opening
                  >> best.shooting >> best.firstTry >> best.streak)) return false;
            bests.push_back(best);
        }
        return true;
    }
    // Older files have no records table, so earlier runs set the marks.
    for (const auto& run : history) updateBests(bests, run);
    return complete && version < 5;
}

inline void writeSessionHistory(std::ostream& out, const std::vector<SessionHistoryEntry>& history,
                                const std::vector<SessionBests>& bests)
{
    out << std::setprecision(6) << history.size() << '\n';
    for (const auto& run : history)
        out << run.timestamp << ' ' << run.exercise << ' ' << run.tier << ' ' << run.mode << ' ' << run.opening << ' '
            << run.goals << ' ' << run.attempts << ' ' << run.firstTryGoals << ' ' << run.uniqueShots << ' '
            << run.bestStreak << ' ' << run.minutes << ' ' << run.boostPerAttempt << ' ' << run.boostRule << '\n';
    out << bests.size() << '\n';
    for (const auto& best : bests)
        out << best.key.exercise << ' ' << best.key.tier << ' ' << best.key.mode << ' ' << best.key.opening << ' '
            << best.shooting << ' ' << best.firstTry << ' ' << best.streak << '\n';
}

using TimedBests = std::array<std::array<int, 3>, 3>; // Goals by exercise and difficulty.

// BetterTraining-sessions.txt after its version number. Versions 1 to 4 also stored a copy of the
// last run per mode, which the history replaces, so those columns are read past.
inline bool readSessionFile(std::istream& in, int version, TimedBests& goals,
                            std::vector<SessionHistoryEntry>& history, std::vector<SessionBests>& bests)
{
    if (version < 1 || version > 5) return false;
    const auto skipLastRun = [&](int columns) {
        double unused;
        for (int i = 0; i < columns; ++i) if (!(in >> unused)) return false;
        return true;
    };
    const int lastRunColumns = version >= 5 ? 0 : version == 4 ? 16 : 15;
    for (int i = 0; i < 9; ++i) {
        int exercise = 0, tier = 0, best = 0;
        if (!(in >> exercise >> tier >> best) || !skipLastRun(lastRunColumns)) return false;
        if (exercise >= 0 && exercise < 3 && tier >= 0 && tier < 3) goals[exercise][tier] = std::max(0, best);
    }
    if (version >= 2 && version <= 4)
        for (int i = 0; i < 6; ++i) if (!skipLastRun(1 + lastRunColumns)) return false;
    return readSessionHistory(in, version, history, bests);
}

inline void writeSessionFile(std::ostream& out, const TimedBests& goals,
                             const std::vector<SessionHistoryEntry>& history, const std::vector<SessionBests>& bests)
{
    out << "5\n";
    for (int exercise = 0; exercise < 3; ++exercise)
        for (int tier = 0; tier < 3; ++tier)
            out << exercise << ' ' << tier << ' ' << goals[exercise][tier] << '\n';
    writeSessionHistory(out, history, bests);
}

} // namespace training
