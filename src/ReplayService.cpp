#include "ReplayService.h"
#include "Json.h"
#include "ReplayMatch.h"

#include <Windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include <ShlObj.h>
#include <wrl/client.h>

#include <atomic>
#include <fstream>

#pragma comment(lib, "winhttp.lib")

namespace ascend::replays {
namespace {

namespace fs = std::filesystem;
constexpr const wchar_t* proPrefix = L"AscendPro-";

// ---- The index of read headers -----------------------------------------------------------

constexpr const char* indexName = "Ascend-replay-index.bin";
constexpr std::uint32_t indexMagic = 0x58445241; // "ARDX"
constexpr std::uint32_t indexVersion = 1;        // Raise it when parseHeader reads something new.

template <class T> void put(std::string& out, T value) { out.append(reinterpret_cast<const char*>(&value), sizeof(value)); }
void put(std::string& out, const std::string& text)
{
    put(out, static_cast<std::uint32_t>(text.size()));
    out += text;
}
std::string take(detail::Reader& in)
{
    const auto size = in.value<std::uint32_t>();
    if (!in.ok || size > in.bytes.size() - in.at) {
        in.ok = false;
        return {};
    }
    std::string out{in.bytes.substr(in.at, size)};
    in.at += size;
    return out;
}

void put(std::string& out, const Replay& replay)
{
    for (const auto* text : {&replay.id, &replay.matchGuid, &replay.title, &replay.map, &replay.matchType, &replay.owner}) put(out, *text);
    for (const int number : {replay.date, replay.minute, replay.teamSize, replay.score0, replay.score1, replay.myTeam, replay.frames}) put(out, number);
    put(out, replay.fps);
    put(out, replay.forfeit);
    put(out, static_cast<std::uint32_t>(replay.players.size()));
    for (const auto& player : replay.players) {
        put(out, player.name);
        put(out, player.account);
        for (const int number : {player.team, player.score, player.goals, player.assists, player.saves, player.shots}) put(out, number);
    }
    put(out, static_cast<std::uint32_t>(replay.goals.size()));
    for (const auto& goal : replay.goals) {
        put(out, goal.player);
        put(out, goal.team);
        put(out, goal.frame);
    }
}

Replay takeReplay(detail::Reader& in)
{
    Replay replay;
    for (auto* text : {&replay.id, &replay.matchGuid, &replay.title, &replay.map, &replay.matchType, &replay.owner}) *text = take(in);
    for (int* number : {&replay.date, &replay.minute, &replay.teamSize, &replay.score0, &replay.score1, &replay.myTeam, &replay.frames})
        *number = in.value<int>();
    replay.fps = in.value<float>();
    replay.forfeit = in.value<std::uint8_t>() != 0;
    for (auto count = in.value<std::uint32_t>(); in.ok && count; --count) {
        Player player;
        player.name = take(in);
        player.account = take(in);
        for (int* number : {&player.team, &player.score, &player.goals, &player.assists, &player.saves, &player.shots}) *number = in.value<int>();
        replay.players.push_back(std::move(player));
    }
    for (auto count = in.value<std::uint32_t>(); in.ok && count; --count) {
        Goal goal;
        goal.player = take(in);
        goal.team = in.value<int>();
        goal.frame = in.value<int>();
        replay.goals.push_back(std::move(goal));
    }
    replay.readable = true;
    return replay;
}

constexpr const char* marksName = "Ascend-replays.txt";
constexpr const char* keyName = "Ascend-ballchasing-key.txt";
constexpr const char* favoritesName = "Ascend-pro-favorites.bin";
// The lobby rank of each downloaded replay, which only the search knew. One "id tier" line each.
constexpr const char* ranksName = "Ascend-replay-ranks.txt";
constexpr std::uint32_t favoritesMagic = 0x32465241; // "ARF2"
constexpr std::uint32_t unrankedMagic = 0x56465241;  // "ARFV", saved before the lobby's rank was kept.

void put(std::string& out, const ProReplay& replay)
{
    for (const auto* text : {&replay.id, &replay.title, &replay.map, &replay.blue, &replay.orange, &replay.playlist, &replay.playlistName, &replay.match})
        put(out, *text);
    for (const int number : {replay.date, replay.blueGoals, replay.orangeGoals, replay.seconds, replay.rank}) put(out, number);
    put(out, replay.stats);
    put(out, static_cast<std::uint32_t>(replay.players.size()));
    for (const auto& player : replay.players) {
        put(out, player.name);
        put(out, player.account);
        put(out, player.pro);
        for (const int number : {player.team, player.score, player.goals, player.assists, player.saves, player.shots}) put(out, number);
    }
}

ProReplay takePro(detail::Reader& in, bool ranked)
{
    ProReplay replay;
    for (auto* text : {&replay.id, &replay.title, &replay.map, &replay.blue, &replay.orange, &replay.playlist, &replay.playlistName, &replay.match})
        *text = take(in);
    for (int* number : {&replay.date, &replay.blueGoals, &replay.orangeGoals, &replay.seconds}) *number = in.value<int>();
    if (ranked) replay.rank = std::clamp(in.value<int>(), 0, topTier);
    replay.stats = in.value<std::uint8_t>() != 0;
    for (auto count = in.value<std::uint32_t>(); in.ok && count; --count) {
        Player player;
        player.name = take(in);
        player.account = take(in);
        player.pro = in.value<std::uint8_t>() != 0;
        for (int* number : {&player.team, &player.score, &player.goals, &player.assists, &player.saves, &player.shots}) *number = in.value<int>();
        replay.players.push_back(std::move(player));
    }
    return replay;
}

// The header of one file. Unreadable ones come back empty.
Replay readHeader(const fs::path& path)
{
    Replay parsed;
    std::ifstream file(path, std::ios::binary);
    char start[8]{};
    if (!file.read(start, 8)) return {};
    const auto length = headerBytes({start, 8});
    if (!length) return {};
    std::string header(length, '\0');
    if (!file.read(header.data(), static_cast<std::streamsize>(length)) || !parseHeader(header, parsed)) return {};
    return parsed;
}

// ---- HTTPS -------------------------------------------------------------------------------

struct Response {
    int status = 0;
    std::string body;
};

std::wstring widen(const std::string& text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}

// Only ever asks ballchasing.com, so the key can't be sent anywhere else.
Response get(const std::string& path, const std::string& key)
{
    Response out;
    const auto session = WinHttpOpen(L"Ascend", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!session) return out;
    WinHttpSetTimeouts(session, 8000, 8000, 15000, 30000);
    const auto connection = WinHttpConnect(session, L"ballchasing.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    const auto request = connection ? WinHttpOpenRequest(connection, L"GET", widen(path).c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    const auto header = L"Authorization: " + widen(key);
    if (request && WinHttpSendRequest(request, header.c_str(), static_cast<DWORD>(-1), nullptr, 0, 0, 0)
        && WinHttpReceiveResponse(request, nullptr)) {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        out.status = static_cast<int>(status);
        std::vector<char> chunk(64 * 1024);
        DWORD read = 0;
        while (WinHttpReadData(request, chunk.data(), static_cast<DWORD>(chunk.size()), &read) && read) {
            out.body.append(chunk.data(), read);
            if (out.body.size() > 64u * 1024 * 1024) { out = {}; break; }
        }
    }
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return out;
}

// Quietly: a Windows dialog would open behind the game.
bool toRecycleBin(const fs::path& file)
{
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool done = false;
    {
        Microsoft::WRL::ComPtr<IFileOperation> operation;
        Microsoft::WRL::ComPtr<IShellItem> item;
        done = SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation)))
            && SUCCEEDED(operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI
                                                      | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE))
            && SUCCEEDED(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item)))
            && SUCCEEDED(operation->DeleteItem(item.Get(), nullptr)) && SUCCEEDED(operation->PerformOperations());
    }
    if (SUCCEEDED(com)) CoUninitialize();
    std::error_code error;
    return done && !fs::exists(file, error);
}

