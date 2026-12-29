// Rings: the game side of training::rings::Session. Included once from AscendTraining.cpp.

namespace {

training::rings::Vec ringsVec(const Vector& v) { return {v.X, v.Y, v.Z}; }
Vector ringsVector(const training::rings::Vec& v) { return {v.x, v.y, v.z}; }

Rotator ringsRotation(const training::rings::Vec& forward)
{
    constexpr float units = 32768.f / 3.14159265f;
    const auto f = training::rings::unit(forward);
    return Rotator{static_cast<int>(std::asin(std::clamp(f.z, -1.f, 1.f)) * units),
                   static_cast<int>(std::atan2(f.y, f.x) * units), 0};
}

} // namespace

bool AscendTraining::RingsContextValid() const
{
    if (!rings_ || InOnlineMatch() || gameWrapper->IsInCustomTraining() || !gameWrapper->IsInFreeplay()) return false;
    auto server = gameWrapper->GetGameEventAsServer();
    return server && server.memory_address == rings_->server;
}

// A new course for the setting on the Rings page. A run being flown on the old one starts over on it at once.
void AscendTraining::NewRingsCourse(const Settings& settings)
{
    const auto key = ChaseSelection(settings, progress_.applied, rings_.has_value(), freeplayArenas_.get());
    if (!key) return;
    chaseBook_.clear(*key);
    if (rings_ && rings_->session.options().mode == training::rings::Mode::chase && rings_->chaseKey == *key) {
        rings_->session.newCourse(std::random_device{}());
        rings_->best.reset();
        chaseBook_.lay(*key, *rings_->session.layout());
        RestartRings();
    }
    SaveChase();
}

void AscendTraining::ResetChaseRun()
{
    rings_->recorder.reset();
    rings_->gap.reset();
}

bool AscendTraining::StartRings(const Settings& rawSettings, bool warmupBlock)
{
    auto settings = rawSettings;
    if (settings.ringsOptions.mode == training::rings::Mode::chase) settings.ringsOptions.mode = training::rings::Mode::classic;
    auto server = gameWrapper->GetGameEventAsServer();
    auto car = gameWrapper->GetLocalCar();
    if (!server || !car) return false;
    StopDefense();
    Stop("");
    if (!warmupBlock) warmup_.active = false;
    dailyActive_ = false;
    const auto seed = std::random_device{}();
    const auto map = gameWrapper->GetCurrentMap();
    const auto& volume = RingsRoom(freeplayArenas_.get(), map);
    const training::rings::ChaseKey key{training::rings::roomName(volume), settings.ringsOptions.difficulty, settings.ringsOptions.boost};
    const bool chase = settings.ringsOptions.mode == training::rings::Mode::chase;
    const auto* course = chase ? chaseBook_.find(key) : nullptr;
    rings_.emplace(RingsRuntime{training::rings::Session{settings.ringsOptions, seed, volume,
        course ? std::optional{course->layout} : std::nullopt}, server.memory_address, map, server.GetGameSpeed()});
    rings_->chaseKey = key;
    if (course) rings_->best = course->best;
    else if (chase) {
        // Saved before it is finished, so leaving partway comes back to the same course.
        chaseBook_.lay(key, *rings_->session.layout());
        SaveChase();
    }
    ringsServer_ = server.memory_address;
    progress_.applied = settings;
    progress_.message = "";
    ApplyRingsBoost(car, settings.ringsOptions.boost);
    if (auto boost = car.GetBoostComponent()) boost.SetBoostAmount(1.f);
    // No countdown: the car starts on the floor and takes off when the player is ready.
    PlaceRingsStart();
    return true;
}

