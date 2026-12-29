#ifdef _WIN32
#include "MenuInputHook.h"
#include <cstring>
#endif
#include "Defense.h"
#include "GoalTarget.h"
#include "DefenseRecordedTracks.h"
#include "DefenseReplayShots.h"
#include "DefenseReplayApproaches.h"
#include "DeveloperShotTrials.h"
#include "MenuPreferences.h"
#include "MenuNavigation.h"
#include "NativePauseMenu.h"
#include "NeuralBot.h"
#include "MegabyteControls.h"
#include "ScreenOcclusion.h"
#include "SaveWriter.h"
#include "ShotScreeningData.h"
#include "ShotVariationData.h"
#include "StatsHistory.h"
#include "ActivityStats.h"
#include "Training.h"
#include "TrainingStreak.h"
#include "DailyStreakRestore.h"
#include "../rlbot_harness/GroundGameBot.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <set>
#include <sstream>
#include <string_view>

using namespace training;

constexpr std::size_t testShotCount = 37;

void check(bool condition, const char* description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(1);
    }
}

void checkStreakRecords()
{
    using training::Difficulty;
    using training::RecordResult;
    training::StreakRecords records;
    int best = 2;
    check(records.score(0, Difficulty::easy, 2, best) == RecordResult::none && best == 2,
          "Matching a personal best leaves it unchanged.");
    check(!records.isRecord(0, Difficulty::easy), "A tied streak does not show a record indicator.");
    check(records.score(0, Difficulty::easy, 3, best) == RecordResult::newRecord && best == 3,
          "The first goal past the personal best announces a record.");
    check(records.score(0, Difficulty::easy, 4, best) == RecordResult::extension && best == 4,
          "The next goal updates the best and plays only the extension cue.");
    check(records.isRecord(0, Difficulty::easy) && !records.isRecord(0, Difficulty::hard),
          "The record indicator follows the active streak and opening.");
    int hardBest = 0;
    check(records.score(0, Difficulty::hard, 5, hardBest) == RecordResult::newRecord && hardBest == 5,
          "An opening change uses its own personal best.");
    check(records.score(0, Difficulty::easy, 6, best) == RecordResult::extension && best == 6,
          "Returning to an opening during the same streak does not reannounce the record.");
    records = {};
    check(!records.isRecord(0, Difficulty::easy), "Ending the streak clears its indicator.");
    check(records.score(0, Difficulty::easy, 7, best) == RecordResult::newRecord && best == 7,
          "A new streak can announce a new personal best.");
}

// Goal Target: bigger or smaller than Freestyle's by difficulty, inside the goal wherever a barrier's gap would be.
void checkGoalTargets()
{
    using namespace training;
    for (const auto difficulty : {Difficulty::easy, Difficulty::medium, Difficulty::hard})
        for (std::size_t shot = 0; shot < 20; ++shot)
            for (const bool low : {false, true}) {
                const auto spot = goalTargetSpot(difficulty, targetOpening(difficulty, shot, low, 1));
                check(spot.x - spot.radius > -goalHalfWidth && spot.x + spot.radius < goalHalfWidth
                          && spot.z - spot.radius > 0.f && spot.z + spot.radius < goalHeight,
                      "A goal target stands clear of the posts, crossbar and floor.");
            }
    // Against the frame: always touching a post, the crossbar or (Striker) the floor, and never outside the goal.
    for (const auto difficulty : {Difficulty::easy, Difficulty::medium, Difficulty::hard})
        for (const bool topHalf : {false, true}) {
            const float radius = goalTargetRadius(difficulty);
            const float side = goalHalfWidth - goalTargetMargin(radius);
            const float high = goalHeight - goalTargetMargin(radius);
            // Its hinge bar stays inside the frame it hangs from, at every size.
            check(high + radius * ascend::freestyle::target::hingeDrop + 4.f <= goalHeight
                      && side + radius * ascend::freestyle::target::hingeDrop + 4.f <= goalHalfWidth,
                  "A target's hinge is inside the goal.");
            const float low = topHalf ? goalHeight * .5f : radius * 1.2f + ascend::freestyle::target::clear;
            bool posts[2]{}, bar = false, floor = false;
            for (int step = 0; step <= 1000; ++step) {
                const auto spot = goalTargetEdgeSpot(difficulty, static_cast<float>(step) / 1000.f, topHalf);
                const bool left = std::abs(spot.x + side) < .1f, right = std::abs(spot.x - side) < .1f;
                const bool top = std::abs(spot.z - high) < .1f, bottom = std::abs(spot.z - low) < .1f;
                posts[0] |= left && spot.z > low + 20.f && spot.z < high - 20.f;
                posts[1] |= right && spot.z > low + 20.f && spot.z < high - 20.f;
                bar |= top && std::abs(spot.x) < 100.f;
                floor |= bottom && std::abs(spot.x) < 100.f;
                check(spot.radius == radius && std::abs(spot.x) <= side + .1f && spot.z >= low - .1f && spot.z <= high + .1f
                          && (left || right || top || (!topHalf && bottom)),
                      topHalf ? "In the top half it stays against the crossbar or the upper posts."
                              : "In Striker it stays against the frame.");
            }
            check(posts[0] && posts[1] && bar && floor != topHalf,
                  "It can stand anywhere along the edge it is allowed, the floor only in Striker.");
        }
    check(goalTargetRadius(Difficulty::easy) > goalTargetRadius(Difficulty::medium)
              && goalTargetRadius(Difficulty::medium) == ascend::freestyle::target::radius
              && goalTargetRadius(Difficulty::hard) < goalTargetRadius(Difficulty::medium),
          "Medium is Freestyle's size, Easy is bigger and Hard is smaller.");
    check(goalSlot(Difficulty::medium, MovingBarrierMode::target) != goalSlot(Difficulty::medium, MovingBarrierMode::off)
              && goalSlot(Difficulty::fullGoal, MovingBarrierMode::target) == goalSlot(Difficulty::fullGoal, MovingBarrierMode::off)
              && !barrierUp(Difficulty::medium, MovingBarrierMode::target) && !targetUp(Difficulty::medium, MovingBarrierMode::off),
          "A target is filed apart from the barrier of its difficulty, and only one of them is ever up.");

    // In either goal: a ball through it knocks it down once, one past it doesn't.
    for (const float side : {1.f, -1.f}) {
        const auto spot = goalTargetSpot(Difficulty::medium, targetOpening(Difficulty::medium, 2));
        GoalTarget target(spot, 0.f, 5120.f * side);
        const auto at = [&](float across, float y, float up) { return Position{across * side, y * side, up}; };
        check(!target.strike(at(spot.x + 500.f, 4700.f, spot.z), at(spot.x + 500.f, 5250.f, spot.z)) && !target.down(),
              "A ball wide of the target leaves it standing.");
        check(!target.strike(at(spot.x, 0.f, 100.f), at(spot.x, 5100.f, spot.z)),
              "A ball put somewhere else has not hit it on the way.");
        check(target.strike(at(spot.x, 4700.f, spot.z), at(spot.x, 5150.f, spot.z)) && target.down(),
              "A ball through the target knocks it down.");
        check(!target.strike(at(spot.x, 4700.f, spot.z), at(spot.x, 5150.f, spot.z)), "It goes down once.");

        // The replay stands it up, and it goes down again as the ball shown arrives.
        check(!target.follow(true, at(spot.x, 5200.f, spot.z)) && !target.down(), "The replay opens with it standing.");
        check(!target.follow(true, at(spot.x, 3000.f, spot.z)) && !target.down(), "It stands while the ball is short.");
        check(target.follow(true, at(spot.x, 5150.f, spot.z)) && target.down(), "It goes down as the replay's ball arrives.");
        check(!target.follow(false, std::nullopt) && target.down(), "It stays down after the replay.");
        check(!target.follow(true, std::nullopt) && !target.follow(false, std::nullopt) && target.down(),
              "A replay skipped early leaves it down.");
    }
}

void checkControllerMenuHold()
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    ControllerMenuHold hold;
    const auto input = [&](bool down, auto elapsed, bool active = true) {
        return hold.update(down, active, Clock::time_point{} + elapsed);
    };

    check(!input(false, 0ms) && !input(true, 10ms) && !input(false, 120ms)
          && !input(true, 180ms) && !input(false, 260ms),
          "Two quick presses do not open the menu.");
    check(!input(true, 300ms) && !input(true, 740ms) && input(true, 760ms)
          && !input(true, 900ms), "A single hold toggles the menu once.");
    check(!input(true, 910ms, false) && !input(true, 1600ms) && !input(false, 1610ms)
          && !input(true, 1620ms) && input(true, 2080ms),
          "Changing menu state requires releasing the button before another hold.");
    ControllerMenuHold peek{.3375f};
    const auto start = std::chrono::steady_clock::now();
    const auto at = [&](int ms) { return start + std::chrono::milliseconds(ms); };
    peek.update(false, true, at(0));
    peek.update(true, true, at(10));
    peek.update(false, true, at(90));
    check(!peek.peeked(), "A tap of the menu bind does not peek at the HUD.");
    peek.update(true, true, at(200));
    peek.update(false, true, at(450));
    check(peek.peeked(), "Letting go before the menu opens peeks at the HUD.");
    peek.update(false, true, at(460));
    check(!peek.peeked(), "The peek lasts one update.");
    peek.update(true, true, at(500));
    peek.update(true, true, at(900));
    peek.update(false, true, at(950));
    check(!peek.peeked(), "A hold that opened the menu does not peek.");
    ControllerMenuHold menuHold{.3375f};
    const auto shown = [&](bool down, auto elapsed) {
        menuHold.update(down, true, Clock::time_point{} + elapsed);
        return menuHold.progress();
    };
    check(shown(false, 0ms) == 0 && shown(true, 10ms) == 0 && shown(true, 200ms) == 0 && shown(false, 205ms) == 0,
          "A tap never shows the hold indicator.");
    check(shown(true, 300ms) == 0 && shown(true, 530ms) > 0 && shown(true, 530ms) < .5f && shown(true, 630ms) > .9f
          && shown(false, 632ms) == 0, "The hold indicator appears after the delay and fills before the menu opens.");
    ControllerMenuHold checklist{.65f};
    const auto left = [&](bool down, auto elapsed) {
        const bool pendingTap = checklist.pendingTap();
        const bool held = checklist.update(down, true, Clock::time_point{} + elapsed);
        return held ? 2 : !down && pendingTap ? 1 : 0;
    };
    check(left(false, 0ms) == 0 && left(true, 10ms) == 0 && left(false, 100ms) == 1
          && left(true, 200ms) == 0 && left(true, 849ms) == 0 && left(true, 850ms) == 2
          && left(true, 950ms) == 0 && left(false, 1000ms) == 0,
          "D-pad Left sends a tap on release or opens Checklist once after a hold.");
}

void checkDeveloperReviewTrials()
{
#if BT_DEV_BUILD
    for (int exercise = 0; exercise < 3; ++exercise) {
        for (int tier = 0; tier < 3; ++tier) {
            const auto group = developerTrials(exercise, tier);
            check(group.empty(), "New Shots is empty since its playtested starts moved to the playlists.");
            std::set<std::pair<std::string, int>> used;
            for (std::size_t i = 0; i < group.size(); ++i) {
                const auto& row = *group[i];
                const auto& shot = row.shot;
                check(row.slot == static_cast<int>(i) && !shot.packCode.empty() && shot.sourceRound > 0 && *row.source,
                      "New test order and source metadata are stable.");
                check(used.emplace(shot.packCode, shot.sourceRound).second, "A test list does not repeat a shot.");
                // Kevpert's packs start unchanged, including from the corners beside the goal.
                check(shot.carSpeed >= 0.f && shot.carSpeed <= 2300.f
                          && (shot.car.y < 3300.f || std::string_view(row.source).starts_with("Kevpert")),
                      "Test starts keep valid car momentum and leave room to the goal.");
                check(!row.suppliedBackboard || exercise == 1, "Only Double Taps supplies a rebound.");
            }
        }
    }
#endif
    const auto order = developerTrialOrder(9);
    for (std::size_t i = 0; i < order.size(); ++i) {
        const auto& shot = order[i];
        check(shot.index == i && !shot.mirrored
            && shot.blockerVariation == 0 && shot.speedVariation == 0 && shot.angleVariation == 0
            && shot.carOffsetVariation == 0 && shot.carYawVariation == 0,
            "Test repeats include only the authored starts without mirroring or jitter.");
    }
}

