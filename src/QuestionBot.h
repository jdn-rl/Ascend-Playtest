#pragma once

// The Supersonic Legend bot: "?" by Cosmic Skye (https://github.com/thecosmicskye/QuestionMark, commit b0d7cc5),
// under the GNU AGPL v3.0, see assets/bots/question/LICENSE. Its policy files hold the observation, the network and
// the action table. This fills the tables they read, as packet.py in that repository does, and runs them with ONNX
// Runtime (MIT), which is loaded from beside the files and only when they are there.

#include "NeuralBot.h"

#include "onnxruntime_c_api.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace training::question_mark {
using neural_bot::Action;
using neural_bot::Physics;
using neural_bot::Vec3;

inline constexpr int maxPlayers = 8, columns = 56, stateWidth = 29, padCount = 34, ballWidth = 13, gameWidth = 7;
inline constexpr int decisionWidth = 10; // Action, start delay, then the eight controls.
inline constexpr int interval = 8;       // Physics ticks between decisions.

enum AirState { onGround, jumping, doubleJumping, dodging, inAir };

// A car as the game reports it. The defaults are an Octane standing still.
struct Player {
    int team{}; // 0 blue, 1 orange.
    Physics physics;
    Vec3 forward{1, 0, 0}, up{0, 0, 1};
    float boost{};           // 0 to 100.
    float demoLeft{-1.f};    // Seconds until it is back, or -1.
    float dodgeTimeout{-1.f}; // Seconds left to dodge after a jump, or -1.
    float dodgeElapsed{};    // Seconds since the last dodge, until it lands.
    float dodgeForward{}, dodgeRight{}; // The last dodge's unit direction, until it lands.
    int airState{onGround};
    bool supersonic{}, hasJumped{}, hasDoubleJumped{}, hasDodged{}, isBot{true};
    Vec3 hitbox{120.507f, 86.699f, 38.159f}, hitboxOffset{13.876f, 0.f, 20.755f};
    Action lastInput;
};

struct Frame {
    Physics ball;
    std::vector<Player> players;
    std::array<float, padCount> padTimers{}; // Seconds until each pad is back, in neural_bot::boostLocations order.
    std::array<bool, padCount> padActive{};
    bool kickoff{}, overtime{}, unlimited{};
    float secondsElapsed{}, timeRemaining{};
    int blueScore{}, orangeScore{};
};

// The policy files' pad order: the small pads and then the big ones, each as their place in boostLocations.
inline constexpr std::array<int, padCount> padOrder{
    0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 31, 32, 33,
    15, 18, 29, 30, 3, 4,
};

// ONNX Runtime and the four programs. Loaded once and shared by every match.
class Runtime {
public:
    Runtime() = default;
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    ~Runtime() { release(); }

    bool ready() const { return sessions_[3] != nullptr; }

    bool load(const std::filesystem::path& folder) noexcept
    {
        release();
        try {
            const auto library = std::filesystem::absolute(folder / "onnxruntime.dll");
            library_ = LoadLibraryExW(library.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            if (!library_) return false;
            const auto entry = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(library_, "OrtGetApiBase"));
            api_ = entry ? entry()->GetApi(ORT_API_VERSION) : nullptr;
            if (!api_) return false;
            if (!ok(api_->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "ascend", &env_))) return false;
            ok(api_->DisableTelemetryEvents(env_));
            if (!ok(api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory_))) return false;
            OrtSessionOptions* options{};
            if (!ok(api_->CreateSessionOptions(&options))) return false;
            // One thread, the caller's, and no worker left spinning inside the game.
            bool good = ok(api_->SetIntraOpNumThreads(options, 1)) && ok(api_->SetInterOpNumThreads(options, 1))
                && ok(api_->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL))
                && ok(api_->AddSessionConfigEntry(options, "session.intra_op.allow_spinning", "0"));
            constexpr const wchar_t* files[4]{L"1v1.onnx", L"2v2.onnx", L"3v3.onnx", L"step.onnx"};
            for (int i = 0; i < 4 && good; ++i)
                good = ok(api_->CreateSession(env_, (folder / files[i]).c_str(), options, &sessions_[i]));
            api_->ReleaseSessionOptions(options);
            if (!good) release();
            return good;
        } catch (...) {
            release();
            return false;
        }
    }

    // Moves every car's jump and flip state on by `dt` seconds.
    bool advance(std::vector<float>& players, std::vector<float>& state, float dt) const
    {
        const Input inputs[]{{"players", players.data(), {maxPlayers, columns}, 2}, {"state", state.data(), {maxPlayers, stateWidth}, 2},
                             {"dt", &dt, {}, 0}};
        return run(3, inputs, "where_13", state.data(), state.size());
    }

    // `rows` are the deciding cars' places among the players. Fills decisionWidth values for each.
    bool decide(int teamSize, std::vector<float>& players, std::vector<float>& state, std::array<float, ballWidth>& ball,
                std::array<float, padCount * 3>& pads, std::array<float, gameWidth>& game, std::vector<std::int64_t>& rows,
                std::vector<float>& out) const
    {
        const auto count = static_cast<std::int64_t>(rows.size());
        out.resize(rows.size() * decisionWidth);
        const Input inputs[]{{"players", players.data(), {maxPlayers, columns}, 2}, {"state", state.data(), {maxPlayers, stateWidth}, 2},
                             {"ball", ball.data(), {ballWidth}, 1}, {"pads", pads.data(), {padCount, 3}, 2},
                             {"game", game.data(), {gameWidth}, 1}, {"rows", rows.data(), {count}, 1, true}};
        return run(std::clamp(teamSize, 1, 3) - 1, inputs, "cat_13", out.data(), out.size());
    }

