#pragma once
// Builds the bytes of a small replay file, in the layout Rocket League writes.
#include "ReplayLibrary.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fixtures {
struct Bytes {
    std::string out;
    template <class T> Bytes& raw(T value) { out.append(reinterpret_cast<const char*>(&value), sizeof(value)); return *this; }
    Bytes& text(const std::string& value)
    {
        raw(static_cast<std::int32_t>(value.size() + 1));
        out += value;
        out += '\0';
        return *this;
    }
    Bytes& head(const char* name, const char* type) { return text(name).text(type).raw(std::int64_t{0}); }
    Bytes& number(const char* name, int value) { return head(name, "IntProperty").raw(static_cast<std::int32_t>(value)); }
    Bytes& str(const char* name, const std::string& value) { return head(name, "StrProperty").text(value); }
    Bytes& end() { return text("None"); }
};

struct Row { std::string name; int team, score, goals; std::int64_t steam = 0; int saves = 0; };
struct File {
    std::string id, name, date = "2026-12-21 21-42-00", map = "woods_p", guid;
    int teamSize = 2, blue = 4, orange = 3, team = 0;
    std::vector<Row> players{{"Jdnn", 0, 612, 2}, {"Mate_01", 0, 488, 2}, {"Rival_A", 1, 540, 2}, {"Rival_B", 1, 301, 1}};
    std::vector<int> goals{900, 4200, 8700};
    std::vector<std::pair<const char*, int>> marks{{"Team0Goal", 900}, {"Team1Save", 2500}, {"User", 2600}, {"Team0Save", 6100}};

    std::string bytes() const
    {
        Bytes body;
        body.raw(std::int32_t{868}).raw(std::int32_t{32}).raw(std::int32_t{10}).text("TAGame.Replay_Soccar_TA");
        body.number("TeamSize", teamSize).number("Team0Score", blue).number("Team1Score", orange);
        if (team) body.number("PrimaryPlayerTeam", team);
        body.str("Id", id).str("Date", date).str("MapName", map).str("MatchType", "Online").number("NumFrames", 9000);
        if (!guid.empty()) body.str("MatchGUID", guid);
        if (!name.empty()) body.str("ReplayName", name);
        body.head("bForfeit", "BoolProperty").raw(std::uint8_t{0});
        body.head("RecordFPS", "FloatProperty").raw(30.f);
        body.head("PlayerStats", "ArrayProperty").raw(static_cast<std::int32_t>(players.size()));
        for (const auto& row : players) {
            body.str("Name", row.name);
            body.head("Platform", "ByteProperty").text(row.steam ? "OnlinePlatform_Steam" : "OnlinePlatform_Epic");
            if (row.steam) body.head("OnlineID", "QWordProperty").raw(row.steam);
            body.head("PlayerID", "StructProperty").text("UniqueNetId").head("Uid", "QWordProperty").raw(std::int64_t{1}).end();
            body.number("Team", row.team).number("Score", row.score).number("Goals", row.goals);
            if (row.saves) body.number("Saves", row.saves);
            body.end();
        }
        body.head("Goals", "ArrayProperty").raw(static_cast<std::int32_t>(goals.size()));
        for (const int frame : goals)
            body.number("frame", frame).str("PlayerName", players.front().name).number("PlayerTeam", 0).end();
        body.end();
        Bytes file;
        file.raw(static_cast<std::int32_t>(body.out.size())).raw(ascend::replays::checksum(body.out));
        // The recorded match and, after it, the marks of the game's timeline.
        Bytes rest;
        rest.raw(std::int32_t{1}).text("stadium_p").raw(std::int32_t{1}).raw(std::int32_t{0}).raw(std::int32_t{0}).raw(std::int32_t{0});
        rest.raw(std::int32_t{12}).out += "network data";
        rest.raw(std::int32_t{1}).raw(std::int32_t{3}).text("Player").text("Message");
        rest.raw(static_cast<std::int32_t>(marks.size()));
        for (const auto& [kind, frame] : marks) rest.text(kind).raw(static_cast<std::int32_t>(frame));
        file.out += body.out;
        file.raw(static_cast<std::int32_t>(rest.out.size())).raw(std::int32_t{0});
        return file.out + rest.out;
    }
};
}
