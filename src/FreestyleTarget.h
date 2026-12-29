#pragma once

// The target in the goal as a solid thing: painted boards in a bolted metal rim, on a hinge bar against the goal's
// frame. The ball knocks it back flat, as in a shooting gallery. Where it is, its shape, what hits it and what it pays
// are in FreestyleScore.h; its paint is in SolidPS in the shader.

#include "GoalBarrierDx11.h"
#include "FreestyleScore.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace ascend::freestyle::target {

enum class Material { paint, rim, side, back, flatColor, ceramic, rubber, lightRing };

// The hinge it swings on, along one edge of its back: how far half its bar reaches to either side, in radii.
inline constexpr float hingeReach = .7f;
// Which way from its middle the hinge is, across and up. It goes on the part of the goal's frame the target stands
// against, the crossbar or the floor before a post. One clear of them all has it above when high and below when low.
inline std::array<float, 2> hingeSide(Vec spot, float size = radius)
{
    constexpr float touching = clear + 8.f;
    const float reach = std::max(size + touching, size * hingeDrop + 10.f); // Its own width, or as far as its bar.
    if (spot.z + reach >= goalHeight) return {0.f, 1.f};
    if (spot.z - size * 1.2f <= touching) return {0.f, -1.f};
    if (std::abs(spot.x) + reach >= goalHalfWidth) return {spot.x < 0.f ? -1.f : 1.f, 0.f};
    return {0.f, spot.z < goalHeight * .5f ? -1.f : 1.f};
}
// Struck, it is flat after `fallSeconds`, jumps off its stop twice and then lies there. MenuSound's knock keeps to these.
inline constexpr float fallSeconds = .13f, firstBounce = .16f, secondBounce = .1f;

// How far over it has gone, in radians, this long after it was struck.
inline float fallen(float age)
{
    constexpr float flat = 1.5707963f, half = 3.14159265f;
    if (age <= 0.f) return 0.f;
    if (age < fallSeconds) {
        const float t = age / fallSeconds;
        return flat * (.45f * t + .55f * t * t); // Knocked hard, and still gathering speed as it lands.
    }
    float t = age - fallSeconds;
    if (t < firstBounce) return flat - .3f * std::sin(half * t / firstBounce);
    t -= firstBounce;
    return t < secondBounce ? flat - .09f * std::sin(half * t / secondBounce) : flat;
}

namespace detail {

using Float3 = std::array<float, 3>;
inline constexpr float turn = 6.2831853f;

// A point of the object: across, deep and up, in radii. `normal` is in the same axes.
struct Point {
    Float3 at, normal;
};

// Turns about an axis through the origin, by Rodrigues' formula.
inline Float3 rotate(const Float3& v, const Float3& axis, float angle)
{
    const float c = std::cos(angle), s = std::sin(angle);
    const float along = (axis[0] * v[0] + axis[1] * v[1] + axis[2] * v[2]) * (1.f - c);
    return {v[0] * c + (axis[1] * v[2] - axis[2] * v[1]) * s + axis[0] * along,
            v[1] * c + (axis[2] * v[0] - axis[0] * v[2]) * s + axis[1] * along,
            v[2] * c + (axis[0] * v[1] - axis[1] * v[0]) * s + axis[2] * along};
}

// Where a part of it is now: turned about `pivot`, then moved, all in radii, then stood in the goal.
struct Pose {
    Vec middle{};
    Float3 pivot{}, moved{}, axis{0.f, 0.f, 1.f};
    float angle = 0.f, size = radius; // Its radius: the unit every part of it is measured in.

