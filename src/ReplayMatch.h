#pragma once
// Walks the recorded match inside a replay: who made each save here, and every car and the ball in MatchTrack.h.
// Every value a player or ball sends has to be stepped over to reach the next, so all of them are known here.
// The layout follows boxcars (https://github.com/nickbabcock/boxcars), MIT License (assets/boxcars-LICENSE.txt).
// A game update can add a value this doesn't know. Reading then stops and the names found so far are kept.

#include "ReplayLibrary.h"

#include <bit>
#include <tuple>
#include <unordered_map>

namespace ascend::replays {
namespace match {

#include "ReplayMatchTables.inl"

struct Bits {
    std::string_view bytes;
    std::size_t at = 0; // In bits.
    bool ok = true;

    std::uint64_t take(unsigned count) // Up to 32.
    {
        if (!ok || at + count > bytes.size() * 8) return ok = false;
        std::uint64_t word = 0;
        const auto first = at / 8;
        std::memcpy(&word, bytes.data() + first, std::min<std::size_t>(8, bytes.size() - first));
        word = word >> (at % 8) & ((std::uint64_t{1} << count) - 1);
        at += count;
        return word;
    }
    bool bit() { return take(1) != 0; }
    std::int32_t integer() { return static_cast<std::int32_t>(take(32)); }
    void skip(std::size_t count)
    {
        if (!ok || count > bytes.size() * 8 - at) ok = false;
        else at += count;
    }
    // A number below `limit`, whose last bit is only there when it could matter.
    std::uint32_t below(std::uint32_t limit)
    {
        const auto count = static_cast<unsigned>(std::max(std::bit_width(limit), 1)) - 1;
        const auto value = static_cast<std::uint32_t>(take(count)), more = value + (1u << count);
        return more < limit && bit() ? more : value;
    }
    std::string text()
    {
        const auto length = integer();
        const auto size = length < 0 ? -2 * static_cast<std::int64_t>(length) : static_cast<std::int64_t>(length);
        if (size > 1024) ok = false;
        if (!ok || !size) return {};
        std::string raw(4, '\0');
        std::memcpy(raw.data(), &length, 4);
        for (std::int64_t i = 0; i < size; ++i) raw += static_cast<char>(take(8));
        return ok ? detail::Reader{raw}.text() : std::string{};
    }
};

struct Version {
    int major = 0, minor = 0, net = 0;
    bool lan = false, textIds = false;
    bool from(int a, int b, int c) const { return std::tie(major, minor, net) >= std::tuple{a, b, c}; }
};

inline std::string_view parentOf(std::string_view name)
{
    // Things placed in an arena: "stadium_p.TheWorld:PersistentLevel.CrowdActor_TA_2".
    constexpr std::string_view placed = "TheWorld:PersistentLevel.";
    if (const auto start = name.find(placed); start != std::string_view::npos) {
        name.remove_prefix(start);
        const auto line = name.find_last_not_of("0123456789");
        if (line + 1 < name.size() && name[line] == '_') name = name.substr(0, line);
    }
    const auto found = std::ranges::lower_bound(classes, name, {}, &Class::name);
    return found != std::end(classes) && found->name == name ? found->parent : std::string_view{};
}

struct Decoder {
    Version version;
    int color = -1, painted = -1, title = -1, special = -1, team = -1, certified = -1; // Kinds of item detail.

