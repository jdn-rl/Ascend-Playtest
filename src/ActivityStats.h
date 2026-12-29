#pragma once
// Results of the modes that have no scored runs of their own: Defense, Freeplay, H-O-R-S-E and the Mechanics Lab.
//
// One line is kept per day for each thing practiced, so the file stays small and still shows a trend. Defense counts by
// kind of attack and difficulty, the Lab by mechanic, and H-O-R-S-E by the mechanic of the shot, with its games apart.
// Days are UTC, like practice time.
#include "StatsHistory.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace training::activity {

enum class Kind { defense, freeplay, horse, lab, count };
inline constexpr std::array<const char*, static_cast<std::size_t>(Kind::count)> kindIds{"defense", "freeplay", "horse", "lab"};
inline constexpr std::array<const char*, static_cast<std::size_t>(Kind::count)> kindNames{"Defense", "Freeplay", "H-O-R-S-E", "Mechanics Lab"};

// The attacks of each Defense difficulty, in the order of their recorded scenarios. "live" is Live 1v1.
inline constexpr std::array<const char*, 5> attackIds{"carry", "air-dribble", "shot", "corner", "rebound"};
inline constexpr std::array<const char*, 5> attackNames{"Carries and flicks", "Air dribbles", "Direct shots", "Corner attacks", "Backboard rebounds"};
inline constexpr std::array<const char*, 4> focusedIds{"double", "reset", "flick", "ceiling"};
inline constexpr const char* live = "live";
inline constexpr const char* game = "game"; // A whole game of H-O-R-S-E. made is a win.
inline constexpr const char* any = "all";   // Freeplay, and practice time.

struct Entry {
    std::int64_t day = 0;
    Kind kind = Kind::defense;
    std::string what = any;
    int tier = 0;
    int made = 0, tried = 0;
    double seconds = 0.;
    bool operator==(const Entry&) const = default;
};

struct Log {
    std::vector<Entry> entries; // Oldest day first.
    bool readOnly = false;      // The file comes from a newer Ascend.
    bool damaged = false;       // Some of the file could not be read.
};

// Freeplay has no attempts, so its goals are added with tried left at 0.
inline void add(std::vector<Entry>& entries, std::int64_t time, Kind kind, std::string_view what, int tier, int made, int tried, double seconds = 0.)
{
    const auto day = time / 86400;
    for (auto entry = entries.rbegin(); entry != entries.rend() && entry->day >= day; ++entry)
        if (entry->day == day && entry->kind == kind && entry->what == what && entry->tier == tier) {
            entry->made += made;
            entry->tried += tried;
            entry->seconds += seconds;
            return;
        }
    const auto place = std::ranges::upper_bound(entries, day, {}, &Entry::day);
    entries.insert(place, {day, kind, std::string(what), tier, made, tried, seconds});
}

inline void write(std::ostream& out, const std::vector<Entry>& entries)
{
    out << "AscendActivity 1\n";
    for (const auto& e : entries)
        out << e.day << ' ' << kindIds[static_cast<std::size_t>(e.kind)] << ' ' << e.what << ' ' << e.tier << ' ' << e.made << ' '
            << e.tried << ' ' << std::llround(e.seconds) << '\n';
}

// Keeps every line that reads cleanly.
inline Log read(std::istream& in)
{
    Log log;
    std::string line, word;
    int version = 0;
    if (!std::getline(in, line)) return log;
    std::istringstream head(line);
    if (!(head >> word >> version) || word != "AscendActivity" || version < 1) { log.damaged = true; return log; }
    if (version > 1) { log.readOnly = true; return log; }
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        Entry e;
        const bool good = (row >> e.day >> word >> e.what >> e.tier >> e.made >> e.tried >> e.seconds) && e.day > 0 && e.what.size() <= 40
            && e.made >= 0 && e.tried >= 0 && (e.tried == 0 || e.made <= e.tried) && e.seconds >= 0. && e.seconds <= 86400.;
        const auto kind = std::ranges::find(kindIds, word);
        if (!good || kind == kindIds.end()) { log.damaged = true; continue; }
        e.kind = static_cast<Kind>(kind - kindIds.begin());
        log.entries.push_back(std::move(e));
    }
    std::ranges::stable_sort(log.entries, {}, &Entry::day);
    return log;
}

struct Totals {
    int made = 0, tried = 0, days = 0;
    double seconds = 0.;
};
struct Point { std::int64_t start = 0, end = 0; Totals totals; };
struct Setup { std::string what; int tier = 0, made = 0, tried = 0; };
struct Report {
    Totals now, before;   // before is the period just before this one, and empty for all time.
    int games = 0, wins = 0;
    std::vector<Point> trend;
    std::vector<Setup> setups; // Lowest success rate first. Those with too few attempts to judge come last.
    bool ever = false;
};

