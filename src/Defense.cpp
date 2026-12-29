#include "Performance.h"
#include "BotPlayback.h"
#include "Defense.h"
#include "bakkesmod/core/bot_loadout_structs.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/BoostWrapper.h"
#include "DefenseReach.h"
#include "DefenseReplayShots.h"
#include "DefenseTakes.h"
#include "DefenseTrack.h"
#include "DemoGuard.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/PrimitiveComponentWrapper.h"
#include "AscendTraining.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "bakkesmod/wrappers/AIControllerWrapper.h"
#include "bakkesmod/wrappers/ArrayWrapper.h"
#include "bakkesmod/wrappers/CanvasWrapper.h"
#include "bakkesmod/wrappers/Engine/UnrealStringWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ServerWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ReplayDirectorWrapper.h"
#include "bakkesmod/wrappers/ReplayServerWrapper.h"
#include "bakkesmod/wrappers/GameObject/BallWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarWrapper.h"
#include "bakkesmod/wrappers/GameObject/FXActorWrapper.h"
#include "bakkesmod/wrappers/GameObject/GoalWrapper.h"

namespace {
constexpr float rotationUnit = std::numbers::pi_v<float> / 32768;
constexpr int fennecBody = 4284;
constexpr int octaneBody = 23;
// Body, wheels, boost and goal explosion from ranked replay loadouts.
struct Appearance { int body, wheels, boost, explosion; };
constexpr std::array<Appearance, 6> appearances{{
    {octaneBody, 376, 63, 1903}, {fennecBody, 363, 11631, 12087},
    {octaneBody, 2819, 32, 1907}, {fennecBody, 1580, 5867, 11495},
    {octaneBody, 386, 63, 2817}, {fennecBody, 386, 32, 7732}
}};

Vector gameVector(training::Position p) { return {p.x, p.y, p.z}; }

bool matchesPracticeBot(PlayerReplicationInfoWrapper pri, uintptr_t knownPri, int shirt)
{
    if (!pri) return false;
    if (knownPri && pri.memory_address == knownPri) return true;
    return pri.GetbBot() && pri.GetPlayerName().ToString() == "player " + std::to_string(shirt);
}

void placeRecordedDefender(CarWrapper& car, const defense::recorded::Sample& s, bool release, bool mirrored)
{
    auto pos = s.pos;
    auto vel = release ? s.vel : training::Position{};
    auto ang = release ? s.angVel : training::Position{};
    auto q = s.quat;
    if (mirrored) {
        pos.x = -pos.x;
        vel.x = -vel.x;
        ang.y = -ang.y;
        ang.z = -ang.z;
        q = training::mirrorQuatX(q);
    }
    const Quat gameQ{q.w, q.x, q.y, q.z};
    car.Stop();
    car.SetLocation(gameVector(pos));
    car.SetCarRotation(QuatToRotator(gameQ));
    car.SetAngularVelocity(gameVector(ang), false);
    car.SetVelocity(gameVector(vel));
}

// Submit pose and velocity together so physics can advance between replay samples.
void placeMotion(RBActorWrapper& actor, const training::bot_playback::Motion& m)
{
    auto state = actor.GetRBState();
    state.Location = gameVector(m.position);
    state.LinearVelocity = gameVector(m.velocity);
    state.AngularVelocity = gameVector(m.angularVelocity);
    state.Quaternion = Quat{m.rotation.w, m.rotation.x, m.rotation.y, m.rotation.z};
    state.bSleeping = false;
    state.bNewData = true;
    actor.SetPhysicsState(state);
}

void playRecordedBall(BallWrapper& ball, const defense::recorded::Sample* track, std::size_t count,
                      float seconds, bool held, bool mirrored)
{
    if (!track || count == 0) return;
    const auto* end = track + count;
    const auto* next = std::upper_bound(track, end, seconds,
        [](float time, const auto& sample) { return time < sample.time; });
    const auto& b = count == 1 ? *track : *std::clamp(next, track + 1, end - 1);
    const auto& a = count == 1 ? *track : *(&b - 1);
    const float u = count == 1 ? 0.f : std::clamp((seconds - a.time) / std::max(1e-5f, b.time - a.time), 0.f, 1.f);
    const auto mix = [u](training::Position p, training::Position q) {
        return training::Position{p.x * (1.f - u) + q.x * u, p.y * (1.f - u) + q.y * u, p.z * (1.f - u) + q.z * u};
    };
    training::bot_playback::Motion m{mix(a.pos, b.pos), {}, {}, training::slerpQuatShortest(a.quat, b.quat, u)};
    if (!held) {
        m.velocity = mix(a.vel, b.vel);
        m.angularVelocity = mix(a.angVel, b.angVel);
    }
    if (mirrored) {
        m.position.x = -m.position.x;
        m.velocity.x = -m.velocity.x;
        m.angularVelocity.y = -m.angularVelocity.y;
        m.angularVelocity.z = -m.angularVelocity.z;
        m.rotation = training::mirrorQuatX(m.rotation);
    }
    placeMotion(ball, m);
}

void placeGroundCar(CarWrapper& car, float x, float y, float targetX, float targetY, float speed, float sign)
{
    const float angle = std::atan2((targetY - y) * sign, (targetX - x) * sign);
    car.Stop();
    car.SetLocation({x * sign, y * sign, 17});
    car.SetCarRotation({0, static_cast<int>(angle / rotationUnit), 0});
    car.SetAngularVelocity({}, false);
    car.SetVelocity({speed * std::cos(angle), speed * std::sin(angle), 0});
    car.SetbJumped(0);
    car.SetbDoubleJumped(0);
    car.SetbOnGround(1);
}

struct GroundSetup {
    const char* name;
    float carX, carY, carVX, carVY, carYawDeg;
    float ballX, ballY, ballZ;
    float ballVX, ballVY, ballVZ;
    float defX, defY, defVX, defVY, defYawDeg;
    int realisticBoost;
    int defenderBoost;
};

// Replay-mined ranked 1v1 Ground Game openings verified in RocketSim 2.2.1 (research/ground_setups_mined.json).
constexpr std::array<GroundSetup, 10> groundSetups{{
    {"pop-to-catch (Gold)", -1762.8f, -2948.6f, 459.1f, 359.4f, 35.27f, -1712.7f, -2633.6f, 212.3f, 507.5f, 303.6f, 128.1f, -1925.9f, 932.4f, 763.9f, -145.8f, -10.81f, 100, 100},
    {"corner breakout (Grand Champion)", -2924.8f, -4369.0f, -330.2f, 492.5f, 123.83f, -3227.8f, -3820.7f, 133.3f, 348.2f, 227.6f, -100.6f, -3633.4f, -343.7f, -282.7f, -2269.0f, -98.12f, 22, 100},
    {"slow catch (Bronze)", 3643.7f, 3704.0f, -293.9f, 1298.7f, 105.10f, 3408.9f, 4063.7f, 175.2f, -169.0f, 386.5f, 134.4f, 411.7f, 4541.7f, 0.8f, -1.4f, 30.29f, 22, 36},
    {"midfield carry (Champion)", -828.0f, -826.1f, 762.6f, 202.7f, 19.82f, -1408.4f, -509.7f, 325.9f, 1737.9f, -174.2f, -144.1f, -1410.5f, 1462.6f, 1901.5f, 314.2f, 5.21f, 38, 32},
    {"bounce dribble (Silver)", 3694.6f, -3305.1f, -258.1f, 725.9f, 110.85f, 3590.9f, -2867.2f, 409.0f, -391.6f, 121.7f, -206.7f, 3529.7f, 1185.3f, -803.7f, 963.8f, 129.77f, 100, 100},
    {"bounce dribble (Supersonic Legend)", 1966.7f, 63.2f, -966.7f, 84.9f, 174.98f, 1895.7f, 699.9f, 342.4f, -898.8f, -218.2f, -128.5f, 1700.7f, 4059.2f, 188.2f, 1003.0f, 80.83f, 100, 37},
    {"pressured pickup (Platinum)", -1475.7f, -728.7f, -1263.8f, 964.2f, 142.66f, -1878.3f, -670.0f, 119.4f, -1057.7f, 795.4f, 100.7f, -1378.0f, -8.2f, -2234.7f, 544.1f, 165.55f, 67, 7},
    {"pressured pickup (Diamond)", -1242.9f, -2623.3f, 552.3f, -1288.4f, -67.16f, -1345.5f, -2935.3f, 93.5f, 616.8f, -1053.2f, -248.0f, -1702.8f, -2389.9f, 75.2f, -1273.9f, -90.10f, 0, 12},
    {"loose clear recovery (Diamond)", 3119.7f, -3647.8f, 66.6f, 845.1f, 87.28f, 3302.2f, -3153.3f, 150.0f, -626.5f, 395.4f, 213.5f, 3619.7f, -867.1f, 72.7f, 2298.8f, 88.19f, 100, 4},
    {"rolling possession (Gold)", -1553.0f, 2470.9f, -1265.1f, -1006.4f, -144.93f, -2233.0f, 2523.4f, 93.2f, -405.9f, -347.9f, 0.0f, -1301.1f, 3922.3f, -1603.7f, 929.0f, 149.68f, 2, 0},
}};

constexpr GroundSetup offenseRoll{
    "Slow Roll", -300.f, -2200.f, 0.f, 650.f, 90.f, -300.f, -1570.f, 93.15f,
    0.f, -280.f, 0.f, -100.f, 2400.f, -47.8f, -948.8f, -92.88f, 45, 35
};

constexpr GroundSetup advancedOffenseRoll{
    "Slow Roll", -300.f, -2200.f, 0.f, 650.f, 90.f, -300.f, -1570.f, 93.15f,
    0.f, -280.f, 0.f, -950.f, 4200.f,
    67.1661f, -596.2287f, -83.5726f, 45, 35
};

training::neural_bot::Vec3 toNeuralVec(Vector v) { return {v.X, v.Y, v.Z}; }

training::neural_bot::Physics toNeuralPhysics(const RBState& state)
{
    return {toNeuralVec(state.Location), toNeuralVec(state.LinearVelocity), toNeuralVec(state.AngularVelocity)};
}

training::neural_bot::Car buildNeuralCar(CarWrapper& car)
{
    training::neural_bot::Car out{};
    // A spawned Free Play bot can have zero actor velocity while its rigid body is moving.
    const auto state = car.GetCurrentRBState();
    const Vector fwd = RotateVectorWithQuat(Vector{1, 0, 0}, state.Quaternion);
    const Vector up = RotateVectorWithQuat(Vector{0, 0, 1}, state.Quaternion);
    out.physics = toNeuralPhysics(state);
    out.forward = toNeuralVec(fwd);
    out.up = toNeuralVec(up);
    if (auto boost = car.GetBoostComponent()) {
        out.boost = std::clamp(boost.GetPercentBoostFull(), 0.f, 1.f);
    } else {
        out.boost = 0.5f;
    }
    out.onGround = car.AnyWheelTouchingGround() || car.IsOnGround();
    out.hasFlip = car.HasFlip() != 0;
    out.isDemoed = car.GetbDeleteMe() != 0;
    return out;
}

template <class Command>
void applyNeuralCommand(const Command& cmd, ControllerInput& input, bool dodges)
{
    input.Throttle = cmd.throttle;
    input.Steer = cmd.steer;
    input.Pitch = cmd.pitch;
    input.Yaw = cmd.yaw;
    input.Roll = cmd.roll;
    input.Jump = cmd.jump ? 1 : 0;
    if (cmd.jump && dodges) {
        // Both action tables carry the side dodge in roll when jump zeros yaw.
        input.DodgeForward = -cmd.pitch;
        input.DodgeStrafe = std::clamp(cmd.yaw + cmd.roll, -1.f, 1.f);
    }
    input.ActivateBoost = input.HoldingBoost = cmd.boost ? 1 : 0;
    input.Handbrake = cmd.handbrake ? 1 : 0;
}

// A car over a pad without full boost takes it.
void notePads(std::array<std::int64_t, training::neural_bot::padCount>& respawns, std::int64_t frame, CarWrapper& car)
{
    const auto loc = car.GetLocation();
    if (loc.Z > 115.f) return;
    float boostFrac = 0.f;
    if (auto comp = car.GetBoostComponent()) boostFrac = comp.GetPercentBoostFull();
    if (boostFrac >= 0.99f) return;
    for (std::size_t i = 0; i < training::neural_bot::padCount; ++i) {
        if (frame < respawns[i]) continue;
        const auto& pad = training::neural_bot::boostLocations[i];
        const bool bigPad = pad.z > 71.f;
        const float radius = bigPad ? 165.f : 125.f;
        const float dx = loc.X - pad.x;
        const float dy = loc.Y - pad.y;
        if (dx * dx + dy * dy <= radius * radius) {
            // The 120 Hz cooldown continues between observations at every rank.
            respawns[i] = frame + (bigPad ? 1200 : 480);
        }
    }
}

void updatePadRespawns(std::array<std::int64_t, training::neural_bot::padCount>& respawns,
                       std::int64_t frame, CarWrapper& player, CarWrapper& defender)
{
    notePads(respawns, frame, player);
    notePads(respawns, frame, defender);
}

void fillGroundObservation(ground_game::Observation& obs, CarWrapper& defender, CarWrapper& player,
                           BallWrapper& ball, float defenderBoost)
{
    const auto dState = defender.GetCurrentRBState();
    const auto pState = player.GetCurrentRBState();
    const auto bState = ball.GetCurrentRBState();
    const auto dPos = dState.Location;
    const auto dVel = dState.LinearVelocity;
    const Vector fwd = RotateVectorWithQuat(Vector{1, 0, 0}, dState.Quaternion);
    const Vector up = RotateVectorWithQuat(Vector{0, 0, 1}, dState.Quaternion);
    const auto pPos = pState.Location;
    const auto pVel = pState.LinearVelocity;
    const auto bPos = bState.Location;
    const auto bVel = bState.LinearVelocity;
    obs.car = {dPos.X, dPos.Y, dPos.Z};
    obs.carVelocity = {dVel.X, dVel.Y, dVel.Z};
    obs.forward = {fwd.X, fwd.Y, fwd.Z};
    obs.up = {up.X, up.Y, up.Z};
    obs.attacker = {pPos.X, pPos.Y, pPos.Z};
    obs.attackerVelocity = {pVel.X, pVel.Y, pVel.Z};
    obs.ball = {bPos.X, bPos.Y, bPos.Z};
    obs.ballVelocity = {bVel.X, bVel.Y, bVel.Z};
    obs.yawRate = dState.AngularVelocity.Z;
    obs.boost = defenderBoost;
    obs.goalSign = 1;
    obs.grounded = defender.GetbOnGround() ? 1 : 0;
}

bool standardSoccar(ServerWrapper& server, float radius)
{
    auto goals = server.GetGoals();
    if (goals.Count() != 2) return false;
    auto first = goals.Get(0), second = goals.Get(1);
    if (!first || !second) return false;
    const auto a = first.GetWorldFrontCenter();
    const auto b = second.GetWorldFrontCenter();
    return a.Y * b.Y < 0 && std::abs(std::abs(a.Y) - 5120.f) < 200.f && std::abs(std::abs(b.Y) - 5120.f) < 200.f
        && std::abs(a.X) < 100.f && std::abs(b.X) < 100.f && (radius == 0 || (radius >= 80 && radius <= 105));
}

}

