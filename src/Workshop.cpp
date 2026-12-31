#include "Workshop.h"
#include "Json.h"

#include <windows.h>
#include <winhttp.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <random>
#include <ranges>

#include "../third_party/miniz/miniz.h"

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace ascend::workshop {
namespace fs = std::filesystem;
namespace {

constexpr const char* host = "https://modifyapp.com";
constexpr const char* recordName = "ascend-map.txt";
constexpr int requestsAMinute = 40; // ModifyApp allows 60.
constexpr UINT pictureWidth = 512;
constexpr std::size_t picturesKept = 48; // The menu takes its own copy of the ones it shows.

std::string lower(std::string text)
{
    for (char& c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}

std::string utf8(const fs::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path fromUtf8(std::string_view text) { return fs::path(std::u8string(text.begin(), text.end())); }

std::wstring widen(std::string_view text)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}

std::string oneLine(std::string text)
{
    for (char& c : text) if (static_cast<unsigned char>(c) < ' ') c = ' ';
    while (!text.empty() && text.back() == ' ') text.pop_back();
    text.erase(0, std::min(text.find_first_not_of(' '), text.size()));
    return text;
}

bool isMapFile(const fs::path& path)
{
    const auto extension = lower(utf8(path.extension()));
    return extension == ".udk" || extension == ".upk";
}

bool isPicture(const fs::path& path)
{
    const auto extension = lower(utf8(path.extension()));
    return extension == ".jpg" || extension == ".jpeg" || extension == ".png";
}

fs::path pictureIn(const fs::path& folder)
{
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder, error))
        if (entry.is_regular_file(error) && isPicture(entry.path())) return entry.path();
    return {};
}

void fillMap(const Json& row, Map& map)
{
    map.id = row["publicId"].text();
    map.name = oneLine(row["name"].text());
    map.author = oneLine(row["creditName"].text());
    if (map.author.empty()) map.author = oneLine(row["owner"]["name"].text());
    auto summary = oneLine(row["summary"].text());
    if (summary.empty()) summary = oneLine(row["description"].text());
    if (summary.size() > 320) {
        auto end = summary.rfind(' ', 317);
        if (end == std::string::npos || end < 200) {
            end = 317;
            while ((static_cast<unsigned char>(summary[end]) & 0xc0) == 0x80) --end;
        }
        summary.resize(end);
        summary += "...";
    }
    map.summary = summary == map.name ? std::string{} : std::move(summary);
    map.picture = row["bannerUrl"].text();
    map.downloads = std::max(0, row["downloadCount"].number());
}

struct Handle {
    std::atomic<HINTERNET> value{nullptr};
    void close() { if (const auto handle = value.exchange(nullptr)) WinHttpCloseHandle(handle); }
    ~Handle() { close(); }
};

Answer fetchHttps(const std::string& address, const Sink& sink, const std::atomic<bool>& cancel, const Resume& resume)
{
    Answer answer;
    const auto wide = widen(address.starts_with('/') ? host + address : address);
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return answer;
    const std::wstring name(parts.lpszHostName, parts.dwHostNameLength);
    if (!allowedHost(utf8(fs::path(name)))) return answer;
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

    Handle session, connection, request;
    session.value = WinHttpOpen(L"WorkshopMaps/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!session.value) return answer;
    WinHttpSetTimeouts(session.value, 8000, 8000, 15000, 30000);
    connection.value = WinHttpConnect(session.value, name.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection.value) return answer;
    request.value = WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request.value) return answer;
    if (resume.offset) {
        const auto headers = L"Range: bytes=" + std::to_wstring(resume.offset) + L"-\r\nIf-Range: " + resume.etag + L"\r\n";
        if (!WinHttpAddRequestHeaders(request.value, headers.c_str(), static_cast<DWORD>(headers.size()), WINHTTP_ADDREQ_FLAG_ADD))
            return answer;
    }
    DWORD off = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(request.value, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off));

    // Closing the request is what frees a call that is waiting on the network, so Cancel and unloading never hang on it.
    std::atomic<bool> finished{false};
    std::thread watch([&] {
        while (!finished) {
            if (cancel) { request.close(); return; }
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }
    });
    const auto handle = [&] { return request.value.load(); };
    const auto number = [&](DWORD what, DWORD& value) {
        DWORD size = sizeof(value);
        return WinHttpQueryHeaders(handle(), what | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &value, &size, nullptr) != FALSE;
    };
    bool whole = false;
    if (WinHttpSendRequest(handle(), nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(handle(), nullptr)) {
        DWORD status = 0, wait = 0;
        number(WINHTTP_QUERY_STATUS_CODE, status);
        number(WINHTTP_QUERY_RETRY_AFTER, wait);
        // A redirect may only lead to ModifyApp's own servers.
        wchar_t final[2048]{};
        DWORD finalSize = sizeof(final);
        URL_COMPONENTS end{sizeof(end)};
        end.dwHostNameLength = static_cast<DWORD>(-1);
        const bool trusted = WinHttpQueryOption(handle(), WINHTTP_OPTION_URL, final, &finalSize)
            && WinHttpCrackUrl(final, 0, 0, &end) && end.nScheme == INTERNET_SCHEME_HTTPS
            && allowedHost(utf8(fs::path(std::wstring(end.lpszHostName, end.dwHostNameLength))));
        if (trusted) {
            wchar_t length[32]{};
            DWORD lengthSize = sizeof(length);
            const std::uint64_t total = WinHttpQueryHeaders(handle(), WINHTTP_QUERY_CONTENT_LENGTH, nullptr, length, &lengthSize, nullptr)
                ? _wcstoui64(length, nullptr, 10) : 0;
            wchar_t tag[256]{}, range[128]{};
            DWORD tagSize = sizeof(tag), rangeSize = sizeof(range);
            if (WinHttpQueryHeaders(handle(), WINHTTP_QUERY_ETAG, nullptr, tag, &tagSize, nullptr)
                && tag[0] == L'"' && !std::wcspbrk(tag, L"\r\n")) answer.etag = tag;
            // Never splice two different revisions, an unexpected slice, or a full response into the partial file.
            const bool partial = status == 206 && resume.offset && answer.etag == resume.etag
                && total == resume.total - resume.offset
                && WinHttpQueryHeaders(handle(), WINHTTP_QUERY_CONTENT_RANGE, nullptr, range, &rangeSize, nullptr)
                && L"bytes " + std::to_wstring(resume.offset) + L"-" + std::to_wstring(resume.total - 1)
                    + L"/" + std::to_wstring(resume.total) == range;
            const bool restart = status == 200 && resume.offset;
            std::vector<char> chunk(128 * 1024);
            std::uint64_t got = 0;
            DWORD read = 0;
            const bool accepted = (!restart || (sink && sink(nullptr, 0, total))) && (status != 206 || partial);
            while (accepted) {
                if (cancel || !WinHttpReadData(handle(), chunk.data(), static_cast<DWORD>(chunk.size()), &read)) break;
                if (!read) { whole = !total || got == total; break; }
                got += read;
                if ((status == 200 || partial) && sink) { if (!sink(chunk.data(), read, partial ? resume.total : total)) break; }
                else if (answer.body.size() + read > 8u * 1024 * 1024) break;
                else answer.body.append(chunk.data(), read);
            }
            if (whole) answer.status = partial ? 200 : static_cast<int>(status);
            answer.retryAfter = static_cast<int>(std::min<DWORD>(wait, 3600));
        }
    }
    finished = true;
    watch.join();
    answer.cancelled = cancel;
    return answer;
}

bool filePath(std::string_view path)
{
    constexpr std::string_view front = "/api/v2/files/", back = "/download";
    if (!path.starts_with(front) || !path.ends_with(back) || path.size() <= front.size() + back.size()) return false;
    return std::ranges::all_of(path.substr(front.size(), path.size() - front.size() - back.size()),
        [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
}

void writeRecord(const fs::path& folder, const Map& map)
{
    std::ofstream out(folder / recordName, std::ios::binary | std::ios::trunc);
    out << "1\n" << oneLine(map.name) << '\n' << oneLine(map.author) << '\n' << oneLine(map.picture) << '\n'
        << map.bytes << '\n' << map.downloads << '\n' << oneLine(map.summary) << '\n';
}

bool readRecord(const fs::path& folder, Map& map)
{
    std::ifstream in(folder / recordName, std::ios::binary);
    std::string version, bytes, downloads;
    if (!std::getline(in, version) || version != "1" || !std::getline(in, map.name) || !std::getline(in, map.author)
        || !std::getline(in, map.picture) || !std::getline(in, bytes)) return false;
    map.bytes = std::strtoull(bytes.c_str(), nullptr, 10);
    if (std::getline(in, downloads)) map.downloads = std::atoi(downloads.c_str());
    map.detailed = static_cast<bool>(std::getline(in, map.summary));
    return !map.name.empty();
}

} // namespace

bool downloadableId(std::string_view id)
{
    return !id.empty() && id.size() <= 16
        && std::ranges::all_of(id, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'); });
}

bool validId(std::string_view id)
{
    return downloadableId(id) || (id.starts_with("local-") && id.size() <= 19 && downloadableId(id.substr(6)));
}

std::string localId(const fs::path& package)
{
    std::uint32_t hash = 2166136261u;
    for (const char c : lower(utf8(package.lexically_normal()))) hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
    char text[20];
    std::snprintf(text, sizeof(text), "local-%08x", hash);
    return text;
}

std::string sizeText(std::uint64_t bytes)
{
    char text[24];
    if (bytes >= 1000ull * 1024 * 1024) std::snprintf(text, sizeof(text), "%.1f GB", bytes / (1024. * 1024. * 1024.));
    else std::snprintf(text, sizeof(text), "%llu MB", std::max(1ull, (static_cast<unsigned long long>(bytes) + 512 * 1024) / (1024 * 1024)));
    return text;
}

std::string countText(int count)
{
    char text[24];
    if (count < 1000) std::snprintf(text, sizeof(text), "%d", count);
    else if (count < 9950) std::snprintf(text, sizeof(text), "%.1fK", count / 1000.);
    else if (count < 999500) std::snprintf(text, sizeof(text), "%.0fK", count / 1000.);
    else std::snprintf(text, sizeof(text), "%.1fM", count / 1000000.);
    return text;
}

bool allowedHost(std::string_view name)
{
    const auto plain = lower(std::string(name));
    return plain == "modifyapp.com" || plain.ends_with(".modifyapp.com");
}

std::string searchPath(std::string_view query, int sort, int page)
{
    constexpr char hex[] = "0123456789ABCDEF";
    std::string text;
    for (const char c : query) {
        const auto byte = static_cast<unsigned char>(c);
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) text += c;
        else { text += '%'; text += hex[byte >> 4]; text += hex[byte & 15]; }
    }
    return "/api/v2/games/rocket-league/mods?type=map&category=playable&sort=" + std::string(sortKeys[std::clamp(sort, 0, sortCount - 1)])
        + "&pageSize=" + std::to_string(pageSize) + "&page=" + std::to_string(std::max(1, page)) + (text.empty() ? "" : "&q=" + text);
}

Page readPage(std::string_view text)
{
    Page page;
    const auto json = readJson(text);
    if (!json || !(*json)["items"].is<std::vector<Json>>()) return page;
    page.ok = true;
    page.total = std::max(0, (*json)["total"].number());
    for (const auto& row : (*json)["items"].items()) {
        if (row["contentType"].text() != "map" || row["isNsfw"].truth()) continue;
        Map map;
        fillMap(row, map);
        if (downloadableId(map.id) && !map.name.empty()) page.maps.push_back(std::move(map));
    }
    return page;
}

bool readDetails(std::string_view text, Map& map)
{
    const auto json = readJson(text);
    if (!json || (*json)["publicId"].text() != map.id || (*json)["contentType"].text() != "map") return false;
    fillMap(*json, map);
    std::string newest;
    map.file.clear();
    for (const auto& release : (*json)["releases"].items()) {
        const auto date = release["submittedAt"].text();
        if (!map.file.empty() && date <= newest) continue;
        for (const auto& file : release["files"].items()) {
            const auto path = file["downloadUrl"].text();
            const auto bytes = file["sizeBytes"].real();
            if (!lower(file["fileName"].text()).ends_with(".zip") || !filePath(path)
                || bytes <= 0 || bytes > static_cast<double>(largestDownload)) continue;
            map.file = path;
            map.bytes = static_cast<std::uint64_t>(bytes);
            newest = date;
            break;
        }
    }
    map.detailed = true;
    return !map.name.empty();
}

fs::path findPackage(const fs::path& folder)
{
    std::error_code error;
    fs::path best;
    std::uintmax_t size = 0;
    bool udk = false;
    for (fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, error), end; !error && at != end; at.increment(error)) {
        if (at.depth() >= 2) at.disable_recursion_pending();
        std::error_code skip;
        if (!at->is_regular_file(skip) || !isMapFile(at->path())) continue;
        const bool isUdk = lower(utf8(at->path().extension())) == ".udk";
        const auto bytes = at->file_size(skip);
        if (best.empty() || (isUdk && !udk) || (isUdk == udk && bytes > size)) {
            best = at->path();
            size = bytes;
            udk = isUdk;
        }
    }
    return best;
}

bool looksLikeMap(const fs::path& package)
{
    std::array<unsigned char, 4> front{};
    std::ifstream in(package, std::ios::binary);
    return in.read(reinterpret_cast<char*>(front.data()), 4) && front == std::array<unsigned char, 4>{0xC1, 0x83, 0x2A, 0x9E};
}

std::string safeFileName(std::string_view name)
{
    if (const auto slash = name.find_last_of("/\\:"); slash != std::string_view::npos) name.remove_prefix(slash + 1);
    std::string out;
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        out += byte < ' ' || byte > '~' || std::string_view("<>:\"|?*';").find(c) != std::string_view::npos ? '_' : c;
    }
    while (!out.empty() && (out.front() == '.' || out.front() == ' ')) out.erase(0, 1);
    const auto dot = out.rfind('.');
    if (dot == std::string::npos || dot == 0 || out.size() > 120) return {};
    const auto extension = lower(out.substr(dot));
    if (extension != ".udk" && extension != ".upk" && extension != ".u" && extension != ".jpg" && extension != ".jpeg" && extension != ".png")
        return {};
    // Windows keeps these names for devices, whatever follows the dot.
    const auto stem = lower(out.substr(0, out.find('.')));
    for (const char* device : {"con", "prn", "aux", "nul"}) if (stem == device) return {};
    if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt"))) return {};
    return out;
}

