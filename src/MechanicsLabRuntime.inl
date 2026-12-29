// Mechanics Lab: the arena side. Included by AscendTraining.cpp.
// MechanicsLabTutor.h decides what happens. This file spawns Sensei, moves the cars,
// samples the player's car on every physics tick and saves progress.

#include "BotPlayback.h"

namespace {

namespace lab = ascend::lab;
using lab::operator+, lab::operator-, lab::operator*;

Vector labVector(lab::Vec v) { return {v.x, v.y, v.z}; }
lab::Vec labVector(Vector v) { return {v.X, v.Y, v.Z}; }
// A ball placed from a recording never starts inside the floor.
Vector labBallVector(lab::Vec v) { return {v.x, v.y, (std::max)(v.z, 93.f)}; }

lab::Frame captureLabFrame(CarWrapper& car, const ControllerInput& input)
{
    lab::Frame f;
    const auto q = RotatorToQuat(car.GetRotation());
    f.position = labVector(car.GetLocation());
    f.velocity = labVector(car.GetVelocity());
    f.spin = labVector(car.GetAngularVelocity());
    f.forward = labVector(RotateVectorWithQuat({1.f, 0.f, 0.f}, q));
    f.right = labVector(RotateVectorWithQuat({0.f, 1.f, 0.f}, q));
    f.up = labVector(RotateVectorWithQuat({0.f, 0.f, 1.f}, q));
    f.pitch = input.Pitch; f.yaw = input.Yaw; f.roll = input.Roll;
    f.dodgeForward = input.DodgeForward; f.dodgeSide = input.DodgeStrafe;
    f.throttle = input.Throttle; f.steer = input.Steer;
    f.jump = input.Jump; f.boost = input.HoldingBoost || input.ActivateBoost; f.handbrake = input.Handbrake;
    f.grounded = car.GetbOnGround() != 0 || car.GetNumWheelContacts() >= 3;
    f.hasFlip = car.HasFlip() != 0;
    auto dodge = car.GetDodgeComponent();
    f.dodging = dodge && dodge.GetbActive();
    f.doubleJumped = car.GetbDoubleJumped() != 0;
    return f;
}

// One teleport, used only between reps.
void placeLabCar(CarWrapper& car, lab::Vec position, float yaw)
{
    car.SetLocation(labVector(position));
    car.SetCarRotation(Rotator{0, static_cast<int>(yaw * 32768.f / 3.14159265f), 0});
    car.Stop();
    car.SetAngularVelocity({}, false);
    car.SetbJumped(0);
    car.SetbDoubleJumped(0);
}

// A teleport to a whole pose. Set both as the other modes move the player and as a physics state, so the car is
// moved even if one of them is ignored.
void jumpLabCar(CarWrapper& car, const training::bot_playback::Motion& target)
{
    const Quat facing{target.rotation.w, target.rotation.x, target.rotation.y, target.rotation.z};
    car.SetLocation(labVector(target.position));
    car.SetCarRotation(QuatToRotator(facing));
    car.SetVelocity(labVector(target.velocity));
    car.SetAngularVelocity(labVector(target.angularVelocity), false);
    auto state = car.GetRBState();
    state.Location = labVector(target.position);
    state.LinearVelocity = labVector(target.velocity);
    state.AngularVelocity = labVector(target.angularVelocity);
    state.Quaternion = facing;
    state.bSleeping = false;
    state.bNewData = true;
    car.SetPhysicsState(state);
}

// Steers a car along a target with velocities only, so the game draws it like any driven car.
void steerLabCar(CarWrapper& car, const training::bot_playback::Motion& target, float step)
{
    const auto live = car.GetCurrentRBState();
    const auto steering = training::bot_playback::steerToTrack(
        {labVector(live.Location), labVector(live.LinearVelocity), labVector(live.AngularVelocity),
         {live.Quaternion.W, live.Quaternion.X, live.Quaternion.Y, live.Quaternion.Z}}, target, step, lab::demo::flipSpin);
    if (steering.place) {
        jumpLabCar(car, target);
        return;
    }
    car.SetVelocity(labVector(steering.velocity));
    car.SetAngularVelocity(labVector(steering.angularVelocity), false);
}

// ---- Mechanics shown with a recorded run ----

// Where a rep begins. Some start in the air, half way through the mechanic.
lab::demo::Pose labRunStart(lab::Drill drill, bool sensei, bool mirrored)
{
    return sensei ? lab::demo::sampleRun(drill, 0.f, true, mirrored) : lab::demo::playerStart(drill, mirrored);
}

// The car waits in its starting pose and gets its speed with the first input.
void holdLabPose(CarWrapper& car, const lab::demo::Pose& pose, float step)
{
    steerLabCar(car, {pose.position, {}, {}, pose.rotation}, step);
}

void placeLabPose(CarWrapper& car, const lab::demo::Pose& pose, bool flip)
{
    jumpLabCar(car, {pose.position, {}, {}, pose.rotation});
    car.SetbJumped(0);
    car.SetbDoubleJumped(flip ? 0 : 1);
}

// These start without a flip, so getting it back is something the player can feel.
bool labStartsWithFlip(lab::Drill drill)
{
    return drill != lab::Drill::resetWheels && drill != lab::Drill::airCarry && drill != lab::Drill::ceilingClimb;
}

// A spot on the floor beside the run, for whoever is not driving.
lab::Spawn labAside(lab::Drill drill, bool mirrored)
{
    const auto start = labRunStart(drill, true, mirrored).position;
    const float side = start.x > 1000.f ? -800.f : start.x < -1000.f && mirrored ? 800.f : mirrored ? 1000.f : -1000.f;
    return {{std::clamp(start.x + side, -3400.f, 3400.f), std::clamp(start.y - 400.f, -4600.f, 4200.f), 17.f}, lab::quarterTurn};
}

// Moves the ball along the recorded run with its velocity, so it rolls and spins like a played ball.
// While he carries it, the ball lies on the real roof of his car and only gets nudged along the recorded line.
// Holding it at the recorded height as well pushed it into the roof on every tick, which buzzed and looked glued on.
void steerLabBall(BallWrapper& ball, lab::Vec position, lab::Vec velocity, float step, const lab::Vec* carrier = nullptr)
{
    // The game asks for his inputs twice a tick. The second time it still reports the ball's velocity from before the
    // first, so nudging that one again undid the nudge and the ball shook from one side of him to the other.
    if (step <= 0.f) return;
    const bool rides = carrier && lab::demo::riding(*carrier, position, velocity);
    if (rides) {
        const auto at = labVector(ball.GetCurrentRBLocation());
        const auto off = position - at;
        if (std::hypot(off.x, off.y) < 60.f && std::abs(off.z) < 40.f) {
            const auto now = labVector(ball.GetVelocity());
            constexpr float pull = 6.f; // Per second.
            const float blend = std::clamp(step * 12.f, 0.f, 1.f);
            const lab::Vec want{velocity.x + off.x * pull, velocity.y + off.y * pull, now.z};
            ball.SetVelocity(labVector(now + (want - now) * blend));
            return;
        }
    }
    const auto gap = position - labVector(ball.GetCurrentRBLocation());
    if (lab::length(gap) > 110.f) {
        auto state = ball.GetRBState();
        state.Location = labBallVector(position);
        state.LinearVelocity = labVector(velocity);
        state.bSleeping = false;
        state.bNewData = true;
        ball.SetPhysicsState(state);
        return;
    }
    // A ball that slipped off is brought back gently. Closing half the gap a tick threw it clear across his roof.
    const float rate = rides ? 8.f : .5f / std::clamp(step, 1.f / 120.f, .1f);
    ball.SetVelocity(labVector(velocity + gap * rate));
}

training::QuatSample labYaw(float yaw) { return {std::cos(yaw * .5f), 0.f, 0.f, std::sin(yaw * .5f)}; }

// Where the player watches a demonstration from: up beside him when he flies, off to the side when there is a
// ball, and in the next lane otherwise.
lab::demo::Pose labSeat(lab::Drill drill, bool mirrored, bool replay)
{
    const auto& rule = lab::rules(drill);
    lab::demo::Pose seat;
    // Watch from behind the strike.
    if (drill == lab::Drill::ceilingPop) {
        seat.position = {mirrored ? -3350.f : 3350.f, -850.f, 17.f};
        return seat;
    }
    if (replay || lab::demo::watchedFromAir(drill)) {
        seat.position = lab::demo::airSeat(drill, mirrored, replay);
        const auto at = lab::demo::sample(drill, lab::demo::duration(drill, replay) * .5f, mirrored, replay).position;
        seat.rotation = labYaw(std::atan2(at.y - seat.position.y, at.x - seat.position.x));
        seat.grounded = false;
        return seat;
    }
    const auto spot = rule.ball ? labAside(drill, mirrored) : lab::Spawn{rule.player.position, rule.player.yaw};
    seat.position = spot.position;
    seat.rotation = labYaw(spot.yaw);
    return seat;
}

// In Freeplay with a bot, the native goal sequence can still take over the next
// rep. Only slow the follow-through once the shot has passed the Lab scoring line.
bool labInNet(BallWrapper& ball, bool avoidReplay = false)
{
    const auto at = ball.GetLocation();
    if (!lab::inGoalMouth(labVector(at))) return false;
    auto going = ball.GetVelocity();
    if (avoidReplay) {
        going.Y = lab::netFollowThrough(at.Y, going.Y);
        ball.SetVelocity(going);
        return true;
    }
    if (const float push = lab::netPush(labVector(at), going.Y); push != going.Y) {
        going.Y = push;
        ball.SetVelocity(going);
    }
    return true;
}

// Air drills wait in the air, so the launch never teleports the player.
lab::Vec labStart(const lab::DrillRules& rule, const lab::Spawn& spawn)
{
    return rule.launches ? spawn.launchPosition : spawn.position;
}

// Sensei watches from beside the lane while the player drives.
lab::Spawn labWatching(const lab::DrillRules& rule)
{
    return {{1250.f, std::clamp(rule.player.position.y + 900.f, -3400.f, 3400.f), 17.f}, 3.14159265f};
}

bool labFloats(lab::Drill drill) { return drill != lab::Drill::kickoff && drill != lab::Drill::beatClock && drill != lab::Drill::ballRace && !lab::dashRace(drill); }

bool labUsesSenseiCamera(const lab::Tutor& tutor)
{
#ifdef ASCEND_LAB_STUDIO
    if (lab::studio::shot.on) return false;
#endif
    return lab::watchesSensei(tutor.scene(), tutor.drill());
}

lab::Vec labBall(lab::Drill drill)
{
    switch (drill) {
    case lab::Drill::kickoff: case lab::Drill::beatClock: return {0.f, 0.f, 93.f};
    case lab::Drill::waveRace: case lab::Drill::zapRace: case lab::Drill::chainRace:
        return lab::ballRaceSpot;
    case lab::Drill::ballRace: return lab::crossingBall(1.f);
    case lab::Drill::highBall: return lab::highBallSpot;
    case lab::Drill::rollBall: return lab::rollBallSpot;
    // Hidden, and at the end of the lane so Ball Cam still looks where the player is going.
    case lab::Drill::race: return {lab::rules(drill).player.position.x, -4850.f, 160.f};
    // Level with the car up there, so the camera stays behind it while the nose moves.
    case lab::Drill::rollPuzzle: return {lab::playerSpawn(drill).launchPosition.x, 4000.f, lab::playerSpawn(drill).launchPosition.z + 60.f};
    case lab::Drill::ringStraight: case lab::Drill::ringBend: case lab::Drill::ringInverted:
    case lab::Drill::rollOver: case lab::Drill::tornado: case lab::Drill::rollLift: case lab::Drill::rollPoint:
    case lab::Drill::rollSteer: case lab::Drill::rollFlight: case lab::Drill::rollSave: case lab::Drill::rollCircle:
        return {0.f, 4850.f, 1150.f};
    default: return {0.f, 4850.f, 500.f};
    }
}

int labPadButton(std::string_view key)
{
    constexpr std::array<std::pair<std::string_view, int>, 22> names{{
        {"_Back", 1}, {"_Start", 2}, {"_LeftThumbStick", 3}, {"_LeftThumbstick", 3}, {"_RightThumbStick", 4}, {"_RightThumbstick", 4},
        {"DPad_Up", 5}, {"DPad_Down", 6}, {"DPad_Left", 7}, {"DPad_Right", 8},
        {"_LeftShoulder", 9}, {"_RightShoulder", 10}, {"_A", 11}, {"_B", 12}, {"_X", 13}, {"_Y", 14},
        {"_LeftTrigger", 15}, {"_RightTrigger", 16}, {"FaceButton_Bottom", 11}, {"FaceButton_Right", 12},
        {"FaceButton_Left", 13}, {"FaceButton_Top", 14},
    }};
    for (const auto& [name, button] : names) if (key.ends_with(name)) return button;
    return 0;
}

std::string labKeyName(std::string_view key)
{
    constexpr std::array<std::pair<std::string_view, const char*>, 10> names{{
        {"LeftMouseButton", "Left Mouse"}, {"RightMouseButton", "Right Mouse"}, {"MiddleMouseButton", "Middle Mouse"},
        {"ThumbMouseButton", "Mouse 4"}, {"ThumbMouseButton2", "Mouse 5"}, {"LeftShift", "Shift"}, {"RightShift", "Right Shift"},
        {"LeftControl", "Ctrl"}, {"LeftAlt", "Alt"}, {"SpaceBar", "Space"},
    }};
    for (const auto& [name, words] : names) if (key == name) return words;
    return std::string(key);
}

constexpr int senseiBody = 8006; // Mako. The demonstrations were simulated with an Octane.
constexpr auto labFile = "AscendMechanicsLab-v3.txt";
constexpr const char* copyName = "Cutout";

} // namespace

