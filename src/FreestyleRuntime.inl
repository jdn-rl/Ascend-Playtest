// Freestyle: the game side of ascend::freestyle. Included once from AscendTraining.cpp.
// One setup, a little different each go, and nobody in goal. It is mirrored only when the player asks.

namespace {
// A goal is left as it lies until its replay, which starts a few seconds later. With no replay, the setup comes back after this.
constexpr auto freestyleReplayWait = std::chrono::seconds(5);
constexpr auto freestyleMissShown = std::chrono::milliseconds(700);
}

bool AscendTraining::FreestyleContextValid() const
{
    if (!freestyle_ || InOnlineMatch() || gameWrapper->IsInCustomTraining()) return false;
    if (gameWrapper->IsInReplay() || freestyle_->replayStarted) return true; // The goal replay plays out, and play goes on.
    if (!gameWrapper->IsInFreeplay()) return false;
    auto server = gameWrapper->GetGameEventAsServer();
    return !server || server.memory_address == freestyle_->server;
}

bool AscendTraining::StartFreestyle(const Settings& settings, bool fromWarmup)
{
    auto server = gameWrapper->GetGameEventAsServer();
    auto car = gameWrapper->GetLocalCar();
    if (!server || !car || !server.GetBall() || !targetGoal(server, 1.f)) return false;
    const auto setup = settings.freestyleStart();
    StopDefense();
    Stop("");
    warmup_.active = fromWarmup;
    dailyActive_ = false;
    freestyle_.emplace();
    freestyle_->server = server.memory_address;
    freestyle_->mirrored = settings.freestyleMirror.value_or(false);
    const auto face = targetGoal(server, 1.f);
    freestyle_->closedPlane = face->opposite.y;
    freestyle_->closedCenterX = face->opposite.x;
    freestyle_->nativeReplays = server.GetbPlayReplays();
    server.DisableGoalReset(); // No reset of the game's own after a goal. Free Play can still replay it.
    server.SetbPlayReplays(0);
    progress_.applied = settings;
    progress_.message = "";
    if (auto boost = car.GetBoostComponent(); boost && !nativeBoostRefCount_) nativeBoostRefCount_ = boost.GetUnlimitedBoostRefCount();
    RefreshShotBindings();
    if (fromWarmup || launchingAim_) {
        auto& aim = freestyle_->aim.emplace();
        aim.options = settings.aim;
        aim.prior = progress_.aimRecords->record(settings.aim);
        const auto& blue = face->target.blue ? face->target : face->opposite;
        freestyle_->aimCenter = blue.x;
        freestyle_->aimPlane = blue.y;
        PlaceFreestyle();
    } else ChooseFreestyleSetup(setup);
    return true;
}

void AscendTraining::ChooseFreestyleSetup(std::size_t setup)
{
    namespace style = ascend::freestyle;
    if (!freestyle_ || setup >= style::setupCount) return;
    freestyle_->setup = setup;
    freestyle_->lines.clear();
    freestyle_->shown = 0;
    freestyle_->result = ascend::freestyle::End::none;
    freestyle_->newBest = freestyle_->cheer = false;
    freestyle_->endedAt = {};
    const std::string id = style::setupPicks[setup].id;
    progress_.applied.freestyleSetup = id;
    {
        std::lock_guard lock(uiMutex_); // Freestyle opens here next time.
        settings_.freestyleSetup = id;
    }
    // In the goal or its replay, the replay is skipped first, as in the playlists.
    if (FreestyleAfterGoal()) freestyle_->skipping = true;
    else PlaceFreestyle();
}

void AscendTraining::MirrorFreestyle()
{
    if (!freestyle_ || freestyle_->aim || !CanNavigate()) return;
    freestyle_->mirrored = !freestyle_->mirrored;
    ChooseFreestyleSetup(freestyle_->setup);
}

