#pragma once

#include "Benchmark.h"
#include "BenchmarkCatalog.h"
#include "BenchmarkRules.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <numbers>
#include <optional>
#include <ostream>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The attempt-based benchmark: what the player picked, the fixed sequence each mechanic plays, what a
// run saves, and how runs compare. No game or menu types, so it is all unit tested.
#include "BenchmarkVariationData.h"

namespace training::benchmark {


// How far a shot may vary and still be the same shot. Nothing for a shot that was never checked.
inline ShotEnvelope shotBounds(const PackShot& shot)
{
    for (const auto& row : shotBoundsRows)
        if (shot.packCode == row.pack && shot.sourceRound == row.round) return row.bounds;
    return {};
}

// --- The fixed sequence ---------------------------------------------------------------------

struct Attempt {
    int shot = 0;
    bool mirrored = false;
    bool operator==(const Attempt&) const = default;
};

// The same list every run, and a longer run starts with a shorter one. Each shot is played once
// from both sides before any of them repeats.
inline std::vector<Attempt> attemptSequence(int shots, int count)
{
    std::vector<Attempt> result;
    for (int i = 0; shots > 0 && i < count; ++i) {
        const int half = i / shots, shot = i % shots;
        result.push_back({shot, (half + shot) % 2 != 0});
    }
    return result;
}

// Which shot of the sequence the player is on. It stays put until they make it, or miss it three times in a row.
struct Station {
    static constexpr int triesEach = 3;
    int setup = 0, missesInRow = 0;
    void record(bool made)
    {
        if (!made && ++missesInRow < triesEach) return;
        ++setup;
        missesInRow = 0;
    }
};

// An untouched feed, for the menu preview only. Flat walls and simple bounces: close enough to show
// the setup, not a substitute for the game or for RocketSim.
inline std::vector<Position> feedPath(const PackShot& shot, float seconds, float step = 1.f / 60.f)
{
    constexpr float gravity = 650.f, drag = .03f, bounce = .6f, grip = .8f;
    constexpr float radius = standardRadius, sideWall = 4096.f, ceiling = 2044.f;
    std::vector<Position> path{shot.ball};
    Position p = shot.ball, v = shot.velocity;
    for (float t = step; t <= seconds; t += step) {
        v.z -= gravity * step;
        for (auto* axis : {&v.x, &v.y, &v.z}) *axis *= 1.f - drag * step;
        p.x += v.x * step, p.y += v.y * step, p.z += v.z * step;
        const auto hit = [&](float& at, float& speed, float& a, float& b, float limit) {
            at = limit;
            speed = -speed * bounce;
            if (std::abs(speed) < 90.f) speed = 0.f;       // Settle instead of buzzing on the floor,
            else a *= grip, b *= grip;                     // and only lose roll speed on a real bounce.
        };
        if (p.z < radius && v.z < 0.f) hit(p.z, v.z, v.x, v.y, radius);
        if (p.z > ceiling - radius && v.z > 0.f) hit(p.z, v.z, v.x, v.y, ceiling - radius);
        if (p.x > sideWall - radius && v.x > 0.f) hit(p.x, v.x, v.y, v.z, sideWall - radius);
        if (p.x < -sideWall + radius && v.x < 0.f) hit(p.x, v.x, v.y, v.z, -sideWall + radius);
        const bool mouth = std::abs(p.x) < goalHalfWidth - radius && p.z < goalHeight - radius;
        if (!mouth && p.y > blockerY - radius && v.y > 0.f) hit(p.y, v.y, v.x, v.z, blockerY - radius);
        if (p.y < -blockerY + radius && v.y < 0.f) hit(p.y, v.y, v.x, v.z, -blockerY + radius);
        path.push_back(p);
    }
    return path;
}

// --- What the player chooses ----------------------------------------------------------------

struct Barrier {
    Difficulty difficulty = Difficulty::fullGoal;
    MovingBarrierMode movement = MovingBarrierMode::off;
    bool on() const { return difficulty != Difficulty::fullGoal; }
    // An open goal is one setting, whatever movement was last chosen.
    bool operator==(const Barrier& other) const
    {
        return difficulty == other.difficulty && (!on() || movement == other.movement);
    }
    bool target() const { return targetUp(difficulty, movement); }
    const char* kind() const { return target() ? "Target" : "Barrier"; } // What label() is the setting of.
    std::string label() const
    {
        if (!on()) return "Off";
        std::string text = difficultyNames[static_cast<int>(difficulty) + 1];
        if (movement == MovingBarrierMode::movingOpening) text += ", moving";
        if (movement == MovingBarrierMode::realisticKeeper) text += " keeper";
        return text;
    }
};

// Six attempts are the three shots from both sides: the default, and the fewest worth judging.
inline constexpr int minimumAttempts = 6, fewestAttempts = 1, maximumAttempts = 48;
inline int stepAttempts(int value, int step) { return std::clamp(value + step, fewestAttempts, maximumAttempts); }

struct Choice {
    bool selected = false;
    int attempts = minimumAttempts;
    int tier = 1; // Only for mechanics with difficulty buttons.
    // Set only when this mechanic differs from its category's setting.
    std::optional<Barrier> barrier;
    std::optional<bool> bounces;
};

struct Plan {
    std::vector<Choice> choices; // One per catalog entry.
    std::array<Barrier, categoryCount> barriers{};
    std::array<bool, categoryCount> bounces{true, true, true, true, true}; // As in Double Taps, on by default.

