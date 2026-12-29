// The Ascend app's rules, and with a stand-in server's address (see hub_end_to_end.py) everything it does over the network.

#include "../hub/Http.h"
#include "../hub/Saver.h"
#include "SharedMenu.h"
#include "WatchRequest.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>

using namespace ascend::hub;
namespace fs = std::filesystem;

namespace {

int failures = 0;

template <class A, class B> void same(const A& got, const B& want, const char* what, int line)
{
    if (got == want) return;
    ++failures;
    std::cout << "line " << line << ": " << what << ": got \"" << got << "\", wanted \"" << want << "\"\n";
}
void holds(bool ok, const char* what, int line)
{
    if (ok) return;
    ++failures;
    std::cout << "line " << line << ": " << what << '\n';
}
#define SAME(got, want) same(got, want, #got, __LINE__)
#define HOLDS(what) holds(what, #what, __LINE__)

struct Folder {
    fs::path path = fs::temp_directory_path() / ("ascend-hub-checks-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code error; fs::remove_all(path, error); }
};

std::string textOf(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void write(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary | std::ios::trunc) << text; }

Match match(int playlist = 11, int a = 3, int b = 2, int winner = 0, int team = 0)
{
    auto out = sampleMatch();
    out.guid = "guid";
    out.playlistId = playlist;
    out.playlist = playlistOf(playlist);
    out.score0 = a, out.score1 = b, out.winner = winner, out.myTeam = team;
    out.overtime = false;
    out.player.clear();
    return out;
}

void rules()
{
    SAME(match().outcomeWord(), std::string{"WIN"});
    SAME(match().score(), "3-2");
    SAME(match(11, 3, 2, 0, 1).outcomeWord(), std::string{"LOSS"});
    SAME(match(11, 3, 2, 0, 1).score(), "2-3");
    SAME(match(11, 1, 4, 0).outcomeWord(), std::string{"WIN"}); // The other side forfeited while ahead.
    SAME(match(11, 3, 2, -1).outcomeWord(), std::string{"WIN"});
    SAME(match(11, 2, 2, -1).outcomeWord(), std::string{"DRAW"});
    SAME(match(11, 3, 2, 0, -1).outcomeWord(), std::string{"UNKNOWN"});

    const auto kept = [](const Match& m, auto change) {
        Filters filters;
        change(filters);
        return !skipReason(m, filters);
    };
    HOLDS(kept(match(), [](Filters&) {}));
    HOLDS(!kept(match(3), [](Filters& f) { f.rankedOnly = true; }));
    HOLDS(kept(match(28), [](Filters& f) { f.rankedOnly = true; }));
    HOLDS(!kept(match(), [](Filters& f) { f.playlists[ranked2v2] = false; }));
    HOLDS(kept(match(), [](Filters& f) { f.outcome = 1; }));
    HOLDS(!kept(match(), [](Filters& f) { f.outcome = 2; }));
    HOLDS(kept(match(11, 3, 2, 0, 1), [](Filters& f) { f.outcome = 2; }));
    HOLDS(!kept(match(11, 3, 2, 0, -1), [](Filters& f) { f.outcome = 1; }));
    HOLDS(!kept(match(), [](Filters& f) { f.outcome = 3; }));
    HOLDS(kept(sampleMatch(), [](Filters& f) { f.outcome = 3; }));
    HOLDS(kept(match(11, 4), [](Filters& f) { f.maxGoalDifference = 2; }));
    HOLDS(!kept(match(11, 5), [](Filters& f) { f.maxGoalDifference = 2; }));

    HOLDS((playlistOf(999) == Playlist{"Playlist 999", extraModes, false}));
    HOLDS(playlistOf(61, {61}).ranked);

    auto named = match(10, 3, 2, 0, 1);
    named.player = "Jdnn";
    SAME(buildName(defaultName, named), "Jdnn Ranked Duel Loss");
    SAME(buildName(defaultName, match(2)), "Player Casual Doubles Win");
    named = match(6, 3, 2, 0, -1);
    named.player = "a|b";
    SAME(buildName(defaultName, named), "ab Private");
    SAME(buildName(namePresets[1], match()), "2026-12-21_22-15_Ranked2v2_WIN_3-2");
    SAME(buildName("{score} {result} my {playlist}", match()), "3-2 WIN my Ranked2v2");
    SAME(buildName("{date}_{overtime}_{score}", sampleMatch()), "2026-12-21_OT_3-2");
    SAME(buildName("{date}_{overtime}_{score}", match()), "2026-12-21_3-2");
    SAME(buildName("{date} - {overtime} - {score}", match()), "2026-12-21 3-2");
    SAME(buildName("{score}_{overtime}", match()), "3-2");
    SAME(buildName("{overtime}", match()), "_");
    SAME(buildName("con", match()), "_con");
    for (const std::string bad : {"", "  ", "{nope}", "{date", "a/b", "..\\{date}", "x:{date}"}) {
        HOLDS(!nameProblem(bad).empty());
        SAME(readConfig(*ascend::readJson("{\"file_name\": " + ascend::jsonText(bad) + "}"), "C:\\R").name, std::string{defaultName});
    }
    HOLDS(!nameProblem(std::string(100, 'a')).empty());
    SAME(nameProblem(defaultName), "");

    SaverConfig config;
    config.folder = "C:\\R";
    HOLDS(folderFor(match(), config) == fs::path{"C:\\R\\Ranked_2v2\\2026-12"});
    config.byPlaylist = config.byMonth = false;
    HOLDS(folderFor(match(), config) == fs::path{"C:\\R"});
    config.filters.outcome = 3;
    config.filters.maxGoalDifference = 1;
    config.filters.playlists[casual] = false;
    config.saving = false;
    config.folder = L"C:\\Jeux \"é\"";
    HOLDS(readConfig(*ascend::readJson(configText(config)), "C:\\R") == config);
    // The file the earlier app wrote.
    const auto earlier = readConfig(*ascend::readJson(R"({"poll_minutes": 15, "save_folder": "D:\\Replays", "filters": {"ranked_only": true,
        "playlists": {"casual": false}, "outcome": "wins", "max_goal_difference": null}})"), "C:\\R");
    HOLDS(earlier.folder == fs::path{"D:\\Replays"} && earlier.filters.rankedOnly && !earlier.filters.playlists[casual]
        && earlier.filters.playlists[ranked2v2] && earlier.filters.outcome == 1 && earlier.filters.maxGoalDifference == -1 && earlier.saving);