void AscendTraining::ApplyRingsBoost(CarWrapper car, training::rings::Boost kind)
{
    auto boost = car.GetBoostComponent();
    if (!boost) return;
    if (!nativeBoostRefCount_) nativeBoostRefCount_ = boost.GetUnlimitedBoostRefCount();
    const bool unlimited = kind == training::rings::Boost::unlimited;
    boost.SetUnlimitedBoost2(unlimited ? 1 : 0);
    boost.SetUnlimitedBoostRefCount(unlimited ? std::max(1, boost.GetUnlimitedBoostRefCount()) : 0);
}

// New Difficulty or Boost from the menu: the run goes on where it is.
void AscendTraining::AdjustRings(const training::rings::Options& options)
{
    if (!rings_) return;
    auto& session = rings_->session;
    if (session.options().mode == training::rings::Mode::chase) return; // Another setting is another course.
    if (options.boost != session.options().boost)
        if (auto car = gameWrapper->GetLocalCar()) ApplyRingsBoost(car, options.boost);
    if (options.difficulty != session.options().difficulty) rings_->newRecord = rings_->streakBest = false;
    if (options.speed < 100) rings_->newRecord = rings_->streakBest = false;
    session.adjust(options.difficulty, options.boost, options.speed);
}

void AscendTraining::PlaceRingsCar(const training::rings::Pose& pose)
{
    if (!rings_) return;
    rings_->last.reset();
    rings_->lastVelocity.reset();
    if (auto car = gameWrapper->GetLocalCar()) {
        car.SetLocation(ringsVector(pose.position));
        car.SetCarRotation(ringsRotation(pose.forward));
        car.Stop();
        car.SetAngularVelocity({}, false);
        car.SetbJumped(0);
        car.SetbDoubleJumped(0);
    }
}

void AscendTraining::HoldRingsCar(const training::rings::Pose& pose, float seconds)
{
    if (!rings_) return;
    auto& runtime = *rings_;
    runtime.hold = pose;
    runtime.held = true;
    runtime.strayed = false;
    runtime.releaseAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.f));
    PlaceRingsCar(pose);
}

void AscendTraining::PlaceRingsStart()
{
    if (!rings_) return;
    // Held on its spot for a moment, so a map that has only just loaded cannot move the car off it.
    HoldRingsCar(rings_->session.start(), .25f);
}

void AscendTraining::KeepRingsCar()
{
    if (!rings_ || rings_->beforeReset || !InPractice()) return;
    auto car = gameWrapper->GetLocalCar();
    if (!car) return;
    auto boost = car.GetBoostComponent();
    rings_->beforeReset = RingsRuntime::CarState{car.GetLocation(), car.GetVelocity(), car.GetAngularVelocity(),
        car.GetRotation(), boost ? boost.GetCurrentBoostAmount() : 1.f, car.GetbJumped(), car.GetbDoubleJumped()};
}

void AscendTraining::UndoRingsReset()
{
    if (!rings_ || !rings_->beforeReset) return;
    const auto was = *rings_->beforeReset;
    rings_->beforeReset.reset();
    auto car = gameWrapper->GetLocalCar();
    if (!InPractice() || !car) return;
    car.SetLocation(was.location);
    car.SetCarRotation(was.rotation);
    car.SetVelocity(was.velocity);
    car.SetAngularVelocity(was.spin, false);
    car.SetbJumped(was.jumped);
    car.SetbDoubleJumped(was.doubleJumped);
    if (auto boost = car.GetBoostComponent()) boost.SetBoostAmount(was.boost);
    // The jump back and forth is not a touch.
    rings_->lastVelocity.reset();
}