inline Report report(const std::vector<Entry>& entries, Kind kind, int days, std::int64_t time)
{
    Report result;
    const auto today = time / 86400;
    auto first = today;
    for (const auto& e : entries) if (e.kind == kind) first = std::min(first, e.day);
    const auto span = days ? static_cast<std::int64_t>(days) : std::max<std::int64_t>(today - first + 1, 7);
    const auto from = today - span + 1;
    // The same steps as the Striker trend: days, three-day steps, weeks, then whatever stays readable.
    const int steps = days == 7 ? 7 : days == 30 ? 10 : days == 90 ? 13 : static_cast<int>(std::clamp<std::int64_t>((span + 6) / 7, 4, 14));
    result.trend.resize(static_cast<std::size_t>(steps));
    const auto edge = [&](int i) { return (from + (span * i + steps - 1) / steps) * 86400; }; // The first whole day of step i.
    for (int i = 0; i < steps; ++i) result.trend[static_cast<std::size_t>(i)] = {edge(i), edge(i + 1), {}};
    std::int64_t lastDay = 0, lastBefore = 0;
    for (const auto& e : entries) {
        if (e.kind != kind || e.day > today) continue;
        result.ever = true;
        const auto count = [&](Totals& totals, std::int64_t& last) {
            totals.days += std::exchange(last, e.day) != e.day;
            totals.seconds += e.seconds;
            if (e.what == game) return;
            totals.made += e.made;
            totals.tried += e.tried;
        };
        if (e.day < from) {
            if (days && e.day >= from - span) count(result.before, lastBefore);
            continue;
        }
        count(result.now, lastDay);
        if (e.what == game) { result.wins += e.made; result.games += e.tried; continue; }
        const auto step = std::clamp<std::int64_t>((e.day - from) * steps / span, 0, steps - 1);
        auto& totals = result.trend[static_cast<std::size_t>(step)].totals;
        totals.made += e.made;
        totals.tried += e.tried;
        totals.seconds += e.seconds;
        if (!e.tried) continue;
        auto setup = std::ranges::find_if(result.setups, [&](const Setup& s) { return s.what == e.what && s.tier == e.tier; });
        if (setup == result.setups.end()) setup = result.setups.insert(setup, {e.what, e.tier});
        setup->made += e.made;
        setup->tried += e.tried;
    }
    std::ranges::stable_sort(result.setups, [](const Setup& a, const Setup& b) {
        const bool enoughA = a.tried >= minimumAverageShots, enoughB = b.tried >= minimumAverageShots;
        if (enoughA != enoughB) return enoughA;
        const long long left = 1LL * a.made * b.tried, right = 1LL * b.made * a.tried;
        return left != right ? left < right : a.tried > b.tried;
    });
    return result;
}

// Percentage points against the period before, when both hold enough attempts.
inline std::optional<float> change(const Report& r)
{
    const auto now = successRate(r.now.made, r.now.tried, 2 * minimumAverageShots), before = successRate(r.before.made, r.before.tried, 2 * minimumAverageShots);
    return now && before ? std::optional{*now - *before} : std::nullopt;
}

// Everything behind the Stats tab as one table a spreadsheet can open: a line per run, then a line per day of the rest.
inline void writeCsv(std::ostream& out, const std::vector<StatsSession>& sessions, const std::vector<Entry>& entries)
{
    constexpr std::array modes{"Unlimited", "Timed", "Time Attack", "Survival", "Warmup"};
    constexpr std::array exercises{"Striker", "Double Taps", "Aerial Shots", "Defense", "Ground Game", "Offense"};
    constexpr std::array levels{"Beginner", "Intermediate", "Advanced"};
    const auto pick = [](const auto& names, int i) { return i >= 0 && i < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(i)] : ""; };
    const auto date = [](std::int64_t days) { // Civil date from days since 1970.
        const std::chrono::year_month_day ymd{std::chrono::sys_days{std::chrono::days{days}}};
        char text[16];
        std::snprintf(text, sizeof text, "%04d-%02u-%02u", static_cast<int>(ymd.year()), static_cast<unsigned>(ymd.month()), static_cast<unsigned>(ymd.day()));
        return std::string(text);
    };
    out << "Date (UTC),Area,Setup,Difficulty,Mode,Made,Attempts,First try made,First try shots,Best streak,Seconds\n";
    for (const auto& s : sessions) {
        const auto& r = s.run;
        out << date(r.timestamp / 86400) << ',' << pick(exercises, r.exercise) << ",," << pick(levels, r.tier) << ',' << pick(modes, r.mode) << ','
            << r.goals << ',' << r.attempts << ',' << r.firstTryGoals << ',' << r.uniqueShots << ',';
        if (r.bestStreak >= 0) out << r.bestStreak;
        out << ',';
        if (s.seconds > 0) out << s.seconds;
        out << '\n';
    }
    for (const auto& e : entries) {
        const bool plain = e.what == any;
        out << date(e.day) << ',' << kindNames[static_cast<std::size_t>(e.kind)] << ',' << (plain ? "" : e.what) << ','
            << (e.kind == Kind::defense && !plain && std::ranges::find(focusedIds, e.what) == focusedIds.end() ? pick(levels, e.tier) : "") << ",," << e.made << ',';
        if (e.tried) out << e.tried;
        out << ",,,," << (e.seconds > 0. ? std::to_string(std::llround(e.seconds)) : "") << '\n';
    }
}

} // namespace training::activity
