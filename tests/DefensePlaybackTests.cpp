#include "Defense.h"
#include "DefenseReach.h"
#include "DefenseCandidates.h"
#include "DefenseTakes.h"
#include "DefenseTrack.h"

#include <cmath>
#include <iostream>
#include <string_view>
#include <utility>

int main()
{
    // The program must hold its recorded rows. Specials are only built into developer builds.
    if (!defense::recorded::kTracksLoaded || !defense::recorded::kTakesLoaded) return 90;
    if (defense::recorded::kSpecialsLoaded != (BT_DEV_BUILD != 0)) return 91;
    namespace focused = defense::recorded;
    if (focused::kFocusedLoaded != (BT_DEV_BUILD != 0)) return 92;
    if (BT_DEV_BUILD) {
        if (focused::focusedAI || focused::focusedCount(0) != 20 || focused::focusedCount(5)) return 93;
        for (int id = 1; id <= 4; ++id) {
            const auto pool = focused::focusedOpenings(id);
            if (pool.size() != 5 || focused::focusedCount(id) != 5) return 94;
            for (const auto& opening : pool) {
                const auto& sc = focused::openingClip(opening);
                if (opening.live || !opening.special || std::string_view(sc.title) != focused::focusedLabels[id]
                    || sc.defenderBoost != 100 || sc.initiationTime < .85f || sc.initiationTime >= sc.eventTime
                    || (std::string_view(sc.situation) == "flick" && sc.eventTime < 1.4f)) return 95;
                const auto play = focused::buildPlay(sc, 0, {});
                if (play.ball.front().time != 0 || play.attacker.front().time > 0 || play.trackEnd() < sc.duration
                    || play.defenderStart.pos.z > 40 || play.ball.back().time != sc.duration) return 96;
                const auto& guide = focused::focusedGuides[&sc - focused::focusedShots];
                if (std::hypot(guide.back().x-guide.front().x, guide.back().y-guide.front().y,
                               guide.back().z-guide.front().z) < 50.f) return 97;
            }
        }
    }
    for (bool withReplay : {false, true}) {
        training::Playlist playlist;
        playlist.start(5);
        playlist.select(2);
        playlist.beginGoalSequence(true, false);
        // Navigation can arrive while the scoring ball and old round still exist.
        if (defense::resumeAfterGoal(playlist, {true, false, true, false, .25f})) return 1;
        if (withReplay) {
            playlist.replayStarted();
            if (defense::resumeAfterGoal(playlist, {false, true, false, true, .25f})) return 2;
            // A kickoff and round-start alone do not end a native replay.
            playlist.roundStarted();
            // Live wrappers can also be available while the game reports replay.
            if (defense::resumeAfterGoal(playlist, {true, true, true, true, .25f})) return 10;
            if (defense::resumeAfterGoal(playlist, {true, false, true, true, .25f}, true)
                || playlist.shot() != 2 || playlist.phase() != training::Phase::afterGoal) return 9;
            playlist.replayFinished();
            if (defense::resumeAfterGoal(playlist, {false, false, false, false, .25f})) return 3;
        }
        if (!defense::resumeAfterGoal(playlist, {true, false, true, true, .25f})) return 4;
        if (playlist.shot() != 2 || playlist.phase() != training::Phase::shooting) return 5;
        defense::FocusedRetry retry;
        bool mirrored = withReplay;
        if (retry.consume(false, mirrored) || mirrored != withReplay
            || !retry.consume(true, mirrored) || mirrored == withReplay || playlist.shot() != 2) return 98;
        playlist.beginGoalSequence(false, false);
        if (!defense::resumeAfterGoal(playlist, {true, false, true, true, .25f})) return 99;
        if (retry.consume(true, mirrored) || mirrored == withReplay || playlist.shot() != 2) return 100;
        playlist.select(playlist.adjacentShot(training::ShotDirection::next));
        retry = {};
        if (playlist.shot() != 3 || defense::resumeAfterGoal(playlist, {true, false, true, true, 1.f})) return 6;
        if (!retry.consume(true, mirrored) || mirrored != withReplay) return 101;
        // A reset used before conceding spends the same allowance as the goal.
        if (retry.consume(true, mirrored) || mirrored != withReplay || playlist.shot() != 3) return 102;
    }

    for (const auto& sc : defense::recorded::scenarios) {
        for (std::size_t i = 1; i < sc.attackerCount; ++i) {
            const auto& a = sc.attacker[i - 1];
            const auto& b = sc.attacker[i];
            const float dt = b.time - a.time;
            if (!(dt > 0)) return 7;
            const auto checkAxis = [dt](float p, float q, float v, float w) {
                const auto start = defense::sampleCarAxis(p, q, v, w, dt, 0);
                const auto end = defense::sampleCarAxis(p, q, v, w, dt, 1);
                return std::abs(start.position - p) < .01f && std::abs(end.position - q) < .01f
                    && std::abs(start.velocity - v) < .01f && std::abs(end.velocity - w) < .02f;
            };
            for (float sign : {-1.f, 1.f}) {
                if (!checkAxis(sign * a.pos.x, sign * b.pos.x, sign * a.vel.x, sign * b.vel.x)
                    || !checkAxis(a.pos.y, b.pos.y, a.vel.y, b.vel.y)
                    || !checkAxis(a.pos.z, b.pos.z, a.vel.z, b.vel.z)) {
                    std::cerr << sc.id << " sample " << i << '\n';
                    return 8;
                }
            }
        }
    }
    using defense::recorded::Playback;
    using defense::recorded::playbackFor;
    // Held before the first input, on the recording while it is true, then free.
    if (playbackFor(false, false, false, 0.f, 2.f) != Playback::hold
        || playbackFor(true, false, false, 1.f, 2.f) != Playback::follow
        || playbackFor(true, true, false, 1.f, 2.f) != Playback::playOn
        || playbackFor(true, false, true, 1.f, 2.f) != Playback::playOn
        || playbackFor(true, false, false, 2.1f, 2.f) != Playback::playOn) return 11;
    for (const int sign : {-1, 1}) {
        const auto range = [sign](float x, float depth, float z = 92.f) {
            return defense::distanceFromGoal({x, (depth - training::blockerY) * sign, z}, sign);
        };
        defense::ClearAttempt clear;
        if (clear.cleared(range(0, 2000))) return 18;
        clear.touch(range(0, 300));
        if (clear.cleared(range(0, 500, 1800)) || clear.cleared(range(0, 1799))
            || !clear.cleared(range(0, 1800)) || !clear.cleared(range(-2800, 0))) return 18;
        clear = {};
        clear.touch(range(0, 2900));
        clear.touch(range(0, 3000));
        if (clear.cleared(range(0, 2900)) || clear.cleared(range(0, 3349))
            || !clear.cleared(range(0, 3350))) return 18;
    }
    if (defense::expired(11.f, true) || defense::expired(13.f, false)
        || !defense::expired(12.f, true) || !defense::expired(20.f, false)) return 18;
    using defense::recorded::knockedOffTrack;
    if (!knockedOffTrack(true, true, 200.f) || knockedOffTrack(true, true, 1500.f)
        || knockedOffTrack(false, true, 200.f) || knockedOffTrack(true, false, 200.f)) return 12;
    // The arena tick and repeated bot inputs can all observe one physics sample.
    training::bot_playback::TickClock clock;
    if (clock.advance(5.f) <= 0.f || clock.advance(5.f) != 0.f || clock.advance(5.f) != 0.f
        || std::abs(clock.advance(5.025f) - .025f) > .00001f || clock.advance(5.025f) != 0.f) return 13;
    using defense::recorded::undoSecondHit;
    const training::Position before{300.f, -1800.f, 400.f}, falling{300.f, -1800.f, 394.6f}, air{0.f, -3000.f, 400.f};
    if (undoSecondHit(before, falling, air, 1.f / 120.f) // Nothing but gravity.
        || undoSecondHit(before, {300.f, -1800.f, -240.f}, {0.f, -3000.f, 95.f}, 1.f / 120.f)) return 16; // A floor bounce.
    const auto undone = undoSecondHit(before, {-500.f, -900.f, 900.f}, air, 1.f / 120.f);
    if (!undone || std::abs(undone->y - before.y) > .01f || std::abs(undone->z - falling.z) > .1f) return 17;
    for (const auto& sc : defense::recorded::scenarios) {
        const auto held = defense::recorded::carPoseAt(sc.attacker, sc.attackerCount, 0.f, true, false);
        const auto released = defense::recorded::carPoseAt(sc.attacker, sc.attackerCount, 0.f, false, false);
        const auto left = defense::recorded::carPoseAt(sc.attacker, sc.attackerCount, .5f, false, false);
        const auto right = defense::recorded::carPoseAt(sc.attacker, sc.attackerCount, .5f, false, true);
        if (held.motion.velocity.x != 0.f || held.motion.velocity.y != 0.f || held.boosting
            || held.motion.position.x != released.motion.position.x || released.motion.velocity.y == 0.f
            || left.motion.position.x != -right.motion.position.x || left.motion.velocity.y != right.motion.velocity.y) {
            std::cerr << sc.id << " pose\n";
            return 14;
        }
        // Every recorded attacker gets close enough to hit the ball.
        float nearest = 1e9f;
        for (std::size_t i = 0; i < sc.ballCount; ++i) {
            const auto car = defense::recorded::carPoseAt(sc.attacker, sc.attackerCount, sc.ball[i].time, false, false).motion.position;
            nearest = std::min(nearest, std::hypot(car.x - sc.ball[i].pos.x, car.y - sc.ball[i].pos.y, car.z - sc.ball[i].pos.z));
        }
        if (nearest > 240.f) return 15;
    }
    // Check all playable clips, including the zero-variance default.
    namespace rec = defense::recorded;
    std::mt19937 rng{5};
    int checkedSides = 0;
    for (int i = 0; i < static_cast<int>(rec::scenarios.size()); ++i) {
        const auto& first = rec::scenarios[i];
        const int count = rec::takeCount(i);
        for (int n = 0; n < count; ++n) {
            const auto& clip = rec::takeAt(i, n);
            if (clip.tier != first.tier || std::string_view(clip.situation) != first.situation || (n > 0) == (&clip == &first)
                || clip.initiationTime < 2.5f || clip.eventTime < clip.initiationTime
                || clip.ball[clip.ballCount - 1].time != clip.duration
                || clip.attacker[clip.attackerCount - 1].time < clip.duration || clip.defenderStart.pos.z > 25.f) {
                std::cerr << clip.id << " take\n";
                return 19;
            }
            for (const auto& [track, size] : {std::pair{clip.attacker, clip.attackerCount}, std::pair{clip.ball, clip.ballCount}})
                for (std::size_t s = 1; s < size; ++s) if (!(track[s].time > track[s - 1].time)) return 20;
            const auto room = rec::roomAt(i, n);
            for (const bool mirrored : {false, true}) {
                // Project the defender onto the full rectangle of allowed ball starts.
                // Its closest point can be on an edge, or inside the rectangle.
                const auto& seats = clip.defenderStart.pos;
                const auto& ball = clip.ball[0].pos;
                const float sign = mirrored ? -1.f : 1.f;
                const float x = std::clamp(sign * (seats.x - ball.x), -room.x, room.x);
                const float y = std::clamp(seats.y - ball.y, -room.y, room.y);
                const auto nearest = rec::buildPlay(clip, n, {sign * x, y, 0.f}).ball.front().pos;
                const float gap = std::hypot(sign * nearest.x - sign * seats.x, nearest.y - seats.y);
                if (!(gap >= 1800.f)) {
                    std::cerr << clip.id << " minimum player-to-ball gap " << gap << '\n';
                    return 23;
                }
                ++checkedSides;
            }
            const auto still = rec::choosePlay(i, n, false, rng), moved = rec::choosePlay(i, n, true, rng);
            if (still.clip != &clip || still.shift.x != 0.f || still.shift.y != 0.f || still.ball[0].pos.x != clip.ball[0].pos.x
                || std::abs(moved.shift.x) > room.x || std::abs(moved.shift.y) > room.y) return 21;
            // The ball and the car move together, so the touch stays the same touch.
            if (std::abs((moved.ball[0].pos.x - moved.attacker[0].pos.x) - (clip.ball[0].pos.x - clip.attacker[0].pos.x)) > .01f) return 22;
        }
        for (bool varies : {false, true}) {
            rec::Play play;
            rec::selectPlayIfNeeded(play, i, varies, rng);
            const auto* clip = play.clip;
            const auto shift = play.shift;
            const auto before = rng;
            rec::selectPlayIfNeeded(play, i, varies, rng);
            if (!clip || play.clip != clip || shift.x != play.shift.x || shift.y != play.shift.y || rng != before)
                return 26;
        }
    }
    // A regenerated catalog must never silently point a screened slot at a different take.
    for (int tier = 0; tier < 3; ++tier) {
        const auto live = rec::openings(tier, true, 0);
        if (live.size() < 2) return 30;
        if (rec::openingCount(tier, true, 1) + rec::openingCount(tier, true, 2)
            + rec::openingCount(tier, true, 3) != live.size()
            || rec::openingCount(tier, true, 4) || rec::openingCount(tier, true, 5)) return 59;
        for (const auto& entry : live) {
            const auto& clip = rec::openingClip(entry);
            const int entryTier = entry.tier >= 0 ? entry.tier : clip.tier;
            if (!entry.live || entryTier != tier || std::string_view(clip.id) != entry.id) return 37;
        }
        for (int focus = 0; focus < 6; ++focus) {
            const auto pool = rec::openings(tier, false, focus);
            if (pool.size() < 2) return 31;
            if (focus == 1) {
                bool reset = false, tap = false;
                for (const auto& entry : pool) {
                    const std::string_view kind = rec::openingClip(entry).situation;
                    reset |= kind == "flip_reset";
                    tap |= kind == "double_tap";
                }
                if (reset != (tier > 0) || tap != (tier > 0)) return 38;
            }
            for (const auto& entry : pool) {
                const auto& clip = rec::openingClip(entry);
                const int entryTier = entry.tier >= 0 ? entry.tier : clip.tier;
                if (std::string_view(clip.id) != entry.id || entryTier != tier) return 32;
                const std::string_view type = clip.situation;
                if ((focus == 1 && type != "air_dribble" && type != "backboard_rebound"
                        && type != "flip_reset" && type != "double_tap")
                    || (focus == 2 && type != "ground_carry_flick")
                    || (focus == 3 && type != "direct_shot")
                    || (focus == 4 && type != "air_dribble")
                    || (focus == 5 && type != "corner_wall_clear")) return 33;
            }
        }
    }
    defense::ClearAttempt catchBall;
    catchBall.touch(600.f);
    for (int i = 0; i < 60; ++i)
        if (catchBall.controls(170, 400, 100, -3900, 0, .02f)) return 35;
    for (int i = 0; i < 30; ++i) catchBall.controls(170, 1300, 100, -3900, 0, .02f);
    if (!catchBall.controls(170, 1300, 100, -3900, 0, .02f)
        || catchBall.controls(170, 1300, 100, -3900, -700, .02f)) return 36;
    defense::ClearAttempt airStop;
    airStop.touch(1400.f);
    for (int i = 0; i < 19; ++i)
        if (airStop.stopped(250, 900, 1600, 300, -3500, 50, .02f)) return 39;
    if (!airStop.stopped(250, 900, 1600, 300, -3500, 50, .02f)) return 40;
    if (airStop.stopped(500, 900, 200, 0, -3700, -200, .02f)) return 41;
    // Reading the player: a high carry at 600 uu/s down the field, struck after three seconds.
    const auto carry = [](float t) { return training::Position{0.f, 1000.f - 600.f * t, 700.f}; };
    const auto early = [&](training::Position at, training::Position going, bool airborne, float seconds) {
        return rec::commitsEarly(at, going, airborne, carry(seconds), seconds, 3.f, carry);
    };
    if (early({0.f, -4500.f, 17.f}, {0.f, 0.f, 0.f}, false, 1.f) // Waiting in net.
        || early({300.f, -800.f, 17.f}, {0.f, -900.f, 0.f}, false, 1.f) // Shadowing.
        || early({0.f, -400.f, 400.f}, {0.f, 1200.f, 500.f}, true, 2.8f) // Going up as the shot is struck.
        || early({2500.f, -200.f, 700.f}, {}, true, 1.f) // In the air, but somewhere else.
        || !early({0.f, -100.f, 700.f}, {}, true, 1.f) // Floating where the ball will be.
        || !early({0.f, -100.f, 600.f}, {0.f, 1400.f, 100.f}, true, 1.f)) return 24; // Challenging right away.
    // The same challenge for a ball nobody has yet is just a race.
    if (rec::commitsEarly({0.f, -100.f, 600.f}, {0.f, 1400.f, 100.f}, true, {0.f, 1500.f, 17.f}, 1.f, 3.f, carry)) return 25;
    // Use the exact runtime shift and defender route, including both sides.
    int branches = 0;
    for (const auto& opening : rec::rotation) {
        if (!opening.focused && !opening.live) return 42;
        if (opening.focused && !rec::kFocusedLoaded) continue; // Not built into the public editions.
        const auto& clip = rec::openingClip(opening);
        const auto raw = rec::buildPlay(clip, opening.take, {});
        auto play = raw;
        if (!rec::preparePossession(play, clip.tier) || !rec::attackComesFirst(play)) return 43;
        const float cut = raw.eventTime - play.eventTime;
        if (cut < 0.f || clip.initiationTime - cut < 1.5f || std::abs(raw.duration - play.duration - cut) > .001f
            || std::hypot(play.defenderStart.vel.x, play.defenderStart.vel.y) < 500.f) return 44;
        for (float at : {0.f, .5f, play.eventTime}) {
            const auto was = rec::ballAt(raw.ball, at + cut), is = rec::ballAt(play.ball, at);
            const auto carWas = raw.poseAt(at + cut, false, false).motion.position, carIs = play.poseAt(at, false, false).motion.position;
            if (std::hypot(was.x - is.x, was.y - is.y, was.z - is.z) > 2.f
                || std::hypot(carWas.x - carIs.x, carWas.y - carIs.y, carWas.z - carIs.z) > 8.f) return 45;
        }
        for (bool mirror : {false, true}) {
            auto start = play.defenderStart.pos;
            if (mirror) start.x = -start.x;
            for (int frame = 0; frame <= 132; ++frame) {
                const float t = frame / 120.f;
                auto ball = rec::ballAt(play.ball, t);
                if (mirror) ball.x = -ball.x;
                for (auto point : {play.poseAt(t, false, mirror).motion.position, ball})
                    if (std::hypot(point.x - start.x, point.y - start.y, point.z - start.z)
                        < std::max(2000.f, 250.f + 2300.f * t)) return 34;
            }
        }
        if (opening.live) {
            if (!opening.pressureSeed || !opening.patientSeed || opening.pressureTick < 138
                || opening.patientTick < opening.pressureTick || opening.patientTick / 120.f >= play.eventTime) return 53;
            if (rec::takeoverTick(opening, {0,-2000,17}, {0,1600,0}, {}) != opening.pressureTick
                || rec::takeoverTick(opening, {0,-2000,17}, {0,-900,0}, {}) != opening.patientTick) return 54;
            branches += opening.pressureTick != opening.patientTick;
        }
    }
    if (!branches || !defense::stillDangerous(10,-3550,0,320,1900,1700)
        || !defense::stillDangerous(1900,-2200,0,400,1150,300)
        || defense::stillDangerous(2450,-3700,610,300,1800,2200)) return 55;
    const auto first = rec::rotationOrder(12, 77, 0), second = rec::rotationOrder(12, 77, 1);
    const auto back = rec::rotationOrder(12, 77, 0);
    for (int i = 0; i < 12; ++i) {
        if (back[i].index != first[i].index || back[i].mirrored != first[i].mirrored) return 57;
        for (auto& other : second)
            if (other.index == first[i].index && other.mirrored == first[i].mirrored) return 58;
    }
    // Above Beginner a challenge is noticed while there is still time to answer it.
    if (rec::noticeWithin(0) != .45f || rec::noticeWithin(1) <= rec::noticeWithin(0)
        || rec::commitsEarly({0.f, -1000.f, 17.f}, {0.f, 1400.f, 0.f}, false, {0.f, 400.f, 700.f}, 1.f, 3.f, carry, rec::noticeWithin(0))
        || !rec::commitsEarly({0.f, -1000.f, 17.f}, {0.f, 1400.f, 0.f}, false, {0.f, 400.f, 700.f}, 1.f, 3.f, carry, rec::noticeWithin(2))) return 56;
    // Touching first is only too early while nobody has had the ball.
    if (!rec::tooEarly(.5f, .8f, false, false) || rec::tooEarly(.9f, .8f, false, false) || rec::tooEarly(.5f, .8f, true, false)
        || !rec::tooEarly(2.f, .8f, false, true) || rec::tooEarly(2.4f, .8f, false, true)) return 47;
    // New attacks from the replay pipeline: the file, what is damaged in it, and the answers.
    {
        namespace cand = defense::candidates;
        const auto& known = rec::scenarios[5];
        std::ostringstream file;
        const auto row = [&](const rec::Sample& s) {
            file << s.time << ' ' << s.pos.x << ' ' << s.pos.y << ' ' << s.pos.z << ' ' << s.vel.x << ' ' << s.vel.y << ' ' << s.vel.z << ' '
                 << s.angVel.x << ' ' << s.angVel.y << ' ' << s.angVel.z << ' ' << s.quat.w << ' ' << s.quat.x << ' ' << s.quat.y << ' '
                 << s.quat.z << ' ' << s.boosting << '\n';
        };
        const auto clip = [&](const char* id, int tier) {
            file << "clip " << id << ' ' << known.situation << ' ' << tier << " replay " << known.duration << ' ' << known.eventTime << ' '
                 << known.initiationTime << ' ' << known.slotRead << ' ' << known.defenderBoost << ' ' << known.attackerCount << ' ' << known.ballCount << '\n';
            row(known.defenderStart);
            for (std::size_t i = 0; i < known.attackerCount; ++i) row(known.attacker[i]);
            for (std::size_t i = 0; i < known.ballCount; ++i) row(known.ball[i]);
        };
        file << "ascend-candidates 1\n";
        clip("one", 1);
        clip("two", 1);
        clip("three", 2);
        std::istringstream whole(file.str());
        auto list = cand::read(whole);
        if (list.damaged || list.clips.size() != 3 || list.open(1).size() != 2 || !list.open(0).empty()) return 48;
        const auto pool = cand::openings(list, 1);
        const auto& opened = rec::openingClip(pool[0]);
        if (pool.size() != 2 || std::string_view(opened.id) != "one" || opened.ballCount != known.ballCount || std::string_view(opened.title) != known.title
            || pool[0].scenario != 5 || std::abs(opened.ball[known.ballCount - 1].pos.y - known.ball[known.ballCount - 1].pos.y) > .1f
            || opened.attacker[3].quat.w != list.clips[0]->attacker[3].quat.w) return 49;
        auto fair = rec::buildPlay(opened, 0, {}), original = rec::buildPlay(known, 0, {});
        if (rec::letAttackComeFirst(fair) != rec::letAttackComeFirst(original)) return 50;
        std::istringstream answers("one keep\ntwo keep\none reject\nnonsense\nthree maybe\n");
        cand::readVerdicts(answers, list);
        if (list.verdicts.size() != 2 || list.verdicts["one"] || !list.verdicts["two"] || !list.open(1).empty() || list.open(2).size() != 1) return 51;
        std::istringstream cut(file.str().substr(0, file.str().size() * 2 / 3 - 40)), foreign("hello"), nothing("");
        const auto partly = cand::read(cut);
        if (!partly.damaged || partly.clips.empty() || partly.clips.size() > 2 || !cand::read(foreign).damaged || cand::read(nothing).damaged) return 52;
    }
    std::cout << "Defense round transitions, clears, exact retries and " << checkedSides
              << " take/side opening bounds passed\n";
}