    Plan() : choices(entries().size()) {}
    Choice& choice(int entry)
    {
        if (entry >= static_cast<int>(choices.size())) choices.resize(entry + 1);
        return choices[entry];
    }
    Choice choice(int entry) const { return entry < static_cast<int>(choices.size()) ? choices[entry] : Choice{}; }
    int tierFor(int entry) const { return entries().at(entry).tiers ? std::clamp(choice(entry).tier, 0, 2) : 0; }
    // What the player picked, in menu order.
    std::vector<int> picked() const
    {
        std::vector<int> result;
        for (int i = 0; i < static_cast<int>(entries().size()); ++i)
            if (choice(i).selected) result.push_back(i);
        return result;
    }
    // What this run plays: the picks, leaving out anything with no setup to play.
    std::vector<int> order() const
    {
        auto result = picked();
        std::erase_if(result, [&](int i) { return shotsFor(entries()[i], tierFor(i)).empty(); });
        return result;
    }
    Barrier barrierFor(int entry) const
    {
        const int category = entries().at(entry).category;
        return hasBarrier(category) ? choice(entry).barrier.value_or(barriers[category]) : Barrier{};
    }
    bool bouncesFor(int entry) const
    {
        const int category = entries().at(entry).category;
        return !hasBounces(category) || choice(entry).bounces.value_or(bounces[category]);
    }
    // True when this mechanic plays with something other than its category's setting.
    bool customized(int entry) const
    {
        const int category = entries().at(entry).category;
        const auto c = choice(entry);
        return (hasBarrier(category) && c.barrier && !(*c.barrier == barriers[category]))
            || (hasBounces(category) && c.bounces && *c.bounces != bounces[category]);
    }
    // A value equal to the category's setting is not an override.
    void setBarrier(int entry, Barrier value)
    {
        const int category = entries().at(entry).category;
        if (value == barriers[category]) choice(entry).barrier.reset();
        else choice(entry).barrier = value;
    }
    void setBounces(int entry, bool on)
    {
        const int category = entries().at(entry).category;
        if (on == bounces[category]) choice(entry).bounces.reset();
        else choice(entry).bounces = on;
    }
    void clearOverrides(int entry)
    {
        choice(entry).barrier.reset();
        choice(entry).bounces.reset();
    }
    int total() const
    {
        int sum = 0;
        for (int i : order()) sum += choice(i).attempts;
        return sum;
    }
};

// --- Results --------------------------------------------------------------------------------

struct MechanicResult {
    std::string id;
    Barrier barrier;
    int goals = 0, attempts = 0, planned = 0, bestStreak = 0;
    float seconds = 0.f;
    std::array<int, failKinds> misses{};
    int tier = 0;
    bool bounces = true;
    int counted = 0, uncounted = 0; // Attempts the player changed with Count It and Don't Count.
    double percent() const { return attempts ? 100. * goals / attempts : 0.; }
    bool sameTest(const MechanicResult& other) const
    {
        return id == other.id && tier == other.tier && barrier == other.barrier && bounces == other.bounces;
    }
    std::string name() const
    {
        const int i = findEntry(id);
        if (i < 0) return "Retired shot type";
        const auto& entry = entries()[i];
        return entry.tiers ? entry.name + " (" + tierNames[std::clamp(tier, 0, 2)] + ")" : entry.name;
    }
};

struct Run {
    long long time = 0;
    bool complete = false;
    std::vector<MechanicResult> mechanics;
    int goals() const { int n = 0; for (const auto& m : mechanics) n += m.goals; return n; }
    int attempts() const { int n = 0; for (const auto& m : mechanics) n += m.attempts; return n; }
    int planned() const { int n = 0; for (const auto& m : mechanics) n += m.planned; return n; }
    int bestStreak() const { int n = 0; for (const auto& m : mechanics) n = std::max(n, m.bestStreak); return n; }
    // Every mechanic counts the same, however many attempts it was given.
    double score() const
    {
        double sum = 0;
        int played = 0;
        for (const auto& m : mechanics) if (m.attempts) sum += m.percent(), ++played;
        return played ? sum / played : 0.;
    }
};

// The setup of an earlier run, so Play Again really is the same test.
inline Plan planOf(const Run& run, Plan plan)
{
    const bool known = std::ranges::any_of(run.mechanics, [](const auto& m) { return findEntry(m.id) >= 0; });
    if (!known) return plan;
    for (auto& choice : plan.choices) choice.selected = false;
    for (const auto& m : run.mechanics) {
        const int i = findEntry(m.id);
        if (i < 0) continue;
        auto& choice = plan.choice(i);
        choice.selected = true;
        choice.attempts = stepAttempts(m.planned, 0);
        choice.tier = m.tier;
        const int category = entries()[i].category;
        plan.clearOverrides(i);
        if (hasBarrier(category)) plan.setBarrier(i, m.barrier);
        if (hasBounces(category)) plan.setBounces(i, m.bounces);
    }
    return plan;
}

// Count It and Don't Count. Keys index menuKeys, buttons index controllerButtons. Buttons are held.
struct Binds {
    int countKey = 43, dontKey = 44;      // O and P
    int countButton = 3, dontButton = 4;  // Left and right stick clicks
    bool operator==(const Binds&) const = default;
};

// A benchmark the player saved or played, offered again from the Benchmark's home screen.
struct Saved {
    std::string name;
    Plan plan;
    bool favorite = false;
};

struct History {
    Binds binds;
    Plan plan;             // The one in the builder, and the one a run plays.
    std::vector<Run> runs; // Oldest first.
    std::vector<Custom> custom;
    std::vector<Saved> saved;
    int last = -1; // The saved benchmark most recently played or saved.
};
inline constexpr std::size_t maximumRuns = 500, maximumSaved = 32;

// Only finished runs of the same mechanics with the same settings compare as a whole.
inline bool comparable(const Run& a, const Run& b)
{
    return a.complete && b.complete && a.mechanics.size() == b.mechanics.size()
        && std::ranges::all_of(a.mechanics, [&](const auto& m) {
            return std::ranges::any_of(b.mechanics, [&](const auto& other) { return m.sameTest(other); });
        });
}

// --- Saved benchmarks -----------------------------------------------------------------------
// A benchmark is its mechanics and their settings. Attempt counts may change, as in comparable().

inline bool sameSetup(const Run& run, const Plan& plan)
{
    const auto order = plan.order();
    return run.complete && !order.empty() && run.mechanics.size() == order.size()
        && std::ranges::all_of(order, [&](int i) {
            return std::ranges::any_of(run.mechanics, [&](const auto& m) {
                return m.id == entries()[i].id && m.tier == plan.tierFor(i) && m.barrier == plan.barrierFor(i)
                    && m.bounces == plan.bouncesFor(i);
            });
        });
}

// Plans are compared by their picks, which do not depend on which shot packs have loaded.
inline bool sameSetup(const Plan& a, const Plan& b)
{
    const auto picked = a.picked();
    return picked == b.picked() && std::ranges::all_of(picked, [&](int i) {
        return a.tierFor(i) == b.tierFor(i) && a.barrierFor(i) == b.barrierFor(i) && a.bouncesFor(i) == b.bouncesFor(i);
    });
}

inline bool sameAttempts(const Plan& a, const Plan& b)
{
    return std::ranges::all_of(a.picked(), [&](int i) { return a.choice(i).attempts == b.choice(i).attempts; });
}

// The finished runs of one benchmark, oldest first: how often it was played, and how it has gone.
inline std::vector<std::size_t> runsOf(const History& history, const Plan& plan)
{
    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < history.runs.size(); ++i)
        if (sameSetup(history.runs[i], plan)) result.push_back(i);
    return result;
}

