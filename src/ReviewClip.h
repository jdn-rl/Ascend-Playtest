#pragma once
// A few seconds of a recorded match, played back in the menu: the cars, the ball and the arena in 3D, from a camera
// that stays behind the player's own side so their goal is always the near one. Draws into any ImGui list, with no
// game code, so the Ascend app shows the same thing.

// Windows' headers leave these behind as empty words.
#pragma push_macro("near")
#pragma push_macro("far")
#undef near
#undef far

#include "MatchTrack.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <condition_variable>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

namespace ascend::review {

using replays::BodyState;
using replays::MatchTrack;
using replays::Vec3;

inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 unit(Vec3 a) { const float l = replays::length(a); return l > 1e-5f ? a * (1.f / l) : Vec3{1.f, 0.f, 0.f}; }
inline ImVec4 blended(ImVec4 a, ImVec4 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}; }
inline ImU32 inked(ImVec4 c, float alpha = 1.f) { c.w *= alpha; return ImGui::ColorConvertFloat4ToU32(c); }

inline constexpr float clipBefore = 10.f, clipAfter = 3.f; // Seconds around the marked moment.
inline const ImVec4 blueTeam{.20f, .50f, 1.f, 1.f}, orangeTeam{1.f, .50f, .12f, 1.f};
inline ImVec4 teamColor(int team) { return team ? orangeTeam : blueTeam; }

class Clip {
public:
    struct Actor {
        struct Key { float t = 0.f; BodyState state; };
        std::string name;
        int team = 0;
        bool me = false;
        std::vector<Key> keys;    // Only the frames that brought something new.
        std::vector<float> boost; // One for each frame of the clip.
        std::vector<char> burning;
    };
    struct Mark { float t = 0.f; int team = 0; std::string who; Vec3 at; };

    float start = 0.f, length = 0.f, moment = 0.f; // The match's own seconds at the first frame; the rest from there.
    int side = 0;                                  // The team whose goal is near.
    std::vector<Actor> cars;
    Actor ball;
    std::vector<Mark> goals, touches, demos;
    std::vector<float> times;
    std::vector<int> clocks;
    std::vector<std::array<int, 2>> scores;

    Clip() = default;
    // `frame` is the marked moment and `player` whose play it was.
    Clip(const MatchTrack& track, int frame, const std::string& player, float before = clipBefore, float after = clipAfter)
    {
        if (track.players.empty() || track.frames() < 2) return;
        frame = std::clamp(frame, 0, track.frames() - 1);
        const int from = track.offset(frame, -before), to = track.offset(frame, after);
        start = track.time[static_cast<std::size_t>(from)];
        length = track.time[static_cast<std::size_t>(to)] - start;
        moment = track.time[static_cast<std::size_t>(frame)] - start;
        const int me = track.find(player);
        side = me >= 0 ? track.players[static_cast<std::size_t>(me)].team : 0;
        const int early = std::max(0, from - 20), late = std::min(track.frames() - 1, to + 20);
        const auto read = [&](Actor& actor, const std::vector<BodyState>& states) {
            for (int f = early; f <= late; ++f) {
                const auto& state = states[static_cast<std::size_t>(f)];
                const bool same = !actor.keys.empty() && actor.keys.back().state.here == state.here
                    && (!state.here || (state.at.x == actor.keys.back().state.at.x && state.at.y == actor.keys.back().state.at.y
                        && state.at.z == actor.keys.back().state.at.z && state.forward.x == actor.keys.back().state.forward.x
                        && state.up.y == actor.keys.back().state.up.y));
                if (!same) actor.keys.push_back({track.time[static_cast<std::size_t>(f)] - start, state});
            }
            for (int f = from; f <= to; ++f) {
                actor.boost.push_back(states[static_cast<std::size_t>(f)].boost);
                const auto at = [&](int i) { return states[static_cast<std::size_t>(std::clamp(i, early, late))].boost; };
                actor.burning.push_back(states[static_cast<std::size_t>(f)].here && (at(f) < at(f - 1) - .2f || at(f + 1) < at(f) - .2f));
            }
        };
        for (int f = from; f <= to; ++f) {
            times.push_back(track.time[static_cast<std::size_t>(f)] - start);
            clocks.push_back(track.clock[static_cast<std::size_t>(f)]);
            std::array<int, 2> score{};
            for (const auto& goal : track.goals) if (goal.frame <= f && (goal.team == 0 || goal.team == 1)) ++score[static_cast<std::size_t>(goal.team)];
            scores.push_back(score);
        }
        for (const auto& one : track.players) {
            Actor car;
            car.name = one.name;
            car.team = one.team;
            car.me = me >= 0 && &one == &track.players[static_cast<std::size_t>(me)];
            read(car, one.states);
            if (std::ranges::any_of(car.keys, [](const auto& key) { return key.state.here; })) cars.push_back(std::move(car));
        }
        read(ball, track.ball);
        for (const auto& goal : track.goals)
            if (goal.frame >= from && goal.frame <= to)
                goals.push_back({track.time[static_cast<std::size_t>(goal.frame)] - start, goal.team, goal.player, track.ballAt(std::max(0, goal.frame - 1)).at});
        for (const auto& touch : track.touches)
            if (touch.frame >= from && touch.frame <= to)
                touches.push_back({track.time[static_cast<std::size_t>(touch.frame)] - start, track.players[static_cast<std::size_t>(touch.player)].team, {}, track.ballAt(touch.frame).at});
        for (const auto& demo : track.demos)
            if (demo.frame >= from && demo.frame <= to) {
                const auto& one = track.players[static_cast<std::size_t>(demo.player)];
                demos.push_back({track.time[static_cast<std::size_t>(demo.frame)] - start, one.team, demo.player == me ? "You" : one.name,
                                 one.states[static_cast<std::size_t>(std::max(0, demo.frame - 1))].at});
            }
        film();
    }

    bool ready() const { return length > .5f && !cars.empty(); }
    std::size_t frameAt(float t) const
    {
        const auto at = std::ranges::lower_bound(times, t);
        return std::min<std::size_t>(static_cast<std::size_t>(at - times.begin()), times.size() - 1);
    }

