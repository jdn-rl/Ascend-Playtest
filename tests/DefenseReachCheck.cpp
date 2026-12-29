// Says for each new attack whether the player could be on the ball before there is an attack, by the rule Ascend uses.
// tools/replays/pipeline.py runs it:  defense_reach <candidates file>
#include "DefenseCandidates.h"

#include <cstdio>
#include <fstream>

int main(int argc, char** argv)
{
    namespace rec = defense::recorded;
    if (argc != 2) { std::fputs("defense_reach <candidates file>\n", stderr); return 1; }
    std::ifstream file(argv[1]);
    const auto list = defense::candidates::read(file);
    if (!file.is_open() || list.damaged) { std::fputs("The file could not be read\n", stderr); return 2; }
    for (const auto& clip : list.clips) {
        const auto raw = rec::buildPlay(clip->scenario, 0, {});
        auto play = raw;
        if (!rec::letAttackComeFirst(play)) { std::printf("%s unfair\n", clip->id.c_str()); continue; }
        const float later = raw.eventTime - play.eventTime, back = raw.defenderStart.pos.y - play.defenderStart.pos.y;
        if (later > .01f || back > 1.f) std::printf("%s starts %.1f s later, player %.0f further back\n", clip->id.c_str(), later, back);
        else std::printf("%s as recorded\n", clip->id.c_str());
    }
    return 0;
}
