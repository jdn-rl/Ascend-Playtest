#include "../src/Benchmark.h"
#include <sstream>
#include <iostream>

int main()
{
    using namespace training::benchmark;
    training::PackShot shot{{0, 10, 17}, {0, 200, 100}, {2.125f, -67.85f, 903.125f}, 0, 16384, 0, "1234-5678-1234-5678", 3};
    Library tests{{1, "Mixed test", {{0, 0, 1, {shot}}, {1, 2, 5, {shot}}}, {{1234, {{2, 4}, {1, 2}}}}},
                  {2, "Edited version", {{2, 1, 3, {shot}}}, {}}};
    std::stringstream stream;
    write(stream, tests);
    Library restored;
    if (!read(stream, restored) || restored.size() != 2 || restored[0].blocks.size() != 2
        || restored[0].blocks[1].shots.front().velocity.y != shot.velocity.y
        || restored[0].blocks[1].shots.front().sourceRound != 3 || restored[0].history.front().total().percent() != 50
        || !restored[1].history.empty()) return 1;
    std::istringstream broken(stream.str().substr(0, stream.str().size() / 2));
    if (read(broken, restored) || restored.size() != 2) return 2;
    if (qualifies(0, false, false, false) || !qualifies(0, true, false, false)
        || qualifies(1, true, true, false) || !qualifies(1, true, true, true)
        || qualifies(2, true, false, false) || !qualifies(2, true, true, false)) return 3;
    if (!holdForGoalReplay(true, false) || holdForGoalReplay(true, true) || holdForGoalReplay(false, false)) return 4;
    // After a counted goal: wait for the replay to have had its chance, unless the player moves on.
    if (!holdAfterGoal(false, 0.f) || !holdAfterGoal(false, goalWatchSeconds - .1f)
        || holdAfterGoal(false, goalWatchSeconds) || holdAfterGoal(true, 0.f)) return 5;
    std::cout << "Benchmark persistence, independent versions and scoring passed.\n";
}
