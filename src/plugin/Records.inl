// The heatmap, shot flags, rank, daily state, session history and statistics files. Included by AscendTraining.cpp.

void AscendTraining::RecordGoalHit(float localX, float localZ, bool scored)
{
    if (attemptSettings_.trial) return;
    if (attemptSettings_.benchmark || dailyActive_ || heatmapShotRecorded_) return;
    heatmapShotRecorded_ = true;
    const float nx = std::clamp(localX / training::goalHalfWidth, -1.33f, 1.33f);
    const float nz = std::clamp(localZ / training::goalHeight, 0.f, 1.43f);
    const int barrier = training::goalSlot(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
    const training::GoalHitPoint pt{nx, nz, scored, attemptSettings_.exerciseIndex(), attemptSettings_.tier, barrier,
                                    attemptSettings_.mode};
    sessionHeatmapHits_.push_back(pt);
    training::addHeatmapShot(heatmapHits_, pt);
    SaveHeatmap();
}

void AscendTraining::LoadHeatmap()
{
    heatmapHits_.clear();
    previousRunHeatmaps_ = {};
    previousRunResults_ = {};
    std::array<std::vector<training::GoalHitPoint>, std::tuple_size_v<PreviousRunHeatmaps>> previousRuns;
    // Older files saved one previous run for all barrier settings. Its shots say which one it was.
    std::array<PreviousRunResult, previousRunModes> sharedResults{};
    std::ifstream file(settingsPath_.parent_path() / "BetterTraining-heatmap.txt");
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream row(line);
        training::GoalHitPoint pt;
        if (row.peek() == 'P' || row.peek() == 'Q') {
            char tag;
            std::size_t slot;
            PreviousRunResult run;
            if (row >> tag >> slot >> run.goals >> run.seconds
                && slot < (tag == 'P' ? sharedResults.size() : previousRunResults_.size()) && run.goals >= 0
                && std::isfinite(run.seconds) && run.seconds >= 0) {
                run.valid = true;
                (tag == 'P' ? sharedResults[slot] : previousRunResults_[slot]) = run;
            }
            continue;
        }
        if (row.peek() == 'R') {
            char tag;
            std::size_t slot;
            if (row >> tag >> slot >> pt.x >> pt.z >> pt.scored >> pt.exercise >> pt.tier >> pt.barrier
                && slot < previousRuns.size() && pt.barrier >= 0 && pt.barrier < training::goalSlots
                && std::isfinite(pt.x) && std::isfinite(pt.z))
                previousRuns[pt.barrier * previousRunModes + slot % previousRunModes].push_back(pt);
            continue;
        }
        if (row >> pt.x >> pt.z >> pt.scored >> pt.exercise >> pt.tier) {
            if (!(row >> pt.barrier)) pt.barrier = 1;
            if (!(row >> pt.mode)) pt.mode = 0;
            if (std::isfinite(pt.x) && std::isfinite(pt.z)) training::addHeatmapShot(heatmapHits_, pt);
        }
    }
    for (std::size_t i = 0; i < previousRuns.size(); ++i)
        if (!previousRuns[i].empty() && !previousRunResults_[i].valid)
            previousRunResults_[i] = sharedResults[i % previousRunModes];
    for (std::size_t i = 0; i < previousRuns.size(); ++i)
        if (!previousRuns[i].empty())
            previousRunHeatmaps_[i] = std::make_shared<const std::vector<training::GoalHitPoint>>(std::move(previousRuns[i]));
}

void AscendTraining::SaveHeatmap()
{
    training::perf::Scope profile("SaveHeatmap");
    heatmapSnapshot_ = std::make_shared<const std::vector<training::GoalHitPoint>>(heatmapHits_);
    saveWriter_.enqueue(training::SaveFile::heatmap, settingsPath_.parent_path() / "BetterTraining-heatmap.txt",
        [points = heatmapSnapshot_, previousRuns = previousRunHeatmaps_,
         previousResults = previousRunResults_](std::ostream& file) {
            const auto writePoint = [&](const training::GoalHitPoint& pt) {
                file << pt.x << ' ' << pt.z << ' ' << pt.scored << ' ' << pt.exercise << ' ' << pt.tier << ' ' << pt.barrier
                     << ' ' << pt.mode << '\n';
            };
            for (const auto& pt : *points) writePoint(pt);
            for (std::size_t i = 0; i < previousRuns.size(); ++i) {
                if (const auto& run = previousResults[i]; run.valid)
                    file << "Q " << i << ' ' << run.goals << ' ' << run.seconds << '\n';
                if (!previousRuns[i]) continue;
                for (const auto& pt : *previousRuns[i]) {
                    file << "R " << i << ' ';
                    writePoint(pt);
                }
            }
        });
}