void checkMenuNavigation()
{
    using namespace std::chrono_literals;
    MenuPad pad;
    const auto input = [&](unsigned down, auto elapsed, bool enabled = true) {
        return pad.update(down, enabled, MenuPad::Clock::time_point{} + elapsed);
    };
    check(!input(menuUp, 0ms) && !input(menuUp, 50ms) && !input(0, 70ms),
          "The button that opens the menu must be released before it can navigate.");
    check(input(menuRight, 100ms) == menuRight && !input(menuRight, 419ms)
          && input(menuRight, 420ms) == menuRight && input(menuRight, 520ms) == menuRight,
          "Directions move immediately and repeat after an initial delay.");
    check(input(menuAccept, 540ms) == menuAccept && !input(menuAccept, 950ms),
          "Holding confirm activates a focused control only once.");
    check(!input(menuBack, 960ms, false) && !input(menuBack, 970ms)
          && !input(0, 980ms) && input(menuBack, 990ms) == menuBack,
          "Capture or loss of focus requires a release before menu shortcuts resume.");

    MenuPad freePlayPad;
    const auto freePlayInput = [&](bool down, auto elapsed, bool home = true) {
        return freePlayPad.update(down ? menuFreePlay : 0u, true, MenuPad::Clock::time_point{} + elapsed, false, home);
    };
    freePlayInput(false, 0ms);
    check(!freePlayInput(true, 10ms) && !freePlayInput(true, 190ms) && freePlayPad.freePlayProgress() == 0
        && freePlayPad.freePlayHeld() && !freePlayInput(true, 330ms)
        && freePlayPad.freePlayProgress() > 0, "L3 fills the hold indicator before activating Freeplay.");
    check(!freePlayInput(false, 350ms) && freePlayPad.freePlayProgress() == 0
        && !freePlayInput(true, 400ms) && freePlayInput(true, 1050ms) == menuFreePlay
        && !freePlayInput(true, 1150ms), "Releasing cancels the hold, and a completed hold activates once.");
    freePlayInput(false, 1160ms);
    check(!freePlayInput(true, 1170ms) && !freePlayInput(true, 1200ms, false)
        && !freePlayInput(true, 2000ms), "Leaving Training home cancels a Freeplay hold until L3 is released.");

    MenuPad sliderPad;
    const auto sliderInput = [&](unsigned down, auto elapsed) {
        return sliderPad.update(down, true, MenuPad::Clock::time_point{} + elapsed, true);
    };
    sliderInput(0, 0ms);
    check(sliderInput(menuRight, 10ms) == menuRight && !sliderInput(menuRight, 329ms)
          && sliderInput(menuRight, 330ms) == menuRight && sliderInput(menuRight, 405ms) == menuRight
          && sliderInput(menuRight, 1010ms) == menuRight && !sliderInput(menuRight, 1051ms)
          && sliderInput(menuRight, 1052ms) == menuRight && sliderInput(menuRight, 2010ms) == menuRight
          && sliderInput(menuRight, 2032ms) == menuRight,
          "A focused slider accelerates horizontal repeats after one and two seconds.");
    check(!sliderInput(0, 2040ms) && sliderInput(menuLeft, 2045ms) == menuLeft
          && !sliderInput(menuLeft, 2364ms),
          "Reversing a slider input restarts its repeat delay.");

    MenuFocus focus;
    focus.items = {{1, 0, 0, 100, 36, false, true}, {2, 120, 0, 220, 36, false, true},
                   {3, 10, 55, 100, 91, false, true}, {4, 0, 40, 100, 74, true, true},
                   {5, 0, 72, 100, 104, true, true}};
    focus.id = 1;
    check(focus.move(menuRight) && focus.id == 2 && focus.move(menuDown) && focus.id == 3,
          "Focus follows the visible rows and can cross columns to reach the next control.");
    focus.popup = true;
    focus.id = 4;
    check(!focus.move(menuUp) && focus.id == 4,
          "Directions cannot leave an open dropdown.");
    check(focus.move(menuDown) && focus.id == 5,
          "Adjacent dropdown rows can share a small hitbox overlap.");

    // Settings vertical focus: HUD Bottom Left -> Show Ball Speed -> a dropdown -> Controls -> Reset.
    MenuFocus column;
    column.items = {{1, 0, 0, 100, 30, false, true}, {2, 0, 40, 100, 70, false, true}, {3, 0, 90, 100, 120, false, false}};
    column.id = 3;
    check(column.move(menuDown) && column.id == 1, "Down at the bottom of a page goes back to the top.");
    check(!column.move(menuUp) && column.id == 1, "Up at the top stays there.");
    MenuFocus settingsFocus;
    settingsFocus.scrollableContent = true;
    settingsFocus.items = {
        {1, 44, 300, 108, 336, false, true},   // HUD Top Left
        {2, 170, 300, 234, 336, false, true},  // HUD Top Right
        {3, 44, 344, 108, 380, false, true},   // HUD Bottom Left
        {4, 170, 344, 234, 380, false, true},  // HUD Bottom Right
        {5, 312, 405, 380, 432, false, true},  // Show Ball Speed switch
        {6, 191, 480, 376, 514, false, true},  // A dropdown under it
        {7, 354, 720, 512, 756, false, true},  // Open Menu keyboard (offscreen before scroll)
        {8, 520, 720, 678, 756, false, true},  // Open Menu controller
        {9, 354, 767, 512, 803, false, true},  // Reset Timed Run keyboard
        {10, 48, 678, 180, 714, false, false}, // Reset to Default footer button
    };
    settingsFocus.id = 3;
    check(settingsFocus.move(menuDown) && settingsFocus.id == 5,
          "Moving down from HUD Bottom Left lands on Show Ball Speed without skipping it.");
    check(settingsFocus.move(menuDown) && settingsFocus.id == 6,
          "Moving down from Show Ball Speed lands on the dropdown under it.");
    check(settingsFocus.move(menuDown) && settingsFocus.id == 7,
          "Moving down from that dropdown visits Controls before Reset to Default even when un-scrolled.");
    // Once Controls is focused, the child window scrolls it into the upper/middle viewport above the footer.
    for (auto& item : settingsFocus.items) {
        if (item.content) {
            item.top -= 260;
            item.bottom -= 260;
        }
    }
    check(settingsFocus.move(menuDown) && settingsFocus.id == 9,
          "Moving down from Open Menu stays on the Keyboard column.");
    check(settingsFocus.move(menuDown) && settingsFocus.id == 10,
          "Moving down past the bottom Settings control reaches Reset to Default.");

    MenuFocus homeGrid;
    homeGrid.items = {
        {1, 0, 0, 100, 100, false, true, 0, false, true},
        {2, 110, 0, 210, 100, false, true, 0, false, true},
        {3, 0, 110, 100, 210, false, true, 0, false, true},
        {4, 110, 110, 210, 210, false, true, 0, false, true},
    };
    homeGrid.id = 2;
    check(homeGrid.move(menuRight) && homeGrid.id == 3,
          "Pressing right at the end of a Home row wraps to the start of the next row.");
    check(homeGrid.move(menuLeft) && homeGrid.id == 2,
          "Pressing left at the start of a Home row wraps to the end of the previous row.");
    homeGrid.id = 4;
    check(homeGrid.move(menuRight) && homeGrid.id == 1,
          "Pressing right on the last Home tile wraps to the first tile.");
    check(homeGrid.move(menuLeft) && homeGrid.id == 4,
          "Pressing left on the first Home tile wraps to the last tile.");

    MenuFocus twoSides;
    twoSides.items = {
        {10, 0, 0, 200, 40, false, true, 1},
        {11, 0, 60, 200, 100, false, true, 1},
        {20, 300, 0, 500, 40, false, true, 2},
        {21, 300, 60, 500, 100, false, true, 2},
    };
    twoSides.id = 11;
    check(twoSides.switchMapSide() && twoSides.id == 21,
          "Square switches from the left side of a 2-column menu to the right side.");
    check(twoSides.switchMapSide() && twoSides.id == 11,
          "Square switches back to the exact left-side control.");
    {
        // A column entered by opening something is left with Back alone.
        training::MenuFocus held;
        held.items = {{1, 0, 0, 100, 40, false, true, 1}, {2, 120, 0, 220, 40, false, true, 2},
                      {3, 0, 60, 100, 100, false, true, 1}, {4, 120, 60, 220, 100, false, true, 2}};
        held.rightByAccept = true;
        held.id = 2;
        check(!held.move(training::menuLeft) && !held.switchMapSide() && held.id == 2, "Neither Left nor Square leaves a held column.");
        check(held.move(training::menuDown) && held.id == 4 && held.move(training::menuDown) && held.id == 2,
              "Down stays in the held column and wraps to its top.");
        held.id = 1;
        check(!held.move(training::menuRight) && held.id == 1, "Right doesn't enter it either.");
    }

    check(RunSummary{}.blockerColor == yellowBlockerIndex && defaultAccent == 0,
          "Goal barrier and Menu Color both default to Yellow.");
}

void checkDefenseCatalog()
{
    constexpr std::array<std::string_view, 8> namedRanks{
        "Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champion", "Supersonic Legend"
    };
    const auto namedRank = [&namedRanks](std::string_view rank) {
        const auto name = rank.substr(0, rank.find(" I"));
        return std::find(namedRanks.begin(), namedRanks.end(), name);
    };
    std::array<int, defense::ranks.size()> counts{};
    std::array<int, defense::ranks.size()> duels{};
    for (const auto& shot : defense::replayShots) {
        check(shot.tier >= 0 && static_cast<std::size_t>(shot.tier) < counts.size(), "Replay shot tier is valid.");
        ++counts[shot.tier];
        const auto sourceRank = namedRank(shot.sourceRank);
        const auto practiceRank = namedRank(shot.practiceRank);
        check(sourceRank != namedRanks.end() && practiceRank != namedRanks.end(), "Replay shot ranks are recognized.");
        if (std::string_view(shot.playlist) == "1v1") {
            ++duels[shot.tier];
            check(practiceRank - sourceRank == 1, "Duel sources are one named rank below the practice rank.");
        } else {
            check(std::string_view(shot.playlist) == "2v2", "Replay shot has a supported playlist.");
            check(std::string_view(shot.sourceRank) == shot.practiceRank, "Doubles use their exact source rank.");
        }
        check(std::string_view(shot.sourceUrl).starts_with("https://ballchasing.com/replay/") && shot.replaySeconds > 0,
              "Replay shot has a Ballchasing source and playback timestamp.");
        check(shot.boost >= 0 && shot.boost <= 1 && shot.ball.velocity.y < 0,
              "Replay shot has valid boost and travels toward the defended goal.");
        for (const auto& other : defense::replayShots) {
            check(&shot == &other || std::string_view(shot.sourceUrl) != other.sourceUrl
                  || shot.replaySeconds != other.replaySeconds, "Replay touches are unique within the catalog.");
        }
    }
    for (std::size_t tier = 0; tier < counts.size(); ++tier) {
        check(counts[tier] == 5 && duels[tier] > 0 && duels[tier] < counts[tier],
              "Every Defense tier has five replay shots from both playlists.");
    }
}

void checkPlaylistShuffle()
{
    std::mt19937 rng{26524};
    auto order = shuffleShots(40, rng);
    for (int cycle = 0; cycle < 6; ++cycle) {
        const auto next = shuffleShots(order.size(), rng, order, order.back().index);
        check(next.front().index != order.back().index, "Adjacent playlist cycles never repeat the last shot.");
        std::array<bool, 40> seen{};
        for (const auto& entry : next) {
            check(entry.index < seen.size() && !seen[entry.index], "A shuffled cycle contains every shot exactly once.");
            seen[entry.index] = true;
            const auto old = std::find_if(order.begin(), order.end(), [&](const auto& s) { return s.index == entry.index; });
            check(old != order.end() && old->mirrored != entry.mirrored, "Each shot changes sides on the next cycle.");
        }
        order = next;
    }
    Playlist aerial;
    aerial.start(44);
    aerial.select(aerial.adjacentShot(ShotDirection::previous));
    check(aerial.shot() == 43, "Previous can revisit the end of the current cycle.");
    for (std::size_t index = 1; index < 43; ++index) {
        const auto next = aerial.nextUnseenShot();
        check(next == index, "Next still presents every remaining Aerial shot after wrapping backwards.");
        aerial.select(*next);
    }
    check(!aerial.nextUnseenShot(), "Aerial only starts a new cycle after all 44 starts have been presented.");
    check(aerial.scored() == 0, "Skipping Aerial starts leaves the scoring record intact.");
    for (std::size_t i = 0; i < defense::replayShots.size(); ++i) {
        const auto& approach = defense::replayApproaches[i];
        const auto& launch = defense::replayShots[i].ball.position;
        const auto original = defense::approachAt(approach, approach.duration, false);
        const auto mirror = defense::approachAt(approach, approach.duration, true);
        check(approach.duration > .4f && std::abs(original.ball.x - launch.x) < .01f
              && std::abs(original.ball.y - launch.y) < .01f && std::abs(original.ball.z - launch.z) < .01f,
              "Recorded Defense approaches end at the verified ball release.");
        check(mirror.ball.x == -original.ball.x && mirror.ball.y == original.ball.y
              && mirror.attacker.position.x == -original.attacker.position.x,
              "Mirroring reflects both the attacker and ball in the recorded approach.");
    }
}

