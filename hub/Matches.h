#pragma once
// A match from Rocket League's match history, and the rules for keeping and naming its replay. No files and no network.

#include "Json.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace ascend::hub {

// ---- Playlists ----

struct Group { const char* key; const char* name; };
// In the order the settings show them. The keys are the ones in config.json.
inline constexpr std::array groups{
    Group{"ranked_1v1", "Ranked 1v1"}, Group{"ranked_2v2", "Ranked 2v2"}, Group{"ranked_3v3", "Ranked 3v3"},
    Group{"casual", "Casual"}, Group{"tournaments", "Tournaments"}, Group{"extra_modes", "Extra Modes"}, Group{"private", "Private"}};
enum GroupIndex { ranked1v1, ranked2v2, ranked3v3, casual, tournaments, extraModes, privateMatches };

struct Playlist {
    std::string name;
    int group = extraModes;
    bool ranked = false;
    bool operator==(const Playlist&) const = default;
};

inline std::optional<Playlist> knownPlaylist(int id)
{
    struct Row { int id; const char* name; int group; bool ranked; };
    static constexpr Row rows[]{
        {0, "Casual", casual, false}, {1, "Casual 1v1", casual, false}, {2, "Casual 2v2", casual, false},
        {3, "Casual 3v3", casual, false}, {4, "Casual 4v4", casual, false}, {6, "Private", privateMatches, false},
        {10, "Ranked 1v1", ranked1v1, true}, {11, "Ranked 2v2", ranked2v2, true}, {13, "Ranked 3v3", ranked3v3, true},
        {15, "Snow Day", extraModes, false}, {17, "Hoops", extraModes, false}, {18, "Rumble", extraModes, false},
        {22, "Tournament", tournaments, false}, {23, "Dropshot", extraModes, false}, {27, "Ranked Hoops", extraModes, true},
        {28, "Ranked Rumble", extraModes, true}, {29, "Ranked Dropshot", extraModes, true}, {30, "Ranked Snow Day", extraModes, true},
        {31, "Haunted Ball", extraModes, false}, {32, "Beach Ball", extraModes, false}, {33, "Rugby", extraModes, false},
        {34, "Tournament", tournaments, false}, {35, "Rocket Labs", extraModes, false}, {37, "Rum Shot", extraModes, false},
        {38, "Heatseeker", extraModes, false}, {41, "Boomer Ball", extraModes, false}, {43, "Heatseeker 2v2", extraModes, false},
        {44, "Winter Breakaway", extraModes, false}, {46, "Gridiron", extraModes, false}, {47, "Super Cube", extraModes, false},
        {48, "Tactical Rumble", extraModes, false}, {49, "Spring Loaded", extraModes, false}, {50, "Speed Demon", extraModes, false},
        {54, "Knockout", extraModes, false}, {55, "Thirdwheel", extraModes, false}};
    for (const auto& row : rows)
        if (row.id == id) return Playlist{row.name, row.group, row.ranked};
    return std::nullopt;
}

// A playlist added after this app was built counts as an extra mode. `ranked` is Rocket League's own current ranked
// list, used only for those.
inline Playlist playlistOf(int id, const std::set<int>& ranked = {})
{
    if (const auto known = knownPlaylist(id)) return *known;
    const bool rated = ranked.contains(id);
    return {(rated ? "Ranked Playlist " : "Playlist ") + std::to_string(id), extraModes, rated};
}

// ---- One match, from the player's side ----

enum class Outcome { win, loss, draw, noContest, unknown };
inline constexpr std::array outcomeWords{"WIN", "LOSS", "DRAW", "NOCONTEST", "UNKNOWN"};

struct Match {
    std::string guid;
    long long timestamp = 0;
    int playlistId = -1;
    Playlist playlist;
    int score0 = 0, score1 = 0, winner = -1;
    bool overtime = false, noContest = false;
    int myTeam = -1;                  // -1 when it couldn't be told.
    std::string link;                 // Signed. Never logged.
    std::optional<double> mmrChange;  // Ranked matches only.
    int lobbyTier = 0;                // The lobby's average skill tier, 1 to 22. Ranked matches only.
    std::string player;

