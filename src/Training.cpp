#include "Training.h"
#include "ShotScreeningData.h"
#include "ShotVariationData.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace training {

RecordResult StreakRecords::score(int tier, Difficulty barrier, int streak, int& best, MovingBarrierMode movement)
{
    if (streak <= best) return RecordResult::none;
    best = streak;
    auto& celebrated = celebrated_[tier][goalSlot(barrier, movement)];
    if (celebrated) return RecordResult::extension;
    celebrated = true;
    return RecordResult::newRecord;
}

bool StreakRecords::isRecord(int tier, Difficulty barrier, MovingBarrierMode movement) const
{
    return celebrated_[tier][goalSlot(barrier, movement)];
}

bool ShotClock::advance(float seconds, bool running, bool blocked, bool useAttemptTimer, bool grounded)
{
    if (blocked) {
        blockedElapsed += seconds;
        return blockedDone();
    }
    if (running && useAttemptTimer) {
        elapsed = std::min(elapsed + seconds, attemptSeconds);
        return elapsed >= attemptSeconds && grounded;
    }
    return false;
}

Position orient(Position p, float sign)
{
    return {p.x * sign, p.y * sign, p.z};
}

bool shouldRetryWallHit(Exercise exercise, bool playerTouchedBall, Position normal, bool onBackWall)
{
    if (!contactEndsPlay(exercise, PlaySurface::arenaWall, playerTouchedBall)) return false;
    // The lower wall curves up from the floor, so its normal can point mostly upward.
    constexpr float flatSurfaceTolerance = .01f;
    return std::hypot(normal.x, normal.y) > std::max(flatSurfaceTolerance, -normal.z)
        || (onBackWall && std::abs(normal.y) > flatSurfaceTolerance);
}

bool nearBackWall(float y, float plane)
{
    // Include the curved ends and room for the ball to move between samples.
    constexpr float backWallBand = 430.f;
    return y * std::copysign(1.f, plane) >= std::abs(plane) - backWallBand;
}

bool reboundedFromSideWall(Position position, Position previousVelocity, Position velocity)
{
    // Side walls stand at |x| = 4096 and the corners at |x| + |y| = 8064. The bands include their curves.
    constexpr float band = 430.f, slant = .70710678f;
    const float sx = std::copysign(1.f, position.x), sy = std::copysign(1.f, position.y);
    const auto turned = [](float before, float after) { return before > 35.f && after < -35.f; };
    if (std::abs(position.x) >= 4096.f - band && turned(previousVelocity.x * sx, velocity.x * sx)) return true;
    return std::abs(position.x) + std::abs(position.y) >= 8064.f - band
        && turned((previousVelocity.x * sx + previousVelocity.y * sy) * slant, (velocity.x * sx + velocity.y * sy) * slant);
}

bool reboundedFromBackWall(Position position, float previousYSpeed, float ySpeed, float plane)
{
    const float towardWall = std::copysign(1.f, plane);
    return nearBackWall(position.y, plane) && previousYSpeed * towardWall > 35.f && ySpeed * towardWall < -35.f;
}

std::optional<PackCatalog> loadPackCatalog(std::istream& input, bool twoTiers, bool hasCarSpeed)
{
    PackCatalog catalog{};
    const auto loadTier = [&](std::vector<PackShot>& tier, std::size_t minimum, bool extended, bool promoted = false) {
        std::size_t count;
        if (!(input >> count) || count < minimum || count > maximumPackSize - tier.size()) return false;
        for (std::size_t i = 0; i < count; ++i) {
            PackShot shot{};
            shot.promoted = promoted;
            float pitch, yaw, speed;
            auto& c = shot.car;
            auto& b = shot.ball;
            if (!(input >> c.x >> c.y >> c.z >> shot.pitch >> shot.yaw >> shot.roll
                        >> b.x >> b.y >> b.z >> pitch >> yaw >> speed >> shot.packCode >> shot.sourceRound)) return false;
            if ((extended || hasCarSpeed)
                && (!(input >> shot.carSpeed) || !(shot.carSpeed >= 0 && shot.carSpeed <= 2300))) return false;
            if (extended && (!(input >> shot.realisticBoost >> shot.suppliedBackboard)
                || shot.realisticBoost < (promoted ? -1 : 0) || shot.realisticBoost > 100)) return false;
            const auto inArena = [](Position p) {
                return std::abs(p.x) <= 4100 && std::abs(p.y) <= 5900 && p.z >= 0 && p.z <= 2044;
            };
            if (shot.sourceRound < 1 || shot.packCode.size() != 19 || !inArena(c) || !inArena(b) || !(speed >= 0 && speed <= 6000)
                || !std::isfinite(pitch) || !std::isfinite(yaw)) return false;
            shot.velocity = packLaunchVelocity(pitch, yaw, speed);
            tier.push_back(std::move(shot));
        }
        return true;
    };
    for (std::size_t i = twoTiers ? 1 : 0; i < catalog.size(); ++i)
        if (!loadTier(catalog[i], twoTiers ? 1u : minimumPackSize, false)) return std::nullopt;
    input >> std::ws;
    if (!twoTiers && !input.eof()) {
        std::string extension;
        if (!(input >> extension) || extension != "ADDITIONAL_SHOTS_V1") return std::nullopt;
        for (auto& tier : catalog)
            if (!loadTier(tier, 0, true)) return std::nullopt;
        input >> std::ws;
        if (!input.eof()) {
            if (!(input >> extension) || extension != "PROMOTED_SHOTS_V1") return std::nullopt;
            for (auto& tier : catalog)
                if (!loadTier(tier, 0, true, true)) return std::nullopt;
            input >> std::ws;
        }
    }
    return input.eof() ? std::optional{catalog} : std::nullopt;
}

