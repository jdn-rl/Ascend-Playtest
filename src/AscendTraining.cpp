#include <span>
#include "Performance.h"
#include "AscendTraining.h"
#include "ScoreGlyphs.h"
#include "DefenseRecordedTracks.h"
#include "BallMarker.h"
#include "LauncherLink.h"
#include "DeveloperShotTrials.h"
#include <iomanip>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <fstream>
#include <random>
#include <sstream>
#include <utility>
#include <Xinput.h>

#include "bakkesmod/wrappers/CanvasWrapper.h"
#include "bakkesmod/wrappers/MMRWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ServerWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ReplayDirectorWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ReplaySoccarWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/BoostWrapper.h"
#include "bakkesmod/wrappers/GameObject/BallWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarWrapper.h"
#include "bakkesmod/wrappers/GameObject/CameraWrapper.h"
#include "bakkesmod/wrappers/GameObject/FXActorWrapper.h"
#include "bakkesmod/wrappers/GameObject/GoalWrapper.h"
#include "bakkesmod/wrappers/ArrayWrapper.h"
#include "bakkesmod/wrappers/GameObject/MapListWrapper.h"
#include "bakkesmod/wrappers/gfx/GfxDataTrainingWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/DodgeComponentWrapper.h"

#ifdef ASCEND_LAB_STUDIO
#include <deque>
#include "LiveTest.inl"
#endif

BAKKESMOD_PLUGIN(AscendTraining, "Ascend Training", powerShotsVersion, PLUGINTYPE_FREEPLAY | PLUGINTYPE_REPLAY | PLUGINTYPE_BOTAI)

namespace {

constexpr auto tickEvent = "Function Engine.GameViewportClient.Tick";
constexpr auto lobbyKeyEvent = "Function TAGame.GameViewportClient_TA.HandleKeyPress";
constexpr auto lobbyAxisEvent = "Function TAGame.GameViewportClient_TA.HandleAxisPress";
constexpr auto shellSetPausedEvent = "Function ProjectX.GFxShell_X.SetGamePaused";
constexpr auto soccarSetPausedEvent = "Function TAGame.GameEvent_Soccar_TA.SetPaused";
constexpr auto removePauserEvent = "Function ProjectX.GameInfo_X.RemovePauser";
constexpr auto cameraUpdateEvent = "Function ProjectX.Camera_X.UpdateCamera";
constexpr auto menuCameraEvents = std::array{cameraUpdateEvent,
    "Function TAGame.Camera_TA.UpdateSwivel"};

// Viewport input delegate arguments. Key and axis delegates share the prefix
// and the gamepad and handled flags. Only their event payload differs.
struct ViewportPadInput {
    std::int32_t controller;
    std::uint32_t keyIndex, keyNumber;
    union { std::uint32_t keyEvent; float delta; };
    float pressureOrDeltaTime;
    std::uint32_t gamepad, handled;
};
static_assert(offsetof(ViewportPadInput, delta) == 0x0c && offsetof(ViewportPadInput, pressureOrDeltaTime) == 0x10);
static_assert(offsetof(ViewportPadInput, gamepad) == 0x14 && offsetof(ViewportPadInput, handled) == 0x18);
constexpr auto vehicleInputEvent = "Function TAGame.Car_TA.SetVehicleInput";
constexpr auto carHitBall = "Function TAGame.Car_TA.OnHitBall";
constexpr auto wheelHitBall = "Function TAGame.Car_TA.HandleWheelBallHit";
// Authored rounds 1 and 2 from Flip Resets From Weird Spots, retained in
// the earlier Aerial catalog. Daily can mirror these starts like the other feeds.
const std::array<training::PackShot, 2> dailyResetShots{{
    {{-3194.26f, -1242.5419f, 25.0894f}, {-3587.5f, 464.57f, 160.27f},
        training::packLaunchVelocity(9654, 3853, 1500.f), 0, 11658, 0, "41BA-E310-EBFD-F32F", 1},
    {{2442.5803f, -3331.186f, 25.0935f}, {706.59f, -3714.3899f, 179.4f},
        training::packLaunchVelocity(7028, -51576, 2050.f), 0, 18816, 0, "41BA-E310-EBFD-F32F", 2},
}};
constexpr auto goalEvent = "Function TAGame.GameEvent_Soccar_TA.EventGoalScored";
constexpr auto ballExplodeEvent = "Function TAGame.Ball_TA.Explode";
constexpr auto ballDoExplodeEvent = "Function TAGame.Ball_TA.DoExplode";
constexpr auto replayStartEvent = "Function TAGame.GameEvent_Soccar_TA.StartReplay";
constexpr auto replayFinishEvent = "Function TAGame.GameEvent_Soccar_TA.HandleReplayFinished";
constexpr auto directorFinishEvent = "Function TAGame.ReplayDirector_TA.EventReplayFinished";
constexpr auto directorFocusEvent = "Function TAGame.ReplayDirector_TA.UpdateFocusActors";
constexpr auto roundStartEvent = "Function TAGame.GameEvent_Soccar_TA.StartRound";
constexpr auto nextShotEvent = "Function TAGame.PlayerController_TA.EditorNextRound";
constexpr auto previousShotEvent = "Function TAGame.PlayerController_TA.EditorPrevRound";
constexpr std::array resetEvents{
    "Function TAGame.GameEvent_TA.PlayerResetTraining",
    "Function TAGame.GameEvent_TA.EventPlayerResetTraining",
};

constexpr std::array freePlayBallEvents{
    "Function TAGame.FreeplayCommands_TA.BallInFront",
    "Function TAGame.FreeplayCommands_TA.BallOnCar",
    "Function TAGame.FreeplayCommands_TA.RedirectPass",
    "Function TAGame.FreeplayCommands_TA.PopBallUp",
    "Function TAGame.FreeplayCommands_TA.DefendShot",
};

Vector toGame(training::Position point)
{
    return {point.x, point.y, point.z};
}

training::Position fromGame(Vector point)
{
    return {point.X, point.Y, point.Z};
}

struct GoalFace {
    float x, y;
    bool blue;
};

struct GoalLayout {
    GoalFace target, opposite;
};

std::optional<GoalLayout> targetGoal(ServerWrapper& server, float sign)
{
    auto goals = server.GetGoals();
    if (goals.Count() != 2) {
        return std::nullopt;
    }
    std::optional<GoalFace> target;
    std::optional<GoalFace> opposite;
    for (int i = 0; i < goals.Count(); ++i) {
        auto goal = goals.Get(i);
        if (!goal) {
            return std::nullopt;
        }
        const auto front = goal.GetWorldFrontCenter();
        if (!(std::abs(front.X) <= 100 && std::abs(std::abs(front.Y) - training::blockerY) <= 200)) {
            return std::nullopt;
        }
        (front.Y * sign > 0 ? target : opposite) = GoalFace{front.X, front.Y, goal.GetTeamNum() == 0};
    }
    if (!target || !opposite) return std::nullopt;
    return GoalLayout{*target, *opposite};
}

} // namespace

