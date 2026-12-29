#pragma once

// Every Benchmark mechanic: where it sits in the menu, which setups it plays and what counts.
// No game or menu types, so it is all unit tested.

#include "BenchmarkPickedShots.h"
#include "MechanicsLabRules.h"
#include "Training.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace training::benchmark {

inline constexpr std::array categories{"Movement", "Shooting", "Dribbling", "Pinches", "Aerial Shots"};
inline constexpr int categoryCount = static_cast<int>(categories.size());
enum Category { movement, shooting, dribbling, pinches, aerialShots };
// Sections with one "Allow Bounces" and one Goal Barrier for everything inside them.
inline constexpr bool hasBounces(int category) { return category == shooting || category == aerialShots; }
inline constexpr bool hasBarrier(int category) { return category == shooting || category == dribbling; }

// What a mechanic asks for beyond the plain counts below.
enum class Special : std::uint8_t {
    none, halfFlip, speedFlip, carry, flick45, flick180, musty, breezi,
    pinchGround, pinchCeiling, kuxir, redirect, sideRedirect,
    groundDribble, wallDribble, dribbleDoubleTap, doubleTap, ceilingDouble, ceilingReset, resetMusty,
    resetDoubleTap, pop, stallReset, arsenal, heli, tko, spinReset, pogoFloor, pogoCeiling,
    psycho, mustyPsycho, ceilingShot, ceilingMusty, zen, multiPop,
};
enum class Flip : std::uint8_t { any, front, back, side, diagonal };
inline constexpr std::array flipNames{"Any", "Front flip", "Backflip", "Side flip", "Diagonal flip"};

struct Need {
    Special special = Special::none;
    bool goal = true;
    Flip flip = Flip::any;
    bool flipRequired = false;
    int resets = 0, airTouches = 0;
    bool backboard = false;
    // A custom mechanic with nothing to check is marked by the player.
    bool selfMarked = false;
};

// Where the starts of a mechanic come from.
enum class Feed : std::uint8_t { slot, powerShots, doubleTaps, aerial, halfFlip, speedFlip, carry, flick };

// The Aerial Shots setups a mechanic takes, one bit per training::aerialSetupType.
inline constexpr unsigned setupBit(int type) { return 1u << (type - 1); }
inline constexpr unsigned wallSetups = setupBit(1) | setupBit(4), groundSetups = setupBit(2) | setupBit(3),
    crossmapSetups = setupBit(5) | setupBit(6), airborneSetups = setupBit(7);

struct Entry {
    std::string id, name, group; // group is the dropdown it sits in, or empty.
    int category = 0;
    Feed feed = Feed::slot;
    std::string slot;            // Picked shots, played before the pool. "-b", "-i" or "-a" is added when there is one per level.
    bool tiers = false;
    Need need;
    std::string setup, counts, clip; // clip is under the data folder, empty for no preview.
    float seconds = 12.f;        // Typical time per attempt.
    bool custom = false;
    unsigned aerial = 0;         // Which Aerial Shots setups, for Feed::aerial.
    bool forReset = false;       // Leaves out pool shots too short in the air to reset on.
    bool hidden = false;         // Only offered while picked. A weakness benchmark or a shared code brings it in.
};

// One kind of Aerial Shots setup with any finish, by training::aerialSetupType.
inline std::string setupEntryId(int type) { return std::string("setup-") + aerialSetupIds[std::clamp(type, 1, aerialSetupCount) - 1]; }

inline constexpr std::array tierSuffixes{"-b", "-i", "-a"};

