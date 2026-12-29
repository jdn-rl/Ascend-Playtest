#pragma once
// "Launch Rocket League and Watch" in the Ascend app leaves the replay to open here. The plugin picks it up once the
// game is ready for it.

#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace ascend {

struct WatchRequest {
    std::filesystem::path file;
    float seconds = 0.f;
    std::string player; // Whose view to open in. Empty for the usual camera.
};

inline constexpr long long watchRequestLife = 5 * 60; // A start that took longer than this was given up on.

inline bool leaveWatchRequest(const std::filesystem::path& where, const WatchRequest& request, long long now = std::time(nullptr))
{
    const auto path = request.file.u8string();
    auto temporary = where;
    temporary += L".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc | std::ios::binary);
        out << now << '\n' << std::string{path.begin(), path.end()} << '\n' << request.seconds << '\n' << request.player << '\n';
        if (!out) return false;
    }
    std::error_code error;
    std::filesystem::rename(temporary, where, error);
    return !error;
}

// Reads the request and removes it, so it is only ever acted on once.
inline std::optional<WatchRequest> takeWatchRequest(const std::filesystem::path& where, long long now = std::time(nullptr))
{
    std::error_code error;
    if (!std::filesystem::exists(where, error)) return std::nullopt;
    std::string time, path, seconds, player;
    {
        std::ifstream in(where, std::ios::binary);
        if (!in) return std::nullopt;
        std::getline(in, time);
        std::getline(in, path);
        std::getline(in, seconds);
        std::getline(in, player);
    }
    std::filesystem::remove(where, error);
    const long long left = std::strtoll(time.c_str(), nullptr, 10);
    if (path.empty() || now - left > watchRequestLife || left - now > watchRequestLife) return std::nullopt;
    WatchRequest request{std::filesystem::path{std::u8string{path.begin(), path.end()}}, std::strtof(seconds.c_str(), nullptr), player};
    if (request.file.extension() != L".replay" || !std::filesystem::is_regular_file(request.file, error)) return std::nullopt;
    return request;
}

} // namespace ascend
