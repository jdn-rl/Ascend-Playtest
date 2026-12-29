#pragma once
// What the Replays tab knows about replays, with no game or window code: reading a replay
// header, filtering, the calendar numbers, and the two small files Ascend keeps beside them.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ascend::replays {

struct Player {
    std::string name;
    int team = 0, score = 0, goals = 0, assists = 0, saves = 0, shots = 0;
    std::string account; // "steam:7656..." when it is a Steam account.
    bool pro = false;    // ballchasing.com marks the account as a pro's.
};

struct Goal {
    std::string player;
    int team = 0, frame = 0;
};

struct Save {
    int team = 0, frame = 0;
    std::string player; // From the recorded match (ReplayMatch.h). Empty when that couldn't be read.
};

struct Replay {
    std::vector<std::filesystem::path> files; // Every copy. The first is the one that plays.
    std::string id, matchGuid, title, map, matchType;
    std::string owner; // Who saved it.
    std::string self;  // The player's name in it, as it was then. Empty when they aren't listed.
    std::string label; // Shown when the player hasn't named it: "Jdnn Ranked Duel Loss".
    int date = 0;   // yyyymmdd, local time. 0 when the file couldn't say.
    int minute = 0; // Minutes after midnight.
    int teamSize = 0, score0 = 0, score1 = 0, myTeam = 0, frames = 0;
    int rank = 0; // The lobby's average skill tier, from the match log. Replay files don't carry it.
    float fps = 30.f;
    bool forfeit = false;
    bool readable = false;
    bool others = false; // Someone else's game: the player isn't listed in it, so it doesn't count toward them.
    std::vector<Player> players;
    std::vector<Goal> goals;

    int mine() const { return myTeam == 0 ? score0 : score1; }
    int theirs() const { return myTeam == 0 ? score1 : score0; }
    int result() const { return !readable || mine() == theirs() ? 0 : mine() > theirs() ? 1 : -1; }
    int seconds() const { return fps > 0.f ? static_cast<int>(static_cast<float>(frames) / fps) : 0; }
};

// ---- Header ------------------------------------------------------------------------------

namespace detail {

struct Reader {
    std::string_view bytes;
    std::size_t at = 0;
    bool ok = true;

