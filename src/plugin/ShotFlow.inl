// Moving between shots, retries, the feed, goal replays, the menu pause and boost. Included by AscendTraining.cpp.

bool AscendTraining::canCrossCycle(training::ShotDirection direction) const
{
    if (direction == training::ShotDirection::previous) return visitedCursor_ == 0 && !pastCycles_.empty();
    return visitedCursor_ + 1 == visitedShots_.size() && !futureCycles_.empty();
}

bool AscendTraining::crossCycle(training::ShotDirection direction)
{
    auto& source = direction == training::ShotDirection::previous ? pastCycles_ : futureCycles_;
    auto& destination = direction == training::ShotDirection::previous ? futureCycles_ : pastCycles_;
    auto& target = source.back();
    std::swap(shotOrder_, target.order);
    std::swap(trialShots_, target.trialShots);
    const std::size_t index = target.visited.at(target.cursor);
    if (!PlaceShot(index, attemptSettings_)) {
        std::swap(shotOrder_, target.order);
        std::swap(trialShots_, target.trialShots);
        return false;
    }
    std::swap(progress_.playlist, target.playlist);
    std::swap(visitedShots_, target.visited);
    std::swap(visitedCursor_, target.cursor);
    destination.push_back(std::move(target));
    source.pop_back();
    if (progress_.playlist.phase() == training::Phase::afterGoal) progress_.playlist.advance(index);
    else progress_.playlist.select(index);
    firstTryAvailable_ = true;
    attemptCountedUnique_ = false;
    return true;
}

std::optional<std::size_t> AscendTraining::routeShot(training::ShotDirection direction) const
{
    if (direction == training::ShotDirection::previous)
        return visitedCursor_ > 0 ? std::optional{visitedShots_[visitedCursor_ - 1]}
                                  : std::optional{progress_.playlist.shot()};
    if (visitedCursor_ + 1 < visitedShots_.size()) return visitedShots_[visitedCursor_ + 1];
    return progress_.playlist.nextUnseenShot();
}

void AscendTraining::rememberShot(std::size_t index)
{
    if (visitedCursor_ < visitedShots_.size() && index == visitedShots_[visitedCursor_]) return;
    if (visitedCursor_ > 0 && index == visitedShots_[visitedCursor_ - 1]) --visitedCursor_;
    else if (visitedCursor_ + 1 < visitedShots_.size() && index == visitedShots_[visitedCursor_ + 1]) ++visitedCursor_;
    else {
        visitedShots_.resize(visitedCursor_ + 1);
        visitedShots_.push_back(index);
        ++visitedCursor_;
    }
}

void AscendTraining::Stop(const char* message)
{
    if (progress_.outcome == Outcome::running && !playerTouchedBall_) openArea_.reset(); // Left before touching the ball.
    CloseAreaAttempt(false);
    RecordUnfinishedRun();
    LeaveBenchmark();
    attemptSettings_.benchmark = false;
    if (auto car = gameWrapper->GetLocalCar()) RestoreNativeBoost(car);
    StopFreeplay();
    StopRings();
    StopFreestyle();
    dx11Barrier_.clear();
    goalTarget_.reset();
    progress_.playlist.stop();
    pastCycles_.clear();
    futureCycles_.clear();
    RestoreMenuBinds();
    RestoreFreePlayBindings();
    startAfterGoal_.reset();
    barrierAfterGoal_.reset();
    waitingForInput_ = false;
    progress_.outcome = Outcome::ready;
    hudShotResultUntil_ = {};
    progress_.message = message;
    retryPending_ = false;
    nativeRetryPlaced_ = false;
    navigation_.reset();
}