float startCarSpeed(Exercise exercise, const PackShot& shot, int tier)
{
    const bool easy = exercise == Exercise::aerialShots && tier == 0;
    // Speeds set by hand, over whatever the shot or the rule below would give: the player's flags, and the starts
    // tests/sim/ShotFinisher.cpp only scored with less speed than the rule gives, or with none.
    struct Fixed { std::string_view pack; int round; float speed; };
    static constexpr std::array<Fixed, 18> fixed{{
        // Flagged speeds and less car speed requests:
        {"1711-49F1-66CB-FC65", 45, 900.f}, {"C272-B586-A45A-3675", 17, 900.f}, // The player: less speed.
        {"E972-5851-A781-9331", 40, 300.f}, // The player: less car speed.
        {"6113-1A5D-9820-A454", 30, 350.f}, // The player: car too close.
        {"0624-600D-000E-F2A7", 5, 1100.f}, // The player: less car speed.
        {"1222-3834-B72B-D2BA", 7, 1000.f}, // The player: less car speed.
        {"AB99-C9E2-A0EE-533E", 8, 1300.f}, // The player: needs speed.
        {"DEC7-4CAD-1452-30D3", 1, 1000.f}, // The player: too close.
        {"3454-D3F9-62AC-3EC8", 1, 1300.f}, {"AB99-C9E2-A0EE-533E", 30, 1100.f},
        {"8BC4-1A4E-FA98-1EAB", 4, 0.f}, {"938B-1E9A-866D-001E", 2, 0.f}, {"E972-5851-A781-9331", 34, 0.f},
        {"C14D-16A4-3598-DECE", 1, 350.f}, {"71B1-828E-5036-F338", 6, 450.f}, {"938B-1E9A-866D-001E", 6, 500.f},
        {"22E5-79A9-C429-FCAD", 4, 500.f}, {"1839-0F86-CE07-EE1F", 14, 650.f},
    }};
    for (const auto& one : fixed)
        if (shot.sourceRound == one.round && shot.packCode == one.pack) return one.speed;
    // Wall and air starts keep what they were given. Easy never starts fast. A Striker floor start runs at three
    // quarters of its own speed (the player: decrease Striker starting car speed).
    if (shot.carSpeed > 0.f) {
        if (exercise == Exercise::striker && shot.car.z <= 55.f) return std::round(shot.carSpeed * .75f / 50.f) * 50.f;
        return easy && shot.car.z <= 55.f ? std::min(shot.carSpeed, 800.f) : shot.carSpeed;
    }
    if (shot.car.z > 55.f || shot.pitch || shot.roll) return shot.carSpeed;
    const float yaw = static_cast<float>(shot.yaw) * 2.f * std::numbers::pi_v<float> / 65536.f;
    const float fx = std::cos(yaw), fy = std::sin(yaw);
    const float dx = shot.ball.x - shot.car.x, dy = shot.ball.y - shot.car.y, toBall = std::hypot(dx, dy);
    const float far = std::clamp(toBall / 2500.f, .65f, 1.35f);
    float speed;
    if (exercise == Exercise::striker) {
        // Striker only needs to be rolling, less when the ball is close or off to the side.
        speed = toBall < 1500.f || dx * fx + dy * fy < .7f * toBall ? 300.f : 450.f;
    } else if (exercise == Exercise::doubleTaps) {
        speed = 900.f * far;
    } else {
        constexpr std::array bySetup{900.f, 700.f, 1000.f, 1100.f, 900.f, 800.f, 900.f, 800.f};
        speed = bySetup[static_cast<std::size_t>(aerialSetupType(shot) - 1)] * far;
        if (shot.ball.z > 2200.f) speed += 200.f;
        // Supersonic is 2200. Only a ball that is already flying fast lets the car get near it.
        const auto& v = shot.velocity;
        speed = std::min(speed, std::hypot(v.x, v.y, v.z) > 2500.f ? 1700.f : 1400.f);
        if (easy) speed = std::min(speed * .55f, 600.f);
    }
    // No faster than the clear floor ahead allows for about a second.
    float ahead = 10000.f;
    if (std::abs(fx) > .01f) ahead = std::min(ahead, (std::copysign(3900.f, fx) - shot.car.x) / fx);
    if (std::abs(fy) > .01f) ahead = std::min(ahead, (std::copysign(5000.f, fy) - shot.car.y) / fy);
    return std::round(std::max(300.f, std::min(speed, ahead)) / 50.f) * 50.f;
}

Position packLaunchVelocity(float pitch, float yaw, float speed)
{
    constexpr float radians = 6.28318530718f / 65536.0f;
    const float horizontal = speed * std::cos(pitch * radians);
    return {horizontal * std::cos(yaw * radians), horizontal * std::sin(yaw * radians),
            speed * std::sin(pitch * radians)};
}

PackShot mirrorShot(PackShot shot)
{
    shot.car.x = -shot.car.x;
    shot.ball.x = -shot.ball.x;
    shot.velocity.x = -shot.velocity.x;
    shot.yaw = 32768 - (shot.yaw % 65536);
    shot.roll = -(shot.roll % 65536);
    return shot;
}

void rollVariation(ShotSetup& setup, std::mt19937& rng)
{
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    // Leaning away from the middle: the same limits, but a shot is changed noticeably more often.
    for (float* value : {&setup.speedVariation, &setup.angleVariation, &setup.carOffsetVariation, &setup.carYawVariation,
                         &setup.shiftX, &setup.shiftY}) {
        const float roll = unit(rng);
        *value = std::copysign(std::pow(std::abs(roll), .6f), roll);
    }
}

std::vector<ShotSetup> shuffleShots(std::size_t count, std::mt19937& rng, std::span<const ShotSetup> previous,
                                    std::optional<std::size_t> last)
{
    std::vector<ShotSetup> next(count);
    std::bernoulli_distribution mirror(.5);
    std::uniform_real_distribution<float> vary(-.06f, .06f);
    for (std::size_t i = 0; i < count; ++i) {
        next[i] = {i, mirror(rng), vary(rng)};
        rollVariation(next[i], rng);
    }
    for (const auto& old : previous) {
        if (old.index < count) next[old.index].mirrored = !old.mirrored;
    }
    std::shuffle(next.begin(), next.end(), rng);
    if (next.size() > 1 && last == next.front().index) {
        std::uniform_int_distribution<std::size_t> other(1, next.size() - 1);
        std::swap(next.front(), next[other(rng)]);
    }
    return next;
}

PackShot applyShotVariation(ShotEnvelope bounds, const ShotSetup& setup, PackShot shot, int percent, float reach)
{
    const float strength = std::clamp(percent, 0, 100) / 100.f * std::max(reach, 0.f);
    for (float* limit : {&bounds.speedPct, &bounds.angleDeg, &bounds.carOffset, &bounds.carYawDeg,
                         &bounds.shiftX, &bounds.shiftY}) *limit *= strength;
    constexpr float radians = std::numbers::pi_v<float> / 180.f;
    if (bounds.speedPct > 0.f) {
        const float scale = 1.f + setup.speedVariation * bounds.speedPct / 100.f;
        shot.velocity = {shot.velocity.x * scale, shot.velocity.y * scale, shot.velocity.z * scale};
    }
    if (bounds.angleDeg > 0.f) {
        const float turn = setup.angleVariation * bounds.angleDeg * radians, c = std::cos(turn), s = std::sin(turn);
        shot.velocity = {shot.velocity.x * c - shot.velocity.y * s, shot.velocity.x * s + shot.velocity.y * c, shot.velocity.z};
    }
    if (bounds.carOffset > 0.f) {
        const float yaw = static_cast<float>(shot.yaw) * 2.f * std::numbers::pi_v<float> / 65536.f;
        shot.car.x -= std::sin(yaw) * setup.carOffsetVariation * bounds.carOffset;
        shot.car.y += std::cos(yaw) * setup.carOffsetVariation * bounds.carOffset;
        if (std::abs(shot.car.x) < 1000.f && shot.car.y < -4850.f) shot.car.y = -4850.f;
    }
    if (bounds.carYawDeg > 0.f)
        shot.yaw = (shot.yaw + static_cast<int>(std::lround(setup.carYawVariation * bounds.carYawDeg * (65536.f / 360.f)))) % 65536;
    float dx = setup.shiftX * bounds.shiftX, dy = setup.shiftY * bounds.shiftY;
    if (reach > 1.f) {
        // A wider shift must not carry the car or ball out through a wall. Starts already beyond the limit may only move inward.
        const auto keepInside = [](float shift, float a, float b, float limit) {
            const float capA = std::max(std::abs(a), limit), capB = std::max(std::abs(b), limit);
            return std::clamp(shift, std::max(-capA - a, -capB - b), std::min(capA - a, capB - b));
        };
        dx = keepInside(dx, shot.car.x, shot.ball.x, 3990.f);
        dy = keepInside(dy, shot.car.y, shot.ball.y, 4990.f);
        // Never shift a start back into the opposite goal mouth where the rear barrier blocks the view.
        if (std::abs(shot.car.x + dx) < 1000.f && shot.car.y + dy < -4850.f)
            dy = std::max(dy, -4850.f - shot.car.y);
        // Inside a goal the walls are much closer than the field's.
        for (const Position* start : {&shot.car, &shot.ball})
            if (std::abs(start->y) > 5000.f && std::abs(start->x) < 800.f)
                dx = std::clamp(dx, -800.f - start->x, 800.f - start->x);
    }
    shot.car.x += dx; shot.car.y += dy;
    shot.ball.x += dx; shot.ball.y += dy;
    if (std::abs(shot.car.x) < 1000.f && shot.car.y < -4850.f) shot.car.y = -4850.f;
    return shot;
}

