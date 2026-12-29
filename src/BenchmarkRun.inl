// Runs The Benchmark on the game thread. Included in AscendTraining.cpp.
//
// One mechanic is one section with a set number of attempts. An attempt ends with a goal, when the
// mechanic's rules say it is over, on a reset or with Next Shot, and counts once. The same setup comes
// back, slightly varied, until it is made or missed three times in a row.

namespace {
// After an attempt counts: whether the next one repeats the setup, for the small hint under the HUD.
template <class Run>
void setBenchmarkHint(Run& run, training::benchmark::Station before, int played, int planned)
{
    run.hintShown = played < planned;
    run.hintRepeat = run.station.setup == before.setup;
}
}

void AscendTraining::LoadBenchmarks()
{
    using namespace training::benchmark;
    const auto folder = settingsPath_.parent_path();
    if (std::ifstream played(folder / "Ascend-tested-shots.txt"); played) {
        std::lock_guard lock(testedMutex_);
        training::readTested(played, tested_);
    }
    std::error_code error;
    // Timed tests from earlier versions. Only ever read, so that file stays as the player left it.
    if (std::ifstream timed(folder / "Ascend-benchmarks.txt"); timed && !read(timed, benchmarkLegacy_))
        cvarManager->log("Ascend-benchmarks.txt could not be read. Earlier timed benchmarks are not listed.");
    const auto path = folder / "Ascend-benchmark-runs.txt";
    const bool exists = std::filesystem::exists(path, error);
    std::ifstream saved(path);
    benchmarkReadError_ = error || (exists && !readHistory(saved, benchmarkHistory_));
    saved.close();
    // The first save rewrites the file in the new format, so keep the old one beside it.
    if (exists && !benchmarkReadError_)
        std::filesystem::copy_file(path, folder / "Ascend-benchmark-runs.backup.txt",
                                   std::filesystem::copy_options::skip_existing, error);
}

// --- Results by practice area ---

void AscendTraining::LoadAreas()
{
    const auto path = settingsPath_.parent_path() / "AscendAreas.txt";
    std::ifstream saved(path);
    if (!saved) return;
    std::lock_guard lock(benchmarkMutex_);
    areaLog_ = training::areas::read(saved);
    saved.close();
    if (areaLog_.readOnly) cvarManager->log("AscendAreas.txt comes from a newer Ascend, so practice areas are not saved.");
    if (!areaLog_.damaged) return;
    // The next save keeps only what could be read, so leave the original beside it.
    std::error_code error;
    std::filesystem::copy_file(path, settingsPath_.parent_path() / "AscendAreas.damaged.txt",
                               std::filesystem::copy_options::overwrite_existing, error);
    cvarManager->log("Part of AscendAreas.txt could not be read. A copy is in AscendAreas.damaged.txt.");
}

// A shot was released. One still open from before was never scored.
void AscendTraining::OpenAreaAttempt()
{
    CloseAreaAttempt(false);
    // Everyone's tries are counted: Stats names the most-missed setups. Practice This Next stays in the developer edition.
    if (attemptSettings_.benchmark || attemptSettings_.trial || dailyActive_ || defense_)
        return;
    openArea_.emplace(training::areas::areaOf(attemptSettings_.exercise, attemptShot_), std::clamp(attemptSettings_.tier, 0, 2));
}

void AscendTraining::CloseAreaAttempt(bool made)
{
    if (!openArea_) return;
    const auto [id, tier] = *std::exchange(openArea_, std::nullopt);
    std::lock_guard lock(benchmarkMutex_);
    training::areas::add(areaLog_, id, tier, {std::time(nullptr), made});
    ++areaRevision_;
    if (areaLog_.readOnly) return;
    saveWriter_.enqueue(training::SaveFile::areas, settingsPath_.parent_path() / "AscendAreas.txt",
        [areas = areaLog_.areas](std::ostream& out) { training::areas::write(out, areas); });
}

