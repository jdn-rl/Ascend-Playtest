#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <d3d11.h>
#include <wrl/client.h>
#include <string>
#include <string_view>
#include <deque>
#include <vector>

#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/plugin/pluginwindow.h"
#include "BuildConfig.h"
#include "Training.h"
#include "ActivityStats.h"
#include "DefenseCandidates.h"
#include "BotPlayback.h"
#include "DemoGuard.h"
#include "BenchmarkPlan.h"
#include "Weakness.h"
#include "ShareCode.h"
#include "TestedShots.h"
#include "ShotControl.h"
#include "MechanicsLabSession.h"
#include "BallMarker.h"
#include "FreestyleRecords.h"
#include "AimTrainer.h"
#include "QuestionBot.h"
#include "FreestyleScore.h"
#include "FreestyleSetups.h"
#include "Workshop.h"
#include "MechanicsLabStudio.h"
#include "MediaClip.h"
#include "FreeplayTraining.h"
#include "RingsGhost.h"
#include "RingsGuide.h"
#include "RingsTraining.h"
#include "DailyPlan.h"
#include "DailyStreakRestore.h"
#include "DefensePlay.h"
#include "Dx11BarrierHook.h"
#include "MenuInputHook.h"
#include "SaveWriter.h"
#include "TrainingStreak.h"
#include "Palette.h"
#include "MenuPreferences.h"
#include "MenuNavigation.h"
#include "ControllerPoller.h"
#include "NativePauseMenu.h"
#include "HudAnnouncement.h"
#include "WrappedText.h"
#include "ProjectChecklist.h"
#include "ReplayService.h"
#include "ReplayView.h"
#include "ReviewNotes.h"
#include "SharedMenu.h"
#include "WatchRequest.h"
#include "NeuralBot.h"
#include "MegabyteBot.h"
#include "MegabyteControls.h"
#include "TeamBots.h"
#include "BotMatchRules.h"
#include "../rlbot_harness/GroundGameBot.h"
#include "bakkesmod/wrappers/ImageWrapper.h"

struct ImFontAtlas;
namespace training { struct DeveloperTrialRow; }

inline constexpr auto powerShotsVersion = "0.6.46";