void AscendTraining::StopRings()
{
    if (!rings_) return;
    if (rings_->ballBefore && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()) {
        const auto& was = *rings_->ballBefore;
        auto server = gameWrapper->GetGameEventAsServer();
        auto ball = server && server.memory_address == rings_->server ? server.GetBall() : BallWrapper{0};
        if (ball && ball.memory_address == was.actor && !ball.GetbReplayActor()) {
            ball.SetLocation({0.f, 0.f, 93.f});
            ball.Stop();
            ball.SetBallScale(was.scale);
            ball.SetHidden2(was.hidden);
            if (auto effects = ball.GetFXActor(); effects && effects.memory_address == was.effects)
                effects.SetHidden2(was.effectsHidden);
            RestoreBallCircle(ball);
        }
    }
    if (InPractice()) {
        if (auto car = gameWrapper->GetLocalCar()) RestoreNativeBoost(car);
        if (auto server = gameWrapper->GetGameEventAsServer(); server && server.memory_address == rings_->server)
            server.SetGameSpeed(rings_->nativeSpeed);
    }
    rings_.reset();
    dx11Barrier_.clear();
}

void AscendTraining::UpdateRingsBall(uintptr_t cameraAddress)
{
    if (!rings_ || menuOpen_ || !CanDrawGameplay()) return;
    auto camera = gameWrapper->GetCamera();
    if (!camera || camera.memory_address != cameraAddress) return;
    auto& runtime = *rings_;
    auto& session = runtime.session;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != runtime.server || session.rings().empty()) return;
    auto car = gameWrapper->GetLocalCar();
    auto ball = server.GetBall();
    if (!car || car.GetbReplayActor() || !ball || ball.GetbReplayActor()) return;

    if (!runtime.ballBefore || runtime.ballBefore->actor != ball.memory_address) {
        const float scale = ball.GetReplicatedBallScale();
        // Its gravity stays as it is: it is held in place anyway, and setting it on a new ball breaks the game's physics.
        runtime.ballBefore = RingsRuntime::BallState{.actor = ball.memory_address, .scale = scale > 0.f ? scale : 1.f, .hidden = ball.GetbHidden()};
        runtime.ballPlacementLogged = false;
    }
    auto& was = *runtime.ballBefore;
    // Keeping the ball visible to Rocket League is required for Ball Cam to track it;
    // a hidden ball makes Rocket League fall back to Car Cam. Shrink it and hide FX instead.
    if (ball.GetbHidden()) ball.SetHidden2(0);
    ShrinkBall(ball);
    if (auto effects = ball.GetFXActor()) {
        if (was.effects != effects.memory_address) {
            was.effects = effects.memory_address;
            was.effectsHidden = effects.GetbHidden();
        }
        if (!effects.GetbHidden()) effects.SetHidden2(1);
    }

    // Native Ball Cam sees the ball actor's position. Place it on the ray through the active
    // ring just before the camera reads it, after any movement or reset by Free Play.
    const auto from = ringsVec(car.GetLocation());
    const auto* after = session.rings().size() > 1 ? &session.rings()[1] : nullptr;
    auto aim = training::rings::ballCamAim(session.next(), from, after);
    // Only a new run or a car that was put somewhere else snaps the view. Everything else turns there.
    const auto now = std::chrono::steady_clock::now();
    const bool snap = !runtime.ballCamAim || training::rings::length(from - runtime.ballCamCar) > 500.f;
    if (!snap)
        aim = training::rings::easeAim(*runtime.ballCamAim, aim,
            std::min(.1f, std::chrono::duration<float>(now - runtime.ballCamAt).count()));
    runtime.ballCamAim = aim;
    runtime.ballCamCar = from;
    runtime.ballCamAt = now;
    const auto target = training::rings::ballCamAlong(from, aim,
        training::rings::ballCamReach(session.next(), from), session.arena());
    ball.SetLocation(ringsVector(target));
    ball.SetVelocity({});
    ball.SetAngularVelocity({}, false);
    if (snap) {
        auto controller = gameWrapper->GetPlayerController();
        auto pri = controller ? controller.GetPRI() : PriWrapper{0};
        if (pri && pri.GetbUsingSecondaryCamera() != 0) camera.SnapTransition();
    }
    if (!runtime.ballPlacementLogged && training::rings::length(ringsVec(ball.GetLocation()) - target) > 50.f) {
        runtime.ballPlacementLogged = true;
        cvarManager->log("Ascend Rings: camera ball position did not match the ring target on ring "
            + std::to_string(session.next().number));
    }
}