void AscendTraining::onLoad()
{
    menuInputOffline_ = !InOnlineMatch();
    training::MenuInputHook::start();
    ascend::launcher::lookForUpdate();
    std::ifstream nativeVolume(gameWrapper->GetDataFolder() / "BetterTrainingMenuVolume.txt");
    int volume;
    if (nativeVolume >> volume) menuVolumeDefault_ = std::clamp(volume, 0, 100);
    settings_.menuVolume = menuVolumeDefault_;
    LoadSettings();
    ShareMenuLook();
    LoadLabProgress();
    LoadBenchmarks();
    LoadAreas();
    hudPalette_ = training::menuPalette(training::defaultAppearance, settings_.accent, settings_.customAccent,
        settings_.christmasTheme);
    training::followMenuColor(settings_.accent, settings_.customAccent, settings_.christmasTheme,
        settings_.blockerColor, settings_.customBlockerColor);
    blockerColor_ = settings_.blockerColor;
    customBlockerColor_ = settings_.customBlockerColor;
    hudCorner_ = settings_.hudCorner;
    LoadHeatmap();
    heatmapSnapshot_ = std::make_shared<const std::vector<training::GoalHitPoint>>(heatmapHits_);
    LoadSessionHistory();
    bestsSnapshot_ = std::make_shared<const std::vector<training::SessionBests>>(sessionBests_);
    LoadStats();
    LoadActivity();
    std::ifstream trainingTime(settingsPath_.parent_path() / "Ascend-training-time.txt");
    for (auto& seconds : trainingSeconds_) {
        double value = 0.;
        if (!(trainingTime >> value) || !std::isfinite(value) || value < 0.) break;
        seconds = value;
    }
    // Legacy files end after their lifetime totals. Never assign those hours to today.
    std::string marker;
    if (trainingTime >> marker && marker == "days-v1") {
        const auto today = std::time(nullptr) / 86400;
        long long day;
        decltype(trainingSeconds_) row{};
        for (int i = 0; i < 14 && trainingTime >> day; ++i) {
            if (!std::ranges::all_of(row, [&](double& value) {
                return (trainingTime >> value) && std::isfinite(value) && value >= 0. && value <= 86400.;
            })) break;
            if (day > today - 14 && day <= today) trainingDays_[day] = row;
        }
    }
    const auto streakPath = settingsPath_.parent_path() / "Ascend-training-streak.txt";
    if (std::ifstream streakFile(streakPath); streakFile && !training::readTrainingStreak(streakFile, trainingStreak_)) {
        // The next save replaces this file, so keep what this version couldn't read.
        std::error_code error;
        std::filesystem::copy_file(streakPath, settingsPath_.parent_path() / "Ascend-training-streak.unreadable.txt",
            std::filesystem::copy_options::overwrite_existing, error);
    }
    LoadDailyState();
    LoadRingsRecords();
    LoadFreestyleRecords();
    if (std::ifstream file(settingsPath_.parent_path() / "AscendAim-records.txt"); file)
        progress_.aimRecords = std::make_shared<training::aim::Records>(training::aim::readRecords(file));
    LoadChase();
    PollRankTier();
    const auto soundStatus = training::prepareMenuSound(gameWrapper->GetDataFolder());
    if (soundStatus.native)
        cvarManager->log("Ascend loaded native Rocket League menu cues.");
    if (soundStatus.records)
        cvarManager->log("Ascend loaded both record celebration cues.");
    hudAtlas_ = std::make_unique<ImageWrapper>(gameWrapper->GetDataFolder() /
        (training::board::enabled ? "AscendBoardHUD.png" : "PowerShotsHUD.png"), true);
    menuFontDir_ = gameWrapper->GetDataFolder();
    scoreFont_ = std::make_unique<ImageWrapper>(gameWrapper->GetDataFolder() / training::score::atlas::filename, true);
    hudPlates_ = std::make_unique<ImageWrapper>(gameWrapper->GetDataFolder() / "BetterTrainingHudPlates.png", true);
    trailAtlas_ = std::make_unique<ImageWrapper>(gameWrapper->GetDataFolder() / "PowerShotsTrail.png", true);
    panelTile_ = std::make_unique<ImageWrapper>(gameWrapper->GetDataFolder() / "PowerShotsPanel.png", true);
    const auto strikerPath = gameWrapper->GetDataFolder() / "PowerShotsStriker.png";
    std::error_code iconError;
    if (std::filesystem::is_regular_file(strikerPath, iconError)) {
        strikerIcon_ = std::make_unique<ImageWrapper>(strikerPath, true, false);
    } else {
        cvarManager->log("Striker icon file is missing. Rerun the Ascend installer.");
    }
    const auto loadMenuIcon = [&](const char* name, bool canvas = false) -> std::unique_ptr<ImageWrapper> {
        const auto path = gameWrapper->GetDataFolder() / name;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) return {};
        return std::make_unique<ImageWrapper>(path, canvas, false);
    };
    doubleIcon_ = loadMenuIcon("DoubleTaps.png", true);
    aerialIcon_ = loadMenuIcon("AerialShots.png", true);
    freestyleIcon_ = loadMenuIcon("Freestyle.png");
    workshopIcon_ = loadMenuIcon("Workshop.png");
    hudWorkshopIcon_ = loadMenuIcon("Workshop.png", true);
    groundGameIcon_ = loadMenuIcon("GroundGame.png", true);
    offenceIcon_ = loadMenuIcon("BetterTrainingOffence.png", true);
    freeplayIcon_ = loadMenuIcon("Freeplay.png", true);
    warmupIcon_ = loadMenuIcon("BetterTrainingWarmup.png");
    trainingIcon_ = loadMenuIcon("AscendAccent.png", true);
    hudBrandIcon_ = loadMenuIcon("AscendHud.png", true);
    hudWordmark_ = loadMenuIcon("AscendWordmarkHud.png", true);
    hudOffenceIcon_ = loadMenuIcon("BetterTrainingOffenceHud.png", true);
    hudStrikerIcon_ = loadMenuIcon("StrikerHud.png", true);
    hudDoubleIcon_ = loadMenuIcon("DoubleTapsHud.png", true);
    hudAerialIcon_ = loadMenuIcon("AerialShotsHud.png", true);
    hudGroundIcon_ = loadMenuIcon("GroundGameHud.png", true);
    hudFreeplayIcon_ = loadMenuIcon("FreeplayHud.png", true);
    if (!hudFreeplayIcon_) hudFreeplayIcon_ = loadMenuIcon("Freeplay.png", true);
    hudWarmupIcon_ = loadMenuIcon("WarmupHud.png", true);
    if (!hudWarmupIcon_) hudWarmupIcon_ = loadMenuIcon("BetterTrainingWarmup.png", true);
    customTrainingIcon_ = loadMenuIcon("BetterTrainingCustomTraining.png");
    settingsIcon_ = loadMenuIcon("BetterTrainingSettings.png");
    statsIcon_ = loadMenuIcon("BetterTrainingStats.png");
    clockIcon_ = loadMenuIcon("AscendClock.png");
    historyIcon_ = loadMenuIcon("AscendHistory.png");
    infoIcon_ = loadMenuIcon("AscendInfo.png");
    glowDot_ = loadMenuIcon("AscendGlow.png", true);
    labIcon_ = loadMenuIcon("BetterTrainingLab.png");
    hudLabIcon_ = loadMenuIcon("BetterTrainingLab.png", true);
    ringsIcon_ = loadMenuIcon("Rings.png");
    hudRingsIcon_ = loadMenuIcon("Rings.png", true);
    constexpr std::array faces{"Sensei/SenseiNeutral.png", "Sensei/SenseiTalk.png", "Sensei/SenseiHappy.png", "Sensei/SenseiFix.png"};
    for (std::size_t i = 0; i < faces.size(); ++i) senseiFaces_[i] = loadMenuIcon(faces[i], true);
    labStick_[0] = loadMenuIcon("MechanicsLabStick/Well.png", true);
    labStick_[1] = loadMenuIcon("MechanicsLabStick/Cap.png", true);
    promptControllerIcon_ = loadMenuIcon("AscendController.png");
    promptKeyboardIcon_ = loadMenuIcon("AscendKeyboard.png");
    senseiVoice_.load(gameWrapper->GetDataFolder() / "Sensei" / "SenseiVoice.pak", settingsPath_.parent_path());
    benchmarkIcon_ = loadMenuIcon("BetterTrainingBenchmark.png");
    hudBenchmarkIcon_ = loadMenuIcon("BetterTrainingBenchmark.png", true);
    keyboardIcon_ = loadMenuIcon("BetterTrainingKeyboard.png");
    mouseIcon_ = loadMenuIcon("BetterTrainingMouse.png");
    trophyIcon_ = loadMenuIcon("BetterTrainingTrophy.png", true);
    fireEmojiIcon_ = loadMenuIcon("BetterTrainingFireEmoji.png", true);
    iceEmojiIcon_ = loadMenuIcon("BetterTrainingIceEmoji.png");
    constexpr std::array stickFiles{"BetterTrainingLeftStick.png", "BetterTrainingRightStick.png"};
    for (std::size_t i = 0; i < stickFiles.size(); ++i) stickIcons_[i] = loadMenuIcon(stickFiles[i], true);
    constexpr std::array playStationFiles{
        "", "playstation4_button_share.png", "playstation4_button_options.png",
        "playstation_button_l3.png", "playstation_button_r3.png",
        "dpad_up.png", "dpad_down.png", "dpad_left.png", "dpad_right.png",
        "playstation_trigger_l1.png", "playstation_trigger_r1.png",
        "playstation_button_color_cross.png", "playstation_button_color_circle.png",
        "playstation_button_color_square.png", "playstation_button_color_triangle.png",
        "playstation_trigger_l2.png", "playstation_trigger_r2.png"
    };
    for (std::size_t i = 1; i < playStationFiles.size(); ++i) {
        const auto path = gameWrapper->GetDataFolder() / (i >= 5 && i <= 8 ? "ControllerDpad" : "KenneyPlayStation") / playStationFiles[i];
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error))
            playStationIcons_[i] = std::make_unique<ImageWrapper>(path, true, false);
    }
    constexpr std::array rankFiles{"Bronze3.png", "Platinum3.png", "Diamond3.png", "Champion3.png",
        "Grandchampion3.png", "Gold3.png", "SupersonicLegend.png"};
    for (std::size_t i = 0; i < rankFiles.size(); ++i)
        rankIcons_[i] = loadMenuIcon((std::string{"BetterTrainingRanks/"} + rankFiles[i]).c_str());
    for (std::size_t i = 0; i < tierIcons_.size(); ++i)
        tierIcons_[i] = loadMenuIcon(("BetterTrainingRanks/" + training::rankTierFile(static_cast<int>(i) + 1)).c_str());

    // Upgraded versions may have installed their own BakkesMod toggle bind.
    // The menu now handles both opening and closing on one key edge.
    bool removedLegacyBind = false;
    for (int i = 0; i < training::legacyMenuKeyCount; ++i) {
        const auto key = training::menuKeys[i];
        if (cvarManager->getBindStringForKey(key) == "togglemenu rl_power_shots") {
            cvarManager->removeBind(key);
            removedLegacyBind = true;
        }
    }
    if (removedLegacyBind) cvarManager->executeCommand("writeconfig", false);
    std::ifstream packs(gameWrapper->GetDataFolder() / "AscendTraining-packs-066.txt");
    catalog_ = training::loadPackCatalog(packs);
    std::ifstream doubles(gameWrapper->GetDataFolder() / "DoubleTapShots.txt");
    doubleTapCatalog_ = training::loadPackCatalog(doubles, false, true);
    std::ifstream aerials(gameWrapper->GetDataFolder() / "AerialShots.txt");
    aerialCatalog_ = training::loadPackCatalog(aerials, false, true);
    if (!aerialCatalog_) {
        aerials.clear();
        aerials.seekg(0);
        aerialCatalog_ = training::loadPackCatalog(aerials, true, true);
    }
    SetBenchmarkPools();
    const auto botFolder = gameWrapper->GetDataFolder() / "bots";
    auto botError = neuralModel_.load(botFolder / "immortal-v1.bin");
    if (botError != training::neural_bot::LoadError::None) {
        botError = neuralModel_.load(gameWrapper->GetDataFolder() / "BetterTrainingBots" / "immortal-v1.bin");
    }
    if (botError != training::neural_bot::LoadError::None) {
        botError = neuralModel_.load(gameWrapper->GetDataFolder() / "immortal-v1.bin");
    }
    cvarManager->log(std::string{"NeuralBot: "} + std::string(training::neural_bot::describe(botError)));
    if (training::developerFeaturesEnabled()) {
        const bool loaded = megabyteModel_.load(botFolder / "megabyte.bin");
        cvarManager->log(loaded ? "Megabyte: Weights loaded" : "Megabyte: Could not load data/bots/megabyte.bin");
        if (!teamBotModel_.load(botFolder / "kilobyte.bin")) cvarManager->log("Match bots: Could not load data/bots/kilobyte.bin");
    }
    constexpr std::array controllerNames{"", "XboxTypeS_Back", "XboxTypeS_Start",
        "XboxTypeS_LeftThumbStick", "XboxTypeS_RightThumbStick",
        "XboxTypeS_DPad_Up", "XboxTypeS_DPad_Down", "XboxTypeS_DPad_Left", "XboxTypeS_DPad_Right",
        "XboxTypeS_LeftShoulder", "XboxTypeS_RightShoulder", "XboxTypeS_A", "XboxTypeS_B", "XboxTypeS_X",
        "XboxTypeS_Y", "XboxTypeS_LeftTrigger", "XboxTypeS_RightTrigger"};
    static_assert(controllerNames.size() == training::controllerButtons.size());
    for (std::size_t i = 1; i < controllerNames.size(); ++i)
        engineControllerKeys_[i] = EngineKeyIndex(controllerNames[i]);
    WarmKeyIndices();
    StartControllerPolling();
    // Read the replay folders now, so the list is ready before the tab is opened.
    if ((training::developerFeaturesEnabled() || training::playtestBuild) && !settingsPath_.empty()) {
        replays_ = std::make_unique<ascend::replays::Service>(TagameFolder(), settingsPath_.parent_path());
        replays_->rescan();
    }
    if (!settingsPath_.empty()) StartWorkshopMaps();
    lastTick_ = std::chrono::steady_clock::now();
    gameWrapper->HookEventPost(tickEvent, [this](std::string) { Tick(); });
    gameWrapper->HookEventWithCaller<ActorWrapper>(cameraUpdateEvent, [this](ActorWrapper caller, void*, std::string) {
        UpdateRingsBall(caller.memory_address);
        UpdateLabSenseiCamera(caller.memory_address);
    });
    for (const auto event : menuCameraEvents) {
        gameWrapper->HookEventWithCallerPost<ActorWrapper>(event, [this, finalCameraUpdate = event == cameraUpdateEvent]
            (ActorWrapper caller, void*, std::string) {
            if (menuInputSuppressed_ && menuCameraAddress_ && caller.memory_address == menuCameraAddress_
                && !InOnlineMatch()) {
                if (auto camera = gameWrapper->GetCamera(); camera && camera.memory_address == menuCameraAddress_) {
                    camera.SetCurrentSwivel(menuSwivel_);
                    camera.SetPOV(menuCameraView_);
                }
            }
#ifdef ASCEND_LAB_STUDIO
            FilmCamera();
#endif
            // Swivel updates can occur before the camera resolves its final view.
            if (finalCameraUpdate && dx11Barrier_.hasActiveScene() && !menuOpen_ && !GamePaused()) {
                if (auto camera = gameWrapper->GetCamera(); camera && camera.memory_address == caller.memory_address) {
                    const auto pov = camera.GetPOV();
                    const Quat q = RotatorToQuat(pov.rotation);
                    const Vector f = RotateVectorWithQuat({1.f, 0.f, 0.f}, q);
                    const Vector r = RotateVectorWithQuat({0.f, 1.f, 0.f}, q);
                    const Vector u = RotateVectorWithQuat({0.f, 0.f, 1.f}, q);
                    std::array<training::GoalBarrierShapeView, 2> shapes{};
                    std::size_t count = 1;
                    if (freeplay_) {
                        count = shapes.size();
                        for (std::size_t i = 0; i < count; ++i) {
                            const auto& barrier = freeplay_->session.barrier(i);
                            shapes[i] = {barrier.opening, &barrier.keeper};
                        }
                    } else {
                        const auto* keeper = attemptSettings_.movingBarrier == training::MovingBarrierMode::realisticKeeper
                            ? &keeperPolygon_ : nullptr;
                        shapes[0] = {hole_, keeper};
                    }
                    dx11Barrier_.updateCamera({pov.location.X, pov.location.Y, pov.location.Z},
                                              {f.X, f.Y, f.Z}, {r.X, r.Y, r.Z}, {u.X, u.Y, u.Z},
                                              pov.FOV, std::span{shapes}.first(count));
                }
            }
        });
    }
    const auto escapeKey = gameWrapper->GetFNameIndexByString("Escape");
    const auto menuViewportInput = [this](void* params) -> ViewportPadInput* {
        if (!params || !(menuOpen_ || menuInputSuppressed_) || InOnlineMatch()) return nullptr;
        return static_cast<ViewportPadInput*>(params);
    };
    for (const auto event : {lobbyKeyEvent, lobbyAxisEvent}) {
        const bool axis = event == lobbyAxisEvent;
        gameWrapper->HookEventWithCaller<ActorWrapper>(event, [this, menuViewportInput, escapeKey, axis](ActorWrapper, void* params, std::string) {
            auto* input = menuViewportInput(params);
            if (!input) return;

            const bool escape = !axis && escapeKey > 0 && input->keyIndex == static_cast<std::uint32_t>(escapeKey);
            if (!axis && input->keyIndex > 0) {
                for (std::size_t i = 1; i < engineControllerKeys_.size(); ++i) {
                    if (engineControllerKeys_[i] != static_cast<int>(input->keyIndex)) continue;
                    menuViewportObserved_.fetch_or(1u << i);
                    if (input->keyEvent == 1) menuViewportButtons_.fetch_and(~(1u << i));
                    else menuViewportButtons_.fetch_or(1u << i);
                }
            }
            if (escape && input->keyEvent == 0 && menuOpen_ && bindingCapture_ == BindingCapture::none)
                menuPadEvents_.fetch_or(training::menuEscape);
            input->handled |= 1u;
            input->keyIndex = input->keyNumber = 0;
            if (axis) input->delta = 0.f;
            else input->pressureOrDeltaTime = 0.f;
        });
        gameWrapper->HookEventWithCallerPost<ActorWrapper>(event, [menuViewportInput](ActorWrapper, void* params, std::string) {
            auto* input = menuViewportInput(params);
            if (input && !input->keyIndex) input->handled |= 1u;
        });
    }
    gameWrapper->HookEventWithCaller<ActorWrapper>(shellSetPausedEvent, [this](ActorWrapper, void* params, std::string) {
        if (!params || pluginUnpausing_ || !(menuOpen_ || menuInputSuppressed_) || InOnlineMatch()) return;
        struct ShellSetPausedParams { std::uint32_t bPaused; };
        auto* p = static_cast<ShellSetPausedParams*>(params);
        if (!(p->bPaused & 1u)) {
            p->bPaused |= 1u;
            nextMenuPause_ = {};
        }
    });
    gameWrapper->HookEventWithCaller<ActorWrapper>(soccarSetPausedEvent, [this](ActorWrapper, void* params, std::string) {
        if (!params || pluginUnpausing_ || !(menuOpen_ || menuInputSuppressed_) || InOnlineMatch()) return;
        struct SoccarSetPausedParams { uintptr_t pauser; std::uint32_t bPaused; };
        auto* p = static_cast<SoccarSetPausedParams*>(params);
        if (!(p->bPaused & 1u)) {
            p->bPaused |= 1u;
            nextMenuPause_ = {};
        }
    });
    gameWrapper->HookEvent(removePauserEvent, [this](std::string) {
        if (!pluginUnpausing_ && (menuOpen_ || menuInputSuppressed_) && !InOnlineMatch()) {
            nextMenuPause_ = {};
        }
    });
    gameWrapper->HookEventWithCaller<CarWrapper>(vehicleInputEvent, [this](CarWrapper car, void* params, std::string) {
        if (!params || InOnlineMatch() || !car) return;
#ifdef ASCEND_LAB_STUDIO
        if (car.memory_address == gameWrapper->GetLocalCar().memory_address) {
            live::press(*static_cast<ControllerInput*>(params));
            TraceLiveTest(car, *static_cast<const ControllerInput*>(params));
        }
#endif
        if (mechanicsLab_.isRunning() && !menuInputSuppressed_) {
            StepLabPhysics(car, static_cast<ControllerInput*>(params));
            return;
        }
        if (freestyle_ && !menuInputSuppressed_ && car.memory_address == gameWrapper->GetLocalCar().memory_address)
            StepFreestyle(car, static_cast<ControllerInput*>(params));
        const bool local = (menuInputSuppressed_ || holdLocalInput_ || waitingForInput_ || heldBoost_.pending())
            && car.memory_address == gameWrapper->GetLocalCar().memory_address;
        if (local && (menuInputSuppressed_ || holdLocalInput_)) {
            *static_cast<ControllerInput*>(params) = {};
            heldBoost_.interrupted();
            return;
        }
        if (waitingForInput_ && local) {
            // Polling the car after physics can miss the press, and the car drove off a frozen ball.
            const auto& input = *static_cast<const ControllerInput*>(params);
            feedInputHookSeen_ = true;
            feedStart_.observePress(training::startsPlay({.throttle = input.Throttle, .steer = input.Steer,
                .pitch = input.Pitch, .yaw = input.Yaw, .roll = input.Roll,
                .jump = input.Jump != 0, .boost = input.HoldingBoost || input.ActivateBoost,
                .grounded = car.GetbOnGround() != 0}));
        }
        if (local && heldBoost_.pending()) {
            auto* input = static_cast<ControllerInput*>(params);
            auto controller = gameWrapper->GetPlayerController();
            auto boost = car.GetBoostComponent();
            if (boost && heldBoost_.update(input->HoldingBoost, controller && controller.GetbBoostPressed(),
                                           boost.GetbActive() != 0))
                input->ActivateBoost = input->HoldingBoost = 1;
        }
        if (!defense_ && !mechanicsLab_.isRunning() && !freeplay_ && !rings_ && !freestyle_ && !menuInputSuppressed_
            && progress_.playlist.phase() == training::Phase::shooting && !waitingForInput_
            && progress_.outcome == Outcome::running && car.memory_address == gameWrapper->GetLocalCar().memory_address
            && InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            if (ball && !ball.GetbReplayActor()) {
                const int frame = ball.GetPhysicsFrame();
                if (frame != lastBarrierPhysicsFrame_) {
                    lastBarrierPhysicsFrame_ = frame;
                    BlockBall(ball, fromGame(ball.GetLocation()), fromGame(ball.GetVelocity()), 1.f / 60.f);
                }
            }
        }
        if (defense_ && !menuInputSuppressed_ && car.memory_address == defense_->attacker) {
            StepDefensePhysics(car, static_cast<ControllerInput*>(params));
        }
        if (botMatch_ && botMatch_->server && !gameWrapper->IsInFreeplay() && !menuInputSuppressed_ && !progress_.summaryReady) {
            StepBotMatch(car, *static_cast<ControllerInput*>(params));
        }
    });
    gameWrapper->HookEventWithCaller<CarWrapper>(carHitBall, [this](CarWrapper car, void*, std::string) {
        if (mechanicsLab_.isRunning()) {
            if (car) LabBallTouch(car);
            return;
        }
        if (freestyle_) {
            if (car && car.memory_address == freestyle_->player) freestyle_->hit = true;
            return;
        }
        if (defense_) DefenseBallTouch(car);
        const bool defenseWindup = DefenseOwnsReset() && defense_->startedAt >= 0.f
            && defense_->phase == DefenseSession::Phase::windup;
        const bool shootingAttempt = !defense_ && progress_.playlist.phase() == training::Phase::shooting
            && progress_.outcome == Outcome::running;
        const bool dailyShot = dailyActive_ && (defense_ ? defense_->phase == DefenseSession::Phase::playing : shootingAttempt);
        if (!(defenseWindup || shootingAttempt || dailyShot) || !car
            || car.memory_address != gameWrapper->GetLocalCar().memory_address) return;
        if (defenseWindup) defense_->localTouch = true;
        if (shootingAttempt && InPractice()) {
            playerTouchedBall_ = true;
            if (benchmarkRun_.id) BenchmarkTouch(car);
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            if (backboardBarrierActive_ && !backboardBarrierInitialWallDistance_ && ball) {
                const float panelPlane = std::abs(goalPlane_) - training::backboardPanelInset;
                backboardBarrierInitialWallDistance_ = std::max(0.f, panelPlane - fieldSign_ * ball.GetLocation().Y);
            }
            const bool airborne = ball && !car.IsOnGround() && car.GetLocation().Z > 90.f
                && ball.GetLocation().Z > 140.f;
            if (airborne) {
                const float t = ball.GetPhysicsTime();
                if (t - attemptLastAirTouchTime_ >= 0.06f) {
                    ++attemptAirborneTouches_;
                    ++attemptCurAirStreak_;
                    attemptMaxAirStreak_ = std::max(attemptMaxAirStreak_, attemptCurAirStreak_);
                    attemptLastAirTouchTime_ = t;
                }
                if (attemptBackboard_ && attemptMadeBackboardRebound_) {
                    attemptDoubleTap_ = true;
                }
            } else if (car.IsOnGround()) {
                attemptCurAirStreak_ = 0;
            }
            if (ball && attemptResetAt_ >= 0.f && ball.GetPhysicsTime() > attemptResetAt_ + .10f) {
                ++attemptFlipResets_;
                attemptResetAt_ = -1.f;
            }
        }
        if (dailyShot && InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            dailyMechanics_.touch(ball && !car.IsOnGround() && car.GetLocation().Z > 100.f
                && ball.GetLocation().Z > 180.f);
            if (ball && dailyResetAt_ >= 0.f && ball.GetPhysicsTime() > dailyResetAt_ + .12f)
                dailyMechanics_.flipReset = true;
        }
    });
    gameWrapper->HookEventWithCaller<CarWrapper>(wheelHitBall, [this](CarWrapper car, void*, std::string) {
        if (defense_ || progress_.outcome != Outcome::running || !car || !InPractice()
            || car.memory_address != gameWrapper->GetLocalCar().memory_address) return;
        auto server = gameWrapper->GetGameEventAsServer();
        auto ball = server ? server.GetBall() : BallWrapper{0};
        if (!ball || ball.memory_address != ballAddress_) return;
        if (!car.IsOnGround() && car.GetLocation().Z > 150.f) {
            attemptWheelContactUntil_ = ball.GetPhysicsTime() + .12f;
        }
        if (dailyActive_ && dailyPlan_[dailySlotIndex_].kind == 5 && car.GetLocation().Z > 180.f)
            dailyWheelContactUntil_ = ball.GetPhysicsTime() + .10f;
    });
    gameWrapper->HookEventWithCaller<ServerWrapper>(goalEvent, [this](ServerWrapper caller, void*, std::string) {
        if (progress_.summaryReady) return;
        if (mechanicsLab_.active && caller && caller.memory_address == mechanicsLab_.server && InPractice()) {
            nativeGoalServer_ = caller.memory_address;
            if (auto ball = caller.GetBall(); ball && ball.GetLocation().Y > 0.f) LabGoal();
            return;
        }
        if (freestyle_ && caller && caller.memory_address == freestyle_->server && InPractice()) {
            nativeGoalServer_ = caller.memory_address;
            if (freestyle_->aim) { ResetAim(); return; }
            if (auto ball = caller.GetBall(); ball && ball.GetLocation().Y > 0.f) FreestyleGoal();
            return;
        }
        if (caller && freeplay_ && caller.memory_address == freeplay_->server
            && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()) {
            nativeGoalServer_ = caller.memory_address;
            auto ball = caller.GetBall();
            std::optional<training::Position> at;
            if (ball) at = fromGame(ball.GetLocation());
            if (freeplay_->session.recordGoal(freeplay_->finalFlight, at)) {
                const bool counted = freeplay_->session.goalCounted();
                if (counted) RecordActivity(training::activity::Kind::freeplay, training::activity::any, 0, 1, 0);
                if (ball) MarkFreeplayBarrier(ball.GetLocation().Y,
                    counted ? training::scoredBlockerIndex : training::blockedBlockerIndex);
            }
            return;
        }
        if (caller && InPractice()) nativeGoalServer_ = caller.memory_address;
        DefenseGoal();
        if (waitingForInput_ || progress_.playlist.phase() != training::Phase::shooting || !InPractice()) {
            return;
        }
        auto server = gameWrapper->GetGameEventAsServer();
        if (server && server.memory_address == serverAddress_) {
            auto ball = server.GetBall();
            OnGoal(ball);
        }
    });
    gameWrapper->HookEventWithCaller<BallWrapper>(ballExplodeEvent,
        [this](BallWrapper ball, void*, std::string) { OnGoal(ball); });
    gameWrapper->HookEventWithCallerPost<BallWrapper>(ballDoExplodeEvent,
        [this](BallWrapper ball, void*, std::string) {
            if (progress_.playlist.phase() == training::Phase::afterGoal && progress_.outcome == Outcome::goal
                && ball && ball.GetbReplayActor()) {
                replayGoalSeen_ = true;
            }
        });
    gameWrapper->HookEventWithCaller<ServerWrapper>(replayStartEvent, [this](ServerWrapper server, void*, std::string) {
        if (server && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()
            && (gameWrapper->IsInFreeplay() || (freeplay_ && server.memory_address == freeplay_->server)))
            nativeGoalServer_ = server.memory_address;
        if (mechanicsLab_.active && server && server.memory_address == mechanicsLab_.server
            && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()) {
            auto director = server.GetReplayDirector();
            if (auto goal = director ? director.GetScoredGoal() : GoalWrapper{0}; goal && goal.GetWorldFrontCenter().Y > 0.f)
                LabGoal();
            return;
        }
        if (freestyle_ && server && server.memory_address == freestyle_->server) {
            if (freestyle_->aim) { SkipGoalReplay(); return; }
            BeginFreestyleGoal();
            freestyle_->sequence.replayStarted();
            freestyle_->replayStarted = true;
            freestyle_->replayStartedAt = std::chrono::steady_clock::now();
            return;
        }
        if (freeplay_ && server && server.memory_address == freeplay_->server && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()) {
            auto director = server.GetReplayDirector();
            if (director && director.GetScoredGoal()
                && freeplay_->session.recordGoal(freeplay_->finalFlight, freeplay_->lastPosition)) {
                const bool counted = freeplay_->session.goalCounted();
                if (counted) RecordActivity(training::activity::Kind::freeplay, training::activity::any, 0, 1, 0);
                MarkFreeplayBarrier(freeplay_->lastPosition.y,
                    counted ? training::scoredBlockerIndex : training::blockedBlockerIndex);
            }
            freeplay_->interruptedRound = true;
            return;
        }
        if (defense_ && server && server.memory_address == defense_->server && !InOnlineMatch()) {
            if (!defense_->waitingOnGoal) {
                auto director = server.GetReplayDirector();
                auto goal = director ? director.GetScoredGoal() : GoalWrapper{0};
                if (goal) DefenseGoal(goal.GetWorldFrontCenter().Y > 0.f);
            }
            if (defense_ && defense_->waitingOnGoal) {
                defense_->nativeReplayActive = true;
                defense_->playlist.replayStarted();
            }
            return;
        }
        if (!server || server.memory_address != serverAddress_ || InOnlineMatch()) return;
        if (!progress_.playlist.replayRunning()) replayGoalSeen_ = false;
        // Some Free Play builds switch the game context before the goal
        // callbacks can inspect the live ball. Use the recorded scoring end.
        if (progress_.playlist.phase() == training::Phase::shooting && !waitingForInput_) {
            auto director = server.GetReplayDirector();
            auto goal = director ? director.GetScoredGoal() : GoalWrapper{0};
            const bool targetGoal = progress_.outcome == Outcome::running && goal && (goal.GetTeamNum() == 0) == blueGoal_;
            const bool knockedOff = !goalTarget_ || goalTarget_->down(); // Goal Target: it had to go over.
            const bool scored = targetGoal && knockedOff && BenchmarkGoal() && (!dailyActive_
                || dailyMechanics_.qualifies(progress_.dailyRace ? 0 : dailyPlan_[dailySlotIndex_].kind));
            if (progress_.playlist.beginGoalSequence(true, scored)) {
                if (progress_.outcome == Outcome::running) {
                    Finish(scored ? Outcome::goal : Outcome::missed,
                        scored ? "Goal." : !targetGoal ? "Shot missed the target."
                            : !knockedOff ? "Missed the target." : "Objective incomplete. Try this shot again.");
                }
            }
        }
        progress_.playlist.replayStarted();
    });
    const auto defenseReplayEvent = [this] {
        if (!defense_ || !defense_->waitingOnGoal || InOnlineMatch()) return false;
        const auto server = gameWrapper->GetGameEventAsServer();
        return !server || server.memory_address == defense_->server;
    };
    const auto finishReplay = [this](ServerWrapper server) {
        if (freestyle_ && (!server || server.memory_address == freestyle_->server)) {
            freestyle_->sequence.replayFinished();
            freestyle_->replayStarted = false;
        }
        if (defense_ && defense_->waitingOnGoal && server && server.memory_address == defense_->server) {
            defense_->nativeReplayActive = false;
            defense_->playlist.replayFinished();
        } else {
            progress_.playlist.replayFinished();
        }
    };
    gameWrapper->HookEventWithCallerPost<ServerWrapper>(replayFinishEvent,
        [finishReplay](ServerWrapper server, void*, std::string) { finishReplay(server); });
    gameWrapper->HookEventWithCallerPost<ActorWrapper>(directorFocusEvent,
        [this](ActorWrapper director, void*, std::string) { FocusDefenseReplay(director); });
    gameWrapper->HookEventWithCallerPost<ActorWrapper>(directorFinishEvent,
        [finishReplay](ActorWrapper actor, void*, std::string) {
            ReplayDirectorWrapper director{actor.memory_address};
            finishReplay(director ? director.GetSoccarGame() : ServerWrapper{0});
        });
    gameWrapper->HookEventWithCallerPost<ServerWrapper>(roundStartEvent, [this, defenseReplayEvent](ServerWrapper server, void*, std::string) {
        if (server && nativeGoalServer_ == server.memory_address) nativeGoalServer_ = 0;
        if (mechanicsLab_.active && !mechanicsLab_.loading && server && server.memory_address == mechanicsLab_.server && InPractice()) {
            server.DisableGoalReset();
            server.SetbPlayReplays(0);
            return;
        }
        if (freestyle_ && server && server.memory_address == freestyle_->server) {
            server.DisableGoalReset();
            server.SetbPlayReplays(0);
            freestyle_->sequence.roundStarted();
            freestyle_->replayStarted = freestyle_->skipping = false;
            freestyle_->placeNext = true;
            return;
        }
        if (freeplay_ && server && server.memory_address == freeplay_->server) {
            freeplay_->roundStarted = freeplay_->session.goalPending();
            return;
        }
        if (defenseReplayEvent()) defense_->playlist.roundStarted();
        else progress_.playlist.roundStarted();
    });
    gameWrapper->HookEventPost(nextShotEvent, [this](std::string) { RequestShot(training::ShotDirection::next); });
    gameWrapper->HookEventPost(previousShotEvent, [this](std::string) {
        const int padLeft = engineControllerKeys_[7];
        if (training::developerFeaturesEnabled()
            && ((shotControllerButtons_ & XINPUT_GAMEPAD_DPAD_LEFT) || (padLeft > 0 && gameWrapper->IsKeyPressed(padLeft))))
            return;
        RequestShot(training::ShotDirection::previous);
    });
    for (const auto event : resetEvents) {
        const bool nativeReset = event == resetEvents.front();
        gameWrapper->HookEvent(event, [this, nativeReset](std::string) {
            if (nativeReset) ++nativeResetDepth_;
            if (menuInputSuppressed_ || progress_.summaryReady || DefenseOwnsReset()) SaveBeforeFreePlayCommand();
            else if (rings_) KeepRingsCar();
        });
        gameWrapper->HookEventPost(event, [this, nativeReset](std::string) {
            if (nativeReset && nativeResetDepth_) --nativeResetDepth_;
            if (menuInputSuppressed_ || progress_.summaryReady || DefenseOwnsReset()) {
                RestoreAfterFreePlayCommand();
                if (DefenseOwnsReset() && !nativeResetDepth_ && CanNavigateDefense()) RetryDefense(true);
            }
            else if (freeplay_) {
                auto server = gameWrapper->GetGameEventAsServer();
                if (!nativeResetDepth_ && server && server.memory_address == freeplay_->server && InPractice()) {
                    if (freeplay_->session.goalPending()) freeplay_->interruptedRound = true;
                    else freeplay_->session.resetBarriers();
                    heldBoost_.reset();
                }
            } else if (!nativeResetDepth_) OnNativeRetry(nativeReset);
        });
    }
    for (const auto event : freePlayBallEvents) {
        gameWrapper->HookEvent(event, [this](std::string) { SaveBeforeFreePlayCommand(); });
        gameWrapper->HookEventPost(event, [this](std::string) {
            RestoreAfterFreePlayCommand();
            if (freeplay_) freeplay_->session.resetBallSample();
        });
    }
    gameWrapper->RegisterDrawable([this](CanvasWrapper canvas) { Draw(canvas); });
    dx11Barrier_.start();

    cvarManager->registerCvar("rlt_power_profile", "0", "Record Ascend CPU timings",
                             true, false, 0, false, 0, false)
        .addOnValueChanged([](std::string, CVarWrapper value) {
            training::perf::enabled.store(value.getBoolValue(), std::memory_order_relaxed);
        });
    cvarManager->registerNotifier("rlt_power_profile_reset", +[](std::vector<std::string>) {
        training::perf::reset();
    }, "Clear Ascend timing samples", PERMISSION_ALL);
    cvarManager->registerNotifier("rlt_power_profile_dump", [this](std::vector<std::string>) {
        const auto path = settingsPath_.parent_path() / "BetterTraining-profile.csv";
        std::ofstream out(path);
        training::perf::write(out);
        out.close();
        cvarManager->log(out ? "Saved BetterTraining-profile.csv." : "Unable to save BetterTraining-profile.csv.");
    }, "Export Ascend timing samples to the data folder", PERMISSION_ALL);
    cvarManager->registerNotifier("rlt_power_ignore_freeplay", +[](std::vector<std::string>) {},
        "Temporarily suppress a Free Play ball-control bind during Striker.", PERMISSION_OFFLINE);
    cvarManager->registerNotifier("rlt_power_start", [this](std::vector<std::string>) {
        if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        Queue(Action::start);
    }, "Start the current training playlist.", PERMISSION_OFFLINE);
    if (training::developerFeaturesEnabled())
        cvarManager->registerNotifier("rlt_power_match", [this](std::vector<std::string> words) {
            {
                std::lock_guard lock(uiMutex_);
                const auto number = [&](std::size_t i, int low, int high, int& value) {
                    if (words.size() > i) value = std::clamp(std::atoi(words[i].c_str()), low, high);
                };
                number(1, 1, 3, settings_.botMatchSize);
                number(2, 0, training::bot_match::topRank, settings_.botMatchRank);
                if (words.size() > 3 && training::bot_match::validMap(words[3])) settings_.botMatchArena = words[3];
            }
            if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
            Queue(Action::startBotMatch);
        }, "Start a bot match: team size 1-3, rank 0-7, map.", PERMISSION_ALL);
    cvarManager->registerNotifier("rlt_power_retry", [this](std::vector<std::string>) {
        // A summary has no shot to reset, and a late retry must not replace its Next or Play Again.
        std::lock_guard lock(uiMutex_);
        if (!progress_.summaryReady && !pending_) pending_ = Action::retry;
    }, "Retry the current training shot.", PERMISSION_OFFLINE);
    cvarManager->registerNotifier("rlt_power_next", [this](std::vector<std::string>) {
        RequestShot(training::ShotDirection::next);
    }, "Load the next Striker setup.", PERMISSION_OFFLINE);
    cvarManager->registerNotifier("rlt_power_prev", [this](std::vector<std::string>) {
        RequestShot(training::ShotDirection::previous);
    }, "Load the previous Striker setup.", PERMISSION_OFFLINE);
    cvarManager->log(std::string{"Ascend v"} + powerShotsVersion
                     + " loaded. Open with: togglemenu rl_power_shots");
}