    Float3 world(const Float3& local) const
    {
        const auto r = rotate({local[0] - pivot[0], local[1] - pivot[1], local[2] - pivot[2]}, axis, angle);
        return {middle.x + (r[0] + pivot[0] + moved[0]) * size, middle.y + (r[1] + pivot[1] + moved[1]) * size,
                middle.z + (r[2] + pivot[2] + moved[2]) * size};
    }
};

inline void quad(training::SceneSolid& solid, const Pose& pose, Material material, Point a, Point b, Point c, Point d)
{
    const auto put = [&](const Point& p) {
        solid.triangles.push_back({pose.world(p.at), rotate(p.normal, pose.axis, pose.angle), p.at,
                                   static_cast<float>(material)});
    };
    for (const auto* p : {&a, &b, &c, &a, &c, &d}) put(*p);
}

// Sweeps a straight piece of the profile, from one radius and depth to another, around the axis between two angles.
inline void sweep(training::SceneSolid& solid, const Pose& pose, Material material, float r0, float d0, float r1, float d1,
                  float from, float to, int steps)
{
    float outward = d1 - d0, along = r0 - r1;
    const float length = std::max(1e-6f, std::hypot(outward, along));
    outward /= length;
    along /= length;
    const auto point = [&](float r, float d, float a) {
        return Point{{r * std::cos(a), d, r * std::sin(a)}, {outward * std::cos(a), along, outward * std::sin(a)}};
    };
    for (int i = 0; i < steps; ++i) {
        const float a = from + (to - from) * i / steps, b = from + (to - from) * (i + 1) / steps;
        quad(solid, pose, material, point(r0, d0, a), point(r1, d1, a), point(r1, d1, b), point(r0, d0, b));
    }
}

// Its parts are painted in the order given, so they go farthest first. From inside the net the face and its rim are all
// hidden, and left out so that their edges can't be drawn over the back.
inline training::SceneSolid disc(const Pose& pose, bool fromBehind)
{
    training::SceneSolid solid;
    solid.center = pose.world({0.f, 0.f, 0.f});
    const auto ring = [&](Material material, float r0, float d0, float r1, float d1) {
        sweep(solid, pose, material, r0, d0, r1, d1, 0.f, turn, 48);
    };
    // The pieces of the outline a hit is judged against, from the middle of the face round to the middle of the back.
    const auto edge = [&](Material material, std::size_t from, std::size_t to) {
        ring(material, outline[from][0], outline[from][1], outline[to][0], outline[to][1]);
    };
    const auto front = [&] {
        edge(Material::paint, 0, 1);
        for (std::size_t i = 1; i < 4; ++i) edge(Material::rim, i, i + 1);
    };
    const auto back = [&] {
        edge(Material::back, 6, 7);
        edge(Material::side, 5, 6);
    };
    const auto wall = [&] { edge(Material::side, 4, 5); };
    if (fromBehind) wall(), back();
    else back(), wall(), front();
    return solid;
}

// A thin square rod between two places in the world, `half` as far from its middle line to its sides.
inline training::SceneSolid rod(const Float3& from, const Float3& to, float half, Material material)
{
    training::SceneSolid solid;
    Float3 along{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    const float length = std::max(1.f, std::hypot(along[0], along[1], along[2]));
    for (auto& a : along) a /= length;
    // Two directions square to it and to each other.
    const Float3 across = std::abs(along[0]) > .9f ? Float3{0.f, 1.f, 0.f} : Float3{1.f, 0.f, 0.f};
    const Float3 deep{along[1] * across[2] - along[2] * across[1], along[2] * across[0] - along[0] * across[2],
                      along[0] * across[1] - along[1] * across[0]};
    for (std::size_t i = 0; i < 3; ++i) solid.center[i] = (from[i] + to[i]) * .5f;
    const auto turned = [&](const Float3& v, float sign) { return Float3{v[0] * sign, v[1] * sign, v[2] * sign}; };
    const std::array<Float3, 4> facing{turned(across, 1.f), turned(deep, 1.f), turned(across, -1.f), turned(deep, -1.f)};
    for (std::size_t side = 0; side < 4; ++side) {
        const auto& out = facing[side];
        const auto& next = facing[(side + 1) % 4];
        const auto point = [&](float turn, bool top) {
            const auto& end = top ? to : from;
            // The paint is laid out from a place on the object. The very middle has no direction round it, and draws black.
            return training::SceneVertex{{end[0] + (out[0] + next[0] * turn) * half, end[1] + (out[1] + next[1] * turn) * half,
                                          end[2] + (out[2] + next[2] * turn) * half},
                                         out, {1.f, 0.f, 0.f}, static_cast<float>(material)};
        };
        for (const auto& v : {point(-1.f, false), point(1.f, false), point(1.f, true), point(-1.f, false), point(1.f, true), point(-1.f, true)})
            solid.triangles.push_back(v);
    }
    return solid;
}

// A block fixed to the target, between two corners in radii. It swings with it.
inline void block(training::SceneSolid& solid, const Pose& pose, const Float3& low, const Float3& high)
{
    for (std::size_t axis = 0; axis < 3; ++axis) {
        const std::size_t one = (axis + 1) % 3, two = (axis + 2) % 3;
        for (const bool upper : {false, true}) {
            Float3 normal{};
            normal[axis] = upper ? 1.f : -1.f;
            const auto corner = [&](bool a, bool b) {
                Float3 at{};
                at[axis] = upper ? high[axis] : low[axis];
                at[one] = a ? high[one] : low[one];
                at[two] = b ? high[two] : low[two];
                Point point{at, normal};
                return point;
            };
            quad(solid, pose, Material::rim, corner(false, false), corner(true, false), corner(true, true), corner(false, true));
        }
    }
}

} // namespace detail

// The target and its hinge bar. `down` is how long ago it was struck, while it has been: it swings back
// from where the ball hit it and stays flat. `eye` is where it is seen from.
inline std::vector<training::SceneSolid> model(Vec spot, std::optional<float> down = {}, Vec eye = {}, float size = radius)
{
    using namespace detail;
    std::vector<training::SceneSolid> solids;
    const Vec at = middle(spot, size);
    const auto [sideX, sideZ] = hingeSide(spot, size);
    const Float3 toward{sideX, 0.f, sideZ}, along{-sideZ, 0.f, sideX}; // To the hinge from the middle, and along its bar.
    const float hingeX = at.x + sideX * hingeDrop * size, hingeY = at.y + rear * size, hingeZ = at.z + sideZ * hingeDrop * size;
    const auto barEnd = [&](float end) {
        return Float3{hingeX + along[0] * end * hingeReach * size, hingeY, hingeZ + along[2] * end * hingeReach * size};
    };
    solids.push_back(rod(barEnd(-1.f), barEnd(1.f), 4.f, Material::rim));

    Pose pose{at};
    pose.size = size;
    pose.pivot = {toward[0] * hingeDrop, rear, toward[2] * hingeDrop};
    pose.axis = along;
    pose.angle = down ? -fallen(*down) : 0.f; // The edge away from the hinge goes back, into the net.
    // Which side of the face it is seen from, however far over it has gone.
    const auto front = rotate({0.f, -1.f, 0.f}, pose.axis, pose.angle);
    const auto painted = pose.world({0.f, face, 0.f});
    const bool fromBehind = front[0] * (eye.x - painted[0]) + front[1] * (eye.y - painted[1]) + front[2] * (eye.z - painted[2]) <= 0.f;

    // The two knuckles that hold it to the bar, at its rim, go behind it or in front of it.
    training::SceneSolid knuckles;
    for (const float x : {-.45f, .45f}) {
        // A corner, so far along the bar and so far from the middle toward it.
        const auto corner = [&](float a, float out, float deep) {
            return Float3{along[0] * a + toward[0] * out, deep, along[2] * a + toward[2] * out};
        };
        const auto one = corner(x - .07f, .9f, rear - .09f), two = corner(x + .07f, hingeDrop + .045f, rear + .045f);
        block(knuckles, pose, {std::min(one[0], two[0]), one[1], std::min(one[2], two[2])},
              {std::max(one[0], two[0]), two[1], std::max(one[2], two[2])});
    }
    auto target = disc(pose, fromBehind);
    if (fromBehind) target.triangles.insert(target.triangles.end(), knuckles.triangles.begin(), knuckles.triangles.end());
    else target.triangles.insert(target.triangles.begin(), knuckles.triangles.begin(), knuckles.triangles.end());
    if (down) target.flash = .8f * std::clamp(1.f - *down / .12f, 0.f, 1.f);
    solids.push_back(std::move(target));
    return solids;
}

} // namespace ascend::freestyle::target