void AscendTraining::OnNativeRetry(bool resetFinished)
{
    if (InPractice()) heldBoost_.reset();
    if (mechanicsLab_.isRunning()) {
        if (resetFinished && InPractice() && !menuOpen_ && !mechanicsLab_.loading) ResetLabCar();
        return;
    }
    if (rings_) {
        // The game's reset button does nothing in Rings. Reset Run starts again.
        UndoRingsReset();
        return;
    }
    if (freestyle_) {
        if (!menuInputSuppressed_ && InPractice()) {
            if (freestyle_->aim) { if (resetFinished) ResetAim(); }
            else if (resetFinished) RestartFreestyle();
            else {
                freestyle_->skipping = false;
                freestyle_->endedAt = {};
                freestyle_->placeNext = true;
            }
        }
        return;
    }
    if (progress_.summaryReady || menuInputSuppressed_ || !InPractice()) return;
    if (!defense_ && attemptSettings_.mode == 3 && survivalHearts_ <= 0) return;
    // The player's own reset after a Benchmark goal ends the wait for the replay.
    if (resetFinished && attemptSettings_.benchmark) benchmarkRun_.goalWatched = training::benchmark::goalWatchSeconds;
    if (defense_ && !defense_->waitingOnGoal) RetryDefense(true);
    if (progress_.playlist.phase() != training::Phase::shooting) return;
    const auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != serverAddress_) return;

    // The native reset has finished moving the actors. Restore the setup
    // before the temporary kickoff can be rendered or simulated.
    CountManualShotReset();
    retryPending_ = true;
    const bool runOver = (attemptSettings_.mode == 1 && timedSessionStarted_ && timedSessionRemaining_ <= 0.f)
        || (attemptSettings_.mode == 2 && timeAttackRemaining_ <= 0.f)
        || (attemptSettings_.mode == 3 && survivalHearts_ <= 0);
    if (!resetFinished || navigation_ || GamePaused() || runOver) return;
    if (attemptSettings_.benchmark && benchmarkRun_.done > static_cast<int>(progress_.playlist.shot())) {
        // The reset used up this attempt. The next tick finishes the mechanic if it was the last.
        if (benchmarkRun_.done >= static_cast<int>(benchmarkOrder_.size())) return;
        NextBenchmarkAttempt();
        nativeRetryPlaced_ = !retryPending_;
        return;
    }
    nativeRetryPlaced_ = PlaceShot(progress_.playlist.shot(), attemptSettings_);
}

void AscendTraining::CountManualShotReset()
{
    if (progress_.playlist.phase() != training::Phase::shooting
        || waitingForInput_ || progress_.outcome != Outcome::running) return;
    if (playerTouchedBall_ && previousBall_.y * fieldSign_ > 2500.f) {
        const auto hit = training::orient({previousBall_.x - goalCenterX_, previousBall_.y, previousBall_.z}, fieldSign_);
        RecordGoalHit(hit.x, hit.z, false);
    }
    Finish(Outcome::missed, "Shot reset.", attemptSettings_.mode >= 2);
}

void AscendTraining::SaveBeforeFreePlayCommand()
{
    const bool menuHolding = menuInputSuppressed_.load() || progress_.summaryReady;
    const bool defenseHolding = DefenseOwnsReset();
    // Rings hides the ball and the Lab places it, so the game's own launch and defend commands do nothing there either.
    const bool ownsBall = rings_ || freestyle_ || mechanicsLab_.active;
    if ((!menuHolding && !defenseHolding && !defense_ && !ownsBall && progress_.playlist.phase() != training::Phase::shooting) || !InPractice()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || (!menuHolding && !ownsBall && server.memory_address != (defense_ ? defense_->server : serverAddress_))) return;
    auto ball = server.GetBall();
    if (!ball || (!menuHolding && !ownsBall && !defense_ && ball.memory_address != ballAddress_)) return;
    if (freePlayCommandDepth_++ == 0) {
        freePlayCommandBall_ = ball.memory_address;
        freePlayBallHidden_ = ball.GetbHidden();
        freePlayBallScale_ = ball.GetReplicatedBallScale();
        freePlayBallState_ = ball.GetRBState();
        auto car = gameWrapper->GetLocalCar();
        menuCommandCar_ = (menuHolding || defenseHolding) && car ? car.memory_address : 0;
        if (menuCommandCar_) menuCommandCarState_ = car.GetRBState();
        defenseAttackerCar_ = 0;
        if (defenseHolding && defense_->attacker) {
            auto cars = server.GetCars();
            for (int i = 0; i < cars.Count(); ++i) {
                auto attacker = cars.Get(i);
                if (attacker && attacker.memory_address == defense_->attacker) {
                    defenseAttackerCar_ = attacker.memory_address;
                    defenseAttackerState_ = attacker.GetRBState();
                    break;
                }
            }
        }
    }
}