inline std::string defaultName(const History& history)
{
    for (int number = 1;; ++number) {
        const auto name = "Benchmark " + std::to_string(number);
        if (std::ranges::none_of(history.saved, [&](const Saved& s) { return s.name == name; })) return name;
    }
}

inline void eraseSaved(History& history, int index)
{
    if (index < 0 || index >= static_cast<int>(history.saved.size())) return;
    history.saved.erase(history.saved.begin() + index);
    if (history.last == index) history.last = -1;
    else if (history.last > index) --history.last;
}

// Adds a benchmark, making room by dropping the oldest one the player did not favorite.
inline int addSaved(History& history, Saved saved)
{
    if (history.saved.size() >= maximumSaved) {
        const auto old = std::ranges::find(history.saved, false, &Saved::favorite);
        eraseSaved(history, old == history.saved.end() ? 0 : static_cast<int>(old - history.saved.begin()));
    }
    history.saved.push_back(std::move(saved));
    return static_cast<int>(history.saved.size()) - 1;
}

// Called as a benchmark is played, so it is waiting on the home screen afterwards. An unchanged one is
// only marked as the last played; new attempt counts replace the old ones; anything else is added.
inline int remember(History& history, const Plan& plan)
{
    if (plan.picked().empty()) return -1;
    const int count = static_cast<int>(history.saved.size());
    int found = -1;
    for (const bool exact : {true, false}) {
        const auto matches = [&](int i) {
            return i >= 0 && i < count && sameSetup(history.saved[i].plan, plan)
                && (!exact || sameAttempts(history.saved[i].plan, plan));
        };
        if (matches(history.last)) found = history.last;
        for (int i = count; found < 0 && i-- > 0;)
            if (matches(i)) found = i;
        if (found >= 0) break;
    }
    if (found >= 0) history.saved[found].plan = plan;
    else found = addSaved(history, {defaultName(history), plan});
    return history.last = found;
}