ShotEnvelope shotEnvelope(Exercise exercise, int tier, std::size_t slot, const PackShot& shot)
{
    const int ex = static_cast<int>(exercise);
    if (ex < 0 || ex > 2 || tier < 0 || tier > 2) return {};
    const auto at = shotVariationStart[ex][tier] + slot;
    if (at >= shotVariationRows.size()) return {};
    const auto& row = shotVariationRows[at];
    return row.round == shot.sourceRound && shot.packCode == row.pack ? row.bounds : ShotEnvelope{};
}

PackShot applyScreenedVariation(Exercise exercise, int tier, const ShotSetup& setup, PackShot shot, int percent,
                                float reach)
{
    auto bounds = shotEnvelope(exercise, tier, setup.index, shot);
    if (!bounds.any()) return shot;
    bounds.speedPct *= ballSpeedShare;
    if (exercise == Exercise::doubleTaps) {
        for (float* limit : {&bounds.speedPct, &bounds.angleDeg, &bounds.carOffset, &bounds.carYawDeg,
                             &bounds.shiftX, &bounds.shiftY}) *limit *= doubleTapVarianceShare;
    }
    reach = std::min(reach, bounds.widest);
    if (exercise == Exercise::striker && longShot(shot)) reach = std::min(reach, strikerLongShotReach);
    ShotSetup rolled = setup;
    // Changes the player asked for on single shots. side -1 keeps a roll left of the authored feed, as seen from the car.
    // speed, angle and place scale the rolls of the ball's speed, its direction, and where car and ball start.
    struct Asked {
        std::string_view pack; int round; float reach; bool noSlower; bool noRight;
        float speed = 1.f, angle = 1.f, place = 1.f;
    };
    static constexpr std::array<Asked, 38> asked{{
        {"E3AA-5285-1407-26DE", 3, 4.f, true, false},
        {"22E5-79A9-C429-FCAD", 13, 1.f, false, false},
        {"FCDD-9CB0-B472-9D65", 17, 1.f, false, false},
        {"D74D-FB19-06F3-CC67", 1, 4.f, false, true},
        {"DCF6-05F8-03F9-E3AE", 5, 3.5f, false, false},
        {"E972-5851-A781-9331", 45, 1.5f, false, false},
        {"E972-5851-A781-9331", 39, 4.f, false, false, .25f},
        {"5D1D-5E1D-DCA1-F69D", 16, 1.25f, false, false},
        {"34AF-5323-A9EF-E80D", 22, 2.f, false, false},
        {"0A40-E21D-61C1-49C6", 3, 1.f, false, false, .5f, 1.f, .15f},
        {"0624-600D-000E-F2A7", 5, 4.f, false, false, .25f},
        {"CAFC-FB3E-3C0F-B8F1", 27, 4.f, false, false, .25f, .25f},
        {"BC76-BDF5-306B-247F", 22, 1.5f, false, false},
        {"6273-1A94-39BE-B1C4", 34, 4.f, false, false, .25f},
        {"1222-3834-B72B-D2BA", 34, 1.5f, false, false},
        {"1222-3834-B72B-D2BA", 40, 1.5f, false, false},
        {"BC76-BDF5-306B-247F", 35, 1.5f, false, false},
        {"2C44-12C9-F864-CF3B", 32, .7f, false, false},
        {"2C44-12C9-F864-CF3B", 45, 1.25f, false, false},
        {"6273-1A94-39BE-B1C4", 47, .7f, false, false},
        {"D5C5-B6BD-F7D4-45EA", 1, .7f, false, false},
        {"097C-9818-637B-7B55", 11, .7f, false, false},
        {"E3AA-5285-1407-26DE", 4, .4f, false, false},
        {"1839-0F86-CE07-EE1F", 16, .4f, false, false},
        {"22E5-79A9-C429-FCAD", 5, .7f, false, false},
        {"D74D-FB19-06F3-CC67", 9, .4f, false, false},
        {"2C44-12C9-F864-CF3B", 23, .4f, false, false},
        {"71B1-828E-5036-F338", 13, .7f, false, false},
        {"2C44-12C9-F864-CF3B", 46, .4f, false, false},
        {"0624-600D-000E-F2A7", 1, .4f, false, false},
        {"DEC7-4CAD-1452-30D3", 46, .4f, false, false},
        {"AA16-1CC4-3EDC-F8F9", 1, .4f, false, false},
        {"9369-DAD2-1EAB-9B25", 4, .4f, false, false},
        {"1711-49F1-66CB-FC65", 1, .4f, false, false},
        {"6CF3-4C0B-32B4-1AC7", 3, .7f, false, false},
        {"6CF3-4C0B-32B4-1AC7", 2, .7f, false, false},
        {"950B-490B-649A-FBDE", 47, .7f, false, false},
        {"D502-4970-8E17-7493", 4, .7f, false, false},
    }};
    for (const auto& one : asked) {
        if (shot.sourceRound != one.round || shot.packCode != one.pack) continue;
        reach = std::min(reach, one.reach);
        rolled.speedVariation *= one.speed;
        rolled.angleVariation *= one.angle;
        for (float* value : {&rolled.shiftX, &rolled.shiftY, &rolled.carOffsetVariation}) *value *= one.place;
        if (one.noSlower) rolled.speedVariation = std::abs(rolled.speedVariation);
        if (one.noRight) {
            rolled.angleVariation = -std::abs(rolled.angleVariation);
            rolled.carOffsetVariation = -std::abs(rolled.carOffsetVariation);
            // Right of a car facing down the field is +x there.
            const float yaw = static_cast<float>(shot.yaw) * 2.f * std::numbers::pi_v<float> / 65536.f;
            rolled.shiftX = std::copysign(std::abs(rolled.shiftX), std::sin(yaw));
        }
    }
    // A ball thrown up hard enough to reach the ceiling comes off it at another place for any change of speed.
    if (reachesCeiling(shot)) bounds.speedPct = 0.f;
    // Intermediate Double Taps #9 requires its authored ceiling bounce. Keep the feed
    // and ball start unchanged; any screened car placement variation remains limited.
    if (exercise == Exercise::doubleTaps && tier == 1 && setup.index == 8
        && shot.packCode == "3454-D3F9-62AC-3EC8" && shot.sourceRound == 8) {
        bounds.speedPct = bounds.angleDeg = bounds.shiftX = bounds.shiftY = 0.f;
        reach = std::min(reach, 1.f);
    }
    if (exercise == Exercise::aerialShots && tier > 0) {
        // Intermediate and Advanced Aerials play further out toward the edges of their screened
        // bounds. A square-root curve keeps every roll inside [-1, 1], where the
        // screening already covered all 64 corners, and moves the typical roll out.
        const auto stretch = [](float v) { return std::copysign(std::sqrt(std::abs(v)), v); };
        ShotSetup bolder = rolled;
        for (float* value : {&bolder.speedVariation, &bolder.angleVariation, &bolder.carOffsetVariation,
                             &bolder.carYawVariation, &bolder.shiftX, &bolder.shiftY}) *value = stretch(*value);
        return applyShotVariation(bounds, bolder, std::move(shot), percent, reach);
    }
    return applyShotVariation(bounds, rolled, std::move(shot), percent, reach);
}

Rectangle mirrorOpening(Rectangle hole)
{
    return {-hole.right, -hole.left, hole.bottom, hole.top};
}

Rectangle opening(float width, float height, float horizontal, float lift)
{
    width = std::clamp(width, 250.0f, 2.0f * goalHalfWidth);
    height = std::clamp(height, 250.0f, goalHeight);
    const float inset = goalHalfWidth - width / 2.0f;
    const float center = std::clamp(horizontal, -inset, inset);
    const float bottom = std::clamp(lift, 0.0f, goalHeight - height);
    return {center - width / 2.0f, center + width / 2.0f, bottom, bottom + height};
}