// The push that takes the nose to the next ring. Shown while air roll is held.
// Every airborne moment is also written to AscendRings-flight.csv, so the guide can be tuned on real flying.
void AscendTraining::UpdateRingsStick(CarWrapper& car, float seconds)
{
    namespace coach = ascend::lab::ringguide;
    auto& runtime = *rings_;
    runtime.stick.reset();
    const bool speaking = std::exchange(runtime.coach.speaking, false);
    if (runtime.held || car.GetbOnGround() || runtime.session.over()) return;
    const auto frame = captureLabFrame(car, car.GetInput());
    const auto& ring = runtime.session.next();
    const ascend::lab::Vec center{ring.center.x, ring.center.y, ring.center.z};
    const auto aim = training::rings::noseTo(ring.center, ringsVec(car.GetLocation()), ringsVec(car.GetVelocity()));
    const ascend::lab::Vec nose{aim.x, aim.y, aim.z};
    // In free air roll the stick's sideways push arrives as steering.
    const ascend::lab::guide::Stick live{std::abs(frame.yaw) < .05f && !frame.handbrake ? frame.steer : frame.yaw, -frame.pitch};
    const float speed = static_cast<float>(runtime.session.options().speed) / 100.f;
    ascend::lab::guide::Stick want{};
    float miss = 0.f;
    if (!training::sharableMode() && progress_.applied.ringsStickGuide && coach::holdingRoll(frame)) {
        runtime.coach.speaking = speaking;
        want = coach::suggest(runtime.coach, frame, nose, coach::reaction * speed, .12f * speed, seconds);
        miss = coach::harm(frame, live, nose);
        auto controller = gameWrapper->GetPlayerController();
        runtime.stick = RingsRuntime::StickGuide{want, live, controller && !controller.GetbUsingGamepad(), miss};
        runtime.coach.speaking = true;
    }

    runtime.flightLogWait -= seconds / speed;
    if (runtime.flightLogWait > 0.f) return;
    runtime.flightLogWait = 1.f / 30.f;
    if (!runtime.flightLog.is_open()) {
        const auto folder = settingsPath_.empty() ? gameWrapper->GetDataFolder() : settingsPath_.parent_path();
        const auto path = folder / "AscendRings-flight.csv";
        std::error_code error;
        if (std::filesystem::file_size(path, error) > 4'000'000 && !error)
            std::filesystem::rename(path, folder / "AscendRings-flight.old.csv", error);
        const bool fresh = !std::filesystem::exists(path, error);
        runtime.flightLog.open(path, std::ios::app);
        if (fresh) runtime.flightLog << "clock,speed,ring,x,y,z,vx,vy,vz,fx,fy,fz,ux,uy,uz,wx,wy,wz,stickx,sticky,"
                                        "roll,slide,boost,ringx,ringy,ringz,radius,aimx,aimy,aimz,shown,wantx,wanty,miss\n";
    }
    auto& out = runtime.flightLog;
    out << runtime.session.elapsed() << ',' << speed << ',' << ring.number;
    for (const auto v : {frame.position, frame.velocity, frame.forward, frame.up, frame.spin})
        out << ',' << v.x << ',' << v.y << ',' << v.z;
    out << ',' << live.x << ',' << live.y << ',' << frame.roll << ',' << frame.handbrake << ',' << frame.boost
        << ',' << center.x << ',' << center.y << ',' << center.z << ',' << ring.radius
        << ',' << nose.x << ',' << nose.y << ',' << nose.z << ',' << runtime.stick.has_value()
        << ',' << want.x << ',' << want.y << ',' << miss << '\n';
}