bool onlineOnly(const fs::path& file)
{
    const DWORD attributes = GetFileAttributesW(file.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS);
}

// Swaps the file in one step, keeping its dates so the game lists it where it was.
bool writeName(const fs::path& file, const std::string& name)
{
    if (onlineOnly(file)) return false;
    std::string bytes;
    {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream all;
        all << in.rdbuf();
        if (!in) return false;
        bytes = std::move(all).str();
    }
    const auto changed = renamedFile(bytes, name);
    if (!changed) return false;
    if (*changed == bytes) return true;
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    if (error) return false;
    const auto temporary = fs::path{file.native() + L".tmp"};
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(changed->data(), static_cast<std::streamsize>(changed->size()));
        out.close();
        if (!out) {
            fs::remove(temporary, error);
            return false;
        }
    }
    fs::last_write_time(temporary, time, error);
    if (ReplaceFileW(file.c_str(), temporary.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) return true;
    fs::remove(temporary, error);
    return false;
}

std::string failure(int status)
{
    return status == 0 ? "Couldn't reach ballchasing.com."
        : status == 401 ? "ballchasing.com doesn't recognize that upload token."
        : status == 429 ? "ballchasing.com's request limit was reached. Try again later."
        : "ballchasing.com answered with error " + std::to_string(status) + ".";
}

std::string escape(const std::string& text)
{
    std::string out;
    for (const unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') out += static_cast<char>(c);
        else {
            char code[4];
            std::snprintf(code, sizeof(code), "%%%02X", c);
            out += code;
        }
    }
    return out;
}

bool safeId(const std::string& id)
{
    return !id.empty() && id.size() < 64 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos;
}

// A player as the list or the single replay gives one. The list has only the score.
Player toPlayer(const Json& row, int team)
{
    Player out;
    out.name = row["name"].text();
    out.team = team;
    const auto* pro = std::get_if<bool>(&row["pro"].value);
    out.pro = pro && *pro;
    out.score = row["score"].number();
    if (const auto id = row["id"]["id"].text(); !id.empty()) out.account = row["id"]["platform"].text() + ":" + id;
    const auto& core = row["stats"]["core"];
    if (core["score"].number()) out.score = core["score"].number();
    out.goals = core["goals"].number();
    out.assists = core["assists"].number();
    out.saves = core["saves"].number();
    out.shots = core["shots"].number();
    return out;
}

ProReplay toPro(const Json& row)
{
    ProReplay out;
    out.id = row["id"].text();
    out.match = row["rocket_league_id"].text();
    out.title = row["replay_title"].text();
    out.map = row["map_code"].text();
    out.playlist = row["playlist_id"].text();
    out.playlistName = row["playlist_name"].text();
    out.seconds = row["duration"].number();
    int year = 0, month = 0, day = 0;
    if (std::sscanf(row["date"].text().c_str(), "%d-%d-%d", &year, &month, &day) == 3) out.date = year * 10000 + month * 100 + day;
    std::vector<int> tiers;
    const auto side = [&](const char* colour, int team, std::string& name, int& goals) {
        name = row[colour]["name"].text();
        goals = row[colour]["goals"].number();
        for (const auto& player : row[colour]["players"].items()) {
            out.players.push_back(toPlayer(player, team));
            tiers.push_back(player["rank"]["tier"].number());
        }
    };
    side("blue", 0, out.blue, out.blueGoals);
    side("orange", 1, out.orange, out.orangeGoals);
    out.rank = averageTier(tiers);
    // Without the players' own ranks, halfway between the lowest and highest.
    if (!out.rank) out.rank = averageTier({row["min_rank"]["tier"].number(), row["max_rank"]["tier"].number()});
    return out;
}

// ballchasing.com's name for a skill tier.
std::string rankSlug(int tier)
{
    constexpr std::array names{"bronze", "silver", "gold", "platinum", "diamond", "champion", "grand-champion"};
    if (tier >= topTier) return "supersonic-legend";
    return std::string{names[static_cast<std::size_t>((tier - 1) / 3)]} + "-" + std::to_string((tier - 1) % 3 + 1);
}