// Puts the car and ball back. The ball waits for the player's first input, as in Aerial Shots.
void AscendTraining::PlaceFreestyle()
{
    if (!freestyle_) return;
    auto& run = *freestyle_;
    run.placeNext = true;
    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    auto car = server ? gameWrapper->GetLocalCar() : CarWrapper{0};
    auto ball = server ? server.GetBall() : BallWrapper{0};
    if (!server || server.memory_address != run.server || !car || car.GetbReplayActor() || !ball || ball.GetbReplayActor()) return;
    EndFreestyleReplay(); // The game's reset can put the setup back the moment a replay is skipped.
    run.sequence.stop();
    run.skipping = false;
    run.placed = run.setup;
    if (training::shrunkBall(ball.GetReplicatedBallScale())) {
        ball.SetBallScale(1.f);
        ball.SetHidden2(0);
    }
    RestoreBallCircle(ball);
    if (run.aim) {
        auto& aim = *run.aim;
        auto& a = aim.attempt;
        a.place(aim.options, *progress_.aimRecords, aim.hits, run.attempts ? a.main.zone : -1,
                run.aimCenter, run.aimPlane, varianceRng_);
        run.shot = a.shot;
    } else {
        training::ShotSetup roll;
        training::rollVariation(roll, varianceRng_);
        auto shot = ascend::freestyle::variedShot(run.setup, roll);
        // Custom Training stores clearance above the wheels even for floor starts.
        if (shot.car.z < 55.f && !shot.pitch && !shot.roll) shot.car.z = 17.f;
        run.shot = run.mirrored ? training::mirrorShot(std::move(shot)) : std::move(shot);
    }
    PoseFreestyleCar(car);
    if (auto boost = car.GetBoostComponent()) {
        boost.SetUnlimitedBoost2(1);
        if (boost.GetUnlimitedBoostRefCount() < 1) boost.SetUnlimitedBoostRefCount(1);
        boost.SetBoostAmount(1.f);
    }
    heldBoost_.reset();
    HoldFreestyleBall(ball);
    run.watched = fromGame(ball.GetLocation());
    run.ball = ball.memory_address;
    run.player = car.memory_address;
    run.newBest = run.replayStarted = false;
    // The target is somewhere new on the frame every go.
    std::uniform_real_distribution<float> share(0.f, 1.f);
    if (!run.aim) run.attempt = ascend::freestyle::Attempt(ascend::freestyle::target::place(share(varianceRng_)));
    run.targetHit = false;
    run.feed = {};
    run.waiting = true;
    run.placeNext = run.hit = false;
    run.told = run.lostTold = 0;
    run.chimes.clear();
    run.clock = -1.f;
    run.endedAt = {};
}

void AscendTraining::PoseFreestyleCar(CarWrapper& car)
{
    const auto& shot = freestyle_->shot;
    car.Stop();
    car.SetLocation(toGame(shot.car));
    car.SetCarRotation(Rotator{shot.pitch, shot.yaw, shot.roll});
    car.SetAngularVelocity(Vector{}, false);
    car.SetVelocity(Vector{});
    car.SetbJumped(0);
    car.SetbDoubleJumped(0);
}

void AscendTraining::HoldFreestyleBall(BallWrapper& ball)
{
    ball.SetLocation(toGame(freestyle_->shot.ball));
    ball.SetAngularVelocity(Vector{}, false);
    ball.SetVelocity(Vector{});
}

void AscendTraining::LaunchFreestyle(CarWrapper& car, BallWrapper& ball)
{
    auto& run = *freestyle_;
    const auto& shot = run.shot;
    if (shot.carSpeed > 0.f) {
        const float yaw = shot.yaw * (6.28318530718f / 65536.f);
        car.SetVelocity({shot.carSpeed * std::cos(yaw), shot.carSpeed * std::sin(yaw), 0.f});
    }
    if (ball.GetbFrozen()) ball.SetFrozen(0);
    auto launch = ball.GetRBState();
    launch.Location = toGame(shot.ball);
    launch.LinearVelocity = toGame(shot.velocity);
    launch.AngularVelocity = {};
    launch.bSleeping = false;
    launch.bNewData = true;
    ball.SetPhysicsState(launch);
    run.waiting = run.hit = false;
    run.lines.clear();
    run.shown = 0;
    run.result = ascend::freestyle::End::none;
    run.newBest = false;
    run.beats.clear();
    run.rerun.path.clear();
    if (run.aim) run.aim->started = true;
    ++run.attempts;
}

