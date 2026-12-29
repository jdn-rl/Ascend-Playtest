#include "SaveWriter.h"
#include "Performance.h"

#include <algorithm>
#include <fstream>
#include <utility>

namespace training {

SaveWriter::~SaveWriter()
{
    flushAndStop();
}

void SaveWriter::enqueue(SaveFile file, std::filesystem::path path, Write write)
{
    {
        std::lock_guard lock(mutex_);
        if (stopping_) return;
        if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
        auto& job = jobs_[static_cast<std::size_t>(file)];
        // Bound the delay even if rapid updates keep superseding the snapshot.
        const auto due = job.write ? job.due : Clock::now() + std::chrono::milliseconds(100);
        job = {std::move(path), std::move(write), due};
    }
    wake_.notify_one();
}

void SaveWriter::flushAndStop()
{
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
    if (worker_.joinable()) worker_.join();
}

unsigned SaveWriter::takeFailures()
{
    return failures_.exchange(0, std::memory_order_relaxed);
}

// Files that can't be rebuilt keep their previous version next to them.
static bool keepsBackup(SaveFile file) { return file == SaveFile::stats; }

bool SaveWriter::save(const Job& job, SaveFile file)
{
    perf::Scope profile("SaveWriter.disk");
    auto staged = job.path;
    staged.replace_extension(".tmp");
    std::ofstream out(staged, std::ios::trunc);
    if (!out) return false;
    job.write(out);
    out.close();
    if (!out) return false;
    std::error_code error;
    if (keepsBackup(file)) {
        auto backup = job.path;
        std::filesystem::copy_file(job.path, backup.replace_extension(".bak"),
                                   std::filesystem::copy_options::overwrite_existing, error);
        error.clear();
    }
    std::filesystem::rename(staged, job.path, error);
    return !error;
}

void SaveWriter::run()
{
    std::unique_lock lock(mutex_);
    for (;;) {
        auto due = Clock::time_point::max();
        std::size_t i = 0;
        for (; i < jobs_.size(); ++i) {
            const auto& job = jobs_[i];
            if (!job.write) continue;
            if (stopping_ || Clock::now() >= job.due) break;
            due = std::min(due, job.due);
        }
        if (i == jobs_.size()) {
            if (stopping_) return;
            if (due == Clock::time_point::max()) wake_.wait(lock);
            else wake_.wait_until(lock, due);
            continue;
        }
        auto job = std::exchange(jobs_[i], {});
        lock.unlock();
        bool saved = false;
        try { saved = save(job, static_cast<SaveFile>(i)); } catch (...) {}
        lock.lock();
        if (!saved) failures_.fetch_or(1u << i, std::memory_order_relaxed);
    }
}

} // namespace training