void AscendTraining::RestoreAfterFreePlayCommand()
{
    if (freePlayCommandDepth_ == 0 || --freePlayCommandDepth_ != 0 || !InPractice()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server) return;
    auto ball = server.GetBall();
    if (ball && ball.memory_address == freePlayCommandBall_) {
        ball.SetPhysicsState(freePlayBallState_);
        if (ball.GetbHidden() != freePlayBallHidden_) ball.SetHidden2(freePlayBallHidden_);
        if (freePlayBallScale_ > 0.f && ball.GetReplicatedBallScale() != freePlayBallScale_) ball.SetBallScale(freePlayBallScale_);
    }
    auto car = gameWrapper->GetLocalCar();
    if (menuCommandCar_ && car && car.memory_address == menuCommandCar_) car.SetPhysicsState(menuCommandCarState_);
    if (defenseAttackerCar_) {
        auto cars = server.GetCars();
        for (int i = 0; i < cars.Count(); ++i) {
            auto attacker = cars.Get(i);
            if (attacker && attacker.memory_address == defenseAttackerCar_) {
                attacker.SetPhysicsState(defenseAttackerState_);
                break;
            }
        }
        defenseAttackerCar_ = 0;
    }
}

void AscendTraining::TraceStalledFeed(std::chrono::steady_clock::time_point now)
{
    if (stuckFeedLogged_ || now < nextFeedCheck_) return;
    nextFeedCheck_ = now + std::chrono::milliseconds(200);
    if (!InPractice()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != serverAddress_) return;
    auto car = gameWrapper->GetLocalCar();
    if (!car) return;
    const auto start = training::orient(attemptShot_.car, fieldSign_);
    const auto at = car.GetLocation();
    const float dx = at.X - start.x, dy = at.Y - start.y;
    if (dx * dx + dy * dy <= 600.f * 600.f) return;
    stuckFeedLogged_ = true;
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - feedPlacedAt_).count();
    const auto input = car.GetInput();
    auto ball = server.GetBall();
    cvarManager->log("Ascend stalled feed: check=" + std::string(feedCheck_) + " ageMs=" + std::to_string(age)
        + " phase=" + std::to_string(static_cast<int>(progress_.playlist.phase())) + " mode=" + attemptSettings_.title()
        + " shot=" + std::to_string(progress_.playlist.shot() + 1) + " pack=" + attemptShot_.packCode
        + " round=" + std::to_string(attemptShot_.sourceRound) + " inputHook=" + std::to_string(feedInputHookSeen_)
        + " armed=" + std::to_string(feedStart_.armed()) + " latched=" + std::to_string(feedStart_.pending())
        + " retry=" + std::to_string(retryPending_) + " nativeResetDepth=" + std::to_string(nativeResetDepth_)
        + " throttle=" + std::to_string(input.Throttle) + " steer=" + std::to_string(input.Steer)
        + " ground=" + std::to_string(car.GetbOnGround()) + " goal=" + std::to_string(nativeGoalServer_ == serverAddress_)
        + " benchmark=" + std::to_string(attemptSettings_.benchmark) + " ballMatches=" + std::to_string(ball.memory_address == ballAddress_)
        + " ballSpeed=" + std::to_string(ball ? ball.GetVelocity().magnitude() : -1.f));
}

