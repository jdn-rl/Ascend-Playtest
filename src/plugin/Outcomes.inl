// The backboard, ball blocks, goals and how an attempt ends. Included by AscendTraining.cpp.

std::optional<training::Rectangle> AscendTraining::BackboardPanel() const
{
    if (!training::backboardPanelEnabled || (attemptSettings_.aerial() && !playerTouchedBall_)
        || !backboardBarrierActive_ || attemptSettings_.difficulty == training::Difficulty::fullGoal
        || attemptSettings_.movingBarrier != training::MovingBarrierMode::realisticKeeper) return {};
    return training::backboardPanelBounds(attemptSettings_.difficulty, backboardBarrierStartSide_,
                                         backboardBarrierTravelSeconds_);
}

std::optional<training::Rebound> AscendTraining::BlockClosedNet(BallWrapper& ball, training::Position previous,
    training::Position position, training::Position velocity, float radius, float centerX, float plane)
{
    const float away = plane < 0.f ? -1.f : 1.f;
    const auto local = [&](training::Position p) {
        p.x -= centerX;
        return training::orient(p, away);
    };
    auto rebound = training::blockerRebound(local(previous), local(position), training::orient(velocity, away),
                                            radius, {}, std::abs(plane));
    if (!rebound) return rebound;
    rebound->location = training::orient(rebound->location, away);
    rebound->location.x += centerX;
    rebound->velocity = training::orient(rebound->velocity, away);
    ball.SetLocation(toGame(rebound->location));
    ball.SetVelocity(toGame(rebound->velocity));
    return rebound;
}

void AscendTraining::BlockBall(BallWrapper& ball, training::Position position, training::Position velocity, float delta)
{
    const auto sampledFrom = previousBall_;
    previousBall_ = position;
    const float away = -fieldSign_;
    if (velocity.y * away > 0) {
        if (const auto rebound = BlockClosedNet(ball, sampledFrom, position, velocity, ballRadius_,
                closedGoalCenterX_, closedGoalPlane_)) {
            previousBall_ = rebound->location;
            sampledBallYSpeed_ = rebound->velocity.y;
            if (training::contactEndsPlay(attemptSettings_.exercise, training::PlaySurface::backboard, playerTouchedBall_)
                && progress_.outcome == Outcome::running) Finish(Outcome::blocked, "Shot hit an arena wall.");
        }
        return;
    }
    if (goalTarget_) {
        // Looked at a tick ahead, so a fast shot has hit it before the game calls the goal.
        auto reach = position;
        if (velocity.y * fieldSign_ > 0) {
            const float lead = std::clamp(delta * 1.5f, 1.f / 120.f, 1.f / 20.f);
            reach = {position.x + velocity.x * lead, position.y + velocity.y * lead, position.z + velocity.z * lead};
        }
        if (progress_.outcome == Outcome::running && goalTarget_->strike(sampledFrom, reach)) PlayKnock();
        return;
    }
    if (!training::barrierUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier)) {
        return;
    }
    const auto local = [&](training::Position p) {
        p.x -= goalCenterX_;
        return training::orient(p, fieldSign_);
    };
    // A fast shot can cross the goal line and fire the native goal between two ticks, so test a tick ahead.
    auto reach = position;
    if (velocity.y * fieldSign_ > 0) {
        const float lead = std::clamp(delta * 1.5f, 1.f / 120.f, 1.f / 20.f);
        reach = {position.x + velocity.x * lead, position.y + velocity.y * lead, position.z + velocity.z * lead};
    }
    const float backboardPlane = std::abs(goalPlane_) - training::backboardPanelInset;
    if (reach.y * fieldSign_ >= backboardPlane - ballRadius_) {
        if (const auto panel = BackboardPanel()) {
            if (const auto deflection = training::backboardPanelRebound(local(sampledFrom), local(reach),
                    training::orient(velocity, fieldSign_), ballRadius_, *panel, backboardPlane)) {
                previousBall_ = training::orient(deflection->location, fieldSign_);
                previousBall_.x += goalCenterX_;
                const auto reflectedVelocity = training::orient(deflection->velocity, fieldSign_);
                ball.SetLocation(toGame(previousBall_));
                ball.SetVelocity(toGame(reflectedVelocity));
                sampledBallYSpeed_ = reflectedVelocity.y;
                return;
            }
        }
    }
    const auto rebound = attemptSettings_.movingBarrier == training::MovingBarrierMode::realisticKeeper
        ? training::keeperRebound(local(sampledFrom), local(reach),
            training::orient(velocity, fieldSign_), ballRadius_, keeperPolygon_, std::abs(goalPlane_))
        : training::blockerRebound(local(sampledFrom), local(reach),
            training::orient(velocity, fieldSign_), ballRadius_, hole_, std::abs(goalPlane_));
    if (!rebound) {
        return;
    }
    previousBall_ = training::orient(rebound->location, fieldSign_);
    previousBall_.x += goalCenterX_;
    ball.SetLocation(toGame(previousBall_));
    ball.SetVelocity(toGame(training::orient(rebound->velocity, fieldSign_)));
    // Before the player touches it, the bounce is the setup's own path: it comes back and the attempt goes on.
    const bool touched = playerTouchedBall_ || ball.GetLastTouchTime() != launchTouchTime_;
    if (touched && progress_.outcome == Outcome::running) {
        const auto hitLocal = local(previousBall_);
        RecordGoalHit(hitLocal.x, hitLocal.z, false);
        Finish(Outcome::blocked, "Shot hit the goal barrier.");
    }
}

