#pragma once
// Share codes for warmup routines and Benchmarks. Game-free.
//
// ASC-W1-<payload>-<check>. The payload is the same kind of text Ascend saves, in base64 so it survives a chat message,
// and the check catches a code that was cut off or changed. A code carries no creator, results or favorites.
#include "Weakness.h"

#include <array>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace training::share {

inline constexpr int version = 1;
inline constexpr std::size_t longestCode = 65536; // Far past any real one, so pasted junk is not worked through.
inline constexpr std::size_t maximumRoutines = 24, maximumCustoms = 64;

enum class Kind { warmup, benchmark };
enum class Problem { none, notACode, otherKind, newer, damaged };

inline const char* problemText(Problem problem, Kind wanted)
{
    switch (problem) {
    case Problem::none: return "";
    case Problem::notACode: return "That isn't an Ascend code. Copy the whole code, starting with ASC.";
    case Problem::otherKind:
        return wanted == Kind::warmup ? "That is a Benchmark code. Import it from your saved benchmarks."
                                      : "That is a warmup code. Import it from your saved warmups.";
    case Problem::newer: return "That code was made with a newer version of Ascend. Update to use it.";
    case Problem::damaged: return "Part of that code is missing or changed. Copy it again.";
    }
    return "";
}

namespace detail {
inline constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

inline std::string encode(std::string_view bytes)
{
    std::string text;
    unsigned held = 0;
    int bits = 0;
    for (const unsigned char byte : bytes) {
        held = (held << 8 | byte) & 0xffffu;
        for (bits += 8; bits >= 6; bits -= 6) text += digits[held >> (bits - 6) & 63u];
    }
    if (bits) text += digits[held << (6 - bits) & 63u];
    return text;
}

inline std::optional<std::string> decode(std::string_view text)
{
    std::string bytes;
    unsigned held = 0;
    int bits = 0;
    for (const char c : text) {
        const auto digit = digits.find(c);
        if (digit == std::string_view::npos) return std::nullopt;
        held = (held << 6 | static_cast<unsigned>(digit)) & 0xffffu;
        if ((bits += 6) >= 8) bytes += static_cast<char>(held >> (bits -= 8) & 255u);
    }
    return bytes;
}

inline std::string checkOf(std::string_view text)
{
    std::uint32_t crc = ~0u;
    for (const unsigned char byte : text) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1u ? 0xedb88320u : 0u);
    }
    crc = ~crc;
    std::string result;
    for (int shift = 28; shift >= 0; shift -= 4) result += "0123456789ABCDEF"[crc >> shift & 15u];
    return result;
}

inline std::string wrap(Kind kind, std::string_view payload)
{
    const std::string body = std::string("ASC-") + (kind == Kind::warmup ? 'W' : 'B') + std::to_string(version) + '-' + encode(payload);
    return body + '-' + checkOf(body);
}

// The payload of a whole, unchanged code of this kind. Spaces and line breaks a chat app added do not matter.
inline Problem unwrap(std::string_view text, Kind wanted, std::string& payload)
{
    if (text.size() > longestCode) return Problem::notACode;
    std::string code;
    for (const char c : text)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '`') code += c;
    if (code.size() < 6 || !code.starts_with("ASC-") || (code[4] != 'W' && code[4] != 'B')) return Problem::notACode;
    const auto dash = code.find('-', 5);
    const auto number = std::string_view(code).substr(5, dash == std::string::npos ? std::string::npos : dash - 5);
    if (number.empty() || number.size() > 6 || number.find_first_not_of("0123456789") != std::string_view::npos)
        return Problem::notACode;
    if ((code[4] == 'W') != (wanted == Kind::warmup)) return Problem::otherKind;
    const int made = std::stoi(std::string(number));
    if (made > version) return Problem::newer;
    const auto last = code.rfind('-');
    if (made < 1 || dash == std::string::npos || last == dash || code.substr(last + 1) != checkOf(std::string_view(code).substr(0, last)))
        return Problem::damaged;
    const auto bytes = decode(std::string_view(code).substr(dash + 1, last - dash - 1));
    if (!bytes) return Problem::damaged;
    payload = *bytes;
    return Problem::none;
}