void AscendTraining::onUnload()
{
    workshopMaps_.reset(); // Stops a download and its threads.
    replays_.reset(); // Finishes a waiting delete and stops its threads.
    controllerPoller_.stop();
    if (warmup_.active && (warmup_.awaitingSummary || warmup_.pendingCleanup)) FinalizeWarmupBlock(true);
    RecordUnfinishedRun();
    StopLab();
    senseiVoice_.close();
    labClip_.close();
    SilenceNativeGoalSpeed(false);
    training::MenuInputHook::stop();
    training::perf::enabled.store(false, std::memory_order_relaxed);
    cvarManager->removeCvar("rlt_power_profile");
    cvarManager->removeNotifier("rlt_power_profile_dump");
    cvarManager->removeNotifier("rlt_power_profile_reset");
    nextUnpause_ = {};
    UpdateMenuPause(false);
    training::stopMenuSound();
    gameWrapper->UnhookEventPost(tickEvent);
    gameWrapper->UnhookEvent(cameraUpdateEvent);
    for (const auto event : menuCameraEvents) gameWrapper->UnhookEventPost(event);
    for (const auto event : {lobbyKeyEvent, lobbyAxisEvent}) {
        gameWrapper->UnhookEvent(event);
        gameWrapper->UnhookEventPost(event);
    }
    gameWrapper->UnhookEvent(shellSetPausedEvent);
    gameWrapper->UnhookEvent(soccarSetPausedEvent);
    gameWrapper->UnhookEvent(removePauserEvent);
    gameWrapper->UnhookEvent(vehicleInputEvent);
    gameWrapper->UnhookEvent(carHitBall);
    gameWrapper->UnhookEvent(goalEvent);
    gameWrapper->UnhookEvent(ballExplodeEvent);
    gameWrapper->UnhookEventPost(ballDoExplodeEvent);
    gameWrapper->UnhookEvent(replayStartEvent);
    gameWrapper->UnhookEventPost(replayFinishEvent);
    gameWrapper->UnhookEventPost(directorFinishEvent);
    gameWrapper->UnhookEventPost(directorFocusEvent);
    gameWrapper->UnhookEventPost(roundStartEvent);
    gameWrapper->UnhookEventPost(nextShotEvent);
    gameWrapper->UnhookEventPost(previousShotEvent);
    for (const auto event : resetEvents) {
        gameWrapper->UnhookEvent(event);
        gameWrapper->UnhookEventPost(event);
    }
    for (const auto event : freePlayBallEvents) {
        gameWrapper->UnhookEvent(event);
        gameWrapper->UnhookEventPost(event);
    }
    RestoreMenuBinds();
    RestoreFreePlayBindings();
    StopDefense();
    StopFreeplay();
    StopRings();
    StopFreestyle();
    // Nobody can answer the save prompt now, so keep the run as a partial one.
    if (benchmarkRun_.id) {
        benchmarkQuit_ = BenchmarkQuit::save;
        Stop("Benchmark ended early.");
    }
    {
        std::lock_guard lock(benchmarkMutex_);
        if (benchmarkUnsaved_) {
            KeepBenchmarkRun(std::move(*benchmarkUnsaved_));
            benchmarkUnsaved_.reset();
        }
    }
    dx11Barrier_.stop();
    gameWrapper->UnregisterDrawables();
    {
        std::lock_guard lock(uiMutex_);
        SaveSettings(settings_);
    }
    SaveTrainingTime();
    saveWriter_.flushAndStop();
    ReportSaveFailures();
}

