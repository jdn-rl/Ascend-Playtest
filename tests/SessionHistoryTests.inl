// Rules behind the post-training summaries. Included inside TrainingTests.cpp's main routine.
{
    constexpr std::int64_t now = 200000000, day = 86400;
    const SessionKey key{0, 1, 1, 2};
    const auto run = [&](double daysAgo, int goals, int attempts, int firstTry, int setups, int streak = -1) {
        return SessionHistoryEntry{now - static_cast<std::int64_t>(daysAgo * day), 0, 1, 1, 2,
                                   goals, attempts, firstTry, setups, streak};
    };
    const auto days = [&](const std::vector<SessionHistoryEntry>& history) {
        std::vector<int> result;
        for (const auto& w : comparisonWindows(history, key, now)) result.push_back(w.days);
        return result;
    };

    check(!successRate(2, 4, minimumRunShots) && successRate(3, 5, minimumRunShots) == 60.f && !successRate(0, 0, 0),
          "A percentage needs enough tries before it is shown.");

    const std::vector spread{run(1, 4, 8, 3, 6), run(2, 4, 8, 3, 6), run(5, 2, 10, 1, 5), run(10, 5, 10, 2, 5)};
    const auto windows = comparisonWindows(spread, key, now);
    check(windows.size() == 2 && windows[0].days == 14 && windows[0].totals.runs == 4 && windows[0].totals.goals == 15
              && windows[0].totals.attempts == 36 && windows[1].days == 7 && windows[1].totals.runs == 3,
          "Comparisons use the last 2 weeks and 7 days when both hold enough runs.");
    check(days({run(1, 4, 8, 3, 6), run(2, 4, 8, 3, 6)}) == std::vector{3},
          "Only recent runs shorten the comparison to 3 days.");
    check(days({run(1, 4, 8, 3, 6), run(10, 4, 8, 3, 6)}) == std::vector{14},
          "A window with a single run is left out.");
    check(days({run(1, 4, 8, 3, 6)}).empty() && days({run(1, 1, 2, 0, 1), run(2, 1, 2, 0, 1)}).empty() && days({}).empty(),
          "Too little history shows no comparison.");
    auto other = run(1, 9, 9, 9, 9);
    other.tier = 2;
    auto future = run(-1, 9, 9, 9, 9);
    check(days({run(1, 4, 8, 3, 6), other, future, run(20, 9, 9, 9, 9)}).empty(),
          "Comparisons ignore other settings, future times, and runs older than 2 weeks.");
    check(previousSession({run(1, 4, 8, 3, 6), run(3, 1, 8, 1, 6), other, future}, key, now)->goals == 4
              && !previousSession({other, future}, key, now),
          "Last session is the newest earlier run with the same settings.");

    std::vector<SessionHistoryEntry> history;
    std::vector<SessionBests> bests;
    auto first = recordSession(history, bests, run(100, 5, 10, 3, 6, 4));
    check(first.shooting.best == 50.f && !first.shooting.isNew && !first.streak.isNew && !first.previous && first.windows.empty(),
          "The first qualifying run sets the marks without claiming a record.");
    auto better = recordSession(history, bests, run(1, 8, 10, 2, 6, 4));
    check(better.shooting.isNew && better.shooting.best == 80.f && better.shooting.previous == 50.f
              && !better.firstTry.isNew && !better.streak.isNew && better.streak.best == 4.f,
          "Only a better result is a new best; a tie is not.");
    check(better.previous && better.previous->goals == 5 && history.size() == 1 && history[0].goals == 8,
          "Runs older than 90 days are dropped after they are compared.");
    auto tiny = recordSession(history, bests, run(0, 2, 2, 2, 2, 2));
    check(!tiny.shooting.isNew && tiny.shooting.best == 80.f && tiny.firstTry.best == 50.f,
          "A perfect run of two shots does not take the record.");

    const auto historyBeforePreview = history.size();
    const auto bestsBeforePreview = bests;
    const auto preview = previewSession(history, bests, run(0, 9, 10, 5, 6, 7));
    check(preview.shooting.isNew && preview.shooting.best == 90.f && preview.streak.isNew && preview.streak.best == 7.f
              && preview.previous && preview.previous->goals == 2
              && history.size() == historyBeforePreview && bests.size() == bestsBeforePreview.size()
              && bests[0].shooting == bestsBeforePreview[0].shooting && bests[0].streak == bestsBeforePreview[0].streak,
          "Previewing a session matches recording without mutating saved history or records.");

    check(classifyAerialGoal(1, true, 5, 6) == AerialShotType::flipReset
              && classifyAerialGoal(2, false, 1, 3) == AerialShotType::doubleReset
              && classifyAerialGoal(4, false, 1, 5) == AerialShotType::tripleReset
              && classifyAerialGoal(0, true, 3, 4) == AerialShotType::doubleTap
              && classifyAerialGoal(0, false, 3, 3) == AerialShotType::airDribble
              && classifyAerialGoal(0, false, 1, 2) == AerialShotType::twoTouch
              && classifyAerialGoal(0, false, 1, 1) == AerialShotType::oneTouch
              && classifyAerialGoal(0, false, 0, 0) == AerialShotType::ground,
          "Aerial goals are named by their most specific detected mechanic.");

    TimedBests goals{};
    std::stringstream saved;
    writeSessionFile(saved, {{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}}, history, bests);
    std::vector<SessionHistoryEntry> loaded;
    std::vector<SessionBests> loadedBests;
    int version = 0;
    saved >> version;
    check(version == 5 && readSessionFile(saved, version, goals, loaded, loadedBests) && goals[2][1] == 8
              && loaded.size() == 2 && loaded[0].timestamp == history[0].timestamp && loaded[0].bestStreak == 4
              && loaded[0].boostRule == -1 && loadedBests.size() == 1 && loadedBests[0].shooting == 80.f,
          "Saved run history and records load back unchanged.");

    // Versions 1 to 4, with the last-run columns those versions wrote.
    for (int old = 1; old <= 4; ++old) {
        const auto lastRun = [&](std::ostream& out) { for (int i = 0; i < (old == 4 ? 16 : 15); ++i) out << " 7.5"; out << '\n'; };
        std::stringstream file;
        for (int i = 0; i < 9; ++i) { file << i / 3 << ' ' << i % 3 << ' ' << 10 + i; lastRun(file); }
        if (old >= 2) for (int i = 0; i < 6; ++i) { file << i; lastRun(file); }
        if (old >= 3) file << "2\n" << now - day << " 0 1 1 2 6 12 3 6\n" << now << " 0 1 1 2 9 12 3 6\n";
        goals = {};
        loaded.clear();
        loadedBests.clear();
        const bool read = readSessionFile(file, old, goals, loaded, loadedBests);
        check(read && goals[0][1] == 11 && goals[2][2] == 18 && loaded.size() == (old >= 3 ? 2u : 0u)
                  && (old < 3 || (loaded[1].goals == 9 && loaded[1].bestStreak == -1 && loadedBests.size() == 1
                                  && loadedBests[0].shooting == 75.f && loadedBests[0].streak == -1)),
              "Session files from versions 1 to 4 keep their goals and run history.");
    }

    // Optional check against a real file: set ASCEND_SESSIONS_FILE to a copy.
    if (const char* path = std::getenv("ASCEND_SESSIONS_FILE")) {
        std::ifstream file(path);
        goals = {};
        loaded.clear();
        loadedBests.clear();
        file >> version;
        const bool read = readSessionFile(file, version, goals, loaded, loadedBests);
        std::cout << "sessions v" << version << " read=" << read << " runs=" << loaded.size()
                  << " records=" << loadedBests.size() << " goals[0][1]=" << goals[0][1] << '\n';
        check(read, "The given session file loads.");
    }
}