void AscendTraining::SaveBenchmarks()
{
    if (benchmarkReadError_) return; // Never replace a file that could not be read.
    saveWriter_.enqueue(training::SaveFile::benchmarks, settingsPath_.parent_path() / "Ascend-benchmark-runs.txt",
        [saved = benchmarkHistory_](std::ostream& out) { training::benchmark::writeHistory(out, saved); });
}

// The Benchmark plays the plugin's own pools, so it follows whatever shot files are installed.
void AscendTraining::SetBenchmarkPools()
{
    std::lock_guard lock(benchmarkMutex_);
    ++areaRevision_;
    if (catalog_) training::benchmark::setPowerPool(*catalog_);
    if (aerialCatalog_) training::benchmark::setAerialPool(*aerialCatalog_);
    if (doubleTapCatalog_) training::benchmark::setDoubleTapPool(*doubleTapCatalog_);
}

void AscendTraining::MarkTested(std::string_view group, int tier, const training::PackShot& shot)
{
    if (!training::developerFeaturesEnabled()) return;
    std::lock_guard lock(testedMutex_);
    if (!tested_.insert(training::testedKey(group, tier, shot)).second) return;
    saveWriter_.enqueue(training::SaveFile::tested, settingsPath_.parent_path() / "Ascend-tested-shots.txt",
        [saved = tested_](std::ostream& out) { training::writeTested(out, saved); });
}

bool AscendTraining::BenchmarkGoal()
{
    if (!attemptSettings_.benchmark) return true;
    return benchmarkRun_.tracker && benchmarkRun_.tracker->judge(true) == training::benchmark::Fail::none;
}