// One physics step of the player's car, before it is simulated. Everything Freestyle scores is seen here: a flip
// reset can be over within a frame of video.
void AscendTraining::StepFreestyle(CarWrapper& car, ControllerInput* input)
{
    namespace style = ascend::freestyle;
    auto& run = *freestyle_;
    if (run.placeNext || GamePaused() || !InPractice()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != run.server) return;
    auto ball = server.GetBall();
    if (!ball || ball.GetbReplayActor() || car.GetbReplayActor()) return;
    if (ball.memory_address != run.ball || car.memory_address != run.player) {
        // The game's own reset can swap in a new ball or car. Restore immediately so no kickoff step runs.
        run.skipping = false;
        run.endedAt = {};
        if (!FreestyleAfterGoal()) RestartFreestyle();
        else run.placeNext = true;
        return;
    }
    if (run.aim && (run.aim->attempt.complete || run.aim->over)) {
        *input = {};
        ball.Stop();
        return;
    }
    if (!run.waiting && !FreestyleAfterGoal()) {
        const auto pos = fromGame(ball.GetLocation()), vel = fromGame(ball.GetVelocity());
        if (training::resetToKickoff(run.watched, pos, vel, training::standardRadius)) {
            RestartFreestyle();
            return;
        }
        run.watched = pos;
    }
    training::perf::Scope profile("StepFreestyle");
    const float time = car.GetPhysicsTime();
    const float step = run.clock < 0.f ? 1.f / 120.f : time - run.clock;
    if (run.waiting) {
        const bool grounded = car.GetbOnGround() != 0;
        const auto at = car.GetLocation();
        const float drift = std::hypot(at.X - run.shot.car.x, at.Y - run.shot.car.y);
        // Nothing drives this far in a step: the game moved the car, as its own reset can after the setup is placed.
        // It goes straight back, whatever is held, so it is never seen anywhere else.
        if (drift > 150.f) {
            PoseFreestyleCar(car);
            HoldFreestyleBall(ball);
            return;
        }
        const bool driving = training::startsPlay({.throttle = input->Throttle, .steer = input->Steer,
            .jump = input->Jump != 0, .boost = input->HoldingBoost || input->ActivateBoost, .grounded = grounded, .groundDrift = drift});
        const auto [pressed, release] = run.feed.sample(true, driving, grounded);
        if (!release) {
            HoldFreestyleBall(ball);
            if (pressed) *input = {};
            return;
        }
        LaunchFreestyle(car, ball);
        run.clock = time;
        return; // The state the scoring starts from is the next step's.
    }
    if (step <= 0.f) return; // Asked twice in one step.
    run.clock = time;
    if (run.aim) {
        auto& a = run.aim->attempt;
        const bool wall = run.aim->options.wall();
        a.step(run.aim->options, fromGame(ball.GetLocation()), fromGame(ball.GetVelocity()), std::min(step, .05f),
               std::exchange(run.hit, false), a.airborne && BallAtShotFloor(ball, training::standardRadius));
        if (wall && !a.complete) {
            const auto player = training::aim::local(fromGame(car.GetLocation()), a.direction);
            const float edge = a.plane + training::aim::wallDepth - 86.f;
            if (player.y >= edge && player.y <= edge + 160.f && std::abs(player.x) < training::aim::wallHalfWidth
                && player.z < training::aim::wallHeight) a.finish();
        }
        if (a.complete) {
            ball.Stop();
            car.Stop();
            CountAimShot();
        }
        return;
    }
    if (run.attempt.end() != style::End::none) {
        if (run.attempt.scorer().scored()) labInNet(ball, true);
        return;
    }
    auto frame = captureLabFrame(car, *input);
    auto place = ball.GetLocation(), speed = ball.GetVelocity();
    const float dt = std::min(step, .05f);
    if (speed.Y * run.closedPlane > 0.f) {
        const training::Position now{place.X, place.Y, place.Z}, velocity{speed.X, speed.Y, speed.Z};
        if (const auto rebound = BlockClosedNet(ball, {now.x - velocity.x * dt, now.y - velocity.y * dt, now.z - velocity.z * dt},
                now, velocity, training::standardRadius, run.closedCenterX, run.closedPlane)) {
            place = toGame(rebound->location);
            speed = toGame(rebound->velocity);
        }
    }
    frame.ball = labVector(place);
    frame.ballVelocity = labVector(speed);
    frame.touching = std::exchange(run.hit, false);
    run.lastFrame = frame;
    if (run.rerun.path.size() < 120u * 120u) run.rerun.path.push_back(frame.ball); // Two minutes is more than any go.
    const auto end = run.attempt.step(frame, std::min(step, .05f));
    // The target goes over as the ball touches it, a moment before the goal that pays for it.
    if (!run.targetHit && run.attempt.scorer().struck()) StrikeFreestyleTarget();
    ShowFreestyleStep(end);
}