    Outcome outcome() const
    {
        if (noContest) return Outcome::noContest;
        if (myTeam < 0) return Outcome::unknown;
        int won = winner;
        if (won != 0 && won != 1) {
            if (score0 == score1) return Outcome::draw;
            won = score0 > score1 ? 0 : 1;
        }
        return won == myTeam ? Outcome::win : Outcome::loss;
    }
    const char* outcomeWord() const { return outcomeWords[static_cast<std::size_t>(outcome())]; }
    // The player's own goals come first.
    std::string score() const
    {
        const int mine = myTeam == 1 ? score1 : score0, theirs = myTeam == 1 ? score0 : score1;
        return std::to_string(mine) + "-" + std::to_string(theirs);
    }
    int goalDifference() const { return std::abs(score0 - score1); }
    std::tm playedAt() const
    {
        std::tm local{};
        const std::time_t when = timestamp;
        localtime_s(&local, &when);
        return local;
    }
};

inline std::string dateText(const std::tm& when, const char* format)
{
    char text[64]{};
    std::strftime(text, sizeof(text), format, &when);
    return text;
}

// One entry of the match history. Nothing when it has no match in it.
inline std::optional<Match> readMatch(const Json& entry, const std::string& account, const std::string& name, const std::set<int>& ranked = {})
{
    const auto& info = entry["Match"];
    Match match;
    match.guid = info["MatchGUID"].text();
    if (match.guid.empty()) return std::nullopt;
    match.timestamp = static_cast<long long>(info["RecordStartTimestamp"].real());
    match.playlistId = static_cast<int>(info["Playlist"].real(-1));
    match.playlist = playlistOf(match.playlistId, ranked);
    match.score0 = info["Team0Score"].number();
    match.score1 = info["Team1Score"].number();
    match.winner = static_cast<int>(info["WinningTeam"].real(-1));
    match.overtime = info["bOverTime"].truth();
    match.noContest = info["bNoContest"].truth();
    match.link = entry["ReplayUrl"].text();
    match.player = name;

    const auto same = [](std::string a, std::string b) {
        const auto lower = [](std::string& text) { for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
        lower(a), lower(b);
        return a == b;
    };
    const auto& players = info["Players"].items();
    const Json* me = nullptr;
    for (const auto& player : players) {
        const auto id = player["PlayerID"].text();
        const auto first = id.find('|'), last = id.find('|', first + 1);
        if (first != std::string::npos && same(id.substr(first + 1, last == std::string::npos ? last : last - first - 1), account)) { me = &player; break; }
    }
    // A linked Steam or console account has a different id, so fall back to a name only one player has.
    if (!me && !name.empty() && std::ranges::count_if(players, [&](const Json& p) { return p["PlayerName"].text() == name; }) == 1)
        me = &*std::ranges::find_if(players, [&](const Json& p) { return p["PlayerName"].text() == name; });
    if (me) {
        const auto team = (*me)["LastTeam"].real(-1.);
        if (team == 0. || team == 1.) match.myTeam = static_cast<int>(team);
        if (const auto shown = (*me)["PlayerName"].text(); !shown.empty()) match.player = shown;
    }
    if (match.playlist.ranked) {
        // The history gives the rating before and after as Mu. The MMR players know is Mu * 20 + 100. No rating before
        // means a first placement match, where a change would be the whole rating.
        if (me && (*me)["Skills"].object() && (*me)["Skills"]["bValid"].truth(true)) {
            const double before = (*me)["Skills"]["PrevMu"].real(), after = (*me)["Skills"]["Mu"].real();
            if (before != 0. && after != 0.) match.mmrChange = (after - before) * 20.;
        }
        int sum = 0, count = 0;
        for (const auto& player : players) {
            const int tier = player["Skills"]["Tier"].number();
            if (tier > 0 && tier <= 22 && player["Skills"]["bValid"].truth(true)) sum += tier, ++count;
        }
        if (count) match.lobbyTier = (sum + count / 2) / count;
    }
    return match;
}

// ---- What to keep ----

struct Filters {
    bool rankedOnly = false;
    std::array<bool, groups.size()> playlists{true, true, true, true, true, true, true};
    int outcome = 0;             // As outcomeKeys.
    int maxGoalDifference = -1;  // -1 is no limit.
    bool operator==(const Filters&) const = default;
};
inline constexpr std::array outcomeKeys{"all", "wins", "losses", "overtime"};

// Why a match isn't kept, or nothing when it is. Decided from the history alone, before any download.
inline std::optional<std::string> skipReason(const Match& match, const Filters& filters)
{
    const auto group = static_cast<std::size_t>(match.playlist.group);
    if (filters.rankedOnly && !match.playlist.ranked) return "Not a ranked match";
    if (!filters.playlists[group]) return std::string{groups[group].name} + " is turned off";
    if (filters.outcome == 1 || filters.outcome == 2) {
        if (match.outcome() == Outcome::unknown) return "Couldn't tell which team you were on";
        if (match.outcome() != (filters.outcome == 1 ? Outcome::win : Outcome::loss)) return filters.outcome == 1 ? "Not a win" : "Not a loss";
    }
    if (filters.outcome == 3 && !match.overtime) return "No overtime";
    if (filters.maxGoalDifference >= 0 && match.goalDifference() > filters.maxGoalDifference)
        return "Decided by " + std::to_string(match.goalDifference()) + " goals";
    return std::nullopt;
}

// ---- Names ----

inline constexpr const char* defaultName = "{player} {mode} {outcome}";
inline constexpr std::array namePresets{defaultName, "{date}_{time}_{playlist}_{result}_{score}", "{date} {result} {score}"};
struct NamePart { const char* key; const char* label; };
inline constexpr std::array nameParts{
    NamePart{"player", "Player"}, NamePart{"mode", "Mode"}, NamePart{"outcome", "Win/Loss"}, NamePart{"date", "Date"}, NamePart{"time", "Time"},
    NamePart{"playlist", "Playlist"}, NamePart{"result", "Result"}, NamePart{"score", "Score"}, NamePart{"overtime", "Overtime"}, NamePart{"id", "Match ID"}};
inline constexpr std::size_t longestName = 120; // Leaves room for the folders in Windows' path limit.

inline bool forbiddenInNames(char c) { return static_cast<unsigned char>(c) < ' ' || std::string_view{"<>:\"/\\|?*"}.find(c) != std::string_view::npos; }

inline std::string partText(std::string_view part, const Match& match)
{
    if (part == "player") return match.player.empty() ? "Player" : match.player;
    if (part == "mode") {
        auto name = match.playlist.name;
        for (const auto& [size, word] : {std::pair{"1v1", "Duel"}, std::pair{"2v2", "Doubles"}, std::pair{"3v3", "Standard"}, std::pair{"4v4", "Quads"}})
            if (const auto at = name.find(size); at != std::string::npos) name.replace(at, 3, word);
        return name;
    }
    if (part == "outcome") {
        constexpr std::array words{"Win", "Loss", "Draw", "No Contest", ""};
        return words[static_cast<std::size_t>(match.outcome())];
    }
    if (part == "date") return dateText(match.playedAt(), "%Y-%m-%d");
    if (part == "time") return dateText(match.playedAt(), "%H-%M");
    if (part == "playlist") {
        auto name = match.playlist.name;
        std::erase_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)); });
        return name;
    }
    if (part == "result") return match.outcomeWord();
    if (part == "score") return match.score();
    if (part == "overtime") return match.overtime ? "OT" : "";
    if (part == "id") return match.guid;
    return {};
}