bool AscendTraining::StartBenchmarkMechanic(Settings settings)
{
    using namespace training::benchmark;
    const int index = benchmarkRun_.order.at(benchmarkRun_.step);
    const auto entry = entries().at(index);
    const int tier = benchmarkRun_.plan.tierFor(index);
    const auto barrier = benchmarkRun_.plan.barrierFor(index);
    const auto shots = shotsFor(entry, tier);
    if (shots.empty()) {
        Stop("Benchmark interrupted. A setup is missing.");
        return false;
    }
    settings.benchmark = true;
    // Only Power Shots ends on a wall hit, as Striker does. Everything else may play off the walls.
    settings.exercise = entry.feed == Feed::powerShots ? training::Exercise::striker : training::Exercise::aerialShots;
    settings.tier = tier;
    settings.trial = false;
    settings.aerialSetups = 0;
    settings.mode = 0;
    settings.difficulty = barrier.difficulty;
    settings.movingBarrier = barrier.on() ? barrier.movement : training::MovingBarrierMode::off;
    settings.allowBounces = benchmarkRun_.plan.bouncesFor(index);
    settings.unlimitedBoost.fill(true);
    settings.realisticBoost.fill(false);

    benchmarkShots_.clear();
    benchmarkBounds_.clear();
    benchmarkOrder_.clear();
    for (const auto& attempt : attemptSequence(static_cast<int>(shots.size()), benchmarkRun_.plan.choice(index).attempts)) {
        training::ShotSetup setup;
        setup.index = benchmarkShots_.size();
        setup.mirrored = attempt.mirrored;
        benchmarkOrder_.push_back(setup);
        benchmarkShots_.push_back(shots[attempt.shot]);
        benchmarkBounds_.push_back(shotBounds(shots[attempt.shot]));
    }
    benchmarkRun_.done = 0;
    benchmarkRun_.station = {};
    benchmarkRun_.streak = benchmarkRun_.bestStreak = 0;
    benchmarkRun_.seconds = 0.f;
    benchmarkRun_.misses = {};
    benchmarkRun_.counted = benchmarkRun_.uncounted = 0;
    benchmarkRun_.tracker.reset();
    benchmarkRun_.last = {};
    benchmarkRun_.attemptScored = false;
    benchmarkRun_.hintShown = false;
    if (benchmarkRun_.step == 0 && benchmarkRun_.done == 0 && !benchmarkRun_.parked[0]) {
        benchmarkRun_.introDismissed = false;
        benchmarkRun_.introAlpha = 1.f;
    }
    {
        std::lock_guard lock(benchmarkMutex_);
        MechanicResult test{entry.id, barrier};
        test.tier = tier;
        test.bounces = settings.allowBounces;
        benchmarkRun_.streakRecord = streakRecord(benchmarkHistory_.runs, test);
    }
    if (!StartPlaylist(settings)) {
        Stop("Benchmark interrupted. Open The Benchmark to start again.");
        return false;
    }
    trainingHudOpened_ = std::chrono::steady_clock::now(); // Show the full HUD for each new mechanic.

    const int planned = benchmarkRun_.plan.choice(index).attempts;
    int resumedAt = 0;
    if (benchmarkRun_.step < benchmarkRun_.parked.size() && benchmarkRun_.parked[benchmarkRun_.step]) {
        // Back to a mechanic left part way. StartPlaylist has just zeroed these, so restore them after it.
        const auto parked = *benchmarkRun_.parked[benchmarkRun_.step];
        const auto& result = parked.result;
        benchmarkRun_.parked[benchmarkRun_.step].reset();
        benchmarkRun_.done = resumedAt = result.attempts;
        progress_.goals = result.goals;
        benchmarkRun_.seconds = result.seconds;
        benchmarkRun_.misses = result.misses;
        benchmarkRun_.counted = result.counted;
        benchmarkRun_.uncounted = result.uncounted;
        benchmarkRun_.station = parked.station;
        benchmarkRun_.streak = progress_.streak = parked.streak;
        benchmarkRun_.bestStreak = sessionBestStreak_ = parked.bestStreak;
        if (benchmarkRun_.streakRecord > 0) benchmarkRun_.streakRecord = std::max(benchmarkRun_.streakRecord, parked.bestStreak);
        // Places shot number done and selects it in the playlist, so AdvanceBenchmark sees it as undecided.
        NextBenchmarkAttempt();
    }

    if (!(warmup_.active && benchmarkRun_.step == 0 && !resumedAt)) {
        training::hud::Announcement card;
        card.icon = training::hud::iconForTarget(entry.feed == Feed::powerShots ? 0 : 2);
        card.title = CurrentBenchmarkResult().name();
        card.lead = resumedAt ? "Back to" : benchmarkRun_.step ? "Up next" : "Benchmark";
        card.detail = resumedAt ? std::to_string(resumedAt) + " of " + std::to_string(planned) + " done"
            : std::to_string(benchmarkRun_.step + 1) + " of " + std::to_string(benchmarkRun_.order.size()) + ",  "
                + std::to_string(planned) + " attempts";
        card.holdSeconds = 0.f; // The card must not freeze play. It goes when the player starts the shot.
        card.showSeconds = 3.2f;
        AnnounceNext(std::move(card));
    }
    return true;
}

training::benchmark::MechanicResult AscendTraining::CurrentBenchmarkResult() const
{
    const int index = benchmarkRun_.order.at(benchmarkRun_.step);
    training::benchmark::MechanicResult result{training::benchmark::entries().at(index).id, benchmarkRun_.plan.barrierFor(index),
        progress_.goals, benchmarkRun_.done, benchmarkRun_.plan.choice(index).attempts,
        std::min(sessionBestStreak_, progress_.goals), benchmarkRun_.seconds, benchmarkRun_.misses};
    result.tier = benchmarkRun_.plan.tierFor(index);
    result.bounces = benchmarkRun_.plan.bouncesFor(index);
    result.counted = benchmarkRun_.counted;
    result.uncounted = benchmarkRun_.uncounted;
    return result;
}

// What the run would save if it ended now.
training::benchmark::Run AscendTraining::BenchmarkSoFar() const
{
    training::benchmark::Run run;
    if (!benchmarkRun_.id) return benchmarkRun_.result;
    run.complete = !benchmarkRun_.order.empty();
    // Plan order, whatever order the player took the mechanics in.
    for (std::size_t step = 0; step < benchmarkRun_.order.size(); ++step) {
        if (const auto result = BenchmarkStepResult(step)) run.mechanics.push_back(*result);
        run.complete = run.complete && step < benchmarkRun_.finished.size() && benchmarkRun_.finished[step];
    }
    return run;
}