namespace detail {
inline std::vector<Entry> builtinEntries()
{
    using S = Special;
    std::vector<Entry> all;
    const auto add = [&](const char* id, const char* name, int category, const char* group, const char* slot,
                         Need need, const char* setup, const char* counts, const char* clip = "",
                         bool tiers = false, float seconds = 12.f, Feed feed = Feed::slot) {
        all.push_back({id, name, group, category, feed, slot, tiers, need, setup, counts, clip, seconds, false, 0, false});
    };
    const auto goal = [](S special = S::none) { Need n; n.special = special; return n; };
    const auto free = [](S special) { Need n; n.special = special; n.goal = false; return n; };
    const auto resets = [](int count, S special = S::none) { Need n; n.special = special; n.resets = count; return n; };
    const auto flipped = [](Flip flip) { Need n; n.flip = flip; n.flipRequired = true; return n; };
    const auto dribble = [](S special) { Need n; n.special = special; n.airTouches = 3; return n; };

    add("half-flip", "Half Flip", movement, "", "", free(S::halfFlip), "Flat ground, no ball in play.",
        "Backflip, cancel it in time, roll over, and quickly land boosting, facing back the way you came.", "MechanicsLab/half-flip.mp4", false, 5.f, Feed::halfFlip);
    add("speedflip", "Speedflip", movement, "", "", free(S::speedFlip), "Flat ground, no ball in play.",
        "Jump, quickly front diagonal flip with air roll held, cancel it quickly, keep boosting, and land straight at high speed.", "MechanicsLab/speed-flip.mp4", false, 5.f, Feed::speedFlip);

    add("power-shots", "Power Shots", shooting, "", "", goal(), "Striker's shots at the level you pick.",
        "Touch the ball and score.", "MechanicsLab/power-shot.mp4", true, 8.f, Feed::powerShots);
    // Where a mechanic plays one of the plugin's own pools. Picked rounds in its slot still come first.
    const auto pool = [&](Feed feed, unsigned aerial = 0, bool forReset = false) {
        all.back().feed = feed;
        all.back().aerial = aerial;
        all.back().forReset = forReset;
    };
    add("redirects", "Redirects", shooting, "", "redirects", goal(S::redirect), "Passes and high balls to redirect.",
        "Touch the ball while your car is in the air, then score.", "Benchmark/redirect-1.mp4", true, 10.f);
    pool(Feed::aerial, airborneSetups);

    add("basic-carry", "Basic Carry", dribbling, "", "", free(S::carry), "The ball starts on your car.",
        "Keep the ball on your roof for 6 seconds. No goal needed.", "MechanicsLab/ground-dribble.mp4", false, 10.f, Feed::carry);
    const auto flick = [&](const char* id, const char* name, Need need, const char* counts, const char* clip = "") {
        add(id, name, dribbling, "Flicks", "", need, "The ball starts on your car.", counts, clip, false, 9.f, Feed::flick);
    };
    flick("flick-front", "Front Flick", flipped(Flip::front), "Hit the ball with a front flip, then score.");
    flick("flick-diagonal", "Diagonal Flick", flipped(Flip::diagonal), "Hit the ball with a diagonal flip, then score.");
    flick("flick-45", "45 Degree Flick", goal(S::flick45), "Turn your nose partly sideways after takeoff, hit the ball with a flip, then score.", "MechanicsLab/45-flick.mp4");
    flick("flick-180", "180 Degree Flick", goal(S::flick180), "Turn your nose most of the way around after takeoff, hit the ball with a flip, then score.");
    flick("flick-musty", "Musty Flick", goal(S::musty), "Tip your nose down, hit the ball with a backflip, then score.", "MechanicsLab/musty-flick.mp4");
    flick("flick-mawkzy", "Mawkzy Flick", goal(S::flick45), "Turn your nose partly sideways after takeoff, hit the ball with a flip, then score.");
    flick("flick-breezi", "Breezi Flick", goal(S::breezi), "Air roll, tip your nose down, hit the ball with a backflip, then score.", "MechanicsLab/breezi-flick.mp4");

    add("pinch-ground", "Ground Pinch", pinches, "", "pinch-ground", goal(S::pinchGround), "Set up to pinch on the floor.",
        "Pinch the ball hard on the floor so it shoots off, then score.");
    add("pinch-ceiling", "Ceiling Pinch", pinches, "", "pinch-ceiling", goal(S::pinchCeiling), "Set up to pinch on the ceiling.",
        "Pinch the ball hard on the ceiling so it shoots off, then score.");
    add("pinch-kuxir", "Kuxir Pinch", pinches, "", "pinch-kuxir", goal(S::kuxir), "A side wall pinch from your own half.",
        "Pinch the ball hard on a side wall, from your half or near midfield, so it shoots off, then score.");

    const auto air = [&](const char* id, const char* name, const char* group, const char* slot, Need need,
                         const char* setup, const char* counts, const char* clip = "", bool tiers = false) {
        add(id, name, aerialShots, group, slot, need, setup, counts, clip, tiers, 14.f);
    };
    const char* crossmapSetup = "Up your own back wall or corner, then the length of the field.";
    air("air-ground", "Ground to Air Dribble", "Air Dribbles", "", dribble(S::groundDribble),
        "The ball starts low. Lift it.", "Take off from the floor, touch the ball 3 times in the air, then score.", "MechanicsLab/air-dribble.mp4", true);
    pool(Feed::aerial, groundSetups);
    air("air-midwall", "Mid-Wall Air Dribble", "Air Dribbles", "air-midwall", dribble(S::wallDribble),
        "Off the side wall around midfield.", "Take off from the wall, touch the ball 3 times in the air, then score.", "", true);
    pool(Feed::aerial, wallSetups);
    air("air-corner", "Far Corner Air Dribble", "Air Dribbles", "air-corner", dribble(S::wallDribble),
        "From a far corner, a long way from goal.", "Take off from the wall, touch the ball 3 times in the air, then score.", "", true);
    air("air-crossmap", "Crossmap Air Dribble", "Air Dribbles", "", dribble(S::wallDribble),
        crossmapSetup, "Take off from the wall, touch the ball 3 times in the air, then score.");
    pool(Feed::aerial, crossmapSetups);
    all.back().seconds = 18.f;
    air("double-tap", "Double Tap", "Double Taps", "", goal(S::doubleTap),
        "A ball to put off the backboard.", "Put the ball off the backboard, touch it again in the air, then score.", "MechanicsLab/double-tap.mp4", true);
    pool(Feed::doubleTaps);
    air("air-dribble-double-tap", "Air Dribble Double Tap", "Double Taps", "air-midwall", dribble(S::dribbleDoubleTap),
        "Off the side wall around midfield.", "Touch the ball 3 times in the air, put it off the backboard with a touch after it comes off, then score.");
    pool(Feed::aerial, wallSetups);
    air("ceiling-double", "Ceiling Double", "Double Taps", "ceiling-feed", resets(1, S::ceilingDouble),
        "A high ball near the ceiling.", "Get your wheels on the ceiling, get a flip reset, put the ball off the backboard and score.");

    air("flip-reset", "Flip Reset", "Flip Resets", "", resets(1), "A ball you can get under.",
        "Get a flip reset (wheels on the ball in the air), then score.", "MechanicsLab/flip-reset.mp4", true);
    pool(Feed::aerial, airborneSetups, true);
    air("reset-ground", "Ground-to-Air Reset", "Flip Resets", "", resets(1), "The ball starts low. Lift it.",
        "Get a flip reset (wheels on the ball in the air), then score.", "", true);
    pool(Feed::aerial, groundSetups, true);
    air("reset-wall", "Wall-Setup Reset", "Flip Resets", "reset-wall", resets(1), "A side wall setup.",
        "Get a flip reset (wheels on the ball in the air), then score.", "", true);
    pool(Feed::aerial, wallSetups);
    const auto reset = [&](const char* id, const char* name, Need need, const char* counts, const char* clip = "") {
        air(id, name, "Flip Resets", "", need, "A ball in the air.", counts, clip);
        pool(Feed::aerial, airborneSetups, true);
    };
    air("reset-ceiling", "Ceiling Flip Reset", "Flip Resets", "ceiling-feed", resets(1, S::ceilingReset),
        "A high ball near the ceiling.", "Drive on the ceiling, then get a flip reset and score.");
    // Carried off a wall or the floor, as the tutorials teach it. High aerial pickups leave no room for the musty.
    air("reset-musty", "Flip Reset Musty", "Flip Resets", "reset-musty", resets(1, S::resetMusty), "A ball to carry off the wall.",
        "Get a flip reset, hit the ball with a backflip, then score.", "", true);
    pool(Feed::aerial, wallSetups | groundSetups, true);
    air("reset-double-tap", "Flip Reset Double Tap", "Flip Resets", "", resets(1, S::resetDoubleTap),
        "A ball to put off the backboard.", "Get a flip reset, put the ball off the backboard, touch it again, then score.");
    pool(Feed::doubleTaps);
    reset("reset-pop", "Pop Reset", resets(1, S::pop), "Get a flip reset, hit the ball with your flip, then score.", "MechanicsLab/pop-reset.mp4");
    air("reset-crossmap-double-pop", "Crossmap Double Pop Reset", "Flip Resets", "", resets(2, S::multiPop),
        crossmapSetup, "Get a flip reset and pop the ball with your flip, do it again, then score.");
    pool(Feed::aerial, crossmapSetups, true);
    all.back().seconds = 18.f;
    air("reset-crossmap-triple-pop", "Crossmap Triple Pop Reset", "Flip Resets", "", resets(3, S::multiPop),
        crossmapSetup, "Get a flip reset and pop the ball with your flip 3 times, then score.");
    pool(Feed::aerial, crossmapSetups, true);
    all.back().seconds = 18.f;
    reset("reset-stall", "Stall Reset", resets(2, S::stallReset), "Get a flip reset, stall, get a second reset, then score.");
    reset("rapid-reset", "Rapid Reset", resets(2), "Get 2 flip resets, using your flip in between, then score.", "Benchmark/rapid-reset.mp4");
    reset("reset-murie", "Murie Reset", resets(2), "Get 2 flip resets, using your flip in between, then score.");
    reset("reset-arsenal", "Arsenal Reset", resets(1, S::arsenal), "Get a flip reset with your nose tilted up, then score.");
    reset("reset-maktuf", "Maktuf Reset", resets(2), "Get 2 flip resets, using your flip in between, then score.");
    reset("reset-heli", "Heli Reset", resets(1, S::heli), "Spin with air roll, stall, get a flip reset, then score.");
    reset("reset-tko", "TKO Reset", resets(1, S::tko), "Flip before or into your first touch, get a flip reset, then score.");
    reset("reset-triple", "Triple Reset", resets(3), "Get 3 flip resets, using your flip between each, then score.");
    reset("reset-360-maktuf", "360 Maktuf Reset", resets(2, S::spinReset), "Get 2 flip resets with a big air roll spin between them, then score.");
    reset("reset-quad", "Quad Reset and More", resets(4), "Get 4 or more flip resets, using your flip between each, then score.");

    air("pogo-reset", "Flip Reset Pogo", "Pogos", "pogo-floor", resets(1, S::pogoFloor), "A high ball to reset on.",
        "Get a flip reset, bounce the ball off the floor, touch it again, then score.");
    air("pogo-ceiling", "Ceiling Pogo", "Pogos", "pogo-ceiling", resets(1, S::pogoCeiling), "A ball near the ceiling.",
        "Get a flip reset up near the ceiling, bounce the ball off the floor, touch it again, then score.");
    air("ceiling-shot", "Ceiling Shot", "Ceiling Shots", "ceiling-shot", goal(S::ceilingShot), "Take it up the wall to the ceiling.",
        "Get your wheels on the ceiling, then hit the ball with a flip and score.", "MechanicsLab/ceiling-shot.mp4");
    air("ceiling-musty", "Ceiling Musty", "Ceiling Shots", "ceiling-shot", goal(S::ceilingMusty), "Take it up the wall to the ceiling.",
        "Get your wheels on the ceiling, then hit the ball with a backflip and score.");
    air("sidewall-redirect", "Sidewall Redirect", "Reads", "sidewall-redirect", goal(S::sideRedirect),
        "The ball rolls toward you. Send it into the sidewall or corner.", "Hit the ball into the sidewall or corner, touch it again after it comes off, then score.");
    air("psycho", "Psychos", "Reads", "psycho", goal(S::psycho), "Start near your own goal or corner.",
        "Put the ball off your own backboard or corner, touch it again, then score.");
    air("musty-psycho", "Musty Psycho", "Reads", "musty-psycho", goal(S::mustyPsycho), "Start near your own goal.",
        "Hit the ball with a backflip, put it off your own backboard, touch it again, then score.");
    air("zen", "Zen Touch", "", "zen", free(S::zen), "A fast ball comes at you.",
        "Touch the ball and keep it close to you. No goal needed.");

    // Aerial Shots by setup, as they are practiced there: any touch, any finish.
    constexpr std::array<const char*, aerialSetupCount> setupNames{"Mid-Wall Setups", "Ground-to-Air Setups",
        "Far Ground-to-Air Setups", "Cross-Map Wall Setups", "Own-Corner Crossmaps", "Own-Backwall Roll-Ups",
        "Airborne Pickups", "Corner Setups"};
    for (int type = 1; type <= aerialSetupCount; ++type) {
        air("", setupNames[type - 1], "", "", goal(), "Aerial Shots setups of one kind, at the level you pick.",
            "Touch the ball and score.", "", true);
        all.back().id = setupEntryId(type);
        all.back().hidden = true;
        pool(Feed::aerial, setupBit(type));
    }
    return all;
}
// The player's own descriptions from the mechanics checklist. The rest keep their setup line.
inline constexpr std::pair<std::string_view, const char*> descriptions[]{
    {"power-shots", "Hit the ball hard and on target from a moving setup. The level sets how fast and awkward the setups are."},
    {"redirects", "Jump to meet a pass or high ball in the air and redirect it into the net."},
    {"basic-carry", "Balance the ball on your roof and drive with it without letting it fall."},
    {"flick-front", "Start a dribble, then front flip into the ball to flick it."},
    {"flick-diagonal", "Start a dribble, then diagonal flip into the ball to flick it."},
    {"flick-180", "Start a dribble, jump, turn your car most of the way around, then flip into the ball."},
    {"flick-mawkzy", "Start a dribble, jump and turn your car sideways, then flip back into the ball."},
    {"half-flip", "Backflip cancel and air roll to land facing the other way."},
    {"speedflip", "Diagonal flip cancel and boost while staying on a straight line."},
    {"sidewall-redirect", "Hit the ball into the sidewall or corner then skim it into the net."},
    {"pinch-ground", "Get a flip reset or fall from the ceiling, and pinch the ball as it touches the ground."},
    {"pinch-ceiling", "Pinch the ball off of the ceiling."},
    {"pinch-kuxir", "Pinch the ball against the wall into the net, starting from behind half."},
    {"air-ground", "Start an air dribble from the ground."},
    {"air-midwall", "Air dribble from the midfield wall."},
    {"air-corner", "Air dribble from the far side wall."},
    {"air-crossmap", "Roll the ball up your own back wall or corner and air dribble it the length of the field."},
    {"double-tap", "Hit the ball against the backboard then score it."},
    {"air-dribble-double-tap", "Carry the ball in the air, hit it to the backboard and score."},
    {"ceiling-double", "Hit the ball to the backboard, get a reset on the ceiling and score."},
    {"flip-reset", "Touch the ball with all four wheels in the air to get your flip back, then score."},
    {"reset-ground", "Start a carry from the ground, get a reset, then score."},
    {"reset-wall", "Carry off the wall, get a reset, and finish."},
    {"reset-ceiling", "Get a reset on the ceiling then use that flip to get a reset on the ball."},
    {"reset-double-tap", "Get a reset, hit the ball into the backboard, then score."},
    {"pogo-reset", "Carry the ball, get a reset, then pogo off the ground and score."},
    {"pogo-ceiling", "Get a ceiling reset, pogo, then score."},
    {"ceiling-shot", "Drive up to the ceiling, drop off without jumping, and use the saved flip to score."},
    {"ceiling-musty", "Ceiling shot finished with a musty flick."},
    {"psycho", "Hit the ball into your own backboard or corner, then redirect it into the other net."},
    {"musty-psycho", "Musty flick the ball into your own backwall or corner, then psycho it into the net."},
    {"zen", "Slow a fast ball by catching it with your windshield and keep control."},
    {"flick-45", "Turn the car about 45 degrees to the ball, jump, and diagonal flip."},
    {"flick-musty", "Bring the nose of your car backwards then backflip to flick the ball."},
    {"flick-breezi", "Tornado spin until your nose faces the ground, then finish with a musty."},
    {"reset-musty", "Get a reset, then finish with a musty flick."},
    {"reset-pop", "Start an air dribble then get a reset and pop the ball into the net."},
    {"reset-crossmap-double-pop", "Air dribble from your own back wall, get a reset and pop the ball, then reset and pop again."},
    {"reset-crossmap-triple-pop", "Air dribble from your own back wall and chain three reset and pop touches before you score."},
    {"reset-stall", "Get a reset then stall to get a second reset and score."},
    {"rapid-reset", "Get a reset, then diagonal flip cancel to get another reset."},
    {"reset-arsenal", "Get a reset with your nose facing up."},
    {"reset-murie", "Get a reset, flip into the ball to keep it close, then get a second reset and score."},
    {"reset-tko", "Flip into the ball on your first touch, then get a reset on it and score."},
    {"reset-360-maktuf", "Get a reset, spin a full air roll, then get a second reset and score."},
    {"reset-maktuf", "After a reset, backwards diagonal flip cancel to get another reset."},
    {"reset-heli", "Stall reset while spinning."},
    {"reset-triple", "Get 3 resets then score."},
    {"reset-quad", "Get 4+ resets then score."},
};
inline std::vector<Entry> describedEntries()
{
    auto all = builtinEntries();
    for (const auto& [id, words] : descriptions)
        for (auto& entry : all)
            if (entry.id == id) entry.setup = words;
    return all;
}
} // namespace detail