// Splits a pattern into plain text and {parts}. `text` and `part` are called in order.
template <class Text, class Part>
void walkName(std::string_view pattern, Text text, Part part)
{
    while (!pattern.empty()) {
        const auto open = pattern.find('{');
        const auto close = open == std::string_view::npos ? open : pattern.find_first_of("{}", open + 1);
        const auto inside = close == std::string_view::npos || pattern[close] != '}' ? std::string_view{} : pattern.substr(open + 1, close - open - 1);
        const bool word = !inside.empty() && std::ranges::all_of(inside, [](char c) { return c == '_' || std::isalnum(static_cast<unsigned char>(c)); });
        if (!word) {
            const auto upTo = open == std::string_view::npos ? pattern.size() : open + 1;
            text(pattern.substr(0, upTo));
            pattern.remove_prefix(upTo);
        } else {
            text(pattern.substr(0, open));
            part(inside);
            pattern.remove_prefix(close + 1);
        }
    }
}

// Why a pattern can't be used, or nothing when it is fine.
inline std::string nameProblem(std::string_view pattern)
{
    if (pattern.find_first_not_of(" \t") == std::string_view::npos) return "Enter a name.";
    std::string rest, wrong;
    walkName(pattern, [&](std::string_view text) { rest += text; }, [&](std::string_view part) {
        if (std::ranges::none_of(nameParts, [&](const NamePart& known) { return part == known.key; }) && wrong.empty())
            wrong = "{" + std::string{part} + "} isn't one of the parts.";
    });
    if (!wrong.empty()) return wrong;
    if (rest.find_first_of("{}") != std::string::npos) return "A { or } is missing its other half.";
    if (const auto bad = std::ranges::find_if(rest, forbiddenInNames); bad != rest.end())
        return std::string{"Windows doesn't allow "} + *bad + " in file names.";
    if (rest.size() > longestName / 2) return "That name is too long.";
    return {};
}