bool AscendTraining::ReleaseFeed(CarWrapper& car, BallWrapper& ball)
{
    if (!waitingForInput_) {
        return false;
    }
    training::perf::Scope profile("ReleaseFeed");
    const auto& shot = attemptShot_;
    const auto input = car.GetInput();
    const auto carStart = training::orient(shot.car, fieldSign_);
    const auto carNow = car.GetLocation();
    const float drift = std::hypot(carNow.X - carStart.x, carNow.Y - carStart.y);
    const bool grounded = car.GetbOnGround() != 0;
    // A car that is well away from its start has been driving, even if no input was ever seen. The wait gives the
    // game time to move the car to a new setup first.
    const bool strayed = drift > 600.f && std::chrono::steady_clock::now() - feedPlacedAt_ > std::chrono::seconds(1);
    const bool driving = strayed || training::startsPlay({.throttle = input.Throttle, .steer = input.Steer,
        .jump = input.Jump != 0, .boost = input.HoldingBoost || input.ActivateBoost,
        .grounded = grounded, .groundDrift = drift});
    // A visible cursor doesn't stop the car from driving, so it can't hold the ball
    // either. Anything that does delay the start has to hold the car as well.
    const bool playable = !menuInputSuppressed_ && InPractice() && !GamePaused() && !AnnouncementHolding();
    const auto [pressed, release] = feedStart_.sample(playable, driving, !attemptSettings_.aerial() || grounded);
    feedCheck_ = !playable ? (AnnouncementHolding() ? "announcement" : "input suppressed")
        : !feedStart_.armed() ? "arming in air" : "waiting for driving input";
    holdLocalInput_ = !playable;

    previousBall_ = training::orient(shot.ball, fieldSign_);
    if (release) {
        if (attemptSettings_.benchmark) {
            announcement_.dismiss(); // The switch card has done its job once the player moves.
            benchmarkRun_.hintShown = false;
            benchmarkRun_.introDismissed = true;
        }
        if (shot.carSpeed > 0.f) {
            const float yaw = shot.yaw * (6.28318530718f / 65536.f);
            car.SetVelocity(toGame(training::orient({shot.carSpeed * std::cos(yaw), shot.carSpeed * std::sin(yaw), 0}, fieldSign_)));
        }
        const auto launchVelocity = training::orient(shot.velocity, fieldSign_);
        if (ball.GetbFrozen()) ball.SetFrozen(0);
        auto launch = ball.GetRBState();
        launch.Location = toGame(previousBall_);
        launch.LinearVelocity = toGame(launchVelocity);
        launch.AngularVelocity = {};
        launch.bSleeping = false;
        launch.bNewData = true;
        ball.SetPhysicsState(launch);
        waitingForInput_ = false;
        ++sessionAttempts_;
        OpenAreaAttempt();
        attemptAddedUnique_ = !attemptCountedUnique_;
        if (!attemptCountedUnique_) {
            attemptCountedUnique_ = true;
            ++sessionUniqueShots_;
        }
        if (!attemptSettings_.boostUnlimited(attemptSettings_.exerciseIndex())) {
            auto boost = car.GetBoostComponent();
            const float startBoost = boost ? std::clamp(boost.GetCurrentBoostAmount(), 0.f, 1.f) : 1.f;
            attemptPrevBoost_ = startBoost;
            attemptBoostTracking_ = true;
            sessionStartBoostSum_ += startBoost;
            ++sessionBoostAttempts_;
        } else {
            attemptBoostTracking_ = false;
            ++unlimitedBoostAttempts_;
        }
        shotReleasedAt_ = std::chrono::steady_clock::now();
        if (attemptShotHint_) hintedSetups_.insert(training::shotKey(attemptShot_));
        if (!dailyActive_ && attemptSettings_.mode == 1) timedSessionStarted_ = true;
        if (playlistStarted_ == std::chrono::steady_clock::time_point{}) {
            playlistStarted_ = shotReleasedAt_;
        }
        launchTouchTime_ = ball.GetLastTouchTime();
        sampledBallTouchTime_ = launchTouchTime_;
        sampledBallXSpeed_ = launchVelocity.x;
        sampledBallYSpeed_ = launchVelocity.y;
        progress_.outcome = Outcome::running;
        progress_.message = blueGoal_ ? "Shoot at the blue goal." : "Shoot at the orange goal.";
    } else {
        ball.SetLocation(toGame(previousBall_));
        ball.SetAngularVelocity(Vector{}, false);
        ball.SetVelocity(Vector{});
        // Controls held through the reset start the feed on the next tick. Blank only
        // the car's input here. Clearing the controller's would drop a held boost.
        const bool droveOff = grounded && drift > 20.f;
        if (pressed && attemptSettings_.authoredPack() && !droveOff) {
            car.SetInput({});
            heldBoost_.reset();
        } else if (pressed) {
            auto start = carStart;
            if (shot.car.z == 17.f && grounded) start.z = carNow.Z;
            car.SetLocation(toGame(start));
            car.SetCarRotation(Rotator{shot.pitch, shot.yaw + (fieldSign_ < 0 ? 32768 : 0), shot.roll});
            car.Stop();
            car.SetbJumped(0);
            car.SetbDoubleJumped(0);
        }
        ApplyBoostPolicy(car, attemptSettings_.exerciseIndex(), attemptStartBoost_, true);
    }
    return true;
}