// One step's result so far: finished, left part way, or the one on the field. Nothing if it has no attempts.
std::optional<training::benchmark::MechanicResult> AscendTraining::BenchmarkStepResult(std::size_t step) const
{
    if (step >= benchmarkRun_.order.size()) return {};
    if (step < benchmarkRun_.finished.size() && benchmarkRun_.finished[step]) {
        const auto& id = training::benchmark::entries().at(benchmarkRun_.order[step]).id;
        const auto& done = benchmarkRun_.result.mechanics;
        const auto found = std::ranges::find(done, id, &training::benchmark::MechanicResult::id);
        if (found != done.end()) return *found;
        return {};
    }
    if (step < benchmarkRun_.parked.size() && benchmarkRun_.parked[step]) return benchmarkRun_.parked[step]->result;
    if (step == benchmarkRun_.step && benchmarkRun_.done > 0) return CurrentBenchmarkResult();
    return {};
}

// Places the first attempt that has no result yet, or finishes the mechanic.
void AscendTraining::NextBenchmarkAttempt()
{
    navigation_.reset();
    retryPending_ = false;
    if (benchmarkRun_.done >= static_cast<int>(benchmarkOrder_.size())) {
        FinishBenchmarkMechanic();
        return;
    }
    const auto next = static_cast<std::size_t>(benchmarkRun_.done);
    shotOrder_.at(next) = benchmarkOrder_.at(std::min<std::size_t>(benchmarkRun_.station.setup, benchmarkOrder_.size() - 1));
    if (!PlaceShot(next, attemptSettings_)) {
        retryPending_ = true; // The field is not ready yet. Try again next tick.
        return;
    }
    if (progress_.playlist.phase() == training::Phase::afterGoal) progress_.playlist.advance(next);
    else progress_.playlist.select(next);
    firstTryAvailable_ = true;
    attemptCountedUnique_ = false;
}

// Called while an attempt is on the field, before the shared retry and navigation rules.
bool AscendTraining::AdvanceBenchmark()
{
    const bool skip = navigation_ == training::ShotDirection::next;
    navigation_.reset(); // There is no previous attempt, and an unplayed one cannot be skipped.
    if (skip && progress_.outcome == Outcome::running) {
        benchmarkRun_.skipping = true;
        Finish(Outcome::missed, "");
        benchmarkRun_.skipping = false;
    }
    const bool decided = benchmarkRun_.done > static_cast<int>(progress_.playlist.shot());
    if (!decided) return false;
    if (!skip && !retryPending_) {
        // A decided shot keeps a short moment to be seen, unless the player moves on. The last one of
        // a mechanic waits longer, so Count It and Don't Count still reach it.
        const auto since = std::chrono::duration<float>(std::chrono::steady_clock::now() - benchmarkRun_.attemptEnded).count();
        const bool lastOne = benchmarkRun_.done >= static_cast<int>(benchmarkOrder_.size());
        const bool goalPlaying = progress_.playlist.phase() == training::Phase::afterGoal;
        if (lastOne && since < 3.f) return false;
        if (!goalPlaying && since < 1.2f) return false;
    }
    NextBenchmarkAttempt();
    return true;
}

training::benchmark::Tracker* AscendTraining::BenchmarkTracker()
{
    using namespace training::benchmark;
    if (!benchmarkRun_.id || benchmarkRun_.step >= benchmarkRun_.order.size() || waitingForInput_) return nullptr;
    if (!benchmarkRun_.tracker) {
        const int index = benchmarkRun_.order[benchmarkRun_.step];
        benchmarkRun_.tracker = std::make_shared<Tracker>(entries().at(index), benchmarkRun_.plan.bouncesFor(index));
    }
    return benchmarkRun_.tracker.get();
}

void AscendTraining::BenchmarkTouch(CarWrapper& car)
{
    if (auto* tracker = BenchmarkTracker()) {
        benchmarkRun_.touched = true;
        tracker->redirectContact(!car.GetbOnGround() && car.GetNumWheelContacts() < 3);
    }
}

