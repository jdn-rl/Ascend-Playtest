#include "CanvasBarrierRows.h"
#include "BoardGlyphs.h"
#include "Performance.h"
#include "AscendTraining.h"
#include "AimScene.h"
#include "ScreenOcclusion.h"
#include "FreestyleTarget.h"
#include "HudGlyphs.h"
#include "ScoreGlyphs.h"
#include "HudLayout.h"
#include "Defense.h"
#include "DefenseRecordedTracks.h"
#include "DeveloperShotTrials.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>
#include <Windows.h>

#include "bakkesmod/wrappers/ArrayWrapper.h"
#include "bakkesmod/wrappers/CanvasWrapper.h"
#include "bakkesmod/wrappers/MenuStackWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ReplayDirectorWrapper.h"
#include "bakkesmod/wrappers/GameObject/CameraWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/VehicleSimWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/WheelWrapper.h"

namespace {

enum class HudWatermark { striker, doubleTaps, aerial, defense, ground, offense, daily, freeplay };
enum class HudPlate { panel, timer, angledTimer };
enum class HudPlateTone { neutral, goal, miss, active, record };
enum class HudWeight { regular, bold };
struct BoardTextRun { float width, unit; };

// Built from soft dots: the game draws a canvas triangle solid whatever its alpha, so only a texture can glow.
// `dot` is a white Gaussian disc, AscendGlow.png.
void drawStickDirectionGlow(CanvasWrapper& canvas, const training::hud::Screen& screen, ImageWrapper* dot,
                            ascend::lab::guide::Stick stick, training::UiColor color, float halfAngle = .45f, float core = .65f)
{
    const float magnitude = stick.size();
    if (!std::isfinite(magnitude) || magnitude <= .08f || !dot || !dot->IsLoadedForCanvas()) return;
    const float strength = std::min(1.f, .35f + (magnitude - .08f) / .25f);
    const float size = std::min(screen.width, screen.height);
    const Vector2F center{screen.width * .5f, screen.height * .5f};
    const float radius = size * .36f;
    const float direction = std::atan2(-stick.y, stick.x);
    const auto source = dot->GetSizeF();
    canvas.SetColor(255, 255, 255, 255);

    // A wide halo of the color, then a thin near-white filament. `width` is the Gaussian's share of the screen's short
    // side, `depth` how solid its middle gets, and `gap` the dot spacing in widths. Both fade out toward the ends.
    struct Layer { float width, depth, gap, white; };
    for (const auto layer : {Layer{.016f, .9f, .5f, 0.f}, Layer{.0033f, 3.2f, .7f, core}}) {
        const float sigma = size * layer.width, side = 5.2f * sigma;
        const int count = std::max(2, static_cast<int>(std::ceil(2.f * halfAngle * radius / (sigma * layer.gap))));
        const float spacing = 2.f * halfAngle * radius / count;
        // What one dot adds, so that a row of them adds up to `depth`.
        const float share = layer.depth * spacing / (sigma * 1.7725f);
        // Canvas tile tints are linear light.
        const auto linear = [&](float channel) { return std::pow(channel + (1.f - channel) * layer.white, 2.2f); };
        LinearColor tint{linear(color.r), linear(color.g), linear(color.b), 0.f};
        for (int i = 0; i < count; ++i) {
            const float along = 2.f * (i + .5f) / count - 1.f;
            const float t = std::min(1.f, (1.f - std::abs(along)) / .55f);
            tint.A = 1.f - std::exp(-share * strength * t * t * (3.f - 2.f * t));
            if (tint.A < .004f) continue;
            const float angle = direction + halfAngle * along;
            canvas.SetPosition(Vector2F{center.X + std::cos(angle) * radius - side * .5f,
                                        center.Y + std::sin(angle) * radius - side * .5f});
            canvas.DrawTile(dot, side, side, 0.f, 0.f, source.X, source.Y, tint, 0, 2);
        }
    }
}

// The player's own stick on the same circle, shorter so the suggested arc still shows around it.
// Green at a miss of 0, red at 1.
void drawPlayerStickGlow(CanvasWrapper& canvas, const training::hud::Screen& screen, ImageWrapper* dot,
                         ascend::lab::guide::Stick live, float miss)
{
    // Pale, so they never compete with the suggestion's color.
    constexpr training::UiColor close{.55f, 1.f, .65f}, wrong{1.f, .52f, .5f};
    drawStickDirectionGlow(canvas, screen, dot, live, training::blendColor(close, wrong, miss), .26f, .25f);
}

// A lesson has one right direction: green within about 20 degrees of it, red from 40.
float stickMiss(ascend::lab::guide::Stick want, ascend::lab::guide::Stick live)
{
    const float apart = std::abs(std::atan2(want.x * live.y - want.y * live.x, want.x * live.x + want.y * live.y));
    return std::clamp(want.size() > .16f ? (apart - .35f) / .35f : (live.size() - .35f) / .2f, 0.f, 1.f);
}

struct CameraView {
    Vector eye;
    Vector forward;

    float depth(Vector point) const
    {
        const Vector offset = point - eye;
        return offset.X * forward.X + offset.Y * forward.Y + offset.Z * forward.Z;
    }
};

training::ScreenPoint project(CanvasWrapper& canvas, Vector point)
{
    const auto p = canvas.ProjectF(point);
    return {p.X, p.Y};
}

std::optional<training::GoalBarrierView> barrierProjection(CanvasWrapper& canvas, CameraWrapper& camera)
{
    const auto pov = camera.GetPOV();
    const Vector eye = pov.location;
    const Quat q = RotatorToQuat(pov.rotation);
    const Vector forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, q);
    const Vector right = RotateVectorWithQuat({0.f, 1.f, 0.f}, q);
    const Vector up = RotateVectorWithQuat({0.f, 0.f, 1.f}, q);
    const auto size = canvas.GetSize();
    if (size.X <= 1 || size.Y <= 1) return {};
    const auto center = project(canvas, eye + forward * 1000.f);
    const auto r = project(canvas, eye + forward * 1000.f + right * 1000.f);
    const auto u = project(canvas, eye + forward * 1000.f + up * 1000.f);
    if (!(std::abs(r.x - center.x) > 1.f && std::abs(u.y - center.y) > 1.f)) return {};
    return training::GoalBarrierView{
        {eye.X, eye.Y, eye.Z}, {forward.X, forward.Y, forward.Z},
        {right.X, right.Y, right.Z}, {up.X, up.Y, up.Z},
        (r.x - center.x) * 2.f / size.X, (center.y - u.y) * 2.f / size.Y, pov.FOV,
        center.x * 2.f / size.X - 1.f, 1.f - center.y * 2.f / size.Y,
    };
}

// While the opening is out of view, a small goal at the screen's edge toward it, with the open part filled in.
void drawOpeningMarker(CanvasWrapper& canvas, CameraWrapper& camera, training::Rectangle hole, float plane,
                       float centerX, float sign, LinearColor tint)
{
    if (hole.left >= hole.right || hole.bottom >= hole.top) return;
    const auto pov = camera.GetPOV();
    const Quat turn = RotatorToQuat(pov.rotation);
    const Vector eye = pov.location;
    const Vector target{centerX + sign * (hole.left + hole.right) * .5f, plane, (hole.bottom + hole.top) * .5f};
    const Vector away{target.X - eye.X, target.Y - eye.Y, target.Z - eye.Z};
    const auto along = [&](Vector axis) {
        const Vector turned = RotateVectorWithQuat(axis, turn);
        return away.X * turned.X + away.Y * turned.Y + away.Z * turned.Z;
    };
    const float ahead = along({1.f, 0.f, 0.f});
    const auto screen = canvas.GetSize();
    if (screen.X <= 1 || screen.Y <= 1) return;
    if (ahead > 1.f) {
        const auto at = canvas.ProjectF(target);
        if (at.X > 0.f && at.X < screen.X && at.Y > 0.f && at.Y < screen.Y) return;
    }
    float dx = along({0.f, 1.f, 0.f}), dy = -along({0.f, 0.f, 1.f});
    if (std::hypot(dx, dy) < 1.f) dx = 1.f;
    const float scale = std::clamp(screen.Y / 900.f, .8f, 1.8f);
    const float width = 64.f * scale, height = width * training::goalHeight / (2.f * training::goalHalfWidth);
    const float roomX = screen.X * .5f - width * .5f - 26.f * scale, roomY = screen.Y * .5f - height * .5f - 26.f * scale;
    const float reach = std::min(roomX / std::max(std::abs(dx), .001f), roomY / std::max(std::abs(dy), .001f));
    const float left = std::round(screen.X * .5f + dx * reach - width * .5f);
    const float top = std::round(screen.Y * .5f + dy * reach - height * .5f);
    const auto fill = [&](float x, float y, float w, float h, LinearColor color) {
        canvas.SetColor(color);
        canvas.SetPosition(Vector2F{x, y});
        canvas.FillBox(Vector2F{w, h});
    };
    // Seen facing the goal, the barrier's local +x is on the left.
    const auto across = [&](float x) {
        return left + (training::goalHalfWidth - std::clamp(x, -training::goalHalfWidth, training::goalHalfWidth))
            / (2.f * training::goalHalfWidth) * width;
    };
    const auto down = [&](float z) {
        return top + (1.f - std::clamp(z, 0.f, training::goalHeight) / training::goalHeight) * height;
    };
    fill(left, top, width, height, {0, 0, 0, 70});
    fill(across(hole.right), down(hole.top), across(hole.left) - across(hole.right), down(hole.bottom) - down(hole.top),
         {tint.R, tint.G, tint.B, 150});
    const float line = std::max(1.f, std::round(1.5f * scale));
    const LinearColor frame{255, 255, 255, 90};
    fill(left, top, width, line, frame);
    fill(left, top, line, height, frame);
    fill(left + width - line, top, line, height, frame);
}

Vector2F toCanvas(training::ScreenPoint p)
{
    return {p.x, p.y};
}