std::string unpack(const fs::path& zip, const fs::path& folder, const std::atomic<bool>& cancel)
{
    static constexpr const char* damaged = "This map's file is damaged.";
    std::error_code error;
    std::ifstream in(zip, std::ios::binary);
    const auto length = fs::file_size(zip, error);
    if (!in || error) return damaged;
    mz_zip_archive archive{};
    archive.m_pIO_opaque = &in;
    archive.m_pRead = [](void* opaque, mz_uint64 at, void* buffer, std::size_t size) -> std::size_t {
        auto& file = *static_cast<std::ifstream*>(opaque);
        file.clear();
        file.seekg(static_cast<std::streamoff>(at));
        file.read(static_cast<char*>(buffer), static_cast<std::streamsize>(size));
        return static_cast<std::size_t>(file.gcount());
    };
    if (!mz_zip_reader_init(&archive, length, 0)) return damaged;
    struct Close { mz_zip_archive& zip; ~Close() { mz_zip_reader_end(&zip); } } close{archive};
    struct Entry { mz_uint index; std::string name; std::uint64_t bytes; };
    std::vector<Entry> entries;
    std::uint64_t total = 0;
    bool hasMap = false;
    const auto count = mz_zip_reader_get_num_files(&archive);
    if (count > 5000) return damaged;
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&archive, i, &stat)) return damaged;
        if (stat.m_is_directory) continue;
        auto name = safeFileName(stat.m_filename);
        if (name.empty() || std::ranges::any_of(entries, [&](const auto& entry) { return lower(entry.name) == lower(name); })) continue;
        if (!stat.m_is_supported) return damaged;
        if (stat.m_uncomp_size > largestMap || total + stat.m_uncomp_size > largestMap) return "This map is too large.";
        total += stat.m_uncomp_size;
        hasMap |= isMapFile(name);
        entries.push_back({i, std::move(name), stat.m_uncomp_size});
    }
    if (!hasMap) return "This download has no map in it.";
    if (const auto space = fs::space(folder, error); !error && space.available < total + (256ull << 20)) return "Not enough disk space.";
    struct Out { std::ofstream file; const std::atomic<bool>& cancel; };
    for (const auto& entry : entries) {
        Out out{std::ofstream(folder / entry.name, std::ios::binary | std::ios::trunc), cancel};
        const bool done = out.file && mz_zip_reader_extract_to_callback(&archive, entry.index,
            [](void* opaque, mz_uint64, const void* data, std::size_t size) -> std::size_t {
                auto& to = *static_cast<Out*>(opaque);
                if (to.cancel || !to.file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) return 0;
                return size;
            }, &out, 0);
        out.file.close();
        if (cancel) return "Canceled.";
        if (!done || !out.file) return out.file ? damaged : "The map could not be saved.";
    }
    const auto package = findPackage(folder);
    return package.empty() || !looksLikeMap(package) ? damaged : "";
}