// One sample of the live attempt for the rules.
void AscendTraining::SampleBenchmarkAttempt(CarWrapper& car, training::Position position,
                                            training::Position velocity, float delta)
{
    training::perf::Scope profile("SampleBenchmarkAttempt");
    using namespace training::benchmark;
    auto* tracker = BenchmarkTracker();
    if (!tracker) return;
    auto frame = captureLabFrame(car, car.GetInput());
    frame.ball = {position.x, position.y, position.z};
    frame.ballVelocity = {velocity.x, velocity.y, velocity.z};
    frame.touching = std::exchange(benchmarkRun_.touched, false);
    if (frame.touching) benchmarkRun_.last.open = false; // The next attempt is under way.
    tracker->update(frame, delta);
    if (!tracker->over()) return;
    const Fail fail = tracker->judge(false);
    if (fail == Fail::none) Finish(Outcome::goal, "Counted.");
    else Finish(Outcome::missed, fail == Fail::noGoal || fail == Fail::noTouch ? "" : failText(fail));
}

void AscendTraining::CountBenchmarkAttempt(Outcome outcome, int volume)
{
    using namespace training::benchmark;
    const int played = static_cast<int>(progress_.playlist.shot()) + 1;
    // Each attempt is counted once, whatever ends it.
    if (played > benchmarkRun_.done) {
        const bool made = outcome == Outcome::goal;
        const int entry = benchmarkRun_.order.at(benchmarkRun_.step);
        if (!benchmarkRun_.skipping && attemptSetup_.index < benchmarkShots_.size())
            MarkTested("bench:" + training::benchmark::entries().at(entry).id, benchmarkRun_.plan.tierFor(entry),
                       benchmarkShots_[attemptSetup_.index]);
        const auto station = benchmarkRun_.station;
        benchmarkRun_.station.record(made);
        const int planned = benchmarkRun_.plan.choice(entry).attempts;
        setBenchmarkHint(benchmarkRun_, station, played, planned);
        Fail fail = Fail::none;
        if (!made) {
            const auto& tracker = benchmarkRun_.tracker;
            fail = tracker ? tracker->judge(outcome == Outcome::unexpectedGoal) : Fail::noTouch;
            if (fail == Fail::none) fail = Fail::noGoal;
            ++benchmarkRun_.misses[static_cast<int>(fail)];
            // A plain miss speaks for itself. Only a requirement of the mechanic needs explaining.
            if (fail != Fail::noGoal && fail != Fail::noTouch) {
                training::hud::Announcement card;
                card.icon = training::hud::iconForTarget(2);
                card.title = "Not Counted";
                card.detail = failText(fail);
                card.holdSeconds = 0.f;
                card.showSeconds = 2.4f;
                AnnounceNext(std::move(card));
            }
        }
        benchmarkRun_.last = {true, made, std::exchange(benchmarkRun_.attemptScored, false),
            training::benchmark::entries().at(benchmarkRun_.order.at(benchmarkRun_.step)).id, fail,
            station, benchmarkRun_.streak, benchmarkRun_.bestStreak};
        benchmarkRun_.streak = progress_.streak;
        benchmarkRun_.bestStreak = sessionBestStreak_;
        benchmarkRun_.done = played;
        benchmarkRun_.attemptEnded = std::chrono::steady_clock::now();
        // For working out why an attempt did or did not count.
        const auto& tracker = benchmarkRun_.tracker;
        cvarManager->log("Benchmark " + training::benchmark::entries().at(entry).id + " attempt " + std::to_string(played) + "/"
            + std::to_string(planned) + ": " + (made ? "made" : "missed") + " (" + (made ? "counted" : failText(fail)) + "), touches "
            + std::to_string(tracker ? tracker->touches() : 0) + ", resets " + std::to_string(tracker ? tracker->resets() : 0)
            + ", backboard " + (tracker && tracker->boarded() ? "yes" : "no") + ", outcome " + std::to_string(static_cast<int>(outcome)));
    }
    if (outcome != Outcome::goal || benchmarkRun_.streakRecord <= 0 || progress_.streak <= benchmarkRun_.streakRecord) return;
    const bool first = !benchmarkRun_.recordShown;
    benchmarkRun_.recordShown = true;
    benchmarkRun_.streakRecord = progress_.streak;
    if (first) progress_.noticeUntil = benchmarkRun_.attemptEnded + std::chrono::seconds(4);
    training::playMenuSound(first ? training::MenuSound::newRecord : training::MenuSound::extendRecord, volume);
}