    // Between two updates the body follows a curve through both, leaving each at its own speed.
    static BodyState sample(const Actor& actor, float t)
    {
        const auto next = std::ranges::upper_bound(actor.keys, t, {}, &Actor::Key::t);
        if (next == actor.keys.begin()) return actor.keys.empty() ? BodyState{} : actor.keys.front().state;
        const auto& a = *(next - 1);
        if (next == actor.keys.end() || !a.state.here || !next->state.here) return a.state;
        const auto& b = *next;
        float gap = b.t - a.t, from = a.t;
        if (gap <= 0.f) return b.state;
        const float moved = replays::distance(a.state.at, b.state.at);
        if (moved > 6200.f * gap + 150.f) return a.state; // Put somewhere else.
        const bool rested = gap > .3f; // It stood still, then moved off.
        if (rested) from = b.t - .1f, gap = .1f;
        if (t <= from) return a.state;
        const float k = (t - from) / gap, k2 = k * k, k3 = k2 * k;
        BodyState out = b.state;
        const auto mix = [k](Vec3 x, Vec3 y) { return x * (1.f - k) + y * k; };
        out.at = rested || moved < 2.f ? mix(a.state.at, b.state.at)
            : a.state.at * (2 * k3 - 3 * k2 + 1) + a.state.speed * (gap * (k3 - 2 * k2 + k)) + b.state.at * (3 * k2 - 2 * k3) + b.state.speed * (gap * (k3 - k2));
        out.forward = unit(mix(a.state.forward, b.state.forward));
        const auto up = mix(a.state.up, b.state.up);
        out.up = unit(up - out.forward * replays::dot(up, out.forward));
        out.boost = a.state.boost + (b.state.boost - a.state.boost) * k;
        return out;
    }

    void draw(ImDrawList& list, ImVec2 min, ImVec2 max, float t, ImVec4 backdrop, ImVec4 accent) const;

private:
    struct Shot { Vec3 target; float distance = 4000.f; };
    std::vector<Shot> shots_; // Where the camera is, thirty times a second.
    static constexpr float shotStep = 1.f / 30.f, pitch = .56f, yaw = .20f; // Radians. A little to one side, so depth reads.

    float facing() const { return side ? -1.f : 1.f; }
    Vec3 look() const { return {std::sin(yaw) * std::cos(pitch) * facing(), std::cos(yaw) * std::cos(pitch) * facing(), -std::sin(pitch)}; }

    static constexpr float wide = .81f, middle = .53f, shape = .5625f; // Focal length and centre, in widths and heights; 16 by 9.

    // Whether a point is well inside the picture.
    bool framed(const Shot& shot, Vec3 p) const
    {
        const auto forward = look(), right = unit(cross({0.f, 0.f, 1.f}, forward)), up = cross(forward, right);
        const auto v = p - (shot.target - forward * shot.distance);
        const float z = replays::dot(v, forward);
        if (z < 500.f) return false;
        const float x = std::abs(replays::dot(v, right)) / z * wide, y = middle * shape - replays::dot(v, up) / z * wide;
        return x < .435f && y > .165f * shape && y < .90f * shape;
    }
    // The player and the ball are always in the picture, and whoever is near the play when there is room.
    void film()
    {
        const auto forward = look(), right = unit(cross({0.f, 0.f, 1.f}, forward)), up = cross(forward, right);
        std::vector<Shot> raw;
        std::vector<std::vector<Vec3>> musts;
        for (float t = 0.f; t <= length + shotStep; t += shotStep) {
            std::vector<Vec3> seen, must;
            const auto ballAt = sample(ball, t);
            BodyState self;
            for (const auto& car : cars) if (car.me) self = sample(car, t);
            if (ballAt.here) must.push_back(ballAt.at);
            if (self.here) must.push_back(self.at);
            seen = must;
            for (const auto& car : cars) {
                const auto state = sample(car, t);
                if (!state.here || car.me) continue;
                const float near = std::min(ballAt.here ? replays::distance(state.at, ballAt.at) : 1e9f, self.here ? replays::distance(state.at, self.at) : 1e9f);
                if (near < 2600.f || must.empty()) seen.push_back(state.at);
            }
            musts.push_back(must);
            if (seen.empty()) { raw.push_back(raw.empty() ? Shot{} : raw.back()); continue; }
            float left = 1e9f, most = -1e9f, low = 1e9f, high = -1e9f, deep = 0.f;
            for (const auto& p : seen) {
                left = std::min(left, replays::dot(p, right)), most = std::max(most, replays::dot(p, right));
                low = std::min(low, replays::dot(p, up)), high = std::max(high, replays::dot(p, up));
                deep += replays::dot(p, forward) / static_cast<float>(seen.size());
            }
            Shot shot{right * ((left + most) * .5f) + up * ((low + high) * .5f) + forward * deep, 2700.f};
            while (shot.distance < 12000.f && !std::ranges::all_of(seen, [&](Vec3 p) { return framed(shot, p); })) shot.distance *= 1.05f;
            raw.push_back(shot);
        }
        // Smoothed far enough that it never feels steered, then pulled back wherever that lost somebody, and smoothed again.
        const auto count = static_cast<int>(raw.size());
        const auto at = [count](auto& list, int i) -> auto& { return list[static_cast<std::size_t>(std::clamp(i, 0, count - 1))]; };
        const auto smooth = [&](std::vector<Shot>& list, bool targets) {
            auto wider = list;
            for (int i = 0; i < count; ++i) for (int k = -22; k <= 22; ++k) at(wider, i).distance = std::max(at(wider, i).distance, at(list, i + k).distance);
            for (int i = 0; i < count; ++i) {
                Shot sum{{}, 0.f};
                float all = 0.f;
                for (int k = -30; k <= 30; ++k) {
                    const float weight = std::exp(-static_cast<float>(k * k) / 300.f);
                    sum.target = sum.target + at(wider, i + k).target * weight;
                    sum.distance += at(wider, i + k).distance * weight;
                    all += weight;
                }
                if (targets) at(list, i).target = sum.target * (1.f / all);
                at(list, i).distance = sum.distance / all;
            }
        };
        shots_ = raw;
        smooth(shots_, true);
        for (int i = 0; i < count; ++i) {
            auto& shot = at(shots_, i);
            while (shot.distance < 12000.f && !std::ranges::all_of(at(musts, i), [&](Vec3 p) { return framed(shot, p); })) shot.distance *= 1.03f;
        }
        smooth(shots_, false);
    }
};

