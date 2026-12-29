// What the menu is told about the run, and training time. Included by AscendTraining.cpp.

void AscendTraining::PublishMenuProgress()
{
    training::perf::Scope profile("PublishMenuProgress");
    const auto phase = progress_.playlist.phase();
    const bool activeDefense = defense_ && defense_->phase != DefenseSession::Phase::loading;
    const bool paused = menuOpen_ && (freeplay_ || rings_ || freestyle_ || workshop_ || activeDefense || phase == training::Phase::shooting
        || phase == training::Phase::afterGoal)
        && InPractice() && gameWrapper->IsPaused();
    const bool showFreePlay = CanUseMenuFreePlay();
    const bool activeShooting = !defense_ && (phase == training::Phase::shooting || phase == training::Phase::afterGoal);
    auto& snapshot = viewStaging_;
    snapshot = progress_;
    snapshot.freePlayPaused = paused;
    snapshot.ascendFreeplayActive = freeplay_.has_value() && !warmup_.active;
    snapshot.ringsActive = rings_.has_value();
    snapshot.aimActive = freestyle_ && freestyle_->aim && !warmup_.active;
    snapshot.freestyleActive = freestyle_ && !freestyle_->aim;
    snapshot.workshopLoading = launchWorkshop_.has_value();
    snapshot.workshopMap = OnWorkshopMap() ? workshop_->id : std::string{};
    snapshot.chaseCourses.clear();
    for (const auto& course : chaseBook_.courses()) snapshot.chaseCourses.emplace_back(course.key, course.best ? course.best->time() : 0.f);
    snapshot.trainingSeconds = trainingSeconds_;
    snapshot.lastWeek = snapshot.lastFortnight = {};
    const auto todayUtc = std::time(nullptr) / 86400;
    for (size_t i = 0; i < trainingSeconds_.size(); ++i) snapshot.trainingRecency[i] = trainingSeconds_[i] > 0 ? 99 : 0;
    const auto afterToday = trainingDays_.upper_bound(todayUtc);
    for (auto it = trainingDays_.upper_bound(todayUtc - 14); it != afterToday; ++it) {
        const auto& [day, row] = *it;
        for (size_t i = 0; i < row.size(); ++i) {
            snapshot.lastFortnight[i] += row[i];
            // Days are visited oldest first, so the latest one played is what remains.
            if (row[i] > 0) snapshot.trainingRecency[i] = static_cast<int>(todayUtc - day) + 1;
            if (day > todayUtc - 7) snapshot.lastWeek[i] += row[i];
        }
    }
    snapshot.labRunning = mechanicsLab_.isRunning();
    snapshot.benchmarkRunning = benchmarkRun_.id != 0;
    snapshot.benchmarkStep = benchmarkRun_.id
        ? CurrentBenchmarkResult().name() : "";
    snapshot.benchmarkSoFar = benchmarkRun_.id ? BenchmarkSoFar() : training::benchmark::Run{};
    snapshot.benchmarkMechanics = static_cast<int>(benchmarkRun_.order.size());
    snapshot.benchmarkSteps.clear();
    if (benchmarkRun_.id) {
        snapshot.benchmarkPlan = benchmarkRun_.plan;
        for (std::size_t step = 0; step < benchmarkRun_.order.size(); ++step) {
            const int entry = benchmarkRun_.order[step];
            const auto result = BenchmarkStepResult(step);
            snapshot.benchmarkSteps.push_back({entry, result ? result->goals : 0, result ? result->attempts : 0,
                benchmarkRun_.plan.choice(entry).attempts,
                step < benchmarkRun_.finished.size() && benchmarkRun_.finished[step], step == benchmarkRun_.step});
        }
    }
    snapshot.labMechanic = mechanicsLab_.isRunning() && mechanicsLab_.tutor.mode() != ascend::lab::Mode::horse
        ? static_cast<int>(mechanicsLab_.running.mechanic) : -1;
    snapshot.labStep = mechanicsLab_.tutor.running() ? ascend::lab::text::step(mechanicsLab_.tutor.drill()).title : "";
    snapshot.showFreePlay = showFreePlay;
    snapshot.hearts = survivalHearts_;
    snapshot.timeAttackRemaining = timeAttackRemaining_;
    snapshot.timedRemaining = timedSessionRemaining_;
    snapshot.timedFinalShotActive = timedFinalShotActive_;
    for (int ex = 0; ex < 3; ++ex) {
        for (int tier = 0; tier < 3; ++tier) {
            snapshot.timedBestGoals[ex][tier] = timedBestGoals_[ex][tier];
        }
    }
    snapshot.warmupActive = warmup_.active && !warmup_.awaitingSummary;
    snapshot.warmupIndex = static_cast<int>(warmup_.index);
    snapshot.warmupTotal = static_cast<int>(warmup_.queue.size());
    snapshot.warmupRemaining = warmup_.remaining;
    snapshot.warmupPickedMinutes = PickedWarmupMinutes();
    if (warmup_.active && warmup_.index < warmup_.queue.size()) {
        snapshot.warmupCurrentLabel = warmupTargetName(warmup_.queue[warmup_.index].target);
        if (warmup_.index + 1 < warmup_.queue.size()) {
            snapshot.warmupNextLabel = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        } else {
            snapshot.warmupNextLabel = "Finish";
        }
    } else {
        snapshot.warmupCurrentLabel.clear();
        snapshot.warmupNextLabel.clear();
    }
    snapshot.dailyActive = dailyActive_;
    if (!dailyActive_) {
        const int previewBracket = training::rankTierToBracket(detectedRankTier_);
        if (dailyPreviewDay_ != dailyUtcKey_ || dailyPreviewBracket_ != previewBracket) {
            dailyPreviewDay_ = dailyUtcKey_;
            dailyPreviewBracket_ = previewBracket;
            progress_.dailyRace = dailyUtcKey_ % 2 == 0;
            const auto preview = BuildDailyPlan(dailyUtcKey_, previewBracket, progress_.dailyRace);
            for (std::size_t i = 0; i < progress_.dailyPlanKinds.size(); ++i)
                progress_.dailyPlanKinds[i] = i < preview.size() ? preview[i].kind : 0;
        }
        snapshot.dailyRace = progress_.dailyRace;
        snapshot.dailyPlanKinds = progress_.dailyPlanKinds;
    }
    snapshot.dailyStreak = dailyStreak_;
    snapshot.dailyBestStreak = dailyBestStreak_;
    snapshot.dailyStreakRestore = training::dailyStreakView(dailyStreak_, lastCompletedUtcDay_,
                                                            lastDailyRestoreUtcDay_, dailyUtcKey_);
    snapshot.dailyStreakLapsed = dailyStreak_;
    snapshot.dailyRestoreDaysLeft = training::dailyRestoreDaysUntilReady(lastDailyRestoreUtcDay_, dailyUtcKey_);
    // A lapsed streak is not alive until restored, so it must not show as the current streak.
    if (snapshot.dailyStreakRestore.standing != training::DailyStreakStanding::alive) snapshot.dailyStreak = 0;
    const auto localToday = training::localDayNumber(std::time(nullptr));
    snapshot.trainingStreak = trainingStreak_.current(localToday);
    snapshot.trainingStreakBest = trainingStreak_.best;
    snapshot.trainingStreakToday = trainingStreak_.secondsOn(localToday);
    snapshot.detectedRankTier = detectedRankTier_;
    snapshot.lastCompletedUtcDay = lastCompletedUtcDay_;
    snapshot.dailyTodayUtc = dailyUtcKey_;
    snapshot.dailyBestTime = dailyBestTime_;
    snapshot.heatmapHits = heatmapSnapshot_;
    snapshot.stats = statsSnapshot_;
    snapshot.activity = activitySnapshot_;
    snapshot.sessionBests = bestsSnapshot_;
    snapshot.previousRunHeatmaps = previousRunHeatmaps_;
    snapshot.previousRunResults = previousRunResults_;
    snapshot.flagNotice = flagNotice_;
    snapshot.flagNoticeUntil = flagNoticeUntil_;
    snapshot.canFlag = defense_.has_value() || activeShooting;
    snapshot.reviewedAttack.clear();
    if (defense_ && defense_->review && defense_->play.clip)
        snapshot.reviewedAttack = std::to_string(defense_->playlist.shot() + 1) + " of " + std::to_string(defense_->playlist.count())
            + ": " + defense_->play.clip->title;
    if (defense_) {
        constexpr std::array rankNames{
            "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "Supersonic Legend"
        };
        const bool isGround = defense_->kind == DefenseSession::Kind::groundGame;
        const bool isFlow = defense_->kind == DefenseSession::Kind::matchFlow;
        snapshot.activeModeLabel = isGround ? "Ground Game" : isFlow ? "Offense" : "Defense";
        if (isGround || isFlow) {
            snapshot.activeTierLabel = isFlow
                ? training::mechanicsTierNames[training::offenseDifficulty(defense_->rankTier)]
                : rankNames.at(std::clamp(defense_->rankTier, 0, 7));
            snapshot.activeShotNumber = static_cast<int>(defense_->playlist.shot()) + 1;
            snapshot.activePackCode = isGround ? "Ground Game" : "Offense";
            snapshot.activeSourceRound = snapshot.activeShotNumber;
        } else {
            const auto slot = defense_->defenseSlot();
            const auto& sc = defense_->play.clip ? *defense_->play.clip : defense::recorded::scenarioAt(defense_->tier, slot);
            snapshot.activeTierLabel = defense_->focused() ? std::string("Focused - ") + sc.title
                : std::string(defense::recorded::tierLabels.at(std::clamp(defense_->tier, 0, 2)))
                + (defense_->bots ? " - Live - " : " - ") + sc.title;
            snapshot.activeShotNumber = static_cast<int>(defense_->playlist.shot()) + 1;
            snapshot.activePackCode = sc.replayId;
            snapshot.activeSourceRound = static_cast<int>(sc.eventTime * 1000.f);
        }
        if (defense_->test) {
            snapshot.activeTrialReason = isFlow ? "Too little space to choose a first touch"
                                                : "Single-jump carry was too easy and the attacker disappeared";
        }
        snapshot.activeMirrored = !defense_->order.empty() && defense_->order[defense_->playlist.shot()].mirrored;
    } else if (rings_) {
        snapshot.activeModeLabel = "Rings";
        snapshot.activeTierLabel = training::rings::modeNames.at(static_cast<std::size_t>(rings_->session.options().mode));
        snapshot.goals = rings_->session.passed();
    } else if (snapshot.aimActive) {
        const auto& run = *freestyle_->aim;
        snapshot.activeModeLabel = "Aim Trainer";
        snapshot.activeTierLabel = training::aim::modes[run.options.mode - training::aim::unlimited];
        snapshot.goals = run.hits;
        snapshot.timedRemaining = run.remaining();
    } else if (freestyle_) {
        snapshot.activeModeLabel = "Freestyle";
        snapshot.activeTierLabel = ascend::freestyle::setupPicks[freestyle_->setup].name;
        snapshot.goals = freestyle_->goals;
    } else if (freeplay_) {
        snapshot.activeModeLabel = "Freeplay";
        snapshot.activeTierLabel.clear();
        snapshot.goals = freeplay_->session.goals();
        snapshot.timedRemaining = static_cast<float>(freeplay_->session.remaining());
    } else if (activeShooting) {
        snapshot.activeModeLabel = snapshot.benchmarkRunning ? "Benchmark " + snapshot.benchmarkStep : attemptSettings_.title();
        snapshot.activeTierLabel = attemptSettings_.tierLabel();
        if (const auto* trial = activeTrial()) {
            snapshot.activeTierLabel = training::developerTrialTier(*trial);
            snapshot.activeTrialReason = trial->source;
        }
        snapshot.activeShotNumber = static_cast<int>(attemptSetup_.index) + 1;
        snapshot.activePackCode = attemptShot_.packCode;
        snapshot.activeSourceRound = attemptShot_.sourceRound;
        snapshot.activeMirrored = attemptSetup_.mirrored;
    } else if (OnWorkshopMap()) {
        snapshot.activeModeLabel = "Workshop";
        snapshot.activeTierLabel = workshop_->name;
    } else {
        snapshot.activeModeLabel.clear();
        snapshot.activeTierLabel.clear();
        snapshot.activePackCode.clear();
    }
    std::lock_guard lock(uiMutex_);
    std::swap(view_, snapshot);
}

