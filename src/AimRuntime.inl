// Aim Trainer shares Freestyle's ball and car placement, with its own single-shot rules.
void AscendTraining::CountAimShot()
{
    auto& runtime = *freestyle_;
    auto& run = *runtime.aim;
    if (runtime.endedAt != std::chrono::steady_clock::time_point{} || run.over) return;
    runtime.endedAt = std::chrono::steady_clock::now();
    auto records = std::make_shared<training::aim::Records>(*progress_.aimRecords);
    const bool firstBest = !run.newBest;
    run.count(*records);
    progress_.aimRecords = records;
    saveWriter_.enqueue(training::SaveFile::aim, settingsPath_.parent_path() / "AscendAim-records.txt",
        [records](std::ostream& file) { training::aim::write(file, *records); });
    runtime.cheer = firstBest && run.newBest && run.prior > 0;
    runtime.knock = run.attempt.hit;
    if (!runtime.knock) runtime.aimMissAt = runtime.endedAt;
}

// A reset before taking off just rerolls the setup. Once launched, it costs exactly one miss.
void AscendTraining::ResetAim()
{
    auto& runtime = *freestyle_;
    auto& run = *runtime.aim;
    if (run.over) return;
    if (!runtime.waiting && !run.attempt.complete) {
        run.attempt.finish();
        CountAimShot();
    }
    if (!run.over) PlaceFreestyle();
}

void AscendTraining::UpdateAim(float delta, int volume)
{
    RefreshStaleShotBindings();
    PollShotBindings();
    if (!freestyle_ || !freestyle_->aim || GamePaused() || !InPractice()) return;
    auto& runtime = *freestyle_;
    auto& run = *runtime.aim;
    run.tick(delta);
    if (std::exchange(runtime.knock, false)) {
        training::playMenuSound(training::MenuSound::targetKnock, volume);
        training::playPointsSound(std::min(7, (run.chain - 1) / 2 + int(run.attempt.bull)), volume);
    }
    if (std::exchange(runtime.cheer, false)) training::playMenuSound(training::MenuSound::newRecord, volume);
    const bool settled = std::chrono::steady_clock::now() - runtime.endedAt >= std::chrono::milliseconds(420);
    if (run.over) {
        if (settled) FinishAim(volume);
        return;
    }
    if (runtime.placeNext || (run.attempt.complete && settled)) PlaceFreestyle();
    else if (runtime.waiting) {
        auto server = gameWrapper->GetGameEventAsServer();
        if (auto ball = server ? server.GetBall() : BallWrapper{0}; ball && ball.memory_address == runtime.ball)
            HoldFreestyleBall(ball);
    }
}

void AscendTraining::FinishAim(int volume)
{
    namespace aim = training::aim;
    const auto& run = *freestyle_->aim;
    const auto o = run.options;
    training::RunSummary s;
    s.iconKind = aim::glyph;
    s.modeLabel = "Aim Trainer";
    s.tierLabel = std::string(aim::surfaces[o.surface]) + "  /  " + aim::modes[o.mode - aim::unlimited];
    s.headlineLabel = o.mode == aim::timed ? "Score" : "Best streak";
    s.headlineValue = std::to_string(run.score());
    s.goals = run.hits;
    s.attempts = run.hits + run.misses;
    s.elapsedSeconds = run.elapsed;
    s.headlineDetail = "in " + clockText(run.elapsed);
    s.bestStreak = run.longest;
    s.recordValue = std::to_string(progress_.aimRecords->record(o));
    s.isNewRecord = run.newBest;
    if (run.newBest && run.prior > 0) s.previousValue = std::to_string(run.prior);
    if (warmup_.active) {
        s.isWarmupBlock = true;
        s.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size());
        s.warmupHasNext = warmup_.index + 1 < warmup_.queue.size();
        if (s.warmupHasNext) s.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        warmup_.awaitingSummary = warmup_.pendingCleanup = true;
    } else Stop("Aim Trainer complete.");
    progress_.lastSummary = std::move(s);
    progress_.summaryReady = true;
    training::playMenuSound(training::MenuSound::accept, volume);
    if (!menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}
