#pragma once

// The menu's fallback when a mechanic's recorded clip cannot play: Sensei's simulated run drawn with a
// simple car and ball. The stick and button overlay is shared with the clips.

#include "MechanicsLabTrack.h"

#include "imgui.h"
#include "imgui_internal.h"

namespace ascend::lab::stage {

struct Look {
    ImVec4 background, panel, accent, text, secondary;
    bool light = false;
};

inline ImVec4 mix(ImVec4 a, ImVec4 b, float t, float alpha = 1.f)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, alpha};
}
inline ImU32 ink(ImVec4 c, float alpha = 1.f) { c.w = alpha; return ImGui::ColorConvertFloat4ToU32(c); }

// Shows only part of a long flight, so a small preview still has something happening in it.
inline float loopLength(Drill drill) { return std::min(demo::duration(drill), recorded(drill) ? 8.f : 3.4f); }

// Every clip starts this long before the run does.
inline constexpr float clipLead = .4f;

class View {
public:
    View(ImVec2 min, ImVec2 max, Vec target, float distance, float side, float middle) : target_(target)
    {
        center_ = {(min.x + max.x) * .5f, min.y + (max.y - min.y) * middle};
        focal_ = (max.y - min.y) * 1.55f;
        // From the side and a little ahead: pitch, roll and travel all stay readable.
        const Vec back = unit({side, -.50f, .34f});
        eye_ = target + back * distance;
        forward_ = back * -1.f;
        right_ = unit(cross({0.f, 0.f, 1.f}, forward_));
        up_ = cross(forward_, right_);
    }
    float depth(Vec p) const { return dot(p - eye_, forward_); }
    ImVec2 at(Vec p) const
    {
        const Vec v = p - eye_;
        const float z = std::max(20.f, dot(v, forward_));
        return {center_.x + dot(v, right_) / z * focal_, center_.y - dot(v, up_) / z * focal_};
    }
    Vec eye() const { return eye_; }

private:
    ImVec2 center_;
    float focal_;
    Vec target_, eye_{}, forward_{}, right_{}, up_{};
};