Fetch httpsFetch() { return fetchHttps; }

const Map* Snapshot::onDisk(std::string_view id) const
{
    const auto found = std::ranges::find(installed, id, &Map::id);
    return found == installed.end() ? nullptr : &*found;
}

const Map* Snapshot::find(std::string_view id) const
{
    if (const auto* map = onDisk(id)) return map;
    for (const auto* list : {&results, &named})
        if (const auto found = std::ranges::find(*list, id, &Map::id); found != list->end()) return &*found;
    return nullptr;
}

std::string choose(std::string_view pick, const std::vector<std::string>& favorites, const Snapshot& maps)
{
    if (!pick.empty() && pick != randomFavorite) return maps.onDisk(pick) ? std::string(pick) : std::string{};
    std::vector<std::string> eligible;
    for (const auto& map : maps.installed)
        if (pick.empty() || std::ranges::find(favorites, map.id) != favorites.end()) eligible.push_back(map.id);
    if (eligible.empty()) return {};
    thread_local std::mt19937 generator{std::random_device{}()};
    return eligible[std::uniform_int_distribution<std::size_t>{0, eligible.size() - 1}(generator)];
}

Service::Service(fs::path folder, std::vector<fs::path> others, Fetch fetch)
    : folder_(std::move(folder)), others_(std::move(others)), fetch_(std::move(fetch)), shown_(std::make_shared<Snapshot>())
{
    workers_[0] = std::thread([this] {
        // What a crash or a closed game left half done.
        std::error_code error;
        std::vector<fs::path> left;
        for (const auto& entry : fs::directory_iterator(folder_, error))
            if (entry.path().filename().wstring().starts_with(L".part-")) left.push_back(entry.path());
        for (const auto& path : left) fs::remove_all(path, error);
        scan();
        {
            std::lock_guard lock(mutex_);
            cleaned_ = true;
        }
        wake_.notify_all();
        transferLoop();
    });
    for (std::size_t i = 1; i < workers_.size(); ++i)
        workers_[i] = std::thread([this] { transferLoop(); });
    browse_ = std::thread([this] { browseLoop(); });
    picture_ = std::thread([this] { pictureLoop(); });
}

