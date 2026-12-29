#pragma once
// Saves the replays of online matches: Epic's sign-in, Rocket League's match history, the downloads and the record of
// what was handled, with one worker thread that decides when to check.
//
// Opening a Rocket League session signs the same account out of a running game, so no check ever starts while the
// game is open. That also means there is nothing new to find between checks, so there is no timer: it checks when the
// game closes, when Ascend starts, when asked, and again after a failure.

#include "Matches.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

namespace ascend::hub {

// Where everything lives, so tests can point it at a stand-in.
struct Endpoints {
    std::string epic = "https://account-public-service-prod03.ol.epicgames.com/account/api/oauth";
    std::string online = "https://api.epicgames.dev/epic/oauth/v2/token";
    std::string game = "https://api.rlpp.psynet.gg/rpc";
    std::string versions = "https://raw.githubusercontent.com/dank/rlapi/master/psynet.go";
};
std::string loginPage(); // Epic's own page. It signs in, then shows the one-time code.

struct SaverConfig {
    bool saving = true; // Off keeps the sign-in but checks nothing by itself.
    bool later = false; // Not now was picked, so the introduction stays away.
    std::filesystem::path folder;
    std::string name = defaultName;
    bool byPlaylist = true, byMonth = true;
    Filters filters;
    bool operator==(const SaverConfig&) const = default;
};
SaverConfig readConfig(const Json& json, const std::filesystem::path& defaultFolder); // Anything missing or unusable keeps its default.
std::string configText(const SaverConfig& config);
std::filesystem::path folderFor(const Match& match, const SaverConfig& config);

struct Record {
    std::string guid, playlist, result, score, status, reason; // The status is "saved", "skipped" or "failed".
    long long playedAt = 0;
    bool overtime = false;
    std::filesystem::path path;
};

// What was done with every match, so none is downloaded or judged twice. The same file the earlier app kept.
class Store {
public:
    explicit Store(const std::filesystem::path& file);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    std::string statusOf(const std::string& guid); // Empty when the match is new.
    void record(const Match& match, const char* status, const std::string& reason, const std::filesystem::path& path = {});
    int addAttempt(const std::string& guid); // Counts a failed download.
    int count(const char* status);
    std::vector<Record> recent(int limit);
    std::string get(const char* key);
    void put(const char* key, const std::string& value);

private:
    std::mutex mutex_;
    sqlite3* db_ = nullptr;
};

struct SaverStatus {
    bool signedIn = false, gameRunning = false;
    std::string name;           // The Epic display name.
    std::string busy;           // What is happening right now.
    std::string error, note;
    long long lastCheck = 0;    // 0 is never.
    long long retryAt = 0;      // When a failed check is tried again. 0 when none is waiting.
    int unsaved = 0;            // Matches played since the last check.
    std::vector<Record> recent; // Newest first.
    int saved = 0;              // Replays saved so far.
    unsigned revision = 0;      // Changes when a replay was saved, so lists can be read again.
};

class Saver {
public:
    struct Hooks {
        std::function<bool()> gameRunning;
        std::function<void(int)> savedAfterGame; // Replays saved by the check that followed a game.
        std::function<long long()> now;
        std::filesystem::path matchLog;          // Ascend's calendar.
    };
    Saver(std::filesystem::path data, std::filesystem::path defaultFolder, Hooks hooks, Endpoints endpoints = {});
    ~Saver();

    void start();
    void step(); // One round of the worker. Tests call it instead of start.
    bool stop(); // False when it is still in the middle of something after a few seconds.

    SaverStatus status() const;
    SaverConfig config() const;
    void setConfig(const SaverConfig& config);
    std::string configProblem() const;

    void signIn(const std::string& code);
    void signOut();
    void checkNow();
    void saveAnyway(const std::string& guid); // One that was skipped. Waits for the game to close when it has to.
    bool waitingToSave(const std::string& guid) const;
    void matchEnded(const std::string& guid);
    void showStatus(SaverStatus status); // For the screenshot review, which has no network.

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::string signBody(std::string_view body); // The signature Rocket League's service expects.
int buildId(std::string_view version);
struct GameVersion {
    std::string version, features, secret;
    bool operator==(const GameVersion&) const = default;
};
std::optional<GameVersion> parseVersions(const std::string& source);
std::string protect(const std::string& bytes);   // Encrypted for this Windows account.
std::string unprotect(const std::string& bytes); // Throws when it can't be read here.

} // namespace ascend::hub
