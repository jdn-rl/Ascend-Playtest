// The Stats tab: its saved file and every number on the page. Included inside TrainingTests.cpp's main routine.
{
    namespace fs = std::filesystem;
    constexpr std::int64_t now = 200000000, day = 86400;
    const auto run = [&](double daysAgo, int goals, int attempts, int firstTry, int setups, int tier = 1, int exercise = 0) {
        StatsSession s;
        s.run = {now - static_cast<std::int64_t>(daysAgo * day), exercise, tier, 0, 2, goals, attempts, firstTry, setups, 3, 0, -1.f, -1};
        s.moving = 0; s.variance = 1; s.seconds = 120;
        s.goals[4] = goals;
        return s;
    };

    // File round trip, interrupted writes, the backup, and a file from a newer version.
    const auto folder = fs::temp_directory_path() / "ascend-stats-tests";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto file = folder / "AscendStats.txt", backup = folder / "AscendStats.bak";
    const std::vector saved{run(2, 6, 10, 3, 5), run(1, 4, 10, 2, 5)};
    const auto save = [&](const fs::path& path, const std::vector<StatsSession>& sessions, std::size_t cut = 0) {
        std::ostringstream text;
        writeStats(text, sessions);
        auto out = text.str();
        if (cut) out.resize(out.size() - cut);
        std::ofstream(path, std::ios::binary) << out;
    };
    check(loadStats(file, backup).sessions.empty() && !loadStats(file, backup).recovered, "A first start has no stats and reports no damage.");
    save(file, saved);
    auto loaded = loadStats(file, backup);
    check(loaded.sessions.size() == 2 && !loaded.recovered && loaded.sessions[1].run.goals == 4 && loaded.sessions[0].goals[4] == 6
              && loaded.sessions[0].seconds == 120 && loaded.sessions[0].variance == 1, "Stats survive a save and a load.");
    save(backup, saved);
    save(file, {saved[0], saved[1], run(0, 1, 5, 1, 2)}, 60); // The power went out halfway through a write.
    loaded = loadStats(file, backup);
    check(loaded.recovered && loaded.sessions.size() == 2 && !fs::exists(file) && fs::exists(folder / "AscendStats.damaged"),
          "A cut-off file falls back to what is readable and is set aside.");
    loaded = loadStats(file, backup);
    check(loaded.recovered && loaded.sessions.size() == 2, "The backup alone brings the history back.");
    std::ofstream(file) << "AscendStats 99\nsomething new\n";
    loaded = loadStats(file, backup);
    check(loaded.readOnly && fs::exists(file), "A file from a newer version is left alone.");
    {
        // The plugin's own writer keeps the previous good file as the backup.
        fs::remove(file); fs::remove(backup);
        save(file, {saved[0]});
        SaveWriter writer;
        writer.enqueue(SaveFile::stats, file, [saved](std::ostream& out) { writeStats(out, saved); });
        writer.flushAndStop();
        std::vector<StatsSession> before, after;
        std::ifstream a(file), b(backup);
        check(readStats(a, after) == StatsRead::complete && after.size() == 2 && readStats(b, before) == StatsRead::complete
                  && before.size() == 1 && !writer.takeFailures(), "Saving keeps the previous file as a backup.");
    }
    fs::remove_all(folder);

    // Older history is imported once and never twice.
    std::vector<StatsSession> merged{saved[0]};
    SessionHistoryEntry broken = saved[0].run;
    broken.goals = 50;
    check(mergeOlderHistory(merged, {saved[0].run, saved[1].run, broken}) == 1 && merged.size() == 2
              && mergeOlderHistory(merged, {saved[0].run, saved[1].run}) == 0 && merged[1].moving == -1,
          "Runs from the 90-day history are added once, and impossible ones are dropped.");

    // Pooled rates: 1 of 10 and 9 of 10 and 30 of 40 is 40 of 60, not the average of three percentages.
    const StatsFilter striker{};
    auto report = statsReport(std::vector{run(1, 1, 10, 1, 5), run(2, 9, 10, 4, 5), run(3, 30, 40, 10, 20)}, striker, 7, now);
    check(report.now.goals == 40 && std::abs(*report.now.shooting() - 66.667f) < .01f && report.now.seconds == 360 && report.now.placed == 40,
          "Shooting percentage pools every attempt.");
    check(report.trend.size() == 7 && report.recent.size() == 3 && report.recent[0].run.goals == 1, "Runs land in their day and the newest is listed first.");
    int trendAttempts = 0;
    for (const auto& p : report.trend) trendAttempts += p.totals.attempts;
    check(trendAttempts == 60, "The trend holds every attempt once.");
    check(!statsReport(std::vector{run(1, 2, 4, 1, 2)}, striker, 7, now).now.shooting(), "A handful of attempts shows no percentage.");

    // Moving up a difficulty must not read as getting worse.
    const std::vector harder{run(10, 45, 50, 20, 25, 0), run(10, 10, 50, 5, 25, 2), run(1, 9, 10, 4, 5, 0), run(1, 20, 90, 10, 45, 2)};
    report = statsReport(harder, striker, 7, now);
    check(report.shootingChange && *report.shootingChange > 1.f && *report.shootingChange < 3.f,
          "Periods are compared on the same settings.");
    check(!statsReport(harder, striker, 0, now).shootingChange, "All time has nothing earlier to compare with.");
    check(!statsReport(std::vector{run(1, 9, 30, 4, 12, 0), run(10, 9, 30, 4, 12, 2)}, striker, 7, now).shootingChange,
          "Different settings are never compared with each other.");

    auto filter = striker;
    filter.tier = 2;
    report = statsReport(harder, filter, 7, now);
    check(report.now.attempts == 90 && report.everRuns == 4, "Filters narrow the runs and still know the history isn't empty.");
    filter.exercise = 1;
    check(!statsReport(harder, filter, 0, now).everRuns, "Each mode has its own history.");
    check(statsReport(std::vector{run(500, 5, 10, 3, 6), run(1, 5, 10, 3, 6)}, striker, 0, now).now.runs == 2, "All time reaches past 90 days.");
    check(goalZone(-1.f, 1.f) == 0 && goalZone(1.f, 1.f) == 2 && goalZone(0.f, .5f) == 4 && goalZone(-.9f, 0.f) == 6 && goalZone(1.f, 0.f) == 8,
          "Goal zones read left to right from the top.");
}