std::array<Rectangle, 4> blockedPanels(Rectangle hole)
{
    return {{
        {-goalHalfWidth, hole.left, 0, goalHeight},
        {hole.right, goalHalfWidth, 0, goalHeight},
        {hole.left, hole.right, 0, hole.bottom},
        {hole.left, hole.right, hole.top, goalHeight},
    }};
}

Rectangle targetOpening(Difficulty difficulty, std::size_t shot, bool groundAccess, int tier, float variation)
{
    if (difficulty == Difficulty::fullGoal) {
        return opening(2 * goalHalfWidth, goalHeight, 0, 0);
    }
    if (tier == 1 && difficulty == Difficulty::medium && shot % 8 == 3) {
        const float side = (shot / 8) % 2 == 0 ? -goalHalfWidth : goalHalfWidth;
        return opening(2 * goalHalfWidth / 3, goalHeight, side, 0);
    }
    // Center, inside post, and upper corner. Four out of five patterns are off-center.
    constexpr std::array horizontal{-1, 1, -1, 1, 0, 1, -1, 1, -1, 0};
    constexpr std::array upper{false, false, true, true, false, false, false, true, true, false};
    const auto slot = shot % horizontal.size();
    const auto level = static_cast<std::size_t>(difficulty);
    constexpr std::array widths{1260.0f, 850.0f, 575.0f};
    constexpr std::array lowHeights{570.0f, 495.0f, 395.0f};
    constexpr std::array highHeights{520.0f, 455.0f, 365.0f};
    const float scale = 1.f + std::clamp(variation, -.06f, .06f);
    const float width = widths[level] * scale * (tier == 1 ? 1.08f : 1.f);
    const float height = (upper[slot] ? highHeights[level] : lowHeights[level]) * scale * (tier == 1 ? 1.05f : 1.f);
    return opening(width, height, horizontal[slot] * goalHalfWidth,
                   upper[slot] && !groundAccess ? goalHeight - height : 0);
}

int realisticStartBoost(Exercise exercise, const PackShot& shot, int tier,
                        std::optional<std::size_t> slot)
{
    // These were playtested with the boost their pack gives.
    if (shot.promoted && shot.realisticBoost >= 0) return std::clamp(shot.realisticBoost, 15, 100);
    int baseline = -1;
    if (slot) {
        if (const auto screening = findShotScreening(exercise, tier, *slot)) {
            baseline = std::clamp(screening->realisticBoost, 15, 100);
        }
    }
    if (baseline < 0 && shot.realisticBoost >= 0) {
        baseline = std::clamp(shot.realisticBoost, 15, 100);
    }

    constexpr std::array<std::pair<float, float>, 6> fullPads{{
        {-3072.f, -4096.f}, {3072.f, -4096.f},
        {-3072.f, 4096.f},  {3072.f, 4096.f},
        {-3584.f, 0.f},     {3584.f, 0.f},
    }};
    float minPadDist = 1e6f;
    for (const auto& [px, py] : fullPads) {
        minPadDist = std::min(minPadDist, std::hypot(shot.car.x - px, shot.car.y - py));
    }
    const float goalDist = std::hypot(shot.car.x, blockerY - shot.car.y);
    const float ballHeight = std::max(0.f, shot.ball.z - standardRadius);
    const auto round5 = [](float v) { return static_cast<int>(std::lround(v / 5.f) * 5); };

    if (exercise == Exercise::aerialShots) {
        // Spawn most Aerial Shots with 100 boost; only reduce when next to a big pad or closer to goal than midfield.
        if (minPadDist <= 550.f) return 60;
        if (shot.car.y > 0.f) {
            const float raw = 95.f - std::clamp(shot.car.y / 3500.f, 0.f, 1.f) * 25.f;
            return std::clamp(round5(raw), 70, 95);
        }
        return 100;
    }

    if (minPadDist <= 550.f && (exercise != Exercise::striker || goalDist >= 6800.f)) {
        return 100;
    }

    int distanceBoost = 35;
    if (exercise == Exercise::doubleTaps) {
        const float raw = 35.f + std::clamp((goalDist - 2600.f) / 6800.f, 0.f, 1.f) * 55.f + tier * 5.f;
        distanceBoost = std::clamp(round5(raw), 35, 100);
    } else {
        const float raw = 20.f + std::clamp((goalDist - 2000.f) / 7400.f, 0.f, 1.f) * 60.f
            + std::clamp(ballHeight / 1000.f, 0.f, 1.f) * 5.f;
        distanceBoost = std::clamp(round5(raw), 20, 95);
    }

    return std::clamp(std::max(baseline, distanceBoost), 15, 100);
}

Rectangle movingTargetOpening(Difficulty difficulty, std::size_t shot, bool groundAccess, int tier,
                              float variation, float timeSeconds)
{
    const auto base = targetOpening(difficulty, shot, groundAccess, tier, variation);
    if (difficulty == Difficulty::fullGoal) return base;
    const float width = base.right - base.left;
    const float height = base.top - base.bottom;
    const float inset = std::max(0.f, goalHalfWidth - width * .5f);
    if (inset <= 1.f) return base;
    const int level = std::clamp(static_cast<int>(difficulty), 0, 2);
    constexpr std::array speeds{.55f, .8f, 1.f}; // The player: slower.
    const float baseCenter = (base.left + base.right) * .5f;
    const float phase = std::acos(std::clamp(baseCenter / inset, -1.f, 1.f));
    const float center = inset * std::cos(speeds[level] * timeSeconds + phase);
    return opening(width, height, center, base.bottom);
}

namespace {
constexpr std::array keeperWidths{230.f, 405.f, 630.f};
constexpr std::array keeperHeights{140.f, 300.f, 405.f};
constexpr std::array backboardWidths{460.f, 700.f, 960.f};
constexpr std::array backboardHeights{340.f, 450.f, 540.f};
constexpr float keeperJumpSeconds = .90f;
constexpr float backboardPanelEndX = goalHalfWidth * .38f;

float backboardPanelHalfWidth(int level)
{
    return level == 0 ? 180.f : backboardWidths[level] * .25f;
}

float backboardPanelStartX(int level)
{
    return goalHalfWidth + backboardPanelHalfWidth(level) + 80.f;
}
}

float advanceBackboardPanel(Difficulty difficulty, float travelSeconds, float delta,
                            float initialWallDistance, float wallDistance)
{
    const int level = std::clamp(static_cast<int>(difficulty), 0, 2);
    const float progress = initialWallDistance > 1.f
        ? std::clamp(1.f - wallDistance / initialWallDistance, 0.f, 1.f) : 1.f;
    const float path = goalHeight + backboardPanelStartX(level) - backboardPanelEndX;
    const float target = path * progress / backboardPanelTravelSpeed;
    return travelSeconds + std::clamp(target - travelSeconds, 0.f, delta);
}

Rectangle backboardPanelBounds(Difficulty difficulty, int startSide, float travelSeconds)
{
    if (difficulty == Difficulty::fullGoal) return {};
    const int level = std::clamp(static_cast<int>(difficulty), 0, 2);
    const float halfWidth = backboardPanelHalfWidth(level);
    const float height = level == 0 ? 240.f : backboardHeights[level] * .5f;
    const float side = startSide < 0 ? -1.f : 1.f;
    const float startCenter = backboardPanelStartX(level);
    const float endCenter = backboardPanelEndX;
    const float riseDistance = goalHeight;
    const float slideDistance = startCenter - endCenter;
    // Travel the vertical and lateral legs at a constant normal-car speed.
    // Easing the vertical leg made the panel appear to jump toward the board.
    const float travelDistance = std::max(0.f, travelSeconds) * backboardPanelTravelSpeed;
    const float rise = std::min(travelDistance, riseDistance);
    const float slide = std::clamp((travelDistance - riseDistance) / std::max(slideDistance, 1.f), 0.f, 1.f);
    const float center = side * std::lerp(startCenter, endCenter, slide);
    const float bottom = 135.f + rise;
    return {center - halfWidth, center + halfWidth, bottom, bottom + height};
}

