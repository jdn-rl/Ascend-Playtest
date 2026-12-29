#pragma once
// A recorded match turned into where everyone was, how fast, and with how much boost, at every frame, plus what can be
// read from that: touches, big pads, demos and kickoffs. Only measures. Judging is Mistakes.h's job.

#include "ReplayMatch.h"

#include <cmath>
#include <numbers>

namespace ascend::replays {

struct Vec3 {
    float x = 0.f, y = 0.f, z = 0.f;
    friend Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend Vec3 operator*(Vec3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
};
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline float distance(Vec3 a, Vec3 b) { return length(a - b); }

struct BodyState {
    Vec3 at, speed, forward{1.f, 0.f, 0.f}, up{0.f, 0.f, 1.f};
    float boost = 0.f; // 0 to 100.
    bool here = false; // False while demolished, before joining and after leaving.
};

struct TrackPlayer {
    std::string name;
    int team = -1;
    std::vector<BodyState> states; // One for each frame.
};

struct Touch { int frame = 0, player = 0; };
struct Pickup {
    int frame = 0, player = 0;
    float before = 0.f; // Boost just before.
    bool big = false;
};
struct Demo { int frame = 0, player = 0; };

struct MatchTrack {
    std::vector<float> time; // Seconds, one for each frame.
    std::vector<int> clock;  // The match clock. Counts up in overtime.
    std::vector<int> lastTeam; // The team the game says touched the ball last. -1 before anyone has.
    std::vector<char> live;  // The ball is in play: after a kickoff's first touch, before the goal.
    std::vector<BodyState> ball;
    std::vector<TrackPlayer> players;
    std::vector<Touch> touches;
    std::vector<Pickup> pickups;
    std::vector<Demo> demos;
    std::vector<int> kickoffs; // The first touch of each.
    std::vector<Goal> goals;
    bool whole = false;
    double boostError = 0.; // Mean, out of 100.

    int frames() const { return static_cast<int>(time.size()); }
    // The frame `seconds` away from this one.
    int offset(int frame, float seconds) const
    {
        const float wanted = time[static_cast<std::size_t>(frame)] + seconds;
        const auto at = std::ranges::lower_bound(time, wanted);
        return std::clamp(static_cast<int>(at - time.begin()), 0, frames() - 1);
    }
    const BodyState& car(int player, int frame) const { return players[static_cast<std::size_t>(player)].states[static_cast<std::size_t>(frame)]; }
    const BodyState& ballAt(int frame) const { return ball[static_cast<std::size_t>(frame)]; }
    int find(const std::string& name) const
    {
        const auto at = std::ranges::find(players, name, &TrackPlayer::name);
        return at == players.end() ? -1 : static_cast<int>(at - players.begin());
    }
};

namespace field {
inline constexpr float side = 4096.f, end = 5120.f, ceiling = 2044.f, goalHalf = 893.f, goalHeight = 643.f, ballRadius = 92.75f, gravity = -650.f;
inline constexpr std::array<Vec3, 6> bigPads{{{-3584, 0, 73}, {3584, 0, 73}, {-3072, 4096, 73}, {3072, 4096, 73}, {-3072, -4096, 73}, {3072, -4096, 73}}};
}

namespace detail {

struct TrackReader {
    enum Want { step, playerName, playerTeam, carPlayer, body, partOf, boost, oldBoost, active, pad, seconds, hitTeam, demolish, demolishFx, demolishMore };
    struct Car { std::uint32_t player = 0; bool linked = false; BodyState state; float fell = -100.f; };
    struct Tank { std::uint32_t car = 0; bool linked = false, using_ = false; float amount = 85.f; int grants = -1; };

    MatchTrack out;
    std::unordered_map<std::uint32_t, std::string> names;
    std::unordered_map<std::uint32_t, std::uint32_t> teams;
    std::unordered_map<std::uint32_t, int> teamNumbers;
    std::unordered_map<std::uint32_t, Car> cars;
    std::unordered_map<std::uint32_t, Tank> tanks;
    std::uint32_t ballActor = 0;
    bool ballHere = false;
    BodyState ballState;
    int clockNow = 300, hitNow = -1, now = -1;
    double boostError = 0.; // How far the worked out boost was from each correction, for coach_probe.
    long long corrections = 0;