void AscendTraining::LoadLabProgress()
{
    auto& session = mechanicsLab_;
    std::lock_guard lock(session.ui);
    if (session.progressLoaded) return;
    session.progressLoaded = true;
    const auto folder = settingsPath_.parent_path();
    if (std::ifstream current(folder / labFile); current && session.progress.read(current)) return;
    if (!training::playtestBuild) {
        if (std::ifstream previous(folder / "AscendMechanicsLab-v2.txt"); previous && session.progress.read(previous)) return;
        // The first lab's file is read once and left where it is.
        if (std::ifstream old(folder / "AscendMechanicsLab-v1.txt"); old) session.progress.read(old);
    }
}

void AscendTraining::SaveLabProgress()
{
    training::perf::Scope profile("SaveLabProgress");
    auto& session = mechanicsLab_;
    const auto path = settingsPath_.parent_path() / labFile;
    auto temp = path;
    temp += ".tmp";
#ifdef ASCEND_LAB_STUDIO
    // A rehearsal also calls StopLab after its flags have cleared.
    // Keep this development-only build read-only for lesson progress.
    return;
#endif
    std::lock_guard lock(session.ui);
    if (!session.progressDirty) return;
    std::ofstream output(temp, std::ios::trunc);
    session.progress.write(output);
    output.close();
    if (output && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        session.progressDirty = false;
        return;
    }
    std::error_code error;
    std::filesystem::remove(temp, error);
    session.status = "Could not save Mechanics Lab progress.";
}

void AscendTraining::StopLab()
{
    auto& session = mechanicsLab_;
    {
        std::lock_guard lock(session.ui);
        session.request.reset();
    }
    RemoveLabCopy();
    if (session.active) {
        auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
        if (server && session.spawned && (!session.server || server.memory_address == session.server)) {
            const auto local = gameWrapper->GetPlayerController();
            auto controllers = server.GetPlayers();
            bool removed = false;
            for (int i = 0; !removed && i < controllers.Count(); ++i) {
                auto controller = controllers.Get(i);
                if (!controller || (local && controller.memory_address == local.memory_address)) continue;
                auto pri = controller.GetPlayerReplicationInfo();
                if (!pri || (pri.memory_address != session.senseiPri
                    && !(pri.GetbBot() && pri.GetPlayerName().ToString() == lab::text::speaker))) continue;
                server.RemovePlayer(controller);
                removed = true;
            }
            auto cars = server.GetCars();
            for (int i = 0; !removed && session.sensei && i < cars.Count(); ++i) {
                auto car = cars.Get(i);
                if (!car || car.memory_address != session.sensei) continue;
                if (auto ai = car.GetAIController()) server.RemovePlayer(ai);
                else car.Destroy();
                removed = true;
            }
        }
        if (auto car = gameWrapper->GetLocalCar()) {
            RestoreNativeBoost(car);
            playerDemos_.release(car);
        }
        // Leaving for the main menu ends the lesson there. Changing the camera without a car and a match crashes the game.
        if (server && server.memory_address == session.server && gameWrapper->GetLocalCar()) LabBallCam({});
        session.ownBallCam.reset();
        if (server && server.memory_address == session.server) {
            // Goals reset again, unless the player has BakkesMod keeping them off.
            const auto on = [&](const char* name) {
                auto cvar = cvarManager->getCvar(name);
                return cvar && cvar.getBoolValue();
            };
            if (!on("sv_freeplay_enablegoal_bakkesmod") || on("sv_freeplay_enablegoal")) server.EnableGoalReset();
            if (session.nativeReplays) server.SetbPlayReplays(*session.nativeReplays);
            if (nativeGoalServer_ == session.server) nativeGoalServer_ = 0;
            server.SetGameSpeed(session.nativeSpeed);
            if (auto ball = server.GetBall()) {
                RestoreLabCameraBall(ball);
                if (training::shrunkBall(ball.GetReplicatedBallScale())) ball.SetBallScale(1.f);
                if (session.ballHidden || ball.GetbHidden()) ball.SetHidden2(0);
                if (auto effects = ball.GetFXActor(); effects && effects.GetbHidden()) effects.SetHidden2(0);
                RestoreBallCircle(ball);
            }
        }
    }
    if (session.active) senseiVoice_.hush();
    session.tutor.stop();
    session.active = session.loading = session.spawned = false;
    session.ballCamWanted = false;
    session.ballCamAim = session.ballCamBack = {};
    session.briefingCameraDeadline = {};
    session.cameraBall.reset();
    session.nativeReplays.reset();
    session.server = session.player = session.sensei = session.senseiPri = 0;
    session.ballHidden = false;
    SaveLabProgress();
}

void AscendTraining::StartLab(const ascend::lab::Request& request)
{
    auto& session = mechanicsLab_;
    const auto refuse = [&](const char* why) {
        std::lock_guard lock(session.ui);
        session.status = why;
    };
    if (InOnlineMatch()) { refuse("Leave your online game first."); return; }
    if (gameWrapper->IsInCustomTraining()) { refuse("Leave Custom Training first."); return; }

    // Going from one lesson to another in the same arena: Sensei and the camera stay, so it switches at once.
    auto now = InPractice() && LabArenaReady() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    const bool keep = session.active && !session.loading && session.sensei && now && now.memory_address == session.server;
    if (keep) {
        senseiVoice_.hush();
        SaveLabProgress();
        session.tutor.stop();
        session.world = {};
        session.playerHit = false;
        session.briefingCameraDeadline = {};
    } else StopLab();
    session.kept = keep;
    StopDefense();
    if (freeplay_) StopFreeplay();
    Stop("Mechanics Lab");
    progress_.summaryReady = false;
    launchFreeplay_.reset();
    launchSettings_.reset();
    launchDaily_.reset();
    launchWarmup_.reset();
    warmup_.active = warmup_.awaitingSummary = false;
    dailyActive_ = false;
    announcement_.dismiss();
    {
        std::lock_guard lock(uiMutex_);
        pending_.reset();
    }
    refuse("");
    session.running = request;
    session.active = session.loading = true;
    session.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    session.bindingsRead = {};
    if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
    // Every regular arena has the same floor. Only a missing or unusual one is replaced.
    if (!InPractice() || !LabArenaReady()) LoadFreePlay("Stadium_P");
}

