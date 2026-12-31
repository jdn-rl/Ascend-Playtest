#pragma once
// Community maps from ModifyApp: searching its public API, downloading up to three maps at once, and the maps on this PC.
// The menu reads snapshots and asks for work. Everything slow happens on this service's own threads.
// ModifyApp allows apps that use its API within its limits, so requests follow what the player does and are never bulk.

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ascend::workshop {

inline constexpr std::uint64_t largestDownload = 2ull << 30, largestMap = 6ull << 30;
inline constexpr int pageSize = 24;
inline constexpr std::array sortNames{"Popular", "Most Downloaded", "Top Rated", "Newest"};
inline constexpr std::array sortKeys{"popular", "downloads", "rating", "newest"};
inline constexpr int sortCount = 4;

struct Map {
    std::string id;     // ModifyApp's public id, or local-<hash> for a map found in the game's own folders.
    std::string name, author, picture;
    std::string file;   // The path of its newest zip on ModifyApp, once its page has been read.
    std::uint64_t bytes = 0;
    int downloads = 0;
    bool detailed = false;      // Its page has been read.
    bool installed = false;
    bool removable = false;     // Ascend downloaded it, so Ascend may delete it.
    std::string summary;
    std::filesystem::path package; // What the game loads.
};

bool validId(std::string_view id);      // Either kind.
bool downloadableId(std::string_view id);
std::string localId(const std::filesystem::path& package);
std::string sizeText(std::uint64_t bytes);
std::string countText(int count);       // 940, 6.7K, 100K

// A map to play for a pick: empty is any on this PC, randomFavorite a starred one, otherwise that map. Empty when there is none.
inline constexpr std::string_view randomFavorite = "*";
struct Snapshot;
std::string choose(std::string_view pick, const std::vector<std::string>& favorites, const Snapshot& maps);

// ---- What the server and the zips say, kept apart so they can be tested. ----
struct Page { std::vector<Map> maps; int total = 0; bool ok = false; };
Page readPage(std::string_view json);
bool readDetails(std::string_view json, Map& map); // False when the answer isn't this map's page.
std::string searchPath(std::string_view query, int sort, int page);
bool allowedHost(std::string_view host);
// The file the game should load: a .udk, or the biggest .upk.
std::filesystem::path findPackage(const std::filesystem::path& folder);
bool looksLikeMap(const std::filesystem::path& package);
std::string safeFileName(std::string_view nameInZip); // Empty when the file isn't one a map needs.
// Empty when it worked, otherwise what to tell the player.
std::string unpack(const std::filesystem::path& zip, const std::filesystem::path& folder, const std::atomic<bool>& cancel);

struct Picture { int width = 0, height = 0; std::vector<unsigned char> rgba; };

struct Answer {
    int status = 0;             // 0: no answer.
    int retryAfter = 0;
    bool cancelled = false;
    std::string body;
    std::wstring etag;
};
struct Resume {
    std::uint64_t offset = 0, total = 0;
    std::wstring etag;
};
// A null data pointer means the server ignored Range and restarted the file.
using Sink = std::function<bool(const char*, std::size_t, std::uint64_t)>;
using Fetch = std::function<Answer(const std::string&, const Sink&, const std::atomic<bool>&, const Resume&)>;
Fetch httpsFetch();

enum class Browse { idle, loading, ready, offline, busy };
enum class Transfer { none, waiting, downloading, installing, failed };

struct Progress {
    Transfer transfer = Transfer::none;
    std::string problem;
    std::uint64_t done = 0, size = 0;
    bool active() const { return transfer != Transfer::none && transfer != Transfer::failed; }
};

struct Snapshot {
    std::vector<Map> results;
    int total = 0;
    Browse browse = Browse::idle;
    std::vector<Map> installed; // By name.
    std::vector<Map> named;     // Asked for by id without being in the results, like a map in a shared warmup.
    std::map<std::string, Progress> transfers;
    const Progress& progress(const std::string& id) const {
        static const Progress idle;
        const auto found = transfers.find(id);
        return found == transfers.end() ? idle : found->second;
    }

    const Map* find(std::string_view id) const;      // Installed first.
    const Map* onDisk(std::string_view id) const;
    bool more() const { return static_cast<int>(results.size()) < total; }
};

class Service {
public:
    // folder: Ascend's own maps. others: folders the game or other loaders keep maps in, which are only read.
    Service(std::filesystem::path folder, std::vector<std::filesystem::path> others, Fetch fetch = httpsFetch());
    ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    std::shared_ptr<const Snapshot> snapshot() const;
    void search(const std::string& query, int sort); // Does nothing when it is already the one shown.
    void retrySearch();
    void more();
    void details(const std::string& id);
    void download(const std::string& id);
    void cancel(const std::string& id);
    void dismissProblem(const std::string& id);
    void rescan();
    bool remove(const std::string& id, const std::filesystem::path& playing = {});
    // Null until it has been fetched and decoded.
    std::shared_ptr<const Picture> picture(const Map& map);
    void forgetPictures();

private:
    struct Job { enum class Kind { page, details } kind{}; std::string id; int page = 1; unsigned generation = 0; };
    void browseLoop();
    void transferLoop();
    void pictureLoop();
    void runTransfer(const std::string& id, const std::atomic<bool>& cancel);
    bool waitTurn(std::unique_lock<std::mutex>& lock, const std::atomic<bool>& cancel);
    void scan();
    void publish(); // With mutex_ held.
    std::optional<Picture> loadPicture(const std::string& key, const std::string& source);

    const std::filesystem::path folder_;
    const std::vector<std::filesystem::path> others_;
    const Fetch fetch_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    Snapshot state_;
    std::shared_ptr<const Snapshot> shown_;
    std::deque<Job> jobs_;
    std::set<std::string> detailsAsked_;
    std::string query_;
    int sort_ = 0, page_ = 0;
    bool searched_ = false;
    unsigned generation_ = 0;
    std::deque<std::string> wanted_;
    std::map<std::string, std::atomic<bool>> cancellations_;
    bool cleaned_ = false;
    std::mutex scanMutex_;
    std::deque<std::pair<std::string, std::string>> pictureJobs_;
    std::map<std::string, std::shared_ptr<const Picture>> pictures_;
    std::set<std::string> picturesAsked_;
    std::deque<std::chrono::steady_clock::time_point> recent_; // API requests in the last minute.
    std::chrono::steady_clock::time_point quietUntil_{};       // The server asked to wait.
    std::atomic<bool> stopping_{false};
    std::thread browse_, picture_;
    std::array<std::thread, 3> workers_;
};

} // namespace ascend::workshop