// The built in mechanics, then the player's own.
inline std::vector<Entry>& entries()
{
    static std::vector<Entry> all = detail::describedEntries();
    return all;
}
// A shot into the target backboard is a miss and resets, as in Striker. Mechanics that use the backboard,
// and ones that need no goal, play on.
inline bool backboardEndsAttempt(const Entry& e)
{
    using S = Special;
    if (!e.need.goal || e.need.backboard || e.category == movement) return false;
    switch (e.need.special) {
    case S::doubleTap: case S::dribbleDoubleTap: case S::ceilingDouble: case S::resetDoubleTap:
    case S::psycho: case S::mustyPsycho: case S::sideRedirect:
    case S::zen: case S::carry: case S::halfFlip: case S::speedFlip:
        return false;
    default:
        return true;
    }
}
inline const std::size_t builtinCount = detail::builtinEntries().size();

inline int findEntry(std::string_view id)
{
    if (id == "corner-psycho") id = "psycho"; // Folded into Psychos.
    if (id == "corner-redirect") id = "sidewall-redirect"; // Merged into Sidewall Redirect.
    const auto& all = entries();
    for (std::size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return static_cast<int>(i);
    return -1;
}

// --- Setups ---------------------------------------------------------------------------------

// Packs whose rounds are passes to redirect. Power Shots leaves them out.
inline bool redirectShot(const PackShot& shot)
{
    constexpr std::array<std::string_view, 6> packs{"8D93-C997-0ACD-8416", "C7E0-9E0B-B739-A899",
        "E825-8BE8-79FA-F879", "DF0E-C915-4B43-F767", "382B-6321-161F-5E98", "759E-EE56-74FE-E279"};
    return std::ranges::find(packs, shot.packCode) != packs.end() || shot.ball.z > 700.f;
}

// Steps through a list so neighbouring rounds of one pack are not played back to back. Same order every run.
inline std::vector<PackShot> strided(const std::vector<PackShot>& shots)
{
    std::vector<PackShot> order;
    const std::size_t count = shots.size();
    std::size_t step = count > 11 ? 11 : 1;
    while (step > 1 && count % step == 0) --step;
    for (std::size_t i = 0; i < count; ++i) order.push_back(shots[i * step % count]);
    return order;
}

// The plugin's own shot files, by difficulty. Empty until they are loaded.
using Pool = std::array<std::vector<PackShot>, 3>;
inline Pool& powerPool() { static Pool pool; return pool; }
inline Pool& aerialPool() { static Pool pool; return pool; }
inline Pool& doubleTapPool() { static Pool pool; return pool; }

// The benchmark keeps the shots it was built on, so shots promoted later don't change what it asks for.
inline std::vector<PackShot> benchmarkShots(const std::vector<PackShot>& tier)
{
    std::vector<PackShot> kept;
    for (const auto& shot : tier) if (!shot.promoted) kept.push_back(shot);
    return kept;
}
inline void setPowerPool(const PackCatalog& striker)
{
    for (std::size_t tier = 0; tier < powerPool().size(); ++tier) {
        std::vector<PackShot> kept;
        for (const auto& shot : striker[tier]) if (!shot.promoted && !redirectShot(shot)) kept.push_back(shot);
        powerPool()[tier] = strided(kept);
    }
}
inline void setAerialPool(const PackCatalog& aerial)
{
    for (std::size_t tier = 0; tier < aerialPool().size(); ++tier) aerialPool()[tier] = benchmarkShots(aerial[tier]);
}
inline void setDoubleTapPool(const PackCatalog& doubles)
{
    for (std::size_t tier = 0; tier < doubleTapPool().size(); ++tier) doubleTapPool()[tier] = strided(benchmarkShots(doubles[tier]));
}

inline bool listed(std::span<const PoolRef> refs, const PackShot& shot)
{
    return std::ranges::any_of(refs, [&](const PoolRef& ref) { return ref.round == shot.sourceRound && ref.pack == shot.packCode; });
}

inline std::vector<PackShot> aerialShotsFor(unsigned setups, int tier, bool forReset, bool redirect = false)
{
    std::vector<PackShot> kept;
    for (const auto& shot : aerialPool()[tier])
        if ((setups & setupBit(aerialSetupType(shot))) && !listed(poolSkips, shot) && !(forReset && listed(resetSkips, shot))
            && !(redirect && listed(redirectSkips, shot)))
            kept.push_back(shot);
    return strided(kept);
}

// Starts that no pack is needed for: the car and ball are placed by hand.
inline const std::vector<PackShot>& madeStarts(Feed feed)
{
    const auto lab = [](ascend::lab::Drill drill) {
        const auto spawn = ascend::lab::rules(drill).player;
        const int yaw = static_cast<int>(spawn.yaw * 32768.f / 3.14159265f);
        // The ball waits in a far corner, out of the way.
        return PackShot{spawn.position, {3000.f, -4600.f, standardRadius}, {}, 0, yaw, 0, "ASCEND", 1};
    };
    const auto carried = [](float x, float speed) {
        return PackShot{{x, -2400.f, 17.f}, {x, -2385.f, 145.f}, {0.f, speed, 0.f}, 0, 16384, 0, "ASCEND", 1, speed};
    };
    static const std::vector<PackShot> half{lab(ascend::lab::Drill::halfFlip)};
    static const std::vector<PackShot> speed{lab(ascend::lab::Drill::speedFlip)};
    static const std::vector<PackShot> carry{carried(0.f, 500.f), carried(-900.f, 700.f), carried(900.f, 600.f)};
    static const std::vector<PackShot> none;
    switch (feed) {
    case Feed::halfFlip: return half;
    case Feed::speedFlip: return speed;
    case Feed::carry:
    case Feed::flick: return carry;
    default: return none;
    }
}

// The starts one mechanic plays at a difficulty: its picked rounds, then its pool. A mechanic without
// difficulty buttons plays the Intermediate ones. Empty when they are not available.
inline std::vector<PackShot> shotsFor(const Entry& entry, int tier)
{
    const int level = entry.tiers ? std::clamp(tier, 0, 2) : 1;
    std::vector<PackShot> shots;
    if (!entry.slot.empty()) {
        const std::string perLevel = entry.slot + tierSuffixes[level];
        for (const auto& slot : shotSlots())
            if (perLevel == slot.id || entry.slot == slot.id) shots.insert(shots.end(), slot.shots.begin(), slot.shots.end());
    }
    const auto add = [&](const std::vector<PackShot>& more) { shots.insert(shots.end(), more.begin(), more.end()); };
    switch (entry.feed) {
    case Feed::slot: break;
    case Feed::powerShots: add(powerPool()[level]); break;
    case Feed::doubleTaps: add(doubleTapPool()[level]); break;
    case Feed::aerial:
        // Crossmap starts are few, so those mechanics play every level's.
        if (entry.aerial == crossmapSetups && !entry.tiers)
            for (int t = 0; t < 3; ++t) add(aerialShotsFor(entry.aerial, t, entry.forReset));
        else {
            add(aerialShotsFor(entry.aerial, level, entry.forReset, entry.need.special == Special::redirect));
            if (shots.empty()) {
                for (int t = level + 1; t < 3 && shots.empty(); ++t)
                    add(aerialShotsFor(entry.aerial, t, entry.forReset, entry.need.special == Special::redirect));
                for (int t = level - 1; t >= 0 && shots.empty(); --t)
                    add(aerialShotsFor(entry.aerial, t, entry.forReset, entry.need.special == Special::redirect));
            }
        }
        break;
    default: add(madeStarts(entry.feed)); break;
    }
    return shots;
}

// --- The player's own mechanics ---------------------------------------------------------------

// The kinds of setup a player's own mechanic can play.
struct SetupType {
    const char* id;
    const char* name;
    const char* slot;
    Feed feed;
    unsigned aerial;
    bool tiers;
};
inline constexpr std::array<SetupType, 7> setupTypes{{
    {"power-shot", "Power Shot", "", Feed::powerShots, 0, true},
    {"ground-dribble", "Ground Dribble", "", Feed::carry, 0, false},
    {"ground-to-air", "Ground to Air", "", Feed::aerial, groundSetups, true},
    {"wall", "Wall", "air-midwall", Feed::aerial, wallSetups, true},
    {"airborne", "Airborne Ball", "", Feed::aerial, airborneSetups, true},
    {"backboard", "Backboard", "", Feed::doubleTaps, 0, true},
    {"no-ball", "No Ball", "", Feed::halfFlip, 0, false},
}};
inline const SetupType& setupType(std::string_view id)
{
    for (const auto& type : setupTypes) if (id == type.id) return type;
    return setupTypes.front();
}

struct Custom {
    int number = 0;
    std::string name, description;
    int category = shooting;
    std::string setup = "power-shot"; // A SetupType id.
    bool goal = true, backboard = false;
    int resets = 0, airTouches = 0;
    Flip flip = Flip::any;
    bool flipRequired = false;
};

// What a mechanic the player added really asks for: only its requirements are checked, never its description.
inline std::string customCounts(const Need& need)
{
    std::vector<std::string> parts;
    if (need.flipRequired) {
        std::string flip = need.flip == Flip::any ? "flip" : flipNames[static_cast<int>(need.flip)];
        flip[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(flip[0])));
        parts.push_back("hit the ball with a " + flip);
    }
    const auto amount = [](int count, const char* one, const char* many) { return std::to_string(count) + " " + (count == 1 ? one : many); };
    if (need.resets) parts.push_back("get " + amount(need.resets, "flip reset", "flip resets"));
    if (need.airTouches) parts.push_back(amount(need.airTouches, "touch", "touches") + " in the air");
    if (need.backboard) parts.push_back("put the ball off the backboard");
    if (need.goal) parts.push_back("score");
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i)
        text += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0]))), text += ".";
    return text;
}