Service::~Service()
{
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        for (auto& entry : cancellations_) entry.second = true;
    }
    wake_.notify_all();
    for (auto& worker : workers_) worker.join();
    for (auto* thread : {&browse_, &picture_}) if (thread->joinable()) thread->join();
}

std::shared_ptr<const Snapshot> Service::snapshot() const
{
    std::lock_guard lock(mutex_);
    return shown_;
}

void Service::publish() { shown_ = std::make_shared<Snapshot>(state_); }

void Service::search(const std::string& query, int sort)
{
    {
        std::lock_guard lock(mutex_);
        if (searched_ && query == query_ && sort == sort_) return;
        searched_ = true;
        query_ = query;
        sort_ = sort;
        ++generation_;
        std::erase_if(jobs_, [](const Job& job) { return job.kind == Job::Kind::page; });
        jobs_.push_back({Job::Kind::page, {}, 1, generation_});
        state_.browse = Browse::loading;
        state_.results.clear();
        state_.total = 0;
        publish();
    }
    wake_.notify_all();
}

void Service::retrySearch()
{
    std::string query;
    int sort;
    {
        std::lock_guard lock(mutex_);
        if (state_.browse != Browse::offline && state_.browse != Browse::busy) return;
        query = query_;
        sort = sort_;
        searched_ = false;
        detailsAsked_.clear();
        picturesAsked_.clear();
    }
    search(query, sort);
}

