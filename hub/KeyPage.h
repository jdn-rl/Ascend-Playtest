#pragma once
// Picks up Epic's one-time key once Epic's page shows it, without touching the browser: it only reads the text of the
// window in front, the way a screen reader does, and only while that window's title is the address of the key page.
// The login page has another title, so it is never read.

#include <atomic>
#include <functional>
#include <string>
#include <string_view>
#include <thread>

namespace ascend::hub {

bool isKeyPage(std::wstring_view title);
std::string keyOn(void* window); // The key a browser window shows, or nothing. For a thread without windows of its own.

class KeyPage {
public:
    explicit KeyPage(std::function<void(std::string)> found) : found_(std::move(found)) {} // Called from the reading thread.
    ~KeyPage() { stop(); }
    void start();
    void stop();
    bool reading() const { return reading_; }

private:
    void read();
    std::function<void(std::string)> found_;
    std::atomic<bool> reading_ = false;
    std::thread thread_;
};

} // namespace ascend::hub