    int wants(std::string_view p) const
    {
        constexpr std::array<std::pair<std::string_view, Want>, 15> all{{
            {"Engine.PlayerReplicationInfo:PlayerName", playerName}, {"Engine.PlayerReplicationInfo:Team", playerTeam},
            {"Engine.Pawn:PlayerReplicationInfo", carPlayer}, {"TAGame.RBActor_TA:ReplicatedRBState", body},
            {"TAGame.CarComponent_TA:Vehicle", partOf}, {"TAGame.CarComponent_Boost_TA:ReplicatedBoost", boost},
            {"TAGame.CarComponent_Boost_TA:ReplicatedBoostAmount", oldBoost}, {"TAGame.CarComponent_TA:ReplicatedActive", active},
            {"TAGame.VehiclePickup_TA:NewReplicatedPickupData", pad}, {"TAGame.GameEvent_Soccar_TA:SecondsRemaining", seconds},
            {"TAGame.Ball_TA:HitTeamNum", hitTeam}, {"TAGame.Car_TA:ReplicatedDemolish", demolish},
            {"TAGame.Car_TA:ReplicatedDemolish_CustomFX", demolishFx}, {"TAGame.Car_TA:ReplicatedDemolishGoalExplosion", demolishFx},
            {"TAGame.Car_TA:ReplicatedDemolishExtended", demolishMore}}};
        for (const auto& [name, want] : all) if (p == name) return want;
        return step;
    }

    int playerOf(const Car& car)
    {
        if (!car.linked) return -1;
        const auto name = names.find(car.player);
        if (name == names.end() || name->second.empty()) return -1;
        auto at = out.find(name->second);
        if (at < 0) {
            at = static_cast<int>(out.players.size());
            out.players.push_back({name->second, -1, std::vector<BodyState>(out.time.size())});
        }
        if (const auto team = teams.find(car.player); team != teams.end())
            if (const auto number = teamNumbers.find(team->second); number != teamNumbers.end()) out.players[static_cast<std::size_t>(at)].team = number->second;
        return at;
    }

    void close() // Everything the frame brought is in.
    {
        if (now < 0) return;
        for (auto& [id, car] : cars) {
            const int player = playerOf(car);
            if (player < 0 || !car.state.here) continue;
            out.players[static_cast<std::size_t>(player)].states.back() = car.state;
        }
        ballState.here = ballHere;
        out.ball.back() = ballState;
        out.clock.back() = clockNow;
        out.lastTeam.back() = hitNow;
    }

