#pragma once
// The Replays tab's background work: reading the replay folders, deleting after the undo
// window, and talking to ballchasing.com. Nothing here touches the game.

#include "PlayerRanks.h"
#include "ProPlayers.h"
#include "ReplayLibrary.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace ascend::replays {

struct Library {
    std::vector<Replay> replays; // Newest first.
    std::vector<MatchRecord> matches;
    std::array<std::map<int, Day>, 4> days; // Every match, then Duel, Doubles and Standard.
    std::string me;              // The name that appears in the most replays.
    int cloudOnly = 0;           // Online-only files, listed without being downloaded.
};

// A pro's replay on ballchasing.com.
struct ProReplay {
    std::string id, title, map, blue, orange, playlist, playlistName;
    std::string match;           // The same for every upload of one match.
    std::vector<Player> players; // Accounts are set here for every platform.
    int date = 0, blueGoals = 0, orangeGoals = 0, seconds = 0;
    int rank = 0;                // The lobby's average skill tier, 1 (Bronze I) to 22, or 0 when unknown.
    bool stats = false;          // The search only brings scores. The rest is asked for one replay at a time.
    std::filesystem::path file;  // Set once downloaded.

    int teamSize() const
    {
        const auto blues = std::ranges::count(players, 0, &Player::team), all = std::ssize(players);
        return static_cast<int>(std::max(blues, all - blues));
    }
};

// A title worth showing, such as "RLCS Worlds Final G5", without its time stamp. Empty for the ones uploaders'
// programs make up, like "2026-12-13.21.34 Player Private Win".
std::string eventTitle(const std::string& title);
// What to call a replay without one: "Ranked Doubles", "Tournament", "Private match".
std::string matchKind(const ProReplay& replay);
// The first player on one of these accounts, or with this name when no account is known.
const Player* findPlayer(const ProReplay& replay, const std::vector<std::string>& accounts, const std::string& name);
// A downloaded replay in the same form as a search result.
ProReplay fromFile(const Replay& replay, const std::string& id, const std::filesystem::path& file);

// What the replay's own timeline shows.
struct Details {
    Replay replay;
    std::vector<Save> saves;
};

inline constexpr int topTier = 22; // Supersonic Legend.
// The average of the tiers that are ranks, to the nearest one. 0 when there are none.
int averageTier(const std::vector<int>& tiers);

struct ProState {
    std::vector<ProReplay> replays;
    std::vector<std::string> accounts; // Who the search was for. A typed name is turned into an account when it can be.
    std::string name;                  // The typed name, when it couldn't.
    bool listed = false;               // Nothing was asked for, so only matches with a listed pro are shown.
    std::vector<std::string> next;     // The following page of each account's list.
    std::string error;
    bool more = false; // Busy with another page of the same search.
    bool busy = false;
    bool searched = false;
    std::string downloading; // Replay id.
    bool badKey = false;     // ballchasing.com turned the upload token down.
};

struct ProQuery {
    std::vector<std::string> accounts; // Replays of any of these.
    std::string text;     // A player's name.
    int from = 0, to = 0; // yyyymmdd, both inclusive. 0 is open.
    int kind = 0;         // As proKind, 0 for every match.
    int rank = 0;         // A skill tier, 0 for every rank.
};

// What sort of match it was: 1 RLCS, 2 ranked, 3 casual, 4 tournament, 5 private, 0 anything else.
int proKind(const ProReplay& replay);

// Reads ballchasing's replay list. False when the body isn't readable JSON.
// `next` becomes the path of the following page, or empty.
bool parseProList(std::string_view body, std::vector<ProReplay>& out, std::string& next);

class Service {
public:
    // `recycle` moves one file to the Recycle Bin and says whether it went. Tests bring their own.
    using Recycle = std::function<bool(const std::filesystem::path&)>;
    // `game` is the TAGame folder holding Demos and DemosEpic; `data` is Ascend's data folder.
    Service(std::filesystem::path game, std::filesystem::path data,
            std::chrono::milliseconds undoWindow = std::chrono::seconds(5), Recycle recycle = {});
    ~Service();

    void rescan();
    bool scanning() const;
    std::shared_ptr<const Library> library() const;
    unsigned revision() const; // Changes whenever the list or the marks do.

    Marks marks() const;
    // Shows at once, then goes into the replay file so the game's own list has it too.
    void rename(const std::string& id, std::string name);
    bool renameFailed(const std::string& id) const; // The file couldn't take the name. Tried again at each scan.
    void toggleFavorite(const std::string& id);