    bool take(void* out, std::size_t count)
    {
        if (!ok || count > bytes.size() - at) return ok = false;
        std::memcpy(out, bytes.data() + at, count);
        at += count;
        return true;
    }
    template <class T> T value()
    {
        T out{};
        take(&out, sizeof(T));
        return out;
    }
    // Length-prefixed, null-terminated. A negative length means UTF-16.
    std::string text()
    {
        const auto length = value<std::int32_t>();
        if (!ok || length == 0) return {};
        const bool wide = length < 0;
        const std::uint64_t units = wide ? -static_cast<std::int64_t>(length) : length;
        const std::uint64_t size = units * (wide ? 2 : 1);
        if (size > bytes.size() - at) {
            ok = false;
            return {};
        }
        std::string out;
        const auto* raw = reinterpret_cast<const unsigned char*>(bytes.data() + at);
        const auto utf8 = [&out](unsigned code) {
            if (code < 0x80) out += static_cast<char>(code);
            else if (code < 0x800) {
                out += static_cast<char>(0xC0 | code >> 6);
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else {
                out += static_cast<char>(0xE0 | code >> 12);
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            }
        };
        for (std::uint64_t i = 0; i + 1 < units; ++i)
            utf8(wide ? raw[i * 2] | raw[i * 2 + 1] << 8 : raw[i]);
        at += static_cast<std::size_t>(size);
        return out;
    }
};

struct Property;
using Properties = std::map<std::string, Property>;
struct Property {
    std::variant<std::monostate, std::int64_t, double, std::string, std::vector<Properties>> data;
};

// Where each property sits, start and end. "None" is where the list stops.
using Spans = std::map<std::string, std::pair<std::size_t, std::size_t>>;

inline bool readProperties(Reader& in, Properties& out, int depth, Spans* spans = nullptr)
{
    if (depth > 8) return in.ok = false;
    while (in.ok) {
        const auto start = in.at;
        const auto name = in.text();
        if (name == "None") {
            if (spans) (*spans)[name] = {start, in.at};
            return in.ok;
        }
        const auto type = in.text();
        in.value<std::int64_t>(); // Size. Not dependable across game versions, so each type is read in full.
        Property property;
        if (type == "IntProperty") property.data = static_cast<std::int64_t>(in.value<std::int32_t>());
        else if (type == "QWordProperty") property.data = in.value<std::int64_t>();
        else if (type == "FloatProperty") property.data = static_cast<double>(in.value<float>());
        else if (type == "StrProperty" || type == "NameProperty") property.data = in.text();
        else if (type == "BoolProperty") {
            property.data = static_cast<std::int64_t>(in.value<std::uint8_t>());
            // Some older builds wrote four bytes. The next name's length tells which.
            std::int32_t next = 0;
            if (in.bytes.size() - in.at >= 4) std::memcpy(&next, in.bytes.data() + in.at, 4);
            if (next <= 0 || next >= 256) {
                char extra[3];
                in.take(extra, 3);
            }
        } else if (type == "ByteProperty") {
            const auto kind = in.text();
            if (kind == "None") in.value<std::uint8_t>();
            else if (kind.starts_with("OnlinePlatform_")) property.data = kind;
            else property.data = in.text();
        } else if (type == "StructProperty") {
            in.text();
            Properties inner;
            readProperties(in, inner, depth + 1);
        } else if (type == "ArrayProperty") {
            const auto count = in.value<std::int32_t>();
            if (count < 0 || count > 4096) return in.ok = false;
            std::vector<Properties> items(static_cast<std::size_t>(count));
            for (auto& item : items)
                if (!readProperties(in, item, depth + 1)) return false;
            property.data = std::move(items);
        } else return in.ok = false;
        if (spans) (*spans)[name] = {start, in.at};
        out.insert_or_assign(name, std::move(property));
    }
    return false;
}

inline std::int64_t integer(const Properties& values, const char* name)
{
    const auto found = values.find(name);
    const auto* value = found == values.end() ? nullptr : std::get_if<std::int64_t>(&found->second.data);
    return value ? *value : 0; // The game leaves out anything that is zero.
}
inline std::string string(const Properties& values, const char* name)
{
    const auto found = values.find(name);
    const auto* value = found == values.end() ? nullptr : std::get_if<std::string>(&found->second.data);
    return value ? *value : std::string{};
}
inline const std::vector<Properties>* list(const Properties& values, const char* name)
{
    const auto found = values.find(name);
    return found == values.end() ? nullptr : std::get_if<std::vector<Properties>>(&found->second.data);
}

} // namespace detail

// The header's length, from the first eight bytes of a file. 0 when it isn't plausible.
inline std::size_t headerBytes(std::string_view start)
{
    if (start.size() < 8) return 0;
    std::int32_t length = 0;
    std::memcpy(&length, start.data(), 4);
    return length > 16 && length < (1 << 20) ? static_cast<std::size_t>(length) : 0;
}

// `header` is the block that follows the first eight bytes.
inline bool parseHeader(std::string_view header, Replay& out)
{
    detail::Reader in{header};
    const auto major = in.value<std::int32_t>();
    const auto minor = in.value<std::int32_t>();
    if (major >= 868 && minor >= 18) in.value<std::int32_t>();
    if (!in.text().starts_with("TAGame.Replay")) return false;
    detail::Properties all;
    if (!detail::readProperties(in, all, 0)) return false;
    out.id = detail::string(all, "Id");
    out.matchGuid = detail::string(all, "MatchGUID");
    if (out.matchGuid.empty()) out.matchGuid = detail::string(all, "MatchGuid");
    out.title = detail::string(all, "ReplayName");
    out.map = detail::string(all, "MapName");
    out.matchType = detail::string(all, "MatchType");
    out.owner = detail::string(all, "PlayerName");
    out.teamSize = static_cast<int>(detail::integer(all, "TeamSize"));
    out.score0 = static_cast<int>(detail::integer(all, "Team0Score"));
    out.score1 = static_cast<int>(detail::integer(all, "Team1Score"));
    out.myTeam = static_cast<int>(detail::integer(all, "PrimaryPlayerTeam"));
    out.frames = static_cast<int>(detail::integer(all, "NumFrames"));
    out.forfeit = detail::integer(all, "bForfeit") != 0;
    if (const auto found = all.find("RecordFPS"); found != all.end())
        if (const auto* fps = std::get_if<double>(&found->second.data); fps && *fps > 0.)
            out.fps = static_cast<float>(*fps);
    int year = 0, month = 0, day = 0, hour = 0, minute = 0;
    if (std::sscanf(detail::string(all, "Date").c_str(), "%d-%d-%d %d-%d", &year, &month, &day, &hour, &minute) >= 3) {
        out.date = year * 10000 + month * 100 + day;
        out.minute = hour * 60 + minute;
    }
    if (const auto* rows = detail::list(all, "PlayerStats"))
        for (const auto& row : *rows) {
            out.players.push_back({detail::string(row, "Name"), static_cast<int>(detail::integer(row, "Team")),
                static_cast<int>(detail::integer(row, "Score")), static_cast<int>(detail::integer(row, "Goals")),
                static_cast<int>(detail::integer(row, "Assists")), static_cast<int>(detail::integer(row, "Saves")),
                static_cast<int>(detail::integer(row, "Shots")), {}});
            const auto account = static_cast<std::uint64_t>(detail::integer(row, "OnlineID"));
            if (account && detail::string(row, "Platform") == "OnlinePlatform_Steam")
                out.players.back().account = "steam:" + std::to_string(account);
        }
    if (const auto* rows = detail::list(all, "Goals"))
        for (const auto& row : *rows)
            out.goals.push_back({detail::string(row, "PlayerName"), static_cast<int>(detail::integer(row, "PlayerTeam")),
                                 static_cast<int>(detail::integer(row, "frame"))});
    out.readable = true;
    return true;
}

// The saves, from the marks the game's own timeline shows. They sit after the recorded match, so this needs the
// whole file. Empty when the file isn't understood.
inline std::vector<Save> readSaves(std::string_view file)
{
    const auto header = headerBytes(file);
    if (!header || file.size() < 16 + header) return {};
    detail::Reader in{file.substr(16 + header)}; // Past the second block's length and checksum too.
    const auto skip = [&in](std::int64_t count, std::int64_t each) {
        const auto left = static_cast<std::int64_t>(in.bytes.size() - in.at);
        if (!in.ok || count < 0 || count > left / each) in.ok = false;
        else in.at += static_cast<std::size_t>(count * each);
    };
    for (auto levels = in.value<std::int32_t>(); in.ok && levels > 0; --levels) in.text();
    skip(in.value<std::int32_t>(), 12); // Keyframes.
    skip(in.value<std::int32_t>(), 1);  // The recorded match.
    for (auto lines = in.value<std::int32_t>(); in.ok && lines > 0; --lines) {
        in.value<std::int32_t>();
        in.text();
        in.text();
    }
    std::vector<Save> out;
    for (auto marks = in.value<std::int32_t>(); in.ok && marks > 0; --marks) {
        const auto kind = in.text();
        const auto frame = in.value<std::int32_t>();
        if (in.ok && (kind == "Team0Save" || kind == "Team1Save")) out.push_back({kind[4] - '0', frame, {}});
    }
    return out;
}

// One mark of the timeline.
struct Moment {
    bool save = false;
    int number = 0; // Goal 1, goal 2. Saves are counted apart.
    int team = 0, frame = 0;
    std::string player; // Whose view it opens in. Empty when the file leaves two teammates possible.
    std::string who;    // As shown.
};

// The timeline says who scored but only which team saved, and the recorded match can't always be read. One name is certain when nobody else on that team has a save,
// otherwise both teammates of a 2v2 are named, and a bigger group is just the team.
inline std::vector<Moment> moments(const std::vector<Goal>& goals, const std::vector<Save>& saves, const std::vector<Player>& players)
{
    std::vector<Moment> out;
    for (const auto& goal : goals) out.push_back({false, 0, goal.team, goal.frame, goal.player, goal.player});
    for (const auto& save : saves) {
        if (!save.player.empty()) {
            out.push_back({true, 0, save.team, save.frame, save.player, save.player});
            continue;
        }
        std::vector<const Player*> team, savers;
        for (const auto& player : players)
            if (player.team == save.team) {
                team.push_back(&player);
                if (player.saves > 0) savers.push_back(&player);
            }
        const auto& likely = savers.empty() ? team : savers;
        Moment moment{true, 0, save.team, save.frame, {}, {}};
        if (likely.size() == 1) moment.player = moment.who = likely[0]->name;
        else if (likely.size() == 2) moment.who = likely[0]->name + " or " + likely[1]->name;
        out.push_back(std::move(moment));
    }
    std::ranges::stable_sort(out, {}, &Moment::frame);
    int counted[2]{};
    for (auto& moment : out) {
        moment.number = ++counted[moment.save];
        if (moment.who.empty()) moment.who = moment.team ? "Orange" : "Blue";
    }
    return out;
}

// Where a mark is drawn on the timeline.
struct Stacked {
    float x = 0.f;
    int level = 0; // 0 sits on the line, the rest above it.
};
// Marks stay at their own moment. Ones too close to stand side by side share the earliest one's spot, one above the other.
inline std::vector<Stacked> stacked(const std::vector<float>& sorted, float slot)
{
    std::vector<Stacked> out;
    for (const float x : sorted)
        if (out.empty() || x - out.back().x >= slot) out.push_back({x, 0});
        else out.push_back({out.back().x, out.back().level + 1});
    return out;
}

// ---- Renaming ----------------------------------------------------------------------------

// The checksum stored in bytes 4-7 of a replay, over the header block.
inline std::uint32_t checksum(std::string_view header)
{
    std::uint32_t crc = 0x10340DFE;
    for (const unsigned char byte : header) {
        crc ^= static_cast<std::uint32_t>(byte) << 24;
        for (int bit = 0; bit < 8; ++bit) crc = crc & 0x80000000u ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    }
    return ~crc;
}

// The whole file with another name in its header, which is the name the game's own list shows.
// Nothing comes back unless the file is understood exactly, so a strange one is never touched.
inline std::optional<std::string> renamedFile(std::string_view file, const std::string& name)
{
    const auto length = headerBytes(file);
    if (!length || file.size() < 8 + length) return std::nullopt;
    const auto header = file.substr(8, length);
    std::uint32_t stored = 0;
    std::memcpy(&stored, file.data() + 4, 4);
    if (checksum(header) != stored) return std::nullopt;

    detail::Reader in{header};
    const auto major = in.value<std::int32_t>();
    const auto minor = in.value<std::int32_t>();
    if (major >= 868 && minor >= 18) in.value<std::int32_t>();
    if (!in.text().starts_with("TAGame.Replay")) return std::nullopt;
    detail::Properties all;
    detail::Spans spans;
    if (!detail::readProperties(in, all, 0, &spans)) return std::nullopt;

    const auto put = [](std::string& out, auto value) { out.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
    const auto text = [&put](std::string& out, const std::string& value) {
        if (std::ranges::all_of(value, [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
            put(out, static_cast<std::int32_t>(value.size() + 1));
            out.append(value.c_str(), value.size() + 1);
            return;
        }
        std::u16string wide;
        for (std::size_t i = 0; i < value.size();) {
            const auto lead = static_cast<unsigned char>(value[i]);
            const std::size_t bytes = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            unsigned code = bytes == 1 ? lead : lead & (0xFFu >> (bytes + 1));
            for (std::size_t k = 1; k < bytes && i + k < value.size(); ++k)
                code = code << 6 | (static_cast<unsigned char>(value[i + k]) & 0x3F);
            wide += static_cast<char16_t>(bytes == 4 ? '?' : code);
            i += bytes;
        }
        put(out, -static_cast<std::int32_t>(wide.size() + 1));
        for (const char16_t unit : wide) put(out, unit);
        put(out, char16_t{0});
    };
    std::string property;
    if (!name.empty()) { // The game leaves an unnamed replay's name out altogether.
        std::string value;
        text(value, name);
        text(property, "ReplayName");
        text(property, "StrProperty");
        put(property, static_cast<std::int64_t>(value.size()));
        property += value;
    }
    const auto old = spans.find("ReplayName");
    const auto from = old != spans.end() ? old->second.first : spans.at("None").first;
    const auto to = old != spans.end() ? old->second.second : from;
    const auto changed = std::string{header.substr(0, from)} + property + std::string{header.substr(to)};

    Replay before, after;
    if (!parseHeader(header, before) || !parseHeader(changed, after) || after.title != name || after.id != before.id
        || after.date != before.date || after.goals.size() != before.goals.size() || after.players.size() != before.players.size())
        return std::nullopt;
    std::string out;
    out.reserve(file.size() + 256);
    put(out, static_cast<std::int32_t>(changed.size()));
    put(out, checksum(changed));
    out += changed;
    out += file.substr(8 + length);
    return out;
}

// What a ballchasing.com key looks like. Only this shape is ever picked up from the clipboard by itself.
inline bool looksLikeApiKey(std::string_view text)
{
    return text.size() == 40 && std::ranges::all_of(text, [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    });
}

// ---- Dates -------------------------------------------------------------------------------

inline std::chrono::sys_days toDays(int date)
{
    using namespace std::chrono;
    return sys_days{year{date / 10000} / month{static_cast<unsigned>(date / 100 % 100)}
                    / day{static_cast<unsigned>(date % 100)}};
}
inline int fromDays(std::chrono::sys_days days)
{
    const std::chrono::year_month_day value{days};
    return static_cast<int>(value.year()) * 10000 + static_cast<int>(static_cast<unsigned>(value.month())) * 100
        + static_cast<int>(static_cast<unsigned>(value.day()));
}
inline int daysInMonth(int year, int month)
{
    using namespace std::chrono;
    const year_month_day_last last{std::chrono::year{year} / std::chrono::month{static_cast<unsigned>(month)} / std::chrono::last};
    return static_cast<int>(static_cast<unsigned>(last.day()));
}
// 0 is Sunday.
inline int weekdayOf(int date)
{
    return static_cast<int>(std::chrono::weekday{toDays(date)}.c_encoding());
}

// ---- Filtering ---------------------------------------------------------------------------

struct Filter {
    std::string search;       // Matched against the replay's name only.
    int mode = 0;             // 0 all, 1-3 team size, 4 anything else.
    int result = 0;           // 0 all, 1 wins, 2 losses.
    int from = 0, to = 0;     // yyyymmdd, both inclusive. 0 is open.
    bool favorites = false;
    bool narrows() const { return mode || result || from || to || favorites; } // Apart from the search.
    bool operator==(const Filter&) const = default;
};

inline std::string lower(std::string_view text)
{
    std::string out{text};
    std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return out;
}

// A title a program made up, not the player: Ascend Replays' "2026-12-21_22-15_Ranked2v2_Win_3-2" or an uploader's
// "2025-08-18.18.26 Player Ranked Duel Loss". Each has a date and a result.
inline bool generatedTitle(std::string_view title)
{
    bool dated = false, result = false;
    std::string word;
    for (std::size_t i = 0; i <= title.size(); ++i) {
        if (i < title.size() && title[i] != ' ' && title[i] != '_') { word += title[i]; continue; }
        const auto digit = [&](std::size_t at) { return word[at] >= '0' && word[at] <= '9'; };
        dated |= word.size() >= 10 && word[4] == '-' && word[7] == '-' && digit(0) && digit(1) && digit(2) && digit(3)
            && digit(5) && digit(6) && digit(8) && digit(9);
        const auto plain = lower(word);
        result |= plain == "win" || plain == "loss" || plain == "draw";
        word.clear();
    }
    return dated && result;
}

// What such a title says was played, or nothing.
inline std::string generatedKind(std::string_view title)
{
    if (!generatedTitle(title)) return {};
    auto plain = lower(title);
    std::erase_if(plain, [](char c) { return c == ' ' || c == '_'; });
    const auto has = [&plain](const char* text) { return plain.find(text) != std::string::npos; };
    const bool ranked = has("ranked") && !has("unranked"), casual = has("casual") || has("unranked");
    if (has("tournament")) return "Tournament";
    if (!ranked && !casual) return {};
    const std::string start = ranked ? "Ranked" : "Casual";
    for (const auto& [text, size] : {std::pair{"1v1", " Duel"}, {"duel", " Duel"}, {"2v2", " Doubles"}, {"doubles", " Doubles"}, {"3v3", " Standard"}, {"standard", " Standard"}})
        if (has(text)) return start + size;
    return start;
}

inline std::string modeWord(int teamSize)
{
    return teamSize == 1 ? "Duel" : teamSize == 2 ? "Doubles" : teamSize == 3 ? "Standard" : teamSize == 4 ? "Quads" : "Match";
}

// The playlists worth naming, by Rocket League's own number.
inline std::string playlistKind(int playlist)
{
    switch (playlist) {
    case 1: return "Casual Duel";
    case 2: return "Casual Doubles";
    case 3: return "Casual Standard";
    case 4: return "Casual Quads";
    case 10: return "Ranked Duel";
    case 11: return "Ranked Doubles";
    case 13: return "Ranked Standard";
    case 22: case 34: return "Tournament";
    case 27: return "Ranked Hoops";
    case 28: return "Ranked Rumble";
    case 29: return "Ranked Dropshot";
    case 30: return "Ranked Snow Day";
    default: return {};
    }
}

// "Ranked 2v2" as the game words it, "Ranked Doubles".
inline std::string modeNames(std::string text)
{
    for (const auto& [size, word] : {std::pair{"1v1", "Duel"}, {"2v2", "Doubles"}, {"3v3", "Standard"}, {"4v4", "Quads"}})
        for (auto at = text.find(size); at != std::string::npos; at = text.find(size)) text.replace(at, 3, word);
    return text;
}

// The same name with one letter dressed up, as "Cherry" and "Cħerry".
inline bool dressedUp(std::string_view a, std::string_view b)
{
    const auto letters = [](std::string_view text) {
        std::vector<std::string_view> out;
        for (std::size_t at = 0, next = 1; at < text.size(); at = next++) {
            while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) ++next;
            out.push_back(text.substr(at, next - at));
        }
        return out;
    };
    const auto one = letters(a), two = letters(b);
    if (one.size() != two.size()) return false;
    int dressed = 0;
    for (std::size_t i = 0; i < one.size(); ++i)
        if (one[i] != two[i]) {
            if ((one[i].size() == 1) == (two[i].size() == 1)) return false; // Exactly one of the two is the plain letter.
            ++dressed;
        }
    return dressed == 1;
}

// Every name the player has gone by in these replays. Names get changed, so it is the one seen most, and any other
// that was on most of some month's games and never in a match beside one of those (a teammate would be).
inline std::set<std::string> ownNames(const std::vector<Replay>& replays)
{
    std::map<std::string, int> total;
    std::map<int, std::pair<int, std::map<std::string, int>>> months; // Games, and games by name.
    for (const auto& replay : replays) {
        std::set<std::string> here;
        for (const auto& player : replay.players) here.insert(player.name);
        if (here.empty()) continue;
        auto& month = months[replay.date / 100];
        ++month.first;
        for (const auto& name : here) ++total[name], ++month.second[name];
    }
    std::set<std::pair<int, std::string>> usual; // Most games first below.
    for (const auto& [date, month] : months)
        for (const auto& [name, count] : month.second)
            if (count >= 2 && count * 2 > month.first) usual.emplace(total[name], name);
    std::set<std::string> own;
    if (total.empty()) return own;
    own.insert(std::ranges::max_element(total, {}, [](const auto& entry) { return entry.second; })->first);
    const auto addUnlessBeside = [&](const std::string& name) {
        const bool beside = std::ranges::any_of(replays, [&](const Replay& replay) {
            return std::ranges::find(replay.players, name, &Player::name) != replay.players.end()
                && std::ranges::any_of(replay.players, [&](const Player& player) { return own.contains(player.name); });
        });
        if (!beside) own.insert(name);
    };
    for (auto next = usual.rbegin(); next != usual.rend(); ++next) addUnlessBeside(next->second);
    for (const auto& [name, count] : total) // Too few games to stand out, but plainly one of the names above.
        if (!own.contains(name) && std::ranges::any_of(own, [&](const std::string& mine) { return dressedUp(mine, name); }))
            addUnlessBeside(name);
    return own;
}

// "Jdnn Ranked Duel Loss", the way replay uploaders name them. A match nothing calls ranked is just "Jdnn Duel Loss".
inline std::string replayLabel(const Replay& replay, const std::string& me, int playlist)
{
    if (!replay.readable) return {};
    const bool owned = std::ranges::find(replay.players, replay.owner, &Player::name) != replay.players.end();
    const bool mine = std::ranges::find(replay.players, me, &Player::name) != replay.players.end();
    const auto& name = !mine && owned ? replay.owner : me;
    auto kind = playlistKind(playlist);
    if (kind.empty()) kind = generatedKind(replay.title);
    if (kind.empty()) kind = replay.matchType == "Tournament" ? "Tournament"
        : (replay.matchType == "Private" ? "Private " : "") + modeWord(replay.teamSize);
    const int result = replay.result();
    return (name.empty() ? "Player" : name) + " " + kind + (result > 0 ? " Win" : result < 0 ? " Loss" : " Draw");
}

// Favorites are Ascend's own. A name waits here until it has been written into the replay file.
struct Marks {
    std::map<std::string, std::string> names;
    std::set<std::string> favorites;

    std::string nameOf(const Replay& replay) const
    {
        const auto found = names.find(replay.id);
        return found != names.end() ? found->second : generatedTitle(replay.title) ? std::string{} : replay.title;
    }
    void read(std::istream& in)
    {
        std::string line;
        while (std::getline(in, line)) {
            if (line.size() < 3 || line[1] != '\t') continue;
            const auto rest = line.substr(2);
            if (line[0] == 'F') favorites.insert(rest);
            else if (const auto tab = rest.find('\t'); line[0] == 'N' && tab != std::string::npos)
                names[rest.substr(0, tab)] = rest.substr(tab + 1);
        }
    }
    void write(std::ostream& out) const
    {
        for (const auto& [id, name] : names) out << "N\t" << id << '\t' << name << '\n';
        for (const auto& id : favorites) out << "F\t" << id << '\n';
    }
};

inline bool matches(const Replay& replay, const Filter& filter, const Marks& marks)
{
    if (!filter.search.empty()) {
        const auto name = marks.nameOf(replay);
        if (lower(name.empty() ? replay.label : name).find(lower(filter.search)) == std::string::npos) return false;
    }
    if (filter.mode && (filter.mode == 4 ? replay.teamSize >= 1 && replay.teamSize <= 3 : replay.teamSize != filter.mode))
        return false;
    if (filter.result && replay.result() != (filter.result == 1 ? 1 : -1)) return false;
    if (filter.from && replay.date < filter.from) return false;
    if (filter.to && replay.date > filter.to) return false;
    if (filter.favorites && !marks.favorites.contains(replay.id)) return false;
    return true;
}

// ---- Match log and calendar --------------------------------------------------------------

// One finished online match, written by the Ascend Replays app from the match history. Rocket League closes
// BakkesMod for online play, so Ascend itself never sees these. It is the only source of MMR.
struct MatchRecord {
    int date = 0, minute = 0, playlist = 0;
    int result = 0;             // 1 won, -1 lost, 0 unknown.
    std::optional<float> mmr;   // Change in rating. Ranked matches only.
    std::string guid;
    int rank = 0;               // The lobby's average skill tier. Ranked matches only.
};

inline std::string formatMatch(const MatchRecord& match)
{
    std::ostringstream out;
    out << match.date << '\t' << match.minute << '\t' << match.playlist << '\t' << match.result << '\t';
    if (match.mmr) out << *match.mmr;
    else out << '?';
    out << '\t' << match.guid;
    if (match.rank > 0) out << '\t' << match.rank;
    return out.str();
}
// A later line for the same match replaces the earlier one, so a rating that arrives late is just appended.
inline std::vector<MatchRecord> readMatches(std::istream& in)
{
    std::vector<MatchRecord> out;
    std::map<std::string, std::size_t> seen;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields{line};
        MatchRecord match;
        std::string mmr;
        if (!(fields >> match.date >> match.minute >> match.playlist >> match.result >> mmr)) continue;
        fields >> match.guid >> match.rank;
        if (match.rank < 0 || match.rank > 22) match.rank = 0;
        if (mmr != "?") match.mmr = std::strtof(mmr.c_str(), nullptr);
        if (!match.guid.empty()) {
            if (const auto found = seen.find(match.guid); found != seen.end()) {
                out[found->second] = match;
                continue;
            }
            seen[match.guid] = out.size();
        }
        out.push_back(match);
    }
    return out;
}

// The same match can be written AB-CD in one place and abcd in another.
inline std::string matchKey(const std::string& guid)
{
    auto out = lower(guid);
    std::erase(out, '-');
    return out;
}

// What a win or a loss moves a rating by, for a match whose change nothing recorded.
inline constexpr float estimatedMmr = 9.5f;

struct Day {
    int games = 0, wins = 0, losses = 0;
    float mmr = 0.f;        // The day's change in rating.
    bool estimated = false; // Some or all of it is worked out from wins and losses.
    // Which way the day went. An even day goes by its wins and losses, and a level one counts as up.
    int trend() const
    {
        const float value = mmr != 0.f ? mmr : static_cast<float>(wins - losses);
        return value < 0.f ? -1 : 1;
    }
};

// Team size by Rocket League's playlist number, for Duel, Doubles and Standard only.
inline int playlistSize(int playlist)
{
    switch (playlist) {
    case 1: case 10: return 1;
    case 2: case 11: return 2;
    case 3: case 13: return 3;
    default: return 0;
    }
}
inline bool rankedPlaylist(int playlist) { return playlist == 10 || playlist == 11 || playlist == 13 || (playlist >= 27 && playlist <= 30); }

// A match counts once, whether it left a replay, a log line or both. `mode` is a team size from 1 to 3, or 0 for
// every match. A day with ranked matches shows their rating alone; a day of only casual ones estimates from those.
inline std::map<int, Day> calendar(const std::vector<Replay>& replays, const std::vector<MatchRecord>& matches, int mode = 0)
{
    struct Played {
        int date = 0, result = 0, size = 0;
        bool casual = false; // Known to move no rating. A match nothing tells apart is taken as ranked.
        std::optional<float> mmr;
    };
    std::vector<Played> games;
    std::map<std::string, std::size_t> known;
    for (const auto& replay : replays) {
        if (!replay.date || replay.others) continue;
        if (!replay.matchGuid.empty() && !known.emplace(matchKey(replay.matchGuid), games.size()).second) continue;
        const bool casual = (!replay.matchType.empty() && replay.matchType != "Online") || generatedKind(replay.title).starts_with("Casual");
        games.push_back({replay.date, replay.result(), replay.teamSize >= 1 && replay.teamSize <= 3 ? replay.teamSize : 0, casual, {}});
    }
    for (const auto& match : matches) {
        if (!match.date) continue;
        const auto found = match.guid.empty() ? known.end() : known.find(matchKey(match.guid));
        if (found == known.end()) {
            if (!match.guid.empty()) known.emplace(matchKey(match.guid), games.size());
            games.push_back({match.date, match.result, playlistSize(match.playlist),
                             match.playlist != 0 && !rankedPlaylist(match.playlist), match.mmr});
            continue;
        }
        // The log knows the playlist and the rating, which a replay doesn't say.
        auto& game = games[found->second];
        if (match.playlist) {
            game.size = playlistSize(match.playlist);
            game.casual = !rankedPlaylist(match.playlist);
        }
        if (match.mmr) game.mmr = match.mmr;
        if (!game.result) game.result = match.result;
    }

    std::map<int, Day> days;
    std::set<int> ranked;
    for (const auto& game : games)
        if ((!mode || game.size == mode) && !game.casual) ranked.insert(game.date);
    for (const auto& game : games) {
        if (mode && game.size != mode) continue;
        auto& day = days[game.date];
        ++day.games;
        day.wins += game.result > 0;
        day.losses += game.result < 0;
        if (game.casual && ranked.contains(game.date)) continue;
        if (game.mmr) day.mmr += *game.mmr;
        else {
            day.mmr += estimatedMmr * static_cast<float>(game.result);
            day.estimated = true;
        }
    }
    return days;
}

} // namespace ascend::replays