inline Entry customEntry(const Custom& custom)
{
    const auto& type = setupType(custom.setup);
    Entry entry;
    entry.id = "custom-" + std::to_string(custom.number);
    entry.name = custom.name;
    entry.category = std::clamp(custom.category, 0, categoryCount - 1);
    entry.feed = type.feed;
    entry.slot = type.slot;
    entry.aerial = type.aerial;
    entry.tiers = type.tiers;
    entry.setup = custom.description.empty() ? std::string{type.name} + " setups." : custom.description;
    entry.need.goal = custom.goal;
    entry.need.backboard = custom.backboard;
    entry.need.resets = std::clamp(custom.resets, 0, 9);
    entry.need.airTouches = std::clamp(custom.airTouches, 0, 20);
    entry.need.flip = custom.flip;
    entry.need.flipRequired = custom.flipRequired;
    entry.need.selfMarked = !custom.goal && !custom.backboard && !custom.resets && !custom.airTouches && !custom.flipRequired;
    entry.counts = entry.need.selfMarked ? std::string("Mark attempts yourself with Count It.") : customCounts(entry.need);
    entry.custom = true;
    return entry;
}

inline void setCustomEntries(const std::vector<Custom>& custom)
{
    entries().resize(builtinCount);
    for (const auto& one : custom) entries().push_back(customEntry(one));
}

} // namespace training::benchmark