// The player's own pace once they have finished enough attempts, else the typical one.
inline float secondsPerAttempt(const History& history, int entry)
{
    const auto& m = entries().at(entry);
    float seconds = 0.f;
    int attempts = 0;
    for (auto run = history.runs.rbegin(); run != history.runs.rend() && attempts < 30; ++run)
        for (const auto& result : run->mechanics)
            if (result.id == m.id && result.seconds > 0.f) seconds += result.seconds, attempts += result.attempts;
    return attempts >= minimumAttempts ? std::clamp(seconds / attempts, 3.f, 40.f) : m.seconds;
}

inline float estimate(const History& history, int entry, int attempts)
{
    return secondsPerAttempt(history, entry) * static_cast<float>(attempts);
}

inline float estimate(const History& history, const Plan& plan)
{
    float sum = 0.f;
    for (int i : plan.order()) sum += estimate(history, i, plan.choice(i).attempts);
    return sum;
}

inline std::string estimateText(float seconds)
{
    if (seconds < 52.5f) return "~" + std::to_string(std::max(1L, std::lround(seconds / 15.f)) * 15) + " sec";
    if (seconds < 285.f) {
        const long halves = std::max(2L, std::lround(seconds / 30.f));
        return "~" + std::to_string(halves / 2) + (halves % 2 ? ".5 min" : " min");
    }
    return "~" + std::to_string(std::lround(seconds / 60.f)) + " min";
}

// The number alone, for the heading that carries its own unit.
inline std::string estimateFigure(float seconds)
{
    const auto text = estimateText(seconds);
    return text.substr(1, text.find(' ') - 1);
}

// --- Comparing runs -------------------------------------------------------------------------

enum class Period { previous, fortnight, quarter };
inline constexpr std::array periodNames{"Previous run", "Past 2 weeks", "Past 3 months"};
inline constexpr std::array periodPhrases{"your previous run", "your past 2 weeks", "your past 3 months"};
inline constexpr long long daySeconds = 86400;

struct Baseline {
    int runs = 0, goals = 0, attempts = 0;
    double score = 0.; // Mean of the runs' scores, or the pooled make rate of one mechanic.
};

// A period only appears when it says something the shorter one does not: two weeks needs two runs,
// and three months needs three runs with one older than two weeks.
template<class Pick>
std::optional<Baseline> baseline(std::span<const Run> earlier, long long now, Period period, Pick pick)
{
    Baseline sum;
    double scores = 0;
    bool reachesBack = false;
    const long long window = period == Period::quarter ? 90 * daySeconds : 14 * daySeconds;
    for (auto run = earlier.rbegin(); run != earlier.rend(); ++run) {
        if (period != Period::previous && run->time < now - window) continue;
        const std::optional<Baseline> one = run->complete ? pick(*run) : std::nullopt;
        if (!one) continue;
        ++sum.runs;
        sum.goals += one->goals;
        sum.attempts += one->attempts;
        scores += one->score;
        reachesBack |= run->time < now - 14 * daySeconds;
        if (period == Period::previous) break;
    }
    const int needed = period == Period::previous ? 1 : period == Period::fortnight ? 2 : 3;
    if (sum.runs < needed || (period == Period::quarter && !reachesBack)) return std::nullopt;
    sum.score = scores / sum.runs;
    return sum;
}