bool AscendTraining::LabArenaReady()
{
    if (OnWorkshopMap()) return false; // One can carry a normal arena's name.
    const auto map = gameWrapper->GetCurrentMap();
    if (_stricmp(map.c_str(), "Stadium_P") == 0) return true;
    return freeplayArenas_ && std::ranges::any_of(*freeplayArenas_, [&](const auto& arena) {
        return arena.regular && _stricmp(arena.id.c_str(), map.c_str()) == 0;
    });
}

// Turns Ball Cam on to watch Sensei or face the finish line. Without a value the player gets their own view back.
void AscendTraining::LabBallCam(std::optional<bool> on)
{
    auto& session = mechanicsLab_;
    auto controller = gameWrapper->GetPlayerController();
    auto pri = controller ? controller.GetPRI() : PriWrapper{0};
    if (!pri) return;
    if (on) {
        if (!session.ownBallCam) {
            auto camera = gameWrapper->GetCamera();
            session.ownBallCam = pri.GetbUsingSecondaryCamera() != 0
                || (camera && camera.GetCameraState() == "CameraState_BallCam_TA");
        }
        if ((pri.GetbUsingSecondaryCamera() != 0) != *on) controller.SetUsingSecondaryCamera(*on);
    } else if (session.ownBallCam) {
        controller.SetUsingSecondaryCamera(*session.ownBallCam);
        session.ownBallCam.reset();
    }
}

void AscendTraining::RestoreLabCameraBall(BallWrapper ball)
{
    const auto before = std::exchange(mechanicsLab_.cameraBall, std::nullopt);
    if (!before || !ball || ball.memory_address != before->actor || ball.GetbReplayActor()) return;
    ball.SetBallScale(before->scale > .5f ? before->scale : 1.f);
    if (before->floats) ball.SetBallGravityScale(1.f);
    if (auto effects = ball.GetFXActor(); effects && effects.memory_address == before->effects) {
        effects.SetHidden2(before->effectsHidden);
        // Effects can shut down while hidden, and showing them again does not start them.
        if (!before->effectsHidden && !effects.GetbActive()) effects.Activate2();
    }
    RestoreBallCircle(ball);
}

void AscendTraining::UpdateLabSenseiCamera(uintptr_t cameraAddress)
{
    auto& session = mechanicsLab_;
    if (!session.isRunning() || session.place || !session.sensei || menuOpen_
        || !labUsesSenseiCamera(session.tutor) || !CanDrawGameplay()) return;
    auto camera = gameWrapper->GetCamera();
    if (!camera || camera.memory_address != cameraAddress) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != session.server) return;
    auto player = gameWrapper->GetLocalCar();
    auto ball = server.GetBall();
    if (!player || player.memory_address != session.player || !ball || ball.GetbReplayActor()) return;
    auto cars = server.GetCars();
    for (int i = 0, count = cars.Count(); i < count; ++i) {
        auto sensei = cars.Get(i);
        if (!sensei || sensei.memory_address != session.sensei) continue;
        const bool entering = !session.cameraBall || session.cameraBall->actor != ball.memory_address;
        if (entering) {
            const float scale = ball.GetReplicatedBallScale();
            session.cameraBall = lab::Session::CameraBall{.actor = ball.memory_address, .scale = scale > 0.f ? scale : 1.f};
        }
        auto& before = *session.cameraBall;
        // A hidden ball makes Rocket League fall back to car cam. Keep this target selectable
        // by Ball Cam while shrinking its model and hiding its effects.
        ShrinkBall(ball);
        if (ball.GetbHidden()) ball.SetHidden2(0);
        session.ballHidden = false;
        // A lesson with a ball keeps its effects on: a ball that stands still shows none.
        if (auto effects = ball.GetFXActor(); effects && !lab::usesBall(session.tutor.drill())) {
            if (effects.memory_address != before.effects) {
                before.effects = effects.memory_address;
                before.effectsHidden = effects.GetbHidden();
            }
            if (!effects.GetbHidden()) effects.SetHidden2(1);
        }

        const auto him = sensei.GetLocation();
        const auto viewer = player.GetLocation();
        const float distance = std::hypot(him.X - viewer.X, him.Y - viewer.Y);
        const float behind = std::min(.75f, 400.f / std::max(1.f, distance));
        ball.SetLocation({std::clamp(him.X + (him.X - viewer.X) * behind, -3800.f, 3800.f),
                          std::clamp(him.Y + (him.Y - viewer.Y) * behind, -4800.f, 4800.f),
                          std::clamp(him.Z + 40.f, 100.f, 1900.f)});
        ball.SetVelocity({});
        LabBallCam(true);
        if (entering) camera.SnapTransition();
        if (session.briefingCameraDeadline != std::chrono::steady_clock::time_point{}) {
            // Read the last completed camera view while the native camera turns to the new target.
            const auto pov = camera.GetPOV();
            const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(pov.rotation));
            const auto toSensei = lab::unit(labVector(him - pov.location));
            if (lab::dot(labVector(forward), toSensei) > .97f) session.briefingCameraDeadline = {};
        }
        session.ballCamWanted = true;
        session.ballCamAim = session.ballCamBack = {};
        return;
    }
}

// Keeps Ball Cam on while there is something for it to show. The game can turn it off by itself (a reset, a
// respawn). It can also come up still looking where the ball was, most often just after a lesson loads, so
// each time it is needed it is switched off and on again, as a player would to aim it.
void AscendTraining::AimLabBallCam(std::chrono::steady_clock::time_point now)
{
    using namespace std::chrono_literals;
    auto& session = mechanicsLab_;
    const auto drill = session.tutor.drill();
    // Sensei's camera target is placed just before the camera updates.
    if (labUsesSenseiCamera(session.tutor)) return;
    const bool wanted = session.beside || drill == lab::Drill::race || drill == lab::Drill::rollPuzzle;
    // On the player's turn without a ball there is nothing for Ball Cam to look at, so they get their car camera.
    if (!wanted && !lab::usesBall(drill)) {
        session.ballCamAim = session.ballCamBack = {};
        session.ballCamWanted = false;
        LabBallCam(false);
        return;
    }
    if (!wanted) session.ballCamAim = session.ballCamBack = {};
    // Long enough for the cars and the ball to be where they belong.
    else if (!session.ballCamWanted) session.ballCamAim = now + 500ms;
    session.ballCamWanted = wanted;
    if (!wanted) LabBallCam({});
    else if (session.ballCamAim != std::chrono::steady_clock::time_point{} && now >= session.ballCamAim) {
        session.ballCamAim = {};
        session.ballCamBack = now + 150ms;
        LabBallCam(false);
    } else if (now >= session.ballCamBack) {
        session.ballCamBack = {};
        LabBallCam(true);
    }
}

// Runs while the menu is open too. Waiting for the menu to close first is what made every
// Lab button look dead.
void AscendTraining::ServiceLabRequests()
{
    auto& session = mechanicsLab_;
    std::optional<lab::Request> request;
    {
        std::lock_guard lock(session.ui);
        request = std::exchange(session.request, std::nullopt);
        if (request && request->kind == lab::Request::Kind::place) {
            auto& entry = session.progress.of(request->mechanic);
            entry.placed = !entry.placed;
            session.progressDirty = true;
        }
    }
    if (!request) return;
    if (request->kind == lab::Request::Kind::start) StartLab(*request);
    else if (request->kind == lab::Request::Kind::stop) StopLab();
    else SaveLabProgress();
}

// Native reset. The tutor decides whether that starts the rep over.
void AscendTraining::ResetLabCar()
{
    mechanicsLab_.tutor.restart();
    mechanicsLab_.place = true;
}

// Cross and Circle, or Space and Backspace. The D-pad or arrow keys change the step, because the player
// can be driving then. Raw states: the tutor looks for a fresh press.
lab::Buttons AscendTraining::LabAnswer() const
{
    if (!inputFocused_) return {};
    const auto key = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    return {(padButtonsHeld_ & XINPUT_GAMEPAD_A) != 0 || key(VK_SPACE) || key(VK_RETURN),
            (padButtonsHeld_ & XINPUT_GAMEPAD_B) != 0 || key(VK_BACK),
            (padButtonsHeld_ & XINPUT_GAMEPAD_DPAD_LEFT) != 0 || key(VK_LEFT),
            (padButtonsHeld_ & XINPUT_GAMEPAD_DPAD_RIGHT) != 0 || key(VK_RIGHT)};
}