void Service::more()
{
    {
        std::lock_guard lock(mutex_);
        if (state_.browse != Browse::ready || !state_.more()) return;
        state_.browse = Browse::loading;
        jobs_.push_back({Job::Kind::page, {}, page_ + 1, generation_});
        publish();
    }
    wake_.notify_all();
}

void Service::details(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        const auto* map = state_.find(id);
        if (!downloadableId(id) || (map && map->detailed) || !detailsAsked_.insert(id).second) return;
        // Only the map the player is on now matters.
        std::erase_if(jobs_, [&](const Job& job) {
            if (job.kind != Job::Kind::details) return false;
            detailsAsked_.erase(job.id);
            return true;
        });
        jobs_.push_back({Job::Kind::details, id});
    }
    wake_.notify_all();
}

// At most so many requests a minute, and none while the server has asked for quiet.
bool Service::waitTurn(std::unique_lock<std::mutex>& lock, const std::atomic<bool>& cancel)
{
    for (;;) {
        if (stopping_ || cancel) return false;
        const auto now = std::chrono::steady_clock::now();
        while (!recent_.empty() && now - recent_.front() > std::chrono::minutes(1)) recent_.pop_front();
        if (now < quietUntil_) return false;
        if (static_cast<int>(recent_.size()) < requestsAMinute) break;
        wake_.wait_until(lock, recent_.front() + std::chrono::milliseconds(60100));
    }
    recent_.push_back(std::chrono::steady_clock::now());
    return true;
}