// Several people upload the same match. One stays: the one whose title says what the match was.
void oneOfEach(std::vector<ProReplay>& replays)
{
    std::map<std::string, std::size_t> seen;
    std::vector<ProReplay> out;
    for (auto& replay : replays) {
        const auto [found, added] = seen.try_emplace(replay.match.empty() ? replay.id : replay.match, out.size());
        if (added) out.push_back(std::move(replay));
        else if (auto& kept = out[found->second]; kept.file.empty() && (!replay.file.empty()
                 || (eventTitle(kept.title).empty() && !eventTitle(replay.title).empty()))) kept = std::move(replay);
    }
    std::ranges::stable_sort(out, std::greater{}, &ProReplay::date);
    replays = std::move(out);
}

// Writes a downloaded replay in one step. Says what went wrong, or nothing.
std::string saveReplay(const fs::path& file, const Response& response)
{
    if (response.status != 200) return failure(response.status);
    Replay check;
    const auto length = headerBytes(response.body);
    if (!length || response.body.size() < 8 + length || !parseHeader(std::string_view{response.body}.substr(8, length), check))
        return "That download wasn't a replay file.";
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    const auto part = fs::path{file.native() + L".part"};
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(response.body.data(), static_cast<std::streamsize>(response.body.size()));
        if (!out) return "Couldn't save the replay.";
    }
    fs::rename(part, file, error);
    return error ? "Couldn't save the replay." : "";
}

} // namespace

int averageTier(const std::vector<int>& tiers)
{
    int sum = 0, count = 0;
    for (const int tier : tiers)
        if (tier > 0 && tier <= topTier) sum += tier, ++count;
    return count ? (sum + count / 2) / count : 0;
}

std::string eventTitle(const std::string& title)
{
    std::istringstream words{title};
    std::string word, out;
    bool named = false, against = false, numbered = false;
    while (words >> word) {
        if (word.size() >= 10 && word[4] == '-' && word[7] == '-' && word.find_first_not_of("0123456789-.:_") == std::string::npos) continue;
        out += (out.empty() ? "" : " ") + word;
        const auto plain = lower(word);
        for (const auto* part : {"rlcs", "worlds", "major", "champion", "kickoff", "kick-off", "cc-", "qualifier", "final", "playoff",
                                 "regional", "swiss", "showmatch", "invitational", "esports", "ewc"})
            named |= plain.find(part) != std::string::npos;
        named |= plain == "open" || plain == "lan" || plain == "cup" || plain == "league";
        against |= plain == "vs" || plain == "vs.";
        numbered |= plain.size() == 2 && plain[0] == 'g' && plain[1] >= '1' && plain[1] <= '9';
    }
    return named || (against && numbered) ? out : std::string{};
}

std::string matchKind(const ProReplay& replay)
{
    const auto& id = replay.playlist;
    if (id == "private") return "Private match";
    if (id == "tournament") return "Tournament";
    const bool ranked = id.starts_with("ranked"), casual = id.starts_with("unranked");
    if (!ranked && !casual) return replay.playlistName.empty() || replay.playlistName == "Local Lobby" ? "Match" : modeNames(replay.playlistName);
    const std::string size = id.ends_with("duels") ? "Duel" : id.ends_with("doubles") ? "Doubles" : id.ends_with("standard") ? "Standard"
        : replay.playlistName.substr(std::min(replay.playlistName.size(), replay.playlistName.find(' ') + 1));
    return modeNames((ranked ? "Ranked " : "Casual ") + size);
}

int proKind(const ProReplay& replay)
{
    const auto event = lower(eventTitle(replay.title));
    for (const auto* name : {"rlcs", "worlds", "major"})
        if (event.find(name) != std::string::npos) return 1;
    const auto& id = replay.playlist;
    return id.starts_with("ranked") ? 2 : id.starts_with("unranked") ? 3 : id == "tournament" ? 4 : id == "private" ? 5 : 0;
}

const Player* findPlayer(const ProReplay& replay, const std::vector<std::string>& accounts, const std::string& name)
{
    for (const auto& account : accounts)
        for (const auto& player : replay.players)
            if (player.account == account) return &player;
    if (accounts.empty() && !name.empty())
        for (const auto& player : replay.players)
            if (plainName(player.name) == plainName(name)) return &player;
    return nullptr;
}

ProReplay fromFile(const Replay& replay, const std::string& id, const fs::path& file)
{
    ProReplay out;
    out.id = id;
    out.match = replay.id;
    out.title = replay.title;
    out.map = replay.map;
    out.playlist = lower(replay.matchType) == "private" ? "private" : lower(replay.matchType) == "tournament" ? "tournament" : "";
    out.playlistName = replay.teamSize ? "Online " + modeWord(replay.teamSize) : "";
    out.players = replay.players;
    out.date = replay.date;
    out.blueGoals = replay.score0;
    out.orangeGoals = replay.score1;
    out.seconds = replay.seconds();
    out.stats = true;
    out.file = file;
    return out;
}

bool parseProList(std::string_view body, std::vector<ProReplay>& out, std::string& next)
{
    JsonReader reader{body};
    const auto json = reader.value();
    for (const auto& row : json["list"].items()) {
        auto replay = toPro(row);
        if (safeId(replay.id)) out.push_back(std::move(replay)); // The id becomes part of a file name.
    }
    // The next page comes back as a full address; only its path and query are used.
    const auto full = json["next"].text();
    const auto at = full.find("/api/replays");
    next = at == std::string::npos ? std::string{} : full.substr(at);
    return reader.ok;
}

Service::Service(fs::path game, fs::path data, std::chrono::milliseconds undoWindow, Recycle recycle)
    : game_(std::move(game)), data_(std::move(data)), undoWindow_(undoWindow), recycle_(recycle ? std::move(recycle) : toRecycleBin)
{
    {
        std::lock_guard lock(mutex_);
        refreshShared();
    }
    worker_ = std::thread([this] { run(); });
}

Service::~Service()
{
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
        deletePending(); // It was asked for.
    }
    wake_.notify_all();
    worker_.join();
    if (network_.joinable()) network_.join();
    if (asking_.joinable()) asking_.join();
}

void Service::post(std::function<void()> job)
{
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
    }
    wake_.notify_all();
}

void Service::run()
{
    std::unique_lock lock(mutex_);
    for (;;) {
        if (pending_ && std::chrono::steady_clock::now() >= pending_->due) deletePending();
        if (!trash_.empty()) {
            emptyTrash(lock);
            continue;
        }
        if (quit_) return;
        if (jobs_.empty()) {
            if (pending_) wake_.wait_until(lock, pending_->due);
            else wake_.wait(lock);
            continue;
        }
        const auto job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        try { job(); } catch (const std::exception&) {}
        lock.lock();
    }
}