void AscendTraining::StrikeFreestyleTarget()
{
    auto& run = *freestyle_;
    if (run.targetHit) return;
    run.targetHit = run.knock = true;
    run.targetHitAt = std::chrono::steady_clock::now();
}

// The popups for what was just earned, and the end of the go if this was it.
void AscendTraining::ShowFreestyleStep(ascend::freestyle::End end)
{
    namespace style = ascend::freestyle;
    auto& run = *freestyle_;
    const auto now = std::chrono::steady_clock::now();
    const auto& awards = run.attempt.scorer().awards();
    for (; run.told < awards.size(); ++run.told) {
        const auto& award = awards[run.told];
        const auto same = std::ranges::find(run.lines, award.line, &FreestyleRuntime::Line::id);
        auto& line = same != run.lines.end() ? *same : run.lines.emplace_back();
        line.id = award.line;
        line.words = style::label(award);
        line.points += award.points;
        run.chimes.push_back(style::soundLevel(award.points));
        line.at = now;
        line.big = award.kind == style::Kind::reset || award.kind == style::Kind::goal || award.kind == style::Kind::target
            || award.kind == style::Kind::doubleTap || award.kind == style::Kind::noBounce || award.kind == style::Kind::resetMusty
            || award.kind == style::Kind::ceiling || award.kind == style::Kind::pogo || award.kind == style::Kind::ceilingShot || award.kind == style::Kind::groundPinch || award.kind == style::Kind::ceilingPinch;
        run.beats.push_back({run.rerun.path.empty() ? 0 : run.rerun.path.size() - 1, line, award.points,
                             (run.beats.empty() ? 0 : run.beats.back().total) + award.points});
        if (award.kind == style::Kind::target) StrikeFreestyleTarget();
    }
    // A flip reset with no hit after it comes back out of the score, here and in the replay.
    const auto& lost = run.attempt.scorer().lost();
    for (; run.lostTold < lost.size(); ++run.lostTold) {
        const auto& award = awards[lost[run.lostTold]];
        const auto same = std::ranges::find(run.lines, award.line, &FreestyleRuntime::Line::id);
        auto& line = same != run.lines.end() ? *same : run.lines.emplace_back();
        line = {.id = award.line, .words = "NO HIT, RESET LOST", .at = now};
        // The replay shows the reset paid and then taken back, at the moments each happened.
        run.beats.push_back({run.rerun.path.empty() ? 0 : run.rerun.path.size() - 1, line, -award.points,
                             (run.beats.empty() ? 0 : run.beats.back().total) - award.points});
    }
    run.shown = run.attempt.scorer().total();
    if (end == style::End::none || run.result != style::End::none) return;
    run.result = end;
    if (run.attempt.scorer().scored()) BeginFreestyleGoal();
    run.endedAt = now;
    run.lastScore = run.attempt.score();
    if (end != style::End::goal) {
        run.shown = 0; // Nothing counts without the goal.
        run.chimes.clear();
        run.beats.clear();
        run.buzz = true;
        run.lines.assign(1, {.id = 1, .words = "NO GOAL", .at = now});
        return;
    }
    ++run.goals;
    run.runBest = std::max(run.runBest, run.lastScore);
    if (progress_.freestyleRecords.finish(style::recordKey(style::setupPicks[run.setup].id, run.mirrored), run.lastScore))
        run.newBest = run.cheer = true;
    progress_.freestyleRecords.keep({style::setupPicks[run.setup].id, run.lastScore, static_cast<long long>(std::time(nullptr)),
                                     run.mirrored, run.attempt.scorer().awards()});
    run.save = true;
}

