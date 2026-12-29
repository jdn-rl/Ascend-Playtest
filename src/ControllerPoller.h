#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>

namespace training {

struct ControllerSample {
    std::chrono::steady_clock::time_point sampledAt{};
    std::uint32_t buttons = 0;
    std::uint16_t shotButtons = 0;
    float rightStickY = 0.f;
    bool focused = false;
    bool xinput = false;
    bool playStation = false;

    bool current(std::chrono::steady_clock::time_point now) const
    {
        return focused && now - sampledAt <= std::chrono::milliseconds(150);
    }
};

// Windows controller discovery can block. The game thread only copies the last completed sample.
class ControllerPoller {
public:
    template<class Read>
    void start(Read read)
    {
        worker_ = std::jthread([this, read = std::move(read)](std::stop_token stop) mutable {
            while (!stop.stop_requested()) {
                auto sample = read();
                sample.sampledAt = std::chrono::steady_clock::now();
                {
                    std::lock_guard lock(mutex_);
                    latest_ = sample;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        });
    }

    ControllerSample latest() const
    {
        std::lock_guard lock(mutex_);
        return latest_;
    }

    void stop()
    {
        if (!worker_.joinable()) return;
        worker_.request_stop();
        worker_.join();
    }

private:
    mutable std::mutex mutex_;
    ControllerSample latest_;
    std::jthread worker_;
};

} // namespace training