void Service::browseLoop()
{
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
        if (stopping_) return;
        const auto job = jobs_.front();
        jobs_.pop_front();
        if (job.kind == Job::Kind::page && job.generation != generation_) continue;
        if (!waitTurn(lock, stopping_)) {
            if (job.kind == Job::Kind::page && job.generation == generation_) { state_.browse = Browse::busy; publish(); }
            else detailsAsked_.erase(job.id);
            continue;
        }
        const auto path = job.kind == Job::Kind::page ? searchPath(query_, sort_, job.page) : "/api/v2/mods/" + job.id;
        lock.unlock();
        const auto answer = fetch_(path, {}, stopping_, {});
        lock.lock();
        if (stopping_) return;
        if (answer.status == 429 || answer.status == 503)
            quietUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(std::clamp(answer.retryAfter, 5, 900));
        if (job.kind == Job::Kind::details) {
            Map map;
            map.id = job.id;
            if (answer.status == 200 && readDetails(answer.body, map)) {
                const auto found = std::ranges::find(state_.results, job.id, &Map::id);
                if (found != state_.results.end()) *found = map;
                const auto installed = std::ranges::find(state_.installed, job.id, &Map::id);
                if (installed != state_.installed.end()) {
                    installed->summary = map.summary;
                    installed->detailed = true;
                } else if (found == state_.results.end()) state_.named.push_back(map);
            } else if (!state_.onDisk(job.id)) detailsAsked_.erase(job.id);
            publish();
            continue;
        }
        if (job.generation != generation_) continue;
        auto page = answer.status == 200 ? readPage(answer.body) : Page{};
        if (!page.ok) {
            state_.browse = answer.status == 429 || answer.status == 503 ? Browse::busy : Browse::offline;
        } else {
            page_ = job.page;
            for (auto& map : page.maps)
                if (std::ranges::find(state_.results, map.id, &Map::id) == state_.results.end()) state_.results.push_back(std::move(map));
            // Hidden and repeated rows would otherwise leave the count short of the total for good.
            state_.total = page.maps.empty() || job.page * pageSize >= page.total
                ? static_cast<int>(state_.results.size()) : page.total;
            state_.browse = Browse::ready;
        }
        publish();
    }
}

void Service::download(const std::string& id)
{
    {
        std::lock_guard lock(mutex_);
        if (!downloadableId(id) || state_.onDisk(id) || cancellations_.contains(id)) return;
        cancellations_.try_emplace(id, false);
        wanted_.push_back(id);
        state_.transfers[id] = Progress{Transfer::waiting};
        publish();
    }
    wake_.notify_all();
}

void Service::cancel(const std::string& id)
{
    std::lock_guard lock(mutex_);
    if (std::erase(wanted_, id)) {
        cancellations_.erase(id);
        state_.transfers.erase(id);
        publish();
    } else if (const auto it = cancellations_.find(id); it != cancellations_.end()) {
        it->second = true;
        wake_.notify_all();
    }
}

void Service::dismissProblem(const std::string& id)
{
    std::lock_guard lock(mutex_);
    if (state_.progress(id).transfer != Transfer::failed) return;
    state_.transfers.erase(id);
    publish();
}

void Service::transferLoop()
{
    for (;;) {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return stopping_ || (cleaned_ && !wanted_.empty()); });
        if (stopping_) return;
        const auto id = std::move(wanted_.front());
        wanted_.pop_front();
        const auto& cancel = cancellations_.at(id);
        lock.unlock();
        runTransfer(id, cancel);
    }
}