void Service::rescan()
{
    {
        std::lock_guard lock(mutex_);
        if (scans_) return;
        ++scans_;
    }
    post([this] {
        try { scan(); writeNames(); } catch (const std::exception&) {}
        std::lock_guard lock(mutex_);
        --scans_;
        ++revision_;
    });
}

bool Service::scanning() const { std::lock_guard lock(mutex_); return scans_ > 0; }
std::shared_ptr<const Library> Service::library() const { std::lock_guard lock(mutex_); return shown_; }
unsigned Service::revision() const { std::lock_guard lock(mutex_); return revision_; }
Marks Service::marks() const { std::lock_guard lock(mutex_); return marks_; }

void Service::readIndex()
{
    std::ifstream file(data_ / indexName, std::ios::binary);
    if (!file) return;
    const std::string bytes{std::istreambuf_iterator<char>(file), {}};
    detail::Reader in{bytes};
    if (in.value<std::uint32_t>() != indexMagic || in.value<std::uint32_t>() != indexVersion) return;
    for (auto count = in.value<std::uint32_t>(); in.ok && count; --count) {
        const auto path = take(in);
        Cached cached;
        cached.size = in.value<std::uint64_t>();
        cached.time = fs::file_time_type{fs::file_time_type::duration{in.value<std::int64_t>()}};
        cached.replay = takeReplay(in);
        if (in.ok) cache_.emplace(fs::path{std::u8string{path.begin(), path.end()}}, std::move(cached));
    }
}

void Service::saveIndex()
{
    std::string out;
    put(out, indexMagic);
    put(out, indexVersion);
    // Only readable ones, so a file that was busy this time is tried again.
    put(out, static_cast<std::uint32_t>(std::ranges::count_if(cache_, [](const auto& entry) { return entry.second.replay.readable; })));
    for (const auto& [path, cached] : cache_) {
        if (!cached.replay.readable) continue;
        const auto name = path.u8string();
        put(out, std::string{name.begin(), name.end()});
        put(out, static_cast<std::uint64_t>(cached.size));
        put(out, static_cast<std::int64_t>(cached.time.time_since_epoch().count()));
        put(out, cached.replay);
    }
    const auto temporary = data_ / "Ascend-replay-index.tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(out.data(), static_cast<std::streamsize>(out.size()));
        if (!file) return;
    }
    std::error_code error;
    fs::rename(temporary, data_ / indexName, error);
}

void Service::scan()
{
    if (!std::exchange(indexRead_, true)) readIndex();
    auto library = std::make_shared<Library>();
    struct Found {
        fs::path path;
        Cached cached;
        bool cloud = false, read = false; // `read` when the header has to come from the file.
    };
    std::vector<Found> found;
    for (const auto* folder : {L"DemosEpic", L"Demos"}) {
        std::error_code error;
        // Folders inside too: Ascend Replays sorts what it saves into them.
        for (fs::recursive_directory_iterator entry(game_ / folder, fs::directory_options::skip_permission_denied, error), end;
             !error && entry != end; entry.increment(error)) {
            const auto path = entry->path();
            if (path.extension() != L".replay" || path.filename().native().starts_with(proPrefix)) continue;
            std::error_code ignored;
            const auto size = entry->file_size(ignored);
            const auto time = entry->last_write_time(ignored);
            Found item{path, {size, time, {}}, onlineOnly(path)};
            if (const auto known = cache_.find(path); known != cache_.end() && known->second.size == size && known->second.time == time)
                item.cached.replay = known->second.replay;
            else item.read = !item.cloud;
            found.push_back(std::move(item));
        }
    }
    // Windows checks each file as it is opened, which takes seconds for thousands of them one at a time.
    std::vector<Found*> unread;
    for (auto& item : found)
        if (item.read) unread.push_back(&item);
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
        for (auto i = next++; i < unread.size(); i = next++)
            try { unread[i]->cached.replay = readHeader(unread[i]->path); } catch (const std::exception&) {}
    };
    std::vector<std::thread> helpers;
    for (std::size_t i = 1; i < std::min<std::size_t>(8, unread.size()); ++i) helpers.emplace_back(work);
    work();
    for (auto& helper : helpers) helper.join();

    std::map<std::string, std::size_t> byId;
    std::map<fs::path, Cached> fresh;
    std::map<std::string, int> names;
    bool changed = !unread.empty();
    for (auto& item : found) {
        const auto& path = item.path;
        const auto time = item.cached.time;
        const bool cloud = item.cloud;
        auto replay = item.cached.replay;
        if (!cloud || replay.readable) fresh.emplace(path, std::move(item.cached));
        library->cloudOnly += cloud && !replay.readable;
        if (replay.id.empty()) {
            const auto stem = path.stem().u8string();
            replay.id.assign(stem.begin(), stem.end());
        }
        if (!replay.date) {
            // Unreadable or online-only: the file's own date still places it.
            const auto when = std::chrono::clock_cast<std::chrono::system_clock>(time);
            replay.date = fromDays(std::chrono::floor<std::chrono::days>(when));
        }
        if (const auto twin = byId.find(replay.id); twin != byId.end()) {
            library->replays[twin->second].files.push_back(path);
            continue;
        }
        replay.files = {path};
        std::set<std::string> here;
        for (const auto& player : replay.players) here.insert(player.name);
        for (const auto& name : here) ++names[name];
        byId.emplace(replay.id, library->replays.size());
        library->replays.push_back(std::move(replay));
    }
    changed |= std::ranges::any_of(cache_, [&fresh](const auto& entry) { return !fresh.contains(entry.first); });
    cache_ = std::move(fresh);
    if (changed) saveIndex();
    int most = 0;
    for (const auto& [name, count] : names)
        if (count > most) { most = count; library->me = name; }
    // The player's own row is a surer sign of their side than the header's note.
    const auto own = ownNames(library->replays);
    for (auto& replay : library->replays) {
        for (const auto& player : replay.players)
            if (own.contains(player.name)) replay.self = player.name, replay.myTeam = player.team;
        replay.others = !replay.players.empty() && replay.self.empty();
    }
    std::ranges::stable_sort(library->replays, [](const Replay& a, const Replay& b) {
        return a.date != b.date ? a.date > b.date : a.minute > b.minute;
    });
    if (std::ifstream log(data_ / "Ascend-match-log.txt"); log) library->matches = readMatches(log);
    std::map<std::string, const MatchRecord*> logged;
    for (const auto& match : library->matches) if (!match.guid.empty()) logged[matchKey(match.guid)] = &match;
    for (auto& replay : library->replays) {
        const auto found = replay.matchGuid.empty() ? logged.end() : logged.find(matchKey(replay.matchGuid));
        replay.rank = found != logged.end() ? found->second->rank : 0;
        replay.label = replayLabel(replay, replay.self.empty() ? library->me : replay.self,
                                   found != logged.end() ? found->second->playlist : 0);
    }
    std::lock_guard lock(mutex_);
    scanned_ = std::move(library);
    publish();
}