// Count It and Don't Count: the player's own call on the attempt that just ended.
void AscendTraining::OverrideBenchmarkAttempt(bool made)
{
    using namespace training::benchmark;
    auto& last = benchmarkRun_.last;
    if (!benchmarkRun_.id || !last.open || last.made == made || benchmarkRun_.step >= benchmarkRun_.order.size()) return;
    int volume = 100;
    {
        std::lock_guard lock(uiMutex_);
        volume = settings_.menuVolume;
    }
    auto& misses = benchmarkRun_.misses;
    benchmarkRun_.station = last.station;
    benchmarkRun_.station.record(made);
    setBenchmarkHint(benchmarkRun_, last.station, benchmarkRun_.done,
                     benchmarkRun_.plan.choice(benchmarkRun_.order.at(benchmarkRun_.step)).attempts);
    if (made) {
        ++progress_.goals;
        progress_.streak = last.streak + 1;
        sessionBestStreak_ = std::max(last.bestStreak, progress_.streak);
        int& kind = misses[static_cast<int>(last.fail)];
        kind = std::max(0, kind - 1);
        ++benchmarkRun_.counted;
    } else {
        progress_.goals = std::max(0, progress_.goals - 1);
        progress_.streak = 0;
        sessionBestStreak_ = last.bestStreak;
        last.fail = Fail::markedByPlayer;
        ++misses[static_cast<int>(Fail::markedByPlayer)];
        ++benchmarkRun_.uncounted;
    }
    last.made = made;
    benchmarkRun_.streak = progress_.streak;
    benchmarkRun_.bestStreak = sessionBestStreak_;
    lastHudShotResult_ = made ? Outcome::goal : Outcome::missed;
    hudShotResultUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    training::hud::Announcement card;
    card.icon = training::hud::iconForTarget(2);
    card.title = made ? "Counted" : "Not Counted";
    card.detail = made ? "Marked as made" : "Marked as missed";
    card.holdSeconds = 0.f;
    card.showSeconds = 1.6f;
    AnnounceNext(std::move(card));
    training::playMenuSound(training::MenuSound::accept, volume);
}

// Keys act on a press. Buttons have to be held, since both sit on the sticks.
void AscendTraining::PollBenchmarkOverrides(bool countKey, bool dontKey, unsigned buttons, unsigned countMask, unsigned dontMask)
{
    const auto now = std::chrono::steady_clock::now();
    const auto poll = [&](bool key, bool& keyWas, bool button, std::chrono::steady_clock::time_point& since, bool& fired, bool made) {
        if (key && !std::exchange(keyWas, key)) OverrideBenchmarkAttempt(made);
        keyWas = key;
        if (!button) {
            since = {};
            fired = false;
        } else if (since == std::chrono::steady_clock::time_point{}) since = now;
        else if (!fired && std::chrono::duration<float>(now - since).count() >= .5f) {
            fired = true;
            OverrideBenchmarkAttempt(made);
        }
    };
    poll(countKey, benchmarkCountKeyHeld_, (buttons & countMask) != 0, benchmarkCountHeld_, benchmarkCountFired_, true);
    poll(dontKey, benchmarkDontKeyHeld_, (buttons & dontMask) != 0, benchmarkDontHeld_, benchmarkDontFired_, false);
}

// The current mechanic is done: keep its result and mark it so the pause menu cannot offer it again.
void AscendTraining::RecordBenchmarkStep()
{
    benchmarkRun_.result.mechanics.push_back(CurrentBenchmarkResult());
    benchmarkRun_.finished.at(benchmarkRun_.step) = true;
    benchmarkRun_.parked.at(benchmarkRun_.step).reset();
    benchmarkRun_.recordShown = false;
    benchmarkRun_.last = {};
    benchmarkRun_.attemptScored = false;
}

