// Run summaries, warmup routines and the Daily Challenge. Included by AscendTraining.cpp.

namespace {
std::string goalCount(int count, bool saves = false)
{
    return std::to_string(count) + (saves ? " save" : " goal") + (count == 1 ? "" : "s");
}

std::string clockText(double seconds)
{
    const int total = std::max(0, static_cast<int>(std::lround(seconds)));
    char text[24];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

std::string minutesText(int minutes)
{
    return std::to_string(minutes) + (minutes == 1 ? " minute" : " minutes");
}
}

// Double Taps and Aerial Shots only. Ground shots barely use boost, so the number says little there.
void AscendTraining::SummarizeBoost(training::RunSummary& summary, const Settings& settings, int slot) const
{
    if (defense_ || (slot != 1 && slot != 2)) return;
    const bool unlimited = settings.boostUnlimited(slot);
    const int attempts = unlimited ? unlimitedBoostAttempts_ : sessionBoostAttempts_;
    if (attempts <= 0) return;
    summary.boostPerAttempt = static_cast<float>(100. * (unlimited ? unlimitedBoostUsed_ : sessionBoostUsedSum_) / attempts);
    summary.boostRule = unlimited ? 0 : settings.boostRealistic(slot) ? 2 : 1;
}

void AscendTraining::CompareWithHistory(training::RunSummary& summary, training::SessionKey key, int minutes)
{
    if (summary.attempts <= 0) return;
    summary.history = training::recordSession(sessionHistory_, sessionBests_,
        {static_cast<std::int64_t>(std::time(nullptr)), key.exercise, key.tier, key.mode, key.opening,
         summary.goals, summary.attempts, summary.firstTryGoals,
         summary.uniqueShots > 0 ? summary.uniqueShots : summary.attempts,
         summary.bestStreak, minutes, summary.boostPerAttempt, summary.boostRule});
    SaveSessionHistory();

    AddStatsRun(sessionHistory_.back(), summary.elapsedSeconds);
}

void AscendTraining::AddStatsRun(const training::SessionHistoryEntry& run, double warmupSeconds)
{
    runInStats_ = true;
    training::StatsSession saved{run};
    const auto& played = warmup_.active ? warmup_.currentSettings : attemptSettings_;
    saved.moving = played.difficulty == training::Difficulty::fullGoal ? 0 : static_cast<int>(played.movingBarrier);
    saved.variance = true;
    saved.seconds = static_cast<int>(std::lround(warmup_.active ? warmupSeconds : sessionPlayedSeconds_));
    for (const auto& hit : sessionHeatmapHits_) if (hit.scored) ++saved.goals[training::goalZone(hit.x, hit.z)];
    stats_.push_back(saved);
    SaveStats();
}

// Leaving for a match, another playlist or the desktop ends a run without a summary. Its shots still count.
void AscendTraining::RecordUnfinishedRun()
{
    const auto phase = progress_.playlist.phase();
    const auto& s = attemptSettings_;
    if (runInStats_ || defense_ || dailyActive_ || warmup_.active || s.benchmark || s.trial || s.filteredAerial()
        || sessionAttempts_ <= 0 || (phase != training::Phase::shooting && phase != training::Phase::afterGoal)) return;
    AddStatsRun({static_cast<std::int64_t>(std::time(nullptr)), s.exerciseIndex(), s.tier, s.mode, training::goalSlot(s.difficulty, s.movingBarrier),
                 progress_.goals, std::max(sessionAttempts_, progress_.goals), sessionFirstTryGoals_,
                 std::max(sessionUniqueShots_, sessionFirstTryGoals_), std::max(sessionBestStreak_, progress_.streak),
                 s.mode == 1 ? training::clampTimedMinutes(s.timedMinutes) : 0}, 0.);
}

void AscendTraining::BeginSessionStats()
{
    runInStats_ = false;
    progress_.goals = 0;
    progress_.streak = 0;
    progress_.streakRecords = {};
    sessionAttempts_ = 0;
    sessionFirstTryGoals_ = 0;
    sessionUniqueShots_ = 0;
    attemptCountedUnique_ = false;
    sessionBestStreak_ = 0;
    for (std::size_t tier = 0; tier < runStartStreaks_.size(); ++tier) {
        std::copy_n(progress_.bestStreak[tier], training::goalSlots, runStartStreaks_[tier].begin());
        std::copy_n(progress_.bestSurvival[tier], training::goalSlots, runStartSurvival_[tier].begin());
    }
    timedRecordAnnounced_ = false;
    sessionMaxSpeedKph_ = 0.f;
    sessionSpeedSumKph_ = 0.0;
    sessionSpeedCount_ = 0;
    firstTryAvailable_ = true;
    sessionHeatmapHits_.clear();
    sessionFloorBounces_ = 0;
    sessionShotTypes_.fill(0);
    sessionBoostUsedSum_ = 0.0;
    sessionStartBoostSum_ = 0.0;
    sessionBoostAttempts_ = 0;
    unlimitedBoostAttempts_ = 0;
    unlimitedBoostUsed_ = 0.;
    attemptPrevBoost_ = 1.f;
    attemptBoostTracking_ = false;
    sessionStartedAt_ = std::chrono::steady_clock::now();
    sessionPlayedSeconds_ = 0.;
    timeAttackElapsed_ = 0.0;
    progress_.summaryReady = false;
    progress_.timeAttackDeltaAmount = 0.f;
    progress_.timeAttackDeltaUntil = {};
    progress_.timeAttackBonusFlags = 0;
    progress_.survivalHeartEventUntil = {};
    progress_.survivalHeartGained = false;
    survivalRecordShown_ = false;
}

void AscendTraining::FinalizeSessionSummary(int iconKind, const std::string& modeLabel, const std::string& tierLabel,
                                          const std::string& headlineLabel, const std::string& headlineValue,
                                          bool isNewRecord, bool openSummaryMenu)
{
    training::RunSummary s;
    s.iconKind = iconKind;
    s.modeLabel = modeLabel;
    s.tierLabel = tierLabel;
    s.headlineLabel = headlineLabel;
    s.headlineValue = headlineValue;
    s.isNewRecord = isNewRecord;
    s.goals = progress_.goals;
    s.attempts = std::max(sessionAttempts_, progress_.goals);
    s.firstTryGoals = sessionFirstTryGoals_;
    s.uniqueShots = std::max(sessionUniqueShots_, sessionFirstTryGoals_);
    s.bestStreak = std::max(sessionBestStreak_, progress_.streak);
    s.maxSpeedKph = sessionMaxSpeedKph_;
    s.avgSpeedKph = sessionSpeedCount_ > 0 ? static_cast<float>(sessionSpeedSumKph_ / sessionSpeedCount_) : 0.f;
    s.elapsedSeconds = progress_.finishTime > 0 ? progress_.finishTime
        : !defense_ && attemptSettings_.mode == 2 ? timeAttackElapsed_
        : std::chrono::duration<double>(std::chrono::steady_clock::now() - sessionStartedAt_).count();
    const bool shootingRun = !defense_ && !dailyActive_ && iconKind >= 0 && iconKind <= 2;
    const int mode = attemptSettings_.mode;
    const int opening = training::goalSlot(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
    if (shootingRun) {
        SummarizeBoost(s, attemptSettings_, iconKind);
        s.showShotTypes = attemptSettings_.aerial();
        s.shotTypeCounts = sessionShotTypes_;
        s.openingDifficulty = attemptSettings_.difficulty;
        s.openingTarget = training::targetUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
        s.blockerColor = blockerColor_;
        s.customBlockerColor = customBlockerColor_;
        if (!attemptSettings_.aerial() && !attemptSettings_.trial) {
            s.hasHeatmap = !sessionHeatmapHits_.empty();
            s.sessionHeatmap = sessionHeatmapHits_;
            s.commonMisses = training::summarizeMissZones(s.sessionHeatmap, 3);
        }
    }
    // Filtered setups and review trials aren't the same test, so they have no record.
    if (shootingRun && !attemptSettings_.filteredAerial() && !attemptSettings_.trial) {
        const int tier = attemptSettings_.recordTier();
        if (mode == 1) s.recordValue = goalCount(timedBestGoals_[iconKind][attemptSettings_.tier]);
        else if (mode == 2) s.recordValue = clockText(progress_.bestTimeAttackDuration[tier][opening]);
        else if (mode == 3) {
            s.recordValue = goalCount(progress_.bestSurvival[tier][opening]);
            if (isNewRecord && runStartSurvival_[tier][opening] > 0)
                s.previousValue = goalCount(runStartSurvival_[tier][opening]);
        }
    }

    if (!defense_ && !dailyActive_ && !warmup_.active && !attemptSettings_.filteredAerial() && attemptSettings_.mode > 0
        && iconKind >= 0 && iconKind <= 2) {
        previousRunHeatmaps_[attemptSettings_.previousRunIndex()] =
            std::make_shared<const std::vector<training::GoalHitPoint>>(sessionHeatmapHits_);
        previousRunResults_[attemptSettings_.previousRunIndex()] = {s.goals, s.elapsedSeconds, true};
        SaveHeatmap();
    }
    if (shootingRun && !attemptSettings_.filteredAerial() && !attemptSettings_.trial && !warmup_.active) {
        CompareWithHistory(s, {iconKind, attemptSettings_.tier, mode, opening},
                           mode == 1 ? training::clampTimedMinutes(attemptSettings_.timedMinutes) : 0);
        if (mode == 0) { // Unlimited streaks have their own saved record, the one the HUD shows.
            const int tier = attemptSettings_.recordTier(), before = runStartStreaks_[tier][opening];
            const int best = std::max(progress_.bestStreak[tier][opening], s.bestStreak);
            s.history.streak = {static_cast<float>(best), static_cast<float>(before), before > 0 && best > before};
        }
    }
    progress_.lastSummary = std::move(s);
    progress_.summaryReady = true;
    if (openSummaryMenu && !menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}

void AscendTraining::CompleteTimedSession(int volume)
{
    if (warmup_.active) {
        CompleteWarmupBlock(volume);
        return;
    }
    const int ex = std::clamp(attemptSettings_.exerciseIndex(), 0, 2);
    const int tier = std::clamp(attemptSettings_.tier, 0, 2);
    const int mins = training::clampTimedMinutes(attemptSettings_.timedMinutes);
    const int previousBest = timedBestGoals_[ex][tier];
    bool newPB = false;
    if (!attemptSettings_.filteredAerial() && progress_.goals > timedBestGoals_[ex][tier]) {
        timedBestGoals_[ex][tier] = progress_.goals;
        newPB = true;
    }
    if (newPB && !timedRecordAnnounced_) {
        training::playMenuSound(training::MenuSound::newRecord, volume);
    } else {
        training::playMenuSound(training::MenuSound::accept, volume);
    }

    timedSessionRemaining_ = 0.f;
    timedSessionStarted_ = false;
    timedFinalShotActive_ = false;
    progress_.timedRemaining = 0.f;
    progress_.timedFinalShotActive = false;
    progress_.playlist.finish();
    RestoreMenuBinds();
    RestoreFreePlayBindings();
    progress_.message = "Timed session complete.";

    FinalizeSessionSummary(attemptSettings_.exerciseIndex(), attemptSettings_.title(),
        std::string(attemptSettings_.tierLabel()) + "  |  Timed", "Goals in " + minutesText(mins),
        goalCount(progress_.goals), newPB, true);
    if (newPB && previousBest > 0) progress_.lastSummary.previousValue = goalCount(previousBest);
    SaveSessionHistory(); // A best can change in a run without attempts to compare.
}

void AscendTraining::CompleteTimeAttackRun(int volume)
{
    if (warmup_.active) {
        CompleteWarmupBlock(volume);
        return;
    }
    const int tier = attemptSettings_.recordTier();
    const int opening = training::goalSlot(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
    const double survived = std::max(0.0, timeAttackElapsed_);
    const double previousBest = progress_.bestTimeAttackDuration[tier][opening];
    const bool newPB = survived > previousBest;
    if (newPB) {
        progress_.bestTimeAttack[tier][opening] = progress_.goals;
        progress_.bestTimeAttackDuration[tier][opening] = survived;
        training::playMenuSound(training::MenuSound::newRecord, volume);
    } else {
        training::playMenuSound(training::MenuSound::accept, volume);
    }
    if (newPB) {
        const auto path = settingsPath_.parent_path() / "BetterTraining-records.txt";
        const auto staged = settingsPath_.parent_path() / "BetterTraining-records.tmp";
        std::ofstream records(staged);
        const auto write = [&](int t, int b) {
            records << progress_.bestStreak[t][b] << ' ' << std::setprecision(17)
                    << progress_.legacyTimedBest[t][b] << ' '
                    << progress_.bestTimeAttack[t][b] << ' '
                    << progress_.bestSurvival[t][b] << ' ' << progress_.bestTime[t][b] << ' '
                    << progress_.bestTimeAttackDuration[t][b] << ' ' << progress_.bestSurvivalDuration[t][b] << '\n';
        };
        // The barriers' rows first, as older files have them. The targets' rows follow all of those.
        for (int t = 0; t < training::recordTierCount; ++t)
            for (int b = 0; b < 4; ++b) write(t, b);
        for (int t = 0; t < training::recordTierCount; ++t)
            for (int b = 4; b < training::goalSlots; ++b) write(t, b);
        records.close();
        std::error_code error;
        if (records) std::filesystem::rename(staged, path, error);
    }
    progress_.playlist.finish();
    RestoreMenuBinds();
    RestoreFreePlayBindings();
    progress_.message = "Time Attack finished.";
    FinalizeSessionSummary(attemptSettings_.exerciseIndex(), attemptSettings_.title(),
        std::string(attemptSettings_.tierLabel()) + "  |  Time Attack",
        "Time lasted", clockText(survived), newPB, true);
    progress_.lastSummary.headlineDetail = "with " + goalCount(progress_.goals);
    if (newPB && previousBest > 0.) progress_.lastSummary.previousValue = clockText(previousBest);
}

void AscendTraining::CompleteSurvivalRun()
{
    if (warmup_.active) {
        int volume;
        { std::lock_guard lock(uiMutex_); volume = settings_.menuVolume; }
        CompleteWarmupBlock(volume);
        return;
    }
    const int tier = attemptSettings_.recordTier();
    const int opening = training::goalSlot(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
    const double lasted = std::max(0.0, std::chrono::duration<double>(std::chrono::steady_clock::now() - sessionStartedAt_).count());
    if (progress_.goals >= progress_.bestSurvival[tier][opening]) {
        progress_.bestSurvival[tier][opening] = progress_.goals;
        progress_.bestSurvivalDuration[tier][opening] = lasted;
    }
    if (progress_.playlist.count() && InPractice()) PlaceShot(progress_.playlist.shot(), attemptSettings_);
    progress_.playlist.finish();
    RestoreMenuBinds();
    RestoreFreePlayBindings();
    FinalizeSessionSummary(attemptSettings_.exerciseIndex(), attemptSettings_.title(),
        std::string(attemptSettings_.tierLabel()) + "  |  Survival",
        "Goals before running out of hearts", goalCount(progress_.goals), survivalRecordShown_, true);
    progress_.lastSummary.headlineDetail = "in " + clockText(lasted);
    saveWriter_.enqueue(training::SaveFile::records, settingsPath_.parent_path() / "BetterTraining-records.txt",
        [streak = progress_.bestStreak, legacy = progress_.legacyTimedBest,
         attack = progress_.bestTimeAttack, survival = progress_.bestSurvival,
         attackDuration = progress_.bestTimeAttackDuration, survivalDuration = progress_.bestSurvivalDuration,
         time = progress_.bestTime](std::ostream& records) {
            for (int t = 0; t < training::recordTierCount; ++t)
                for (int b = 0; b < 4; ++b)
                    records << streak[t][b] << ' ' << std::setprecision(17) << legacy[t][b] << ' '
                            << attack[t][b] << ' ' << survival[t][b] << ' ' << time[t][b] << ' '
                            << attackDuration[t][b] << ' ' << survivalDuration[t][b] << '\n';
        });
}

namespace {
constexpr std::array warmupTargetNames{"Striker", "Double Taps", "Aerial Shots", "Defense", "Ground Game", "Offense",
    "Freeplay", "Rings", "The Benchmark", "Bot Matches", "Workshop", "Aim Trainer"};

const char* warmupTargetName(int target)
{
    return warmupTargetNames.at(std::clamp(target, 0, static_cast<int>(warmupTargetNames.size()) - 1));
}
} // namespace

void AscendTraining::CompleteWarmupBlock(int volume)
{
    if (!warmup_.active || warmup_.index >= warmup_.queue.size()) {
        warmup_.active = false;
        return;
    }
    const auto block = warmup_.queue[warmup_.index];
    if (block.target == training::freeplay::warmupTarget) {
        if (freeplay_) FinishFreeplay(volume);
        return;
    }
    if (block.target == training::rings::warmupTarget) {
        if (rings_) FinishRings(volume);
        return;
    }
    if (block.target == training::aimWarmupTarget) {
        if (freestyle_ && freestyle_->aim) FinishAim(volume);
        return;
    }
    if (block.target == training::workshopWarmupTarget) {
        FinishWorkshopBlock(volume);
        return;
    }
    const bool hasNext = warmup_.index + 1 < warmup_.queue.size();

    if (block.target == training::benchmark::warmupTarget) {
        const auto benchmark = BenchmarkSoFar();
        training::RunSummary s;
        s.iconKind = training::benchmark::glyph;
        s.modeLabel = "The Benchmark";
        s.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size());
        s.outcomeNoun = "goals";
        s.scoreRateLabel = "Make %";
        s.headlineLabel = "Made in " + minutesText(block.minutes);
        s.goals = warmup_.benchmarkGoals + benchmark.goals();
        s.attempts = std::max(warmup_.benchmarkAttempts + benchmark.attempts(), s.goals);
        s.headlineValue = goalCount(s.goals);
        s.bestStreak = std::max({warmup_.benchmarkBestStreak, benchmark.bestStreak(), sessionBestStreak_, progress_.streak});
        if (s.attempts > 0)
            s.headlineDetail = std::to_string(s.goals) + " of " + std::to_string(s.attempts) + " attempts";
        s.elapsedSeconds = std::clamp(block.minutes * 60.0 - warmup_.remaining, 0.0, block.minutes * 60.0);
        s.isWarmupBlock = true;
        s.warmupHasNext = hasNext;
        if (hasNext) s.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        warmupResetServer_ = hasNext && warmup_.queue[warmup_.index + 1].target == training::freeplay::warmupTarget
            ? serverAddress_ : 0;
        training::playMenuSound(training::MenuSound::accept, volume);
        progress_.message = hasNext ? "Warmup block complete!" : "Warmup complete!";
        warmup_.awaitingSummary = true;
        warmup_.pendingCleanup = true;
        progress_.lastSummary = std::move(s);
        progress_.summaryReady = true;
        if (!menuOpen_) {
            SuppressMenuBinds();
            cvarManager->executeCommand("togglemenu rl_power_shots", false);
        }
        return;
    }

    if (block.target == training::bot_match::warmupTarget) {
        const int size = std::clamp(block.playMode, 0, 2);
        const int rank = std::clamp(block.tier, 0, 7);
        int blue = botMatch_ ? botMatch_->blueScore : 0;
        int orange = botMatch_ ? botMatch_->orangeScore : 0;
        if (botMatch_ && botMatch_->server) {
            if (auto server = gameWrapper->GetGameEventAsServer(); server && server.memory_address == botMatch_->server) {
                auto teams = server.GetTeams();
                if (teams.Count() >= 2) {
                    blue = teams.Get(0).GetScore();
                    orange = teams.Get(1).GetScore();
                }
            }
        }
        training::RunSummary s;
        s.iconKind = training::bot_match::glyph;
        s.modeLabel = "Bot Matches";
        s.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size())
            + "  |  " + training::bot_match::sizeNames[size] + "  |  " + training::bot_match::rankNames[rank];
        s.outcomeNoun = "goals";
        s.headlineLabel = "Score in " + minutesText(block.minutes);
        s.headlineValue = std::to_string(blue) + " - " + std::to_string(orange);
        s.headlineDetail = blue > orange ? "Ahead" : blue < orange ? "Behind" : "Tied";
        s.goals = blue;
        s.elapsedSeconds = std::clamp(block.minutes * 60.0 - warmup_.remaining, 0.0, block.minutes * 60.0);
        s.isWarmupBlock = true;
        s.warmupHasNext = hasNext;
        if (hasNext) s.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        warmupResetServer_ = 0;
        training::playMenuSound(training::MenuSound::accept, volume);
        progress_.message = hasNext ? "Warmup block complete!" : "Warmup complete!";
        warmup_.awaitingSummary = true;
        warmup_.pendingCleanup = true;
        progress_.lastSummary = std::move(s);
        progress_.summaryReady = true;
        if (!menuOpen_) {
            SuppressMenuBinds();
            cvarManager->executeCommand("togglemenu rl_power_shots", false);
        }
        return;
    }

    const int target = std::clamp(block.target, 0, 5);

    constexpr std::array rankNames{
        "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "Supersonic Legend"
    };
    const char* title = warmupTargetName(target);
    std::string blockTier;
    if (target == 0) blockTier = training::tierNames.at(std::clamp(block.tier, 0, 2));
    else if (target == 1) blockTier = training::mechanicsTierNames.at(std::clamp(block.tier, 0, 2));
    else if (target == 2) blockTier = training::mechanicsTierNames.at(std::clamp(block.tier, 1, 2));
    else if (target == 3) blockTier = defense::recorded::tierLabels.at(std::clamp(block.tier, 0, 2));
    else if (target == 5) blockTier = training::mechanicsTierNames[training::offenseDifficulty(block.tier)];
    else blockTier = rankNames.at(std::clamp(block.tier, 0, 7));

    const bool isDefense = target == 3;
    const bool isOffensiveBot = target == 4 || target == 5;
    const bool isAerial = target == 2;
    const auto openingDiff = isAerial || isDefense || isOffensiveBot
        ? training::Difficulty::fullGoal : warmup_.currentSettings.difficulty;

    training::RunSummary s;
    s.iconKind = target;
    s.modeLabel = title;
    s.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size())
        + "  |  " + blockTier;
    s.outcomeNoun = isDefense ? "saves" : "goals";
    s.scoreRateLabel = isDefense ? "Save %" : (isOffensiveBot ? "Win %" : "Shooting %");
    s.headlineLabel = (isDefense ? "Saves in " : "Goals in ") + minutesText(block.minutes);
    s.headlineValue = goalCount(progress_.goals, isDefense);
    s.isNewRecord = false;
    s.goals = progress_.goals;
    s.attempts = std::max(sessionAttempts_, progress_.goals);
    s.firstTryGoals = sessionFirstTryGoals_;
    s.uniqueShots = std::max(sessionUniqueShots_, sessionFirstTryGoals_);
    s.bestStreak = std::max(sessionBestStreak_, progress_.streak);
    SummarizeBoost(s, warmup_.currentSettings, target);
    s.maxSpeedKph = sessionMaxSpeedKph_;
    s.avgSpeedKph = sessionSpeedCount_ > 0 ? static_cast<float>(sessionSpeedSumKph_ / sessionSpeedCount_) : 0.f;
    s.elapsedSeconds = std::clamp(block.minutes * 60.0 - warmup_.remaining, 0.0, block.minutes * 60.0);
    s.isWarmupBlock = true;
    s.warmupHasNext = hasNext;
    if (hasNext) {
        s.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
    }
    s.openingDifficulty = openingDiff;
    s.openingTarget = training::targetUp(openingDiff, warmup_.currentSettings.movingBarrier);
    s.blockerColor = blockerColor_;
    s.customBlockerColor = customBlockerColor_;
    if (target == 0 || target == 1) {
        s.hasHeatmap = !sessionHeatmapHits_.empty();
        s.sessionHeatmap = sessionHeatmapHits_;
        s.commonMisses = training::summarizeMissZones(s.sessionHeatmap, 3);
    }
    if (isAerial) {
        s.showShotTypes = true;
        s.shotTypeCounts = sessionShotTypes_;
    }
    if (s.attempts > 0) {
        const training::SessionHistoryEntry entry{
            static_cast<std::int64_t>(std::time(nullptr)), target, block.tier,
            training::warmupHistoryMode, static_cast<int>(openingDiff),
            s.goals, s.attempts, s.firstTryGoals,
            s.uniqueShots > 0 ? s.uniqueShots : s.attempts,
            s.bestStreak, block.minutes, s.boostPerAttempt, s.boostRule};
        s.history = training::previewSession(sessionHistory_, sessionBests_, entry);
        warmup_.pendingHistory = entry;
        warmup_.pendingHistorySeconds = s.elapsedSeconds;
    }

    warmupResetServer_ = hasNext && warmup_.queue[warmup_.index + 1].target == training::freeplay::warmupTarget
        ? (defense_ ? defense_->server : serverAddress_) : 0;
    training::playMenuSound(training::MenuSound::accept, volume);
    progress_.message = hasNext ? "Warmup block complete!" : "Warmup complete!";
    warmup_.awaitingSummary = true;
    warmup_.pendingCleanup = true;

    progress_.lastSummary = std::move(s);
    progress_.summaryReady = true;
    if (!menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}

void AscendTraining::CommitWarmupBlockStats()
{
    if (!warmup_.pendingHistory) return;
    const auto entry = *std::exchange(warmup_.pendingHistory, std::nullopt);
    const double seconds = std::exchange(warmup_.pendingHistorySeconds, 0.0);
    if (entry.attempts <= 0) return;
    training::recordSession(sessionHistory_, sessionBests_, entry);
    SaveSessionHistory();
    AddStatsRun(sessionHistory_.back(), seconds);
}

void AscendTraining::FinalizeWarmupBlock(bool leaveWarmup)
{
    const bool cleanup = std::exchange(warmup_.pendingCleanup, false);
    warmup_.awaitingSummary = false;
    CommitWarmupBlockStats();
    const bool wasBenchmark = benchmarkRun_.id != 0;
    if (cleanup) {
        StopDefense();
        botMatch_.reset();
        Stop(leaveWarmup ? "Warmup complete." : "");
    }
    if (wasBenchmark) {
        benchmarkRun_ = {};
        benchmarkPending_ = false;
    }
    if (leaveWarmup) warmup_.active = false;
}

int AscendTraining::PickedWarmupMinutes() const
{
    if (warmup_.index >= warmup_.queue.size()) return 0;
    const auto& on = warmup_.queue[warmup_.index]; // Its own minutes grow when it is extended.
    const auto& blocks = warmup_.baseSettings.warmupBlocks;
    const auto picked = std::ranges::find(blocks, on.target, &training::WarmupBlock::target);
    return picked != blocks.end() && picked->minutes > 0 ? picked->minutes : on.minutes;
}

bool AscendTraining::ExtendWarmupBlock(int minutes)
{
    if (!warmup_.active || warmup_.index >= warmup_.queue.size() || minutes <= 0) {
        FinalizeWarmupBlock(true);
        return false;
    }
    warmup_.awaitingSummary = false;
    warmup_.pendingCleanup = false;
    warmup_.pendingHistory.reset();
    warmup_.pendingHistorySeconds = 0.0;

    auto& block = warmup_.queue[warmup_.index];
    const double elapsedSeconds = std::max(0.0, block.minutes * 60.0 - warmup_.remaining);
    const int elapsedMinutes = warmup_.remaining <= 0.f
        ? block.minutes
        : std::max(0, static_cast<int>(std::round(elapsedSeconds / 60.0)));
    block.minutes = elapsedMinutes + minutes;
    warmup_.totalMinutes = 0;
    for (const auto& queued : warmup_.queue) warmup_.totalMinutes += queued.minutes;
    warmup_.remaining = static_cast<float>(minutes * 60);
    warmup_.warnedEnd = false;
    lastClockTickSecond_ = -1;
    warmupResetServer_ = 0;
    progress_.summaryReady = false;
    progress_.message = "";
    trainingHudOpened_ = std::chrono::steady_clock::now();

    const auto& blockSettings = warmup_.currentSettings;
    if (block.target == training::freeplay::warmupTarget) {
        if (freeplay_ && FreeplayContextValid()) {
            freeplay_->session.extend(minutes);
            freeplay_->warnedEnd = false;
            freeplay_->finalFlight = false;
            freeplay_->hudOpened = std::chrono::steady_clock::now();
            if (freeplay_->session.goalPending()) ForceSkipActiveReplay();
            ResumeFreePlay();
            return true;
        }
        return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
    }
    if (block.target == training::aimWarmupTarget) {
        if (!freestyle_ || !freestyle_->aim || !FreestyleContextValid())
            return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
        PlaceFreestyle();
        ResumeFreePlay();
        return true;
    }
    if (block.target == training::workshopWarmupTarget) {
        if (OnWorkshopMap()) {
            ResumeFreePlay();
            return true;
        }
        return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
    }
    if (block.target == training::rings::warmupTarget) {
        if (rings_ && RingsContextValid()) {
            rings_->hudOpened = std::chrono::steady_clock::now();
            if (rings_->session.over()) {
                RestartRings();
            } else if (rings_->session.airborne()) {
                HoldRingsCar(rings_->session.respawnPose(), .6f);
            }
            ResumeFreePlay();
            return true;
        }
        return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
    }
    if (block.target == training::benchmark::warmupTarget) {
        if (benchmarkRun_.id) {
            const bool finishedAll = !benchmarkRun_.finished.empty()
                && std::ranges::all_of(benchmarkRun_.finished, std::identity{});
            if (finishedAll) {
                const auto doneSoFar = BenchmarkSoFar();
                warmup_.benchmarkGoals += doneSoFar.goals();
                warmup_.benchmarkAttempts += doneSoFar.attempts();
                warmup_.benchmarkBestStreak = std::max(warmup_.benchmarkBestStreak, doneSoFar.bestStreak());
                benchmarkRun_.result = {};
                benchmarkRun_.finished.assign(benchmarkRun_.order.size(), false);
                benchmarkRun_.parked.assign(benchmarkRun_.order.size(), std::nullopt);
                benchmarkRun_.step = 0;
                ResumeFreePlay();
                return StartBenchmarkMechanic(blockSettings);
            }
            ResumeFreePlay();
            const int current = static_cast<int>(progress_.playlist.shot());
            if (progress_.playlist.phase() == training::Phase::afterGoal || benchmarkRun_.done > current) {
                NextBenchmarkAttempt();
            } else if (!waitingForInput_) {
                PlaceShot(static_cast<std::size_t>(current), attemptSettings_);
            }
            return true;
        }
        return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
    }
    if (block.target == training::bot_match::warmupTarget) {
        if (botMatch_ && botMatch_->server) {
            ResumeFreePlay();
            return true;
        }
        RequestBotMatch(blockSettings);
        return botMatch_.has_value();
    }
    if (block.target >= 3 && block.target <= 5) {
        if (defense_) {
            if (defense_->waitingOnGoal) {
                ForceSkipActiveReplay();
            } else if (defense_->phase == DefenseSession::Phase::result) {
                if (defense_->focused()
                    && defense_->focusedRetry.consume(defense_->conceded,
                        defense_->order[defense_->playlist.shot()].mirrored))
                    RetryDefense();
                else NavigateDefense(training::ShotDirection::next);
            } else if (defense_->startedAt >= 0.f) {
                defense_->place = true;
            }
            defense_->resumeRequested = true;
            ResumeFreePlay();
            return true;
        }
        return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
    }
    if (progress_.playlist.phase() != training::Phase::idle && InPractice()) {
        if (blockSettings.mode == 1) {
            timedSessionRemaining_ = warmup_.remaining;
            timedFinalShotActive_ = false;
            timedWarnedEnd_ = false;
            progress_.timedRemaining = timedSessionRemaining_;
            progress_.timedFinalShotActive = false;
        } else if (blockSettings.mode == 2 && timeAttackRemaining_ <= 0.f) {
            timeAttackRemaining_ = training::timeAttackRules(blockSettings.exercise, blockSettings.tier).start;
            progress_.timeAttackRemaining = timeAttackRemaining_;
        } else if (blockSettings.mode == 3 && survivalHearts_ <= 0) {
            survivalHearts_ = training::survivalMaxHeartsForTier(blockSettings.tier);
            progress_.hearts = survivalHearts_;
        }
        ResumeFreePlay();
        RefreshShotBindings();
        if (progress_.playlist.phase() == training::Phase::afterGoal) {
            const auto index = progress_.playlist.shot();
            const bool retry = !navigation_ && (retryPending_ || progress_.outcome == Outcome::missed
                || progress_.outcome == Outcome::unexpectedGoal);
            const auto next = retry ? std::optional{index} : routeShot(training::ShotDirection::next);
            progress_.outcome = Outcome::ready;
            if (barrierAfterGoal_) {
                const auto [difficulty, movement] = *barrierAfterGoal_;
                attemptSettings_.difficulty = difficulty;
                attemptSettings_.movingBarrier = movement;
                barrierAfterGoal_.reset();
            }
            if (!retry && canCrossCycle(training::ShotDirection::next)) {
                crossCycle(training::ShotDirection::next);
            } else if (!next) {
                const auto streak = progress_.streak;
                if (StartPlaylist(attemptSettings_, true)) progress_.streak = streak;
            } else if (PlaceShot(*next, attemptSettings_)) {
                if (*next != index) {
                    firstTryAvailable_ = true;
                    attemptCountedUnique_ = false;
                }
                progress_.playlist.advance(next);
                rememberShot(*next);
            }
        } else if (!waitingForInput_) {
            if (progress_.outcome == Outcome::running) progress_.outcome = Outcome::ready;
            PlaceShot(progress_.playlist.shot(), attemptSettings_);
        }
        return true;
    }
    return AdvanceWarmupBlock(warmup_.index, warmup_.baseSettings);
}

bool AscendTraining::CompleteExpiredWarmup(bool shotInPlay, bool atFloor)
{
    if (!warmup_.active || warmup_.awaitingSummary || warmup_.remaining > 0.f
        || (shotInPlay && !atFloor)) return false;
    int volume;
    { std::lock_guard lock(uiMutex_); volume = settings_.menuVolume; }
    CompleteWarmupBlock(volume);
    return true;
}

bool AscendTraining::BallAtShotFloor(BallWrapper& ball, float radius)
{
    const auto surface = ball.GetWorldContact();
    const auto pos = ball.GetLocation();
    return (surface.bHasContact && surface.Normal.Z > .90f && surface.Location.Z < 12.f && pos.Z < radius + 36.f)
        || (pos.Z <= radius + 7.f && ball.GetVelocity().Z >= -30.f);
}

bool AscendTraining::StartWarmup(const Settings& settings)
{
    warmup_ = WarmupRuntime{};
    warmup_.baseSettings = settings;
    for (const auto& block : training::inRunOrder(settings.warmupBlocks)) {
        if (!training::modeOffered(block.target)) continue;
        if (block.enabled && block.minutes > 0) {
            warmup_.queue.push_back(block);
            warmup_.totalMinutes += block.minutes;
        }
    }
    if (warmup_.queue.empty()) {
        progress_.message = "Enable at least one Warmup block.";
        return false;
    }
    warmup_.active = true;
    BeginSessionStats();
    return AdvanceWarmupBlock(0, settings);
}

void AscendTraining::AnnounceWarmupBlock()
{
    const auto& block = warmup_.queue.at(warmup_.index);
    const bool freeplayBlock = block.target == training::freeplay::warmupTarget;
    training::hud::Announcement card;
    card.icon = training::hud::iconForTarget(block.target);
    card.title = warmupTargetName(block.target);
    card.lead = warmup_.index ? "Up next" : "Warmup";
    card.detail = std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size())
        + ",  " + std::to_string(block.minutes) + " min";
    if (freeplayBlock || block.target == training::rings::warmupTarget || block.target == training::bot_match::warmupTarget
        || block.target == training::workshopWarmupTarget || block.target == training::aimWarmupTarget)
        card.holdSeconds = 0.f; // Free driving, Rings, Bot Matches and Workshop have no shot setup to protect.
    AnnounceNext(std::move(card));
}

// The card's clock only runs while its mode is on screen. A card queued behind the
// menu, a pause or an arena load starts once play is visible.
void AscendTraining::UpdateAnnouncement(float delta)
{
    // A visible cursor doesn't stop play, so it must not stop the card's clock either.
    const bool inBotMatch = botMatch_ && botMatch_->server;
    if (!announcement_.active() || launchFreeplay_ || launchRings_ || launchWorkshop_ || leavingWorkshop_ || benchmarkPending_ || menuInputSuppressed_
        || (!InPractice() && !inBotMatch) || GamePaused()) return;
    const bool loadingDefense = defense_ && defense_->phase == DefenseSession::Phase::loading;
    const bool playing = freeplay_ || rings_ || freestyle_ || OnWorkshopMap() || (inBotMatch && botMatch_->live) || defense_ || mechanicsLab_.isRunning()
        || progress_.playlist.phase() != training::Phase::idle;
    if (playing && !loadingDefense) announcement_.advance(delta);
    else if (!playing && !warmup_.active && !benchmarkRun_.id && !launchSettings_) announcement_.dismiss();
}

// One tick per second over the last five, shared by every timed clock.
void AscendTraining::TickCountdown(float remaining, int volume)
{
    if (remaining > 5.f || remaining <= 0.f) return;
    const int second = static_cast<int>(std::ceil(remaining));
    if (second == lastClockTickSecond_) return;
    lastClockTickSecond_ = second;
    training::playMenuSound(training::MenuSound::clockTick, volume);
}

bool AscendTraining::AdvanceWarmupBlock(std::size_t nextIndex, const Settings& settings)
{
    if (!warmup_.active || nextIndex >= warmup_.queue.size()) {
        warmup_.active = false;
        warmup_.awaitingSummary = false;
        return false;
    }
    warmup_.index = nextIndex;
    warmup_.awaitingSummary = false;
    const auto& block = warmup_.queue[nextIndex];
    warmup_.remaining = static_cast<float>(block.minutes * 60);
    warmup_.warnedEnd = false;
    AnnounceWarmupBlock();
    Settings blockSettings = settings;
    blockSettings.trial = false;
    blockSettings.aerialSetups = 0;
    if (block.target == training::aimWarmupTarget) {
        // The Warmup clock owns the finish and extensions. Reuse the player's target and feed preferences.
        blockSettings.aim.mode = training::aim::unlimited;
        blockSettings.aim.level = block.tier;
        blockSettings.aim.surface = block.playMode;
        blockSettings.aim.bounces = block.allowBounces;
        warmup_.currentSettings = blockSettings;
        if (!InPractice() || !ResumeFreePlay() || !StartFreestyle(blockSettings, true)) return false;
        return true;
    }
    if (block.target == training::freeplay::warmupTarget) {
        blockSettings.freeplayOptions.barrier = block.barrier;
        blockSettings.freeplayOptions.movement = block.movingBarrier;
        warmup_.currentSettings = blockSettings;
        dailyActive_ = false;
        if (InPractice() || (gameWrapper->IsInReplay() && nativeGoalServer_)) {
            launchFreeplay_ = blockSettings;
            freeplayMapLoadIssued_ = false;
            freeplayLaunchArena_.reset();
            launchFreeplayWarmupMinutes_ = block.minutes;
            launchDeadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            progress_.message = "Preparing Freeplay...";
            return true;
        }
        progress_.message = "Freeplay requires offline Free Play.";
        warmup_.active = false;
        return false;
    }
    if (block.target == training::workshopWarmupTarget) {
        warmup_.currentSettings = blockSettings;
        dailyActive_ = false;
        const auto maps = workshopMaps_ ? workshopMaps_->snapshot() : nullptr;
        const auto id = maps ? ascend::workshop::choose(block.mapId(), settings.workshopFavorites, *maps) : std::string{};
        if (id.empty()) {
            progress_.message = "The warmup's workshop map isn't installed.";
            SkipWarmupBlock(progress_.message);
        } else if (!LaunchWorkshop(id, true)) SkipWarmupBlock(progress_.message);
        return true;
    }
    if (block.target == training::rings::warmupTarget) {
        const int modeCount = static_cast<int>(training::rings::modeNames.size()) - !training::developerFeaturesEnabled();
        blockSettings.ringsOptions.mode = static_cast<training::rings::Mode>(std::clamp(block.playMode, 0, modeCount - 1));
        blockSettings.ringsOptions.difficulty = static_cast<training::rings::Difficulty>(std::clamp(block.tier, 0, 2));
        blockSettings.ringsOptions.boost = block.unlimitedBoost ? training::rings::Boost::unlimited : training::rings::Boost::refill;
        if (blockSettings.ringsRandomFavorite && freeplayArenas_) {
            std::vector<const FreeplayArena*> eligible;
            for (const auto& arena : *freeplayArenas_)
                if (blockSettings.ringsMaps.shows(arena.regular)
                    && std::ranges::find(blockSettings.ringsFavoriteArenas, arena.id) != blockSettings.ringsFavoriteArenas.end())
                    eligible.push_back(&arena);
            if (!eligible.empty()) {
                std::mt19937 generator{std::random_device{}()};
                blockSettings.ringsArena = eligible[std::uniform_int_distribution<std::size_t>{0, eligible.size() - 1}(generator)]->id;
            }
        }
        warmup_.currentSettings = blockSettings;
        dailyActive_ = false;
        if (InPractice() || CanUseMenuFreePlay() || (gameWrapper->IsInReplay() && nativeGoalServer_ && !InOnlineMatch())) {
            StopDefense();
            botMatch_.reset();
            Stop("Preparing Rings...");
            const bool sameMap = InPractice() && _stricmp(gameWrapper->GetCurrentMap().c_str(), blockSettings.ringsArena.c_str()) == 0;
            auto current = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            if (sameMap && current && current.memory_address == ringsServer_ && StartRings(blockSettings, true)) {
                return true;
            }
            launchRings_ = blockSettings;
            launchRingsWarmup_ = true;
            launchDeadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            ringsMapLoadIssued_ = false;
            ringsReloadFrom_ = current && current.memory_address != ringsServer_ ? current.memory_address : 0;
            return true;
        }
        progress_.message = "Rings requires offline Free Play.";
        warmup_.active = false;
        return false;
    }
    if (block.target == training::benchmark::warmupTarget) {
        if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) {
            warmup_.active = false;
            return false;
        }
        auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
        if (!server || server.GetGoals().Count() != 2 || !targetGoal(server, 1.f)) return false;
        StopDefense();
        botMatch_.reset();
        Stop("Preparing The Benchmark...");
        {
            std::lock_guard lock(benchmarkMutex_);
            const int savedCount = static_cast<int>(benchmarkHistory_.saved.size());
            if (block.tier > 0 && block.tier <= savedCount)
                benchmarkRun_.plan = benchmarkHistory_.saved[static_cast<std::size_t>(block.tier - 1)].plan;
            else if (benchmarkHistory_.last >= 0 && benchmarkHistory_.last < savedCount)
                benchmarkRun_.plan = benchmarkHistory_.saved[static_cast<std::size_t>(benchmarkHistory_.last)].plan;
            else
                benchmarkRun_.plan = benchmarkHistory_.plan;
            practicing_ = false;
        }
        benchmarkRun_.order = benchmarkRun_.plan.order();
        if (benchmarkRun_.order.empty()) {
            warmup_.active = false;
            progress_.message = "Select at least one mechanic on The Benchmark page.";
            return false;
        }
        benchmarkRun_.parked.assign(benchmarkRun_.order.size(), std::nullopt);
        benchmarkRun_.finished.assign(benchmarkRun_.order.size(), false);
        benchmarkRun_.id = 1;
        benchmarkRun_.step = 0;
        warmup_.currentSettings = blockSettings;
        dailyActive_ = false;
        return StartBenchmarkMechanic(blockSettings);
    }
    if (block.target == training::bot_match::warmupTarget) {
        blockSettings.botMatchSize = std::clamp(block.playMode, 0, 2) + 1;
        blockSettings.botMatchRank = std::clamp(block.tier, 0, 7);
        warmup_.currentSettings = blockSettings;
        dailyActive_ = false;
        RequestBotMatch(blockSettings);
        if (!botMatch_) {
            warmup_.active = false;
            return false;
        }
        return true;
    }
    if (!InPractice()) return false;
    if (block.target <= 2) {
        auto server = gameWrapper->GetGameEventAsServer();
        if (!server || !targetGoal(server, 1.f)) return false;
    }
    const int boostSlot = std::clamp(block.target, 0, 5);
    blockSettings.allowBounces = block.allowBounces;
    blockSettings.unlimitedBoost[boostSlot] = block.unlimitedBoost;
    blockSettings.realisticBoost[boostSlot] = block.realisticBoost;
    blockSettings.exercise = static_cast<training::Exercise>(std::clamp(block.target, 0, 2));
    blockSettings.tier = std::clamp(block.tier, 0, 2);
    // Every warmup drill is timed by its own minutes, so Timed (1) is not one of their modes.
    blockSettings.mode = blockSettings.aerial() || block.playMode == 1 ? 0 : block.playMode;
    blockSettings.difficulty = block.barrier;
    blockSettings.movingBarrier = block.movingBarrier;
    warmup_.currentSettings = blockSettings;

    dailyActive_ = false;
    if (block.target == 3) {
        Stop("");
        BeginSessionStats();
        RequestDefense(false, std::clamp(block.tier, 0, 2));
        return true;
    }
    if (block.target == 4) {
        Stop("");
        BeginSessionStats();
        RequestGroundGame(std::clamp(block.tier, 0, 7));
        return true;
    }
    if (block.target == 5) {
        Stop("");
        BeginSessionStats();
        RequestMatchFlow(std::clamp(block.tier, 0, 7));
        return true;
    }
    StopDefense();
    const bool started = StartPlaylist(blockSettings);
    if (started && blockSettings.mode == 1) timedSessionRemaining_ = warmup_.remaining;
    return started;
}

std::vector<AscendTraining::DailySlot> AscendTraining::BuildDailyPlan(int day, int bracket, bool race) const
{
    return training::buildDailyPlan(day, bracket, race, catalog_, doubleTapCatalog_, aerialCatalog_,
                                    dailyResetShots.size(), defense::recorded::scenariosPerTier);
}

bool AscendTraining::StartDailyChallenge(const Settings& settings)
{
    if (!training::developerFeaturesEnabled()) return false;
    dailyUtcKey_ = training::utcDateKey(std::time(nullptr));
    dailyBracket_ = training::rankTierToBracket(detectedRankTier_);
    dailyBaseSettings_ = settings;
    dailyActive_ = true;
    warmup_.active = false;
    progress_.dailyRace = dailyUtcKey_ % 2 == 0;
    dailyPlan_ = BuildDailyPlan(dailyUtcKey_, dailyBracket_, progress_.dailyRace);
    if (dailyPlan_.empty()) {
        dailyActive_ = false;
        return false;
    }

    dailySlotIndex_ = 0;
    dailyElapsed_ = 0;
    progress_.goals = 0;
    progress_.streak = 0;
    progress_.streakRecords = {};
    progress_.finishTime = 0;
    progress_.noticeUntil = {};
    playlistStarted_ = {};
    for (std::size_t i = 0; i < progress_.dailyPlanKinds.size(); ++i) {
        progress_.dailyPlanKinds[i] = i < dailyPlan_.size() ? dailyPlan_[i].kind : 0;
    }
    BeginSessionStats();
    return LaunchDailySlot(0, settings);
}

bool AscendTraining::LaunchDailySlot(std::size_t slotIndex, const Settings& settings)
{
    if (!dailyActive_ || slotIndex >= dailyPlan_.size()) return false;
    dailySlotIndex_ = slotIndex;
    const auto& slot = dailyPlan_[slotIndex];
    progress_.dailySlotIndex = static_cast<int>(slotIndex);
    progress_.dailyShotType = training::dailyObjectiveLabel(progress_.dailyRace && slot.kind < 3 ? 0 : slot.kind);
    firstTryAvailable_ = true;

    if (slot.kind == 3 || slot.kind == 4) {
        Stop("");
        if (slot.kind == 3) RequestDefense(false, slot.tier);
        else RequestGroundGame(slot.tier);
        if (defense_) {
            defense_->order = {training::ShotSetup{slot.index, slot.mirrored, 0.f, 0.f, 0.f, 0.f, 0.f}};
            defense_->playlist.start(1);
            defense_->play = {}; // A new slot picks its own clip.
            defense_->dailyWon = false;
            defense_->place = true;
        }
        if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        return true;
    }

    StopDefense();
    Settings dailySettings = settings;
    dailySettings.trial = false;
    dailySettings.exercise = static_cast<training::Exercise>(slot.kind == 6 ? 1 : std::min(slot.kind, 2));
    dailySettings.tier = std::clamp(slot.tier, 0, 2);
    dailySettings.mode = 0;
    dailySettings.allowBounces = true;
    dailySettings.difficulty = dailySettings.exercise == training::Exercise::striker
        ? training::Difficulty::medium : training::Difficulty::fullGoal;
    dailySettings.movingBarrier = training::MovingBarrierMode::off;
    shotOrder_ = {training::ShotSetup{slot.index, slot.mirrored, 0.f, 0.f, 0.f, 0.f, 0.f}};
    if (!PlaceShot(0, dailySettings)) return false;
    progress_.playlist.start(1);
    progress_.applied = dailySettings;
    if (!dailySettings.aerial() && !aerialNextBindings_.empty()) RestoreFreePlayBindings();
    RefreshShotBindings();
    if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
    return true;
}

void AscendTraining::CompleteDailyChallenge()
{
    progress_.finishTime = dailyElapsed_;
    const bool firstToday = lastCompletedUtcDay_ != dailyUtcKey_;
    bool isBest = false;
    if (firstToday) {
        dailyStreak_ = (lastCompletedUtcDay_ == training::previousUtcDateKey(dailyUtcKey_))
            ? dailyStreak_ + 1 : 1;
        dailyBestStreak_ = std::max(dailyBestStreak_, dailyStreak_);
        lastCompletedUtcDay_ = dailyUtcKey_;
        dailyBestTime_ = progress_.finishTime;
        isBest = true;
    } else if (!dailyBestTime_ || progress_.finishTime < dailyBestTime_) {
        dailyBestTime_ = progress_.finishTime;
        isBest = true;
    }
    SaveDailyState();
    int vol = 100;
    { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
    if (isBest) training::playMenuSound(training::MenuSound::newRecord, vol);
    dailyActive_ = false;
    StopDefense();
    Stop("Daily Challenge complete!");
    char val[40];
    std::snprintf(val, sizeof(val), "%.2f s", progress_.finishTime);
    FinalizeSessionSummary(7, "Daily Challenge", training::rankTierLabel(detectedRankTier_),
                           "Finish time", val, isBest, true);
    std::snprintf(val, sizeof(val), "%.2f s", dailyBestTime_);
    progress_.lastSummary.recordValue = val;
}
