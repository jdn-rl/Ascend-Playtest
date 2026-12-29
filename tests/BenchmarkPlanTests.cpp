#include "../src/BenchmarkPlan.h"
#include "../src/TestedShots.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

using namespace training::benchmark;
using training::Difficulty;
using ascend::lab::Frame;

namespace {
int failures = 0;
void check(bool ok, const std::string& what)
{
    if (ok) return;
    ++failures;
    std::cerr << "FAILED: " << what << '\n';
}

int entry(const char* id)
{
    const int i = findEntry(id);
    check(i >= 0, std::string("Mechanic exists: ") + id);
    return i < 0 ? 0 : i;
}

// A scripted attempt: the car and ball are wherever the test puts them.
struct Script {
    Tracker tracker;
    Frame f;
    static constexpr float dt = 1.f / 60.f;
    Script(const char* id, bool bounces = true) : tracker(entries()[entry(id)], bounces)
    {
        f.ball = {0.f, 600.f, 93.f};
    }
    void run(int frames = 1) { for (int i = 0; i < frames; ++i) tracker.update(f, dt), f.touching = false; }
    void takeoff(float z = 300.f) { run(3); f.grounded = false; f.position.z = z; run(20); }
    void touch()
    {
        f.ball = {f.position.x, f.position.y + 120.f, f.position.z};
        f.touching = true;
        run(10);
    }
    void reset()
    {
        f.ball = {f.position.x, f.position.y, f.position.z - 20.f};
        f.hasFlip = false;
        run(20);
        f.hasFlip = true;
        run(20);
    }
    void flip(float forward, float side = 0.f)
    {
        f.dodging = true;
        f.dodgeForward = forward;
        f.dodgeSide = side;
        run(3);
    }
    void stopFlip() { f.dodging = false; f.dodgeForward = f.dodgeSide = 0.f; run(20); }
    void backboard()
    {
        f.ball = {0.f, 5000.f, 900.f};
        f.ballVelocity = {0.f, 900.f, 0.f};
        run(2);
        f.ballVelocity = {0.f, -700.f, 0.f};
        run(2);
    }
    void floorBounce()
    {
        f.ball.z = 95.f;
        f.ballVelocity = {0.f, 100.f, -600.f};
        run(2);
        f.ballVelocity = {0.f, 100.f, 400.f};
        run(2);
        f.ball.z = 400.f;
    }
};

// The shipped pools, as the plugin hands them to the catalog.
void loadPools()
{
    const auto assets = std::filesystem::path(__FILE__).parent_path().parent_path() / "assets";
    std::ifstream striker(assets / "AscendTraining-packs-066.txt"), aerials(assets / "AerialShots.txt"),
        doubles(assets / "DoubleTapShots.txt");
    const auto goals = training::loadPackCatalog(striker);
    const auto air = training::loadPackCatalog(aerials, false, true);
    const auto rebounds = training::loadPackCatalog(doubles, false, true);
    check(goals && air && rebounds, "The shipped pools load.");
    if (!goals || !air || !rebounds) return;
    setPowerPool(*goals);
    setAerialPool(*air);
    setDoubleTapPool(*rebounds);
}

void catalog()
{
    loadPools();
    check(std::ranges::count(entries(), false, &Entry::hidden) == 49, "The catalog has the 49 approved mechanics.");
    check(builtinCount == 49 + training::aerialSetupCount, "Each kind of Aerial Shots setup has a hidden one.");
    std::set<std::string> ids, names;
    int last = 0;
    for (const auto& e : entries()) {
        ids.insert(e.id);
        names.insert(e.name);
        check(e.category >= last, "Categories run in menu order: " + e.id);
        last = e.category;
        check(!e.counts.empty() && !e.setup.empty(), "Every mechanic says what it is and what counts: " + e.id);
        for (int tier = 0; tier < (e.tiers ? 3 : 1); ++tier) {
            const auto shots = shotsFor(e, tier);
            check(!shots.empty(), "Every mechanic has setups: " + e.id);
            for (const auto& s : shots)
                check(std::abs(s.car.x) < 4096.f && std::abs(s.car.y) < 5900.f && std::abs(s.ball.x) < 4096.f
                          && std::abs(s.ball.y) < 5900.f && s.ball.z >= 90.f && s.ball.z < 2044.f,
                      "Setups start inside the arena: " + e.id);
        }
    }
    check(ids.size() == entries().size() && names.size() == entries().size(), "Ids and names are unique.");

    const auto& doubleTap = entries()[entry("double-tap")];
    check(doubleTap.tiers && shotsFor(doubleTap, 0).front().packCode + std::to_string(shotsFor(doubleTap, 0).front().sourceRound)
              != shotsFor(doubleTap, 2).front().packCode + std::to_string(shotsFor(doubleTap, 2).front().sourceRound),
          "Double Tap has its own setups for each difficulty.");
    for (const auto& type : setupTypes) {
        Custom made;
        made.number = 9;
        made.name = "Mine";
        made.setup = type.id;
        const auto built = customEntry(made);
        for (int tier = 0; tier < (built.tiers ? 3 : 1); ++tier)
            check(!shotsFor(built, tier).empty(), std::string("Every setup type has setups: ") + type.id);
    }
    check(std::string_view(setupType("gone").id) == "power-shot", "An unknown setup type still has setups.");
    check(!hasBounces(movement) && hasBounces(shooting) && hasBounces(aerialShots) && hasBarrier(dribbling)
              && !hasBarrier(aerialShots), "Section options sit on the approved sections.");

    training::PackCatalog striker;
    const training::PackShot low{{0, 0, 17}, {0, 100, 93}, {}, 0, 0, 0, "AAAA", 1};
    auto redirect = low;
    redirect.packCode = "8D93-C997-0ACD-8416";
    auto high = low;
    high.ball.z = 900.f;
    for (auto& tier : striker) {
        for (int i = 0; i < 12; ++i) {
            tier.push_back(low);
            tier.back().sourceRound = i + 1;
        }
        tier.push_back(redirect), tier.push_back(high);
    }
    setPowerPool(striker);
    std::set<int> rounds;
    for (const auto& s : powerPool()[0]) rounds.insert(s.sourceRound), check(!redirectShot(s), "Power Shots has no redirects.");
    check(powerPool()[0].size() == 12 && rounds.size() == 12, "Every other Striker shot is played once.");
}

void newMechanics()
{
    {
        const auto& e = entries()[entry("sidewall-redirect")];
        check(e.category == aerialShots && e.group == "Reads", "Redirect reads sit in Aerial Shots: sidewall-redirect");
        check(shotsFor(e, 1).size() == 18 && findEntry("corner-redirect") == findEntry("sidewall-redirect"),
              "Corner redirects merged into Sidewall Redirect.");
    }
    for (const char* id : {"air-crossmap", "reset-crossmap-double-pop", "reset-crossmap-triple-pop"}) {
        const auto& e = entries()[entry(id)];
        check(e.category == aerialShots && !e.tiers && e.feed == Feed::aerial && e.aerial == crossmapSetups,
              std::string("Crossmap mechanics are Aerial Shots with their own setups: ") + id);
        check(shotsFor(e, 1).size() >= 5, std::string("Crossmap mechanics play every level's crossmap starts: ") + id);
    }
}

void backboardRule()
{
    for (const char* id : {"power-shots", "redirects", "flick-musty", "pinch-ground", "air-ground", "flip-reset",
                           "reset-musty", "pogo-reset", "ceiling-musty"})
        check(backboardEndsAttempt(entries()[entry(id)]), std::string("A backboard shot is a miss: ") + id);
    for (const char* id : {"double-tap", "reset-double-tap", "ceiling-double", "psycho", "musty-psycho",
                           "sidewall-redirect", "zen", "basic-carry", "half-flip"})
        check(!backboardEndsAttempt(entries()[entry(id)]), std::string("The backboard is allowed: ") + id);
}

void overrides()
{
    const int power = entry("power-shots"), redirects = entry("redirects"), air = entry("air-crossmap"), carry = entry("flick-front");
    Plan plan;
    check(!plan.customized(power) && !plan.customized(air) && !plan.choice(power).barrier && !plan.choice(air).bounces,
          "A new plan has no overrides.");
    plan.barriers[shooting] = {Difficulty::medium};
    plan.setBarrier(power, {Difficulty::hard});
    check(plan.customized(power) && plan.barrierFor(power).difficulty == Difficulty::hard
              && plan.barrierFor(redirects).difficulty == Difficulty::medium, "A barrier override changes only its mechanic.");
    plan.setBarrier(power, {Difficulty::medium});
    check(!plan.customized(power) && !plan.choice(power).barrier, "Setting it back to the section's value clears it.");
    plan.setBounces(air, false);
    check(plan.customized(air) && !plan.bouncesFor(air) && plan.bouncesFor(entry("air-ground")), "A bounces override is per mechanic.");
    plan.setBounces(air, true);
    check(!plan.customized(air), "Bounces back at the default is not customized.");
    plan.choice(air).barrier = Barrier{Difficulty::hard};
    check(plan.barrierFor(air).difficulty == Difficulty::fullGoal && !plan.customized(air),
          "Aerial Shots has no barrier, whatever is stored.");
    plan.setBounces(air, false);
    plan.clearOverrides(air);
    check(!plan.customized(air) && plan.bouncesFor(air) && plan.bouncesFor(carry), "Clearing resets both.");

    Run run{1000, true, {}};
    MechanicResult m{"power-shots", {Difficulty::hard}, 3, 12, 12, 2, 50.f};
    run.mechanics = {m};
    const auto played = planOf(run, Plan{});
    check(played.barrierFor(power).difficulty == Difficulty::hard && played.customized(power)
              && !played.barriers[shooting].on(), "Play Again keeps a mechanic's barrier without moving the section's.");
}

void versionSeven()
{
    History history;
    const int power = entry("power-shots"), air = entry("air-crossmap");
    history.plan.choice(power).selected = true;
    history.plan.setBarrier(power, {Difficulty::hard, training::MovingBarrierMode::movingOpening});
    history.plan.choice(air).selected = true;
    history.plan.setBounces(air, false);
    Saved saved{"Mine", history.plan, false};
    saved.plan.setBarrier(power, {Difficulty::easy});
    history.saved = {saved};
    std::stringstream stream;
    writeHistory(stream, history);
    check(stream.str().rfind("ASCEND_BENCHMARK 7", 0) == 0, "The file is version 7.");
    History back;
    check(readHistory(stream, back), "A version 7 file reads back.");
    check(back.plan.barrierFor(power) == history.plan.barrierFor(power) && !back.plan.bouncesFor(air)
              && back.plan.customized(air) && !back.plan.customized(entry("redirects")), "The builder plan keeps its overrides.");
    check(back.saved.at(0).plan.barrierFor(power).difficulty == Difficulty::easy && back.saved.at(0).plan.customized(air),
          "So does a saved benchmark.");

    std::istringstream old("ASCEND_BENCHMARK 6\ncustom 0\nbinds 43 44 3 4\nplan 1 redirects 1 12 2\n"
                           "sections 0 0 1 0 0 1 0 0 1 0 0 1 0 0 1\nsaved 0 -1\nruns 0\n");
    History older;
    check(readHistory(old, older) && older.plan.choice(entry("redirects")).selected && !older.plan.customized(entry("redirects")),
          "A version 6 file still reads.");
}

void runHelpers()
{
    check(nextUnfinished({true, false, true, false}, 1) == std::optional<std::size_t>(3), "The next unfinished one follows.");
    check(nextUnfinished({true, false, true, false}, 3) == std::optional<std::size_t>(1), "It wraps to one the player skipped.");
    check(!nextUnfinished({true, true, true}, 0), "Nothing is left when all are done.");
    check(nextUnfinished({false}, 0) == std::optional<std::size_t>(0), "The only one left is itself.");

    Plan plan;
    const int power = entry("power-shots"), flip = entry("half-flip");
    plan.choice(power) = {true, 12, 2};
    plan.barriers[shooting] = {Difficulty::hard, training::MovingBarrierMode::movingOpening};
    check(optionsText(plan, power) == "Advanced, barrier hard, moving, bounces on, 12 attempts", "Options read as a line: " + optionsText(plan, power));
    check(optionsText(plan, flip) == "6 attempts", "A movement mechanic has only attempts: " + optionsText(plan, flip));
    plan.barriers[shooting] = {};
    plan.setBounces(power, false);
    check(optionsText(plan, power) == "Advanced, barrier off, bounces off, 12 attempts", "Off reads as off: " + optionsText(plan, power));
}

void multiPop()
{
    const auto script = [](const char* id, int pops) {
        Script s(id);
        s.takeoff();
        for (int i = 0; i < pops; ++i) {
            s.reset();
            s.flip(1.f);
            s.touch();
            s.stopFlip();
        }
        return s;
    };
    {
        auto s = script("reset-crossmap-double-pop", 2);
        check(s.tracker.judge(true) == Fail::none, "A pop after each reset counts.");
    }
    {
        Script s("reset-crossmap-double-pop");
        s.takeoff();
        s.reset();
        s.flip(1.f);
        s.touch();
        s.stopFlip();
        s.reset();
        s.touch();
        check(s.tracker.judge(true) == Fail::fewPops, "A second reset with no pop does not.");
    }
}

void rules()
{
    {
        // Psychos accept the own backboard or the own corner, then a touch after it.
        Script board("psycho");
        board.takeoff();
        board.touch();
        board.f.position = {0.f, -4700.f, 800.f};
        board.f.ball = {0.f, -5000.f, 900.f};
        board.f.ballVelocity = {0.f, -900.f, 0.f};
        board.run(2);
        board.f.ballVelocity = {0.f, 700.f, 0.f};
        board.run(2);
        board.run(10);
        board.touch();
        check(board.tracker.judge(true) == Fail::none, "A psycho off the own backboard counts.");

        Script corner("psycho");
        corner.takeoff();
        corner.touch();
        corner.f.ball = {3800.f, -4300.f, 300.f};
        corner.f.ballVelocity = {0.f, -500.f, 0.f};
        corner.run(2);
        corner.f.ballVelocity = {0.f, 500.f, 0.f};
        corner.run(2);
        corner.run(10);
        check(corner.tracker.judge(true) == Fail::noSecondTouch, "The corner alone is not enough: it needs a second touch.");
        corner.touch();
        check(corner.tracker.judge(true) == Fail::none, "A psycho off the own corner counts too.");
        Script redirCorner("sidewall-redirect");
        redirCorner.touch();
        redirCorner.f.ball = {3800.f, 4300.f, 300.f};
        redirCorner.f.ballVelocity = {0.f, 500.f, 0.f};
        redirCorner.run(2);
        redirCorner.f.ballVelocity = {0.f, -500.f, 0.f};
        redirCorner.run(2);
        redirCorner.run(10);
        check(redirCorner.tracker.judge(true) == Fail::noSideWall, "Corner alone needs a follow-up touch.");
        redirCorner.touch();
        check(redirCorner.tracker.judge(true) == Fail::none, "Sidewall Redirect accepts corner setups too.");
        Script none("psycho");
        none.takeoff();
        none.touch();
        check(none.tracker.judge(true) == Fail::noOwnWall, "Neither wall is a miss.");
    }
    {
        check(findEntry("corner-psycho") == findEntry("psycho") && findEntry("psycho") >= 0, "The retired Corner Psycho id finds Psychos.");
        std::istringstream old("ASCEND_BENCHMARK 6\ncustom 0\nbinds 43 44 3 4\nplan 2 psycho 1 12 0 corner-psycho 0 12 0\n"
                               "sections 0 0 1 0 0 1 0 0 1 0 0 1 0 0 1\nsaved 0 -1\nruns 0\n");
        History older;
        check(readHistory(old, older) && older.plan.choice(entry("psycho")).selected, "An unticked retired row leaves Psychos picked.");
        std::istringstream only("ASCEND_BENCHMARK 6\ncustom 0\nbinds 43 44 3 4\nplan 1 corner-psycho 1 12 1\n"
                                "sections 0 0 1 0 0 1 0 0 1 0 0 1 0 0 1\nsaved 0 -1\nruns 0\n");
        History single;
        check(readHistory(only, single) && single.plan.choice(entry("psycho")).selected && single.plan.choice(entry("psycho")).tier == 1,
              "A saved Corner Psycho becomes Psychos.");
        std::istringstream redir("ASCEND_BENCHMARK 6\ncustom 0\nbinds 43 44 3 4\nplan 2 sidewall-redirect 1 6 1 corner-redirect 0 6 1\n"
                                 "sections 0 0 1 0 0 1 0 0 1 0 0 1 0 0 1\nsaved 0 -1\nruns 0\n");
        History merged;
        check(readHistory(redir, merged) && merged.plan.choice(entry("sidewall-redirect")).selected,
              "An unticked retired Corner Redirect row leaves Sidewall Redirect picked.");
    }
    {
        Script s("flip-reset");
        s.takeoff();
        s.reset();
        check(s.tracker.resets() == 1, "Wheels on the ball give one reset.");
        check(s.tracker.judge(true) == Fail::none, "A reset and a goal counts.");
        check(s.tracker.judge(false) == Fail::noGoal, "It still has to go in.");
    }
    {
        Script s("rapid-reset");
        s.takeoff();
        s.reset();
        s.reset();
        check(s.tracker.resets() == 1 && s.tracker.judge(true) == Fail::fewResets, "A second reset needs the flip used first.");
        s.flip(1.f);
        s.stopFlip();
        s.reset();
        check(s.tracker.resets() == 2 && s.tracker.judge(true) == Fail::none, "Reset, flip, reset, goal counts.");
    }
    {
        Script s("flick-front");
        s.takeoff(60.f);
        s.flip(1.f);
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "A front flip into the ball counts.");
    }
    {
        Script s("flick-front");
        s.takeoff(60.f);
        s.flip(-1.f);
        s.touch();
        check(s.tracker.judge(true) == Fail::wrongFlip, "A backflip is not a front flick.");
    }
    {
        Script s("flick-musty");
        s.takeoff(200.f);
        s.f.forward = {0.f, .7f, -.7f};
        s.run(10);
        s.flip(-1.f);
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "Nose down, backflip, goal is a musty.");
        Script flat("flick-musty");
        flat.takeoff(200.f);
        flat.flip(-1.f);
        flat.touch();
        check(flat.tracker.judge(true) == Fail::noseNotDown, "A plain backflip is not a musty.");
    }
    {
        Script s("redirects");
        s.takeoff();
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "An airborne touch and a goal is a redirect.");
        Script ground("redirects");
        ground.touch();
        check(ground.tracker.judge(true) == Fail::notInAir, "A ground touch is not.");
        Script quickGoal("redirects");
        quickGoal.tracker.redirectContact(true);
        check(quickGoal.tracker.judge(true) == Fail::none, "A goal before the next sample keeps the airborne redirect.");
        check(quickGoal.tracker.judge(false) == Fail::noGoal, "An airborne redirect still needs a goal.");
        Script lateLanding("redirects");
        lateLanding.tracker.redirectContact(true);
        lateLanding.touch();
        check(lateLanding.tracker.judge(true) == Fail::none, "A landing after contact does not invalidate the redirect.");
        Script lateJump("redirects");
        lateJump.tracker.redirectContact(false);
        lateJump.takeoff();
        lateJump.touch();
        check(lateJump.tracker.judge(true) == Fail::notInAir, "A jump after contact does not turn a ground touch into a redirect.");
    }
    {
        Script s("double-tap");
        s.takeoff();
        s.touch();
        check(s.tracker.judge(true) == Fail::noBackboard, "A double tap needs the backboard.");
        s.backboard();
        s.run(20);
        check(s.tracker.judge(true) == Fail::noSecondTouch, "And a touch after it.");
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "Backboard, air touch, goal counts.");
    }
    {
        Script s("air-ground");
        s.takeoff(60.f);
        s.touch();
        s.touch();
        check(s.tracker.judge(true) == Fail::fewAirTouches, "An air dribble needs three touches.");
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "Three air touches from the floor count.");
    }
    {
        Script off("redirects", false), on("redirects", true), ground("flick-front", false);
        for (auto* s : {&off, &on, &ground}) {
            s->takeoff();
            s->touch();
            s->floorBounce();
        }
        check(off.tracker.over() && off.tracker.judge(true) == Fail::bounced, "With bounces off, the floor ends it.");
        check(!on.tracker.over() && on.tracker.judge(true) == Fail::none, "With bounces on, a bounced goal counts.");
        check(!ground.tracker.over(), "Dribbling has no bounce option.");
    }
    {
        Script s("pogo-reset", false);
        s.takeoff();
        s.reset();
        s.floorBounce();
        check(!s.tracker.over() && s.tracker.judge(true) == Fail::noBounce, "A pogo ignores Allow Bounces but needs the last touch.");
        s.run(10);
        s.touch();
        check(s.tracker.judge(true) == Fail::none, "Reset, floor, car, goal is a pogo.");
    }
    {
        Script s("basic-carry");
        s.f.position = {0.f, 0.f, 17.f};
        for (int i = 0; i < 400 && !s.tracker.over(); ++i) {
            s.f.ball = {0.f, 0.f, 160.f};
            s.run();
        }
        check(s.tracker.over() && !s.tracker.wantsGoal() && s.tracker.judge(false) == Fail::none, "Six seconds on the roof is a carry.");
    }
    {
        Script s("flip-reset");
        for (int i = 0; i < 1000 && !s.tracker.over(); ++i) s.run();
        check(s.tracker.over() && s.tracker.judge(false) == Fail::noTouch, "An untouched attempt ends by itself.");
    }
}