Polygon backboardPanelOutline(Rectangle bounds)
{
    const float centerX = (bounds.left + bounds.right) * .5f;
    const float centerZ = (bounds.bottom + bounds.top) * .5f;
    const float radiusX = (bounds.right - bounds.left) * .5f;
    const float radiusZ = (bounds.top - bounds.bottom) * .5f;
    constexpr int segments = 32;
    Polygon outline;
    outline.reserve(segments);
    for (int i = 0; i < segments; ++i) {
        const float angle = i * (2.f * std::numbers::pi_v<float> / segments);
        outline.push_back({centerX + radiusX * std::cos(angle), centerZ + radiusZ * std::sin(angle)});
    }
    return outline;
}

KeeperMotion startKeeper(Difficulty difficulty, std::mt19937& rng)
{
    if (difficulty == Difficulty::fullGoal) return {};
    const auto level = static_cast<int>(difficulty);
    const float travel = goalHalfWidth - keeperWidths[level] * .5f - 60.f;
    std::uniform_real_distribution<float> side(-.85f, .85f), pace(.85f, 1.15f), recovery(.10f, .35f);
    return {side(rng) * travel, 0.f, pace(rng), 0.f, 0.f, recovery(rng)};
}

void advanceKeeper(KeeperMotion& motion, Difficulty difficulty, Position localBall, float delta)
{
    if (difficulty == Difficulty::fullGoal || delta <= 0.f) return;
    const auto level = static_cast<int>(difficulty);
    const float travel = goalHalfWidth - keeperWidths[level] * .5f - 60.f;
    constexpr std::array speeds{170.f, 290.f, 450.f}; // The player: slower.
    constexpr std::array reactions{.85f, 1.1f, 1.8f};
    constexpr std::array jumpHeights{220.f, 260.f, 315.f};
    // A far ball is nobody to mark yet: hold the middle, then commit as it comes into this goal's end.
    const float noticed = keeperNoticesBallY[level];
    const float near = std::clamp((localBall.y - noticed) / (keeperTracksBallY[level] - noticed), 0.f, 1.f);
    const float targetX = near * std::clamp(localBall.x * .72f, -travel, travel);
    const float response = -std::expm1(-reactions[level] * motion.pace * delta);
    const float stepX = speeds[level] * motion.pace * delta;
    motion.centerX += std::clamp((targetX - motion.centerX) * response, -stepX, stepX);
    if (motion.jumpRemaining <= 0.f) {
        motion.recovery = std::max(0.f, motion.recovery - delta);
        const bool reachableHighBall = localBall.y > 3550.f && std::abs(localBall.x - motion.centerX) < 1050.f
            && localBall.z > keeperHeights[level] + 65.f;
        if (motion.recovery > 0.f || !reachableHighBall) return;
        motion.jumpRemaining = keeperJumpSeconds;
        motion.jumpHeight = std::min(jumpHeights[level], goalHeight - keeperHeights[level]);
    }
    motion.jumpRemaining = std::max(0.f, motion.jumpRemaining - delta);
    const float phase = motion.jumpRemaining / keeperJumpSeconds;
    motion.bottom = motion.jumpHeight * 4.f * phase * (1.f - phase);
    if (motion.jumpRemaining == 0.f) motion.recovery = .65f;
}

Polygon keeperBlockerPolygon(Difficulty difficulty, float timeSeconds, float fieldSign)
{
    if (difficulty == Difficulty::fullGoal) return {};
    const auto level = static_cast<int>(difficulty);
    constexpr std::array speeds{.7f, .95f, 1.15f};
    const float phase = speeds[level] * timeSeconds;
    const float jumpPhase = std::clamp(std::fmod(timeSeconds, 2.5f) / keeperJumpSeconds, 0.f, 1.f);
    const float travel = goalHalfWidth - keeperWidths[level] * .5f - 60.f;
    return keeperBlockerPolygon(difficulty, KeeperMotion{
        travel * std::sin(phase) * (fieldSign < 0 ? -1.f : 1.f),
        std::min(220.f, goalHeight - keeperHeights[level]) * 4.f * jumpPhase * (1.f - jumpPhase)});
}

Polygon keeperBlockerPolygon(Difficulty difficulty, const KeeperMotion& motion)
{
    Polygon polygon;
    updateKeeperBlockerPolygon(polygon, difficulty, motion);
    return polygon;
}

void updateKeeperBlockerPolygon(Polygon& polygon, Difficulty difficulty, const KeeperMotion& motion)
{
    if (difficulty == Difficulty::fullGoal) {
        polygon.clear();
        return;
    }
    const int level = std::clamp(static_cast<int>(difficulty), 0, 2);
    const float width = keeperWidths[level];
    const float height = keeperHeights[level];
    const float halfW = width * .5f;
    const float travel = std::max(0.f, goalHalfWidth - halfW - 60.f);
    const float center = std::clamp(motion.centerX, -travel, travel);
    const float bottom = std::clamp(motion.bottom, 0.f, goalHeight - height);
    const float rx = halfW;
    const float shoulderZ = std::min(height * .45f, 165.f);
    const float domeZ = height - shoulderZ;
    constexpr int arcSteps = 16;
    static const auto unitArc = [] {
        std::array<ScreenPoint, 2 * arcSteps> points{};
        for (int i = 0; i < 2 * arcSteps; ++i) {
            const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / arcSteps;
            points[i] = {std::cos(angle), std::sin(angle)};
        }
        return points;
    }();
    polygon.resize(unitArc.size());
    // Join the two arcs at the shoulders. The lower arc reaches the same floor
    // height at its center even when the keeper is tracking an elevated ball.
    for (int i = 0; i < 2 * arcSteps; ++i) {
        const float radiusZ = i < arcSteps ? domeZ : shoulderZ;
        polygon[i] = {center + rx * unitArc[i].x, bottom + shoulderZ + radiusZ * unitArc[i].y};
    }
}

bool needsGroundOpening(const PackShot& shot, int tier, float fieldSign)
{
    // A flat feed (including a stationary ball) needs a low target.
    const bool flat = shot.ball.z <= standardRadius + 16 && std::abs(shot.velocity.z) <= 140;
    const bool silverRoll = shot.packCode == "0D9C-60FB-5E12-1D4D" && shot.sourceRound == 1;
    if (flat || silverRoll) return true;
    return tier == 0 && (shot.ball.y * fieldSign <= 0 || shot.car.y * fieldSign <= 0);
}

float apertureCornerRadius(Rectangle hole, bool top, bool right)
{
    const bool touchesPost = right ? hole.right >= goalHalfWidth : hole.left <= -goalHalfWidth;
    if (touchesPost && top && hole.top >= goalHeight) return goalTopRadius;
    if (touchesPost && !top && hole.bottom <= 0) return goalBottomRadius;
    return openingRadius;
}

Polygon roundedOutline(Rectangle box, bool goal)
{
    Polygon outline;
    for (int corner = 0; corner < 4; ++corner) {
        const bool right = corner == 0 || corner == 3;
        const bool top = corner < 2;
        const float r = goal ? (top ? goalTopRadius : goalBottomRadius)
                             : apertureCornerRadius(box, top, right);
        const float x = right ? box.right - r : box.left + r;
        const float z = top ? box.top - r : box.bottom + r;
        for (int segment = 0; segment <= 8; ++segment) {
            const float angle = (corner + segment / 8.f) * std::numbers::pi_v<float> / 2;
            outline.push_back({x + r * std::cos(angle), z + r * std::sin(angle)});
        }
    }
    return outline;
}

