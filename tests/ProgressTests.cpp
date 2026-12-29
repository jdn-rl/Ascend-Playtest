// Results by practice area, naming weaknesses, the weakness benchmark and share codes.
#include "../src/ShareCode.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <set>

using namespace training;
using namespace training::benchmark;

namespace {
int failures = 0;
void check(bool ok, const std::string& what)
{
    if (ok) return;
    ++failures;
    std::cerr << "FAILED: " << what << '\n';
}

void loadPools()
{
    const auto assets = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
    std::ifstream striker(assets / "AscendTraining-packs-066.txt"), aerials(assets / "AerialShots.txt"),
        doubles(assets / "DoubleTapShots.txt");
    const auto goals = loadPackCatalog(striker);
    const auto air = loadPackCatalog(aerials, false, true);
    const auto rebounds = loadPackCatalog(doubles, false, true);
    check(goals && air && rebounds, "The shipped pools load.");
    if (!goals || !air || !rebounds) std::exit(1);
    setPowerPool(*goals);
    setAerialPool(*air);
    setDoubleTapPool(*rebounds);
    // Every shot of the three modes belongs to an area that exists and can be played.
    const auto covers = [](Exercise exercise, const PackCatalog& shots) {
        std::set<std::string> found;
        for (int tier = 0; tier < 3; ++tier)
            for (const auto& shot : shots[tier]) {
                const auto id = areas::areaOf(exercise, shot);
                const int entry = findEntry(id);
                check(entry >= 0 && !shotsFor(entries()[entry], tier).empty(), "A practice shot has an area: " + id);
                found.insert(id);
            }
        return found.size();
    };
    check(covers(Exercise::striker, *goals) == 2, "Striker splits into power shots and redirects.");
    check(covers(Exercise::doubleTaps, *rebounds) == 1, "Double Taps is one area.");
    check(covers(Exercise::aerialShots, *air) >= 5, "Aerial Shots splits by setup.");
}

areas::Area area(const char* id, int tier, int made, int tried, long long from = 1000)
{
    areas::Area result{id, tier, {}};
    for (int i = 0; i < tried; ++i) result.latest.push_back({from + i, i < made});
    return result;
}

void recording()
{
    areas::Log log;
    for (int i = 0; i < 60; ++i) areas::add(log, "redirects", 1, {i, i >= 30});
    areas::add(log, "redirects", 2, {5, true});
    check(log.areas.size() == 2 && log.areas[0].latest.size() == 50 && log.areas[0].latest.front().time == 10,
          "An area keeps its latest 50 and difficulties stay apart.");
    std::stringstream file;
    areas::write(file, log.areas);
    const auto text = file.str();
    const auto back = areas::read(file);
    check(back.areas == log.areas && !back.damaged && !back.readOnly, "Areas survive saving.");

    std::istringstream none, newer("ascend-areas 2\nredirects 1 0\n"), junk("hello\n"),
        partly("ascend-areas 1\nredirects 1 2 5 1 6 0\npower-shots 9 1 5 1\ndouble-tap 0 3 5 1\nredirects 1 0\n");
    check(areas::read(none).areas.empty() && !areas::read(none).damaged, "No file is an empty log.");
    const auto later = areas::read(newer);
    check(later.readOnly && later.areas.empty(), "A newer file is left alone.");
    check(areas::read(junk).damaged, "A file of something else is damaged.");
    const auto some = areas::read(partly);
    check(some.damaged && some.areas.size() == 1 && some.areas[0].latest.size() == 2, "Good lines survive bad ones.");
    for (std::size_t cut = 0; cut < text.size(); cut += 7) {
        std::istringstream shortened(text.substr(0, cut));
        areas::read(shortened); // Never throws or hangs.
    }
}

Run benchmarkRun(const char* id, int tier, int goals, int attempts, long long time)
{
    MechanicResult m{id, {}, goals, attempts, attempts, 0, 30.f};
    m.tier = tier;
    return {time, true, {m}};
}

void ranking()
{
    // Benchmark and practice results add up, newest first, until about 50 are counted.
    const auto both = areaScores({benchmarkRun("redirects", 1, 1, 10, 2000)}, {area("redirects", 1, 10, 20)});
    check(both.size() == 1 && both[0].tried == 30 && both[0].made == 11, "Benchmark and practice add up once each.");
    const auto recent = areaScores({benchmarkRun("redirects", 1, 40, 48, 10), benchmarkRun("redirects", 1, 0, 48, 20),
                                    benchmarkRun("redirects", 1, 2, 10, 30)}, {});
    check(recent[0].tried == 58 && recent[0].made == 2, "Old results drop out.");
    check(areaScores({benchmarkRun("not-a-mechanic", 1, 1, 30, 1)}, {area("gone", 0, 1, 30)}).empty(), "Unknown areas are ignored.");
    check(areaScores({}, {}).empty() && !closest({}), "No data names nothing.");

    check(weakest(areaScores({}, {area("redirects", 1, 0, 19)})).empty(), "19 attempts are too few.");
    check(weakest(areaScores({}, {area("redirects", 1, 0, 20)})).size() == 1, "20 attempts are enough.");
    const auto near = closest(areaScores({}, {area("redirects", 1, 0, 7), area("power-shots", 0, 3, 12)}));
    check(near && near->tried == 12 && near->name() == "Power Shots (Beginner)", "The nearest area is named.");

    const auto ranked = weakest(areaScores({}, {area("redirects", 1, 15, 30), area("power-shots", 0, 5, 25),
        area("double-tap", 2, 10, 20), area("power-shots", 2, 2, 25), area("setup-mid-wall", 1, 20, 20)}));
    check(ranked.size() >= 3 && ranked[0].name().starts_with("Power Shots") && ranked[0].tier == 2, "The lowest rate comes first.");
    check(ranked[1].name().starts_with("Redirects"), "Equal rates put the one with more attempts first.");
    check(std::ranges::count(ranked, ranked[0].entry, &AreaScore::entry) == 1, "A mechanic appears once.");
    const auto plan = planFor(std::span(ranked).first(1), weaknessAttempts);
    check(plan.order() == std::vector{ranked[0].entry} && plan.total() == 25 && plan.tierFor(ranked[0].entry) == 2,
          "Practice This Next plays 25 attempts of that area.");
}

void weaknessBenchmark()
{
    const std::time_t now = 1'797'900'000;
    History history;
    history.plan.barriers[shooting] = {Difficulty::medium};
    std::vector<areas::Area> practice{area("redirects", 1, 5, 30), area("power-shots", 0, 10, 30), area("double-tap", 2, 2, 30),
                                      area(setupEntryId(1).c_str(), 1, 12, 30)};
    auto ranked = weakest(areaScores({}, practice));
    check(ranked.size() == 4, "Four areas are ready.");
    check(buildWeakness(history, ranked, 5, 25, now) == -1 && history.saved.empty(), "Five need five areas.");
    const int first = buildWeakness(history, ranked, 3, 25, now);
    check(first == 0 && history.saved[0].plan.order().size() == 3 && history.saved[0].plan.total() == 75, "Three areas of 25.");
    check(history.saved[0].name.starts_with("Weakness: ") && history.plan.picked().empty(), "It has a dated name, and the builder is untouched.");
    const auto frozen = history.saved[0].plan;
    practice[1] = area("power-shots", 0, 0, 30);
    ranked = weakest(areaScores({}, practice));
    check(sameSetup(history.saved[0].plan, frozen), "New results do not change it.");
    history.plan.barriers[shooting] = {};
    check(sameSetup(history.saved[0].plan, frozen), "Nor do the builder's settings.");
    const int second = buildWeakness(history, ranked, 4, 99, now);
    check(second == 1 && history.saved[1].name == history.saved[0].name + " (2)" && history.last == 1, "A second one gets a number.");
    check(history.saved[1].plan.total() == 4 * maximumAttempts, "Attempts stop at the limit.");

    std::stringstream file;
    writeHistory(file, history);
    History back;
    check(readHistory(file, back) && back.saved.size() == 2 && sameSetup(back.saved[1].plan, history.saved[1].plan)
              && sameAttempts(back.saved[1].plan, history.saved[1].plan), "It survives saving, hidden areas included.");
    while (history.saved.size() < maximumSaved) history.saved.push_back({"x", {}});
    const auto before = history.saved.front().name;
    check(buildWeakness(history, ranked, 3, 25, now) == -1 && history.saved.size() == maximumSaved
              && history.saved.front().name == before, "A full list saves nothing and drops nothing.");
}

WarmupRoutine routine()
{
    WarmupRoutine r{"Before ranked \"2s\" \xc3\xa9"};
    for (int i = 0; i < 6; ++i) {
        r.blocks[i].target = 5 - i;
        r.blocks[i].tier = i % 3;
        r.blocks[i].minutes = i + 1;
        r.blocks[i].barrier = static_cast<Difficulty>(i % 4);
    }
    r.blocks[2].enabled = false;
    r.blocks[2].minutes = 0;
    r.blocks[6].enabled = true;
    r.blocks[6].minutes = 15;
    r.blocks[7].enabled = true;
    r.blocks[7].minutes = 3;
    r.blocks[7].playMode = 1;
    r.blocks[7].tier = 2;
    r.blocks[7].unlimitedBoost = false;
    r.blocks[8].enabled = true;
    r.blocks[8].minutes = 4;
    r.blocks[8].tier = 1;
    r.blocks[9].enabled = true;
    r.blocks[9].minutes = 5;
    r.blocks[9].playMode = 2;
    r.blocks[9].tier = 5;
    return r;
}

// A code whose check value is right but whose contents are not.
std::string forged(share::Kind kind, const std::string& payload) { return share::detail::wrap(kind, payload); }

void warmupCodes()
{
    using share::Problem;
    auto r = routine();
    r.favorite = true;
    const auto code = share::warmupCode(r);
    check(code.starts_with("ASC-W1-") && code.find_first_of(" \n_*") == std::string::npos, "A code is one plain word.");
    WarmupRoutine back;
    check(share::readWarmup(code, back) == Problem::none && back.name == r.name && back.blocks == r.blocks && !back.favorite,
          "A warmup survives sharing, without its favorite mark.");
    {
        auto moved = r;
        for (std::size_t i = 0; i < moved.blocks.size(); ++i)
            moved.blocks[i].position = static_cast<int>(moved.blocks.size() - 1 - i);
        WarmupRoutine read;
        check(share::readWarmup(share::warmupCode(moved), read) == Problem::none && read.blocks == moved.blocks,
              "A dragged order survives sharing.");
        check(training::inRunOrder(read.blocks).front().target == read.blocks.back().target,
              "A warmup plays in its dragged order.");
    }
    auto spaced = "  `" + code.substr(0, 20) + "\r\n " + code.substr(20) + "`\n";
    check(share::readWarmup(spaced, back) == Problem::none, "Line breaks from a chat app do not matter.");

    const WarmupRoutine kept = back;
    for (std::size_t cut = 0; cut < code.size(); ++cut)
        check(share::readWarmup(code.substr(0, cut), back) != Problem::none, "A cut-off code is rejected.");
    std::mt19937 random(7);
    for (int i = 0; i < 4000; ++i) {
        auto bad = code;
        const auto at = random() % bad.size();
        char with = static_cast<char>(33 + random() % 90);
        if (with == '`') with = '!'; // Backquotes are dropped on purpose.
        if (with == bad[at]) continue;
        bad[at] = with;
        check(share::readWarmup(bad, back) != Problem::none, "A changed code is rejected: " + bad);
    }
    check(back == kept, "A rejected code changes nothing.");
    std::string noise;
    for (int i = 0; i < 2000; ++i) {
        noise = "ASC-W1-";
        for (int n = random() % 80; n-- > 0;) noise += static_cast<char>(random() % 256);
        share::readWarmup(noise, back);
        share::Benchmark shared;
        std::string payload;
        for (int n = random() % 80; n-- > 0;) payload += static_cast<char>(random() % 256);
        check(share::readBenchmark(forged(share::Kind::benchmark, payload), shared) != Problem::none, "Random contents are rejected.");
    }
    check(share::readWarmup("hello", back) == Problem::notACode && share::readWarmup("", back) == Problem::notACode
              && share::readWarmup(std::string(100000, 'A'), back) == Problem::notACode, "Other text is not a code.");
    check(share::readWarmup("ASC-W2-AAAA-00000000", back) == Problem::newer, "A newer code says so.");
    check(share::readWarmup("ASC-B1-AAAA-00000000", back) == Problem::otherKind, "A Benchmark code says so.");
    const std::string rest = " 1 0 2 1 1 1 0 1 0 0 2 0 2 1 1 1 0 1 0 0 3 0 2 1 1 1 0 1 0 0 4 0 2 1 1 1 0 1 0 0 5 0 2 1 1 1 0 1 0 0 6 0 0 0 1 1 0 0 1 0";
    check(share::readWarmup(forged(share::Kind::warmup, "\"a\" 0 0 2 1 1 1 0 1 0 0" + rest), back) == Problem::none, "The hand-written code is good.");
    check(share::readWarmup(forged(share::Kind::warmup, "\"a\" 0 0 2 1 1 1 0 1 3 0" + rest), back) == Problem::none
              && back.blocks[0].movingBarrier == training::MovingBarrierMode::target, "A warmup code carries Goal Target.");
    for (const char* bad : {"\"a\" 6 0 2 1 1 1 0 1 0 0", "\"a\" 0 3 2 1 1 1 0 1 0 0", "\"a\" 0 0 16 1 1 1 0 1 0 0", "\"a\" 0 0 -1 1 1 1 0 1 0 0",
             "\"a\" 0 0 2 1 1 1 0 4 0 0", "\"a\" 0 0 2 1 1 1 0 1 4 0", "\"a\" 0 0 2 1 1 1 0 1 0 4", "\"\" 0 0 2 1 1 1 0 1 0 0",
             "\"a\nb\" 0 0 2 1 1 1 0 1 0 0"})
        check(share::readWarmup(forged(share::Kind::warmup, bad + rest), back) == Problem::damaged, "A value out of range is rejected.");
    check(share::readWarmup(forged(share::Kind::warmup, "\"a\" 0 0 2 1 1 1 0 1 0 0" + rest + " 9"), back) == Problem::damaged, "Extra values are rejected.");

    // A Workshop block carries its map, unless the map is only on the sender's PC. Without one the code reads as before Workshop.
    auto aim = r;
    auto& aimBlock = aim.blocks[training::aimWarmupTarget];
    aimBlock.enabled = true;
    aimBlock.minutes = 3;
    aimBlock.tier = 2;
    aimBlock.playMode = 1;
    aimBlock.allowBounces = false;
    check(share::readWarmup(share::warmupCode(aim), back) == Problem::none && back.blocks == aim.blocks,
          "A Wall warmup keeps difficulty and bounce rules without needing Workshop.");
    auto maps = r;
    auto& workshop = maps.blocks[training::workshopWarmupTarget];
    workshop.enabled = true;
    workshop.minutes = 4;
    for (const char* map : {"dy2x64j6", "*", ""}) {
        workshop.setMap(map);
        check(share::readWarmup(share::warmupCode(maps), back) == Problem::none && back.blocks == maps.blocks, "A shared warmup keeps its map.");
    }
    workshop.setMap("mods:My Map.udk");
    check(share::readWarmup(share::warmupCode(maps), back) == Problem::none && back.blocks[training::workshopWarmupTarget].enabled
              && back.blocks[training::workshopWarmupTarget].mapId().empty(), "A map of the sender's own becomes any map.");
    const std::string before = " 7 0 0 1 1 0 0 1 0 0 8 0 0 1 1 0 0 1 0 0 9 0 0 1 1 0 0 1 0 0";
    check(share::readWarmup(forged(share::Kind::warmup, "\"a\" 0 0 2 1 1 1 0 1 0 0" + rest + before), back) == Problem::none
              && !back.blocks[training::workshopWarmupTarget].enabled, "A code from before Workshop still works.");
    check(share::readWarmup(forged(share::Kind::warmup, "\"a\" 0 0 2 1 1 1 0 1 0 0" + rest + before + " 10 0 3 1 1 0 0 1 0 0 \"../x\""), back)
              == Problem::damaged, "A map that is no map's name is rejected.");

    std::vector<WarmupRoutine> list{r};
    check(share::addWarmup(list, r) == 1 && list[0] == r && list[1].name == r.name + " (2)" && !list[1].favorite, "Importing adds a copy.");
    while (list.size() < share::maximumRoutines) list.push_back(r);
    check(share::addWarmup(list, r) == -1 && list.size() == share::maximumRoutines, "A full list stays as it is.");
}

void benchmarkCodes()
{
    using share::Problem;
    // The sender has two mechanics of their own, and shares a benchmark that uses the second.
    Custom one{4, "Mine", "", shooting}, two{7, "Pogo \"x\"", "Two lines\nof it", dribbling, "wall"};
    two.resets = 2;
    History sender;
    sender.custom = {one, two};
    setCustomEntries(sender.custom);
    Saved saved{"Weekly", {}, true};
    saved.plan.barriers[shooting] = {Difficulty::hard, MovingBarrierMode::realisticKeeper};
    for (const char* id : {"power-shots", "redirects", "custom-7"}) {
        auto& c = saved.plan.choice(findEntry(id));
        c.selected = true;
        c.attempts = 11;
        c.tier = 2;
    }
    const int hidden = findEntry(setupEntryId(3));
    saved.plan.choice(hidden).selected = true;
    saved.plan.setBarrier(findEntry("redirects"), {Difficulty::easy});
    saved.plan.setBounces(hidden, false);
    const auto code = share::benchmarkCode(saved, sender.custom);
    check(code.starts_with("ASC-B1-"), "A Benchmark code says what it is.");

    // The receiver already has a different mechanic with the same number.
    History mine;
    mine.custom = {{7, "Not that one", "", aerialShots}};
    setCustomEntries(mine.custom);
    mine.saved.push_back({"Weekly", {}});
    mine.plan = {};
    share::Benchmark shared;
    check(share::readBenchmark(code, shared) == Problem::none && shared.picks.size() == 4 && shared.custom.size() == 1
              && share::missing(shared).empty() && share::blocked(mine, shared).empty(), "It reads, with only the mechanic it uses.");
    const int at = share::addBenchmark(mine, shared);
    check(at == 1 && mine.saved[1].name == "Weekly (2)" && !mine.saved[1].favorite && mine.saved[0].plan.picked().empty(), "It is added as a copy.");
    check(mine.custom.size() == 2 && mine.custom[0].name == "Not that one" && mine.custom[1].number == 8
              && mine.custom[1].name == two.name && mine.custom[1].description == two.description, "Its mechanic gets a new number.");
    const auto plan = mine.saved[1].plan;
    const int pogo = findEntry("custom-8"), redirects = findEntry("redirects");
    check(pogo >= 0 && plan.choice(pogo).selected && !plan.choice(findEntry("custom-7")).selected && plan.picked().size() == 4,
          "The benchmark uses the renumbered mechanic.");
    check(plan.barrierFor(redirects) == Barrier{Difficulty::easy} && plan.barrierFor(findEntry("power-shots")) == saved.plan.barriers[shooting]
              && plan.tierFor(redirects) == 2 && plan.choice(redirects).attempts == 11 && !plan.bouncesFor(hidden), "Settings come across.");
    check(share::addBenchmark(mine, shared) == 2 && mine.custom.size() == 2, "Importing again reuses the same mechanic.");
    // And it still saves and loads with everything else.
    std::stringstream file;
    writeHistory(file, mine);
    History back;
    check(readHistory(file, back) && back.saved.size() == 3 && sameSetup(back.saved[1].plan, plan), "It survives saving.");

    auto unknown = shared;
    unknown.picks[0].id = "future-move";
    unknown.picks[0].name = "Future Move";
    check(share::missing(unknown) == std::vector<std::string>{"Future Move"} && share::addBenchmark(mine, unknown) == 3
              && mine.saved[3].plan.picked().size() == 3, "A mechanic this version lacks is named and left out.");
    unknown.custom.clear();
    unknown.picks.resize(1);
    check(share::addBenchmark(mine, unknown) == -1 && mine.saved.size() == 4, "Nothing known means nothing added.");
    while (mine.saved.size() < maximumSaved) mine.saved.push_back({"x", {}});
    const auto customs = mine.custom.size();
    auto other = shared;
    other.custom[0].name = "Another";
    check(share::addBenchmark(mine, other) == -1 && mine.saved.size() == maximumSaved && mine.custom.size() == customs,
          "A full list changes nothing, mechanics included.");
    mine.saved.clear();
    while (mine.custom.size() < share::maximumCustoms) mine.custom.push_back(one);
    check(share::addBenchmark(mine, other) == -1 && mine.saved.empty(), "No room for its mechanic changes nothing.");

    for (std::size_t cut = 0; cut < code.size(); cut += 3)
        check(share::readBenchmark(code.substr(0, cut), shared) != Problem::none, "A cut-off Benchmark code is rejected.");
    const std::string head = "\"a\" 3 0 1 3 0 1 3 0 1 3 0 1 3 0 1 ";
    check(share::readBenchmark(forged(share::Kind::benchmark, head + "0 1 redirects \"R\" 6 1 0 3 0 1"), shared) == Problem::none, "The hand-written one is good.");
    for (const char* bad : {"0 0", "0 1 redirects \"R\" 0 1 0 3 0 1", "0 1 redirects \"R\" 49 1 0 3 0 1", "0 1 redirects \"R\" 6 3 0 3 0 1",
             "0 1 redirects \"R\" 6 1 4 3 0 1", "0 1 redirects \"R\" 6 1 1 9 0 1", "0 1 custom-3 \"R\" 6 1 0 3 0 1", "99 1",
             "0 2 redirects \"R\" 6 1 0 3 0 1 redirects \"R\" 6 1 0 3 0 1", "0 2 redirects \"R\" 6 1 0 3 0 1"})
        check(share::readBenchmark(forged(share::Kind::benchmark, head + bad), shared) == Problem::damaged, std::string("Rejected: ") + bad);
    setCustomEntries({});
}
} // namespace

int main()
{
    loadPools();
    recording();
    ranking();
    weaknessBenchmark();
    warmupCodes();
    benchmarkCodes();
    if (failures) return 1;
    std::cout << "Practice areas, weaknesses and share codes passed.\n";
}