bool AscendTraining::InPractice() const
{
    return gameWrapper->IsInFreeplay() && !InOnlineMatch()
        && !gameWrapper->IsInReplay() && !gameWrapper->IsInCustomTraining();
}

bool AscendTraining::CanUseMenuFreePlay() const
{
    // Never online. Every offline training context may switch to Freeplay.
    if (InOnlineMatch()) return false;
    if (gameWrapper->IsInFreeplay() || gameWrapper->IsInCustomTraining()) return true;
    // A replay Ascend's own drills produce, or a saved one, which loading Free Play leaves.
    if (gameWrapper->IsInReplay()) return nativeGoalServer_ != 0 || savedReplay_;
    return !gameWrapper->IsInGame();
}

bool AscendTraining::CanDrawGameplay() const
{
    return !menuInputSuppressed_ && InPractice() && !GamePaused()
        && gameWrapper->IsCursorVisible() != 1;
}

void AscendTraining::Queue(Action action)
{
    std::lock_guard lock(uiMutex_);
    pending_ = action;
}

bool AscendTraining::hasTrialShots(int exercise, int tier) const
{
    return training::developerFeaturesEnabled() && !training::developerTrials(exercise, tier).empty();
}

int AscendTraining::ShootingStartBoost(const Settings& settings) const
{
    if (!settings.boostRealistic(settings.exerciseIndex())) return 100;
    // A test start keeps its own boost. One without a set amount gets the usual estimate.
    if (settings.trial) return attemptShot_.realisticBoost >= 0 ? attemptShot_.realisticBoost
        : training::realisticStartBoost(settings.exercise, attemptShot_, settings.tier);
    // Read from the original shot, so a start that moved a little never changes the boost you get.
    const auto& catalog = catalogFor(settings);
    const bool listed = !dailyActive_ && catalog && attemptSetup_.index < catalog->at(settings.tier).size();
    const auto& shot = listed ? catalog->at(settings.tier)[attemptSetup_.index] : attemptShot_;
    return training::realisticStartBoost(settings.exercise, shot, settings.tier, attemptSetup_.index);
}

const training::DeveloperTrialRow* AscendTraining::activeTrial() const
{
    return attemptSettings_.trial && attemptSetup_.index < trialShots_.size()
        ? trialShots_[attemptSetup_.index] : nullptr;
}