void plans()
{
    Plan plan;
    check(plan.order().empty() && plan.bounces[shooting] && plan.bounces[aerialShots], "Nothing is picked; bounces start on.");
    const int redirects = entry("redirects"), carry = entry("basic-carry"), heli = entry("reset-heli");
    for (int i : {heli, carry, redirects}) plan.choice(i).selected = true;
    plan.choice(redirects).tier = 2;
    check(plan.order() == std::vector<int>{redirects, carry, heli}, "A run plays in menu order.");
    check(plan.total() == 3 * minimumAttempts, "Attempts add up.");
    plan.barriers[shooting] = {Difficulty::medium};
    check(plan.barrierFor(redirects).on() && !plan.barrierFor(heli).on(), "Only barrier sections have one.");
    plan.bounces[aerialShots] = false;
    check(plan.bouncesFor(redirects) && !plan.bouncesFor(heli) && plan.bouncesFor(carry), "Bounces are set per section.");

    const auto sequence = attemptSequence(3, 12);
    std::set<std::pair<int, bool>> both;
    for (const auto& a : sequence) both.emplace(a.shot, a.mirrored);
    check(sequence.size() == 12 && both.size() == 6 && attemptSequence(0, 6).empty(), "Every shot from both sides.");

    Station station;
    station.record(false), station.record(false), station.record(false);
    check(station.setup == 1, "Three misses move on.");
}