void AscendTraining::SkipGoalReplay()
{
    const auto now = std::chrono::steady_clock::now();
    if (now < nextReplaySkip_) {
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    auto controller = gameWrapper->GetPlayerController();
    const auto expectedServer = defense_ ? defense_->server : freestyle_ ? freestyle_->server : serverAddress_;
    if ((!server || server.memory_address != expectedServer) && controller) {
        auto event = controller.GetGameEvent();
        if (event && event.memory_address == expectedServer) server = ServerWrapper{event.memory_address};
    }
    if (defense_) {
        auto& session = *defense_;
        if (!session.waitingOnGoal) return;
        const bool owned = server && server.memory_address == expectedServer;
        if (session.nativeReplayActive) {
            if (controller && !triedReadyUp_
                && ((owned && server.GetbAllowReadyUp()) || (!owned && gameWrapper->IsInReplay()))) {
                triedReadyUp_ = true;
                nextReplaySkip_ = now + std::chrono::milliseconds(350);
                controller.ReadyUp();
                return;
            }
            if (owned && !session.nativeReplayStopRequested) {
                auto director = server.GetReplayDirector();
                auto replay = director ? director.GetReplay() : ReplaySoccarWrapper{0};
                if (replay) {
                    session.nativeReplayStopRequested = true;
                    nextReplaySkip_ = now + std::chrono::milliseconds(350);
                    replay.StopPlayback();
                }
            }
            return;
        }
        if (owned) {
            nextReplaySkip_ = now + std::chrono::milliseconds(350);
            server.PlayerResetTraining();
        }
        return;
    }
    if (!server || server.memory_address != expectedServer) {
        // Replay controllers can own the playback event instead of the live
        // server. ReadyUp is the local controller's native skip input.
        if (controller && gameWrapper->IsInReplay()) {
            nextReplaySkip_ = now + std::chrono::milliseconds(350);
            controller.ReadyUp();
        }
        return;
    }
    nextReplaySkip_ = now + std::chrono::milliseconds(350);
    if (!triedReadyUp_ && server.GetbAllowReadyUp()) {
        if (controller) {
            triedReadyUp_ = true;
            controller.ReadyUp();
            return;
        }
    }
    // Request the native Free Play reset for this goal sequence. Its round
    // transition restores live actors before queued playlist navigation runs.
    server.PlayerResetTraining();
}

void AscendTraining::ForceSkipActiveReplay()
{
    SkipGoalReplay();
    const auto now = std::chrono::steady_clock::now();
    if (now < nextReplaySkip_) return;
    if (!gameWrapper->IsInReplay()) return;
    auto controller = gameWrapper->GetPlayerController();
    auto server = gameWrapper->GetGameEventAsServer();
    if (server) {
        auto director = server.GetReplayDirector();
        auto replay = director ? director.GetReplay() : ReplaySoccarWrapper{0};
        if (replay) {
            nextReplaySkip_ = now + std::chrono::milliseconds(350);
            replay.StopPlayback();
            return;
        }
    }
    if (controller) {
        nextReplaySkip_ = now + std::chrono::milliseconds(350);
        controller.ReadyUp();
    }
}

void AscendTraining::UpdateMenuPause(bool hold)
{
    auto controller = gameWrapper->GetPlayerController();
    if (menuPausedController_ && (!hold || InOnlineMatch()
        || !controller || controller.memory_address != menuPausedController_)) {
        if (controller && controller.memory_address == menuPausedController_) {
            controller.IgnoreMoveInput(0);
            controller.SetGamepadLookScale(menuLookScale_);
            controller.SetLookRightScale(menuLookRightScale_);
            controller.SetLookUpScale(menuLookUpScale_);
        }
        menuPausedController_ = 0;
        menuCameraAddress_ = 0;
        menuCameraState_.clear();
    }
    // A replay the menu opens over stands still until the menu closes. One already paused is left alone.
    if (!InOnlineMatch() && gameWrapper->IsInReplay()) {
        menuPausedServer_ = 0;
        const auto now = std::chrono::steady_clock::now();
        const bool wanted = hold ? !menuPausedReplay_ && !gameWrapper->IsPaused() : menuPausedReplay_;
        if (!wanted || now < nextMenuPause_) return;
        auto server = gameWrapper->GetGameEventAsReplay();
        if (!server || !controller) return;
        nextMenuPause_ = now + std::chrono::milliseconds(250);
        if (hold) {
            server.SetPaused(controller, 1);
            if (!gameWrapper->IsPaused()) gameWrapper->ExecuteUnrealCommand("Pause");
        } else if (gameWrapper->IsPaused()) {
            pluginUnpausing_ = true;
            server.SetPaused(controller, 0);
            if (gameWrapper->IsPaused()) gameWrapper->ExecuteUnrealCommand("Pause");
            pluginUnpausing_ = false;
        }
        menuPausedReplay_ = hold;
        return;
    }
    menuPausedReplay_ = false;
    if (InOnlineMatch()
        || (!gameWrapper->IsInGame() && !gameWrapper->IsInFreeplay() && !gameWrapper->IsInCustomTraining())) {
        menuPausedServer_ = 0;
        return;
    }
    if (!hold && !menuPausedServer_ && !openedWhilePaused_) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != menuPausedServer_) menuPausedServer_ = 0;
    if (!server) {
        if (!hold) openedWhilePaused_ = false;
        return;
    }
    if (!controller) return;
    if (hold) {
        auto camera = gameWrapper->GetCamera();
        if (!menuPausedController_) {
            openedWhilePaused_ = pausedBeforeMenu_ = gameWrapper->IsPaused();
            controller.IgnoreMoveInput(1);
            menuLookScale_ = controller.GetGamepadLookScale();
            menuLookRightScale_ = controller.GetLookRightScale();
            menuLookUpScale_ = controller.GetLookUpScale();
            menuPausedController_ = controller.memory_address;
        }
        controller.SetGamepadLookScale(0);
        controller.SetLookRightScale(0);
        controller.SetLookUpScale(0);
        controller.SetALookUp(0);
        if (!camera) menuCameraAddress_ = 0;
        else {
            if (camera.memory_address != menuCameraAddress_) {
                menuCameraView_ = camera.GetPOV();
                menuCameraState_ = camera.GetCameraState();
                menuSwivel_ = camera.GetCurrentSwivel();
                menuCameraAddress_ = camera.memory_address;
            }
            if (camera.GetCameraState() != menuCameraState_) camera.SetCameraState(menuCameraState_);
            camera.SetCurrentSwivel(menuSwivel_);
            camera.SetPOV(menuCameraView_);
        }
        controller.ZeroMoveInput();
        controller.SetVehicleInput({});
        if (auto car = gameWrapper->GetLocalCar()) car.SetInput({});
        const auto now = std::chrono::steady_clock::now();
        if (!gameWrapper->IsPaused() && now >= nextMenuPause_) {
            nextMenuPause_ = now + std::chrono::milliseconds(250);
            server.SetPaused(controller, 1);
            if (!gameWrapper->IsPaused()) gameWrapper->ExecuteUnrealCommand("Pause");
            if (!openedWhilePaused_) menuPausedServer_ = server.memory_address;
        }
    } else if (openedWhilePaused_) {
        openedWhilePaused_ = false;
        menuPausedServer_ = 0;
        nextMenuPause_ = {};
    } else if (menuPausedServer_ && ResumeFreePlay()) {
        menuPausedServer_ = 0;
        nextMenuPause_ = {};
    }
}