void Service::runTransfer(const std::string& id, const std::atomic<bool>& cancel)
{
    const auto part = folder_ / fromUtf8(".part-" + id);
    std::error_code error;
    const auto finish = [&](const std::string& problem, bool installed = false) {
        fs::remove_all(part, error);
        if (installed) scan();
        std::lock_guard lock(mutex_);
        if (problem.empty() || cancel) state_.transfers.erase(id);
        else state_.transfers[id] = Progress{Transfer::failed, problem};
        cancellations_.erase(id);
        publish();
    };
    static constexpr const char* unreachable = "Download failed. Check your connection.";
    static constexpr const char* busy = "ModifyApp is busy. Try again in a few minutes.";
    // The page is read again right before the download, so the newest file is the one that is fetched.
    Map map;
    map.id = id;
    {
        std::unique_lock lock(mutex_);
        if (!waitTurn(lock, cancel)) { lock.unlock(); return finish(busy); }
    }
    auto answer = fetch_("/api/v2/mods/" + id, {}, cancel, {});
    if (cancel) return finish("");
    const auto limited = [&](const Answer& got) {
        if (got.status != 429 && got.status != 503) return false;
        std::lock_guard lock(mutex_);
        quietUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(std::clamp(got.retryAfter, 5, 900));
        return true;
    };
    if (limited(answer)) return finish(busy);
    if (answer.status == 404) return finish("This map is no longer available.");
    if (answer.status != 200) return finish(unreachable);
    if (!readDetails(answer.body, map) || map.file.empty()) return finish("This map can't be downloaded.");
    fs::remove_all(part, error);
    fs::create_directories(part / "map", error);
    if (error) return finish("The map could not be saved.");
    if (const auto space = fs::space(folder_, error); !error && space.available < map.bytes * 3) return finish("Not enough disk space.");
    const auto zip = part / "map.zip";
    {
        std::lock_guard lock(mutex_);
        state_.transfers.at(id).transfer = Transfer::downloading;
        state_.transfers.at(id).size = map.bytes;
        publish();
    }
    bool saved = true;
    // A bad connection can trickle indefinitely without hitting a receive timeout.
    // Give a slow connection one fresh session. Resume only with a strong validator.
    Resume resume;
    std::ofstream out(zip, std::ios::binary | std::ios::trunc);
    std::uint64_t done = 0, expected = map.bytes;
    const auto restart = [&] {
        out.close();
        if (!out) return saved = false;
        out.open(zip, std::ios::binary | std::ios::trunc);
        done = 0;
        return saved = out.good();
    };
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto window = std::chrono::steady_clock::now(), shown = window;
        auto previous = done;
        answer = fetch_(map.file, [&](const char* data, std::size_t size, std::uint64_t total) {
            if (total) expected = total;
            if (!data) return restart();
            done += size;
            if (done > largestDownload || !out.write(data, static_cast<std::streamsize>(size))) return saved = false;
            const auto now = std::chrono::steady_clock::now();
            if (!attempt && now - window >= std::chrono::seconds(8)) {
                if (done - previous < 512 * 1024 && expected > done + 1024 * 1024) return false;
                window = now;
                previous = done;
            }
            if (now - shown > std::chrono::milliseconds(80)) {
                shown = now;
                std::lock_guard lock(mutex_);
                auto& job = state_.transfers.at(id);
                job.done = done;
                job.size = expected;
                publish();
            }
            return true;
        }, cancel, resume);
        if (attempt || cancel || !saved || answer.status != 0) break;
        if (done && done < expected && !answer.etag.empty()) resume = {done, expected, answer.etag};
        else if (!restart()) break;
        std::unique_lock lock(mutex_);
        if (!waitTurn(lock, cancel)) { lock.unlock(); out.close(); return finish(busy); }
        state_.transfers.at(id).done = done;
        publish();
    }
    out.close();
    saved = saved && out;
    if (cancel) return finish("");
    if (!saved) return finish("The map could not be saved.");
    if (limited(answer)) return finish(busy);
    if (answer.status != 200) return finish(unreachable);
    {
        std::lock_guard lock(mutex_);
        state_.transfers.at(id).transfer = Transfer::installing;
        publish();
    }
    if (const auto problem = unpack(zip, part / "map", cancel); !problem.empty() || cancel) return finish(problem);
    writeRecord(part / "map", map);
    fs::remove_all(folder_ / fromUtf8(id), error);
    fs::rename(part / "map", folder_ / fromUtf8(id), error);
    finish(error ? "The map could not be saved." : "", !error);
}

void Service::rescan() { scan(); }

void Service::scan()
{
    std::lock_guard serialize(scanMutex_);
    std::vector<Map> found;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder_, error)) {
        std::error_code skip;
        Map map;
        map.id = utf8(entry.path().filename());
        if (!entry.is_directory(skip) || !downloadableId(map.id) || !readRecord(entry.path(), map)) continue;
        map.package = findPackage(entry.path());
        if (map.package.empty()) continue;
        map.installed = map.removable = true;
        found.push_back(std::move(map));
    }
    std::set<std::string> seen;
    for (const auto& root : others_) {
        std::error_code failed;
        for (const auto& entry : fs::directory_iterator(root, failed)) {
            std::error_code skip;
            const bool folder = entry.is_directory(skip);
            if (!folder && !(entry.is_regular_file(skip) && isMapFile(entry.path()))) continue;
            const auto stem = lower(utf8(entry.path().stem()));
            if (stem == "acplugin" || stem == "labs_utopia_p") continue; // Kept there by other tools.
            Map map;
            map.package = folder ? findPackage(entry.path()) : entry.path();
            if (map.package.empty() || !looksLikeMap(map.package) || !seen.insert(lower(utf8(map.package.lexically_normal()))).second) continue;
            // Steam names its folders with numbers, which say nothing.
            auto name = utf8(folder ? entry.path().filename() : entry.path().stem());
            if (name.find_first_not_of("0123456789") == std::string::npos) name = utf8(map.package.stem());
            std::ranges::replace(name, '_', ' ');
            map.name = oneLine(name);
            map.id = localId(map.package);
            map.bytes = fs::file_size(map.package, skip);
            map.installed = map.detailed = true;
            found.push_back(std::move(map));
        }
    }
    std::ranges::stable_sort(found, {}, [](const Map& map) { return lower(map.name); });
    std::lock_guard lock(mutex_);
    // Older installs have no summary line. Keep details fetched on selection across rescans.
    for (auto& map : found) {
        if (map.detailed) continue;
        if (const auto* old = state_.onDisk(map.id); old && old->detailed) {
            map.summary = old->summary;
            map.detailed = true;
        }
    }
    state_.installed = std::move(found);
    publish();
}

