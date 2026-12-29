#pragma once

// Plays the looping clip of each mechanic in the Mechanics Lab. Decoding is Windows' own Media Foundation, on a
// worker thread. Windows N editions come without it, and there the lab draws its simulated preview instead.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace ascend::media {

// Whether this PC can decode at all. Loads nothing until it is first asked.
bool available();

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

} // namespace ascend::media