inline std::optional<Baseline> runBaseline(std::span<const Run> earlier, const Run& run, Period period)
{
    if (!run.complete) return std::nullopt;
    return baseline(earlier, run.time, period, [&](const Run& old) -> std::optional<Baseline> {
        if (!comparable(run, old)) return std::nullopt;
        return Baseline{1, old.goals(), old.attempts(), old.score()};
    });
}

inline std::optional<Baseline> mechanicBaseline(std::span<const Run> earlier, const Run& run,
                                                const MechanicResult& mechanic, Period period)
{
    if (!run.complete) return std::nullopt;
    auto result = baseline(earlier, run.time, period, [&](const Run& old) -> std::optional<Baseline> {
        for (const auto& m : old.mechanics)
            if (m.sameTest(mechanic) && m.attempts) return Baseline{1, m.goals, m.attempts, m.percent()};
        return std::nullopt;
    });
    if (result) result->score = 100. * result->goals / result->attempts;
    return result;
}

// Records come from finished runs only, and only from the same test.
inline int streakRecord(std::span<const Run> earlier, const MechanicResult& mechanic)
{
    int best = 0;
    for (const auto& run : earlier)
        if (run.complete)
            for (const auto& m : run.mechanics) if (m.sameTest(mechanic)) best = std::max(best, m.bestStreak);
    return best;
}

inline std::optional<double> scoreRecord(std::span<const Run> earlier, const Run& run)
{
    std::optional<double> best;
    for (const auto& old : earlier)
        if (comparable(run, old)) best = std::max(best.value_or(0.), old.score());
    return best;
}

// --- Plain-language review ------------------------------------------------------------------

// One lucky shot moves six attempts by 17 points, so smaller changes are called steady.
inline constexpr double meaningfulChange = 20.;
inline constexpr double strongRate = 70.;

// One thing to practice: the mechanic, what went wrong, and what counts.
struct WorkItem { std::string title, detail; };

struct Review {
    std::vector<WorkItem> work;
    std::string progress;
};

inline std::string rateText(double percent) { return std::to_string(std::lround(percent)) + "%"; }

inline std::string joinNames(const std::vector<std::string>& names)
{
    std::string text;
    for (std::size_t i = 0; i < names.size(); ++i)
        text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return text;
}

// The requirement that failed most often, then the criteria.
inline std::string missText(const MechanicResult& result, const Entry& entry)
{
    const auto most = std::ranges::max_element(result.misses);
    const std::string counts = "Criteria: " + entry.counts;
    if (*most == 0) return counts;
    const int missed = result.attempts - result.goals;
    const std::string when = missed == 1 ? " on your one miss. " : *most == missed ? " every time you missed. "
        : " on " + std::to_string(*most) + " of your " + std::to_string(missed) + " misses. ";
    return std::string(failText(static_cast<Fail>(most - result.misses.begin()))) + when + counts;
}

// The weakest mechanics first, at most three. With nothing weak, what to try next.
inline std::vector<WorkItem> workItems(const Run& run)
{
    std::vector<const MechanicResult*> judged;
    for (const auto& m : run.mechanics) if (m.attempts >= minimumAttempts && findEntry(m.id) >= 0) judged.push_back(&m);
    if (judged.empty()) return {{"Not enough attempts yet", "I need at least " + std::to_string(minimumAttempts)
        + " attempts at a setup before I can tell you anything useful. Fewer than that could just be luck."}};
    std::ranges::stable_sort(judged, {}, [](const auto* m) { return m->percent(); });
    std::vector<WorkItem> items;
    for (const auto* m : judged)
        if (m->percent() < strongRate && items.size() < 3)
            items.push_back({m->name() + ": " + std::to_string(m->goals) + " of " + std::to_string(m->attempts),
                             missText(*m, entries()[findEntry(m->id)])});
    if (!items.empty()) return items;
    const bool harder = std::ranges::any_of(judged, [](const auto* m) {
        return entries()[findEntry(m->id)].tiers && m->tier < 2;
    });
    const bool openGoal = std::ranges::any_of(judged, [](const auto* m) {
        return hasBarrier(entries()[findEntry(m->id)].category) && !m->barrier.on();
    });
    const std::string next = harder ? "Try the next difficulty. Expect your score to drop at first."
        : openGoal ? "An empty net isn't testing you anymore. Turn on a Goal Barrier so you have to pick a corner."
        : "Run it again tomorrow before you've warmed up. That tells you how much of it you'd have in your first match.";
    return {{"Nothing weak this time", "You made at least " + rateText(strongRate) + " of every setup. " + next}};
}