void AscendTraining::ReportLaunchFailure()
{
    launchWatch_ = {};
    cvarManager->log("Ascend: play did not start. " + std::string(progress_.message));
    if (!menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
}

void AscendTraining::WatchLaunch(std::chrono::steady_clock::time_point now)
{
    if (launchWatch_ == std::chrono::steady_clock::time_point{}) return;
    const auto phase = progress_.playlist.phase();
    if (InOnlineMatch() || phase == training::Phase::shooting || phase == training::Phase::afterGoal || defense_ || rings_
        || freeplay_ || freestyle_ || botMatch_ || (OnWorkshopMap() && !leavingWorkshop_) || warmup_.active || mechanicsLab_.isRunning()) {
        launchWatch_ = {};
        return;
    }
    // A start that has to load Free Play first is still on its way.
    if (launchSettings_ || launchDaily_ || launchFreeplay_ || launchRings_ || launchFreestyle_ || launchWorkshop_ || leavingWorkshop_ || launchWarmup_
        || startAfterGoal_ || benchmarkPending_ || now - launchWatch_ < std::chrono::seconds(3)) return;
    ReportLaunchFailure();
}

bool AscendTraining::StartPlaylist(const Settings& settings, bool cycle)
{
    if (settings.trial && !hasTrialShots(settings.exerciseIndex(), settings.tier)) return false;
    if (!cycle) RecordUnfinishedRun();
    if (!settings.benchmark && !settings.trial && !catalogFor(settings)) return false;
    auto previousOrder = std::move(shotOrder_);
    const std::uint32_t seed = settings.trial ? 0u : dailyActive_ && !cycle
        ? training::dailyChallengeSeed(dailyUtcKey_, dailyBracket_)
        : std::random_device{}();
    std::mt19937 rng{seed};
    auto previousTrialShots = std::move(trialShots_);
    if (settings.trial)
        trialShots_ = training::developerTrials(settings.exerciseIndex(), settings.tier);
    const auto count = settings.benchmark ? benchmarkShots_.size()
        : settings.trial ? trialShots_.size() : catalogFor(settings)->at(settings.tier).size();
    if (count == 0) {
        shotOrder_ = std::move(previousOrder);
        trialShots_ = std::move(previousTrialShots);
        return false;
    }
    shotOrder_ = settings.benchmark ? benchmarkOrder_
        : settings.trial ? training::developerTrialOrder(count)
        : cycle ? training::shuffleShots(count, rng, previousOrder, attemptSetup_.index)
                : training::shuffleShots(count, rng);
#ifdef ASCEND_LAB_STUDIO
    if (const int first = std::exchange(live::slot, -1); first > 0)
        std::ranges::rotate(shotOrder_, std::ranges::find(shotOrder_, static_cast<std::size_t>(first), &training::ShotSetup::index));
#endif
    if (settings.filteredAerial()) {
        const auto& tier = catalogFor(settings)->at(settings.tier);
        std::erase_if(shotOrder_, [&](const auto& setup) {
            return !training::matchesAerialSetups(tier.at(setup.index), settings.aerialSetups);
        });
        if (shotOrder_.empty()) {
            shotOrder_ = std::move(previousOrder);
            trialShots_ = std::move(previousTrialShots);
            progress_.message = "No shots match this setup filter at this difficulty.";
            return false;
        }
        if (cycle && shotOrder_.size() > 1 && shotOrder_.front().index == attemptSetup_.index)
            std::swap(shotOrder_[0], shotOrder_[1]);
    }
    if (!PlaceShot(0, settings)) {
        shotOrder_ = std::move(previousOrder);
        trialShots_ = std::move(previousTrialShots);
        return false;
    }
    StopFreeplay();
    StopRings();
    StopFreestyle();
    if (cycle) {
        pastCycles_.push_back({progress_.playlist, std::move(previousOrder), std::move(previousTrialShots),
                               std::move(visitedShots_), visitedCursor_});
    } else {
        pastCycles_.clear();
        futureCycles_.clear();
        hudShotResultUntil_ = {};
        playlistStarted_ = {};
        progress_.goals = progress_.streak = 0;
        progress_.streakRecords = {};
        progress_.finishTime = 0;
        progress_.noticeUntil = {};
        BeginSessionStats();
        timedSessionRemaining_ = static_cast<float>(training::clampTimedMinutes(settings.timedMinutes) * 60);
        timedSessionStarted_ = false;
        timedFinalShotActive_ = false;
        timedWarnedEnd_ = false;
        progress_.timedRemaining = timedSessionRemaining_;
        progress_.timedFinalShotActive = false;
        timeAttackRemaining_ = training::timeAttackRules(settings.exercise, settings.tier).start;
        timeAttackElapsed_ = 0.0;
        lastClockTickSecond_ = -1;
        survivalHearts_ = training::survivalMaxHeartsForTier(attemptSettings_.tier);
        progress_.timeAttackRemaining = timeAttackRemaining_;
        progress_.hearts = survivalHearts_;
    }
    progress_.playlist.start(shotOrder_.size());
    visitedShots_ = {0};
    visitedCursor_ = 0;
    progress_.applied = settings;
    if (!defense_ && !settings.aerial() && !aerialNextBindings_.empty()) RestoreFreePlayBindings();
    RefreshShotBindings();
    if (menuOpen_) {
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
    return true;
}

void AscendTraining::UpdateOpening(const Settings& settings)
{
    const bool groundAccess = training::needsGroundOpening(attemptShot_, settings.tier, fieldSign_)
        || (settings.exercise == training::Exercise::striker && training::longShot(attemptShot_));
    goalTarget_.reset();
    if (training::targetUp(settings.difficulty, settings.movingBarrier)) {
        // It stands against the frame, the goal itself open. Double Taps and Aerial Shots keep it up high.
        auto spot = training::goalTargetEdgeSpot(settings.difficulty, targetAlong_,
            !settings.benchmark && settings.exercise != training::Exercise::striker);
        if (attemptSetup_.mirrored) spot.x = -spot.x;
        goalTarget_.emplace(spot, goalCenterX_, fieldSign_ * std::abs(goalPlane_));
        hole_ = training::targetOpening(training::Difficulty::fullGoal, attemptSetup_.index, groundAccess, settings.tier);
        keeperPolygon_.clear();
        return;
    }
    if (settings.difficulty != training::Difficulty::fullGoal
        && settings.movingBarrier == training::MovingBarrierMode::realisticKeeper) {
        hole_ = training::targetOpening(training::Difficulty::fullGoal, attemptSetup_.index, groundAccess, settings.tier);
        training::updateKeeperBlockerPolygon(keeperPolygon_, settings.difficulty, keeperMotion_);
        return;
    }
    keeperPolygon_.clear();
    if (settings.difficulty != training::Difficulty::fullGoal
        && settings.movingBarrier == training::MovingBarrierMode::movingOpening) {
        hole_ = training::movingTargetOpening(settings.difficulty, attemptSetup_.index, groundAccess, settings.tier,
                                              attemptSetup_.blockerVariation, movingBarrierTime_);
    } else {
        hole_ = training::targetOpening(settings.difficulty, attemptSetup_.index, groundAccess, settings.tier,
                                        attemptSetup_.blockerVariation);
    }
    if (attemptSetup_.mirrored) hole_ = training::mirrorOpening(hole_);
}

void AscendTraining::ShrinkBall(BallWrapper& ball)
{
    if (ball.GetReplicatedBallScale() == .01f) return;
    if (shrunkBall_ != ball.memory_address) {
        shrunkBall_ = ball.memory_address;
        shrunkBallRadius_ = ball.GetRadius();
        shrunkBallMap_ = gameWrapper->GetCurrentMap();
    }
    ball.SetBallScale(.01f);
}

float AscendTraining::BallRadius(BallWrapper& ball)
{
    // Once a ball has been shrunken, the game reports its size wrong even back at full size (up to 133 for a ball that
    // rolls and rests as before), and shots, defense and Ground Game then refused it as a special ball.
    if (ball.memory_address == shrunkBall_ && gameWrapper->GetCurrentMap() == shrunkBallMap_) return shrunkBallRadius_;
    return ball.GetRadius();
}

void AscendTraining::RestoreBallCircle(BallWrapper ball)
{
    if (!ball) return;
    if (const float scale = ball.GetReplicatedBallScale(); scale > 0.f && scale < .99f) return; // Still shrunken.
    auto effects = ball.GetFXActor();
    if (!effects || training::ball_marker::restore(*gameWrapper, effects.memory_address) || ballCircleLogged_) return;
    ballCircleLogged_ = true; // The game's parts have changed. Once in the log is enough to trace it.
    cvarManager->log("Ascend could not find the ball's circle on the ground.");
}

bool AscendTraining::PlaceShot(std::size_t index, const Settings& settings)
{
    training::perf::Scope profile("PlaceShot");
    if (!InPractice()) {
        progress_.message = "Enter Standard Soccar Free Play.";
        return false;
    }

    auto server = gameWrapper->GetGameEventAsServer();
    auto car = gameWrapper->GetLocalCar();
    if (!server || !car || car.GetbReplayActor()) {
        progress_.message = "Wait for the Free Play field to finish loading.";
        return false;
    }

    auto ball = server.GetBall();
    const float sign = 1.0f;
    const auto face = targetGoal(server, sign);
    if (!ball || ball.GetbReplayActor() || !face) {
        progress_.message = "Open Free Play on a standard arena such as DFH Stadium.";
        return false;
    }
    if (training::shrunkBall(ball.GetReplicatedBallScale())) {
        ball.SetBallScale(1.f);
        ball.SetHidden2(0);
    }
    RestoreBallCircle(ball);
    // Never set the ball's gravity here. The game's own reset swaps in a new ball, and this runs before that ball is
    // ready: setting it then wrote over the physics of other cars and balls, which stranded the car at midfield and
    // crashed the game. Rings and Mechanics Lab give back the gravity of the one ball they took it from.
    const float reportedRadius = BallRadius(ball);
    const float radius = (reportedRadius == 0 || reportedRadius < 50.f) ? training::standardRadius : reportedRadius;
    if (!std::isfinite(radius) || radius < 80 || radius > 105) {
        progress_.message = "Use the standard Soccar ball for this drill.";
        return false;
    }

    const bool dailyReset = dailyActive_ && dailySlotIndex_ < dailyPlan_.size()
        && dailyPlan_[dailySlotIndex_].kind == 5;
    if (!dailyReset && !settings.benchmark && !settings.trial && !catalogFor(settings)) {
        progress_.message = "Shot files are missing or incomplete. Run Install.cmd again.";
        return false;
    }
    training::rollVariation(shotOrder_.at(index), varianceRng_);
    attemptSetup_ = shotOrder_.at(index);
    attemptAerialSetupName_ = nullptr;
    attemptShotHint_ = nullptr;
    hintShownAt_.reset();
    backboardBarrierActive_ = false;
    backboardBarrierStartSide_ = 1;
    if (!settings.trial && (settings.doubleTaps() || settings.aerial())
        && settings.movingBarrier == training::MovingBarrierMode::realisticKeeper
        && settings.difficulty != training::Difficulty::fullGoal) {
        const auto seed = static_cast<std::uint32_t>((index + 1) * 2654435761u
            ^ (attemptSetup_.index + 17) * 2246822519u
            ^ (attemptSetup_.mirrored ? 0x9e3779b9u : 0u));
        std::mt19937 backboardRng(seed);
        backboardBarrierActive_ = (backboardRng() & 1u) != 0;
        backboardBarrierStartSide_ = (backboardRng() & 1u) ? 1 : -1;
    }
    if (settings.benchmark) {
        attemptShot_ = benchmarkShots_.at(attemptSetup_.index);
        auto roll = attemptSetup_;
        roll.speedVariation *= training::ballSpeedShare;
        attemptShot_ = training::applyShotVariation(benchmarkBounds_.at(attemptSetup_.index), roll,
            std::move(attemptShot_), 100);
    } else if (dailyReset) {
        attemptShot_ = dailyResetShots.at(attemptSetup_.index);
    } else if (settings.trial) {
        attemptShot_ = trialShots_.at(attemptSetup_.index)->shot;
    } else {
        attemptShot_ = catalogFor(settings)->at(settings.tier).at(attemptSetup_.index);
        if (settings.filteredAerial())
            attemptAerialSetupName_ = training::selectedAerialSetupName(attemptShot_, settings.aerialSetups);
        attemptShot_.carSpeed = training::startCarSpeed(settings.exercise, attemptShot_, settings.tier);
        attemptShot_ = training::applyScreenedVariation(settings.exercise, settings.tier, attemptSetup_,
            std::move(attemptShot_), 100, training::playVarianceReach);
    }
    if (attemptSetup_.mirrored) attemptShot_ = training::mirrorShot(std::move(attemptShot_));
    (void)dailyReset;
    attemptShotHint_ = nullptr;
    const bool flatField = std::abs(attemptShot_.car.x) < 3850 && std::abs(attemptShot_.car.y) < 4900;
    const bool insideGoal = settings.aerial() && std::abs(attemptShot_.car.x) < 750
        && std::abs(attemptShot_.car.y) < 5600;
    // Custom Training stores clearance above the wheels even for floor starts.
    if (!settings.doubleTaps() && attemptShot_.car.z < 55 && !attemptShot_.pitch && !attemptShot_.roll
        && (flatField || insideGoal))
        attemptShot_.car.z = 17.f;
    const auto& shot = attemptShot_;
    const auto number = settings.authoredPack() ? attemptSetup_.index : index;
    cvarManager->log(std::string(settings.title()) + " shot " + std::to_string(number + 1) + " | "
                     + shot.packCode + " round " + std::to_string(shot.sourceRound)
                     + (attemptSetup_.mirrored ? " (mirrored)" : ""));
    fieldSign_ = sign;
    goalPlane_ = face->target.y;
    goalCenterX_ = face->target.x;
    blueGoal_ = face->target.blue;
    closedGoalPlane_ = face->opposite.y;
    closedGoalCenterX_ = face->opposite.x;
    // A far setup gives the player longer to read the opening, so it moves slower.
    const auto ballStart = training::orient(shot.ball, sign);
    barrierPace_ = training::barrierPaceForDistance(std::hypot(ballStart.x - goalCenterX_, goalPlane_ - ballStart.y));
    car.Stop();
    car.SetLocation(toGame(training::orient(shot.car, sign)));
    car.SetCarRotation(Rotator{shot.pitch, shot.yaw + (sign < 0 ? 32768 : 0), shot.roll});
    car.SetAngularVelocity(Vector{}, false);
    car.SetVelocity(Vector{});
    car.SetbJumped(0);
    car.SetbDoubleJumped(0);

    movingBarrierTime_ = 0.f;
    // A benchmark attempt meets the same keeper every run, so scores stay comparable.
    std::mt19937 trialKeeperRng{settings.benchmark ? static_cast<std::uint32_t>(index + 1) : 0u};
    keeperMotion_ = training::startKeeper(settings.difficulty, settings.trial || settings.benchmark ? trialKeeperRng : keeperRng_);
    backboardBarrierInitialWallDistance_.reset();
    backboardBarrierTravelSeconds_ = 0.f;
    attemptFloorBounce_ = false;
    attemptStartBoost_ = ShootingStartBoost(settings);
    ApplyBoostPolicy(car, settings.exerciseIndex(), attemptStartBoost_, true);
    heldBoost_.reset();

    ball.Stop();
    ball.SetLocation(toGame(training::orient(shot.ball, sign)));
    ball.SetRotation(Rotator{});
    ball.SetAngularVelocity(Vector{}, false);
    ball.SetVelocity(Vector{});

    if (progress_.outcome == Outcome::running) {
        progress_.streak = 0;
        progress_.streakRecords = {};
        firstTryAvailable_ = false;
    }
    // Only a new session opens the HUD. Daily restarts the playlist after each goal.
    if ((server.memory_address != serverAddress_ || progress_.playlist.phase() == training::Phase::idle)
        && (!dailyActive_ || dailySlotIndex_ == 0))
        trainingHudOpened_ = std::chrono::steady_clock::now();
    attemptSettings_ = settings;
    attemptGoalSpeedKph_ = 0.f;
    // A Goal Target's place is drawn afresh each time, except that the Benchmark's is the same for everyone.
    targetAlong_ = settings.benchmark ? std::fmod(static_cast<float>(index + 1) * .618034f, 1.f)
                                      : std::uniform_real_distribution<float>(0.f, 1.f)(varianceRng_);
    UpdateOpening(settings);
    barrierDrawStatus_ = {};
    retryPending_ = false;
    navigation_.reset();
    waitingForInput_ = true;
    ResetAttemptTracking();
    if (settings.benchmark) {
        benchmarkRun_.tracker.reset();
        benchmarkRun_.touched = false;
        benchmarkRun_.goalWatched = 0.f;
        benchmarkRun_.goalReady = false;
    }
    lastBarrierPhysicsFrame_ = -1;
    feedStart_ = {};
    feedCheck_ = "placed";
    feedPlacedAt_ = std::chrono::steady_clock::now();
    nextFeedCheck_ = feedPlacedAt_ + std::chrono::milliseconds(200);
    feedInputHookSeen_ = false;
    stuckFeedLogged_ = false;
    nearestGoalDistance_ = std::numeric_limits<float>::max();
    nextReplaySkip_ = {};
    triedReadyUp_ = false;
    replayGoalSeen_ = false;
    progress_.outcome = Outcome::ready;
    shotClock_ = {};
    airborne_ = false;
    doubleTapTouchedAtLastSample_ = false;
    priorVerticalSpeed_ = attemptShot_.velocity.z;
    progress_.message = "";
    previousBall_ = training::orient(shot.ball, sign);
    serverAddress_ = server.memory_address;
    ballAddress_ = ball.memory_address;
    ballRadius_ = radius;
    heatmapShotRecorded_ = false;
    return true;
}

#include "plugin/ShotFlow.inl"

#include "plugin/Records.inl"

#include "plugin/Sessions.inl"

#include "plugin/MenuProgress.inl"

#include "plugin/SharedApp.inl"

void AscendTraining::Tick()
{
    training::perf::Scope profile("Tick");
    WatchForSavedReplay();
    AimReplayCamera();
    menuInputOffline_ = !InOnlineMatch();
    RefreshMenuInputHook();
    const auto now = std::chrono::steady_clock::now();
    const float delta = std::min(std::chrono::duration<float>(now - lastTick_).count(), 0.25f);
    lastTick_ = now;
    if (!freeplayArenas_ && now >= nextArenaRead_) {
        nextArenaRead_ = now + std::chrono::seconds(2);
        ReadFreeplayArenas();
    }
    std::optional<Action> request;
    bool dismissSummary = false;
    std::optional<PendingFlag> flagRequest;
    Settings settings;
    {
        std::lock_guard lock(uiMutex_);
        if (!menuInputSuppressed_) {
            request = std::exchange(pending_, std::nullopt);
        }
        if (!pending_) dismissSummary = dismissSummaryRequested_.exchange(false);
        flagRequest = std::exchange(pendingFlag_, std::nullopt);
        settings = settings_;
    }
    if (dismissSummary) {
        progress_.summaryReady = false;
        if (request != Action::advanceWarmup && request != Action::startWarmup && request != Action::extendWarmup
            && (warmup_.awaitingSummary || warmup_.pendingCleanup)) {
            FinalizeWarmupBlock(true);
        }
    }
#ifdef ASCEND_LAB_STUDIO
    TickLiveTest();
#endif
    holdLocalInput_ = false; // ReleaseFeed sets it again while a setup can't start.
    if (waitingForInput_) {
        TraceStalledFeed(now);
        feedCheck_ = "playlist tick bypassed";
    }
    // The menu's renderer can't ask the game, so the game's own cursor is passed on from here.
    gameCursorShown_ = gameWrapper->IsCursorVisible() == 1;
    if (GamePaused() || menuOpen_ || menuInputSuppressed_ || gameCursorShown_)
        shotBindingsStale_ = true;
    // Rank only changes after an online match. Don't query it mid-drill.
    if (now >= nextMmrPoll_ && (!detectedRankTier_ || !InPractice())) {
        nextMmrPoll_ = now + std::chrono::seconds(5);
        PollRankTier();
    }
    if (!dailyActive_) dailyUtcKey_ = training::utcDateKey(std::time(nullptr));
    if (flagRequest) {
        FlagCurrentShot(flagRequest->tags, flagRequest->description);
    }
    ReportSaveFailures();
    SaveSettings(settings);
    TickSharedApp(settings, now);
    showBallSpeed_ = settings.showBallSpeed;
    if (settings.trial) {
        if (!hasTrialShots(settings.exerciseIndex(), settings.tier)) settings.trial = false;
        else {
            settings.mode = 0;
            settings.unlimitedBoost[settings.exerciseIndex()] = false;
            settings.realisticBoost[settings.exerciseIndex()] = true;
        }
    }
    hudPalette_ = training::menuPalette(training::defaultAppearance, settings.accent, settings.customAccent,
        settings.christmasTheme);
    hudCorner_ = settings.hudCorner;
    PollMenuBindings(settings);
    TickReplayReview(settings);
    const bool ascendTraining = !InOnlineMatch() && !gameWrapper->IsInCustomTraining()
        && (InPractice() || gameWrapper->IsInReplay())
        && (freeplay_ || defense_ || freestyle_ || progress_.playlist.phase() == training::Phase::shooting
            || progress_.playlist.phase() == training::Phase::afterGoal);
    SilenceNativeGoalSpeed(ascendTraining);
    const bool open = menuOpen_.load();
    UpdateMenuPause(open || menuInputSuppressed_);
    UpdateNativePauseMenu();
    // A run's length leaves out every pause, whichever menu it came from.
    if (clockSampledAt_ != std::chrono::steady_clock::time_point{} && (open || GamePaused())) {
        const auto idle = now - clockSampledAt_;
        sessionStartedAt_ += idle;
        if (!open && !menuInputSuppressed_ && playlistStarted_ != std::chrono::steady_clock::time_point{}) playlistStarted_ += idle;
    }
    clockSampledAt_ = now;
    if (open && !menuWasOpen_ && !progress_.summaryReady)
        training::playMenuSound(training::MenuSound::open, settings.menuVolume);
    if (open && !menuWasOpen_) progress_.launcherFound = ascend::launcher::inGameEnabled() && !ascend::launcher::location().empty();
    if (open && !menuWasOpen_) progress_.updateVersion = ascend::launcher::availableUpdate(powerShotsVersion);
    if (updateRequested_.exchange(false)) updateFailed_ = !ascend::launcher::update();
    // Unlike other requests this one can't wait for the menu to close: the game is about to.
    if (playOnlineRequested_.exchange(false)) playOnlineFailed_ = !ascend::launcher::playOnline();
    menuWasOpen_ = open;
    if (restoreDailyStreakRequested_.exchange(false) && !dailyActive_) { // Done from the Daily page, which stays open.
        dailyUtcKey_ = training::utcDateKey(std::time(nullptr));
        if (training::restoreDailyStreak(dailyStreak_, lastCompletedUtcDay_, lastDailyRestoreUtcDay_, dailyUtcKey_,
                                         training::previousUtcDateKey(dailyUtcKey_)))
            SaveDailyState();
    }
    blockerColor_ = settings.blockerColor;
    customBlockerColor_ = settings.customBlockerColor;
    training::followMenuColor(settings.accent, settings.customAccent, settings.christmasTheme,
        blockerColor_, customBlockerColor_);
    ringColor_ = settings.ringColor;
    if (rings_ && !RingsContextValid()) StopRings();
    if (freestyle_ && !FreestyleContextValid()) StopFreestyle();
    UpdateBotMatch();
    UpdateWorkshop(now);
    if (freeplay_ && !FreeplayContextValid()) {
        StopFreeplay();
        warmup_.active = false;
        dx11Barrier_.clear();
    }
    if (!gameWrapper->IsInFreeplay() && !gameWrapper->IsInReplay() && !gameWrapper->IsInGame()) nativeGoalServer_ = 0;
    UpdateTrainingTime(delta, !open && !menuInputSuppressed_ && !request);
    TickBenchmarkMenu();
    ServiceLabRequests();
    if (open || menuInputSuppressed_) {
        if (freeplay_) freeplay_->session.resetBallSample();
        if (!menuHoldStarted_) menuHoldStarted_ = now;
        if (request) {
            std::lock_guard lock(uiMutex_);
            if (!pending_) pending_ = request;
        }
        if (open) launchWatch_ = {}; // The player is already looking at the menu.
        PublishMenuProgress();
        return;
    }
    if (menuHoldStarted_) {
        if (playlistStarted_ != std::chrono::steady_clock::time_point{} && playlistStarted_ <= *menuHoldStarted_)
            playlistStarted_ += now - *menuHoldStarted_;
        menuHoldStarted_.reset();
    }
    if (dailyActive_ && InPractice() && !GamePaused() && !gameWrapper->IsInReplay()) {
        const bool shotInPlay = defense_ ? defense_->phase == DefenseSession::Phase::playing
            : progress_.playlist.phase() == training::Phase::shooting && progress_.outcome == Outcome::running;
        if (shotInPlay) dailyElapsed_ += delta;
    }

    WatchLaunch(now);
    UpdateAnnouncement(delta);
    if (request && mechanicsLab_.isRunning() && *request != Action::retry && *request != Action::resume)
        StopLab();
    TickLab(delta);
    HoldFreePlayBinds();
    if (mechanicsLab_.isRunning()) {
        if (request == Action::retry && !mechanicsLab_.loading) ResetLabCar();
        if (now >= nextBallCircle_ && InPractice()) {
            nextBallCircle_ = now + std::chrono::milliseconds(500);
            auto server = gameWrapper->GetGameEventAsServer();
            if (server) RestoreBallCircle(server.GetBall());
        }
        PublishMenuProgress();
        return;
    }
    if (UpdateLeavingWorkshop(request, now)) {
        PublishMenuProgress();
        return;
    }
    if (request && OnWorkshopMap()) {
        // Freeplay, Rings, Bot Matches and another map load their own arena anyway.
        const int first = [&] {
            for (const auto& block : training::inRunOrder(settings.warmupBlocks))
                if (training::modeOffered(block.target) && block.enabled && block.minutes > 0) return block.target;
            return -1;
        }();
        const bool ownArena = first == training::freeplay::warmupTarget || first == training::rings::warmupTarget
            || first == training::bot_match::warmupTarget || first == training::workshopWarmupTarget;
        if (*request == Action::benchmark || *request == Action::start || *request == Action::startDaily
            || *request == Action::startGroundGame || *request == Action::startMatchFlow || *request == Action::startDefense
            || *request == Action::reviewDefense || *request == Action::startAim || *request == Action::startFreestyle
            || (*request == Action::startWarmup && !ownArena)) {
            LeaveWorkshopFor(*request, now);
            PublishMenuProgress();
            return;
        }
    }
    if (request == Action::benchmark) {
        if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) return;
        StopDefense();
        Stop("Preparing The Benchmark...");
        warmup_.active = dailyActive_ = false;
        launchSettings_.reset();
        launchFreeplay_.reset();
        launchWarmup_.reset();
        launchDaily_.reset();
        {
            std::lock_guard lock(benchmarkMutex_);
            benchmarkRun_.plan = practicePlan_.value_or(benchmarkHistory_.plan);
            practicing_ = practicePlan_.has_value();
            practicePlan_.reset();
        }
        benchmarkRun_.order = benchmarkRun_.plan.order();
        if (benchmarkRun_.order.empty()) return;
        benchmarkRun_.parked.assign(benchmarkRun_.order.size(), std::nullopt);
        benchmarkRun_.finished.assign(benchmarkRun_.order.size(), false);
        benchmarkRun_.id = 1;
        benchmarkPending_ = true;
        launchDeadline_ = now + std::chrono::seconds(60);
        // Some Freeplay maps have no standard goals. Load the usual arena for those.
        auto current = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
        if (!current || current.GetGoals().Count() != 2) LoadFreePlay();
        request.reset();
    }
    const bool replayRings = request == Action::replayRings;
    if (replayRings) {
        settings.ringsArena = progress_.applied.ringsArena;
        settings.ringsOptions = progress_.applied.ringsOptions;
        request = Action::startRings;
    }
    if (request && (*request == Action::startFreeplayMode
        || *request == Action::start || *request == Action::startWarmup || *request == Action::startDaily
        || *request == Action::startGroundGame || *request == Action::startMatchFlow || *request == Action::startDefense || *request == Action::reviewDefense
        || *request == Action::startRings || *request == Action::startBotMatch
        || *request == Action::startAim || *request == Action::startFreestyle || *request == Action::startWorkshop)) {
        if (HoldForBenchmark(*request)) {
            PublishMenuProgress();
            return;
        }
        // Rings runs on the same Free Play game as the other modes, so it only ends when it is told to: left
        // running, it keeps the ball and the car and the new mode never gets a turn.
        if (*request != Action::startRings) StopRings();
        if (*request != Action::startFreestyle && *request != Action::startAim) StopFreestyle();
        launchRings_.reset();
        launchRingsWarmup_ = false;
        launchFreestyle_.reset();
        launchWorkshop_.reset();
        launchFreeplay_.reset();
        launchFreeplayWarmupMinutes_ = 0;
        warmupResetServer_ = 0;
        standardArenaFrom_ = 0;
        launchWarmup_.reset();
        launchDaily_.reset();
        launchSettings_.reset();
        announcement_.dismiss();
        if (*request != Action::reviewDefense) launchWatch_ = now;
        if (gameWrapper->IsInReplay() || progress_.playlist.phase() == training::Phase::afterGoal
            || (defense_ && defense_->waitingOnGoal) || (freeplay_ && freeplay_->session.goalPending())) {
            ForceSkipActiveReplay();
        }
    }
    if (request == Action::startWorkshop) {
        warmup_.active = false;
        LaunchWorkshop(settings.workshopMap, false);
        request.reset();
    }
    if (launchWorkshop_) {
        UpdateWorkshopLaunch(now);
        if (launchWorkshop_) {
            dx11Barrier_.clear();
            PublishMenuProgress();
            return;
        }
    }
    if (request == Action::startBotMatch) {
        RequestBotMatch(settings);
        PublishMenuProgress();
        return;
    }
    if (request == Action::benchmark || benchmarkPending_) {
        if (gameWrapper->IsInReplay() || progress_.playlist.phase() == training::Phase::afterGoal) {
            ForceSkipActiveReplay();
        }
    }
    if (benchmarkPending_) {
        if (now >= launchDeadline_ || InOnlineMatch() || gameWrapper->IsInCustomTraining())
            Stop("Benchmark launch interrupted.");
        else if (InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            if (server && server.GetBall() && gameWrapper->GetLocalCar() && server.GetGoals().Count() == 2 && ResumeFreePlay()) {
                benchmarkPending_ = false;
                StartBenchmarkMechanic(settings);
            }
        }
        PublishMenuProgress();
        return;
    }
    if (request == Action::startFreeplayMode && freeplay_ && !warmup_.active && FreeplayContextValid()
        && training::freeplay::resumesSession(
            {progress_.applied.freeplayOptions, progress_.applied.freeplayRandomFavorite},
            {settings.freeplayOptions, settings.freeplayRandomFavorite},
            settings.freeplayArena.empty() || _stricmp(gameWrapper->GetCurrentMap().c_str(), settings.freeplayArena.c_str()) == 0)) {
        auto server = gameWrapper->GetGameEventAsServer();
        const auto barrier = freeplay_->standardGoals ? settings.freeplayOptions.barrier : training::Difficulty::fullGoal;
        freeplay_->session.setBarrier(barrier, settings.freeplayOptions.movement);
        if (settings.freeplaySpeedPercent != progress_.applied.freeplaySpeedPercent) {
            const float speed = settings.freeplaySpeedPercent / 100.f;
            if (auto cvar = cvarManager->getCvar("sv_soccar_gamespeed"); cvar) {
                if (!freeplay_->nativeGameSpeedSetting) freeplay_->nativeGameSpeedSetting = cvar.getStringValue();
                cvar.setValue(speed);
            }
            if (server && server.memory_address == freeplay_->server) server.SetGameSpeed(speed);
        }
        progress_.applied = settings;
        progress_.message = "";
        request.reset();
    }
    if (request == Action::startFreeplayMode) {
        if (InPractice() || CanUseMenuFreePlay() || (gameWrapper->IsInReplay() && nativeGoalServer_ && !InOnlineMatch())) {
            launchFreeplay_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            progress_.message = "Preparing Freeplay...";
            freeplayMapLoadIssued_ = false;
            freeplayLaunchArena_.reset();
        } else progress_.message = "Start Freeplay from the main menu or offline Free Play.";
    }
    if (launchFreeplay_) {
        // Custom training is left by the map load below, so only an online game or a timeout ends the launch.
        if (InOnlineMatch() || now >= launchDeadline_) {
            launchFreeplay_.reset();
            if (std::exchange(launchFreeplayWarmupMinutes_, 0)) warmup_.active = false;
            warmupResetServer_ = 0;
            progress_.message = "Freeplay launch ended. Press Play to try again.";
        } else if (!gameWrapper->IsInReplay() || savedReplay_) {
            if (!freeplayLaunchArena_) {
                if (!launchFreeplay_->freeplayRandomFavorite) {
                    freeplayLaunchArena_ = launchFreeplay_->freeplayArena;
                    // With no map picked, Play stays where it is. A special map left over from Rings is not stayed
                    // on: Freeplay goes back to the game's own standard pick.
                    if (freeplayLaunchArena_->empty() && InPractice() && freeplayArenas_) {
                        const auto standard = [&](const std::string& id) {
                            return std::ranges::any_of(*freeplayArenas_, [&](const auto& arena) {
                                return arena.regular && _stricmp(arena.id.c_str(), id.c_str()) == 0;
                            });
                        };
                        if (!standard(gameWrapper->GetCurrentMap())) {
                            auto menu = gameWrapper->GetGfxTrainingData();
                            const auto own = menu ? menu.GetSelectedFreeplayMap() : std::string{};
                            freeplayLaunchArena_ = standard(own) ? own : std::string{"Stadium_P"};
                        }
                    }
                } else if (freeplayArenas_) {
                    std::vector<const FreeplayArena*> eligible;
                    for (const auto& arena : *freeplayArenas_) {
                        const bool favorite = std::ranges::find(launchFreeplay_->favoriteArenas, arena.id)
                            != launchFreeplay_->favoriteArenas.end();
                        if (favorite && launchFreeplay_->freeplayMaps.shows(arena.regular))
                            eligible.push_back(&arena);
                    }
                    if (eligible.empty()) {
                        launchFreeplay_.reset();
                        if (std::exchange(launchFreeplayWarmupMinutes_, 0)) warmup_.active = false;
                        warmupResetServer_ = 0;
                        progress_.message = "Star a map that matches your filter to use Random Favorite.";
                    } else {
                        std::mt19937 generator{std::random_device{}()};
                        freeplayLaunchArena_ = eligible[std::uniform_int_distribution<std::size_t>{0, eligible.size() - 1}(generator)]->id;
                    }
                }
            }
            if (!launchFreeplay_ || !freeplayLaunchArena_) {
                PublishMenuProgress();
                return;
            }
            const auto& arena = *freeplayLaunchArena_;
            const bool arenaReady = InPractice() && !OnWorkshopMap() && (arena.empty() || _stricmp(gameWrapper->GetCurrentMap().c_str(), arena.c_str()) == 0);
            if (!arenaReady && !freeplayMapLoadIssued_) {
                LoadFreePlay(arena);
                freeplayMapLoadIssued_ = true;
            }
            auto server = arenaReady ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            auto car = arenaReady ? gameWrapper->GetLocalCar() : CarWrapper{0};
            auto ball = server ? server.GetBall() : BallWrapper{0};
            if (ball && car && !ball.GetbReplayActor() && !car.GetbReplayActor()
                && server.GetbRoundActive() && ResumeFreePlay() && CanDrawGameplay()) {
                const auto& cfg = *launchFreeplay_;
                const int minutes = launchFreeplayWarmupMinutes_;
                if (StartFreeplay(cfg, minutes)) {
                    warmup_.active = minutes > 0;
                    dailyActive_ = false;
                    const auto currentMap = gameWrapper->GetCurrentMap();
                    if (!currentMap.empty()) {
                        std::lock_guard lock(uiMutex_);
                        settings_.lastFreeplayRandomFavorite = cfg.freeplayRandomFavorite;
                        auto& recent = settings_.recentArenas;
                        std::erase_if(recent, [&](const auto& id) { return _stricmp(id.c_str(), currentMap.c_str()) == 0; });
                        recent.insert(recent.begin(), currentMap);
                        if (recent.size() > 128) recent.resize(128);
                    }
                    launchFreeplay_.reset();
                    launchFreeplayWarmupMinutes_ = 0;
                    warmupResetServer_ = 0;
                }
            }
        }
        if (launchFreeplay_) {
            // Native travel and replay may take several ticks. Keep the old drill
            // from placing another shot or changing the field during the handoff.
            dx11Barrier_.clear();
            PublishMenuProgress();
            return;
        }
    }
    if (request == Action::startRings && !replayRings) {
        // Random Favorite picks its map now; a run already going on a random one just resumes.
        const bool resumesRandom = settings.ringsRandomFavorite && progress_.applied.ringsRandomFavorite && rings_
            && RingsContextValid() && !rings_->session.over() && settings.ringsOptions.mode == rings_->session.options().mode;
        if (resumesRandom) settings.ringsArena = rings_->map;
        else if (settings.ringsRandomFavorite && freeplayArenas_) {
            std::vector<const FreeplayArena*> eligible;
            for (const auto& arena : *freeplayArenas_)
                if (settings.ringsMaps.shows(arena.regular)
                    && std::ranges::find(settings.ringsFavoriteArenas, arena.id) != settings.ringsFavoriteArenas.end())
                    eligible.push_back(&arena);
            if (eligible.empty()) {
                progress_.message = "Star a map to use Random Favorite.";
                request.reset();
            } else {
                std::mt19937 generator{std::random_device{}()};
                settings.ringsArena = eligible[std::uniform_int_distribution<std::size_t>{0, eligible.size() - 1}(generator)]->id;
            }
        }
    }
    if (request == Action::startRings) {
        const bool sameMap = InPractice() && _stricmp(gameWrapper->GetCurrentMap().c_str(), settings.ringsArena.c_str()) == 0;
        if (rings_ && RingsContextValid() && sameMap && !rings_->session.over()
            && training::rings::sameRun(settings.ringsOptions, rings_->session.options())) {
            // The same mode and map: Play resumes the run, with any new Difficulty or Boost.
            AdjustRings(settings.ringsOptions);
            progress_.applied = settings;
            progress_.message = "";
        } else if (rings_ && RingsContextValid() && sameMap) {
            StopDefense();
            StopRings();
            StartRings(settings);
        } else if (InPractice() || CanUseMenuFreePlay() || (gameWrapper->IsInReplay() && nativeGoalServer_ && !InOnlineMatch())) {
            StopDefense(); // Or it runs on underneath, and the menu keeps opening on it.
            Stop("Preparing Rings...");
            launchRings_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            ringsMapLoadIssued_ = false;
            // Rocket League's own ring modes run on these maps too and leave their rings behind, so a game
            // Rings has not run in yet is loaded afresh.
            auto current = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            ringsReloadFrom_ = current && current.memory_address != ringsServer_ ? current.memory_address : 0;
        } else progress_.message = "Start Rings from the main menu or offline Free Play.";
        request.reset();
    }
    if (launchRings_) {
        const std::string arena = launchRings_->ringsArena;
        if (InOnlineMatch() || now >= launchDeadline_) {
            launchRings_.reset();
            progress_.message = "Rings launch ended. Press Play to try again.";
        } else if (!gameWrapper->IsInReplay() || savedReplay_) {
            auto loaded = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            // The old game is gone once there is a moment without one, or after long enough that the new one
            // must be up, even if it happens to sit at the same address.
            if (ringsMapLoadIssued_ && (!loaded || now >= launchDeadline_ - std::chrono::seconds(40))) ringsReloadFrom_ = 0;
            const bool arenaReady = loaded && gameWrapper->IsInFreeplay() && loaded.memory_address != ringsReloadFrom_
                && _stricmp(gameWrapper->GetCurrentMap().c_str(), arena.c_str()) == 0;
            if (!arenaReady && !ringsMapLoadIssued_) {
                LoadFreePlay(arena, true);
                ringsMapLoadIssued_ = true;
                ringsMapRetryAt_ = now + std::chrono::seconds(10);
            } else if (!arenaReady && now >= ringsMapRetryAt_) {
                // The game sometimes drops a map load and stays in the Free Play it was in.
                cvarManager->log("Ascend Rings: " + arena + " had not loaded, asking again.");
                LoadFreePlay(arena, true);
                ringsMapRetryAt_ = now + std::chrono::seconds(10);
            }
            auto server = arenaReady ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            auto car = arenaReady ? gameWrapper->GetLocalCar() : CarWrapper{0};
            if (server && car && !car.GetbReplayActor() && server.GetbRoundActive() && ResumeFreePlay() && CanDrawGameplay()) {
                const auto cfg = *launchRings_;
                const bool fromWarmup = std::exchange(launchRingsWarmup_, false);
                if (StartRings(cfg, fromWarmup)) {
                    if (!fromWarmup) warmup_.active = false;
                    dailyActive_ = false;
                    std::lock_guard lock(uiMutex_);
                    auto& recent = settings_.ringsRecentArenas;
                    std::erase_if(recent, [&](const auto& id) { return _stricmp(id.c_str(), arena.c_str()) == 0; });
                    recent.insert(recent.begin(), arena);
                    if (recent.size() > 32) recent.resize(32);
                    launchRings_.reset();
                }
            }
        }
        if (launchRings_) {
            dx11Barrier_.clear();
            PublishMenuProgress();
            return;
        }
    }
    if (request == Action::startFreestyle || request == Action::startAim) {
        LaunchFreestyleMode(settings, request == Action::startAim);
        request.reset();
    }
    if (launchFreestyle_) {
        UpdateFreestyleLaunch();
        if (launchFreestyle_) {
            dx11Barrier_.clear();
            PublishMenuProgress();
            return;
        }
    }
    if (freestyle_ && request == Action::retry) {
        RestartFreestyle();
        request.reset();
    }
    if (rings_ && request == Action::retry) {
        RestartRings();
        request.reset();
    }
    if (request == Action::newRingsCourse) {
        NewRingsCourse(settings);
        request.reset();
    }
    if (launchDaily_) {
        if (InOnlineMatch() || now >= launchDeadline_) {
            launchDaily_.reset();
            progress_.message = "Free Play launch ended. Press Play on Daily Challenge to try again.";
        } else if (InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            if (server && server.GetBall() && gameWrapper->GetLocalCar() && server.GetGoals().Count() == 2
                && ResumeFreePlay()) {
                const auto dailyCfg = *launchDaily_;
                launchDaily_.reset();
                StartDailyChallenge(dailyCfg);
            }
        }
    }
    if (launchWarmup_) {
        if (InOnlineMatch() || gameWrapper->IsInCustomTraining() || now >= launchDeadline_) {
            launchWarmup_.reset();
            standardArenaFrom_ = 0;
            progress_.message = "Free Play launch ended. Press Play on Warmup to try again.";
        } else if (InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            if (server && server.GetBall() && gameWrapper->GetLocalCar()
                && (server.memory_address != standardArenaFrom_ || targetGoal(server, 1.f))
                && ResumeFreePlay()) {
                const auto warmupCfg = *launchWarmup_;
                launchWarmup_.reset();
                standardArenaFrom_ = 0;
                StartWarmup(warmupCfg);
            }
        }
    }
    if (launchSettings_) {
        if (InOnlineMatch() || now >= launchDeadline_) {
            launchSettings_.reset();
            progress_.message = "Free Play launch ended. Press Play to try again.";
        } else if (InPractice()) {
            auto server = gameWrapper->GetGameEventAsServer();
            // Any arena will do here: a start on one without standard goals is moved on to one that has them.
            if (server && server.GetBall() && gameWrapper->GetLocalCar()
                && (server.memory_address != standardArenaFrom_ || targetGoal(server, 1.f))
                && ResumeFreePlay()) {
                settings = *launchSettings_;
                request = Action::start;
                launchSettings_.reset();
            } else {
                request.reset();
            }
        } else {
            if (gameWrapper->IsInReplay()) ForceSkipActiveReplay();
            request.reset();
        }
    }
    const auto phase = progress_.playlist.phase();
    const bool active = phase == training::Phase::shooting || phase == training::Phase::afterGoal;
    const bool samePlaylist = active && !attemptSettings_.benchmark && !defense_ && settings.exercise == attemptSettings_.exercise
        && settings.trial == attemptSettings_.trial
        && (!settings.aerial() || settings.aerialSetups == attemptSettings_.aerialSetups)
        && (!settings.doubleTaps() || settings.allowBounces == attemptSettings_.allowBounces)
        && settings.mode == attemptSettings_.mode
        && (settings.mode != 1 || settings.timedMinutes == attemptSettings_.timedMinutes)
        && settings.tier == attemptSettings_.tier
        && !InOnlineMatch() && !gameWrapper->IsInCustomTraining();
    const auto applyBarrierOpening = [&] {
        if (phase == training::Phase::afterGoal) {
            // Leave the replay and the scored attempt on their original barrier.
            const auto desired = std::pair{settings.difficulty, settings.movingBarrier};
            const auto current = std::pair{attemptSettings_.difficulty, attemptSettings_.movingBarrier};
            barrierAfterGoal_ = desired == current ? std::nullopt : std::optional{desired};
        } else {
            attemptSettings_.difficulty = settings.difficulty;
            attemptSettings_.movingBarrier = settings.movingBarrier;
            UpdateOpening(settings);
        }
    };
    if (request == Action::startDefense) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        dailyActive_ = false;
        RequestDefense(settings.defenseMode == 1, settings.defenseTier, false,
                       settings.defenseMode ? settings.defenseLiveFocus : settings.defenseFocus);
    } else if (request == Action::reviewDefense) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        dailyActive_ = false;
        RequestDefense(false, settings.defenseTier, false, 0, true);
    } else if (request == Action::keepAttack || request == Action::rejectAttack) {
        openedWhilePaused_ = false;
        JudgeAttack(request == Action::keepAttack);
    } else if (request == Action::startGroundGame) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        dailyActive_ = false;
        RequestGroundGame(settings.groundRank);
    } else if (request == Action::startMatchFlow) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        dailyActive_ = false;
        RequestMatchFlow(settings.matchFlowRank);
    } else if (request == Action::startWarmup) {
        openedWhilePaused_ = false;
        dailyActive_ = false;
        if (warmup_.pendingCleanup || warmup_.awaitingSummary) FinalizeWarmupBlock(false);
        const int firstTarget = [&] {
            for (const auto& block : training::inRunOrder(settings.warmupBlocks))
                if (training::modeOffered(block.target) && block.enabled && block.minutes > 0) return block.target;
            return -1;
        }();
        const bool directStart = firstTarget == training::rings::warmupTarget || firstTarget == training::bot_match::warmupTarget
            || firstTarget == training::workshopWarmupTarget;
        const bool needsGoals = firstTarget >= 0 && (firstTarget <= 2 || firstTarget == training::benchmark::warmupTarget
            || firstTarget == training::aimWarmupTarget);
        if (!InPractice() && (!directStart || InOnlineMatch())) {
            launchWarmup_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            progress_.message = "Preparing Free Play for Warmup...";
            if (!(gameWrapper->IsInReplay() && nativeGoalServer_)) LoadFreePlay();
        } else if (InPractice() && needsGoals) {
            if (auto server = gameWrapper->GetGameEventAsServer(); server && !targetGoal(server, 1.f)) {
                standardArenaFrom_ = server.memory_address;
                launchWarmup_ = settings;
                launchDeadline_ = now + std::chrono::seconds(60);
                progress_.message = "Loading a standard arena for Warmup...";
                LoadFreePlay("Stadium_P");
            } else if (!ResumeFreePlay()) {
                launchWarmup_ = settings;
                launchDeadline_ = now + std::chrono::seconds(10);
                progress_.message = "Resuming Free Play...";
            } else {
                StartWarmup(settings);
            }
        } else if (InPractice() && !directStart && !ResumeFreePlay()) {
            launchWarmup_ = settings;
            launchDeadline_ = now + std::chrono::seconds(10);
            progress_.message = "Resuming Free Play...";
        } else {
            StartWarmup(settings);
        }
    } else if (request == Action::advanceWarmup) {
        openedWhilePaused_ = false;
        dailyActive_ = false;
        if (warmup_.pendingCleanup) FinalizeWarmupBlock(false);
        if (warmup_.active && warmup_.index + 1 < warmup_.queue.size()) {
            // The field may still be in a goal sequence, paused or loading. Advancing then fails to place
            // the setup and leaves the player in ordinary Free Play, so wait until it is ready.
            if (warmup_.advanceDeadline == std::chrono::steady_clock::time_point{})
                warmup_.advanceDeadline = now + std::chrono::seconds(60);
            const std::size_t current = warmup_.index;
            const int nextTarget = warmup_.queue[current + 1].target;
            const bool directNext = nextTarget == training::rings::warmupTarget || nextTarget == training::bot_match::warmupTarget
                || nextTarget == training::workshopWarmupTarget;
            // Freeplay loads its own arena from a workshop map. Every drill gets a normal one first.
            const bool leaving = OnWorkshopMap() && nextTarget != training::freeplay::warmupTarget;
            if (leaving && !directNext && !warmup_.reloadedFrom) {
                warmup_.awaitingSummary = true;
                warmup_.reloadedFrom = 1;
                LoadFreePlay();
            }
            auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
            auto ball = server ? server.GetBall() : BallWrapper{0};
            auto car = InPractice() ? gameWrapper->GetLocalCar() : CarWrapper{0};
            const bool ready = directNext
                ? (!InOnlineMatch() && (!gameWrapper->IsInReplay() || savedReplay_))
                : OnWorkshopMap() ? !leaving
                : (ball && car && !ball.GetbReplayActor() && !car.GetbReplayActor()
                    && server.memory_address != warmup_.reloadedFrom && ResumeFreePlay());
            if (InOnlineMatch() || now >= warmup_.advanceDeadline) {
                warmup_.active = warmup_.awaitingSummary = false;
                progress_.message = "Warmup stopped because Free Play was not ready.";
            } else if (!ready) {
                if (!directNext && !InPractice() && !warmup_.reloadedFrom) {
                    auto currentServer = gameWrapper->GetGameEventAsServer();
                    warmup_.index = current;
                    warmup_.awaitingSummary = true;
                    warmup_.reloadedFrom = currentServer ? currentServer.memory_address : 1;
                    if (gameWrapper->IsInReplay() && !savedReplay_) ForceSkipActiveReplay();
                    else LoadFreePlay();
                } else if (directNext && gameWrapper->IsInReplay() && !savedReplay_) {
                    ForceSkipActiveReplay();
                }
                Queue(Action::advanceWarmup);
            } else {
                if (!warmup_.awaitingSummary && freeplay_) warmupResetServer_ = freeplay_->server;
                if (AdvanceWarmupBlock(current + 1, warmup_.baseSettings)) {
                    warmup_.advanceDeadline = {};
                    warmup_.reloadedFrom = 0;
                } else if (!directNext && !warmup_.reloadedFrom && warmup_.active) {
                    // A Freeplay block can end on a map without standard goals. Load the usual arena once.
                    warmup_.index = current;
                    warmup_.awaitingSummary = true;
                    warmup_.reloadedFrom = server.memory_address;
                    LoadFreePlay();
                    Queue(Action::advanceWarmup);
                } else {
                    warmup_.active = warmup_.awaitingSummary = false;
                }
            }
        }
    } else if (request == Action::extendWarmup) {
        openedWhilePaused_ = false;
        dailyActive_ = false;
        ExtendWarmupBlock(PickedWarmupMinutes());
    } else if (request == Action::startDaily) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        if (!InPractice()) {
            launchDaily_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            LoadFreePlay();
            progress_.message = "Loading Free Play for Daily Challenge...";
        } else {
            StartDailyChallenge(settings);
        }
    } else if (request == Action::endRun) {
        if (benchmarkRun_.id) {
            if (warmup_.active) CompleteWarmupBlock(settings.menuVolume);
            else Stop("Benchmark ended early.");
        }
        else if (rings_) FinishRings(settings.menuVolume);
        else if (botMatch_) {
            if (warmup_.active) CompleteWarmupBlock(settings.menuVolume);
            else { botMatch_.reset(); Stop("Bot Match ended."); }
        }
        else if (freestyle_ && freestyle_->aim) FinishAim(settings.menuVolume);
        else if (freestyle_) Stop("Freestyle ended.");
        else if (freeplay_) FinishFreeplay(settings.menuVolume);
        else if (!defense_ && warmup_.active) CompleteWarmupBlock(settings.menuVolume);
        else if (!defense_ && (progress_.goals > 0 || sessionAttempts_ > 0)) {
            FinalizeSessionSummary(attemptSettings_.exerciseIndex(), attemptSettings_.title(),
                std::string(attemptSettings_.tierLabel()) + "  |  " + training::playModeNames.at(attemptSettings_.mode),
                "Goals scored", goalCount(progress_.goals), false, true);
            progress_.lastSummary.headlineDetail = "in " + clockText(progress_.lastSummary.elapsedSeconds);
            Stop("Session ended.");
        }
    } else if (request == Action::restartTimed) {
        if (!defense_ && !dailyActive_ && (attemptSettings_.mode == 2 || attemptSettings_.mode == 3) && CanNavigate()) {
            if (progress_.playlist.phase() == training::Phase::afterGoal) startAfterGoal_ = attemptSettings_;
            else StartPlaylist(attemptSettings_);
        }
    } else if (request == Action::resume) {
        if (ResumeFreePlay()) openedWhilePaused_ = false;
    } else if (request == Action::start) {
        openedWhilePaused_ = false;
        warmup_.active = false;
        dailyActive_ = false;
        StopDefense();
        if (InPractice() && !ResumeFreePlay()) {
            launchSettings_ = settings;
            launchDeadline_ = now + std::chrono::seconds(10);
            progress_.message = "Resuming Free Play...";
            return;
        }
        if (samePlaylist) {
            attemptSettings_.unlimitedBoost = settings.unlimitedBoost;
            attemptSettings_.realisticBoost = settings.realisticBoost;
            applyBarrierOpening();
            attemptStartBoost_ = ShootingStartBoost(attemptSettings_);
            if (auto car = gameWrapper->GetLocalCar()) {
                ApplyBoostPolicy(car, attemptSettings_.exerciseIndex(), attemptStartBoost_, waitingForInput_);
            }
            attemptSettings_.trainingTimer = settings.trainingTimer;
            attemptSettings_.shotHints = false;
            attemptShotHint_ = nullptr;
            progress_.applied = settings;
            progress_.message = "";
            if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        } else if (phase == training::Phase::afterGoal) {
            startAfterGoal_ = settings;
            ForceSkipActiveReplay();
            progress_.message = "Starting after the goal sequence...";
            if (menuOpen_) {
                cvarManager->executeCommand("togglemenu rl_power_shots", false);
            }
        } else if (!settings.trial && !catalogFor(settings)) {
            progress_.message = "Shot files are missing or incomplete. Run Install.cmd again.";
        } else if (InOnlineMatch()) {
            progress_.message = "Leave the online match before starting Striker.";
        } else if (!InPractice()) {
            launchSettings_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            progress_.message = "Loading your Free Play arena...";
            if (gameWrapper->IsInReplay() && !savedReplay_) ForceSkipActiveReplay();
            else LoadFreePlay();
        } else if (auto server = gameWrapper->GetGameEventAsServer(); server && !targetGoal(server, 1.f)) {
            // Some Freeplay maps have no standard goals, and no shot can be set up there. Load a standard arena.
            // A map can have two goals of its own size, so the goals are measured, not counted.
            standardArenaFrom_ = server.memory_address;
            launchSettings_ = settings;
            launchDeadline_ = now + std::chrono::seconds(60);
            progress_.message = "Loading a standard arena...";
            LoadFreePlay("Stadium_P");
        } else {
            if (!StartPlaylist(settings)) ReportLaunchFailure(); // An older session still running would hide it.
        }
    } else {
        const bool ringsActive = rings_ && !rings_->held;
        const bool botMatchActive = botMatch_ && botMatch_->server && botMatch_->joined && botMatch_->live;
        const bool warmupPlayable = botMatchActive
            || (!botMatch_ && (InPractice() || (gameWrapper->IsInReplay() && nativeGoalServer_))
                && (!rings_ || ringsActive));
        if (!launchFreeplayWarmupMinutes_ && !freeplay_ && !launchRings_ && !benchmarkPending_
            && warmup_.active && !warmup_.awaitingSummary && !AnnouncementHolding()
            && warmupPlayable && !GamePaused()) {
            warmup_.remaining = std::max(0.f, warmup_.remaining - delta);
            if (warmup_.remaining <= 10.f && !warmup_.warnedEnd) {
                warmup_.warnedEnd = true;
                training::playMenuSound(training::MenuSound::warmupWarn, settings.menuVolume);
            }
            TickCountdown(warmup_.remaining, settings.menuVolume);
        }
        if (samePlaylist && !startAfterGoal_ && !launchSettings_ && !request
            && !warmup_.active && !dailyActive_
            && (settings.difficulty != progress_.applied.difficulty
                || settings.movingBarrier != progress_.applied.movingBarrier)) {
            applyBarrierOpening();
            progress_.applied.difficulty = settings.difficulty;
            progress_.applied.movingBarrier = settings.movingBarrier;
        }
        // Adjusting variance keeps the playlist, so the player can compare the same shot.
        if (samePlaylist && !startAfterGoal_ && !launchSettings_ && !request && !dailyActive_
            && settings.shotVariance != attemptSettings_.shotVariance) {
            attemptSettings_.shotVariance = progress_.applied.shotVariance = settings.shotVariance;
            retryPending_ |= waitingForInput_ && phase == training::Phase::shooting;
        }
        if (request == Action::retry && defense_) {
            RetryDefense(true);
        } else if (request == Action::retry && CanNavigate()) {
            CountManualShotReset();
            retryPending_ = true;
            navigation_.reset();
        }
        if (!freeplay_ && !rings_ && !freestyle_) UpdatePlaylist(delta);
    }
    if (rings_) {
        UpdateRings(delta, settings.menuVolume);
    } else if (freestyle_) {
        if (freestyle_->aim) UpdateAim(delta, settings.menuVolume);
        else UpdateFreestyle(settings.menuVolume);
    } else if (freeplay_) {
        if (!launchFreeplayWarmupMinutes_) UpdateFreeplay(delta, settings.menuVolume);
    } else UpdateDefense(delta);
    if (!defense_ && !rings_ && !botMatch_ && progress_.playlist.phase() == training::Phase::idle && InPractice())
        CompleteExpiredWarmup(false, false);
    if (botMatch_ && botMatch_->server && warmup_.active && !warmup_.awaitingSummary && warmup_.remaining <= 0.f)
        CompleteWarmupBlock(settings.menuVolume);

    PublishMenuProgress();
}