    void frame(int number, float time)
    {
        close();
        const float passed = out.time.empty() ? 0.f : std::clamp(time - out.time.back(), 0.f, .2f);
        now = number;
        out.time.push_back(time);
        out.clock.push_back(clockNow);
        out.lastTeam.push_back(hitNow);
        out.ball.push_back(ballState);
        for (auto& player : out.players) player.states.push_back({});
        for (auto& [id, tank] : tanks) { // The game only sends corrections, so the boost used in between is worked out.
            if (tank.using_) tank.amount = std::max(0.f, tank.amount - passed * 85.f); // Of 255: a full tank lasts three seconds.
            if (const auto car = cars.find(tank.car); tank.linked && car != cars.end()) car->second.state.boost = tank.amount / 2.55f;
        }
    }
    void made(std::uint32_t actor, std::string_view object, std::string_view)
    {
        gone(actor);
        if (object.starts_with("Archetypes.Ball.Ball_") || object == "Archetypes.Ball.CubeBall") ballActor = actor, ballHere = false, ballState = {};
        else if (object.starts_with("Archetypes.Car.")) cars[actor] = {};
        else if (object == "Archetypes.CarComponents.CarComponent_Boost") tanks[actor] = {};
        else if (object.starts_with("Archetypes.Teams.Team") && !object.empty()) teamNumbers[actor] = object.back() - '0';
    }
    void gone(std::uint32_t actor)
    {
        cars.erase(actor);
        tanks.erase(actor);
        names.erase(actor);
        teams.erase(actor);
        if (actor == ballActor) ballHere = false;
    }
    static std::optional<std::uint32_t> link(match::Bits& in)
    {
        const bool on = in.bit();
        const auto actor = in.integer();
        return on && actor >= 0 ? std::optional{static_cast<std::uint32_t>(actor)} : std::nullopt;
    }
    void granted(Tank& tank, float before)
    {
        const auto car = cars.find(tank.car);
        if (!tank.linked || car == cars.end()) return;
        const int player = playerOf(car->second);
        if (player < 0) return;
        const auto& at = car->second.state.at;
        const bool big = std::ranges::any_of(field::bigPads, [&](Vec3 pad) { return std::hypot(pad.x - at.x, pad.y - at.y) < 420.f; });
        out.pickups.push_back({now, player, before / 2.55f, big && tank.amount > 250.f});
    }
    void value(std::uint32_t actor, int wanted, match::Bits& in, const match::Decoder& decoder)
    {
        switch (wanted) {
        case playerName: names[actor] = in.text(); break;
        case playerTeam: if (const auto team = link(in)) teams[actor] = *team; break;
        case carPlayer: if (const auto player = link(in)) { cars[actor].player = *player; cars[actor].linked = true; } break;
        case partOf: if (const auto car = link(in)) if (const auto tank = tanks.find(actor); tank != tanks.end()) { tank->second.car = *car; tank->second.linked = true; } break;
        case active: {
            const auto count = in.take(8);
            if (const auto tank = tanks.find(actor); tank != tanks.end()) tank->second.using_ = count % 2 == 1;
            break;
        }
        case boost: {
            const int grants = static_cast<int>(in.take(8));
            const auto amount = static_cast<float>(in.take(8));
            in.skip(16);
            const auto tank = tanks.find(actor);
            if (tank == tanks.end()) break;
            const float before = tank->second.amount;
            const bool more = tank->second.grants >= 0 && grants != tank->second.grants;
            if (!more && tank->second.grants >= 0) boostError += std::abs(before - amount) / 2.55, ++corrections;
            tank->second.amount = amount;
            tank->second.grants = grants;
            share(tank->second);
            if (more) granted(tank->second, before);
            break;
        }
        case oldBoost: {
            const auto amount = static_cast<float>(in.take(8));
            const auto tank = tanks.find(actor);
            if (tank == tanks.end()) break;
            const float before = tank->second.amount;
            tank->second.amount = amount;
            share(tank->second);
            if (amount > before + 25.f) granted(tank->second, before);
            break;
        }
        case pad: if (in.bit()) in.skip(32); in.skip(8); break;
        case seconds: clockNow = in.integer(); break;
        case hitTeam: { const auto team = in.take(8); if (actor == ballActor) hitNow = team < 2 ? static_cast<int>(team) : -1; break; }
        case body: {
            BodyState state;
            const bool still = in.bit();
            const auto at = decoder.readVector(in);
            state.at = {at[0], at[1], at[2]};
            if (decoder.version.net >= 7) {
                const auto biggest = in.take(2);
                std::array<float, 4> q{};
                float sum = 0.f;
                for (std::size_t i = 0; i < 4; ++i) {
                    if (i == biggest) continue;
                    q[i] = (static_cast<float>(in.take(18)) / 262143.f - .5f) * 1.41421356f;
                    sum += q[i] * q[i];
                }
                q[biggest] = std::sqrt(std::max(0.f, 1.f - sum));
                const auto [x, y, z, w] = q;
                state.forward = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
                state.up = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
            } else in.skip(48);
            if (!still) {
                const auto speed = decoder.readVector(in);
                state.speed = {speed[0], speed[1], speed[2]};
                decoder.vector(in);
            }
            state.here = true;
            if (actor == ballActor) ballState = state, ballHere = true;
            else if (const auto car = cars.find(actor); car != cars.end()) {
                state.boost = car->second.state.boost;
                state.here = out.time.empty() || out.time.back() - car->second.fell > 2.5f; // A wreck may still send where it lies.
                car->second.state = state;
            }
            break;
        }
        case demolish: case demolishFx: case demolishMore: {
            if (wanted == demolishFx) in.skip(33);
            if (wanted == demolishMore) in.skip(3 * 33 + 1);
            in.skip(33); // Whose car did it.
            const auto victim = link(in);
            decoder.vector(in);
            decoder.vector(in);
            const auto car = victim ? cars.find(*victim) : cars.end();
            if (car == cars.end()) break;
            const float time = out.time.back();
            // The same one is sent again whenever the car that did it comes back into view.
            if (time - car->second.fell < 5.f) break;
            car->second.fell = time;
            car->second.state.here = false;
            if (const int player = playerOf(car->second); player >= 0) out.demos.push_back({now, player});
            break;
        }
        default: in.ok = false;
        }
    }
    void share(const Tank& tank)
    {
        if (const auto car = cars.find(tank.car); tank.linked && car != cars.end()) car->second.state.boost = tank.amount / 2.55f;
    }
};

// Nearest point of a car's body to the ball, roughly: the box is 118 long, 84 wide and 36 tall.
inline float gapToBall(const BodyState& car, Vec3 at, Vec3 ball)
{
    const Vec3 right{car.forward.y * car.up.z - car.forward.z * car.up.y, car.forward.z * car.up.x - car.forward.x * car.up.z,
                     car.forward.x * car.up.y - car.forward.y * car.up.x};
    const auto away = ball - at;
    const auto past = [](float along, float half) { return std::max(0.f, std::abs(along) - half); };
    return length({past(dot(away, car.forward) - 13.f, 60.f), past(dot(away, right), 43.f), past(dot(away, car.up) - 20.f, 19.f)});
}

// The ball changed its path in a way no bounce explains, with a car right there.
inline void findTouches(MatchTrack& track)
{
    int before = -1;
    std::vector<int> latest(track.players.size(), -100);
    for (int i = 1; i < track.frames(); ++i) {
        const auto& ball = track.ballAt(i);
        const auto& last = before < 0 ? track.ballAt(i - 1) : track.ballAt(before);
        if (!ball.here || !last.here) { before = -1; continue; }
        const int from = before < 0 ? i - 1 : before;
        if (ball.at.x == last.at.x && ball.at.y == last.at.y && ball.at.z == last.at.z && dot(ball.speed - last.speed, ball.speed - last.speed) == 0.f) {
            if (i - from > 6) before = -1;
            else if (before < 0) before = i - 1;
            continue; // Nothing new was sent.
        }
        before = -1;
        const float passed = track.time[static_cast<std::size_t>(i)] - track.time[static_cast<std::size_t>(from)];
        if (passed <= 0.f || passed > .4f || distance(ball.at, last.at) > 6500.f * passed + 100.f) continue;
        auto change = ball.speed - last.speed * (1.f - .03f * passed);
        change.z -= field::gravity * passed;
        const float reach = field::ballRadius + 12.f;
        const auto near = [&](Vec3 at) {
            Vec3 out;
            if (at.z < reach + std::max(0.f, -last.speed.z) * passed) out.z = 1.f;
            else if (at.z > field::ceiling - reach - std::max(0.f, last.speed.z) * passed) out.z = 1.f;
            if (std::abs(at.x) > field::side - reach - 40.f - std::abs(last.speed.x) * passed) out.x = 1.f;
            if (std::abs(at.y) > field::end - reach - 40.f - std::abs(last.speed.y) * passed) out.y = 1.f;
            if (std::abs(at.x) + std::abs(at.y) > 8064.f - 1.4f * reach - length(last.speed) * passed) out.x = out.y = 1.f;
            return out;
        };
        auto surface = near(last.at);
        const auto here = near(ball.at);
        surface = {std::max(surface.x, here.x), std::max(surface.y, here.y), std::max(surface.z, here.z)};
        // The curves at the foot of a wall can turn it any way.
        if ((surface.x > 0.f || surface.y > 0.f) && std::min(last.at.z, ball.at.z) < 420.f) surface.z = 1.f;
        const Vec3 rest{surface.x > 0.f ? 0.f : change.x, surface.y > 0.f ? 0.f : change.y, surface.z > 0.f ? 0.f : change.z};
        const bool bounces = surface.x + surface.y + surface.z > 0.f;
        int who = -1;
        float nearest = 1e9f;
        for (int p = 0; p < static_cast<int>(track.players.size()); ++p) {
            float gap = 1e9f;
            const auto& a = track.car(p, from);
            const auto& b = track.car(p, i);
            if (!a.here && !b.here) continue;
            const auto& start = a.here ? a : b;
            for (int s = 0; s <= 6; ++s) {
                const float t = passed * static_cast<float>(s) / 6.f;
                gap = std::min(gap, gapToBall(start, start.at + start.speed * t, last.at + last.speed * t));
                if (b.here) gap = std::min(gap, gapToBall(b, b.at - b.speed * t, ball.at - ball.speed * t));
            }
            if (gap < nearest) nearest = gap, who = p;
        }
        if (who < 0) continue;
        const float turned = length(rest), all = length(change);
        const bool touch = nearest < field::ballRadius + 14.f ? turned > 45.f || all > 120.f
            : nearest < field::ballRadius + 75.f && (turned > (bounces ? 160.f : 70.f));
        if (!touch) continue;
        if (track.time[static_cast<std::size_t>(i)] - track.time[static_cast<std::size_t>(std::max(0, latest[static_cast<std::size_t>(who)]))] > .12f || latest[static_cast<std::size_t>(who)] < 0)
            track.touches.push_back({i, who});
        latest[static_cast<std::size_t>(who)] = i;
    }
}

inline void findPlay(MatchTrack& track, const std::vector<Goal>& goals)
{
    const int frames = track.frames();
    track.live.assign(static_cast<std::size_t>(frames), 0);
    track.goals = goals;
    bool waiting = true, set = false;
    std::size_t goal = 0;
    for (int i = 0; i < frames; ++i) {
        const auto& ball = track.ballAt(i);
        while (goal < goals.size() && i >= goals[goal].frame) ++goal, waiting = true, set = false;
        if (waiting && ball.here && std::abs(ball.at.x) < 5.f && std::abs(ball.at.y) < 5.f && ball.at.z < 110.f && length(ball.speed) < 5.f) set = true;
        else if (waiting && set && ball.here && length(ball.speed) > 50.f) waiting = false, track.kickoffs.push_back(i);
        track.live[static_cast<std::size_t>(i)] = !waiting;
    }
    // A goal's explosion knocks cars out too. That isn't a demolition.
    std::erase_if(track.demos, [&](const Demo& demo) { return !track.live[static_cast<std::size_t>(demo.frame)]; });
    std::ranges::sort(track.demos, {}, &Demo::frame);
}

} // namespace detail

// Empty players when the file can't be followed to its end, so nothing is ever judged on part of a match.
inline MatchTrack readTrack(std::string_view file, const std::vector<Goal>& goals)
{
    detail::TrackReader reader;
    const bool whole = match::walk(file, reader);
    reader.close();
    auto track = std::move(reader.out);
    track.whole = whole;
    if (!whole || track.frames() < 100) { track.players.clear(); return track; }
    std::vector<int> number(track.players.size(), -1);
    int kept = 0;
    for (std::size_t i = 0; i < number.size(); ++i) if (track.players[i].team == 0 || track.players[i].team == 1) number[i] = kept++;
    std::erase_if(track.players, [](const TrackPlayer& player) { return player.team != 0 && player.team != 1; });
    for (auto& pickup : track.pickups) pickup.player = number[static_cast<std::size_t>(pickup.player)];
    std::erase_if(track.pickups, [](const Pickup& pickup) { return pickup.player < 0; });
    for (auto& demo : track.demos) demo.player = number[static_cast<std::size_t>(demo.player)];
    std::erase_if(track.demos, [](const Demo& demo) { return demo.player < 0; });
    track.boostError = reader.corrections ? reader.boostError / static_cast<double>(reader.corrections) : 0.;
    detail::findPlay(track, goals);
    detail::findTouches(track);
    return track;
}

} // namespace ascend::replays