// The check value is no secret, so every value still has to be one the menus could have made.
inline bool nameOk(std::string_view name)
{
    return name.find_first_not_of(' ') != std::string_view::npos && name.size() <= 64
        && std::ranges::none_of(name, [](unsigned char c) { return c < 32 || c == 127; });
}

inline bool finished(std::istream& in) { return (in >> std::ws).eof(); }

// Any map, a starred one, or one everyone can download.
inline bool sharedMap(std::string_view id)
{
    return id.empty() || id == workshopRandomFavorite || (id.size() <= 16
        && std::ranges::all_of(id, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'); }));
}
} // namespace detail

// --- Warmup routines ---

inline std::string warmupCode(const WarmupRoutine& routine)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::quoted(routine.name);
    for (const auto& b : routine.blocks) {
        const bool workshop = b.target == workshopWarmupTarget;
        // Omit trailing unused blocks for older players.
        if (workshop && !b.enabled && !routine.blocks[aimWarmupTarget].enabled) break;
        if (b.target == aimWarmupTarget && !b.enabled) break;
        out << ' ' << b.target << ' ' << b.tier << ' ' << b.minutes << ' ' << b.enabled << ' ' << b.allowBounces << ' '
            << b.unlimitedBoost << ' ' << b.realisticBoost << ' ' << static_cast<int>(b.barrier) << ' '
            << static_cast<int>(b.movingBarrier) << ' ' << b.playMode;
        // A map from the sender's own folders means nothing on another PC, so there any map will do.
        if (workshop) out << ' ' << std::quoted(detail::sharedMap(b.mapId()) ? std::string(b.mapId()) : std::string{});
    }
    // Only a reordered warmup says where each drill goes, so the others stay readable by older versions.
    if (std::ranges::any_of(routine.blocks, [](const auto& b) { return b.position != 0; })) {
        out << " ORDER";
        for (const auto& b : routine.blocks) out << ' ' << b.position;
    }
    return detail::wrap(Kind::warmup, out.str());
}

inline Problem readWarmup(std::string_view code, WarmupRoutine& routine)
{
    std::string payload;
    if (const auto problem = detail::unwrap(code, Kind::warmup, payload); problem != Problem::none) return problem;
    std::istringstream in(payload);
    in.imbue(std::locale::classic());
    WarmupRoutine read;
    if (!(in >> std::quoted(read.name)) || !detail::nameOk(read.name)) return Problem::damaged;
    for (std::size_t i = 0; i < read.blocks.size(); ++i) {
        // Codes from before Rings, The Benchmark and Bot Matches have 7 blocks, and ones without Workshop have 10.
        if ((i == 7 || i == 10 || i == aimWarmupTarget) && (detail::finished(in) || (in >> std::ws).peek() == 'O')) break;
        auto& b = read.blocks[i];
        int barrier = 0, movement = 0;
        if (!(in >> b.target >> b.tier >> b.minutes >> b.enabled >> b.allowBounces >> b.unlimitedBoost >> b.realisticBoost
                 >> barrier >> movement >> b.playMode)) return Problem::damaged;
        const bool validTarget = i < 6 ? (b.target >= 0 && b.target <= 5) : b.target == static_cast<int>(i);
        const int maxTier = b.target == 4 || b.target == 5 || b.target == 9 ? 7
            : b.target == 8 ? static_cast<int>(benchmark::maximumSaved) : 2;
        if (!validTarget || b.tier < 0 || b.tier > maxTier || b.minutes < 0 || b.minutes > 15 || barrier < 0 || barrier > 3
            || movement < 0 || movement > 3 || b.playMode < 0 || b.playMode > 3
            || (b.target == aimWarmupTarget && b.playMode > 1)) return Problem::damaged;
        b.barrier = static_cast<Difficulty>(barrier);
        b.movingBarrier = static_cast<MovingBarrierMode>(movement);
        if (std::string map; b.target == workshopWarmupTarget) {
            if (!(in >> std::quoted(map)) || !detail::sharedMap(map)) return Problem::damaged;
            b.setMap(map);
        }
        // As loading does: a block that is off has no minutes.
        b.enabled = b.enabled && b.minutes > 0;
        if (!b.enabled) b.minutes = 0;
    }
    if (!detail::finished(in)) {
        std::string word;
        if (!(in >> word) || word != "ORDER") return Problem::damaged;
        for (auto& b : read.blocks)
            if (!(in >> b.position) || b.position < 0 || b.position >= warmupTargetCount) return Problem::damaged;
        if (!detail::finished(in)) return Problem::damaged;
    }
    routine = std::move(read);
    return Problem::none;
}