void AscendTraining::PlayKnock()
{
    int volume;
    { std::lock_guard lock(uiMutex_); volume = settings_.menuVolume; }
    training::playMenuSound(training::MenuSound::targetKnock, volume);
}

void AscendTraining::OnGoal(BallWrapper& ball)
{
    if (waitingForInput_ || progress_.playlist.phase() != training::Phase::shooting || !InPractice()
        || !ball || ball.memory_address != ballAddress_) {
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != serverAddress_) {
        return;
    }

    if (progress_.outcome == Outcome::blocked) {
        progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
        // A Benchmark has no retry, and asking for one would skip the goal replay.
        if (!attemptSettings_.benchmark) retryPending_ = true;
        return;
    }
    // A Benchmark attempt the rules already decided only lets the replay happen.
    if (attemptSettings_.benchmark && progress_.outcome != Outcome::running) {
        progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
        return;
    }
    const auto position = fromGame(ball.GetLocation());
    if (position.y * fieldSign_ < std::abs(goalPlane_) - ballRadius_) {
        if (position.y * fieldSign_ < -4000) {
            progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
            Finish(Outcome::missed, blueGoal_ ? "Aim at the blue goal." : "Aim at the orange goal.");
        }
        return;
    }

    const auto velocity = fromGame(ball.GetVelocity());
    if (goalTarget_) {
        if (goalTarget_->strike(previousBall_, position)) PlayKnock();
        if (!goalTarget_->down()) {
            progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
            if (!attemptSettings_.benchmark) retryPending_ = true;
            const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
            RecordGoalHit(hitLocal.x, hitLocal.z, false);
            Finish(Outcome::missed, "Missed the target.");
            return;
        }
    }
    const bool hitBarrierOnGoal = training::barrierUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier)
        && (attemptSettings_.movingBarrier == training::MovingBarrierMode::realisticKeeper
            ? training::keeperRebound(training::orient({previousBall_.x - goalCenterX_, previousBall_.y, previousBall_.z}, fieldSign_),
                training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_),
                training::orient(velocity, fieldSign_), ballRadius_, keeperPolygon_, std::abs(goalPlane_)).has_value()
            : training::blockerRebound(training::orient({previousBall_.x - goalCenterX_, previousBall_.y, previousBall_.z}, fieldSign_),
                training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_),
                training::orient(velocity, fieldSign_), ballRadius_, hole_, std::abs(goalPlane_)).has_value());
    if (hitBarrierOnGoal) {
        progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
        Finish(Outcome::unexpectedGoal, "Reset to try the shot again.");
        cvarManager->log("Striker: native goal fired before the goal barrier resolved.");
        return;
    }

    if (attemptSettings_.doubleTaps() && attemptSettings_.tier > 0
        && (!attemptBackboard_ || !attemptDoubleTap_)) {
        progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
        retryPending_ = true;
        const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
        RecordGoalHit(hitLocal.x, hitLocal.z, false);
        Finish(Outcome::missed, "Touch the backboard or ceiling, then follow up in the air.");
        return;
    }
    const bool qualifies = BenchmarkGoal() && (!dailyActive_
        || dailyMechanics_.qualifies(progress_.dailyRace ? 0 : dailyPlan_[dailySlotIndex_].kind));
    const float crossingKph = .036f * ball.GetVelocity().magnitude();
    if (!training::sharableMode() && !attemptSettings_.benchmark && !dailyActive_ && attemptSettings_.minShotSpeed > 0
        && std::isfinite(crossingKph) && crossingKph < static_cast<float>(attemptSettings_.minShotSpeed)) {
        progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), false);
        retryPending_ = true;
        const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
        RecordGoalHit(hitLocal.x, hitLocal.z, false);
        const auto slow = "Too slow: " + std::to_string(static_cast<int>(crossingKph)) + " km/h. Needs "
            + std::to_string(attemptSettings_.minShotSpeed) + ".";
        Finish(Outcome::missed, slow.c_str());
        return;
    }
    if (progress_.playlist.beginGoalSequence(server.ShouldPlayReplay(), qualifies)) {
        if (!qualifies) {
            if (attemptSettings_.benchmark) benchmarkRun_.attemptScored = true;
            Finish(Outcome::missed, attemptSettings_.benchmark ? "Not counted." : "Objective incomplete. Try this shot again.");
            return;
        }
        const float goalSpeedKph = .036f * ball.GetVelocity().magnitude();
        if (std::isfinite(goalSpeedKph) && goalSpeedKph > 1.f) {
            attemptGoalSpeedKph_ = goalSpeedKph;
            sessionMaxSpeedKph_ = std::max(sessionMaxSpeedKph_, goalSpeedKph);
            sessionSpeedSumKph_ += goalSpeedKph;
            ++sessionSpeedCount_;
        }
        const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
        RecordGoalHit(hitLocal.x, hitLocal.z, true);
        retryPending_ = false;
        Finish(Outcome::goal, "Goal. The playlist advances after the replay.");
    }
}