training::Polygon convexHull(training::Polygon points)
{
    std::sort(points.begin(), points.end(), [](auto a, auto b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    training::Polygon outline;
    const auto addHullPoint = [&](training::ScreenPoint point, std::size_t floor) {
        while (outline.size() >= floor + 2) {
            const auto a = outline[outline.size() - 2];
            const auto b = outline.back();
            if ((b.x - a.x) * (point.y - a.y) - (b.y - a.y) * (point.x - a.x) > 0) {
                break;
            }
            outline.pop_back();
        }
        outline.push_back(point);
    };
    for (auto point : points) {
        addHullPoint(point, 0);
    }
    if (outline.size() < 2) {
        return training::Polygon{};
    }
    const auto lower = outline.size() - 1;
    for (auto i = points.rbegin() + 1; i != points.rend(); ++i) {
        addHullPoint(*i, lower);
    }
    outline.pop_back();
    return outline;
}

// Use the tangent ring of the visible sphere to keep the mask at the ball edge.
training::Polygon foregroundBall(CanvasWrapper& canvas, CameraView view,
                                                        Vector center, float radius, float plane)
{
    const float sideOfGoal = view.eye.Y < plane ? -1.0f : 1.0f;
    if ((center.Y - plane) * sideOfGoal <= -radius || view.depth(center) + radius <= 35) {
        return training::Polygon{};
    }
    const Vector offset = center - view.eye;
    const float distance = offset.magnitude();
    if (distance <= radius) return {};
    const Vector axis = offset / distance;
    const Vector pole = std::abs(axis.Z) < 0.95f ? Vector{0, 0, 1} : Vector{0, 1, 0};
    const Vector right = Vector::cross(axis, pole).getNormalized();
    const Vector up = Vector::cross(axis, right);
    const float ratio = radius / distance;
    const Vector ring = center - axis * (radius * ratio);

    constexpr int samples = 80;
    const float ringRadius = radius * std::sqrt(1 - ratio * ratio);
    const float planeOffset = plane - center.Y;
    const bool crossesPlane = std::abs(planeOffset) < radius;
    const float sectionRadius = crossesPlane ? std::sqrt(radius * radius - planeOffset * planeOffset) : 0;
    training::Polygon samplesOnScreen;
    samplesOnScreen.reserve(2 * samples);
    const auto addPoint = [&](Vector point) {
        if (view.depth(point) > 35) {
            const auto screen = project(canvas, point);
            if (std::isfinite(screen.x) && std::isfinite(screen.y)) {
                samplesOnScreen.push_back(screen);
            }
        }
    };
    for (int i = 0; i < samples; ++i) {
        const float angle = i * 2 * CONST_PI_F / samples;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const Vector tangent = ring + right * (ringRadius * c) + up * (ringRadius * s);
        if ((tangent.Y - plane) * sideOfGoal >= 0) {
            addPoint(tangent);
        }
        if (crossesPlane) {
            addPoint({center.X + sectionRadius * c, plane, center.Z + sectionRadius * s});
        }
    }

    return convexHull(std::move(samplesOnScreen));
}

training::Polygon projectPolygon(CanvasWrapper& canvas, CameraView view, const std::vector<Vector>& points)
{
    training::Polygon screen;
    if (points.empty()) return screen;
    constexpr float nearPlane = 35;
    auto previous = points.back();
    for (auto current : points) {
        const float a = view.depth(previous) - nearPlane;
        const float b = view.depth(current) - nearPlane;
        if ((a < 0) != (b < 0)) {
            screen.push_back(project(canvas, previous + (current - previous) * (a / (a - b))));
        }
        if (b >= 0) screen.push_back(project(canvas, current));
        previous = current;
    }
    std::erase_if(screen, [](auto p) { return !std::isfinite(p.x) || !std::isfinite(p.y); });
    return screen;
}

std::array<training::Polygon, 6> foregroundCar(CanvasWrapper& canvas, CameraView view,
                                               CarWrapper& car, float plane)
{
    std::array<training::Polygon, 6> masks;
    if (!car) return masks;
    const Vector center = car.GetLocation();
    const auto extent = car.GetLocalCollisionExtent();
    const float side = view.eye.Y < plane ? -1.f : 1.f;
    const auto rotation = RotatorToQuat(car.GetRotation());
    const float length = std::clamp(extent.X, 56.f, 75.f);
    const float width = std::clamp(extent.Y, 39.f, 54.f);
    const float height = std::clamp(extent.Z, 14.f, 26.f);
    const auto offset = car.GetLocalCollisionOffset();
    const float originX = std::isfinite(offset.X) ? std::clamp(offset.X, -18.f, 18.f) : 0.f;

    const auto add = [&](training::Polygon& points, Vector local) {
        const auto p = center + RotateVectorWithQuat(local, rotation);
        if ((p.Y - plane) * side < 0 || view.depth(p) < 35) return;
        const auto screen = project(canvas, p);
        if (std::isfinite(screen.x) && std::isfinite(screen.y)) points.push_back(screen);
    };

    // The bumpers taper toward both ends. The cabin slopes into the hood.
    // Fit them separately so the panel stays visible in the gaps above the body.
    struct Section { float x, width, bottom, top; };
    constexpr std::array body{
        Section{-1.03f, .72f, -.52f, .35f},
        Section{-.88f, .93f, -.62f, .77f},
        Section{-.46f, 1.00f, -.66f, .91f},
        Section{.30f, .98f, -.65f, .75f},
        Section{.79f, .89f, -.58f, .51f},
        Section{1.03f, .64f, -.43f, .24f},
    };
    constexpr std::array cabin{
        Section{-.80f, .66f, .39f, .62f},
        Section{-.56f, .75f, .59f, 1.92f},
        Section{-.25f, .74f, .67f, 2.05f},
        Section{.08f, .68f, .59f, 1.79f},
        Section{.43f, .63f, .40f, .69f},
    };
    const auto contour = [&](const auto& sections) {
        training::Polygon points;
        points.reserve(sections.size() * 10);
        for (const auto& section : sections) {
            const float x = originX + length * section.x;
            const float y = width * section.width;
            const float bottom = height * section.bottom;
            const float top = height * section.top;
            for (const float sign : {-1.f, 1.f}) {
                add(points, {x, sign * y * .78f, bottom});
                add(points, {x, sign * y, bottom * .7f + top * .3f});
                add(points, {x, sign * y * .94f, bottom * .19f + top * .81f});
                add(points, {x, sign * y * .65f, top});
            }
        }
        return convexHull(std::move(points));
    };
    masks[0] = contour(body);
    masks[1] = contour(cabin);

    if (auto vehicle = car.GetVehicleSim(); vehicle) {
        auto wheels = vehicle.GetWheels();
        for (int i = 0; i < std::min(wheels.Count(), 4); ++i) {
            auto wheel = wheels.Get(i);
            if (!wheel) continue;
            const auto position = wheel.GetLocalRestPosition();
            const float radius = wheel.GetWheelRadius();
            if (!(std::abs(position.X) > 17 && std::abs(position.X) < 83 && std::abs(position.Y) > 20
                && std::abs(position.Y) < 60 && std::abs(position.Z) < 45 && radius >= 9 && radius <= 22)) continue;
            training::Polygon ring;
            ring.reserve(32);
            for (const float shoulder : {-5.f, 5.f}) {
                for (int j = 0; j < 16; ++j) {
                    const float angle = j * 2 * CONST_PI_F / 16;
                    add(ring, position + Vector{radius * std::cos(angle), shoulder, radius * std::sin(angle)});
                }
            }
            masks[i + 2] = convexHull(std::move(ring));
        }
    }
    return masks;
}

// A projected volume is only an estimate of the rendered silhouette. Taper
// panel opacity inward from its boundary so small mismatches have no hard rim.
struct FeatheredMask {
    std::array<training::ScreenOcclusion, 4> bands{
        training::ScreenOcclusion{}, training::ScreenOcclusion{},
        training::ScreenOcclusion{}, training::ScreenOcclusion{}};

    FeatheredMask(const training::Polygon& outline, float featherPixels)
    {
        if (outline.size() < 3) return;
        training::ScreenPoint center{};
        for (auto point : outline) {
            center.x += point.x / outline.size();
            center.y += point.y / outline.size();
        }
        for (std::size_t band = 0; band < bands.size(); ++band) {
            auto inset = outline;
            const float distance = featherPixels * band / (bands.size() - 1);
            for (auto& point : inset) {
                const float x = point.x - center.x;
                const float y = point.y - center.y;
                const float radius = std::hypot(x, y);
                const float scale = radius > 0 ? std::max(.25f, 1.f - distance / radius) : 1.f;
                point = {center.x + x * scale, center.y + y * scale};
            }
            bands[band] = training::ScreenOcclusion{std::move(inset)};
        }
    }
};

void drawBlockers(CanvasWrapper& canvas, CameraWrapper& camera, training::Rectangle hole,
                  const training::Polygon* keeperBlocker, CarWrapper& car,
                  std::optional<Vector> ballCenter, float radius, float plane, float centerX, float sign,
                  int colorIndex, ImageWrapper& tile, const training::CustomColor& customColor)
{
    training::perf::Scope profile("drawBlockers");
    const bool feedback = colorIndex >= training::scoredBlockerIndex;
    // The feedback swatches share the atlas alpha steps, but their saturated
    // colors cover more of the field visually. Soften their fill and linework.
    const float fillOpacity = feedback ? .78f : 1.f;
    const float lineOpacity = feedback ? .87f : 1.f;
    const CameraView view{camera.GetLocation(), RotatorToVector(camera.GetRotation())};
    const auto world = [&](training::ScreenPoint p) { return Vector{centerX + sign * p.x, plane, p.y}; };
    const auto projectOutline = [&](const training::Polygon& outline) {
        std::vector<Vector> points;
        for (auto p : outline) points.push_back(world(p));
        return projectPolygon(canvas, view, points);
    };
    const bool keeperMode = keeperBlocker && keeperBlocker->size() >= 3;
    const auto goal = keeperMode ? *keeperBlocker : training::roundedOutline(training::goalMouth, true);
    const auto opening = keeperMode ? training::Polygon{} : training::roundedOutline(hole, false);
    const auto outer = projectOutline(goal);
    if (outer.size() < 3) return;
    const training::ScreenOcclusion aperture{keeperMode ? training::Polygon{} : convexHull(projectOutline(opening))};
    const auto carContours = foregroundCar(canvas, view, car, plane);
    const std::array masks{
        FeatheredMask{ballCenter ? foregroundBall(canvas, view, *ballCenter, radius * .97f, plane)
                                 : training::Polygon{}, 4.f},
        FeatheredMask{carContours[0], 1.75f},
        FeatheredMask{carContours[1], 1.75f},
        FeatheredMask{carContours[2], 1.75f},
        FeatheredMask{carContours[3], 1.75f},
        FeatheredMask{carContours[4], 1.75f},
        FeatheredMask{carContours[5], 1.75f},
    };
    const auto drawVisible = [&](training::Line line, bool subtractOpening, auto paint) {
        std::vector<training::Line> spans = subtractOpening ? aperture.visibleParts(line)
                                                          : std::vector<training::Line>{line};
        for (const auto& mask : masks) {
            std::vector<training::Line> remaining;
            for (const auto span : spans) {
                for (const auto part : mask.bands.front().visibleParts(span)) remaining.push_back(part);
            }
            spans = std::move(remaining);
        }
        for (const auto span : spans) paint(span);
    };
    const auto size = canvas.GetSize();
    const training::ScreenPoint viewport{static_cast<float>(size.X), static_cast<float>(size.Y)};
    const auto tint = feedback
        ? training::blockerFeedbackColors.at(colorIndex - training::scoredBlockerIndex)
        : training::resolveBlockerColor(colorIndex, customColor);
    if (tile.IsLoadedForCanvas()) {
        constexpr int whiteRow = 6;
        const bool useCustom = !feedback && customColor.enabled;
        const auto atlasIndex = useCustom ? whiteRow : colorIndex;
        const auto& white = training::blockerColors[whiteRow];
        const auto linearRatio = [](int value, int base) {
            return std::pow(static_cast<float>(value) / base, 2.2f);
        };
        const auto fill = useCustom
            ? LinearColor{linearRatio(tint.r, white.r), linearRatio(tint.g, white.g), linearRatio(tint.b, white.b), fillOpacity}
            : LinearColor{1, 1, 1, fillOpacity};
        canvas.SetColor(LinearColor{255, 255, 255, 255});
        training::canvasBarrierRows(outer, aperture, masks, viewport, [&](int row, float x, float width, int opacity) {
            canvas.SetPosition(Vector2F{x, static_cast<float>(row)});
            canvas.DrawTile(&tile, width, 1, 8.f * (opacity - 1) + 3, 8.f * atlasIndex + 3,
                            1, 1, fill, 0, 2);
        });
    }

    const auto drawEdge = [&](training::Line line, float width, bool subtractOpening) {
        Vector a = world(line.first), b = world(line.last);
        const float da = view.depth(a) - 35, db = view.depth(b) - 35;
        if (da < 0 && db < 0) return;
        if (da < 0) a = a + (b - a) * (da / (da - db));
        else if (db < 0) b = a + (b - a) * (da / (da - db));
        if (const auto clipped = training::clipToViewport({project(canvas, a), project(canvas, b)}, viewport)) {
            drawVisible(*clipped, subtractOpening, [&](training::Line span) {
                const auto a = toCanvas(span.first);
                const auto b = toCanvas(span.last);
                if (keeperMode && width > 1.f) {
                    const float length = std::hypot(b.X - a.X, b.Y - a.Y);
                    if (length <= .01f) return;
                    const Vector2F offset{(b.Y - a.Y) * width * .5f / length, (a.X - b.X) * width * .5f / length};
                    const auto ink = LinearColor{44 + .82f * tint.r, 44 + .82f * tint.g, 44 + .82f * tint.b, 235 * lineOpacity};
                    const Vector2F before{a.X - (b.X - a.X) / length, a.Y - (b.Y - a.Y) / length};
                    const Vector2F after{b.X + (b.X - a.X) / length, b.Y + (b.Y - a.Y) / length};
                    const Vector2F p{before.X + offset.X, before.Y + offset.Y}, q{before.X - offset.X, before.Y - offset.Y};
                    const Vector2F r{after.X + offset.X, after.Y + offset.Y}, s{after.X - offset.X, after.Y - offset.Y};
                    canvas.FillTriangle(p, q, r, ink);
                    canvas.FillTriangle(q, r, s, ink);
                } else {
                    canvas.DrawLine(a, b, width);
                }
            });
        }
    };
    canvas.SetColor(LinearColor{tint.r * .81f, tint.g * .81f, tint.b * .81f, 180 * lineOpacity});
    if (keeperMode) {
        const training::ScreenOcclusion keeperMask{*keeperBlocker};
        for (const auto line : training::goalHexEdges()) {
            if (const auto inside = keeperMask.coveredInterval(line)) {
                const auto pt = [&](float t) {
                    return training::ScreenPoint{line.first.x + (line.last.x - line.first.x) * t,
                                                 line.first.y + (line.last.y - line.first.y) * t};
                };
                drawEdge({pt(inside->first), pt(inside->second)}, 1, false);
            }
        }
        canvas.SetColor(LinearColor{44 + .82f * tint.r, 44 + .82f * tint.g, 44 + .82f * tint.b, 235 * lineOpacity});
        for (std::size_t i = 0; i < goal.size(); ++i)
            drawEdge({goal[i], goal[(i + 1) % goal.size()]}, 2, false);
    } else {
        for (const auto line : training::goalHexEdges()) {
            drawEdge(line, 1, true);
        }
        canvas.SetColor(LinearColor{44 + .82f * tint.r, 44 + .82f * tint.g, 44 + .82f * tint.b, 235 * lineOpacity});
        for (const auto line : training::goalBarrierBorder(hole)) {
            drawEdge(line, 2, false);
        }
        if (training::openingEnclosed(hole)) {
            for (std::size_t i = 0; i < opening.size(); ++i)
                drawEdge({opening[i], opening[(i + 1) % opening.size()]}, 2, false);
        }
    }
}

training::Position cameraPoint(Vector p)
{
    return {p.X, p.Y, p.Z};
}

// Stands in for the target when DX11 can't draw it. The Canvas can't put anything behind the car, so it only draws
// its rings, and only while all of it is in front of the camera.
void drawTargetStandIn(CanvasWrapper& canvas, CameraWrapper& camera, Vector center, float radius,
                       std::optional<LinearColor> aimAccent = {})
{
    const auto pov = camera.GetPOV();
    const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(pov.rotation));
    constexpr int sides = 40;
    const auto spot = [&](int i, float share) {
        const float angle = 6.2831853f * i / sides, r = radius * share;
        return Vector{center.X + std::cos(angle) * r, center.Y, center.Z + std::sin(angle) * r};
    };
    for (int i = 0; i < sides; i += 5) {
        const auto p = spot(i, 1.f);
        if ((p.X - pov.location.X) * forward.X + (p.Y - pov.location.Y) * forward.Y
            + (p.Z - pov.location.Z) * forward.Z <= 40.f) return;
    }
    const LinearColor red{219, 13, 23, 255};
    const LinearColor white{255, 255, 255, 255};
    const auto ring = [&](float inner, float outer, const LinearColor& ink, bool segmented = false) {
        for (int i = 0; i < sides; ++i) {
            if (segmented && i % 10 < 4) continue;
            const auto a = canvas.ProjectF(spot(i, inner)), b = canvas.ProjectF(spot(i, outer));
            const auto c = canvas.ProjectF(spot(i + 1, outer)), d = canvas.ProjectF(spot(i + 1, inner));
            canvas.FillTriangle(a, b, c, ink);
            canvas.FillTriangle(a, c, d, ink);
        }
    };
    if (aimAccent) {
        ring(.67f, .77f, *aimAccent, true);
        ring(0.f, .26f, *aimAccent);
        return;
    }
    ring(.95f, 1.f, red);
    ring(.63f, .68f, white);
    ring(.30f, .35f, red);
}

void drawLaunchGuide(CanvasWrapper& canvas, CameraWrapper& camera, ImageWrapper& atlas,
                     Vector start, Vector velocity, float ballRadius, float gravity,
                     std::span<const training::Position> forecast = {}, bool mirrored = false)
{
    const float speed = velocity.magnitude();
    if (speed < 1 || !std::isfinite(speed)) return;
    const CameraView view{camera.GetLocation(), RotatorToVector(camera.GetRotation())};
    const Vector pole = std::abs(view.forward.Z) > .9f ? Vector{0, 1, 0} : Vector{0, 0, 1};
    const Vector right = Vector::cross(view.forward, pole).getNormalized();
    const auto viewport = canvas.GetSize();
    const float uiScale = std::clamp(viewport.Y / 900.f, .8f, 2.f);
    const float baseDuration = .36f + .15f * std::min(speed / 4500.f, 1.f);
    const float duration = std::max(baseDuration, std::min(.72f, ballRadius * 1.75f / speed));
    constexpr int maxMarkers = 13;
    const int count = forecast.empty() ? std::clamp(5 + static_cast<int>(speed / 480), 5, maxMarkers)
        : std::min(maxMarkers, static_cast<int>(forecast.size()));
    const float step = duration / (count * 5);
    const float skipDistance = std::min(ballRadius * .92f, speed * duration * .38f);
    if (!std::isfinite(gravity)) gravity = -650.f;

    struct Marker { training::ScreenPoint point; float radius, depth; int shade; };
    std::array<Marker, maxMarkers> markers{};
    std::size_t visible = 0;
    Vector point = start;
    for (int i = 1; i <= count; ++i) {
        if (!forecast.empty()) {
            const auto p = forecast[i-1];
            point = Vector{mirrored ? -p.x : p.x, p.y, p.z};
        } else for (int n = 0; n < 5; ++n) {
            point = point + velocity * step;
            velocity.Z += gravity * step;
            if (point.Z < ballRadius) {
                point.Z = ballRadius;
                if (velocity.Z < 0) velocity.Z = velocity.Z < -170.f ? -velocity.Z * .6f : 0.f;
            }
        }
        // End the preview at an arena surface. The marker train previews
        // launch and early ground motion, without guessing wall rebounds.
        if (forecast.empty() && (std::abs(point.X) > 4096.f - ballRadius || std::abs(point.Y) > 5120.f - ballRadius
            || point.Z > 2044.f - ballRadius)) break;
        const float depth = view.depth(point);
        if (depth <= 35.f || (point - start).magnitude() < skipDistance) continue;
        const float progress = static_cast<float>(i - 1) / (count - 1);
        const float worldRadius = ballRadius * (.43f - .13f * progress);
        const auto p = project(canvas, point);
        const auto side = project(canvas, point + right * worldRadius);
        const float radius = std::hypot(p.x - side.x, p.y - side.y);
        if (!std::isfinite(radius) || !std::isfinite(p.x) || !std::isfinite(p.y)) continue;
        markers[visible++] = {p, std::clamp(radius, (3.8f - progress) * uiScale, 26.f * uiScale), depth,
                              static_cast<int>(progress * 7)};
    }

    // Paint far samples first so the nearer markers occlude them correctly.
    std::sort(markers.begin(), markers.begin() + visible,
        [](const Marker& a, const Marker& b) { return a.depth > b.depth; });
    constexpr float tile = 64;
    for (std::size_t i = 0; i < visible; ++i) {
        const auto& marker = markers[i];
        const float size = marker.radius * 2;
        canvas.SetPosition(Vector2F{marker.point.x - marker.radius, marker.point.y - marker.radius});
        canvas.DrawTile(&atlas, size, size, tile * marker.shade, 0, tile, tile, LinearColor{1, 1, 1, 1}, 0, 2);
    }
}

// Every controller button sits on the same dark, never a light plate.
const LinearColor padBacking = training::board::enabled ? LinearColor{34, 36, 40, 255} : LinearColor{15, 19, 32, 255};

void drawPadGlyph(CanvasWrapper& canvas, Vector2F center, float scale, int button, bool playStation,
                  LinearColor ink, LinearColor accent, ImageWrapper* stickIcon, ImageWrapper* playStationIcon,
                  ImageWrapper* atlas, const auto& paintLabel)
{
    if constexpr (training::board::enabled) {
        // The atlas holds every button. The separate images are in a format the game's HUD doesn't load,
        // and its thin lines leave gaps in a ring this small.
        namespace sheet = training::board::atlas;
        const auto tile = [&](int slot, float size, bool tinted) {
            size *= scale;
            const bool compact = size <= sheet::padSmall;
            const float source = static_cast<float>(compact ? sheet::padSmall : sheet::padLarge);
            const auto linear = [](float v) {
                v /= 255.f;
                return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
            };
            canvas.SetColor(255, 255, 255, 255);
            canvas.SetPosition(Vector2F{center.X - size * .5f, center.Y - size * .5f});
            canvas.DrawTile(atlas, size, size, static_cast<float>(sheet::padX + slot * (sheet::padLarge + sheet::padGap)),
                static_cast<float>(sheet::padY + (compact ? sheet::padLarge + sheet::padGap : 0)), source, source,
                tinted ? LinearColor{linear(ink.R), linear(ink.G), linear(ink.B), ink.A / 255.f} : LinearColor{1, 1, 1, 1}, 0, 2);
        };
        const auto backing = [&] {
            canvas.SetColor(padBacking);
            for (int i = 0; i < 24; ++i) {
                const float a = i * 6.2831853f / 24.f, b = (i + 1) * 6.2831853f / 24.f;
                canvas.FillTriangle(center,
                    Vector2F{center.X + 10.f * scale * std::cos(a), center.Y + 10.f * scale * std::sin(a)},
                    Vector2F{center.X + 10.f * scale * std::cos(b), center.Y + 10.f * scale * std::sin(b)}, padBacking);
            }
        };
        if (atlas && atlas->IsLoadedForCanvas()) {
            const bool face = button >= 11 && button <= 14;
            if (button >= 5 && button <= 8) { tile(button, 38.f, false); return; }
            if (playStation) {
                if (face) backing();
                tile(button, 28.f, false);
                return;
            }
            if (button == 3 || button == 4) { tile(sheet::padStick + button - 3, 26.f, true); return; }
            if (face) {
                // Xbox's own button colors.
                constexpr std::array letters{"A", "B", "X", "Y"};
                constexpr std::array<std::array<float, 3>, 4> tints{{{118, 200, 88}, {240, 96, 88}, {92, 164, 240}, {245, 200, 72}}};
                const auto& tint = tints[button - 11];
                ink = LinearColor{tint[0], tint[1], tint[2], ink.A};
                backing();
                tile(sheet::padRing, 28.f, true);
                paintLabel(letters[button - 11], center, .70f * scale, ink);
                return;
            }
        }
    }
    if (button >= 5 && button <= 8) {
        if (playStationIcon && playStationIcon->IsLoadedForCanvas()) {
            const auto source = playStationIcon->GetSizeF();
            canvas.SetColor(255, 255, 255, 255);
            canvas.SetPosition(Vector2F{center.X - 19.f * scale, center.Y - 19.f * scale});
            canvas.DrawTile(playStationIcon, 38.f * scale, 38.f * scale, 0, 0, source.X, source.Y, {1, 1, 1, 1}, 0, 2);
        }
        return;
    }
    if (playStation && playStationIcon && playStationIcon->IsLoadedForCanvas()) {
        if (button >= 11 && button <= 14) {
            // The same dark as the plate behind it, so only the button shows.
            for (int i = 0; i < 24; ++i) {
                const float a = i * 6.2831853f / 24.f, b = (i + 1) * 6.2831853f / 24.f;
                canvas.FillTriangle(center,
                    Vector2F{center.X + 10.f * scale * std::cos(a), center.Y + 10.f * scale * std::sin(a)},
                    Vector2F{center.X + 10.f * scale * std::cos(b), center.Y + 10.f * scale * std::sin(b)}, padBacking);
            }
        }
        const auto source = playStationIcon->GetSizeF();
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{center.X - 14.f * scale, center.Y - 14.f * scale});
        canvas.DrawTile(playStationIcon, 28.f * scale, 28.f * scale, 0, 0, source.X, source.Y,
                        {1, 1, 1, 1}, 0, 2);
        return;
    }
    const auto point = [&](float x, float y) { return Vector2F{center.X + x * scale, center.Y + y * scale}; };
    const auto line = [&](float x, float y, float endX, float endY) {
        canvas.DrawLine(point(x, y), point(endX, endY), 1.3f * scale);
    };
    const auto box = [&](float x, float y, float width, float height, LinearColor shade) {
        canvas.SetColor(shade);
        canvas.SetPosition(point(x, y));
        canvas.FillBox(Vector2F{width * scale, height * scale});
    };
    if (button == 3 || button == 4) {
        if (stickIcon && stickIcon->IsLoadedForCanvas()) {
            const auto source = stickIcon->GetSizeF();
            canvas.SetColor(255, 255, 255, 255);
            canvas.SetPosition(point(-13, -13));
            canvas.DrawTile(stickIcon, 26 * scale, 26 * scale, 0, 0, source.X, source.Y,
                            {ink.R / 255, ink.G / 255, ink.B / 255, 1}, 0, 2);
        } else {
            canvas.SetColor(ink);
            canvas.DrawRect(point(-10, -6), point(10, 6));
            box(button == 3 ? -6.f : 2.f, -2, 4, 4, ink);
        }
        return;
    }
    if (button >= 5 && button <= 8) {
        box(-3, -10, 6, 20, ink);
        box(-10, -3, 20, 6, ink);
        constexpr std::array<Vector2F, 4> offsets{{{-3,-10}, {-3,4}, {-10,-3}, {4,-3}}};
        const auto at = offsets[button - 5];
        box(at.X, at.Y, 6, 6, accent);
        return;
    }
    if (button >= 11 && button <= 14) {
        for (int i = 0; i < 24; ++i) {
            const float a = i * 6.2831853f / 24.f, b = (i + 1) * 6.2831853f / 24.f;
            canvas.FillTriangle(center,
                Vector2F{center.X + 10.f * scale * std::cos(a), center.Y + 10.f * scale * std::sin(a)},
                Vector2F{center.X + 10.f * scale * std::cos(b), center.Y + 10.f * scale * std::sin(b)}, padBacking);
        }
        canvas.SetColor(ink);
        constexpr float turn = 6.2831853f;
        const auto circle = [&](float radius) {
            for (int i = 0; i < 20; ++i) {
                const float angle = i * turn / 20, next = (i + 1) * turn / 20;
                line(radius * std::cos(angle), radius * std::sin(angle),
                     radius * std::cos(next), radius * std::sin(next));
            }
        };
        circle(10);
        if (playStation) {
            if (button == 11) { line(-4,-4,4,4); line(-4,4,4,-4); }
            if (button == 12) circle(5);
            if (button == 13) canvas.DrawRect(point(-4,-4), point(4,4));
            if (button == 14) { line(0,-5,5,4); line(5,4,-5,4); line(-5,4,0,-5); }
            return;
        }
    } else {
        canvas.DrawRect(point(-13,-8), point(13,8));
    }
    constexpr std::array labels{"", "View", "Menu", "", "", "", "", "", "", "LB", "RB",
        "A", "B", "X", "Y", "LT", "RT"};
    const char* text = labels.at(button);
    if (playStation && button == 9) text = "L1";
    if (playStation && button == 10) text = "R1";
    if (playStation && button == 15) text = "L2";
    if (playStation && button == 16) text = "R2";
    paintLabel(text, center, .70f * scale, ink);
}

} // namespace