std::string AscendTraining::TopNativeMenu() const
{
    const auto stack = gameWrapper->GetMenuStack();
    return stack.IsNull() ? std::string{} : stack.GetTopMenu();
}

// Closes the game's pause menu after Ascend has unpaused behind it.
void AscendTraining::UpdateNativePauseMenu()
{
    if (InOnlineMatch() || !InPractice()) {
        nativePauseMenu_.cancel();
        nativePauseOpen_ = pauseInStack_ = false;
        return;
    }
    if (const auto sampled = std::chrono::steady_clock::now(); sampled >= nextNativeOpenCheck_) {
        nextNativeOpenCheck_ = sampled + std::chrono::milliseconds(100);
        const auto menus = gameWrapper->GetMenuStack();
        const auto stack = menus.IsNull() ? std::vector<std::string>{} : menus.GetMenuStack();
        pauseInStack_ = training::NativePauseMenu::pausedIn(stack);
        nativePauseOpen_ = pauseInStack_ || nativePauseMenu_.open(TopNativeMenu());
        // Which menus the game stacks over a pause, for when the Ascend button is missing on one.
        std::string names;
        if (nativePauseOpen_) for (const auto& name : stack) names += name + " ";
        if (names != loggedMenus_) {
            loggedMenus_ = names;
            if (!names.empty()) cvarManager->log("Ascend: game menus open: " + names);
        }
    }
    // Ascend takes every key until its menu is gone and the buttons are released.
    if (menuOpen_ || menuInputSuppressed_) return;
    const auto now = std::chrono::steady_clock::now();
    if (!nativePauseMenu_.pending()) {
        // A page inside the pause menu is never learned as ordinary play.
        if (!gameWrapper->IsPaused() && !pauseInStack_) {
            pausedBeforeMenu_ = false;
            nativePauseMenu_.playing(TopNativeMenu(), now);
        }
        return;
    }
    DWORD focused = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &focused);
    if (focused != GetCurrentProcessId()) return; // Escape would go to another app.
    const auto top = TopNativeMenu();
    if (!nativePauseMenu_.press(top, now)) return;
    cvarManager->log("Closing the game's pause menu (" + top + ").");
    std::array<INPUT, 2> keys{};
    for (auto& key : keys) {
        key.type = INPUT_KEYBOARD;
        key.ki.wVk = VK_ESCAPE;
        key.ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC));
    }
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
}

