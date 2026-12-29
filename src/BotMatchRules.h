#pragma once

// Bot Matches: what the menu offers and how the match is asked for. See TeamBots.h for how the bots play.

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace training::bot_match {

inline constexpr int glyph = 13;
inline constexpr int warmupTarget = 9;

inline constexpr std::array sizeNames{"Duel", "Doubles", "Standard"};
inline constexpr std::array rankNames{"Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "SSL"};
inline constexpr std::array rankButtons{"Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champ", "SSL"};

inline constexpr int topRank = static_cast<int>(rankNames.size()) - 1;

// The strengths a rank stands for, first and last. Up to 23 they are the levels in TeamBots.h, with Grand Champion
// playing the two strongest of those, which the player judged Grand Champion when they were offered as SSL. SSL is
// the separate bot in QuestionBot.h.
inline constexpr int grandChampion = topRank - 1, sslLevel = 24;
struct Range { int low, high; };
inline constexpr Range levels(int rank) {
    rank = std::clamp(rank, 0, topRank);
    return rank == topRank ? Range{sslLevel, sslLevel} : rank == grandChampion ? Range{22, 23} : Range{rank * 3 + 1, rank * 3 + 3};
}

// Each bot is somewhere within the rank, like the players in a real lobby.
inline int levelFor(int rank, unsigned roll) {
    const auto range = levels(rank);
    return range.low + static_cast<int>(roll % static_cast<unsigned>(range.high - range.low + 1));
}

inline std::string rangeText(int rank) {
    rank = std::clamp(rank, 0, topRank);
    if (rank == topRank) return "Supersonic Legend";
    return std::string(rankNames[rank]) + " I to " + rankNames[rank] + " III";
}

inline bool validMap(std::string_view map) {
    return !map.empty() && std::ranges::all_of(map, [](unsigned char c) { return std::isalnum(c) || c == '_'; });
}

// Starts the game's own offline match, with its kickoffs, clock, score and replays.
inline std::string launchCommand(std::string_view map, int teamSize) {
    if (!validMap(map)) return {};
    return "open " + std::string(map) + "?Playtest?game=TAGame.GameInfo_Soccar_TA?GameTags=BotsHard,PlayerCount"
        + std::to_string(std::clamp(teamSize, 1, 3) * 2);
}

} // namespace training::bot_match