    const std::string code = "0123456789abcdef0123456789abcdef";
    SAME(findCode("{\"redirectUrl\":\"https://x\",\"authorizationCode\":\"" + code + "\",\"sid\":null}"), code);
    SAME(findCode("{\"authorizationCode\": \"" + code + "\"}"), code);
    SAME(findCode("{\"authorizationCode\":null}"), "");
    SAME(findCode(code), "");
    SAME(findCode(" \"" + code + "\" ", true), code);
    HOLDS(loginPage().starts_with("https://www.epicgames.com/id/login?redirectUrl=https%3A%2F%2Fwww.epicgames.com%2Fid%2Fapi%2Fredirect%3FclientId%3D"));

    SAME(buildId("261215.33795.537503"), -1248469100); // From the game's own log.
    HOLDS(parseVersions("\tgameVersion  = \"270101.11111.222222\"\n\tfeatureSet   = \"PrimeUpdate62\"\n\tbuildSecret  = \"ab12\"\n").has_value());
    HOLDS(!parseVersions("gameVersion = \"1\"").has_value());

    SAME(unprotect(protect("secret")), "secret");
    HOLDS(protect("secret").find("secret") == std::string::npos);
    SAME(ascend::readJson(ascend::jsonText("a\"\\\n\xC3\xA9"))->text(), "a\"\\\n\xC3\xA9");
    HOLDS(!ascend::readJson("{oops"));
}

void shared()
{
    Folder folder;
    const auto file = folder.path / "menu.txt";
    ascend::SharedMenu game{file}, app{file};
    ascend::MenuLook look;
    HOLDS(!app.changed(look));
    look.accent = 3;
    look.custom = {true, 200, 210, 220};
    look.saved = {{true, 200, 210, 220}, {true, 1, 2, 3}};
    look.volume = 40;
    look.animations = false;
    HOLDS(game.write(look));
    HOLDS(!game.changed(look)); // Its own change isn't news.
    const auto read = app.changed({});
    HOLDS(read && *read == look);
    HOLDS(!app.changed(look));
    write(file, "nonsense");
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(2));
    HOLDS(!app.changed(look));

    const auto replay = folder.path / L"caf\u00e9.replay", request = folder.path / "watch.txt";
    write(replay, "x");
    HOLDS(ascend::leaveWatchRequest(request, {replay, 12.5f, "Me"}, 1000));
    const auto taken = ascend::takeWatchRequest(request, 1100);
    HOLDS(taken && taken->file == replay && taken->seconds == 12.5f && taken->player == "Me");
    HOLDS(!ascend::takeWatchRequest(request, 1100)); // Only once.
    ascend::leaveWatchRequest(request, {replay, 0.f, ""}, 1000);
    HOLDS(!ascend::takeWatchRequest(request, 1000 + ascend::watchRequestLife + 1));
    HOLDS(!fs::exists(request));
    ascend::leaveWatchRequest(request, {folder.path / "gone.replay", 0.f, ""}, 1000);
    HOLDS(!ascend::takeWatchRequest(request, 1000));
}

