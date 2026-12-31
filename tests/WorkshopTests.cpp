// Workshop maps: what the server says, what a zip may put on disk, and how the service behaves when either goes wrong.
#include "../src/Workshop.h"
#include "../third_party/miniz/miniz.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

using namespace ascend::workshop;
namespace fs = std::filesystem;

namespace {
int checks = 0;
void check(bool condition, const char* what)
{
    ++checks;
    if (condition) return;
    std::printf("FAILED: %s\n", what);
    std::exit(1);
}

const std::string mapBytes = std::string("\xC1\x83\x2A\x9E", 4) + std::string(4000, 'm');

std::string zipOf(std::initializer_list<std::pair<const char*, std::string>> files)
{
    mz_zip_archive zip{};
    mz_zip_writer_init_heap(&zip, 0, 0);
    for (const auto& [name, bytes] : files) mz_zip_writer_add_mem(&zip, name, bytes.data(), bytes.size(), MZ_BEST_SPEED);
    void* data = nullptr;
    std::size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&zip, &data, &size);
    std::string out(static_cast<char*>(data), size);
    mz_free(data);
    mz_zip_writer_end(&zip);
    return out;
}

void write(const fs::path& path, const std::string& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

template <class Condition> bool within(Condition condition, int milliseconds = 5000)
{
    for (int waited = 0; waited < milliseconds; waited += 5) {
        if (condition()) return true;
        Sleep(5);
    }
    return condition();
}

std::string row(const std::string& id, const std::string& name, const char* more = "")
{
    return "{\"publicId\":\"" + id + "\",\"name\":\"" + name + "\",\"contentType\":\"map\",\"owner\":{\"name\":\"Uploader\"},\"downloadCount\":6712" + more + "}";
}
std::string pageOf(const std::string& rows, int total) { return "{\"items\":[" + rows + "],\"total\":" + std::to_string(total) + "}"; }
std::string pageFor(const std::string& id, const std::string& name)
{
    return "{\"publicId\":\"" + id + "\",\"name\":\"" + name + "\",\"contentType\":\"map\",\"creditName\":\"Maker\",\"summary\":\"Fly through ten gates.\",\"releases\":["
        "{\"submittedAt\":\"2025-01-01\",\"files\":[{\"fileName\":\"old.zip\",\"sizeBytes\":10,\"downloadUrl\":\"/api/v2/files/old1/download\"}]},"
        "{\"submittedAt\":\"2026-01-01\",\"files\":[{\"fileName\":\"readme.txt\",\"sizeBytes\":10,\"downloadUrl\":\"/api/v2/files/txt1/download\"},"
        "{\"fileName\":\"New.ZIP\",\"sizeBytes\":5000,\"downloadUrl\":\"/api/v2/files/new1/download\"}]}]}";
}

void readsAnswers()
{
    const auto page = readPage(pageOf(row("abc123", "Dribble 2") + "," + row("zzz999", "Hidden", ",\"isNsfw\":true") + ","
        + row("../evil", "Bad id") + "," + row("def456", "Rings", ",\"creditName\":\"dmc\""), 90));
    check(page.ok && page.total == 90 && page.maps.size() == 2, "adult maps and odd ids are left out");
    check(page.maps[0].author == "Uploader" && page.maps[1].author == "dmc", "the credited creator comes before the uploader");
    check(!readPage("<html>").ok && !readPage("{}").ok && readPage(pageOf("", 0)).ok, "only a real answer counts as one");
    Map map;
    map.id = "abc123";
    check(readDetails(pageFor("abc123", "Dribble 2"), map) && map.file == "/api/v2/files/new1/download" && map.bytes == 5000, "the newest zip is the one");
    check(!readDetails(pageFor("other1", "Other"), map), "another map's page is refused");
    Map off;
    off.id = "abc123";
    check(readDetails("{\"publicId\":\"abc123\",\"name\":\"X\",\"contentType\":\"map\",\"releases\":[{\"submittedAt\":\"1\",\"files\":[{\"fileName\":\"a.zip\","
        "\"sizeBytes\":5,\"downloadUrl\":\"https://elsewhere.example/a.zip\"}]}]}", off) && off.file.empty(), "a file somewhere else is not offered");
    check(searchPath("a b&c", 0, 2).ends_with("&page=2&q=a%20b%26c"), "a search can't add its own parameters");
    check(allowedHost("cdn.modifyapp.com") && allowedHost("modifyapp.com") && !allowedHost("modifyapp.com.evil.net") && !allowedHost("notmodifyapp.com"), "only ModifyApp's servers");
    check(validId("local-0123abcd") && validId("abc123") && !validId("") && !validId("local-") && !validId("a/b") && !validId("ABC"), "ids");
    check(sizeText(74ull << 20) == "74 MB" && sizeText(10) == "1 MB" && sizeText(1536ull << 20) == "1.5 GB", "sizes");
    check(countText(940) == "940" && countText(6712) == "6.7K" && countText(100400) == "100K" && countText(1200000) == "1.2M", "counts");
}

void unpacksSafely(const fs::path& root)
{
    check(safeFileName("1843/n.udk") == "n.udk" && safeFileName("..\\..\\Windows\\a.upk") == "a.upk", "folders are dropped");
    check(safeFileName("run.exe").empty() && safeFileName("a.dll").empty() && safeFileName("con.udk").empty() && safeFileName(".udk").empty(), "only a map's own files");
    std::atomic<bool> no{false}, yes{true};
    const auto attempt = [&](const char* name, const std::string& bytes, const std::atomic<bool>& cancel) {
        const auto folder = root / name;
        fs::create_directories(folder);
        write(root / (std::string(name) + ".zip"), bytes);
        return unpack(root / (std::string(name) + ".zip"), folder, cancel);
    };
    check(attempt("good", zipOf({{"1/../../../n.udk", mapBytes}, {"1/setup.exe", "MZ"}, {"preview.jpg", "x"}}), no).empty(), "a good map unpacks");
    check(fs::exists(root / "good/n.udk") && !fs::exists(root / "good/setup.exe") && !fs::exists(root.parent_path() / "n.udk"), "and stays in its folder");
    check(!attempt("empty", zipOf({{"readme.txt", "hi"}}), no).empty(), "no map");
    check(!attempt("fake", zipOf({{"n.udk", std::string(5000, 'x')}}), no).empty(), "not really a map");
    check(!attempt("text", "this is not a zip", no).empty(), "not a zip");
    auto cut = zipOf({{"n.udk", mapBytes}});
    cut.resize(cut.size() / 2);
    check(!attempt("cut", cut, no).empty(), "cut short");
    auto broken = zipOf({{"n.udk", mapBytes}});
    broken[60] ^= 0x55;
    check(!attempt("broken", broken, no).empty(), "changed on the way");
    check(!attempt("stopped", zipOf({{"n.udk", mapBytes}}), yes).empty(), "canceled");
    write(root / "pick/a.upk", mapBytes + mapBytes);
    write(root / "pick/sub/b.udk", mapBytes);
    check(findPackage(root / "pick").filename() == "b.udk", "a .udk comes first");
}

void runsTheService(const fs::path& root)
{
    const auto maps = root / L"maps \u00e9\u4e2d", mods = root / "mods";
    write(mods / "Some_Arena.upk", mapBytes);
    write(mods / "Labs_Utopia_P.upk", mapBytes); // Not the player's maps: neither is listed.
    write(mods / "acplugin/badge.upk", mapBytes);
    write(mods / "1234567/Dribble_Challenge.udk", mapBytes);
    write(mods / "notes.upk", "text");
    write(maps / ".part-old/map.zip", "left over");
    std::atomic<int> status{200}, asked{0}, files{0};
    std::atomic<bool> hold{false};
    std::string zip = zipOf({{"n.udk", mapBytes}});
    const Fetch fetch = [&](const std::string& path, const Sink& sink, const std::atomic<bool>& cancel, const Resume&) {
        Answer answer;
        answer.status = status;
        answer.retryAfter = 1;
        if (status != 200) return answer;
        if (path.find("/games/") != std::string::npos) {
            ++asked;
            answer.body = path.find("page=2") != std::string::npos ? pageOf(row("ddd444", "Four"), 25)
                : path.find("q=none") != std::string::npos ? pageOf("", 0)
                : pageOf(row("aaa111", "One") + "," + row("bbb222", "Two") + "," + row("hid999", "Hidden", ",\"isNsfw\":true"), 25);
        } else if (path.starts_with("/api/v2/mods/")) answer.body = pageFor(path.substr(13), "Map " + path.substr(13));
        else {
            ++files;
            for (std::size_t at = 0; at < zip.size(); at += 512) {
                while (hold && !cancel) Sleep(2);
                if (cancel) { answer.cancelled = true; answer.status = 0; return answer; }
                if (!sink(zip.data() + at, std::min<std::size_t>(512, zip.size() - at), zip.size())) { answer.status = 0; return answer; }
            }
        }
        return answer;
    };
    {
        Service service(maps, {mods, root / "missing"}, fetch);
        check(within([&] { return service.snapshot()->installed.size() == 2; }), "maps the game already has are listed");
        check(!fs::exists(maps / ".part-old"), "an interrupted download is cleared");
        const auto own = service.snapshot()->installed[0];
        check(own.name == "Dribble Challenge" && own.id.starts_with("local-") && !own.removable && !service.remove(own.id), "and never deleted");
        service.search("", 0);
        check(within([&] { return service.snapshot()->browse == Browse::ready; }) && service.snapshot()->results.size() == 2, "search");
        service.search("", 0);
        service.more();
        check(within([&] { return service.snapshot()->results.size() == 3; }) && !service.snapshot()->more(), "the next page is added once");
        check(asked == 2, "the same search isn't sent twice");
        service.details("aaa111");
        check(within([&] { const auto* map = service.snapshot()->find("aaa111"); return map && map->detailed; }), "details");
        service.details("shared1");
        check(within([&] { return service.snapshot()->find("shared1") != nullptr; }) && service.snapshot()->results.size() == 3, "a map from someone's warmup can be named");

        hold = true;
        service.download("aaa111");
        check(within([&] { return service.snapshot()->progress("aaa111").transfer == Transfer::downloading; }), "downloading");
        service.download("bbb222");
        service.download("bbb222");
        service.download("ccc333");
        service.download("ddd444");
        check(within([&] { return files == 3; }) && service.snapshot()->progress("ddd444").transfer == Transfer::waiting,
              "three independent transfers, no duplicates, fourth queued");
        service.cancel("ddd444");
        service.cancel("aaa111");
        check(within([&] { return !service.snapshot()->progress("aaa111").active(); })
              && service.snapshot()->progress("bbb222").active() && !service.snapshot()->onDisk("aaa111"), "cancel only one");
        service.cancel("bbb222");
        service.cancel("ccc333");
        check(within([&] { return service.snapshot()->transfers.empty(); }) && files == 3, "queued cancellation never fetched");
        check(!fs::exists(maps / ".part-aaa111"), "not even a file");
        for (const auto id : {"aaa111", "eee555", "fff666", "ggg777"}) service.download(id);
        check(within([&] { return files == 6; }), "the pool fills again");
        hold = false;
        check(within([&] {
            const auto shot = service.snapshot();
            return shot->transfers.empty() && shot->onDisk("aaa111") && shot->onDisk("eee555")
                && shot->onDisk("fff666") && shot->onDisk("ggg777");
        }), "all concurrent installs and the queued map survive rescans");
        const auto map = *service.snapshot()->onDisk("aaa111");
        check(map.author == "Maker" && map.summary == "Fly through ten gates." && map.removable && map.package.filename() == "n.udk" && fs::exists(map.package), "with its name and creator");
        check(!service.remove("aaa111", map.package), "the map being played stays");
        const auto now = service.snapshot();
        check(choose("aaa111", {}, *now) == "aaa111" && choose("gone99", {}, *now).empty(), "a warmup plays the map it names, or none");
        check(choose(randomFavorite, {"aaa111", "gone99"}, *now) == "aaa111" && choose(randomFavorite, {}, *now).empty(), "a random favorite is one that is here");
        check(!choose("", {}, *now).empty() && choose("", {}, Snapshot{}).empty(), "random is any that is here");

        zip = "broken";
        service.download("bbb222");
        check(within([&] { return service.snapshot()->progress("bbb222").transfer == Transfer::failed; }) && !service.snapshot()->progress("bbb222").problem.empty(), "a damaged map says so");
        zip = zipOf({{"b.upk", mapBytes}});
        service.download("bbb222");
        check(within([&] { return service.snapshot()->onDisk("bbb222") != nullptr; }), "and can be tried again");
        check(service.remove("bbb222") && !fs::exists(maps / "bbb222") && !service.snapshot()->onDisk("bbb222"), "delete");

        service.search("none", 1);
        check(within([&] { return service.snapshot()->browse == Browse::ready; }) && service.snapshot()->results.empty(), "no results");
        status = 0;
        service.search("offline", 1);
        check(within([&] { return service.snapshot()->browse == Browse::offline; }), "offline");
        status = 200;
        service.retrySearch();
        check(within([&] { return service.snapshot()->browse == Browse::ready; }), "back online");
        status = 429;
        service.search("busy", 1);
        check(within([&] { return service.snapshot()->browse == Browse::busy; }), "asked to wait");
        status = 200;
        const int before = asked;
        service.retrySearch();
        check(within([&] { return service.snapshot()->browse == Browse::busy; }) && asked == before, "and nothing is sent until then");
        hold = true;
    }
    write(maps / "old123/ascend-map.txt", "1\nOld track\nMaker\n\n5000\n123\n");
    write(maps / "old123/track.udk", mapBytes);
    Service again(maps, {}, fetch);
    check(within([&] { return again.snapshot()->onDisk("aaa111") != nullptr; }) && again.snapshot()->onDisk("aaa111")->name == "Map aaa111", "still there next time");
    again.details("old123");
    check(within([&] { const auto shot = again.snapshot(); const auto* map = shot->onDisk("old123");
        return map && map->summary == "Fly through ten gates." && map->name == "Old track"; }), "old installs gain summaries");
    again.rescan();
    check(again.snapshot()->onDisk("old123")->detailed, "rescan keeps the summary");
}

void slowConnection(const fs::path& root)
{
    const auto zip = zipOf({{"track.udk", mapBytes}});
    std::atomic<int> attempts{0};
    const Fetch fetch = [&](const std::string& path, const Sink& sink, const std::atomic<bool>&, const Resume& resume) {
        Answer answer;
        if (!sink) {
            answer.status = 200;
            answer.body = pageFor(path.substr(13), "Test");
        } else if (++attempts == 1) {
            Sleep(8050);
            answer.etag = L"\"file1\"";
            if (sink(zip.data(), 12, 8000000)) answer.status = 500;
        } else if (resume.offset == 12 && resume.etag == L"\"file1\"" && resume.total == 8000000) {
            if (sink(zip.data() + 12, zip.size() - 12, zip.size())) answer.status = 200;
        }
        return answer;
    };
    Service service(root, {}, fetch);
    service.download("slow01");
    check(within([&] { return service.snapshot()->onDisk("slow01") != nullptr; }, 13000)
          && attempts == 2, "slow download reconnects once at the exact offset and extracts");
}

// Not part of the tests: one real search, one picture and one real download.
int live(const fs::path& root, const char* id, bool interrupt)
{
    const auto network = httpsFetch();
    std::atomic<bool> resumed{false};
    const Fetch fetch = [&](const std::string& path, const Sink& sink, const std::atomic<bool>& cancel, const Resume& resume) {
        if (!interrupt || !path.starts_with("/api/v2/files/")) return network(path, sink, cancel, resume);
        std::uint64_t seen = 0;
        return network(path, [&](const char* data, std::size_t size, std::uint64_t total) {
            if (resume.offset && data && !seen) resumed = true;
            if (!sink(data, size, total)) return false;
            seen += size;
            return resume.offset || seen < 1024 * 1024;
        }, cancel, resume);
    };
    Service service(root, {}, fetch);
    service.search("dribble", 0);
    if (!within([&] { return service.snapshot()->browse != Browse::loading; }, 20000)) return 1;
    auto shot = service.snapshot();
    std::printf("search %d: %zu of %d\n", static_cast<int>(shot->browse), shot->results.size(), shot->total);
    for (const auto& map : shot->results) std::printf("  %s %s | %s | %s\n", map.id.c_str(), map.name.c_str(), map.author.c_str(), countText(map.downloads).c_str());
    if (shot->results.empty()) return 1;
    std::shared_ptr<const Picture> picture;
    within([&] { return (picture = service.picture(shot->results[0])) != nullptr; }, 20000);
    std::printf("picture %dx%d\n", picture ? picture->width : 0, picture ? picture->height : 0);
    const auto started = GetTickCount64();
    service.download(id);
    std::uint64_t most = 0;
    within([&] { const auto now = service.snapshot(); most = std::max(most, now->progress(id).done); return !now->progress(id).active(); }, 170000);
    shot = service.snapshot();
    const auto* map = shot->onDisk(id);
    std::printf("download %s: %s, %llu bytes seen, %.1f s\n", id, map ? map->package.string().c_str() : shot->progress(id).problem.c_str(), most, (GetTickCount64() - started) / 1000.);
    if (interrupt) std::printf("Resumed partial file: %s\n", resumed ? "yes" : "no");
    return map && picture && (!interrupt || resumed) ? 0 : 1;
}
} // namespace

int main(int count, char** arguments)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (count > 3 && !std::strcmp(arguments[1], "--live")) return live(arguments[2], arguments[3], count > 4 && !std::strcmp(arguments[4], "--interrupt"));
    const auto root = fs::temp_directory_path() / ("ascend-workshop-" + std::to_string(GetCurrentProcessId()));
    readsAnswers();
    unpacksSafely(root / "zips");
    runsTheService(root);
    slowConnection(root / "slow");
    fs::remove_all(root);
    std::printf("%d workshop checks passed\n", checks);
}