class AscendTraining final : public BakkesMod::Plugin::BakkesModPlugin,
                           public BakkesMod::Plugin::PluginWindow {
    friend struct UiReviewRunner;
public:
    void onLoad() override;
    void onUnload() override;
    void Render() override;
    std::string GetMenuName() override;
    std::string GetMenuTitle() override;
    void SetImGuiContext(uintptr_t context) override;
    bool ShouldBlockInput() override;
    bool IsActiveOverlay() override;
    void OnOpen() override;
    void OnClose() override;

private:
    void* iconTexture(ImageWrapper* image);
    void* smallIconTexture(ImageWrapper* image);
    void* tileIconTexture(ImageWrapper* image);
    void* lineArtTexture(ImageWrapper* image);
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> lineArtTextures_;
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> tileIconTextures_;
    void* rankTexture(ImageWrapper* image);
    void* portraitTexture(ImageWrapper* image);
    void* labClipTexture(const std::filesystem::path& file); // Null until the clip has a picture.
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> rankMenuTextures_;
    void* watermarkTexture(int kind, ImageWrapper* image);
    void* benchmarkArtTexture();
    void* scoreFontTexture(); // The Benchmark's mark at full size, for its home screen.
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> benchmarkArt_;
    void* drawnGlyphGlow(int kind);
    std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 2> drawnGlyphGlows_; // The Defense shield and the Daily Challenge.
    Microsoft::WRL::ComPtr<ID3D11Device> menuDevice_;
    std::shared_ptr<void> menuDither_; // Window/Dither.inl's state.
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> menuTextures_;
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> portraitTextures_;
    std::unordered_map<ImageWrapper*, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> smallMenuTextures_;
    std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 12> menuWatermarks_;
    std::shared_ptr<ImFontAtlas> headingFonts_;
    std::filesystem::path menuFontDir_; // BakkesMod's data folder, where the bundled typeface is installed.
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> headingTexture_;
    enum class Action { start, startDefense, reviewDefense, keepAttack, rejectAttack, startGroundGame, startMatchFlow, startWarmup, advanceWarmup, extendWarmup, startDaily, endRun, retry, restartTimed, startFreeplayMode, resume, benchmark, startRings, replayRings, newRingsCourse, startBotMatch, startFreestyle, startAim, startWorkshop };
    enum class Outcome { ready, running, goal, blocked, missed, unexpectedGoal };

    // Which maps a picker lists: the two checkboxes behind its funnel.
    struct MapFilter {
        bool standard = true, special = true;
        bool shows(bool regular) const { return regular ? standard : special; }
        bool operator==(const MapFilter&) const = default;
    };

    struct Settings {
        std::string freeplayArena;
        bool freeplayRandomFavorite = false;
        bool lastFreeplayRandomFavorite = false;
        int freeplaySpeedPercent = 100;
        std::vector<std::string> favoriteArenas;      // Freeplay's, and Bot Matches'.
        std::vector<std::string> ringsFavoriteArenas; // Rings keeps its own.
        std::vector<std::string> recentArenas;
        std::string workshopMap; // The one Play starts.
        std::vector<std::string> workshopFavorites;
        int workshopSort = 0;
        MapFilter freeplayMaps, ringsMaps;
        bool showBallSpeed = false;
        bool shotHints = false; // Aerial Shots names what each start is good for.
        training::Difficulty difficulty = training::Difficulty::medium;

        int tier = 0;
        bool benchmark = false;
        bool trial = false; // Plays the New Shots test. Never persisted.
        int aerialSetups = 0; // Mask of selected aerial setups; zero means all of them.
        int mode = 0;
        training::Exercise exercise = training::Exercise::striker;
        bool doubleTaps() const { return exercise == training::Exercise::doubleTaps; }
        bool aerial() const { return exercise == training::Exercise::aerialShots; }
        bool authoredPack() const { return exercise != training::Exercise::striker; }
        bool filteredAerial() const { return aerial() && !trial && aerialSetups != 0; }
        // Declared before tierLabel(): a deduced return type must be seen before its first use.
        const auto& tierNames() const {
            return exercise == training::Exercise::striker ? training::tierNames : training::mechanicsTierNames;
        }
        const char* tierLabel() const {
            return trial ? "New Shots Test" : tierNames().at(tier);
        }
        bool allowBounces = true;
        int timedMinutes = 5;
        training::MovingBarrierMode movingBarrier = training::MovingBarrierMode::off;
        std::array<bool, 6> unlimitedBoost{true, true, true, true, true, true};
        std::array<bool, 6> realisticBoost{false, false, false, false, false, false};
        int groundRank = 3;    // 0..7: Bronze..SSL
        int matchFlowRank = 4; // Legacy rank index for Offense difficulty.
        int defenseMode = 0, defenseFocus = 0, defenseLiveFocus = 0;
        int defenseTier = 0;   // 0..2: Beginner, Intermediate, Advanced
        std::array<training::WarmupBlock, training::warmupTargetCount> warmupBlocks{{
              {0, 1, 0, false},
              {1, 1, 0, false},
              {2, 1, 0, false},
              {3, 0, 0, false},
              {4, 3, 0, false},
              {5, 3, 0, false},
              training::freeplayWarmupBlock,
              training::ringsWarmupBlock,
              training::benchmarkWarmupBlock,
              training::botMatchWarmupBlock,
              training::workshopWarmupBlock, training::aimWarmupBlock,
        }};
        training::freeplay::Options freeplayOptions;
        std::string warmupPresetName;
        std::array<training::WarmupBlock, training::warmupTargetCount> warmupPresetBlocks{{
            {}, {}, {}, {}, {}, {}, training::freeplayWarmupBlock,
            training::ringsWarmupBlock, training::benchmarkWarmupBlock, training::botMatchWarmupBlock, training::workshopWarmupBlock, training::aimWarmupBlock}};
        bool hasWarmupPreset = false;
        std::vector<training::WarmupRoutine> warmupRoutines;
        int lastWarmupRoutine = -1;
        int exerciseIndex() const { return static_cast<int>(exercise); }
        bool boostUnlimited(int slot) const { return unlimitedBoost.at(std::clamp(slot, 0, 5)); }
        bool boostRealistic(int slot) const { return realisticBoost.at(std::clamp(slot, 0, 5)); }
        int recordTier() const {
            if (aerial()) return tier == 0 ? 8 : tier + 5;
            if (doubleTaps() && tier == 0) return 5;
            return doubleTaps() ? tier + 2 : tier;
        }
        const char* title() const { return training::exerciseNames.at(static_cast<size_t>(exercise)); }
        std::size_t previousRunIndex() const {
            return static_cast<std::size_t>(training::goalSlot(difficulty, movingBarrier) * 27
                + (exerciseIndex() * 3 + tier) * 3 + std::clamp(mode - 1, 0, 2));
        }
        int accent = training::defaultAccent;
        int blockerColor = training::yellowBlockerIndex;
        training::CustomColor customAccent{false, 255, 176, 0};
        training::CustomColor customBlockerColor{false, 227, 193, 73};
        std::vector<training::CustomColor> savedCustomColors{};
        bool christmasTheme = false;
        training::rings::Options ringsOptions;
        std::string ringsArena{"Stadium_P"}; // Any Freeplay map: the run happens in the air above its field.
        std::vector<std::string> ringsRecentArenas;
        bool ringsRandomFavorite = false;
        training::aim::Options aim;
        std::string freestyleSetup; // The one last played.
        std::optional<bool> freestyleMirror; // Set for one start: the side a best shot was scored from.
        std::size_t freestyleStart() const { return ascend::freestyle::setupById(freestyleSetup); }
        int botMatchSize = 2; // Players per team.
        int botMatchRank = 3; // 0..7: Bronze..SSL
        std::string botMatchArena{"Stadium_P"};
        bool botMatchRandomFavorite = false;
        bool ringsStickGuide = false;
        training::rings::RingColor ringColor;
        bool trainingTimer = false;
        training::HudCorner hudCorner = training::HudCorner::topLeft;
        int restartKey = 35; // G
        int restartButton = 6; // D-pad Down
        int mirrorKey = -1;    // Index into training::menuKeys. -1 follows the game's own Mirror Shot.
        int mirrorButton = 0;  // Index into training::controllerButtons. 0 follows the game's own Mirror Shot.
        int markKey = 41;     // M
        int markButton = 9;   // LB. Both write a mistake down while watching a replay, and the viewer uses neither.
        int menuKey = training::defaultMenuKey;
        int controllerButton = training::defaultControllerButton;
        int menuVolume = 100;
        bool menuAnimations = true;
        unsigned favorites = 0;
        bool senseiVoice = true; // Off leaves Sensei's subtitles and their soft sound.
        int senseiVolume = 80;
        int labPrompts = -1; // The lessons' button prompts: 0 controller, 1 keyboard, -1 whatever was used last.
        int shotVariance = 100; // Percentage of each shot's screened variance bounds. Zero plays the authored setup.
        int minShotSpeed = 0;   // km/h a goal needs in Striker, Double Taps and Aerial Shots; see minShotSpeeds.

        struct ShootingOptions {
            training::Difficulty difficulty = training::Difficulty::medium;
            training::MovingBarrierMode movingBarrier = training::MovingBarrierMode::off;
            int tier = 0;
            int mode = 0;
            int timedMinutes = 5;
            bool allowBounces = true;
            bool operator==(const ShootingOptions&) const = default;
        };
        std::array<ShootingOptions, 3> shootingOptions{};
        void rememberShootingOptions() {
            shootingOptions.at(exerciseIndex()) = {difficulty, movingBarrier, tier, mode,
                                                   timedMinutes, allowBounces};
        }
        void applyShootingOptions(training::Exercise next) {
            exercise = next;
            trial = false;
            const auto& options = shootingOptions.at(exerciseIndex());
            difficulty = options.difficulty;
            movingBarrier = options.movingBarrier;
            tier = options.tier;
            mode = aerial() && options.mode > 1 ? 0 : options.mode;
            timedMinutes = options.timedMinutes;
            allowBounces = options.allowBounces;
        }
        void selectExercise(training::Exercise next) {
            rememberShootingOptions();
            applyShootingOptions(next);
        }

        bool operator==(const Settings&) const = default;
    };

    // Drill, difficulty and timed-style mode, once for each barrier setting.
    static constexpr std::size_t previousRunModes = 27, previousRunSlots = previousRunModes * training::goalSlots;
    using HeatmapSnapshot = std::shared_ptr<const std::vector<training::GoalHitPoint>>;
    using PreviousRunHeatmaps = std::array<HeatmapSnapshot, previousRunSlots>;
    struct PreviousRunResult {
        int goals = 0;
        double seconds = 0;
        bool valid = false;
    };
    using PreviousRunResults = std::array<PreviousRunResult, 27>;

    struct Progress {
        training::Playlist playlist;
        Outcome outcome = Outcome::ready;
        Settings applied;
        int goals = 0, streak = 0;
        training::StreakRecords streakRecords;
        int bestStreak[training::recordTierCount][training::goalSlots]{};
        double bestTime[training::recordTierCount][training::goalSlots]{};
        double legacyTimedBest[training::recordTierCount][training::goalSlots]{};
        int bestTimeAttack[training::recordTierCount][training::goalSlots]{};
        int bestSurvival[training::recordTierCount][training::goalSlots]{};
        double bestTimeAttackDuration[training::recordTierCount][training::goalSlots]{};
        double bestSurvivalDuration[training::recordTierCount][training::goalSlots]{};
        double finishTime = 0;
        int hearts = 0;
        std::chrono::steady_clock::time_point survivalHeartEventUntil{};
        bool survivalHeartGained = false;
        float timeAttackRemaining = 0.f;
        float timeAttackDeltaAmount = 0.f;
        std::chrono::steady_clock::time_point timeAttackDeltaUntil{};
        unsigned timeAttackBonusFlags = 0;
        float timedRemaining = 0.f;
        bool timedFinalShotActive = false;
        int timedBestGoals[3][3]{};
        bool warmupActive = false;
        int warmupIndex = 0;
        int warmupTotal = 0;
        float warmupRemaining = 0.f;
        int warmupPickedMinutes = 0;
        std::string warmupCurrentLabel;
        std::string warmupNextLabel;
        bool dailyActive = false;
    bool dailyRace = false;
        int dailySlotIndex = 0;
        std::string dailyShotType;
        std::array<int, training::dailyChallengeTarget> dailyPlanKinds{};
        int dailyStreak = 0;
        int trainingStreak = 0, trainingStreakBest = 0;
        double trainingStreakToday = 0.; // Active practice seconds on the current local day.
        int dailyBestStreak = 0;
        training::DailyStreakView dailyStreakRestore; // Standing of a missed streak and when a restore returns.
        int dailyStreakLapsed = 0;                    // Streak length a restore would bring back.
        int dailyRestoreDaysLeft = 0;                 // Days until the next restore is available (0 when ready).
        int detectedRankTier = 0;
        int lastCompletedUtcDay = 0;
        int dailyTodayUtc = 0;
        double dailyBestTime = 0.0;
        bool benchmarkRunning = false, labRunning = false;
        bool summaryReady = false;
        training::RunSummary lastSummary;
        std::array<double, training::trainingTimeLabels.size()> trainingSeconds{}, lastWeek{}, lastFortnight{};
        // 0 never played, 1 today, 2 yesterday and so on; 99 before the two weeks kept by day.
        std::array<int, training::trainingTimeLabels.size()> trainingRecency{};
        bool freePlayPaused = false;
        bool ascendFreeplayActive = false;
        bool ringsActive = false;
        training::rings::Records ringsRecords;
        bool aimActive = false;
        std::shared_ptr<const training::aim::Records> aimRecords = std::make_shared<training::aim::Records>();
        bool freestyleActive = false;
        bool workshopLoading = false;
        std::string workshopMap; // The one the game is on.
        ascend::freestyle::Records freestyleRecords;
        // Chase Your Best: the courses laid so far, and the time to beat on each. 0 before the first finish.
        std::vector<std::pair<training::rings::ChaseKey, float>> chaseCourses;
        bool showFreePlay = false;
        bool launcherFound = false; // The Ascend app can switch this game to online play.
        std::string updateVersion; // A newer Ascend that the launcher can install.
        bool canFlag = false;
        std::string reviewedAttack; // The new attack being played, and its place in the list.
        int activeShotNumber = 0;
        int activeSourceRound = 0;
        bool activeMirrored = false;
        std::string activePackCode;
        std::string activeModeLabel;
        std::string activeTierLabel;
        std::string activeTrialReason;
        int labMechanic = -1; // The running lesson's, or -1 when no page of a mechanic stands for it.
        std::string labStep, benchmarkStep; // Named in the origin of a note.
        training::benchmark::Run benchmarkSoFar;
        int benchmarkMechanics = 0;
        // One per mechanic of the running benchmark, in playing order, for the pause menu.
        struct BenchmarkStepView {
            int entry = -1;
            int goals = 0, attempts = 0, planned = 0;
            bool finished = false, current = false;
        };
        std::vector<BenchmarkStepView> benchmarkSteps;
        training::benchmark::Plan benchmarkPlan; // The running benchmark's own plan.
        std::shared_ptr<const std::vector<training::GoalHitPoint>> heatmapHits;
        std::shared_ptr<const std::vector<training::StatsSession>> stats;
        std::shared_ptr<const std::vector<training::activity::Entry>> activity;
        std::shared_ptr<const std::vector<training::SessionBests>> sessionBests;
        PreviousRunHeatmaps previousRunHeatmaps;
        PreviousRunResults previousRunResults;
        std::string flagNotice;
        std::chrono::steady_clock::time_point flagNoticeUntil{};
        std::chrono::steady_clock::time_point noticeUntil{};
        const char* message = "Choose a playlist and press Play.";
    };

    // The game counts watching a saved replay as an online game. That one is safe to open Ascend in.
    bool InOnlineMatch() const { return gameWrapper->IsInOnlineGame() && !savedReplay_; }
    void WatchForSavedReplay();
    std::atomic_bool savedReplay_ = false;
    std::chrono::steady_clock::time_point liveMatchSince_{};
    bool liveMatchSeen_ = false;
    bool InPractice() const;
    // Paused, or behind Rocket League's own pause menu, which can be up without the game saying it is paused.
    bool GamePaused() const { return gameWrapper->IsPaused() || nativePauseOpen_; }
    bool CanUseMenuFreePlay() const;
    bool CanDrawGameplay() const;
    void RefreshShotBindings();
    bool MirrorsShots() const; // Freestyle and the training pack playlists, but not a Benchmark or Daily Challenge.
    void MirrorShot();
    void SuppressFreePlayBind(const std::string& key);
    void SuppressFreePlayBinds();
    void HoldFreePlayBinds();
    void RestoreFreePlayBindings();
    void SuppressMenuBinds();
    void RestoreMenuBinds();
    void SaveBeforeFreePlayCommand();
    void RestoreAfterFreePlayCommand();
    void PollShotBindings();
    bool inputFocused_ = false;
    std::uint32_t shotControllerButtons_ = 0;
    std::atomic<std::uint32_t> padButtonsHeld_ = 0; // Every pad, Xbox layout. Read by the Mechanics Lab.
    void StartControllerPolling();
    void PollMenuBindings(const Settings& settings);
    void ApplyBoostPolicy(CarWrapper& car, int slot, int realisticAmount, bool refill);
    void RestoreNativeBoost(CarWrapper& car);
    void RecordGoalHit(float localX, float localZ, bool scored);
    void SaveHeatmap();
    void LoadHeatmap();
    void FlagCurrentShot(const std::vector<std::string>& tags, const std::string& description);
    void PollRankTier();
    void LoadDailyState();
    void SaveDailyState();
    void BeginSessionStats();
    void ResetAttemptTracking();
    void LoadSessionHistory();
    void LoadStats();
    void SaveStats();
    // Defense, Freeplay, H-O-R-S-E and the Lab, which have no scored runs of their own.
    void LoadActivity();
    void RecordActivity(training::activity::Kind kind, std::string_view what, int tier, int made, int tried);
    void SaveActivity();
    void AddStatsRun(const training::SessionHistoryEntry& run, double warmupSeconds);
    void RecordUnfinishedRun();
    void SaveSessionHistory();
    void SummarizeBoost(training::RunSummary& summary, const Settings& settings, int slot) const;
    void CompareWithHistory(training::RunSummary& summary, training::SessionKey key, int minutes);
    void FinalizeSessionSummary(int iconKind, const std::string& modeLabel, const std::string& tierLabel,
                                const std::string& headlineLabel, const std::string& headlineValue,
                                bool isNewRecord, bool openSummaryMenu);
    void CompleteTimedSession(int volume);
    void CompleteWarmupBlock(int volume);
    void CommitWarmupBlockStats();
    void FinalizeWarmupBlock(bool leaveWarmup);
    bool ExtendWarmupBlock(int minutes);
    int PickedWarmupMinutes() const; // What the warmup menu gave the block that is on.
    bool CompleteExpiredWarmup(bool shotInPlay, bool atFloor);
    static bool BallAtShotFloor(BallWrapper& ball, float radius);
    void CompleteTimeAttackRun(int volume);
    void CompleteSurvivalRun();
    bool StartWarmup(const Settings& settings);
    bool AdvanceWarmupBlock(std::size_t nextIndex, const Settings& settings);
    using DailySlot = training::DailySlot;
    std::vector<DailySlot> BuildDailyPlan(int day, int bracket, bool race) const;
    bool StartDailyChallenge(const Settings& settings);
    bool LaunchDailySlot(std::size_t slotIndex, const Settings& settings);
    void CompleteDailyChallenge();
    void UpdateMenuPause(bool hold);
    std::string TopNativeMenu() const;
    void UpdateNativePauseMenu();
    training::NativePauseMenu nativePauseMenu_;
    bool nativePauseOpen_ = false; // Rocket League's own pause menu is on screen (sampled in UpdateNativePauseMenu).
    std::chrono::steady_clock::time_point nextNativeOpenCheck_{};
    bool pauseInStack_ = false; // The pause menu is open, perhaps under one of its own pages.
    std::string loggedMenus_;
    bool pausedBeforeMenu_ = false; // The player had paused the game before opening Ascend.
    void PublishMenuProgress();
    void SaveTrainingTime();
    void UpdateTrainingTime(float delta, bool countTime);
    std::array<double, training::trainingTimeLabels.size()> trainingSeconds_{};
    std::map<long long, decltype(trainingSeconds_)> trainingDays_;
    training::TrainingStreak trainingStreak_;
    int trainingRange_ = 0;
    int statsTab_ = 0;   // Practice Time, Striker, Double Taps, Aerial Shots, then training::activity::Kind.
    int statsMode_ = 1;  // The mode shown last, which the Modes button returns to.
    bool statsFiltersOpen_ = false;
    int statsRange_ = 1; // Index into statsRanges.
    std::array<int, 4> statsChoice_{}; // Mode, difficulty, barrier and movement filters. 0 takes everything.
    int statsExported_ = 0; // 1 saved, -1 failed.
    std::tuple<std::shared_ptr<const std::vector<training::activity::Entry>>, int, int, std::int64_t> activityKey_;
    training::activity::Report activityReport_;
    training::StatsReport statsReport_;
    training::StatsFilter statsFilter_;
    std::shared_ptr<const std::vector<training::StatsSession>> statsSource_;
    int statsDays_ = -1;
    std::int64_t statsMinute_ = 0;
    double unsavedTrainingSeconds_ = 0.;
    int trainingTimeMode_ = -1;
    void RequestShot(training::ShotDirection direction);
    bool CanNavigate() const;
    void SkipGoalReplay();
    bool ReleaseFeed(CarWrapper& car, BallWrapper& ball);
    void TraceStalledFeed(std::chrono::steady_clock::time_point now);
    void Queue(Action action);
    void Tick();
    bool StartPlaylist(const Settings& settings, bool cycle = false);
    // A Play that ends with nothing running brings the menu back with the reason, instead of leaving the player in Free Play.
    void WatchLaunch(std::chrono::steady_clock::time_point now);
    void ReportLaunchFailure();
    bool PlaceShot(std::size_t index, const Settings& settings);
    // `keepSelection` leaves the game's own selected Free Play map alone, which every load with no arena goes to.
    void LoadFreePlay(const std::string& arena = {}, bool keepSelection = false);
    void ReadFreeplayArenas();
    bool ResumeFreePlay();
    void RequestDefense(bool live, int tier, bool test = false, int focus = 0, bool review = false);
    // New attacks from tools/replays/pipeline.py, played in order to be kept or rejected. Developer edition only.
    std::shared_ptr<const defense::candidates::List> LoadCandidates() const
    {
        const auto folder = settingsPath_.parent_path();
        std::ifstream file(folder / defense::candidates::fileName), verdicts(folder / defense::candidates::verdictFileName);
        auto list = std::make_shared<defense::candidates::List>(defense::candidates::read(file));
        defense::candidates::readVerdicts(verdicts, *list);
        return list;
    }
    void JudgeAttack(bool keep);
    std::shared_ptr<const defense::candidates::List> candidatesShown_; // What the Defense page counts.
    void RequestGroundGame(int rankTier);
    void RequestMatchFlow(int rankTier, bool test = false);
    void ChooseDefensePlay(std::size_t slot);
    void DefenseBallTouch(CarWrapper car);
    void FocusDefenseReplay(ActorWrapper director);
    void UpdateDefense(float delta);
    void StepDefensePhysics(CarWrapper& car, ControllerInput* input);
    void DriveGroundDefender(CarWrapper& attacker, CarWrapper& player, BallWrapper& ball, ControllerInput& input);
    void DriveRecordedAttacker(CarWrapper& attacker, CarWrapper& player, BallWrapper& ball, ControllerInput& input);
    void ResetGroundBot();
    void DefenseGoal(std::optional<bool> positiveGoal = std::nullopt);
    void RecordDefense(bool saved);
    void StopDefense();
    void RetryDefense(bool countMiss = false);
    void NavigateDefense(training::ShotDirection direction);
    bool CanNavigateDefense() const;
    struct DefenseSession {
        enum class Kind { recorded, bots, groundGame, matchFlow };
        enum class Phase { loading, windup, playing, result };
        Kind kind = Kind::recorded;
        bool bots = false;
        int tier = 0;
        int rankTier = 3;
        training::Playlist playlist;
        std::vector<training::ShotSetup> order;
        std::optional<training::PackShot> offenseAerial;
        ground_game::Defender groundBot;
        std::optional<training::neural_bot::NeuralBot> neuralBot;
        training::megabyte::Controls megabyteControls;
        training::team_bots::Driver matchBot; // Plays on at Intermediate and Advanced.
        std::array<std::int64_t, training::neural_bot::padCount> padRespawnFrames{};
        std::uint32_t botSeed = 1;
        std::uint32_t lap = 0;
        int releaseTick = 0;
        Phase phase = Phase::loading;
        uintptr_t server = 0;
        uintptr_t attacker = 0;
        float elapsed = 0;
        std::vector<defense::recorded::Opening> openings;
        bool focused() const { return kind == Kind::recorded && !openings.empty() && !review; }
        bool recordedOnly() const { return focused() && !defense::recorded::focusedAI; }
        std::size_t defenseSlot() const {
            if (order.empty()) return 0;
            const auto index = order[playlist.shot()].index;
            return openings.empty() ? index : openings[index].scenario % defense::recorded::scenariosPerTier;
        }
        int sign = 1;
        int saves = 0;
        int shirt = 1;
        uintptr_t dressedPri = 0;
        bool needsBodyLoadout = false;
        bool resumeRequested = true;
        std::optional<training::ShotDirection> navigation;
        bool place = true;
        std::optional<training::Position> lastBall; // Last tick's ball, to see the field put back to kickoff.
        bool waitingOnGoal = false;
        bool test = false;
        std::shared_ptr<const defense::candidates::List> review; // Set while new attacks are played, and owns them.
        bool nativeReplayActive = false;
        bool conceded = false;
        defense::FocusedRetry focusedRetry;
        std::chrono::steady_clock::time_point retryPopupAt{};
        bool nativeReplayStopRequested = false;
        bool dailyWon = false;
        bool armed = false;
        bool localTouch = false;
        float startedAt = -1.f;
        float attackAt = 0.f;         // When this play's attacker first has the ball.
        bool attackerTouched = false;
        bool playerTouched = false; // Any touch of this attempt, also after the ball went live.
        defense::ClearAttempt clear;
        struct AttackerRun {
            training::bot_playback::TickClock clock;
            ControllerInput controls{};
            bool followed = false, knocked = false, bumped = false, reported = false;
            bool reacted = false; // Left the recording because the player challenged early.
            int ticks = 0, places = 0;
            float gapSum = 0.f, worstGap = 0.f;
            bool checkedStrike = false;
            bool ballStruck = false; // The recorded shot is live, and these are its last known speed and time.
            training::Position ballVelocity{};
            float ballSeconds = 0.f;
        } attackerRun;
        defense::recorded::Play play; // The clip this attempt uses, already moved.
        bool reacts = false;
        const char* message = "";
        std::chrono::steady_clock::time_point deadline;
    };
    std::optional<DefenseSession> defense_;
    training::question_mark::Runtime questionRuntime_; // The SSL bot. Declared before botMatch_, whose bots think with it.
    struct BotMatchSession {
        struct Seat {
            std::uintptr_t pri{};
            bool bot{};
            int level{};
            training::team_bots::Driver driver;
            // What the SSL bot is told about a car beyond what the others read, and the controls it chose for it.
            training::question_mark::Player reported;
            training::neural_bot::Action command;
            int jumpEnd{-1}, dodgeStart{-1}, demoStart{-1};
            bool jumping{}, dodged{}, doubled{};
        };
        std::string map;
        int rank{}, teamSize{};
        std::uint32_t seed{};
        std::uintptr_t server{}, leaving{}; // The match, and the game it was started from.
        std::chrono::steady_clock::time_point deadline{}, nextJoin{};
        bool live{}, kickoff{}, joined{}, menuSeen{};
        int frame{-1};
        int blueScore{0}, orangeScore{0};
        std::vector<Seat> roster; // In the same order as world.cars.
        training::team_bots::World world;
        std::array<std::int64_t, training::neural_bot::padCount> padRespawnFrames{};
        std::array<training::question_mark::Pilot, 2> pilots; // The SSL bots of each team.
        int liveFrame{};                                      // When this round began.
    };
    std::optional<BotMatchSession> botMatch_;
    void RequestBotMatch(const Settings& settings);
    void UpdateBotMatch();
    void ReadBotMatch(ServerWrapper& server, BallWrapper& ball, int frame);
    void ThinkBotMatch(ServerWrapper& server, int frame);
    void StepBotMatch(CarWrapper& car, ControllerInput& input);
    bool DefenseOwnsReset() const {
        return defense_ && (defense_->kind == DefenseSession::Kind::recorded || defense_->kind == DefenseSession::Kind::bots);
    }
    ascend::DemoGuard playerDemos_;
    training::neural_bot::Model neuralModel_;
    training::megabyte::Model megabyteModel_;
    training::megabyte::Model teamBotModel_; // The one the match ranks were tuned on.
    void Stop(const char* message);
    void UpdatePlaylist(float delta);
    void OnNativeRetry(bool resetFinished);
    void CountManualShotReset();
    void OnGoal(BallWrapper& ball);
    void Finish(Outcome outcome, const char* message, bool showFeedback = true);
    void BlockBall(BallWrapper& ball, training::Position position, training::Position velocity, float delta);
    // The net behind the player is closed in every drill with one goal to score in. Turns the ball back if it gets there.
    std::optional<training::Rebound> BlockClosedNet(BallWrapper& ball, training::Position previous, training::Position position,
        training::Position velocity, float radius, float centerX, float plane);
    void Draw(CanvasWrapper canvas);

    // Shows the "up next" card. While its hold lasts, a placed setup ignores the
    // player's input and session clocks wait. To delay placing the next setup as
    // well, return early from the update while AnnouncementHolding() is true.
    // Game thread only. A second call replaces the current card.
    void AnnounceNext(training::hud::Announcement next) { announcement_.show(std::move(next)); }
    bool AnnouncementHolding() const { return announcement_.holding(); }
    void AnnounceWarmupBlock();
    void UpdateAnnouncement(float delta);
    void TickCountdown(float remaining, int volume);
    void LoadSettings();
    int menuVolumeDefault_ = 100;
    void SaveSettings(const Settings& settings);

    // The UI and game callbacks exchange values here. Game wrappers stay on the
    // game thread, including while the player is in a menu.
    ascend::lab::Session mechanicsLab_{};
    ascend::media::Voice senseiVoice_;
    std::vector<std::uint8_t> labClipPixels_;
    ascend::media::Clip labClip_;                       // The mechanic preview that is on screen.
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> labClipTexture_;
    unsigned labClipWidth_ = 0, labClipHeight_ = 0;
    void ServiceLabRequests();
    void TickLab(float delta);
    void StopLab();
    void StartLab(const ascend::lab::Request& request);
    void ResetLabCar();
    void PlaceLab(ServerWrapper& server, CarWrapper& player);
    bool UpdateSensei(ServerWrapper& server, CarWrapper& player);
    void UpdateLabCopy(ServerWrapper& server, CarWrapper& player);
    void RemoveLabCopy();
    void StepLabPhysics(CarWrapper& car, ControllerInput* input);
    void DriveSensei(ServerWrapper& server, CarWrapper& car, ControllerInput& input);
    void LabBallTouch(CarWrapper& car);
    void LabGoal();
#ifdef ASCEND_LAB_STUDIO
    void FilmCamera();
    void TickLiveTest();
    void StepLiveProbe(CarWrapper& car);
    void InspectLiveBall();
    void TraceLiveTest(CarWrapper& car, const ControllerInput& in);
#endif
    bool LabArenaReady();
    ascend::lab::Buttons LabAnswer() const;
    void ReadLabControls();
    void LabBallCam(std::optional<bool> on);
    void UpdateLabSenseiCamera(uintptr_t cameraAddress);
    void RestoreLabCameraBall(BallWrapper ball);
    void AimLabBallCam(std::chrono::steady_clock::time_point now);
    void LoadLabProgress();
    void SaveLabProgress();
    // The Benchmark. Only the game thread touches the running benchmark; the mutex guards the rest.
    struct BenchmarkRun {
        unsigned id = 0; // Zero when nothing is running.
        training::benchmark::Plan plan;
        std::vector<int> order; // Mechanics in playing order.
        std::size_t step = 0;
        training::benchmark::Run result;
        int done = 0;           // Attempts of this mechanic that have a result.
        training::benchmark::Station station;
        float seconds = 0.f;
        std::array<int, training::benchmark::failKinds> misses{};
        int counted = 0, uncounted = 0;
        std::shared_ptr<training::benchmark::Tracker> tracker; // Watches the attempt on the field.
        bool touched = false;   // The car hit the ball since the last sample.
        bool skipping = false;  // Next Shot ended this attempt, so its setup was not played.
        bool attemptScored = false; // Player scored a goal on the net during this attempt.
        // The attempt that just ended, so Count It and Don't Count can change it.
        struct Last {
            bool open = false, made = false, scored = false;
            std::string id;
            training::benchmark::Fail fail = training::benchmark::Fail::none;
            // As they stood before the attempt, so a changed call can be applied from there.
            training::benchmark::Station station;
            int streak = 0, bestStreak = 0;
        } last;
        float goalWatched = 0.f; // Time since the attempt's goal, so the next setup waits for it.
        bool goalReady = false;  // The round was ready during that wait. The ball may be hit again before it ends.
        int streak = 0, bestStreak = 0; // As the last counted attempt left them.
        int streakRecord = 0;
        bool recordShown = false;
        std::chrono::steady_clock::time_point attemptEnded{};
        // A mechanic the player left part way, to carry on from where they were.
        struct Parked {
            training::benchmark::MechanicResult result;
            training::benchmark::Station station;
            int streak = 0, bestStreak = 0;
        };
        std::vector<std::optional<Parked>> parked; // One per step of order.
        std::vector<bool> finished;                // One per step of order.
        // After an attempt: whether the next one repeats the setup, shown until it starts.
        bool hintShown = false, hintRepeat = false;
        // Intro keybind reminder shown at top-center when a Benchmark starts, fading on the first shot.
        bool introDismissed = false;
        float introAlpha = 0.f;
    };
    // Home offers the saved benchmarks; plan is the builder behind it.
    enum class BenchmarkView { home, plan, history, summary, progress };
    enum class BenchmarkQuit { none, save, discard };
    BenchmarkRun benchmarkRun_;
    std::vector<training::PackShot> benchmarkShots_;
    std::vector<training::ShotEnvelope> benchmarkBounds_;
    std::vector<training::ShotSetup> benchmarkOrder_;
    bool benchmarkPending_ = false;
    std::atomic<BenchmarkQuit> benchmarkQuit_ = BenchmarkQuit::none;
    std::atomic<int> benchmarkJump_ = -1; // A step of the running benchmark the pause menu asked to play next.
    float barrierPace_ = 1.f;             // How fast a moving opening runs for this attempt's setup.
    std::atomic<BenchmarkView> benchmarkView_ = BenchmarkView::home;
    std::atomic_bool openBenchmark_ = false;
    std::recursive_mutex benchmarkMutex_;
    training::benchmark::History benchmarkHistory_;
    training::benchmark::Library benchmarkLegacy_; // Earlier timed tests. Read only.
    std::optional<training::benchmark::Run> benchmarkUnsaved_; // Ended early; waiting for Save or Don't save.
    std::optional<Action> benchmarkNext_;                      // What the player chose instead.
    std::size_t benchmarkShown_ = 0;
    std::vector<BenchmarkView> benchmarkTrail_; // The pages Back returns through.
    int benchmarkEditing_ = -1, benchmarkStats_ = -1, benchmarkDelete_ = -1; // Saved benchmarks.
    bool benchmarkNameOpen_ = false;
    std::string benchmarkName_;
    bool benchmarkReadError_ = false;
    // How each kind of shot has gone in the practice modes. benchmarkMutex_ guards the log, its revision and the plan.
    training::areas::Log areaLog_;
    int areaRevision_ = 0;
    std::optional<std::pair<std::string, int>> openArea_; // The released attempt that has not been decided. Game thread only.
    std::optional<training::benchmark::Plan> practicePlan_; // Played by the next Action::benchmark in place of the builder's plan.
    void OpenAreaAttempt();
    void CloseAreaAttempt(bool made);
    void LoadAreas();
    bool practicing_ = false;        // The benchmark being played, or last played, came from Practice This Next.
    long long practiceRunTime_ = -1; // Its run, so Play Again does not add it to the saved benchmarks.
    struct AreaKey {
        std::size_t runs = 0, custom = 0;
        long long latest = -1;
        int revision = -1;
        bool operator==(const AreaKey&) const = default;
    };
    AreaKey areaKey_;
    std::vector<training::benchmark::AreaScore> areaScores_;
    // How every area has gone, worked out again only when something was played. Call with benchmarkMutex_ held.
    const std::vector<training::benchmark::AreaScore>& AreaScores()
    {
        const auto& runs = benchmarkHistory_.runs;
        const AreaKey now{runs.size(), benchmarkHistory_.custom.size(), runs.empty() ? 0 : runs.back().time, areaRevision_};
        if (now != areaKey_) {
            areaScores_ = training::benchmark::areaScores(runs, areaLog_.areas);
            areaKey_ = now;
        }
        return areaScores_;
    }
    bool weaknessOpen_ = false; // The weakness benchmark's dialog and its choices.
    int weaknessCount_ = training::benchmark::fewestWeaknesses, weaknessAttempts_ = training::benchmark::weaknessAttempts;
    int weaknessKeyboard_ = -1;
    // Share codes. The dialog previews one code for warmups or benchmarks before anything is added.
    bool shareOpen_ = false;
    training::share::Kind shareKind_ = training::share::Kind::warmup;
    std::string shareText_, shareRead_; // What the box holds, and what was last read from it.
    training::share::Problem shareProblem_ = training::share::Problem::none;
    std::optional<training::WarmupRoutine> shareWarmup_;
    std::optional<training::share::Benchmark> shareBenchmark_;
    int shareCopied_ = -1; // The row whose code was just copied, or the row plus 1000 when Windows refused.
    std::chrono::steady_clock::time_point shareCopiedUntil_{};
    int benchmarkPreview_ = -1, benchmarkKeyboard_ = -1; // Preview: -1 until a mechanic is pointed at.
    bool benchmarkQuitOpen_ = false, benchmarkOptionsOpen_ = false;
    int benchmarkGroup_ = -1;            // The category whose mechanics are listed, or none.
    std::string benchmarkDropdown_;      // The open dropdown inside it, or empty.
    int benchmarkBarrierCategory_ = 1;   // The section whose barrier the dialog sets.
    char benchmarkSearch_[48]{};
    bool benchmarkAddOpen_ = false;
    training::benchmark::Custom benchmarkDraft_; // The mechanic being added.
    int benchmarkSettingsEntry_ = -1;    // The mechanic whose own settings dialog is open, or none.
    int benchmarkSettingsCategory_ = -1; // The category whose settings dialog is open, or none.
    bool benchmarkSelectedOnly_ = false; // The builder lists only the picked mechanics.
    int benchmarkSort_ = 0;              // Saved benchmarks: 0 favorites first, 1 recent, 2 by name.
    int benchmarkSelected_ = -1;         // The saved benchmark its home shows; -1 for the one played last.
    std::chrono::steady_clock::time_point benchmarkCountHeld_{}, benchmarkDontHeld_{};
    bool benchmarkCountKeyHeld_ = false, benchmarkDontKeyHeld_ = false, benchmarkCountFired_ = false, benchmarkDontFired_ = false;
    void SetBenchmarkPools();
    // Setups played at least once, for the developer's "tested" rings.
    mutable std::mutex testedMutex_;
    training::TestedShots tested_;
    void MarkTested(std::string_view group, int tier, const training::PackShot& shot);
    float TrialTested(int exercise, int tier) const;
    void SampleBenchmarkAttempt(CarWrapper& car, training::Position position, training::Position velocity, float delta);
    training::benchmark::Tracker* BenchmarkTracker();
    void BenchmarkTouch(CarWrapper& car);
    void PollBenchmarkOverrides(bool countKey, bool dontKey, unsigned buttons, unsigned countMask, unsigned dontMask);
    void OverrideBenchmarkAttempt(bool made);
    void LoadBenchmarks();
    void SaveBenchmarks();
    bool StartBenchmarkMechanic(Settings settings);
    void NextBenchmarkAttempt();
    bool AdvanceBenchmark();
    void CountBenchmarkAttempt(Outcome outcome, int volume);
    void FinishBenchmarkMechanic();
    void JumpToBenchmarkStep(std::size_t step);
    void RecordBenchmarkStep();
    std::optional<training::benchmark::MechanicResult> BenchmarkStepResult(std::size_t step) const;
    void LeaveBenchmark();
    void OpenBenchmarkMenu();
    void TickBenchmarkMenu();
    bool HoldForBenchmark(Action request);
    bool BenchmarkGoal();
    training::benchmark::MechanicResult CurrentBenchmarkResult() const;
    training::benchmark::Run BenchmarkSoFar() const;
    // Saves a run and shows its summary. Called from the game thread and the menu.
    void KeepBenchmarkRun(training::benchmark::Run run)
    {
        std::lock_guard lock(benchmarkMutex_);
        auto& runs = benchmarkHistory_.runs;
        if (practicing_) practiceRunTime_ = run.time;
        runs.push_back(std::move(run));
        if (runs.size() > training::benchmark::maximumRuns) runs.erase(runs.begin());
        benchmarkShown_ = runs.size() - 1;
        benchmarkView_ = BenchmarkView::summary;
        benchmarkTrail_.clear();
        SaveBenchmarks();
    }
    // One level back inside the Benchmark. False on its home screen, where Back leaves the page.
    bool BenchmarkBack()
    {
        std::lock_guard lock(benchmarkMutex_);
        if (benchmarkView_ == BenchmarkView::home) return false;
        benchmarkView_ = benchmarkTrail_.empty() ? BenchmarkView::home : benchmarkTrail_.back();
        if (!benchmarkTrail_.empty()) benchmarkTrail_.pop_back();
        benchmarkDelete_ = -1;
        return true;
    }
    std::mutex uiMutex_;
    std::optional<Action> pending_;
    Settings settings_;
    Progress view_;

    std::atomic_bool menuOpen_ = false;
    // Window callbacks use online status published by the game thread.
    std::atomic_bool menuInputOffline_{false};
    void RefreshMenuInputHook() {
        training::MenuInputHook::setSuppressed(menuInputOffline_.load() && (menuOpen_.load() || menuInputSuppressed_.load()));
        training::MenuInputHook::ensureHooks();
    }
    std::atomic_bool menuInputSuppressed_ = false;
    std::atomic_uint menuViewportButtons_ = 0;
    std::atomic_uint menuViewportObserved_ = 0;
    std::atomic_bool menuWantTextInput_ = false;
    std::atomic_bool menuUsingController_ = false;
    std::atomic_bool lobbyClickOpenRequested_ = false;
    std::atomic_bool gameCursorShown_ = false; // Rocket League's own menu cursor, read on the game thread.
    std::atomic_int menuOpenDevice_ = 0;
    std::atomic_bool resetMenuFocus_ = false;
    std::atomic_bool restoreFreeplaySelectionOnOpen_ = false;
    std::atomic_bool resetArenaScroll_ = false;
    bool warmupBuilderOpen_ = false;
    bool warmupSavePopupOpen_ = false;
    int warmupEditingSlot_ = -1;
    int warmupSelected_ = -1;     // The saved routine the Warmup page shows; -1 for the one played last.
    int warmupBuilderDrill_ = -1; // The drill whose options the builder shows.
    int warmupDragged_ = -1;      // The drill held by the pointer.
    training::TrashHold trashHold_;
    int freestyleShot_ = 0;       // Which of the best shots the Freestyle page shows.
    bool freestyleInfoOpen_ = false;
    int warmupKeyboardBlock_ = -1;
    int freeplayKeyboardDuration_ = -1;
    std::string warmupDraftName_;
    std::atomic_uint menuPadEvents_ = 0;
    std::atomic_bool menuAcceptHeld_ = false;
    std::atomic_bool menuFreePlayAllowed_ = false;
    std::atomic<float> menuFreePlayProgress_ = 0;
    std::atomic<float> menuScrollAxis_ = 0;
    training::MenuPad menuPad_;
    training::MenuFocus menuFocus_;
    enum class MenuPage { home, shooting, defense, groundGame, matchFlow, warmup, daily, freeplay, settings, stats, benchmark, lab, rings, botMatch, replays, freestyle, workshop, aim };
    static constexpr bool tabPage(MenuPage page) {
        return page == MenuPage::settings || page == MenuPage::stats || page == MenuPage::replays;
    }
    // The tabs from left to right. Home stands for Training.
    static std::vector<MenuPage> tabOrder()
    {
        return {MenuPage::home, MenuPage::replays, MenuPage::stats, MenuPage::settings};
    }
    // The Replays tab. ReplayGame.cpp holds the parts that need the game.
    // The Ascend app and the game share the menu's look, and the app can ask for a replay (SharedApp.inl).
    static ascend::MenuLook LookOf(const Settings& settings);
    void ShareMenuLook();
    void UseMenuLook(const ascend::MenuLook& look);
    void TickSharedApp(const Settings& settings, std::chrono::steady_clock::time_point now);
    ascend::SharedMenu sharedMenu_;
    ascend::MenuLook sharedLook_;
    std::chrono::steady_clock::time_point nextSharedRead_{}, menuReadySince_{};
    ascend::replays::View replayView_;
    std::unique_ptr<ascend::replays::Service> replays_;
    static std::filesystem::path TagameFolder();
    // Opens in the view of the named player, when they are in it.
    void PlayReplayFile(const std::filesystem::path& file, float seconds, std::string player);
    void AimReplayCamera();
    void TickReplayReview(const Settings& settings);
    void MarkMistake(bool fromPad);
    std::string MarkHint(const Settings& settings, bool pad);
    struct { std::string file, id; } openedReplay_; // The one Ascend last opened. Its id is known once it plays.
    std::optional<ascend::review::Note> pendingMark_; // Taken where the replay stood. Under uiMutex_.
    std::atomic_bool markSaved_ = false;
    bool markKeyHeld_ = false, markButtonHeld_ = false, markHintShown_ = false;
    struct ReplayAim {
        std::string player;
        std::chrono::steady_clock::time_point until{}, next{};
        std::uintptr_t from = 0; // The replay being left, which must not be aimed instead.
        std::chrono::steady_clock::time_point fromUntil{};
        int held = 0; // Ticks the view has been right.
    };
    std::optional<ReplayAim> replayAim_; // Game thread only.
    float menuTabPosition_ = -1.f;
    std::optional<std::array<int, 3>> menuSurface_;
    double menuSurfaceChangedAt_ = -1.;
    enum class BindingCapture { none, keyboard, controller, restartKeyboard, restartController,
        countKeyboard, countController, dontKeyboard, dontController, mirrorKeyboard, mirrorController,
        markKeyboard, markController };
    static constexpr bool capturesKeyboard(BindingCapture c) {
        return c == BindingCapture::keyboard || c == BindingCapture::restartKeyboard
            || c == BindingCapture::countKeyboard || c == BindingCapture::dontKeyboard || c == BindingCapture::mirrorKeyboard
            || c == BindingCapture::markKeyboard;
    }
    std::atomic<BindingCapture> bindingCapture_ = BindingCapture::none;
    BindingCapture lastBindingCapture_ = BindingCapture::none;
    std::array<bool, training::menuKeys.size()> captureKeysHeld_{};
    uint32_t captureButtonsHeld_ = 0;
    bool captureEscapeHeld_ = false;
    bool captureClearHeld_ = false;
    std::optional<std::chrono::steady_clock::time_point> captureBackSince_;
    std::atomic<float> captureCancelProgress_ = 0.f;
    MenuPage menuPage_ = MenuPage::home;
    MenuPage trainingPage_ = MenuPage::home;
    int homeRow_ = -1; // The mode last opened, so Home can put the focus back on it.
    training::Difficulty lastBarrierDifficulty_ = training::Difficulty::medium;
    training::Difficulty lastFreeplayBarrierDifficulty_ = training::Difficulty::medium;
    std::vector<MenuPage> forwardPages_;
    std::atomic_int sideMouseNavigation_ = 0;
    bool restartKeyHeld_ = false;
    bool notesKeyHeld_ = false;
    bool linesKeyHeld_ = false;
    // Sensei's line editor (SenseiLinesPopup.inl).
    std::atomic_bool openLinesRequested_ = false;
    std::atomic_bool openStandaloneLines_ = false;
    bool linesModalOpen_ = false;
    bool linesStandalone_ = false;
    std::array<float, 4> linesBox_{}; // Left, top, right, bottom of the box being typed in.
    training::ControllerMenuHold restartControllerHold_{.65f};
    std::atomic<float> restartShortcutHoldProgress_ = 0.f;
    std::string restartHint_;
    int restartHintButton_ = 0;
    std::atomic_bool usingController_ = false;
    std::atomic_bool gameUsesPad_ = false; // What the game itself reports, not what the menu was last used with.
    std::atomic_bool playStationGlyphs_ = false;
    std::atomic_bool menuVolumeFocused_ = false;
    training::MovingBarrierMode lastMovingMode_ = training::MovingBarrierMode::movingOpening;
    training::MovingBarrierMode lastFreeplayMovingMode_ = training::MovingBarrierMode::movingOpening;
    float menuLastWidth_ = 920.f;
    float menuLastHeight_ = 780.f;
    bool lobbyIndicatorHovered_ = false;
    bool lobbyClickHeld_ = false;
    std::optional<int> nativeBoostRefCount_;
    std::vector<training::GoalHitPoint> heatmapHits_;
    std::shared_ptr<const std::vector<training::GoalHitPoint>> heatmapSnapshot_;
    PreviousRunHeatmaps previousRunHeatmaps_;
    PreviousRunResults previousRunResults_;
    bool heatmapShotRecorded_ = false;
    std::string flagNotice_;
    std::chrono::steady_clock::time_point flagNoticeUntil_{};
    struct PendingFlag {
        std::vector<std::string> tags;
        std::string description;
    };
    std::atomic_bool openFlagModalOnOpen_ = false;
    std::atomic_bool openIdeasModalOnOpen_ = false;
    std::atomic_bool openChecklistRequested_ = false;
    std::atomic_bool openStandaloneChecklist_ = false;
    std::atomic_bool checklistHoldBlocked_ = false;
    training::ControllerMenuHold checklistControllerHold_{.65f};
    bool checklistLeftTap_ = false;
    bool checklistLeftConsumed_ = false;
    std::atomic<float> l3FlagHoldProgress_ = 0.f;
    std::atomic<float> menuShortcutHoldProgress_ = 0.f;
    // Set by letting go of the menu bind early; the minimized HUDs open while it lasts.
    std::chrono::steady_clock::time_point hudPeekUntil_{};
    std::optional<std::chrono::steady_clock::time_point> l3FlagHoldStarted_;
    bool l3FlagTriggered_ = false;
    bool flagModalOpen_ = false;
    bool flagStandalone_ = false;
    bool ideasModalOpen_ = false;
    std::array<bool, 20> flagTagState_{};
    training::WrappedText flagNote_;
    struct SavedFlag {
        std::string line;
        std::optional<training::ShotFlagEntry> entry;
    };
    std::mutex flagFileMutex_;
    std::vector<SavedFlag> savedFlags_;
    std::vector<std::string> flagFileAtLoad_;
    std::string flagsError_;
    bool previousFlagsTab_ = false;
    std::optional<std::size_t> flagEditing_;
    void LoadFlags();
    bool SaveFlags();
    std::atomic_bool openStandaloneNotes_ = false;
    bool notesStandalone_ = false;
    bool noteSavedThisOpen_ = false;
    double noteSavedAt_ = 0.;
    training::WrappedText ideaNote_;
    enum class NoteKind { fix, implement, unfinished };
    static constexpr std::array noteKindWords{"fix", "implement", "unfinished"};
    static constexpr std::array noteKindNames{"Fix", "Implement", "Unfinished"};
    int notesTab_ = 0;
    std::optional<std::size_t> noteEditing_;
    bool focusNote_ = false;
    // Play Online is held, because it closes the game. The times are UI times, and 0 means not yet.
    struct PlayOnlineHold {
        int frame = -2;
        bool armed = false; // A button that was already down when the page opened never counts.
        double started = 0, sent = 0;
    } playOnlineHold_;
    std::atomic_bool playOnlineRequested_ = false, playOnlineFailed_ = false;
    // Updating also closes the game, so it takes a second press.
    struct UpdatePress { int frame = -2; double asked = 0, sent = 0; } updatePress_;
    std::atomic_bool updateRequested_ = false, updateFailed_ = false;
    std::atomic_bool restoreDailyStreakRequested_ = false;
    struct TrainingNote {
        NoteKind kind;
        std::string text;
        std::string origin; // Menu page or drill it was written from. Empty for older notes.
        bool done = false;  // Checked off by the player: shown struck through until it is removed from the file.
    };
    std::string noteOrigin_;
    training::CursorKeeper cursorKeeper_;
    std::vector<TrainingNote> trainingNotes_;
    bool trainingNotesLoaded_ = false;
    std::string trainingNotesError_;
    void LoadTrainingNotes();
    bool SaveTrainingNotes();
    bool checklistOpen_ = false;
    bool checklistStandalone_ = false;
    std::vector<training::ChecklistItem> checklistItems_;
    std::optional<std::size_t> checklistEditing_;
    bool focusChecklistComment_ = false;
    std::string checklistDraft_;
    std::string checklistError_;
    std::optional<PendingFlag> pendingFlag_;
    std::atomic_bool dismissSummaryRequested_ = false; // Protected by uiMutex_ with pending_.
    bool summaryModalOpen_ = false;
    double summaryOpenedAt_ = 0.;
    float summaryContentHeight_ = 0.f; // Measured last frame, so the window fits its content.
    int sessionAttempts_ = 0;
    int sessionFirstTryGoals_ = 0;
    int sessionUniqueShots_ = 0;
    bool attemptCountedUnique_ = false;
    bool attemptAddedUnique_ = false; // This attempt was the shot's first.
    int sessionBestStreak_ = 0;
    bool timedRecordAnnounced_ = false;
    float sessionMaxSpeedKph_ = 0.f;
    double sessionSpeedSumKph_ = 0.0;
    int sessionSpeedCount_ = 0;
    bool firstTryAvailable_ = true;
    std::vector<training::GoalHitPoint> sessionHeatmapHits_;
    int sessionFloorBounces_ = 0;
    std::array<int, training::aerialShotTypeNames.size()> sessionShotTypes_{};
    double sessionBoostUsedSum_ = 0.0;
    double sessionStartBoostSum_ = 0.0;
    int sessionBoostAttempts_ = 0;
    int unlimitedBoostAttempts_ = 0;
    double unlimitedBoostUsed_ = 0.;
    float attemptPrevBoost_ = 1.f;
    bool attemptBoostTracking_ = false;
    float attemptGoalSpeedKph_ = 0.f;
    int attemptAirborneTouches_ = 0;
    int attemptMaxAirStreak_ = 0;
    int attemptCurAirStreak_ = 0;
    float attemptLastAirTouchTime_ = -10.f;
    bool attemptBackboard_ = false;
    bool attemptMadeBackboardRebound_ = false;
    bool attemptDoubleTap_ = false;
    int attemptFlipResets_ = 0;
    float attemptWheelContactUntil_ = -1.f;
    bool attemptDodgeUnavailable_ = false;
    bool attemptJumped_ = false;
    float attemptResetAt_ = -1.f;
    float timedSessionRemaining_ = 0.f;
    bool timedSessionStarted_ = false;
    bool timedFinalShotActive_ = false;
    bool timedWarnedEnd_ = false;
    std::array<std::array<int, 3>, 3> timedBestGoals_{};
    std::vector<training::SessionHistoryEntry> sessionHistory_;
    std::vector<training::SessionBests> sessionBests_;
    std::shared_ptr<const std::vector<training::SessionBests>> bestsSnapshot_;
    std::vector<training::StatsSession> stats_;
    std::shared_ptr<const std::vector<training::StatsSession>> statsSnapshot_;
    training::activity::Log activity_;
    std::shared_ptr<const std::vector<training::activity::Entry>> activitySnapshot_;
    bool statsReadOnly_ = false;
    bool runInStats_ = false; // The current run is already in the long-term stats.
    // Records as the run began. The live ones move with every goal that beats them.
    std::array<std::array<int, training::goalSlots>, training::recordTierCount> runStartStreaks_{}, runStartSurvival_{};
    std::chrono::steady_clock::time_point shotReleasedAt_{};
    std::chrono::steady_clock::time_point sessionStartedAt_{};
    std::chrono::steady_clock::time_point clockSampledAt_{}; // The last tick, so that paused time can be taken off a run.
    double sessionPlayedSeconds_ = 0.; // Menus, pauses and goal replays do not count.
    double timeAttackElapsed_ = 0.0;
    float timeAttackRemaining_ = 0.f;
    int lastClockTickSecond_ = -1;
    int survivalHearts_ = 0;
    bool survivalRecordShown_ = false;
    struct WarmupRuntime {
        bool active = false;
        bool awaitingSummary = false;
        bool pendingCleanup = false;
        Settings baseSettings;
        Settings currentSettings;
        std::vector<training::WarmupBlock> queue;
        std::size_t index = 0;
        float remaining = 0.f;
        bool warnedEnd = false;
        int totalMinutes = 0;
        int benchmarkGoals = 0;
        int benchmarkAttempts = 0;
        int benchmarkBestStreak = 0;
        std::optional<training::SessionHistoryEntry> pendingHistory;
        double pendingHistorySeconds = 0.0;
        // Next waits here until the field can take the block's first setup.
        std::chrono::steady_clock::time_point advanceDeadline{};
        uintptr_t reloadedFrom = 0;
    };
    WarmupRuntime warmup_;
    training::hud::AnnouncementState announcement_;
    bool dailyActive_ = false;
    double dailyElapsed_ = 0;
    training::DailyMechanics dailyMechanics_{};
    float dailyWheelContactUntil_ = -1;
    bool dailyDodgeUnavailable_ = false;
    bool dailyJumped_ = false;
    float dailyResetAt_ = -1;
    std::vector<DailySlot> dailyPlan_;
    std::size_t dailySlotIndex_ = 0;
    Settings dailyBaseSettings_{};
    int dailyUtcKey_ = 0;
    int dailyBracket_ = 0;
    int dailyPreviewDay_ = 0;
    int dailyPreviewBracket_ = -1;
    int dailyStreak_ = 0;
    int dailyBestStreak_ = 0;
    int detectedRankTier_ = 0;
    int lastCompletedUtcDay_ = 0;
    int lastDailyRestoreUtcDay_ = 0; // UTC date key of the last streak restore, 0 if never used.
    double dailyBestTime_ = 0.0;
    std::chrono::steady_clock::time_point nextMmrPoll_{};
    training::ControllerPoller controllerPoller_;
    bool menuKeyHeld_ = false;
    bool menuEscapeHeld_ = false;
    double menuEscapedAt_ = -1.; // UI time of the last Escape press acted on.
    bool playKeyHeld_ = false;
    training::ControllerMenuHold controllerMenuHold_{.3375f};
    bool mouseBackHeld_ = false;
    bool mouseForwardHeld_ = false;
    int previousMenuKey_ = -1;
    std::array<int, training::controllerButtons.size()> engineControllerKeys_{};
    uintptr_t menuPausedServer_ = 0;
    uintptr_t menuPausedController_ = 0;
    bool openedWhilePaused_ = false;
    bool menuPausedReplay_ = false;
    bool pluginUnpausing_ = false;
    float menuLookScale_ = 1.f;
    float menuLookRightScale_ = 1.f, menuLookUpScale_ = 1.f;
    uintptr_t menuCameraAddress_ = 0;
    POV menuCameraView_{};
    Rotator menuSwivel_{};
    std::string menuCameraState_;
    std::chrono::steady_clock::time_point nextMenuPause_{};
    bool menuWasOpen_ = false;
    std::optional<std::chrono::steady_clock::time_point> menuHoldStarted_;
    std::optional<std::pair<training::Difficulty, training::MovingBarrierMode>> barrierAfterGoal_;
    int previousControllerButton_ = -1;
    bool showBallSpeed_ = false;
    training::MenuPalette hudPalette_ = training::menuPalette(training::defaultAppearance, training::defaultAccent);
    std::chrono::steady_clock::time_point trainingHudOpened_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point trainingHudLastFrame_{};
    float trainingHudExpansion_ = 1.f;
    training::HudCorner hudCorner_ = training::HudCorner::topLeft;
    int blockerColor_ = training::yellowBlockerIndex;
    training::CustomColor customBlockerColor_{};
    std::unique_ptr<ImageWrapper> hudAtlas_, scoreFont_, panelTile_, trailAtlas_, strikerIcon_, doubleIcon_, aerialIcon_, trainingIcon_, customTrainingIcon_, settingsIcon_, keyboardIcon_, mouseIcon_;
    std::unique_ptr<ImageWrapper> groundGameIcon_, offenceIcon_, warmupIcon_, freeplayIcon_;
    std::unique_ptr<ImageWrapper> hudBrandIcon_, hudOffenceIcon_, hudWordmark_;
    std::unique_ptr<ImageWrapper> hudStrikerIcon_, hudDoubleIcon_, hudAerialIcon_, hudGroundIcon_, hudFreeplayIcon_, hudWarmupIcon_, hudLabIcon_;
    std::array<std::unique_ptr<ImageWrapper>, 2> labStick_; // The well and the cap of the Lab's thumbstick.
    std::unique_ptr<ImageWrapper> promptControllerIcon_, promptKeyboardIcon_;
    std::array<std::unique_ptr<ImageWrapper>, 4> senseiFaces_; // Neutral, talking, happy, correcting.
    std::unique_ptr<ImageWrapper> hudPlates_;
    std::unique_ptr<ImageWrapper> trophyIcon_, fireEmojiIcon_, iceEmojiIcon_;
    std::unique_ptr<ImageWrapper> glowDot_, statsIcon_, clockIcon_, historyIcon_, infoIcon_, labIcon_, benchmarkIcon_, hudBenchmarkIcon_, ringsIcon_, hudRingsIcon_, freestyleIcon_, workshopIcon_, hudWorkshopIcon_;
    std::array<std::unique_ptr<ImageWrapper>, 2> stickIcons_;
    std::array<std::unique_ptr<ImageWrapper>, 17> playStationIcons_;
    std::array<std::unique_ptr<ImageWrapper>, 7> rankIcons_;
    std::array<std::unique_ptr<ImageWrapper>, 22> tierIcons_; // Every skill tier, Bronze I first.
    Progress progress_;
    Progress viewStaging_;
    Settings attemptSettings_;
    Settings savedSettings_;
    std::filesystem::path settingsPath_;
    training::SaveWriter saveWriter_;
    training::Dx11BarrierHook dx11Barrier_;
    std::optional<training::GoalTarget> goalTarget_; // Goal Target in the drills: stood afresh for every setup.
    float targetAlong_ = 0.f; // How far round the goal's frame this attempt's stands.
    void PlayKnock(); // The sound of a goal target going over.
    std::string_view barrierDrawStatus_;
    void ReportSaveFailures();
    bool settingsSaveFailed_ = false;
    std::chrono::steady_clock::time_point lastTick_;
    training::Position previousBall_{};
    training::Rectangle hole_{};
    training::Polygon keeperPolygon_{};
    float movingBarrierTime_ = 0.f;
    training::KeeperMotion keeperMotion_{};
    std::mt19937 keeperRng_{std::random_device{}()};
    std::mt19937 varianceRng_{std::random_device{}()};
    bool backboardBarrierActive_ = false;
    int backboardBarrierStartSide_ = 1;
    std::optional<float> backboardBarrierInitialWallDistance_;
    float backboardBarrierTravelSeconds_ = 0.f;
    std::optional<training::Rectangle> BackboardPanel() const;
    bool attemptFloorBounce_ = false;
    training::PackShot attemptShot_{};
    const char* attemptAerialSetupName_ = nullptr;
    const char* attemptShotHint_ = nullptr;
    std::set<std::string> hintedSetups_; // A setup's hint shows on the first attempt at it only.
    std::optional<std::chrono::steady_clock::time_point> hintShownAt_;
    std::vector<training::ShotSetup> shotOrder_;
    std::vector<const training::DeveloperTrialRow*> trialShots_;
    const training::DeveloperTrialRow* activeTrial() const;
    bool hasTrialShots(int exercise, int tier) const;
    int ShootingStartBoost(const Settings& settings) const;
    training::ShotSetup attemptSetup_{};
    std::vector<std::size_t> visitedShots_;
    std::size_t visitedCursor_ = 0;
    struct ShootingCycle {
        training::Playlist playlist;
        std::vector<training::ShotSetup> order;
        std::vector<const training::DeveloperTrialRow*> trialShots;
        std::vector<std::size_t> visited;
        std::size_t cursor;
    };
    std::vector<ShootingCycle> pastCycles_, futureCycles_;
    bool canCrossCycle(training::ShotDirection direction) const;
    bool crossCycle(training::ShotDirection direction);
    std::optional<std::size_t> routeShot(training::ShotDirection direction) const;
    void rememberShot(std::size_t index);
    void UpdateOpening(const Settings& settings);
    std::chrono::steady_clock::time_point playlistStarted_{};
    bool replayGoalSeen_ = false;
    std::optional<training::PackCatalog> catalog_, doubleTapCatalog_, aerialCatalog_;
    const std::optional<training::PackCatalog>& catalogFor(const Settings& settings) const {
        if (settings.aerial()) return aerialCatalog_;
        return settings.doubleTaps() ? doubleTapCatalog_ : catalog_;
    }
    float launchTouchTime_ = 0;
    bool playerTouchedBall_ = false;
    float sampledBallTouchTime_ = 0;
    float sampledBallXSpeed_ = 0;
    float sampledBallYSpeed_ = 0;
    bool airborne_ = false;
    bool doubleTapTouchedAtLastSample_ = false;
    float priorVerticalSpeed_ = 0;
    training::ShotClock shotClock_;
    std::optional<Settings> launchSettings_;
    std::optional<Settings> launchDaily_;
    struct FreeplayRuntime {
        training::freeplay::Session session;
        uintptr_t server;
        uintptr_t ball;
        bool standardGoals = false;
        bool roundStarted = false;
        bool interruptedRound = false;
        bool finalFlight = false;
        bool warnedEnd = false;
        float nativeGameSpeed = 1.f;
        std::optional<std::string> nativeGameSpeedSetting;
        std::chrono::steady_clock::time_point hudOpened = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point hudLastFrame{};
        float hudExpansion = 1.f;
        training::Position lastPosition{};
        std::array<std::chrono::steady_clock::time_point, 2> barrierFeedbackUntil{};
        std::array<int, 2> barrierFeedbackColor{};
    };
    void StopFreeplay();
    bool FreeplayContextValid() const;
    int launchFreeplayWarmupMinutes_ = 0;
    uintptr_t warmupResetServer_ = 0;
    std::chrono::steady_clock::time_point nextBallCircle_{}; // When the circle under the ball is next looked at.
    bool ballCircleLogged_ = false;
    uintptr_t standardArenaFrom_ = 0; // The arena a shot start is leaving because its goals are not standard.
    uintptr_t nativeGoalServer_ = 0;
    std::optional<FreeplayRuntime> freeplay_;
    struct FreeplayArena {
        std::string id, name;
        bool regular;
        bool goalless = false; // A Knockout map: platforms over open ground, with no goals or walls.
    };
    std::shared_ptr<const std::vector<FreeplayArena>> freeplayArenas_;
    std::chrono::steady_clock::time_point nextArenaRead_{};
    bool arenaFavoritesTab_ = false;
    std::vector<std::string> pendingArenaPins_;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> arenaTextures_;
    bool arenaFiltersOpen_ = false;
    // The Workshop page.
    char workshopSearch_[96]{};
    std::string workshopSearched_, workshopSelected_, workshopNotice_, workshopRestingOn_;
    double workshopTypedAt_ = -10., workshopRestedAt_ = 0.;
    bool workshopTabPicked_ = false, workshopInstalledTab_ = false, workshopScrollTop_ = false, workshopDeleteAsked_ = false;
    bool workshopLanding_ = false;
    bool workshopFromWarmup_ = false; // Opened by the warmup builder, so Back returns there.
    bool workshopConfirmed_ = false; // The controller confirmed on the picked map.
    struct WorkshopTexture {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> full, tile;
        float aspect = 1.f;
        int seen = 0;
    };
    std::unordered_map<std::string, WorkshopTexture> workshopTextures_;
    int workshopUploadFrame_ = -1;
    char arenaSearch_[96]{};
    std::optional<Settings> launchFreeplay_;
    bool freeplayMapLoadIssued_ = false;
    std::optional<std::string> freeplayLaunchArena_;
    std::array<std::optional<std::string>, 2> nativeGoalSpeedSettings_;
    void SilenceNativeGoalSpeed(bool active);
    bool FreeplayPlayable() const;
    void MarkFreeplayBarrier(float fieldY, int color);
    bool StartFreeplay(const Settings& settings, int warmupMinutes = 0);
    void UpdateFreeplay(float delta, int volume);
    void FinishFreeplay(int volume);
    // Rings runs in Free Play on an Ascend sky map. The game adapter for training::rings::Session.
    struct RingsRuntime {
        training::rings::Session session;
        uintptr_t server = 0;
        std::string map;                            // The arena the run is flown over.
        float nativeSpeed = 1.f;                    // The game speed to put back afterwards.
        std::optional<training::rings::Vec> last;   // The car's pass point last tick, for the swept ring test.
        training::rings::Vec lastMiddle{};          // And the middle of its hitbox, set along with it.
        std::optional<training::rings::Vec> lastVelocity;
        training::rings::Pose hold{};               // Where the car waits after a touch before it is released.
        std::chrono::steady_clock::time_point releaseAt{};
        bool held = false;
        // The stick guide: where the stick should be and where it is, right and forward. Empty while it is off.
        struct StickGuide { ascend::lab::guide::Stick want, live; bool keys = false; float miss = 0.f; };
        std::optional<StickGuide> stick;
        ascend::lab::ringguide::Coach coach{};
        std::ofstream flightLog{};                  // What the car and stick did, for tuning the guide.
        float flightLogWait = 0.f;
        bool strayed = false;                       // The last reset was for getting too far from the ring.
        std::chrono::steady_clock::time_point feedbackUntil{}, feedbackSeen{}, feedbackAt{};
        training::rings::Event feedback = training::rings::Event::none;
        double feedbackClock = 0.;
        float boost = 100.f;                        // Refill on Ring: the tank as Ascend last set it.
        bool newRecord = false;                     // Classic: a best was beaten at some point this sitting...
        bool streakBest = false;                    // ...and by the run being flown now.
        bool recordEnded = false;                   // The run that just ended had beaten a best.
        int startBest = 0;                          // Classic: the best before the streak being flown.
        std::chrono::steady_clock::time_point noticeUntil{}; // The New Record banner.
        struct BallState {
            uintptr_t actor, effects = 0;
            float scale;
            unsigned long hidden, effectsHidden = 0;
        };
        std::optional<BallState> ballBefore;
        bool ballPlacementLogged = false;
        std::optional<training::rings::Vec> ballCamAim; // Where Ball Cam looked last frame.
        training::rings::Vec ballCamCar{};
        std::chrono::steady_clock::time_point ballCamAt{};
        struct CarState { Vector location, velocity, spin; Rotator rotation; float boost; unsigned long jumped, doubleJumped; };
        std::optional<CarState> beforeReset;        // The car as the game's reset button found it.
        std::chrono::steady_clock::time_point hudOpened = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point hudLastFrame{};
        float hudExpansion = 1.f;
        // Chase Your Best: the run to beat, the one being flown, and the gap at the last ring (below 0 is ahead).
        training::rings::ChaseKey chaseKey{};
        std::optional<training::rings::Ghost> best{};
        training::rings::GhostRecorder recorder{};
        std::optional<double> gap{};
    };
    std::optional<RingsRuntime> rings_;
    training::rings::ChaseBook chaseBook_; // Game thread only. The menu gets the times through Progress.
    std::optional<training::rings::ChaseKey> newCourseAsked_; // New Course was pressed once for this setting. Menu only.
    // Special maps differ in size and shape, so each family has its own room for the course.
    static const training::rings::Arena& RingsRoom(const std::vector<FreeplayArena>* arenas, const std::string& map)
    {
        const bool special = arenas && std::ranges::any_of(*arenas, [&](const FreeplayArena& arena) {
            return !arena.regular && _stricmp(arena.id.c_str(), map.c_str()) == 0;
        });
        return training::rings::arenaFor(map, special);
    }
    // The course the Rings page is set to. None while Random Favorite has not picked a map.
    static std::optional<training::rings::ChaseKey> ChaseSelection(const Settings& settings, const Settings& applied,
                                                                   bool active, const std::vector<FreeplayArena>* arenas)
    {
        if (settings.ringsRandomFavorite && !(active && applied.ringsRandomFavorite)) return std::nullopt;
        const auto& map = settings.ringsRandomFavorite ? applied.ringsArena : settings.ringsArena;
        return training::rings::ChaseKey{training::rings::roomName(RingsRoom(arenas, map)),
                                         settings.ringsOptions.difficulty, settings.ringsOptions.boost};
    }
    void NewRingsCourse(const Settings& settings);
    void ResetChaseRun();
    void SaveChase();
    void LoadChase();
    training::rings::RingColor ringColor_; // Game thread copy of the setting, for drawing.
    std::optional<Settings> launchRings_;
    bool launchRingsWarmup_ = false;
    bool ringsMapLoadIssued_ = false;
    std::chrono::steady_clock::time_point ringsMapRetryAt_{};
    uintptr_t ringsServer_ = 0;     // The Free Play game Rings last ran in. It needs no reload.
    uintptr_t ringsReloadFrom_ = 0; // The game a Rings launch is loading away from.
    bool StartRings(const Settings& settings, bool warmupBlock = false);
    void ApplyRingsBoost(CarWrapper car, training::rings::Boost kind);
    void AdjustRings(const training::rings::Options& options);
    void PlaceRingsCar(const training::rings::Pose& pose);
    void HoldRingsCar(const training::rings::Pose& pose, float seconds);
    void PlaceRingsStart();
    void UpdateRings(float delta, int volume);
    void UpdateRingsStick(CarWrapper& car, float seconds);
    void UpdateRingsBall(uintptr_t cameraAddress);
    void FinishRings(int volume);
    void StopRings();
    void RestoreBallCircle(BallWrapper ball);
    void ShrinkBall(BallWrapper& ball); // To a dot, as Rings and Mechanics Lab hide it.
    float BallRadius(BallWrapper& ball);
    std::uintptr_t shrunkBall_ = 0; // The ball last shrunken, with the size it had before.
    float shrunkBallRadius_ = 0.f;
    std::string shrunkBallMap_;
    void RestartRings();
    void KeepRingsCar();
    void UndoRingsReset();
    bool RingsContextValid() const;
    void SaveRingsRecords();
    void LoadRingsRecords();
    // Freestyle: one setup played over and over for the highest score. The rules are in FreestyleScore.h.
    // Aim Trainer uses the same Free Play lifecycle, grounded launch, reset and ball touch hooks.
    struct FreestyleRuntime {
        std::optional<training::aim::Run> aim;
        float aimCenter = 0, aimPlane = training::blockerY;
        std::chrono::steady_clock::time_point aimMissAt{};
        uintptr_t server = 0, ball = 0, player = 0;
        std::size_t setup = 0;
        training::PackShot shot{};
        float closedPlane = -training::blockerY, closedCenterX = 0.f; // The net behind the player.
        ascend::freestyle::Attempt attempt{};
        ascend::lab::Frame lastFrame{};
        training::FeedStart feed{};
        bool waiting = true;       // The ball is held until the player's first input.
        bool placeNext = false;    // Put the setup back on the next tick.
        bool hit = false;          // The game reported a touch since the last physics step.
        bool save = false, cheer = false;
        float clock = -1.f;        // Physics time of the last step scored.
        unsigned long nativeReplays = 0;
        std::chrono::steady_clock::time_point endedAt{};
        // The HUD. The last go's score stays up until the next one starts.
        struct Line { int id = 0; std::string words; int points = 0; std::chrono::steady_clock::time_point at{}; bool big = false; };
        std::vector<Line> lines;
        std::size_t told = 0, lostTold = 0;
        // The goal replay shows the gains again, each as the ball gets back to where it was earned.
        struct Beat { std::size_t step = 0; Line line; int gain = 0, total = 0; };
        std::vector<Beat> beats;
        std::size_t beat = 0;       // The next one the replay is to show.
        ascend::freestyle::Rerun rerun;
        bool replayStarted = false; // The game said its goal replay began, and has not said it finished.
        bool replaying = false;     // The replay is on screen.
        std::chrono::steady_clock::time_point replayStartedAt{}, replayShownAt{};
        training::Playlist sequence; // The goal and its replay, judged over by the same signs as in the playlists.
        training::Position watched{}; // Where the ball was at the last look for the end of the replay.
        std::chrono::steady_clock::time_point watchedAt{};
        std::size_t placed = 0;      // The setup of the go on the field. The shot buttons move on from it.
        bool skipping = false;       // A shot button was pressed during the goal or its replay.
        bool knock = false, buzz = false; // Sounds waiting to be played.
        std::deque<int> chimes;    // Sound levels still to be played, one for each gain.
        std::chrono::steady_clock::time_point nextChime{};
        int shown = 0, lastScore = 0, runBest = 0, goals = 0, attempts = 0;
        ascend::freestyle::End result = ascend::freestyle::End::none;
        bool newBest = false;
        bool targetHit = false;
        // In the goal replay the target stands again until the replay ball gets to it.
        bool struck = false, replayShort = false; // The go broke it. The replay ball has been seen short of it.
        std::chrono::steady_clock::time_point targetHitAt{};
        std::chrono::steady_clock::time_point hudLastFrame{};
        float hudScore = 0.f;      // The number on screen, counting up to the score.
        bool mirrored = false;     // Setups come from the other side, until Mirror Shot is pressed again.
    };
    std::optional<FreestyleRuntime> freestyle_;
    // Workshop: community maps, played in Free Play. The downloads and the list are in Workshop.h.
    struct WorkshopLaunch {
        std::string id, name;
        std::filesystem::path package;
        bool warmup = false;
        std::uintptr_t from = 0; // The game that was on when the map was asked for.
        bool issued = false, leftReplay = false;
        std::chrono::steady_clock::time_point retryAt{}, readyAt{};
    };
    struct WorkshopRuntime {
        std::string id, name;
        std::filesystem::path package;
        std::string map; // What the game calls it.
        std::uintptr_t server = 0;
        bool leaving = false; // Ascend asked for a normal arena.
        std::string leaveTo;
        bool leaveKeepsSelection = false;
        std::chrono::steady_clock::time_point leaveRetryAt{};
    };
    std::shared_ptr<ascend::workshop::Service> workshopMaps_;
    std::optional<WorkshopLaunch> launchWorkshop_;
    std::optional<WorkshopRuntime> workshop_;
    std::optional<std::pair<Action, std::chrono::steady_clock::time_point>> leavingWorkshop_;
    void StartWorkshopMaps();
    bool OnWorkshopMap() const;
    bool LaunchWorkshop(const std::string& id, bool warmup);
    void WorkshopLaunchFailed(const char* message);
    void SkipWarmupBlock(const char* message);
    void UpdateWorkshopLaunch(std::chrono::steady_clock::time_point now);
    void UpdateWorkshop(std::chrono::steady_clock::time_point now);
    bool LeaveWorkshopFor(Action action, std::chrono::steady_clock::time_point now);
    bool UpdateLeavingWorkshop(std::optional<Action>& request, std::chrono::steady_clock::time_point now);
    void FinishWorkshopBlock(int volume);
    std::optional<Settings> launchFreestyle_;
    bool freestyleMapLoadIssued_ = false, freestyleStandardIssued_ = false;
    bool launchingAim_ = false;
    bool StartFreestyle(const Settings& settings, bool fromWarmup = false);
    void FinishAim(int volume);
    void CountAimShot();
    void UpdateAim(float delta, int volume);
    void ResetAim();
    void StopFreestyle();
    void UpdateFreestyle(int volume);
    bool FreestyleReplaying();
    bool FreestyleAfterGoal() const; // In the goal or its replay, where a shot button skips to what it asks for.
    void BeginFreestyleGoal();
    void WatchFreestyleGoal();
    void EndFreestyleReplay();
    void FollowFreestyleReplay(bool finished);
    BallWrapper FreestyleReplayBall();
    void LaunchFreestyleMode(const Settings& settings, bool aim);
    void UpdateFreestyleLaunch();
    void StepFreestyle(CarWrapper& car, ControllerInput* input);
    void ShowFreestyleStep(ascend::freestyle::End end);
    void StrikeFreestyleTarget();
    void MirrorFreestyle();
    void PlaceFreestyle();
    void HoldFreestyleBall(BallWrapper& ball);
    void LaunchFreestyle(CarWrapper& car, BallWrapper& ball);
    void ChooseFreestyleSetup(std::size_t setup);
    void StepFreestyleSetup(training::ShotDirection direction);
    void RestartFreestyle();
    void PoseFreestyleCar(CarWrapper& car);
    void FreestyleGoal();
    bool FreestyleContextValid() const;
    void SaveFreestyleRecords();
    void LoadFreestyleRecords();
    std::optional<Settings> launchWarmup_;
    std::optional<Settings> startAfterGoal_;
    std::chrono::steady_clock::time_point launchDeadline_{};
    std::chrono::steady_clock::time_point launchWatch_{}; // When the last Play was pressed, until something is running.
    std::chrono::steady_clock::time_point nextUnpause_{};
    Outcome lastHudShotResult_ = Outcome::ready;
    std::chrono::steady_clock::time_point hudShotResultUntil_{};
    float fieldSign_ = 1;
    float goalPlane_ = training::blockerY;
    float goalCenterX_ = 0;
    float closedGoalPlane_ = -training::blockerY;
    float closedGoalCenterX_ = 0;
    bool blueGoal_ = false;
    uintptr_t serverAddress_ = 0;
    uintptr_t ballAddress_ = 0;
    float ballRadius_ = training::standardRadius;
    bool retryPending_ = false;
    unsigned nativeResetDepth_ = 0;
    bool nativeRetryPlaced_ = false;
    bool waitingForInput_ = false;
    int attemptStartBoost_ = 100;
    bool triedReadyUp_ = false;
    training::FeedStart feedStart_;
    const char* feedCheck_ = "placed";
    std::chrono::steady_clock::time_point feedPlacedAt_{};
    std::chrono::steady_clock::time_point nextFeedCheck_{};
    bool feedInputHookSeen_ = false;
    bool stuckFeedLogged_ = false;
    float nearestGoalDistance_ = 0.f; // How close to the net this attempt's ball has been since the player hit it.
    std::chrono::steady_clock::time_point nextReplaySkip_{};
    void ForceSkipActiveReplay();
    int lastBarrierPhysicsFrame_ = -1;
    std::string menuHint_;
    int menuHintButton_ = 0;
    struct ShotBinding {
        int key;
        std::string name;
        std::optional<training::ShotDirection> direction;
        bool held;
        bool mirror = false; // Flips the setup. With neither this nor a direction it resets the shot.
        std::uint32_t pad = 0; // A Mirror Shot button set in Settings, triggers included.
        std::chrono::steady_clock::time_point pressedAt{};
    };
    std::uint32_t runRestartMask_ = 0; // The held button that restarts a Time Attack or Survival run.
    std::vector<ShotBinding> shotBindings_;
    std::vector<std::pair<std::string, std::string>> freePlayBindings_;
    std::vector<std::pair<std::string, std::string>> menuSuppressedBindings_;
    std::vector<std::pair<std::string, std::string>> aerialNextBindings_;
    RBState freePlayBallState_{};
    unsigned long freePlayBallHidden_ = 0;
    float freePlayBallScale_ = 0.f;
    bool freePlayBindsHeld_ = false; // Rings or Mechanics Lab switched them off.
    uintptr_t freePlayCommandBall_ = 0;
    RBState menuCommandCarState_{};
    uintptr_t menuCommandCar_ = 0;
    RBState defenseAttackerState_{};
    uintptr_t defenseAttackerCar_ = 0;
    unsigned int freePlayCommandDepth_ = 0;
    std::optional<training::ShotDirection> navigation_;
    bool shotBindingsStale_ = true;
    bool holdLocalInput_ = false; // The waiting setup can't start yet, so the car stays put with the ball.
    training::HeldBoost heldBoost_; // Game thread only.
    training::KeyIndexCache engineKeyIndices_;
    int EngineKeyIndex(const std::string& name);
    void WarmKeyIndices();
    void RefreshStaleShotBindings();
};
