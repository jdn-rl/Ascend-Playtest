// The per-tick update of a shot playlist. Included by AscendTraining.cpp.

void AscendTraining::UpdatePlaylist(float delta)
{
    training::perf::Scope profile("UpdatePlaylist");
    if (waitingForInput_) feedCheck_ = "playlist inactive or paused";
    const auto phase = progress_.playlist.phase();
    if (phase == training::Phase::idle) {
        return;
    }
    const bool inFreePlay = gameWrapper->IsInFreeplay();
    const bool inReplay = gameWrapper->IsInReplay();
    const bool goalSequence = phase == training::Phase::afterGoal;
    const auto liveServer = gameWrapper->GetGameEventAsServer();
    const bool transitioning = goalSequence && (gameWrapper->IsInGame()
        || (liveServer && liveServer.memory_address == serverAddress_));
    if (InOnlineMatch() || gameWrapper->IsInCustomTraining()
        || (!inFreePlay && !inReplay && !transitioning)) {
        Stop("Choose a playlist and press Play.");
        return;
    }
    PollShotBindings();
    if (attemptSettings_.benchmark && !GamePaused() && !AnnouncementHolding()) benchmarkRun_.seconds += delta;
    if (phase == training::Phase::complete || (GamePaused() && !goalSequence)) {
        return;
    }
    if (attemptSettings_.mode == 1 && !warmup_.active && !dailyActive_ && timedSessionStarted_
        && (inFreePlay || goalSequence) && !GamePaused() && !menuOpen_ && !menuInputSuppressed_) {
        timedSessionRemaining_ = std::max(0.f, timedSessionRemaining_ - delta);
        progress_.timedRemaining = timedSessionRemaining_;
        if (!timedWarnedEnd_ && timedSessionRemaining_ <= 20.f && !warmup_.active) {
            timedWarnedEnd_ = true;
            int volume;
            { std::lock_guard lock(uiMutex_); volume = settings_.menuVolume; }
            training::playMenuSound(training::MenuSound::warmupWarn, volume);
        }
        if (timedSessionRemaining_ <= 5.0f && timedSessionRemaining_ > 0.f && !warmup_.active) {
            const int sec = static_cast<int>(std::ceil(timedSessionRemaining_));
            if (sec != lastClockTickSecond_) {
                lastClockTickSecond_ = sec;
                int vol;
                { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                training::playMenuSound(training::MenuSound::clockTick, vol);
            }
        }
        if (timedSessionRemaining_ <= 0.f && !goalSequence) {
            int vol;
            { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
            if (!waitingForInput_) {
                if (!timedFinalShotActive_) {
                    timedFinalShotActive_ = true;
                    progress_.timedFinalShotActive = true;
                    training::playMenuSound(training::MenuSound::warmupWarn, vol);
                }
            } else {
                CompleteTimedSession(vol);
                return;
            }
        }
    }
    const bool survivalEnded = attemptSettings_.mode == 3 && survivalHearts_ <= 0;

    const bool skipRequested = goalSequence && (navigation_ || retryPending_ || startAfterGoal_);
    if (attemptSettings_.benchmark && goalSequence && !GamePaused()) benchmarkRun_.goalWatched += delta;
    if (waitingForInput_) feedCheck_ = "waiting for live server and actors";
    if (inReplay || !inFreePlay) {
        if (skipRequested) SkipGoalReplay();
        if (phase == training::Phase::afterGoal) {
            progress_.playlist.readyAfterGoal({false, inReplay, false, false, delta});
        }
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server) {
        return;
    }
    if (server.memory_address != serverAddress_) {
        // During a goal cut the replay event can become current before
        // IsInReplay updates. Retain the request until the live event returns.
        if (goalSequence && (progress_.playlist.replayRunning() || server.GetBall().IsNull())) {
            if (skipRequested) SkipGoalReplay();
            return;
        }
        Stop("The arena changed. Start the playlist to continue.");
        return;
    }

    auto ball = server.GetBall();
    auto car = gameWrapper->GetLocalCar();
    const bool playable = ball && car;
    const bool replayActor = (ball && ball.GetbReplayActor()) || (car && car.GetbReplayActor());
    if (skipRequested && (replayActor || GamePaused())) {
        SkipGoalReplay();
    }
    if (!playable || replayActor || GamePaused()) {
        if (phase == training::Phase::afterGoal) {
            progress_.playlist.readyAfterGoal({false, replayActor, server.GetbRoundActive() != 0, false, delta});
        }
        return;
    }

    const auto position = fromGame(ball.GetLocation());
    const auto velocity = fromGame(ball.GetVelocity());
    const auto index = progress_.playlist.shot();
    if (phase == training::Phase::afterGoal) {
        const bool kickoff = training::atFreePlayKickoff(position, velocity, ballRadius_);
        const bool kickoffReset = training::resetToKickoff(previousBall_, position, velocity, ballRadius_);
        if (progress_.playlist.readyAfterGoal({true, false, server.GetbRoundActive() != 0, kickoff, delta, kickoffReset})
            || (attemptSettings_.benchmark && benchmarkRun_.goalReady && !progress_.playlist.replayRunning())) {
            if (!startAfterGoal_ && CompleteExpiredWarmup(false, false)) return;
            if (attemptSettings_.benchmark) {
                benchmarkRun_.goalReady = true;
                if (!training::benchmark::holdAfterGoal(navigation_ || retryPending_, benchmarkRun_.goalWatched))
                    NextBenchmarkAttempt();
                return;
            }
            if (startAfterGoal_) {
                const auto pendingSettings = *startAfterGoal_;
                startAfterGoal_.reset();
                barrierAfterGoal_.reset();
                StartPlaylist(pendingSettings);
                return;
            }
            if (barrierAfterGoal_) {
                const auto [difficulty, movement] = *barrierAfterGoal_;
                attemptSettings_.difficulty = difficulty;
                attemptSettings_.movingBarrier = movement;
                barrierAfterGoal_.reset();
            }
            const bool retry = !navigation_ && (retryPending_ || progress_.outcome == Outcome::missed
                || progress_.outcome == Outcome::unexpectedGoal);
            const auto direction = navigation_.value_or(training::ShotDirection::next);
            const auto next = retry ? std::optional{index} : routeShot(direction);
            if (dailyActive_) {
                if (progress_.outcome == Outcome::goal) {
                    if (dailySlotIndex_ + 1 < dailyPlan_.size()) {
                        LaunchDailySlot(dailySlotIndex_ + 1, dailyBaseSettings_);
                    } else {
                        CompleteDailyChallenge();
                    }
                } else {
                    PlaceShot(index, attemptSettings_);
                    progress_.playlist.select(index);
                }
                return;
            }
            const bool timedDone = attemptSettings_.mode == 1 && !dailyActive_ && timedSessionStarted_ && timedSessionRemaining_ <= 0.f;
            const bool survivalDone = survivalEnded;
            const bool timeAttackDone = attemptSettings_.mode == 2 && timeAttackRemaining_ <= 0.f;
            if (timedDone || survivalDone || timeAttackDone) {
                if (timeAttackDone) {
                    int vol;
                    { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                    CompleteTimeAttackRun(vol);
                    return;
                }
                if (survivalDone) {
                    CompleteSurvivalRun();
                    return;
                }
                int vol;
                { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                CompleteTimedSession(vol);
                return;
            } else if (!retry && canCrossCycle(direction)) {
                crossCycle(direction);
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
        } else if (skipRequested) {
            SkipGoalReplay();
        }
        return;
    }

    std::optional<bool> floorContact;
    const auto onFloor = [&] {
        if (!floorContact) floorContact = BallAtShotFloor(ball, ballRadius_);
        return *floorContact;
    };
    // A live final shot plays out until the ball lands. A decided one is over.
    const bool decided = progress_.outcome == Outcome::blocked && shotClock_.blockedDone();
    if (warmup_.active && !warmup_.awaitingSummary && warmup_.remaining <= 0.f
        && (waitingForInput_ || retryPending_ || decided || onFloor()) && CompleteExpiredWarmup(false, false)) return;
    if (survivalEnded) {
        if (std::chrono::steady_clock::now() >= progress_.survivalHeartEventUntil) CompleteSurvivalRun();
        return;
    }
    if (attemptSettings_.mode == 2 && !dailyActive_ && timeAttackRemaining_ <= 0.f
        && (waitingForInput_ || retryPending_)) {
        int vol;
        { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
        CompleteTimeAttackRun(vol);
        return;
    }

    RefreshStaleShotBindings();
    if (waitingForInput_) feedCheck_ = "navigation or retry";
    if (attemptSettings_.benchmark
        && training::benchmark::holdForGoalReplay(nativeGoalServer_ == serverAddress_ && !waitingForInput_,
                                                  navigation_ || retryPending_)) return;
    if (attemptSettings_.benchmark && AdvanceBenchmark()) return;
    if (navigation_) {
        const auto direction = *navigation_;
        if (direction == training::ShotDirection::previous && visitedCursor_ == 0 && !canCrossCycle(direction)) {
            navigation_.reset();
            return;
        }
        if (progress_.outcome == Outcome::running && attemptSettings_.mode < 2 && !dailyActive_ && !attemptSettings_.benchmark
            && !playerTouchedBall_ && sessionAttempts_ > 0) {
            // Moving on without touching the ball is a skip, not a miss.
            --sessionAttempts_;
            openArea_.reset();
            if (attemptAddedUnique_) --sessionUniqueShots_;
        }
        if (progress_.outcome == Outcome::running && (attemptSettings_.mode == 2 || attemptSettings_.mode == 3)) {
            Finish(Outcome::missed, "Skipped shot.");
            if (attemptSettings_.mode == 2 && timeAttackRemaining_ <= 0.f) {
                int vol;
                { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                CompleteTimeAttackRun(vol);
                return;
            }
            if (attemptSettings_.mode == 3 && survivalHearts_ <= 0) {
                CompleteSurvivalRun();
                return;
            }
        }
        const auto target = routeShot(direction);
        navigation_.reset();
        if (attemptSettings_.mode == 1 && !dailyActive_ && timedSessionStarted_ && timedSessionRemaining_ <= 0.f) {
            int vol;
            { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
            CompleteTimedSession(vol);
            return;
        }
        firstTryAvailable_ = true;
        attemptCountedUnique_ = false;
        if (canCrossCycle(direction) && crossCycle(direction)) return;
        if (!target) {
            if (StartPlaylist(attemptSettings_, true)) return;
        }
        if (target && PlaceShot(*target, attemptSettings_)) {
            progress_.playlist.select(*target);
            rememberShot(*target);
            return;
        }
    }

    if (retryPending_ || ball.memory_address != ballAddress_
        || training::resetToKickoff(previousBall_, position, velocity, ballRadius_)) {
        if (attemptSettings_.doubleTaps() && progress_.outcome == Outcome::running && playerTouchedBall_
            && position.y * fieldSign_ > 2500.f) {
            const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
            RecordGoalHit(hitLocal.x, hitLocal.z, false);
        }
        if (attemptSettings_.mode == 1 && !dailyActive_ && timedSessionStarted_ && timedSessionRemaining_ <= 0.f) {
            int vol;
            { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
            CompleteTimedSession(vol);
            return;
        }
        retryPending_ = true;
        PlaceShot(index, attemptSettings_);
        return;
    }

    if (ReleaseFeed(car, ball)) return;

    if (progress_.outcome == Outcome::running) {
        ApplyBoostPolicy(car, attemptSettings_.exerciseIndex(), 0, false);
        if (attemptBoostTracking_) {
            auto boost = car.GetBoostComponent();
            const float curBoost = boost ? std::clamp(boost.GetCurrentBoostAmount(), 0.f, 1.f) : attemptPrevBoost_;
            if (curBoost < attemptPrevBoost_) {
                sessionBoostUsedSum_ += static_cast<double>(attemptPrevBoost_ - curBoost);
            }
            attemptPrevBoost_ = curBoost;
        } else if (auto boost = car.GetBoostComponent(); boost && boost.GetbActive()) {
            unlimitedBoostUsed_ += static_cast<double>(delta) * std::max(0.f, boost.GetBoostConsumptionRate());
        }
        if (training::barrierUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier)
            && attemptSettings_.movingBarrier != training::MovingBarrierMode::off) {
            // Aerial barrier movement is deliberately slower so the opening remains
            // readable against a fast, elevated feed.
            movingBarrierTime_ += delta * (attemptSettings_.aerial() ? .60f : 1.f) * barrierPace_;
            if (attemptSettings_.movingBarrier == training::MovingBarrierMode::realisticKeeper)
                training::advanceKeeper(keeperMotion_, attemptSettings_.difficulty,
                    training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_),
                    delta);
            UpdateOpening(attemptSettings_);
            if (backboardBarrierActive_ && backboardBarrierInitialWallDistance_ && !attemptBackboard_) {
                const float panelPlane = std::abs(goalPlane_) - training::backboardPanelInset;
                backboardBarrierTravelSeconds_ = training::advanceBackboardPanel(
                    attemptSettings_.difficulty, backboardBarrierTravelSeconds_, delta,
                    *backboardBarrierInitialWallDistance_, panelPlane - fieldSign_ * position.y);
            }
        }
        if (attemptSettings_.mode == 2 && inFreePlay && !inReplay
            && !menuOpen_ && !menuInputSuppressed_ && !GamePaused() && progress_.outcome == Outcome::running) {
            timeAttackElapsed_ += static_cast<double>(delta);
            timeAttackRemaining_ = std::max(0.f, timeAttackRemaining_ - delta);
            progress_.timeAttackRemaining = timeAttackRemaining_;
            if (timeAttackRemaining_ <= 5.0f && timeAttackRemaining_ > 0.f) {
                const int sec = static_cast<int>(std::ceil(timeAttackRemaining_));
                if (sec != lastClockTickSecond_) {
                    lastClockTickSecond_ = sec;
                    int vol;
                    { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                    training::playMenuSound(training::MenuSound::clockTick, vol);
                }
            }
        }
    }
    const bool timedExpired = attemptSettings_.mode == 1 && !dailyActive_
        && timedSessionStarted_ && timedSessionRemaining_ <= 0.f;
    const bool timeAttackExpired = attemptSettings_.mode == 2 && !dailyActive_ && timeAttackRemaining_ <= 0.f;
    if ((timedExpired || timeAttackExpired) && (decided || onFloor())) {
        if (progress_.outcome == Outcome::running) {
            if (playerTouchedBall_ && position.y * fieldSign_ > 2500.f) {
                const auto hit = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
                RecordGoalHit(hit.x, hit.z, false);
            }
            Finish(Outcome::missed, "Final shot missed.");
        }
        int vol;
        { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
        if (timedExpired) CompleteTimedSession(vol);
        else CompleteTimeAttackRun(vol);
        return;
    }

    const auto surface = ball.GetWorldContact();
    if (progress_.outcome == Outcome::running) {
        if (car.IsOnGround()) attemptCurAirStreak_ = 0;
        if (attemptSettings_.benchmark) {
            // The hit event can miss a touch. A changed last-touch time is the same thing.
            const auto touchTime = ball.GetLastTouchTime();
            if (!waitingForInput_ && touchTime != sampledBallTouchTime_ && touchTime != launchTouchTime_) {
                playerTouchedBall_ = true;
                if (!benchmarkRun_.touched) BenchmarkTouch(car);
            }
            SampleBenchmarkAttempt(car, position, velocity, delta);
            if (progress_.outcome != Outcome::running) return;
            if (attemptSettings_.exercise != training::Exercise::striker && playerTouchedBall_
                && benchmarkRun_.step < benchmarkRun_.order.size()
                && training::benchmark::backboardEndsAttempt(training::benchmark::entries().at(benchmarkRun_.order[benchmarkRun_.step]))) {
                // Same rule as Striker's wall reset: a shot into the backboard, not the goal mouth, is over.
                const auto impact = surface.bHasContact ? fromGame(surface.Location) : position;
                const bool contact = surface.bHasContact && surface.Normal.Y * fieldSign_ < -.85f
                    && surface.Location.Y * fieldSign_ > std::abs(goalPlane_) - 200.f;
                const bool rebound = touchTime == sampledBallTouchTime_
                    && training::reboundedFromBackWall(position, sampledBallYSpeed_, velocity.y, goalPlane_);
                const auto& spot = contact ? impact : position;
                const bool inMouth = std::abs(spot.x - goalCenterX_) < training::goalHalfWidth + ballRadius_
                    && spot.z < training::goalHeight + ballRadius_;
                if ((contact || rebound) && !inMouth) {
                    if (spot.y * fieldSign_ > 2500.f) {
                        const auto hitLocal = training::orient({spot.x - goalCenterX_, spot.y, spot.z}, fieldSign_);
                        RecordGoalHit(hitLocal.x, hitLocal.z, false);
                    }
                    Finish(Outcome::blocked, "Shot hit the backboard.");
                    return;
                }
            }
        }
        {
            const bool atBackboard = position.y * fieldSign_ > std::abs(goalPlane_) - 180.f && position.z > 640.f;
            const bool wallContact = surface.bHasContact && surface.Normal.Y * fieldSign_ < -.85f;
            const bool rebound = sampledBallYSpeed_ * fieldSign_ > 20.f && velocity.y * fieldSign_ < -20.f
                && ball.GetLastTouchTime() == sampledBallTouchTime_;
            const bool ceilingContact = attemptSettings_.doubleTaps() && attemptSettings_.tier > 0
                && surface.bHasContact && surface.Normal.Z < -.85f && position.z > 1750.f;
            const auto* trial = activeTrial();
            const bool requiresPlayerRedirect = attemptSettings_.doubleTaps() && attemptSettings_.tier > 0
                && !attemptShot_.suppliedBackboard && !(trial && trial->suppliedBackboard);
            if (!attemptBackboard_ && (!requiresPlayerRedirect || playerTouchedBall_)
                && ((atBackboard && (wallContact || rebound)) || ceilingContact)) {
                attemptBackboard_ = true;
                attemptMadeBackboardRebound_ |= attemptSettings_.doubleTaps() || attemptAirborneTouches_ > 0;
            }
        }
        {
            auto dodge = car.GetDodgeComponent();
            const bool canDodge = dodge && dodge.CanActivate();
            const bool jumped = car.GetbJumped() != 0;
            const bool regainedDodge = canDodge && (attemptDodgeUnavailable_ || (attemptJumped_ && !jumped));
            if (regainedDodge && ball.GetPhysicsTime() <= attemptWheelContactUntil_
                && std::abs(position.x) < 3800.f && std::abs(position.y) < 4800.f && position.z < 1800.f)
                attemptResetAt_ = ball.GetPhysicsTime();
            attemptDodgeUnavailable_ = !canDodge && !car.IsOnGround();
            attemptJumped_ = jumped;
        }
    }
    if (dailyActive_ && !progress_.dailyRace && progress_.outcome == Outcome::running) {
        const int objective = dailyPlan_[dailySlotIndex_].kind;
        if (objective == 1 || objective == 6) {
            const bool atBackboard = position.y * fieldSign_ > std::abs(goalPlane_) - 180.f && position.z > 640.f;
            const bool wallContact = surface.bHasContact && surface.Normal.Y * fieldSign_ < -.85f;
            const bool rebound = sampledBallYSpeed_ * fieldSign_ > 20.f && velocity.y * fieldSign_ < -20.f
                && ball.GetLastTouchTime() == sampledBallTouchTime_;
            if (!dailyMechanics_.backboard && atBackboard && (wallContact || rebound)) {
                dailyMechanics_.backboard = true;
                dailyMechanics_.madeBackboardRebound |= dailyMechanics_.touched;
            }
        }
        if (objective == 5) {
            auto dodge = car.GetDodgeComponent();
            const bool canDodge = dodge && dodge.CanActivate();
            const bool jumped = car.GetbJumped() != 0;
            const bool regainedDodge = canDodge && (dailyDodgeUnavailable_ || (dailyJumped_ && !jumped));
            if (regainedDodge && ball.GetPhysicsTime() <= dailyWheelContactUntil_
                && std::abs(position.x) < 3800.f && std::abs(position.y) < 4800.f && position.z < 1800.f)
                dailyResetAt_ = ball.GetPhysicsTime();
            dailyDodgeUnavailable_ = !canDodge && !car.IsOnGround();
            dailyJumped_ = jumped;
        }
    }
    if (attemptSettings_.exercise == training::Exercise::striker && progress_.outcome == Outcome::running) {
        const auto touchTime = ball.GetLastTouchTime();
        const float wall = position.y * fieldSign_ > 0 ? goalPlane_ : closedGoalPlane_;
        const float targetDepth = (goalPlane_ - position.y) * fieldSign_;
        const float forwardSpeed = velocity.y * fieldSign_;
        const bool curlingIn = targetDepth >= -ballRadius_ && targetDepth < 2.5f * ballRadius_
            && forwardSpeed > 30.f && position.z < training::goalHeight - ballRadius_
            && std::abs(position.x - goalCenterX_) < training::goalHalfWidth + 2.f * ballRadius_
            && std::abs(position.x - goalCenterX_ + velocity.x * std::max(0.f, targetDepth) / forwardSpeed)
                < training::goalHalfWidth;
        const bool wallContact = !curlingIn && surface.bHasContact && training::shouldRetryWallHit(attemptSettings_.exercise,
            playerTouchedBall_, fromGame(surface.Normal), training::nearBackWall(surface.Location.Y, wall));
        // A fast rebound can begin and end between viewport ticks. Ignore
        // velocity changes in a sample that also contained a car touch.
        const bool wallRebound = !curlingIn && playerTouchedBall_ && touchTime == sampledBallTouchTime_
            && (training::reboundedFromBackWall(position, sampledBallYSpeed_, velocity.y, wall)
                || training::reboundedFromSideWall(position, {sampledBallXSpeed_, sampledBallYSpeed_, 0.f}, {velocity.x, velocity.y, 0.f}));
        if (wallContact || wallRebound) {
            const auto impact = surface.bHasContact ? fromGame(surface.Location) : position;
            if (impact.y * fieldSign_ > 2500.f) {
                const auto hitLocal = training::orient({impact.x - goalCenterX_, impact.y, impact.z}, fieldSign_);
                RecordGoalHit(hitLocal.x, hitLocal.z, false);
            }
            Finish(Outcome::blocked, "Shot hit an arena wall.");
        }
        // Only Power Shots among the Benchmark's mechanics: others send the ball away from the net on purpose.
        const bool plainShot = !attemptSettings_.benchmark || (benchmarkRun_.step < benchmarkRun_.order.size()
            && training::benchmark::entries().at(benchmarkRun_.order[benchmarkRun_.step]).id == "power-shots");
        if (plainShot && playerTouchedBall_ && progress_.outcome == Outcome::running) {
            const float fromGoal = std::hypot(position.x - goalCenterX_, goalPlane_ - position.y);
            nearestGoalDistance_ = std::min(nearestGoalDistance_, fromGoal);
            if (training::strayedFromGoal(fromGoal, nearestGoalDistance_))
                Finish(Outcome::blocked, "Shot went wide.");
        }
    }
    const auto previousTouchTime = sampledBallTouchTime_;
    sampledBallTouchTime_ = ball.GetLastTouchTime();
    sampledBallXSpeed_ = velocity.x;
    sampledBallYSpeed_ = velocity.y;
    bool bounce = false;
    bool touchedBeforeBounce = false;
    if (attemptSettings_.doubleTaps() && progress_.outcome == Outcome::running) {
        const bool touched = playerTouchedBall_ || sampledBallTouchTime_ != launchTouchTime_;
        const bool touchedAtLastSample = std::exchange(doubleTapTouchedAtLastSample_, touched);
        // The first touch and the setup bounce can both land between viewport samples.
        // Give the player that bounce when the order is ambiguous and bounces are off.
        touchedBeforeBounce = attemptSettings_.allowBounces ? touched : touchedAtLastSample;
        const bool nearFloor = position.z < ballRadius_ + 35;
        bounce = airborne_ && nearFloor && (floorContact || (priorVerticalSpeed_ < -20 && velocity.z > 0));
        if (bounce) {
            attemptFloorBounce_ |= touchedBeforeBounce;
            airborne_ = false;
            if (attemptSettings_.allowBounces && ball.GetLastTouchTime() != launchTouchTime_) {
                ++sessionFloorBounces_;
            }
        } else {
            airborne_ |= position.z > ballRadius_ + 6 || priorVerticalSpeed_ < -20;
        }
        priorVerticalSpeed_ = velocity.z;
    }
    // The Benchmark's own rules decide when an attempt is over.
    const bool timerEnabled = !dailyActive_ && !attemptSettings_.benchmark
        && (attemptSettings_.mode == 0 || attemptSettings_.mode == 1);
    const bool doubleTapRetry = attemptSettings_.doubleTaps()
        && training::doubleTapShouldRetryFloor(touchedBeforeBounce,
            bounce, attemptSettings_.allowBounces, attemptSettings_.mode == 2, attemptBackboard_);
    const bool freshTouch = ball.GetLastTouchTime() != previousTouchTime;
    const bool clockExpired = shotClock_.advance(delta, progress_.outcome == Outcome::running,
                                                 progress_.outcome == Outcome::blocked, timerEnabled,
                                                  (floorContact || bounce) && !freshTouch);
    if (freshTouch && attemptSettings_.doubleTaps() && attemptSettings_.allowBounces)
        shotClock_.elapsed = std::min(shotClock_.elapsed, training::attemptSeconds - 2.f);
    if (doubleTapRetry || clockExpired) {
        if (progress_.outcome == Outcome::running && position.y * fieldSign_ > 2500.f) {
            const auto hitLocal = training::orient({position.x - goalCenterX_, position.y, position.z}, fieldSign_);
            RecordGoalHit(hitLocal.x, hitLocal.z, false);
        }
        if (progress_.outcome == Outcome::running) {
            Finish(Outcome::blocked, "Attempt expired.");
            if (attemptSettings_.mode == 1 && !dailyActive_ && timedSessionStarted_ && timedSessionRemaining_ <= 0.f) {
                int vol;
                { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                CompleteTimedSession(vol);
                return;
            }
            if (attemptSettings_.mode == 2 && !dailyActive_ && timeAttackRemaining_ <= 0.f) {
                int vol;
                { std::lock_guard lock(uiMutex_); vol = settings_.menuVolume; }
                CompleteTimeAttackRun(vol);
                return;
            }
            if (attemptSettings_.mode == 3 && survivalHearts_ <= 0) {
                return;
            }
        }
        if (timedExpired || timeAttackExpired) return; // The decided final shot completes the run next tick.
        if (attemptSettings_.benchmark) {
            NextBenchmarkAttempt();
            return;
        }
        PlaceShot(index, attemptSettings_);
        return;
    }

    if (progress_.outcome == Outcome::running) {
        lastBarrierPhysicsFrame_ = ball.GetPhysicsFrame();
        BlockBall(ball, position, velocity, delta);
    }
}