#include "plugin/FreeplayRuntime.inl"

#include "plugin/PlaylistUpdate.inl"

#include "plugin/Outcomes.inl"

#include "plugin/Settings.inl"

#include "MechanicsLabRuntime.inl"
#include "RingsRuntime.inl"
#include "FreestyleRuntime.inl"
#include "AimRuntime.inl"
#include "WorkshopRuntime.inl"

void AscendTraining::RestartRings()
{
    if (!rings_) return;
    rings_->session.restart(std::random_device{}());
    rings_->feedback = training::rings::Event::none;
    rings_->feedbackUntil = rings_->noticeUntil = {};
    rings_->streakBest = rings_->recordEnded = false;
    ResetChaseRun();
    if (auto car = gameWrapper->GetLocalCar())
        if (auto boost = car.GetBoostComponent()) boost.SetBoostAmount(1.f);
    PlaceRingsStart();
}

#ifdef ASCEND_LAB_STUDIO
void AscendTraining::FilmCamera()
{
    const auto& shot = ascend::lab::studio::shot;
    const bool looking = std::chrono::steady_clock::now() < live::lookUntil && mechanicsLab_.sensei;
    if ((!shot.on && !looking) || mechanicsLab_.loading || InOnlineMatch()) return;
    auto camera = gameWrapper->GetCamera();
    if (!camera) return;
    using ascend::lab::operator-;
    auto view = ascend::lab::studio::viewAt(shot.drill, mechanicsLab_.tutor.senseiTime().value_or(0.f),
        mechanicsLab_.tutor.replayDemo());
    if (looking) {
        CarWrapper sensei{mechanicsLab_.sensei};
        const auto at = sensei.GetLocation();
        const auto side = RotateVectorWithQuat(Vector{live::lookFrom.X, live::lookFrom.Y, live::lookFrom.Z}, sensei.GetCurrentRBState().Quaternion);
        view = {{at.X + side.X, at.Y + side.Y, at.Z + side.Z}, {at.X, at.Y, at.Z + 10.f}, 60.f};
    }
    const auto gap = view.at - view.eye;
    constexpr float units = 32768.f / 3.14159265f;
    POV pov = camera.GetPOV();
    pov.location = {view.eye.x, view.eye.y, view.eye.z};
    pov.rotation = Rotator{static_cast<int>(std::atan2(gap.z, std::hypot(gap.x, gap.y)) * units), static_cast<int>(std::atan2(gap.y, gap.x) * units), 0};
    pov.FOV = view.fov;
    // The SDK's SetPOV does not reach the picture, so the view is written over every copy of it the camera keeps.
    const POV now = camera.GetPOV();
    MEMORY_BASIC_INFORMATION page{};
    auto* bytes = reinterpret_cast<std::byte*>(camera.memory_address);
    std::size_t size = 0x900;
    if (!VirtualQuery(bytes, &page, sizeof(page)) || page.Protect != PAGE_READWRITE) return;
    size = (std::min)(size, static_cast<std::size_t>(static_cast<std::byte*>(page.BaseAddress) + page.RegionSize - bytes));
    static std::vector<std::size_t> views;
    if (views.empty()) {
        for (std::size_t at = 0x60; at + sizeof(POV) <= size; at += 4)
            if (!std::memcmp(bytes + at, &now.location, sizeof(Vector)) && !std::memcmp(bytes + at + sizeof(Vector), &now.rotation, sizeof(Rotator)))
                views.push_back(at);
        for (const auto at : views) cvarManager->log("film camera view at " + std::to_string(at));
    }
    for (const auto at : views) std::memcpy(bytes + at, &pov, sizeof(POV));
}
#endif
#include "BenchmarkRun.inl"

void AscendTraining::ReportSaveFailures()
{
    const unsigned failures = saveWriter_.takeFailures();
    if (!failures) return;
    settingsSaveFailed_ |= (failures & (1u << static_cast<unsigned>(training::SaveFile::settings))) != 0;
    constexpr std::array names{"goal heatmap", "Daily state", "settings", "personal bests", "session history", "training time", "benchmarks",
        "training streak", "long-term stats", "Rings records", "tested shots", "practice areas", "Rings courses", "Stats by mode", "Freestyle records", "Aim Trainer records"};
    static_assert(names.size() == static_cast<std::size_t>(training::SaveFile::count));
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (failures & (1u << i)) cvarManager->log(std::string("Unable to save Ascend ") + names[i] + ".");
    }
}
