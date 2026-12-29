#pragma once
// What the Replays page has open and picked. The in-game menu and the Ascend app each keep their own.

#include "ReplayLibrary.h"

#include <memory>
#include <string>
#include <vector>

namespace ascend::review { struct Desk; }

namespace ascend::replays {

struct View {
    Filter filter;
    int section = 0, lastSection = 0; // My Replays, Public Replays, Review.
    bool calendar = false;                  // Shown in place of My Replays.
    bool toDetails = false, toList = false; // Where controller focus goes next.
    bool toCalendar = false, toFilters = false; // Back on the button that opened what Circle just closed.
    bool inDetails = false;
    int datePreset = 0, proPreset = 0, proFrom = 0, proTo = 0;
    int proShow = 0, proKind = 0, proRank = 0; // All, favorites or downloads; the type of match; a skill tier.
    int month = 0;   // yyyymm shown by the calendar.
    int pickYear = 0; // The year the calendar's month picker shows.
    int calendarMode = 0; // Every match, or one team size.
    int rangeStart = 0, pickMonth = 0; // The custom date range being picked.
    int goal = -1, proGoal = -1; // The picked mark of the timeline. -1 is none.
    std::size_t mineShown = 12;  // How many of your replays are listed before Show More.
    std::string watchNext;       // A public replay to watch once it is downloaded,
    int watchFrame = 0;          // and the last frame its panel was up.
    bool active = false, typing = false, renaming = false, focusRename = false, pickingRange = false;
    bool oldestFirst = false, filtersOpen = false, keyRefused = false;
    bool prosChanged = false, requery = false; // The search is asked again once ballchasing.com is free.
    std::vector<std::string> proAccounts; // Picked in the Pros menu.
    std::string statsFor;                 // Whose stats are waited for,
    double statsAt = 0.;                  // and when the resting selection asks for them.
    bool awaitingKey = false;    // Set by Get My Key: the next key copied is picked up.
    bool connecting = false, connected = false; // A ballchasing key is being checked, and it was just accepted.
    double connectedSince = 0.;                 // When its message first showed.
    unsigned long clipboard = 0; // The clipboard's change count when last looked at.
    std::string selected, proSelected;
    std::shared_ptr<review::Desk> review; // ReviewDesk.h
    char search[64]{}, rename[64]{}, proSearch[64]{};
};

} // namespace ascend::replays
