#pragma once
// Public replays' players' current ranks. The game can't look them up: signing in to Rocket League's service would
// drop the running game. So the plugin lists who it wants in one file, and Ascend.exe writes what it finds, with the
// game closed, to another.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace ascend::ranks {

inline constexpr const char* wantedName = "Ascend-ranks-wanted.txt"; // One "platform:id" a line.
inline constexpr const char* foundName = "Ascend-player-ranks.txt";  // "platform:id day playlist:tier ..."
inline constexpr int recentDays = 30; // Older matches keep what ballchasing says: today's rank says little about them.

struct Player {
    long long day = 0;        // When it was looked up, in days since 1970.
    std::map<int, int> tiers; // By Rocket League's playlist number. Empty when the service had nothing.
};
using Players = std::map<std::string, Player>;

// The service takes only Steam and Epic ids as ballchasing gives them. Empty for the rest.
inline std::string serviceId(const std::string& account)
{
    const auto colon = account.find(':');
    if (colon == std::string::npos) return {};
    const auto platform = account.substr(0, colon), id = account.substr(colon + 1);
    if (platform == "steam" && id.size() == 17 && id.find_first_not_of("0123456789") == std::string::npos) return "Steam|" + id + "|0";
    if (platform == "epic" && id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos) return "Epic|" + id + "|0";
    return {};
}

inline long long today()
{
    return std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()).time_since_epoch().count();
}

inline bool recent(int yyyymmdd, long long now)
{
    using namespace std::chrono;
    const sys_days played = year{yyyymmdd / 10000} / month{static_cast<unsigned>(yyyymmdd / 100 % 100)} / day{static_cast<unsigned>(yyyymmdd % 100)};
    return yyyymmdd > 0 && now - played.time_since_epoch().count() <= recentDays;
}

// A player's tier for a match on this ballchasing playlist: that mode's, else their best of 1v1, 2v2 and 3v3.
inline int tierFor(const Player& player, const std::string& playlist)
{
    const auto of = [&player](int number) {
        const auto found = player.tiers.find(number);
        return found == player.tiers.end() ? 0 : found->second;
    };
    constexpr std::pair<const char*, int> modes[]{{"duels", 10}, {"doubles", 11}, {"standard", 13}, {"hoops", 27},
        {"rumble", 28}, {"dropshot", 29}, {"snowday", 30}};
    for (const auto& [name, number] : modes)
        if (playlist.ends_with(name) && of(number)) return of(number);
    int best = 0;
    for (const int number : {10, 11, 13}) best = of(number) > best ? of(number) : best;
    return best;
}

// The lobby's average, as My Replays shows it. 0 when nobody's is known.
inline int lobbyTier(const Players& known, const std::vector<std::string>& accounts, const std::string& playlist)
{
    int sum = 0, count = 0;
    for (const auto& account : accounts)
        if (const auto found = known.find(account); found != known.end())
            if (const int tier = tierFor(found->second, playlist)) sum += tier, ++count;
    return count ? (sum + count / 2) / count : 0;
}

inline Players readPlayers(const std::filesystem::path& file)
{
    Players out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
        std::istringstream fields(line);
        std::string account, pair;
        Player player;
        if (!(fields >> account >> player.day)) continue;
        while (fields >> pair)
            if (const auto colon = pair.find(':'); colon != std::string::npos)
                player.tiers[std::atoi(pair.c_str())] = std::atoi(pair.c_str() + colon + 1);
        out[account] = std::move(player);
    }
    return out;
}

inline void writePlayers(const std::filesystem::path& file, const Players& players)
{
    const auto next = std::filesystem::path{file} += ".tmp";
    {
        std::ofstream out(next, std::ios::trunc);
        for (const auto& [account, player] : players) {
            out << account << ' ' << player.day;
            for (const auto& [playlist, tier] : player.tiers) out << ' ' << playlist << ':' << tier;
            out << '\n';
        }
        if (!out) return;
    }
    std::error_code error;
    std::filesystem::rename(next, file, error);
}

inline std::set<std::string> readWanted(const std::filesystem::path& file)
{
    std::set<std::string> out;
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);)
        if (!serviceId(line).empty()) out.insert(line);
    return out;
}

} // namespace ascend::ranks