    void vector(Bits& in) const
    {
        const auto size = in.below(version.net >= 7 ? 22 : 20);
        in.skip(3 * (std::size_t{size} + 2));
    }
    // The same, kept. Hundredths of a unit in a moving thing's state.
    std::array<float, 3> readVector(Bits& in) const
    {
        const auto size = in.below(version.net >= 7 ? 22 : 20);
        const auto middle = std::int64_t{1} << (size + 1);
        std::array<float, 3> out{};
        for (auto& value : out) value = static_cast<float>(static_cast<std::int64_t>(in.take(size + 2)) - middle) * .01f;
        return out;
    }
    void rotation(Bits& in) const { for (int i = 0; i < 3; ++i) if (in.bit()) in.skip(8); }
    void loadout(Bits& in) const
    {
        const auto kind = in.take(8);
        in.skip(32 * (7 + (kind > 10) + 3 * (kind >= 16) + (kind >= 17) + (kind >= 19) + 3 * (kind >= 22)));
    }
    void items(Bits& in) const
    {
        for (auto slots = in.take(8); in.ok && slots; --slots)
            for (auto details = in.take(8); in.ok && details; --details) {
                in.skip(1);
                const auto kind = in.integer();
                if (kind < 0) continue;
                if (kind == color) version.from(868, 23, 8) ? in.skip(32) : in.bit() ? in.skip(31) : void();
                else if (kind == painted || kind == team) version.from(868, 18, 0) ? in.skip(31) : void(in.below(14));
                else if (kind == title) in.text();
                else if (kind == special) in.skip(31);
                else if (kind == certified) in.skip(63);
            }
    }
    void account(Bits& in, std::uint64_t system) const
    {
        switch (system) {
        case 0: in.skip(24); break;
        case 1: case 4: case 5: in.skip(64); break;
        case 2: in.skip(8 * (16 + (version.net >= 1 ? 16 : 8)) + 64); break;
        case 6: in.skip(64 + 24 * 8); break;
        case 7: in.skip(version.net < 10 ? 64 + 24 * 8 : 64); break;
        case 11: in.text(); break;
        default: in.ok = false;
        }
        in.skip(8);
    }
    void someAccount(Bits& in) const { if (const auto system = in.take(8)) account(in, system); }