std::vector<Line> goalBarrierBorder(Rectangle hole)
{
    static const auto goal = roundedOutline(goalMouth, true);
    Polygon opening;
    if (hole.left < hole.right && hole.bottom < hole.top) {
        // Clip before projecting and overlap shared edges slightly so a
        // coincident post or floor edge cannot leave a visible stroke.
        constexpr float overlap = .25f;
        opening = roundedOutline({hole.left - overlap, hole.right + overlap,
                                  hole.bottom - overlap, hole.top + overlap}, false);
    }
    const ScreenOcclusion aperture{std::move(opening)};
    std::vector<Line> border;
    auto previous = goal.back();
    for (const auto point : goal) {
        const auto visible = aperture.visibleParts(Line{previous, point});
        border.insert(border.end(), visible.begin(), visible.end());
        previous = point;
    }
    return border;
}

const std::vector<Line>& goalHexEdges()
{
    static const auto edges = [] {
        std::vector<Line> result;
        const ScreenOcclusion mouth{roundedOutline(goalMouth, true)};
        constexpr float radius = 59;
        constexpr float spacing = 1.7320508f * radius;
        for (int row = 0; row <= 8; ++row) {
            for (int column = -10; column <= 10; ++column) {
                const float x = (column + (row % 2) * .5f) * spacing;
                const float z = row * radius * 1.5f;
                const auto vertex = [=](int side) {
                    const float angle = (side + .5f) * std::numbers::pi_v<float> / 3;
                    return ScreenPoint{x + radius * std::cos(angle), z + radius * std::sin(angle)};
                };
                for (int side = 0; side < 3; ++side) {
                    const auto a = vertex(side);
                    const auto b = vertex(side + 1);
                    if (const auto span = mouth.coveredInterval({a, b})) {
                        const auto point = [&](float t) {
                            return ScreenPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
                        };
                        result.push_back({point(span->first), point(span->second)});
                    }
                }
            }
        }
        return result;
    }();
    return edges;
}

bool atFreePlayKickoff(Position ball, Position velocity, float radius)
{
    return std::hypot(ball.x, ball.y) < 60 && std::abs(ball.z - radius) < 50
        && std::hypot(velocity.x, velocity.y, velocity.z) < 135;
}

bool resetToKickoff(Position previous, Position ball, Position velocity, float radius)
{
    if (std::hypot(previous.x - ball.x, previous.y - ball.y) <= 520) return false;
    const bool kickoffBounce = std::hypot(ball.x, ball.y) < 60 && ball.z > radius + 24 && ball.z < radius + 200
        && std::hypot(velocity.x, velocity.y) < 135 && velocity.z > 135;
    return atFreePlayKickoff(ball, velocity, radius) || kickoffBounce;
}

bool replayBallCrossedGoal(Position ball, float radius, float plane)
{
    return ball.y >= plane + radius && std::abs(ball.x) <= goalHalfWidth - radius
        && ball.z >= radius && ball.z <= goalHeight - radius;
}

void Playlist::start(std::size_t count)
{
    *this = Playlist{};
    completed_.resize(count);
    presented_.resize(count);
    if (count != 0) {
        phase_ = Phase::shooting;
        presented_.front() = true;
    }
}

std::size_t Playlist::scored() const
{
    return std::count(completed_.begin(), completed_.end(), true);
}

void Playlist::stop()
{
    *this = Playlist{};
}

std::size_t Playlist::adjacentShot(ShotDirection direction) const
{
    if (count() == 0) {
        return 0;
    }
    const auto offset = direction == ShotDirection::next ? 1 : count() - 1;
    return (shot_ + offset) % count();
}