void AscendTraining::Finish(Outcome outcome, const char* message, bool showFeedback)
{
    int volume = 100;
    {
        std::lock_guard lock(uiMutex_);
        volume = settings_.menuVolume;
    }
    const auto saveRecordsFile = [&] {
        training::perf::Scope profile("saveRecordsFile");
        saveWriter_.enqueue(training::SaveFile::records, settingsPath_.parent_path() / "BetterTraining-records.txt",
            [streak = progress_.bestStreak, legacy = progress_.legacyTimedBest,
            attack = progress_.bestTimeAttack, survival = progress_.bestSurvival,
            attackDuration = progress_.bestTimeAttackDuration, survivalDuration = progress_.bestSurvivalDuration,
             time = progress_.bestTime](std::ostream& records) {
                for (int t = 0; t < training::recordTierCount; ++t) {
                    for (int b = 0; b < 4; ++b) {
                        records << streak[t][b] << ' ' << std::setprecision(17) << legacy[t][b] << ' '
                                << attack[t][b] << ' ' << survival[t][b] << ' ' << time[t][b] << ' '
                                << attackDuration[t][b] << ' ' << survivalDuration[t][b] << '\n';
                    }
                }
            });
    };
    if (outcome == Outcome::goal) {
        const auto now = std::chrono::steady_clock::now();
        const int tier = attemptSettings_.recordTier();
        const auto barrier = attemptSettings_.difficulty;
        const int opening = training::goalSlot(barrier, attemptSettings_.movingBarrier);
        auto result = training::RecordResult::none;
        if (attemptSettings_.mode != 3) progress_.noticeUntil = {};
        ++progress_.goals;
        CloseAreaAttempt(true);
        if (firstTryAvailable_) ++sessionFirstTryGoals_;
        firstTryAvailable_ = true;
        attemptCountedUnique_ = false;
        ++progress_.streak;
        sessionBestStreak_ = std::max(sessionBestStreak_, progress_.streak);
        {
            using training::AerialShotType;
            const AerialShotType shotType = training::classifyAerialGoal(
                attemptFlipResets_, attemptDoubleTap_, attemptMaxAirStreak_, attemptAirborneTouches_);
            ++sessionShotTypes_[static_cast<std::size_t>(shotType)];
        }

        if (attemptSettings_.benchmark || dailyActive_ || attemptSettings_.filteredAerial()) {
            // FinalizeDaily or LaunchDailySlot runs after replay finishes in UpdatePlaylist.
        } else if (attemptSettings_.mode == 0) {
            result = progress_.streakRecords.score(tier, barrier, progress_.streak, progress_.bestStreak[tier][opening],
                                                   attemptSettings_.movingBarrier);
        } else if (attemptSettings_.mode == 1) {
            const int previousBest = timedBestGoals_[attemptSettings_.exerciseIndex()][attemptSettings_.tier];
            if (!attemptSettings_.filteredAerial() && !timedRecordAnnounced_ && progress_.goals > previousBest) {
                timedRecordAnnounced_ = true;
                progress_.noticeUntil = now + std::chrono::seconds(4);
                training::playMenuSound(training::MenuSound::newRecord, volume);
            }
        } else if (attemptSettings_.mode == 2) {
            const float shotSec = std::chrono::duration<float>(now - shotReleasedAt_).count();
            {
                const auto rules = training::timeAttackRules(attemptSettings_.exercise, attemptSettings_.tier);
                const bool clean = attemptSettings_.doubleTaps() ? !attemptFloorBounce_ : shotSec <= 2.f;
                const float powerBonus = training::timeAttackPowerBonusSeconds(attemptGoalSpeedKph_, attemptSettings_.tier);
                const float bonus = (clean ? rules.clean : rules.regular) + powerBonus;
                const float awarded = std::clamp(rules.start + 15.f - timeAttackRemaining_, 0.f, bonus);
                timeAttackRemaining_ += awarded;
                progress_.timeAttackRemaining = timeAttackRemaining_;
                progress_.timeAttackDeltaAmount = awarded;
                progress_.timeAttackDeltaUntil = now + std::chrono::milliseconds(1350);
                progress_.timeAttackBonusFlags = (clean ? training::timeAttackCleanBonusFlag : 0u)
                    | (powerBonus > 0.f ? training::timeAttackPowerBonusFlag : 0u);
                lastClockTickSecond_ = -1;
            }
            if (result == training::RecordResult::none && timeAttackRemaining_ > 0.f) {
                training::playMenuSound(training::MenuSound::timeBonus, volume);
            }
        } else if (attemptSettings_.mode == 3) {
            if (progress_.streak % training::survivalHealInterval == 0
                && survivalHearts_ < training::survivalMaxHeartsForTier(attemptSettings_.tier)) {
                ++survivalHearts_;
                progress_.survivalHeartGained = true;
                progress_.survivalHeartEventUntil = now + std::chrono::milliseconds(650);
                training::playMenuSound(training::MenuSound::heartHeal, volume);
            }
            progress_.hearts = survivalHearts_;
            if (progress_.goals > progress_.bestSurvival[tier][opening]) {
                progress_.bestSurvival[tier][opening] = progress_.goals;
                result = survivalRecordShown_ ? training::RecordResult::extension : training::RecordResult::newRecord;
                survivalRecordShown_ = true;
            }
        }
        if (result != training::RecordResult::none) {
            const bool first = result == training::RecordResult::newRecord;
            if (first && attemptSettings_.mode != 3) progress_.noticeUntil = now + std::chrono::seconds(4);
            training::playMenuSound(first ? training::MenuSound::newRecord : training::MenuSound::extendRecord, volume);
            if (!dailyActive_ && !attemptSettings_.benchmark) saveRecordsFile();
        } else if (training::isStreakMilestone(progress_.streak)) {
            training::playMenuSound(training::MenuSound::streakTier, volume);
        }
    } else {
        firstTryAvailable_ = false;
        progress_.streak = 0;
        progress_.streakRecords = {};
        if (attemptSettings_.mode != 3) progress_.noticeUntil = {};
        const auto now = std::chrono::steady_clock::now();
        if (attemptSettings_.mode == 2 && !dailyActive_ && timeAttackRemaining_ > 0.f
            && (outcome == Outcome::blocked || outcome == Outcome::missed)) {
            const float penalty = std::min(timeAttackRemaining_, training::timeAttackPenaltySeconds);
            timeAttackRemaining_ -= penalty;
            progress_.timeAttackRemaining = timeAttackRemaining_;
            progress_.timeAttackDeltaAmount = -penalty;
            progress_.timeAttackDeltaUntil = now + std::chrono::milliseconds(1350);
            training::playMenuSound(training::MenuSound::timePenalty, volume);
        }
        if (attemptSettings_.mode == 3 && survivalHearts_ > 0) {
            --survivalHearts_;
            progress_.hearts = survivalHearts_;
            progress_.survivalHeartGained = false;
            progress_.survivalHeartEventUntil = now + std::chrono::milliseconds(650);
            training::playMenuSound(training::MenuSound::heartLost, volume);
        }
    }
    progress_.outcome = outcome;
    if (showFeedback) {
        lastHudShotResult_ = outcome;
        hudShotResultUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    } else {
        hudShotResultUntil_ = {};
    }
    progress_.message = message;
    if (attemptSettings_.benchmark) CountBenchmarkAttempt(outcome, volume);
    else if (attemptSettings_.trial && attemptSetup_.index < trialShots_.size())
        MarkTested("trial:" + std::to_string(attemptSettings_.exerciseIndex()), attemptSettings_.tier,
                   trialShots_[attemptSetup_.index]->shot);
}