// The player's own jump, boost and air roll binds, so every subtitle names the right control.
void AscendTraining::ReadLabControls()
{
    auto& controls = mechanicsLab_.controls;
    controls = {};
    int prompts;
    {
        std::lock_guard lock(uiMutex_);
        prompts = settings_.labPrompts;
    }
    if (prompts >= 0) controls.gamepad = prompts == 0;
    else if (auto controller = gameWrapper->GetPlayerController()) controls.gamepad = controller.GetbUsingGamepad();
    auto settings = gameWrapper->GetSettings();
    const auto bindings = controls.gamepad ? settings.GetAllGamepadBindings() : settings.GetAllPCBindings();
    const auto plain = [](std::string_view words) {
        std::string result;
        for (const unsigned char c : words) if (std::isalnum(c)) result += static_cast<char>(std::tolower(c));
        return result;
    };
    const auto find = [&](std::initializer_list<std::string_view> actions, lab::Control& into) {
        for (const auto& [first, second] : bindings) {
            for (const bool swapped : {false, true}) {
                const auto action = plain(swapped ? second : first);
                const auto& key = swapped ? first : second;
                if (std::ranges::find(actions, action) == actions.end() || key.empty() || key == "None") continue;
                into = {};
                if (controls.gamepad) into.button = labPadButton(key);
                else into.words = labKeyName(key);
                if (into.button || !into.words.empty()) return true;
            }
        }
        return false;
    };
    if (!find({"jump"}, controls.jump) && !controls.gamepad) controls.jump = {0, "Right Mouse"};
    if (!find({"boost"}, controls.boost) && !controls.gamepad) controls.boost = {0, "Left Mouse"};
    const bool left = find({"rollleft", "airrollleft"}, controls.rollLeft);
    const bool right = find({"rollright", "airrollright"}, controls.rollRight);
    controls.rollBound = left || right;
    // The other buttons a mechanic is played with. A bind the game does not list at all is taken as its default.
    const auto listed = [&](std::initializer_list<std::string_view> actions) {
        for (const auto& [first, second] : bindings)
            if (std::ranges::find(actions, plain(first)) != actions.end() || std::ranges::find(actions, plain(second)) != actions.end()) return true;
        return false;
    };
    lab::Control unused;
    const bool slide = find({"handbrake", "powerslide"}, unused) || !listed({"handbrake", "powerslide"});
    const bool cam = find({"ballcam", "toggleballcam"}, unused) || !listed({"ballcam", "toggleballcam"});
    const bool jumps = find({"jump"}, unused) || !listed({"jump"});
    const bool boosts = find({"boost"}, unused) || !listed({"boost"});
    controls.bound = (controls.rollBound ? lab::bindRoll : 0u) | (jumps ? lab::bindJump : 0u) | (boosts ? lab::bindBoost : 0u)
        | (slide ? lab::bindSlide : 0u) | (cam ? lab::bindCam : 0u);
    if (!controls.gamepad) {
        find({"pitchup"}, controls.pitchUp);
        find({"pitchdown"}, controls.pitchDown);
        find({"yawleft"}, controls.yawLeft);
        find({"yawright"}, controls.yawRight);
    }
    if (!left) controls.rollLeft = {0, "Air Roll Left"};
    if (!right) controls.rollRight = {0, "Air Roll Right"};
    mechanicsLab_.tutor.hasBinds(controls.bound);
    if (controls.bound == lab::bindAll) return;
    // Where it could go, in the order published pro layouts use these buttons for a directional air roll
    // (research/MECHANICS_LAB_REFERENCES.md). A free button comes first, then one it can share or take over.
    struct Pick { int button; std::string_view key; const char* why; };
    static constexpr std::array pad{
        Pick{10, {}, ""},
        Pick{13, {}, ""},
        Pick{9, {}, ""},
        Pick{12, {}, ""}};
    static constexpr std::array keys{
        Pick{0, "Q", ""},
        Pick{0, "E", ""},
        Pick{0, "LeftShift", ""},
        Pick{0, "C", ""}};
    enum Use { open, powerslide, airRoll, taken };
    const auto useOf = [&](const Pick& pick) {
        Use use = open;
        for (const auto& [first, second] : bindings)
            for (const bool swapped : {false, true}) {
                const auto& key = swapped ? first : second;
                const auto action = plain(swapped ? second : first);
                if (pick.button ? labPadButton(key) != pick.button || labPadButton(swapped ? second : first) != 0 : key != pick.key) continue;
                use = std::max(use, action.find("handbrake") != action.npos || action.find("powerslide") != action.npos ? powerslide
                                    : action.find("airroll") != action.npos ? airRoll : taken);
            }
        return use;
    };
    const auto suggest = [&](std::span<const Pick> picks, std::vector<lab::RollTip>& out, bool roll) {
        for (const Use wanted : {open, powerslide, airRoll, taken})
            for (const auto& pick : picks) {
                if (out.size() == 3 || useOf(pick) != wanted) continue;
                out.push_back({pick.button ? lab::Control{pick.button, {}} : lab::Control{0, labKeyName(pick.key)}, ""});
            }
    };
    if (!controls.rollBound) suggest(controls.gamepad ? std::span<const Pick>(pad) : std::span<const Pick>(keys), controls.rollTips, true);
    static constexpr std::array padJump{Pick{11, {}, ""}};
    static constexpr std::array padBoost{Pick{10, {}, ""}, Pick{12, {}, ""}};
    static constexpr std::array padSlide{Pick{13, {}, ""}, Pick{15, {}, ""}};
    static constexpr std::array padCam{Pick{14, {}, ""}, Pick{4, {}, ""}};
    static constexpr std::array keyJump{Pick{0, "SpaceBar", ""}, Pick{0, "RightMouseButton", ""}};
    static constexpr std::array keyBoost{Pick{0, "LeftMouseButton", ""}, Pick{0, "LeftShift", ""}};
    static constexpr std::array keySlide{Pick{0, "LeftShift", ""}, Pick{0, "LeftControl", ""}};
    static constexpr std::array keyCam{Pick{0, "MiddleMouseButton", ""}, Pick{0, "F", ""}};
    const auto other = [&](unsigned bind, std::span<const Pick> pads, std::span<const Pick> typed) {
        if (!(controls.bound & bind)) {
            std::size_t at = 0;
            while (bind >> (at + 1)) ++at;
            suggest(controls.gamepad ? pads : typed, controls.otherTips[at], false);
        }
    };
    other(lab::bindJump, padJump, keyJump);
    other(lab::bindBoost, padBoost, keyBoost);
    other(lab::bindSlide, padSlide, keySlide);
    other(lab::bindCam, padCam, keyCam);
}

// Finds Sensei, spawning him once. Returns false while he is still on his way.
bool AscendTraining::UpdateSensei(ServerWrapper& server, CarWrapper& player)
{
    auto& session = mechanicsLab_;
    const auto now = std::chrono::steady_clock::now();
    auto playerPri = player.GetPRI();
    if (!playerPri) return false;
    auto cars = server.GetCars();
    if (!session.spawned) {
        session.spawned = true;
        session.senseiLost = now;
        server.SpawnBot(senseiBody, lab::text::speaker);
        return false;
    }
    CarWrapper sensei{0};
    PriWrapper pri{0};
    for (int i = 0, count = cars.Count(); i < count; ++i) {
        auto car = cars.Get(i);
        if (!car || car.GetbDeleteMe() || car.memory_address == player.memory_address || !car.GetbPhysInitialized()) continue;
        auto candidate = car.GetPRI();
        if (!candidate || candidate.memory_address == playerPri.memory_address) continue;
        if (candidate.memory_address == session.copy.pri || candidate.GetPlayerName().ToString() == copyName) continue;
        if (candidate.memory_address == session.senseiPri || (!session.senseiPri && candidate.GetbBot())) {
            sensei = car;
            pri = candidate;
            break;
        }
    }
    if (!sensei) {
        session.sensei = 0;
        // A respawn after a goal or reset takes a moment. Only a real loss spawns him again.
        if (now - session.senseiLost > std::chrono::seconds(4)) {
            session.senseiLost = now;
            session.senseiPri = 0;
            server.SpawnBot(senseiBody, lab::text::speaker);
        }
        return false;
    }
    session.senseiLost = now;
    if (pri.memory_address != session.senseiPri) {
        session.senseiPri = pri.memory_address;
        pri.eventSetPlayerName(lab::text::speaker);
        BotLoadoutData preset{};
        // The colors of his portrait: a black Mako in the Boxing Day decal and a karate headband.
        // The gold is the orange team's own color. A bot's loadout cannot change it.
        constexpr int bodySlot = 0, decalSlot = 1, wheelSlot = 2, boostSlot = 3, topperSlot = 5, engineSlot = 13;
        constexpr int boxingDay = 13393, cristiano = 386, standardBoost = 63, headband = 4231, octaneEngine = 1794, black = 3, titaniumWhite = 12;
        preset.products = {{bodySlot, senseiBody}, {decalSlot, boxingDay}, {wheelSlot, cristiano}, {boostSlot, standardBoost}, {topperSlot, headband},
            {engineSlot, octaneEngine}};
#ifdef ASCEND_LAB_STUDIO
        if (live::decal) preset.products[decalSlot] = live::decal;
#endif
        preset.product_attributes = {{bodySlot, {{BotLoadoutData::Attribute::Type::PAINT, black}}},
            {boostSlot, {{BotLoadoutData::Attribute::Type::PAINT, titaniumWhite}}}};
        preset.team_color_id = 57;
        preset.custom_color_id = 0;
#ifdef ASCEND_LAB_STUDIO
        if (live::decal) preset.team_color_id = live::team, preset.custom_color_id = live::accent;
#endif
        gameWrapper->SetBotLoadout(pri, preset);
    }
    if (sensei.memory_address != session.sensei) {
        session.sensei = sensei.memory_address;
        session.place = true;
    }
    if (auto ai = sensei.GetAIController()) ai.DoNothing();
    if (sensei.GetbHiddenSelf()) sensei.SetbHiddenSelf(0);
    if (sensei.GetbHidden()) sensei.SetHidden2(0);
    if (sensei.GetbFrozen()) sensei.SetFrozen(0);
    // The recording drives boost input. Keep fuel in the tank so the effect draws.
    if (auto boost = sensei.GetBoostComponent()) boost.SetBoostAmount(1.f);
    ascend::preventDemos(sensei);
    bool named = true;
#ifdef ASCEND_LAB_STUDIO
    named = !lab::studio::shot.on;
    if (!named && !player.GetbHidden()) player.SetHidden2(1);
#endif
    if (auto plate = sensei.GetNameplateMeshComponent(); plate && (plate.GetHiddenGame() != 0) == named) plate.SetHiddenGame(named ? 0 : 1);
    return true;
}

// Sends the player's double home.
void AscendTraining::RemoveLabCopy()
{
    auto& copy = mechanicsLab_.copy;
    if (!copy.pri && copy.asked == std::chrono::steady_clock::time_point{}) return;
    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    if (server) {
        auto controllers = server.GetPlayers();
        for (int i = 0; i < controllers.Count(); ++i) {
            auto controller = controllers.Get(i);
            auto pri = controller ? controller.GetPlayerReplicationInfo() : PriWrapper{0};
            if (!pri || !pri.GetbBot() || pri.GetPlayerName().ToString() != copyName) continue;
            server.RemovePlayer(controller);
            break;
        }
    }
    copy = {};
}