    void skip(Bits& in, Kind kind) const
    {
        switch (kind) {
        case Kind::boolean: in.skip(1); break;
        case Kind::byte: in.skip(8); break;
        case Kind::activeActor: case Kind::statEvent: case Kind::logoData: in.skip(33); break;
        case Kind::integer: case Kind::real: case Kind::replicatedBoost: in.skip(32); break;
        case Kind::int64: case Kind::impulse: in.skip(64); break;
        case Kind::choice: in.skip(11); break;
        case Kind::flaggedByte: in.skip(9); break;
        case Kind::playerHistoryKey: in.skip(14); break;
        case Kind::clubColors: in.skip(18); break;
        case Kind::musicStinger: in.skip(41); break;
        case Kind::pickupInfo: in.skip(100); break;
        case Kind::teamPaint: in.skip(88); break;
        case Kind::title: in.skip(163); break;
        case Kind::gameMode: in.skip(version.from(868, 12, 0) ? 8 : 2); break;
        case Kind::location: vector(in); break;
        case Kind::rotationTag: rotation(in); break;
        case Kind::text: in.text(); break;
        case Kind::qWordString: if (version.textIds) in.text(); else in.skip(64); break;
        case Kind::rigidBody: {
            const bool sleeping = in.bit();
            vector(in);
            in.skip(version.net >= 7 ? 56 : 48);
            if (!sleeping) { vector(in); vector(in); }
            break;
        }
        case Kind::appliedDamage: in.skip(8); vector(in); in.skip(64); break;
        case Kind::damageState: in.skip(41); vector(in); in.skip(2); break;
        case Kind::camSettings: in.skip(32 * (6 + version.from(868, 20, 0)) + (version.from(868, 34, 12) ? 98 : 0)); break;
        case Kind::demolish: in.skip(66); vector(in); vector(in); break;
        case Kind::demolishFx: in.skip(99); vector(in); vector(in); break;
        case Kind::demolishExtended: in.skip(5 * 33 + 1); vector(in); vector(in); break;
        case Kind::explosion: in.skip(33); vector(in); break;
        case Kind::extendedExplosion: in.skip(33); vector(in); in.skip(33); break;
        case Kind::welded: in.skip(33); vector(in); in.skip(32); rotation(in); break;
        case Kind::pickup: if (in.bit()) in.skip(32); in.skip(1); break;
        case Kind::pickupNew: if (in.bit()) in.skip(32); in.skip(8); break;
        case Kind::repStatTitle: in.skip(1); in.text(); in.skip(65); break;
        case Kind::loadout: loadout(in); break;
        case Kind::teamLoadout: loadout(in); loadout(in); break;
        case Kind::loadoutOnline: items(in); break;
        case Kind::loadoutsOnline: items(in); items(in); in.skip(2); break;
        case Kind::uniqueId: account(in, in.take(8)); break;
        case Kind::partyLeader: someAccount(in); break;
        case Kind::honorDuelChallenge: someAccount(in); someAccount(in); break;
        case Kind::privateMatchSettings: in.text(); in.skip(64); in.text(); in.text(); in.skip(1); break;
        case Kind::reservation: {
            in.skip(3);
            const auto system = in.take(8);
            const auto before = in.at;
            account(in, system);
            if (system) in.text();
            else if (Bits id{in.bytes, before, in.ok}; id.take(24)) // A match hosted outside the game ends the name with a zero.
                for (int i = 0; i < 255 && in.take(8) && in.ok; ++i) {}
            in.skip(version.from(868, 12, 0) ? 8 : 2);
            break;
        }
        }
    }
};

// Goes through every frame. True when the end was reached. The visitor has:
//   int wants(std::string_view property)              0 to step over the value, anything else to be given it
//   void frame(int number, float time)
//   void made(std::uint32_t actor, std::string_view object, std::string_view name)
//   void gone(std::uint32_t actor)
//   void value(std::uint32_t actor, int wanted, Bits& in, const Decoder& decoder)   must read exactly the value
template <class Visitor> bool walk(std::string_view file, Visitor& visitor)
{
    const auto header = headerBytes(file);
    if (!header || file.size() < 16 + header) return false;
    detail::Reader head{file.substr(8, header)};
    Decoder decoder;
    auto& version = decoder.version;
    version.major = head.value<std::int32_t>();
    version.minor = head.value<std::int32_t>();
    if (version.major >= 868 && version.minor >= 18) version.net = head.value<std::int32_t>();
    head.text();
    detail::Properties about;
    if (!detail::readProperties(head, about, 0)) return false;
    version.lan = detail::string(about, "MatchType") == "Lan";
    version.textIds = detail::string(about, "BuildVersion") >= "221120.42953.406184";
    const auto frames = detail::integer(about, "NumFrames");
    const auto most = detail::integer(about, "MaxChannels");
    const auto channels = static_cast<std::uint32_t>(most > 0 && most < 65536 ? most : 1023);

    detail::Reader in{file.substr(16 + header)};
    const auto count = [&in](std::size_t each) {
        const auto value = in.value<std::int32_t>();
        if (value < 0 || static_cast<std::size_t>(value) > (in.bytes.size() - in.at) / each) in.ok = false;
        return in.ok ? static_cast<std::size_t>(value) : 0;
    };
    const auto texts = [&] {
        std::vector<std::string> out(count(4));
        for (auto& text : out) if (in.ok) text = in.text();
        return out;
    };
    texts(); // Levels.
    in.at += count(12) * 12;
    const auto size = count(1);
    Bits bits{in.bytes.substr(in.at, size)};
    in.at += size;
    for (auto lines = count(12); in.ok && lines; --lines) { in.value<std::int32_t>(); in.text(); in.text(); }
    for (auto marks = count(8); in.ok && marks; --marks) { in.text(); in.value<std::int32_t>(); }
    texts(); // Packages.
    const auto objects = texts();
    const auto names = texts();
    for (auto indices = count(8); in.ok && indices; --indices) { in.text(); in.value<std::int32_t>(); }
    std::unordered_map<std::string_view, std::int32_t> known; // The first of each name.
    for (std::size_t i = 0; i < objects.size(); ++i) known.try_emplace(objects[i], static_cast<std::int32_t>(i));
    std::unordered_map<std::int32_t, std::vector<std::pair<std::int32_t, std::int32_t>>> own; // By class: stream number, property.
    for (auto caches = count(16); in.ok && caches; --caches) {
        auto& properties = own[in.value<std::int32_t>()];
        in.at += std::min<std::size_t>(8, in.bytes.size() - in.at);
        for (auto left = count(8); in.ok && left; --left) {
            const auto object = in.value<std::int32_t>(), stream = in.value<std::int32_t>();
            properties.emplace_back(stream, object);
        }
    }
    if (!in.ok) return false;
    const auto find = [&known](std::string_view name) { const auto at = known.find(name); return at == known.end() ? -1 : at->second; };
    decoder.color = find("TAGame.ProductAttribute_UserColor_TA");
    decoder.painted = find("TAGame.ProductAttribute_Painted_TA");
    decoder.title = find("TAGame.ProductAttribute_TitleID_TA");
    decoder.special = find("TAGame.ProductAttribute_SpecialEdition_TA");
    decoder.team = find("TAGame.ProductAttribute_TeamEdition_TA");
    decoder.certified = find("TAGame.ProductAttribute_Certified_TA");

    struct Slot { Kind kind{}; bool known = false; int wanted = 0; };
    struct Shape {
        std::vector<Slot> slots;
        std::uint32_t limit = 3;
        bool placed = false, turned = false; // What a new one starts with.
    };
    std::unordered_map<std::int32_t, Shape> shapes;
    const auto shapeOf = [&](std::int32_t object) -> const Shape& {
        const auto [at, fresh] = shapes.try_emplace(object);
        auto& shape = at->second;
        if (!fresh) return shape;
        std::vector<std::int32_t> line; // From the class itself up to its oldest parent.
        bool start = false;
        std::string_view name = objects[static_cast<std::size_t>(object)];
        for (auto parent = parentOf(name); !parent.empty() && line.size() < 32; name = parent, parent = parentOf(name)) {
            const auto id = find(name);
            if (id < 0) continue;
            line.push_back(id);
            if (start) continue;
            constexpr std::array still{"Engine.ZoneInfo", "TAGame.BreakOutActor_Platform_TA", "TAGame.CrowdActor_TA", "TAGame.CrowdManager_TA",
                "TAGame.HauntedBallTrapTrigger_TA", "TAGame.InMapScoreboard_TA", "TAGame.PlayerStart_Platform_TA", "TAGame.VehiclePickup_Boost_TA"};
            start = true;
            if (name == "TAGame.RBActor_TA" || name == "TAGame.KeepUpIndicator_TA") shape.placed = shape.turned = true;
            else if (name == "Engine.Actor") shape.placed = true;
            else start = std::ranges::find(still, name) != still.end();
        }
        for (std::size_t i = line.size(); i-- > 0;)
            if (const auto found = own.find(line[i]); found != own.end())
                for (const auto& [stream, property] : found->second) {
                    if (stream < 0 || stream > 4096 || property < 0 || static_cast<std::size_t>(property) >= objects.size()) continue;
                    if (shape.slots.size() <= static_cast<std::size_t>(stream)) shape.slots.resize(static_cast<std::size_t>(stream) + 1);
                    const std::string_view full = objects[static_cast<std::size_t>(property)];
                    const auto entry = std::ranges::lower_bound(properties, full, {}, &Property::name);
                    auto& slot = shape.slots[static_cast<std::size_t>(stream)];
                    slot = {};
                    if (entry == std::end(properties) || entry->name != full) continue;
                    slot = {entry->kind, true, visitor.wants(full)};
                }
        if (!shape.slots.empty()) shape.limit = static_cast<std::uint32_t>(shape.slots.size());
        return shape;
    };

    std::vector<const Shape*> actors(std::size_t{channels} + 1);
    const bool named = version.from(868, 20, 0) || (version.from(868, 14, 0) && !version.lan);
    for (std::int64_t frame = 0; frame < frames; ++frame) {
        const auto time = std::bit_cast<float>(bits.integer()), step = std::bit_cast<float>(bits.integer());
        if (!bits.ok || !(time >= 0.f) || !(step >= 0.f)) return false;
        if (time == 0.f && step == 0.f) break;
        visitor.frame(static_cast<int>(frame), time);
        while (bits.bit()) {
            const auto id = std::min(bits.below(channels), channels);
            auto& shape = actors[id];
            if (!bits.bit()) { // Gone.
                shape = nullptr;
                visitor.gone(id);
                continue;
            }
            if (bits.bit()) {
                const auto name = named ? bits.integer() : -1;
                bits.skip(1);
                const auto object = bits.integer();
                if (!bits.ok || object < 0 || static_cast<std::size_t>(object) >= objects.size()) return false;
                shape = &shapeOf(object);
                if (shape->placed) decoder.vector(bits);
                if (shape->turned) decoder.rotation(bits);
                visitor.made(id, objects[static_cast<std::size_t>(object)],
                    name >= 0 && static_cast<std::size_t>(name) < names.size() ? std::string_view{names[static_cast<std::size_t>(name)]} : std::string_view{});
                continue;
            }
            if (!shape) return false;
            while (bits.bit()) {
                const auto stream = bits.below(shape->limit);
                if (!bits.ok || stream >= shape->slots.size()) return false;
                const auto slot = shape->slots[stream];
                if (!slot.known) return false;
                if (slot.wanted) visitor.value(id, slot.wanted, bits, decoder);
                else decoder.skip(bits, slot.kind);
                if (!bits.ok) return false;
            }
        }
        if (!bits.ok) return false;
    }
    return true;
}

struct Made { std::string player; int frame = 0; };

// Every save in order, as each player's own count goes up.
inline std::vector<Made> savesMade(std::string_view file, bool* whole = nullptr)
{
    struct Saves {
        std::unordered_map<std::uint32_t, std::string> players;
        std::map<std::string, int> counts;
        std::vector<Made> out;
        int now = 0;
        int wants(std::string_view property) const
        {
            return property == "Engine.PlayerReplicationInfo:PlayerName" ? 1 : property == "TAGame.PRI_TA:MatchSaves" ? 2 : 0;
        }
        void frame(int number, float) { now = number; }
        void made(std::uint32_t actor, std::string_view, std::string_view) { players.erase(actor); }
        void gone(std::uint32_t actor) { players.erase(actor); }
        void value(std::uint32_t actor, int wanted, Bits& in, const Decoder&)
        {
            if (wanted == 1) { players[actor] = in.text(); return; }
            const int count = in.integer();
            // Kept by name, so someone who left and came back isn't counted twice.
            const auto& name = players[actor];
            auto& before = counts[name];
            if (in.ok && count > before && count < 1000)
                for (; before < count; ++before) out.push_back({name, now});
        }
    } saves;
    const bool all = walk(file, saves);
    if (whole) *whole = all;
    return std::move(saves.out);
}

} // namespace match

// Gives each save of the timeline to whoever's count went up right after it, and the moment that happened.
// The game puts its mark 45 to 80 frames early. A player who left before the end isn't among `players`.
inline void nameSaves(std::vector<Save>& saves, std::vector<match::Made> made, const std::vector<Player>& players)
{
    for (auto& save : saves) {
        auto best = made.end();
        int nearest = 31;
        for (auto it = made.begin(); it != made.end(); ++it) {
            const auto player = std::ranges::find(players, it->player, &Player::name);
            if (it->player.empty() || (player != players.end() && player->team != save.team)) continue;
            if (const int off = std::abs(it->frame - save.frame - 62); off < nearest) nearest = off, best = it;
        }
        if (best == made.end()) continue;
        save.player = best->player;
        save.frame = best->frame;
        made.erase(best);
    }
}

} // namespace ascend::replays