// Writes the answer down and goes on to the next attack.
void AscendTraining::JudgeAttack(bool keep)
{
    if (!defense_ || !defense_->review || !defense_->play.clip) return;
    std::ofstream out(settingsPath_.parent_path() / defense::candidates::verdictFileName, std::ios::app);
    out << defense_->play.clip->id << (keep ? " keep\n" : " reject\n");
    out.flush();
    if (!out) {
        gameWrapper->Toast("Defense", "Couldn't save the answer. Try again.");
        return;
    }
    if (defense_->playlist.shot() + 1 >= defense_->playlist.count()) {
        gameWrapper->Toast("Defense", "That was the last new attack at this difficulty.");
        StopDefense();
        return;
    }
    defense_->resumeRequested = true;
    NavigateDefense(training::ShotDirection::next);
}

void AscendTraining::RequestDefense(bool bots, int tier, bool test, int focus, bool review)
{
    if (!training::developerFeaturesEnabled()) return;
    if (InOnlineMatch()) {
        gameWrapper->Toast("Defense", "Leave the online match to start Defense.");
        return;
    }
    if (tier < 0 || tier > 2) return;
    const bool standalone = !test && !dailyActive_ && !warmup_.active;
    const auto fresh = review ? LoadCandidates() : nullptr;
    const bool focused = standalone && !bots && !fresh;
    if (focused) tier = 2; // Only used if the optional follow-up controller is enabled.
    auto pool = focused ? defense::recorded::focusedOpenings(focus)
              : fresh ? defense::candidates::openings(*fresh, tier)
              : standalone ? defense::recorded::openings(tier, bots, focus)
                           : std::vector<defense::recorded::Opening>{};
    if (fresh && pool.empty()) {
        gameWrapper->Toast("Defense", "No new attacks at this difficulty.");
        return;
    }
    if (focused && (!defense::recorded::kFocusedLoaded || pool.empty())) {
        gameWrapper->Toast("Defense", "Missing Focused Defense recordings.");
        return;
    }
    const bool needsController = standalone && (!focused || defense::recorded::focusedAI);
    if (needsController && (pool.empty() || (tier == 0 ? !neuralModel_.ready()
            : !teamBotModel_.ready() || (tier == 2 && !megabyteModel_.ready())))) {
        gameWrapper->Toast("Defense", "Missing attack data or bot weights. Reinstall Ascend.");
        return;
    }
    const auto count = standalone ? pool.size() : defense::recorded::scenariosPerTier;
    std::vector<training::ShotSetup> order;
    const auto rotationSeed = standalone ? varianceRng_() : 1u;
    if (standalone && !fresh) {
        order = defense::recorded::rotationOrder(count, rotationSeed, 0);
    } else if (test) {
        if (bots) return;
        constexpr std::string_view shadowTrial = "intermediate-ground-carry-flick";
        for (std::size_t i = 0; i < defense::recorded::scenariosPerTier; ++i) {
            if (defense::recorded::scenarioAt(tier, i).id == shadowTrial) {
                order = {{i, true}, {i, false}};
                break;
            }
        }
        if (order.empty()) return;
    } else {
        std::mt19937 rng{std::random_device{}()};
        order = training::shuffleShots(count, rng);
        // New attacks go in the order of the list, on the side they were recorded, so an answer is about one play.
        if (fresh) for (std::size_t i = 0; i < order.size(); ++i) order[i] = {i, false};
    }
    if (defense_ && defense_->attacker && InPractice()) {
        if (focused) BeginSessionStats();
        defense_->kind = bots ? DefenseSession::Kind::bots : DefenseSession::Kind::recorded;
        defense_->test = test;
        if (test) defense_->shirt = 1;
        defense_->play = {}; // Before the list it may point into goes.
        defense_->openings = std::move(pool);
        defense_->review = fresh;
        defense_->botSeed = rotationSeed;
        defense_->lap = 0;
        defense_->focusedRetry = {};
        defense_->retryPopupAt = {};
        defense_->navigation.reset();
        defense_->order = std::move(order);
        defense_->playlist.start(defense_->order.size());
        defense_->bots = bots;
        defense_->tier = tier;
        defense_->saves = 0;
        defense_->resumeRequested = true;
        RetryDefense();
        return;
    }
    StopDefense();
    Stop("Choose a playlist and press Play.");
    launchSettings_.reset();
    if (focused) BeginSessionStats();
    defense_.emplace();
    defense_->kind = bots ? DefenseSession::Kind::bots : DefenseSession::Kind::recorded;
    defense_->shirt = test ? 1 : 1 + static_cast<int>(std::random_device{}() % 9);
    defense_->bots = bots;
    defense_->tier = tier;
    defense_->test = test;
    defense_->openings = std::move(pool);
    defense_->review = fresh;
    defense_->botSeed = rotationSeed;
    defense_->order = std::move(order);
    defense_->playlist.start(defense_->order.size());
    defense_->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
    if (!InPractice()) LoadFreePlay();
}