// ---- Against the stand-in server ----

struct Run {
    std::string url;
    Folder folder;
    long long clock = 1'800'000'000;
    bool playing = false;
    std::vector<int> cards;
    std::unique_ptr<Saver> saver;

    explicit Run(std::string server) : url(std::move(server))
    {
        control("{\"reset\": 1}");
        restart();
        saver->signIn(std::string(32, '0'));
    }
    void control(const std::string& order) { request("POST", url + "/control", {}, order); }
    void add(const std::string& fields) { control("{\"match\": {" + fields + "}}"); }
    void restart(const std::string& server = {})
    {
        const auto base = server.empty() ? url : server;
        saver.reset();
        saver = std::make_unique<Saver>(folder.path, folder.path / "replays",
            Saver::Hooks{[this] { return playing; }, [this](int count) { cards.push_back(count); }, [this] { return clock; }, folder.path / "log.txt"},
            Endpoints{base + "/egs", base + "/eos", base + "/rpc", base + "/version"});
    }
    std::string requests() { return request("GET", url + "/requests").body; }
    int asked(const std::string& what)
    {
        const auto all = requests();
        int count = 0;
        for (auto at = all.find(what); at != std::string::npos; at = all.find(what, at + 1)) ++count;
        return count;
    }
    std::vector<std::string> replays()
    {
        std::vector<std::string> out;
        std::error_code error;
        for (const auto& entry : fs::recursive_directory_iterator(folder.path / "replays", error))
            if (entry.is_regular_file()) out.push_back(narrow(fs::relative(entry.path(), folder.path / "replays").generic_wstring()));
        std::ranges::sort(out);
        return out;
    }
    std::string statusOf(const std::string& guid)
    {
        for (const auto& record : saver->status().recent) if (record.guid == guid) return record.status;
        return {};
    }
    void change(auto edit)
    {
        auto config = saver->config();
        edit(config);
        saver->setConfig(config);
    }
    std::string error() { return saver->status().error; }
};