// The scan minus anything deleted or waiting to be. Call with the lock held.
void Service::publish()
{
    auto out = std::make_shared<Library>(*scanned_);
    std::erase_if(out->replays, [this](const Replay& replay) {
        return removed_.contains(replay.id) || (pending_ && pending_->id == replay.id);
    });
    for (int mode = 0; mode < 4; ++mode) out->days[static_cast<std::size_t>(mode)] = calendar(out->replays, out->matches, mode);
    shown_ = std::move(out);
    ++revision_;
}

// The game and the Ascend app can both be open on these files. A change made in the other one is picked up
// before this one makes its own, so neither undoes it.
void Service::refreshShared()
{
    const auto changed = [this](const char* name, fs::file_time_type& seen) {
        std::error_code error;
        const auto time = fs::last_write_time(data_ / name, error);
        const auto now = error ? fs::file_time_type{} : time;
        return std::exchange(seen, now) != now;
    };
    if (changed(marksName, marksTime_)) {
        std::ifstream in(data_ / marksName);
        marks_ = {};
        marks_.read(in);
    }
    if (changed(keyName, keyTime_)) {
        std::ifstream in(data_ / keyName);
        key_.clear();
        std::getline(in, key_);
    }
    if (changed(favoritesName, favoritesTime_)) {
        std::ifstream file(data_ / favoritesName, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(file), {}};
        detail::Reader in{bytes};
        std::vector<ProReplay> favorites;
        if (const auto magic = in.value<std::uint32_t>(); magic == favoritesMagic || magic == unrankedMagic)
            for (auto count = in.value<std::uint32_t>(); in.ok && count; --count) {
                auto replay = takePro(in, magic == favoritesMagic);
                if (in.ok && safeId(replay.id)) favorites.push_back(std::move(replay));
            }
        keepFavorites(std::move(favorites), false);
    }
}

void Service::saveMarks()
{
    std::error_code error;
    const auto path = data_ / marksName;
    const auto temporary = data_ / "Ascend-replays.tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        marks_.write(out);
        if (!out) return;
    }
    fs::rename(temporary, path, error);
    marksTime_ = fs::last_write_time(path, error);
}

void Service::rename(const std::string& id, std::string name)
{
    std::erase_if(name, [](char c) { return static_cast<unsigned char>(c) < ' '; });
    {
        std::lock_guard lock(mutex_);
        refreshShared();
        marks_.names[id] = std::move(name);
        unwritten_.erase(id);
        saveMarks();
        ++revision_;
    }
    post([this] { writeNames(); });
}

bool Service::renameFailed(const std::string& id) const { std::lock_guard lock(mutex_); return unwritten_.contains(id); }

// Worker thread. Names that reach their files leave Ascend's own list.
void Service::writeNames()
{
    std::map<std::string, std::string> names;
    std::shared_ptr<const Library> library;
    {
        std::lock_guard lock(mutex_);
        refreshShared();
        names = marks_.names;
        library = scanned_;
    }
    if (names.empty()) return;
    auto updated = std::make_shared<Library>(*library);
    std::set<std::string> written, failed;
    bool indexed = false;
    for (auto& replay : updated->replays) {
        const auto found = names.find(replay.id);
        if (found == names.end()) continue;
        bool all = true;
        for (const auto& file : replay.files) {
            const bool ok = writeName(file, found->second);
            all &= ok;
            // The date is unchanged and the size may be too, so the scan can't be left to notice.
            if (const auto known = cache_.find(file); ok && known != cache_.end()) {
                std::error_code error;
                known->second.replay.title = found->second;
                known->second.size = fs::file_size(file, error);
                known->second.time = fs::last_write_time(file, error);
                indexed = true;
            }
        }
        (all ? written : failed).insert(replay.id);
        if (all) replay.title = found->second;
    }
    if (indexed) saveIndex(); // A name of the same length leaves size and date as they were.
    std::lock_guard lock(mutex_);
    refreshShared();
    for (const auto& id : written) {
        unwritten_.erase(id);
        if (const auto mark = marks_.names.find(id); mark != marks_.names.end() && mark->second == names[id]) marks_.names.erase(mark);
    }
    unwritten_.insert(failed.begin(), failed.end());
    if (!written.empty()) saveMarks();
    scanned_ = std::move(updated);
    publish();
}

void Service::toggleFavorite(const std::string& id)
{
    std::lock_guard lock(mutex_);
    refreshShared();
    if (!marks_.favorites.erase(id)) marks_.favorites.insert(id);
    saveMarks();
    ++revision_;
}

void Service::remove(const Replay& replay)
{
    {
        std::lock_guard lock(mutex_);
        deletePending(); // One undo at a time; the earlier delete goes through.
        const auto name = marks_.nameOf(replay);
        pending_ = Pending{replay.files, replay.id, name.empty() ? "Replay" : name,
                           std::chrono::steady_clock::now() + undoWindow_};
        publish();
    }
    wake_.notify_all();
}

void Service::removeFile(const fs::path& file)
{
    {
        std::lock_guard lock(mutex_);
        deletePending();
        pending_ = Pending{{file}, {}, "Downloaded replay", std::chrono::steady_clock::now() + undoWindow_};
        ++revision_;
    }
    wake_.notify_all();
}

