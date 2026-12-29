#pragma once
// The pros offered in Pro Replays, most popular first, with the accounts ballchasing.com marks as theirs.
// The accounts were looked up there on December 22, 2026. The order is a judgement for 2026: no site publishes one.
// A replay is found by account, so it doesn't matter what name the pro was using.

#include <array>
#include <string>
#include <string_view>

namespace ascend::replays {

struct Pro {
    const char* name;
    const char* account;
};

inline constexpr std::array<Pro, 25> pros{{
    {"zen", "steam:76561198144145654"},
    {"Vatira", "steam:76561198960239428"},
    {"jstn.", "steam:76561198256947172"},
    {"Firstkiller", "steam:76561198327846028"},
    {"M0nkey M00n", "steam:76561198823985212"},
    {"Daniel", "steam:76561198799189161"},
    {"BeastMode", "steam:76561198284393407"},
    {"Rw9", "steam:76561199017029799"},
    {"Atomic", "steam:76561198994386260"},
    {"ApparentlyJack", "steam:76561199023677910"},
    {"Kiileerrz", "steam:76561198980777579"},
    {"dralii", "steam:76561199031413358"},
    {"trk511", "steam:76561198994793330"},
    {"JKnaps", "steam:76561198061585314"},
    {"GarrettG", "steam:76561198136523266"},
    {"Kaydop", "steam:76561198067659334"},
    {"Turbopolsa", "steam:76561198194977850"},
    {"rise.", "steam:76561198873686308"},
    {"ExoTiiK", "steam:76561198258466111"},
    {"Atow.", "steam:76561198289610054"},
    {"Nwpo", "steam:76561199019981824"},
    {"AztraL", "steam:76561198305338233"},
    {"Retals", "steam:76561198353975600"},
    {"yANXNZ", "steam:76561198856200686"},
    {"Lostt.", "steam:76561198803799478"},
}};

// Names are compared by their letters and numbers only: "jstn" finds "jstn." and "monkey moon" doesn't find "M0nkey M00n".
inline std::string plainName(std::string_view name)
{
    std::string out;
    for (const char c : name) {
        if (c >= 'A' && c <= 'Z') out += static_cast<char>(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) > 127) out += c;
    }
    return out;
}
inline const Pro* proNamed(std::string_view name)
{
    const auto wanted = plainName(name);
    for (const auto& pro : pros)
        if (!wanted.empty() && plainName(pro.name) == wanted) return &pro;
    return nullptr;
}
inline const Pro* proWithAccount(std::string_view account)
{
    for (const auto& pro : pros)
        if (account == pro.account) return &pro;
    return nullptr;
}
// A player in a match who is one of these pros, whatever they were called that day. A name alone only counts
// where the account is already known to be a pro's, since anyone can be called "Daniel".
inline const Pro* proPlaying(std::string_view account, std::string_view name, bool markedPro)
{
    if (const auto* pro = proWithAccount(account)) return pro;
    return markedPro ? proNamed(name) : nullptr;
}

} // namespace ascend::replays