inline std::string progressText(std::span<const Run> earlier, const Run& run)
{
    if (!run.complete)
        return "You ended this run early, so it isn't compared with your other runs and can't set a record.";
    // The longest period with enough data says the most about progress.
    for (const auto period : {Period::quarter, Period::fortnight, Period::previous}) {
        std::vector<std::string> up, down, steady;
        for (const auto& m : run.mechanics) {
            const auto before = mechanicBaseline(earlier, run, m, period);
            if (!before || before->attempts < minimumAttempts) continue;
            const double change = m.percent() - before->score;
            const auto detail = m.name() + " (" + rateText(before->score) + " to " + rateText(m.percent()) + ")";
            (change >= meaningfulChange ? up : change <= -meaningfulChange ? down : steady)
                .push_back(std::abs(change) >= meaningfulChange ? detail : m.name());
        }
        if (up.empty() && down.empty() && steady.empty()) continue;
        std::string text = "Compared with " + std::string(periodPhrases[static_cast<int>(period)]) + ": ";
        if (up.empty() && down.empty()) return text + "about the same. Nothing moved by 20 points or more.";
        if (!up.empty()) text += "better at " + joinNames(up) + ".";
        if (!down.empty()) text += std::string(up.empty() ? "worse at " : " Worse at ") + joinNames(down) + ".";
        if (!steady.empty()) text += " " + joinNames(steady) + " held steady.";
        return text;
    }
    const bool otherBarrier = std::ranges::any_of(earlier, [&](const Run& old) {
        return old.complete && std::ranges::any_of(old.mechanics, [&](const auto& m) {
            return std::ranges::any_of(run.mechanics, [&](const auto& now) { return now.id == m.id && !now.sameTest(m); });
        });
    });
    if (otherBarrier)
        return "First run with these settings. Runs with other settings aren't compared. Play it again to see your progress.";
    return "This is your first result to compare against. Play the same benchmark again to see your progress.";
}

inline Review review(std::span<const Run> earlier, const Run& run) { return {workItems(run), progressText(earlier, run)}; }

// --- Saved file -----------------------------------------------------------------------------
// Ascend-benchmark-runs.txt. The timed tests in Ascend-benchmarks.txt are read but never rewritten.

inline void writeCustom(std::ostream& out, const Custom& c)
{
    out << c.number << ' ' << std::quoted(c.name) << ' ' << std::quoted(c.description) << ' '
        << c.category << ' ' << std::quoted(c.setup) << ' ' << c.goal << ' ' << c.backboard << ' ' << c.resets << ' '
        << c.airTouches << ' ' << static_cast<int>(c.flip) << ' ' << c.flipRequired << '\n';
}

inline bool readCustom(std::istream& in, Custom& c)
{
    int flip = 0;
    if (!(in >> c.number >> std::quoted(c.name) >> std::quoted(c.description) >> c.category
          >> std::quoted(c.setup) >> c.goal >> c.backboard >> c.resets >> c.airTouches >> flip >> c.flipRequired))
        return false;
    c.flip = static_cast<Flip>(flip);
    return c.number > 0 && !c.name.empty() && c.name.size() <= 64 && c.description.size() <= 256 && c.setup.size() <= 32
        && c.category >= 0 && c.category < categoryCount && flip >= 0 && flip < static_cast<int>(flipNames.size());
}

inline void writePlan(std::ostream& out, const Plan& plan)
{
    const std::size_t count = std::min(plan.choices.size(), entries().size());
    out << "plan " << count;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& c = plan.choices[i];
        const int mask = (c.barrier ? 1 : 0) | (c.bounces ? 2 : 0);
        out << ' ' << entries()[i].id << ' ' << c.selected << ' ' << c.attempts << ' ' << c.tier << ' ' << mask << ' '
            << (c.barrier ? static_cast<int>(c.barrier->difficulty) : 0) << ' '
            << (c.barrier ? static_cast<int>(c.barrier->movement) : 0) << ' ' << (c.bounces ? *c.bounces : true);
    }
    out << "\nsections";
    for (int c = 0; c < categoryCount; ++c)
        out << ' ' << static_cast<int>(plan.barriers[c].difficulty) << ' '
            << static_cast<int>(plan.barriers[c].movement) << ' ' << plan.bounces[c];
    out << '\n';
}

inline bool readBarrier(std::istream& in, Barrier& barrier)
{
    int difficulty = 0, movement = 0;
    if (!(in >> difficulty >> movement) || difficulty < 0 || difficulty > 3 || movement < 0 || movement > 3) return false;
    barrier = {static_cast<Difficulty>(difficulty), static_cast<MovingBarrierMode>(movement)};
    keepGoalSetting(barrier.difficulty, barrier.movement);
    return true;
}