void AscendTraining::ResetGroundBot()
{
    if (!defense_) return;
    auto& session = *defense_;
    if (session.recordedOnly()) return;
    if (session.kind == DefenseSession::Kind::recorded || session.bots)
        session.rankTier = defense::recorded::followUpRank(session.tier);
    session.groundBot.reset(session.rankTier);
    session.padRespawnFrames.fill(0);
    auto slotSeed = session.botSeed ^ static_cast<std::uint32_t>(session.playlist.shot() * 2654435761u + 1u);
    if (!session.openings.empty()) {
        const auto& opening = session.openings[session.order[session.playlist.shot()].index];
        slotSeed = !session.releaseTick ? 2654435761u : session.releaseTick == opening.pressureTick
            ? opening.pressureSeed : opening.patientSeed;
    }
    session.matchBot.reset(slotSeed);
    if ((session.kind == DefenseSession::Kind::matchFlow && session.rankTier == training::offenseBotRanks.back())
        || (!session.openings.empty() && session.tier == 2 && (session.bots || session.kind == DefenseSession::Kind::recorded))) {
        session.megabyteControls.reset(slotSeed);
        session.neuralBot.reset();
    } else if (neuralModel_.ready()) {
        session.megabyteControls.reset(slotSeed);
        session.neuralBot.emplace(neuralModel_, session.rankTier, slotSeed,
                                  training::neural_bot::MirrorMode::CanonicalOpening);
    } else {
        session.neuralBot.reset();
    }
}

void AscendTraining::RequestGroundGame(int rankTier)
{
    if (!training::developerFeaturesEnabled()) return;
    if (InOnlineMatch()) {
        gameWrapper->Toast("Ground Game", "Leave the online match to start Ground Game.");
        return;
    }
    rankTier = std::clamp(rankTier, 0, 7);
    const std::size_t count = groundSetups.size();
    std::mt19937 rng{std::random_device{}()};
    if (defense_ && defense_->attacker && !defense_->bots && InPractice()) {
        defense_->openings.clear();
        defense_->play = {};
        defense_->review.reset();
        defense_->kind = DefenseSession::Kind::groundGame;
        defense_->test = false;
        defense_->bots = false;
        defense_->rankTier = rankTier;
        defense_->botSeed = rng();
        ResetGroundBot();
        defense_->order = training::shuffleShots(count, rng);
        defense_->playlist.start(count);
        defense_->saves = 0;
        defense_->resumeRequested = true;
        RetryDefense();
        return;
    }
    StopDefense();
    Stop("Choose a playlist and press Play.");
    launchSettings_.reset();
    defense_.emplace();
    defense_->kind = DefenseSession::Kind::groundGame;
    defense_->shirt = 1 + static_cast<int>(std::random_device{}() % 9);
    defense_->bots = false;
    defense_->rankTier = rankTier;
    defense_->botSeed = rng();
    ResetGroundBot();
    defense_->playlist.start(count);
    defense_->order = training::shuffleShots(count, rng);
    defense_->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
    if (!InPractice()) LoadFreePlay();
}

void AscendTraining::RequestMatchFlow(int rankTier, bool test)
{
    if (!training::developerFeaturesEnabled()) return;
    if (InOnlineMatch()) {
        gameWrapper->Toast("Offense", "Leave the online match to start Offense.");
        return;
    }
    const int botRank = training::offenseBotRanks[training::offenseDifficulty(rankTier)];
    if (botRank == training::offenseBotRanks.back() && !megabyteModel_.ready()) {
        gameWrapper->Toast("Offense", "Advanced requires the Megabyte weights. Reinstall the developer build.");
        return;
    }
    const training::PackShot* aerial = nullptr;
    if (aerialCatalog_) {
        for (const auto& tier : *aerialCatalog_) {
            const auto shot = std::ranges::find_if(tier, [](const training::PackShot& s) {
                return s.packCode == "938B-1E9A-866D-001E" && s.sourceRound == 1;
            });
            if (shot != tier.end()) {
                aerial = &*shot;
                break;
            }
        }
    }
    if (!aerial && !test) {
        gameWrapper->Toast("Offense", "The Offense aerial is missing from the Aerial Shots catalog.");
        return;
    }
    const bool reuseCar = defense_ && defense_->attacker && !defense_->bots && InPractice();
    if (!reuseCar) {
        StopDefense();
        Stop("Choose a playlist and press Play.");
        launchSettings_.reset();
        defense_.emplace();
        defense_->shirt = test ? 1 : 1 + static_cast<int>(std::random_device{}() % 9);
        defense_->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
    }
    auto& session = *defense_;
    const auto slot = !test && !session.test && reuseCar && session.kind == DefenseSession::Kind::matchFlow && session.rankTier != botRank
        ? session.playlist.shot() : 0;
    session.play = {};
    session.openings.clear();
    session.review.reset();
    session.kind = DefenseSession::Kind::matchFlow;
    session.rankTier = botRank;
    session.botSeed = 1;
    session.test = test;
    if (test) session.shirt = 1;
    if (aerial) session.offenseAerial = *aerial;
    session.order = test ? std::vector<training::ShotSetup>{{1}}
                         : std::vector<training::ShotSetup>{{0}, {1}};
    session.playlist.start(session.order.size());
    session.playlist.select(slot);
    session.saves = 0;
    if (reuseCar) {
        session.resumeRequested = true;
        RetryDefense();
    } else if (!InPractice()) {
        LoadFreePlay();
    }
}

void AscendTraining::StopDefense()
{
    if (!defense_) return;
    if (InPractice()) {
        auto server = gameWrapper->GetGameEventAsServer();
        if (server && server.memory_address == defense_->server) {
            // A controller may survive its car during a native respawn.
            bool removed = false;
            auto controllers = server.GetPlayers();
            for (int i = 0; i < controllers.Count(); ++i) {
                auto controller = controllers.Get(i);
                if (controller && controller.memory_address != gameWrapper->GetPlayerController().memory_address
                    && matchesPracticeBot(controller.GetPlayerReplicationInfo(), defense_->dressedPri, defense_->shirt)) {
                    server.RemovePlayer(controller);
                    removed = true;
                    break;
                }
            }
            auto cars = server.GetCars();
            for (int i = 0; !removed && i < cars.Count(); ++i) {
                auto car = cars.Get(i);
                if (car && car.memory_address != gameWrapper->GetLocalCar().memory_address
                    && (car.memory_address == defense_->attacker
                        || matchesPracticeBot(car.GetPRI(), defense_->dressedPri, defense_->shirt))) {
                    if (auto ai = car.GetAIController()) server.RemovePlayer(ai);
                    else car.Destroy();
                    break;
                }
            }
        }
    }
    if (auto player = gameWrapper->GetLocalCar()) {
        RestoreNativeBoost(player);
        playerDemos_.release(player);
    }
    defense_.reset();
    RestoreFreePlayBindings();
}

bool AscendTraining::CanNavigateDefense() const
{
    return defense_ && !menuOpen_ && !menuInputSuppressed_ && !InOnlineMatch()
        && !gameWrapper->IsInCustomTraining()
        && ((defense_->server && defense_->waitingOnGoal) || (InPractice() && !GamePaused()));
}

void AscendTraining::RetryDefense(bool countMiss)
{
    if (!defense_) return;
    using Phase = DefenseSession::Phase;
    auto& session = *defense_;
    const bool attemptRunning = !session.place && (session.phase == Phase::playing
        || (session.phase == Phase::windup && session.startedAt >= 0.f));
    if (countMiss && session.focused()) {
        // A button press and a concession share the same retry. A press before
        // launch or after a goal leaves the current attempt and selection alone.
        const bool canReset = attemptRunning && !session.navigation && CanNavigateDefense();
        if (!canReset || !session.focusedRetry.consume(true, session.order[session.playlist.shot()].mirrored))
            return;
    }
    // Starting another drill can reuse this bot and restart its playlist
    // while the previous drill's goal is still transitioning to kickoff.
    if (session.waitingOnGoal && session.playlist.phase() == training::Phase::shooting) {
        session.playlist.beginGoalSequence(true, false);
        session.navigation.reset();
    }
    if (countMiss) session.navigation.reset();
    if (countMiss && attemptRunning) {
        firstTryAvailable_ = false;
        progress_.streak = 0;
    }
    attemptBoostTracking_ = false;
    session.place = true;
}

void AscendTraining::NavigateDefense(training::ShotDirection direction)
{
    if (!defense_) return;
    auto& session = *defense_;
    const auto next = session.playlist.adjacentShot(direction);
    if (session.focused()) {
        if (direction != training::ShotDirection::next) return;
        session.focusedRetry = {};
        session.retryPopupAt = {};
        if (session.startedAt >= 0.f && session.phase != DefenseSession::Phase::result)
            progress_.streak = 0;
        if (next == 0) session.order = training::shuffleShots(session.order.size(), varianceRng_,
            session.order, session.order[session.playlist.shot()].index);
    } else if (!session.openings.empty() && !session.review) {
        const bool forward = direction == training::ShotDirection::next;
        if (forward ? next == 0 : session.playlist.shot() == 0) {
            if (forward) ++session.lap;
            else --session.lap;
            session.order = defense::recorded::rotationOrder(session.openings.size(), session.botSeed, session.lap);
        }
    } else if (!session.test && !session.review && session.kind != DefenseSession::Kind::matchFlow && next == 0
        && direction == training::ShotDirection::next && session.playlist.count() > 1) {
        std::mt19937 rng{std::random_device{}()};
        session.order = training::shuffleShots(session.playlist.count(), rng, session.order,
                                               session.order[session.playlist.shot()].index);
    }
    firstTryAvailable_ = true;
    attemptCountedUnique_ = false;
    session.playlist.select(next);
    session.play = {};
    RetryDefense();
}

