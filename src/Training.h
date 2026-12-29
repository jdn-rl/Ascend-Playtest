#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <istream>
#include <random>
#include <span>
#include <vector>
#include <string>

#include "ScreenOcclusion.h"
#include "Palette.h"
#include "SessionHistory.h"
#include "StatsHistory.h"

namespace training {

struct Position {
    float x, y, z;
};

struct QuatSample {
    float w = 1, x = 0, y = 0, z = 0;
};
QuatSample slerpQuatShortest(QuatSample a, QuatSample b, float t);
QuatSample mirrorQuatX(QuatSample q);

inline constexpr float goalHalfWidth = 893.0f;
inline constexpr float goalHeight = 642.0f;
inline constexpr float goalTopRadius = 110;
inline constexpr float goalBottomRadius = 32;
inline constexpr float openingRadius = 55;
inline constexpr float blockerY = 5120.0f;
inline constexpr float standardRadius = 91.25f;
inline constexpr float attemptSeconds = 10.0f;
inline constexpr std::size_t minimumPackSize = 8;
inline constexpr std::size_t maximumPackSize = 500;
inline constexpr float blockerRetrySeconds = .7f;
// A blocked attempt is already decided, so it retries after the feedback delay
// even while the ball is airborne. Only a live attempt waits for the floor.
struct ShotClock {
    float elapsed = 0;
    float blockedElapsed = 0;
    bool blockedDone() const { return blockedElapsed >= blockerRetrySeconds; }
    bool advance(float seconds, bool running, bool blocked, bool useAttemptTimer, bool grounded);
};

enum class Exercise { striker, doubleTaps, aerialShots };
enum class PlaySurface { goalBarrier, arenaWall, backboard, backboardPanel, ceiling };
// Whether a ball contact decides the attempt. Double Taps and Aerial Shots play
// off the walls, and a moving backboard panel can still return a usable ball.
// Nothing scores through the goal barrier, so it ends every attempt.
constexpr bool contactEndsPlay(Exercise exercise, PlaySurface surface, bool playerTouchedBall)
{
    if (surface == PlaySurface::goalBarrier) return true;
    return exercise == Exercise::striker && playerTouchedBall
        && (surface == PlaySurface::arenaWall || surface == PlaySurface::backboard);
}
// What stands in the goal when there is a difficulty: a barrier to shoot past (still, moving or a keeper), or a target to hit.
enum class MovingBarrierMode { off, movingOpening, realisticKeeper, target };
inline constexpr std::array<const char*, 3> movingBarrierNames{
    "Static", "Default", "Realistic Keeper"
};
// A moving opening slows down for far setups, so a long shot is about aiming, not guessing where the gap will be.
// Distance is from the ball's start to the target goal's center, in uu.
inline float barrierPaceForDistance(float distance)
{
    return 1.f - 0.55f * std::clamp((distance - 3000.f) / 5000.f, 0.f, 1.f);
}
inline constexpr std::array<const char*, 2> limitedBoostNames{
    "Full", "Realistic"
};
bool shouldRetryWallHit(Exercise exercise, bool playerTouchedBall, Position normal, bool onBackWall = false);
bool nearBackWall(float y, float plane);
bool reboundedFromBackWall(Position position, float previousYSpeed, float ySpeed, float plane);
// A bounce off a side wall or a corner that happened between two samples.
bool reboundedFromSideWall(Position position, Position previousVelocity, Position velocity);
inline constexpr std::array exerciseNames{"Striker", "Double Taps", "Aerial Shots"};
inline constexpr std::array<const char*, 3> tierNames{"Beginner", "Intermediate", "Advanced"};
inline constexpr std::array<const char*, 3> mechanicsTierNames{"Easy", "Intermediate", "Advanced"};
inline constexpr std::array offenseBotRanks{0, 4, 7};
// Offense settings and saved Warmup routines use the original rank indices.
constexpr int offenseDifficulty(int rank) { return rank <= 2 ? 0 : rank <= 4 ? 1 : 2; }
inline constexpr int recordTierCount = 9;
struct PackShot {
    Position car, ball, velocity;
    int pitch, yaw, roll;
    std::string packCode;
    int sourceRound;
    float carSpeed = 0;
    int realisticBoost = -1;
    bool suppliedBackboard = false;
    bool promoted = false; // Moved over from New Shots. Keeps its own boost and stays out of the benchmark.
};
// Whether the ball is thrown up hard enough to come off the ceiling.
inline bool reachesCeiling(const PackShot& shot)
{
    return shot.velocity.z > 0.f && shot.ball.z + shot.velocity.z * shot.velocity.z / 1300.f > 1950.f;
}
// Car speed for a playlist start: the shot's own where it has one, otherwise one worked out from the setup.
// Tier 0 is Easy.
float startCarSpeed(Exercise exercise, const PackShot& shot, int tier);
int realisticStartBoost(Exercise exercise, const PackShot& shot, int tier,
                        std::optional<std::size_t> slot = std::nullopt);
inline constexpr std::array aerialSetupNames{"All Setups", "Mid-Wall Setups",
    "Ground-to-Air Setups", "Far Ground-to-Air Setups", "Cross-Map Sidewall Setups",
    "Own-Corner Crossmaps", "Own-Backwall Roll-Ups", "Airborne Ball Pickups", "Corner Setups"};
inline constexpr std::array aerialSetupIds{"sidewall", "ground-to-air", "far-ground-to-air",
    "cross-map-sidewall", "own-corner-roll-up", "own-backwall-roll-up", "airborne-pickup", "corner"};

inline int aerialSetupType(const PackShot& shot)
{
    // Reviewed rounds whose playable wall approach happens after the opening feed.
    if (shot.packCode == "71B1-828E-5036-F338" && shot.sourceRound == 13) return 1;
    if (shot.packCode == "1839-0F86-CE07-EE1F" && shot.sourceRound == 20) return 4;
    if (shot.packCode == "0BFE-2943-AC6C-E032" && shot.sourceRound == 7) return 8;
    if (shot.packCode == "1839-0F86-CE07-EE1F" && shot.sourceRound == 11) return 5;

    const auto& [x, y, z] = shot.ball;
    const auto& [vx, vy, vz] = shot.velocity;
    const float side = std::abs(x);
    const float outwardSpeed = std::copysign(1.f, x) * vx;
    const bool lowRoll = z < 260.f && vz > -120.f && vz < 350.f;
    const bool risingOnWall = z >= 200.f && vz > 50.f;
    const bool farHalf = y <= -1700.f && shot.car.y < -700.f;

    // Predict the contact for low feeds. Starting close to a wall alone does not count.
    const float backTime = vy < -140.f ? std::max(0.f, (y + 4800.f) / -vy) : 10.f;
    const float backX = std::abs(x + vx * backTime);
    const bool rollsToEnd = y < -3000.f && lowRoll && backTime <= 1.f;
    const float cornerTime = outwardSpeed - vy > 150.f
        ? std::max(0.f, (7900.f - side + y) / (outwardSpeed - vy)) : 10.f;
    const bool rollsToCorner = y < -3200.f && side > 2400.f && lowRoll && cornerTime <= .85f
        && y + vy * cornerTime < -3800.f && side + outwardSpeed * cornerTime > 2950.f;
    if (rollsToCorner || (y < -3600.f && side > 2550.f && risingOnWall
        && side - y > 7900.f && outwardSpeed > -300.f && vy < 300.f)) return 5;
    if ((rollsToEnd && backX > 950.f && backX < 3020.f)
        || (y < -4750.f && side > 900.f && side < 3100.f && risingOnWall && vy < 350.f)) return 6;

    const bool atSidewall = side > 3800.f && (z > 145.f || outwardSpeed > 0.f)
        && outwardSpeed > -450.f;
    const bool rollingToSidewall = side >= 2900.f && outwardSpeed > 140.f
        && (3850.f - side) / outwardSpeed < .65f
        && (lowRoll || (z < 550.f && vz > -500.f && vz < 900.f));
    if (y > 2800.f && side > 2400.f && side < 3800.f && side + y > 5700.f && outwardSpeed > 0.f
        && (lowRoll || risingOnWall || z < 550.f)) return 8;
    if (atSidewall || rollingToSidewall) return farHalf ? 4 : 1;
    if (z <= 360.f && shot.car.z < 100.f && vz < 1000.f) return farHalf ? 3 : 2;
    return 7;
}

// One setup, whichever side it is played from.
inline std::string shotKey(const PackShot& shot) { return shot.packCode + '/' + std::to_string(shot.sourceRound); }

// What to try from an Aerial Shots start, shown after "Hint:" when Shot Hints is on. The ball's flight says more than
// the setup's name, so where the ball is going is read first. Easy is never told to flip reset.
inline const char* aerialShotHint(const PackShot& shot, int tier)
{
    const auto& v = shot.velocity;
    const auto& ball = shot.ball;
    const float level = std::hypot(v.x, v.y);
    if (level < 500.f && v.z <= 0.f && ball.z > 450.f)
        return tier == 0 ? "try meeting it early" : "try a flip reset or air dribble";
    if (level < 500.f && v.z <= 0.f && ball.z > 150.f) return "try an air dribble off the bounce";
    if (ball.z > 600.f && v.y > 900.f) return "try a double tap";
    // Seconds to the side wall the ball is heading for, which may be across the pitch.
    const float outward = std::copysign(1.f, ball.x) * v.x;
    const float toWall = (3900.f - ball.x * std::copysign(1.f, v.x)) / std::max(1.f, std::abs(v.x));
    const bool across = std::abs(v.x) > 1000.f && std::abs(v.x) > 2.f * std::abs(v.y);
    if ((outward > 500.f && toWall < 2.2f) || (across && toWall < 4.f))
        return tier == 0 ? "try a wall air dribble" : "try a wall air dribble or flip reset";
    constexpr std::array bySetup{
        "try a wall air dribble",
        "try popping it up to air dribble",
        "try a ground-to-air dribble",
        "try a wall air dribble",
        "try a corner air dribble",
        "try a back wall air dribble",
        "try an early touch",
        "try a corner air dribble"};
    return bySetup[static_cast<std::size_t>(aerialSetupType(shot) - 1)];
}

inline bool matchesAerialSetup(const PackShot& shot, int filter)
{
    return filter == 0 || aerialSetupType(shot) == filter;
}

// The aerial filter is a mask over the setups listed after "All Setups"; zero means no filter.
inline constexpr int aerialSetupCount = static_cast<int>(aerialSetupNames.size()) - 1;
inline constexpr int allAerialSetupBits = (1 << aerialSetupCount) - 1;
// Every setup is off. Nothing matches, so Play waits until one is chosen.
inline constexpr int noAerialSetups = 1 << aerialSetupCount;

inline bool matchesAerialSetups(const PackShot& shot, int mask)
{
    return mask == 0 || (mask & (1 << (aerialSetupType(shot) - 1))) != 0;
}

constexpr int toggleAerialSetup(int mask, int index)
{
    const int next = (mask & allAerialSetupBits) ^ (1 << index);
    return next != 0 ? next : noAerialSetups;
}

// The selected setup the authored shot belongs to, or null without a filter.
inline const char* selectedAerialSetupName(const PackShot& shot, int mask)
{
    if (mask == 0) return nullptr;
    const int filter = aerialSetupType(shot);
    return (mask & (1 << (filter - 1))) != 0 ? aerialSetupNames[filter] : nullptr;
}

// The new bit layout is stored above the old range, including the empty checklist state.
inline constexpr int aerialSetupsVersionOffset = 256;
constexpr int encodeAerialSetups(int mask) { return aerialSetupsVersionOffset + mask; }
constexpr int decodeAerialSetups(int stored)
{
    if (stored >= aerialSetupsVersionOffset && stored <= aerialSetupsVersionOffset + noAerialSetups)
        return stored - aerialSetupsVersionOffset;
    const int legacy = stored >= -63 && stored < 0 ? -stored
        : stored >= 1 && stored <= 6 ? 1 << (stored - 1) : 0;
    constexpr std::array replacements{0b0001001, 0b0000110, 0b0111100,
        0b0001100, 0b0010000, 0b0100000};
    int migrated = 0;
    for (int index = 0; index < static_cast<int>(replacements.size()); ++index)
        if ((legacy & (1 << index)) != 0) migrated |= replacements[index];
    return migrated;
}

inline constexpr std::array trainingTimeLabels{"Striker", "Double Taps", "Aerial Shots", "Defense",
    "Ground Game", "Offense", "Freeplay", "Daily Challenge", "The Benchmark", "Mechanics Lab"};

Position packLaunchVelocity(float pitch, float yaw, float speed);
PackShot mirrorShot(PackShot shot);
using PackCatalog = std::array<std::vector<PackShot>, tierNames.size()>;
std::optional<PackCatalog> loadPackCatalog(std::istream& input, bool twoTiers = false, bool hasCarSpeed = false);

struct ShotSetup {
    std::size_t index = 0;
    bool mirrored = false;
    float blockerVariation = 0;
    float speedVariation = 0;
    float angleVariation = 0;
    float carOffsetVariation = 0;
    float carYawVariation = 0;
    float shiftX = 0, shiftY = 0;
};
// The most a shot may change while staying the same shot. Zero everywhere plays it exactly as authored.
struct ShotEnvelope {
    float speedPct = 0, angleDeg = 0;     // The feed.
    float carOffset = 0, carYawDeg = 0;   // The car, sideways and turned.
    float shiftX = 0, shiftY = 0;         // Car and ball together, so their relationship is untouched.
    float widest = 4;                     // How many times these bounds the shot can take in play.
    bool any() const { return speedPct || angleDeg || carOffset || carYawDeg || shiftX || shiftY; }
};
constexpr float dot2(Position v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
PackShot applyShotVariation(ShotEnvelope bounds, const ShotSetup& setup, PackShot shot, int percent = 100, float reach = 1.f);
// The screened bounds for a catalog shot, or none when that slot holds a shot that was never screened.
ShotEnvelope shotEnvelope(Exercise exercise, int tier, std::size_t slot, const PackShot& shot);
// Normal training uses this many times the screened bounds. Benchmark and the screening tool use 1.
inline constexpr float playVarianceReach = 4.f;
// The share of a screened ball speed change that is played (the player: less ball speed variance in every mode, then
// 20% less again).
inline constexpr float ballSpeedShare = .4f;
// Striker shots from behind the halfway line. A small change at the start has a long way to grow there.
inline constexpr float strikerLongShotReach = 2.5f;
// Double Taps plays 40% tighter variance across all screened bounds.
inline constexpr float doubleTapVarianceShare = .6f;
PackShot applyScreenedVariation(Exercise exercise, int tier, const ShotSetup& setup, PackShot shot, int percent = 100,
                                float reach = 1.f);
// A fresh variation of the same shot on the same side. Every reset rolls one, like variance in the game's own training.
void rollVariation(ShotSetup& setup, std::mt19937& rng);
std::vector<ShotSetup> shuffleShots(std::size_t count, std::mt19937& rng,
                                    std::span<const ShotSetup> previous = {}, std::optional<std::size_t> last = {});

// Local +Y always points through the target. A half turn maps the same shot to blue.
Position orient(Position point, float sign);

struct Rectangle {
    float left, right, bottom, top;
};

Rectangle opening(float width, float height, float horizontal, float lift);
std::array<Rectangle, 4> blockedPanels(Rectangle hole);

enum class Difficulty { easy, medium, hard, fullGoal };
// A goal setting is a difficulty and what stands in the goal at it. fullGoal is an open goal, whatever the other says.
constexpr bool targetUp(Difficulty difficulty, MovingBarrierMode movement)
{
    return difficulty != Difficulty::fullGoal && movement == MovingBarrierMode::target;
}
constexpr bool barrierUp(Difficulty difficulty, MovingBarrierMode movement)
{
    return difficulty != Difficulty::fullGoal && movement != MovingBarrierMode::target;
}
// Player, December 25, 2026: keep targets out of conventional shooting playlists. The drills still know how to stand one.
inline constexpr bool goalTargetsInDrills = false;
// A setting saved with a target comes back as an open goal while they are off.
constexpr void keepGoalSetting(Difficulty& difficulty, MovingBarrierMode& movement)
{
    if (goalTargetsInDrills || movement != MovingBarrierMode::target) return;
    difficulty = Difficulty::fullGoal;
    movement = MovingBarrierMode::off;
}
// Where records, heat maps and history file a goal setting: the barrier's difficulty, and past those the target's.
inline constexpr int goalSlots = 7;
constexpr int goalSlot(Difficulty difficulty, MovingBarrierMode movement)
{
    return static_cast<int>(difficulty) + (targetUp(difficulty, movement) ? 4 : 0);
}
enum class RecordResult { none, newRecord, extension };

struct StreakRecords {
    RecordResult score(int tier, Difficulty barrier, int streak, int& best,
                       MovingBarrierMode movement = MovingBarrierMode::off);
    bool isRecord(int tier, Difficulty barrier, MovingBarrierMode movement = MovingBarrierMode::off) const;

private:
    std::array<std::array<bool, goalSlots>, recordTierCount> celebrated_{};
};

inline constexpr std::array<const char*, 4> difficultyNames{
    "Disabled", "Easy", "Medium", "Hard"
};
Rectangle targetOpening(Difficulty difficulty, std::size_t shot, bool groundAccess = false, int tier = 0,
                        float variation = 0.f);
Rectangle movingTargetOpening(Difficulty difficulty, std::size_t shot, bool groundAccess, int tier,
                              float variation, float timeSeconds);
struct KeeperMotion {
    float centerX = 0;
    float bottom = 0;
    float pace = 1;
    float jumpRemaining = 0;
    float jumpHeight = 0;
    float recovery = 0;
};
// Distances up the pitch toward the keeper's goal (the line is at 5120) where it starts and fully follows the ball,
// per barrier difficulty (Easy, Medium, Hard). Harder keepers read the ball from farther out, but all of them
// still wait in the middle while it is at midfield.
inline constexpr std::array<float, 3> keeperNoticesBallY{1500.f, 700.f, 200.f};
inline constexpr std::array<float, 3> keeperTracksBallY{2900.f, 2300.f, 1700.f};
KeeperMotion startKeeper(Difficulty difficulty, std::mt19937& rng);
void advanceKeeper(KeeperMotion& motion, Difficulty difficulty, Position localBall, float delta);
Polygon keeperBlockerPolygon(Difficulty difficulty, const KeeperMotion& motion);
void updateKeeperBlockerPolygon(Polygon& polygon, Difficulty difficulty, const KeeperMotion& motion);
// Animated example for menus without a live ball.
Polygon keeperBlockerPolygon(Difficulty difficulty, float timeSeconds, float fieldSign = 1.f);
// The backboard defender panel is switched off for now. Set true to bring it back.
inline constexpr bool backboardPanelEnabled = false;
inline constexpr float backboardPanelTravelSpeed = 2300.f;
inline constexpr float backboardPanelInset = 32.f;
float advanceBackboardPanel(Difficulty difficulty, float travelSeconds, float delta,
                            float initialWallDistance, float wallDistance);
Rectangle backboardPanelBounds(Difficulty difficulty, int startSide, float travelSeconds);
Polygon backboardPanelOutline(Rectangle bounds);
Rectangle mirrorOpening(Rectangle hole);
bool needsGroundOpening(const PackShot& shot, int tier, float fieldSign);
// The player starts well behind the halfway line. From there an opening has to be reachable along the ground.
constexpr bool longShot(const PackShot& shot) { return shot.car.y < -450.f; }
float apertureCornerRadius(Rectangle hole, bool top, bool right);
Polygon roundedOutline(Rectangle box, bool goal);
std::vector<Line> goalBarrierBorder(Rectangle hole);
const std::vector<Line>& goalHexEdges();
inline constexpr Rectangle goalMouth{-goalHalfWidth, goalHalfWidth, 0, goalHeight};
constexpr bool openingEnclosed(Rectangle hole)
{
    return hole.left > goalMouth.left && hole.right < goalMouth.right
        && hole.bottom > goalMouth.bottom && hole.top < goalMouth.top;
}

bool atFreePlayKickoff(Position ball, Position velocity, float radius);
bool resetToKickoff(Position previous, Position ball, Position velocity, float radius);
// Whether a ball has been made smaller than this, going by the scale it reports. One the game has just made reports
// 0 and is full size. Resizing it swaps its physics body, which crashes the game if the kickoff lock is still on it.
constexpr bool shrunkBall(float reportedScale, float below = .5f) { return reportedScale > 0.f && reportedScale < below; }
bool replayBallCrossedGoal(Position ball, float radius, float plane);

enum class Phase { idle, shooting, afterGoal, complete };
enum class ShotDirection { previous, next };

struct ReplayFrame {
    bool playable;
    bool replayActor;
    bool roundActive;
    bool kickoff;
    float elapsed;
    bool kickoffReset = false;
};

inline constexpr std::array<int, 4> timedDurations{5, 10, 15, 20};
inline constexpr int minimumTimedMinutes = 1;
inline constexpr int maximumTimedMinutes = 120;
inline constexpr float timeAttackStartSeconds = 35.0f;
inline constexpr float timeAttackGoalBonusSeconds = 6.0f;
inline constexpr float timeAttackFastBonusSeconds = 7.0f;
inline constexpr float doubleTapTimeAttackBounceBonusSeconds = 6.0f;
inline constexpr float doubleTapTimeAttackNoBounceBonusSeconds = 8.0f;
struct TimeAttackRules {
    float start, regular, clean;
};
constexpr TimeAttackRules timeAttackRules(Exercise exercise, int tier)
{
    const float bonusAdjustment = static_cast<float>(1 - std::clamp(tier, 0, 2));
    if (exercise == Exercise::doubleTaps) {
        constexpr std::array starts{40.f, timeAttackStartSeconds, 32.f};
        return {starts[std::clamp(tier, 0, 2)], doubleTapTimeAttackBounceBonusSeconds + bonusAdjustment,
                doubleTapTimeAttackNoBounceBonusSeconds + bonusAdjustment};
    }
    constexpr std::array starts{35.f, 30.f, 26.f};
    return {starts[std::clamp(tier, 0, 2)], timeAttackGoalBonusSeconds + bonusAdjustment,
            timeAttackFastBonusSeconds + bonusAdjustment};
}
constexpr float timeAttackPowerBonusSeconds(float speedKph, int tier)
{
    const float tierScale = 0.5f * static_cast<float>(std::clamp(tier, 0, 2) + 1);
    return std::clamp((speedKph - 95.f) / 20.f, 0.f, 2.f) * tierScale;
}
inline constexpr unsigned timeAttackCleanBonusFlag = 1u;
inline constexpr unsigned timeAttackPowerBonusFlag = 2u;
constexpr bool doubleTapShouldRetryFloor(bool playerTouchedBeforeBounce, bool bounce, bool allowBounces,
                                         bool timeAttack, bool reachedSurface)
{
    return playerTouchedBeforeBounce && bounce && (!allowBounces || (timeAttack && !reachedSurface));
}
inline constexpr float timeAttackPenaltySeconds = 2.0f;
inline constexpr int survivalMaxHearts = 5;
inline constexpr int survivalMaxHeartsForTier(int tier) { return tier == 0 ? 5 : tier == 1 ? 4 : 3; }
inline constexpr int survivalHealInterval = 5;
inline constexpr int dailyChallengeTarget = 5;
inline constexpr std::array<int, 5> streakMilestones{3, 5, 8, 12, 15};
inline constexpr std::array<const char*, 4> playModeNames{"Unlimited", "Timed", "Time Attack", "Survival"};

// Only what the touch, wheel-contact and backboard tracking can tell apart.
enum class AerialShotType { airDribble, flipReset, doubleTap, oneTouch, ground, doubleReset, tripleReset, twoTouch };
inline constexpr std::array<const char*, 8> aerialShotTypeNames{
    "Air Dribbles", "Flip Resets", "Double Taps", "One-Touch Aerials", "Ground Shots",
    "Double Flip Resets", "Triple+ Flip Resets", "Two-Touch Aerials"
};
constexpr AerialShotType classifyAerialGoal(int flipResets, bool doubleTap, int longestAirStreak, int airTouches)
{
    if (flipResets >= 3) return AerialShotType::tripleReset;
    if (flipResets == 2) return AerialShotType::doubleReset;
    if (flipResets == 1) return AerialShotType::flipReset;
    if (doubleTap) return AerialShotType::doubleTap;
    if (longestAirStreak >= 3) return AerialShotType::airDribble;
    if (airTouches >= 2) return AerialShotType::twoTouch;
    return airTouches == 1 ? AerialShotType::oneTouch : AerialShotType::ground;
}

inline constexpr const char* dailyObjectiveLabel(int kind)
{
    constexpr std::array labels{"Score a goal", "Score a double tap", "Score an aerial goal",
        "Save and clear", "Beat the defender and score", "Score after a flip reset", "Score off the backboard rebound"};
    return labels.at(kind);
}

struct DailyMechanics {
    bool touched = false;
    bool backboard = false;
    bool madeBackboardRebound = false;
    bool aerialTouch = false;
    bool doubleTap = false;
    bool reboundFinish = false;
    bool flipReset = false;

    void touch(bool airborne)
    {
        aerialTouch |= airborne;
        reboundFinish |= airborne && backboard;
        doubleTap |= airborne && madeBackboardRebound;
        touched = true;
    }
    bool qualifies(int kind) const
    {
        if (kind == 1) return doubleTap;
        if (kind == 2) return aerialTouch;
        if (kind == 5) return flipReset;
        if (kind == 6) return reboundFinish;
        return touched;
    }
};

int streakMilestoneTier(int streak);
bool isStreakMilestone(int streak);
std::uint32_t dailyChallengeSeed(int yyyymmdd, int rankBracket);
int rankTierToBracket(int skillRankTier);
const char* rankTierLabel(int skillRankTier);
int rankTierIconIndex(int skillRankTier);
// The icon of one tier, 1 (Bronze I) to 22 (Supersonic Legend), such as "Champion2.png".
std::string rankTierFile(int skillRankTier);
int utcDateKey(std::time_t utcNow);
int previousUtcDateKey(int yyyymmdd);

// Ball speed in km/h a shooting drill's goal has to cross the line at. Zero counts every goal.
inline constexpr std::array<int, 4> minShotSpeeds{0, 70, 90, 110};

struct WarmupBlock {
    // 0=Striker, 1=Double Taps, 2=Aerial Shots, 3=Defense, 4=Ground Game, 5=Offense, 6=Freeplay,
    // 7=Rings, 8=The Benchmark, 9=Bot Matches, 10=Workshop, 11=Aim Trainer.
    int target = 0;
    int tier = 0;
    int minutes = 2;
    bool enabled = true;
    bool allowBounces = true;
    bool unlimitedBoost = true;
    bool realisticBoost = false;
    Difficulty barrier = Difficulty::medium;
    MovingBarrierMode movingBarrier = MovingBarrierMode::off;
    int playMode = 0;
    // Workshop's map: empty plays any of them, workshopRandomFavorite a starred one, or the map's id.
    std::array<char, 20> map{};
    std::string_view mapId() const { return map.data(); }
    void setMap(std::string_view id)
    {
        map = {};
        if (id.size() < map.size()) std::ranges::copy(id, map.begin());
    }
    // Where it was dragged to in the builder: lower runs first, and equal places keep the usual order.
    int position = 0;
    bool operator==(const WarmupBlock&) const = default;
};

inline constexpr int warmupTargetCount = 12;
inline constexpr int aimWarmupTarget = 11;
namespace aim { inline constexpr int glyph = 15; }
inline constexpr int workshopWarmupTarget = 10, workshopGlyph = 14;
inline constexpr std::string_view workshopRandomFavorite = "*"; // As in Workshop.h.

inline constexpr WarmupBlock freeplayWarmupBlock{6, 0, 0, false, true, true, false,
    Difficulty::fullGoal, MovingBarrierMode::movingOpening};
inline constexpr WarmupBlock ringsWarmupBlock{7, 0, 0, false};
inline constexpr WarmupBlock benchmarkWarmupBlock{8, 0, 0, false};
inline constexpr WarmupBlock botMatchWarmupBlock{9, 3, 0, false, true, true, false,
    Difficulty::medium, MovingBarrierMode::off, 1};
inline constexpr WarmupBlock workshopWarmupBlock{workshopWarmupTarget, 0, 0, false};

inline constexpr WarmupBlock aimWarmupBlock{aimWarmupTarget, 0, 0, false};

// The drills in the order a warmup plays them.
template <std::size_t Count>
std::array<WarmupBlock, Count> inRunOrder(std::array<WarmupBlock, Count> blocks)
{
    std::ranges::stable_sort(blocks, {}, &WarmupBlock::position);
    return blocks;
}

struct WarmupRoutine {
    std::string name;
    std::array<WarmupBlock, warmupTargetCount> blocks{{
        {}, {}, {}, {}, {}, {}, freeplayWarmupBlock, ringsWarmupBlock, benchmarkWarmupBlock, botMatchWarmupBlock,
        workshopWarmupBlock, aimWarmupBlock}};
    bool favorite = false;
    bool operator==(const WarmupRoutine&) const = default;
};

struct GoalHitPoint;

struct MissZoneCount {
    std::string label;
    int count = 0;
};

struct RunSummary {
    int iconKind = 0; // 0=striker, 1=doubleTaps, 2=aerialShots, 3=defense, 4=groundGame, 5=matchFlow, 6=warmup, 7=daily
    std::string modeLabel;
    std::string tierLabel;
    std::string headlineLabel;
    std::string headlineValue;
    bool isNewRecord = false;
    int goals = 0;
    int attempts = 0;
    int firstTryGoals = 0;
    int bestStreak = 0;
    float maxSpeedKph = 0.f;
    float avgSpeedKph = 0.f;
    double elapsedSeconds = 0.0;

    std::string headlineDetail;
    int uniqueShots = 0;
    bool hasHeatmap = false;
    std::vector<GoalHitPoint> sessionHeatmap;
    std::vector<MissZoneCount> commonMisses;
    Difficulty openingDifficulty = Difficulty::fullGoal;
    bool openingTarget = false; // It was a target at that difficulty, not a barrier.
    int blockerColor = yellowBlockerIndex;
    CustomColor customBlockerColor{};
    bool showShotTypes = false;
    std::array<int, aerialShotTypeNames.size()> shotTypeCounts{};
    float boostPerAttempt = -1.f; // 100 is one full tank. Negative when it isn't tracked.
    int boostRule = -1;
    SummaryHistory history; // Earlier runs of the same mode, difficulty and barrier.
    bool isWarmupBlock = false;
    bool warmupHasNext = false;
    std::string warmupNextTitle;
    std::string outcomeNoun = "goals"; // Plural, for "22 of 31 shots" style details.
    std::string scoreRateLabel = "Shooting %";
    std::string recordValue;   // The record for the headline result, current run included.
    std::string previousValue; // What a new best replaced.
};

class Playlist {
public:
    Phase phase() const { return phase_; }
    std::size_t shot() const { return shot_; }
    std::size_t count() const { return completed_.size(); }
    std::size_t scored() const;
    bool replayRunning() const { return replayRunning_; }
    bool completed(std::size_t index) const { return completed_.at(index); }
    std::size_t adjacentShot(ShotDirection direction) const;
    std::optional<std::size_t> nextUnfinishedShot() const;
    std::optional<std::size_t> nextUnseenShot() const;
    void start(std::size_t count);
    void stop();
    void finish() { phase_ = Phase::complete; }
    void select(std::size_t index);
    bool score(bool expectReplay);
    bool beginGoalSequence(bool expectReplay, bool creditShot);
    void replayStarted();
    void replayFinished();
    void roundStarted();
    bool readyAfterGoal(ReplayFrame frame);
    void advance(std::optional<std::size_t> selected = std::nullopt);

private:
    Phase phase_ = Phase::idle;
    std::size_t shot_ = 0;
    std::vector<bool> completed_;
    std::vector<bool> presented_;
    bool expectReplay_ = false;
    bool replayRunning_ = false;
    bool replayFinished_ = false;
    bool roundStarted_ = false;
    bool sawInactiveRound_ = false;
    bool sawReplayActor_ = false;
    float kickoffTime_ = 0;
};

struct Rebound {
    Position location;
    Position velocity;
};

// Sweeps the goal approach between samples. The aperture reserves a full ball
// radius at its edges so a shot that clips a blocker cannot qualify.
std::optional<Rebound> blockerRebound(Position previous, Position current,
                                       Position velocity, float radius, Rectangle hole,
                                       float plane = blockerY);
std::optional<Rebound> keeperRebound(Position previous, Position current,
                                     Position velocity, float radius, const Polygon& blocker,
                                     float plane = blockerY);
std::optional<Rebound> backboardPanelRebound(Position previous, Position current, Position velocity,
                                            float radius, Rectangle panel, float plane);

struct GoalHitPoint {
    float x = 0;      // Normalized across goal mouth half-width (misses can exceed [-1, 1])
    float z = 0;      // Normalized across goal height (high misses can exceed 1)
    bool scored = false;
    int exercise = 0;
    int tier = 0;
    int barrier = 0;
    int mode = 0;     // Unlimited, Timed, Time Attack or Survival

    // Shots share a heat map only when the drill, difficulty, barrier and mode all match.
    bool sameHeatmap(const GoalHitPoint& other) const
    {
        return exercise == other.exercise && tier == other.tier && barrier == other.barrier && mode == other.mode;
    }
};

// Each heat map keeps its own latest shots, so a long session in one never empties another.
inline constexpr std::size_t heatmapShots = 50;
void addHeatmapShot(std::vector<GoalHitPoint>& shots, const GoalHitPoint& shot);

std::string classifyMissZone(float normX, float normZ);
std::vector<MissZoneCount> summarizeMissZones(std::span<const GoalHitPoint> hits, std::size_t limit = 3);
int clampTimedMinutes(int minutes);

struct ShotFlagEntry {
    std::string timestamp;
    std::string mode;
    std::string tier;
    int shotNumber = 0;
    std::string packCode;
    int sourceRound = 0;
    bool mirrored = false;
    std::string barrier;
    std::string boostMode;
    std::vector<std::string> tags;
    std::string description;
};
std::string formatShotFlagJson(const ShotFlagEntry& entry);
std::optional<ShotFlagEntry> parseShotFlagJson(std::string_view line);

} // namespace training