    // The replay leaves the list at once; its files go to the Recycle Bin when the undo window ends.
    void remove(const Replay& replay);
    void removeFile(const std::filesystem::path& file); // A downloaded pro replay.
    // Goals and saves of a replay file, or nothing until they have been read.
    std::shared_ptr<const Details> details(const std::filesystem::path& file);
    void undoRemove();
    // How much of the undo window is left, 1 to 0, or nothing when no delete is waiting.
    std::optional<float> undoRemaining() const;
    std::string removedLabel() const;
    std::string removedId() const; // The replay Undo would bring back. Empty for a downloaded file.
    std::string notice() const; // What went wrong with the last delete, for a few seconds.

    std::string apiKey() const;
    void setApiKey(std::string key);
    void connect(std::string key); // Asks ballchasing.com about the key and keeps it only if it is good.
    void searchPro(ProQuery query);
    void morePro();
    void downloadPro(const std::string& id);
    void loadStats(const std::string& id); // Goals, saves and the rest for one search result.
    std::shared_ptr<const std::vector<ProReplay>> downloads(); // Every pro replay on this PC, newest first.
    ProState pro() const;
    bool badKey() const;
    // Pro replays the player starred. Kept with all they need to be listed without a search.
    void toggleProFavorite(const ProReplay& replay);
    // The emblem for a public replay: SSL with a pro in it; for a recent one, the lobby's current ranks as far as
    // Ascend.exe has looked them up, asking for the rest; otherwise what ballchasing gave.
    int lobbyRank(const ProReplay& replay);
    std::shared_ptr<const std::vector<ProReplay>> proFavorites() const;
    void showPro(ProState state); // For the screenshot review, which has no network.

    // Where downloads go: the Demos folder the game used last, so it can open them.
    std::filesystem::path downloadFolder() const;

private:
    struct Cached {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time{};
        Replay replay;
    };
    struct Pending {
        std::vector<std::filesystem::path> files;
        std::string id, label;
        std::chrono::steady_clock::time_point due;
    };

    void post(std::function<void()> job);
    void run();
    void scan();
    // The headers already read, kept on disk so a restart doesn't open every replay again.
    void readIndex();
    void saveIndex();
    void publish();
    void refreshShared(); // Call with the lock held.
    void saveMarks();
    void writeNames();
    void deletePending(); // Hands the files to the worker. Call with the lock held.
    void emptyTrash(std::unique_lock<std::mutex>& lock);
    void searchAll(ProQuery query);
    // One page of results. False when it failed, which it says in the state.
    bool fetchPage(const std::string& url, bool first);
    void readDownloads();
    // Rebuilds the favorites list, noting which are downloaded. Call with the lock held.
    void keepFavorites(std::vector<ProReplay> favorites, bool save);
    int refused(int status); // Notes a turned down token. Takes the lock.
    void runNetwork(std::function<void()> job);

    const std::filesystem::path game_, data_;
    const std::chrono::milliseconds undoWindow_;
    const Recycle recycle_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    std::map<std::filesystem::path, Cached> cache_; // Scan thread only.
    bool indexRead_ = false;                        // Scan thread only.
    std::shared_ptr<const Library> scanned_ = std::make_shared<Library>();
    std::shared_ptr<const Library> shown_ = std::make_shared<Library>();
    Marks marks_;
    std::set<std::string> removed_; // Ids on their way out, so a running scan can't bring them back.
    std::set<std::string> unwritten_;
    std::deque<Pending> trash_;
    std::string notice_;
    std::chrono::steady_clock::time_point noticeUntil_{};
    std::optional<Pending> pending_;
    ProState pro_;
    std::shared_ptr<const std::vector<ProReplay>> favorites_ = std::make_shared<std::vector<ProReplay>>();
    std::string key_;
    std::filesystem::file_time_type marksTime_{}, keyTime_{}, favoritesTime_{};
    unsigned revision_ = 0;
    int scans_ = 0;
    bool quit_ = false;

    std::map<std::filesystem::path, std::shared_ptr<const Details>> details_;
    std::set<std::filesystem::path> detailsAsked_;
    std::shared_ptr<const std::vector<ProReplay>> downloads_;
    bool downloadsAsked_ = false;
    bool askBusy_ = false; // loadStats is in flight.
    ranks::Players players_;
    std::set<std::string> wanted_; // Already listed for Ascend.exe.
    std::filesystem::file_time_type playersTime_{};
    std::chrono::steady_clock::time_point playersChecked_{};
    bool offline_ = false; // Set by showPro: nothing goes to the network.
    std::set<std::string> statsAsked_;
    std::thread worker_;
    std::thread network_; // One request at a time, so a slow site never holds up scans or deletes.
    std::thread asking_;  // loadStats, which must not hold up a search or a download.
};

} // namespace ascend::replays