void AscendTraining::Draw(CanvasWrapper canvas)
{
#ifdef ASCEND_LAB_STUDIO
    if (ascend::lab::studio::shot.on) {
        const auto& film = mechanicsLab_.tutor;
        const bool playing = film.scene() == ascend::lab::Scene::demo && film.senseiTime();
        canvas.SetPosition(Vector2{0, 0});
        playing ? canvas.SetColor(0, 255, 0, 255) : canvas.SetColor(255, 0, 0, 255);
        canvas.FillBox(Vector2{48, 48});
        return;
    }
#endif
    training::perf::Scope profile("Draw");
    namespace hud = training::hud;
    namespace board = training::board;
    namespace boardAtlas = board::atlas;
    const auto& palette = hudPalette_;
    constexpr auto boardSecondary = board::rgb(211, 208, 198);
    constexpr auto boardDivider = board::frame;
    constexpr auto goalAccent = board::rgb(87, 217, 138);
    constexpr auto missAccent = board::rgb(255, 122, 110);
    const auto secondaryText = board::enabled ? boardSecondary : palette.secondary;
    // Multiplied into text, boxes and icons while a panel opens or minimizes.
    float fade = 1.f;
    const auto canvasColor = [](training::UiColor c, float alpha = 255.f) {
        return LinearColor{c.r * 255, c.g * 255, c.b * 255, alpha};
    };
    // Tile tints use linear RGB while shapes and the menu palette use display RGB.
    const auto tileColor = [](training::UiColor c, float alpha) {
        const auto linear = [](float v) {
            return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
        };
        return LinearColor{linear(c.r), linear(c.g), linear(c.b), alpha};
    };
    const bool atlasReady = hudAtlas_ && hudAtlas_->IsLoadedForCanvas();
    const auto glyphIndex = [](unsigned char ch) { return (ch >= 32 && ch < 127 ? ch : '?') - 32; };
    const auto glyphAdvance = [&](unsigned char ch, bool fixedDigits) {
        return fixedDigits && ch >= '0' && ch <= '9' ? 17 : glyphAdvances[glyphIndex(ch)];
    };
    const auto atlasWidth = [&](std::string_view text, float font, bool fixedDigits = false) {
        float width = 0.f;
        for (unsigned char ch : text) width += glyphAdvance(ch, fixedDigits) * font;
        return width;
    };
    const auto paintAtlas = [&](std::string_view text, float x, float y, float font, LinearColor tint,
                                bool fixedDigits = false) {
        canvas.SetColor(255, 255, 255, 255);
        for (unsigned char ch : text) {
            const int i = glyphIndex(ch);
            const int advance = glyphAdvance(ch, fixedDigits);
            if (ch != ' ') {
                const float inset = (advance - glyphAdvances[i]) * .5f;
                canvas.SetPosition(Vector2F{x + (inset + .5f) * font, y + .5f * font});
                // The tail of "j" spills into the cell of "i", so stop just past the glyph's own width.
                const float source = std::min(31.f, glyphAdvances[i] + 4.f);
                canvas.DrawTile(hudAtlas_.get(), source * font, 39.f * font,
                    (i % 16) * 32.f + .5f, (i / 16) * 40.f + .5f, source, 39,
                    {tint.R / 255.f, tint.G / 255.f, tint.B / 255.f, tint.A / 255.f * fade}, 0, 2);
            }
            x += advance * font;
        }
    };
    const auto layoutTextSize = [&](const std::string& text, float scale, bool fixedDigits = false) {
        return atlasReady ? Vector2F{atlasWidth(text, .54f * scale, fixedDigits), 21.6f * scale}
                          : canvas.GetStringSize(text, 1.15f * scale, 1.15f * scale);
    };
    // Keep the classic text budget for each line. A new font must fit the same
    // panel without widening it, including messages and user-defined bindings.
    constexpr int boardDigitAdvance = 3 * 17;
    const auto boardRun = [&](std::string_view text, float scale, bool fixedDigits, HudWeight weight) {
        const auto& advances = weight == HudWeight::bold || fixedDigits ? boardAtlas::boldAdvances : boardAtlas::regularAdvances;
        int units = 0;
        for (unsigned char ch : text)
            units += fixedDigits && ch >= '0' && ch <= '9' ? boardDigitAdvance : advances[glyphIndex(ch)];
        const float nominal = .54f * scale / 3.f;
        const float budget = atlasWidth(text, .54f * scale, fixedDigits);
        const float xScale = units > 0 ? std::min(nominal, budget / units) : nominal;
        return BoardTextRun{units * xScale, xScale};
    };
    const auto textSize = [&](const std::string& text, float scale, bool fixedDigits = false,
                              HudWeight weight = HudWeight::regular) {
        if (board::enabled && atlasReady)
            return Vector2F{boardRun(text, scale, fixedDigits, weight).width, 21.6f * scale};
        return layoutTextSize(text, scale, fixedDigits);
    };
    const auto textAt = [&](const std::string& text, float left, float mid, float scale, LinearColor ink,
                            bool fixedDigits = false, HudWeight weight = HudWeight::regular, float slant = 0.f) {
        if (text.empty()) return;
        if (atlasReady) {
            if constexpr (board::enabled) {
                const bool bold = weight == HudWeight::bold || fixedDigits;
                const auto& advances = bold ? boardAtlas::boldAdvances : boardAtlas::regularAdvances;
                const float xScale = boardRun(text, scale, fixedDigits, weight).unit;
                const float yScale = .54f * scale / 3.f;
                const float pixels = yScale * boardAtlas::fontPixels;
                // Canvas tiles sample bilinearly. Use the prefiltered masks at
                // small sizes so thin strokes retain their coverage.
                const auto level = pixels <= 24.f ? boardAtlas::lowResolution : pixels <= 48.f ? boardAtlas::mid : boardAtlas::high;
                const int cellW = boardAtlas::cellWidth / level.divisor, cellH = boardAtlas::cellHeight / level.divisor;
                const auto tint = tileColor({ink.R / 255.f, ink.G / 255.f, ink.B / 255.f}, ink.A / 255.f * fade);
                canvas.SetColor(255, 255, 255, 255);
                for (unsigned char ch : text) {
                    const int i = glyphIndex(ch);
                    const int advance = fixedDigits && ch >= '0' && ch <= '9' ? boardDigitAdvance : advances[i];
                    if (ch != ' ') {
                        const float inset = (advance - advances[i]) * .5f - boardAtlas::padding;
                        const float w = advances[i] + 2.f * boardAtlas::padding;
                        const float glyphLeft = left + inset * xScale;
                        const float v = float(level.y + (i / level.columns + (bold ? level.rows : 0)) * cellH);
                        const float u = float(level.x + i % level.columns * cellW);
                        const float rowHeight = yScale * level.divisor;
                        // Shift thin strips of the glyph to lean it without rotating the baseline.
                        const int band = slant == 0.f ? cellH : std::max(1, int(1.5f / rowHeight));
                        for (int row = 0; row < cellH; row += band) {
                            const int rows = std::min(band, cellH - row);
                            const float offset = (cellH * .5f - row - rows * .5f) * rowHeight;
                            canvas.SetPosition(Vector2F{glyphLeft + offset * slant, mid + (row - cellH * .5f) * rowHeight});
                            canvas.DrawTile(hudAtlas_.get(), w * xScale, rows * rowHeight,
                                u, v + row, w / level.divisor, float(rows), tint, 0, 2);
                        }
                    }
                    left += advance * xScale;
                }
            } else {
                paintAtlas(text, left, mid - 10.8f * scale, .54f * scale, ink, fixedDigits);
            }
        } else {
            const auto size = textSize(text, scale);
            ink.A *= fade;
            canvas.SetColor(ink);
            canvas.SetPosition(Vector2F{left, mid - size.Y * .5f});
            canvas.DrawString(text, 1.15f * scale, 1.15f * scale, false);
        }
    };
    constexpr auto bold = HudWeight::bold;
    const auto padLabel = [&](const std::string& text, Vector2F center, float scale, LinearColor ink) {
        if (board::enabled && atlasReady) {
            textAt(text, center.X - textSize(text, scale, false, bold).X * .5f, center.Y, scale, ink, false, bold);
        } else {
            const auto extent = canvas.GetStringSize(text, scale, scale);
            canvas.SetColor(ink);
            canvas.SetPosition(Vector2F{center.X - extent.X * .5f, center.Y - extent.Y * .5f});
            canvas.DrawString(text, scale, scale, false);
        }
    };
    const auto box = [&](float x, float y, float width, float height, LinearColor ink) {
        if (width <= 0.f || height <= 0.f) return;
        ink.A *= fade;
        canvas.SetColor(ink);
        canvas.SetPosition(Vector2F{x, y});
        canvas.FillBox(Vector2F{width, height});
    };
    // Christmas: a string of bulbs hangs from the top edge of each plate.
    const auto stringLights = [&](float x, float y, float width, float scale, float opacity) {
        namespace holiday = training::holiday;
        const auto lit = [](holiday::Rgb c, float alpha) {
            return LinearColor{float(c.r), float(c.g), float(c.b), 255.f * alpha};
        };
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const float inset = 4.f * scale, span = width - 2.f * inset;
        const int count = static_cast<int>(span / (22.f * scale));
        if (count <= 0) return;
        box(x + inset, y, span, std::max(1.f, scale), lit(holiday::wire, opacity));
        for (int i = 0; i < count; ++i) {
            const float center = x + inset + span * (i + .5f) / count;
            const auto color = lit(holiday::bulb(i), opacity * holiday::bulbGlow(i, now));
            box(center - 1.5f * scale, y + scale, 3.f * scale, 5.f * scale, color);
            box(center - 2.5f * scale, y + 2.f * scale, scale, 3.f * scale, color);
            box(center + 1.5f * scale, y + 2.f * scale, scale, 3.f * scale, color);
        }
    };
    const bool light = palette.text.r < .5f;
    const bool platesReady = hudPlates_ && hudPlates_->IsLoadedForCanvas();
    const auto plateAtlasSize = platesReady ? hudPlates_->GetSizeF() : Vector2F{};
    const bool hasHudSymbols = plateAtlasSize.Y >= 256.f;
    const bool hasGradientPlates = plateAtlasSize.Y >= 512.f;
    const bool hasSoftWatermarks = hasGradientPlates && plateAtlasSize.X >= 512.f;
    const auto drawPlate = [&](float x, float y, float width, float height, float scale,
                               training::UiColor accent, float emphasis = .12f, float opacity = 1.f,
                               HudPlate style = HudPlate::panel, HudPlateTone tone = HudPlateTone::neutral,
                               float brightness = 1.f) {
        if constexpr (board::enabled) {
            if (width <= 0.f || height <= 0.f || opacity <= 0.f) return;
            const float alpha = board::hudOpacity * opacity;
            if (!atlasReady) {
                const auto face = tone == HudPlateTone::record ? board::rgb(74, 57, 18)
                    : tone == HudPlateTone::goal ? board::rgb(22, 56, 42)
                    : tone == HudPlateTone::miss ? board::rgb(66, 29, 31)
                    : tone == HudPlateTone::active ? board::control : board::panel;
                canvas.SetColor(canvasColor(face, alpha * 255.f));
                canvas.SetPosition(Vector2F{x, y});
                canvas.FillBox(Vector2F{width, height});
                return;
            }
            const int index = static_cast<int>(tone);
            const float u = (index % 3) * boardAtlas::plateCellWidth + 2.f;
            const float v = boardAtlas::platesY + (index / 3) * boardAtlas::plateRowHeight + 2.f;
            const LinearColor tint{brightness, brightness, brightness, alpha};
            canvas.SetColor(255, 255, 255, 255);
            if (style == HudPlate::angledTimer) {
                canvas.SetPosition(Vector2F{x, y});
                canvas.DrawTile(hudAtlas_.get(), width, height, u, v + boardAtlas::plateSize + 4.f,
                                boardAtlas::tabWidth, boardAtlas::tabHeight, tint, 0, 2);
                return;
            }
            const float corner = std::min({4.f * scale, height * .25f, width * .25f});
            const std::array dx{0.f, corner, width - corner, width}, dy{0.f, corner, height - corner, height};
            constexpr std::array uv{0.f, 16.f, 32.f, float(boardAtlas::plateSize)};
            for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
                canvas.SetPosition(Vector2F{x + dx[col], y + dy[row]});
                canvas.DrawTile(hudAtlas_.get(), dx[col + 1] - dx[col], dy[row + 1] - dy[row],
                    u + uv[col], v + uv[row], uv[col + 1] - uv[col], uv[row + 1] - uv[row], tint, 0, 2);
            }
            if (palette.festive && style == HudPlate::panel) stringLights(x, y, width, scale, opacity);
            return;
        }
        auto faceTop = training::blendColor(palette.panel, accent, emphasis);
        if (style != HudPlate::panel) {
            constexpr training::UiColor white{1.f, 1.f, 1.f};
            faceTop = training::blendColor(faceTop, light ? white : palette.text, light ? .25f : .04f);
        }
        const auto faceBottom = training::blendColor(palette.panel, palette.background, light ? .06f : .25f);
        const auto edge = training::blendColor(palette.panel, accent, .43f);
        const float inset = std::max(1.f, scale);
        const float innerHeight = height - 2.f * inset;
        const float edgeOpacity = opacity < 1.f ? opacity * .70f : 1.f;
        const float faceOpacity = opacity < 1.f ? (opacity - edgeOpacity) / (1.f - edgeOpacity) : 1.f;
        if (!platesReady) {
            box(x, y, width, height, canvasColor(edge, edgeOpacity * 255.f));
            box(x + inset, y + inset, width - 2.f * inset, innerHeight, canvasColor(faceTop, faceOpacity * 255.f));
            return;
        }
        canvas.SetColor(255, 255, 255, 255);
        if (hasGradientPlates && style == HudPlate::angledTimer) {
            const float gradient = light ? 448.f : 384.f;
            canvas.SetPosition(Vector2F{x, y});
            canvas.DrawTile(hudPlates_.get(), width, height, 2.f, gradient + 2.f, 252.f, 60.f,
                            tileColor(edge, edgeOpacity), 0, 2);
            canvas.SetPosition(Vector2F{x + inset, y + inset});
            canvas.DrawTile(hudPlates_.get(), width - 2.f * inset, innerHeight, 2.f, gradient + 2.f, 252.f, 60.f,
                            tileColor(faceTop, faceOpacity), 0, 2);
            return;
        }
        // Slice the mask so corners keep their shape on minimized plates and tall panels.
        const auto paintMask = [&](float left, float top, float w, float h, float mask,
                                   training::UiColor tint, float alpha) {
            const float corner = std::min({9.f * scale, h * .25f, w * .25f});
            const std::array dstX{0.f, corner, w - corner, w}, dstY{0.f, corner, h - corner, h};
            constexpr std::array srcX{2.f, 16.f, 240.f, 254.f}, srcY{2.f, 16.f, 48.f, 62.f};
            const auto color = tileColor(tint, alpha);
            for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
                canvas.SetPosition(Vector2F{left + dstX[col], top + dstY[row]});
                canvas.DrawTile(hudPlates_.get(), dstX[col + 1] - dstX[col], dstY[row + 1] - dstY[row],
                                srcX[col], mask + srcY[row], srcX[col + 1] - srcX[col], srcY[row + 1] - srcY[row],
                                color, 0, 2);
            }
        };
        paintMask(x, y, width, height, 0.f, edge, edgeOpacity);
        if (hasGradientPlates) {
            paintMask(x + inset, y + inset, width - 2.f * inset, innerHeight, light ? 320.f : 256.f, faceTop, faceOpacity);
        } else {
            paintMask(x + inset, y + inset, width - 2.f * inset, innerHeight, 0.f, faceBottom, faceOpacity);
            paintMask(x + inset, y + inset, width - 2.f * inset, innerHeight, 64.f, faceTop, faceOpacity);
        }
    };
    const auto hudSymbol = [&](float x, float y, float w, float h, int col, int row,
                               training::UiColor ink, float opacity = 1.f) {
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{x, y});
        canvas.DrawTile(hudPlates_.get(), w, h, col * 64.f + .5f, row * 64.f + .5f, 63.f, 63.f,
                        tileColor(ink, opacity * fade), 0, 2);
    };
    const auto iconGlow = [&](float centerX, float mid, float size, training::UiColor ink) {
        if (!board::enabled && hasHudSymbols)
            hudSymbol(centerX - size * .90f, mid - size * .77f, size * 1.8f, size * 1.54f,
                      0, 2, ink, light ? .16f : .26f);
    };
    const auto iconAt = [&](ImageWrapper* icon, float left, float mid, float size, training::UiColor ink) {
        if (!icon || !icon->IsLoadedForCanvas()) return;
        const auto source = icon->GetSizeF();
        if (source.X <= 0.f || source.Y <= 0.f) return;
        const float ratio = size / std::max(source.X, source.Y);
        const float width = ratio * source.X, height = ratio * source.Y;
        iconGlow(left + size * .5f, mid, size, ink);
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{left + (size - width) * .5f, mid - height * .5f});
        canvas.DrawTile(icon, width, height, 0, 0, source.X, source.Y, tileColor(ink, fade), 0, 2);
    };
    const auto modeIcon = [&](hud::Icon icon, float left, float mid, float size, training::UiColor ink) {
        if (icon == hud::Icon::defense && hasHudSymbols) {
            iconGlow(left + size * .5f, mid, size, ink);
            hudSymbol(left, mid - size * .5f, size, size, 1, 2, ink);
            return;
        }
        const std::array images{hudStrikerIcon_.get(), hudDoubleIcon_.get(), hudAerialIcon_.get(), hudBrandIcon_.get(),
                                hudGroundIcon_.get(), hudOffenceIcon_.get(), hudFreeplayIcon_.get(), hudWarmupIcon_.get(),
                                hudBrandIcon_.get(), hudRingsIcon_.get(), hudBenchmarkIcon_.get(), hudWorkshopIcon_.get()};
        iconAt(images.at(static_cast<std::size_t>(icon)), left, mid, size, ink);
    };
    const auto watermark = [&](HudWatermark mark, float x, float y, float w, float h) {
        if (!hasSoftWatermarks) return;
        const float size = std::min(w * .68f, h * .94f);
        const int index = static_cast<int>(mark);
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{x + w - size - w * .04f, y + (h - size) * .60f});
        const auto tint = board::enabled ? LinearColor{1, 1, 1, .10f * fade}
            : LinearColor{palette.accent.r, palette.accent.g, palette.accent.b, (light ? .09f : .115f) * fade};
        canvas.DrawTile(hudPlates_.get(), size, size, 256.5f + 128.f * (index % 2), .5f + 128.f * (index / 2),
                        127.f, 127.f, tint, 0, 2);
    };
    const auto stickIcon = [&](int button) -> ImageWrapper* {
        if (button != 3 && button != 4) return nullptr;
        return stickIcons_[button - 3].get();
    };
    const auto playStationIcon = [&](int button) -> ImageWrapper* {
        return button > 0 && button < static_cast<int>(playStationIcons_.size())
            ? playStationIcons_[static_cast<std::size_t>(button)].get() : nullptr;
    };
    const auto drawHoldRing = [&](Vector2F center, float scale, float progress) {
        if (progress > 0.f) {
            const auto ringPoint = [&](float fraction, float radius) {
                const float angle = 6.2831853f * fraction - 1.5707963f;
                return Vector2F{center.X + std::cos(angle) * radius,
                                center.Y + std::sin(angle) * radius};
            };
            const auto ring = [&](float fraction, LinearColor ink, float width) {
                constexpr int segments = 40;
                const float inner = 13.f * scale - width * .5f;
                const float outer = 13.f * scale + width * .5f;
                for (int i = 0; i < segments && static_cast<float>(i) / segments < fraction; ++i) {
                    const float first = static_cast<float>(i) / segments;
                    const float last = std::min(static_cast<float>(i + 1) / segments, fraction);
                    const auto a = ringPoint(first, inner), b = ringPoint(first, outer);
                    const auto c = ringPoint(last, outer), d = ringPoint(last, inner);
                    canvas.FillTriangle(a, b, c, ink);
                    canvas.FillTriangle(a, c, d, ink);
                }
            };
            ring(1.f, canvasColor(palette.secondary, 110), 1.5f * scale);
            ring(progress, canvasColor(palette.accent), 2.f * scale);
        }
    };
    const auto drawMenuPad = [&](float left, float mid, float scale) {
        const Vector2F center{left + 17 * scale, mid};
        drawPadGlyph(canvas, center, .85f * scale,
                     menuHintButton_, playStationGlyphs_, canvasColor(palette.text), canvasColor(palette.accent),
                      stickIcon(menuHintButton_), playStationIcon(menuHintButton_), hudAtlas_.get(), padLabel);
        drawHoldRing(center, scale, menuShortcutHoldProgress_);
    };
    const bool inLobby = !gameWrapper->IsInGame() && !gameWrapper->IsInFreeplay() && !gameWrapper->IsInReplay();
    std::string topMenu;
    if (inLobby) {
        const auto stack = gameWrapper->GetMenuStack();
        if (!stack.IsNull()) topMenu = stack.GetTopMenu();
    }
    const bool titleScreen = inLobby && (topMenu.empty() || topMenu == "None" || topMenu == "StartMenuMovie");
    if (titleScreen) {
        lobbyIndicatorHovered_ = false;
        lobbyClickHeld_ = false;
        dx11Barrier_.clear();
        return;
    }
    // The barrier is part of the arena, so it stays up behind either pause menu.
    const bool barrierPaused = GamePaused() && InPractice();
    const bool pausedTraining = barrierPaused && !menuOpen_;
    if (!menuOpen_ && (menuHintButton_ || !menuHint_.empty()) && !InOnlineMatch()
        && ((inLobby && !titleScreen) || pausedTraining)) {
        const auto screen = canvas.GetSize();
        const float scale = std::clamp(screen.Y / 900.f, .9f, 1.6f);
        const float padding = 10 * scale;
        const bool hasHat = hudBrandIcon_ && hudBrandIcon_->IsLoadedForCanvas();
        constexpr const char* title = "ASCEND";
        auto* wordmark = hudWordmark_.get();
        const bool hasWordmark = wordmark && wordmark->IsLoadedForCanvas();
        const float iconSize = 25.3f * scale;
        const float logoWidth = iconSize * 2.f;
        const float iconWidth = hasHat ? logoWidth + .15f * padding : 0.f;
        const auto wordmarkSize = hasWordmark ? wordmark->GetSizeF() : Vector2F{};
        const float wordHeight = 15.3f * scale;
        const auto titleSize = hasWordmark && wordmarkSize.Y > 0.f
            ? Vector2F{wordHeight * wordmarkSize.X / wordmarkSize.Y, wordHeight} : layoutTextSize(title, scale);
        const float shortcutScale = .91f * scale;
        const float titleWidth = titleSize.X;
        const float shortcutWidth = menuHintButton_ ? 30.f * scale : layoutTextSize(menuHint_, shortcutScale).X;
        const float gap = (menuHintButton_ ? 8.f : 13.f) * scale;
        const float width = iconWidth + titleWidth + shortcutWidth + 2 * padding + gap;
        const float height = 41 * scale;
        const auto launcher = hud::launcherBox(static_cast<float>(screen.X), static_cast<float>(screen.Y),
                                               hudCorner_, pausedTraining, width);
        const float left = launcher.x, top = launcher.y;
        bool hovered = false;
        if (HWND hwnd = GetForegroundWindow()) {
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            POINT pt{};
            RECT rc{};
            if (pid == GetCurrentProcessId() && GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)
                && GetClientRect(hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
                const float mx = static_cast<float>(pt.x - rc.left) * screen.X / static_cast<float>(rc.right - rc.left);
                const float my = static_cast<float>(pt.y - rc.top) * screen.Y / static_cast<float>(rc.bottom - rc.top);
                hovered = mx >= left && mx <= left + width && my >= top && my <= top + height;
            }
        }
        lobbyIndicatorHovered_ = hovered;
        // Opens on release: the game starts dragging its camera on the press, and the open menu would
        // swallow the release that ends the drag, leaving the camera spinning with the mouse.
        const bool buttonDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool mouseDown = hovered && buttonDown;
        if (!buttonDown && lobbyClickHeld_ && hovered) lobbyClickOpenRequested_ = true;
        lobbyClickHeld_ = buttonDown && (lobbyClickHeld_ || mouseDown);
        drawPlate(left, top, width, height, scale, palette.accent, mouseDown ? .28f : hovered ? .22f : .12f,
                  1.f, HudPlate::panel, hovered ? HudPlateTone::active : HudPlateTone::neutral, mouseDown ? .78f : 1.f);
        if (hasHat) {
            const auto source = hudBrandIcon_->GetSizeF();
            iconGlow(left + padding + logoWidth * .5f, top + height * .5f, iconSize * 1.20f, palette.accent);
            canvas.SetColor(255, 255, 255, 255);
            canvas.SetPosition(Vector2F{left + padding, top + (height - iconSize) * .5f});
            canvas.DrawTile(hudBrandIcon_.get(), logoWidth, iconSize, 0, 0, source.X, source.Y,
                            tileColor(palette.accent, 1.f), 0, 2);
        }
        const float mid = top + height * .5f;
        const float textLeft = left + padding + iconWidth;
        if (hasWordmark) {
            canvas.SetColor(255, 255, 255, 255);
            canvas.SetPosition(Vector2F{textLeft, mid - titleSize.Y * .5f});
            const LinearColor white{1, 1, 1, 1};
            canvas.DrawTile(wordmark, titleSize.X, titleSize.Y, 0, 0, wordmarkSize.X, wordmarkSize.Y,
                             board::enabled ? white : LinearColor{palette.text.r, palette.text.g, palette.text.b, 1}, 0, 2);
        } else textAt(title, textLeft, mid, scale, board::enabled ? LinearColor{255, 255, 255, 255}
                                                                : canvasColor(palette.text), false, bold);
        const float shortcutLeft = textLeft + titleWidth + gap;
        if (menuHintButton_) {
            drawMenuPad(shortcutLeft - 2.f * scale, mid, scale);
        } else {
            const auto shortcutInk = training::blendColor(secondaryText, palette.text, hovered ? .75f : .22f);
            textAt(menuHint_, shortcutLeft, mid, shortcutScale, canvasColor(shortcutInk));
        }
        if (inLobby) {
            dx11Barrier_.clear();
            return;
        }
    } else {
        lobbyIndicatorHovered_ = false;
        lobbyClickHeld_ = false;
    }
    const auto screen = canvas.GetSize();
    const hud::Screen hudScreen{static_cast<float>(screen.X), static_cast<float>(screen.Y), hudCorner_,
                                hud::hudScale(static_cast<float>(screen.Y))};
    const bool menuPrompt = !inLobby && !pausedTraining && InPractice() && !InOnlineMatch()
        && menuHintButton_ && menuShortcutHoldProgress_ > 0.f;
    hud::Box hudBox;        // The full-size HUD stack, once this frame has placed it.
    hud::Box centerColumn;  // Clocks, hearts and notices along the top center.
    float noticeTop = 30.f * hudScreen.scale;
    const auto claimCenter = [&](float width, float bottom) {
        const float w = std::max(centerColumn.w, width);
        centerColumn = {(hudScreen.width - w) * .5f, 0.f, w, std::max(centerColumn.h, bottom)};
    };
    const auto drawMenuPrompt = [&] {
        if (menuOpen_ || !menuPrompt) return;
        // Matches the minimized Freeplay HUD, with the button as its logo and Menu as its clock.
        const float scale = hudScreen.scale;
        constexpr const char* label = "Menu";
        const float labelWidth = layoutTextSize(label, .85f * scale, true).X;
        auto promptScreen = hudScreen;
        if (freestyle_) promptScreen.corner = training::HudCorner::bottomLeft; // The score is always there.
        const auto box = hud::promptBox(promptScreen, std::max(54.f * scale, labelWidth + 16.f * scale), 50.f * scale);
        drawPlate(box.x, box.y, box.w, box.h, scale, palette.accent);
        constexpr float glyphScale = .88f;
        drawMenuPad(box.x + box.w * .5f - 17.f * glyphScale * scale, box.y + 18.f * scale, glyphScale * scale);
        textAt(label, box.x + (box.w - textSize(label, .85f * scale, true).X) * .5f, box.y + 38.f * scale,
               .85f * scale, canvasColor(palette.text), true);
    };
    const auto drawAnnouncement = [&] {
        if (menuOpen_ || !announcement_.visible() || !CanDrawGameplay()) return;
        const auto& card = announcement_.card();
        const auto pose = announcement_.pose();
        const float scale = hudScreen.scale;
        const float height = 66.f * scale, iconSize = 36.f * scale, inset = 15.f * scale, gap = 13.f * scale;
        const float leadGap = card.lead.empty() ? 0.f : 9.f * scale;
        constexpr float titleScale = 1.50f, detailScale = .94f;
        const float titleWidth = layoutTextSize(card.title, titleScale * scale).X;
        const float leadWidth = layoutTextSize(card.lead, detailScale * scale).X;
        const float detailWidth = layoutTextSize(card.detail, detailScale * scale).X;
        const float chrome = 2.f * inset + iconSize + gap + 5.f * scale;
        const float content = std::max(titleWidth, leadWidth + leadGap + detailWidth);
        // Long names shrink to the space between HUD corners on narrow screens.
        const float room = hudScreen.width - 2.f * (hudScreen.gutter() + hudBox.w + 8.f * scale) - chrome;
        const float fit = std::clamp(room / std::max(1.f, content), .6f, 1.f);
        const float width = std::lerp(height, chrome + content * fit, pose.open);
        const float left = (hudScreen.width - width) * .5f, top = noticeTop + pose.lift * scale;
        drawPlate(left, top, width, height, scale, palette.accent, light ? .12f : .20f, pose.opacity);
        fade = pose.opacity;
        const float iconLeft = left + std::lerp((height - iconSize) * .5f, inset, pose.open);
        const float mid = top + height * .5f;
        if (card.image) iconAt(card.image, iconLeft, mid, iconSize, palette.accent);
        else modeIcon(card.icon, iconLeft, mid, iconSize, palette.accent);
        fade = pose.opacity * pose.text;
        const float textLeft = left + inset + iconSize + gap - (1.f - pose.text) * 7.f * scale;
        textAt(card.title, textLeft, top + 24.f * scale, titleScale * fit * scale, canvasColor(palette.text), false, bold);
        const float detailMid = top + 46.f * scale;
        const auto linear = tileColor(palette.accent, 1.f);
        const auto lead = board::enabled ? canvasColor(palette.accent)
            : LinearColor{linear.R * 255.f, linear.G * 255.f, linear.B * 255.f, 255.f};
        textAt(card.lead, textLeft, detailMid, detailScale * fit * scale, lead);
        const float detailLeft = textLeft + textSize(card.lead, detailScale * fit * scale).X + leadGap * fit;
        textAt(card.detail, board::enabled ? detailLeft : textLeft + (leadWidth + leadGap) * fit,
               detailMid, detailScale * fit * scale, canvasColor(secondaryText));
        // The rail empties as the hold runs out, then play is live.
        const float rail = (width - 2.f * inset) * announcement_.holdRemaining();
        box((hudScreen.width - rail) * .5f, top + height - 5.5f * scale, rail, 2.f * scale, canvasColor(palette.accent));
        fade = 1.f;
    };
    // Every path below ends with the prompt and the announcement on top, even those
    // that leave the HUD itself hidden.
    const auto drawOverlays = [&] {
        fade = 1.f;
        drawAnnouncement();
        drawMenuPrompt();
        if (!menuOpen_ && !flagNotice_.empty() && std::chrono::steady_clock::now() < flagNoticeUntil_) {
            const float scale = hudScreen.scale;
            const float textWidth = layoutTextSize(flagNotice_, scale).X;
            const float width = textWidth + 28.f * scale, height = 34.f * scale;
            const float left = (hudScreen.width - width) * .5f;
            const float top = std::max({noticeTop, centerColumn.h + 6.f * scale, savedReplay_ ? 116.f * scale : 0.f}); // Clear of the replay's scoreboard.
            drawPlate(left, top, width, height, scale, palette.accent);
            textAt(flagNotice_, left + 14.f * scale, top + height * .5f, scale, canvasColor(palette.text));
        }
    };
    struct AtExit {
        const decltype(drawOverlays)& draw;
        ~AtExit() { draw(); }
    } overlays{drawOverlays};