void AscendTraining::DefenseBallTouch(CarWrapper car)
{
    auto& s = *defense_;
    if (!car || car.GetbReplayActor() || s.place || (s.phase != DefenseSession::Phase::playing
        && !(s.phase == DefenseSession::Phase::windup && s.startedAt >= 0.f))) return;
    if (car.memory_address == s.attacker) {
        s.attackerTouched = true;
        if (auto server = gameWrapper->GetGameEventAsServer(); server && server.memory_address == s.server) {
            if (auto ball = server.GetBall(); ball && !ball.GetbReplayActor()) {
                auto player = gameWrapper->GetLocalCar();
                const float playerGap = player ? (ball.GetLocation() - player.GetLocation()).magnitude() : 1000.f;
                const bool dangerousTouch = ball.GetVelocity().Y * s.sign < -150.f || playerGap > 340.f;
                if (dangerousTouch) s.clear = {};
                else {
                    s.clear.controlledFor = 0.f;
                    s.clear.stoppedFor = 0.f;
                }
                return;
            }
        }
        s.clear = {};
        return;
    }
    if (car.memory_address != gameWrapper->GetLocalCar().memory_address) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (server && server.memory_address == s.server) {
        // Getting there before the attacker has had the ball leaves nothing to defend. Same play again, no miss.
        auto ball = server.GetBall();
        const float seconds = ball ? ball.GetPhysicsTime() - s.startedAt : 0.f;
        const bool recordedPlay = s.kind == DefenseSession::Kind::recorded || s.bots;
        if (recordedPlay && (s.openings.empty() || s.review) && ball && s.startedAt >= 0.f
            && defense::recorded::tooEarly(seconds, s.attackAt, s.attackerTouched, s.bots)) {
            cvarManager->log("Defense: touched before the attack began at " + std::to_string(seconds) + ", restarting the attempt");
            if (sessionAttempts_ > 0) --sessionAttempts_;
            gameWrapper->Toast("Defense", "Too early. Let the attacker get the ball first.");
            RetryDefense();
            return;
        }
    }
    s.playerTouched = true;
    if (server && server.memory_address == s.server) {
        if (auto ball = server.GetBall(); ball && !ball.GetbReplayActor()) {
            const auto at = ball.GetLocation();
            s.clear.touch(defense::distanceFromGoal({at.X, at.Y, at.Z}, s.sign));
        }
    }
}

void AscendTraining::FocusDefenseReplay(ActorWrapper actor)
{
    if (!defense_ || !defense_->nativeReplayActive || !defense_->conceded || !actor
        || InOnlineMatch()) return;
    ReplayDirectorWrapper director{actor.memory_address};
    auto server = director.GetSoccarGame();
    if (!server || server.memory_address != defense_->server) return;
    auto focus = director.GetFocusCar();
    auto ball = director.GetFocusBall();
    if (!ball) return;
    // The director's car belongs to the replay world. Its roster can contain
    // different actor and PRI addresses from the ones we dressed in Free Play.
    auto event = focus ? CarWrapper{focus.memory_address}.GetGameEvent() : GameEventWrapper{0};
    if (!event) event = gameWrapper->GetGameEventAsReplay();
    if (!event) return;
    auto cars = event.GetCars();
    for (int i = 0; i < cars.Count(); ++i) {
        auto car = cars.Get(i);
        if (car && car.GetbReplayActor() && !car.GetbDeleteMe()
            && matchesPracticeBot(car.GetPRI(), defense_->dressedPri, defense_->shirt)) {
            if (focus.memory_address != car.memory_address) director.SetFocusActors(car, ball);
            return;
        }
    }
}

// One attack decided. Resets, the Daily Challenge and shots being tested are left out.
void AscendTraining::RecordDefense(bool saved)
{
    if (!defense_ || dailyActive_ || defense_->test || defense_->review || attemptSettings_.trial) return;
    if (defense_->kind != DefenseSession::Kind::recorded && defense_->kind != DefenseSession::Kind::bots) return;
    namespace activity = training::activity;
    if (defense_->focused() && defense_->play.clip) {
        RecordActivity(activity::Kind::defense, defense_->play.clip->situation, 0, saved, 1);
        return;
    }
    const char* attack = defense_->bots ? activity::live : activity::attackIds[defense_->defenseSlot() % activity::attackIds.size()];
    RecordActivity(activity::Kind::defense, attack, std::clamp(defense_->tier, 0, 2), saved, 1);
}

void AscendTraining::DefenseGoal(std::optional<bool> positiveGoal)
{
    using Phase = DefenseSession::Phase;
    if (!defense_ || InOnlineMatch() || progress_.summaryReady) return;
    const bool recordedInFlight = DefenseOwnsReset()
        && defense_->phase == Phase::windup && defense_->startedAt >= 0.f;
    if (defense_->phase != Phase::playing && !recordedInFlight) return;
    if (!positiveGoal.has_value()) {
        if (!InPractice()) return;
        auto server = gameWrapper->GetGameEventAsServer();
        if (!server || server.memory_address != defense_->server) return;
        auto ball = server.GetBall();
        if (!ball || ball.GetbReplayActor()) return;
        positiveGoal = ball.GetLocation().Y > 0.f;
    }
    attemptBoostTracking_ = false;
    const bool offensiveDrill = defense_->kind == DefenseSession::Kind::groundGame
        || defense_->kind == DefenseSession::Kind::matchFlow;
    bool won = false;
    if (offensiveDrill) {
        const bool scored = *positiveGoal;
        won = scored;
        defense_->saves += scored;
        defense_->dailyWon |= scored && dailyMechanics_.touched;
        defense_->message = scored ? "Goal scored!" : "Defender scored";
    } else {
        const bool cleared = *positiveGoal == (defense_->sign > 0);
        won = cleared;
        defense_->saves += cleared;
        defense_->dailyWon |= cleared && dailyMechanics_.touched;
        if (cleared) defense_->message = "Counterattack scored";
        else if (defense_->focused() && !defense_->focusedRetry.used) defense_->message = "Goal conceded. One retry.";
        else defense_->message = "Goal conceded";
        RecordDefense(cleared);
    }
    if (!dailyActive_) {
        if (won) {
            ++progress_.goals;
            if (firstTryAvailable_) ++sessionFirstTryGoals_;
            firstTryAvailable_ = true;
            attemptCountedUnique_ = false;
            ++progress_.streak;
            sessionBestStreak_ = std::max(sessionBestStreak_, progress_.streak);
        } else {
            firstTryAvailable_ = false;
            progress_.streak = 0;
        }
    }
    defense_->phase = Phase::result;
    defense_->elapsed = 0;
    defense_->waitingOnGoal = true;
    defense_->conceded = !offensiveDrill && !won;
    defense_->nativeReplayActive = false;
    defense_->nativeReplayStopRequested = false;
    defense_->playlist.beginGoalSequence(true, false);
    triedReadyUp_ = false;
    nextReplaySkip_ = {};
}