// The game called the goal before the ball was far enough in to be seen as one.
void AscendTraining::FreestyleGoal()
{
    if (!freestyle_ || freestyle_->waiting || freestyle_->attempt.end() != ascend::freestyle::End::none) return;
    auto frame = freestyle_->lastFrame;
    if (frame.ball.y < 4900.f) return; // The goal at the other end.
    ShowFreestyleStep(freestyle_->attempt.scoredBy(frame));
}

// The game's goal replay is on screen. Free Play's doesn't always count as being in a replay, so what the game said and
// what the ball is doing are asked too.
bool AscendTraining::FreestyleReplaying()
{
    if (!freestyle_) return false;
    if (gameWrapper->IsInReplay()) return true;
    // Should the game never say it finished, it is not waited on for ever.
    if (freestyle_->replayStarted && std::chrono::steady_clock::now() - freestyle_->replayStartedAt < std::chrono::seconds(20)) return true;
    auto server = gameWrapper->GetGameEventAsServer();
    auto ball = server && server.memory_address == freestyle_->server ? server.GetBall() : BallWrapper{0};
    return ball && ball.GetbReplayActor();
}

bool AscendTraining::FreestyleAfterGoal() const
{
    return freestyle_ && freestyle_->sequence.phase() == training::Phase::afterGoal;
}

// The ball is in: from here to the next go, the shot buttons skip the replay.
void AscendTraining::BeginFreestyleGoal()
{
    if (!freestyle_ || FreestyleAfterGoal()) return;
    auto& run = *freestyle_;
    run.sequence.start(1);
    run.sequence.beginGoalSequence(true, false);
    run.watched = {run.lastFrame.ball.x, run.lastFrame.ball.y, run.lastFrame.ball.z};
    triedReadyUp_ = false;
    nextReplaySkip_ = {};
}

// Looks for the end of the replay. One skipped with the game's own button leaves the players at kickoff well before
// the game says it finished, and the setup goes back as soon as that is seen.
void AscendTraining::WatchFreestyleGoal()
{
    if (!FreestyleAfterGoal()) return;
    auto& run = *freestyle_;
    const auto now = std::chrono::steady_clock::now();
    const auto since = std::exchange(run.watchedAt, now);
    const float elapsed = std::clamp(std::chrono::duration<float>(now - since).count(), 0.f, .1f);
    auto server = gameWrapper->GetGameEventAsServer();
    if (server && server.memory_address != run.server) server = ServerWrapper{0};
    auto ball = server ? server.GetBall() : BallWrapper{0};
    auto car = server ? gameWrapper->GetLocalCar() : CarWrapper{0};
    const bool replayActor = gameWrapper->IsInReplay() || (ball && ball.GetbReplayActor()) || (car && car.GetbReplayActor());
    training::ReplayFrame frame{ball && car && InPractice() && !GamePaused(), replayActor,
        server && server.GetbRoundActive() != 0, false, elapsed};
    if (frame.playable && !replayActor) {
        const auto position = fromGame(ball.GetLocation()), velocity = fromGame(ball.GetVelocity());
        frame.kickoff = training::atFreePlayKickoff(position, velocity, training::standardRadius);
        frame.kickoffReset = training::resetToKickoff(run.watched, position, velocity, training::standardRadius);
        run.watched = position;
    }
    if (!run.sequence.readyAfterGoal(frame)) return;
    run.replayStarted = run.skipping = false;
    run.endedAt = {};
    run.placeNext = true;
}

// What the replay held back is put up, once it is skipped or over.
void AscendTraining::EndFreestyleReplay()
{
    auto& run = *freestyle_;
    if (!std::exchange(run.replaying, false)) return;
    if (run.result == ascend::freestyle::End::goal && !run.beats.empty()) FollowFreestyleReplay(true);
    if (run.struck && !run.targetHit) {
        run.targetHit = true;
        run.targetHitAt = {}; // Long since down.
    }
}