namespace scene {

struct View {
    ImVec2 centre;
    float focal = 1.f;
    Vec3 eye, forward, right, up;
    static constexpr float nearest = 60.f;
    float depth(Vec3 p) const { return replays::dot(p - eye, forward); }
    ImVec2 at(Vec3 p) const
    {
        const auto v = p - eye;
        const float z = std::max(nearest, replays::dot(v, forward));
        return {centre.x + replays::dot(v, right) / z * focal, centre.y - replays::dot(v, up) / z * focal};
    }
};

struct Brush {
    ImDrawList& list;
    const View& view;

    struct Point { Vec3 at; ImVec4 color; };
    // Cut where it would pass behind the camera. Colors run from corner to corner.
    void fill(std::initializer_list<Point> corners) const
    {
        std::array<Point, 12> kept;
        std::size_t count = 0;
        const auto* all = corners.begin();
        for (std::size_t i = 0; i < corners.size(); ++i) {
            const auto &a = all[i], &b = all[(i + 1) % corners.size()];
            const float da = view.depth(a.at) - View::nearest, db = view.depth(b.at) - View::nearest;
            if (da >= 0.f && count < kept.size()) kept[count++] = a;
            if ((da >= 0.f) != (db >= 0.f) && count < kept.size()) {
                const float k = da / (da - db);
                kept[count++] = {a.at + (b.at - a.at) * k, blended(a.color, b.color, k)};
            }
        }
        if (count < 3) return;
        list.PrimReserve(static_cast<int>(count - 2) * 3, static_cast<int>(count));
        const auto first = list._VtxCurrentIdx;
        const auto white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
        for (std::size_t i = 0; i < count; ++i) list.PrimWriteVtx(view.at(kept[i].at), white, inked(kept[i].color));
        for (std::size_t i = 2; i < count; ++i) {
            list.PrimWriteIdx(static_cast<ImDrawIdx>(first));
            list.PrimWriteIdx(static_cast<ImDrawIdx>(first + i - 1));
            list.PrimWriteIdx(static_cast<ImDrawIdx>(first + i));
        }
    }
    void fill(Vec3 a, Vec3 b, Vec3 c, Vec3 d, ImVec4 color) const { fill({{a, color}, {b, color}, {c, color}, {d, color}}); }
    void line(Vec3 a, Vec3 b, ImVec4 color, float width) const
    {
        const float da = view.depth(a) - View::nearest, db = view.depth(b) - View::nearest;
        if (da < 0.f && db < 0.f) return;
        if (da < 0.f) a = a + (b - a) * (da / (da - db));
        else if (db < 0.f) b = b + (a - b) * (db / (db - da));
        list.AddLine(view.at(a), view.at(b), inked(color), width);
    }
    // One soft band through all the points, narrowing and fading as told. Widths are in pixels.
    struct Bead { Vec3 at; ImVec4 color; float width; };
    void ribbon(const std::vector<Bead>& beads) const
    {
        if (beads.size() < 2) return;
        const auto count = beads.size();
        std::vector<ImVec2> points;
        for (const auto& bead : beads) {
            if (view.depth(bead.at) < View::nearest) return;
            points.push_back(view.at(bead.at));
        }
        // Three across: clear, full, clear.
        list.PrimReserve(static_cast<int>(count - 1) * 12, static_cast<int>(count) * 3);
        const auto first = list._VtxCurrentIdx;
        const auto white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
        for (std::size_t i = 0; i < count; ++i) {
            const auto a = points[i ? i - 1 : 0], b = points[std::min(i + 1, count - 1)];
            const float dx = b.x - a.x, dy = b.y - a.y, long_ = std::max(.001f, std::hypot(dx, dy)), half = beads[i].width * .5f;
            const ImVec2 out{-dy / long_ * half, dx / long_ * half};
            list.PrimWriteVtx({points[i].x - out.x, points[i].y - out.y}, white, inked(beads[i].color, .12f));
            list.PrimWriteVtx(points[i], white, inked(beads[i].color));
            list.PrimWriteVtx({points[i].x + out.x, points[i].y + out.y}, white, inked(beads[i].color, .12f));
        }
        for (std::size_t i = 0; i + 1 < count; ++i)
            for (const unsigned lane : {0u, 1u}) {
                const auto v = static_cast<unsigned>(first + i * 3 + lane);
                for (const unsigned index : {v, v + 1, v + 4, v, v + 4, v + 3}) list.PrimWriteIdx(static_cast<ImDrawIdx>(index));
            }
    }
    void ring(Vec3 centre, float radius, ImVec4 color, float width, int parts = 40) const
    {
        for (int i = 0; i < parts; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(parts), b = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(parts);
            line({centre.x + std::cos(a) * radius, centre.y + std::sin(a) * radius, centre.z}, {centre.x + std::cos(b) * radius, centre.y + std::sin(b) * radius, centre.z}, color, width);
        }
    }
    void disc(Vec3 centre, float radius, ImVec4 color, float softness = 0.f) const
    {
        constexpr int parts = 26;
        if (view.depth(centre) < View::nearest * 2.f) return;
        auto rim = color;
        if (softness > 0.f) rim.w = 0.f;
        const float inner = radius * (1.f - softness);
        const auto at = [&](int i, float r) {
            const float a = 6.2831853f * static_cast<float>(i % parts) / parts;
            return Vec3{centre.x + std::cos(a) * r, centre.y + std::sin(a) * r, centre.z};
        };
        for (int i = 0; i < parts; ++i) {
            fill({{centre, color}, {at(i, inner), color}, {at(i + 1, inner), color}});
            if (softness > 0.f) fill({{at(i, inner), color}, {at(i, radius), rim}, {at(i + 1, radius), rim}, {at(i + 1, inner), color}});
        }
    }
};

// A solid cut from a side view: each corner has its own half width, and `mid` moves the whole piece sideways.
enum class Skin : std::uint8_t { paint, trim, glass, rubber, light };
struct Corner { float x, z, half; Skin top = Skin::paint; }; // `top` is the face from this corner to the next.
struct Piece { std::vector<Corner> corners; float mid = 0.f; Skin sides = Skin::paint; };

inline const std::vector<Piece>& carPieces()
{
    static const auto pieces = [] {
        std::vector<Piece> out;
        const auto wheel = [&](float x, float z, float radius, float mid) {
            Piece piece{{}, mid, Skin::rubber};
            for (int i = 0; i < 12; ++i) {
                const float a = 6.2831853f * static_cast<float>(i) / 12.f;
                piece.corners.push_back({x + std::cos(a) * radius, z + std::sin(a) * radius, 7.5f, Skin::rubber});
            }
            out.push_back(piece);
            for (auto& corner : piece.corners) corner.x = x + (corner.x - x) * .52f, corner.z = z + (corner.z - z) * .52f, corner.half = 8.6f, corner.top = Skin::trim;
            piece.sides = Skin::trim;
            out.push_back(piece);
        };
        for (const float y : {-36.f, 36.f}) {
            wheel(50.f, -3.f, 14.5f, y);
            wheel(-34.f, -1.f, 16.5f, y);
            out.push_back({{{30.f, 4.f, 8.f}, {38.f, 17.f, 7.f}, {60.f, 14.f, 7.f}, {70.f, 3.f, 7.f}}, y * .92f, Skin::paint});  // Fenders.
            out.push_back({{{-56.f, 6.f, 8.f}, {-46.f, 21.f, 7.f}, {-22.f, 21.f, 7.f}, {-12.f, 6.f, 8.f}}, y * .92f, Skin::paint});
        }
        out.push_back({{{-48.f, -10.f, 27.f, Skin::trim}, {-52.f, 4.f, 28.f, Skin::paint}, {-46.f, 19.f, 27.f, Skin::paint}, {26.f, 17.f, 27.f, Skin::paint},
                        {70.f, 7.f, 23.f, Skin::light}, {76.f, -1.f, 22.f, Skin::trim}, {66.f, -10.f, 23.f, Skin::trim}}, 0.f, Skin::paint}); // Hull.
        out.push_back({{{-44.f, 19.f, 24.f, Skin::glass}, {-27.f, 35.f, 18.f, Skin::paint}, {6.f, 36.f, 18.f, Skin::glass}, {31.f, 17.f, 24.f, Skin::trim}}, 0.f, Skin::glass}); // Cabin.
        out.push_back({{{-60.f, 33.f, 31.f}, {-58.f, 38.f, 31.f}, {-41.f, 35.f, 31.f}, {-42.f, 31.f, 31.f, Skin::trim}}, 0.f, Skin::trim}); // Wing.
        return out;
    }();
    return pieces;
}

// A little big, and more so from far off, so a car always reads as one.
inline float carScale(float depth) { return 1.42f * std::clamp(depth / 4300.f, 1.f, 1.8f); }

inline void drawCar(const Brush& brush, const BodyState& state, ImVec4 paint, ImVec4 air)
{
    const auto& view = brush.view;
    const float scale = carScale(view.depth(state.at));
    const auto right = cross(state.up, state.forward);
    const auto world = [&](float x, float y, float z) { return state.at + (state.forward * x + right * y + state.up * (z + 2.f)) * scale; };
    const auto sun = unit({-view.forward.x * .4f + view.right.x * .5f, -view.forward.y * .4f + view.right.y * .5f, 1.f});
    struct Order { const Piece* piece; float depth; };
    std::vector<Order> order;
    for (const auto& piece : carPieces()) {
        float x = 0.f, z = 0.f;
        for (const auto& corner : piece.corners) x += corner.x, z += corner.z;
        const auto count = static_cast<float>(piece.corners.size());
        order.push_back({&piece, view.depth(world(x / count, piece.mid, z / count))});
    }
    // The hull first and what stands on it after, which their middles alone would get wrong.
    std::ranges::sort(order, std::greater{}, &Order::depth);
    const auto shade = [&](Skin skin, Vec3 normal, Vec3 face) {
        const float light = std::clamp(replays::dot(normal, sun), 0.f, 1.f);
        const auto toEye = unit(view.eye - face);
        const float shine = std::pow(std::clamp(replays::dot(unit(sun + toEye), normal), 0.f, 1.f), 22.f);
        const ImVec4 base = skin == Skin::paint ? paint : skin == Skin::glass ? ImVec4{.10f, .15f, .22f, 1.f} : skin == Skin::rubber ? ImVec4{.09f, .09f, .11f, 1.f}
            : skin == Skin::light ? ImVec4{.93f, .96f, 1.f, 1.f} : ImVec4{.27f, .29f, .34f, 1.f};
        auto out = blended(blended(base, {0.f, 0.f, .03f, 1.f}, .52f), base, .18f + .82f * light);
        out = blended(out, {1.f, 1.f, 1.f, 1.f}, shine * (skin == Skin::glass ? .55f : skin == Skin::paint ? .42f : .1f));
        return blended(out, air, std::clamp((view.depth(state.at) - 7000.f) / 16000.f, 0.f, .35f));
    };
    std::vector<ImVec2> points;
    const auto face = [&](const std::vector<Vec3>& corners, Skin skin, Vec3 inside) {
        Vec3 middle{};
        for (const auto& corner : corners) middle = middle + corner * (1.f / static_cast<float>(corners.size()));
        auto normal = unit(cross(corners[1] - corners[0], corners[2] - corners[0]));
        if (replays::dot(normal, middle - inside) < 0.f) normal = normal * -1.f;
        if (replays::dot(normal, view.eye - middle) <= 0.f) return;
        points.clear();
        for (const auto& corner : corners) points.push_back(view.at(corner));
        const auto tint = inked(shade(skin, normal, middle));
        brush.list.AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), tint);
        brush.list.AddPolyline(points.data(), static_cast<int>(points.size()), tint, true, 1.f); // Closes the hairline between two faces.
    };
    std::vector<Vec3> left, other, strip(4);
    for (const auto& [piece, depth] : order) {
        left.clear(), other.clear();
        Vec3 inside{};
        for (const auto& corner : piece->corners) {
            left.push_back(world(corner.x, piece->mid - corner.half, corner.z));
            other.push_back(world(corner.x, piece->mid + corner.half, corner.z));
            inside = inside + (left.back() + other.back()) * (.5f / static_cast<float>(piece->corners.size()));
        }
        for (std::size_t i = 0; i < left.size(); ++i) {
            const auto next = (i + 1) % left.size();
            strip = {left[i], left[next], other[next], other[i]};
            face(strip, piece->corners[i].top, inside);
        }
        face(left, piece->sides, inside);
        face(other, piece->sides, inside);
    }
}