void saving()
{
    History history;
    Custom mine;
    mine.number = 1;
    mine.name = "My \"Fancy\" Flick";
    mine.description = "Backflip it in";
    mine.category = dribbling;
    mine.setup = "ground-to-air";
    mine.flip = Flip::back;
    mine.flipRequired = true;
    history.custom = {mine};
    setCustomEntries(history.custom);
    const int added = entry("custom-1");
    check(entries()[added].need.flipRequired && !entries()[added].need.selfMarked
              && !shotsFor(entries()[added], 0).empty(), "A custom mechanic borrows setups and checks what was asked.");
    history.binds.countKey = 30;
    history.plan.choice(added).selected = true;
    history.plan.choice(entry("redirects")) = {true, 12, 2};
    history.plan.barriers[dribbling] = {Difficulty::medium};
    history.plan.bounces[aerialShots] = false;
    MechanicResult result{"redirects", {}, 4, 12, 12, 3, 80.f};
    result.tier = 2;
    result.misses[static_cast<int>(Fail::noGoal)] = 7;
    result.misses[static_cast<int>(Fail::notInAir)] = 1;
    result.counted = 1;
    result.uncounted = 2;
    history.runs = {{1000, true, {result}}};

    std::stringstream stream;
    writeHistory(stream, history);
    setCustomEntries({});
    History back;
    check(readHistory(stream, back), "A saved file reads back.");
    check(back.custom.size() == 1 && back.custom[0].name == mine.name && findEntry("custom-1") >= 0, "Custom mechanics return.");
    check(back.binds == history.binds && back.plan.barriers[dribbling].on() && !back.plan.bounces[aerialShots], "So do settings.");
    check(back.plan.choice(entry("redirects")).attempts == 12 && back.plan.choice(entry("redirects")).tier == 2
              && back.plan.choice(entry("custom-1")).selected, "And the picks.");
    const auto& m = back.runs.at(0).mechanics.at(0);
    check(m.tier == 2 && m.counted == 1 && m.uncounted == 2 && m.misses == result.misses
              && m.name() == "Redirects (Advanced)", "And the results.");
    check(missText(m, entries()[entry("redirects")]).find("It didn't go in") != std::string::npos, "The review names the usual miss.");

    std::istringstream broken(stream.str().substr(0, stream.str().size() - 6));
    History keep = back;
    check(!readHistory(broken, keep) && keep.runs.size() == 1, "A damaged file changes nothing.");

    std::istringstream old("ASCEND_BENCHMARK 4\ntier 1\nplan 1 power-1 1 12\n2 1 0 0\nruns 1\n500 1 1\n"
                           "power-1 2 0 3 6 6 2 60 0 3 0 0 0 0 0\n");
    History migrated;
    check(readHistory(old, migrated) && migrated.runs.size() == 1 && migrated.runs[0].mechanics[0].goals == 3
              && migrated.runs[0].mechanics[0].name() == "Retired shot type" && migrated.plan.order().empty()
              && migrated.plan.barriers[shooting].difficulty == Difficulty::hard,
          "Runs from before mechanics stay in History.");
    setCustomEntries({});
}