void AscendTraining::UpdateRings(float delta, int volume)
{
    training::perf::Scope profile("UpdateRings");
    namespace rings = training::rings;
    auto& runtime = *rings_;
    auto& session = runtime.session;
    auto server = gameWrapper->GetGameEventAsServer();
    auto car = gameWrapper->GetLocalCar();
    if (!server || server.memory_address != runtime.server || !car || car.GetbReplayActor()) {
        runtime.last.reset();
        return;
    }
    if (!CanDrawGameplay() || menuOpen_ || GamePaused()) {
        runtime.last.reset();
        runtime.lastVelocity.reset();
        // The pause must not eat into a hold, or the car would drop the moment play resumes.
        if (runtime.held) runtime.releaseAt += std::chrono::milliseconds(static_cast<int>(delta * 1000.f));
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    // A reset in Freeplay puts the game's own speed back, so this is checked every time.
    const float speed = static_cast<float>(session.options().speed) / 100.f;
    if (std::abs(server.GetGameSpeed() - speed) > .001f) server.SetGameSpeed(speed);
    delta *= speed; // The clock and the checks below run in game time.
    UpdateRingsStick(car, delta);

    // And it turns unlimited boost back on, which Refill on Ring has to take away again.
    const bool unlimited = session.options().boost == rings::Boost::unlimited;
    ApplyRingsBoost(car, session.options().boost);
    auto boost = car.GetBoostComponent();
    if (unlimited && boost && boost.GetCurrentBoostAmount() < .99f) boost.SetBoostAmount(1.f);

    if (runtime.held) {
        const float left = std::chrono::duration<float>(runtime.releaseAt - now).count();
        car.SetLocation(ringsVector(runtime.hold.position));
        car.SetCarRotation(ringsRotation(runtime.hold.forward));
        car.SetVelocity({0.f, 0.f, 0.f});
        car.SetAngularVelocity({}, false);
        if (left > 0.f) return;
        runtime.held = false;
        car.SetVelocity(ringsVector(runtime.hold.velocity));
        runtime.last.reset();
        runtime.lastVelocity = runtime.hold.velocity;
        return;
    }

    const auto position = ringsVec(car.GetLocation());
    const auto velocity = ringsVec(car.GetVelocity());
    if (warmup_.active && warmup_.remaining <= 0.f) {
        FinishRings(volume);
        return;
    }
    if (session.advance(delta) == rings::Event::expired) {
        FinishRings(volume);
        return;
    }
    const auto beaten = [&] {
        runtime.streakBest = runtime.newRecord = true;
        runtime.noticeUntil = now + std::chrono::seconds(4);
        training::playMenuSound(training::MenuSound::newRecord, volume);
    };
    // Time Attack's record falls while the run is still going. It is saved when the run ends.
    const double longest = progress_.ringsRecords.timeAttackSeconds;
    if (session.options().mode == rings::Mode::timeAttack && session.ranked() && !runtime.streakBest && longest > 0. && session.elapsed() > longest) beaten();
    // A ring counts a little before the car's nose reaches it (see passPoint). Testing the middle of the car made
    // every ring feel late, and so did a lead too short to cover the sound.
    const auto heading = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(car.GetRotation()));
    const auto nose = rings::passPoint(position, {heading.X, heading.Y, heading.Z}, velocity);
    // After a start or respawn the sweep begins at the car itself, so a ring already inside the lead is not skipped.
    const auto offset = car.GetLocalCollisionOffset(); // The hitbox sits above and ahead of the car's origin.
    const auto raised = RotateVectorWithQuat(offset, RotatorToQuat(car.GetRotation()));
    const auto middle = position + rings::Vec{raised.X, raised.Y, raised.Z};
    if (!runtime.last) {
        runtime.last = position;
        runtime.lastMiddle = middle;
    }
    {
        const auto axis = [&](Vector local) {
            const auto way = RotateVectorWithQuat(local, RotatorToQuat(car.GetRotation()));
            return rings::Vec{way.X, way.Y, way.Z};
        };
        const auto extent = car.GetLocalCollisionExtent(); // Half sizes, kept to what real hitboxes are.
        const auto safeExtent = [](float v, float limit) { return std::isfinite(v) ? std::clamp(v, 0.f, limit) : 0.f; };
        const rings::Hitbox box{axis({1.f, 0.f, 0.f}), axis({0.f, 1.f, 0.f}), axis({0.f, 0.f, 1.f}),
            {safeExtent(extent.X, 75.f), safeExtent(extent.Y, 54.f), safeExtent(extent.Z, 26.f)}};
        const auto recordChase = [&] {
            if (session.options().mode == rings::Mode::chase)
                runtime.recorder.sample(session.elapsed(), position, box.forward, box.up);
        };
        const auto pass = session.sample({*runtime.last, nose, runtime.lastMiddle, middle, velocity, box});
        if (pass.event != rings::Event::none) {
            // Clear the jump timer gate and refill the car's single native air dodge.
            car.SetbJumped(0);
            car.SetbDoubleJumped(0);
            const bool bullseye = rings::bullseyeMatters(session.options().mode)
                && (pass.event == rings::Event::bullseye || (pass.event == rings::Event::finished && pass.offCenter <= rings::bullseyeShare));
            training::playRingSound(session.chimeStep(), bullseye ? 1 : 0, volume);
            runtime.feedback = bullseye ? rings::Event::bullseye : rings::Event::ring;
            runtime.feedbackUntil = now + std::chrono::milliseconds(700);
            runtime.feedbackClock = session.lastClockChange();
            if (session.options().mode == rings::Mode::chase) {
                runtime.recorder.passed(pass.ring, session.elapsed());
                // The clock starts at the first ring, so there is nothing to compare until the second.
                if (runtime.best && pass.ring > 1) {
                    runtime.gap = rings::gapAt(*runtime.best, pass.ring, session.elapsed());
                    runtime.feedbackUntil = now + std::chrono::milliseconds(1100);
                }
            }
            // Classic has no finish, so its best is kept ring by ring. The first streak only sets the mark.
            if (session.options().mode == rings::Mode::classic) {
                if (session.passed() == 1) {
                    runtime.startBest = progress_.ringsRecords.classicRings[static_cast<std::size_t>(session.options().difficulty)];
                    runtime.streakBest = false;
                }
                if (rings::record(progress_.ringsRecords, session)) {
                    SaveRingsRecords();
                    if (!runtime.streakBest && runtime.startBest > 0) beaten();
                }
            }
            if (!unlimited && boost) {
                // The first ring of a run fills the tank.
                const float amount = session.passed() == 1 ? 1.f
                    : std::min(1.f, boost.GetCurrentBoostAmount() + rings::ringRefill / 100.f);
                boost.SetBoostAmount(amount);
            }
            if (pass.event == rings::Event::finished) {
                recordChase();
                FinishRings(volume);
                return;
            }
        }
        recordChase();
    }
    runtime.last = nose;
    runtime.lastMiddle = middle;

    const bool strayed = session.strayed(position);
    if (!session.airborne()) {
        // On the floor before a ring nothing is lost: only wandering off puts the car back on its spot.
        runtime.lastVelocity = velocity;
        if (!strayed) return;
        PlaceRingsStart();
        runtime.strayed = true;
        runtime.feedback = rings::Event::respawn;
        runtime.feedbackUntil = now + std::chrono::milliseconds(900);
        runtime.feedbackClock = 0.;
        training::playRingSound(0, 2, volume);
        return;
    }
    // Airborne from the first ring on, so anything that puts a wheel down is a touch: the floor, a wall or the ceiling.
    bool touched = car.GetbOnGround() != 0 || car.GetNumWheelContacts() > 0;
    // The body hitting something shows as a jolt no throttle, boost, jump or flip can make.
    auto dodge = car.GetDodgeComponent();
    const bool dodging = dodge && dodge.GetbActive();
    if (runtime.lastVelocity && !dodging && delta > 0.f) {
        const auto change = velocity - *runtime.lastVelocity - rings::Vec{0.f, 0.f, -650.f * delta};
        touched |= rings::length(change) > 900.f;
    }
    runtime.lastVelocity = velocity;
    if (!touched && !strayed) return;

    // Getting too far from the next ring costs the same as a touch.
    // Classic and Ring Race start over here, and so does their claim on a record. Time Attack carries on.
    runtime.recordEnded = session.options().mode != rings::Mode::timeAttack && runtime.streakBest;
    if (session.options().mode != rings::Mode::timeAttack) runtime.streakBest = false;
    const auto event = session.touch();
    ResetChaseRun();
    runtime.strayed = strayed && !touched;
    training::playRingSound(0, 2, volume);
    runtime.feedback = rings::Event::respawn;
    runtime.feedbackUntil = now + std::chrono::milliseconds(runtime.recordEnded ? 1800 : 900);
    runtime.feedbackClock = session.lastClockChange();
    if (event == rings::Event::expired) {
        FinishRings(volume);
        return;
    }
    // Back on the start spot the tank is full again, as it was for the first go.
    if (!session.airborne() && !unlimited && boost) boost.SetBoostAmount(1.f);
    HoldRingsCar(session.respawnPose(), .6f);
}

