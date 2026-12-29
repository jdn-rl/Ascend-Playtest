#include "BuildConfig.h"

extern "C" __declspec(dllexport) const char* BetterTrainingBuildEdition()
{
#if BT_DEV_BUILD
    return "BETTER_TRAINING_DEVELOPER_BUILD";
#elif BT_PLAYTEST_BUILD
    return "BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG_PLAYTEST";
#else
    return "BETTER_TRAINING_SHARABLE_BUILD_NO_DEFENSE_GROUND_MATCH_DAILY_FLAG";
#endif
}
