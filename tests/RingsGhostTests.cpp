#include "RingsGhost.h"

#include <iostream>
#include <limits>
#include <sstream>
#include <string_view>

namespace {
using namespace training::rings;

int failures = 0;
void check(bool condition, std::string_view message)
{
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

bool sameRings(const std::vector<Ring>& a, const std::vector<Ring>& b)
{
    return std::ranges::equal(a, b, [](const Ring& x, const Ring& y) {
        return x.center == y.center && x.normal == y.normal && x.radius == y.radius && x.number == y.number;
    });
}

PassResult fly(Session& session)
{
    const Ring ring = session.next();
    return session.sample(ring.center - ring.normal * 30.f, ring.center + ring.normal * 30.f);
}

constexpr Options chasing{Mode::chase, Difficulty::intermediate, Boost::unlimited};

void sameCourse()
{
    Session session(chasing, 7);
    check(session.layout() && session.layout()->rings.size() == sprintRings, "The whole course is laid out at the start.");
    const auto course = session.layout()->rings;
    const auto start = session.start();
    // A Ring Race from the same seed flies the same rings, so the courses are as good as its own.
    Session race({Mode::sprint, Difficulty::intermediate, Boost::unlimited}, 7);
    for (int i = 0; i < sprintRings; ++i) {
        check(race.next().center == course[static_cast<std::size_t>(i)].center, "The course is one Ring Race would lay.");
        fly(race);
    }

    for (int i = 0; i < 6; ++i) fly(session);
    session.advance(4.);
    check(session.passed() == 6 && session.clock() > 0. && session.next().center == course[6].center, "Rings come in order.");
    check(session.touch() == Event::respawn, "A touch starts over.");
    check(session.passed() == 0 && session.clock() == 0. && !session.started() && !session.airborne(), "Count and clock go back to nothing.");
    check(session.next().center == course[0].center && session.start().position == start.position, "On the same course from the same spot.");
    session.restart(99);
    check(sameRings(session.layout()->rings, course) && session.next().center == course[0].center, "Reset Run keeps the course too.");
    session.adjust(Difficulty::advanced, Boost::refill);
    check(session.options() == chasing && sameRings(session.layout()->rings, course), "Another setting is another course, not a change to this one.");

    for (int i = 0; i < sprintRings - 1; ++i) check(fly(session).event == Event::ring, "Passed.");
    check(session.rings().size() == 1, "Nothing is laid past the finish.");
    check(fly(session).event == Event::finished && session.over(), "The twentieth ring finishes it.");
    Records records;
    check(!record(records, session) && records == Records{}, "Ring Race records are left alone.");

    session.newCourse(8);
    check(!session.over() && session.passed() == 0 && !sameRings(session.layout()->rings, course), "New Course is a different one.");
    Session again(chasing, 1, sky, Layout{start, course});
    check(sameRings(again.layout()->rings, course) && again.start().position == start.position
              && again.respawnPose().position == start.position, "A saved course is flown as it was, whatever the seed.");
    check(Session(chasing, 1, sky, Layout{}).layout()->rings.size() == sprintRings, "An empty saved course is laid afresh.");
    check(!Session({}, 1, sky, Layout{start, course}).layout(), "The other modes never take one.");
}

// A run along the x axis at a steady speed, with a ring every so many seconds.
Ghost runAt(float perRing, double tick = 1. / 120.)
{
    GhostRecorder recorder;
    double seconds = 0.;
    const auto at = [&] { return Vec{static_cast<float>(seconds) * 500.f, 0.f, 800.f}; };
    recorder.sample(0., at(), {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}); // Before the first ring: not part of the run.
    for (int ring = 1; ring <= sprintRings; ++ring) {
        const double due = (ring - 1) * static_cast<double>(perRing);
        while (seconds + tick < due) {
            seconds += tick;
            recorder.sample(seconds, at(), {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
        }
        seconds = due;
        check(!recorder.finished(), "Not finished before the last ring.");
        recorder.passed(ring, seconds);
        recorder.sample(seconds, at(), {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
    }
    const auto run = recorder.finished();
    check(run.has_value(), "Finished.");
    return run.value_or(Ghost{});
}

void playback()
{
    const auto run = runAt(1.5f);
    check(std::abs(run.time() - 28.5f) < .001f && run.ringTimes[0] == 0.f && std::abs(run.ringTimes[4] - 6.f) < .001f, "Ring times.");
    check(run.samples.front().at == 0.f && run.samples.back().at == run.time(), "It covers the run from the first ring to the last.");
    check(run.samples.size() > 700 && run.samples.size() < 900, "About 30 a second.");
    check(!ghostAt(run, -.1) && !ghostAt(run, 28.6) && !ghostAt(Ghost{}, 1.) && !ghostAt(run, std::nan("")), "Nothing before or after it.");
    for (double at = 0.; at <= 28.5; at += .0137) {
        const auto ghost = ghostAt(run, at);
        check(ghost && std::abs(ghost->position.x - static_cast<float>(at) * 500.f) < .5f, "It moves smoothly between samples.");
    }
    Ghost turning;
    turning.samples = {{0.f, {}, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}}, {1.f, {}, {0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}}};
    const auto half = ghostAt(turning, .5);
    check(half && std::abs(length(half->forward) - 1.f) < .001f && std::abs(half->forward.x - half->forward.y) < .001f, "Turning passes between.");
    check(half && std::abs(length(half->up) - 1.f) < .001f, "Upside down in one step still has a way up.");

    check(gapAt(run, 5, 5.5) < -.49 && gapAt(run, 5, 6.5) > .49 && gapAt(run, 1, 0.) == 0., "Ahead is below nothing.");
    check(gapText(-.42) == "0.42 ahead" && gapText(1.304) == "1.30 behind" && gapText(.001) == "Level", "Said in words.");

    GhostRecorder recorder;
    recorder.passed(1, 0.);
    recorder.sample(0., {}, {}, {});
    recorder.reset();
    recorder.passed(2, 1.);
    recorder.sample(1., {}, {}, {});
    for (int ring = 3; ring <= sprintRings; ++ring) recorder.passed(ring, ring);
    check(!recorder.finished(), "A touch throws the run away, and one that starts partway never counts.");
}

void outline()
{
    const GhostSample car{0.f, {100.f, 200.f, 300.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
    Vec low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
    for (const auto& [a, b] : ghostOutline(car)) {
        check(length(a - b) > 5.f, "Every line has a length.");
        for (const Vec p : {a, b}) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
    }
    const Vec size = high - low;
    check(std::abs(size.y - 118.f) < 3.f && std::abs(size.x - 84.f) < 6.f && std::abs(size.z - 40.f) < 8.f, "The size of a standard car, facing its way.");
    check(ghostStrength({}, {50.f, 0.f, 0.f}, {300.f, 0.f, 0.f}) == 0.f && ghostStrength({}, {900.f, 0.f, 0.f}, {100.f, 0.f, 0.f}) == 0.f
              && ghostStrength({}, {900.f, 0.f, 0.f}, {1200.f, 0.f, 0.f}) == 1.f, "It clears away on top of the car and at the camera.");
}

ChaseBook read(const std::string& text)
{
    std::istringstream in(text);
    return readChase(in);
}

void bests()
{
    ChaseBook book;
    const ChaseKey key{roomName(sky), Difficulty::intermediate, Boost::unlimited};
    const ChaseKey refill{roomName(sky), Difficulty::intermediate, Boost::refill}, hoops{roomName(compact), Difficulty::intermediate, Boost::unlimited};
    check(!book.finish(key, runAt(1.f)), "A run needs a course.");
    book.lay(key, *Session(chasing, 3).layout());
    book.lay(refill, *Session(chasing, 4).layout());
    check(!book.find(hoops) && !book.find(key)->best, "Each setting has its own, with nothing to chase at first.");
    check(book.finish(key, runAt(1.5f)) && std::abs(book.find(key)->best->time() - 28.5f) < .001f, "The first finish is the one to chase.");
    check(!book.finish(key, runAt(1.6f)) && !book.finish(key, runAt(1.5f)) && std::abs(book.find(key)->best->time() - 28.5f) < .001f,
          "A slower run or a tie changes nothing.");
    check(book.finish(key, runAt(1.4f)) && std::abs(book.find(key)->best->time() - 26.6f) < .001f, "A faster one takes over.");
    check(!book.find(refill)->best, "The other course is left alone.");

    std::ostringstream out;
    writeChase(out, book);
    const auto text = out.str();
    const auto back = read(text);
    check(back.courses().size() == 2, "Both come back.");
    for (const auto& was : book.courses()) {
        const auto* now = back.find(was.key);
        check(now && sameRings(now->layout.rings, was.layout.rings) && now->layout.start.position == was.layout.start.position
                  && now->best.has_value() == was.best.has_value(), "The course is exactly as it was.");
        if (!now || !was.best) continue;
        check(now->best->samples.size() == was.best->samples.size() && now->best->ringTimes == was.best->ringTimes
                  && ghostAt(*now->best, 9.99)->position == ghostAt(*was.best, 9.99)->position, "So is the ghost.");
    }
    check(read("").courses().empty() && read("rings-chase-v2 1\n").courses().empty() && read("rings-chase-v1 999999\n").courses().empty(), "Not this file.");
    for (std::size_t cut = 0; cut + 1 < text.size(); cut += 997)
        for (const auto& course : read(text.substr(0, cut)).courses())
            check(course.layout.rings.size() == sprintRings && (!course.best || course.best->samples.size() == book.find(course.key)->best->samples.size()),
                  "A cut-off file only gives whole courses.");
    auto odd = text;
    odd.replace(odd.find("standard 1 0"), 12, "standard 7 0");
    check(read(odd).courses().empty(), "An unknown setting is not taken.");

    book.lay(key, *Session(chasing, 5).layout());
    check(book.courses().size() == 2 && !book.find(key)->best, "A new course starts with nothing to chase.");
    book.clear(key);
    check(!book.find(key) && book.find(refill), "Only the one asked for goes.");
    check(roomName(arenaFor("Stadium_P", false)) == "standard" && roomName(arenaFor("Labs_4v4_x", true)) == "wide"
              && roomName(arenaFor("HoopsStadium_P", true)) == "compact", "Rooms are named by their shape.");
}
} // namespace

int main()
{
    sameCourse();
    playback();
    outline();
    bests();
    if (failures) return 1;
    std::cout << "Chase Your Best checks passed.\n";
}
