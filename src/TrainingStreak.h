#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <istream>
#include <ostream>
#include <string>

namespace training {

// A day counts toward the training streak after five minutes of active practice.
constexpr double streakSecondsPerDay = 300.;

// Numbers local calendar days, so consecutive days differ by one even across a clock change.
inline long long localDayNumber(std::time_t time)
{
    std::tm local{};
    if (localtime_s(&local, &time) != 0) return 0;
    const std::chrono::year_month_day date{std::chrono::year{local.tm_year + 1900},
        std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)},
        std::chrono::day{static_cast<unsigned>(local.tm_mday)}};
    return std::chrono::sys_days{date}.time_since_epoch().count();
}

// Kept in its own file: the streak has to outlive the 14 days of per-day training totals.
struct TrainingStreak {
    long long day = 0;           // Local day that `seconds` belongs to.
    double seconds = 0.;
    long long lastQualified = 0; // Most recent local day that counted.
    int streak = 0;
    int best = 0;

    // Returns true when this practice made today count.
    bool add(double delta, long long today)
    {
        if (today != day) {
            day = today;
            seconds = 0.;
        }
        seconds += std::max(0., delta);
        // A clock set backwards must not count an earlier day again.
        if (seconds < streakSecondsPerDay || today <= lastQualified) return false;
        streak = lastQualified == today - 1 ? streak + 1 : 1;
        best = std::max(best, streak);
        lastQualified = today;
        return true;
    }

    // The streak stays alive through the day after the last one that counted.
    int current(long long today) const { return lastQualified >= today - 1 ? streak : 0; }
    double secondsOn(long long today) const { return day == today ? seconds : 0.; }
};

inline void writeTrainingStreak(std::ostream& file, const TrainingStreak& value)
{
    file << "streak-v1 " << value.day << ' ' << value.seconds << ' ' << value.lastQualified << ' '
         << value.streak << ' ' << value.best << '\n';
}

// Leaves `value` untouched unless the whole record is readable and sensible.
inline bool readTrainingStreak(std::istream& file, TrainingStreak& value)
{
    std::string marker;
    TrainingStreak read;
    if (!(file >> marker >> read.day >> read.seconds >> read.lastQualified >> read.streak >> read.best)
        || marker != "streak-v1" || !std::isfinite(read.seconds) || read.seconds < 0. || read.streak < 0
        || read.best < read.streak) return false;
    value = read;
    return true;
}

} // namespace training
