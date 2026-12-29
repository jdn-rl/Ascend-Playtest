// Renders the in-game HUD through the real GoalOverlay.cpp on a software canvas.
// Usage: hud_review_check <output-dir> <assets-dir>
#include "HudCanvasStub.h"
#include "BoardGlyphs.h"
#include "ScoreGlyphs.h"
#include "HudLayout.h"
#include "AscendTraining.h"

#include <iostream>
#include <functional>

// Plugin lifecycle and game queries live in AscendTraining.cpp, which needs the running game.
void AscendTraining::onLoad() {}
void AscendTraining::onUnload() {}
void AscendTraining::Render() {}
void AscendTraining::PlayKnock() {} // No sound in the review.
std::string AscendTraining::GetMenuName() { return {}; }
std::string AscendTraining::GetMenuTitle() { return {}; }
void AscendTraining::SetImGuiContext(uintptr_t) {}
bool AscendTraining::ShouldBlockInput() { return false; }
bool AscendTraining::IsActiveOverlay() { return false; }
void AscendTraining::OnOpen() {}
void AscendTraining::OnClose() {}
bool AscendTraining::OnWorkshopMap() const { return workshop_.has_value() && InPractice(); }
bool AscendTraining::InPractice() const { return hudstub::world().inFreeplay && !hudstub::world().inReplay; }
bool AscendTraining::CanDrawGameplay() const { return InPractice() && !hudstub::world().paused; }
std::optional<training::Rectangle> AscendTraining::BackboardPanel() const { return {}; }
const training::DeveloperTrialRow* AscendTraining::activeTrial() const { return nullptr; }
training::benchmark::MechanicResult AscendTraining::CurrentBenchmarkResult() const
{
    const int index = benchmarkRun_.order.at(benchmarkRun_.step);
    training::benchmark::MechanicResult result{training::benchmark::entries().at(index).id};
    result.tier = benchmarkRun_.plan.tierFor(index);
    return result;
}
std::optional<training::benchmark::MechanicResult> AscendTraining::BenchmarkStepResult(std::size_t) const { return {}; }
bool AscendTraining::FreeplayPlayable() const { return CanDrawGameplay(); }
void training::Dx11BarrierHook::submit(GoalBarrierScene scene) { hudstub::world().ringsSent = static_cast<int>(scene.rings.size()); hudstub::world().linesSent = static_cast<int>(scene.lines.size()); hudstub::world().solidsSent = static_cast<int>(scene.solids.size()); hudstub::world().cutoutSent = scene.cutout.has_value(); }
void training::Dx11BarrierHook::clear() { hudstub::world().ringsSent = hudstub::world().linesSent = hudstub::world().solidsSent = 0; hudstub::world().cutoutSent = false; }
bool training::Dx11BarrierHook::isReady() const { return hudstub::world().arenaReady; }
std::string_view training::Dx11BarrierHook::stage() const { return "hud review"; }
void CVarManagerWrapper::log(std::string) {}
struct ImFontAtlas {};

using Clock = std::chrono::steady_clock;

struct UiReviewRunner {
    AscendTraining p;
    std::filesystem::path out;

    explicit UiReviewRunner(std::filesystem::path dir) : out(std::move(dir))
    {
        auto& w = hudstub::world();
        static char wrapper[4096]{};
        p.gameWrapper = std::shared_ptr<GameWrapper>(reinterpret_cast<GameWrapper*>(wrapper), [](GameWrapper*) {});
        const auto load = [&](const char* name) { return std::make_unique<ImageWrapper>(w.assets / name, true, false); };
        p.hudAtlas_ = load(training::board::enabled ? training::board::atlas::filename : "PowerShotsHUD.png");
        p.scoreFont_ = load(training::score::atlas::filename);
        p.hudPlates_ = load("BetterTrainingHudPlates.png");
        p.glowDot_ = load("AscendGlow.png");
        p.hudBrandIcon_ = load("AscendHud.png");
        p.hudWordmark_ = load("AscendWordmarkHud.png");
        p.hudStrikerIcon_ = load("StrikerHud.png");
        p.hudDoubleIcon_ = load("DoubleTapsHud.png");
        p.hudAerialIcon_ = load("AerialShotsHud.png");
        p.hudGroundIcon_ = load("GroundGameHud.png");
        p.hudOffenceIcon_ = load("BetterTrainingOffenceHud.png");
        p.hudFreeplayIcon_ = load("FreeplayHud.png");
        p.hudWarmupIcon_ = load("WarmupHud.png");
        p.hudRingsIcon_ = load("Rings.png");
        p.hudWorkshopIcon_ = load("Workshop.png");
        p.hudBenchmarkIcon_ = load("BetterTrainingBenchmark.png");
        p.trophyIcon_ = load("BetterTrainingTrophy.png");
        p.fireEmojiIcon_ = load("BetterTrainingFireEmoji.png");
        p.playStationIcons_[2] = load("KenneyPlayStation/playstation5_button_options.png");
    }