// The ball the goal replay is showing.
BallWrapper AscendTraining::FreestyleReplayBall()
{
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server) {
        if (auto replay = gameWrapper->GetGameEventAsReplay(); replay) return replay.GetBall();
        server = gameWrapper->GetCurrentGameState();
    }
    auto ball = server ? server.GetBall() : BallWrapper{0};
    if (server && (!ball || !ball.GetbReplayActor()))
        if (auto director = server.GetReplayDirector(); director)
            if (auto focus = director.GetFocusBall(); focus) ball = BallWrapper{focus.memory_address};
    return ball;
}

// Puts up again what the go had earned by the point the replay has reached. All of it once the replay is over.
void AscendTraining::FollowFreestyleReplay(bool finished)
{
    auto& run = *freestyle_;
    const auto now = std::chrono::steady_clock::now();
    std::optional<std::size_t> reached;
    if (finished) reached = std::numeric_limits<std::size_t>::max();
    else {
        auto ball = FreestyleReplayBall();
        if (ball) {
            const auto at = labVector(ball.GetLocation());
            if (std::abs(at.y) > ascend::freestyle::goalPlane) reached = std::numeric_limits<std::size_t>::max();
            else if (const auto step = run.rerun.follow(at)) reached = *step + 6;
        }
        // A replay that can't be followed gets the whole score rather than none of it.
        if (!run.rerun.found && now - run.replayShownAt > std::chrono::seconds(4)) reached = std::numeric_limits<std::size_t>::max();
    }
    for (; reached && run.beat < run.beats.size() && run.beats[run.beat].step <= *reached; ++run.beat) {
        const auto& beat = run.beats[run.beat];
        const auto same = std::ranges::find(run.lines, beat.line.id, &FreestyleRuntime::Line::id);
        auto& line = same != run.lines.end() ? *same : run.lines.emplace_back();
        line = beat.line;
        line.at = finished ? std::chrono::steady_clock::time_point{} : now;
        run.shown = beat.total;
        if (!finished && beat.gain > 0) run.chimes.push_back(ascend::freestyle::soundLevel(beat.gain));
    }
}

