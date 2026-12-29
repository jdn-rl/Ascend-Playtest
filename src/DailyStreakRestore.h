#pragma once

#include <algorithm>
#include <array>

namespace training {

// Daily Challenge streak restore. Missing the challenge ends the streak, but a missed streak can be brought
// back for a short while, and only once every `dailyRestoreCooldownDays` days. Days are UTC date keys (yyyymmdd).
constexpr int dailyRestoreMissedDays = 2;     // Up to this many whole days may be missed.
constexpr int dailyRestoreCooldownDays = 182; // About six months between restores.

// Days since 1970-01-01 for a yyyymmdd key. Consecutive dates differ by one across month and year ends.
inline long long dailyKeyDayNumber(int yyyymmdd)
{
    long long year = yyyymmdd / 10000;
    const long long month = (yyyymmdd / 100) % 100, day = yyyymmdd % 100;
    year -= month <= 2;
    const long long era = (year >= 0 ? year : year - 399) / 400;
    const long long yearOfEra = year - era * 400;
    const long long dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const long long dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + dayOfEra - 719468;
}

enum class DailyStreakStanding {
    none,       // No streak to speak of.
    alive,      // Completed today or yesterday.
    restorable, // Missed one or two days, and a restore is available.
    expired,    // Too long ago, or a restore was used recently: the streak is gone.
};

struct DailyStreakView {
    DailyStreakStanding standing = DailyStreakStanding::none;
    int daysUntilExpiry = 0;      // For a restorable streak, days left to restore (today counts).
    int daysUntilRestoreReady = 0; // For a streak that lapsed while no restore was ready.
};

// True once `dailyRestoreCooldownDays` have passed since the last restore (0 means never used).
inline bool dailyRestoreReady(int lastRestoreKey, int todayKey)
{
    return lastRestoreKey <= 0
        || dailyKeyDayNumber(todayKey) - dailyKeyDayNumber(lastRestoreKey) >= dailyRestoreCooldownDays;
}

inline int dailyRestoreDaysUntilReady(int lastRestoreKey, int todayKey)
{
    if (lastRestoreKey <= 0) return 0;
    return static_cast<int>(std::max<long long>(0,
        dailyRestoreCooldownDays - (dailyKeyDayNumber(todayKey) - dailyKeyDayNumber(lastRestoreKey))));
}

inline DailyStreakView dailyStreakView(int streak, int lastCompletedKey, int lastRestoreKey, int todayKey)
{
    DailyStreakView view;
    if (streak <= 0 || lastCompletedKey <= 0) return view;
    const long long gap = dailyKeyDayNumber(todayKey) - dailyKeyDayNumber(lastCompletedKey);
    if (gap <= 1) {
        view.standing = DailyStreakStanding::alive;
    } else if (gap <= dailyRestoreMissedDays + 1 && dailyRestoreReady(lastRestoreKey, todayKey)) {
        view.standing = DailyStreakStanding::restorable;
        view.daysUntilExpiry = static_cast<int>(dailyRestoreMissedDays + 2 - gap);
    } else {
        view.standing = DailyStreakStanding::expired;
    }
    return view;
}

// Applies a restore: the streak stays and counts as completed yesterday, so today's challenge extends it.
// Returns false when there is nothing to restore. `previousDayKey` is the date key before `todayKey`.
inline bool restoreDailyStreak(int streak, int& lastCompletedKey, int& lastRestoreKey, int todayKey, int previousDayKey)
{
    if (dailyStreakView(streak, lastCompletedKey, lastRestoreKey, todayKey).standing != DailyStreakStanding::restorable)
        return false;
    lastCompletedKey = previousDayKey;
    lastRestoreKey = todayKey;
    return true;
}

} // namespace training