// The file name without .replay.
inline std::string buildName(std::string_view pattern, const Match& match)
{
    std::string name;
    walkName(pattern, [&](std::string_view text) { name += text; }, [&](std::string_view part) { name += partText(part, match); });
    const auto separator = [](char c) { return c == '_' || c == '-' || c == ' '; };
    if (pattern.find("{overtime}") != std::string_view::npos && !match.overtime) {
        // Don't leave a double separator where OT would be.
        std::string single;
        for (std::size_t i = 0; i < name.size(); ++i) {
            single += name[i];
            if (!separator(name[i])) continue;
            // On to the last of the same separator before the next letter.
            auto last = i;
            for (auto next = i + 1; next < name.size() && separator(name[next]); ++next)
                if (name[next] == name[i]) last = next;
            i = last;
        }
        name = single;
        while (!name.empty() && separator(name.back())) name.pop_back();
        name.erase(0, std::min(name.size(), name.find_first_not_of("_- ")));
    }
    std::erase_if(name, forbiddenInNames);
    // Never cut a letter of more than one byte in half.
    if (name.size() > longestName) {
        auto end = longestName;
        while (end && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
        name.resize(end);
    }
    name.erase(0, std::min(name.size(), name.find_first_not_of(' ')));
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
    auto stem = name.substr(0, name.find('.'));
    for (auto& c : stem) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool device = stem == "con" || stem == "prn" || stem == "aux" || stem == "nul"
        || (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && std::isdigit(static_cast<unsigned char>(stem[3])));
    return name.empty() || device ? "_" + name : name;
}

inline Match sampleMatch()
{
    Match match;
    match.guid = "0A1B2C3D4E5F60718293A4B5C6D7E8F9";
    std::tm when{};
    when.tm_year = 126, when.tm_mon = 11, when.tm_mday = 21, when.tm_hour = 22, when.tm_min = 15, when.tm_isdst = -1;
    match.timestamp = std::mktime(&when);
    match.playlistId = 11;
    match.playlist = playlistOf(11);
    match.score0 = 3, match.score1 = 2, match.winner = 0, match.myTeam = 0;
    match.overtime = true;
    match.player = "Player";
    return match;
}

// ---- Ascend's replay calendar ----

// One match for Ascend-match-log.txt: date, minute of the day, playlist, result, MMR change, match ID and, when known,
// the lobby's average skill tier.
inline std::string logLine(const Match& match)
{
    const auto when = match.playedAt();
    char change[32] = "?";
    if (match.mmrChange) std::snprintf(change, sizeof(change), "%.2f", *match.mmrChange);
    const int result = match.outcome() == Outcome::win ? 1 : match.outcome() == Outcome::loss ? -1 : 0;
    auto row = dateText(when, "%Y%m%d") + '\t' + std::to_string(when.tm_hour * 60 + when.tm_min) + '\t' + std::to_string(match.playlistId)
        + '\t' + std::to_string(result) + '\t' + change + '\t' + match.guid;
    if (match.lobbyTier) row += '\t' + std::to_string(match.lobbyTier);
    return row;
}

// ---- Epic's one-time code ----

// The code from Epic's page, given the whole page. With `exact`, a bare code is fine too. Otherwise 32 letters and
// digits on the clipboard could be anything.
inline std::string findCode(std::string_view text, bool exact = false)
{
    const auto isCode = [](std::string_view code) {
        return code.size() == 32 && std::ranges::all_of(code, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
    };
    constexpr std::string_view name = "\"authorizationCode\"";
    for (auto at = text.find(name); at != std::string_view::npos; at = text.find(name, at + 1)) {
        auto rest = text.substr(at + name.size());
        const auto skip = [&rest] { while (!rest.empty() && static_cast<unsigned char>(rest[0]) <= ' ') rest.remove_prefix(1); };
        skip();
        if (!rest.starts_with(':')) continue;
        rest.remove_prefix(1);
        skip();
        if (rest.size() > 33 && rest[0] == '"' && rest[33] == '"' && isCode(rest.substr(1, 32))) return std::string{rest.substr(1, 32)};
    }
    if (!exact) return {};
    while (!text.empty() && (static_cast<unsigned char>(text.front()) <= ' ' || text.front() == '"')) text.remove_prefix(1);
    while (!text.empty() && (static_cast<unsigned char>(text.back()) <= ' ' || text.back() == '"')) text.remove_suffix(1);
    return isCode(text) ? std::string{text} : std::string{};
}

} // namespace ascend::hub