void AscendTraining::FinishBenchmarkMechanic()
{
    RecordBenchmarkStep();
    if (const auto next = training::benchmark::nextUnfinished(benchmarkRun_.finished, benchmarkRun_.step)) {
        benchmarkRun_.step = *next;
        StartBenchmarkMechanic(attemptSettings_);
        return;
    }
    auto run = BenchmarkSoFar();
    run.time = std::time(nullptr);
    run.complete = true;
    KeepBenchmarkRun(std::move(run));
    if (warmup_.active) {
        int volume = 100;
        {
            std::lock_guard lock(uiMutex_);
            volume = settings_.menuVolume;
        }
        CompleteWarmupBlock(volume);
        return;
    }
    benchmarkRun_ = {};
    Stop("Benchmark complete.");
    OpenBenchmarkMenu();
}

void AscendTraining::OpenBenchmarkMenu()
{
    openBenchmark_ = true;
    if (!menuOpen_ && !InOnlineMatch()) cvarManager->executeCommand("togglemenu rl_power_shots", false);
}

// Every way out of a running benchmark passes through Stop. Attempts already played are held
// until the player says whether to save them.
void AscendTraining::LeaveBenchmark()
{
    auto run = BenchmarkSoFar();
    const bool active = benchmarkRun_.id != 0;
    benchmarkRun_ = {};
    benchmarkPending_ = false;
    if (!active) return;
    attemptSettings_.benchmark = false;
    const auto choice = benchmarkQuit_.exchange(BenchmarkQuit::none);
    if (warmup_.active || run.attempts() == 0) return;
    run.time = std::time(nullptr);
    if (choice == BenchmarkQuit::save) KeepBenchmarkRun(std::move(run));
    if (choice != BenchmarkQuit::none) return;
    {
        std::lock_guard lock(benchmarkMutex_);
        benchmarkUnsaved_ = std::move(run);
        benchmarkView_ = BenchmarkView::home;
        benchmarkTrail_.clear();
    }
    OpenBenchmarkMenu();
}

// Play another mechanic next. The one on the field keeps what it has, to carry on from later.
void AscendTraining::JumpToBenchmarkStep(std::size_t step)
{
    auto& run = benchmarkRun_;
    if (!run.id || benchmarkPending_ || step >= run.order.size() || run.parked.size() != run.order.size()
        || run.finished.size() != run.order.size() || run.finished[step] || step == run.step) return;
    if (run.done >= run.plan.choice(run.order[run.step]).attempts) {
        RecordBenchmarkStep(); // Every attempt was played. Only the move on to the next one was left.
    } else if (run.done > 0) {
        // An attempt on the field that is not decided yet is dropped, not counted.
        run.parked[run.step] = BenchmarkRun::Parked{CurrentBenchmarkResult(), run.station, run.streak, run.bestStreak};
    } else {
        run.parked[run.step].reset();
    }
    run.last = {};
    run.recordShown = false;
    run.step = step;
    StartBenchmarkMechanic(attemptSettings_);
}

// Runs before Tick's open-menu return, because these buttons must work while the menu is open.
void AscendTraining::TickBenchmarkMenu()
{
    if (const int jump = benchmarkJump_.exchange(-1); jump >= 0 && benchmarkQuit_.load() == BenchmarkQuit::none)
        JumpToBenchmarkStep(static_cast<std::size_t>(jump));
    if (benchmarkQuit_.load() == BenchmarkQuit::none) return;
    if (benchmarkRun_.id) Stop("Benchmark ended early.");
    benchmarkQuit_ = BenchmarkQuit::none;
}

// Another mode was chosen during a run, or before its leftovers were saved. Ask first, then go there.
bool AscendTraining::HoldForBenchmark(Action request)
{
    if (benchmarkRun_.id) Stop("Benchmark ended early.");
    std::lock_guard lock(benchmarkMutex_);
    if (!benchmarkUnsaved_) return false;
    benchmarkNext_ = request;
    return true;
}