void Service::undoRemove()
{
    std::lock_guard lock(mutex_);
    if (!pending_) return;
    pending_.reset();
    publish();
}

void Service::deletePending()
{
    if (!pending_) return;
    if (!pending_->id.empty()) removed_.insert(pending_->id);
    trash_.push_back(std::move(*pending_));
    pending_.reset();
    publish();
    wake_.notify_all();
}

// Worker thread. The shell can take a moment, so the list stays usable meanwhile.
void Service::emptyTrash(std::unique_lock<std::mutex>& lock)
{
    const auto item = std::move(trash_.front());
    trash_.pop_front();
    lock.unlock();
    bool gone = true;
    std::error_code error;
    for (const auto& file : item.files) {
        bool moved = !fs::exists(file, error);
        try { moved = moved || recycle_(file); } catch (const std::exception&) {}
        gone &= moved;
    }
    lock.lock();
    for (auto& replay : pro_.replays)
        if (!replay.file.empty() && !fs::exists(replay.file, error)) replay.file.clear();
    downloadsAsked_ = false; // Read again when next asked for.
    keepFavorites(*favorites_, false);
    if (gone) {
        // Taken out of the scan itself, so a replay restored from the Recycle Bin shows up again.
        auto left = std::make_shared<Library>(*scanned_);
        std::erase_if(left->replays, [&item](const Replay& replay) { return !item.id.empty() && replay.id == item.id; });
        scanned_ = std::move(left);
        if (marks_.names.erase(item.id)) saveMarks();
    } else {
        notice_ = "Couldn't move " + item.label + " to the Recycle Bin.";
        noticeUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(6);
    }
    removed_.erase(item.id);
    publish();
}

std::string Service::notice() const
{
    std::lock_guard lock(mutex_);
    return std::chrono::steady_clock::now() < noticeUntil_ ? notice_ : std::string{};
}

std::optional<float> Service::undoRemaining() const
{
    std::lock_guard lock(mutex_);
    if (!pending_) return std::nullopt;
    const auto left = std::chrono::duration<float>(pending_->due - std::chrono::steady_clock::now());
    return std::clamp(left / std::chrono::duration<float>(undoWindow_), 0.f, 1.f);
}

std::string Service::removedId() const
{
    std::lock_guard lock(mutex_);
    return pending_ ? pending_->id : std::string{};
}

std::string Service::removedLabel() const
{
    std::lock_guard lock(mutex_);
    return pending_ ? pending_->label : std::string{};
}

void Service::keepFavorites(std::vector<ProReplay> favorites, bool save)
{
    for (auto& replay : favorites) {
        replay.file.clear();
        std::error_code error;
        for (const auto* folder : {L"DemosEpic", L"Demos"}) {
            const auto file = game_ / folder / (proPrefix + widen(replay.id) + L".replay");
            if (fs::exists(file, error)) replay.file = file;
        }
    }
    std::ranges::stable_sort(favorites, std::greater{}, &ProReplay::date);
    if (save) {
        std::string out;
        put(out, favoritesMagic);
        put(out, static_cast<std::uint32_t>(favorites.size()));
        for (const auto& replay : favorites) put(out, replay);
        const auto temporary = data_ / "Ascend-pro-favorites.tmp";
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(out.data(), static_cast<std::streamsize>(out.size()));
        file.close();
        std::error_code error;
        if (file) fs::rename(temporary, data_ / favoritesName, error);
        favoritesTime_ = fs::last_write_time(data_ / favoritesName, error);
    }
    favorites_ = std::make_shared<std::vector<ProReplay>>(std::move(favorites));
}

void Service::toggleProFavorite(const ProReplay& replay)
{
    std::lock_guard lock(mutex_);
    refreshShared();
    auto favorites = *favorites_;
    if (!std::erase_if(favorites, [&replay](const ProReplay& kept) { return kept.id == replay.id; })) favorites.push_back(replay);
    keepFavorites(std::move(favorites), true);
}

std::shared_ptr<const std::vector<ProReplay>> Service::proFavorites() const { std::lock_guard lock(mutex_); return favorites_; }
bool Service::badKey() const { std::lock_guard lock(mutex_); return pro_.badKey; }

int Service::refused(int status)
{
    std::lock_guard lock(mutex_);
    if (status == 401) pro_.badKey = true;
    else if (status == 200) pro_.badKey = false;
    return status;
}

std::string Service::apiKey() const { std::lock_guard lock(mutex_); return key_; }

void Service::setApiKey(std::string key)
{
    std::erase_if(key, [](char c) { return static_cast<unsigned char>(c) <= ' ' || static_cast<unsigned char>(c) > 126; });
    std::lock_guard lock(mutex_);
    key_ = std::move(key);
    pro_.error.clear();
    pro_.badKey = false;
    std::error_code error;
    if (key_.empty()) fs::remove(data_ / keyName, error);
    else std::ofstream(data_ / keyName, std::ios::trunc) << key_ << '\n';
    keyTime_ = fs::last_write_time(data_ / keyName, error);
    if (error) keyTime_ = {};
}

void Service::connect(std::string key)
{
    std::erase_if(key, [](char c) { return static_cast<unsigned char>(c) <= ' ' || static_cast<unsigned char>(c) > 126; });
    {
        std::lock_guard lock(mutex_);
        if (key.empty() || pro_.busy || !pro_.downloading.empty()) return;
        pro_.busy = true;
        pro_.error.clear();
    }
    runNetwork([this, key] {
        const auto status = get("/api/", key).status;
        if (status == 200) setApiKey(key);
        std::lock_guard lock(mutex_);
        if (status != 200) pro_.error = failure(status);
        pro_.busy = false;
        pro_.searched = false;
    });
}

fs::path Service::downloadFolder() const
{
    fs::path best;
    fs::file_time_type newest{};
    std::error_code error;
    for (const auto* folder : {L"DemosEpic", L"Demos"}) {
        const auto path = game_ / folder;
        for (fs::directory_iterator entry(path, error), end; !error && entry != end; entry.increment(error)) {
            std::error_code ignored;
            if (entry->path().filename().native().starts_with(proPrefix)) continue;
            const auto time = entry->last_write_time(ignored);
            if (best.empty() || time > newest) { best = path; newest = time; }
        }
        error.clear();
    }
    return best.empty() ? game_ / L"Demos" : best;
}