// One convex block: eight corners in car space, lit by a fixed light.
inline void block(ImDrawList& draw, const View& view, const demo::Pose& pose, const std::array<Vec, 8>& corners, ImVec4 tint, ImVec4 shade)
{
    static constexpr int faces[6][4]{{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    std::array<Vec, 8> world;
    Vec middle{};
    for (int i = 0; i < 8; ++i) {
        world[i] = pose.position + demo::rotate(pose.rotation, corners[i]);
        middle = middle + world[i] * .125f;
    }
    const Vec sun = unit({.35f, -.45f, .85f});
    for (const auto& f : faces) {
        const Vec a = world[f[0]], b = world[f[1]], c = world[f[2]], d = world[f[3]];
        Vec normal = unit(cross(b - a, d - a));
        const Vec face = (a + b + c + d) * .25f;
        if (dot(normal, face - middle) < 0.f) normal = normal * -1.f;
        if (dot(normal, view.eye() - face) <= 0.f) continue;
        const float light = .30f + .70f * std::max(0.f, dot(normal, sun));
        const ImVec2 quad[4]{view.at(a), view.at(b), view.at(c), view.at(d)};
        draw.AddConvexPolyFilled(quad, 4, ink(mix(shade, tint, light)));
        draw.AddPolyline(quad, 4, ink(mix(shade, tint, light * .6f), .9f), true, 1.f);
    }
}

// x forward, y right, z up. `taper` narrows the top, which is what makes the cabin read as a cabin.
inline std::array<Vec, 8> box(Vec low, Vec high, float taperFront = 0.f, float taperBack = 0.f, float taperSide = 0.f)
{
    std::array<Vec, 8> c;
    for (int i = 0; i < 8; ++i) {
        const bool top = i & 1, right = i & 2, front = i & 4;
        c[i] = {front ? high.x - (top ? taperFront : 0.f) : low.x + (top ? taperBack : 0.f),
                right ? high.y - (top ? taperSide : 0.f) : low.y + (top ? taperSide : 0.f), top ? high.z : low.z};
    }
    return c;
}

// The stick and the held buttons, in the lower left corner of a preview.
inline void inputs(ImDrawList& out, ImVec2 min, ImVec2 max, const demo::Pose& pose, const Look& look)
{
    const float radius = std::min(34.f, (max.y - min.y) * .13f);
    const ImVec2 gate{min.x + radius + 16.f, max.y - radius - 16.f};
    out.AddCircleFilled(gate, radius, ink(mix(look.background, {0.f, 0.f, 0.f, 1.f}, .35f), .85f), 32);
    out.AddCircle(gate, radius, ink(mix(look.panel, look.text, .5f)), 32, 1.5f);
    const ImVec2 stick{gate.x + pose.stickX * radius * .62f, gate.y - pose.stickY * radius * .62f};
    out.AddLine(gate, stick, ink(look.accent, .6f), 3.f);
    out.AddCircleFilled(stick, radius * .34f, ink(look.accent), 24);
    float x = gate.x + radius + 14.f;
    const auto pill = [&](const char* name, bool held) {
        const auto size = ImGui::CalcTextSize(name);
        const ImVec2 a{x, gate.y - size.y * .5f - 5.f}, b{x + size.x + 20.f, gate.y + size.y * .5f + 5.f};
        out.AddRectFilled(a, b, ink(held ? look.accent : mix(look.background, look.panel, .6f), held ? 1.f : .85f), 6.f);
        if (!held) out.AddRect(a, b, ink(mix(look.panel, look.text, .30f)), 6.f);
        const bool bright = .299f * look.accent.x + .587f * look.accent.y + .114f * look.accent.z > .5f;
        out.AddText({a.x + 10.f, a.y + 5.f}, held ? (bright ? IM_COL32(12, 16, 24, 255) : IM_COL32(255, 255, 255, 255)) : ink(look.text), name);
        x = b.x + 7.f;
    };
    pill("Jump", pose.jump);
    pill("Air roll", pose.roll != 0);
    pill("Boost", pose.boost);
}

// Draws `drill` at `seconds` into the rectangle. `controls` adds the stick and the held buttons.
inline void draw(ImDrawList& out, ImVec2 min, ImVec2 max, Drill drill, float seconds, const Look& look, bool controls, float zoom = 1.f)
{
    out.PushClipRect(min, max, true);
    const int first = out.VtxBuffer.Size;
    out.AddRectFilled(min, max, IM_COL32_WHITE, 8.f);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(&out, first, out.VtxBuffer.Size, min, {min.x, max.y},
        ink(mix(look.background, look.accent, .10f)), ink(mix(look.background, look.panel, .55f)));

    const auto pose = demo::sample(drill, seconds);
    // Averaging the path steadies the camera, so jumps and flips move the car and not the view.
    Vec target{};
    for (int i = -4; i <= 4; ++i) target = target + demo::sample(drill, std::max(0.f, seconds + i * .07f)).position * (1.f / 9.f);
    target.z = std::max(44.f, target.z - 12.f);
    const View view(min, max, target, 560.f / zoom, -1.f, controls ? .46f : .56f);

    const bool high = target.z > 700.f;
    const auto gridInk = mix(look.panel, look.text, .40f);
    constexpr float cell = 180.f;
    const float gx = std::floor(target.x / cell) * cell, gy = std::floor(target.y / cell) * cell;
    if (!high) for (int i = -7; i <= 7; ++i) {
        const float fade = .34f * (1.f - std::abs(i) / 8.f);
        const auto line = [&](Vec a, Vec b) {
            if (view.depth(a) > 40.f && view.depth(b) > 40.f) out.AddLine(view.at(a), view.at(b), ink(gridInk, fade), 1.f);
        };
        line({gx + i * cell, gy - 4.f * cell, 0.f}, {gx + i * cell, gy + 4.f * cell, 0.f});
        line({gx - 4.f * cell, gy + i * cell, 0.f}, {gx + 4.f * cell, gy + i * cell, 0.f});
    }
    if (high) for (const auto& gate : route(drill)) {
        const auto ring = gate.center;
        const auto ringRadius = gate.radius;
        if (std::abs(ring.y - target.y) > 900.f) continue;
        ImVec2 points[40];
        for (int i = 0; i < 40; ++i)
            points[i] = view.at({ring.x + std::cos(6.2831853f * i / 40) * ringRadius * .55f, ring.y, ring.z + std::sin(6.2831853f * i / 40) * ringRadius * .55f});
        out.AddPolyline(points, 40, ink(look.accent, .75f), true, 2.f);
    }
    if (!high) {
        ImVec2 shadow[20];
        const float lift = std::clamp(pose.position.z / 500.f, 0.f, 1.f);
        for (int i = 0; i < 20; ++i)
            shadow[i] = view.at({pose.position.x + std::cos(6.2831853f * i / 20) * 46.f, pose.position.y + std::sin(6.2831853f * i / 20) * 58.f, 0.f});
        out.AddConvexPolyFilled(shadow, 20, IM_COL32(0, 0, 0, static_cast<int>(110 * (1.f - lift))));
    }
    // The path of the last moment.
    auto last = view.at(pose.position);
    for (int i = 1; i <= 14 && seconds - i * .035f > 0.f; ++i) {
        const auto next = view.at(demo::sample(drill, seconds - i * .035f).position);
        out.AddLine(last, next, ink(look.accent, .42f * (1.f - i / 15.f)), 2.5f);
        last = next;
    }

    if (rules(drill).ball) {
        const auto at = view.at(pose.ball);
        const float radius = 92.75f / std::max(60.f, view.depth(pose.ball)) * (max.y - min.y) * 1.55f;
        out.AddCircleFilled(at, radius, ink(mix(look.background, look.text, .42f)), 40);
        out.AddCircleFilled({at.x - radius * .18f, at.y - radius * .22f}, radius * .74f, ink(mix(look.background, look.text, .62f)), 40);
        out.AddCircle(at, radius, ink(mix(look.background, look.text, .80f)), 40, 1.5f);
    }
    // The car, far parts first.
    struct Part { std::array<Vec, 8> corners; Vec middle; ImVec4 tint; };
    const auto dark = ImVec4{.10f, .11f, .14f, 1.f};
    const auto paint = look.light ? mix(look.accent, {1.f, 1.f, 1.f, 1.f}, .10f) : look.accent;
    std::vector<Part> parts;
    const auto add = [&](std::array<Vec, 8> corners, ImVec4 tint) {
        Vec m{};
        for (const auto& c : corners) m = m + c * .125f;
        parts.push_back({corners, m, tint});
    };
    for (const float x : {-34.f, 47.f}) for (const float y : {-1.f, 1.f})
        add(box({x - 16.f, y * 38.f - 7.f, -17.f}, {x + 16.f, y * 38.f + 7.f, 15.f}, 6.f, 6.f), dark);
    add(box({-46.f, -35.f, -7.f}, {12.f, 35.f, 16.f}, 0.f, 4.f, 2.f), paint);
    add(box({12.f, -35.f, -7.f}, {74.f, 35.f, 13.f}, 14.f, 0.f, 4.f), mix(paint, {1.f, 1.f, 1.f, 1.f}, .22f));
    add(box({-34.f, -29.f, 16.f}, {22.f, 29.f, 38.f}, 20.f, 12.f, 7.f), mix({1.f, 1.f, 1.f, 1.f}, paint, .22f));
    std::ranges::sort(parts, std::greater{}, [&](const Part& p) { return view.depth(pose.position + demo::rotate(pose.rotation, p.middle)); });
    if (pose.boost) {
        const auto at = [&](Vec local) { return view.at(pose.position + demo::rotate(pose.rotation, local)); };
        const float flicker = .82f + .18f * std::sin(seconds * 70.f);
        out.AddTriangleFilled(at({-46.f, -15.f, 4.f}), at({-46.f, 15.f, 4.f}), at({-46.f - 95.f * flicker, 0.f, 4.f}), ink({1.f, .62f, .20f, 1.f}, .80f));
        out.AddTriangleFilled(at({-46.f, -7.f, 4.f}), at({-46.f, 7.f, 4.f}), at({-46.f - 52.f * flicker, 0.f, 4.f}), ink({1.f, .93f, .72f, 1.f}, .95f));
    }
    for (const auto& part : parts) block(out, view, pose, part.corners, part.tint, mix(look.background, {0.f, 0.f, 0.f, 1.f}, .55f));

    if (controls) inputs(out, min, max, pose, look);
    out.PopClipRect();
}

} // namespace ascend::lab::stage