void AscendTraining::FinishRings(int volume)
{
    namespace rings = training::rings;
    if (!rings_) return;
    const auto& session = rings_->session;
    const auto options = session.options();
    bool newRecord = rings_->newRecord;
    float chased = 0.f; // The time this run was up against. 0 when it is the first.
    if (options.mode == rings::Mode::chase) {
        if (rings_->best) chased = rings_->best->time();
        if (auto run = rings_->recorder.finished(); run && session.ranked() && chaseBook_.finish(rings_->chaseKey, std::move(*run))) {
            newRecord = true;
            SaveChase();
        }
    }
    if (options.mode != rings::Mode::classic && session.started() && rings::record(progress_.ringsRecords, session)) {
        newRecord = true;
        SaveRingsRecords();
    }
    training::RunSummary summary;
    summary.iconKind = rings::glyph;
    summary.modeLabel = "Rings";
    summary.tierLabel = std::string(rings::modeNames.at(static_cast<std::size_t>(options.mode)));
    if (options.mode != rings::Mode::timeAttack)
        summary.tierLabel += std::string("  |  ") + rings::difficultyNames.at(static_cast<std::size_t>(options.difficulty));

    summary.goals = options.mode == rings::Mode::classic ? session.bestStreak() : session.passed();
    summary.bestStreak = session.bestStreak();
    summary.elapsedSeconds = session.elapsed();
    summary.outcomeNoun = "rings";
    summary.isNewRecord = newRecord;
    const auto bullseyes = std::to_string(session.bullseyes()) + (session.bullseyes() == 1 ? " bullseye" : " bullseyes");
    const auto& records = progress_.ringsRecords;
    const auto index = static_cast<std::size_t>(options.difficulty);
    switch (options.mode) {
    case rings::Mode::classic:
        summary.headlineLabel = "Best streak";
        summary.headlineValue = std::to_string(session.bestStreak());
        summary.headlineDetail = std::to_string(session.touches()) + (session.touches() == 1 ? " restart" : " restarts");
        summary.recordValue = std::to_string(records.classicRings[index]);
        break;
    case rings::Mode::sprint:
        if (session.passed() >= rings::sprintRings) {
            summary.headlineLabel = "Course time";
            summary.headlineValue = rings::clockText(session.clock(), true);
            summary.headlineDetail = std::to_string(session.touches()) + (session.touches() == 1 ? " restart" : " restarts");
        } else {
            summary.headlineLabel = "Rings";
            summary.headlineValue = std::to_string(session.passed()) + " of " + std::to_string(rings::sprintRings);
            summary.headlineDetail = "Unfinished";
        }
        if (records.sprintSeconds[index] > 0.) summary.recordValue = rings::clockText(records.sprintSeconds[index], true);
        break;
    case rings::Mode::chase:
        if (session.over()) {
            summary.headlineLabel = "Course time";
            summary.headlineValue = rings::clockText(session.clock(), true);
            const double gap = session.clock() - chased;
            summary.headlineDetail = chased <= 0.f ? "First finish" : std::abs(gap) < .005 ? "Level with your best"
                : rings::gapText(gap).substr(0, rings::gapText(gap).find(' ')) + (gap < 0. ? "s faster" : "s slower");
        } else {
            summary.headlineLabel = "Rings";
            summary.headlineValue = std::to_string(session.passed()) + " of " + std::to_string(rings::sprintRings);
            summary.headlineDetail = "Unfinished";
        }
        if (const auto* course = chaseBook_.find(rings_->chaseKey); course && course->best)
            summary.recordValue = rings::clockText(course->best->time(), true);
        break;
    case rings::Mode::timeAttack:
        summary.headlineLabel = "Time survived";
        summary.headlineValue = rings::clockText(session.elapsed());
        summary.headlineDetail = std::to_string(session.passed()) + " rings, " + bullseyes;
        summary.recordValue = rings::clockText(records.timeAttackSeconds);
        break;
    }
    progress_.applied.ringsArena = rings_->map;
    summary.isWarmupBlock = warmup_.active;
    if (warmup_.active) {
        summary.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size())
            + "  |  " + summary.tierLabel;
        summary.warmupHasNext = warmup_.index + 1 < warmup_.queue.size();
        if (summary.warmupHasNext) {
            summary.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        }
        warmup_.awaitingSummary = true;
        warmup_.pendingCleanup = true;
        progress_.message = summary.warmupHasNext ? "Warmup block complete!" : "Rings complete.";
    } else {
        Stop("Rings complete.");
    }
    progress_.lastSummary = std::move(summary);
    progress_.summaryReady = true;
    if (newRecord) training::playMenuSound(training::MenuSound::newRecord, volume);
    else training::playMenuSound(training::MenuSound::accept, volume);
    if (!menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}