void AscendTraining::UpdateFreestyle(int volume)
{
    training::perf::Scope profile("UpdateFreestyle");
    auto& run = *freestyle_;
    // The shot buttons work through the goal and its replay, as they do in the playlists.
    RefreshStaleShotBindings();
    PollShotBindings();
    if (run.skipping && FreestyleAfterGoal()) SkipGoalReplay(); // The game's reset puts the setup back as it lands.
    WatchFreestyleGoal();
    const auto now = std::chrono::steady_clock::now();
    const bool ended = run.endedAt != std::chrono::steady_clock::time_point{};
    if (GamePaused()) {
        if (ended) run.endedAt = now; // The wait for a replay doesn't run out behind a pause menu.
        return;
    }
    if (std::exchange(run.save, false)) SaveFreestyleRecords();
    if (std::exchange(run.knock, false)) training::playMenuSound(training::MenuSound::targetKnock, volume);
    if (std::exchange(run.buzz, false)) training::playMenuSound(training::MenuSound::noGoal, volume);
    // One at a time, so that gains landing together are each heard. A new best cheers after them.
    if (now >= run.nextChime) {
        if (!run.chimes.empty()) {
            training::playPointsSound(run.chimes.front(), volume);
            run.chimes.pop_front();
            run.nextChime = now + std::chrono::milliseconds(120);
        } else if (std::exchange(run.cheer, false)) training::playMenuSound(training::MenuSound::newRecord, volume);
    }
    const bool rerunning = run.result == ascend::freestyle::End::goal && !run.beats.empty();
    if (FreestyleReplaying()) {
        // The player watches the goal replay, or skips it with the game's own button. The setup comes back after it.
        if (!std::exchange(run.replaying, true)) {
            run.struck = std::exchange(run.targetHit, false); // It stands up again, to be knocked down again.
            run.replayShort = false;
            if (rerunning) {
                run.lines.clear();
                run.chimes.clear();
                run.shown = 0;
                run.hudScore = 0.f;
                run.beat = 0;
                run.rerun.restart();
                run.replayShownAt = now;
            }
        }
        if (rerunning) FollowFreestyleReplay(false);
        if (run.struck && !run.targetHit)
            if (auto ball = FreestyleReplayBall(); ball) {
                const auto at = labVector(ball.GetLocation());
                // The replay can open with the ball still in the net, so it has to be seen short of the goal first.
                const float reach = ascend::freestyle::goalPlane + ascend::freestyle::target::faceBehindLine - ascend::freestyle::ballRadius;
                if (at.y < reach - 400.f) run.replayShort = true;
                // Past the face it has hit it, however far apart the replay's steps were.
                else if (run.replayShort && (ascend::freestyle::target::touches(run.attempt.scorer().target(), at)
                             || at.y >= ascend::freestyle::goalPlane + ascend::freestyle::target::faceBehindLine))
                    StrikeFreestyleTarget();
            }
        run.placeNext = true;
        run.endedAt = {};
        return;
    }
    EndFreestyleReplay(); // Skipped, or over.
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != run.server) return;
    if (server.GetbPlayReplays()) server.SetbPlayReplays(0);
    auto ball = server.GetBall();
    auto car = gameWrapper->GetLocalCar();
    if (ball && car && !ball.GetbReplayActor() && !car.GetbReplayActor()) {
        const bool actorChanged = ball.memory_address != run.ball || car.memory_address != run.player;
        const auto pos = fromGame(ball.GetLocation()), vel = fromGame(ball.GetVelocity());
        const bool kickoffReset = !run.waiting && !FreestyleAfterGoal()
            && training::resetToKickoff(run.watched, pos, vel, training::standardRadius);
        if (actorChanged || kickoffReset) {
            run.skipping = false;
            run.endedAt = {};
            run.placeNext = true;
        } else if (!run.waiting && !FreestyleAfterGoal()) {
            run.watched = pos;
        }
    }
    const bool over = run.result != ascend::freestyle::End::none && run.endedAt != std::chrono::steady_clock::time_point{};
    // A ball in the net is replayed by the game whether or not it counted.
    const bool goal = run.result != ascend::freestyle::End::none && run.attempt.scorer().scored();
    const auto since = now - run.endedAt;
    if (over && since > (goal ? std::chrono::milliseconds(freestyleReplayWait) : freestyleMissShown)) run.placeNext = true;
    const bool holding = over && goal && since <= freestyleReplayWait; // Nothing moves before the replay.
    if (run.placeNext && !holding && !run.skipping) PlaceFreestyle(); // A replay being skipped is waited out.
    else if (run.waiting && ball && ball.memory_address == run.ball) HoldFreestyleBall(ball);
}

// Reset Shot, by the game's own button or Ascend's.
void AscendTraining::RestartFreestyle()
{
    if (!freestyle_) return;
    if (freestyle_->aim) { ResetAim(); return; }
    if (!freestyle_->waiting && freestyle_->result == ascend::freestyle::End::none) {
        freestyle_->lines.clear();
        freestyle_->shown = 0;
    }
    PlaceFreestyle();
}

void AscendTraining::StepFreestyleSetup(training::ShotDirection direction)
{
    if (!freestyle_) return;
    if (freestyle_->aim) { ResetAim(); return; }
    // As in the playlists, presses during one replay don't add up: next is the one after the setup just played.
    const auto from = FreestyleAfterGoal() ? freestyle_->placed : freestyle_->setup;
    ChooseFreestyleSetup(ascend::freestyle::neighbor(from, direction == training::ShotDirection::next));
}