void savedBenchmarks()
{
    History history;
    Plan redirects;
    redirects.choice(entry("redirects")) = {true, 12, 2};
    check(remember(history, Plan{}) == -1 && history.saved.empty(), "Nothing picked is not a benchmark.");
    check(remember(history, redirects) == 0 && history.saved[0].name == "Benchmark 1" && history.last == 0,
          "Playing a benchmark keeps it.");
    redirects.choice(entry("redirects")).attempts = 18;
    check(remember(history, redirects) == 0 && history.saved.size() == 1
              && history.saved[0].plan.choice(entry("redirects")).attempts == 18,
          "New attempt counts stay the same benchmark.");
    Plan easier = redirects;
    easier.choice(entry("redirects")).tier = 0;
    check(remember(history, easier) == 1 && history.saved[1].name == "Benchmark 2", "Another difficulty is another one.");
    check(remember(history, redirects) == 0 && history.last == 0, "Going back to one finds it again.");

    MechanicResult result{"redirects", {}, 6, 18, 18, 2, 100.f};
    result.tier = 2;
    auto partial = Run{2000, false, {result}};
    history.runs = {{1000, true, {result}}, partial, {3000, true, {result}}};
    check(runsOf(history, redirects) == std::vector<std::size_t>{0, 2} && runsOf(history, easier).empty(),
          "Only finished runs of the same setup count as times played.");

    history.saved[1].favorite = true;
    history.saved[1].name = "Easy \"warm\" one";
    std::stringstream stream;
    writeHistory(stream, history);
    History back;
    check(readHistory(stream, back) && back.saved.size() == 2 && back.last == 0 && back.saved[1].favorite
              && back.saved[1].name == history.saved[1].name && sameSetup(back.saved[1].plan, easier),
          "Saved benchmarks return.");

    eraseSaved(back, 0);
    check(back.saved.size() == 1 && back.last == -1 && back.runs.size() == 3, "Deleting one keeps its runs.");

    std::istringstream old("ASCEND_BENCHMARK 5\ncustom 0\nbinds 43 44 3 4\nplan 0\nsections 0 0 1 0 0 1 0 0 1 0 0 1 0 0 1\n"
                           "runs 2\n1000 1 1\nredirects 2 0 0 1 6 18 18 2 100 0 0 0\n2000 1 1\nredirects 2 0 0 1 9 18 18 3 100 0 0 0\n");
    History migrated;
    check(readHistory(old, migrated) && migrated.saved.size() == 1 && migrated.last == 0
              && runsOf(migrated, migrated.saved[0].plan).size() == 2,
          "Setups finished before benchmarks could be saved become saved ones.");

    History full;
    Plan plan;
    plan.choice(entry("redirects")) = {true, 6, 0};
    for (std::size_t i = 0; i < maximumSaved; ++i) addSaved(full, {defaultName(full), plan});
    full.saved[0].favorite = true;
    addSaved(full, {"Newest", plan});
    check(full.saved.size() == maximumSaved && full.saved[0].name == "Benchmark 1" && full.saved[1].name == "Benchmark 3"
              && full.saved.back().name == "Newest",
          "A full list drops the oldest one not favorited.");
}