bool Service::remove(const std::string& id, const fs::path& playing)
{
    {
        std::lock_guard lock(mutex_);
        const auto* map = state_.onDisk(id);
        if (!map || !map->removable || !downloadableId(id) || (!playing.empty() && map->package == playing)) return false;
        pictures_.erase(id);
        picturesAsked_.erase(id);
    }
    // Moved aside first: a map the game still has open then stays whole instead of half deleted.
    std::error_code error;
    const auto aside = folder_ / fromUtf8(".part-" + id);
    fs::remove_all(aside, error);
    fs::rename(folder_ / fromUtf8(id), aside, error);
    if (error) return false;
    fs::remove_all(aside, error);
    scan();
    return true;
}

std::shared_ptr<const Picture> Service::picture(const Map& map)
{
    std::lock_guard lock(mutex_);
    if (const auto found = pictures_.find(map.id); found != pictures_.end()) return found->second;
    if (!picturesAsked_.insert(map.id).second) return {};
    auto source = map.picture;
    if (source.empty() && map.installed) source = utf8(pictureIn(map.package.parent_path()));
    if (source.empty()) return {};
    // The last ones asked for are the ones on screen.
    pictureJobs_.emplace_front(map.id, std::move(source));
    if (pictureJobs_.size() > 48) {
        picturesAsked_.erase(pictureJobs_.back().first);
        pictureJobs_.pop_back();
    }
    wake_.notify_all();
    return {};
}

void Service::forgetPictures()
{
    std::lock_guard lock(mutex_);
    pictures_.clear();
    picturesAsked_.clear();
    pictureJobs_.clear();
}

void Service::pictureLoop()
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        wake_.wait(lock, [this] { return stopping_ || !pictureJobs_.empty(); });
        if (stopping_) break;
        const auto [id, source] = pictureJobs_.front();
        pictureJobs_.pop_front();
        lock.unlock();
        auto picture = loadPicture(id, source);
        lock.lock();
        if (picture) pictures_[id] = std::make_shared<const Picture>(std::move(*picture));
        if (pictures_.size() > picturesKept) {
            const auto old = pictures_.begin()->first == id ? std::next(pictures_.begin()) : pictures_.begin();
            picturesAsked_.erase(old->first);
            pictures_.erase(old);
        }
    }
    lock.unlock();
    if (SUCCEEDED(com)) CoUninitialize();
}

std::optional<Picture> Service::loadPicture(const std::string& key, const std::string& source)
{
    using Microsoft::WRL::ComPtr;
    std::error_code error;
    auto file = fromUtf8(source);
    if (source.starts_with("https://")) {
        // Kept by address, so a new banner is fetched and an old one is not fetched twice.
        const auto store = folder_ / ".pictures";
        file = store / fromUtf8(key + localId(source).substr(5));
        if (!fs::is_regular_file(file, error)) {
            std::string bytes;
            const auto answer = fetch_(source, [&](const char* data, std::size_t size, std::uint64_t) {
                if (bytes.size() + size > 16u * 1024 * 1024) return false;
                bytes.append(data, size);
                return true;
            }, stopping_, {});
            if (answer.status != 200 || bytes.empty()) return {};
            fs::create_directories(store, error);
            auto part = file;
            part += ".part";
            { std::ofstream out(part, std::ios::binary | std::ios::trunc); out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
            fs::rename(part, file, error);
        }
    }
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> rgba;
    UINT width = 0, height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height))
        || !width || !height || width > 16384 || height > 16384) return {};
    IWICBitmapSource* from = frame.Get();
    if (width > pictureWidth) {
        const UINT scaled = std::clamp<UINT>(static_cast<UINT>(static_cast<std::uint64_t>(height) * pictureWidth / width), 1, 2048);
        if (FAILED(factory->CreateBitmapScaler(&scaler))
            || FAILED(scaler->Initialize(frame.Get(), pictureWidth, scaled, WICBitmapInterpolationModeFant))) return {};
        from = scaler.Get();
    }
    if (FAILED(factory->CreateFormatConverter(&rgba)) || FAILED(rgba->Initialize(from, GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) || FAILED(rgba->GetSize(&width, &height))
        || width > pictureWidth || height > 4096) return {};
    Picture picture{static_cast<int>(width), static_cast<int>(height), std::vector<unsigned char>(static_cast<std::size_t>(width) * height * 4)};
    if (FAILED(rgba->CopyPixels(nullptr, width * 4, static_cast<UINT>(picture.rgba.size()), picture.rgba.data()))) return {};
    return picture;
}

} // namespace ascend::workshop
