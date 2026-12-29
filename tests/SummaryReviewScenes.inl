// Post-training summaries: one capture per mode and state. Included in UiReviewCheck's main routine.
{
    using training::RunSummary;
    const auto base = [](int kind, const char* mode, const char* context, const char* label, const char* value) {
        RunSummary s;
        s.iconKind = kind;
        s.modeLabel = mode;
        s.tierLabel = context;
        s.headlineLabel = label;
        s.headlineValue = value;
        return s;
    };
    const auto tally = [](RunSummary& s, int goals, int attempts, int firstTry, int setups, int streak) {
        s.goals = goals;
        s.attempts = attempts;
        s.firstTryGoals = firstTry;
        s.uniqueShots = setups;
        s.bestStreak = streak;
    };
    const auto earlier = [](int goals, int attempts, int firstTry, int setups, int streak, float boost = -1.f, int rule = -1) {
        return training::SessionHistoryEntry{0, 0, 0, 0, 0, goals, attempts, firstTry, setups, streak, 10, boost, rule};
    };
    const std::vector<training::GoalHitPoint> hits{
        {0.4f, 0.5f, true, 0, 1, 1}, {0.7f, 0.6f, true, 0, 1, 1}, {0.3f, 0.8f, true, 0, 1, 1},
        {-0.65f, 0.78f, false, 0, 1, 1}, {-0.55f, 0.70f, false, 0, 1, 1}, {-0.72f, 0.86f, false, 0, 1, 1},
        {0.08f, 1.18f, false, 0, 1, 1}, {-0.12f, 1.24f, false, 0, 1, 1}, {1.14f, 0.42f, false, 0, 1, 1}};
    const auto map = [&](RunSummary& s, training::Difficulty opening) {
        s.hasHeatmap = true;
        s.sessionHeatmap = hits;
        s.commonMisses = training::summarizeMissZones(hits, 3);
        s.openingDifficulty = opening;
    };
    const auto window = [] { return ImGui::FindWindowByName("Run Summary###rl_power_shots_summary"); };
    const auto show = [&](RunSummary s, const char* file) {
        plugin.view_.lastSummary = std::move(s);
        renderFrames(4);
        const auto* sum = window();
        ok &= check(sum && sum->Active, "Run Summary window did not render.");
        ok &= check(sum && sum->Pos.x >= 0.f && sum->Pos.y >= 0.f && sum->Pos.x + sum->Size.x <= W + 1.f
                    && sum->Pos.y + sum->Size.y <= H + 1.f && sum->Size.y <= mainH + 1.f,
                    "Run Summary must fit the screen and the main menu height.");
        const auto* main = ImGui::FindWindowByName("Ascend###rl_power_shots_v4");
        ok &= check(!main || !main->Active, "Main menu must stay hidden while Run Summary is active.");
        for (const auto* child : ImGui::GetCurrentContext()->Windows)
            if (child->Active && sum && child->ParentWindow == sum) {
                ok &= check(child->ScrollMax.y <= .5f, "A Run Summary must fit without scrolling at 720p.");
            }
        dumpShot(file);
    };

    auto timed = base(0, "Shooting Accuracy", "Intermediate  |  Timed", "Goals in 10 minutes", "22 goals");
    tally(timed, 22, 31, 15, 24, 6);
    timed.isNewRecord = true;
    timed.recordValue = "22 goals";
    timed.previousValue = "19 goals";
    timed.maxSpeedKph = 116.f;
    timed.avgSpeedKph = 96.f;
    map(timed, training::Difficulty::medium);
    timed.history.previous = earlier(18, 29, 14, 22, 7);
    timed.history.windows = {{14, {6, 80, 150, 50, 100}}, {7, {3, 42, 70, 28, 50}}};
    timed.history.shooting = {71.f, 66.f, true};
    timed.history.firstTry = {68.f, 68.f, false};
    timed.history.streak = {9.f, 9.f, false};

    auto attack = base(0, "Shooting Accuracy", "Intermediate  |  Time Attack", "Time lasted", "0:48");
    attack.headlineDetail = "with 5 goals";
    attack.recordValue = "2:57";
    tally(attack, 5, 9, 3, 6, 3);
    attack.avgSpeedKph = 92.f;
    attack.maxSpeedKph = 109.f;
    map(attack, training::Difficulty::medium);
    attack.history.previous = earlier(4, 11, 2, 5, -1);
    attack.history.windows = {{3, {4, 17, 47, 6, 19}}};
    attack.history.shooting = {46.f, 46.f, false};
    attack.history.firstTry = {50.f, 40.f, true};
    attack.history.streak = {3.f, -1.f, false};

    auto survival = base(1, "Double Taps", "Intermediate  |  Survival", "Goals before running out of hearts", "12 goals");
    survival.headlineDetail = "in 3:05";
    survival.recordValue = "14 goals";
    tally(survival, 12, 16, 10, 14, 5);
    survival.boostPerAttempt = 58.f;
    survival.boostRule = 0;
    map(survival, training::Difficulty::easy);
    survival.history.previous = earlier(12, 16, 9, 14, 5, 66.f, 0);

    auto first = base(1, "Double Taps", "Beginner  |  Unlimited", "Goals scored", "1 goal");
    first.headlineDetail = "in 0:42";
    tally(first, 1, 3, 0, 2, 1);

    auto aerial = base(2, "Aerial Shots", "Advanced  |  Timed", "Goals in 5 minutes", "13 goals");
    aerial.recordValue = "15 goals";
    tally(aerial, 13, 20, 7, 12, 4);
    aerial.showShotTypes = true;
    aerial.shotTypeCounts = {3, 2, 1, 4, 0, 1, 0, 2};
    aerial.boostPerAttempt = 74.f;
    aerial.boostRule = 1;
    aerial.history.previous = earlier(8, 15, 5, 11, 3, 79.f, 1);
    aerial.history.windows = {{14, {5, 60, 130, 25, 52}}, {7, {2, 21, 40, 9, 21}}};
    aerial.history.firstTry = {64.f, 64.f, false};
    aerial.history.streak = {6.f, 6.f, false};

    auto warmup = base(1, "Double Taps", "Warmup 2 of 4  |  Intermediate", "Goals in 2 minutes", "6 goals");
    tally(warmup, 6, 9, 4, 7, 3);
    warmup.isWarmupBlock = warmup.warmupHasNext = true;
    warmup.warmupNextTitle = "Aerial Shots";
    plugin.view_.warmupPickedMinutes = 5; // From the warmup menu.
    warmup.boostPerAttempt = 43.f;
    warmup.boostRule = 0;
    map(warmup, training::Difficulty::fullGoal);
    warmup.history.previous = earlier(5, 10, 3, 7, 2, 47.f, 0);
    warmup.history.windows = {{7, {4, 18, 41, 11, 29}}};
    warmup.history.shooting = {67.f, 60.f, true};
    warmup.history.firstTry = {57.f, 43.f, true};
    warmup.history.streak = {4.f, 4.f, false};

    auto defense = base(3, "Defense", "Warmup 4 of 4  |  Intermediate", "Saves in 3 minutes", "7 saves");
    defense.outcomeNoun = "saves";
    defense.scoreRateLabel = "Save %";
    defense.isWarmupBlock = true;
    tally(defense, 7, 12, 4, 8, 4);

    auto freeplay = base(training::freeplay::glyph, "Freeplay", "", "Goals scored", "12 goals");
    freeplay.headlineDetail = "in 10:00";

    auto daily = base(7, "Daily Challenge", "Diamond", "Finish time", "28.42 s");
    daily.isNewRecord = true;
    daily.recordValue = "28.42 s";
    tally(daily, 5, 5, 5, 5, 5);

    plugin.settings_.accent = training::defaultAccent;
    plugin.view_.summaryReady = true;
    show(timed, "16_timed_summary_striker.png");
    show(attack, "24_time_attack_record.png");
    show(survival, "11_summary.png");
    show(first, "51_summary_first_run.png");
    show(aerial, "17_timed_summary_aerial.png");
    show(warmup, "18_warmup_block_summary.png");
    show(defense, "52_warmup_defense_summary.png");
    show(freeplay, "53_freeplay_summary.png");
    show(daily, "54_daily_summary.png");
    plugin.settings_.accent = 3;
    show(timed, "55_timed_summary_orange.png");
    show(aerial, "56_aerial_summary_orange.png");
    show(warmup, "57_warmup_summary_orange.png");
    show(attack, "58_time_attack_orange.png");
    show(survival, "59_survival_orange.png");
    plugin.settings_.accent = training::defaultAccent;

    const auto reopen = [&](const RunSummary& s, bool controller) {
        plugin.view_.lastSummary = s;
        plugin.view_.summaryReady = true;
        plugin.menuUsingController_ = controller;
        plugin.dismissSummaryRequested_ = false;
        plugin.pending_.reset();
        renderFrames(4);
    };
    reopen(timed, false);
    click({5.f, 5.f});
    ok &= check(plugin.dismissSummaryRequested_ && !plugin.view_.summaryReady && !plugin.pending_,
                "Clicking outside Run Summary dismisses it without starting another run.");
    reopen(timed, true);
    plugin.playStationGlyphs_ = true;
    renderFrames(2);
    dumpShot("15_summary_controller.png");
    plugin.playStationGlyphs_ = false;
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(1);
    ok &= check(plugin.dismissSummaryRequested_.load() && !plugin.view_.summaryReady,
                "Controller Back on Run Summary must dismiss summary.");

    // Between warmup modes Cross advances once the summary has settled, Triangle does nothing, Circle or Escape opens Home,
    // and Square gives that mode the minutes picked in the warmup menu again, without leaving warmup or losing progress.
    reopen(warmup, true);
    plugin.summaryOpenedAt_ = ImGui::GetTime();
    plugin.menuPadEvents_ = training::menuAccept;
    renderFrames(1);
    ok &= check(plugin.view_.summaryReady && !plugin.dismissSummaryRequested_ && !plugin.pending_,
                "A jump press left over from play must not skip a warmup summary.");
    plugin.menuPadEvents_ = training::menuMaps;
    renderFrames(1);
    ok &= check(plugin.view_.summaryReady && !plugin.dismissSummaryRequested_ && !plugin.pending_,
                "An air-roll press left over from play must not extend a warmup summary before it settles.");
    plugin.summaryOpenedAt_ -= 1.;
    plugin.playStationGlyphs_ = true;
    renderFrames(2);
    dumpShot("60_warmup_summary_controller.png");
    plugin.menuPadEvents_ = training::menuPlay;
    renderFrames(1);
    ok &= check(plugin.view_.summaryReady && !plugin.pending_, "Triangle does nothing on a warmup summary.");
    plugin.menuPadEvents_ = training::menuMaps;
    renderFrames(1);
    ok &= check(plugin.pending_ == AscendTraining::Action::extendWarmup
                && plugin.dismissSummaryRequested_ && !plugin.view_.summaryReady,
                "Square on a warmup summary extends that mode for the chosen minutes.");

    // The last block's summary has it too.
    plugin.view_.warmupPickedMinutes = 1;
    reopen(defense, true);
    plugin.summaryOpenedAt_ -= 1.;
    plugin.menuPadEvents_ = training::menuMaps;
    renderFrames(1);
    ok &= check(plugin.pending_ == AscendTraining::Action::extendWarmup
                && plugin.dismissSummaryRequested_ && !plugin.view_.summaryReady,
                "Square on the final warmup summary extends that mode without restarting the whole warmup.");
    plugin.view_.warmupPickedMinutes = 15;

    auto longNextWarmup = warmup;
    longNextWarmup.warmupNextTitle = "The Benchmark";
    reopen(longNextWarmup, true);
    dumpShot("60a_warmup_summary_long.png");
    plugin.view_.warmupPickedMinutes = 5;
    plugin.summaryOpenedAt_ -= 1.;
    plugin.playStationGlyphs_ = false;
    plugin.menuPadEvents_ = training::menuAccept;
    renderFrames(1);
    ok &= check(plugin.pending_ == AscendTraining::Action::advanceWarmup && plugin.dismissSummaryRequested_
                && !plugin.view_.summaryReady, "Cross on a warmup summary requests the next mode.");
    for (const auto exit : {training::menuBack, training::menuEscape}) {
        reopen(warmup, true);
        plugin.menuPage_ = AscendTraining::MenuPage::shooting;
        plugin.view_.warmupActive = true;
        plugin.menuPadEvents_ = exit;
        renderFrames(3);
        ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::home && !plugin.pending_ && !plugin.view_.summaryReady,
                    "Leaving a warmup summary opens Home.");
        plugin.view_.warmupActive = false;
    }

    // The mouse works it too.
    reopen(defense, false);
    if (const auto* sum = window()) {
        click({sum->Pos.x + sum->Size.x * .5f + 6.f, sum->Pos.y + sum->Size.y - 39.f});
        ok &= check(plugin.pending_ == AscendTraining::Action::extendWarmup
                    && plugin.dismissSummaryRequested_ && !plugin.view_.summaryReady,
                    "Clicking more minutes extends the active warmup mode.");
    }
    plugin.menuUsingController_ = false;
    plugin.dismissSummaryRequested_ = false;
    plugin.pending_.reset();
    plugin.resetMenuFocus_ = true;
    renderFrames(2);
}