// The wall's opening is a real car: a bot in the player's own body and wheels, grown and held in the pose to match.
// The game draws it and the wall's shader cuts out what it covers, so the shape is right for every body there is.
void AscendTraining::UpdateLabCopy(ServerWrapper& server, CarWrapper& player)
{
    auto& session = mechanicsLab_;
    auto& copy = session.copy;
    const auto& tutor = session.tutor;
    if (tutor.drill() != lab::Drill::rollPuzzle || !tutor.running()) { RemoveLabCopy(); return; }
    const auto now = std::chrono::steady_clock::now();
    auto cars = server.GetCars();
    CarWrapper car{0};
    PriWrapper pri{0};
    for (int i = 0, count = cars.Count(); i < count && !car; ++i) {
        auto candidate = cars.Get(i);
        if (!candidate || candidate.GetbDeleteMe() || !candidate.GetbPhysInitialized()) continue;
        if (auto its = candidate.GetPRI(); its && its.GetbBot() && its.GetPlayerName().ToString() == copyName) { car = candidate; pri = its; }
    }
    const int body = player.GetLoadoutBody();
    if (!car) {
        copy.car = copy.pri = 0;
        copy.ready = false;
        if (now - copy.asked < std::chrono::seconds(4)) return;
        copy.asked = now;
        server.SpawnBot(body, copyName);
        return;
    }
    if (pri.memory_address != copy.pri || car.memory_address != copy.car) {
        copy.pri = pri.memory_address;
        copy.car = car.memory_address;
        copy.ready = false;
        BotLoadoutData preset{};
        constexpr int bodySlot = 0, wheelSlot = 2, boostSlot = 3, standardBoost = 63;
        preset.products = {{bodySlot, body}, {boostSlot, standardBoost}, {4, 0}, {5, 0}}; // No antenna, no topper.
        if (auto save = gameWrapper->GetUserLoadoutSave())
            if (auto set = save.GetEquippedLoadout()) {
                const auto both = set.GetLoadoutData();
                auto loadout = player.GetTeamNum2() == 1 ? both.orange : both.blue;
                // An item from the inventory is worn over the plain one in the same place.
                int wheels = 0;
                if (loadout) {
                    if (auto plain = loadout.GetLoadout(); plain.Count() > wheelSlot) wheels = plain.Get(wheelSlot);
                    if (const auto owned = loadout.GetOnlineLoadoutV2(); owned.size() > wheelSlot && (owned[wheelSlot].lower_bits || owned[wheelSlot].upper_bits))
                        if (auto item = gameWrapper->GetItemsWrapper().GetOnlineProduct(owned[wheelSlot])) wheels = item.GetProductID();
                }
                if (wheels > 0) preset.products[wheelSlot] = wheels;
            }
        gameWrapper->SetBotLoadout(pri, preset);
        car.SetHidden2(1);
        copy.asked = now;
    }
    if (auto ai = car.GetAIController()) ai.DoNothing();
    // Seen only once the loadout has had time to reach the car.
    if (!copy.ready && now - copy.asked > std::chrono::milliseconds(700)) {
        car.SetbCollidesWithVehicles(0);
        car.SetCarScale(lab::Cutout::scale);
        copy.ready = true;
    }
    if (const bool hide = !copy.ready || !tutor.wallShown(); hide != (car.GetbHidden() != 0)) car.SetHidden2(hide);
    ascend::preventDemos(car);
    if (auto plate = car.GetNameplateMeshComponent()) {
        // The game shows the plate again every frame, so it is also shrunk to nothing.
        plate.SetHiddenGame(1);
        plate.SetScale(.001f);
        plate.SetTranslation({0.f, 0.f, -9000.f});
    }
    const bool demo = tutor.scene() == lab::Scene::demo;
    lab::Cutout match = tutor.attempt().cutout;
    if (demo) {
        const auto& times = lab::demo::matchTimes;
        match.matched = static_cast<unsigned>(std::ranges::upper_bound(times, tutor.senseiTime().value_or(0.f)) - times.begin());
    }
    match.matched = (std::min)(match.matched, lab::Cutout::count - 1);
    const int side = demo ? lab::demo::rollSide(tutor.drill(), tutor.mirrored()) : tutor.attempt().rollSide ? tutor.attempt().rollSide : session.side();
    const auto want = match.target(side);
    copy.pose.position = lab::playerSpawn(tutor.drill()).launchPosition + lab::Cutout::wall;
    copy.pose.rotation = lab::facing(want.nose, want.roof);
}

void AscendTraining::PlaceLab(ServerWrapper& server, CarWrapper& player)
{
    auto& session = mechanicsLab_;
    const auto& tutor = session.tutor;
    const auto& rule = tutor.rule();
    const auto scene = tutor.scene();
    const bool watching = scene == lab::Scene::demo;
    // The player only goes to the start of a rep once Sensei has shown it.
    const bool beside = watching || ((scene == lab::Scene::talk || scene == lab::Scene::bind || scene == lab::Scene::side)
        && rule.kind != lab::Kind::scenario);
    const bool replay = beside && tutor.replayDemo();
    const auto demoStart = [&] { return lab::demo::sampleRun(tutor.drill(), 0.f, true, tutor.mirrored(), replay); };
    session.place = false;
    // The player reset their own car. The demonstration goes on.
    const bool midway = watching && tutor.senseiTime().has_value();
    {
        session.ballFree = session.circleLit = false;
        session.world = {};
        session.playerClock = session.senseiClock = -1.f;
        session.demoTime = {};
        session.beside = beside;
        session.ballSide = tutor.tries() % 2 ? -1.f : 1.f;
        if (beside) {
            session.seat = labSeat(tutor.drill(), tutor.mirrored(), replay);
            // Keep the spectator on the ground during the setup and demonstration.
            session.seat.position.z = 17.f;
            session.seat.grounded = true;
            if (tutor.drill() != lab::Drill::race) {
                const auto target = lab::recorded(tutor.drill()) ? demoStart().position
                    : watching ? labStart(rule, rule.sensei) : rule.sensei.position;
                const auto direction = target - session.seat.position;
                if (std::hypot(direction.x, direction.y) > 1.f) session.seat.rotation = labYaw(std::atan2(direction.y, direction.x));
            }
            placeLabPose(player, session.seat, true);
        } else if (tutor.drill() == lab::Drill::rollSave) {
            const auto from = tutor.launch();
            placeLabPose(player, {.position = from.position, .rotation = lab::facing(from.nose, from.roof)}, true);
        } else if (!lab::recorded(tutor.drill())) placeLabCar(player, labStart(rule, lab::playerSpawn(tutor.drill())), lab::playerSpawn(tutor.drill()).yaw);
        else placeLabPose(player, labRunStart(tutor.drill(), false, tutor.mirrored()), labStartsWithFlip(tutor.drill()));
        if (auto ball = server.GetBall(); ball && !midway && !labUsesSenseiCamera(tutor)) {
            ball.Stop();
            if (tutor.drill() == lab::Drill::race) ball.SetLocation({0.f, lab::raceFinish, 120.f});
            else if (tutor.drill() == lab::Drill::ballRace) ball.SetLocation(labVector(lab::crossingBall(session.ballSide)));
            else ball.SetLocation(labBallVector(!rule.ball ? labBall(tutor.drill()) : beside ? demoStart().ball : labRunStart(tutor.drill(), false, tutor.mirrored()).ball));
        }
    }
    if (!nativeBoostRefCount_)
        if (auto boost = player.GetBoostComponent()) nativeBoostRefCount_ = boost.GetUnlimitedBoostRefCount();
    if (midway) return;
    auto cars = server.GetCars();
    for (int i = 0; i < cars.Count(); ++i) {
        auto car = cars.Get(i);
        if (!car || car.memory_address != session.sensei) continue;
        if (lab::recorded(tutor.drill())) {
            const bool shows = beside;
            const auto spot = lab::versus(tutor.drill()) ? rule.sensei : rule.ball ? labAside(tutor.drill(), tutor.mirrored()) : labWatching(rule);
            if (shows) placeLabPose(car, demoStart(), true);
            else if (lab::length(labVector(car.GetLocation()) - spot.position) > 40.f || !car.GetbOnGround()) placeLabCar(car, spot.position, spot.yaw);
            continue;
        }
        const bool drives = beside
            || (rule.kind == lab::Kind::scenario && tutor.drill() != lab::Drill::rollBall);
        // Up in the air only once he is showing it: hanging there while he talks points the camera at the sky.
        const auto start = beside && !watching ? rule.sensei.position : labStart(rule, rule.sensei);
        const auto spot = drives ? lab::Spawn{start, rule.sensei.yaw} : labWatching(rule);
        // Leave him alone if he is already standing there.
        if (lab::length(labVector(car.GetLocation()) - spot.position) > 40.f || !car.GetbOnGround())
            placeLabCar(car, spot.position, spot.yaw);
    }
}