void tested()
{
    training::PackShot first{{0, 0, 17}, {0, 100, 93}, {}, 0, 0, 0, "AAAA", 1};
    auto second = first;
    second.sourceRound = 2;
    const std::vector<training::PackShot> shots{first, second, first};
    training::TestedShots played;
    auto count = training::testedCount(played, "bench:redirects", 1, shots, 6);
    check(count.played == 0 && count.wanted == 2 && count.share() == 0.f, "Each different setup is wanted once.");
    played.insert(training::testedKey("bench:redirects", 1, first));
    check(training::testedCount(played, "bench:redirects", 1, shots, 6).share() == .5f, "Playing one of two is half.");
    check(training::testedCount(played, "bench:redirects", 1, shots, 1).share() == 1.f, "A big pool is capped.");
    check(training::testedCount(played, "bench:redirects", 2, shots, 6).played == 0
              && training::testedCount(played, "bench:pogo", 1, shots, 6).played == 0,
          "Other difficulties and mechanics are separate.");
    auto moved = first;
    moved.ball.z += 40.f;
    check(training::testedKey("bench:redirects", 1, moved) != training::testedKey("bench:redirects", 1, first),
          "A changed setup counts as untried.");
    std::stringstream stream;
    training::writeTested(stream, played);
    training::TestedShots back;
    training::readTested(stream, back);
    check(back == played, "What was played reads back.");
    check(training::testedCount(played, "bench:redirects", 1, {}, 6).share() == 0.f, "No setups is not tested.");
}

void comparing()
{
    const auto run = [](double daysAgo, int goals, bool bounces = true) {
        MechanicResult m{"redirects", {}, goals, 6, 6, goals, 30.f};
        m.bounces = bounces;
        return Run{1'800'000'000 - static_cast<long long>(daysAgo * daySeconds), true, {m}};
    };
    const std::vector<Run> earlier{run(3, 2), run(1, 3)};
    const auto latest = run(0, 6);
    check(comparable(latest, earlier[0]) && !comparable(latest, run(1, 3, false)), "Settings must match to compare.");
    check(scoreRecord(earlier, latest) == 50., "The record comes from the same test.");
    check(review(earlier, latest).progress.find("better at Redirects") != std::string::npos, "Progress is reported.");
}
} // namespace

int main()
{
    catalog();
    newMechanics();
    backboardRule();
    overrides();
    versionSeven();
    runHelpers();
    multiPop();
    rules();
    plans();
    saving();
    savedBenchmarks();
    tested();
    comparing();
    if (failures) return 1;
    std::cout << "Benchmark catalog, rules, plan and history passed.\n";
}