inline void drawBall(const Brush& brush, const BodyState& state)
{
    const auto& view = brush.view;
    const float depth = view.depth(state.at), scale = std::clamp(depth / 5200.f, 1.f, 1.5f);
    const float radius = replays::field::ballRadius * scale / std::max(View::nearest, depth) * view.focal;
    if (depth < 200.f) return;
    const auto at = view.at(state.at);
    auto& list = brush.list;
    list.AddCircleFilled(at, radius + 1.5f, IM_COL32(8, 10, 16, 235), 48);
    for (int i = 0; i < 9; ++i) { // Lit from above.
        const float k = static_cast<float>(i) / 8.f;
        const auto tint = blended({.52f, .56f, .63f, 1.f}, {.97f, .98f, 1.f, 1.f}, k);
        list.AddCircleFilled({at.x + radius * .16f * k, at.y - radius * .26f * k}, radius * (1.f - .62f * k), inked(tint), 44);
    }
    // Twelve patches, so its spin can be seen.
    const auto right = cross(state.up, state.forward);
    constexpr float g = .5257f, h = .8507f;
    constexpr std::array<Vec3, 12> spots{{{g, h, 0}, {-g, h, 0}, {g, -h, 0}, {-g, -h, 0}, {0, g, h}, {0, -g, h}, {0, g, -h}, {0, -g, -h}, {h, 0, g}, {h, 0, -g}, {-h, 0, g}, {-h, 0, -g}}};
    for (const auto& spot : spots) {
        const auto normal = state.forward * spot.x + right * spot.y + state.up * spot.z;
        const float facing = replays::dot(normal, unit(view.eye - state.at));
        if (facing < .12f) continue;
        const auto side = unit(cross(normal, std::abs(normal.z) < .9f ? Vec3{0.f, 0.f, 1.f} : Vec3{1.f, 0.f, 0.f})), top = cross(normal, side);
        ImVec2 points[6];
        for (int i = 0; i < 6; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / 6.f;
            points[i] = view.at(state.at + unit(normal + (side * std::cos(a) + top * std::sin(a)) * .34f) * (replays::field::ballRadius * scale));
        }
        list.AddConvexPolyFilled(points, 6, inked({.22f, .26f, .34f, 1.f}, .25f + .6f * facing));
    }
}

} // namespace scene

