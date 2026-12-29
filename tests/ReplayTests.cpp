// Replay headers, filters, the calendar, and deleting with undo.
// Given a TAGame folder it also reports how many real replays it can read.
#include "ReplayFixtures.h"
#include "ReplayMatch.h"
#include "ReplayService.h"
#include "ReviewNotes.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <thread>

using namespace ascend::replays;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
template <class T> void wait(T done)
{
    for (int i = 0; i < 1000 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
void save(const fs::path& path, const std::string& bytes)
{
    std::ofstream(path, std::ios::binary) << bytes;
}
}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view{argv[1]} == "--recycle") {
        // By hand only: puts one small made-up file in this PC's real Recycle Bin.
        const auto root = fs::temp_directory_path() / "ascend-recycle-check";
        fs::create_directories(root / "Demos");
        fixtures::File made;
        made.id = "ascend-recycle-check";
        save(root / "Demos" / "ascend-recycle-check.replay", made.bytes());
        {
            Service service{root, root, std::chrono::milliseconds(50)};
            service.rescan();
            wait([&] { return !service.scanning(); });
            service.remove(service.library()->replays.front());
        }
        const bool gone = !fs::exists(root / "Demos" / "ascend-recycle-check.replay");
        fs::remove_all(root);
        std::puts(gone ? "Moved." : "Still there.");
        return !gone;
    }
    if (argc == 3 && std::string_view{argv[2]} == "--saves") {
        // How well the saves of real replays can be named. The header's own totals are the answer.
        int files = 0, whole = 0, right = 0, saves = 0, saved = 0, slowest = 0;
        double total = 0.;
        std::map<std::string, int> stopped;
        for (const auto& entry : fs::recursive_directory_iterator(argv[1])) {
            if (entry.path().extension() != ".replay") continue;
            std::ifstream in(entry.path(), std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(in), {}};
            Replay replay;
            const auto length = headerBytes(bytes);
            if (!length || bytes.size() < 8 + length || !parseHeader(std::string_view{bytes}.substr(8, length), replay)) continue;
            ++files;
            const auto start = std::chrono::steady_clock::now();
            bool all = false;
            const auto made = match::savesMade(bytes, &all);
            const auto took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            total += took;
            slowest = std::max(slowest, static_cast<int>(took));
            whole += all;
            if (!all) ++stopped[std::to_string(replay.date / 100)];
            std::map<std::string, int> counts, wanted;
            for (const auto& one : made) ++counts[one.player];
            for (const auto& player : replay.players) if (player.saves) wanted[player.name] = player.saves;
            right += counts == wanted;
            auto marks = readSaves(bytes);
            nameSaves(marks, made, replay.players);
            saves += static_cast<int>(marks.size());
            for (const auto& mark : marks) saved += !mark.player.empty();
        }
        std::printf("%d files, %d read to the end, %d match the final totals, %d of %d saves named, %.1f ms each, slowest %d ms\n",
                    files, whole, right, saved, saves, total / std::max(1, files), slowest);
        for (const auto& [month, count] : stopped) std::printf("  stopped early in %s: %d\n", month.c_str(), count);
        return 0;
    }
    if (argc > 2) {
        // Renames copies of real replays in memory and changes nothing on disk.
        int same = 0, renamed = 0, all = 0;
        for (const auto& entry : fs::recursive_directory_iterator(argv[1])) {
            if (entry.path().extension() != ".replay") continue;
            ++all;
            std::ifstream in(entry.path(), std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(in), {}};
            Replay before;
            const auto length = headerBytes(bytes);
            if (!length || bytes.size() < 8 + length || !parseHeader(std::string_view{bytes}.substr(8, length), before)) continue;
            const auto once = renamedFile(bytes, "A test name");
            if (!once) continue;
            ++renamed;
            // Back to the old name has to give the old file, byte for byte.
            const auto back = renamedFile(*once, before.title);
            same += back && *back == bytes;
        }
        std::printf("%d files, %d renamed, %d identical after renaming back\n", all, renamed, same);
        return 0;
    }
    if (argc > 1) {
        const auto data = fs::temp_directory_path() / "ascend-replay-scan";
        fs::create_directories(data);
        const auto start = std::chrono::steady_clock::now();
        Service service{argv[1], data};
        service.rescan();
        wait([&] { return !service.scanning(); });
        const auto library = service.library();
        int unread = 0, named = 0;
        for (const auto& replay : library->replays) unread += !replay.readable, named += !replay.title.empty();
        std::printf("%zu replays, %d unreadable, %d named, %d online-only, %zu days, %.2f s\n", library->replays.size(), unread,
            named, library->cloudOnly, library->days[0].size(),
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        return 0;
    }

    fixtures::File file;
    file.id = "AAA";
    file.name = "the double tap";
    file.guid = "G1";
    const auto bytes = file.bytes();
    const auto length = headerBytes(bytes);
    Replay replay;
    check(length && parseHeader(std::string_view{bytes}.substr(8, length), replay), "a header reads");
    check(replay.id == "AAA" && replay.title == "the double tap" && replay.date == 20261221 && replay.minute == 21 * 60 + 42,
          "name, id and time");
    check(replay.players.size() == 4 && replay.goals.size() == 3 && replay.goals[1].frame == 4200, "players and goals");
    check(replay.mine() == 4 && replay.theirs() == 3 && replay.result() == 1 && replay.seconds() == 300, "score and length");
    for (std::size_t cut = 0; cut < length; cut += 7) {
        Replay partial;
        parseHeader(std::string_view{bytes}.substr(8, cut), partial); // A cut-off file must not crash.
    }
    check(!headerBytes("abc") && !headerBytes(std::string_view{"\xff\xff\xff\x7f\0\0\0\0", 8}), "nonsense lengths are refused");

    const auto saves = readSaves(bytes);
    check(saves.size() == 2 && saves[0].team == 1 && saves[0].frame == 2500 && saves[1].team == 0, "the timeline's saves read");
    {
        auto players = replay.players;
        auto marks = moments(replay.goals, saves, players);
        check(marks.size() == 5 && !marks[0].save && marks[1].save && marks[1].number == 1 && marks[2].number == 2 && marks[4].number == 3,
              "goals and saves share one timeline, counted apart");
        check(marks[1].player.empty() && marks[1].who == "Rival_A or Rival_B", "a save two teammates could have made names both");
        auto told = saves;
        nameSaves(told, {{"Rival_A", 2480}, {"Rival_B", 2560}, {"Rival_A", 6160}, {"Gone", 6170}}, players);
        check(told[0].player == "Rival_B" && told[0].frame == 2560 && told[1].player == "Gone",
              "a save goes to the teammate whose count rose just after, or to someone who left");
        check(moments(replay.goals, told, players)[1].player == "Rival_B", "and the timeline shows them");
        players[3].saves = 1;
        marks = moments(replay.goals, saves, players);
        check(marks[1].player == "Rival_B" && marks[1].who == "Rival_B", "the only one with a save made it");
        players.push_back({"Third", 0});
        check(moments(replay.goals, saves, players)[3].who == "Blue", "a bigger group is just the team");

        const auto spots = stacked({10.f, 100.f, 101.f, 110.f, 123.f, 124.f, 400.f}, 22.f);
        const auto is = [&spots](std::size_t i, float x, int level) { return spots[i].x == x && spots[i].level == level; };
        check(spots.size() == 7 && is(0, 10.f, 0) && is(1, 100.f, 0) && is(2, 100.f, 1) && is(3, 100.f, 2) && is(6, 400.f, 0),
              "marks too close to stand side by side stack at the first one's moment");
        check(is(4, 123.f, 0) && is(5, 123.f, 1), "a stack doesn't grow past one mark's width, and the next one stands clear");
    }
    for (std::size_t cut = 0; cut < bytes.size(); cut += 5) {
        readSaves(std::string_view{bytes}.substr(0, cut));
        match::savesMade(std::string_view{bytes}.substr(0, cut));
    }

    for (const std::string name : {"short", "a much longer name than before", "caf\xc3\xa9 \xe2\x98\x85", ""}) {
        const auto changed = renamedFile(bytes, name);
        Replay after;
        const auto size = changed ? headerBytes(*changed) : 0;
        check(size && parseHeader(std::string_view{*changed}.substr(8, size), after) && after.title == name && after.id == "AAA"
              && readSaves(*changed).size() == 2, "a rename changes only the name");
        std::uint32_t stored = 0;
        if (size) std::memcpy(&stored, changed->data() + 4, 4);
        check(size && stored == checksum(std::string_view{*changed}.substr(8, size)), "a rename keeps the checksum right");
        check(changed && renamedFile(*changed, "the double tap").has_value(), "a renamed file can be renamed again");
    }
    auto damaged = bytes;
    damaged[60] ^= 1;
    check(!renamedFile(damaged, "x") && !renamedFile("junk", "x"), "a file that doesn't check out is left alone");
    check(looksLikeApiKey(std::string(40, 'a')) && !looksLikeApiKey("https://ballchasing.com/upload/aaaaaaaaaa")
          && !looksLikeApiKey(""), "only a key is taken from the clipboard");

    Marks marks;
    Filter filter;
    filter.search = "DOUBLE";
    check(matches(replay, filter, marks), "search ignores case");
    filter.search = "woods";
    check(!matches(replay, filter, marks), "search looks at the name only");
    filter = {};
    filter.mode = 3;
    check(!matches(replay, filter, marks), "mode");
    filter = {};
    filter.from = filter.to = 20261220;
    check(!matches(replay, filter, marks), "date range");
    marks.names["AAA"] = "renamed";
    marks.favorites.insert("AAA");
    std::stringstream stored;
    marks.write(stored);
    Marks read;
    read.read(stored);
    check(read.nameOf(replay) == "renamed" && read.favorites.contains("AAA"), "marks survive a save");

    std::stringstream log;
    MatchRecord match{20261221, 100, 11, 1, std::nullopt, "G1"};
    log << formatMatch(match) << '\n';
    match.mmr = 9.f;
    log << formatMatch(match) << '\n' << formatMatch({20261221, 200, 11, -1, -12.f, "G2"}) << '\n' << "junk\n";
    const auto records = readMatches(log);
    check(records.size() == 2 && records[0].mmr == 9.f && records[0].rank == 0, "a late rating replaces its match");
    {
        std::stringstream ranked;
        ranked << formatMatch({20261221, 300, 11, 1, 9.f, "G3", 17}) << "\n20261221\t301\t11\t1\t?\tG4\n";
        const auto read = readMatches(ranked);
        check(read.size() == 2 && read[0].rank == 17 && read[0].guid == "G3" && read[1].rank == 0, "the lobby's rank is read where logged");
    }
    auto dashed = records;
    dashed[0].guid = "g-1";
    check(calendar({replay}, dashed).at(20261221).games == 2, "match ids compare without dashes or case");
    const auto days = calendar({replay}, records);
    const auto& day = days.at(20261221);
    check(day.games == 2 && day.wins == 1 && day.losses == 1 && day.mmr == -3.f && !day.estimated && day.trend() == -1,
          "calendar counts a match once");
    {
        auto theirs = replay;
        theirs.others = true;
        check(calendar({theirs}, {}).empty(), "a game the player isn't in doesn't count toward them");
    }
    {
        const auto logged = [](int date, int playlist, int result, std::optional<float> mmr, const char* guid) {
            return MatchRecord{date, 100, playlist, result, mmr, guid};
        };
        const std::vector<MatchRecord> log{logged(20261101, 11, 1, {}, "a"), logged(20261101, 11, 1, {}, "b"),
            logged(20261101, 1, -1, {}, "c"),                                             // Casual, beside ranked ones.
            logged(20261102, 2, -1, {}, "d"),                                             // Casual alone.
            logged(20261103, 10, 1, {}, "e"), logged(20261103, 10, -1, {}, "f")};         // Even.
        const auto all = calendar({}, log);
        check(all.at(20261101).games == 3 && all.at(20261101).mmr == 19.f && all.at(20261101).estimated,
              "an unrecorded rating is estimated, from the ranked matches when there are any");
        check(all.at(20261102).mmr == -9.5f && all.at(20261102).trend() == -1, "a casual day is estimated too");
        check(all.at(20261103).mmr == 0.f && all.at(20261103).trend() == 1, "an even day still has a color");
        const auto duels = calendar({}, log, 1), doubles = calendar({}, log, 2);
        check(duels.size() == 2 && duels.at(20261103).games == 2 && duels.at(20261101).mmr == -9.5f && calendar({}, log, 3).empty(),
              "the calendar filters by mode");
        check(doubles.at(20261101).games == 2 && doubles.at(20261102).games == 1, "casual matches keep their mode");
        check(modeNames("Ranked 2v2") == "Ranked Doubles" && modeNames("1v1 / 3v3") == "Duel / Standard", "modes go by name");
    }
    {
        const auto game = [](int date, std::initializer_list<const char*> names) {
            Replay out;
            out.date = date;
            for (const char* name : names) out.players.push_back({name, static_cast<int>(out.players.size() % 2)});
            return out;
        };
        const std::vector<Replay> played{
            game(20260105, {"Old Name", "Rival"}), game(20260106, {"Old Name", "Friend"}), // Before a rename.
            game(20260301, {"New Name", "Friend"}), game(20260302, {"New Name", "x"}),
            game(20260201, {"Main", "Friend"}), game(20260202, {"Main", "y"}), game(20260203, {"Main", "z"}),
            game(20260208, {"Main", "p"}), game(20260209, {"Main", "q"}), game(20260210, {"Main", "r"}),
            game(20260204, {"Friend", "a"}), game(20260205, {"Friend", "b"}),           // The friend's own games.
            game(20260206, {"Ma\xc3\xaen", "w"})};
        const auto own = ownNames(played);
        check(own == std::set<std::string>{"Main", "Ma\xc3\xaen", "Old Name", "New Name"},
              "a changed name is still the player, and a friend's own games aren't theirs");
        check(dressedUp("Cherry", "C\xc4\xa7""erry") && !dressedUp("Cherry", "Cherrz") && !dressedUp("Cherry", "Cherry"),
              "only a dressed up letter makes two spellings one name");
    }
    check(weekdayOf(20261221) == 1 && daysInMonth(2028, 2) == 29, "calendar dates");

    std::vector<ProReplay> pros;
    std::string next;
    check(parseProList(R"({"count":2,"list":[{"id":"ab-12","replay_title":"Final \u00e9 \"G1\"","map_code":"woods_p",
        "playlist_name":"Private","duration":344,"date":"2026-12-14T19:02:11+01:00","overtime":false,"season":null,
        "blue":{"name":"Blue Team","goals":3,"players":[{"name":"One","pro":true,"id":{"platform":"steam","id":"1"}}]},
        "orange":{"players":[{"name":"Two"}]}},{"id":"..\\evil"}],
        "next":"https://ballchasing.com/api/replays?pro=true&after=xyz"})", pros, next), "a replay list reads");
    check(pros.size() == 1 && pros[0].id == "ab-12" && pros[0].title == "Final \xc3\xa9 \"G1\"" && pros[0].date == 20261214,
          "title and date, and an unsafe id is dropped");
    check(pros[0].blueGoals == 3 && pros[0].orangeGoals == 0 && pros[0].players.size() == 2 && pros[0].players[1].name == "Two"
          && pros[0].players[1].team == 1 && pros[0].players[0].account == "steam:1" && pros[0].teamSize() == 1,
          "teams");
    check(next == "/api/replays?pro=true&after=xyz", "next page");
    check(findPlayer(pros[0], {"steam:9", "steam:1"}, "") == &pros[0].players[0] && !findPlayer(pros[0], {"steam:9"}, "One")
          && findPlayer(pros[0], {}, "TWO.") == &pros[0].players[1], "a pro is found by account, or by name without one");
    check(proPlaying(ascend::replays::pros[0].account, "other tag", false) == &ascend::replays::pros[0]
          && proPlaying("epic:x", "JSTN", true) == proNamed("jstn.") && proNamed("jstn.")
          && !proPlaying("epic:x", "JSTN", false) && !proPlaying("epic:x", "nobody", true),
          "a pro is known by account under any tag, and by name only where the account is marked a pro's");
    {
        std::vector<ProReplay> ranked;
        std::string following;
        parseProList(R"({"list":[{"id":"a","min_rank":{"tier":10},"max_rank":{"tier":13},
            "blue":{"players":[{"name":"A","rank":{"tier":16,"division":2}},{"name":"B","rank":{"tier":17}}]},
            "orange":{"players":[{"name":"C","rank":{"tier":17}},{"name":"D"}]}},
            {"id":"b","min_rank":{"tier":10},"max_rank":{"tier":13}},{"id":"c"}]})", ranked, following);
        check(ranked.size() == 3 && ranked[0].rank == 17 && ranked[1].rank == 12 && ranked[2].rank == 0,
              "a lobby's rank is its players' average, or else halfway between the ends");
        check(averageTier({0, 25, 19, 20}) == 20 && averageTier({0, 0}) == 0, "only real ranks count");
        namespace ranks = ascend::ranks;
        const std::string steam = "steam:76561198000000001", epic = "epic:0123456789abcdef0123456789abcdef";
        check(ranks::serviceId(steam) == "Steam|76561198000000001|0" && ranks::serviceId(epic).starts_with("Epic|")
            && ranks::serviceId("ps4:Somebody").empty() && ranks::serviceId("xbox:000901f0aaaaaaaa").empty(), "only Steam and Epic are asked");
        const ranks::Players known{{steam, {100, {{10, 9}, {11, 19}}}}, {epic, {100, {{13, 16}}}}};
        check(ranks::lobbyTier(known, {steam, epic}, "ranked-doubles") == 18, "the mode's rank, else the player's best");
        check(ranks::lobbyTier(known, {"steam:1"}, "private") == 0, "unknown players give no rank");
        check(ranks::recent(19700131, 60) && !ranks::recent(19700130, 60), "ranks are for the last 30 days");
    }
    check(proNamed("JSTN") && std::string{proNamed("jstn")->name} == "jstn." && !proNamed("") && !proNamed("someone"), "names on the list");
    check(eventTitle("CC-KO X M8 vs TWIS G5 2026-12-13.21.34") == "CC-KO X M8 vs TWIS G5" && eventTitle("RLCS Worlds Final") == "RLCS Worlds Final"
          && eventTitle("2026-12-13.21.34 Player Private Win").empty() && eventTitle("2026-04-22.13.16 Coconut Ranked Doubles Loss").empty()
          && eventTitle("EEC3613945D1EC169533F4A1A0444C62").empty(), "only titles that say something are shown");
    ProReplay kind;
    kind.playlist = "ranked-doubles";
    check(matchKind(kind) == "Ranked Doubles", "the others are named by playlist");
    pros.clear();
    check(!parseProList("<html>", pros, next) || pros.empty(), "a web page is not a list");

    const auto root = fs::temp_directory_path() / "ascend-replay-tests";
    fs::remove_all(root);
    const auto game = root / "TAGame", data = root / "data";
    fs::create_directories(game / "Demos");
    fs::create_directories(game / "DemosEpic");
    fs::create_directories(data);
    {
        // The headers are kept, so a later start lists replays without opening them.
        const auto other = root / "index";
        const auto folder = other / "TAGame" / "DemosEpic";
        fs::create_directories(folder);
        fs::create_directories(other / "data");
        fixtures::File file;
        file.id = "III";
        file.name = "kept";
        file.players[0].steam = 7656;
        save(folder / "III.replay", file.bytes());
        const auto read = [&] {
            Service service{other / "TAGame", other / "data"};
            service.rescan();
            wait([&] { return !service.scanning(); });
            return service.library();
        };
        const auto first = read();
        const auto written = fs::last_write_time(folder / "III.replay");
        save(folder / "III.replay", std::string(file.bytes().size(), 'x')); // Same size and date, nothing readable.
        fs::last_write_time(folder / "III.replay", written);
        const auto again = read();
        check(again->replays.size() == 1 && again->replays[0].readable && again->replays[0].title == "kept"
              && again->replays[0].players.size() == 4 && again->replays[0].players[0].account == "steam:7656"
              && again->replays[0].goals.size() == 3 && again->replays[0].minute == first->replays[0].minute,
              "an unchanged file is listed from the index");
        fs::last_write_time(folder / "III.replay", written + std::chrono::seconds(5));
        check(!read()->replays[0].readable, "a changed file is read again");
        save(other / "data" / "Ascend-replay-index.bin", "nonsense");
        check(read()->replays.size() == 1, "a damaged index is ignored");
    }
    save(game / "Demos" / "AAA.replay", bytes);
    save(game / "DemosEpic" / "AAA.replay", bytes);
    fixtures::File other;
    other.id = "BBB";
    other.date = "2026-12-19 10-00-00";
    other.team = 1;
    save(game / "DemosEpic" / "BBB.replay", other.bytes());
    save(game / "DemosEpic" / "broken.replay", "not a replay");
    fixtures::File sorted;
    sorted.id = "CCC";
    fs::create_directories(game / "DemosEpic" / "AutoSaved" / "Ranked_2v2");
    save(game / "DemosEpic" / "AutoSaved" / "Ranked_2v2" / "match.replay", sorted.bytes());
    save(game / "DemosEpic" / "AscendPro-1.replay", bytes);
    {
        bool locked = false;
        Service service{game, data, std::chrono::milliseconds(300), [&](const fs::path& file) {
            if (locked) return false;
            fs::create_directories(root / "bin");
            fs::rename(file, root / "bin" / (file.parent_path().filename().string() + file.filename().string()));
            return true;
        }};
        service.rescan();
        wait([&] { return !service.scanning(); });
        const auto find = [&](const std::string& id) -> const Replay* {
            static std::shared_ptr<const Library> held;
            held = service.library();
            for (const auto& entry : held->replays)
                if (entry.id == id) return &entry;
            return nullptr;
        };
        check(service.library()->replays.size() == 4, "copies merge, folders inside count and downloads stay out");
        check(find("AAA") && find("AAA")->files.size() == 2, "both copies are kept");
        check(find("broken") && !find("broken")->readable && find("broken")->date, "an unreadable file is still listed");
        wait([&] { return service.details(game / "DemosEpic" / "BBB.replay") != nullptr; });
        const auto details = service.details(game / "DemosEpic" / "BBB.replay");
        check(details && details->saves.size() == 2 && details->replay.goals.size() == 3, "a replay's timeline is read when asked for");
        wait([&] { return service.downloads() != nullptr; });
        const auto kept = service.downloads();
        check(kept && kept->size() == 1 && kept->front().id == "1" && kept->front().stats && kept->front().players.size() == 4, "downloads are listed");
        service.remove(*find("AAA"));
        check(!find("AAA") && service.undoRemaining(), "a deleted replay leaves the list");
        service.undoRemove();
        check(find("AAA") && !service.undoRemaining() && fs::exists(game / "Demos" / "AAA.replay"), "undo brings it back");
        service.remove(*find("AAA"));
        wait([&] { return !service.undoRemaining(); });
        wait([&] { return !fs::exists(game / "DemosEpic" / "AAA.replay") && !fs::exists(game / "Demos" / "AAA.replay"); });
        check(!fs::exists(game / "Demos" / "AAA.replay") && !fs::exists(game / "DemosEpic" / "AAA.replay")
              && fs::exists(root / "bin" / "DemosAAA.replay"), "every copy goes to the bin");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        fs::rename(root / "bin" / "DemosAAA.replay", game / "Demos" / "AAA.replay");
        service.rescan();
        wait([&] { return !service.scanning(); });
        check(find("AAA"), "a replay restored from the bin is listed again");
        locked = true;
        service.remove(*find("AAA"));
        wait([&] { return !service.notice().empty(); });
        check(find("AAA") && !service.notice().empty(), "a replay that can't be moved comes back and says so");
        locked = false;

        const auto file = game / "DemosEpic" / "BBB.replay";
        const auto written = fs::last_write_time(file);
        service.rename("BBB", "comeback");
        check(service.marks().nameOf(*find("BBB")) == "comeback", "a new name shows at once");
        wait([&] { return find("BBB")->title == "comeback"; });
        check(find("BBB")->title == "comeback" && service.marks().names.empty(), "the name moves into the file");
        check(fs::last_write_time(file) == written, "a rename keeps the file's date");
        service.rescan();
        wait([&] { return !service.scanning(); });
        check(find("BBB")->title == "comeback" && !service.renameFailed("BBB"), "the name is still there after a scan");
        service.rename("broken", "nope");
        wait([&] { return service.renameFailed("broken"); });
        check(service.renameFailed("broken") && service.marks().nameOf(*find("broken")) == "nope", "an unreadable file keeps its name in Ascend");
        service.remove(*find("BBB"));
    }
    check(!fs::exists(game / "DemosEpic" / "BBB.replay"), "closing finishes a waiting delete");
    check(generatedTitle("2025-08-18.18.26 Player Ranked Duel Loss") && generatedKind("2025-08-18.18.26 Player Ranked Duel Loss") == "Ranked Duel",
          "an uploader's title is not a name");
    for (const auto* title : {"2026-12-21_22-15_Ranked2v2_Win_3-2", "Ranked2v2 Win 3-2 2026-12-21 22-15"})
        check(generatedKind(title) == "Ranked Doubles", "nor is one made by Ascend Replays");
    check(generatedTitle("2026-12-21 Win 3-2") && generatedKind("2026-12-21 Win 3-2").empty(), "one that says little stays blank");
    {
        Replay match;
        match.readable = true;
        match.players = {{"Old Tag", 0}, {"Rival", 1}};
        match.owner = "Old Tag";
        match.teamSize = 1;
        match.score1 = 2;
        match.matchType = "Online";
        check(replayLabel(match, "Jdnn", 0) == "Old Tag Duel Loss", "a match nothing calls ranked only says its size");
        match.players[0].name = "Jdnn";
        check(replayLabel(match, "Jdnn", 10) == "Jdnn Ranked Duel Loss", "the match log says it was ranked");
        match.title = "2025-08-18.18.26 Player Ranked Duel Loss";
        check(replayLabel(match, "Jdnn", 0) == "Jdnn Ranked Duel Loss", "so does an uploader's title");
        match.title.clear();
        match.matchType = "Private";
        match.score0 = 3;
        check(replayLabel(match, "Jdnn", 0) == "Jdnn Private Duel Win", "private matches say so");
        Filter search;
        match.label = "Jdnn Private Duel Win";
        search.search = "duel";
        check(matches(match, search, {}), "the shown name can be searched");
    }
    {
        namespace rv = ascend::review;
        const auto file = root / "AscendReviews.txt";
        const auto note = [](const char* id, const char* replay, const char* tag, int frame, long long written, int date = 20261220) {
            rv::Note out;
            out.id = id, out.replay = replay, out.tag = tag, out.frame = frame, out.written = written, out.date = date;
            return out;
        };
        {
            rv::Book book{file};
            auto first = note("a", "R1", "Lazy challenge", 1200, 100);
            first.text = "first line\nsecond\twith a tab and a \\ slash", first.player = "Jdnn", first.author = "Coach";
            first.clock = 161, first.blue = 2, first.orange = 1, first.map = "stadium_p", first.file = "C:\\new\\table.replay";
            check(book.add(first), "a note saves");
            rv::Book other{file}; // The app and the game have it open at once.
            check(other.add(note("b", "R1", "Bad clear", 2400, 101)), "the other program adds one");
            check(book.add(note("c", "R2", "", 30, 102, 20261221)) && book.notes().size() == 3, "adding keeps what the other wrote");
            const auto back = rv::Book{file}.notes().front();
            check(back.text == first.text && back.player == "Jdnn" && back.author == "Coach" && back.clock == 161 && back.blue == 2
                  && back.orange == 1 && back.map == "stadium_p" && back.file == first.file && back.frame == 1200 && back.date == 20261220,
                  "every part of a note comes back as it was");
            check(rv::clockText(back) == "2:41", "the clock reads as in the game");
            check(book.change("a", "Bad shot", "fixed") && rv::Book{file}.notes().front().tag == "Bad shot", "a note can be changed");
            check(book.remove("a") && rv::Book{file}.notes().size() == 2, "and deleted");
            check(book.tagFor(" lazy CHALLENGE ") == "Lazy challenge", "a typed tag that exists is that tag");
            check(book.tagFor("Kuxir too early") == "Kuxir too early", "a new one is kept as typed");
            book.change("c", "Kuxir too early", "");
            check(book.custom() == std::vector<std::string>{"Kuxir too early"} && book.tagFor("KUXIR too early") == "Kuxir too early",
                  "and is offered from then on");
            { std::ofstream(file, std::ios::app | std::ios::binary) << "later\tsomething new\n"; }
            fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(5));
            book.remove("b");
            std::ifstream in(file, std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(in), {}};
            check(text.find("later\tsomething new") != std::string::npos, "a line from a newer version is kept");
        }
        std::vector<rv::Note> notes;
        for (int i = 0; i < 3; ++i) notes.push_back(note("x", i ? "R1" : "R2", "Bad clear", i, i));
        for (int i = 0; i < 3; ++i) notes.push_back(note("y", "R1", "Kickoff", i, 50 + i));
        notes.push_back(note("z", "R1", "Good play", 1, 9));
        notes.push_back(note("w", "R1", "", 1, 9));
        for (int i = 0; i < 12; ++i) notes.push_back(note("v", ("New" + std::to_string(i)).c_str(), "Hesitated", 1, 99, 20261101 + i));
        const auto counts = rv::summary(notes);
        check(counts.size() == 3 && counts[0].tag == "Hesitated" && counts[0].times == 8, "only the last ten matches count, and praise and plain notes don't");
        check(counts[1].tag == "Bad clear" && counts[1].times == 3 && !counts[1].fix.empty() && counts[2].tag == "Kickoff",
              "a tie goes to the mistake seen in more matches");
        check(rv::summary({}).empty(), "no notes add up to nothing");
    }
    check(!generatedTitle("the double tap") && !generatedTitle("easy win") && !generatedTitle("2026-12-21 best goal"), "a player's own name stays");
    fs::remove_all(root);
    if (!failures) std::cout << "Replay tests passed.\n";
    return failures != 0;
}