// The custom mechanics must already be in the catalog, or their choices are skipped.
inline bool readPlan(std::istream& in, Plan& plan, int version)
{
    std::string word;
    int rows = 0;
    plan = Plan{};
    if (!(in >> word >> rows) || word != "plan" || rows < 0 || rows > 256) return false;
    for (int i = 0; i < rows; ++i) {
        Choice c;
        if (!(in >> word >> c.selected >> c.attempts >> c.tier) || c.tier < 0 || c.tier > 2) return false;
        if (version >= 7) {
            int mask = 0;
            bool bounces = true;
            Barrier barrier;
            if (!(in >> mask) || mask < 0 || mask > 3 || !readBarrier(in, barrier) || !(in >> bounces)) return false;
            if (mask & 1) c.barrier = barrier;
            if (mask & 2) c.bounces = bounces;
        }
        const int index = findEntry(word);
        if (index < 0) continue;
        if ((word == "corner-psycho" || word == "corner-redirect") && !c.selected) continue; // Merged mechanics: an unticked retired row can't undo it.
        c.attempts = stepAttempts(c.attempts, 0);
        plan.choice(index) = c;
    }
    if (!(in >> word) || word != "sections") return false;
    for (int c = 0; c < categoryCount; ++c)
        if (!readBarrier(in, plan.barriers[c]) || !(in >> plan.bounces[c])) return false;
    // Drop overrides that match their category, now that the category settings are known.
    for (int i = 0; i < static_cast<int>(plan.choices.size()) && i < static_cast<int>(entries().size()); ++i) {
        const auto barrier = plan.choices[i].barrier;
        const auto bounces = plan.choices[i].bounces;
        if (barrier) plan.setBarrier(i, *barrier);
        if (bounces) plan.setBounces(i, *bounces);
    }
    return true;
}

inline void writeHistory(std::ostream& out, const History& history)
{
    out << "ASCEND_BENCHMARK 7\ncustom " << history.custom.size() << '\n';
    for (const auto& c : history.custom) writeCustom(out, c);
    out << "binds " << history.binds.countKey << ' ' << history.binds.dontKey << ' ' << history.binds.countButton << ' '
        << history.binds.dontButton << '\n';
    writePlan(out, history.plan);
    out << "saved " << history.saved.size() << ' ' << history.last << '\n';
    for (const auto& saved : history.saved) {
        out << std::quoted(saved.name) << ' ' << saved.favorite << '\n';
        writePlan(out, saved.plan);
    }
    out << "runs " << history.runs.size() << '\n';
    for (const auto& run : history.runs) {
        out << run.time << ' ' << run.complete << ' ' << run.mechanics.size() << '\n';
        for (const auto& m : run.mechanics) {
            out << m.id << ' ' << m.tier << ' ' << static_cast<int>(m.barrier.difficulty) << ' '
                << static_cast<int>(m.barrier.movement) << ' ' << m.bounces << ' ' << m.goals << ' ' << m.attempts << ' '
                << m.planned << ' ' << m.bestStreak << ' ' << std::lround(m.seconds) << ' ' << m.counted << ' ' << m.uncounted;
            out << ' ' << std::ranges::count_if(m.misses, [](int n) { return n > 0; });
            for (int kind = 0; kind < failKinds; ++kind) if (m.misses[kind]) out << ' ' << kind << ' ' << m.misses[kind];
            out << '\n';
        }
    }
}