void Service::runNetwork(std::function<void()> job)
{
    // The caller has already claimed busy/downloading, so the last thread is finished or finishing.
    if (network_.joinable()) network_.join();
    network_ = std::thread([job = std::move(job)] {
        try { job(); } catch (const std::exception&) {}
    });
}

bool Service::fetchPage(const std::string& url, bool first)
{
    const auto response = get(url, apiKey());
    refused(response.status);
    std::vector<ProReplay> rows;
    std::string next;
    const bool readable = response.status == 200 && parseProList(response.body, rows, next);
    const auto folder = downloadFolder();
    for (auto& replay : rows) {
        const auto file = folder / (proPrefix + widen(replay.id) + L".replay");
        std::error_code error;
        if (fs::exists(file, error)) replay.file = file;
    }
    std::lock_guard lock(mutex_);
    if (first) pro_.replays.clear();
    pro_.replays.insert(pro_.replays.end(), rows.begin(), rows.end());
    oneOfEach(pro_.replays);
    if (!next.empty()) pro_.next.push_back(next);
    pro_.error = response.status != 200 ? failure(response.status) : !readable ? "ballchasing.com sent something unreadable." : "";
    return pro_.error.empty();
}

// Asking twice within a second is refused.
static void breathe() { std::this_thread::sleep_for(std::chrono::milliseconds(1100)); }

void Service::searchAll(ProQuery query)
{
    // With nobody and no rank asked for, the listed pros are shown: the newest pro matches, the others left out.
    // SSL is every match with a pro in it, so that filter asks for the listed ones too.
    const bool listed = query.accounts.empty() && query.text.empty() && (!query.rank || query.rank == topTier);
    const auto url = [&query, listed](const std::string& who) {
        // The page keeps only some of these, so it asks for the most one request gives.
        std::string out = "/api/replays?count=" + std::string{listed || query.rank ? "200" : "50"} + "&sort-by=replay-date&sort-dir=desc" + who;
        // RLCS matches are pro matches, which keeps out replays that only say RLCS in their title.
        if (listed || query.kind == 1) out += "&pro=true";
        const auto midnight = [](int day) {
            char date[40];
            std::snprintf(date, sizeof(date), "%04d-%02d-%02dT00%%3A00%%3A00Z", day / 10000, day / 100 % 100, day % 100);
            return std::string{date};
        };
        if (query.from) out += "&replay-date-after=" + midnight(query.from);
        if (query.to) out += "&replay-date-before=" + midnight(fromDays(toDays(query.to) + std::chrono::days{1}));
        if (query.kind == 1) out += "&title=RLCS";
        // A lobby is a spread of ranks, so this asks for those around the one wanted and the page takes the average.
        if (query.rank && !listed) out += "&min-rank=" + rankSlug(std::max(1, query.rank - 2)) + "&max-rank=" + rankSlug(std::min(topTier, query.rank + 2));
        for (const auto* id : query.kind == 2 ? std::vector{"ranked-duels", "ranked-doubles", "ranked-standard"}
                 : query.kind == 3 ? std::vector{"unranked-duels", "unranked-doubles", "unranked-standard"}
                 : query.kind == 4 ? std::vector{"tournament"} : query.kind == 5 ? std::vector{"private"} : std::vector<const char*>{})
            out += std::string{"&playlist="} + id;
        return out;
    };
    {
        std::lock_guard lock(mutex_);
        pro_.next.clear();
        pro_.accounts = query.accounts;
        pro_.name.clear();
        pro_.listed = listed;
    }
    bool ok = true;
    if (!query.text.empty()) {
        const auto* pro = proNamed(query.text);
        if (!pro) {
            {
                std::lock_guard lock(mutex_);
                pro_.name = query.text;
            }
            fetchPage(url("&player-name=" + escape(query.text)), true);
            return;
        }
        query.accounts.push_back(pro->account);
        std::lock_guard lock(mutex_);
        pro_.accounts = query.accounts;
    }
    if (query.accounts.empty()) {
        fetchPage(url({}), true);
        return;
    }
    // Naming two accounts in one request would only find the matches they both played.
    for (std::size_t i = 0; ok && i < query.accounts.size(); ++i) {
        if (i) breathe();
        ok = fetchPage(url("&player-id=" + escape(query.accounts[i])), i == 0);
    }
}

void Service::searchPro(ProQuery query)
{
    {
        std::lock_guard lock(mutex_);
        if (offline_ || pro_.busy || !pro_.downloading.empty() || key_.empty()) return;
        pro_.busy = true;
        pro_.more = false;
        pro_.error.clear();
    }
    runNetwork([this, query = std::move(query)] {
        try { searchAll(query); } catch (const std::exception&) {}
        std::lock_guard lock(mutex_);
        pro_.busy = false;
        pro_.searched = true;
    });
}

void Service::morePro()
{
    std::vector<std::string> pages;
    {
        std::lock_guard lock(mutex_);
        if (offline_ || pro_.busy || !pro_.downloading.empty() || pro_.next.empty()) return;
        pro_.busy = pro_.more = true;
        pages = std::exchange(pro_.next, {});
    }
    runNetwork([this, pages] {
        bool ok = true;
        for (std::size_t i = 0; ok && i < pages.size(); ++i) {
            if (i) breathe();
            ok = fetchPage(pages[i], false);
        }
        std::lock_guard lock(mutex_);
        pro_.busy = false;
    });
}

void Service::loadStats(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        if (!safeId(id) || offline_ || askBusy_ || pro_.busy || key_.empty() || !statsAsked_.insert(id).second) return;
        askBusy_ = true;
    }
    if (asking_.joinable()) asking_.join();
    asking_ = std::thread([this, id] {
        Response response;
        try { response = get("/api/replays/" + id, apiKey()); } catch (const std::exception&) {}
        std::vector<Player> players;
        int rank = 0;
        if (response.status == 200) {
            JsonReader reader{response.body};
            auto full = toPro(reader.value());
            players = std::move(full.players);
            rank = full.rank;
        }
        refused(response.status);
        std::lock_guard lock(mutex_);
        askBusy_ = false;
        for (auto& replay : pro_.replays)
            if (replay.id == id && !players.empty()) {
                replay.players = players;
                replay.stats = true;
                if (rank) replay.rank = rank;
            }
        auto favorites = *favorites_;
        for (auto& replay : favorites)
            if (replay.id == id && !players.empty()) {
                replay.players = players;
                replay.stats = true;
                if (rank) replay.rank = rank;
                keepFavorites(std::move(favorites), true);
                break;
            }
    });
}