void AscendTraining::TickLab(float delta)
{
    training::perf::Scope profile("TickLab");
    auto& session = mechanicsLab_;
#ifdef ASCEND_LAB_STUDIO
    // tools/film/film_clips.py leaves the name of one mechanic here. Anything else is ignored.
    static float sinceLook = 0.f;
    if ((sinceLook += delta) > .5f) {
        sinceLook = 0.f;
        const auto note = gameWrapper->GetDataFolder() / "AscendFilm.txt";
        std::string id;
        std::vector<std::string> tries;
        if (std::ifstream file(note); file) {
            file >> id;
            for (std::string word; (id == "rehearse" || id == "lesson") && file >> word;) tries.push_back(word);
        }
        std::error_code error;
        if (!id.empty()) std::filesystem::remove(note, error);
        if (id == "rehearse") {
            auto& rehearsal = lab::studio::rehearsal;
            rehearsal = {};
            for (const auto& node : lab::path) {
                if (!tries.empty() && std::ranges::find(tries, node.id) == tries.end()) continue;
                for (const auto drill : lab::drillsFor(node.mechanic))
                    if (lab::rules(drill).kind != lab::Kind::scenario) rehearsal.drills.push_back(drill);
            }
            rehearsal.on = !rehearsal.drills.empty();
            if (rehearsal.on) StartLab({lab::Request::Kind::start, lab::Mode::practice, lab::rules(rehearsal.drills[0]).mechanic, rehearsal.drills[0]});
        }
        // An ordinary lesson or game of H-O-R-S-E, to look at the real HUD.
        if (!id.empty()) lab::studio::walking = id == "horse" || id == "lesson";
        if (id == "horse") StartLab({lab::Request::Kind::start, lab::Mode::horse, lab::Mechanic::flick45});
        // Optional one-based step for reviewing a single cue without changing saved progress.
        for (const auto& node : lab::path) {
            if (id != "lesson" || tries.empty() || tries[0] != node.id) continue;
            lab::Request request{lab::Request::Kind::start, lab::Mode::lesson, node.mechanic};
            if (tries.size() > 1) {
                const auto drills = lab::drillsFor(node.mechanic);
                for (std::size_t i = 0; i < drills.size(); ++i)
                    if (tries[1] == std::to_string(i + 1)) request.drill = drills[i];
                if (!request.drill) break;
            }
            StartLab(request);
            break;
        }
        if (id.starts_with("bench:")) { // tools/film/film_clips.py wrote the run next to the note.
            std::ifstream rows(gameWrapper->GetDataFolder() / "AscendFilmRun.txt");
            auto& loaded = lab::demo::loadedRows;
            loaded.clear();
            for (std::string line; std::getline(rows, line);) {
                std::istringstream in(line);
                lab::demo::RunRow r{};
                int x = 0, y = 0, roll = 0, state = 0;
                if (in >> r.time >> r.x >> r.y >> r.z >> r.qw >> r.qx >> r.qy >> r.qz >> r.bx >> r.by >> r.bz >> x >> y >> roll >> state) {
                    r.stickX = static_cast<signed char>(x); r.stickY = static_cast<signed char>(y); r.roll = static_cast<signed char>(roll);
                    r.state = static_cast<std::uint8_t>(state);
                    loaded.push_back(r);
                }
            }
            if (loaded.size() > 10) {
                lab::demo::loadedCut = {loaded, 0.f, loaded.back().time};
                lab::studio::shot = {lab::Drill::airDribble, true};
                StartLab({lab::Request::Kind::start, lab::Mode::lesson, lab::Mechanic::airDribble, lab::Drill::airDribble});
            } else loaded.clear();
        } else if (!id.empty()) lab::demo::loadedRows.clear();
        for (const auto& node : lab::path) {
            if (id != node.id) continue;
            lab::studio::shot = {lab::fullDrill(node.mechanic), true};
            StartLab({lab::Request::Kind::start, lab::Mode::lesson, node.mechanic, lab::fullDrill(node.mechanic)});
        }
    }
#endif
    if (!session.active) return;
    const auto now = std::chrono::steady_clock::now();
    const auto give_up = [&](const char* why) {
        StopLab();
        std::lock_guard lock(session.ui);
        session.status = why;
    };
    if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) { StopLab(); return; }
#ifdef ASCEND_LAB_STUDIO
    // The capture can lose focus while it loads the arena. Resume the offline take.
    if (lab::studio::shot.on && InPractice() && gameWrapper->IsPaused()) ResumeFreePlay();
#endif

    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    auto player = server ? gameWrapper->GetLocalCar() : CarWrapper{0};
    if (session.loading) {
        if (now >= session.deadline) { give_up("Freeplay did not start. Try again."); return; }
        if (!server || !player || !server.GetBall() || !ResumeFreePlay() || !server.GetbRoundActive()
            || !LabArenaReady()) return;
        session.server = server.memory_address;
        if (!UpdateSensei(server, player)) return;
        session.loading = false;
        session.player = player.memory_address;
        session.hudOpened = session.hudFrame = now;
        session.hudExpansion = 1.f;
        // Between lessons these are still the last one's own settings.
        if (!std::exchange(session.kept, false)) {
            session.nativeSpeed = server.GetGameSpeed();
            session.nativeReplays = server.GetbPlayReplays();
        }
        server.DisableGoalReset(); // A scored ball stays in the net instead of starting a goal sequence.
        server.SetbPlayReplays(0);
        ReadLabControls();
        session.bindingsRead = now;
        std::lock_guard lock(session.ui);
        session.tutor.addedAfter = [this](const std::string& line) { return senseiVoice_.lines().addedAfter(line); };
        session.tutor.begin(session.running.mode, session.running.mechanic, session.running.drill, session.progress, session.running.mirrored,
                            session.controls.rollBound, session.controls.bound);
        session.lineHeard = 0;
        session.place = true;
        session.world = {};
        session.ballFree = false;
    }
    // Should a goal replay start anyway, skip it. The lesson carries on behind it.
    if (gameWrapper->IsInReplay()) {
        if (auto controller = gameWrapper->GetPlayerController(); controller && now >= session.nextSkip) {
            session.nextSkip = now + std::chrono::milliseconds(350);
            controller.ReadyUp();
        }
        return;
    }
    if (!server || server.memory_address != session.server) { give_up("The lesson ended because the arena changed."); return; }
    if (server.GetbPlayReplays()) server.SetbPlayReplays(0);
    if (!player || GamePaused()) return;
    if (player.memory_address != session.player) {
        session.player = player.memory_address; // A native reset can replace the car.
        session.place = true;
        session.ballCamWanted = false; // A new car starts with its camera unaimed.
        session.tutor.restart();
    }
    UpdateSensei(server, player);
    UpdateLabCopy(server, player);
    if (session.promptsChanged.exchange(false) || now - session.bindingsRead > std::chrono::seconds(2)) {
        session.bindingsRead = now;
        ReadLabControls();
    }
    if (auto boost = player.GetBoostComponent(); boost && lab::dashRace(session.tutor.drill())) {
        // Nobody has boost in these. The speed has to come from the dash.
        boost.SetUnlimitedBoost2(0);
        boost.SetUnlimitedBoostRefCount(0);
        boost.SetBoostAmount(0.f);
    } else if (boost) {
        boost.SetUnlimitedBoost2(1);
        if (boost.GetUnlimitedBoostRefCount() < 1) boost.SetUnlimitedBoostRefCount(1);
        boost.SetBoostAmount(1.f);
    }
    // Both cars want the ball, so bumping into Sensei at full speed must not cost the player the touch.
    playerDemos_.hold(player);
#ifdef ASCEND_LAB_STUDIO
    if (auto& shot = lab::studio::shot; shot.on) {
        auto cars = server.GetCars();
        for (int i = 0; i < cars.Count(); ++i)
            if (auto other = cars.Get(i); other && other.memory_address == session.sensei)
                if (auto plate = other.GetNameplateMeshComponent()) {
                    // The game shows the plate again every frame, so it is also shrunk to nothing.
                    plate.SetHiddenGame(1);
                    plate.SetScale(.001f);
                    plate.SetTranslation({0.f, 0.f, -9000.f});
                }
        shot.waited += delta;
        if (!shot.rolling && shot.waited > 1.2f) {
            shot.rolling = true;
            session.tutor.film();
        }
        FilmCamera();
        if (shot.rolling && (session.tutor.slow() || session.tutor.scene() != lab::Scene::demo
            || session.tutor.senseiTime().value_or(0.f) > lab::demo::duration(shot.drill, session.tutor.replayDemo()) + .1f)) {
            shot = {};
            player.SetHidden2(0);
            cvarManager->log("Ascend film: done");
            StopLab();
            return;
        }
    }
#endif
#ifdef ASCEND_LAB_STUDIO
    if (auto& rehearsal = lab::studio::rehearsal; rehearsal.on) {
        rehearsal.waited += delta;
        std::lock_guard lock(session.ui);
        auto& tutor = session.tutor;
        const bool judged = rehearsal.begun && tutor.scene() == lab::Scene::result;
        if (judged || rehearsal.waited > 25.f) {
            std::string verdict = judged ? tutor.report().results.empty() ? "never tried" : tutor.report().clean() ? "clean" : "faults" : "never finished";
            if (judged)
                for (const auto& r : tutor.report().results)
                    if (!r.pass) verdict += " " + std::to_string(static_cast<int>(r.check)) + "@" + std::to_string(r.at).substr(0, 4) + "(" + std::to_string(r.value) + ")";
            cvarManager->log("Ascend rehearsal: " + std::to_string(static_cast<int>(tutor.drill())) + (rehearsal.free ? " free " : " held ") + verdict);
            if (!tutor.report().clean()) {
                std::string moves;
                for (const auto& m : tutor.attempt().moves.log) {
                    char text[64];
                    std::snprintf(text, sizeof(text), " %d@%.2f(z%.0f)", static_cast<int>(m.kind), m.at, m.position.z);
                    moves += text;
                }
                cvarManager->log("Ascend rehearsal:     " + moves);
            }
            if (rehearsal.free) ++rehearsal.at;
            rehearsal.free = !rehearsal.free;
            rehearsal.begun = false;
            if (rehearsal.at >= rehearsal.drills.size()) {
                rehearsal = {};
                cvarManager->log("Ascend rehearsal: done");
                session.request = lab::Request{lab::Request::Kind::stop};
                return;
            }
        }
        if (!rehearsal.begun) {
            const auto drill = rehearsal.drills[rehearsal.at];
            rehearsal.begun = true;
            rehearsal.waited = 0.f;
            tutor.begin(lab::Mode::practice, lab::rules(drill).mechanic, drill, session.progress);
            session.lineHeard = 0;
        }
    }
#endif
    auto answer = LabAnswer();
#ifdef ASCEND_LAB_STUDIO
    if (lab::studio::walking && session.tutor.lineAge() > 2.5f && !senseiVoice_.speaking())
        (session.tutor.scene() == lab::Scene::side ? answer.skip : answer.confirm) = std::fmod(session.tutor.lineAge(), .4f) < .2f;