void endToEnd(const std::string& url)
{
    { // Matching replays are saved once, and skipped ones are never downloaded.
        Run run(url);
        run.change([](SaverConfig& c) { c.filters.outcome = 1; });
        run.add("\"guid\": \"a\", \"overtime\": true");
        run.add("\"guid\": \"b\", \"playlist\": 13, \"mine\": 0, \"theirs\": 4");
        run.saver->step();
        SAME(run.error(), "");
        SAME(run.saver->status().name, "Me");
        SAME(run.replays().size(), 1u);
        SAME(run.replays().empty() ? "" : run.replays()[0], "Ranked_2v2/2026-09/Me Ranked Doubles Win.replay");
        SAME(run.asked("GUID=b"), 0);
        SAME(run.saver->status().saved, 1);
        HOLDS(textOf(run.saver->status().recent.back().path).size() > 5000);

        // Neither is looked at again, also after a restart or a change of settings.
        run.change([](SaverConfig& c) { c.filters.outcome = 0; });
        run.restart();
        SAME(run.saver->config().filters.outcome, 0);
        run.saver->step();
        SAME(run.replays().size(), 1u);
        SAME(run.asked("GUID="), 1);

        // Unless the player asks for one.
        SAME(run.statusOf("b"), "skipped");
        run.saver->saveAnyway("b");
        HOLDS(run.saver->waitingToSave("b"));
        run.playing = true;
        run.saver->step();
        SAME(run.statusOf("b"), "skipped"); // Never while the game is open.
        run.playing = false;
        run.saver->step();
        SAME(run.statusOf("b"), "saved");
        HOLDS(!run.saver->waitingToSave("b"));
        run.control("{\"entries\": []}");
        run.saver->saveAnyway("a-very-old-one");
        run.saver->step();
        HOLDS(run.saver->status().note.find("last 20") != std::string::npos && !run.saver->waitingToSave("a-very-old-one"));
    }
    { // The calendar gets every match once, with the MMR change and the lobby's rank on ranked ones.
        Run run(url);
        run.change([](SaverConfig& c) { c.filters.outcome = 1; });
        const std::string skills = ", \"skills\": {\"PrevMu\": 45.05, \"Tier\": 16, \"bValid\": true, \"Mu\": ";
        run.add("\"guid\": \"a\"" + skills + "45.5}");
        run.add("\"guid\": \"b\", \"mine\": 1, \"replay\": \"broken\"" + skills + "44.6}");
        run.add("\"guid\": \"c\", \"playlist\": 2" + skills + "45.5}");
        run.add("\"guid\": \"d\", \"playlist\": 13, \"skills\": {\"PrevMu\": 0, \"Mu\": 45.5, \"Tier\": 16, \"bValid\": true}");
        run.saver->step();
        run.saver->checkNow();
        run.saver->step();
        const auto log = std::regex_replace(textOf(run.folder.path / "log.txt"), std::regex("(^|\\n)202609\\d\\d\\t\\d+"), "$1when");
        SAME(log, "when\t11\t1\t9.00\ta\t16\nwhen\t11\t-1\t-9.00\tb\t16\nwhen\t2\t1\t?\tc\nwhen\t13\t1\t?\td\t16\n");
    }
    { // Names of the player's own, and two matches in the same minute.
        Run run(url);
        run.change([](SaverConfig& c) { c.name = "{result} {score}"; c.byMonth = false; });
        run.add("\"guid\": \"a\", \"start\": 1790000000");
        run.add("\"guid\": \"b\", \"start\": 1790000000");
        run.saver->step();
        const auto files = run.replays();
        HOLDS((files == std::vector<std::string>{"Ranked_2v2/WIN 3-2.replay", "Ranked_2v2/WIN 3-2_2.replay"}));
    }
    { // Rocket League is never contacted while the game is open, and is the moment it closes.
        Run run(url);
        run.playing = true;
        run.add("\"guid\": \"a\"");
        run.saver->checkNow();
        run.saver->step();
        run.clock += 100000;
        run.saver->step();
        SAME(run.asked("rpc") + run.asked("Matches"), 0);
        HOLDS(run.saver->status().gameRunning && run.saver->status().signedIn);
        run.saver->matchEnded("a");
        run.saver->matchEnded("a");
        run.saver->matchEnded("late");
        SAME(run.saver->status().unsaved, 2);
        run.playing = false;
        run.saver->step();
        SAME(run.statusOf("a"), "saved");
        HOLDS((run.cards == std::vector<int>{1}));

        // The last match wasn't in the history yet, so it is asked for again a minute later.
        SAME(run.saver->status().unsaved, 1);
        run.clock += 30;
        run.saver->step();
        SAME(run.asked("GetMatchHistory"), 1);
        run.add("\"guid\": \"late\"");
        run.clock += 31;
        run.saver->step();
        SAME(run.statusOf("late"), "saved");
        SAME(run.saver->status().unsaved, 0);

        // Nothing is asked on a timer.
        const int before = run.asked("GetMatchHistory");
        for (int i = 0; i < 50; ++i) {
            run.clock += 3600;
            run.saver->step();
        }
        SAME(run.asked("GetMatchHistory"), before);
        run.saver->checkNow();
        run.saver->step();
        SAME(run.asked("GetMatchHistory"), before + 1);
    }
    { // The count of unsaved matches survives a restart, and one that never shows up is given up on.
        Run run(url);
        run.saver->step();
        run.playing = true;
        run.saver->step();
        for (int i = 0; i < 18; ++i) run.saver->matchEnded("m" + std::to_string(i));
        run.restart();
        SAME(run.saver->status().unsaved, 18);
        run.playing = false;
        const int before = run.asked("GetMatchHistory");
        for (int i = 0; i < 10; ++i) {
            run.clock += 61;
            run.saver->step();
        }
        SAME(run.asked("GetMatchHistory"), before + 4);
        SAME(run.saver->status().unsaved, 0);
        HOLDS(run.cards.empty());
    }
    { // Saving switched off keeps the login and checks nothing by itself.
        Run run(url);
        run.saver->step();
        run.change([](SaverConfig& c) { c.saving = false; });
        const int before = run.asked("GetMatchHistory");
        run.playing = true;
        run.saver->step();
        run.saver->matchEnded("a");
        run.playing = false;
        run.saver->step();
        SAME(run.asked("GetMatchHistory"), before);
        SAME(run.saver->status().unsaved, 0);
        HOLDS(run.saver->status().signedIn);
        run.change([](SaverConfig& c) { c.saving = true; });
        run.saver->step();
        SAME(run.asked("GetMatchHistory"), before + 1);
    }
    { // A download that isn't a replay is tried again a few times.
        Run run(url);
        run.add("\"guid\": \"a\", \"replay\": \"<html>not a replay</html>\"");
        for (int i = 0; i < 5; ++i) {
            SAME(run.statusOf("a"), "");
            run.saver->step();
            run.clock += 121;
        }
        SAME(run.statusOf("a"), "failed");
        SAME(run.replays().size(), 0u);
    }
    { // A folder that can't be written to is not the match's fault.
        Run run(url);
        run.add("\"guid\": \"a\"");
        write(run.folder.path / "replays", "a file where the folder should be");
        run.saver->step();
        HOLDS(run.error().find("Couldn't save") != std::string::npos);
        SAME(run.statusOf("a"), "");
        fs::remove(run.folder.path / "replays");
        run.saver->checkNow();
        run.saver->step();
        SAME(run.statusOf("a"), "saved");
    }
    { // A game update is picked up.
        Run run(url);
        run.control(R"({"accepted_version": "270101.11111.222222", "version_source": "\tgameVersion  = \"270101.11111.222222\"\n\tfeatureSet   = \"PrimeUpdate62\"\n\tbuildSecret  = \"ab12\"\n"})");
        run.add("\"guid\": \"a\"");
        run.saver->step();
        SAME(run.statusOf("a"), "saved");
        HOLDS(textOf(run.folder.path / "game-version.json").find("PrimeUpdate62") != std::string::npos);
        // One that can't be found is reported, and tried again later.
        run.control(R"({"accepted_version": "280101.11111.222222"})");
        run.saver->checkNow();
        run.saver->step();
        HOLDS(run.error().find("refused") != std::string::npos && run.saver->status().retryAt > run.clock && run.saver->status().signedIn);
    }
    { // A new ranked playlist counts as ranked.
        Run run(url);
        run.change([](SaverConfig& c) { c.filters.rankedOnly = true; });
        run.add("\"guid\": \"a\", \"playlist\": 61");
        run.add("\"guid\": \"b\", \"playlist\": 998");
        run.saver->step();
        SAME(run.statusOf("a"), "saved");
        SAME(run.statusOf("b"), "skipped");
    }
    { // The login is encrypted, survives a restart, and is asked for again when it runs out.
        Run run(url);
        run.saver->step();
        HOLDS(textOf(run.folder.path / "session.bin").find("refresh") == std::string::npos);
        run.restart();
        HOLDS(run.saver->status().signedIn);
        run.saver->step();
        SAME(run.error(), "");
        run.restart();
        run.control("{\"refresh_tokens\": []}");
        run.saver->checkNow();
        run.saver->step();
        HOLDS(!run.saver->status().signedIn && run.error().find("Log in again") != std::string::npos);
        HOLDS(!fs::exists(run.folder.path / "session.bin"));
        run.saver->signIn(std::string(32, '1')); // Not a key Epic gave out.
        run.saver->step();
        HOLDS(!run.saver->status().signedIn && run.error().find("already used") != std::string::npos);
    }
    { // Signing out ends the session at Epic, even after a restart.
        Run run(url);
        run.saver->step();
        run.restart();
        run.saver->signOut();
        run.saver->step();
        SAME(run.asked("DELETE /egs/sessions/kill/egs"), 1);
        HOLDS(!run.saver->status().signedIn && !fs::exists(run.folder.path / "session.bin"));
    }
    { // Being offline keeps the login and tries again soon. The card waits for the check that works.
        Run run(url);
        run.saver->step();
        run.playing = true;
        run.saver->step();
        run.add("\"guid\": \"a\"");
        run.restart("http://127.0.0.1:9");
        run.saver->step();
        run.playing = false;
        run.saver->step();
        HOLDS(run.saver->status().signedIn && run.error().find("Couldn't connect") != std::string::npos);
        SAME(run.saver->status().retryAt, run.clock + 120);
        const auto log = textOf(run.folder.path / "ascend-replays.log");
        HOLDS(log.find("Offline") != std::string::npos && log.find("refresh-") == std::string::npos && log.find("127.0.0.1") == std::string::npos);
    }
    { // The worker itself.
        Run run(url);
        run.add("\"guid\": \"a\"");
        run.saver->start();
        for (int i = 0; i < 100 && run.statusOf("a") != "saved"; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        SAME(run.statusOf("a"), "saved");
        HOLDS(run.saver->stop());
    }
}

} // namespace

int main(int argc, char** argv)
{
    try {
        rules();
        shared();
        if (argc > 1) endToEnd(argv[1]);
    } catch (const std::exception& error) {
        std::cout << "Stopped: " << error.what() << '\n';
        return 1;
    }
    std::cout << (failures ? std::to_string(failures) + " failed\n" : std::string{argc > 1 ? "All rules and network checks passed\n" : "All rules passed\n"});
    return failures ? 1 : 0;
}
