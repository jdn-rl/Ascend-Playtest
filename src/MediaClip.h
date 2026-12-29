#pragma once

// Plays the small files that ship with the Mechanics Lab: Sensei's voice lines and the looping clips of each
// mechanic. Decoding is Windows' own Media Foundation, on worker threads. Windows N editions come without it,
// and there the lab simply stays silent and draws its simulated preview instead.
//
// Lines the player rewrote have no recording. Windows' speech voice reads those, offline.

#include "MechanicsLabLines.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace ascend::media {

struct Sound {
    std::vector<std::int16_t> samples; // Mono.
    unsigned rate = 0;
};

// Whether this PC can decode at all. Loads nothing until it is first asked.
bool available();
std::optional<Sound> decodeSound(std::span<const std::byte> file);

// One silent clip, looping while somebody keeps asking for its frames.
class Clip {
public:
    Clip() = default;
    ~Clip() { close(); }
    Clip(const Clip&) = delete;
    Clip& operator=(const Clip&) = delete;

    void open(const std::filesystem::path& file); // Does nothing if this file is already playing.
    void close();
    // Copies the newest picture (BGRA, top row first). False when nothing changed since the last call.
    bool frame(std::vector<std::uint8_t>& pixels, unsigned& width, unsigned& height);
    bool failed() const { return failed_; }
    float seconds() const { return seconds_; }    // Where the picture on screen is in the loop.
    const std::filesystem::path& file() const { return file_; }

private:
    void run(std::filesystem::path file);

    std::filesystem::path file_;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::uint8_t> newest_;
    unsigned width_ = 0, height_ = 0;
    bool fresh_ = false, stop_ = false;
    std::chrono::steady_clock::time_point asked_{};
    std::atomic_bool failed_ = false;
    std::atomic<float> seconds_ = 0.f;
};

// Every line Sensei can say, in one file made by tools/voice/make_voice.py.
class VoicePack {
public:
    bool load(const std::filesystem::path& file);
    bool ready() const { return !lines_.empty(); }
    bool has(std::string_view words) const { return lines_.contains(hash(words)); }
    float seconds(std::string_view words) const;       // 0 when he has no recording of it.
    std::vector<std::byte> read(std::string_view words) const;
    std::size_t size() const { return lines_.size(); }
    static std::uint64_t hash(std::string_view words);

private:
    struct Entry { std::uint32_t offset, size, milliseconds; };
    std::filesystem::path file_;
    std::unordered_map<std::uint64_t, Entry> lines_;
};

// Sensei's synthetic voice is shelved for now (player, December 15, 2026): he talks in subtitles only, and the
// voice switches are hidden. Set this to bring him back, then rebuild the voice pack with tools/voice/make_voice.py.
inline constexpr bool senseiSpeaks = false;

// Says one line at a time. A new line cuts off the one before it.
class Voice {
public:
    Voice() = default;
    ~Voice() { close(); }
    Voice(const Voice&) = delete;
    Voice& operator=(const Voice&) = delete;

    // Also reads the player's rewritten lines, from AscendSenseiLines.txt in the player's data folder.
    bool load(const std::filesystem::path& pack, const std::filesystem::path& userFolder = {})
    {
        lines_.load((userFolder.empty() ? pack.parent_path().parent_path() : userFolder) / "AscendSenseiLines.txt");
        return pack_.load(pack);
    }
    // Volumes are from 0 to 1.
    void say(std::string words, float volume);    // A line of his, or the player's version of it if there is one.
    void speak(std::string words, float volume);  // These words, in Windows' voice.
    void record(std::string words, float volume); // His recording, whatever the player wrote.
    void hush();
    void close();
    bool speaking() const { return speaking_; }
    bool speechFailed() const { return speechFailed_; } // Windows could not read the last rewritten line.
    const VoicePack& pack() const { return pack_; }
    ascend::lab::LineBook& lines() { return lines_; }

private:
    void start(std::string words, float volume, bool windows);
    void run();

    VoicePack pack_;
    ascend::lab::LineBook lines_;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::string next_;
    float volume_ = 1.f;
    bool waiting_ = false, hush_ = false, stop_ = false, windows_ = false;
    std::atomic_bool speaking_ = false, speechFailed_ = false;
};

} // namespace ascend::media