// Adds a copy and returns its place, or -1 with no room.
inline int addWarmup(std::vector<WarmupRoutine>& routines, WarmupRoutine routine)
{
    if (routines.size() >= maximumRoutines) return -1;
    routine.name = benchmark::freeNameIn(routines, routine.name);
    routine.favorite = false;
    routines.push_back(std::move(routine));
    return static_cast<int>(routines.size()) - 1;
}

// --- Benchmarks ---

struct Pick {
    std::string id, name; // The name is for a mechanic this version does not have.
    benchmark::Choice choice;
};

struct Benchmark {
    std::string name;
    std::array<benchmark::Barrier, benchmark::categoryCount> barriers{};
    std::array<bool, benchmark::categoryCount> bounces{};
    std::vector<benchmark::Custom> custom; // The sender's own mechanics this benchmark uses, with the sender's numbers.
    std::vector<Pick> picks;
};

namespace detail {
inline std::string customId(int number) { return "custom-" + std::to_string(number); }

inline const benchmark::Custom* customFor(const std::vector<benchmark::Custom>& customs, std::string_view id)
{
    const auto found = std::ranges::find_if(customs, [&](const auto& c) { return customId(c.number) == id; });
    return found == customs.end() ? nullptr : &*found;
}

// The same mechanic, whatever number it was given.
inline bool sameCustom(const benchmark::Custom& a, benchmark::Custom b)
{
    b.number = a.number;
    std::ostringstream left, right;
    benchmark::writeCustom(left, a);
    benchmark::writeCustom(right, b);
    return left.str() == right.str();
}
} // namespace detail

inline std::string benchmarkCode(const benchmark::Saved& saved, const std::vector<benchmark::Custom>& customs)
{
    const auto picked = saved.plan.picked();
    std::vector<const benchmark::Custom*> used;
    for (const int i : picked)
        if (const auto* custom = detail::customFor(customs, benchmark::entries()[i].id)) used.push_back(custom);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::quoted(saved.name);
    for (int c = 0; c < benchmark::categoryCount; ++c)
        out << ' ' << static_cast<int>(saved.plan.barriers[c].difficulty) << ' '
            << static_cast<int>(saved.plan.barriers[c].movement) << ' ' << saved.plan.bounces[c];
    out << ' ' << used.size() << '\n';
    for (const auto* custom : used) benchmark::writeCustom(out, *custom);
    out << picked.size();
    for (const int i : picked) {
        const auto c = saved.plan.choice(i);
        const auto barrier = c.barrier.value_or(benchmark::Barrier{});
        out << ' ' << benchmark::entries()[i].id << ' ' << std::quoted(benchmark::entries()[i].name) << ' ' << c.attempts << ' '
            << c.tier << ' ' << ((c.barrier ? 1 : 0) | (c.bounces ? 2 : 0)) << ' ' << static_cast<int>(barrier.difficulty) << ' '
            << static_cast<int>(barrier.movement) << ' ' << c.bounces.value_or(true);
    }
    return detail::wrap(Kind::benchmark, out.str());
}