void AscendTraining::StepDefensePhysics(CarWrapper& attacker, ControllerInput* input)
{
    training::perf::Scope profile("StepDefensePhysics");
    using Phase = DefenseSession::Phase;
    if (!defense_ || !attacker || attacker.memory_address != defense_->attacker) return;
    auto& session = *defense_;
    *input = {};
    if (session.place || session.phase == Phase::loading || session.phase == Phase::result) return;
    if (!InPractice() || GamePaused()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    auto player = gameWrapper->GetLocalCar();
    if (!server || server.memory_address != session.server || !player) return;
    auto ball = server.GetBall();
    if (!ball) return;
    if (session.kind == DefenseSession::Kind::recorded || session.bots) {
        DriveRecordedAttacker(attacker, player, ball, *input);
        return;
    }
    if (session.phase != Phase::playing || session.startedAt < 0.f) return;

    DriveGroundDefender(attacker, player, ball, *input);
}

// Both the arena tick and bot input can call here. Only advance once per game-clock sample.
void AscendTraining::DriveRecordedAttacker(CarWrapper& attacker, CarWrapper& player, BallWrapper& ball,
                                         ControllerInput& input)
{
    namespace rec = defense::recorded;
    namespace play = training::bot_playback;
    auto& session = *defense_;
    auto& run = session.attackerRun;
    const auto& entry = session.order[session.playlist.shot()];
    const auto& shot = session.play;
    if (!shot.clip || shot.attacker.empty()) return;
    const auto& sc = *shot.clip;
    const bool started = session.startedAt >= 0.f;
    const float time = ball.GetPhysicsTime();
    const float step = run.clock.advance(time);
    if (step == 0.f) {
        input = run.controls;
        return;
    }
    run.controls = {};
    const float seconds = started ? std::max(0.f, time - session.startedAt) : 0.f;
    if (started && session.bots && !session.openings.empty() && !session.localTouch && !run.knocked) {
        const auto& opening = session.openings[entry.index];
        if (!session.releaseTick && seconds * 120.f >= opening.pressureTick - .01f) {
            const auto state = player.GetCurrentRBState();
            const auto pos = state.Location, vel = state.LinearVelocity, at = ball.GetLocation();
            session.releaseTick = rec::takeoverTick(opening, {pos.X, pos.Y, pos.Z},
                {vel.X, vel.Y, vel.Z}, {at.X, at.Y, at.Z});
        }
        if (session.releaseTick && seconds * 120.f >= session.releaseTick - .01f) {
            // The last replay sample supplies momentum. From here the only
            // way to change the ball is by hitting it with a real car.
            ResetGroundBot();
            const float release = session.releaseTick / 120.f;
            if (seconds - release < .04f)
                playRecordedBall(ball, shot.ball.data(), shot.ball.size(), release, false, entry.mirrored);
            run.knocked = run.reacted = true;
        }
    }
    if (started && session.phase == DefenseSession::Phase::windup && session.reacts && !session.localTouch && !run.knocked) {
        const auto at = player.GetCurrentRBState();
        const auto foe = attacker.GetLocation();
        if (rec::commitsEarly({at.Location.X, at.Location.Y, at.Location.Z},
                {at.LinearVelocity.X, at.LinearVelocity.Y, at.LinearVelocity.Z},
                !player.AnyWheelTouchingGround() && !player.IsOnGround(), {foe.X, foe.Y, foe.Z}, seconds, shot.eventTime, [&](float time) {
                    auto where = rec::ballAt(shot.ball, time);
                    if (entry.mirrored) where.x = -where.x;
                    return where;
                }, rec::noticeWithin(session.tier))) {
            // From here it is the same as being pushed off the path: the ball is live and the bot plays on.
            run.knocked = run.reacted = true;
            cvarManager->log("Attacker reacts to an early challenge at " + std::to_string(seconds));
        }
    }
    if (started && session.phase == DefenseSession::Phase::windup && session.reacts && !session.localTouch && !run.knocked
        && rec::finishesHimself(shot, seconds)) {
        run.knocked = run.reacted = true;
        cvarManager->log("Attacker finishes on his own at " + std::to_string(seconds));
    }
    // Sample the real car before the recorded strike. A displaced car cannot
    // impart a recorded impulse from across the field.
    if (started && !session.localTouch && !run.knocked && !run.checkedStrike && seconds >= shot.eventTime) {
        run.checkedStrike = true;
        auto contact = rec::ballAt(shot.ball, shot.eventTime);
        if (entry.mirrored) contact.x = -contact.x;
        if ((attacker.GetLocation() - gameVector(contact)).magnitude() > 260.f)
            run.knocked = true;
    }
    const auto mode = rec::playbackFor(started, session.playerTouched, run.knocked, seconds, shot.trackEnd());
    if (started && session.phase == DefenseSession::Phase::playing && !session.playerTouched && !run.knocked
        && seconds < shot.duration + rec::partingSeconds) {
        const auto now = ball.GetVelocity();
        const auto at = ball.GetLocation();
        training::Position velocity{now.X, now.Y, now.Z};
        if (run.ballStruck) {
            if (const auto undo = rec::undoSecondHit(run.ballVelocity, velocity, {at.X, at.Y, at.Z}, seconds - run.ballSeconds)) {
                ball.SetVelocity(gameVector(*undo));
                velocity = *undo;
            }
        }
        run.ballStruck = true;
        run.ballVelocity = velocity;
        run.ballSeconds = seconds;
    }
    if (mode == rec::Playback::playOn) {
        // A blocked or completed recording coasts with physical momentum only.
        if (session.recordedOnly()) {
            input = {};
            return;
        }
        if (!run.reported) {
            run.reported = true;
            if (auto boost = attacker.GetBoostComponent()) boost.SetBoostAmount(1.f);
            cvarManager->log("Attacker playback: ticks=" + std::to_string(run.ticks)
                + " placed=" + std::to_string(run.places)
                + " averageGap=" + std::to_string(run.ticks ? run.gapSum / run.ticks : 0.f)
                + " worstGap=" + std::to_string(run.worstGap) + " knocked=" + std::to_string(run.knocked)
                + " playerTouched=" + std::to_string(session.localTouch) + " at=" + std::to_string(seconds)
                + "/" + std::to_string(shot.trackEnd()) + " reacted=" + std::to_string(run.reacted));
        }
        // The recording is over or no longer fits. The bot plays on from here, and an undefended shot goes in.
        DriveGroundDefender(attacker, player, ball, input);
        run.controls = input;
        return;
    }
    const bool held = mode == rec::Playback::hold;
    const auto pose = shot.poseAt(seconds, held, entry.mirrored);
    const auto live = attacker.GetCurrentRBState();
    const auto position = [](const Vector& p) { return training::Position{p.X, p.Y, p.Z}; };
    const play::Motion current{position(live.Location), position(live.LinearVelocity), position(live.AngularVelocity),
        {live.Quaternion.W, live.Quaternion.X, live.Quaternion.Y, live.Quaternion.Z}};
    const auto steering = play::steerToTrack(current, pose.motion, step);
    if (held) {
        // Standing on its wheels it needs no help. Starts in the air do.
        if (steering.place) placeMotion(attacker, pose.motion);
        else if (!attacker.GetbOnGround()) {
            attacker.SetVelocity(gameVector(steering.velocity));
            attacker.SetAngularVelocity(gameVector(steering.angularVelocity), false);
        }
        return;
    }
    const float gap = std::hypot(current.position.x - pose.motion.position.x, current.position.y - pose.motion.position.y,
                                 current.position.z - pose.motion.position.z);
    // A real bump changes velocity before the pose error grows large.
    // Do not steer back through the defender on the next physics tick.
    const bool bumped = (player.GetLocation() - live.Location).magnitude() < 185.f
        && (live.LinearVelocity - gameVector(pose.motion.velocity)).magnitude() > 550.f;
    if (run.followed && (bumped || gap > play::placeDistance ||
        rec::knockedOffTrack(true, steering.place, (player.GetLocation() - attacker.GetLocation()).magnitude()))) {
        run.knocked = true;
        run.bumped = bumped || (player.GetLocation() - live.Location).magnitude() < rec::contestDistance;
        return;
    }
    ++run.ticks;
    run.gapSum += gap;
    run.worstGap = std::max(run.worstGap, gap);
    input.ActivateBoost = input.HoldingBoost = pose.boosting;
    input.Throttle = pose.boosting ? 1.f : play::driveInput(pose.motion);
    run.controls = input;
    if (steering.place && run.followed) {
        // A flip can exceed the normal spin limit. Correct heading without snapping
        // the entire rigid body, leaving translation and collisions continuous.
        auto aligned = current;
        aligned.rotation = pose.motion.rotation;
        const auto move = play::steerToTrack(aligned, pose.motion, step);
        const auto turn = play::rotationBetween(current.rotation, pose.motion.rotation);
        const auto spin = pose.motion.angularVelocity;
        attacker.SetVelocity(gameVector(move.velocity));
        attacker.SetAngularVelocity(gameVector(play::clampLength(
            {spin.x + 8.f * turn.x, spin.y + 8.f * turn.y, spin.z + 8.f * turn.z}, 7.f)), false);
        return;
    }
    if (steering.place) {
        ++run.places;
        placeMotion(attacker, pose.motion);
        return;
    }
    run.followed = true;
    attacker.SetVelocity(gameVector(steering.velocity));
    attacker.SetAngularVelocity(gameVector(steering.angularVelocity), false);
}

void AscendTraining::DriveGroundDefender(CarWrapper& attacker, CarWrapper& player, BallWrapper& ball,
                                       ControllerInput& input)
{
    auto& session = *defense_;
    const bool offense = session.kind == DefenseSession::Kind::matchFlow;
    const bool recorded = session.kind == DefenseSession::Kind::recorded;
    const int level = recorded || session.bots ? defense::recorded::followUpLevel(session.tier) : 0;
    if (level && teamBotModel_.ready()) {
        const int frame = ball.GetPhysicsFrame();
        updatePadRespawns(session.padRespawnFrames, frame, player, attacker);
        training::team_bots::World world;
        world.ball = toNeuralPhysics(ball.GetCurrentRBState());
        for (auto* car : {&attacker, &player}) {
            training::team_bots::World::Player seen;
            seen.car = buildNeuralCar(*car);
            seen.hasJumped = car->GetbJumped() != 0;
            seen.team = car == &attacker ? training::team_bots::Team::Orange : training::team_bots::Team::Blue;
            world.cars.push_back(seen);
        }
        for (std::size_t i = 0; i < world.pads.size(); ++i) {
            const auto left = std::max<std::int64_t>(0, session.padRespawnFrames[i] - frame);
            world.pads[i] = left ? 0.f : 1.f;
            world.padTimers[i] = static_cast<float>(left) / 120.f;
        }
        const std::array<const training::megabyte::Model*, 2> models{
            &teamBotModel_, megabyteModel_.ready() ? &megabyteModel_ : &teamBotModel_};
        applyNeuralCommand(session.matchBot.step(frame, world, 0, level, 1, false, models), input, true);
        return;
    }
    // Standalone Defense uses one skill level throughout the possession.
    const bool megabyte = (offense && session.rankTier == training::offenseBotRanks.back())
        || ((recorded || session.bots) && megabyteModel_.ready()
            && (session.tier == 2 || (session.openings.empty() && !session.playerTouched)));
    if (session.neuralBot || megabyte) {
        const int frame = ball.GetPhysicsFrame();
        const auto observe = [&] {
            updatePadRespawns(session.padRespawnFrames, frame, player, attacker);
            training::neural_bot::Observation obs{};
            obs.team = training::neural_bot::Team::Orange;
            obs.ball = toNeuralPhysics(ball.GetCurrentRBState());
            obs.own = buildNeuralCar(attacker);
            obs.opponent = buildNeuralCar(player);
            for (std::size_t i = 0; i < training::neural_bot::padCount; ++i) {
                obs.pads[i] = frame >= session.padRespawnFrames[i] ? 1.f : 0.f;
            }
            return obs;
        };
        const auto cmd = megabyte ? session.megabyteControls.stepAtFrame(frame, [&](const auto& applied, unsigned slot) {
            auto obs = observe();
            training::megabyte::Extras extras{};
            for (std::size_t i = 0; i < extras.padTimers.size(); ++i) {
                extras.padTimers[i] = static_cast<float>(std::max<std::int64_t>(0, session.padRespawnFrames[i] - frame)) / 120.f;
            }
            extras.ownHasJumped = attacker.GetbJumped() != 0;
            extras.opponentHasJumped = player.GetbJumped() != 0;
            return megabyteModel_.decide(obs, extras, applied, slot);
        }) : session.neuralBot->stepAtFrame(frame, observe);
        applyNeuralCommand(cmd, input, offense || recorded || session.bots);
        return;
    }
    const auto cmd = session.groundBot.stepAtFrame(ball.GetPhysicsFrame(), [&] {
        float defenderBoost = 50.f;
        if (auto boost = attacker.GetBoostComponent()) defenderBoost = boost.GetPercentBoostFull() * 100.f;
        ground_game::Observation observation;
        fillGroundObservation(observation, attacker, player, ball, defenderBoost);
        return observation;
    });
    input.Throttle = cmd.throttle;
    input.Steer = cmd.steer;
    input.ActivateBoost = input.HoldingBoost = cmd.boost;
    input.Handbrake = cmd.handbrake;
}

// Sensei on his own: he defends the goal the player attacks, or races for a loose ball without boost.
void AscendTraining::DriveSensei(ServerWrapper& server, CarWrapper& car, ControllerInput& input)
{
    auto& session = mechanicsLab_;
    auto ball = server.GetBall();
    auto player = gameWrapper->GetLocalCar();
    if (!ball || !player) return;
    if (const auto drill = session.tutor.drill(); ascend::lab::easyKeeper(drill)) {
        const auto at = [](Vector v) { return ascend::lab::Vec{v.X, v.Y, v.Z}; };
        const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(car.GetRotation()));
        const auto move = ascend::lab::keepGoal(drill, static_cast<unsigned>(session.tutor.senseiRank() - 1), at(car.GetLocation()),
                                                at(car.GetVelocity()), at(forward), at(ball.GetLocation()), at(ball.GetVelocity()));
        input.Throttle = move.throttle;
        input.Steer = move.steer;
        input.Jump = move.jump;
        input.Jumped = move.jump && !std::exchange(session.senseiJumped, move.jump);
        if (!move.jump) session.senseiJumped = false;
        return;
    }
    if (!ascend::lab::versus(session.tutor.drill())) {
        const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(car.GetRotation()));
        const auto gap = ball.GetLocation() - car.GetLocation();
        const float turn = std::atan2(forward.X * gap.Y - forward.Y * gap.X, forward.X * gap.X + forward.Y * gap.Y);
        input.Throttle = 1.f;
        input.Steer = std::clamp(turn * 3.f, -1.f, 1.f);
        return;
    }
    const bool useMegabyte = megabyteModel_.ready();
    if (!useMegabyte && !session.rival) return;
    const int frame = ball.GetPhysicsFrame();
    const auto observe = [&] {
        updatePadRespawns(session.padFrames, frame, player, car);
        training::neural_bot::Observation obs{};
        obs.team = training::neural_bot::Team::Orange; // It attacks the other way, so this is its goal.
        obs.ball = toNeuralPhysics(ball.GetCurrentRBState());
        obs.own = buildNeuralCar(car);
        obs.opponent = buildNeuralCar(player);
        for (std::size_t i = 0; i < training::neural_bot::padCount; ++i) obs.pads[i] = frame >= session.padFrames[i] ? 1.f : 0.f;
        return obs;
    };
    const auto cmd = useMegabyte ? session.megabyteControls.stepAtFrame(frame, [&](const auto& applied, unsigned slot) {
        auto obs = observe();
        training::megabyte::Extras extras{};
        for (std::size_t i = 0; i < extras.padTimers.size(); ++i)
            extras.padTimers[i] = static_cast<float>(std::max<std::int64_t>(0, session.padFrames[i] - frame)) / 120.f;
        extras.ownHasJumped = car.GetbJumped() != 0;
        extras.opponentHasJumped = player.GetbJumped() != 0;
        return megabyteModel_.decide(obs, extras, applied, slot);
    }) : session.rival->stepAtFrame(frame, observe);
    applyNeuralCommand(cmd, input, true);
}

