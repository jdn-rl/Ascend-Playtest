#pragma once

#include "AimTrainer.h"
#include "Dx11BarrierHook.h"
#include "FreestyleTarget.h"

namespace training {

// Goal Target in the world, facing down the pitch whichever goal it is in.
inline std::vector<SceneSolid> goalTargetSolids(const GoalTarget& target, Position eye)
{
    const auto& spot = target.spot();
    const float x = target.centerX(), sign = target.sign();
    const float forward = target.plane() - ascend::freestyle::goalPlane;
    auto solids = ascend::freestyle::target::model({spot.x, ascend::freestyle::goalPlane, spot.z},
        target.fallenFor(std::chrono::steady_clock::now()), {(eye.x - x) * sign, eye.y * sign - forward, eye.z}, spot.radius);
    for (auto& solid : solids) {
        const auto place = [&](std::array<float, 3>& p) {
            p = {x + sign * p[0], sign * (p[1] + forward), p[2]};
        };
        place(solid.center);
        for (auto& vertex : solid.triangles) {
            place(vertex.at);
            vertex.normal[0] *= sign;
            vertex.normal[1] *= sign;
        }
    }
    return solids;
}

namespace aim {
using Casing = ascend::freestyle::target::Material;
inline constexpr Casing practiceCasing = Casing::lightRing;

inline SceneSolid targetSolid(GoalTargetSpot spot, float center, float plane, float direction, Casing casing,
                              std::optional<float> hitAge = {},
                              std::array<float, 3> accent = {.36f, 1.f, .98f})
{
    namespace model = ascend::freestyle::target;
    const auto at = model::middle({center + spot.x, ascend::freestyle::goalPlane, spot.z}, spot.radius);
    model::detail::Pose pose{at};
    pose.middle.y += plane - ascend::freestyle::goalPlane;
    pose.size = spot.radius;
    SceneSolid solid;
    solid.accent = accent;
    if (hitAge) {
        const float t = std::clamp(*hitAge / .36f, 0.f, 1.f);
        // Keep the floating face square to the shot as the hit flash fades.
        solid.alpha = 1.f - t * t;
        solid.flash = .82f * std::exp(-*hitAge * 20.f);
    }
    // The case follows the existing collision profile, including the outer lip.
    for (std::size_t i = 1; i < model::outline.size(); ++i) {
        const auto from = model::outline[i - 1], to = model::outline[i];
        model::detail::sweep(solid, pose, casing, from[0], from[1], to[0], to[1], 0.f, model::detail::turn, 48);
    }
    const auto turn = [&](std::array<float, 3>& point) {
        const auto p = world({point[0], point[1], point[2]}, direction);
        point = {p.x, p.y, p.z};
    };
    solid.center = pose.world({0.f, 0.f, 0.f});
    turn(solid.center);
    for (auto& vertex : solid.triangles) {
        turn(vertex.at);
        turn(vertex.normal);
    }
    return solid;
}
} // namespace aim

// A single end wall meets the native floor, ramps and ceiling under scene depth.
inline void appendAimWall(GoalBarrierScene& scene, const aim::Attempt& attempt)
{
    const float face = attempt.plane + aim::wallDepth;
    SceneSolid solid;
    solid.layer = -1;
    solid.center = {0.f, attempt.direction * face, aim::wallHeight * .5f};
    constexpr float half = aim::wallHalfWidth, high = aim::wallHeight;
    const auto point = [&](float x, float z) {
        return SceneVertex{{x * attempt.direction, face * attempt.direction, z}, {0.f, -attempt.direction, 0.f},
                           {x / 140.f, 0.f, z / 140.f}, 8.f};
    };
    const auto a = point(-half, -24.f), b = point(half, -24.f), c = point(half, high), d = point(-half, high);
    solid.triangles = {a, b, c, a, c, d};
    scene.solids.push_back(std::move(solid));
}

inline constexpr float aimWallGlowHalfWidth = 2920.f, aimWallGlowTop = 1990.f;

inline void appendAimMissGlow(training::GoalBarrierScene& scene, const training::aim::Attempt& a, bool wall, float elapsed)
{
    if (elapsed < 0.f || elapsed >= .83f) return;
    static const auto goal = training::roundedOutline(training::goalMouth, true);
    constexpr float half = aimWallGlowHalfWidth, top = aimWallGlowTop;
    static const std::array<training::ScreenPoint, 4> panel{{{-half + 20.f, 22.f}, {-half + 20.f, top - 17.f},
                                                           {half - 20.f, top - 17.f}, {half - 20.f, 22.f}}};
    const std::span<const training::ScreenPoint> contour = wall
        ? std::span<const training::ScreenPoint>(panel) : std::span<const training::ScreenPoint>(goal);
    const float strength = std::min(1.f, elapsed / .04f) * std::pow(1.f - elapsed / .83f, .9f);
    const auto point = [&](training::ScreenPoint p) {
        const float depth = wall ? a.plane + training::aim::wallDepth - 26.f : a.plane - 49.f;
        const auto w = training::aim::world({a.center + p.x, depth, std::max(10.f, p.y)}, a.direction);
        return std::array{w.x, w.y, w.z};
    };
    const auto band = [&](std::array<float, 3> color, float intensity, float width) {
        for (std::size_t i = 0; i < contour.size(); ++i) {
            const auto from = point(contour[i]), to = point(contour[(i + 1) % contour.size()]);
            scene.lines.push_back({from, to, color, intensity, width});
        }
    };
    band({1.f, .045f, .025f}, strength * .38f, 4.1f);
    band({1.f, .075f, .045f}, strength * .97f, 2.25f);
    band({1.f, .42f, .30f}, strength, 1.2f);
}

} // namespace training
