#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <mutex>
#include <ostream>
#include <thread>

namespace training {

enum class SaveFile { heatmap, daily, settings, records, sessions, trainingTime, benchmarks, trainingStreak, stats, rings, tested, areas, chase, activity, freestyle, aim, count };

class SaveWriter {
public:
    using Write = std::function<void(std::ostream&)>;

    ~SaveWriter();
    void enqueue(SaveFile file, std::filesystem::path path, Write write);
    void flushAndStop();
    unsigned takeFailures();

private:
    using Clock = std::chrono::steady_clock;
    struct Job {
        std::filesystem::path path;
        Write write;
        Clock::time_point due;
    };

    void run();
    bool save(const Job& job, SaveFile file);

    std::array<Job, static_cast<std::size_t>(SaveFile::count)> jobs_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    std::atomic_uint failures_{0};
    std::thread worker_;
};

} // namespace training