void AscendTraining::SaveTrainingTime()
{
    if (unsavedTrainingSeconds_ == 0.) return;
    saveWriter_.enqueue(training::SaveFile::trainingTime, settingsPath_.parent_path() / "Ascend-training-time.txt",
        [totals = trainingSeconds_, days = trainingDays_](std::ostream& file) {
            file << std::setprecision(17);
            for (const auto seconds : totals) file << seconds << '\n';
            file << "days-v1\n";
            for (const auto& [day, row] : days) {
                file << day;
                for (double seconds : row) file << ' ' << seconds;
                file << '\n';
            }
        });
    saveWriter_.enqueue(training::SaveFile::trainingStreak, settingsPath_.parent_path() / "Ascend-training-streak.txt",
        [streak = trainingStreak_](std::ostream& file) {
            file << std::setprecision(17);
            training::writeTrainingStreak(file, streak);
        });
    unsavedTrainingSeconds_ = 0.;
    SaveActivity();
}

void AscendTraining::UpdateTrainingTime(float delta, bool countTime)
{
    int mode = -1;
    if (countTime && !launchFreeplay_ && !warmup_.awaitingSummary && InPractice() && !GamePaused()) {
        if (mechanicsLab_.tutor.running() && !mechanicsLab_.tutor.playerHeld()) mode = 9;
        else if (freeplay_ && !freeplay_->session.goalPending()) mode = 6;
        else if (defense_ && (defense_->phase == DefenseSession::Phase::playing
                 || (defense_->phase == DefenseSession::Phase::windup && defense_->startedAt >= 0.f)))
            mode = dailyActive_ ? 7 : defense_->kind == DefenseSession::Kind::matchFlow ? 5
                : defense_->kind == DefenseSession::Kind::groundGame ? 4 : 3;
        else if (progress_.playlist.phase() == training::Phase::shooting && !attemptSettings_.trial)
            mode = benchmarkRun_.id ? 8 : dailyActive_ ? 7 : attemptSettings_.exerciseIndex();
    }
    if (delta > 0.f && countTime && InPractice() && !GamePaused()
        && progress_.playlist.phase() == training::Phase::shooting) sessionPlayedSeconds_ += delta;
    if (mode != trainingTimeMode_) SaveTrainingTime();
    trainingTimeMode_ = mode;
    if (mode < 0 || delta <= 0.f) return;
    const auto day = std::time(nullptr) / 86400;
    trainingDays_[day][mode] += delta;
    while (!trainingDays_.empty() && trainingDays_.begin()->first <= day - 14) trainingDays_.erase(trainingDays_.begin());
    trainingSeconds_[mode] += delta;
    {
        using training::activity::Kind;
        const auto kind = mode == 3 ? Kind::defense : mode == 6 ? Kind::freeplay
            : mode == 9 ? mechanicsLab_.tutor.mode() == ascend::lab::Mode::horse ? Kind::horse : Kind::lab : Kind::count;
        if (kind != Kind::count) training::activity::add(activity_.entries, std::time(nullptr), kind, training::activity::any, 0, 0, 0, delta);
    }
    unsavedTrainingSeconds_ += delta;
    const bool dayCounted = trainingStreak_.add(delta, training::localDayNumber(std::time(nullptr)));
    if (dayCounted || unsavedTrainingSeconds_ >= 15.) SaveTrainingTime();
}