inline void Clip::draw(ImDrawList& list, ImVec2 min, ImVec2 max, float t, ImVec4 backdrop, ImVec4 accent) const
{
    using namespace scene;
    namespace field = replays::field;
    if (!ready() || shots_.empty()) return;
    t = std::clamp(t, 0.f, length);
    const float width = max.x - min.x, height = max.y - min.y, spot = t / shotStep;
    const auto i0 = std::min(static_cast<std::size_t>(spot), shots_.size() - 1), i1 = std::min(i0 + 1, shots_.size() - 1);
    const float between = spot - std::floor(spot);
    const auto target = shots_[i0].target * (1.f - between) + shots_[i1].target * between;
    const float distance = shots_[i0].distance * (1.f - between) + shots_[i1].distance * between;
    View view;
    view.centre = {(min.x + max.x) * .5f, min.y + height * middle};
    view.focal = std::min(width, height / shape) * wide;
    view.forward = look();
    view.right = unit(cross({0.f, 0.f, 1.f}, view.forward));
    view.up = cross(view.forward, view.right);
    view.eye = target - view.forward * distance;
    const Brush brush{list, view};

    list.PushClipRect(min, max, true);
    const ImVec4 night = blended(backdrop, {.03f, .05f, .10f, 1.f}, .72f), haze = blended(night, {.24f, .32f, .46f, 1.f}, .38f);
    list.AddRectFilledMultiColor(min, max, inked(haze), inked(haze), inked(night), inked(night));

    // ---- The arena ----
    const auto halfAt = [](float y) { return std::min(field::side, 8064.f - std::abs(y)); };
    constexpr int bands = 16;
    const ImVec4 grass{.115f, .165f, .175f, 1.f}, lines{.86f, .92f, 1.f, .50f};
    for (int i = 0; i < bands; ++i) {
        const auto put = [&](float low, float high) {
            const float middle = (low + high) * .5f;
            auto tint = blended(grass, teamColor(middle > 0.f), .06f + .13f * std::abs(middle) / field::end);
            if (i % 2) tint = blended(tint, {1.f, 1.f, 1.f, 1.f}, .035f);
            brush.fill({-halfAt(low), low, 0.f}, {halfAt(low), low, 0.f}, {halfAt(high), high, 0.f}, {-halfAt(high), high, 0.f}, tint);
        };
        const float low = -field::end + 2.f * field::end * static_cast<float>(i) / bands, high = low + 2.f * field::end / bands;
        // The corners begin inside a band.
        constexpr float corner = 8064.f - field::side;
        if (low < -corner && high > -corner) put(low, -corner), put(-corner, high);
        else if (low < corner && high > corner) put(low, corner), put(corner, high);
        else put(low, high);
    }
    const float thin = std::max(1.f, width / 700.f);
    brush.line({-field::side, 0.f, 0.f}, {field::side, 0.f, 0.f}, lines, 1.8f * thin);
    brush.ring({0.f, 0.f, 0.f}, 1000.f, lines, 1.8f * thin, 56);
    for (const float s : {-1.f, 1.f}) {
        auto tint = blended(teamColor(s > 0.f), {1.f, 1.f, 1.f, 1.f}, .35f);
        tint.w = .6f;
        const float y = s * field::end;
        brush.line({-1700.f, y, 0.f}, {-1700.f, y - s * 1450.f, 0.f}, tint, 1.6f * thin);
        brush.line({1700.f, y, 0.f}, {1700.f, y - s * 1450.f, 0.f}, tint, 1.6f * thin);
        brush.line({-1700.f, y - s * 1450.f, 0.f}, {1700.f, y - s * 1450.f, 0.f}, tint, 1.6f * thin);
    }
    // Only the walls the camera looks at. The ones between it and the play would be in the way.
    constexpr float cx = field::side, cy = field::end, corner = 8064.f - field::side;
    const std::array<std::pair<float, float>, 8> outline{{{-cx, -corner}, {-cx, corner}, {-(8064.f - cy), cy}, {8064.f - cy, cy}, {cx, corner}, {cx, -corner}, {8064.f - cy, -cy}, {-(8064.f - cy), -cy}}};
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const auto [ax, ay] = outline[i];
        const auto [bx, by] = outline[(i + 1) % outline.size()];
        const Vec3 middle{(ax + bx) * .5f, (ay + by) * .5f, 0.f};
        const auto tint = blended(teamColor(middle.y > 0.f), {.7f, .8f, 1.f, 1.f}, .45f);
        auto foot = tint, edge = tint;
        foot.w = .70f;
        const bool facing = replays::dot(middle - view.eye, unit(middle)) > 0.f;
        if (facing) {
            auto low = blended(night, tint, .34f), high = blended(night, tint, .14f);
            low.w = .86f, high.w = .70f;
            const auto wall = [&](float x0, float y0, float x1, float y1, float from) {
                brush.fill({{{x0, y0, from}, blended(low, high, from / field::ceiling)}, {{x1, y1, from}, blended(low, high, from / field::ceiling)}, {{x1, y1, field::ceiling}, high}, {{x0, y0, field::ceiling}, high}});
            };
            if (std::abs(ay) == cy && std::abs(by) == cy) { // The goal is left open.
                const float sign = ax < bx ? 1.f : -1.f;
                wall(ax, ay, -sign * field::goalHalf, by, 0.f);
                wall(sign * field::goalHalf, ay, bx, by, 0.f);
                wall(-sign * field::goalHalf, ay, sign * field::goalHalf, by, field::goalHeight);
            } else wall(ax, ay, bx, by, 0.f);
            edge.w = .32f;
            brush.line({ax, ay, field::ceiling}, {bx, by, field::ceiling}, edge, 1.4f * thin);
            brush.line({ax, ay, 0.f}, {ax, ay, field::ceiling}, {edge.x, edge.y, edge.z, .16f}, thin);
        }
        brush.line({ax, ay, 0.f}, {bx, by, 0.f}, foot, 2.f * thin);
    }
    for (const float s : {-1.f, 1.f}) {
        const float y = s * field::end, back = y + s * 880.f, w = field::goalHalf, h = field::goalHeight;
        const auto team = teamColor(s > 0.f);
        const bool far = s == facing();
        auto net = blended(night, team, .55f);
        net.w = far ? .92f : .25f;
        auto deep = net;
        deep.w *= .8f;
        brush.fill({-w, y, 0.f}, {w, y, 0.f}, {w, back, 0.f}, {-w, back, 0.f}, blended(night, team, .30f));
        if (far) {
            brush.fill({-w, back, 0.f}, {w, back, 0.f}, {w, back, h}, {-w, back, h}, net);
            for (const float x : {-w, w}) brush.fill({x, y, 0.f}, {x, back, 0.f}, {x, back, h}, {x, y, h}, deep);
            const ImVec4 string{1.f, 1.f, 1.f, .15f};
            for (int i = 1; i < 10; ++i) { const float x = -w + 2.f * w * static_cast<float>(i) / 10.f; brush.line({x, back, 0.f}, {x, back, h}, string, thin); }
            for (int i = 1; i < 4; ++i) { const float z = h * static_cast<float>(i) / 4.f; brush.line({-w, back, z}, {w, back, z}, string, thin); }
        }
        auto frame = blended(team, {1.f, 1.f, 1.f, 1.f}, .30f);
        frame.w = far ? 1.f : .55f;
        if (!far) {
            const auto rear = ImVec4{frame.x, frame.y, frame.z, .30f};
            brush.line({-w, back, 0.f}, {w, back, 0.f}, rear, 1.6f * thin);
            for (const float x : {-w, w}) brush.line({x, y, 0.f}, {x, back, 0.f}, rear, 1.6f * thin);
        }
        const float post = std::max(1.5f, (far ? 34.f : 12.f) / std::max(500.f, view.depth({0.f, y, h})) * view.focal);
        brush.line({-w, y, 0.f}, {-w, y, h}, frame, post);
        brush.line({w, y, 0.f}, {w, y, h}, frame, post);
        brush.line({-w - 10.f, y, h}, {w + 10.f, y, h}, frame, post);
    }
    for (const auto& pad : field::bigPads) {
        brush.disc({pad.x, pad.y, 1.f}, 200.f, {1.f, .70f, .20f, .28f}, .7f);
        brush.disc({pad.x, pad.y, 2.f}, 80.f, {1.f, .80f, .36f, .85f}, .25f);
    }

    // ---- What moves ----
    const auto ballNow = sample(ball, t);
    const auto frame = frameAt(t);
    if (ballNow.here) {
        const float lift = std::clamp(ballNow.at.z / 1600.f, 0.f, 1.f);
        brush.disc({ballNow.at.x, ballNow.at.y, 3.f}, 120.f + 70.f * lift, {0.f, 0.f, 0.f, .58f - .25f * lift}, .45f);
        if (ballNow.at.z > 190.f) { // Where it hangs over the ground.
            brush.ring({ballNow.at.x, ballNow.at.y, 4.f}, 125.f, {1.f, 1.f, 1.f, .75f}, 1.6f * thin, 32);
            brush.line({ballNow.at.x, ballNow.at.y, 4.f}, {ballNow.at.x, ballNow.at.y, ballNow.at.z - field::ballRadius}, {1.f, 1.f, 1.f, .26f}, 1.4f * thin);
        }
    }
    struct Body { const Actor* car; BodyState state; float depth; };
    std::vector<Body> bodies;
    for (const auto& car : cars) {
        const auto state = sample(car, t);
        if (!state.here) continue;
        bodies.push_back({&car, state, view.depth(state.at)});
        const float lift = std::clamp(state.at.z / 1200.f, 0.f, 1.f), scale = carScale(bodies.back().depth);
        brush.disc({state.at.x, state.at.y, 2.f}, 92.f * scale, {0.f, 0.f, 0.f, .55f - .3f * lift}, .5f);
        if (car.me) {
            brush.ring({state.at.x, state.at.y, 4.f}, 118.f * scale, {1.f, 1.f, 1.f, .9f}, 2.4f * thin, 36);
            // Where they have just driven.
            std::vector<Brush::Bead> path;
            constexpr int steps = 40;
            for (int i = 0; i < steps; ++i) {
                const float then = t - static_cast<float>(i) * .035f;
                const auto was = sample(car, then);
                if (then < 0.f || !was.here || (!path.empty() && std::hypot(was.at.x - path.back().at.x, was.at.y - path.back().at.y) > 260.f)) break;
                path.push_back({{was.at.x, was.at.y, 3.f}, {1.f, 1.f, 1.f, .38f * (1.f - static_cast<float>(i) / steps)}, 6.f * thin});
            }
            brush.ribbon(path);
        }
    }
    const auto trail = [&](const Actor& actor, float seconds, ImVec4 tint, float widest, bool burning) {
        const int steps = static_cast<int>(seconds / .02f);
        std::vector<Brush::Bead> beads;
        const auto put = [&] { brush.ribbon(beads); beads.clear(); };
        for (int i = 0; i < steps; ++i) {
            const float then = t - static_cast<float>(i) * .02f;
            if (then < 0.f) break;
            const auto was = sample(actor, then);
            if (!was.here) break;
            if (burning && !actor.burning[frameAt(then)]) { put(); continue; }
            const float depth = view.depth(was.at);
            const auto at = was.at + (burning ? was.forward * (-58.f * carScale(depth)) : Vec3{});
            if (!beads.empty() && replays::distance(at, beads.back().at) > 260.f) break;
            const float k = 1.f - static_cast<float>(i) / static_cast<float>(steps);
            beads.push_back({at, {tint.x, tint.y, tint.z, tint.w * k * k}, std::max(2.f, widest * (.35f + .65f * k) / std::max(400.f, depth) * view.focal)});
        }
        put();
    };
    if (ballNow.here) trail(ball, .75f, {1.f, 1.f, 1.f, .55f}, 130.f, false);
    for (const auto& body : bodies) trail(*body.car, .55f, {1.f, .72f, .30f, .95f}, 62.f, true);
    std::ranges::sort(bodies, std::greater{}, &Body::depth);
    bool ballLeft = ballNow.here;
    for (const auto& body : bodies) {
        if (ballLeft && view.depth(ballNow.at) > body.depth) drawBall(brush, ballNow), ballLeft = false;
        if (body.car->burning[frame]) {
            const auto out = [&](float x, float y) { return body.state.at + (body.state.forward * x + cross(body.state.up, body.state.forward) * y + body.state.up * 6.f) * carScale(body.depth); };
            const float flicker = .85f + .15f * std::sin(t * 75.f);
            brush.fill({{out(-50.f, -14.f), {1.f, .60f, .16f, .95f}}, {out(-50.f, 14.f), {1.f, .60f, .16f, .95f}}, {out(-50.f - 100.f * flicker, 0.f), {1.f, .45f, .1f, 0.f}}});
            brush.fill({{out(-50.f, -7.f), {1.f, .95f, .75f, 1.f}}, {out(-50.f, 7.f), {1.f, .95f, .75f, 1.f}}, {out(-50.f - 58.f * flicker, 0.f), {1.f, .85f, .5f, 0.f}}});
        }
        drawCar(brush, body.state, teamColor(body.car->team), haze);
    }
    if (ballLeft) drawBall(brush, ballNow);

    for (const auto& touch : touches) // A short burst whenever somebody hits it.
        if (const float age = t - touch.t; age >= 0.f && age < .28f) {
            const float k = age / .28f, size = (110.f + 190.f * k) / std::max(300.f, view.depth(touch.at)) * view.focal;
            list.AddCircle(view.at(touch.at), size, inked(blended(teamColor(touch.team), {1.f, 1.f, 1.f, 1.f}, .35f), .9f * (1.f - k)), 40, 3.f * thin * (1.f - k) + 1.f);
        }
    for (const auto& goal : goals)
        if (const float age = t - goal.t; age >= 0.f && age < 1.1f) {
            const float k = age / 1.1f, size = (200.f + 1500.f * std::sqrt(k)) / std::max(600.f, view.depth(goal.at)) * view.focal;
            list.AddCircleFilled(view.at(goal.at), size, inked(teamColor(goal.team), .40f * (1.f - k)), 56);
            list.AddCircle(view.at(goal.at), size, inked(blended(teamColor(goal.team), {1.f, 1.f, 1.f, 1.f}, .4f), .9f * (1.f - k)), 56, 3.f * thin);
        }

    for (const auto& demo : demos)
        if (const float age = t - demo.t; age >= 0.f && age < .6f && view.depth(demo.at) > 200.f) {
            const float k = age / .6f, size = (120.f + 420.f * std::sqrt(k)) / view.depth(demo.at) * view.focal;
            list.AddCircleFilled(view.at(demo.at), size, inked({1.f, .55f, .15f, .55f * (1.f - k)}), 40);
            list.AddCircleFilled(view.at(demo.at), size * .55f, inked({1.f, .92f, .6f, .75f * (1.f - k)}), 32);
        }

    // ---- Names and boost, clear of the cars and the ball ----
    auto* font = ImGui::GetFont();
    const float size = std::clamp(height * .042f, 13.f, 19.f);
    const float big = std::clamp(height * .055f, 16.f, 24.f), cell = big * 1.5f, clockWide = big * 3.1f, top = min.y + 8.f, tallest = big + 8.f;
    const ImRect board{{(min.x + max.x) * .5f - cell - clockWide * .5f - 6.f, min.y}, {(min.x + max.x) * .5f + cell + clockWide * .5f + 6.f, top + tallest + 4.f}};
    std::vector<ImRect> taken;
    if (ballNow.here) {
        const auto at = view.at(ballNow.at);
        const float r = field::ballRadius / std::max(300.f, view.depth(ballNow.at)) * view.focal;
        taken.push_back({{at.x - r, at.y - r}, {at.x + r, at.y + r}});
    }
    std::ranges::sort(bodies, [](const Body& a, const Body& b) { return a.car->me != b.car->me ? a.car->me : a.depth < b.depth; });
    for (const auto& body : bodies) {
        const auto above = view.at(body.state.at + Vec3{0.f, 0.f, 105.f});
        if (above.x < min.x - 30.f || above.x > max.x + 30.f || above.y < min.y - 10.f || above.y > max.y + 40.f) continue;
        const std::string name = body.car->me ? "You" : body.car->name;
        const auto text = font->CalcTextSizeA(size, FLT_MAX, 0.f, name.c_str());
        const float wide = std::max(text.x, 40.f) + 14.f, tall = text.y + 9.f;
        ImRect box{{above.x - wide * .5f, above.y - tall - 6.f}, {above.x + wide * .5f, above.y - 6.f}};
        for (int tries = 0; tries < 4; ++tries)
            for (const auto& other : taken)
                if (box.Overlaps(other)) { const float up = box.Max.y - other.Min.y + 3.f; box.Min.y -= up, box.Max.y -= up; }
        if (box.Overlaps(board) || box.Min.y < min.y + 2.f) { // Under the car instead.
            const auto below = view.at(body.state.at + Vec3{0.f, 0.f, -90.f});
            box = {{box.Min.x, below.y + 8.f}, {box.Max.x, below.y + 8.f + tall}};
        }
        const float over = std::max(0.f, box.Max.x - max.x + 4.f) - std::max(0.f, min.x + 4.f - box.Min.x);
        box.Min.x -= over, box.Max.x -= over;
        taken.push_back(box);
        const auto team = teamColor(body.car->team);
        list.AddRectFilled(box.Min, box.Max, body.car->me ? IM_COL32(245, 248, 255, 245) : IM_COL32(12, 15, 22, 205), 4.f);
        list.AddText(font, size, {box.Min.x + (wide - text.x) * .5f, box.Min.y + 1.f}, body.car->me ? IM_COL32(14, 18, 26, 255) : IM_COL32(240, 244, 252, 255), name.c_str());
        const float left = box.Min.x + 5.f, right = box.Max.x - 5.f, y = box.Max.y - 6.f;
        list.AddRectFilled({left, y}, {right, y + 3.f}, body.car->me ? IM_COL32(170, 178, 192, 255) : IM_COL32(70, 78, 94, 255), 1.5f);
        const float full = std::clamp(body.car->boost[frame] / 100.f, 0.f, 1.f);
        if (full > .01f) list.AddRectFilled({left, y}, {left + (right - left) * full, y + 3.f}, inked(blended(team, {0.f, 0.f, 0.f, 1.f}, body.car->me ? .08f : 0.f)), 1.5f);
    }

    for (const auto& demo : demos)
        if (const float age = t - demo.t; age >= 0.f && age < 1.8f && view.depth(demo.at) > 200.f) {
            const auto words = demo.who + " got demoed";
            const auto at = view.at(demo.at);
            const auto text = font->CalcTextSizeA(size, FLT_MAX, 0.f, words.c_str());
            const float fade = std::min(1.f, (1.8f - age) / .4f), left = std::clamp(at.x - text.x * .5f, min.x + 10.f, std::max(min.x + 10.f, max.x - text.x - 10.f));
            list.AddRectFilled({left - 7.f, at.y - text.y - 14.f}, {left + text.x + 7.f, at.y - 8.f}, inked({.62f, .16f, .10f, .92f * fade}), 4.f);
            list.AddText(font, size, {left, at.y - text.y - 11.f}, inked({1.f, 1.f, 1.f, fade}), words.c_str());
        }

    // ---- The clock and the score ----
    const auto& score = scores[frame];
    char digits[24];
    const int seconds = std::max(0, clocks[frame]);
    std::snprintf(digits, sizeof(digits), "%d:%02d", seconds / 60, seconds % 60);
    float x = board.Min.x + 6.f;
    const auto plate = [&](float wide, ImU32 fill, const char* words) {
        const auto text = font->CalcTextSizeA(big, FLT_MAX, 0.f, words);
        list.AddRectFilled({x, top}, {x + wide, top + tallest}, fill, 3.f);
        list.AddText(font, big, {x + (wide - text.x) * .5f, top + (tallest - text.y) * .5f}, IM_COL32_WHITE, words);
        x += wide;
    };
    plate(cell, inked(blended(blueTeam, {0.f, 0.f, 0.f, 1.f}, .22f)), std::to_string(score[0]).c_str());
    plate(clockWide, IM_COL32(14, 17, 24, 235), digits);
    plate(cell, inked(blended(orangeTeam, {0.f, 0.f, 0.f, 1.f}, .22f)), std::to_string(score[1]).c_str());

    // The moment itself: the picture's edge lights up once.
    if (const float age = std::abs(t - moment); age < .45f) list.AddRect(min, max, inked(accent, 1.f - age / .45f), 0.f, 0, 4.f * thin);
    list.PopClipRect();
}

