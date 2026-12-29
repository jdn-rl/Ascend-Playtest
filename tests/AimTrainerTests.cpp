#include "AimTrainer.h"
#include <iostream>
#include <sstream>
#include <set>

using namespace training::aim;
int main()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok && ++failures < 12) std::cerr << label << '\n';
    };
    std::mt19937 rng(1937);
    Records book;
    std::set<int> keys;
    for (int side : {0, 1}) for (int mode : {unlimited, timed})
    for (int level : {0, 1, 2}) for (int size : {0, 1, 2}) for (int feed : {still, mixed})
    for (bool moving : {false, true}) for (bool bounces : {false, true}) for (bool weak : {false, true}) {
        Options o{side, mode, level, size, feed, 3, moving, bounces, weak};
        check(keys.insert(o.key()).second, "Distinct rules need distinct records");
        std::stringstream out;
        write(out, o);
        check(read(out) == o, "Settings round trip");
        Attempt a;
        for (int i = 0; i < 25; ++i) {
            a.place(o, book, i, 4, 15, -5120, rng);
            const auto car = local(a.shot.car, a.direction), ball = local(a.shot.ball, a.direction);
            const auto velocity = local(a.shot.velocity, a.direction);
            check(std::abs(a.plane + (o.wall() ? wallDepth : 0.f) - car.y - o.startDistance()) < 206.f, "Start Distance has a small spawn variation");
            check(car.z == 17 && std::abs(car.x - a.center) <= 870.f
                && ball.y > car.y && ball.y <= a.plane - 209.f, "Pickup starts ahead of the car and inside the middle lanes");
            check(a.shot.car.y < 0.f && a.shot.ball.y < 0.f && a.shot.yaw < 0, "Runs face the blue end");
            check(std::abs(velocity.x) <= 575.f, "Side feeds leave a readable window");
            if (!rolls(a.feed)) check(ball.z >= (o.wall() ? 520.f : 410.f), "Drops have height for a rising bounce");
            check(a.shot.carSpeed >= 470.f, "Run-up starts with speed");
            // Standard end lines are at +/-5120. The per-surface clearance above also covers relocated goal faces.
            check(std::abs(a.shot.ball.x) < 3200.f && std::abs(a.shot.ball.y) < 5000.f, "Feed starts inside the pitch");
            if (o.feed == still) check(ball.z > training::standardRadius && velocity.x == 0 && velocity.y == 0, "Vertical bounce");
            if (ball.z < training::standardRadius + 3.f) check(velocity.y < 0 || std::abs(velocity.x) > 0, "Ground starts only for rolls");
            if (rolls(a.feed))
                check(a.main.spot.z < training::goalHeight * .5f
                    && (!a.bonus || a.bonus->spot.z < training::goalHeight * .5f), "All rollers have low targets");
            check(a.main.zone != 4, "No immediate repeats");
            const auto& s = a.main.spot;
            for (float t : {0.f, .5f, 1.f, 1.5f, 2.f}) {
                a.main.move(t, level);
                if (!side) check(std::abs(s.x) + s.radius < training::goalHalfWidth && s.z - s.radius > 0
                    && s.z + s.radius < training::goalHeight, "Moving Goal target stays inside");
                if (a.bonus) {
                    a.bonus->move(t, level);
                    check(std::hypot(s.x - a.bonus->spot.x, s.z - a.bonus->spot.z) > s.radius + a.bonus->spot.radius + 2.f * training::standardRadius,
                          "Bonus and main target do not overlap");
                }
            }
            a.main.move(0, level);
            if (a.bonus) a.bonus->move(0, level);
            const auto target = a.bonus ? a.bonus->spot : s;
            a.previous = {target.x + a.center, a.plane - 115.f, target.z};
            a.step(o, world({target.x + a.center, a.plane - 75.f, target.z}, a.direction),
                   world({0, 2800, 0}, a.direction), .01f, true, false);
            check(a.hit && a.complete && a.bull && a.triple == a.bonus.has_value(), "Swept target contact on each surface");
        }
    }
    for (int side : {0, 1}) for (bool allow : {false, true}) {
        Options o;
        o.surface = side;
        o.bounces = allow;
        Attempt a;
        a.place(o, book, 0, -1, 0, -5120, rng);
        const auto step = [&](float depth, float z, float vz, bool floor) {
            a.step(o, world({0, a.plane - depth, z}, a.direction), world({0, 1400, vz}, a.direction), .01f, true, floor);
        };
        step(600, 93, 0, true);
        check(!a.complete, "Ground rolls count with bounces off");
        step(580, 110, -200, false);
        step(560, 93, 100, true);
        check(a.complete != allow, "Floor bounce rule");
        a.main.spot.z = 500;
        a.main.origin = 600;
        step(side ? -wallDepth : 0.f, 93, 0, true);
        check(a.complete && !a.hit, "Miss ends attempt");
        step(-10, 500, 0, false);
        check(!a.hit, "No second chance on the rebound");
    }
    for (int mode : {timed, unlimited}) {
        Run run;
        run.options.mode = mode;
        run.tick(90);
        check(!run.over, "Timer waits for first launch");
        run.started = true;
        const auto count = [&](bool hit) { run.attempt.finish(hit); run.count(book); };
        count(true); count(true); count(false);
        check(run.chain == 0 && !run.over, "One miss breaks the streak");
        count(true); count(false); count(false);
        check(!run.over, "Misses do not end the run");
        check(run.score() == (mode == timed ? 300 : 2), "Mode-specific records");
        run.tick(60.f);
        check(run.over == (mode != unlimited), "Timed expiry");
        check(book.record(run.options) == run.score(), "Record persistence");
    }
    std::stringstream saved;
    write(saved, book);
    const auto back = readRecords(saved);
    check(book.best == back.best && back.zones[0][0].tries == 12 && back.zones[0][0].hits == 6, "Accuracy and bests round trip");
    std::stringstream legacy("1 0 2 1 1 3 1 0 1");
    const auto migrated = read(legacy);
    check(migrated.mode == unlimited && migrated.feed == mixed && migrated.level == 2 && migrated.wall(),
          "Old Streak and Roll setups migrate while keeping the other options");
    std::stringstream bad("2 9 -1 8 5 0 1 0 1");
    check(read(bad) == Options{}, "Bad data defaults safely");
    return failures ? 1 : 0;
}