// Select once per playlist entry. All retry paths reuse the same clip and translation.
void AscendTraining::ChooseDefensePlay(std::size_t slot)
{
    namespace rec = defense::recorded;
    auto& session = *defense_;
    if (session.play.clip) return;
    if (!session.openings.empty()) {
        const auto& opening = session.openings.at(slot);
        // New attacks under review are judged as they were recorded.
        if (session.review) rec::openingPlay(session.play, opening, session.tier, true);
        else {
            session.play = rec::buildPlay(rec::openingClip(opening), opening.take, {});
            if (!session.focused()) rec::preparePossession(session.play, session.tier);
        }
        session.attackAt = rec::attackBegins(session.play);
        session.reacts = session.review != nullptr || (session.focused() && rec::focusedAI);
        return;
    }
    const int scenario = static_cast<int>(&rec::scenarioAt(session.tier, slot) - rec::scenarios.data());
    const bool varies = !dailyActive_ && !session.test;
    rec::selectPlayIfNeeded(session.play, scenario, varies, varianceRng_);
    if (varies) rec::letAttackComeFirst(session.play);
    session.attackAt = session.test ? 0.f : rec::attackBegins(session.play);
    session.reacts = varies;
}

void AscendTraining::UpdateDefense(float delta)
{
    training::perf::Scope profile("UpdateDefense");
    using Phase = DefenseSession::Phase;
    if (!defense_) return;
    auto& session = *defense_;
    const auto now = std::chrono::steady_clock::now();
    if (session.phase == Phase::loading && now >= session.deadline) {
        gameWrapper->Toast("Defense", "The practice attacker could not spawn in this Free Play session.");
        StopDefense();
        return;
    }
    if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) {
        StopDefense();
        return;
    }
    if (session.server) PollShotBindings();
    const bool skipRequested = !menuOpen_ && (session.place || session.navigation.has_value()
        || (session.focused() && session.waitingOnGoal));
    const bool inReplay = gameWrapper->IsInReplay();
    auto server = gameWrapper->GetGameEventAsServer();
    const bool sameServer = server && server.memory_address == session.server;
    if (!InPractice()) {
        if (session.waitingOnGoal && (inReplay || sameServer || gameWrapper->IsInGame())) {
            session.playlist.readyAfterGoal({false, inReplay, false, false, delta});
            if (skipRequested) SkipGoalReplay();
            return;
        }
        if (session.server || now >= session.deadline) StopDefense();
        return;
    }
    auto player = gameWrapper->GetLocalCar();
    auto ball = server ? server.GetBall() : BallWrapper{0};
    const bool replayPlayback = inReplay || (player && player.GetbReplayActor()) || (ball && ball.GetbReplayActor());
    if (session.resumeRequested && !menuOpen_ && (!session.server || sameServer) && !replayPlayback)
        session.resumeRequested = !ResumeFreePlay();
    if (session.waitingOnGoal && (!server || !player || !ball || replayPlayback || GamePaused())) {
        session.playlist.readyAfterGoal({false, replayPlayback, false, false, delta});
        if (skipRequested && (sameServer || replayPlayback)) SkipGoalReplay();
        return;
    }
    if (!server || !player || !ball || replayPlayback) return;
    if (!standardSoccar(server, BallRadius(ball))) {
        gameWrapper->Toast("Defense", "Select a Standard Soccar Free Play arena.");
        StopDefense();
        return;
    }
    if (session.server && session.server != server.memory_address) {
        StopDefense();
        return;
    }
    if (menuOpen_ || GamePaused()) return;
    RefreshStaleShotBindings();
    if (session.waitingOnGoal) {
        // Playlist::select rejects navigation until resumeAfterGoal restores shooting.
        const auto p = ball.GetLocation();
        const auto v = ball.GetVelocity();
        const bool kickoff = training::atFreePlayKickoff({p.X, p.Y, p.Z}, {v.X, v.Y, v.Z}, training::standardRadius);
        if (!defense::resumeAfterGoal(session.playlist,
                {true, false, server.GetbRoundActive() != 0, kickoff, delta}, session.nativeReplayActive)) {
            if (skipRequested) SkipGoalReplay();
            return;
        }
        session.waitingOnGoal = false;
        // Resolve the result before a respawning attacker can turn it into a retry.
        session.elapsed = 1.f;
    }
    if (session.navigation) {
        NavigateDefense(*session.navigation);
        session.navigation.reset();
    }
    const bool shotInPlay = !session.place && (session.phase == Phase::playing
        || (session.phase == Phase::windup && session.startedAt >= 0.f));
    bool atFloor = false;
    if (shotInPlay && ((warmup_.active && warmup_.remaining <= 0.f) || session.elapsed + delta >= defense::expirySeconds))
        atFloor = BallAtShotFloor(ball, training::standardRadius);
    if (CompleteExpiredWarmup(shotInPlay, atFloor)) return;
    if (!session.place) session.elapsed += delta;
    if (session.phase == Phase::result && session.elapsed >= (session.focused() ? .55f : 1.f) && !session.place) {
        if (dailyActive_) {
            if (session.dailyWon) {
                ++progress_.goals;
                if (firstTryAvailable_) ++sessionFirstTryGoals_;
                firstTryAvailable_ = true;
                ++progress_.streak;
                sessionBestStreak_ = std::max(sessionBestStreak_, progress_.streak);
                ++dailySlotIndex_;
                if (dailySlotIndex_ < dailyPlan_.size()) {
                    LaunchDailySlot(dailySlotIndex_, dailyBaseSettings_);
                } else {
                    CompleteDailyChallenge();
                }
            } else {
                firstTryAvailable_ = false;
                RetryDefense();
            }
            return;
        }
        // A new attack comes back until it is kept or rejected.
        if (session.review) {
            RetryDefense();
        } else if (session.focused()
            && session.focusedRetry.consume(session.conceded, session.order[session.playlist.shot()].mirrored)) {
            RetryDefense();
        } else {
            NavigateDefense(training::ShotDirection::next);
        }
    }

    const auto& appearance = appearances[(session.shirt - 1) % appearances.size()];
    auto cars = server.GetCars();
    const int carCount = cars.Count();
    if (!session.server) {
        if (carCount != 1) {
            gameWrapper->Toast("Defense", "Defense needs a solo Free Play arena.");
            StopDefense();
            return;
        }
        session.server = server.memory_address;
        session.deadline = now + std::chrono::seconds(5);
        server.SpawnBot(appearance.body, "player " + std::to_string(session.shirt));
        return;
    }
    // Free Play can replace the bot's car while retaining its replication record.
    const bool recorded = session.kind == DefenseSession::Kind::recorded || session.bots;
    const auto updateRecordedBall = [&](float seconds) {
        if (session.phase != Phase::windup || !session.play.clip) return true;
        const float duration = session.play.duration;
        if (!session.localTouch && !session.attackerRun.knocked) {
            const bool mirrored = session.order[session.playlist.shot()].mirrored;
            playRecordedBall(ball, session.play.ball.data(), session.play.ball.size(), std::min(seconds, duration), false, mirrored);
            if (seconds < duration) return false;
        }
        cvarManager->log(session.localTouch ? "Defense intercepted" : "Defense ball live");
        session.phase = Phase::playing;
        session.elapsed = 0;
        return true;
    };
    const auto localPri = player.GetPRI().memory_address;
    CarWrapper attacker{0};
    CarWrapper fallback{0};
    for (int i = 0; i < carCount; ++i) {
        auto candidate = cars.Get(i);
        if (!candidate || candidate.GetbDeleteMe() || candidate.GetbReplayActor()
            || candidate.memory_address == player.memory_address || (recorded && !candidate.GetbPhysInitialized()))
            continue;
        const auto candidatePri = candidate.GetPRI();
        if (candidatePri && candidatePri.memory_address == localPri) continue;
        if (candidate.memory_address == session.attacker
            && (!recorded || !session.dressedPri || !candidatePri || candidatePri.memory_address == session.dressedPri)) {
            attacker = candidate;
            break;
        }
        if (matchesPracticeBot(candidatePri, session.dressedPri, session.shirt)) attacker = candidate;
        else if (!session.attacker && !session.dressedPri && carCount == 2
                 && (!recorded || !candidatePri)) fallback = candidate;
    }
    if (!attacker) attacker = fallback;
    if (!attacker) {
        // A car can briefly disappear from GetCars or report uninitialized
        // physics while a replacement is coming up. Keep the play and the
        // defender's position through that gap so a matching body can rejoin.
        if (recorded && !session.place && session.startedAt >= 0.f
            && (session.phase == Phase::windup || session.phase == Phase::playing)
            && now < session.deadline) {
            // Never replay an invisible strike while waiting for a replacement body.
            if (session.phase == Phase::windup) {
                session.attackerRun.knocked = true;
                session.phase = Phase::playing;
                session.elapsed = 0.f;
            }
            return;
        }
        if (session.phase != Phase::loading) {
            if (recorded) {
                cvarManager->log("Defense lost its live attacker, waiting for respawn");
                if (session.phase == Phase::windup && !session.localTouch) ball.Stop();
            }
            session.phase = Phase::loading;
            session.place = true;
            session.deadline = now + std::chrono::seconds(5);
        }
        if (session.attacker && carCount == 1) {
            // A native bot with a surviving PRI may already be respawning.
            auto pris = server.GetPRIs();
            for (int i = 0; session.dressedPri && i < pris.Count(); ++i)
                if (pris.Get(i).memory_address == session.dressedPri) return;
            session.attacker = 0;
            session.dressedPri = 0;
            server.SpawnBot(appearance.body, "player " + std::to_string(session.shirt));
        }
        return;
    }
    if (recorded) session.deadline = now + std::chrono::milliseconds(250);
    if (session.attacker != attacker.memory_address) {
        const bool continueRecording = recorded && !session.place && session.startedAt >= 0.f
            && (session.phase == Phase::windup || session.phase == Phase::playing);
        session.attacker = attacker.memory_address;
        session.needsBodyLoadout = recorded;
        if (continueRecording) {
            // Resetting the entire attempt here would also teleport the live defender mid-play.
            session.attackerRun.followed = false;
            session.attackerRun.clock = {};
            cvarManager->log("Defense reattached to a replacement attacker during playback");
        } else {
            session.place = true;
        }
        const std::array<LinearColor, 3> primary{{{.02f,.18f,.8f,1}, {.62f,.07f,.015f,1}, {.04f,.42f,.33f,1}}};
        attacker.SetCarColor(primary[session.shirt % primary.size()], session.shirt % 2
            ? LinearColor{.035f,.035f,.035f,1} : LinearColor{.82f,.82f,.82f,1});
        RefreshShotBindings();
    }
    auto pri = attacker.GetPRI();
    const auto applyBotColors = [&] {
        const std::array<LinearColor, 3> primary{{{.02f,.18f,.8f,1}, {.62f,.07f,.015f,1}, {.04f,.42f,.33f,1}}};
        attacker.SetCarColor(primary[session.shirt % primary.size()], session.shirt % 2
            ? LinearColor{.035f,.035f,.035f,1} : LinearColor{.82f,.82f,.82f,1});
    };
    if (pri && pri.memory_address != localPri && pri.memory_address != session.dressedPri) {
        pri.eventSetPlayerName("player " + std::to_string(session.shirt));
        BotLoadoutData preset{};
        preset.products = {{0, appearance.body}, {2, appearance.wheels}, {3, appearance.boost}, {15, appearance.explosion}};
        preset.team_color_id = 25 + session.shirt;
        preset.custom_color_id = session.shirt % 2 ? 1 : 100;
        gameWrapper->SetBotLoadout(pri, preset);
        applyBotColors();
        session.dressedPri = pri.memory_address;
        session.needsBodyLoadout = false;
    } else if (session.needsBodyLoadout && pri && pri.memory_address == session.dressedPri) {
        // A new car can inherit the same PRI before it has built its own body.
        if (!attacker.GetbLoadoutSet()) attacker.UpdateTeamLoadout();
        session.needsBodyLoadout = false;
    }
    if (attacker.GetbHiddenSelf()) attacker.SetbHiddenSelf(0);
    if (attacker.GetbHidden()) attacker.SetHidden2(0);
    if (recorded) {
        if (auto body = attacker.GetBodyFXActor(); body && !body.GetbDeleteMe()) {
            if (body.GetbHiddenSelf()) body.SetbHiddenSelf(0);
            if (body.GetbHidden()) body.SetHidden2(0);
        }
    }
    if (attacker.GetbFrozen()) attacker.SetFrozen(0);
    if (auto plate = attacker.GetNameplateMeshComponent(); plate && plate.GetHiddenGame()) plate.SetHiddenGame(0);
    if (auto ai = attacker.GetAIController()) ai.DoNothing();
    const bool offensiveDrill = session.kind == DefenseSession::Kind::groundGame
        || session.kind == DefenseSession::Kind::matchFlow;
    const int boostSlot = session.kind == DefenseSession::Kind::groundGame ? 4
        : session.kind == DefenseSession::Kind::matchFlow ? 5 : 3;
    // The game's reset still puts some fields back to kickoff. The attempt starts over instead.
    const auto ballNow = ball.GetLocation();
    const auto ballMoving = ball.GetVelocity();
    if (!session.place && (session.phase == Phase::windup || session.phase == Phase::playing) && session.lastBall
        && training::resetToKickoff(*session.lastBall, {ballNow.X, ballNow.Y, ballNow.Z},
                                    {ballMoving.X, ballMoving.Y, ballMoving.Z}, training::standardRadius)) {
        if (session.focused()) NavigateDefense(training::ShotDirection::next);
        else session.place = true;
    }
    session.lastBall = training::Position{ballNow.X, ballNow.Y, ballNow.Z};
    const auto& entry = session.order[session.playlist.shot()];
    const auto slot = entry.index;
    if (session.place) {
        session.place = false;
        session.lastBall.reset();
        session.clear = {};
        session.playerTouched = session.attackerTouched = false;
        session.dailyWon = false;
        if (dailyActive_) dailyMechanics_ = {};
        session.waitingOnGoal = false;
        session.conceded = false;
        session.elapsed = 0;
        session.message = "";
        session.sign = 1;
        attacker.SetInput({});
        attacker.SetbJumped(0);
        attacker.SetbDoubleJumped(0);
        attacker.SetbCanJump(1);
        server.ResetPickups();
        heldBoost_.reset();
        player.SetbJumped(0);
        player.SetbDoubleJumped(0);
        player.SetbOnGround(1);
        ball.Stop();
        if (offensiveDrill) {
            ResetGroundBot();
            session.armed = false;
            session.localTouch = session.playerTouched = false;
            session.startedAt = -1.f;
            session.phase = Phase::windup;
        } else {
            ChooseDefensePlay(slot);
            if (session.focused() && session.focusedRetry.used
                && session.retryPopupAt == std::chrono::steady_clock::time_point{}) {
                session.retryPopupAt = now;
            }
            const auto& sc = *session.play.clip;
            player.SetbCanJump(1);
            player.SetInput(ControllerInput{});
            attacker.SetInput(ControllerInput{});
            ApplyBoostPolicy(player, 3, sc.defenderBoost, true);
            session.armed = false;
            session.localTouch = session.playerTouched = false;
            session.startedAt = -1.f;
            session.attackerRun = {};
            session.releaseTick = 0;
            ResetGroundBot();
            if (auto boost = attacker.GetBoostComponent()) {
                boost.SetUnlimitedBoost2(0);
                boost.SetUnlimitedBoostRefCount(0);
                boost.SetBoostAmount(1.f);
            }
            // Contact is real now. Being run over must not end a save attempt.
            playerDemos_.hold(player);
            ascend::preventDemos(attacker);
            placeMotion(attacker, session.play.poseAt(0.f, true, entry.mirrored).motion);
            cvarManager->log(std::string{"Defense scenario "} + sc.id + (entry.mirrored ? " (mirrored)" : "")
                + " moved " + std::to_string(session.play.shift.x) + " " + std::to_string(session.play.shift.y));
            session.phase = Phase::windup;
        }
    }
    if (offensiveDrill && session.phase == Phase::windup && session.startedAt < 0.f) {
        const auto input = player.GetInput();
        const bool pressed = std::abs(input.Throttle) > .1f || std::abs(input.Steer) > .15f
            || input.Jump || input.ActivateBoost || input.HoldingBoost;
        if (!pressed) session.armed = true;
        const bool release = session.armed && pressed && !AnnouncementHolding();
        int realistic = 50;
        int defenderBoostPct = 55;
        const auto placeOffensive = [&](const GroundSetup& gs, bool mirrored, bool launch) {
            const float m = mirrored ? -1.f : 1.f;
            const float yawRad = (mirrored ? (180.f - gs.carYawDeg) : gs.carYawDeg) * (std::numbers::pi_v<float> / 180.f);
            const float defYawRad = (mirrored ? (180.f - gs.defYawDeg) : gs.defYawDeg) * (std::numbers::pi_v<float> / 180.f);
            player.Stop();
            player.SetLocation({m * gs.carX, gs.carY, 17.f});
            player.SetCarRotation({0, static_cast<int>(yawRad / rotationUnit), 0});
            player.SetAngularVelocity({}, false);
            player.SetVelocity(launch ? Vector{m * gs.carVX, gs.carVY, 0.f} : Vector{});
            player.SetbJumped(0);
            player.SetbDoubleJumped(0);
            player.SetbOnGround(1);
            attacker.Stop();
            attacker.SetLocation({m * gs.defX, gs.defY, 17.f});
            attacker.SetCarRotation({0, static_cast<int>(defYawRad / rotationUnit), 0});
            attacker.SetAngularVelocity({}, false);
            attacker.SetVelocity(launch ? Vector{m * gs.defVX, gs.defVY, 0.f} : Vector{});
            attacker.SetbJumped(0);
            attacker.SetbDoubleJumped(0);
            attacker.SetbOnGround(1);
            ball.Stop();
            ball.SetLocation({m * gs.ballX, gs.ballY, gs.ballZ});
            ball.SetVelocity(launch ? Vector{m * gs.ballVX, gs.ballVY, gs.ballVZ} : Vector{});
            realistic = gs.realisticBoost;
            defenderBoostPct = gs.defenderBoost;
        };
        if (session.kind == DefenseSession::Kind::groundGame) {
            placeOffensive(groundSetups[slot], entry.mirrored, release);
        } else if (slot == 0) {
            const auto& shot = *session.offenseAerial;
            // Translate the pack approach and falling feed together into the player's half.
            constexpr float offenseOffsetY = -3500.f;
            auto ballStart = gameVector(shot.ball);
            ballStart.Y += offenseOffsetY;
            player.Stop();
            player.SetLocation({shot.car.x, shot.car.y + offenseOffsetY, 17.f});
            player.SetCarRotation({shot.pitch, shot.yaw, shot.roll});
            player.SetAngularVelocity({}, false);
            const auto forward = RotatorToVector({shot.pitch, shot.yaw, shot.roll});
            player.SetVelocity(release ? forward * shot.carSpeed : Vector{});
            placeGroundCar(attacker, 436.f, 2200.f, ballStart.X, ballStart.Y, release ? 700.f : 0.f, 1.f);
            ball.Stop();
            ball.SetLocation(ballStart);
            ball.SetVelocity(release ? gameVector(shot.velocity) : Vector{});
            realistic = 60;
            defenderBoostPct = 35;
        } else {
            const auto& roll = session.rankTier == training::offenseBotRanks.back()
                ? advancedOffenseRoll : offenseRoll;
            placeOffensive(roll, false, release);
            if (release) ball.SetAngularVelocity({-roll.ballVY / roll.ballZ, 0, 0}, false);
        }
        ApplyBoostPolicy(player, boostSlot, realistic, true);
        if (auto dBoost = attacker.GetBoostComponent()) {
            dBoost.SetUnlimitedBoost2(0);
            dBoost.SetUnlimitedBoostRefCount(0);
            dBoost.SetBoostAmount(std::clamp(defenderBoostPct, 0, 100) / 100.f);
        }
        session.elapsed = 0;
        if (!release) return;
        session.startedAt = ball.GetPhysicsTime();
        ++sessionAttempts_;
        if (!attemptCountedUnique_) {
            attemptCountedUnique_ = true;
            ++sessionUniqueShots_;
        }
        {
            std::lock_guard lock(uiMutex_);
            const auto& boostSettings = warmup_.active ? warmup_.currentSettings : settings_;
            if (!boostSettings.boostUnlimited(boostSlot)) {
                auto pBoost = player.GetBoostComponent();
                const float startBoost = pBoost ? std::clamp(pBoost.GetCurrentBoostAmount(), 0.f, 1.f) : 1.f;
                attemptPrevBoost_ = startBoost;
                attemptBoostTracking_ = true;
                sessionStartBoostSum_ += startBoost;
                ++sessionBoostAttempts_;
            } else {
                attemptBoostTracking_ = false;
            }
        }
        if (dailyActive_) {
            if (playlistStarted_ == std::chrono::steady_clock::time_point{})
                playlistStarted_ = std::chrono::steady_clock::now();
        }
        session.phase = Phase::playing;
        return;
    }
    if (!offensiveDrill && (session.phase == Phase::windup || session.phase == Phase::playing)) {
        if (!session.play.clip) ChooseDefensePlay(slot);
        const auto& sc = *session.play.clip;
        const float nowPhysics = ball.GetPhysicsTime();
        if (session.startedAt < 0.f) {
            const auto input = player.GetInput();
            const bool pressed = std::abs(input.Throttle) > .1f || std::abs(input.Steer) > .15f
                || input.Jump || input.ActivateBoost || input.HoldingBoost;
            if (!pressed) session.armed = true;
            const bool release = session.armed && pressed && !AnnouncementHolding();
            placeRecordedDefender(player, session.play.defenderStart, release, entry.mirrored);
            ApplyBoostPolicy(player, 3, sc.defenderBoost, true);

            session.elapsed = 0;
            if (!release) {
                playRecordedBall(ball, session.play.ball.data(), session.play.ball.size(), 0.f, true, entry.mirrored);
                ControllerInput controls{};
                DriveRecordedAttacker(attacker, player, ball, controls);
                attacker.SetInput(controls);
                return;
            }
            session.startedAt = nowPhysics;
            session.attackerRun = {};
            ++sessionAttempts_;
            if (!attemptCountedUnique_) {
                attemptCountedUnique_ = true;
                ++sessionUniqueShots_;
            }
            {
                std::lock_guard lock(uiMutex_);
                const auto& boostSettings = warmup_.active ? warmup_.currentSettings : settings_;
                if (!boostSettings.boostUnlimited(3)) {
                    auto pBoost = player.GetBoostComponent();
                    const float startBoost = pBoost ? std::clamp(pBoost.GetCurrentBoostAmount(), 0.f, 1.f) : 1.f;
                    attemptPrevBoost_ = startBoost;
                    attemptBoostTracking_ = true;
                    sessionStartBoostSum_ += startBoost;
                    ++sessionBoostAttempts_;
                } else {
                    attemptBoostTracking_ = false;
                }
            }
            if (dailyActive_) {
                if (playlistStarted_ == std::chrono::steady_clock::time_point{})
                    playlistStarted_ = std::chrono::steady_clock::now();
            }
            cvarManager->log(std::string{"Defense started: "} + sc.id);
            auto body = attacker.GetBodyFXActor();
            cvarManager->log("Attacker view: hidden=" + std::to_string(attacker.GetbHidden())
                + " hiddenSelf=" + std::to_string(attacker.GetbHiddenSelf())
                + " frozen=" + std::to_string(attacker.GetbFrozen())
                + " bodyHidden=" + (body ? std::to_string(body.GetbHidden()) : std::string{"none"})
                + " loadout=" + std::to_string(attacker.GetbLoadoutSet())
                + " ignoreSync=" + std::to_string(attacker.GetbIgnoreSyncing())
                + " collides=" + std::to_string(attacker.GetbCollideActors()) + std::to_string(attacker.GetbBlockActors())
                + " lastRendered=" + std::to_string(attacker.GetLastRenderTime()));
        }
        const float seconds = std::max(0.f, nowPhysics - session.startedAt);
        ControllerInput controls{};
        DriveRecordedAttacker(attacker, player, ball, controls);
        attacker.SetInput(controls);
        if (!updateRecordedBall(seconds)) return;
    }
    if (session.phase != Phase::playing) {
        if (session.phase == Phase::result) attacker.SetInput({});
        ApplyBoostPolicy(player, boostSlot, 50, false);
        return;
    }
    ApplyBoostPolicy(player, boostSlot, 50, false);
    if (attemptBoostTracking_) {
        auto pBoost = player.GetBoostComponent();
        const float curBoost = pBoost ? std::clamp(pBoost.GetCurrentBoostAmount(), 0.f, 1.f) : attemptPrevBoost_;
        if (curBoost < attemptPrevBoost_) {
            sessionBoostUsedSum_ += static_cast<double>(attemptPrevBoost_ - curBoost);
        }
        attemptPrevBoost_ = curBoost;
    }
    if (offensiveDrill) {
        ControllerInput controls{};
        if (!session.place && session.startedAt >= 0.f && !GamePaused())
            DriveGroundDefender(attacker, player, ball, controls);
        attacker.SetInput(controls);
        if (session.elapsed >= 12.f && atFloor) {
            attacker.SetInput({});
            attemptBoostTracking_ = false;
            if (!dailyActive_) {
                firstTryAvailable_ = false;
                progress_.streak = 0;
            }
            session.message = "Time expired";
            session.elapsed = 0;
            session.phase = Phase::result;
        }
        return;
    }
    const auto at = ball.GetLocation();
    const float playerGap = (at - player.GetLocation()).magnitude();
    const float attackerGap = (at - attacker.GetLocation()).magnitude();
    const auto vel = ball.GetVelocity();
    const float signedY = at.Y * session.sign, signedVy = vel.Y * session.sign;
    const bool controlled = !session.openings.empty() && session.clear.controls(
        playerGap, attackerGap, (vel - player.GetVelocity()).magnitude(), signedY, signedVy, delta);
    const bool stopped = !session.openings.empty() && session.clear.stopped(
        playerGap, attackerGap, at.X, vel.X, signedY, signedVy, delta);
    const auto foeVelocity = attacker.GetVelocity();
    const auto chase = (at + vel * .6f - attacker.GetLocation() - foeVelocity * .6f).magnitude();
    const bool contest = !session.openings.empty() && defense::stillDangerous(
        at.X, signedY, vel.X, signedVy, attackerGap, chase);
    // A stopped shot counts even if the rebound would invite a follow-up in Live.
    const bool focusedStop = session.focused() && (session.playerTouched || session.attackerRun.bumped)
        && session.elapsed >= .45f && signedY > -5120.f
        && (signedVy >= 0.f || (std::abs(at.X) > 1100.f && at.X * vel.X >= 0.f)
            || (session.elapsed > 1.2f && vel.magnitude() < 140.f && signedY > -4850.f));
    const bool safe = focusedStop || controlled || (!contest && (stopped ||
        session.clear.cleared(defense::distanceFromGoal({at.X, at.Y, at.Z}, session.sign))));
    if (safe || (session.focused() && session.elapsed >= 5.f) || defense::expired(session.elapsed, atFloor)) {
        const bool cleared = (safe || (session.openings.empty() && session.playerTouched)) && (!dailyActive_ || dailyMechanics_.touched);
        attemptBoostTracking_ = false;
        session.saves += cleared;
        session.dailyWon |= cleared;
        if (!dailyActive_) {
            if (cleared) {
                ++progress_.goals;
                if (firstTryAvailable_) ++sessionFirstTryGoals_;
                firstTryAvailable_ = true;
                attemptCountedUnique_ = false;
                ++progress_.streak;
                sessionBestStreak_ = std::max(sessionBestStreak_, progress_.streak);
            } else {
                firstTryAvailable_ = false;
                progress_.streak = 0;
            }
        }
        RecordDefense(cleared);
        session.message = controlled ? "Possession won" : !cleared ? "Time expired" : stopped ? "Attack stopped" : "Saved";
        session.elapsed = 0;
        session.phase = Phase::result;
    }
}

#include "BotMatchRuntime.inl"