inline Problem readBenchmark(std::string_view code, Benchmark& result)
{
    std::string payload;
    if (const auto problem = detail::unwrap(code, Kind::benchmark, payload); problem != Problem::none) return problem;
    std::istringstream in(payload);
    in.imbue(std::locale::classic());
    Benchmark read;
    std::size_t customs = 0, picks = 0;
    if (!(in >> std::quoted(read.name)) || !detail::nameOk(read.name)) return Problem::damaged;
    for (int c = 0; c < benchmark::categoryCount; ++c)
        if (!benchmark::readBarrier(in, read.barriers[c]) || !(in >> read.bounces[c])) return Problem::damaged;
    if (!(in >> customs) || customs > maximumCustoms) return Problem::damaged;
    for (std::size_t i = 0; i < customs; ++i) {
        benchmark::Custom custom;
        if (!benchmark::readCustom(in, custom) || !detail::nameOk(custom.name) || custom.resets < 0 || custom.resets > 9
            || custom.airTouches < 0 || custom.airTouches > 20 || detail::customFor(read.custom, detail::customId(custom.number)))
            return Problem::damaged;
        if (std::ranges::none_of(benchmark::setupTypes, [&](const auto& type) { return custom.setup == type.id; })) return Problem::newer;
        read.custom.push_back(std::move(custom));
    }
    if (!(in >> picks) || picks < 1 || picks > 256) return Problem::damaged;
    for (std::size_t i = 0; i < picks; ++i) {
        Pick pick;
        int mask = 0;
        benchmark::Barrier barrier;
        bool bounces = true;
        auto& c = pick.choice;
        if (!(in >> pick.id >> std::quoted(pick.name) >> c.attempts >> c.tier >> mask) || pick.id.size() > 64
            || !detail::nameOk(pick.name) || c.attempts < benchmark::fewestAttempts || c.attempts > benchmark::maximumAttempts
            || c.tier < 0 || c.tier > 2 || mask < 0 || mask > 3 || !benchmark::readBarrier(in, barrier) || !(in >> bounces)
            || std::ranges::any_of(read.picks, [&](const Pick& p) { return p.id == pick.id; })
            || (pick.id.starts_with("custom-") && !detail::customFor(read.custom, pick.id))) return Problem::damaged;
        c.selected = true;
        if (mask & 1) c.barrier = barrier;
        if (mask & 2) c.bounces = bounces;
        read.picks.push_back(std::move(pick));
    }
    if (!detail::finished(in)) return Problem::damaged;
    result = std::move(read);
    return Problem::none;
}

// Mechanics in the code that this version of Ascend does not have. The rest still import.
inline std::vector<std::string> missing(const Benchmark& shared)
{
    std::vector<std::string> names;
    for (const auto& pick : shared.picks)
        if (!detail::customFor(shared.custom, pick.id) && benchmark::findEntry(pick.id) < 0) names.push_back(pick.name);
    return names;
}

// Why a benchmark cannot be added, or nothing.
inline std::string blocked(const benchmark::History& history, const Benchmark& shared)
{
    if (history.saved.size() >= benchmark::maximumSaved)
        return "You already have " + std::to_string(benchmark::maximumSaved) + " saved benchmarks. Delete one first.";
    if (missing(shared).size() == shared.picks.size()) return "This version of Ascend has none of these mechanics.";
    std::size_t added = 0;
    for (const auto& custom : shared.custom)
        added += std::ranges::none_of(history.custom, [&](const auto& mine) { return detail::sameCustom(mine, custom); });
    if (history.custom.size() + added > maximumCustoms)
        return "You already have " + std::to_string(history.custom.size()) + " mechanics of your own. Delete some first.";
    return {};
}

// Adds a copy and returns its place, or -1 and changes nothing. The sender's own mechanics get new numbers here,
// so they never replace the player's.
inline int addBenchmark(benchmark::History& history, const Benchmark& shared)
{
    if (!blocked(history, shared).empty()) return -1;
    std::vector<std::pair<std::string, std::string>> renamed;
    for (auto custom : shared.custom) {
        const auto theirs = detail::customId(custom.number);
        const auto mine = std::ranges::find_if(history.custom, [&](const auto& c) { return detail::sameCustom(c, custom); });
        if (mine != history.custom.end()) {
            renamed.emplace_back(theirs, detail::customId(mine->number));
            continue;
        }
        custom.number = 1;
        for (const auto& c : history.custom) custom.number = std::max(custom.number, c.number + 1);
        renamed.emplace_back(theirs, detail::customId(custom.number));
        history.custom.push_back(std::move(custom));
    }
    if (!shared.custom.empty()) benchmark::setCustomEntries(history.custom);
    benchmark::Plan plan;
    plan.barriers = shared.barriers;
    plan.bounces = shared.bounces;
    for (const auto& pick : shared.picks) {
        const auto name = std::ranges::find(renamed, pick.id, &std::pair<std::string, std::string>::first);
        const int entry = benchmark::findEntry(name == renamed.end() ? pick.id : name->second);
        if (entry < 0) continue;
        plan.choice(entry) = pick.choice;
        if (pick.choice.barrier) plan.setBarrier(entry, *pick.choice.barrier);
        if (pick.choice.bounces) plan.setBounces(entry, *pick.choice.bounces);
    }
    return benchmark::addSaved(history, {benchmark::freeNameIn(history.saved, shared.name), std::move(plan)});
}

} // namespace training::share