// All or nothing: a damaged file leaves `history` alone, and the caller must then not save over it.
// Fills the catalog with the player's own mechanics as a side effect.
inline bool readHistory(std::istream& in, History& history)
{
    std::string word;
    int version = 0, rows = 0;
    if (!(in >> word >> version) || word != "ASCEND_BENCHMARK" || version < 2 || version > 7) return false;
    History loaded;
    if (version >= 5) {
        std::size_t customs = 0;
        if (!(in >> word >> customs) || word != "custom" || customs > 64) return false;
        loaded.custom.resize(customs);
        for (auto& c : loaded.custom) if (!readCustom(in, c)) return false;
        setCustomEntries(loaded.custom);
        loaded.plan = Plan{};
        auto& binds = loaded.binds;
        const auto keyOk = [](int k) { return k >= 0 && k < 256; };
        const auto buttonOk = [](int b) { return b >= 0 && b < 17; };
        if (!(in >> word >> binds.countKey >> binds.dontKey >> binds.countButton >> binds.dontButton) || word != "binds"
            || !keyOk(binds.countKey) || !keyOk(binds.dontKey) || !buttonOk(binds.countButton) || !buttonOk(binds.dontButton))
            return false;
        if (!readPlan(in, loaded.plan, version)) return false;
        if (version >= 6) {
            std::size_t count = 0;
            if (!(in >> word >> count >> loaded.last) || word != "saved" || count > maximumSaved) return false;
            if (loaded.last < -1 || loaded.last >= static_cast<int>(count)) loaded.last = -1;
            loaded.saved.resize(count);
            for (auto& saved : loaded.saved)
                if (!(in >> std::quoted(saved.name) >> saved.favorite) || saved.name.size() > 64
                    || !readPlan(in, saved.plan, version)) return false;
        }
    } else {
        // Before mechanics replaced difficulties. Old picks are dropped; old runs stay in History.
        setCustomEntries({});
        loaded.plan = Plan{};
        int tier = 0;
        if (version > 2 && (!(in >> word >> tier) || word != "tier")) return false;
        if (!(in >> word >> rows) || word != "plan" || rows < 0 || rows > 64) return false;
        for (int i = 0; i < rows; ++i) {
            bool selected = false;
            int attempts = 0;
            if (!(in >> word >> selected >> attempts)) return false;
        }
        std::array<Barrier, 2> old{};
        for (auto& b : old) if (!readBarrier(in, b)) return false;
        loaded.plan.barriers[shooting] = old[0];
    }
    std::size_t runs = 0;
    if (!(in >> word >> runs) || word != "runs" || runs > maximumRuns) return false;
    loaded.runs.resize(runs);
    for (auto& run : loaded.runs) {
        std::size_t count = 0;
        if (!(in >> run.time >> run.complete >> count) || count > 256) return false;
        run.mechanics.resize(count);
        for (auto& m : run.mechanics) {
            if (!(in >> m.id) || m.id.size() > 64) return false;
            if (version >= 5 && (!(in >> m.tier) || m.tier < 0 || m.tier > 2)) return false;
            if (!readBarrier(in, m.barrier)) return false;
            if (version < 5) m.bounces = false;
            else if (!(in >> m.bounces)) return false;
            if (!(in >> m.goals >> m.attempts >> m.planned >> m.bestStreak >> m.seconds)
                || m.goals < 0 || m.attempts < m.goals || m.planned < m.attempts || m.planned > 1000
                || m.bestStreak < 0 || m.bestStreak > m.goals || !std::isfinite(m.seconds) || m.seconds < 0.f) return false;
            if (version >= 5) {
                int kinds = 0;
                if (!(in >> m.counted >> m.uncounted >> kinds) || m.counted < 0 || m.uncounted < 0 || kinds < 0 || kinds > failKinds)
                    return false;
                for (int k = 0; k < kinds; ++k) {
                    int kind = 0, times = 0;
                    if (!(in >> kind >> times) || kind < 0 || kind >= failKinds || times < 0 || times > m.attempts) return false;
                    m.misses[kind] = times;
                }
            } else {
                for (int k = 0, old = version > 3 ? 7 : version > 2 ? 6 : 0; k < old; ++k)
                    if (int times = 0; !(in >> times) || times < 0 || times > m.attempts) return false;
            }
        }
    }
    // Before benchmarks could be saved: every setup the player finished becomes one, latest last.
    if (version < 6)
        for (const auto& run : loaded.runs)
            if (run.complete && std::ranges::all_of(run.mechanics, [](const auto& m) { return findEntry(m.id) >= 0; }))
                remember(loaded, planOf(run, loaded.plan));
    history = std::move(loaded);
    return true;
}

// Where a run goes when a mechanic ends: the next one not finished, wrapping round to any the player skipped.
inline std::optional<std::size_t> nextUnfinished(const std::vector<bool>& finished, std::size_t from)
{
    const std::size_t count = finished.size();
    for (std::size_t step = 1; step <= count; ++step) {
        const std::size_t i = (from + step) % count;
        if (!finished[i]) return i;
    }
    return std::nullopt;
}

// What a mechanic plays with, for the pause menu.
inline std::string optionsText(const Plan& plan, int entry)
{
    const auto& e = entries().at(entry);
    std::vector<std::string> parts;
    if (e.tiers) parts.push_back(tierNames[plan.tierFor(entry)]);
    if (hasBarrier(e.category)) {
        const auto barrier = plan.barrierFor(entry);
        std::string label = barrier.label();
        if (!label.empty()) label[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(label[0])));
        parts.push_back((barrier.target() ? "target " : "barrier ") + label);
    }
    if (hasBounces(e.category)) parts.push_back(plan.bouncesFor(entry) ? "bounces on" : "bounces off");
    parts.push_back(std::to_string(plan.choice(entry).attempts) + " attempts");
    std::string text;
    for (const auto& part : parts) text += (text.empty() ? "" : ", ") + part;
    text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

} // namespace training::benchmark