#endif
    // While the line editor is up the lesson holds still, and the Enter or Escape that closed it answers nothing.
    const bool editing = session.editingLines;
    if (editing) session.answerHeld = true;
    else if (session.answerHeld) {
        session.answerHeld = answer.confirm || answer.again || answer.back || answer.skip;
        if (session.answerHeld) answer = {};
    }
    lab::Events events;
    bool newLine = false;
    const auto sceneBefore = session.tutor.scene();
    if (!editing) {
        std::lock_guard lock(session.ui);
        if (now >= session.briefingCameraDeadline) {
            session.tutor.hear(senseiVoice_.speaking());
            session.tutor.update(delta, answer, session.progress);
        }
        events = session.tutor.takeEvents();
        session.progressDirty |= events.save;
        const auto kind = session.tutor.mode() == lab::Mode::horse ? training::activity::Kind::horse : training::activity::Kind::lab;
        if (events.rep)
            for (const auto& node : lab::path) if (node.mechanic == session.tutor.rule().mechanic) RecordActivity(kind, node.id, 0, *events.rep, 1);
        if (events.game) RecordActivity(kind, training::activity::game, 0, *events.game, 1);
        if (lab::briefing(session.tutor.scene()) && labUsesSenseiCamera(session.tutor) && (session.place || events.reset))
            session.briefingCameraDeadline = now + std::chrono::milliseconds(750);
        newLine = session.tutor.running() && now >= session.briefingCameraDeadline
            && std::exchange(session.lineHeard, session.tutor.lineCount()) != session.tutor.lineCount();
    }
    // The press that answered him must not reach the car, so jump stays off until it is let go.
    session.confirmDown = answer.confirm;
    if (answer.confirm && session.tutor.scene() != sceneBefore) session.jumpHeld = true;
    if (newLine && session.tutor.line().words.empty()) {
        senseiVoice_.hush();
        newLine = false;
    }
    if (newLine || events.count || events.go) {
        int volume;
        float voice;
        {
            std::lock_guard lock(uiMutex_);
            volume = settings_.menuVolume;
            voice = settings_.senseiVoice ? settings_.senseiVolume / 100.f : 0.f;
        }
        bool spoken = false;
        if (newLine) {
            const auto& line = session.tutor.line();
            senseiVoice_.lines().heard(line.words);
            // A rewritten or added line is read as written. Otherwise his recording, which has no numbers in it.
            auto mine = senseiVoice_.lines().edit(line.words);
            if (!mine && senseiVoice_.lines().isAdded(line.words)) mine = line.words;
            if (mine) {
                spoken = voice > 0.f && !senseiVoice_.speechFailed();
                if (voice > 0.f) senseiVoice_.speak(lab::text::voiced(*mine), voice); // Tried again after a failure.
                else senseiVoice_.hush();
            } else {
                const auto words = lab::text::voiced(line.spoken ? line.spoken : line.words);
                spoken = voice > 0.f && senseiVoice_.pack().has(words);
                if (spoken) senseiVoice_.say(words, voice);
                else senseiVoice_.hush();
            }
        }
        if (events.go || events.count || !spoken)
            training::playMenuSound(events.go ? training::MenuSound::countGo : events.count ? training::MenuSound::countTick
                : training::MenuSound::subtitle, volume);
    }
    // As good as paused, without the pause menu coming up over the editor.
    if (const float speed = !session.tutor.running() ? session.nativeSpeed : editing ? .01f : session.tutor.gameSpeed();
        std::abs(server.GetGameSpeed() - speed) > .001f) server.SetGameSpeed(speed);
    if (events.save) SaveLabProgress();
    if (events.finished) {
        session.reopen = true;
        StopLab();
        if (!menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        return;
    }
    if (events.reset) session.place = true;
    // A car that was put up beside the flight must not be on the floor while Sensei shows it.
    if (session.beside && session.tutor.scene() == lab::Scene::demo && !session.seat.grounded
        && player.GetLocation().Z < session.seat.position.z - 250.f) session.place = true;
    const auto drill = session.tutor.drill();
    if (!labUsesSenseiCamera(session.tutor)) {
        if (auto ball = server.GetBall()) {
            if (drill == lab::Drill::race || drill == lab::Drill::rollPuzzle) {
                // Keep the camera facing down the lane even when the car is stationary and rotating.
                if (!session.cameraBall || session.cameraBall->actor != ball.memory_address) {
                    const float scale = ball.GetReplicatedBallScale();
                    session.cameraBall = lab::Session::CameraBall{.actor = ball.memory_address, .scale = scale > 0.f ? scale : 1.f};
                }
                auto& before = *session.cameraBall;
                if (ball.GetbHidden()) ball.SetHidden2(0);
                session.ballHidden = false;
                ShrinkBall(ball);
                if (!std::exchange(before.floats, true)) ball.SetBallGravityScale(0.f);
                if (auto effects = ball.GetFXActor()) {
                    if (effects.memory_address != before.effects) {
                        before.effects = effects.memory_address;
                        before.effectsHidden = effects.GetbHidden();
                    }
                    if (!effects.GetbHidden()) effects.SetHidden2(1);
                }
                ball.SetLocation(drill == lab::Drill::race ? Vector{0.f, lab::raceFinish, 120.f} : labVector(labBall(drill)));
                ball.SetVelocity({0.f, 0.f, 0.f});
            } else {
                RestoreLabCameraBall(ball);
                const bool hide = !lab::usesBall(drill);
                if (hide != (ball.GetbHidden() != 0)) ball.SetHidden2(hide);
                session.ballHidden = hide;
                if (!hide) {
                    if (training::shrunkBall(ball.GetReplicatedBallScale(), .99f)) ball.SetBallScale(1.f);
                    if (auto effects = ball.GetFXActor(); effects && effects.GetbHidden()) effects.SetHidden2(0);
                }
            }
        }
    }
    if (session.place) PlaceLab(server, player);
    AimLabBallCam(now);
}

// Called for every car on every physics tick, before the game uses its input.
void AscendTraining::StepLabPhysics(CarWrapper& car, ControllerInput* input)
{
    auto& session = mechanicsLab_;
    if (session.loading || !session.server) return;
    if (session.copy.car && car.memory_address == session.copy.car) {
        *input = {};
        if (session.copy.ready && !GamePaused()) jumpLabCar(car, {session.copy.pose.position, {}, {}, session.copy.pose.rotation});
        return;
    }
    const bool isPlayer = car.memory_address == session.player;
    if (!isPlayer && car.memory_address != session.sensei) return;
    training::perf::Scope profile("StepLabPhysics");
    if (GamePaused() || !InPractice() || session.place) { *input = {}; return; }
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != session.server) return;
    auto& tutor = session.tutor;
    const auto& rule = tutor.rule();

    auto& clock = isPlayer ? session.playerClock : session.senseiClock;
    const float time = car.GetPhysicsTime();
    const float step = clock < 0.f ? 1.f / 120.f : std::clamp(time - clock, 0.f, .05f);
    clock = time;

    if (!isPlayer) {
        *input = {};
        if (tutor.senseiLive()) { DriveSensei(server, car, *input); return; }
        const auto at = tutor.senseiTime();
        const bool driving = at && *at <= lab::demo::duration(tutor.drill(), tutor.replayDemo());
#ifdef ASCEND_LAB_STUDIO
        // The nameplate stays where it was when it was hidden, so that happens out of the picture.
        if (const auto& shot = lab::studio::shot; shot.on && !rule.ball && !at) {
            const auto pose = lab::demo::sample(tutor.drill(), 0.f);
            const auto from = lab::studio::angleFor(rule.mechanic).from;
            const lab::Vec behindCamera{(std::max)(pose.position.x + from.x * 2600.f, -3800.f), pose.position.y + from.y * 2600.f, 60.f};
            steerLabCar(car, {shot.rolling ? pose.position : behindCamera, {}, {}, pose.rotation}, step);
            return;
        }
#endif
        if (lab::recorded(tutor.drill()) && tutor.scene() == lab::Scene::demo && (driving || !at)) {
            const float pace = !at ? 0.f : tutor.slow() ? lab::Tutor::slowReplay : 1.f;
            const float sampleAt = at ? session.demoTime.sample(*at, step * pace) : 0.f;
            const auto pose = lab::demo::sampleRun(tutor.drill(), sampleAt, true, tutor.mirrored(), tutor.replayDemo());
            const training::bot_playback::Motion target{pose.position, pose.velocity * pace, pose.spin * pace, pose.rotation};
            input->HoldingBoost = input->ActivateBoost = at && pose.boost;
            if (pose.grounded) input->Throttle = training::bot_playback::driveInput(target);
            steerLabCar(car, target, step);
            if (auto ball = server.GetBall(); ball && rule.ball) {
                if (!at || !labInNet(ball, true)) steerLabBall(ball, pose.ball, pose.ballVelocity * pace, step, &pose.position);
            }
            return;
        }
        if (driving) {
            const auto pose = lab::demo::sample(tutor.drill(), *at, tutor.mirrored());
            const float pace = tutor.slow() ? lab::Tutor::slowReplay : tutor.senseiPace();
            // In the race he holds boost from the first moment he moves, so the flames show too.
            const bool boosting = pose.boost || (tutor.drill() == lab::Drill::race && *at < 2.4f);
            input->HoldingBoost = input->ActivateBoost = boosting;
            input->Throttle = pose.stickY > 0.f || boosting ? 1.f : 0.f;
            steerLabCar(car, {pose.position, pose.velocity * pace, pose.spin * pace, pose.rotation}, step);
        } else if (rule.launches && tutor.scene() == lab::Scene::demo && !at.has_value()) {
            const auto from = lab::launchOf(tutor.drill());
            steerLabCar(car, {rule.sensei.launchPosition, {}, {}, lab::facing(from.nose, from.roof)}, step);
        } else if (car.GetbOnGround()) {
            // Run over. Brake before the wall instead of stopping dead.
            const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(car.GetRotation()));
            const float speed = Vector::dot(car.GetVelocity(), forward);
            if (std::abs(speed) > 60.f) input->Throttle = speed > 0.f ? -1.f : 1.f;
        }
        session.world.senseiFinished |= tutor.drill() == lab::Drill::race && car.GetLocation().Y <= lab::raceFinish;
        return;
    }

#ifdef ASCEND_LAB_STUDIO
    if (lab::studio::shot.on) {
        // Out of the picture, at the far end.
        *input = {};
        car.SetLocation({0.f, -4900.f, 40.f});
        car.SetVelocity({0.f, 0.f, 0.f});
        return;
    }