// Reads matches in the background and keeps the last few. Ask every frame; it answers once it is there.
class Reel {
public:
    struct Match { std::filesystem::path file; std::shared_ptr<const MatchTrack> track; }; // No track: the file can't be followed.
    ~Reel()
    {
        { std::lock_guard lock(mutex_); quit_ = true; }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    // Nothing while it is still being read.
    std::optional<Match> match(const std::filesystem::path& file)
    {
        std::lock_guard lock(mutex_);
        for (const auto& one : read_) if (one.file == file) return one;
        wanted_ = file;
        if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
        wake_.notify_all();
        return std::nullopt;
    }

private:
    void run()
    {
        std::unique_lock lock(mutex_);
        while (true) {
            wake_.wait(lock, [this] { return quit_ || !wanted_.empty(); });
            if (quit_) return;
            const auto file = std::exchange(wanted_, {});
            if (std::ranges::any_of(read_, [&](const auto& one) { return one.file == file; })) continue;
            lock.unlock();
            Match one{file, nullptr};
            try {
                std::ifstream in(file, std::ios::binary);
                const std::string bytes{std::istreambuf_iterator<char>(in), {}};
                replays::Replay about;
                const auto header = replays::headerBytes(bytes);
                if (header && bytes.size() >= 8 + header && replays::parseHeader(std::string_view{bytes}.substr(8, header), about)) {
                    auto track = std::make_shared<MatchTrack>(replays::readTrack(bytes, about.goals));
                    if (!track->players.empty()) one.track = std::move(track);
                }
            } catch (...) {} // Out of memory on a strange file: shown as unreadable.
            lock.lock();
            read_.push_back(std::move(one));
            if (read_.size() > 4) read_.erase(read_.begin());
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<Match> read_;
    std::filesystem::path wanted_;
    std::thread worker_;
    bool quit_ = false;
};

} // namespace ascend::review

#pragma pop_macro("far")
#pragma pop_macro("near")
