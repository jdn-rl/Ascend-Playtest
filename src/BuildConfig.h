#pragma once

#ifndef BT_DEV_BUILD
#define BT_DEV_BUILD 1
#endif
#ifndef BT_PLAYTEST_BUILD
#define BT_PLAYTEST_BUILD 0
#endif

#include <atomic>

// Ground Game and Offense are archived. Build with -DASCEND_ARCHIVED_MODES=1 to offer them again.
#ifndef ASCEND_ARCHIVED_MODES
#define ASCEND_ARCHIVED_MODES 0
#endif

namespace training {
inline constexpr bool playtestBuild = BT_PLAYTEST_BUILD != 0;
// The public build always uses the sharable profile. Preview exists only in
// a developer build and is deliberately session-only.
inline std::atomic<bool> sharablePreview{false};
inline bool developerFeaturesEnabled() noexcept {
    return BT_DEV_BUILD && !sharablePreview.load(std::memory_order_relaxed);
}
inline bool sharableMode() noexcept {
    return !developerFeaturesEnabled() || playtestBuild;
}

// Ground Game (4) and Offense (5) are archived: their code, settings and statistics stay, but nothing offers them
// unless ASCEND_ARCHIVED_MODES is set at build time.
// Defense (3), The Benchmark (8) and Bot Matches (9) stay behind developer features.
// The numbers are the warmup targets, which the main menu and the statistics share.
inline bool modeOffered(int target) noexcept {
    return (ASCEND_ARCHIVED_MODES || (target != 4 && target != 5))
        && ((target != 3 && target != 8 && target != 9) || developerFeaturesEnabled())
        && (!playtestBuild || (target != 8 && target != 11));
}
}
