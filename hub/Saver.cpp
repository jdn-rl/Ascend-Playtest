#include "Saver.h"
#include "Services.h"
#include "PlayerRanks.h"

#include <windows.h>
#include <winsqlite/winsqlite3.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <sstream>
#include <thread>

namespace ascend::hub {
namespace fs = std::filesystem;
namespace {

constexpr int historyLimit = 20; // Rocket League lists only this many matches.
constexpr int maxAttempts = 5;
constexpr int lateMatchTries = 3; // The last match can take a minute to reach the history.
constexpr int soon = 2 * 60, later = 30 * 60; // Seconds until a failed check is tried again.
constexpr const char* saved = "saved";
constexpr const char* skipped = "skipped";
constexpr const char* failed = "failed";

struct Statement {
    sqlite3_stmt* row = nullptr;
    int at = 0;
    Statement(sqlite3* db, const char* sql)
    {
        if (sqlite3_prepare_v2(db, sql, -1, &row, nullptr) != SQLITE_OK) throw DiskError(sqlite3_errmsg(db));
    }
    ~Statement() { sqlite3_finalize(row); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement& bind(const std::string& text)
    {
        sqlite3_bind_text(row, ++at, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT);
        return *this;
    }
    Statement& bind(long long number) { sqlite3_bind_int64(row, ++at, number); return *this; }
    Statement& bind(double number) { sqlite3_bind_double(row, ++at, number); return *this; }
    Statement& bindNothing() { sqlite3_bind_null(row, ++at); return *this; }
    bool next()
    {
        const int result = sqlite3_step(row);
        if (result != SQLITE_ROW && result != SQLITE_DONE) throw DiskError(sqlite3_errmsg(sqlite3_db_handle(row)));
        return result == SQLITE_ROW;
    }
    std::string text(int column)
    {
        const auto* value = sqlite3_column_text(row, column);
        return value ? std::string{reinterpret_cast<const char*>(value), static_cast<std::size_t>(sqlite3_column_bytes(row, column))} : std::string{};
    }
    long long number(int column) { return sqlite3_column_int64(row, column); }
};

struct Partial {
    fs::path path;
    ~Partial() { std::error_code error; fs::remove(path, error); }
};

void fetchReplay(const std::string& url, const fs::path& target)
{
    // The service hands out http links. Prefer https, and use the link as given if that is refused.
    std::vector<std::string> urls{url};
    if (url.starts_with("http://")) {
        const auto host = url.substr(7, url.find('/', 7) - 7);
        if (host.ends_with(".psynet.gg")) urls.insert(urls.begin(), "https://" + url.substr(7));
    } else if (!url.starts_with("https://")) throw DownloadError("The replay link is not a web address");
    for (std::size_t i = 0; i < urls.size(); ++i) {
        const bool last = i + 1 == urls.size();
        std::ofstream file(target, std::ios::binary | std::ios::trunc);
        if (!file) throw DiskError(systemMessage(GetLastError()));
        std::string start;
        std::size_t size = 0;
        int status = 0;
        try {
            status = download(urls[i], [&](std::string_view piece) {
                size += piece.size();
                if (size > 200u * 1024 * 1024) throw DownloadError("The file is too large to be a replay");
                if (start.size() < 256) start += piece.substr(0, 256 - start.size());
                file.write(piece.data(), static_cast<std::streamsize>(piece.size()));
                if (!file) throw DiskError(systemMessage(GetLastError()));
            });
        } catch (const NetworkError&) {
            if (last) throw;
            continue;
        }
        if (status != 200) {
            if (last) throw DownloadError("Replay server answered " + std::to_string(status));
            continue;
        }
        file.close();
        if (!file) throw DiskError(systemMessage(GetLastError()));
        if (start.find("TAGame.Replay") == std::string::npos) throw DownloadError("The file is not a Rocket League replay");
        return;
    }
}

fs::path saveReplay(const Match& match, const SaverConfig& config)
{
    if (match.link.empty()) throw DownloadError("No replay link yet");
    const auto folder = folderFor(match, config);
    std::error_code error;
    fs::create_directories(folder, error);
    if (error) throw DiskError(systemMessage(static_cast<DWORD>(error.value())));
    auto id = match.guid;
    std::erase_if(id, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-'; });
    // Downloaded beside it first, so a broken download never looks like a replay.
    const Partial partial{folder / widen(id + ".part")};
    fetchReplay(match.link, partial.path);
    const auto name = widen(buildName(config.name, match));
    auto target = folder / (name + L".replay");
    for (int n = 2; fs::exists(target, error); ++n) target = folder / (name + L"_" + std::to_wstring(n) + L".replay");
    if (!MoveFileExW(partial.path.c_str(), target.c_str(), 0)) throw DiskError(systemMessage(GetLastError()));
    return target;
}

// Skips matches already there, and does nothing on a PC without BakkesMod.
void addToCalendar(const fs::path& path, const std::vector<Match>& matches)
{
    std::error_code error;
    if (path.empty() || !fs::is_directory(path.parent_path(), error)) return;
    std::set<std::string> known;
    {
        std::ifstream in(path);
        for (std::string line; std::getline(in, line);) {
            std::istringstream row(line);
            std::string field;
            for (int i = 0; i < 6 && std::getline(row, field, '\t'); ++i)
                if (i == 5) known.insert(field.substr(0, field.find_last_not_of('\r') + 1));
        }
    }
    std::string rows;
    for (const auto& match : matches)
        if (!match.noContest && !known.contains(match.guid)) rows += logLine(match) + '\n';
    if (!rows.empty()) std::ofstream(path, std::ios::binary | std::ios::app) << rows;
}

} // namespace

// ---- Settings ---------------------------------------------------------------------------

SaverConfig readConfig(const Json& json, const fs::path& defaultFolder)
{
    SaverConfig out;
    out.folder = defaultFolder;
    out.saving = json["saving"].truth(true);
    out.later = json["not_now"].truth(false);
    out.byPlaylist = json["subfolder_by_playlist"].truth(true);
    out.byMonth = json["subfolder_by_month"].truth(true);
    if (const auto name = json["file_name"].text(); nameProblem(name).empty()) out.name = name;
    if (const auto folder = json["save_folder"].text(); !folder.empty()) {
        wchar_t expanded[1024]{};
        const auto length = ExpandEnvironmentStringsW(widen(folder).c_str(), expanded, 1024);
        if (length && length <= 1024 && fs::path{expanded}.is_absolute()) out.folder = expanded;
    }
    const auto& filters = json["filters"];
    out.filters.rankedOnly = filters["ranked_only"].truth(false);
    for (std::size_t i = 0; i < outcomeKeys.size(); ++i)
        if (filters["outcome"].text() == outcomeKeys[i]) out.filters.outcome = static_cast<int>(i);
    if (filters["max_goal_difference"].is<double>()) out.filters.maxGoalDifference = std::max(-1, filters["max_goal_difference"].number());
    for (std::size_t i = 0; i < groups.size(); ++i) out.filters.playlists[i] = filters["playlists"][groups[i].key].truth(true);
    return out;
}

std::string configText(const SaverConfig& config)
{
    const auto flag = [](bool on) { return on ? "true" : "false"; };
    std::ostringstream out;
    out << "{\n  \"saving\": " << flag(config.saving) << ",\n  \"not_now\": " << flag(config.later)
        << ",\n  \"save_folder\": " << jsonText(narrow(config.folder.native())) << ",\n  \"file_name\": " << jsonText(config.name)
        << ",\n  \"subfolder_by_playlist\": " << flag(config.byPlaylist) << ",\n  \"subfolder_by_month\": " << flag(config.byMonth)
        << ",\n  \"filters\": {\n    \"ranked_only\": " << flag(config.filters.rankedOnly) << ",\n    \"playlists\": {";
    for (std::size_t i = 0; i < groups.size(); ++i)
        out << (i ? "," : "") << "\n      \"" << groups[i].key << "\": " << flag(config.filters.playlists[i]);
    out << "\n    },\n    \"outcome\": \"" << outcomeKeys[static_cast<std::size_t>(config.filters.outcome)] << "\",\n    \"max_goal_difference\": "
        << (config.filters.maxGoalDifference < 0 ? "null" : std::to_string(config.filters.maxGoalDifference)) << "\n  }\n}\n";
    return out.str();
}

fs::path folderFor(const Match& match, const SaverConfig& config)
{
    auto folder = config.folder;
    if (config.byPlaylist) {
        std::string name;
        for (const char c : match.playlist.name) {
            if (std::isalnum(static_cast<unsigned char>(c))) name += c;
            else if (name.empty() || name.back() != '_') name += '_';
        }
        folder /= widen(name);
    }
    if (config.byMonth) folder /= widen(dateText(match.playedAt(), "%Y-%m"));
    return folder;
}

// ---- The record of matches --------------------------------------------------------------

Store::Store(const fs::path& file)
{
    const auto run = [this](const char* sql) {
        if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) == SQLITE_OK) return;
        const std::string why = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw DiskError(why);
    };
    if (sqlite3_open(narrow(file.native()).c_str(), &db_) != SQLITE_OK) {
        const std::string why = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw DiskError(why);
    }
    sqlite3_busy_timeout(db_, 3000);
    run("CREATE TABLE IF NOT EXISTS matches (guid TEXT PRIMARY KEY, played_at INTEGER NOT NULL, playlist TEXT NOT NULL,"
        " result TEXT NOT NULL, score TEXT NOT NULL, overtime INTEGER NOT NULL,"
        " status TEXT NOT NULL, reason TEXT NOT NULL, path TEXT, processed_at REAL NOT NULL)");
    run("CREATE TABLE IF NOT EXISTS attempts (guid TEXT PRIMARY KEY, count INTEGER NOT NULL)");
    run("CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)");
}

Store::~Store() { sqlite3_close(db_); }

std::string Store::statusOf(const std::string& guid)
{
    std::lock_guard lock(mutex_);
    Statement find(db_, "SELECT status FROM matches WHERE guid = ?");
    return find.bind(guid).next() ? find.text(0) : std::string{};
}

void Store::record(const Match& match, const char* status, const std::string& reason, const fs::path& path)
{
    std::lock_guard lock(mutex_);
    Statement put(db_, "INSERT OR REPLACE INTO matches VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    put.bind(match.guid).bind(match.timestamp).bind(match.playlist.name).bind(std::string{match.outcomeWord()}).bind(match.score())
        .bind(static_cast<long long>(match.overtime)).bind(std::string{status}).bind(reason);
    if (path.empty()) put.bindNothing();
    else put.bind(narrow(path.native()));
    put.bind(static_cast<double>(std::time(nullptr))).next();
    Statement(db_, "DELETE FROM attempts WHERE guid = ?").bind(match.guid).next();
}

int Store::addAttempt(const std::string& guid)
{
    std::lock_guard lock(mutex_);
    Statement(db_, "INSERT INTO attempts VALUES (?, 1) ON CONFLICT(guid) DO UPDATE SET count = count + 1").bind(guid).next();
    Statement find(db_, "SELECT count FROM attempts WHERE guid = ?");
    return find.bind(guid).next() ? static_cast<int>(find.number(0)) : 0;
}

int Store::count(const char* status)
{
    std::lock_guard lock(mutex_);
    Statement find(db_, "SELECT COUNT(*) FROM matches WHERE status = ?");
    return find.bind(std::string{status}).next() ? static_cast<int>(find.number(0)) : 0;
}

std::vector<Record> Store::recent(int limit)
{
    std::lock_guard lock(mutex_);
    Statement find(db_, "SELECT guid, played_at, playlist, result, score, overtime, status, reason, path FROM matches ORDER BY played_at DESC LIMIT ?");
    find.bind(static_cast<long long>(limit));
    std::vector<Record> out;
    while (find.next()) {
        Record row;
        row.guid = find.text(0);
        row.playedAt = find.number(1);
        row.playlist = find.text(2);
        row.result = find.text(3);
        row.score = find.text(4);
        row.overtime = find.number(5) != 0;
        row.status = find.text(6);
        row.reason = find.text(7);
        row.path = widen(find.text(8));
        out.push_back(std::move(row));
    }
    return out;
}

std::string Store::get(const char* key)
{
    std::lock_guard lock(mutex_);
    Statement find(db_, "SELECT value FROM meta WHERE key = ?");
    return find.bind(std::string{key}).next() ? find.text(0) : std::string{};
}

void Store::put(const char* key, const std::string& value)
{
    std::lock_guard lock(mutex_);
    Statement(db_, "INSERT OR REPLACE INTO meta VALUES (?, ?)").bind(std::string{key}).bind(value).next();
}

// ---- The worker -------------------------------------------------------------------------

struct Saver::Impl {
    fs::path data;
    Hooks hooks;
    Endpoints endpoints;
    Store store;
    EpicAuth auth;
    History history;

    mutable std::mutex mutex;
    std::condition_variable wake;
    SaverStatus status;
    SaverConfig config;
    std::string configProblem, code;
    bool leave = false, asked = false, quit = false, afterGame = false;
    std::set<std::string> wanted;   // Skipped matches to save after all.
    std::vector<std::string> ended; // Matches played since the last check.
    long long due = 0;              // 0 is nothing planned.
    int lateTries = 0;
    std::atomic_bool idle{true};
    std::thread worker;

    Impl(fs::path folder, const fs::path& replays, Hooks given, Endpoints where)
        : data(std::move(folder)), hooks(std::move(given)), endpoints(std::move(where)), store(data / "state.db"),
          auth(data / "session.bin", endpoints, hooks.now, [this](const std::string& line) { log(line); }),
          history(data / "game-version.json", endpoints, [this](const std::string& line) { log(line); })
    {
        config.folder = replays;
        std::error_code error;
        if (const auto file = data / "config.json"; fs::exists(file, error)) {
            if (const auto json = readJson(readFile(file)); json && json->object()) config = readConfig(*json, replays);
            else {
                fs::rename(file, data / "config.broken.json", error); // Whatever was typed there isn't lost.
                configProblem = "The settings file couldn't be read, so Replays went back to its usual settings.";
            }
        }
        std::istringstream kept(store.get("ended"));
        for (std::string guid; std::getline(kept, guid);)
            if (!guid.empty()) ended.push_back(guid);
        status.signedIn = auth.signedIn();
        status.name = auth.name();
        refresh();
        due = hooks.now(); // Ascend has just opened.
    }

    void log(const std::string& line)
    {
        const auto file = data / "ascend-replays.log";
        std::error_code error;
        const auto size = fs::file_size(file, error);
        if (!error && size > 512 * 1024) fs::rename(file, data / "ascend-replays.old.log", error);
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        std::ofstream(file, std::ios::app) << dateText(local, "%Y-%m-%d %H:%M:%S") << "  " << line << '\n';
    }

    template <class Change> void set(Change change)
    {
        std::lock_guard lock(mutex);
        change(status);
    }

    // What the window shows of the record.
    void refresh()
    {
        auto recent = store.recent(historyLimit);
        const int count = store.count(saved);
        const auto last = store.get("last_check");
        std::lock_guard lock(mutex);
        status.recent = std::move(recent);
        status.saved = count;
        status.lastCheck = static_cast<long long>(std::strtod(last.c_str(), nullptr));
        status.unsaved = static_cast<int>(ended.size());
    }

    // Call with the lock held.
    void keepEnded()
    {
        std::string text;
        for (const auto& guid : ended) text += guid + '\n';
        store.put("ended", text);
        status.unsaved = static_cast<int>(ended.size());
    }

    // Call with the lock held.
    void saveConfig()
    {
        configProblem = replaceFile(data / "config.json", configText(config)) ? "" : "Your settings couldn't be saved.";
    }

    void step()
    {
        std::string newCode;
        bool leaving;
        {
            std::lock_guard lock(mutex);
            newCode = std::exchange(code, {});
            leaving = std::exchange(leave, false);
        }
        if (leaving) signOut();
        if (!newCode.empty()) signIn(newCode);

        const bool running = hooks.gameRunning();
        bool due_ = false;
        {
            std::lock_guard lock(mutex);
            if (status.gameRunning && !running) {
                due = hooks.now(); // Right away. A match the history doesn't have yet is asked for again.
                afterGame = true;
                lateTries = 0;
            }
            status.gameRunning = running;
            if (!running && auth.signedIn()) {
                const bool wantedNow = std::exchange(asked, false);
                due_ = wantedNow || (config.saving && due && hooks.now() >= due);
            }
        }
        if (due_) check();
    }

    void signOut()
    {
        set([](SaverStatus& s) { s.busy = "Signing out"; });
        auth.signOut();
        std::lock_guard lock(mutex);
        status.signedIn = false;
        status.name = status.busy = status.error = status.note = {};
        status.retryAt = due = 0;
        ended.clear();
        keepEnded();
    }

    void signIn(const std::string& newCode)
    {
        set([](SaverStatus& s) { s.busy = "Logging in"; s.error.clear(); });
        std::string error;
        try {
            auth.signIn(newCode);
        } catch (const AuthError& problem) {
            error = problem.what();
        } catch (const NetworkError& problem) {
            log(std::string{"Signing in: "} + problem.what());
            error = "Couldn't reach Epic Games. Check your internet connection.";
        } catch (const std::exception& problem) {
            log(std::string{"Signing in: "} + problem.what());
            error = std::string{"Couldn't log in: "} + problem.what() + ".";
        }
        std::lock_guard lock(mutex);
        if (error.empty()) {
            due = hooks.now();
            config.saving = true;
            config.later = false;
            saveConfig();
        }
        status.busy.clear();
        status.error = error;
        status.signedIn = auth.signedIn();
        status.name = auth.name();
    }

    // The players the plugin's Public Replays asked about, kept beside the calendar.
    void lookUpRanks(const Session& session)
    {
        if (hooks.matchLog.empty()) return;
        const auto folder = hooks.matchLog.parent_path();
        const auto wantedFile = folder / ranks::wantedName;
        auto wanted = ranks::readWanted(wantedFile);
        if (wanted.empty()) return;
        constexpr std::size_t most = 500; // The rest wait for the next check.
        std::map<std::string, std::string> asked; // The service's id to ballchasing's.
        for (const auto& account : wanted)
            if (asked.size() < most) asked.emplace(ranks::serviceId(account), account);
        std::vector<std::string> ids;
        for (const auto& [id, account] : asked) ids.push_back(id);
        set([](SaverStatus& s) { s.busy = "Looking up ranks"; });
        // Ranks are an extra: a failure here never stops the replays being saved.
        try {
            const auto found = history.skills(session, ids);
            const auto file = folder / ranks::foundName;
            auto players = ranks::readPlayers(file);
            const auto today = ranks::today();
            std::erase_if(players, [today](const auto& entry) { return today - entry.second.day > ranks::recentDays; });
            for (const auto& [id, account] : asked) {
                const auto skills = found.find(id);
                players[account] = {today, skills == found.end() ? std::map<int, int>{} : skills->second};
                wanted.erase(account);
            }
            ranks::writePlayers(file, players);
            std::string rest;
            for (const auto& account : wanted) rest += account + '\n';
            replaceFile(wantedFile, rest);
        } catch (const std::exception& problem) {
            log(std::string{"Couldn't look up ranks: "} + problem.what());
        }
        set([](SaverStatus& s) { s.busy = "Checking your matches"; });
    }

    void check()
    {
        SaverConfig now;
        bool after;
        std::set<std::string> forced;
        {
            std::lock_guard lock(mutex);
            status.busy = "Checking your matches";
            status.error.clear();
            status.note.clear();
            status.retryAt = 0;
            now = config;
            after = std::exchange(afterGame, false);
            forced = wanted;
        }
        long long wait = 0;
        int count = 0;
        std::string error, note;
        try {
            note = process(now, forced, count, wait);
        } catch (const SignInRequired& problem) {
            error = problem.what();
        } catch (const AuthError& problem) {
            error = problem.what();
            wait = later;
        } catch (const RefusedError& problem) {
            log(std::string{"Rocket League refused: "} + problem.what());
            auth.dropSession();
            error = "Rocket League's servers refused the check. This can happen for a while after a game update.";
            wait = later;
        } catch (const NetworkError& problem) {
            log(std::string{"Offline: "} + problem.what());
            error = "Couldn't connect. Ascend tries again in 2 minutes.";
            wait = soon;
        } catch (const DiskError& problem) {
            log(std::string{"Couldn't save: "} + problem.what());
            error = std::string{"Couldn't save to the replay folder: "} + problem.what() + ".";
            wait = later;
        } catch (const std::exception& problem) {
            log(std::string{"Unexpected: "} + problem.what());
            error = "Something went wrong. Details are in the log file.";
            wait = later;
        }
        refresh();
        {
            std::lock_guard lock(mutex);
            due = wait ? hooks.now() + wait : 0;
            if (after && !error.empty()) afterGame = true; // The card waits for the check that works.
            status.busy.clear();
            status.error = error;
            status.note = note;
            status.signedIn = auth.signedIn();
            status.name = auth.name();
            status.retryAt = error.empty() ? 0 : due;
            if (count) ++status.revision;
        }
        if (after && count && error.empty() && hooks.savedAfterGame) hooks.savedAfterGame(count);
    }

    std::string process(const SaverConfig& now, const std::set<std::string>& forced, int& count, long long& wait)
    {
        const auto session = auth.session();
        if (hooks.gameRunning()) { // It may have started while signing in.
            std::lock_guard lock(mutex);
            status.gameRunning = true;
            asked |= !forced.empty();
            return {};
        }
        lookUpRanks(session);
        auto matches = history.matches(session);
        std::ranges::stable_sort(matches, {}, &Match::timestamp);
        const bool before = !store.get("last_check").empty();
        std::vector<Match> fresh;
        for (const auto& match : matches)
            if (store.statusOf(match.guid).empty()) fresh.push_back(match);
        const bool missed = static_cast<int>(fresh.size()) >= historyLimit && before;
        store.put("last_check", std::to_string(hooks.now()));
        // Every match, also those whose replay isn't kept.
        try {
            addToCalendar(hooks.matchLog, fresh);
        } catch (const std::exception& problem) {
            log(std::string{"Couldn't update the calendar: "} + problem.what());
        }

        std::string note;
        bool tryAgain = false;
        for (const auto& match : matches) {
            {
                std::lock_guard lock(mutex);
                if (quit) break;
            }
            const auto status_ = store.statusOf(match.guid);
            const bool force = forced.contains(match.guid) && status_ != saved;
            if (!status_.empty() && !force) continue;
            if (const auto reason = force ? std::nullopt : skipReason(match, now.filters)) {
                store.record(match, skipped, *reason);
                continue;
            }
            set([&](SaverStatus& s) { s.busy = "Saving " + partText("mode", match) + ", " + match.score(); });
            try {
                const auto path = saveReplay(match, now);
                store.record(match, saved, force ? "You asked for it" : "Matched your settings", path);
                ++count;
            } catch (const DownloadError& problem) {
                if (force) {
                    note = std::string{"That replay couldn't be downloaded. "} + problem.what() + ".";
                    continue;
                }
                const int attempts = store.addAttempt(match.guid);
                log("Download " + std::to_string(attempts) + " of " + match.guid + " failed: " + problem.what());
                if (attempts >= maxAttempts) store.record(match, failed, problem.what());
                else tryAgain = true;
            }
        }
        log("Checked " + std::to_string(matches.size()) + " matches: " + std::to_string(fresh.size()) + " new, " + std::to_string(count) + " saved");

        const auto listed = [&matches](const std::string& guid) { return std::ranges::find(matches, guid, &Match::guid) != matches.end(); };
        bool late;
        {
            std::lock_guard lock(mutex);
            for (const auto& guid : forced) {
                if (!listed(guid)) note = "That match is no longer one of your last 20, so its replay is gone.";
                wanted.erase(guid);
            }
            std::erase_if(ended, listed);
            late = !ended.empty() && ++lateTries <= lateMatchTries;
            if (!late) ended.clear();
            keepEnded();
        }
        if (late) wait = 60;
        else if (tryAgain) wait = soon;
        if (missed && note.empty()) note = "All 20 matches Rocket League lists were new, so older ones may have been missed.";
        return note;
    }

    void run()
    {
        for (;;) {
            idle = false;
            try {
                step();
            } catch (const std::exception& problem) {
                log(std::string{"Unexpected: "} + problem.what());
                std::lock_guard lock(mutex);
                due = hooks.now() + later;
                status.busy.clear();
                status.error = "Something went wrong. Details are in the log file.";
            }
            idle = true;
            std::unique_lock lock(mutex);
            wake.wait_for(lock, std::chrono::seconds(2), [this] {
                return quit || leave || !code.empty() || (asked && !status.gameRunning && status.signedIn);
            });
            if (quit) return;
        }
    }

    void nudge(const std::function<void()>& change)
    {
        {
            std::lock_guard lock(mutex);
            change();
        }
        wake.notify_all();
    }
};

Saver::Saver(fs::path data, fs::path defaultFolder, Hooks hooks, Endpoints endpoints)
{
    std::error_code error;
    fs::create_directories(data, error);
    if (!hooks.now) hooks.now = [] { return static_cast<long long>(std::time(nullptr)); };
    if (!hooks.gameRunning) hooks.gameRunning = [] { return false; };
    impl_ = std::make_unique<Impl>(std::move(data), defaultFolder, std::move(hooks), std::move(endpoints));
}

Saver::~Saver()
{
    impl_->nudge([this] { impl_->quit = true; });
    if (impl_->worker.joinable()) impl_->worker.join();
}

void Saver::start() { impl_->worker = std::thread([this] { impl_->run(); }); }
void Saver::step() { impl_->step(); }

bool Saver::stop()
{
    impl_->nudge([this] { impl_->quit = true; });
    for (int i = 0; i < 100 && !impl_->idle; ++i) Sleep(100);
    return impl_->idle;
}

SaverStatus Saver::status() const { std::lock_guard lock(impl_->mutex); return impl_->status; }
SaverConfig Saver::config() const { std::lock_guard lock(impl_->mutex); return impl_->config; }
std::string Saver::configProblem() const { std::lock_guard lock(impl_->mutex); return impl_->configProblem; }

void Saver::setConfig(const SaverConfig& config)
{
    impl_->nudge([&] {
        if (config == impl_->config) return;
        if (config.saving && !impl_->config.saving) impl_->due = impl_->hooks.now();
        impl_->config = config;
        impl_->saveConfig();
    });
}

void Saver::signIn(const std::string& code)
{
    impl_->nudge([&] {
        impl_->code = code;
        impl_->status.busy = "Logging in";
        impl_->status.error.clear();
    });
}

void Saver::signOut() { impl_->nudge([this] { impl_->leave = true; }); }

void Saver::checkNow()
{
    impl_->nudge([this] {
        if (impl_->status.gameRunning) return; // The game closing checks by itself.
        impl_->asked = true;
        impl_->lateTries = 0;
    });
}

void Saver::saveAnyway(const std::string& guid)
{
    impl_->nudge([&] {
        impl_->wanted.insert(guid);
        impl_->asked = true;
    });
}

bool Saver::waitingToSave(const std::string& guid) const { std::lock_guard lock(impl_->mutex); return impl_->wanted.contains(guid); }

void Saver::matchEnded(const std::string& guid)
{
    std::lock_guard lock(impl_->mutex);
    if (guid.empty() || !impl_->status.signedIn || !impl_->config.saving || std::ranges::find(impl_->ended, guid) != impl_->ended.end()) return;
    impl_->ended.push_back(guid);
    try {
        impl_->keepEnded();
    } catch (const std::exception& problem) {
        impl_->log(std::string{"Couldn't keep the match count: "} + problem.what());
    }
}

void Saver::showStatus(SaverStatus status) { std::lock_guard lock(impl_->mutex); impl_->status = std::move(status); }

} // namespace ascend::hub