    void accent(int index) { p.hudPalette_ = training::menuPalette(training::defaultAppearance, index); }
    void christmas()
    {
        p.hudPalette_ = training::menuPalette(training::defaultAppearance, training::yellowAccent, {}, true);
    }
    void expand(float amount)
    {
        const auto now = Clock::now();
        p.trainingHudExpansion_ = amount;
        p.trainingHudOpened_ = amount >= .5f ? now : now - std::chrono::minutes(2);
        p.trainingHudLastFrame_ = now;
        if (p.freeplay_) {
            p.freeplay_->hudExpansion = amount;
            p.freeplay_->hudOpened = p.trainingHudOpened_;
            p.freeplay_->hudLastFrame = now;
        }
    }
    void reset()
    {
        auto& w = hudstub::world();
        w.paused = w.inReplay = false;
        w.inFreeplay = w.inGame = true;
        p.freeplay_.reset();
        p.rings_.reset();
        p.workshop_.reset();
        p.freestyle_.reset();
        p.defense_.reset();
        p.dailyActive_ = false;
        p.announcement_.dismiss();
        p.progress_.noticeUntil = {};
        p.restartHint_ = "Restart R";
        p.warmup_ = {};
        p.benchmarkRun_ = {};
        p.attemptSettings_ = {};
        p.attemptSettings_.difficulty = training::Difficulty::fullGoal;
        p.progress_ = {};
        p.progress_.playlist.start(44);
        p.progress_.goals = 11;
        p.progress_.streak = 4;
        p.progress_.outcome = AscendTraining::Outcome::running;
        p.hudShotResultUntil_ = {};
        p.sessionAttempts_ = 19;
        p.sessionFirstTryGoals_ = 7;
        p.serverAddress_ = 1;
        p.waitingForInput_ = false;
        p.timedSessionRemaining_ = 142.f;
        p.timedFinalShotActive_ = false;
        p.timeAttackRemaining_ = 24.f;
        p.survivalHearts_ = 2;
        p.menuShortcutHoldProgress_ = 0.f;
        p.menuHint_ = "F4";
        p.menuHintButton_ = 0;
        p.hudCorner_ = training::HudCorner::topLeft;
        accent(1);
        expand(1.f);
    }
    void timed() { p.attemptSettings_.mode = 1; }
    void benchmark()
    {
        p.attemptSettings_.benchmark = true;
        p.attemptSettings_.exercise = training::Exercise::doubleTaps;
        p.benchmarkRun_.id = 1;
        p.benchmarkRun_.order = {0, 3, 6};
        p.benchmarkRun_.step = 1;
        p.benchmarkRun_.done = 6;
        p.benchmarkRun_.streakRecord = 5;
        p.progress_.playlist.start(10);
        p.progress_.playlist.select(6);
        p.progress_.goals = 4;
        p.sessionAttempts_ = 6;
    }
    void warmup()
    {
        p.warmup_.active = true;
        for (int target : {6, 0, 1, 2}) {
            training::WarmupBlock block;
            block.target = target;
            block.minutes = target == 6 ? 5 : 3;
            p.warmup_.queue.push_back(block);
        }
        p.warmup_.index = 1;
        p.warmup_.remaining = 101.f;
    }
    void defense(AscendTraining::DefenseSession::Kind kind)
    {
        auto& d = p.defense_.emplace();
        d.kind = kind;
        d.bots = kind == AscendTraining::DefenseSession::Kind::bots;
        d.server = 1;
        d.phase = AscendTraining::DefenseSession::Phase::playing;
        d.startedAt = 0.f;
        d.saves = 6;
        d.order.resize(12);
        d.playlist.start(12);
    }
    void freeplay(int minutes)
    {
        p.progress_.playlist.stop();
        training::freeplay::Options options;
        options.mode = minutes ? training::freeplay::Mode::timed : training::freeplay::Mode::unlimited;
        options.minutes = std::max(1, minutes);
        p.freeplay_.emplace(AscendTraining::FreeplayRuntime{
            .session = training::freeplay::Session{options, {{{0.f, 5120.f}, {0.f, -5120.f}}}, 1}, .server = 1, .ball = 1});
        p.freeplay_->session.advance(72.4, true);
    }
    void frame()
    {
        hudstub::world().clear();
        p.Draw(CanvasWrapper{0});
    }
    void shot(const std::string& name) { frame(); hudstub::world().save(out / (name + ".png")); }
    void crop(const std::string& name, int x, int y, int w, int h, int zoom = 2)
    {
        frame();
        hudstub::world().save(out / (name + ".png"), x, y, w, h, zoom);
    }
    int run();
};

#include "HudReviewScenes.inl"

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    hudstub::world().assets = argv[2];
    std::filesystem::create_directories(argv[1]);
    return UiReviewRunner{argv[1]}.run();
}