void checkOcclusion()
{
    const ScreenOcclusion ball({{3, 3}, {3, 7}, {7, 7}, {7, 3}});
    const auto pieces = ball.visibleParts(Line{{0, 5}, {10, 5}});
    check(pieces.size() == 2 && pieces[0].last.x == 3 && pieces[1].first.x == 7,
          "A blocker grid line stops at the ball and resumes beyond it.");
    check(ball.visibleParts(Line{{4, 5}, {6, 5}}).empty(), "A grid line behind the ball is completely hidden.");
    check(ball.visibleParts(Line{{0, 8}, {10, 8}}).size() == 1, "A line clear of the ball stays intact.");
    const auto overlap = ball.coveredInterval(Line{{0, 5}, {10, 5}});
    check(overlap && std::abs(overlap->first - .3f) < .001f && std::abs(overlap->second - .7f) < .001f,
          "The opacity bands receive the clipped interval in scanline coordinates.");
    const ScreenOcclusion inner({{4, 4}, {6, 4}, {6, 6}, {4, 6}});
    const auto core = inner.coveredInterval(Line{{0, 5}, {10, 5}});
    check(core && overlap && core->first > overlap->first && core->second < overlap->second,
          "The fully occluded core is bounded by the feathered edge.");
    const auto clipped = clipToViewport({{-10, 5}, {25, 5}}, {10, 10});
    check(clipped && std::abs(clipped->first.x) < 0.001f && std::abs(clipped->last.x - 10) < 0.001f,
          "A projected grid line is clipped to both screen edges.");
    check(!clipToViewport({{-10, -5}, {25, -5}}, {10, 10}), "A line outside the viewport is hidden.");
    check(!clipToViewport({{4, 4}, {INFINITY, 5}}, {10, 10}), "An invalid projected screen point is ignored.");
    const Polygon panel{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    float area = 0;
    for (const auto& piece : ball.visibleParts(panel)) {
        for (std::size_t i = 2; i < piece.size(); ++i) {
            const auto a = piece[0];
            const auto b = piece[i - 1];
            const auto c = piece[i];
            area += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / 2;
        }
    }
    check(std::abs(area - 84) < 0.001f, "Filled panels subtract exactly the visible ball silhouette.");
    check(ball.visibleParts(Polygon{{4, 4}, {6, 4}, {6, 6}, {4, 6}}).empty(),
          "A panel entirely behind the ball is invisible.");
}

void checkPlaylist()
{
    check(!replayBallCrossedGoal({0, 5170, 200}, standardRadius, 5120),
          "The replay stays unscored while any part of the ball remains in front of the line.");
    check(!replayBallCrossedGoal({1000, 5240, 200}, standardRadius, 5120)
        && !replayBallCrossedGoal({0, 5240, 700}, standardRadius, 5120),
          "Crossing past a post or above the crossbar does not count.");
    check(replayBallCrossedGoal({0, 5240, 200}, standardRadius, 5120)
        && replayBallCrossedGoal(orient({0, -5240, 200}, -1), standardRadius, 5120),
          "The replay can recognize a completed crossing at either goal.");

    Playlist playlist;
    check(!playlist.score(true), "A Free Play goal outside the playlist is ignored.");
    playlist.start(testShotCount);
    check(playlist.shot() == 0 && playlist.phase() == Phase::shooting, "A pack starts at its first shot.");
    check(playlist.score(true) && !playlist.score(true), "Replay-related goal hooks are deduplicated.");
    check(!playlist.readyAfterGoal({true, false, false, true, 0.016f}), "A pre-replay reset cannot advance the playlist.");
    playlist.replayStarted();
    check(!playlist.readyAfterGoal({true, true, false, true, 0.25f}), "The shot does not advance during playback.");
    playlist.replayFinished();
    check(!playlist.readyAfterGoal({false, false, true, true, 0.016f}), "Wait for the real car and ball after playback.");
    playlist.roundStarted();
    check(!playlist.readyAfterGoal({true, true, true, true, 0.016f}), "Do not start while native replay actors remain.");
    check(playlist.readyAfterGoal({true, false, true, true, 0.016f}), "Advance after a normal or skipped replay.");
    playlist.advance();
    check(playlist.shot() == 1 && playlist.phase() == Phase::shooting, "Exactly one shot advances.");
    playlist.advance();
    check(playlist.shot() == 1, "A duplicate completion does not skip a setup.");

    for (std::size_t shot = 1; shot < testShotCount; ++shot) {
        check(playlist.shot() == shot && playlist.score(false), "Each remaining shot can score once.");
        check(!playlist.readyAfterGoal({true, false, true, false, 0.016f}), "Wait for the next native reset without a replay.");
        check(playlist.readyAfterGoal({true, false, true, true, 0.016f}), "Advance directly on a replay-disabled kickoff.");
        playlist.advance();
    }
    check(playlist.phase() == Phase::complete && playlist.shot() == testShotCount - 1,
          "The final replay/goal completes the pack instead of wrapping to the first shot.");
    playlist.start(testShotCount);
    check(playlist.shot() == 0 && playlist.phase() == Phase::shooting, "Play again starts from the top.");
    playlist.score(true);
    check(!playlist.readyAfterGoal({true, false, false, true, 0.10f}),
          "A brief pause at the native kickoff does not interrupt a pending replay.");
    check(!playlist.readyAfterGoal({true, true, false, true, 0.25f}),
          "A long frame in playback does not count as a live kickoff.");
    check(!playlist.readyAfterGoal({true, false, false, true, 0.10f})
        && playlist.readyAfterGoal({true, false, false, true, 0.16f}),
          "A stable live kickoff recovers if a Free Play build omits round/replay callbacks.");
    playlist.start(testShotCount);
    playlist.score(true);
    check(!playlist.readyAfterGoal({true, true, true, false, 0.016f, true}),
          "A bouncing replay ball cannot advance the playlist.");
    check(!playlist.readyAfterGoal({true, false, false, false, 0.016f, true})
        && playlist.readyAfterGoal({true, false, true, false, 0.016f, true}),
          "A ball reset to midfield advances as soon as the live round is active, even while bouncing.");
    playlist.start(testShotCount);
    playlist.score(true);
    playlist.replayStarted();
    playlist.stop();
    playlist.replayFinished();
    check(!playlist.readyAfterGoal({true, false, true, true, 0.016f}), "Stopping cancels pending advancement.");

    playlist.start(testShotCount);
    const auto last = playlist.adjacentShot(ShotDirection::previous);
    check(last == testShotCount - 1, "Previous shot wraps from the start.");
    playlist.select(last);
    check(playlist.adjacentShot(ShotDirection::next) == 0, "Next shot wraps from the end.");
    check(!playlist.completed(0) && playlist.score(false), "Skipping ahead does not mark skipped shots as scored.");
    playlist.select(2);
    check(playlist.shot() == last, "Manual navigation cannot interrupt the replay.");
    playlist.advance();
    check(playlist.shot() == 0 && playlist.completed(last)
        && playlist.phase() == Phase::shooting, "An early goal on the last shot returns to the next unscored shot.");
    playlist.start(testShotCount);
    playlist.score(true);
    playlist.replayStarted();
    check(playlist.replayRunning() && !playlist.readyAfterGoal({false, true, false, false, 0.01f}),
          "Keep the scored shot selected while waiting for replay playback to stop.");
    const auto requested = playlist.adjacentShot(ShotDirection::previous);
    playlist.replayFinished();
    check(!playlist.replayRunning() && playlist.readyAfterGoal({true, false, true, true, 0.01f}),
          "The selected shot can load as soon as the live round is back.");
    playlist.advance(requested);
    check(playlist.shot() == testShotCount - 1 && playlist.completed(0) && !playlist.completed(testShotCount - 1),
          "A replay skip honors the selected shot and preserves completion.");

}

void checkImportedShots()
{
    std::string rows;
    for (std::size_t tier = 0; tier < tierNames.size(); ++tier) {
        rows += std::to_string(testShotCount + tier) + "\n";
        for (std::size_t i = 0; i < testShotCount + tier; ++i) {
            rows += "200 -800 27 0 16384 0 450 1200 115 0 16384 2400 ABCD-1234-5678-90AB 5\n";
        }
    }
    std::istringstream input(rows);
    const auto catalog = loadPackCatalog(input);
    check(catalog && (*catalog)[0].size() == testShotCount && (*catalog)[2].size() == testShotCount + 2
        && catalog->back().back().sourceRound == 5 && catalog->back().back().packCode == "ABCD-1234-5678-90AB"
        && std::abs(catalog->back().back().velocity.y - 2400) < 0.01f,
        "Read variable-length packs and convert editor velocity to world units.");
    std::istringstream incomplete(rows.substr(0, rows.find_last_of(' ', rows.size() - 2)));
    std::istringstream excess(rows + "10");
    check(!loadPackCatalog(incomplete) && !loadPackCatalog(excess), "Reject incomplete or excess pack data.");

    Playlist missed;
    missed.start(30);
    check(missed.beginGoalSequence(true, false) && missed.scored() == 0, "A wrong goal enters replay without shot credit.");
    missed.replayStarted();
    auto next = missed.adjacentShot(ShotDirection::next);
    missed.roundStarted();
    missed.advance(next);
    check(missed.shot() == 1 && missed.scored() == 0, "Navigation survives an uncredited goal replay.");

    ShotClock clock;
    check(!clock.advance(20, false, false, true, true) && clock.elapsed == 0, "Timer waits for the feed.");
    check(!clock.advance(20, true, false, false, true) && clock.elapsed == 0, "Timer can be disabled.");
    check(!clock.advance(9, true, false, true, true), "Floor contact before ten seconds does not reset.");
    check(!clock.advance(1, true, false, true, false) && clock.elapsed == attemptSeconds,
          "An airborne ball stays playable when the timer reaches zero.");
    check(!clock.advance(3, true, false, true, false), "An expired timer waits while the ball stays in the air.");
    check(clock.advance(.02f, true, false, true, true), "An expired timer resets on the next floor contact.");
    check(!clock.advance(.69f, false, true, false, false) && clock.advance(.02f, false, true, false, false),
          "A wall or barrier hit retries after the feedback delay while the ball is still airborne.");
    ShotClock groundedBlock;
    check(!groundedBlock.advance(.1f, false, true, false, true)
          && groundedBlock.advance(.7f, false, true, false, false),
          "A floor bounce doesn't shorten the blocked feedback delay.");
    ShotClock lateBlock;
    check(!lateBlock.advance(30.f, true, false, true, false) && !lateBlock.blockedDone()
          && !lateBlock.advance(.1f, false, true, true, true),
          "Airborne overtime doesn't count toward the blocked feedback delay.");

    for (const auto exercise : {Exercise::striker, Exercise::doubleTaps, Exercise::aerialShots}) {
        for (const bool touched : {false, true})
            check(contactEndsPlay(exercise, PlaySurface::goalBarrier, touched), "The goal barrier ends every attempt.");
        check(!contactEndsPlay(exercise, PlaySurface::arenaWall, false), "An untouched feed can roll off a wall.");
        check(!contactEndsPlay(exercise, PlaySurface::backboardPanel, true)
              && !contactEndsPlay(exercise, PlaySurface::ceiling, true), "Panel and ceiling contact keep the play live.");
    }
    check(contactEndsPlay(Exercise::striker, PlaySurface::arenaWall, true)
          && contactEndsPlay(Exercise::striker, PlaySurface::backboard, true),
          "A Shooting Accuracy shot into a wall or the backboard is over.");
    for (const auto exercise : {Exercise::doubleTaps, Exercise::aerialShots})
        check(!contactEndsPlay(exercise, PlaySurface::backboard, true)
              && !contactEndsPlay(exercise, PlaySurface::arenaWall, true),
              "Double taps and aerials keep playing off the backboard and walls.");

    {
        PackShot feed{{0, -2000, 17}, {0, 500, 900}, {0, 0, 0}, 0, 16384, 0, "ABCD-1234-5678-90AB", 1};
        const std::string_view reset = "try a flip reset or air dribble";
        check(aerialShotHint(feed, 1) == reset && aerialShotHint(mirrorShot(feed), 2) == reset,
              "A ball dropping onto the car is read as a reset on both sides.");
        check(std::string_view(aerialShotHint(feed, 0)).find("reset") == std::string_view::npos,
              "Easy is never told to flip reset.");
        const PackShot across{{-2700, 2200, 25}, {-2400, 1000, 540}, {1765, 141, 251}, 0, 59305, 0, "ABCD-1234-5678-90AB", 1};
        const std::string_view wall = "try a wall air dribble or flip reset";
        check(aerialShotHint(across, 1) == wall && aerialShotHint(mirrorShot(across), 1) == wall,
              "A ball crossing the pitch is taken to the far side wall.");
        check(startCarSpeed(Exercise::striker, feed, 1) == 450.f, "A shooting start rolls gently toward its ball.");
        check(startCarSpeed(Exercise::doubleTaps, feed, 1) == 900.f, "A double tap start has a speed that can be felt.");
        check(startCarSpeed(Exercise::aerialShots, feed, 0) < startCarSpeed(Exercise::aerialShots, feed, 1),
              "Easy starts slower.");
        feed.carSpeed = 825.f;
        check(startCarSpeed(Exercise::aerialShots, feed, 1) == 825.f, "A shot keeps its own car speed.");
        check(startCarSpeed(Exercise::aerialShots, feed, 0) == 800.f, "An Easy shot's own speed is capped.");
    }

    const auto hole = targetOpening(Difficulty::medium, 0);
    for (const auto sign : {-1.0f, 1.0f}) {
        const Position start{700 * sign, 4920 * sign, 200};
        const Position end{700 * sign, 5300 * sign, 200};
        const auto hit = blockerRebound(orient(start, sign), orient(end, sign),
            orient({0, 4200 * sign, 0}, sign), standardRadius, hole, 5150);
        check(hit && std::abs(hit->location.y - (5150 - standardRadius - 3)) < 0.01f
              && orient(hit->velocity, sign).y * sign < 0, "Rebound at the measured face on either end.");
    }
}

void checkMechanicsCatalogs(const std::filesystem::path& assets)
{
    for (const char* filename : {"AerialShots.txt", "DoubleTapShots.txt"}) {
        std::ifstream file(assets / filename);
        const bool aerial = std::string_view{filename} == "AerialShots.txt";
        const auto catalog = loadPackCatalog(file, false, true);
        check(catalog.has_value(), "Load all Aerial Shots and Double Taps tiers.");
        for (std::size_t i = 0; i < catalog->size(); ++i) {
            std::set<std::pair<std::string, int>> sourceRounds;
            const auto& tier = catalog->at(i);
            check(aerial && i == 0 ? tier.size() >= 8u : tier.size() >= 40u,
                  "The main mechanics tiers contain at least forty rounds.");
            if (aerial && i == 0) {
                check(std::ranges::all_of(std::span(tier).first(8), [](const PackShot& shot) {
                          return shot.car.y > 0 && shot.ball.y > 0;
                      }), "The original Easy aerials start in the attacking half.");
                check(std::ranges::count_if(tier, [](const PackShot& shot) { return matchesAerialSetup(shot, 1); }) >= 3
                   && std::ranges::count_if(tier, [](const PackShot& shot) { return matchesAerialSetup(shot, 2); }) >= 4,
                      "Easy aerials offer both wall entries and ground-to-air reps.");
            }
            for (const auto& shot : tier) {
                const auto matches = [&](std::string_view pack, int round) {
                    return shot.packCode == pack && shot.sourceRound == round;
                };
                if (aerial && matches("71B1-828E-5036-F338", 13))
                    check(aerialSetupType(shot) == 1 && aerialSetupType(mirrorShot(shot)) == 1,
                          "Reviewed sidewall entries stay in the sidewall filter on both sides.");
                if (aerial && matches("1839-0F86-CE07-EE1F", 20))
                    check(aerialSetupType(shot) == 4 && aerialSetupType(mirrorShot(shot)) == 4,
                          "Cross-map sidewall entry stays in Cross-Map Sidewall Setups on both sides.");
                if (aerial && matches("0BFE-2943-AC6C-E032", 7))
                    check(aerialSetupType(shot) == 8 && aerialSetupType(mirrorShot(shot)) == 8,
                          "Attacking corner entry stays in Corner Setups on both sides.");
                if (aerial && matches("1839-0F86-CE07-EE1F", 11))
                    check(aerialSetupType(shot) == 5 && aerialSetupType(mirrorShot(shot)) == 5,
                          "The reviewed back-corner entry stays in the own-corner filter on both sides.");
                check(std::isfinite(shot.carSpeed) && shot.carSpeed >= 0.f && shot.carSpeed <= 2300.f,
                      "Authored car momentum stays within the in-game speed range.");
                if (aerial && (matches("E972-5851-A781-9331", 43) || matches("E972-5851-A781-9331", 45)
                            || matches("E972-5851-A781-9331", 46) || matches("5701-EBA3-50F1-45BB", 5))) {
                    check(shot.carSpeed > 500.f, "Flagged long aerial entries have starting momentum.");
                }
                if (aerial && shot.realisticBoost < 0) {
                    check(shot.car.z < 55.f && shot.pitch == 0 && shot.roll == 0,
                          "The original Aerial drills use level floor starts.");
                }
                check(sourceRounds.emplace(shot.packCode, shot.sourceRound).second,
                      "A source round appears only once in its playlist.");
            }
        }
    }
}

#ifdef _WIN32
template<class Joystick>
void checkJoystickNeutral()
{
    using namespace MenuInputHook;
    const auto signedCenter = axisCenter(-32768, 32767);
    const auto unsignedCenter = axisCenter(0, 65535);
    check(signedCenter == 0 && unsignedCenter == 32767, "DirectInput range midpoints");
    std::array<LONG, 8> centers{signedCenter, unsignedCenter, 3, 4, 5, 6, 7, 8};
    Joystick state;
    std::memset(&state, 0xaa, sizeof(state));
    neutralizeDirectInputJoystickState(sizeof(state), &state, centers);
    check(std::memcmp(&state, centers.data(), sizeof(centers)) == 0, "DirectInput axis centers");
    for (auto hat : state.rgdwPOV) check(hat == 0xffffffffu, "DirectInput neutral hat");
    for (auto button : state.rgbButtons) check(button == 0, "DirectInput neutral button");
}
void checkMenuInputHook()
{
    using namespace MenuInputHook;
    XINPUT_STATE state;
    std::memset(&state, 0xab, sizeof(state));
    const auto before = state;
    setSuppressed(false);
    check(!isSuppressed() && neutralizeXInputState(isSuppressed(), ERROR_SUCCESS, &state) == ERROR_SUCCESS
          && std::memcmp(&state, &before, sizeof(state)) == 0, "XInput passthrough");
    setSuppressed(true);
    check(isSuppressed() && neutralizeXInputState(true, ERROR_DEVICE_NOT_CONNECTED, &state) == ERROR_DEVICE_NOT_CONNECTED
          && std::memcmp(&state, &before, sizeof(state)) == 0, "XInput disconnected");
    const XINPUT_GAMEPAD idle{};
    check(neutralizeXInputState(isSuppressed(), ERROR_SUCCESS, &state) == ERROR_SUCCESS
          && state.dwPacketNumber == before.dwPacketNumber
          && std::memcmp(&state.Gamepad, &idle, sizeof(idle)) == 0, "XInput idle connected controller");
    setSuppressed(false);
    check(!isSuppressed(), "Menu suppression released");
    checkJoystickNeutral<DIJOYSTATE>();
    checkJoystickNeutral<DIJOYSTATE2>();
}
#endif

void checkNativePauseMenu()
{
    using namespace std::chrono_literals;
    auto now = NativePauseMenu::Clock::time_point{} + 1h;
    NativePauseMenu menu;
    check(NativePauseMenu::pausedIn({"MidGameMenuMovie", "PlayMenuMovie"}) && !NativePauseMenu::pausedIn({"Hud"})
              && !NativePauseMenu::pausedIn({}), "A page opened from the pause menu still counts as paused.");
    const auto play = [&](const char* top) { menu.playing(top, now); now += 300ms; };
    play("Hud"); play("Hud");
    play("Pause"); // Shown just before the game pauses.
    check(!menu.open("Hud") && menu.open("Pause"), "A pause menu seen once is not mistaken for play.");
    play("MidGameMenu"); play("MidGameMenu"); play("MidGameMenu");
    check(menu.open("MidGameMenu") && !menu.open("Hud"), "The game's pause menu is seen even when the game doesn't call itself paused.");
    menu.unpausing("Hud");
    check(!menu.pending() && !menu.press("Hud", now), "Escape is never pressed without a pause menu.");
    menu.unpausing("Settings");
    check(menu.press("Settings", now) && !menu.press("Pause", now + 100ms), "One Escape at a time.");
    now += 600ms;
    check(menu.press("Pause", now), "A page inside the pause menu takes another Escape.");
    now += 600ms;
    check(!menu.press("Hud", now) && !menu.pending() && !menu.press("Pause", now + 1s),
          "Pressing stops once the menu is gone, and a later pause is left alone.");
    menu.unpausing("Pause");
    int presses = 0;
    for (int i = 0; i < 20; ++i, now += 600ms) presses += menu.press("Pause", now);
    check(presses == NativePauseMenu::pressLimit && !menu.pending(), "A menu that will not close is given up on.");
}

void checkTrainingStreak()
{
    TrainingStreak streak;
    check(!streak.add(299.9, 100) && streak.current(100) == 0, "Under five minutes does not start a streak.");
    check(streak.add(.1, 100) && streak.current(100) == 1, "Five minutes of practice makes the day count.");
    check(!streak.add(600., 100) && streak.streak == 1, "A day counts once.");
    check(streak.current(101) == 1, "The streak survives the following day until it is missed.");
    check(streak.current(102) == 0, "Missing a whole day ends the streak.");
    check(!streak.add(200., 101) && streak.secondsOn(101) == 200., "Practice time restarts with each day.");
    check(streak.add(100., 101) && streak.current(101) == 2, "Consecutive days extend the streak.");
    check(streak.add(300., 105) && streak.current(105) == 1 && streak.best == 2,
          "A gap restarts the streak and keeps the best.");
    check(!streak.add(300., 104) && streak.streak == 1, "A clock set backwards cannot count an earlier day.");

    std::stringstream file;
    writeTrainingStreak(file, streak);
    TrainingStreak loaded;
    check(readTrainingStreak(file, loaded) && loaded.day == streak.day && loaded.seconds == streak.seconds
          && loaded.lastQualified == streak.lastQualified && loaded.streak == streak.streak && loaded.best == streak.best,
          "The training streak round-trips through its file.");
    std::stringstream damaged{"streak-v1 10 nonsense"};
    check(!readTrainingStreak(damaged, loaded) && loaded.streak == streak.streak,
          "A damaged streak file changes nothing.");
    check(localDayNumber(86400 * 20000 + 43200) - localDayNumber(86400 * 19999 + 43200) == 1,
          "Local days number consecutively.");
}

void checkDailyStreakRestore()
{
    using training::DailyStreakStanding;
    check(training::dailyKeyDayNumber(20270101) - training::dailyKeyDayNumber(20261231) == 1
          && training::dailyKeyDayNumber(20240301) - training::dailyKeyDayNumber(20240228) == 2,
          "Date keys number consecutive days across year and leap-day ends.");
    const auto standing = [](int last, int restored, int today) {
        return training::dailyStreakView(5, last, restored, today).standing;
    };
    check(standing(20261214, 0, 20261215) == DailyStreakStanding::alive && standing(20261215, 0, 20261215) == DailyStreakStanding::alive,
          "A streak completed today or yesterday is alive.");
    check(standing(20261213, 0, 20261215) == DailyStreakStanding::restorable
          && standing(20261212, 0, 20261215) == DailyStreakStanding::restorable,
          "One or two missed days can still be restored.");
    check(standing(20261211, 0, 20261215) == DailyStreakStanding::expired, "A streak missed for three days is gone.");
    check(training::dailyStreakView(5, 20261213, 0, 20261215).daysUntilExpiry == 2
          && training::dailyStreakView(5, 20261212, 0, 20261215).daysUntilExpiry == 1,
          "A restorable streak counts the days left to restore it.");
    check(training::dailyStreakView(0, 20261213, 0, 20261215).standing == DailyStreakStanding::none,
          "No streak means nothing to restore.");
    check(standing(20261213, 20261101, 20261215) == DailyStreakStanding::expired
          && standing(20261213, 20260601, 20261215) == DailyStreakStanding::restorable,
          "A restore is limited to one every six months.");
    check(training::dailyRestoreDaysUntilReady(20261101, 20261215) == 182 - 44
          && training::dailyRestoreDaysUntilReady(20260601, 20261215) == 0 && training::dailyRestoreDaysUntilReady(0, 20261215) == 0,
          "The wait for the next restore counts down to zero.");
    int last = 20261213, restored = 0;
    check(training::restoreDailyStreak(5, last, restored, 20261215, 20261214) && last == 20261214 && restored == 20261215
          && training::dailyStreakView(5, last, restored, 20261215).standing == DailyStreakStanding::alive,
          "Restoring revives the streak so today's challenge extends it.");
    check(!training::restoreDailyStreak(5, last, restored, 20261215, 20261214) && last == 20261214,
          "A restore cannot be used on a streak that is alive.");
    int lateLast = 20261201, lateRestored = 0;
    check(!training::restoreDailyStreak(5, lateLast, lateRestored, 20261215, 20261214) && lateRestored == 0 && lateLast == 20261201,
          "An expired streak stays expired.");
}

void checkAerialSetupSelection()
{
    PackShot wall{}, ground{};
    wall.ball = {3950.f, 0.f, 500.f};
    ground.ball = {0.f, 0.f, 200.f};
    ground.car = {0.f, -1000.f, 17.f};
    check(matchesAerialSetups(wall, 0) && matchesAerialSetups(ground, 0), "No selection means every aerial setup.");
    check(matchesAerialSetups(wall, 1) && !matchesAerialSetups(ground, 1), "One selected setup filters to it.");
    check(matchesAerialSetups(wall, 3) && matchesAerialSetups(ground, 3), "Several selected setups combine.");
    check(toggleAerialSetup(1, 1) == 3 && toggleAerialSetup(3, 0) == 2, "Setups toggle individually.");
    check(toggleAerialSetup(4, 2) == noAerialSetups && toggleAerialSetup(noAerialSetups, 2) == 4, "The last setup can be switched off and back on.");
    check(!matchesAerialSetups(wall, noAerialSetups) && !matchesAerialSetups(ground, noAerialSetups), "Nothing matches while every setup is off.");
    check(decodeAerialSetups(encodeAerialSetups(noAerialSetups)) == noAerialSetups, "An empty checklist survives saving.");
    check(selectedAerialSetupName(wall, 3) == aerialSetupNames[1] && !selectedAerialSetupName(wall, 0), "The HUD names the selected setup.");
    for (int mask = 0; mask <= allAerialSetupBits; ++mask)
        check(decodeAerialSetups(encodeAerialSetups(mask)) == mask, "Every aerial selection survives saving.");
    check(decodeAerialSetups(3) == 60 && decodeAerialSetups(6) == 32, "Legacy filters migrate to their specific setups.");
    check(decodeAerialSetups(7) == 0 && decodeAerialSetups(-64) == 0, "Unknown saved filters fall back to all setups.");
    PackShot farWall = wall, farGround = ground, backWall = ground, corner = ground;
    farWall.car.y = farGround.car.y = -2800.f;
    farWall.ball.y = farGround.ball.y = -2300.f;
    backWall.ball = {1500.f, -4900.f, 165.f};
    backWall.velocity.y = -300.f;
    corner.ball = {3300.f, -4300.f, 140.f};
    corner.velocity.x = 400.f;
    check(aerialSetupType(farWall) == 4 && aerialSetupType(farGround) == 3
        && aerialSetupType(backWall) == 6 && aerialSetupType(corner) == 5,
        "Separate cross-map starting surfaces, corner rolls and backwall rolls.");
    backWall.velocity.y = 450.f;
    corner.velocity.x = -450.f;
    check(aerialSetupType(backWall) != 6 && aerialSetupType(corner) != 5,
          "A feed moving away from the wall does not count as a roll-up.");
}

void checkBarrierPace()
{
    const auto close = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    check(barrierPaceForDistance(1000.f) == 1.f && barrierPaceForDistance(3000.f) == 1.f,
          "A close setup keeps the full barrier pace.");
    check(close(barrierPaceForDistance(5500.f), 0.725f), "The barrier slows evenly between 3000 and 8000.");
    check(close(barrierPaceForDistance(8000.f), 0.45f) && close(barrierPaceForDistance(12000.f), 0.45f),
          "A far setup stops slowing at 0.45.");
}

int main(int argc, char** argv)
{
    checkBarrierPace();
    checkNativePauseMenu();
    checkTrainingStreak();
    checkDailyStreakRestore();
    checkAerialSetupSelection();
#ifdef _WIN32
    checkMenuInputHook();
#endif
    if (argc > 1) checkMechanicsCatalogs(argv[1]);
    checkImportedShots();
    const auto hole = opening(1000, 490, 0, 0);
    const auto tight = opening(420, 310, 360, 180);
    const auto wide = opening(2000, 800, 1000, 999);
    check(wide.left == -goalHalfWidth && wide.right == goalHalfWidth
        && wide.bottom == 0 && wide.top == goalHeight, "Opening stays in the goal.");
    const auto panels = blockedPanels(tight);
    float area = 0;
    for (const auto panel : panels) {
        area += (panel.right - panel.left) * (panel.top - panel.bottom);
    }
    check(std::abs(area + 420 * 310 - 2 * goalHalfWidth * goalHeight) < 1,
          "Four panels cover everything outside the aperture.");

    const Position fast{100, 5900, -180};
    const auto sweep = [&](float x, float z, Rectangle target) {
        return blockerRebound({x, 4600, z}, {x, 5320, z}, fast, standardRadius, target);
    };
    check(!blockerRebound({889, 5000, 639}, {889, 5250, 639}, fast, 10, hole),
          "The rounded goal corner leaves a miss to native physics.");
    check(blockerRebound({169, 5000, 199}, {169, 5250, 199}, fast, 12, tight).has_value(),
          "A shot can clip the rounded corner of an otherwise open target.");
    const auto upperLeft = opening(700, 425, -goalHalfWidth, goalHeight - 425);
    check(!blockerRebound({-820, 5000, 550}, {-820, 5260, 550}, fast, 24, upperLeft),
          "Coincident post and opening corners leave no invisible blocker.");
    check(!sweep(0, 94, hole), "A low center shot with full clearance passes.");
    check(!sweep(360, 340, tight), "A clean shot into the raised right opening passes.");
    check(sweep(360, 190, tight).has_value(), "The ball clips the lower panel of a raised opening.");
    check(sweep(360, 440, tight).has_value(), "The ball clips the upper panel from below.");
    check(sweep(450, 120, hole).has_value(), "Center inside but edge outside is blocked.");
    check(sweep(-730, 200, hole).has_value(), "The left panel blocks a fast shot across a sparse sample.");
    check(!sweep(880, 625, wide), "A full-size opening leaves the native posts and crossbar alone.");
    check(!sweep(1250, 120, hole) && !sweep(0, 820, hole), "Wide and high misses keep native physics.");
    {
        // The closed barrier reaches exactly one ball radius above the crossbar line and no further.
        const auto closedAt = [&](float z) { return blockerRebound({0, 4600, z}, {0, 5320, z}, fast, standardRadius, {}); };
        check(closedAt(goalHeight + standardRadius - 8.f).has_value() && !closedAt(goalHeight + standardRadius + 8.f),
              "A closed barrier blocks balls whose edge touches its top and leaves higher ones to the wall.");
    }
    check(!blockerRebound({640, 5050, 120}, {640, 4920, 120}, {0, -800, 0}, standardRadius, hole),
          "Balls moving back onto the field do not rebound again.");
    for (float sign : {-1.f, 1.f}) {
        const auto a = orient({0, 4690 * sign, 200}, sign);
        const auto b = orient({0, 5340 * sign, 200}, sign);
        const auto v = orient({0, 5700 * sign, 0}, sign);
        const auto closed = blockerRebound(a, b, v, standardRadius, {});
        check(closed && closed->location.y < blockerY && closed->velocity.y < 0,
              "A fast shot comes back out of the disabled goal at either end.");
        check(!blockerRebound(a, b, v, standardRadius, goalMouth),
              "The scoring goal remains open when its barrier is disabled.");
        check(!blockerRebound({0, 4690, 910}, {0, 5340, 910}, v, standardRadius, {}),
              "The disabled goal leaves the arena wall above the crossbar in control.");
    }
    check(blockerRebound({360, 4850, 120}, {490, 5160, 120}, {1150, 2800, 0}, standardRadius, hole)
              .has_value(), "An oblique shot can enter cleanly and clip the side as it crosses.");
    const auto impact = sweep(700, 200, hole);
    check(impact && impact->location.y < blockerY - standardRadius && impact->velocity.y < 0
        && impact->velocity.x == fast.x && impact->velocity.z == fast.z,
          "Blocked balls are pushed in front of the plane and reflect only their depth velocity.");

    for (std::size_t i = 0; i < testShotCount; ++i) {
        const auto openingArea = [i](Difficulty level) {
            const auto target = targetOpening(level, i);
            return (target.right - target.left) * (target.top - target.bottom);
        };
        check(openingArea(Difficulty::fullGoal) > openingArea(Difficulty::easy)
            && openingArea(Difficulty::easy) > openingArea(Difficulty::medium)
            && openingArea(Difficulty::medium) > openingArea(Difficulty::hard),
            "Every shot gets strictly less open area at higher difficulty.");
    }
    int offCenter = 0;
    int raised = 0;
    for (std::size_t i = 0; i < 10; ++i) {
        const auto target = targetOpening(Difficulty::hard, i);
        offCenter += std::abs(target.left + target.right) > 100;
        raised += target.bottom > 150;
    }
    check(offCenter == 8 && raised == 4, "Post and upper-corner targets are more common than center targets.");
    const PackShot roller{{0, 100, 17}, {0, 500, 93}, {0, 700, 0}, 0, 0, 0, "", 1};
    const PackShot midfield{{0, -200, 17}, {0, 200, 300}, {0, 700, -160}, 0, 0, 0, "", 1};
    check(needsGroundOpening(roller, 2, 1) && needsGroundOpening(midfield, 0, 1)
        && !needsGroundOpening(midfield, 1, 1), "Rolling feeds and Beginner midfield starts keep ground access.");
    const PackShot original{{100, -350, 17}, {-400, 1700, 200}, {500, 650, -25},
                            120, 2048, 512, "D7F8-FD53-98D1-DAFE", 21};
    const auto mirrored = mirrorShot(original);
    check(mirrored.car.x == -100 && mirrored.ball.x == 400 && mirrored.velocity.x == -500
          && mirrored.car.y == original.car.y && mirrored.ball.z == original.ball.z
          && mirrored.yaw == 30720 && mirrored.pitch == original.pitch && mirrored.roll == -512,
          "Mirroring reflects lateral motion, heading and roll across the pitch.");
    const auto standard = targetOpening(Difficulty::medium, 0);
    const auto intermediate = targetOpening(Difficulty::medium, 0, true, 1);
    check(intermediate.right - intermediate.left > standard.right - standard.left && intermediate.top > standard.top,
          "Regular Intermediate targets provide wider and taller openings.");
    for (int tier = 0; tier < 3; ++tier) {
        const auto narrower = targetOpening(Difficulty::medium, 0, true, tier, -.06f);
        const auto wider = targetOpening(Difficulty::medium, 0, true, tier, .06f);
        check(wider.right - wider.left > narrower.right - narrower.left && wider.top > narrower.top
              && narrower.bottom == 0 && wider.bottom == 0, "Variation preserves ground access while changing aperture size.");
    }
    const auto third = targetOpening(Difficulty::medium, 3, false, 1, .06f);
    const auto otherSide = mirrorOpening(third);
    check(std::abs((third.right - third.left) - 2 * goalHalfWidth / 3) < .001f
          && third.top == goalHeight && third.bottom == 0
          && third.left == -goalHalfWidth && otherSide.right == goalHalfWidth,
          "The tall Intermediate variant mirrors to the opposite full-height third.");
    check(!sweep(-600, 94, third) && sweep(0, 150, third).has_value(),
          "The tall opening admits grounded shots only on its open side.");
    const PackShot silverRoll{{0, 200, 17}, {0, 500, 105}, {0, 1500, 290}, 0, 0, 0,
                              "0D9C-60FB-5E12-1D4D", 1};
    check(longShot(PackShot{{1961.6f, -3545.f, 32.7f}, {-1971.7f, -3078.f, 785.6f}, {}, 0, 0, 0, "TEST-0000-0000-0009", 1})
        && !longShot(midfield), "A start behind the halfway line is a long shot; one at midfield is not.");
    check(needsGroundOpening(silverRoll, 0, 1), "The reviewed Silver Shots roller keeps a ground opening.");
    check(targetOpening(Difficulty::hard, 2, true).bottom == 0
        && !sweep(-600, 94, targetOpening(Difficulty::hard, 2, true)), "A low shot fits through the forced ground opening.");
    check(shrunkBall(.01f) && !shrunkBall(1.f) && shrunkBall(.6f, .99f),
          "A ball made smaller is put back to size.");
    check(!shrunkBall(0.f) && !shrunkBall(0.f, .99f),
          "A ball the game has just made reports no scale and is left alone.");
    check(resetToKickoff({1100, 2050, 94}, {0, 0, 94}, {}, standardRadius),
          "A native teleport to the center without a hook still requests the current shot.");
    check(resetToKickoff({1100, 2050, 94}, {0, 0, 175}, {0, 0, 400}, standardRadius),
          "A native reset that has already bounced vertically still requests the current shot.");
    check(!resetToKickoff({0, -40, 94}, {0, 0, 94}, {0, 110, 0}, standardRadius),
          "A ball rolling slowly to the center does not restart the attempt.");
    check(!resetToKickoff({0, -40, 115}, {0, 0, 175}, {0, 0, 400}, standardRadius)
        && !resetToKickoff({1100, 2050, 94}, {0, 0, 175}, {250, 0, 400}, standardRadius),
          "Ordinary bounces and balls traveling across midfield do not look like native resets.");
    check(!resetToKickoff({0, 800, 94}, {0, 0, 200}, {}, standardRadius),
          "An aerial ball near the center is not a native kickoff.");

    for (const Position normal : {Position{0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {.7f, .5f, .4f}, {.14f, 0, .99f}}) {
        check(!shouldRetryWallHit(Exercise::striker, false, normal),
              "An untouched Shooting Accuracy feed can bounce off the wall or its lower curve.");
        check(shouldRetryWallHit(Exercise::striker, true, normal)
            && !shouldRetryWallHit(Exercise::doubleTaps, true, normal)
            && !shouldRetryWallHit(Exercise::aerialShots, true, normal),
              "Wall contacts, including the lower curve, retry only in Shooting Accuracy after a player touch.");
    }
    for (const Position normal : {Position{0, 0, 1}, {.001f, 0, 1}, {0, 0, -1}, {.14f, 0, -.99f}}) {
        check(!shouldRetryWallHit(Exercise::striker, true, normal),
              "Floor and ceiling contacts follow the ordinary attempt rules after a player touch.");
    }
    check(shouldRetryWallHit(Exercise::striker, true, {0, .14f, -.99f}, true)
        && !shouldRetryWallHit(Exercise::striker, false, {0, .14f, -.99f}, true)
        && !shouldRetryWallHit(Exercise::striker, true, {0, 0, -1}, true),
          "The upper back-wall curve retries after a touch, while a flat ceiling still does not.");
    for (const float side : {-1.f, 1.f}) {
        const float plane = side * blockerY;
        check(reboundedFromBackWall({0, side * 4980, 1050}, side * 1700, -side * 850, plane)
            && reboundedFromBackWall({1500, side * 4750, 175}, side * 1300, -side * 95, plane),
              "Both end walls recognize rebounds between contact samples, including the lower curve.");
        check(!reboundedFromBackWall({0, side * 2600, 1050}, side * 1700, -side * 850, plane)
            && !reboundedFromBackWall({0, side * 4980, 1050}, side * 1700, side * 1300, plane),
              "A midfield reversal and a shot still traveling toward the goal do not look like a wall rebound.");
    }
    for (const float side : {-1.f, 1.f})
        for (const float end : {-1.f, 1.f}) {
            check(reboundedFromSideWall({side * 3950, end * 2000, 300}, {side * 900, end * 700, 0}, {-side * 500, end * 650, 0})
                && reboundedFromSideWall({side * 3000, end * 4800, 300}, {side * 700, end * 900, 0}, {-side * 600, -end * 400, 0}),
                  "Side walls and corners recognize rebounds between contact samples.");
            check(!reboundedFromSideWall({side * 3950, end * 2000, 300}, {side * 900, end * 700, 0}, {side * 880, end * 690, 0})
                && !reboundedFromSideWall({side * 900, end * 4800, 300}, {side * 700, end * 900, 0}, {-side * 600, end * 800, 0}),
                  "Rolling along the side wall or clipping a post is not a side rebound.");
        }
    check(openingEnclosed({-500, 500, 80, 440}) && !openingEnclosed({-500, 500, 0, 440})
        && !openingEnclosed({-goalHalfWidth, 500, 80, 440}),
          "Apertures that open at the ground or a post have no enclosing border.");
    const auto hasBorderAt = [](const std::vector<Line>& edges, ScreenPoint point) {
        const ScreenOcclusion sample{{{point.x - 1, point.y - 1}, {point.x + 1, point.y - 1},
                                     {point.x + 1, point.y + 1}, {point.x - 1, point.y + 1}}};
        return std::ranges::any_of(edges, [&](Line edge) { return sample.coveredInterval(edge).has_value(); });
    };
    for (const float side : {-1.f, 1.f}) {
        const Rectangle hole{0, goalHalfWidth, 0, 565};
        const auto border = goalBarrierBorder(side > 0 ? hole : mirrorOpening(hole));
        check(!hasBorderAt(border, {side * 450, 0}) && !hasBorderAt(border, {side * goalHalfWidth, 250}),
              "The floor and post strokes end at a side opening in either orientation.");
        check(hasBorderAt(border, {-side * 450, 0}) && hasBorderAt(border, {side * 450, goalHeight}),
              "The outer border remains wherever barrier material meets the goal mouth.");
    }
    check(!hasBorderAt(goalBarrierBorder({-400, 400, 150, goalHeight}), {0, goalHeight})
        && hasBorderAt(goalBarrierBorder({-400, 400, 150, 450}), {0, goalHeight})
        && hasBorderAt(goalBarrierBorder({}), {0, 0}),
          "An opening at the crossbar interrupts the stroke, while enclosed and solid previews preserve it.");

    checkOcclusion();
    checkPlaylist();
    checkDefenseCatalog();
    checkControllerMenuHold();
    checkDeveloperReviewTrials();
    {
        const auto start = backboardPanelBounds(Difficulty::medium, 1, 0.f);
        const auto early = backboardPanelBounds(Difficulty::medium, 1, .32f);
        const auto end = backboardPanelBounds(Difficulty::medium, 1, 10.f);
        const auto late = backboardPanelBounds(Difficulty::medium, 1, 12.f);
        const auto opposite = backboardPanelBounds(Difficulty::medium, -1, 10.f);
        const auto easy = backboardPanelBounds(Difficulty::easy, 1, 0.f);
        check(start.left > goalHalfWidth && early.left < start.left && early.left > end.left
              && end.bottom > goalHeight && end.left == late.left && end.bottom == late.bottom
              && end.left == -opposite.right,
              "The backboard blocker moves gradually from outside the post, then holds position.");
        check(easy.right - easy.left == 360.f && easy.top - easy.bottom == 240.f,
              "Easy uses the enlarged 2.5x panel.");
        constexpr float step = 1.f / 120.f;
        const float parked = advanceBackboardPanel(Difficulty::easy, 0.f, step, 2000.f, 2000.f);
        const float moving = advanceBackboardPanel(Difficulty::easy, parked, step, 2000.f, 100.f);
        const float retreat = advanceBackboardPanel(Difficulty::easy, moving, step, 2000.f, 2200.f);
        check(parked == 0.f && moving == step && retreat == moving,
              "The backboard panel follows approach distance at car speed and does not snap back.");
        const float x = (end.left + end.right) * .5f;
        const float z = (end.bottom + end.top) * .5f;
        const float plane = blockerY - backboardPanelInset;
        check(backboardPanelRebound({x, plane - 200.f, z}, {x, plane - 40.f, z},
                                    {0.f, 1000.f, 0.f}, standardRadius, end, plane).has_value()
              && !backboardPanelRebound({x, plane - 200.f, 300.f}, {x, plane - 40.f, 300.f},
                                        {0.f, 1000.f, 0.f}, standardRadius, end, plane),
              "Backboard collision hits the elevated panel and leaves the goal mouth clear.");
    }
    checkMenuNavigation();
    checkStreakRecords();
    checkGoalTargets();
    checkPlaylistShuffle();

    // Moving opening oscillates cleanly inside goal mouth without resizing.
    const auto baseHole = targetOpening(Difficulty::medium, 1, true, 0, 0.f);
    const auto moved0 = movingTargetOpening(Difficulty::medium, 1, true, 0, 0.f, 0.f);
    const auto moved1 = movingTargetOpening(Difficulty::medium, 1, true, 0, 0.f, 1.5f);
    check(moved0.left >= -goalHalfWidth && moved0.right <= goalHalfWidth
        && moved1.left >= -goalHalfWidth && moved1.right <= goalHalfWidth
        && std::abs((moved0.right - moved0.left) - (baseHole.right - baseHole.left)) < 1.f
        && std::abs(moved0.left - moved1.left) > 20.f,
          "Moving opening keeps its dimensions and translates smoothly inside the goal.");

    // Realistic keeper scales up with difficulty and sweeps rebound collisions.
    const auto easyKeeper = keeperBlockerPolygon(Difficulty::easy, 0.f);
    const auto mediumKeeper = keeperBlockerPolygon(Difficulty::medium, 0.f);
    const auto hardKeeper = keeperBlockerPolygon(Difficulty::hard, 0.f);
    auto xSpan = [](const Polygon& p) {
        float lo = 1e6f, hi = -1e6f;
        for (const auto& pt : p) { lo = std::min(lo, pt.x); hi = std::max(hi, pt.x); }
        return hi - lo;
    };
    check(easyKeeper.size() >= 10 && xSpan(hardKeeper) > xSpan(easyKeeper) + 200.f,
          "Realistic keeper grows wider on harder difficulties.");
    const auto top = [](const Polygon& p) {
        return std::max_element(p.begin(), p.end(), [](auto a, auto b) { return a.y < b.y; })->y;
    };
    check(std::abs(xSpan(easyKeeper) - 230.f) < .01f && std::abs(top(easyKeeper) - 140.f) < .01f,
          "Easy keeper is a rounder oval covering about the same area as the old 325 by 100 shape.");
    check(std::abs(xSpan(mediumKeeper) - 405.f) < .01f && std::abs(top(mediumKeeper) - 300.f) < .01f
        && xSpan(mediumKeeper) > xSpan(easyKeeper) && top(mediumKeeper) > top(easyKeeper),
          "Medium keeper gives up some coverage and remains bigger than Easy.");
    check(std::abs(xSpan(hardKeeper) - 630.f) < .01f && std::abs(top(hardKeeper) - 405.f) < .01f,
          "Hard keeper is ten percent smaller than the 700 by 450 preset.");
    const auto keeperHit = keeperRebound({0, blockerY - 140, 93}, {0, blockerY + 20, 93},
                                         {0, 1800, 0}, standardRadius, easyKeeper);
    const auto keeperMiss = keeperRebound({820, blockerY - 140, 560}, {820, blockerY + 20, 560},
                                          {0, 1800, 0}, standardRadius, easyKeeper);
    check(keeperHit.has_value() && keeperHit->velocity.y < 0 && !keeperMiss.has_value(),
          "Realistic keeper blocks central shots and leaves open corners clear.");
    const float keeperTop = top(easyKeeper);
    const auto descending = [&](Position from, Position to) {
        return keeperRebound(from, to, {0, 1300, -500}, standardRadius, easyKeeper);
    };
    check(!descending({0, blockerY - 10, keeperTop + 120}, {0, blockerY + 45, keeperTop + 65}),
          "A ball that clears the top on the way in must not be pushed onto the field by a rear-side overlap.");
    check(descending({0, blockerY - 100, keeperTop + 115}, {0, blockerY + 25, keeperTop + 65}).has_value(),
          "A descending ball still rebounds when its leading surface grazes the visible top.");

    std::mt19937 keeperRng(17);
    const auto firstSpawn = startKeeper(Difficulty::easy, keeperRng);
    const auto retrySpawn = startKeeper(Difficulty::easy, keeperRng);
    check(firstSpawn.centerX != retrySpawn.centerX && firstSpawn.pace != retrySpawn.pace
        && firstSpawn.bottom == 0.f && retrySpawn.bottom == 0.f, "Keeper placement and pace vary but starts stay grounded.");
    {
        // A ball still well out from the net: harder keepers have already committed toward it.
        float reach[3]{};
        int i = 0;
        for (auto difficulty : {Difficulty::easy, Difficulty::medium, Difficulty::hard}) {
            KeeperMotion keeper{0, 0, 1.f};
            for (int step = 0; step < 240; ++step) advanceKeeper(keeper, difficulty, {3000, 1900, 100}, 1.f / 120.f);
            reach[i++] = keeper.centerX;
        }
        check(reach[1] > reach[0] && reach[2] > reach[1],
              "Harder keepers react to a ball that is still further from the net.");
    }
    for (auto difficulty : {Difficulty::easy, Difficulty::medium, Difficulty::hard}) {
        KeeperMotion parked{400, 0, 1.f};
        for (int i = 0; i < 600; ++i) advanceKeeper(parked, difficulty, {3200, 0, 100}, 1.f / 120.f);
        check(std::abs(parked.centerX) < 40.f, "Keeper returns to the middle while the ball is far up the pitch.");
        KeeperMotion slow{0, 0, .75f}, fast{0, 0, 1.25f};
        advanceKeeper(slow, difficulty, {3200, 3500, 1500}, .1f);
        advanceKeeper(fast, difficulty, {3200, 3500, 1500}, .1f);
        check(slow.centerX > 0 && fast.centerX > slow.centerX && fast.centerX <= 80.f
            && fast.bottom == 0.f, "Keeper moves laterally while a wide ball is still out of jumping range.");
        float maxAirTime = 0.f, airTime = 0.f;
        for (int i = 0; i < 54; ++i)
            advanceKeeper(fast, difficulty, {0, 4500, 650}, 1.f / 120.f);
        const auto raised = keeperBlockerPolygon(difficulty, fast);
        check(std::all_of(raised.begin(), raised.end(), [](auto p) {
            return std::abs(p.x) <= goalHalfWidth && p.y > 95.f && p.y <= goalHeight + .001f;
        }), "Raised keeper stays inside the net at every difficulty.");
        const auto lowest = std::min_element(raised.begin(), raised.end(), [](auto a, auto b) { return a.y < b.y; });
        check(lowest != raised.end() && std::abs(lowest->x - fast.centerX) < .01f
            && std::abs(lowest->y - fast.bottom) < .01f
            && std::count_if(raised.begin(), raised.end(), [&](auto p) { return p.y <= fast.bottom + .01f; }) == 1,
            "Raised keeper has a rounded underside with a single lowest point at its center.");
        if (difficulty == Difficulty::easy) {
            const auto shotAtHeight = [&](float height) {
                return keeperRebound({fast.centerX, blockerY - 140, height},
                                     {fast.centerX, blockerY + 20, height},
                                     {0, 1800, 0}, standardRadius, raised);
            };
            check(shotAtHeight(fast.bottom + 20.f).has_value() && !shotAtHeight(standardRadius).has_value(),
                "Raised keeper blocks the elevated shot and lets a ground shot pass underneath.");
        }
        airTime = 54.f / 120.f;
        for (int i = 0; i < 720; ++i) {
            advanceKeeper(fast, difficulty, {0, 4500, 650}, 1.f / 120.f);
            airTime = fast.bottom > 0.f ? airTime + 1.f / 120.f : 0.f;
            maxAirTime = std::max(maxAirTime, airTime);
        }
        check(maxAirTime > .5f && maxAirTime <= 1.f, "Keeper lands within one second, even when a high ball stays nearby.");
        for (int i = 0; i < 720; ++i)
            advanceKeeper(fast, difficulty, {-3200, 3500, standardRadius}, 1.f / 120.f);
        check(fast.centerX < -300.f && fast.bottom < 1.f,
            "Keeper recovers toward a low ball across the goal.");
    }

    // Realistic boost scales sensibly by shot type.
    PackShot closeShot{{0, 3200, 17}, {0, 3600, 93}, {0, 0, 0}, 0, 0, 0, "TEST-0000-0000-0001", 1};
    PackShot farAerial{{0, -3500, 17}, {0, -3000, 800}, {0, 0, 0}, 0, 0, 0, "TEST-0000-0000-0002", 1};
    const int closeBoost = realisticStartBoost(Exercise::striker, closeShot, 0);
    const int farBoost = realisticStartBoost(Exercise::aerialShots, farAerial, 2);
    check(closeBoost >= 20 && closeBoost <= 45 && farBoost >= 85 && farBoost <= 100 && farBoost > closeBoost,
          "Realistic starting boost scales with distance and aerial demand.");

    // Shot flag JSON formatting escapes quotes and tags cleanly.
    const auto json = formatShotFlagJson({
        "2026-12-06 01:00:00", "Striker", "Intermediate", 4, "ABCD-1234-5678-9012", 2,
        true, "Medium (Realistic Keeper)", "Realistic", {"Weird Bounce", "Bot Laggy"}, "Hits \"seam\" awkwardly"
    });
    check(json.find("\"mirrored\":true") != std::string::npos
        && json.find("Hits \\\"seam\\\" awkwardly") != std::string::npos
        && json.find("\"Weird Bounce\",\"Bot Laggy\"") != std::string::npos,
          "Shot flag JSON escapes descriptions and preserves metadata.");

    // Track A2 streak milestones, daily seeding, rank bracket mapping, and UTC calendar stepping.
    check(streakMilestoneTier(2) == 0 && streakMilestoneTier(3) == 1 && streakMilestoneTier(5) == 2
        && streakMilestoneTier(8) == 3 && streakMilestoneTier(12) == 4 && streakMilestoneTier(15) == 5,
          "On-fire streak tiers activate at 3, 5, 8, 12, and 15.");
    check(isStreakMilestone(3) && isStreakMilestone(5) && isStreakMilestone(8)
        && isStreakMilestone(12) && isStreakMilestone(15) && isStreakMilestone(20) && !isStreakMilestone(4),
          "Streak milestone trigger fires on exact thresholds.");
    check(dailyChallengeSeed(20261206, 1) == dailyChallengeSeed(20261206, 1)
        && dailyChallengeSeed(20261206, 1) != dailyChallengeSeed(20261206, 2)
        && dailyChallengeSeed(20261206, 1) != dailyChallengeSeed(20261207, 1),
          "Daily challenge seed is deterministic per UTC date and rank bracket.");
    DailyMechanics mechanics;
    mechanics.touch(false);
    check(mechanics.qualifies(0) && !mechanics.qualifies(1) && !mechanics.qualifies(2) && !mechanics.qualifies(5),
          "An ordinary touch qualifies for a goal objective only.");
    mechanics.touch(true);
    check(mechanics.qualifies(2) && !mechanics.qualifies(1) && !mechanics.qualifies(5),
          "An aerial touch alone qualifies for neither a double tap nor a flip reset.");
    mechanics.backboard = true;
    mechanics.touch(false);
    check(!mechanics.qualifies(1), "A grounded follow-up does not qualify for a double tap.");
    mechanics.touch(true);
    check(mechanics.qualifies(6) && !mechanics.qualifies(1),
          "A supplied backboard rebound only qualifies for the rebound objective.");
    mechanics.madeBackboardRebound = true;
    mechanics.touch(true);
    check(mechanics.qualifies(1) && !mechanics.qualifies(5),
          "A separate airborne follow-up after the backboard qualifies for a double tap.");
    check(rankTierToBracket(0) == 0 && rankTierToBracket(12) == 0
        && rankTierToBracket(13) == 1 && rankTierToBracket(18) == 1
        && rankTierToBracket(19) == 2 && rankTierToBracket(22) == 2,
          "SkillRank tier maps cleanly to Striker's Bronze-Plat, Diamond-Champ, and GC-SSL brackets.");
    check(previousUtcDateKey(20260301) == 20260228 && previousUtcDateKey(20240301) == 20240229
        && previousUtcDateKey(20260101) == 20251231,
          "UTC previous-day helper handles month boundaries, leap years, and New Year's Day.");

    // Shortest-path SLERP avoids 360-degree flips across opposite-hemisphere quaternions.
    const float c22 = std::cos(std::numbers::pi_v<float> / 8.f);
    const float s22 = std::sin(std::numbers::pi_v<float> / 8.f);
    const auto slerped = slerpQuatShortest({c22, 0, 0, s22}, {-c22, 0, 0, -s22}, 0.5f);
    check(std::abs(std::abs(slerped.w) - c22) < 1e-4f && std::abs(std::abs(slerped.z) - s22) < 1e-4f,
          "Shortest-path SLERP stays at identical pose when endpoints have opposite signs.");
    // Mirroring yaw=45 deg across X=0 yields yaw'=135 deg (w'=sin 22.5, z'=cos 22.5).
    const auto mirroredQ = mirrorQuatX({c22, 0, 0, s22});
    check(std::abs(mirroredQ.w - s22) < 1e-4f && std::abs(mirroredQ.z - c22) < 1e-4f
        && std::abs(mirroredQ.x) < 1e-5f && std::abs(mirroredQ.y) < 1e-5f,
          "X-axis quaternion mirror maps +45 deg yaw to +135 deg yaw.");

    // A constant-acceleration segment goes from 100 to 200 uu/s in 0.1 s.
    const auto midpoint = defense::sampleCarAxis(0.f, 15.f, 100.f, 200.f, .1f, .5f);
    check(std::abs(midpoint.position - 6.25f) < 1e-4f && std::abs(midpoint.velocity - 150.f) < 1e-3f,
          "Recorded car position and its physics velocity follow the same curve.");
    for (const auto& sc : defense::recorded::scenarios) {
        for (size_t i = 1; i < sc.attackerCount; ++i) {
            const auto& a = sc.attacker[i - 1];
            const auto& b = sc.attacker[i];
            const auto end = defense::sampleCarAxis(a.pos.x, b.pos.x, a.vel.x, b.vel.x, b.time - a.time, 1.f);
            check(std::abs(end.position - b.pos.x) < .01f && std::abs(end.velocity - b.vel.x) < .1f,
                  "Car interpolation reaches recorded position and velocity at the sample boundary.");
        }
    }

    // GroundGameBot reacts to rising ball with Retreat and responds to rank pressure.
    ground_game::Defender bot(5);
    ground_game::Observation obs;
    obs.car = {100, 1200, 17};
    obs.forward = {0, -1, 0};
    obs.up = {0, 0, 1};
    obs.attacker = {0, -1000, 17};
    obs.ball = {0, -980, 320};
    obs.ballVelocity = {0, 1100, 420};
    obs.boost = 50;
    obs.goalSign = 1;
    ground_game::Input cmd;
    for (int t = 0; t < 20; ++t) cmd = bot.step(obs, 1);
    check(cmd.mode == ground_game::Mode::Retreat,
          "GroundGameBot switches to Retreat when a rising flick/shot climbs overhead.");
    bot.reset(5);
    for (int repeat = 0; repeat < 30; ++repeat)
        check(bot.stepAtFrame(obs, 40).mode == ground_game::Mode::Hold,
              "Repeated input callbacks for one frame count as one observation.");
    for (int frame = 41; frame <= 52; ++frame)
        cmd = bot.stepAtFrame(obs, frame);
    check(cmd.mode == ground_game::Mode::Retreat && cmd.throttle > 0,
          "Distinct physics frames release the defender's reaction delay.");
    bot.reset(5);
    check(bot.stepAtFrame(obs, 52).mode == ground_game::Mode::Hold,
          "Retry clears the cached command even within the same frame.");

    // Shot variance. tests/sim/VariationScreen.cpp proves the bounds keep each shot's structure. This checks how they are applied.
    check(playVarianceReach == 4.f, "Normal training uses the selected 4x variance reach.");
    PackShot baseVarShot{{0, 2000, 17}, {500, 2500, 120}, {1000, 1200, 200}, 0, 16384, 0, "TEST-0000-0000-0003", 1};
    ShotSetup variedSetup{1, false, 0.f, 0.8f, -0.7f, 0.9f, -0.5f, .6f, -.4f};
    const auto stranger = applyScreenedVariation(Exercise::striker, 0, variedSetup, baseVarShot);
    check(stranger.velocity.x == baseVarShot.velocity.x && stranger.car.x == baseVarShot.car.x && stranger.yaw == baseVarShot.yaw,
          "A shot that was never screened in its slot plays exactly as authored.");
    {
        PackShot ceiling = baseVarShot;
        ceiling.packCode = "3454-D3F9-62AC-3EC8";
        ceiling.sourceRound = 8;
        ShotSetup setup{8, false, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
        const auto varied = applyScreenedVariation(Exercise::doubleTaps, 1, setup, ceiling, 100, playVarianceReach);
        check(varied.ball.x == ceiling.ball.x && varied.ball.y == ceiling.ball.y
              && varied.velocity.x == ceiling.velocity.x && varied.velocity.y == ceiling.velocity.y
              && varied.velocity.z == ceiling.velocity.z,
              "Intermediate Double Taps 9 preserves the ceiling-bounce feed under full variance.");
    }
    {
        // Striker shots from behind halfway play at 2.5 times their bounds, and the others keep the full reach.
        std::ifstream in(std::filesystem::path{argv[1]} / "AscendTraining-packs-066.txt");
        const auto shots = loadPackCatalog(in, false, false);
        std::size_t longOnes = 0, eased = 0, others = 0;
        for (int tier = 0; shots && tier < 3; ++tier) {
            for (std::size_t i = 0; i < shots->at(tier).size(); ++i) {
                const auto& shot = shots->at(tier)[i];
                const auto bounds = shotEnvelope(Exercise::striker, tier, i, shot);
                if (!bounds.shiftX || shot.car.y >= 0) continue;
                ShotSetup setup{i, false}; setup.shiftX = .25f;
                const auto at = [&](float reach) { return applyScreenedVariation(Exercise::striker, tier, setup, shot, 100, reach).ball.x; };
                if (longShot(shot)) { ++longOnes; eased += at(playVarianceReach) == at(strikerLongShotReach); }
                else others += bounds.widest > 3.f && at(playVarianceReach) != at(strikerLongShotReach);
            }
        }
        check(longOnes > 10 && eased == longOnes, "Long Striker shots vary by at most 2.5 times their bounds.");
        check(others > 0, "Other Striker shots keep the full variance reach.");
    }
    {
        // Aerial Intermediate shot 13 (index 12) is screened to 8.28% speed, of which half is played. Its rolls are pushed
        // toward the edges, never past them.
        constexpr float played = .0828f * ballSpeedShare;
        PackShot aerial = baseVarShot;
        aerial.packCode = "656F-E030-BBFA-37E9";
        aerial.sourceRound = 2;
        const float feed = std::hypot(1000.f, 1200.f);
        const auto speedRatio = [&](Exercise exercise, int tier, float roll, int percent = 100) {
            ShotSetup setup{12, false, 0.f, roll};
            const auto moved = applyScreenedVariation(exercise, tier, setup, aerial, percent);
            return std::hypot(moved.velocity.x, moved.velocity.y) / feed;
        };
        check(std::abs(speedRatio(Exercise::aerialShots, 1, .5f) - (1.f + std::sqrt(.5f) * played)) < .001f,
              "Aerial Intermediate rolls are stretched toward the screened edges.");
        check(std::abs(speedRatio(Exercise::aerialShots, 1, 1.f) - (1.f + played)) < .001f
              && std::abs(speedRatio(Exercise::aerialShots, 1, -1.f) - (1.f - played)) < .001f,
              "A full roll still lands exactly on the screened bound.");
        check(std::abs(speedRatio(Exercise::aerialShots, 1, .5f, 0) - 1.f) < .001f
              && std::abs(speedRatio(Exercise::aerialShots, 1, .5f, 50) - (1.f + std::sqrt(.5f) * played / 2.f)) < .001f,
              "The variance slider scales the screened Aerial bounds after stretching the roll.");
        {
            // In play, 100% reaches playVarianceReach times the screened bound, and the slider still scales it down.
            ShotSetup setup{12, false, 0.f, 1.f};
            const auto at = [&](int percent) {
                const auto moved = applyScreenedVariation(Exercise::aerialShots, 1, setup, aerial, percent, playVarianceReach);
                return std::hypot(moved.velocity.x, moved.velocity.y) / feed;
            };
            check(std::abs(at(100) - (1.f + played * playVarianceReach)) < .001f
                  && std::abs(at(50) - (1.f + played * playVarianceReach / 2.f)) < .001f && std::abs(at(0) - 1.f) < .001f,
                  "Shot Variance at 100% plays several times the screened bound, and lower settings scale it down.");
            // The wider shift keeps a start beside a wall from being pushed through it.
            PackShot wall = aerial;
            wall.car = {3900, 0, 17}; wall.ball = {3950, 300, 120};
            ShotSetup out{12, false, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
            const auto pushed = applyScreenedVariation(Exercise::aerialShots, 1, out, wall, 100, playVarianceReach);
            check(pushed.car.x <= 3990.f && pushed.ball.x <= 3990.f && pushed.ball.x >= wall.ball.x,
                  "A widened shift never carries the car or ball out through a wall.");
            PackShot goalStart = aerial;
            goalStart.car = {150, -4750, 17}; goalStart.ball = {200, -3500, 300};
            ShotSetup backOut{12, false, 0.f, 0.f, 0.f, -1.f, 0.f, 0.f, -1.f};
            const auto safeGoal = applyScreenedVariation(Exercise::aerialShots, 1, backOut, goalStart, 100, playVarianceReach);
            check(std::abs(safeGoal.car.x) >= 1000.f || safeGoal.car.y >= -4850.f,
                  "Shot variation never pushes the car inside the opposite goal mouth.");
            PackShot doubleTap = baseVarShot;
            doubleTap.packCode = "6113-1A5D-9820-A454";
            doubleTap.sourceRound = 48;
            ShotSetup dtSetup{16, false, 0.f, 1.f};
            const auto variedDt = applyScreenedVariation(Exercise::doubleTaps, 2, dtSetup, doubleTap, 100, playVarianceReach);
            const auto rawDt = applyShotVariation(shotEnvelope(Exercise::doubleTaps, 2, 16, doubleTap), dtSetup, doubleTap, 100, playVarianceReach);
            check(std::abs((std::hypot(variedDt.velocity.x, variedDt.velocity.y) / feed - 1.f)
                           / ((std::hypot(rawDt.velocity.x, rawDt.velocity.y) / feed - 1.f) * ballSpeedShare)
                           - doubleTapVarianceShare) < .001f,
                  "Double Taps plays 40% tighter variance across its screened bounds.");
        }
        aerial.packCode = "E972-5851-A781-9331";
        aerial.sourceRound = 13;
        const auto advanced = applyScreenedVariation(Exercise::aerialShots, 2, ShotSetup{3, false, 0.f, .5f}, aerial);
        check(std::abs(std::hypot(advanced.velocity.x, advanced.velocity.y) / feed
                       - (1.f + std::sqrt(.5f) * .0455f * ballSpeedShare)) < .001f,
              "Advanced Aerials use the stronger roll within their screened bounds.");
    }
    {
        const ShotEnvelope bounds{8.f, 4.f, 90.f, 5.f, 200.f, 100.f};
        const auto moved = applyShotVariation(bounds, variedSetup, baseVarShot);
        // This car faces +Y, so its sideways offset is along X.
        check(std::abs(moved.car.x - (-81.f + 120.f)) < .5f && std::abs(moved.car.y - 1960.f) < .5f,
              "The car offset follows the car's own side, whichever way it faces.");
        check(std::abs(moved.ball.x - 620.f) < .01f && std::abs(moved.ball.y - 2460.f) < .01f,
              "A shifted play moves the ball with the car.");
        const float before = std::hypot(1000.f, 1200.f), after = std::hypot(moved.velocity.x, moved.velocity.y);
        check(std::abs(after / before - 1.064f) < .001f, "Feed speed varies by the screened percentage.");
        const auto still = applyShotVariation(bounds, ShotSetup{}, baseVarShot);
        check(still.car.x == 0.f && still.ball.y == 2500.f && still.yaw == 16384, "A centred draw is the original shot.");
        const auto left = mirrorShot(applyShotVariation(bounds, variedSetup, baseVarShot));
        check(std::abs(left.car.x + moved.car.x) < .01f && std::abs(left.ball.x + moved.ball.x) < .01f,
              "A mirrored shot keeps the mirrored variation.");
    }
    {
        constexpr std::array files{"AscendTraining-packs-066.txt", "DoubleTapShots.txt", "AerialShots.txt"};
        std::size_t row = 0, varied = 0, matched = 0;
        for (int ex = 0; ex < 3; ++ex) {
            std::ifstream in(std::filesystem::path{argv[1]} / files[ex]);
            const auto shots = loadPackCatalog(in, false, ex != 0);
            check(shots.has_value(), "The catalog loads for the variation table check.");
            if (!shots) continue;
            for (int tier = 0; tier < 3; ++tier) {
                check(shotVariationStart[ex][tier] == row, "The variation table starts each playlist where the catalog does.");
                for (std::size_t i = 0; i < shots->at(tier).size(); ++i, ++row) {
                    const auto& shot = shots->at(tier)[i];
                    matched += row < shotVariationRows.size() && shotVariationRows[row].round == shot.sourceRound
                        && shot.packCode == shotVariationRows[row].pack;
                    const auto bounds = shotEnvelope(static_cast<Exercise>(ex), tier, i, shot);
                    varied += bounds.any();
                    check(bounds.speedPct <= 9.f && bounds.angleDeg <= 5.f && bounds.carOffset <= 110.f && bounds.carYawDeg <= 6.f
                              && bounds.shiftX <= 320.f && bounds.shiftY <= 320.f, "Variation stays inside the screened limits.");
                }
            }
        }
        std::size_t still = 0, fast = 0, promoted = 0, unhinted = 0;
        for (int ex = 0; ex < 3; ++ex) {
            std::ifstream in(std::filesystem::path{argv[1]} / files[ex]);
            const auto shots = loadPackCatalog(in, false, ex != 0);
            if (!shots) continue;
            for (int level = 0; level < 3; ++level) for (const auto& shot : shots->at(level)) {
                const auto exercise = static_cast<Exercise>(ex);
                const float speed = startCarSpeed(exercise, shot, level);
                promoted += shot.promoted;
                still += speed <= 0.f;
                // Only speeds worked out here are limited; packs that store their own keep it.
                fast += shot.carSpeed <= 0.f && speed > (ex == 2 ? 1700.f : ex == 1 ? 1300.f : 450.f);
                if (ex == 2) {
                    const std::string_view hint = aerialShotHint(shot, level);
                    unhinted += hint.empty() || hint.find("ast aerial") != std::string_view::npos
                        || (level == 0 && hint.find("reset") != std::string_view::npos);
                }
            }
        }
        check(still == 3, "Every playlist shot starts with the car rolling, except three the finisher can't score that way.");
        check(fast == 0, "Added car speed stays well short of supersonic, and small in Striker.");
        check(promoted == 515, "Promoted New Shots and later wall shots are in the playlists and stay out of the benchmark.");
        check(unhinted == 0, "Every aerial shot has a hint, never a fast aerial, and no reset on Easy.");
        check(row == shotVariationRows.size() && matched == row,
              "Every catalog shot has a screened row. Rerun tests/sim/VariationScreen.cpp after changing a pack file.");
        check(varied * 10 > row * 9, "Nearly every pack shot varies.");
    }
    check(realisticStartBoost(Exercise::striker, baseVarShot, 0, 1) == 30,
          "Realistic starting boost reads screened per-shot recommendation.");

    // Aerial Shots spawn with 100 boost by default; only reduced near a full boost pad or closer to goal than midfield.
    PackShot aerialInt4{{-3173.314f, -4377.8774f, 25.0956f}, {-2939.45f, -3722.24f, 272.92f}, {0, 0, 0}, 0, 12851, 0, "FCDD-9CB0-B472-9D65", 7};
    PackShot aerialMid{{0, -800, 17}, {0, -200, 350}, {0, 0, 0}, 0, 16384, 0, "TEST-0000-0000-0004", 1};
    PackShot aerialClose{{0, 2600, 17}, {0, 3200, 350}, {0, 0, 0}, 0, 16384, 0, "TEST-0000-0000-0004", 1};
    PackShot aerialFar{{0, -4500, 17}, {0, -3900, 350}, {0, 0, 0}, 0, 16384, 0, "TEST-0000-0000-0005", 1};
    check(realisticStartBoost(Exercise::aerialShots, aerialInt4, 1, 3) < 100
          && realisticStartBoost(Exercise::aerialShots, aerialMid, 0) == 100
          && realisticStartBoost(Exercise::aerialShots, aerialFar, 1) == 100
          && realisticStartBoost(Exercise::aerialShots, aerialClose, 1) < 100,
          "Aerial realistic boost defaults to 100 and reduces only near a full pad or closer to goal than midfield.");
    check(timeAttackStartSeconds == 35.0f && timeAttackGoalBonusSeconds == 6.0f
              && timeAttackFastBonusSeconds == 7.0f && doubleTapTimeAttackBounceBonusSeconds == 6.0f
              && doubleTapTimeAttackNoBounceBonusSeconds == 8.0f && dailyChallengeTarget == 5,
          "Time Attack starts at 35s, gains +3s over the original 3/5s bonuses, and Daily Challenge uses 5 mixed shots.");
    constexpr auto easyTaps = timeAttackRules(Exercise::doubleTaps, 0);
    constexpr auto intermediateTaps = timeAttackRules(Exercise::doubleTaps, 1);
    constexpr auto advancedTaps = timeAttackRules(Exercise::doubleTaps, 2);
    check(easyTaps.start > intermediateTaps.start && intermediateTaps.start == 35.f
          && intermediateTaps.start > advancedTaps.start && easyTaps.clean > advancedTaps.clean
          && intermediateTaps.regular == 6.f && intermediateTaps.clean == 8.f,
          "Double Tap Time Attack scales by tier and awards more time for a clean goal.");
    check(!doubleTapShouldRetryFloor(false, true, true, true, false)
          && doubleTapShouldRetryFloor(true, true, true, true, false)
          && !doubleTapShouldRetryFloor(true, true, true, true, true)
          && doubleTapShouldRetryFloor(true, true, false, true, true),
          "Authored feed bounces are allowed before a touch; player bounces obey the surface and bounce rules.");
    check(survivalMaxHeartsForTier(0) == 5 && survivalMaxHeartsForTier(1) == 4
              && survivalMaxHeartsForTier(2) == 3,
          "Survival starts with 5/4/3 hearts by difficulty.");
    check(std::string_view(playModeNames[1]) == "Timed"
              && clampTimedMinutes(3) == 3 && clampTimedMinutes(17) == 17
              && clampTimedMinutes(0) == minimumTimedMinutes && clampTimedMinutes(121) == maximumTimedMinutes,
          "Timed mode preserves the chosen minutes inside its supported range.");

    {
        std::vector<GoalHitPoint> maps;
        addHeatmapShot(maps, {.25f, .5f, true, 0, 1, 1, 0});
        for (int i = 0; i < 400; ++i) addHeatmapShot(maps, {0.f, 0.f, false, 0, 1, 1, 3});
        check(maps.size() == heatmapShots + 1, "Each heat map keeps its own latest shots.");
        check(maps.front().mode == 0 && maps.front().scored, "A long run in one mode leaves the other heat maps alone.");
        for (const GoalHitPoint other : {GoalHitPoint{0, 0, false, 1, 1, 1, 0}, {0, 0, false, 0, 2, 1, 0},
                                         {0, 0, false, 0, 1, 2, 0}, {0, 0, false, 0, 1, 1, 1}})
            check(!maps.front().sameHeatmap(other), "Drill, difficulty, barrier and mode each have their own heat map.");
        const std::vector<GoalHitPoint> hits{
            {0.1f, 0.5f, true, 0, 0, 1},   // scored -> ignored
            {-0.6f, 0.8f, false, 0, 0, 1}, // Top Right (shooter-facing -X is right)
            {-0.5f, 0.7f, false, 0, 0, 1}, // Top Right
            {-0.7f, 0.9f, false, 0, 0, 1}, // Top Right
            {0.1f, 1.2f, false, 0, 0, 1},  // Crossbar / High
            {0.2f, 1.15f, false, 0, 0, 1}, // Crossbar / High
            {1.15f, 0.4f, false, 0, 0, 1}, // Wide Left
        };
        const auto zones = summarizeMissZones(hits, 3);
        check(zones.size() == 3 && zones[0].label == "Top Right" && zones[0].count == 3
                  && zones[1].label == "Crossbar / High" && zones[1].count == 2
                  && zones[2].label == "Wide Left" && zones[2].count == 1,
              "summarizeMissZones ranks shooter-facing miss zones and ignores scored shots.");

#include "SessionHistoryTests.inl"
#include "StatsHistoryTests.inl"
#include "ActivityStatsTests.inl"
    }

    // Track B 15 recorded Defense tracks: 3 tiers x 5 situations including backboard_rebound.
    check(defense::recorded::kTracksLoaded && defense::recorded::scenarios[0].attacker[0].pos.x != 0.f,
          "The recorded Defense rows are built into the program.");
    check(defense::recorded::scenarios.size() == 15, "Defense has 15 recorded scenarios (5 per tier x 3 tiers).");
    for (int t = 0; t < 3; ++t) {
        bool hasBackboard = false;
        for (int s = 0; s < defense::recorded::scenariosPerTier; ++s) {
            const auto& sc = defense::recorded::scenarioAt(t, s);
            check(sc.tier == t && sc.attackerCount >= 2 && sc.ballCount >= 2 && sc.duration >= 1.6f
                      && sc.eventTime >= 1.6f && sc.defenderStart.pos.z <= 25.f,
                  "Each recorded Defense scenario starts >= 1.6s before threat with grounded defender start.");
            if (std::string_view(sc.situation) == "backboard_rebound") hasBackboard = true;
        }
        check(hasBackboard, "Each Defense tier includes a Backboard Defense / Rebound Read scenario.");
    }

    // Policy decisions are delayed by seven physics ticks and see the applied action.
    {
        megabyte::Controls controls;
        controls.reset(12);
        const neural_bot::Action drive{.5f, .25f};
        int decisions = 0;
        const auto decide = [&](neural_bot::Action applied, unsigned slot) {
            check(slot < 3, "Megabyte opponent slot is in range.");
            check(applied == (decisions == 0 ? neural_bot::Action{} : drive),
                  "Megabyte observes the previously applied action.");
            ++decisions;
            return drive;
        };
        check(controls.stepAtFrame(100, decide) == neural_bot::Action{}, "Megabyte starts with neutral input.");
        check(controls.stepAtFrame(106, decide) == neural_bot::Action{}, "Megabyte preserves the trained input delay.");
        check(controls.stepAtFrame(107, decide) == drive, "Megabyte applies on tick seven.");
        check(controls.stepAtFrame(108, decide) == drive, "Megabyte makes its next decision on tick eight.");
        check(controls.stepAtFrame(108, decide) == drive && decisions == 2, "Duplicate physics frames reuse controls.");
    }

    // In-process Immortal NeuralBot integration checks when assets directory is provided.
    if (argc > 1) {
        const auto weightsPath = std::filesystem::path(argv[1]) / "bots" / "immortal-v1.bin";
        neural_bot::Model neuralModel;
        check(neuralModel.load(weightsPath) == neural_bot::LoadError::None && neuralModel.ready(),
              "Immortal weights load cleanly from assets/bots/immortal-v1.bin.");
        neural_bot::Observation nObs{};
        nObs.team = neural_bot::Team::Orange;
        nObs.ball = {{0.f, -600.f, 95.f}, {0.f, 450.f, 0.f}, {0.f, 0.f, 0.f}};
        nObs.own = {{{100.f, 1400.f, 17.f}, {0.f, -200.f, 0.f}, {}}, {0.f, -1.f, 0.f}, {0.f, 0.f, 1.f}, .55f, true, true, false};
        nObs.opponent = {{{0.f, -900.f, 17.f}, {0.f, 500.f, 0.f}, {}}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}, .60f, true, true, false};
        nObs.pads.fill(1.f);
        for (int r = 0; r < 8; ++r) {
            neural_bot::NeuralBot nBot(neuralModel, r, 12345u, neural_bot::MirrorMode::CanonicalOpening);
            const auto first = nBot.stepAtFrame(nObs, 100);
            check(nBot.stepAtFrame(nObs, 100) == first, "NeuralBot deduplicates repeated physics frames.");
            neural_bot::Action stepped{};
            for (int f = 101; f <= 160; ++f) stepped = nBot.stepAtFrame(nObs, f);
            check(std::isfinite(stepped.throttle) && std::isfinite(stepped.steer),
                  "NeuralBot produces finite controls across all rank profiles.");
        }
    }

    std::cout << "Setup, blocker, replay, reset, and screen occlusion checks passed.\n";
}