std::optional<std::size_t> Playlist::nextUnfinishedShot() const
{
    for (std::size_t offset = 1; offset <= count(); ++offset) {
        const auto candidate = (shot_ + offset) % count();
        if (!completed_[candidate]) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> Playlist::nextUnseenShot() const
{
    for (std::size_t offset = 1; offset < count(); ++offset) {
        const auto candidate = (shot_ + offset) % count();
        if (!presented_[candidate]) return candidate;
    }
    return std::nullopt;
}

void Playlist::select(std::size_t index)
{
    if (phase_ == Phase::shooting && index < count()) {
        shot_ = index;
        presented_[shot_] = true;
    }
}

bool Playlist::score(bool expectReplay)
{
    return beginGoalSequence(expectReplay, true);
}

bool Playlist::beginGoalSequence(bool expectReplay, bool creditShot)
{
    if (phase_ != Phase::shooting) {
        return false;
    }
    if (creditShot) completed_[shot_] = true;
    phase_ = Phase::afterGoal;
    expectReplay_ = expectReplay;
    replayRunning_ = false;
    replayFinished_ = false;
    roundStarted_ = false;
    sawInactiveRound_ = false;
    sawReplayActor_ = false;
    kickoffTime_ = 0;
    return true;
}

void Playlist::replayStarted()
{
    if (phase_ == Phase::afterGoal) {
        replayRunning_ = true;
    }
}

void Playlist::replayFinished()
{
    if (phase_ == Phase::afterGoal) {
        replayRunning_ = false;
        replayFinished_ = true;
    }
}

void Playlist::roundStarted()
{
    if (phase_ == Phase::afterGoal) {
        replayRunning_ = false;
        roundStarted_ = true;
    }
}

bool Playlist::readyAfterGoal(ReplayFrame frame)
{
    if (phase_ != Phase::afterGoal) {
        return false;
    }
    sawInactiveRound_ |= !frame.roundActive;
    sawReplayActor_ |= frame.replayActor;
    if (!frame.playable || frame.replayActor) {
        kickoffTime_ = 0;
        return false;
    }
    if (roundStarted_ || (frame.roundActive && (replayFinished_ || frame.kickoffReset))) {
        return true;
    }

    // A native kickoff is also evidence of a new round on Free Play builds
    // that skip the replay or don't dispatch the round callbacks.
    if (!frame.kickoff) {
        kickoffTime_ = 0;
        return false;
    }
    kickoffTime_ += frame.elapsed;
    if (replayFinished_) {
        return true;
    }
    if (replayRunning_) {
        return frame.roundActive && (sawReplayActor_ || sawInactiveRound_ || kickoffTime_ >= 0.25f);
    }
    return !expectReplay_
        || (frame.roundActive && (sawInactiveRound_ || sawReplayActor_))
        || kickoffTime_ >= 0.25f;
}

void Playlist::advance(std::optional<std::size_t> selected)
{
    if (phase_ != Phase::afterGoal) {
        return;
    }
    if (const auto next = selected && *selected < count() ? selected : nextUnfinishedShot()) {
        shot_ = *next;
        presented_[shot_] = true;
        phase_ = Phase::shooting;
    } else {
        phase_ = Phase::complete;
    }
}

namespace {

bool clipAxis(float origin, float delta, float low, float high, float& first, float& last)
{
    if (std::abs(delta) < 0.0001f) {
        return origin >= low && origin <= high;
    }
    const float start = (low - origin) / delta;
    const float end = (high - origin) / delta;
    first = std::max(first, std::min(start, end));
    last = std::min(last, std::max(start, end));
    return first <= last;
}

float squaredDistanceToPanel(ScreenPoint point, const Polygon& panel)
{
    bool inside = true;
    float closest = INFINITY;
    for (std::size_t i = 0; i < panel.size(); ++i) {
        const auto a = panel[i], b = panel[(i + 1) % panel.size()];
        const float dx = b.x - a.x, dz = b.y - a.y;
        const float px = point.x - a.x, pz = point.y - a.y;
        const float edge = dx * dx + dz * dz;
        if (edge < .001f) continue;
        inside &= dx * pz - dz * px >= 0;
        const float t = std::clamp((px * dx + pz * dz) / edge, 0.f, 1.f);
        const float ex = px - t * dx, ez = pz - t * dz;
        closest = std::min(closest, ex * ex + ez * ez);
    }
    return inside ? 0 : closest;
}

struct PanelSweep {
    Position delta;
    float entry = 0, exit = 1;
};

std::optional<PanelSweep> clipPanelSweep(Position previous, Position current, Position velocity,
                                        float radius, float plane, Rectangle bounds = goalMouth)
{
    PanelSweep sweep{{current.x - previous.x, current.y - previous.y, current.z - previous.z}};
    const auto delta = sweep.delta;
    if (velocity.y <= 0 || delta.y <= 0 || current.y < plane - radius || previous.y > plane) {
        return std::nullopt;
    }

    // The one-way barrier only reflects an incoming ball from the field side.
    // A ball that already cleared the edge at the plane can still overlap its
    // back face on the way down, where a field-side rebound would pull it back.
    if (!clipAxis(previous.y, delta.y, plane - radius, plane, sweep.entry, sweep.exit)
        || !clipAxis(previous.x, delta.x, bounds.left - radius, bounds.right + radius, sweep.entry, sweep.exit)
        || !clipAxis(previous.z, delta.z, bounds.bottom - radius, bounds.top + radius, sweep.entry, sweep.exit)) {
        return std::nullopt;
    }
    return sweep;
}

std::optional<Rebound> sweptPanelsRebound(Position previous, Position velocity, float radius,
                                         std::span<const Polygon> panels, float plane, PanelSweep sweep)
{
    const auto [delta, entry, exit] = sweep;
    // A sphere contacts a flat panel when its squared distance to that
    // polygon reaches radius squared. Distance to a convex polygon is convex
    // along a straight sweep, so even a brief corner graze can be found.
    std::optional<float> collision;
    for (const auto& panel : panels) {
        float area = 0;
        for (std::size_t i = 0; i < panel.size(); ++i) {
            const auto a = panel[i], b = panel[(i + 1) % panel.size()];
            area += a.x * b.y - a.y * b.x;
        }
        if (area < .25f) continue; // Coincident edges are not a panel.
        const auto distance = [&](float t) {
            const float depth = previous.y + delta.y * t - plane;
            return depth * depth + squaredDistanceToPanel({previous.x + delta.x * t, previous.z + delta.z * t}, panel);
        };
        float low = entry, high = collision.value_or(exit);
        for (int i = 0; i < 18; ++i) {
            const float left = low + (high - low) / 3;
            const float right = high - (high - low) / 3;
            if (distance(left) <= distance(right)) high = right;
            else low = left;
        }
        const float radiusSquared = radius * radius;
        float hit = (low + high) / 2;
        if (distance(entry) <= radiusSquared) {
            collision = entry;
            break;
        }
        if (distance(hit) > radiusSquared) {
            hit = collision.value_or(exit);
            if (distance(hit) > radiusSquared) continue;
        }
        low = entry;
        for (int i = 0; i < 16; ++i) {
            const float mid = (low + hit) / 2;
            if (distance(mid) <= radiusSquared) hit = mid;
            else low = mid;
        }
        collision = hit;
    }
    if (!collision) return std::nullopt;
    const Position impact{previous.x + delta.x * *collision, plane - radius - 3.f,
                          previous.z + delta.z * *collision};
    velocity.y *= -0.78f;
    return Rebound{impact, velocity};
}

} // namespace

std::optional<Rebound> blockerRebound(Position previous, Position current,
                                       Position velocity, float radius, Rectangle hole, float plane)
{
    if (hole.left <= goalMouth.left && hole.right >= goalMouth.right && hole.bottom <= 0 && hole.top >= goalHeight) {
        return std::nullopt;
    }
    const auto sweep = clipPanelSweep(previous, current, velocity, radius, plane);
    if (!sweep) return std::nullopt;
    static const auto goal = roundedOutline(goalMouth, true);
    if (hole.left < hole.right && hole.bottom < hole.top) {
        const auto panels = ScreenOcclusion{roundedOutline(hole, false)}.visibleParts(goal);
        return sweptPanelsRebound(previous, velocity, radius, panels, plane, *sweep);
    }
    return sweptPanelsRebound(previous, velocity, radius, std::span{&goal, 1}, plane, *sweep);
}

std::optional<Rebound> keeperRebound(Position previous, Position current,
                                     Position velocity, float radius, const Polygon& blocker, float plane)
{
    const auto sweep = clipPanelSweep(previous, current, velocity, radius, plane);
    if (!sweep || blocker.size() < 3) return std::nullopt;
    return sweptPanelsRebound(previous, velocity, radius, std::span{&blocker, 1}, plane, *sweep);
}

std::optional<Rebound> backboardPanelRebound(Position previous, Position current, Position velocity,
                                            float radius, Rectangle panel, float plane)
{
    const auto sweep = clipPanelSweep(previous, current, velocity, radius, plane, panel);
    if (!sweep) return std::nullopt;
    const auto outline = backboardPanelOutline(panel);
    return sweptPanelsRebound(previous, velocity, radius, std::span{&outline, 1}, plane, *sweep);
}

std::string formatShotFlagJson(const ShotFlagEntry& entry)
{
    const auto escape = [](std::string_view text) {
        std::string out;
        out.reserve(text.size() + 8);
        for (const char ch : text) {
            if (ch == '"' || ch == '\\') { out += '\\'; out += ch; }
            else if (ch == '\n') out += "\\n";
            else if (ch == '\r') out += "\\r";
            else if (ch == '\t') out += "\\t";
            else if (static_cast<unsigned char>(ch) >= 0x20) out += ch;
        }
        return out;
    };
    std::string out = "{";
    out += "\"timestamp\":\"" + escape(entry.timestamp) + "\"";
    out += ",\"mode\":\"" + escape(entry.mode) + "\"";
    out += ",\"tier\":\"" + escape(entry.tier) + "\"";
    out += ",\"shotNumber\":" + std::to_string(entry.shotNumber);
    out += ",\"packCode\":\"" + escape(entry.packCode) + "\"";
    out += ",\"sourceRound\":" + std::to_string(entry.sourceRound);
    out += ",\"mirrored\":" + std::string(entry.mirrored ? "true" : "false");
    out += ",\"barrier\":\"" + escape(entry.barrier) + "\"";
    out += ",\"boostMode\":\"" + escape(entry.boostMode) + "\"";
    out += ",\"tags\":[";
    for (std::size_t i = 0; i < entry.tags.size(); ++i) {
        if (i > 0) out += ',';
        out += "\"" + escape(entry.tags[i]) + "\"";
    }
    out += "]";
    out += ",\"description\":\"" + escape(entry.description) + "\"";
    out += "}";
    return out;
}

std::optional<ShotFlagEntry> parseShotFlagJson(std::string_view line)
{
    // Flags are JSON Lines written by formatShotFlagJson. Keep unreadable or newer rows
    // in the source file, but only offer editing for records this version understands.
    std::istringstream input{std::string(line)};
    const auto take = [&](char expected) {
        return (input >> std::ws) && input.get() == expected;
    };
    const auto string = [&](std::string& value) {
        if (!take('"')) return false;
        for (char ch; input.get(ch);) {
            if (ch == '"') return true;
            if (ch == '\\') {
                if (!input.get(ch)) return false;
                switch (ch) {
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                case '"': case '\\': break;
                default: return false;
                }
            }
            value += ch;
        }
        return false;
    };
    const auto key = [&](std::string_view wanted) {
        std::string name;
        return string(name) && name == wanted && take(':');
    };
    const auto field = [&](std::string_view name, std::string& value) { return key(name) && string(value); };
    ShotFlagEntry entry{};
    if (!take('{') || !field("timestamp", entry.timestamp)
        || !take(',') || !field("mode", entry.mode)
        || !take(',') || !field("tier", entry.tier)
        || !take(',') || !key("shotNumber") || !(input >> entry.shotNumber)
        || !take(',') || !field("packCode", entry.packCode)
        || !take(',') || !key("sourceRound") || !(input >> entry.sourceRound)
        || !take(',') || !key("mirrored") || !(input >> std::boolalpha >> entry.mirrored)
        || !take(',') || !field("barrier", entry.barrier)
        || !take(',') || !field("boostMode", entry.boostMode)
        || !take(',') || !key("tags") || !take('[')) return std::nullopt;
    input >> std::ws;
    if (input.peek() != ']') {
        do {
            if (!string(entry.tags.emplace_back())) return std::nullopt;
            input >> std::ws;
        } while (input.peek() == ',' && input.get());
    }
    if (!take(']') || !take(',') || !field("description", entry.description) || !take('}')) return std::nullopt;
    return (input >> std::ws).eof() ? std::optional{std::move(entry)} : std::nullopt;
}

int streakMilestoneTier(int streak)
{
    int tier = 0;
    for (const int threshold : streakMilestones) {
        if (streak >= threshold) ++tier;
    }
    return tier;
}

bool isStreakMilestone(int streak)
{
    if (streak < 3) return false;
    for (const int threshold : streakMilestones) {
        if (streak == threshold) return true;
    }
    return streak > 15 && streak % 5 == 0;
}

std::uint32_t dailyChallengeSeed(int yyyymmdd, int rankBracket)
{
    std::uint64_t z = (static_cast<std::uint64_t>(std::max(0, yyyymmdd)) << 8)
        ^ static_cast<std::uint64_t>(std::clamp(rankBracket, 0, 7) + 1) * 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= (z >> 31);
    return static_cast<std::uint32_t>(z ? z : 1u);
}

int rankTierToBracket(int skillRankTier)
{
    if (skillRankTier >= 19) return 2; // GC - SSL
    if (skillRankTier >= 13) return 1; // Diamond - Champion
    return 0;                          // Bronze - Platinum (or unranked fallback)
}

const char* rankTierLabel(int skillRankTier)
{
    if (skillRankTier <= 0) return "Unranked";
    if (skillRankTier <= 3) return "Bronze";
    if (skillRankTier <= 6) return "Silver";
    if (skillRankTier <= 9) return "Gold";
    if (skillRankTier <= 12) return "Platinum";
    if (skillRankTier <= 15) return "Diamond";
    if (skillRankTier <= 18) return "Champion";
    if (skillRankTier <= 21) return "Grand Champion";
    return "Supersonic Legend";
}

int rankTierIconIndex(int skillRankTier)
{
    // Matches AscendTraining::rankFiles order:
    // 0: Bronze3, 1: Platinum3, 2: Diamond3, 3: Champion3, 4: Grandchampion3, 5: Gold3, 6: SupersonicLegend
    if (skillRankTier >= 22) return 6;
    if (skillRankTier >= 19) return 4;
    if (skillRankTier >= 16) return 3;
    if (skillRankTier >= 13) return 2;
    if (skillRankTier >= 10) return 1;
    if (skillRankTier >= 7) return 5;
    return 0;
}

std::string rankTierFile(int skillRankTier)
{
    constexpr std::array names{"Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grandchampion"};
    if (skillRankTier >= 22) return "SupersonicLegend.png";
    const int at = std::max(0, skillRankTier - 1);
    return names[static_cast<std::size_t>(at / 3)] + std::to_string(at % 3 + 1) + ".png";
}

int utcDateKey(std::time_t utcNow)
{
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &utcNow);
#else
    gmtime_r(&utcNow, &utc);
#endif
    return (utc.tm_year + 1900) * 10000 + (utc.tm_mon + 1) * 100 + utc.tm_mday;
}

int previousUtcDateKey(int yyyymmdd)
{
    int year = yyyymmdd / 10000;
    int month = (yyyymmdd / 100) % 100;
    int day = yyyymmdd % 100;
    if (day > 1) return year * 10000 + month * 100 + (day - 1);
    if (month > 1) --month;
    else {
        --year;
        month = 12;
    }
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    constexpr std::array<int, 12> days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    day = month == 2 && leap ? 29 : days[month - 1];
    return year * 10000 + month * 100 + day;
}

QuatSample slerpQuatShortest(QuatSample a, QuatSample b, float t)
{
    t = std::clamp(t, 0.f, 1.f);
    float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (dot < 0.f) {
        b = {-b.w, -b.x, -b.y, -b.z};
        dot = -dot;
    }
    QuatSample q;
    if (dot > 0.9995f) {
        const float u = 1.f - t;
        q = {a.w * u + b.w * t, a.x * u + b.x * t, a.y * u + b.y * t, a.z * u + b.z * t};
    } else {
        const float theta = std::acos(std::clamp(dot, -1.f, 1.f));
        const float sinTheta = std::sin(theta);
        const float wa = std::sin((1.f - t) * theta) / sinTheta;
        const float wb = std::sin(t * theta) / sinTheta;
        q = {a.w * wa + b.w * wb, a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb};
    }
    const float mag = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (mag > 1e-6f) {
        q.w /= mag; q.x /= mag; q.y /= mag; q.z /= mag;
    } else {
        q = {1, 0, 0, 0};
    }
    return q;
}

QuatSample mirrorQuatX(QuatSample q)
{
    // Exact mirror across X=0 (yaw' = pi - yaw, pitch' = pitch, roll' = -roll).
    return {q.z, -q.y, -q.x, q.w};
}

void addHeatmapShot(std::vector<GoalHitPoint>& shots, const GoalHitPoint& shot)
{
    const auto same = [&](const GoalHitPoint& other) { return shot.sameHeatmap(other); };
    if (static_cast<std::size_t>(std::ranges::count_if(shots, same)) >= heatmapShots)
        shots.erase(std::ranges::find_if(shots, same));
    shots.push_back(shot);
}

std::string classifyMissZone(float normX, float normZ)
{
    // In shooter-facing coordinates (+Y into target), +X is screen left and -X is screen right.
    if (normZ > 1.02f) {
        if (normX > 0.45f) return "High Left";
        if (normX < -0.45f) return "High Right";
        return "Crossbar / High";
    }
    if (normX > 1.02f) return "Wide Left";
    if (normX < -1.02f) return "Wide Right";
    const char* v = normZ >= 0.52f ? "Top" : "Low";
    const char* h = normX > 0.34f ? "Left" : (normX < -0.34f ? "Right" : "Center");
    return std::string(v) + " " + h;
}

std::vector<MissZoneCount> summarizeMissZones(std::span<const GoalHitPoint> hits, std::size_t limit)
{
    std::vector<MissZoneCount> counts;
    for (const auto& pt : hits) {
        if (pt.scored) continue;
        const std::string label = classifyMissZone(pt.x, pt.z);
        auto it = std::find_if(counts.begin(), counts.end(), [&](const MissZoneCount& c) { return c.label == label; });
        if (it != counts.end()) ++it->count;
        else counts.push_back({label, 1});
    }
    std::sort(counts.begin(), counts.end(), [](const MissZoneCount& a, const MissZoneCount& b) {
        if (a.count != b.count) return a.count > b.count;
        return a.label < b.label;
    });
    if (counts.size() > limit) counts.resize(limit);
    return counts;
}

int clampTimedMinutes(int minutes)
{
    return std::clamp(minutes, minimumTimedMinutes, maximumTimedMinutes);
}

} // namespace training