void AscendTraining::ApplyBoostPolicy(CarWrapper& car, int slot, int realisticAmount, bool refill)
{
    if (!car) return;
    auto boost = car.GetBoostComponent();
    if (!boost) return;
    if (!nativeBoostRefCount_) nativeBoostRefCount_ = boost.GetUnlimitedBoostRefCount();
    bool unlimited, realistic;
    {
        std::lock_guard lock(uiMutex_);
        const auto& settings = warmup_.active ? warmup_.currentSettings : settings_;
        unlimited = benchmarkRun_.id || settings.boostUnlimited(slot);
        realistic = settings.boostRealistic(slot);
        if (!benchmarkRun_.id && !warmup_.active && !dailyActive_ && !defense_
            && settings.trial) {
            unlimited = false;
            realistic = true;
        }
    }
    if (unlimited) {
        boost.SetUnlimitedBoost2(1);
        if (boost.GetUnlimitedBoostRefCount() < 1) boost.SetUnlimitedBoostRefCount(1);
        boost.SetBoostAmount(1.0f);
    } else {
        boost.SetUnlimitedBoost2(0);
        if (boost.GetUnlimitedBoostRefCount() > 0) boost.SetUnlimitedBoostRefCount(0);
        if (refill) {
            const float amount = realistic
                ? std::clamp(realisticAmount, 0, 100) / 100.f : 1.0f;
            boost.SetBoostAmount(amount);
        }
    }
}

void AscendTraining::RestoreNativeBoost(CarWrapper& car)
{
    if (!car || !nativeBoostRefCount_) return;
    if (auto boost = car.GetBoostComponent()) {
        const int target = *nativeBoostRefCount_;
        boost.SetUnlimitedBoost2(target > 0 ? 1 : 0);
        boost.SetUnlimitedBoostRefCount(target);
    }
    nativeBoostRefCount_.reset();
}