#include "RingsCourseHud.inl"
    if (mechanicsLab_.isRunning()) {
#include "MechanicsLabHud.inl"
    }

    // Progress through the warmup routine, one segment per drill sized by its minutes.
    const float warmupStripHeight = 36.f * hudScreen.scale;
    const auto drawWarmupStrip = [&](float left, float top, float width, training::UiColor ink) {
        const float scale = hudScreen.scale;
        const float mid = top + 13.f * scale;
        const auto count = std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size());
        textAt("Warmup", left, mid, .91f * scale, canvasColor(secondaryText));
        textAt(count, left + width - textSize(count, .91f * scale, false, bold).X, mid, .91f * scale,
               canvasColor(palette.text), false, bold);
        int minutes = 0;
        for (const auto& block : warmup_.queue) minutes += block.minutes;
        const float gap = 3.f * scale, height = 3.5f * scale, y = top + 26.f * scale;
        const float usable = width - gap * (warmup_.queue.size() - 1);
        float x = left;
        for (std::size_t i = 0; i < warmup_.queue.size(); ++i) {
            const float length = usable * warmup_.queue[i].minutes / std::max(1, minutes);
            const float done = i < warmup_.index ? 1.f : i > warmup_.index ? 0.f
                : 1.f - std::clamp(warmup_.remaining / (60.f * std::max(1, warmup_.queue[i].minutes)), 0.f, 1.f);
            box(x, y, length, height, canvasColor(board::enabled ? boardDivider
                : training::blendColor(palette.panel, ink, i == warmup_.index ? .42f : .22f)));
            box(x, y, length * done, height,
                canvasColor(training::blendColor(palette.panel, ink, i == warmup_.index ? 1.f : .72f)));
            x += length + gap;
        }
    };
    // Progress through the Benchmark: one bar per setup, sized by its attempts.
    const auto drawBenchmarkStrip = [&](float left, float top, float width, training::UiColor ink) {
        const float scale = hudScreen.scale;
        const float mid = top + 13.f * scale;
        const int planned = std::max(1, static_cast<int>(progress_.playlist.count()));
        const auto count = std::to_string(std::min(static_cast<int>(progress_.playlist.shot()) + 1, planned)) + " of " + std::to_string(planned);
        textAt("Attempt", left, mid, .91f * scale, canvasColor(secondaryText));
        textAt(count, left + width - textSize(count, .91f * scale, false, bold).X, mid, .91f * scale,
               canvasColor(palette.text), false, bold);
        const int total = std::max(1, benchmarkRun_.plan.total());
        const float gap = 4.f * scale, height = 4.f * scale, y = top + 25.f * scale;
        const float usable = width - gap * std::max(0, static_cast<int>(benchmarkRun_.order.size()) - 1);
        float x = left;
        for (std::size_t i = 0; i < benchmarkRun_.order.size(); ++i) {
            const int attempts = std::max(1, benchmarkRun_.plan.choice(benchmarkRun_.order[i]).attempts);
            const float length = usable * static_cast<float>(attempts) / static_cast<float>(total);
            // Finished is full, the one on the field and any left part way show what they have.
            const bool finished = i < benchmarkRun_.finished.size() && benchmarkRun_.finished[i];
            const auto soFar = BenchmarkStepResult(i);
            const float done = finished ? 1.f : i == benchmarkRun_.step
                ? std::clamp(static_cast<float>(benchmarkRun_.done) / static_cast<float>(attempts), 0.f, 1.f)
                : soFar ? std::clamp(static_cast<float>(soFar->attempts) / static_cast<float>(attempts), 0.f, 1.f) : 0.f;
            box(x, y, length, height, canvasColor(board::enabled ? boardDivider
                : training::blendColor(palette.panel, ink, i == benchmarkRun_.step ? .42f : .22f)));
            if (done > 0.f) box(x, y, length * done, height,
                canvasColor(training::blendColor(palette.panel, ink, i == benchmarkRun_.step ? 1.f : .72f)));
            x += length + gap;
        }
    };
    constexpr training::UiColor closingColor{.96f, .34f, .34f};
    const auto feedbackTint = [&](int index) {
        if constexpr (board::enabled) return index == training::scoredBlockerIndex ? goalAccent : missAccent;
        const auto& c = training::blockerFeedbackColors.at(index - training::scoredBlockerIndex);
        return training::UiColor{c.r / 255.f, c.g / 255.f, c.b / 255.f};
    };
    const auto clockText = [](double value) {
        const int seconds = std::max(0, static_cast<int>(std::ceil(value)));
        char text[24];
        std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
        return std::string{text};
    };
    if (launchFreeplay_ || launchRings_ || launchFreestyle_ || launchWorkshop_ || leavingWorkshop_) {
        dx11Barrier_.clear();
        return;
    }
    if (rings_) {
#include "RingsHud.inl"
    }
    if (freestyle_) {
#include "FreestyleHud.inl"
    }
    const bool workshopBlock = OnWorkshopMap() && !warmup_.awaitingSummary && warmup_.index < warmup_.queue.size()
        && warmup_.queue[warmup_.index].target == training::workshopWarmupTarget;
    if (warmup_.active && !warmup_.queue.empty() && (workshopBlock || (botMatch_ && botMatch_->server)) && !InOnlineMatch() && !menuOpen_) {
        dx11Barrier_.clear();
        const float scale = hudScreen.scale;
        const float inset = 13.f * scale, titleHeight = 47.f * scale;
        const float panelHeight = titleHeight + warmupStripHeight;
        const float timerHeight = 43.f * scale, timerJoin = 2.f * scale;
        hudBox = hudScreen.anchored(214.f * scale, panelHeight + timerHeight - timerJoin, false);
        const hud::Box panel{hudBox.x, hudBox.y, hudBox.w, panelHeight};
        const hud::Countdown countdown{warmup_.remaining};
        const auto clock = clockText(warmup_.remaining);
        const auto timerAccent = countdown.closing ? closingColor : palette.accent;
        const auto timerTone = countdown.closing ? HudPlateTone::miss : HudPlateTone::neutral;
        const float digitScale = 1.65f * scale * (1.f + .08f * countdown.pulse);
        const float clockWidth = textSize(clock, digitScale, true).X;
        const float timerBody = std::max(110.f * scale, layoutTextSize(clock, 1.65f * scale, true).X + 2.f * inset + 26.f * scale);
        const float timerTop = panel.bottom() - timerJoin;
        drawPlate(panel.x, timerTop, timerBody / .87f, timerHeight, scale, timerAccent,
                  (light ? .09f : .18f) + .12f * countdown.pulse, 1.f, HudPlate::angledTimer, timerTone, 1.f + .35f * countdown.pulse);
        modeIcon(hud::Icon::warmup, panel.x + 10.f * scale, timerTop + timerHeight * .5f, 23.f * scale, timerAccent);
        textAt(clock, panel.x + (timerBody - clockWidth) * .5f + 10.f * scale, timerTop + timerHeight * .5f,
               digitScale, canvasColor(palette.text), true);
        drawPlate(panel.x, panel.y, panel.w, panel.h, scale, palette.accent, light ? .09f : .17f, 1.f, HudPlate::panel);
        modeIcon(workshopBlock ? hud::Icon::workshop : hud::Icon::offense, panel.x + inset, panel.y + 22.f * scale, 27.f * scale, palette.accent);
        textAt(workshopBlock ? "Workshop" : "Bot Matches", panel.x + inset + 35.f * scale, panel.y + 22.f * scale, 1.65f * scale, canvasColor(palette.text), false, bold);
        drawWarmupStrip(panel.x + inset, panel.y + titleHeight - 4.f * scale, panel.w - 2.f * inset, palette.accent);
        return;
    }
    if (freeplay_) {
        const bool playable = FreeplayPlayable();
        const bool goalFeedback = freeplay_->session.goalPending() && !menuOpen_ && !GamePaused();
        if (!playable && !goalFeedback && !barrierPaused) {
            dx11Barrier_.clear();
            return;
        }
        bool submitted = false;
        const bool targets = freeplay_->session.hasTargets();
        if (freeplay_->session.hasBarriers() || targets) {
            auto server = gameWrapper->GetGameEventAsServer();
            auto car = gameWrapper->GetLocalCar();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            if (goalFeedback && (!ball || !ball.GetbReplayActor())) {
                if (auto replay = gameWrapper->GetGameEventAsReplay(); replay && replay.GetBall()) ball = replay.GetBall();
                else if (auto director = server ? server.GetReplayDirector() : ReplayDirectorWrapper{0}; director)
                    if (auto focus = director.GetFocusBall(); focus) ball = BallWrapper{focus.memory_address};
            }
            // In the replay the barriers move the way they did in the play.
            const std::array<training::freeplay::Barrier, 2>* replayed = goalFeedback && ball && ball.GetbReplayActor()
                ? &freeplay_->session.replayBarriers([](Vector p) { return training::Position{p.X, p.Y, p.Z}; }(ball.GetLocation())) : nullptr;
            auto camera = gameWrapper->GetCamera();
            if (camera) {
                const auto view = barrierProjection(canvas, camera);
                // The canvas would draw over the pause menu. DX11 draws in the scene behind it.
                const bool useCanvas = !barrierPaused && (!view || !dx11Barrier_.isReady());
                if (useCanvas && panelTile_ && !panelTile_->IsLoadedForCanvas()) panelTile_->LoadForCanvas();
                const bool drawCanvas = useCanvas && panelTile_ && panelTile_->IsLoadedForCanvas();
                const auto& faces = freeplay_->session.goalFaces();
                training::GoalBarrierScene scene{};
                const auto now = std::chrono::steady_clock::now();
                for (std::size_t i = 0; targets && i < faces.size(); ++i) {
                    auto& target = freeplay_->session.target(i);
                    const bool replaying = goalFeedback && ((ball && ball.GetbReplayActor()) || gameWrapper->IsInReplay());
                    std::optional<training::Position> shown;
                    if (replaying && ball && ball.GetbReplayActor()) {
                        const auto p = ball.GetLocation();
                        shown = training::Position{p.X, p.Y, p.Z};
                    }
                    if (target.follow(replaying, shown)) PlayKnock();
                    auto solids = training::goalTargetSolids(target, cameraPoint(camera.GetPOV().location));
                    std::ranges::move(solids, std::back_inserter(scene.solids));
                    if (useCanvas && !target.down() && !replaying)
                        drawTargetStandIn(canvas, camera, {target.centerX() + target.sign() * target.spot().x,
                            target.sign() * (target.plane() + ascend::freestyle::target::faceBehindLine), target.spot().z},
                            target.spot().radius);
                }
                for (std::size_t i = 0; !targets && i < faces.size(); ++i) {
                    const bool feedback = now < freeplay_->barrierFeedbackUntil[i];
                    // The barriers stay up through the whole goal and its replay.
                    if (!playable && !goalFeedback && !feedback && !barrierPaused) continue;
                    const int tint = feedback ? training::feedbackBlockerIndex(freeplay_->barrierFeedbackColor[i],
                        customBlockerColor_.enabled ? -1 : blockerColor_) : blockerColor_;
                    const auto& barrier = replayed ? (*replayed)[i] : freeplay_->session.barrier(i);
                    const auto& face = faces[i];
                    const float sign = face.planeY < 0.f ? -1.f : 1.f;
                    scene.goals[i] = training::GoalBarrierPlane{face.centerX, face.planeY, sign,
                        barrier.opening, barrier.keeper, tint, 0.f, {}, customBlockerColor_};
                    if (drawCanvas && ball) {
                        const float visualRadius = ball.GetVisualRadius();
                        const float radius = visualRadius > 50.f && visualRadius < 150.f
                            ? visualRadius : training::standardRadius;
                        const auto* keeper = barrier.keeper.empty() ? nullptr : &barrier.keeper;
                        drawBlockers(canvas, camera, barrier.opening, keeper, car, ball.GetLocation(),
                                     radius, face.planeY, face.centerX, sign, tint, *panelTile_, customBlockerColor_);
                    }
                }
                if (view && (scene.goals[0] || scene.goals[1] || !scene.solids.empty())) {
                    scene.view = *view;
                    dx11Barrier_.submit(std::move(scene));
                    submitted = true;
                }
            }
        }
        if (!submitted) dx11Barrier_.clear();
        if (menuOpen_) return;
        const float scale = hudScreen.scale;
        auto& runtime = *freeplay_;
        const bool timed = runtime.session.timed();
        const float remaining = static_cast<float>(runtime.session.remaining());
        const auto now = std::chrono::steady_clock::now();
        const hud::ExpandReasons reasons{.paused = pausedTraining, .menuPeek = now < hudPeekUntil_,
                                         .timeNearlyUp = timed && remaining <= hud::expandWhenRemaining};
        if (reasons.any()) runtime.hudOpened = now;
        const bool expanded = std::chrono::duration<float>(now - runtime.hudOpened).count() < hud::minimizeAfterSeconds;
        const float elapsedFrames = runtime.hudLastFrame == std::chrono::steady_clock::time_point{} ? 0.f
            : std::clamp(std::chrono::duration<float>(now - runtime.hudLastFrame).count(), 0.f, .25f);
        runtime.hudLastFrame = now;
        const float step = elapsedFrames * hud::expansionPerSecond;
        runtime.hudExpansion += std::clamp((expanded ? 1.f : 0.f) - runtime.hudExpansion, -step, step);
        const hud::Expansion view{runtime.hudExpansion};

        auto resultTone = HudPlateTone::neutral;
        auto frameAccent = palette.accent;
        if (goalFeedback) { // A goal past a Goal Target shows as a miss.
            const bool counted = runtime.session.goalCounted();
            resultTone = counted ? HudPlateTone::goal : HudPlateTone::miss;
            frameAccent = feedbackTint(counted ? training::scoredBlockerIndex : training::blockedBlockerIndex);
        } else for (std::size_t i = 0; i < runtime.barrierFeedbackUntil.size(); ++i)
            if (now < runtime.barrierFeedbackUntil[i]) {
                const int index = runtime.barrierFeedbackColor[i];
                resultTone = index == training::scoredBlockerIndex ? HudPlateTone::goal : HudPlateTone::miss;
                frameAccent = feedbackTint(index);
            }
        const hud::Countdown countdown{timed ? remaining : 60.f};
        const auto clock = clockText(timed ? remaining : std::floor(runtime.session.elapsed()));
        const bool strip = warmup_.active && !warmup_.queue.empty();
        const float inset = 13.f * scale, titleHeight = 47.f * scale;
        const float panelHeight = titleHeight + (strip ? warmupStripHeight : 0.f);
        const float timerHeight = 43.f * scale, timerJoin = 2.f * scale;
        hudBox = hudScreen.anchored(214.f * scale, panelHeight + timerHeight - timerJoin, false);
        const hud::Box panel{hudBox.x, hudBox.y, hudBox.w, panelHeight};
        const auto mini = hudScreen.anchored(std::max(54.f * scale, layoutTextSize(clock, .85f * scale, true).X + 16.f * scale),
                                             50.f * scale, false);
        const auto plate = hud::lerp(mini, panel, view.plate);

        // The clock tab slides out from behind the panel.
        if (view.full > 0.f) {
            const auto timerAccent = countdown.closing ? closingColor : frameAccent;
            const auto timerTone = countdown.closing && resultTone == HudPlateTone::neutral ? HudPlateTone::miss : resultTone;
            const float digitScale = 1.65f * scale * (1.f + .08f * countdown.pulse);
            const float clockWidth = textSize(clock, digitScale, true).X;
            const float timerBody = std::max(110.f * scale, layoutTextSize(clock, 1.65f * scale, true).X + 2.f * inset);
            const float timerTop = panel.bottom() - timerJoin - (1.f - hud::smooth(view.full)) * timerHeight * .45f;
            drawPlate(panel.x, timerTop, timerBody / .87f, timerHeight, scale, timerAccent,
                      (light ? .09f : .18f) + .12f * countdown.pulse, view.full, HudPlate::angledTimer,
                      timerTone, 1.f + .35f * countdown.pulse);
            fade = view.full;
            textAt(clock, panel.x + (timerBody - clockWidth) * .5f, timerTop + timerHeight * .5f, digitScale,
                   canvasColor(palette.text), true);
            fade = 1.f;
        }
        drawPlate(plate.x, plate.y, plate.w, plate.h, scale, frameAccent, light ? .09f : .17f,
                  1.f, HudPlate::panel, resultTone);
        // One logo travels between both layouts, so the plate is never blank mid-change.
        modeIcon(hud::Icon::freeplay, std::lerp(mini.x + (mini.w - 27.f * scale) * .5f, panel.x + inset, view.plate),
                 std::lerp(mini.y + 18.f * scale, panel.y + 22.f * scale, view.plate), 27.f * scale, frameAccent);
        if (view.mini > 0.f) {
            fade = view.mini;
            textAt(clock, mini.x + (mini.w - textSize(clock, .85f * scale, true).X) * .5f, mini.y + 38.f * scale,
                   .85f * scale, canvasColor(palette.text), true);
        }
        if (view.full > 0.f) {
            fade = view.full;
            watermark(HudWatermark::freeplay, panel.x, panel.y, panel.w, panel.h);
            textAt("Freeplay", panel.x + inset + 35.f * scale, panel.y + 22.f * scale, 1.65f * scale,
                   canvasColor(palette.text), false, bold);
            if (strip) drawWarmupStrip(panel.x + inset, panel.y + titleHeight - 4.f * scale, panel.w - 2.f * inset, frameAccent);
        }
        fade = 1.f;
        return;
    }
    const bool defending = defense_.has_value();
    if (defending && ((!CanDrawGameplay() && !pausedTraining) || defense_->phase == DefenseSession::Phase::loading)) {
        dx11Barrier_.clear();
        return;
    }
    const auto phase = progress_.playlist.phase();
    const bool goalSequence = phase == training::Phase::afterGoal;
    const bool survival = !defending && attemptSettings_.mode == 3;
    const bool record = !defending && std::chrono::steady_clock::now() < progress_.noticeUntil;
    const bool traceBarrier = !defending && !attemptSettings_.benchmark
        && attemptSettings_.exercise == training::Exercise::striker && attemptSettings_.tier == 0
        && (progress_.playlist.shot() == 1 || attemptSetup_.index == 1);
    const auto reportBarrier = [&](std::string_view status, const training::GoalBarrierView* view = nullptr) {
        if (!traceBarrier || barrierDrawStatus_ == status) return;
        barrierDrawStatus_ = status;
        const float depth = view ? (goalCenterX_ - view->eye[0]) * view->forward[0]
            + (goalPlane_ - view->eye[1]) * view->forward[1] + (320.f - view->eye[2]) * view->forward[2] : 0.f;
        cvarManager->log("Ascend Striker Beginner shot 2 barrier: " + std::string(status)
            + " dx11=" + std::string(dx11Barrier_.stage()) + " pack=" + attemptShot_.packCode
            + " round=" + std::to_string(attemptShot_.sourceRound) + " phase=" + std::to_string(static_cast<int>(phase))
            + " playlistShot=" + std::to_string(progress_.playlist.shot() + 1)
            + " catalogShot=" + std::to_string(attemptSetup_.index + 1)
            + " difficulty=" + std::to_string(static_cast<int>(attemptSettings_.difficulty))
            + " movement=" + std::to_string(static_cast<int>(attemptSettings_.movingBarrier))
            + " keeperPoints=" + std::to_string(keeperPolygon_.size()) + " goalY=" + std::to_string(goalPlane_)
            + " opening=" + std::to_string(hole_.left) + "," + std::to_string(hole_.right) + ","
            + std::to_string(hole_.bottom) + "," + std::to_string(hole_.top)
            + " goalCameraDepth=" + std::to_string(depth));
    };
    if (goalSequence) {
        if (menuOpen_ || InOnlineMatch() || gameWrapper->IsInCustomTraining()) {
            reportBarrier("goal sequence suppressed");
            dx11Barrier_.clear();
            return;
        }
    } else if ((!defending && phase != training::Phase::shooting && !(phase == training::Phase::complete && record))
        || (menuOpen_ && (defending || !barrierPaused)) || !InPractice()) {
        reportBarrier("outside active practice");
        dx11Barrier_.clear();
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    const bool sameArena = server && server.memory_address == (defending ? defense_->server : serverAddress_);
    if (!sameArena && (!goalSequence || !gameWrapper->IsInReplay())) {
        reportBarrier("different or missing server");
        dx11Barrier_.clear();
        return;
    }
    BallWrapper ball{0};
    if (sameArena) {
        ball = server.GetBall();
    } else if (auto replay = gameWrapper->GetGameEventAsReplay(); replay) {
        ball = replay.GetBall();
    }
    auto car = gameWrapper->GetLocalCar();
    if (goalSequence && sameArena) {
        if (auto director = server.GetReplayDirector(); director) {
            if (!car || !car.GetbReplayActor()) {
                if (auto focus = director.GetFocusCar(); focus) car = CarWrapper{focus.memory_address};
            }
            if (!ball || !ball.GetbReplayActor()) {
                if (auto focus = director.GetFocusBall(); focus) ball = BallWrapper{focus.memory_address};
            }
        }
    }
    const bool replayBall = ball && ball.GetbReplayActor();
    const bool replaying = goalSequence && (progress_.playlist.replayRunning() || gameWrapper->IsInReplay()
        || replayBall || (car && car.GetbReplayActor()));
    const bool scored = goalSequence && progress_.outcome == Outcome::goal;
    if (scored && replayBall && !replayGoalSeen_) {
        // The replay can show the crossing even if the explosion hook is unavailable.
        const auto p = ball.GetLocation();
        const auto relative = training::orient({p.X - goalCenterX_, p.Y, p.Z}, fieldSign_);
        replayGoalSeen_ = training::replayBallCrossedGoal(relative, ballRadius_, std::abs(goalPlane_));
    }

    if (!defending) {
        // The net behind the player stays closed, even with an open goal to shoot at.
        const bool barrier = training::barrierUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
        const training::GoalBarrierPlane closedNet{closedGoalCenterX_, closedGoalPlane_, -fieldSign_, {}, {}, blockerColor_,
                                                   0.f, {}, customBlockerColor_};
        auto camera = gameWrapper->GetCamera();
        if (camera) {
            int tint = blockerColor_;
            if (scored && (!replaying || replayGoalSeen_)) tint = training::scoredBlockerIndex;
            if (progress_.outcome == Outcome::blocked) tint = training::blockedBlockerIndex;
            tint = training::feedbackBlockerIndex(tint, customBlockerColor_.enabled ? -1 : blockerColor_);
            const training::Polygon* keeper = attemptSettings_.movingBarrier == training::MovingBarrierMode::realisticKeeper
                ? &keeperPolygon_ : nullptr;
            const auto backboardPanel = BackboardPanel();
            const float backboardY = goalPlane_ - fieldSign_ * training::backboardPanelInset;
            const auto view = barrierProjection(canvas, camera);
            if (view) {
                training::GoalBarrierScene scene{};
                scene.view = *view;
                if (barrier) scene.goals[0] = training::GoalBarrierPlane{goalCenterX_, goalPlane_,
                    fieldSign_, hole_, keeper ? *keeper : training::Polygon{}, tint, backboardY, backboardPanel,
                    customBlockerColor_};
                scene.goals[1] = closedNet;
                if (goalTarget_) {
                    std::optional<training::Position> shown;
                    if (replaying && replayBall) {
                        const auto p = ball.GetLocation();
                        shown = training::Position{p.X, p.Y, p.Z};
                    }
                    if (goalTarget_->follow(replaying, shown)) PlayKnock();
                    scene.solids = training::goalTargetSolids(*goalTarget_, cameraPoint(camera.GetPOV().location));
                }
                dx11Barrier_.submit(std::move(scene));
            } else {
                dx11Barrier_.clear();
            }
            const bool byCanvas = !barrierPaused && (!view || !dx11Barrier_.isReady());
            if (byCanvas) {
                if (goalTarget_ && !goalTarget_->down() && !replaying)
                    drawTargetStandIn(canvas, camera, {goalTarget_->centerX() + goalTarget_->sign() * goalTarget_->spot().x,
                        goalTarget_->sign() * (goalTarget_->plane() + ascend::freestyle::target::faceBehindLine),
                        goalTarget_->spot().z}, goalTarget_->spot().radius);
                if (panelTile_ && !panelTile_->IsLoadedForCanvas()) panelTile_->LoadForCanvas();
                reportBarrier(!panelTile_ || !panelTile_->IsLoadedForCanvas() ? "Canvas atlas unavailable"
                    : !view ? "Canvas without a calibrated camera" : dx11Barrier_.stage(), view ? &*view : nullptr);
                if (panelTile_) {
                    std::optional<Vector> ballCenter;
                    float radius = ballRadius_;
                    if (ball) {
                        ballCenter = ball.GetLocation();
                        const float visualRadius = ball.GetVisualRadius();
                        if (visualRadius > radius * 0.8f && visualRadius < radius * 1.2f) {
                            radius = visualRadius;
                        }
                    }
                    drawBlockers(canvas, camera, {}, nullptr, car, ballCenter, radius, closedGoalPlane_, closedGoalCenterX_,
                                 -fieldSign_, blockerColor_, *panelTile_, customBlockerColor_);
                    if (barrier) drawBlockers(canvas, camera, hole_, keeper, car, ballCenter, radius, goalPlane_, goalCenterX_,
                                 fieldSign_, tint, *panelTile_, customBlockerColor_);
                    if (backboardPanel) {
                        const auto shape = training::backboardPanelOutline(*backboardPanel);
                        drawBlockers(canvas, camera, {}, &shape, car, ballCenter, radius, backboardY,
                                     goalCenterX_, fieldSign_, blockerColor_, *panelTile_, customBlockerColor_);
                    }
                }
            } else reportBarrier(!view ? "paused without a calibrated camera"
                : !dx11Barrier_.isReady() ? "paused while DX11 is unavailable" : "DX11 draw submitted", view ? &*view : nullptr);
        } else {
            reportBarrier("camera unavailable");
            dx11Barrier_.clear();
        }
    } else {
        reportBarrier("applied barrier is off");
        dx11Barrier_.clear();
    }
    if (menuOpen_ || (replaying && !record)) return;
    if (!pausedTraining && !defending && !replaying && !goalSequence
        && progress_.playlist.phase() == training::Phase::shooting
        && training::barrierUp(attemptSettings_.difficulty, attemptSettings_.movingBarrier)
        && attemptSettings_.movingBarrier != training::MovingBarrierMode::realisticKeeper) {
        if (auto camera = gameWrapper->GetCamera()) {
            const auto color = training::resolveBlockerColor(blockerColor_, customBlockerColor_);
            drawOpeningMarker(canvas, camera, hole_, goalPlane_, goalCenterX_, fieldSign_,
                              {static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b), 255});
        }
    }
    if (!pausedTraining && defending && defense_->focused() && defense_->startedAt < 0.f
        && defense_->phase == DefenseSession::Phase::windup && defense_->play.clip) {
        if (auto camera = gameWrapper->GetCamera(); camera && trailAtlas_ && trailAtlas_->IsLoadedForCanvas()) {
            const auto& b = defense_->play.ball.front();
            const bool mirror = defense_->order[defense_->playlist.shot()].mirrored;
            const auto index = defense_->play.clip - defense::recorded::focusedShots;
            drawLaunchGuide(canvas, camera, *trailAtlas_, {mirror ? -b.pos.x : b.pos.x, b.pos.y, b.pos.z},
                {b.vel.x, b.vel.y, b.vel.z}, training::standardRadius, -650.f,
                defense::recorded::focusedGuides[index], mirror);
        }
    }
    if (!pausedTraining && defending && defense_->focused() && defense_->phase != DefenseSession::Phase::result
        && defense_->retryPopupAt != std::chrono::steady_clock::time_point{}) {
        const float age = std::chrono::duration<float>(std::chrono::steady_clock::now() - defense_->retryPopupAt).count();
        if (age >= 0.f && age < 1.12f) {
            constexpr char label[] = "Retry";
            const float enter = std::clamp(age / .21f, 0.f, 1.f);
            const float settle = 1.f - enter;
            const float exit = std::clamp((age - .76f) / .36f, 0.f, 1.f);
            const float alpha = (1.f - settle * settle * settle) * (1.f - exit * exit);
            const float scale = 1.84f * hudScreen.scale * (1.f - .18f * settle * settle + .22f * enter * settle);
            const float x = (hudScreen.width - textSize(label, scale, false, bold).X) * .5f;
            const float y = hudScreen.height * .19f + hudScreen.scale * (12.f * settle * settle - 6.f * exit);
            textAt(label, x + hudScreen.scale, y + 2.f * hudScreen.scale, scale,
                   {0, 0, 0, alpha * 110.f}, false, bold, .14f);
            textAt(label, x, y, scale, {255, 255, 255, alpha * 255.f}, false, bold, .14f);
        }
    }
    if (!pausedTraining && !defending && waitingForInput_) {
        if (auto camera = gameWrapper->GetCamera(); camera && trailAtlas_ && trailAtlas_->IsLoadedForCanvas()) {
            training::perf::Scope profile("drawLaunchGuide");
            const auto start = training::orient(attemptShot_.ball, fieldSign_);
            const auto launch = training::orient(attemptShot_.velocity, fieldSign_);
            drawLaunchGuide(canvas, camera, *trailAtlas_, {start.x, start.y, start.z},
                {launch.x, launch.y, launch.z}, ballRadius_, ball ? ball.GetGravityZ() : -650.f);
        }
    }
    const float scale = hudScreen.scale;
    const float lineHeight = 28 * scale;
    const auto textWidth = [&](const std::string& label, float size = 1.f, bool fixedDigits = false) {
        return layoutTextSize(label, scale * size, fixedDigits).X;
    };
    const auto drawLabel = [&](const std::string& label, float left, float y, float width,
                               bool rightAlign = false, float size = 1.f, bool secondary = false,
                               HudWeight weight = HudWeight::regular) {
        const float textLeft = rightAlign ? left + width - textSize(label, scale * size, false, weight).X - 14 * scale
                                          : left + 14 * scale;
        textAt(label, textLeft, y + lineHeight * .5f, scale * size,
               canvasColor(secondary ? secondaryText : palette.text), false, weight);
    };
    const bool hasTrophy = trophyIcon_ && trophyIcon_->IsLoadedForCanvas();
    const auto drawTrophy = [&](float x, float y, float size) {
        const auto source = trophyIcon_->GetSizeF();
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{x, y});
        canvas.DrawTile(trophyIcon_.get(), size, size, 0, 0, source.X, source.Y,
                        LinearColor{1, 1, 1, 1}, 0, 2);
    };

    if (survival) {
        const auto& heartMask = training::survivalHeartPixels;
        constexpr int columns = 16;
        const float px = std::max(1.4f, 2.05f * scale);
        const float heartW = columns * px;
        const float gap = 9.f * scale;
        const int maxHearts = training::survivalMaxHeartsForTier(attemptSettings_.tier);
        const float totalW = maxHearts * heartW + (maxHearts - 1) * gap;
        const float startX = (screen.X - totalW) * .5f;
        claimCenter(totalW, 76.f * scale);
        const auto nowClock = std::chrono::steady_clock::now();
        float eventT = 1.f;
        const bool hasEvent = progress_.survivalHeartEventUntil > nowClock;
        if (hasEvent) {
            const float rem = std::chrono::duration<float>(progress_.survivalHeartEventUntil - nowClock).count();
            eventT = std::clamp(1.f - rem / .65f, 0.f, 1.f);
        }
        for (int h = 0; h < maxHearts; ++h) {
            const bool filled = h < survivalHearts_;
            float dy = 0.f;
            float dx = 0.f;
            float pScale = 1.f;
            if (hasEvent && !progress_.survivalHeartGained && h == survivalHearts_) {
                dx = std::sin(eventT * 38.f) * 3.2f * (1.f - eventT) * scale;
            } else if (hasEvent && progress_.survivalHeartGained && h == survivalHearts_ - 1) {
                pScale = 1.f + .18f * std::sin(eventT * 3.14159f);
                dy -= 2.5f * std::sin(eventT * 3.14159f) * scale;
            }
            const float curPx = px * pScale;
            const float curW = columns * curPx;
            const float curH = heartMask.size() * curPx;
            const float hx = startX + h * (heartW + gap) + (heartW - curW) * .5f + dx;
            const float hy = 38.f * scale + (heartMask.size() * px - curH) * .5f + dy;
            for (std::size_t r = 0; r < heartMask.size(); ++r) {
                if (!filled) {
                    const auto row = std::string_view{heartMask[r]};
                    const auto first = row.find_first_not_of('.');
                    const auto last = row.find_last_not_of('.');
                    if (first == std::string_view::npos) continue;
                    const bool flash = hasEvent && !progress_.survivalHeartGained && h == survivalHearts_ && eventT < .35f;
                    const auto ink = flash ? LinearColor{255, 140, 140, 255.f * (1.f - eventT / .35f)}
                                           : canvasColor(training::blendColor(palette.panel, palette.secondary, .18f));
                    const auto roundedY = std::round(hy + r * curPx);
                    const auto roundedX = std::round(hx + first * curPx);
                    box(roundedX, roundedY, std::round(hx + (last + 1) * curPx) - roundedX,
                        std::round(hy + (r + 1) * curPx) - roundedY, ink);
                    continue;
                }
                for (int c = 0; c < columns; ++c) {
                    const char cell = heartMask[r][c];
                    if (cell == '.') continue;
                    LinearColor col{24, 18, 24, 240};
                    if (cell != '#') {
                        col = cell == 'W' ? LinearColor{255, 208, 208, 255}
                                              : cell == 'L' ? LinearColor{255, 80, 80, 255}
                                              : cell == 'S' ? LinearColor{196, 0, 0, 255}
                                              : cell == 'D' ? LinearColor{232, 0, 0, 255}
                                                            : LinearColor{255, 0, 0, 255};
                        if (hasEvent && progress_.survivalHeartGained && h == survivalHearts_ - 1)
                            col = LinearColor{255, 224, 130, 255};
                    }
                    box(hx + c * curPx, hy + r * curPx, curPx + .45f, curPx + .45f, col);
                }
            }
        }
    }

    const bool centerClock = !defending && !dailyActive_ && attemptSettings_.mode == 2;
    noticeTop = (survival || centerClock ? 81.f : 30.f) * scale;
    if (centerClock) claimCenter(130.f * scale, noticeTop);
    if (record) {
        const bool goalRecord = attemptSettings_.mode == 1 && !attemptSettings_.benchmark;
        const auto title = goalRecord ? "New Record: " + std::to_string(progress_.goals) + (progress_.goals == 1 ? " goal" : " goals")
            : "New Record: Streak of " + std::to_string(progress_.streak);
        constexpr float labelScale = 1.23f;
        const float iconSize = 31 * scale;
        const float padding = 12 * scale;
        const float iconSpace = hasTrophy ? iconSize + padding : 0.f;
        const float width = 2 * padding + iconSpace + textWidth(title, labelScale);
        const float height = 46 * scale;
        const float left = (screen.X - width) * .5f;
        constexpr training::UiColor gold{.98f, .74f, .28f};
        drawPlate(left, noticeTop, width, height, scale, gold, .18f);
        if (hasTrophy) drawTrophy(left + padding, noticeTop + (height - iconSize) * .5f, iconSize);
        textAt(title, left + padding + iconSpace, noticeTop + height * .5f, labelScale * scale,
               canvasColor(palette.text), false, bold);
        noticeTop += height + 8.f * scale;
        claimCenter(width, noticeTop);
    }
    if ((replaying && !dailyActive_) || (!defending && phase == training::Phase::complete)) return;

    constexpr std::array groundRankNames{
        "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "Supersonic Legend"
    };
    const bool isGround = defending && defense_->kind == DefenseSession::Kind::groundGame;
    const bool isFlow = defending && defense_->kind == DefenseSession::Kind::matchFlow;
    const std::string title = attemptSettings_.benchmark ? std::string{"The Benchmark"} : dailyActive_ ? std::string{"Daily Challenge"}
        : isGround ? std::string{"Ground Game"}
        : isFlow ? std::string{"Offense"}
        : (defending ? std::string{"Defense"} : std::string{attemptSettings_.title()});
    std::string tier;
    const char* reviewReason = nullptr;
    if (attemptSettings_.benchmark) {
        if (benchmarkRun_.step < benchmarkRun_.order.size())
            tier = CurrentBenchmarkResult().name();
    } else if (dailyActive_) {
        tier = progress_.dailyRace ? "Five-drill race" : "Five objectives";
    } else if (isFlow) {
        tier = training::mechanicsTierNames[training::offenseDifficulty(defense_->rankTier)];
        if (defense_->test) reviewReason = "Too little room to choose a first touch";
    } else if (isGround) {
        tier = groundRankNames.at(std::clamp(defense_->rankTier, 0, 7));
    } else if (defending) {
        if (defense_->focused()) {
            tier = defense_->play.clip && defense_->phase == DefenseSession::Phase::result
                ? defense_->play.clip->title : "Focused Defense";
        } else if (defense_->bots) {
            tier = std::string("Live 1v1 - ") + defense::recorded::tierLabels.at(defense_->tier);
        } else {
            const auto slot = defense_->defenseSlot();
            const auto& sc = defense_->play.clip ? *defense_->play.clip
                : defense::recorded::scenarioAt(defense_->tier, slot);
            const bool hideFinish = !defense_->openings.empty() && (slot == 1 || slot == 4)
                && defense_->phase != DefenseSession::Phase::result;
            tier = std::string(defense::recorded::tierLabels.at(std::clamp(defense_->tier, 0, 2)))
                + " - " + (hideFinish ? "Aerials" : sc.title);
            if (defense_->test) reviewReason = "Player too close and facing the attacker";
        }
    } else {
        tier = attemptSettings_.tierLabel();
        if (const auto* trial = activeTrial()) {
            tier = training::developerTrialTier(*trial);
            reviewReason = trial->source;
        }
    }
    const bool showReviewReason = training::developerFeaturesEnabled() && reviewReason && *reviewReason;
    std::string shotLabel;
    if (!training::developerFeaturesEnabled()) {
        // The sharable edition does not show playlist position.
    } else if (dailyActive_) {
        shotLabel = "Shot " + std::to_string(progress_.dailySlotIndex + 1) + "/" + std::to_string(training::dailyChallengeTarget)
            + "  -  " + progress_.dailyShotType;
    } else if (defending) {
        const auto& entry = defense_->order[defense_->playlist.shot()];
        shotLabel = "Shot " + std::to_string(defense_->playlist.shot() + 1) + "/" + std::to_string(defense_->playlist.count());
        if (!defense_->focused() && entry.mirrored) shotLabel += " (Mirrored)";
    } else {
        shotLabel = "Shot " + std::to_string(progress_.playlist.shot() + 1) + "/" + std::to_string(progress_.playlist.count())
            + (attemptSetup_.mirrored ? " (Mirrored)" : "");
    }
    const auto inGameMenuHint = menuHintButton_ ? std::string{"Menu"} : menuHint_.empty() ? std::string{} : "Menu [" + menuHint_ + "]";
    const bool timed = !dailyActive_ && !defending && attemptSettings_.mode == 1;
    const bool timeAttack = !defending && attemptSettings_.mode == 2;
    const bool hasRestartRow = timeAttack || survival;
    // Unlimited has nothing to run out, so its clock counts up.
    const bool playedTimer = !dailyActive_ && !defending && !timed && !hasRestartRow && !attemptSettings_.benchmark;
    const bool warmupTimer = warmup_.active && !dailyActive_ && !timeAttack && !survival;
    const bool showTimerTab = warmupTimer || dailyActive_ || timed || timeAttack || playedTimer;
    const bool showSpeed = showBallSpeed_ && ball
        && (defending ? defense_->startedAt >= 0.f
                      : !waitingForInput_);
    const float speed = showSpeed ? .036f * ball.GetVelocity().magnitude() : 0.f;
    constexpr float titleScale = 1.72f;
    const char* mode = !dailyActive_ && !defending && !attemptSettings_.benchmark && (!warmup_.active || hasRestartRow) ? training::playModeNames.at(attemptSettings_.mode) : nullptr;
    const auto titleIcon = isGround ? hud::Icon::ground : isFlow ? hud::Icon::offense : defending ? hud::Icon::defense
        : attemptSettings_.benchmark && warmup_.active ? hud::Icon::benchmark
        : hud::iconForTarget(attemptSettings_.exerciseIndex());
    const auto drawTitleIcon = [&](float iconLeft, float mid, float size, training::UiColor ink) {
        if (dailyActive_ && hasHudSymbols) {
            iconGlow(iconLeft + size * .5f, mid, size, ink);
            hudSymbol(iconLeft, mid - size * .5f, size, size, 2, 2, ink);
        } else {
            modeIcon(dailyActive_ ? hud::Icon::brand : titleIcon, iconLeft, mid, size, ink);
        }
    };
    const float logoSize = 30.f * scale;
    const float logoSpace = logoSize + 8.f * scale;
    const float headerHeight = (mode ? 2.94f : 2.17f) * lineHeight;
    const char* dailyStatus = nullptr;
    if (dailyActive_) {
        if (defending) {
            if (defense_->phase == DefenseSession::Phase::result) dailyStatus = defense_->message;
            else if (defense_->startedAt < 0.f) dailyStatus = "Move to start";
        } else if (waitingForInput_) dailyStatus = "Move to start";
        else if (goalSequence && progress_.outcome == Outcome::missed) dailyStatus = "Objective incomplete. Retry.";
    }
    const char* defenseStatus = !defending ? nullptr
        : defense_->phase == DefenseSession::Phase::windup
            ? (defense_->startedAt < 0.f ? "Move to start" : "Read the play")
            : defense_->phase == DefenseSession::Phase::result ? defense_->message
            : ((isGround || isFlow) ? "Beat the defender" : "Defend the goal");
    constexpr float shortcutScale = .88f;
    const float bindWidth = std::max(textWidth(inGameMenuHint, shortcutScale),
        hasRestartRow ? textWidth(restartHint_, shortcutScale) : 0.f);
    const bool hasPadBind = menuHintButton_ || (hasRestartRow && restartHintButton_);
    const auto status = dailyActive_ ? dailyStatus : defenseStatus;
    const bool showShootingRate = !defending && !dailyActive_
        && (!attemptSettings_.authoredPack() || attemptSettings_.doubleTaps());

    // Collect the rows first. The panel's height comes from this list, so a mode with
    // an unusual set of rows cannot spill into the clock below it.
    struct Row {
        std::string label, value;
        ImageWrapper* badge = nullptr;
        bool best = false;
    };
    std::vector<Row> rows;
    const int barrier = training::goalSlot(attemptSettings_.difficulty, attemptSettings_.movingBarrier);
    const int fireTier = !defending ? training::streakMilestoneTier(progress_.streak) : 0;
    const auto loaded = [](const std::unique_ptr<ImageWrapper>& image) {
        return image && image->IsLoadedForCanvas() ? image.get() : nullptr;
    };
    const auto goalsText = std::to_string(progress_.goals);
    const auto benchmarkAttempt = std::to_string(progress_.playlist.shot() + 1) + " of " + std::to_string(progress_.playlist.count());
    if (showReviewReason) rows.push_back({defending ? "Flagged:" : "From:", reviewReason});
    if (!defending && !dailyActive_ && attemptAerialSetupName_)
        rows.push_back({"Setup:", attemptAerialSetupName_});
    if (dailyActive_) {
        rows.push_back({"Daily Shot:", std::to_string(progress_.dailySlotIndex + 1) + " / "
            + std::to_string(training::dailyChallengeTarget)});
        rows.push_back({progress_.dailyShotType, ""});
        if (dailyStatus) rows.push_back({"Status:", dailyStatus});
    } else if (defending) {
        rows.push_back({(isGround || isFlow) ? "Goals:" : "Saves:", std::to_string(defense_->saves)});
        if (defense_->focused()) {
            const auto percent = sessionAttempts_ ? std::lround(100. * defense_->saves / sessionAttempts_) : 0L;
            rows.back().value += " / " + std::to_string(sessionAttempts_) + "  (" + std::to_string(percent) + "%)";
            rows.push_back({"Best Streak:", std::to_string(sessionBestStreak_)});
        }
        rows.push_back({"Status:", defenseStatus});
    } else if (attemptSettings_.benchmark) {
        rows.push_back({"Goals:", goalsText});
        rows.push_back({"Streak:", std::to_string(progress_.streak), loaded(benchmarkRun_.recordShown ? trophyIcon_ : hudWarmupIcon_)});
        rows.push_back({"Best Streak:", benchmarkRun_.streakRecord > 0 ? std::to_string(benchmarkRun_.streakRecord) : "--", nullptr, true});
    } else if (timed) {
        rows.push_back({"Goals:", goalsText});
        rows.push_back({"Streak:", std::to_string(progress_.streak), loaded(hudWarmupIcon_)});
        const int best = timedBestGoals_.at(attemptSettings_.exerciseIndex()).at(attemptSettings_.tier);
        rows.push_back({"Your Best:", std::to_string(best) + (best == 1 ? " goal" : " goals"), nullptr, true});
    } else if (timeAttack) {
        const double best = progress_.bestTimeAttackDuration[attemptSettings_.recordTier()][barrier];
        rows.push_back({"Goals:", goalsText});
        rows.push_back({"Your Best:", std::lround(best) > 0 ? clockText(std::round(best)) : "--", nullptr, true});
    } else if (survival) {
        rows.push_back({"Goals:", goalsText});
        rows.push_back({"Your Best:", std::to_string(progress_.bestSurvival[attemptSettings_.recordTier()][barrier]), nullptr, true});
    } else {
        const bool recordStreak = progress_.streakRecords.isRecord(attemptSettings_.recordTier(), attemptSettings_.difficulty,
            attemptSettings_.movingBarrier);
        rows.push_back({"Streak:", std::to_string(progress_.streak)
                + (fireTier >= 1 ? " (Fire " + std::to_string(fireTier) + ")" : ""),
            loaded(recordStreak ? trophyIcon_ : hudWarmupIcon_)});
        rows.push_back({"Your Best:", std::to_string(progress_.bestStreak[attemptSettings_.recordTier()][barrier]), nullptr, true});
    }
    if (showShootingRate)
        rows.push_back({"Shooting %:", sessionAttempts_ > 0
            ? std::to_string(std::lround(100. * progress_.goals / sessionAttempts_)) + "%" : "--"});
    if (showSpeed) rows.push_back({"Ball Speed:", std::to_string(std::lround(speed)) + " km/h"});

    const float bestRowHeight = .65f * lineHeight;
    float width = std::max({214 * scale, textWidth(title, titleScale) + 28 * scale + logoSpace,
        textWidth(tier, .89f) + 28 * scale, bindWidth + (hasPadBind ? 56.f : 28.f) * scale});
    float height = headerHeight + (1.f + hasRestartRow) * lineHeight
        + (warmup_.active || attemptSettings_.benchmark ? warmupStripHeight : 0.f) + 7.f * scale;
    for (const auto& row : rows) {
        height += row.best ? bestRowHeight : lineHeight;
        if (!row.best) width = std::max(width, textWidth(row.label, row.value.empty() ? 1.f : .91f)
            + textWidth(row.value) + (row.value.empty() ? 28.f : 46.f) * scale + (row.badge ? 23.f * scale : 0.f));
    }
    const float timerHeight = 1.65f * lineHeight;
    const float timerJoin = 2.f * scale;
    const bool attachedTimer = showTimerTab && !timeAttack;
    const bool right = training::hudOnRight(hudCorner_);
    hudBox = hudScreen.anchored(width, height + (attachedTimer ? timerHeight - timerJoin : 0.f), !shotLabel.empty());
    const hud::Box panel{hudBox.x, hudBox.y, hudBox.w, height};
    const float left = panel.x, top = panel.y;
    auto frameAccent = palette.accent;
    auto hudOutcome = progress_.outcome;
    if ((hudOutcome == Outcome::ready || hudOutcome == Outcome::running)
        && std::chrono::steady_clock::now() < hudShotResultUntil_) hudOutcome = lastHudShotResult_;
    const bool feedbackGoal = !defending && hudOutcome == Outcome::goal;
    const bool feedbackMiss = !defending && (hudOutcome == Outcome::blocked
        || hudOutcome == Outcome::missed || hudOutcome == Outcome::unexpectedGoal);
    const bool shotFeedback = feedbackGoal || feedbackMiss;
    const auto resultTone = feedbackGoal ? HudPlateTone::goal : feedbackMiss ? HudPlateTone::miss : HudPlateTone::neutral;
    if (shotFeedback)
        frameAccent = feedbackTint(feedbackMiss ? training::blockedBlockerIndex : training::scoredBlockerIndex);
    const auto accent = canvasColor(frameAccent);
    float rowTop = top + headerHeight + lineHeight;
    const float railStroke = 2.f * scale;
    const float railInset = 12.f * scale;
    const auto divider = canvasColor(board::enabled
        ? feedbackGoal ? board::rgb(50, 78, 69) : feedbackMiss ? board::rgb(86, 52, 60)
            : training::blendColor(palette.panel, boardDivider, .6f)
        : training::blendColor(palette.panel, palette.accent, .10f));
    const auto hudNow = std::chrono::steady_clock::now();
    const float frameSeconds = trainingHudLastFrame_ == std::chrono::steady_clock::time_point{} ? 0.f
        : std::clamp(std::chrono::duration<float>(hudNow - trainingHudLastFrame_).count(), 0.f, .25f);
    trainingHudLastFrame_ = hudNow;
    // The one clock this mode runs out on. The shot timer restarts every attempt, so it never counts as ending.
    const bool sessionClock = warmupTimer || timed || timeAttack;
    const float clockRemaining = warmupTimer ? warmup_.remaining : timed ? timedSessionRemaining_
        : timeAttack ? timeAttackRemaining_ : static_cast<float>(std::floor(sessionPlayedSeconds_));
    const hud::Countdown countdown{sessionClock ? clockRemaining : 60.f};
    const hud::ExpandReasons reasons{.paused = pausedTraining, .menuPeek = hudNow < hudPeekUntil_,
                                     .flagPrompt = l3FlagHoldProgress_ > 0.f,
                                     .timeNearlyUp = sessionClock && clockRemaining <= hud::expandWhenRemaining};
    if (reasons.any()) trainingHudOpened_ = hudNow;
    const bool expanded = !hud::minimizeOutsideFreeplay
        || std::chrono::duration<float>(hudNow - trainingHudOpened_).count() < hud::minimizeAfterSeconds;
    const float step = frameSeconds * hud::expansionPerSecond;
    trainingHudExpansion_ += std::clamp((expanded ? 1.f : 0.f) - trainingHudExpansion_, -step, step);
    const hud::Expansion view{trainingHudExpansion_};

    // Minimized: the mode's logo, its clock (or tally), and one line of results.
    const int tally = defending ? defense_->saves : progress_.goals;
    const auto rate = std::to_string(sessionAttempts_ > 0
        ? std::min(100L, std::lround(100. * tally / sessionAttempts_)) : 0L) + "%";
    const auto tallyText = std::to_string(tally) + (defending && !isGround && !isFlow
        ? (tally == 1 ? " save" : " saves") : (tally == 1 ? " goal" : " goals"));
    const auto miniMain = showTimerTab && !timeAttack ? clockText(dailyActive_ ? dailyElapsed_ : clockRemaining) : tallyText;
    const auto miniDetail = dailyActive_ ? "Shot " + std::to_string(progress_.dailySlotIndex + 1) + " of "
            + std::to_string(training::dailyChallengeTarget)
        : defending ? (showTimerTab ? tallyText : std::to_string(sessionAttempts_) + (sessionAttempts_ == 1 ? " try" : " tries"))
            + "  " + rate
        : attemptSettings_.benchmark ? benchmarkAttempt + "  " + rate
        : std::to_string(sessionFirstTryGoals_) + " first try  " + rate;
    // Whole steps keep the plate still while digits change.
    const float miniText = std::ceil(std::max(textWidth(miniMain, 1.16f, true), textWidth(miniDetail, .80f)) / (6.f * scale)) * 6.f * scale;
    const auto mini = hudScreen.anchored(56.f * scale + miniText, 51.f * scale, false);
    const auto plate = hud::lerp(mini, panel, view.plate);
    drawPlate(plate.x, plate.y, plate.w, plate.h, scale, frameAccent,
              shotFeedback ? (light ? .14f : .24f) : (light ? .09f : .17f), 1.f, HudPlate::panel, resultTone);
    const float titleMid = top + 8.f * scale + lineHeight * .5f;
    // One logo travels between both layouts, so the plate is never blank mid-change.
    drawTitleIcon(std::lerp(mini.x + 11.f * scale, left + 14.f * scale, view.plate),
                  std::lerp(mini.y + mini.h * .5f, titleMid, view.plate),
                  std::lerp(27.f * scale, logoSize, view.plate), frameAccent);
    if (view.mini > 0.f) {
        fade = view.mini;
        const float textLeft = mini.x + 46.f * scale;
        textAt(miniMain, textLeft, mini.y + 18.f * scale, 1.16f * scale, canvasColor(palette.text), true);
        textAt(miniDetail, textLeft, mini.y + 36.f * scale, .80f * scale, canvasColor(secondaryText));
    }
    // Panel contents wait for the plate. Center clocks and notices ignore minimizing.
    const auto drawPanel = [&] {
        fade = view.full;
        const auto modeWatermark = dailyActive_ ? HudWatermark::daily : isGround ? HudWatermark::ground
            : isFlow ? HudWatermark::offense : defending ? HudWatermark::defense
            : attemptSettings_.aerial() ? HudWatermark::aerial
            : attemptSettings_.doubleTaps() ? HudWatermark::doubleTaps : HudWatermark::striker;
        watermark(modeWatermark, left, top, width, height);
        box(left + 14.f * scale, top + headerHeight, width - 28.f * scale, scale, divider);
        textAt(title, left + logoSpace + 14.f * scale, titleMid, titleScale * scale, canvasColor(palette.text), false, bold);
        if (mode) {
            const float modeTop = top + 1.20f * lineHeight;
            if (hasHudSymbols) {
                // The Survival heart is full-color art. The other symbols take the HUD's color.
                constexpr training::UiColor untinted{1.f, 1.f, 1.f};
                const float size = 18.f * scale;
                const float mid = modeTop + lineHeight * .5f;
                hudSymbol(left + 14.f * scale, mid - size * .5f, size, size, attemptSettings_.mode, 3,
                          attemptSettings_.mode == 3 ? untinted : frameAccent);
            }
            drawLabel(mode, left + (hasHudSymbols ? 24.f * scale : 0.f), modeTop, width, false, 1.f, false, bold);
        }
        drawLabel(tier, left, top + (mode ? 1.92f : 1.23f) * lineHeight, width, false, .89f, true);
        drawLabel(inGameMenuHint, left, top + headerHeight, width, false, shortcutScale, true);
        // Pad glyphs are drawn from shapes that cannot fade, so they wait for the panel.
        const bool drawGlyphs = fade > .5f;
        const float bindColumn = left + 30.f * scale + bindWidth;
        if (menuHintButton_ && drawGlyphs)
            drawMenuPad(bindColumn - 17.f * scale * shortcutScale, top + headerHeight + lineHeight * .5f, scale * shortcutScale);
        if (hasRestartRow) {
            drawLabel(restartHint_, left, rowTop, width, false, shortcutScale, true);
            if (restartHintButton_ && drawGlyphs) {
                const Vector2F center{bindColumn, rowTop + lineHeight * .5f};
                drawPadGlyph(canvas, center,
                             .82f * scale * shortcutScale, restartHintButton_, playStationGlyphs_, canvasColor(palette.text), accent,
                              stickIcon(restartHintButton_), playStationIcon(restartHintButton_), hudAtlas_.get(), padLabel);
                drawHoldRing(center, scale * shortcutScale, restartShortcutHoldProgress_);
            }
            rowTop += lineHeight;
        }
        const auto drawTarget = [&](Vector2F center) {
            auto ink = accent;
            ink.A *= fade;
            const auto pt = [&](float x, float y) { return Vector2F{center.X + x * scale, center.Y + y * scale}; };
            for (float radius : {7.f, 4.2f}) {
                for (int i = 0; i < 24; ++i) {
                    const float a = -.24f + i * 5.29f / 24.f, b = -.24f + (i + 1) * 5.29f / 24.f;
                    const auto p = [&](float r, float angle) { return pt(r * std::cos(angle), r * std::sin(angle)); };
                    const auto a0 = p(radius - .65f, a), a1 = p(radius + .65f, a);
                    const auto b0 = p(radius - .65f, b), b1 = p(radius + .65f, b);
                    canvas.FillTriangle(a0, a1, b1, ink);
                    canvas.FillTriangle(a0, b1, b0, ink);
                }
            }
            canvas.FillTriangle(pt(-1.f, 0.f), pt(0.f, -1.f), pt(1.f, 0.f), ink);
            canvas.FillTriangle(pt(-1.f, 0.f), pt(0.f, 1.f), pt(1.f, 0.f), ink);
            canvas.SetColor(ink);
            canvas.DrawLine(center, pt(5.6f, -5.6f), 1.5f * scale);
            canvas.FillTriangle(pt(2.8f, -5.6f), pt(7.7f, -7.7f), pt(5.6f, -2.8f), ink);
        };
        for (const auto& row : rows) {
            if (row.best) {
                constexpr float bestScale = .78f;
                const float mid = rowTop + bestRowHeight * .5f - 3.f * scale;
                const auto ink = canvasColor(secondaryText);
                textAt(row.label, left + 14.f * scale, mid, bestScale * scale, ink);
                const float valueWidth = textSize(row.value, bestScale * scale, false, bold).X;
                textAt(row.value, left + width - 14.f * scale - valueWidth, mid, bestScale * scale, ink, false, bold);
                rowTop += bestRowHeight;
                continue;
            }
            box(left + 14.f * scale, rowTop, width - 28.f * scale, scale, divider);
            const bool goals = row.label == "Goals:";
            if (goals) drawTarget({left + 22.f * scale, rowTop + lineHeight * .5f});
            const bool hasValue = !row.value.empty();
            drawLabel(row.label, left + (goals ? 23.f * scale : 0.f), rowTop, width, false,
                      hasValue ? .91f : 1.f, hasValue);
            drawLabel(row.value, left, rowTop, width, true, 1.f, false, bold);
            if (row.badge) {
                const auto source = row.badge->GetSizeF();
                const float size = 19.f * scale;
                canvas.SetColor(255, 255, 255, 255);
                canvas.SetPosition(Vector2F{left + width - textSize(row.value, scale, false, bold).X - 18.f * scale - size,
                                            rowTop + (lineHeight - size) * .5f});
                const bool tintBadge = row.badge != trophyIcon_.get()
                    && (board::enabled || row.badge == hudWarmupIcon_.get());
                const auto tint = tintBadge ? tileColor(frameAccent, fade) : LinearColor{1, 1, 1, fade};
                canvas.DrawTile(row.badge, size, size, 0, 0, source.X, source.Y, tint, 0, 2);
            }
            rowTop += lineHeight;
        }
        if (attemptSettings_.benchmark && !warmup_.active) {
            box(left + 14.f * scale, rowTop, width - 28.f * scale, scale, divider);
            drawBenchmarkStrip(left + 14.f * scale, rowTop + scale, width - 28.f * scale, frameAccent);
        }
        if (warmup_.active) {
            box(left + 14.f * scale, rowTop, width - 28.f * scale, scale, divider);
            drawWarmupStrip(left + 14.f * scale, rowTop + scale, width - 28.f * scale, frameAccent);
        }
    };
    if (view.full > 0.f) drawPanel();
    if (attemptSettings_.benchmark && !warmup_.active && !menuOpen_) {
        training::benchmark::Binds binds;
        {
            std::lock_guard lock(benchmarkMutex_);
            binds = benchmarkHistory_.binds;
        }
        const bool pad = usingController_.load();
        const auto keyLabelFor = [](int keyIdx) -> std::string {
            const int clamped = std::clamp(keyIdx, 0, static_cast<int>(training::menuKeys.size()) - 1);
            return std::string{training::menuKeys.at(clamped)};
        };
        const auto badgeWidth = [&](int keyIdx, int btnIdx, float iconScale) {
            if (pad && btnIdx > 0 && btnIdx < static_cast<int>(training::controllerButtons.size()))
                return (btnIdx == 9 || btnIdx == 10 ? 28.f : 25.f) * iconScale;
            return std::max(21.f * iconScale, layoutTextSize(keyLabelFor(keyIdx), .86f * iconScale).X + 11.f * iconScale);
        };
        const auto drawBindBadge = [&](int keyIdx, int btnIdx, float badgeLeft, float mid, float iconScale) {
            const float bw = badgeWidth(keyIdx, btnIdx, iconScale);
            if (pad && btnIdx > 0 && btnIdx < static_cast<int>(training::controllerButtons.size())) {
                drawPadGlyph(canvas, {badgeLeft + bw * .5f, mid}, .76f * iconScale, btnIdx, playStationGlyphs_,
                             canvasColor(palette.text), canvasColor(palette.accent), stickIcon(btnIdx),
                             playStationIcon(btnIdx), hudAtlas_.get(), padLabel);
                return;
            }
            const auto label = keyLabelFor(keyIdx);
            const float bh = 21.f * iconScale, edge = std::max(1.f, 1.2f * iconScale);
            box(badgeLeft, mid - bh * .5f, bw, bh, canvasColor(board::enabled ? boardDivider
                : training::blendColor(palette.panel, palette.text, .55f)));
            box(badgeLeft + edge, mid - bh * .5f + edge, bw - 2.f * edge, bh - 2.f * edge,
                canvasColor(board::enabled ? board::control
                    : training::blendColor(palette.background, palette.accent, .10f)));
            textAt(label, badgeLeft + (bw - textSize(label, .86f * iconScale, false, bold).X) * .5f,
                   mid, .86f * iconScale, canvasColor(palette.text), false, bold);
        };

        if (benchmarkRun_.introDismissed && benchmarkRun_.introAlpha > 0.f)
            benchmarkRun_.introAlpha = std::max(0.f, benchmarkRun_.introAlpha - frameSeconds * 3.5f);
        if (benchmarkRun_.introAlpha > 0.f) {
            constexpr float introTextScale = .88f;
            const float padX = 14.f * scale, itemGap = 7.f * scale, pairGap = 16.f * scale;
            const float cTextW = textWidth("Count it", introTextScale, false);
            const float dTextW = textWidth("Don't count", introTextScale, false);
            const float cBadgeW = badgeWidth(binds.countKey, binds.countButton, scale);
            const float dBadgeW = badgeWidth(binds.dontKey, binds.dontButton, scale);
            const float introW = 2.f * padX + cTextW + itemGap + cBadgeW + pairGap + dTextW + itemGap + dBadgeW;
            const float introH = 34.f * scale;
            const float introLeft = (screen.X - introW) * .5f;
            const float introTop = announcement_.visible() ? noticeTop + 74.f * scale : noticeTop;
            claimCenter(introW, introTop + introH);
            fade = benchmarkRun_.introAlpha;
            drawPlate(introLeft, introTop, introW, introH, scale, frameAccent, .08f, .92f * fade,
                      HudPlate::panel, HudPlateTone::neutral);
            const float mid = introTop + introH * .5f;
            float x = introLeft + padX;
            textAt("Count it", x, mid, introTextScale * scale, canvasColor(palette.text));
            x += cTextW + itemGap;
            drawBindBadge(binds.countKey, binds.countButton, x, mid, scale);
            x += cBadgeW + pairGap;
            textAt("Don't count", x, mid, introTextScale * scale, canvasColor(palette.text));
            x += dTextW + itemGap;
            drawBindBadge(binds.dontKey, binds.dontButton, x, mid, scale);
            fade = 1.f;
        }

        if (view.full > 0.f) {
            const auto& last = benchmarkRun_.last;
            const bool showCountIt = last.open && !last.made && last.scored;
            const bool showNextHint = benchmarkRun_.hintShown;
            constexpr float hintScale = .82f;
            const float hintH = 30.f * scale;
            const float gapY = 7.f * scale;
            const float gapX = 10.f * scale;
            const float popupTop = training::hudOnBottom(hudCorner_) ? top - gapY - hintH : top + height + gapY;
            float countW = 0.f;
            if (showCountIt) {
                const float badgeS = .90f * scale;
                const float labelW = textWidth("Count it?", hintScale, false);
                const float bW = badgeWidth(binds.countKey, binds.countButton, badgeS);
                countW = 12.f * scale + labelW + 7.f * scale + bW + 10.f * scale;
                fade = view.full;
                drawPlate(left, popupTop, countW, hintH, scale, frameAccent, .06f, .86f * view.full,
                          HudPlate::panel, HudPlateTone::neutral);
                const float mid = popupTop + hintH * .5f;
                textAt("Count it?", left + 12.f * scale, mid, hintScale * scale, canvasColor(palette.text));
                drawBindBadge(binds.countKey, binds.countButton, left + 12.f * scale + labelW + 7.f * scale, mid, badgeS);
            }
            if (showNextHint) {
                const char* nextText = benchmarkRun_.hintRepeat ? "Repeat" : "Next Shot";
                const float nextW = textWidth(nextText, hintScale, false) + 22.f * scale;
                const float rightEdge = left + width - nextW;
                const float nextLeft = showCountIt
                    ? std::max(left + countW + gapX, rightEdge)
                    : (right ? rightEdge : left);
                fade = view.full;
                drawPlate(nextLeft, popupTop, nextW, hintH, scale, frameAccent, .05f, .80f * view.full,
                          HudPlate::panel, HudPlateTone::neutral);
                textAt(nextText, nextLeft + 11.f * scale, popupTop + hintH * .5f, hintScale * scale,
                       canvasColor(secondaryText));
            }
        }
    }
    if (showTimerTab && (timeAttack || view.full > 0.f)) {
        // The Time Attack clock sits at the top center and stays there while the HUD is minimized.
        fade = timeAttack ? 1.f : view.full;
        const auto timerAccent = shotFeedback ? frameAccent : countdown.closing ? closingColor : palette.accent;
        const auto timerTone = !shotFeedback && countdown.closing ? HudPlateTone::miss : resultTone;
        // At zero the clock holds 0:00 while the last shot plays out.
        auto timer = clockText(clockRemaining);
        if (dailyActive_) {
            char text[24];
            const long long totalMs = std::max(0LL, std::llround(dailyElapsed_ * 1000.0));
            std::snprintf(text, sizeof(text), "%lld:%02lld.%03lld", totalMs / 60000, (totalMs / 1000) % 60, totalMs % 1000);
            timer = text;
        }
        const float digitScale = 1.65f * (1.f + .08f * countdown.pulse);
        const float textW = textSize(timer, scale * digitScale, true).X;
        const float timerBody = std::max(110.f * scale, textWidth(timer, 1.65f, true) + (warmupTimer ? 52.f : 28.f) * scale);
        const float timerWidth = timeAttack ? timerBody : timerBody / .87f;
        const float timerLeft = timeAttack ? (screen.X - timerWidth) * .5f : left;
        const float timerTop = timeAttack ? 22.f * scale : top + height - timerJoin;
        const float timerTrim = timerTop + timerHeight - 7.f * scale;
        if (timeAttack) claimCenter(timerWidth, timerTop + timerHeight);
        drawPlate(timerLeft, timerTop, timerWidth, timerHeight, scale, timerAccent,
                  (shotFeedback ? (light ? .17f : .28f) : (light ? .09f : .18f)) + .12f * countdown.pulse,
                   (board::enabled ? 1.f : light ? .98f : .95f) * fade,
                   timeAttack ? HudPlate::timer : HudPlate::angledTimer, timerTone, 1.f + .35f * countdown.pulse);
        if (warmupTimer) modeIcon(hud::Icon::warmup, timerLeft + 10.f * scale, timerTop + timerHeight * .5f, 23.f * scale, timerAccent);
        textAt(timer, timerLeft + (timerBody - textW) * .5f + (warmupTimer ? 10.f * scale : 0.f), timerTop + timerHeight * .5f - 1.f * scale,
               scale * digitScale, canvasColor(palette.text), true);
        const float timedTotal = static_cast<float>(std::max(1, training::clampTimedMinutes(attemptSettings_.timedMinutes) * 60));
        const float fraction = warmupTimer ? std::clamp(warmup_.remaining / (60.f * warmup_.queue[warmup_.index].minutes), 0.f, 1.f)
            : dailyActive_ || playedTimer ? 1.f
            : timed ? std::clamp(timedSessionRemaining_ / timedTotal, 0.f, 1.f)
            : std::clamp(timeAttackRemaining_
                / training::timeAttackRules(attemptSettings_.exercise, attemptSettings_.tier).start, 0.f, 1.f);
        const float trackWidth = timerBody - 2.f * railInset;
        const float trackX = timerLeft + railInset;
        box(trackX, timerTrim, trackWidth, railStroke, canvasColor(board::enabled ? boardDivider
            : training::blendColor(palette.panel, timerAccent, .3f)));
        const float trackFill = trackWidth * fraction;
        const float fillOffset = timeAttack ? (trackWidth - trackFill) * .5f : right ? trackWidth - trackFill : 0.f;
        const auto nowClock = std::chrono::steady_clock::now();
        auto progressTint = canvasColor(timerAccent);
        if (timeAttack && progress_.timeAttackDeltaUntil > nowClock && progress_.timeAttackDeltaAmount != 0.f)
            progressTint = progress_.timeAttackDeltaAmount > 0.f ? LinearColor{72, 224, 133, 255}
                                                                : LinearColor{245, 79, 88, 255};
        box(trackX + fillOffset, timerTrim, trackFill, railStroke, progressTint);
        if (!timeAttack && !dailyActive_ && trackFill > 0.f && fade >= 1.f) {
            const float endX = trackX + fillOffset + (right ? 0.f : trackFill);
            const Vector2F center{endX, timerTrim + railStroke * .5f};
            for (int i = 0; i < 12; ++i) {
                const float a = i * 6.2831853f / 12.f, b = (i + 1) * 6.2831853f / 12.f;
                canvas.FillTriangle(center,
                    Vector2F{center.X + std::cos(a) * railStroke * .5f, center.Y + std::sin(a) * railStroke * .5f},
                    Vector2F{center.X + std::cos(b) * railStroke * .5f, center.Y + std::sin(b) * railStroke * .5f}, progressTint);
            }
        }
        if (timeAttack && progress_.timeAttackDeltaUntil > nowClock && progress_.timeAttackDeltaAmount != 0.f) {
            const float rem = std::chrono::duration<float>(progress_.timeAttackDeltaUntil - nowClock).count();
            const float frac = std::clamp(1.f - rem / 1.35f, 0.f, 1.f);
            const bool gain = progress_.timeAttackDeltaAmount > 0.f;
            const float easeOut = 1.f - (1.f - frac) * (1.f - frac);
            const float fade = frac > .68f ? std::max(0.f, 1.f - (frac - .68f) / .32f) : 1.f;
            const float pop = 1.f + .26f * std::max(0.f, 1.f - frac / .18f);
            const float shake = gain ? std::sin(frac * 10.f) * 2.f * scale
                                     : std::sin(frac * 32.f) * 4.5f * (1.f - frac) * scale;
            const float floatY = -20.f * scale * easeOut;
            char deltaBuf[20];
            const int secs = static_cast<int>(std::lround(std::abs(progress_.timeAttackDeltaAmount)));
            std::snprintf(deltaBuf, sizeof(deltaBuf), gain ? "+%ds" : "-%ds", secs);
            std::string bonusLabel;
            if (gain && (progress_.timeAttackBonusFlags & training::timeAttackCleanBonusFlag))
                bonusLabel = attemptSettings_.doubleTaps() ? "NO BOUNCE" : "FAST SHOT";
            if (gain && (progress_.timeAttackBonusFlags & training::timeAttackPowerBonusFlag))
                bonusLabel += bonusLabel.empty() ? "POWER SHOT" : " + POWER";
            const float pScale = 1.02f * pop;
            constexpr float labelScale = .64f;
            const float pillW = std::max(textWidth(deltaBuf, pScale), textWidth(bonusLabel, labelScale))  + 16.f * scale;
            const float pillH = (bonusLabel.empty() ? .98f : 1.40f) * lineHeight;
            const float pillX = (right ? timerLeft - pillW - 8.f * scale : timerLeft + timerWidth + 8.f * scale) + shake;
            const float pillY = std::max(8.f * scale, timerTop + (timerHeight - pillH) * .5f + floatY);
            const auto resultAccent = gain ? training::UiColor{.28f, .88f, .52f}
                                           : training::UiColor{.96f, .31f, .35f};
            const auto ink = canvasColor(palette.text, 255 * fade);
            const auto chipPoint = [&](float x, float y) {
                constexpr float angle = -.14f;
                x -= pillW * .5f;
                y -= pillH * .5f;
                return Vector2F{pillX + pillW * .5f + x * std::cos(angle) - y * std::sin(angle),
                                pillY + pillH * .5f + x * std::sin(angle) + y * std::cos(angle)};
            };
            const auto a = chipPoint(0, 0), b = chipPoint(pillW, 0);
            const auto c = chipPoint(pillW, pillH), d = chipPoint(0, pillH);
            const auto fill = board::enabled
                ? canvasColor(gain ? board::rgb(22, 56, 42) : board::rgb(66, 29, 31), board::hudOpacity * 255.f * fade)
                : canvasColor(training::blendColor(palette.background, resultAccent, .24f), 240.f * fade);
            canvas.FillTriangle(a, b, c, fill);
            canvas.FillTriangle(a, c, d, fill);
            if constexpr (board::enabled) {
                canvas.SetColor(canvasColor(gain ? board::rgb(60, 156, 101) : board::rgb(176, 74, 72),
                                            board::hudOpacity * 255.f * fade));
                canvas.DrawLine(a, b, scale);
                canvas.DrawLine(b, c, scale);
                canvas.DrawLine(c, d, scale);
                canvas.DrawLine(d, a, scale);
            } else {
                canvas.SetColor(canvasColor(resultAccent, 220.f * fade));
                canvas.DrawLine(d, c, 1.5f * scale);
            }
            const float numberMid = pillY + pillH * (bonusLabel.empty() ? .5f : .35f);
            textAt(deltaBuf, pillX + (pillW - textSize(deltaBuf, pScale * scale, false, bold).X) * .5f,
                   numberMid, pScale * scale, ink, false, bold);
            if (!bonusLabel.empty()) {
                textAt(bonusLabel, pillX + (pillW - textSize(bonusLabel, labelScale * scale).X) * .5f,
                       pillY + pillH * .73f, labelScale * scale, ink);
            }
        }
    }
    if (!shotLabel.empty() && view.full > 0.f) {
        fade = view.full;
        const auto badge = hudScreen.badge(textWidth(shotLabel, .92f) + 28 * scale);
        drawPlate(badge.x, badge.y, badge.w, badge.h, scale, palette.accent, .08f, fade);
        drawLabel(shotLabel, badge.x, badge.y + (badge.h - lineHeight) * .5f, badge.w, false, .92f, true);
    }
    fade = 1.f;

    const float flagProgress = l3FlagHoldProgress_.load();
    if (flagProgress > 0.f) {
        constexpr const char* flagTxt = "Flag Shot";
        const float fw = textWidth(flagTxt, 1.0f) + 62.f * scale;
        const float fh = 40.f * scale;
        const float fx = (screen.X - fw) * .5f;
        const float fy = noticeTop;
        drawPlate(fx, fy, fw, fh, scale, palette.accent, .18f);
        const Vector2F center{fx + 22.f * scale, fy + fh * .5f};
        if (auto* icon = playStationIcon(3); (board::enabled && atlasReady) || (icon && icon->IsLoadedForCanvas())) {
            drawPadGlyph(canvas, center, .82f * scale, 3, true, canvasColor(palette.text), accent,
                          stickIcon(3), icon, hudAtlas_.get(), padLabel);
        } else {
            const float font = .74f * scale;
            textAt("L3", center.X - textSize("L3", font).X * .5f, center.Y, font, canvasColor(palette.text));
        }
        drawHoldRing(center, scale, flagProgress);
        drawLabel(flagTxt, fx + 30.f * scale, fy + (fh - lineHeight) * .5f, fw, false, 1.0f);
        noticeTop += fh + 8.f * scale;
        claimCenter(fw, noticeTop);
    }
}