private:
    struct Input {
        const char* name;
        void* data;
        std::array<std::int64_t, 2> shape;
        int rank;
        bool whole{};
    };

    bool ok(OrtStatus* status) const
    {
        if (!status) return true;
        api_->ReleaseStatus(status);
        return false;
    }

    bool run(int session, std::span<const Input> inputs, const char* output, float* into, std::size_t size) const
    {
        if (!ready()) return false;
        std::array<const char*, 6> names{};
        std::array<OrtValue*, 6> values{};
        bool good = true;
        for (std::size_t i = 0; i < inputs.size() && good; ++i) {
            const auto& input = inputs[i];
            std::size_t count = 1;
            for (int k = 0; k < input.rank; ++k) count *= static_cast<std::size_t>(input.shape[k]);
            names[i] = input.name;
            good = ok(api_->CreateTensorWithDataAsOrtValue(memory_, input.data, count * (input.whole ? sizeof(std::int64_t) : sizeof(float)),
                input.rank ? input.shape.data() : nullptr, input.rank,
                input.whole ? ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64 : ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &values[i]));
        }
        OrtValue* result{};
        good = good && ok(api_->Run(sessions_[session], nullptr, names.data(), values.data(), inputs.size(), &output, 1, &result));
        float* data{};
        good = good && ok(api_->GetTensorMutableData(result, reinterpret_cast<void**>(&data)));
        if (good) std::copy_n(data, size, into);
        if (result) api_->ReleaseValue(result);
        for (auto* value : values)
            if (value) api_->ReleaseValue(value);
        return good;
    }

    void release() noexcept
    {
        if (api_) {
            for (auto*& session : sessions_)
                if (session) { api_->ReleaseSession(session); session = nullptr; }
            if (memory_) { api_->ReleaseMemoryInfo(memory_); memory_ = nullptr; }
            if (env_) { api_->ReleaseEnv(env_); env_ = nullptr; }
            api_ = nullptr;
        }
        // The library stays loaded: ONNX Runtime does not come apart safely while the process runs.
        library_ = nullptr;
    }

    HMODULE library_{};
    const OrtApi* api_{};
    OrtEnv* env_{};
    OrtMemoryInfo* memory_{};
    std::array<OrtSession*, 4> sessions_{};
};

// Drives one team's bot cars through one match.
class Pilot {
public:
    // Holds the first decision of each round back by this many ticks, so two teams don't decide on the same one.
    void stagger(int ticks) { stagger_ = ticks; }

    void reset()
    {
        const int ticks = stagger_;
        *this = Pilot{};
        stagger_ = ticks;
    }

    // Once every physics tick while the ball is in play. `own` are the cars it drives, all on one team, as places in
    // `frame.players`, and `out` gets their controls.
    bool tick(const Runtime& runtime, int now, const Frame& frame, std::span<const int> own, std::span<Action> out)
    {
        const int count = static_cast<int>(frame.players.size());
        if (!runtime.ready() || own.empty() || out.size() < own.size() || count > maxPlayers) return false;
        for (int index : own)
            if (index < 0 || index >= count) return false;
        if (now == last_) return answer(own, out);
        if (last_ >= 0 && (now < last_ || now - last_ > 120)) reset();
        const float dt = read_ < 0 ? 0.f : static_cast<float>(now - read_) / 120.f;
        last_ = read_ = now;
        if (next_ < 0) next_ = now + stagger_;
        const bool deciding = now >= next_;
        if (!deciding) start(now);
        fill(frame, own);
        if (!runtime.advance(players_, state_, dt)) return false;
        if (deciding) {
            const int team = frame.players[own[0]].team;
            int mates = 0;
            for (const auto& player : frame.players) mates += player.team == team;
            rows_.assign(own.begin(), own.end());
            if (!runtime.decide(std::max(mates, count - mates), players_, state_, ball_, pads_, game_, rows_, decisions_)) return false;
            for (std::size_t i = 0; i < own.size(); ++i) {
                const float* d = decisions_.data() + i * decisionWidth;
                auto& pending = pending_[own[i]];
                pending.at = now + static_cast<int>(d[1]);
                pending.action = {d[2], d[3], d[4], d[5], d[6], d[7] > .5f, d[8] > .5f, d[9] > .5f};
            }
            next_ = now + interval;
        }
        start(now);
        return answer(own, out);
    }