void AscendTraining::SaveChase()
{
    saveWriter_.enqueue(training::SaveFile::chase, settingsPath_.parent_path() / "AscendRings-ghost.txt",
        [book = chaseBook_](std::ostream& file) { training::rings::writeChase(file, book); });
}

void AscendTraining::LoadChase()
{
    std::ifstream file(settingsPath_.parent_path() / "AscendRings-ghost.txt");
    if (file) chaseBook_ = training::rings::readChase(file);
}

void AscendTraining::SaveRingsRecords()
{
    saveWriter_.enqueue(training::SaveFile::rings, settingsPath_.parent_path() / "AscendRings-records.txt",
        [records = progress_.ringsRecords](std::ostream& file) {
            file << std::setprecision(17) << "rings-v1";
            for (std::size_t i = 0; i < 3; ++i)
                file << ' ' << records.classicRings[i] << ' ' << records.classicScore[i] << ' ' << records.sprintSeconds[i];
            file << ' ' << records.timeAttackSeconds << ' ' << records.timeAttackRings << '\n';
        });
}

void AscendTraining::LoadRingsRecords()
{
    std::ifstream file(settingsPath_.parent_path() / "AscendRings-records.txt");
    std::string marker;
    if (!(file >> marker) || marker != "rings-v1") return;
    training::rings::Records records;
    for (std::size_t i = 0; i < 3; ++i)
        file >> records.classicRings[i] >> records.classicScore[i] >> records.sprintSeconds[i];
    file >> records.timeAttackSeconds >> records.timeAttackRings;
    if (file) progress_.ringsRecords = records;
}