void AscendTraining::FlagCurrentShot(const std::vector<std::string>& tags, const std::string& description)
{
    if (!training::developerFeaturesEnabled()) return;
    training::ShotFlagEntry entry;
    const auto sysNow = std::chrono::system_clock::now();
    const auto tt = std::chrono::system_clock::to_time_t(sysNow);
    std::tm tm{};
    localtime_s(&tm, &tt);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    entry.timestamp = buf;
    if (defense_) {
        constexpr std::array rankNames{
            "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "Supersonic Legend"
        };
        const bool isGround = defense_->kind == DefenseSession::Kind::groundGame;
        const bool isFlow = defense_->kind == DefenseSession::Kind::matchFlow;
        entry.mode = isGround ? "Ground Game" : isFlow ? "Offense" : "Defense";
        if (isGround || isFlow) {
            entry.tier = isFlow ? training::mechanicsTierNames[training::offenseDifficulty(defense_->rankTier)]
                                : rankNames.at(std::clamp(defense_->rankTier, 0, 7));
            entry.shotNumber = static_cast<int>(defense_->playlist.shot()) + 1;
            if (isFlow && !defense_->test && defense_->playlist.shot() == 0 && defense_->offenseAerial) {
                entry.packCode = defense_->offenseAerial->packCode;
                entry.sourceRound = defense_->offenseAerial->sourceRound;
            } else {
                entry.packCode = isGround ? "GROUND_GAME" : "OFFENSE_SLOW_ROLL";
                entry.sourceRound = isGround ? entry.shotNumber : 1;
            }
        } else {
            const auto slot = defense_->defenseSlot();
            const auto& sc = defense_->play.clip ? *defense_->play.clip : defense::recorded::scenarioAt(defense_->tier, slot);
            entry.tier = defense_->focused() ? std::string("Focused - ") + sc.title
                : std::string(defense_->bots ? "Live - " : "Focused - ") + defense::recorded::tierLabels.at(std::clamp(defense_->tier, 0, 2));
            entry.shotNumber = static_cast<int>(defense_->playlist.shot()) + 1;
            entry.packCode = sc.replayId;
            entry.sourceRound = static_cast<int>(sc.eventTime * 1000.f);
        }
        entry.mirrored = !defense_->order.empty() && defense_->order[defense_->playlist.shot()].mirrored;
        entry.barrier = "None";
        const int bSlot = isGround ? 4 : isFlow ? 5 : 3;
        entry.boostMode = settings_.boostUnlimited(bSlot) ? "Unlimited"
            : (!defense_->focused() && settings_.boostRealistic(bSlot) ? "Realistic" : "Full");
    } else {
        entry.mode = attemptSettings_.title();
        if (attemptSettings_.benchmark && benchmarkRun_.id) entry.mode = "Benchmark " + CurrentBenchmarkResult().name();
        const auto* trial = activeTrial();
        entry.tier = trial ? training::developerTrialTier(*trial) : attemptSettings_.tierLabel();
        entry.shotNumber = static_cast<int>(attemptSetup_.index) + 1;
        entry.packCode = attemptShot_.packCode;
        entry.sourceRound = attemptShot_.sourceRound;
        entry.mirrored = attemptSetup_.mirrored;
        entry.barrier = std::string(training::difficultyNames.at(static_cast<std::size_t>(attemptSettings_.difficulty)))
              + (training::targetUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier) ? " (Target)"
                  : attemptSettings_.movingBarrier != training::MovingBarrierMode::off
                  ? (attemptSettings_.movingBarrier == training::MovingBarrierMode::movingOpening
                      ? " (Moving Opening)" : " (Realistic Keeper)") : "");
        const int slot = attemptSettings_.exerciseIndex();
        entry.boostMode = settings_.boostUnlimited(slot) ? "Unlimited"
            : (settings_.boostRealistic(slot) ? "Realistic" : "Full");
    }
    entry.tags = tags;
    entry.description = description;
    const auto line = training::formatShotFlagJson(entry);
    const auto path = gameWrapper->GetDataFolder() / "BetterTrainingFlags.jsonl";
    const std::lock_guard lock(flagFileMutex_);
    std::ofstream out(path, std::ios::app);
    out << line << '\n';
    out.close();
    if (out) {
        flagNotice_ = "Flag submitted";
        cvarManager->log("Flagged shot: " + line);
    } else {
        flagNotice_ = "Could not submit flag";
    }
    flagNoticeUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(4);
}

