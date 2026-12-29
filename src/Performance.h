#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <map>
#include <mutex>
#include <numeric>
#include <ostream>
#include <string_view>
#include <vector>

namespace training::perf {

using Clock = std::chrono::steady_clock;
inline std::atomic_bool enabled{false};

inline void writeHeader(std::ostream& out)
{
    out << "path,samples,avg_us,p95_us,p99_us,max_us,over_1ms,over_4ms\n";
}

inline void writeRow(std::ostream& out, std::string_view name, std::vector<double> values)
{
    if (values.empty()) return;
    std::sort(values.begin(), values.end());
    const auto percentile = [&](std::size_t percent) {
        return values[(values.size() * percent + 99) / 100 - 1];
    };
    const auto over = [&](double limit) {
        return values.end() - std::upper_bound(values.begin(), values.end(), limit);
    };
    out << std::fixed << std::setprecision(3) << name << ',' << values.size() << ','
        << std::accumulate(values.begin(), values.end(), 0.0) / values.size() << ','
        << percentile(95) << ',' << percentile(99) << ',' << values.back() << ','
        << over(1000.) << ',' << over(4000.) << '\n';
}

struct Samples {
    static constexpr std::size_t capacity = 32768;
    std::vector<double> values;
    std::size_t cursor = 0;
};

inline std::mutex mutex;
inline std::map<std::string_view, Samples> samples;

inline void record(std::string_view name, double elapsed)
{
    std::lock_guard lock(mutex);
    auto& series = samples[name];
    if (series.values.empty()) series.values.reserve(Samples::capacity);
    if (series.values.size() < Samples::capacity) {
        series.values.push_back(elapsed);
    } else {
        series.values[series.cursor] = elapsed;
        series.cursor = (series.cursor + 1) % Samples::capacity;
    }
}

inline void reset()
{
    std::lock_guard lock(mutex);
    samples.clear();
}

inline void write(std::ostream& out)
{
    decltype(samples) snapshot;
    {
        std::lock_guard lock(mutex);
        snapshot = samples;
    }
    writeHeader(out);
    for (auto& [name, series] : snapshot) writeRow(out, name, std::move(series.values));
}

class Scope {
public:
    explicit Scope(const char* name) noexcept
    {
        if (!enabled.load(std::memory_order_relaxed)) return;
        name_ = name;
        start_ = Clock::now();
    }

    ~Scope()
    {
        if (!name_) return;
        const auto elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start_).count();
        try { record(name_, elapsed); } catch (...) {}
    }

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    const char* name_ = nullptr;
    Clock::time_point start_;
};

} // namespace training::perf
