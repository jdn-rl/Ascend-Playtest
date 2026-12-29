// The Stats tab at the size players see it. Included by UiReviewCheck.cpp after its 1080p captures.
{
    using training::StatsSession;
    plugin.settings_.accent = training::defaultAccent;
    plugin.menuPage_ = AscendTraining::MenuPage::stats;
    plugin.view_.summaryReady = false;
    plugin.statsTab_ = 1;
    plugin.statsRange_ = 1;
    plugin.statsChoice_ = {};
    plugin.view_.stats = std::make_shared<const std::vector<StatsSession>>();
    captureAccent("stats_empty.png");
    ok &= check(plugin.statsReport_.everRuns == 0, "An empty history shows the empty state.");

    std::vector<StatsSession> runs;
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    std::mt19937 rng{7};
    for (int daysAgo = 58; daysAgo >= 0; --daysAgo) {
        if (daysAgo % 3 == 1) continue;
        StatsSession s;
        const int attempts = 14 + static_cast<int>(rng() % 22);
        const int goals = attempts * (34 + (58 - daysAgo) / 2 + static_cast<int>(rng() % 12)) / 100;
        s.run = {now - daysAgo * 86400 - 3600, daysAgo % 5 == 0 ? 1 : 0, daysAgo % 2, daysAgo % 4, 1, goals, attempts,
                 goals / 2, attempts * 2 / 3, 3 + daysAgo % 4, 5, -1.f, -1};
        s.moving = 2;
        s.variance = 1;
        s.seconds = attempts * 11;
        for (int g = 0; g < goals; ++g) ++s.goals[rng() % 9];
        runs.push_back(s);
    }
    plugin.view_.stats = std::make_shared<const std::vector<StatsSession>>(runs);
    plugin.view_.timedBestGoals[0][0] = 41;
    plugin.view_.bestTimeAttackDuration[0][1] = 93.;
    captureAccent("stats_striker.png");
    ok &= check(plugin.statsReport_.now.runs > 5 && plugin.statsReport_.shootingChange, "A month of runs compares with the month before.");
    {
        // The lower half: recent runs, records and the setups that go worst.
        const auto kept = plugin.areaLog_;
        training::PackCatalog pool; // Read from the shot packs in the plugin.
        for (auto& tier : pool) tier.push_back({{0.f, -2000.f, 17.f}, {0.f, 0.f, 93.f}, {}, 0, 16384, 0, "DEMO", 1});
        training::benchmark::setPowerPool(pool);
        for (int i = 0; i < 60; ++i) {
            training::areas::add(plugin.areaLog_, "power-shots", i % 3, {now - i, i % 4 == 0});
            training::areas::add(plugin.areaLog_, "redirects", i % 3, {now - i, i % (2 + i % 3) == 0});
        }
        ++plugin.areaRevision_;
        renderFrames(3, 5000.f);
        captureAccent("stats_striker_lower.png");
        plugin.areaLog_ = kept;
        ++plugin.areaRevision_;
        renderFrames(3, 0.f);
    }
    plugin.statsTab_ = 2;
    captureAccent("stats_double_taps.png");
    plugin.statsTab_ = 1;
    plugin.statsRange_ = 3;
    captureAccent("stats_all_time.png");
    plugin.statsRange_ = 0;
    plugin.statsChoice_ = {4, 3, 0, 0};
    captureAccent("stats_no_match.png");
    ok &= check(plugin.statsReport_.now.runs == 0 && plugin.statsReport_.everRuns > 0, "A filter without runs is not an empty history.");
    plugin.statsChoice_ = {};

    // The modes without scored runs.
    namespace activity = training::activity;
    using activity::Kind;
    plugin.view_.activity = std::make_shared<const std::vector<activity::Entry>>();
    plugin.statsRange_ = 1;
    plugin.statsTab_ = 7;
    captureAccent("stats_lab_empty.png");
    ok &= check(!plugin.activityReport_.ever, "A mode never played shows its empty state.");
    std::vector<activity::Entry> played;
    for (int daysAgo = 58; daysAgo >= 0; --daysAgo) {
        if (daysAgo % 4 == 1) continue;
        const auto time = now - daysAgo * 86400;
        const auto tries = [&](Kind kind, const char* what, int tier, int percent) {
            const int tried = 4 + static_cast<int>(rng() % 6);
            activity::add(played, time, kind, what, tier, tried * std::min(95, percent + (58 - daysAgo) / 3) / 100, tried);
        };
        for (int i = 0; i < 5; ++i) tries(Kind::defense, activity::attackIds[static_cast<std::size_t>(i)], daysAgo % 3, 30 + 9 * i);
        tries(Kind::defense, activity::live, 2, 25);
        for (std::size_t i = 0; i < 9; ++i) tries(Kind::lab, ascend::lab::path[i * 2].id, 0, 22 + 6 * static_cast<int>(i));
        for (std::size_t i = 0; i < 5; ++i) tries(Kind::horse, ascend::lab::path[i * 3].id, 0, 35 + 7 * static_cast<int>(i));
        activity::add(played, time, Kind::horse, activity::game, 0, daysAgo % 3 != 0, 1);
        activity::add(played, time, Kind::freeplay, activity::any, 0, 9 + static_cast<int>(rng() % 9), 0, 640.);
        for (const auto kind : {Kind::defense, Kind::horse, Kind::lab}) activity::add(played, time, kind, activity::any, 0, 0, 0, 700.);
    }
    plugin.view_.activity = std::make_shared<const std::vector<activity::Entry>>(played);
    for (const auto& [tab, file] : {std::pair{3, "stats_aerial.png"}, {4, "stats_defense.png"}, {5, "stats_freeplay.png"}, {6, "stats_horse.png"}, {7, "stats_lab.png"}}) {
        if ((tab == 4 && !training::modeOffered(3)) || (tab == 6 && training::sharableMode())) continue;
        plugin.statsTab_ = tab;
        captureAccent(file);
        ok &= check(plugin.statsTab_ == tab && (tab == 3 || (plugin.activityReport_.now.days > 10 && activity::change(plugin.activityReport_).has_value() == (tab != 5))),
                    "Each mode's month compares with the month before.");
    }
    plugin.statsTab_ = 0;
    captureAccent("stats_practice_time.png");
    plugin.statsTab_ = 1;
    plugin.statsRange_ = 0;

    // L2 and R2 step the range, and every control can be reached.
    plugin.menuUsingController_ = true;
    plugin.statsFiltersOpen_ = true;
    plugin.menuPadEvents_ = training::menuFavoriteArenas;
    captureAccent("stats_controller.png");
    ok &= check(plugin.statsRange_ == 1, "R2 moves to the next time range.");
    ok &= check(std::ranges::count_if(plugin.menuFocus_.items, [](const auto& item) { return item.content; }) >= 11,
                "Tabs, ranges and filters all take controller focus.");

    plugin.statsFiltersOpen_ = false;

    // All Stats in a run summary.
    plugin.menuPage_ = AscendTraining::MenuPage::shooting;
    plugin.statsTab_ = 0;
    training::RunSummary summary;
    summary.iconKind = 1;
    summary.modeLabel = "Double Taps";
    summary.headlineLabel = "Goals scored";
    summary.headlineValue = "6 goals";
    summary.goals = 6;
    summary.attempts = 14;
    plugin.view_.lastSummary = summary;
    plugin.view_.summaryReady = true;
    captureAccent("stats_summary_button.png");
    plugin.menuPadEvents_ = training::menuMaps;
    renderFrames(3);
    ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::stats && plugin.statsTab_ == 2 && !plugin.view_.summaryReady,
                "All Stats opens the Stats tab on the mode just played.");
    plugin.menuUsingController_ = false;
}