void AscendTraining::PollRankTier()
{
    if (!gameWrapper) return;
    auto uid = gameWrapper->GetUniqueID();
    if (!uid.GetIdString().empty() && uid.GetIdString() != "0") {
        auto mmr = gameWrapper->GetMMRWrapper();
        int highestTier = 0;
        for (const int playlistId : {10, 11, 13}) {
            if (mmr.IsSynced(uid, playlistId)) {
                const auto rank = mmr.GetPlayerRank(uid, playlistId);
                if (rank.Tier > highestTier) highestTier = rank.Tier;
            }
        }
        if (highestTier > 0 && highestTier != detectedRankTier_) {
            detectedRankTier_ = highestTier;
            SaveDailyState();
        }
    }
}

void AscendTraining::LoadDailyState()
{
    dailyUtcKey_ = training::utcDateKey(std::time(nullptr));
    std::ifstream file(settingsPath_.parent_path() / "BetterTraining-daily.txt");
    if (file >> detectedRankTier_ >> dailyStreak_ >> dailyBestStreak_ >> lastCompletedUtcDay_ >> dailyBestTime_) {
        int rulesVersion = 0;
        if (!(file >> rulesVersion) || rulesVersion != 1) dailyBestTime_ = 0;
        else if (!(file >> lastDailyRestoreUtcDay_) || lastDailyRestoreUtcDay_ < 0) lastDailyRestoreUtcDay_ = 0;
        detectedRankTier_ = std::clamp(detectedRankTier_, 0, 22);
        dailyStreak_ = std::max(0, dailyStreak_);
        dailyBestStreak_ = std::max(dailyStreak_, dailyBestStreak_);
        // A missed streak is kept while a restore could still bring it back; past that it is gone.
        if (lastCompletedUtcDay_ > 0 && training::dailyStreakView(dailyStreak_, lastCompletedUtcDay_,
                lastDailyRestoreUtcDay_, dailyUtcKey_).standing == training::DailyStreakStanding::expired) {
            dailyStreak_ = 0;
        }
    }
}

void AscendTraining::SaveDailyState()
{
    training::perf::Scope profile("SaveDailyState");
    saveWriter_.enqueue(training::SaveFile::daily, settingsPath_.parent_path() / "BetterTraining-daily.txt",
        [rank = detectedRankTier_, streak = dailyStreak_, bestStreak = dailyBestStreak_,
         day = lastCompletedUtcDay_, time = dailyBestTime_, restored = lastDailyRestoreUtcDay_](std::ostream& file) {
            file << rank << ' ' << streak << ' ' << bestStreak << ' '
                 << day << ' ' << std::setprecision(17) << time << " 1 " << restored << '\n';
        });
}

void AscendTraining::ResetAttemptTracking()
{
    playerTouchedBall_ = false;
    attemptBoostTracking_ = false;
    attemptAirborneTouches_ = 0;
    attemptMaxAirStreak_ = 0;
    attemptCurAirStreak_ = 0;
    attemptLastAirTouchTime_ = -10.f;
    attemptBackboard_ = false;
    attemptMadeBackboardRebound_ = false;
    attemptDoubleTap_ = false;
    attemptFlipResets_ = 0;
    attemptWheelContactUntil_ = -1.f;
    attemptDodgeUnavailable_ = false;
    attemptJumped_ = false;
    attemptResetAt_ = -1.f;
    dailyMechanics_ = {};
    dailyWheelContactUntil_ = -1;
    dailyDodgeUnavailable_ = false;
    dailyJumped_ = false;
    dailyResetAt_ = -1;
}