std::shared_ptr<const Details> Service::details(const fs::path& file)
{
    std::lock_guard lock(mutex_);
    if (const auto found = details_.find(file); found != details_.end()) return found->second;
    if (!detailsAsked_.insert(file).second) return nullptr;
    jobs_.push_front([this, file] {
        auto read = std::make_shared<Details>();
        if (!onlineOnly(file)) {
            std::ifstream in(file, std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(in), {}};
            if (const auto length = headerBytes(bytes); length && bytes.size() >= 8 + length)
                parseHeader(std::string_view{bytes}.substr(8, length), read->replay);
            read->saves = readSaves(bytes);
            if (!read->saves.empty()) nameSaves(read->saves, match::savesMade(bytes), read->replay.players);
        }
        std::lock_guard held(mutex_);
        details_[file] = std::move(read);
    });
    wake_.notify_all();
    return nullptr;
}

std::shared_ptr<const std::vector<ProReplay>> Service::downloads()
{
    std::lock_guard lock(mutex_);
    if (!downloadsAsked_) {
        downloadsAsked_ = true;
        jobs_.push_back([this] { readDownloads(); });
        wake_.notify_all();
    }
    return downloads_;
}

void Service::readDownloads()
{
    auto out = std::make_shared<std::vector<ProReplay>>();
    std::map<std::string, int> ranks;
    {
        std::ifstream file(data_ / ranksName);
        std::string id;
        for (int tier = 0; file >> id >> tier;) ranks[id] = std::clamp(tier, 0, topTier);
    }
    const std::size_t prefix = std::wstring_view{proPrefix}.size();
    for (const auto* folder : {L"DemosEpic", L"Demos"}) {
        std::error_code error;
        for (fs::directory_iterator entry(game_ / folder, error), end; !error && entry != end; entry.increment(error)) {
            const auto path = entry->path();
            if (path.extension() != L".replay" || !path.filename().native().starts_with(proPrefix)) continue;
            std::ifstream file(path, std::ios::binary);
            char start[8]{};
            Replay parsed;
            if (!file.read(start, 8)) continue;
            std::string header(headerBytes({start, 8}), '\0');
            if (header.empty() || !file.read(header.data(), static_cast<std::streamsize>(header.size())) || !parseHeader(header, parsed)) continue;
            const auto stem = path.stem().wstring().substr(prefix);
            out->push_back(fromFile(parsed, std::string(stem.begin(), stem.end()), path));
            if (const auto rank = ranks.find(out->back().id); rank != ranks.end()) out->back().rank = rank->second;
        }
    }
    oneOfEach(*out);
    std::lock_guard lock(mutex_);
    downloads_ = std::move(out);
}

void Service::downloadPro(const std::string& id)
{
    if (!safeId(id)) return;
    {
        std::lock_guard lock(mutex_);
        if (offline_ || pro_.busy || !pro_.downloading.empty() || key_.empty()) return;
        pro_.downloading = id;
        pro_.error.clear();
    }
    runNetwork([this, id] {
        const auto file = downloadFolder() / (proPrefix + widen(id) + L".replay");
        const auto response = get("/api/replays/" + id + "/file", apiKey());
        refused(response.status);
        // Downloads are limited by the day as well as by the hour.
        const auto error = response.status == 429 ? std::string{"ballchasing.com's download limit was reached. Try again later."}
                                                   : saveReplay(file, response);
        std::lock_guard lock(mutex_);
        pro_.downloading.clear();
        pro_.error = error;
        if (!error.empty()) return;
        downloadsAsked_ = false;
        keepFavorites(*favorites_, false);
        for (auto& replay : pro_.replays)
            if (replay.id == id) {
                replay.file = file;
                if (replay.rank) std::ofstream(data_ / ranksName, std::ios::app) << id << ' ' << replay.rank << '\n';
            }
        for (const auto& replay : *favorites_) // A favorite can be downloaded without a search.
            if (replay.id == id && replay.rank) std::ofstream(data_ / ranksName, std::ios::app) << id << ' ' << replay.rank << '\n';
    });
}

int Service::lobbyRank(const ProReplay& replay)
{
    if (std::ranges::any_of(replay.players, [](const Player& player) {
            return proPlaying(player.account, player.name, player.pro) != nullptr; })) return topTier;
    const auto today = ranks::today();
    if (!ranks::recent(replay.date, today)) return replay.rank;
    std::lock_guard lock(mutex_);
    if (const auto now = std::chrono::steady_clock::now(); now - playersChecked_ > std::chrono::seconds(2)) {
        playersChecked_ = now;
        std::error_code error;
        const auto time = fs::last_write_time(data_ / ranks::foundName, error);
        if (!error && time != playersTime_) {
            playersTime_ = time;
            players_ = ranks::readPlayers(data_ / ranks::foundName);
            wanted_.clear(); // Ascend.exe emptied its list.
        }
    }
    std::vector<std::string> accounts;
    std::ofstream list;
    for (const auto& player : replay.players) {
        accounts.push_back(player.account);
        const auto found = players_.find(player.account);
        if ((found != players_.end() && today - found->second.day < 1) || ranks::serviceId(player.account).empty()
            || !wanted_.insert(player.account).second) continue;
        if (!list.is_open()) list.open(data_ / ranks::wantedName, std::ios::app);
        list << player.account << '\n';
    }
    const int tier = ranks::lobbyTier(players_, accounts, replay.playlist);
    return tier ? tier : replay.rank;
}

ProState Service::pro() const { std::lock_guard lock(mutex_); return pro_; }
void Service::showPro(ProState state) { std::lock_guard lock(mutex_); offline_ = true; pro_ = std::move(state); }

} // namespace ascend::replays