void AscendTraining::StopFreestyle()
{
    if (!freestyle_) return;
    if (freestyle_->save) SaveFreestyleRecords();
    if (!InPractice()) nativeBoostRefCount_.reset(); // That car is gone.
    else {
        if (auto car = gameWrapper->GetLocalCar()) RestoreNativeBoost(car);
        if (auto server = gameWrapper->GetGameEventAsServer(); server && server.memory_address == freestyle_->server) {
            // Goals reset again, unless the player has BakkesMod keeping them off.
            const auto on = [&](const char* name) {
                auto cvar = cvarManager->getCvar(name);
                return cvar && cvar.getBoolValue();
            };
            if (!on("sv_freeplay_enablegoal_bakkesmod") || on("sv_freeplay_enablegoal")) server.EnableGoalReset();
            server.SetbPlayReplays(freestyle_->nativeReplays);
            if (nativeGoalServer_ == freestyle_->server) nativeGoalServer_ = 0;
            // A ball left in the net would never come out now.
            if (auto ball = server.GetBall(); ball && ball.GetLocation().Y > 5100.f) {
                ball.SetLocation({0.f, 0.f, 93.f});
                ball.Stop();
            }
        }
    }
    freestyle_.reset();
    RestoreFreePlayBindings();
    dx11Barrier_.clear();
}

void AscendTraining::SaveFreestyleRecords()
{
    if (freestyle_) freestyle_->save = false;
    saveWriter_.enqueue(training::SaveFile::freestyle, settingsPath_.parent_path() / "AscendFreestyle-records.txt",
        [records = progress_.freestyleRecords](std::ostream& file) { ascend::freestyle::write(file, records); });
}

void AscendTraining::LoadFreestyleRecords()
{
    std::ifstream file(settingsPath_.parent_path() / "AscendFreestyle-records.txt");
    if (file) progress_.freestyleRecords = ascend::freestyle::read(file);
}

// Play on the Freestyle page.
void AscendTraining::LaunchFreestyleMode(const Settings& settings, bool aim)
{
    {
        std::lock_guard lock(uiMutex_);
        settings_.freestyleMirror.reset();
    }
    launchingAim_ = aim;
    if (!warmup_.active && freestyle_ && FreestyleContextValid() && InPractice() && aim && freestyle_->aim
        && freestyle_->aim->options == settings.aim) {
        ResumeFreePlay();
        return;
    }
    if (freestyle_ && FreestyleContextValid() && InPractice() && !aim && !freestyle_->aim) {
        // Already playing: it carries on where it is, unless another setup or side was picked.
        const auto setup = settings.freestyleStart();
        const bool turned = settings.freestyleMirror && *settings.freestyleMirror != freestyle_->mirrored;
        progress_.applied = settings;
        progress_.message = "";
        if (turned) freestyle_->mirrored = *settings.freestyleMirror;
        if (turned || setup != freestyle_->setup) ChooseFreestyleSetup(setup);
        ResumeFreePlay();
        return;
    }
    if (InOnlineMatch()) {
        progress_.message = "Leave the online match before starting training.";
        return;
    }
    StopDefense();
    Stop(aim ? "Preparing Aim Trainer..." : "Preparing Freestyle...");
    launchFreestyle_ = settings;
    launchDeadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    freestyleMapLoadIssued_ = freestyleStandardIssued_ = false;
}

// The setups need a normal field with both goals, in a Free Play game that is up and running.
void AscendTraining::UpdateFreestyleLaunch()
{
    if (InOnlineMatch() || std::chrono::steady_clock::now() >= launchDeadline_) {
        launchFreestyle_.reset();
        progress_.message = "Launch ended. Press Play to try again.";
        return;
    }
    if (gameWrapper->IsInReplay() && !savedReplay_) {
        ForceSkipActiveReplay();
        return;
    }
    if (!InPractice()) {
        if (!std::exchange(freestyleMapLoadIssued_, true)) LoadFreePlay();
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    auto car = gameWrapper->GetLocalCar();
    auto ball = server ? server.GetBall() : BallWrapper{0};
    if (!car || !ball || car.GetbReplayActor() || ball.GetbReplayActor() || !ResumeFreePlay()) return;
    if (!targetGoal(server, 1.f)) {
        if (server.GetbRoundActive() && !std::exchange(freestyleStandardIssued_, true)) LoadFreePlay("Stadium_P");
        return;
    }
    if (!CanDrawGameplay()) return;
    const auto settings = *launchFreestyle_;
    launchFreestyle_.reset(); // A failed start has said why.
    StartFreestyle(settings);
}