void AscendTraining::LoadSessionHistory()
{
    std::ifstream file(settingsPath_.parent_path() / "BetterTraining-sessions.txt");
    if (!file) return;
    int version = 0;
    if (!(file >> version)) return;
    if (!training::readSessionFile(file, version, timedBestGoals_, sessionHistory_, sessionBests_))
        cvarManager->log("BetterTraining-sessions.txt is incomplete. Kept every run that could be read.");
}

void AscendTraining::LoadStats()
{
    const auto folder = settingsPath_.parent_path();
    auto load = training::loadStats(folder / "AscendStats.txt", folder / "AscendStats.bak");
    statsReadOnly_ = load.readOnly;
    stats_ = std::move(load.sessions);
    if (load.recovered)
        cvarManager->log("AscendStats.txt was damaged. Recovered " + std::to_string(stats_.size()) + " runs.");
    if (statsReadOnly_) cvarManager->log("AscendStats.txt comes from a newer Ascend. New runs are not added to it.");
    const int added = training::mergeOlderHistory(stats_, sessionHistory_);
    if (added) cvarManager->log("Added " + std::to_string(added) + " earlier runs to the Stats tab.");
    if (added || load.recovered) SaveStats();
    statsSnapshot_ = std::make_shared<const std::vector<training::StatsSession>>(stats_);
}

void AscendTraining::LoadActivity()
{
    const auto path = settingsPath_.parent_path() / "AscendActivity.txt";
    std::ifstream saved(path);
    activity_ = training::activity::read(saved);
    saved.close();
    if (activity_.readOnly) cvarManager->log("AscendActivity.txt comes from a newer Ascend. New results are not added to it.");
    if (activity_.damaged) {
        // The next save keeps only what could be read, so leave the original beside it.
        std::error_code error;
        std::filesystem::copy_file(path, std::filesystem::path{path}.replace_extension(".damaged"),
                                   std::filesystem::copy_options::overwrite_existing, error);
        cvarManager->log("Part of AscendActivity.txt could not be read. A copy is in AscendActivity.damaged.");
    }
    activitySnapshot_ = std::make_shared<const std::vector<training::activity::Entry>>(activity_.entries);
}

void AscendTraining::RecordActivity(training::activity::Kind kind, std::string_view what, int tier, int made, int tried)
{
    training::activity::add(activity_.entries, std::time(nullptr), kind, what, tier, made, tried);
    SaveActivity();
}

void AscendTraining::SaveActivity()
{
    activitySnapshot_ = std::make_shared<const std::vector<training::activity::Entry>>(activity_.entries);
    if (activity_.readOnly) return;
    saveWriter_.enqueue(training::SaveFile::activity, settingsPath_.parent_path() / "AscendActivity.txt",
        [entries = activitySnapshot_](std::ostream& file) { training::activity::write(file, *entries); });
}

void AscendTraining::SaveStats()
{
    statsSnapshot_ = std::make_shared<const std::vector<training::StatsSession>>(stats_);
    if (statsReadOnly_) return;
    saveWriter_.enqueue(training::SaveFile::stats, settingsPath_.parent_path() / "AscendStats.txt",
        [sessions = statsSnapshot_](std::ostream& file) { training::writeStats(file, *sessions); });
}

void AscendTraining::SaveSessionHistory()
{
    training::perf::Scope profile("SaveSessionHistory");
    bestsSnapshot_ = std::make_shared<const std::vector<training::SessionBests>>(sessionBests_);
    saveWriter_.enqueue(training::SaveFile::sessions, settingsPath_.parent_path() / "BetterTraining-sessions.txt",
        [goals = timedBestGoals_, history = sessionHistory_, bests = sessionBests_](std::ostream& file) {
            training::writeSessionFile(file, goals, history, bests);
        });
}