#endif
    lab::Vec ballAt{0.f, 0.f, -1000.f}, ballGoing{};
    const auto drill = tutor.drill();
    if (auto ball = server.GetBall(); ball && !labUsesSenseiCamera(tutor)) {
        const auto at = ball.GetLocation();
        if (rule.ball) { ballAt = labVector(at); ballGoing = labVector(ball.GetVelocity()); }
        if (rule.ball && tutor.scene() == lab::Scene::demo) {
            if (tutor.senseiTime()) labInNet(ball, true);
        } else if (rule.ball && tutor.playerHeld()) {
            const bool preview = session.beside && tutor.replayDemo();
            ball.SetLocation(labBallVector((session.beside ? lab::demo::sampleRun(drill, 0.f, true, tutor.mirrored(), preview)
                                                           : labRunStart(drill, false, tutor.mirrored())).ball));
            ball.SetVelocity({0.f, 0.f, 0.f});
        } else if (!lab::usesBall(drill) || (!rule.ball && labFloats(drill) && !session.ballFree)) {
            ball.SetLocation(labVector(labBall(drill)));
            ball.SetVelocity({0.f, 0.f, 0.f});
        } else if (labInNet(ball, rule.mechanic == lab::Mechanic::ceilingShot || lab::flicks(rule.mechanic) || rule.mechanic == lab::Mechanic::groundAirDribble))
            LabGoal();
    }
    // Every time Sensei goes back to his start to show it (again), the player stays at theirs until he moves.
    // The reset puts them there, this keeps them there for his wait so a held stick cannot carry them off.
    if (tutor.scene() == lab::Scene::demo && session.beside && !tutor.senseiTime()) {
        *input = {};
        steerLabCar(car, {session.seat.position, {}, {}, session.seat.rotation}, step);
        return;
    }

#ifdef ASCEND_LAB_STUDIO
    if (auto& rehearsal = lab::studio::rehearsal; rehearsal.on || lab::studio::walking) {
        *input = {};
        // Against the clock the lesson's own speed flip is played on its buttons alone, to see what time it really takes.
        const bool clock = tutor.drill() == lab::Drill::beatClock;
        const auto drill = clock ? lab::Drill::speedFlip : tutor.drill();
        const bool moving = tutor.scene() == lab::Scene::moving;
        if (moving || (tutor.scene() == lab::Scene::ready && tutor.sceneTime() > .6f)) {
            // A run can begin with the stick at rest. The rep begins with the first input.
            if (!moving) {
                rehearsal.skipped = 0.f;
                for (const auto at = [&](float t) { return lab::recorded(drill) ? lab::demo::sampleRun(drill, t, false, tutor.mirrored()) : lab::demo::sample(drill, t); };
                     rehearsal.skipped < 3.f; rehearsal.skipped += .01f)
                    if (const auto p = at(rehearsal.skipped); p.jump || p.boost || p.roll || p.stickX || p.stickY || (p.grounded && lab::length(p.velocity) > 100.f)) break;
            }
            const float at = (moving ? tutor.attempt().elapsed : 0.f) + rehearsal.skipped;
            auto pose = lab::recorded(drill) ? lab::demo::sampleRun(drill, at, false, tutor.mirrored()) : lab::demo::sample(drill, at);
            if (!lab::recorded(drill))
                pose.position = pose.position + labStart(rule, lab::playerSpawn(drill)) - labStart(rule, rule.sensei);
            input->Pitch = -pose.stickY;
            input->DodgeForward = pose.stickY;
            input->Yaw = input->Steer = input->DodgeStrafe = pose.stickX;
            input->Roll = static_cast<float>(pose.roll);
            input->Throttle = !lab::recorded(drill) || pose.boost ? 1.f : pose.grounded ? training::bot_playback::driveInput({pose.position, pose.velocity, pose.spin, pose.rotation}) : 0.f;
            input->HoldingBoost = input->ActivateBoost = pose.boost;
            input->Handbrake = pose.handbrake;
            input->Jump = pose.jump;
            input->Jumped = pose.jump && !rehearsal.jumped;
            rehearsal.jumped = pose.jump;
            if (clock && live::skip & 2) *input = {}, input->Throttle = 1.f, input->HoldingBoost = input->ActivateBoost = 1; // Boost alone.
            if (clock && at > lab::demo::duration(drill)) input->HoldingBoost = input->ActivateBoost = 1, input->Throttle = 1.f;
            // The landing step also starts at the wall, and the floating ball is nowhere near where Sensei's flight would be
            // from the player's start. The guide's own cue flies both.
            const bool guided = drill == lab::Drill::rollSave || drill == lab::Drill::rollBall || drill == lab::Drill::rollFlight;
            if (guided) {
                *input = {};
                const auto cue = lab::guide::suggest(tutor.attempt(), captureLabFrame(car, *input), true, session.side());
                input->Roll = static_cast<float>(cue.roll);
                input->Pitch = -cue.stick.y;
                input->Yaw = input->Steer = cue.stick.x;
                input->HoldingBoost = input->ActivateBoost = cue.boost;
                input->Throttle = cue.boost ? 1.f : 0.f;
            }
            if (moving && !guided && !clock && !rehearsal.free && at < lab::demo::duration(drill)) {
                steerLabCar(car, {pose.position, pose.velocity, pose.spin, pose.rotation}, step);
                if (auto ball = server.GetBall(); ball && rule.ball && !session.world.goal && pose.ball.y < 4950.f) steerLabBall(ball, pose.ball, pose.ballVelocity, step);
            }
        } else rehearsal.jumped = false;
    }
#endif
    if (lab::dashRace(tutor.drill())) input->HoldingBoost = input->ActivateBoost = 0;
    if (session.jumpHeld) {
        // The game can read the button a tick after this does, so one tick without Jump does not end it.
        session.jumpHeld = input->Jump != 0 || session.confirmDown;
        input->Jump = input->Jumped = 0;
    }
    session.frame = captureLabFrame(car, *input);
    session.frame.ball = ballAt;
    session.frame.ballVelocity = ballGoing;
    session.frame.touching = std::exchange(session.playerHit, false);
    bool started;
    {
        std::lock_guard lock(session.ui);
        if (tutor.waits() && tutor.scene() == lab::Scene::moving) {
            const auto want = lab::guide::suggest(tutor.attempt(), session.frame, true, session.side());
            tutor.hearStick(lab::guide::error(want, {session.frame.yaw, -session.frame.pitch}, !session.controls.gamepad));
        }
        session.world.hasTarget = lab::endsInCircle(tutor.drill());
        if (session.world.hasTarget) session.world.target = lab::demo::dribbleCircle(tutor.drill(), tutor.mirrored());
        started = tutor.step(session.frame, step, session.world, session.progress);
        if (tutor.scene() == lab::Scene::moving && std::abs(session.frame.roll) > .4f) session.rollHabit = session.frame.roll > 0.f ? 1 : -1;
    }
    // Pin only translation. The engine still applies the stick and air roll, including the coast on release.
    if (drill == lab::Drill::rollPuzzle && tutor.scene() == lab::Scene::moving) {
        car.SetLocation(labVector(lab::playerSpawn(drill).launchPosition));
        car.SetVelocity({0.f, 0.f, 0.f});
        input->Throttle = 0.f;
        input->HoldingBoost = input->ActivateBoost = input->Jump = input->Jumped = 0;
        return;
    }
    if (started) {
        session.world = {};
        const auto seed = std::random_device{}();
        session.megabyteControls.reset(seed);
        if (lab::versus(tutor.drill()) && !lab::easyKeeper(tutor.drill()) && neuralModel_.ready())
            session.rival.emplace(neuralModel_, std::max(6, tutor.senseiRank()), seed, training::neural_bot::MirrorMode::CanonicalOpening);
        else session.rival.reset();
        session.padFrames.fill(0);
        if (rule.launches) car.SetVelocity(labVector(tutor.launch().velocity));
        if (tutor.drill() == lab::Drill::ballRace) {
            if (auto ball = server.GetBall()) {
                const auto going = lab::crossingVelocity(session.ballSide);
                ball.SetVelocity(labVector(going));
                ball.SetAngularVelocity({0.f, going.x / training::standardRadius, 0.f}, false);
            }
        } else if (lab::recorded(tutor.drill())) {
            const auto pose = labRunStart(tutor.drill(), false, tutor.mirrored());
            car.SetVelocity(labVector(pose.velocity));
            car.SetAngularVelocity(labVector(pose.grounded ? lab::Vec{} : pose.spin), false);
            if (auto ball = server.GetBall(); ball && rule.ball) {
                ball.SetVelocity(labVector(pose.ballVelocity));
                // A ball on the ground starts out rolling, not sliding.
                if (pose.ball.z < 96.f) ball.SetAngularVelocity({-pose.ballVelocity.y / training::standardRadius, pose.ballVelocity.x / training::standardRadius, 0.f}, false);
            }
        }
        return;
    }
    if (tutor.scene() == lab::Scene::demo && session.beside && !session.seat.grounded) {
        *input = {};
        holdLabPose(car, session.seat, step);
        return;
    }
    if (!tutor.playerHeld()) return;
    *input = {};
    if (session.beside) { holdLabPose(car, session.seat, step); return; }
    if (lab::recorded(tutor.drill())) holdLabPose(car, labRunStart(tutor.drill(), false, tutor.mirrored()), step);
    if (rule.launches) {
        const auto from = tutor.launch();
        steerLabCar(car, {from.position, {}, {}, lab::facing(from.nose, from.roof)}, step);
    }
}

void AscendTraining::LabBallTouch(CarWrapper& car)
{
    auto& session = mechanicsLab_;
    session.ballFree = true;
    if (car.memory_address == session.player) session.world.playerTouched = session.playerHit = true;
    else if (car.memory_address == session.sensei) session.world.senseiTouched = true;
}

void AscendTraining::LabGoal()
{
    auto& session = mechanicsLab_;
    if (!session.loading && session.tutor.scene() == lab::Scene::moving && session.world.playerTouched)
        session.world.goal = true;
}