    // What a car was really sent, when something else drove it this tick: the policy reads it as its own last command.
    void sent(int index, const Action& action)
    {
        if (index >= 0 && index < maxPlayers) held_[index] = action;
    }

private:
    struct Pending {
        int at{-1};
        Action action;
    };

    // A decided command starts at its chosen tick.
    void start(int now)
    {
        for (int i = 0; i < maxPlayers; ++i)
            if (pending_[i].at >= 0 && now >= pending_[i].at) {
                held_[i] = pending_[i].action;
                pending_[i].at = -1;
            }
    }

    bool answer(std::span<const int> own, std::span<Action> out) const
    {
        for (std::size_t i = 0; i < own.size(); ++i) out[i] = held_[own[i]];
        return true;
    }

    static void put(float*& at, std::initializer_list<float> values)
    {
        at = std::copy(values.begin(), values.end(), at);
    }

    static void put(float*& at, const Action& a)
    {
        put(at, {a.throttle, a.steer, a.pitch, a.yaw, a.roll, float(a.jump), float(a.boost), float(a.handbrake)});
    }

    // The columns are those of the policy's manifest.
    void fill(const Frame& frame, std::span<const int> own)
    {
        std::fill(players_.begin(), players_.end(), 0.f);
        for (std::size_t i = 0; i < frame.players.size(); ++i) {
            const auto& p = frame.players[i];
            float* at = players_.data() + i * columns;
            const auto f = p.forward, u = p.up;
            const Vec3 right{u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x};
            const float pitch = std::atan2(f.z, std::hypot(f.x, f.y)), yaw = std::atan2(f.y, f.x), roll = std::atan2(-right.z, u.z);
            const auto& at3 = p.physics.position;
            const auto& v = p.physics.velocity;
            const auto& w = p.physics.angularVelocity;
            put(at, {1.f, float(p.team), at3.x, at3.y, at3.z, v.x, v.y, v.z, w.x, w.y, w.z, pitch, yaw, roll});
            put(at, {f.x, f.y, f.z, right.x, right.y, right.z, u.x, u.y, u.z});
            put(at, {p.boost, p.demoLeft, float(p.supersonic), float(p.airState), float(p.hasJumped), float(p.hasDoubleJumped),
                     float(p.hasDodged), p.dodgeElapsed, p.dodgeForward, p.dodgeRight});
            put(at, {p.hitbox.x, p.hitbox.y, p.hitbox.z, p.hitboxOffset.x, p.hitboxOffset.y, p.hitboxOffset.z});
            put(at, p.lastInput);
            const bool mine = std::find(own.begin(), own.end(), static_cast<int>(i)) != own.end();
            put(at, mine ? held_[i] : Action{});
            put(at, {p.dodgeTimeout});
        }
        const auto& b = frame.ball;
        ball_ = {1.f, b.position.x, b.position.y, b.position.z, b.velocity.x, b.velocity.y, b.velocity.z,
                 b.angularVelocity.x, b.angularVelocity.y, b.angularVelocity.z, 0.f, 0.f, 0.f};
        for (int i = 0; i < padCount; ++i) {
            const int pad = padOrder[i];
            pads_[i * 3] = frame.padTimers[pad];
            pads_[i * 3 + 1] = frame.padActive[pad] ? 1.f : 0.f;
            pads_[i * 3 + 2] = neural_bot::boostLocations[pad].z > 72.f ? 1.f : 0.f;
        }
        game_ = {frame.kickoff ? 2.f : 3.f, frame.secondsElapsed, frame.timeRemaining, float(frame.overtime), float(frame.unlimited),
                 float(frame.blueScore), float(frame.orangeScore)};
    }

    int last_{-1}, read_{-1}, next_{-1}, stagger_{};
    std::array<Action, maxPlayers> held_{};
    std::array<Pending, maxPlayers> pending_{};
    std::vector<float> players_ = std::vector<float>(maxPlayers * columns), state_ = std::vector<float>(maxPlayers * stateWidth), decisions_;
    std::vector<std::int64_t> rows_;
    std::array<float, ballWidth> ball_{};
    std::array<float, padCount * 3> pads_{};
    std::array<float, gameWidth> game_{};
};

} // namespace training::question_mark
