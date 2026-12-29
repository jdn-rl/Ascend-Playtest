#pragma once

// The lesson: what Sensei says, when he demonstrates, when the player drives, and what
// counts. Pure state, driven by frame time, the player's buttons and physics samples.
// MechanicsLabRuntime.inl turns its events into cars and MechanicsLabHud.inl draws it.

#include "MechanicsLabGuide.h"
#include "MechanicsLabText.h"
#include "MechanicsLabTrack.h"

#include <functional>

namespace ascend::lab {

enum class Mode : std::uint8_t { lesson, practice, horse };
enum class Scene : std::uint8_t {
    idle,
    bind,      // The mechanic needs an air roll button the player doesn't have yet.
    side,      // The player picks the way they want to roll.
    talk,      // Sensei explains, one line per press. Both cars wait.
    demo,      // Sensei drives, and nothing covers the picture. The player can drive along to watch him.
    ready,     // The player's car waits for their first input, or for Start before a race.
    countdown, // Races only: three, two, one.
    moving,    // The player's rep.
    result,    // A short look at how it ended.
    offer,     // Held: continue or keep practicing.
};

constexpr bool briefing(Scene scene)
{
    return scene == Scene::talk || scene == Scene::bind || scene == Scene::side;
}

// Sensei is the camera subject during briefings and demonstrations without a live ball.
constexpr bool watchesSensei(Scene scene, Drill drill)
{
    if (drill == Drill::race) return false;
    return briefing(scene) || (scene == Scene::demo && !usesBall(drill));
}

enum class Tone : std::uint8_t { plain, good, fix };

struct Line {
    std::string words;      // May contain control tokens, see MechanicsLabText.h.
    const char* spoken = nullptr; // What his voice says instead, when the words carry a measured number.
    Tone tone = Tone::plain;
};

// What the arena has to do next. Taken once by the runtime.
struct Events {
    bool reset = false;     // Put both cars and the ball at the start of the current drill.
    bool count = false;     // The countdown reached its next number.
    bool go = false;        // The countdown ended.
    bool launch = false;    // Air drills: let the car go with its launch speed.
    bool save = false;      // Progress changed.
    bool finished = false;  // Leave the arena and return to the Lab page.
    std::optional<bool> rep, game; // A rep that counts, and a whole game of H-O-R-S-E: clean, and won.
};

// Raw button states. Only a fresh press counts, so a held jump or boost never answers for the player.
struct Buttons {
    bool confirm = false, again = false;
    bool back = false, skip = false; // Not driving controls, so they also work while the player drives.
};

// H-O-R-S-E: Sensei plays a shot, the player has to repeat it the same way. A miss costs a letter.
struct HorseShot { Drill drill; bool mirrored; };
inline constexpr std::array horseShots{
    HorseShot{Drill::flick45, false}, HorseShot{Drill::airDribble, false}, HorseShot{Drill::flipReset, false}, HorseShot{Drill::doubleReset, false},
    HorseShot{Drill::flick45, true}, HorseShot{Drill::airDribble, true}, HorseShot{Drill::flipReset, true}, HorseShot{Drill::doubleReset, true},
};
inline constexpr std::string_view horseWord = "HORSE";
// The shots of one game at each level, easiest first. A win moves the player up a level and a loss moves them down.
// Only lessons the player has tuned are in here, so add a new flick or ceiling shot once its lesson is.
inline constexpr std::size_t horseGameShots = 8;
inline constexpr std::array<std::array<std::uint8_t, horseGameShots>, horseLevels> horseGame{{
    {0, 4, 1, 5, 0, 4, 2, 6}, // Flicks and air dribbles, then a flip reset from each wall.
    {0, 1, 2, 3, 4, 5, 6, 7}, // Each shot both ways.
    {1, 5, 2, 6, 3, 7, 3, 7}, // Everything off a wall, ending on rapid resets.
}};

// The flicks taught with a speed to reach, and that speed in km/h.
constexpr bool flicks(Mechanic m) { return m == Mechanic::flick45 || m == Mechanic::musty || m == Mechanic::frontFlick; }
constexpr int flickGoal(Drill drill)
{
    return drill == Drill::flick45 ? 85 : drill == Drill::musty ? 80 : drill == Drill::frontFlick ? 65 : 0;
}
// Mechanics with a step that holds an air roll button.
constexpr bool needsRoll(Mechanic m)
{
    using enum Mechanic;
    return m == halfFlip || m == speedFlip || m == airRoll || m == chainDash || m == stall || m == flick45 || m == breezi;
}
// The buttons a mechanic is played with, one bit each. A missing one is set up before the lesson starts.
enum Bind : unsigned { bindRoll = 1, bindJump = 2, bindBoost = 4, bindSlide = 8, bindCam = 16, bindAll = 31 };
constexpr unsigned bindsFor(Mechanic m)
{
    using enum Mechanic;
    unsigned binds = bindJump | bindBoost;
    if (needsRoll(m) || m == airDribble || m == ceilingShot || m == flipReset || m == popReset || m == doubleTap || m == doubleReset) binds |= bindRoll;
    if (m == dribble || m == flick45 || m == musty || m == breezi || m == frontFlick) binds |= bindSlide;
    if (nodeOf(m).branch != Branch::movement) binds |= bindCam;
    return binds;
}
constexpr unsigned firstBind(unsigned binds)
{
    for (unsigned bit = 1; bit < bindAll; bit <<= 1) if (binds & bit) return bit;
    return 0;
}
// The ones that go the same way every time, so the side is chosen first.
constexpr bool hasSide(Mechanic m)
{
    using enum Mechanic;
    return m == speedFlip || m == airRoll || m == stall || m == breezi;
}

class Tutor {
public:
    static constexpr float slowReplay = .35f, demoTail = .55f, resultSeconds = .9f, longestLook = 4.5f, settle = .6f;
    static constexpr float missedShotSeconds = 1.5f; // Long enough to see where the ball went. What went wrong stays up after it.
    static constexpr float missedHorseSeconds = 4.f; // Time to ask Sensei to show it.
    static constexpr float offerSeconds = 4.f;       // Then the next step opens by itself.
    static constexpr float waitingSpeed = .3f; // How much slower the game runs until the stick is right.
    static constexpr int countFrom = 3;
    static constexpr float ballTail = 1.1f; // Long enough after his run to watch the ball go into the net.
    // The full pop reset shows each of these, then the whole thing: the setup, getting the reset and the pop.
    static constexpr std::array popParts{Drill::popWall, Drill::popWheels, Drill::popFlip};
    static constexpr int missesBeforeDemo = 3;

    // The lines the player added after one of his explanation lines. Set once; a new lesson keeps it.
    std::function<std::vector<std::string>(const std::string&)> addedAfter;

    void begin(Mode mode, Mechanic mechanic, std::optional<Drill> first, const Progress& progress, bool mirrored = false, bool rollBound = true,
               unsigned bound = bindAll)
    {
        stop();
        bound_ = rollBound ? bound : bound & ~static_cast<unsigned>(bindRoll);
        mode_ = mode;
        mechanic_ = mechanic;
        mirrored_ = mirrored;
        if (mode == Mode::horse) { level_ = progress.horseLevel; callShot(progress); return; }
        const auto drills = drillsFor(mechanic);
        // A lesson picks up where the player left it, or starts over once it is finished.
        const unsigned done = progress.of(mechanic).steps;
        const auto start = first.value_or(mode == Mode::practice ? fullDrill(mechanic)
            : drills[done < drills.size() ? done : 0]);
        wins_ = progress.of(mechanic).wins;
        openDrill(start, progress);
        openSetup(progress);
    }

    void stop()
    {
        auto added = std::move(addedAfter);
        *this = {};
        addedAfter = std::move(added);
    }

    // Straight to the demonstration, after a longer look at the start. Only for filming the menu clips.
    void film()
    {
        if (walking_) { walking_ = false; drill_ = Drill::popReset; }
        startDemo(false);
        settle_ = 1.2f;
    }

    // ---- Read by the HUD and the runtime ----
    Scene scene() const { return scene_; }
    Mode mode() const { return mode_; }
    Mechanic mechanic() const { return mechanic_; }
    Drill drill() const { return drill_; }
    // The match replays start somewhere else than the player does, so he shows his own run, which starts the same way.
    static constexpr bool matchReplays = false;
    bool replayDemo() const { return matchReplays && mode_ == Mode::lesson && demo::matchReplay(drill_); }
    const DrillRules& rule() const { return rules(drill_); }
    const Attempt& attempt() const { return attempt_; }
    const Report& report() const { return report_; }  // The last finished rep.
    const Line& line() const { return line_; }
    float lineAge() const { return lineAge_; }
    unsigned lineCount() const { return lineCount_; } // Goes up with every new line, not with a repeated one.
    float sceneTime() const { return time_; }
    unsigned clean() const { return clean_; }         // Towards the offer. In a row for the full mechanic.
    unsigned towards() const { return std::min(towards_, wanted()); }
    unsigned wanted() const { return rule().reps; }
    bool mirrored() const { return mirrored_; }       // The shot comes off the other wall.
    int side() const { return side_; }                // The air roll side the player chose: -1 left, 1 right.
    unsigned letters() const { return letters_; }     // H-O-R-S-E letters the player has.
    std::size_t shot() const { return shot_; }        // Which shot Sensei has called, from 0.
    unsigned matched() const { return matched_; }
    const HorseShot& horseShot() const { return horseShots[horseGame[level_][shot_]]; }
    // A missed H-O-R-S-E shot can be watched before the next one is called.
    bool canReview() const { return mode_ == Mode::horse && scene_ == Scene::result && missedShot() && time_ >= resultSeconds && !outside_; }
    bool horseOver() const { return mode_ == Mode::horse && asking(); }
    unsigned tries() const { return tries_; }
    int misses() const { return misses_; }
    bool asking() const { return scene_ == Scene::offer; }
    bool lastDrill() const { return last_; }
    bool running() const { return scene_ != Scene::idle; }
    bool playerHeld() const { return scene_ != Scene::moving && scene_ != Scene::result && scene_ != Scene::demo; }
    // The landing step goes between the ground and the wall, one clean rep at a time.
    bool atWall() const { return drill_ == Drill::rollSave && scene_ != Scene::talk && scene_ != Scene::demo && towards_ % 2; }
    // The wall with the car-shaped hole stands from Sensei's first line until the step is over.
    bool wallShown() const { return drill_ == Drill::rollPuzzle && scene_ != Scene::offer && scene_ != Scene::side && scene_ != Scene::bind; }
    Launch launch() const { return launchOf(drill_, atWall()); }
    bool guideShown() const { return usesGuide(drill_); }
    bool canAdvance() const { return scene_ == Scene::talk; }
    // Seconds left before a finished step moves on. Nothing when the choice waits for the player.
    std::optional<float> movesOnIn() const
    {
        return scene_ == Scene::offer && mode_ == Mode::lesson && !last_ ? std::optional{std::max(0.f, offerSeconds - time_)} : std::nullopt;
    }
    bool walkingThrough() const { return walking_; }
    bool sideOrBind() const { return scene_ == Scene::side || scene_ == Scene::bind; }
    bool canStart() const { return scene_ == Scene::ready && countsDown(drill_); }
    // Hard air roll steps wait for the right push before they go on.
    bool waits() const { return (drill_ == Drill::rollLift || drill_ == Drill::rollPoint || drill_ == Drill::rollCircle) && speed_ < 1.f; }
    bool canSkipDemo() const { return scene_ == Scene::demo; }
    // Waiting for the player, the same button shows the move again. Once he is showing it, it goes back a step.
    bool canGoBack() const { return mode_ == Mode::lesson && !walking_ && settledScene() && !canRewatch() && stage() > 0; }
    bool canRewatch() const
    {
        return scene_ == Scene::ready && rule().kind != Kind::scenario;
    }
    // Only a step the player has finished before can be passed over.
    bool canGoForward() const
    {
        return mode_ == Mode::lesson && !walking_ && settledScene() && scene_ != Scene::demo && scene_ != Scene::offer && scene_ != Scene::side && scene_ != Scene::bind
            && stage() < done_ && stage() + 1 < stages();
    }
    // 3, 2, 1, then 0 while "Go!" is on screen.
    std::optional<int> count() const
    {
        if (scene_ == Scene::countdown) return std::max(1, countFrom - static_cast<int>(time_));
        if (scene_ == Scene::moving && countsDown(drill_) && time_ < .8f) return 0;
        return {};
    }
    float countAge() const { return scene_ == Scene::countdown ? time_ - std::floor(time_) : time_; }
    // Hard steps start in slow motion. Explanations and demonstrations run at normal speed.
    float gameSpeed() const
    {
        return scene_ == Scene::moving && waits() ? speed_ * ease_ : scene_ == Scene::ready || scene_ == Scene::moving || scene_ == Scene::result ? speed_ : 1.f;
    }
    bool slow() const { return slow_; }
    std::size_t stage() const
    {
        const auto drills = drillsFor(mechanic_);
        return static_cast<std::size_t>(std::ranges::find(drills, drill_) - drills.begin());
    }
    std::size_t stages() const { return drillsFor(mechanic_).size(); }

    // Where Sensei's recording is. Empty while he waits at his start.
    std::optional<float> senseiTime() const
    {
        if (scene_ == Scene::demo)
            return time_ < settle_ ? std::nullopt : std::optional{(time_ - settle_) * (slow_ ? slowReplay : 1.f)};
        if ((scene_ == Scene::moving || scene_ == Scene::result) && rule().kind == Kind::scenario && drill_ != Drill::rollBall && drill_ != Drill::ballRace
            && drill_ != Drill::beatClock && !versus(drill_) && !dashRace(drill_)) {
            const float since = scene_ == Scene::moving ? attempt_.elapsed : attempt_.elapsed + time_;
            return since > senseiDelay() ? std::optional{(since - senseiDelay()) * senseiPace()} : std::nullopt;
        }
        return {};
    }

    // Sensei paces himself on the first couple of races so a clean half-flip can beat him before he goes all out.
    float senseiPace() const
    {
        if (drill_ != Drill::race || scene_ == Scene::demo) return 1.f;
        return wins_ == 0 ? .82f : wins_ == 1 ? .90f : 1.f;
    }

    // Sensei gives a head start that shrinks with every win.
    float senseiDelay() const
    {
        const auto pace = [&](float first, float step, float least) {
            return std::max(least, first - step * static_cast<float>(wins_));
        };
        switch (drill_) {
        case Drill::race: return pace(.35f, .1f, 0.f);
        case Drill::waveRace: case Drill::zapRace: case Drill::chainRace: return pace(.25f, .08f, 0.f);
        case Drill::kickoff: return pace(.42f, .07f, .03f);
        // His run is a perfect fast aerial. This asks for 85% of it, then 88%, 91% and so on up to a full 100%.
        case Drill::highBall: return pace(.30f, .05f, .0f);
        default: return 0.f;
        }
    }

    // He drives himself: in a race without boost, and when he defends.
    bool senseiLive() const
    {
        return (versus(drill_) || dashRace(drill_) || drill_ == Drill::ballRace) && ((scene_ == Scene::moving && attempt_.elapsed > senseiDelay()) || scene_ == Scene::result);
    }
    // Every win against the player's mechanic makes him a better defender, up to the practice bot's best rank.
    int senseiRank() const { return std::min(7, 1 + static_cast<int>(wins_)); }

    // Which air roll buttons the player has. Read every couple of seconds, so a new bind is noticed.
    void hasRoll(bool bound) { bound_ = bound ? bound_ | bindRoll : bound_ & ~static_cast<unsigned>(bindRoll); }
    // Every bind the player has, as Bind bits.
    void hasBinds(unsigned bound) { bound_ = bound; }
    // The binds this mechanic needs that the player does not have.
    unsigned missing() const { return bindsFor(mechanic_) & ~bound_; }
    // How far the stick is from where it should be, 0 to 2.
    void hearStick(float off) { off_ = off; }
    // Whether Sensei's voice is still on a line. The last look at a rep waits for him.
    void hear(bool speaking) { speaking_ = speaking; }

    Events takeEvents() { return std::exchange(events_, {}); }

    // ---- Buttons and time, once per frame ----
    void update(float dt, Buttons buttons, Progress& progress)
    {
        if (!running()) return;
        time_ += dt;
        lineAge_ += dt;
        const bool awake = time_ > .35f && lineAge_ > .2f;
        const bool pressed = buttons.confirm && !held_.confirm && awake;
        const bool repeated = buttons.again && !held_.again && awake;
        const bool back = buttons.back && !held_.back, skip = buttons.skip && !held_.skip;
        held_ = buttons;
        ease_ += (( off_ > .8f ? waitingSpeed : 1.f) - ease_) * std::min(1.f, dt * 12.f);
        if (scene_ == Scene::bind) {
            if (!missing() || pressed) { openSetup(progress, true); return; }
            // One bind at a time. The next one is named once the first has a button.
            if (const unsigned now = firstBind(missing()); now != asking_) { asking_ = now; say(bindLineFor(now)); }
            return;
        }
        if (scene_ == Scene::side) {
            if (back || skip) {
                progress.rollSide = back ? -1 : 1;
                events_.save = true;
                asked_ = true;
                openDrill(drill_, progress);
            }
            return;
        }
        if (back && canRewatch()) { startDemo(mode_ != Mode::horse && slowDemo(drill_)); return; }
        if (back && canReview()) { reviewing_ = true; startDemo(slowDemo(drill_)); return; }
        if (back && canGoBack()) { openDrill(drillsFor(mechanic_)[stage() - 1], progress); return; }
        if (skip && canGoForward()) { openDrill(drillsFor(mechanic_)[stage() + 1], progress); return; }

        switch (scene_) {
        case Scene::talk:
            if (!pressed) break;
            if (mode_ == Mode::horse) { startDemo(false); break; }
            if (!queued_.empty()) {
                say(queued_.front());
                queued_.erase(queued_.begin());
            } else if (++intro_ < 2 && *text::step(drill_).intro[intro_]) explain(text::step(drill_).intro[intro_]);
            else endTalk();
            break;
        case Scene::ready:
            if (pressed && canStart()) { counted_ = -1; enter(Scene::countdown); }
            break;
        case Scene::countdown: {
            const int number = static_cast<int>(time_);
            if (number != counted_ && number < countFrom) { counted_ = number; events_.count = true; }
            // Time to read what went wrong, then it is about the next one.
            if (number == 1 && line_.tone == Tone::fix) say(text::step(drill_).yourTurn);
            break;
        }
        case Scene::demo: {
            const float at = senseiTime().value_or(0.f);
            const float tail = rule().ball ? ballTail : demoTail;
            // A dribble is done when he is in the middle of the circle. After that nothing holds the ball up.
            const bool over = endsInCircle(drill_) && !replayDemo() ? at > demo::circleTime(drill_)
                : at > (slow_ ? demo::slowDuration(drill_, replayDemo()) : demo::duration(drill_, replayDemo())) + tail * (slow_ ? slowReplay : 1.f);
            if (!skip && !over) break;
            // One look at full speed, then a slow one to follow the inputs when there are any to follow.
            if (std::exchange(reviewing_, false)) { slow_ = false; afterShot(progress); }
            else if (mode_ == Mode::horse) waitForPlayer(text::horseTurn);
            else if (!slow_ && !skip && slowDemo(drill_)) startDemo(true);
            else if (walking_) showPart(part_ + 1);
            else waitForPlayer(text::step(drill_).yourTurn);
            break;
        }
        case Scene::result:
            // A new line would cut him off, so let him finish when one is coming.
            if (next_ || outside_ || (time_ >= lookSeconds() && !(speaking_ && time_ < longestLook && newLineNext()))) afterRep(progress);
            break;
        case Scene::offer:
            if (pressed) answer(true, progress);
            else if (repeated) answer(false, progress);
            else if (movesOnIn() == 0.f && !speaking_) answer(true, progress);
            break;
        default: break;
        }
    }

    // ---- Physics samples of the player's car ----
    // Returns true when this sample starts the rep, so its input must reach the car.
    bool step(const Frame& frame, float dt, const World& world, Progress& progress)
    {
        if (scene_ == Scene::countdown) {
            if (time_ < static_cast<float>(countFrom)) return false;
            attempt_ = Attempt{drill_};
            enter(Scene::moving);
            events_.go = true;
            return true;
        }
        if (scene_ == Scene::ready) {
            if (countsDown(drill_)) return false;
            const bool launch = rule().launches;
            const bool input = uprightRoute(drill_) ? frame.boost : launch ? std::abs(frame.roll) > .4f : frame.anyInput();
            if (!input) neutral_ += dt;
            const bool thrown = drill_ == Drill::rollSave && !idle_ && time_ > throwAfter;
            if (!thrown && (!input || neutral_ < .08f || time_ < .25f)) return false;
            attempt_ = Attempt{drill_, mirrored_};
            if (drill_ == Drill::rollPuzzle) {
                attempt_.rollSide = frame.roll < 0.f ? -1 : 1;
                attempt_.cutout.rolled = true;
            }
            enter(Scene::moving);
            events_.launch = launch;
            return true;
        }
        if (scene_ == Scene::result) {
            outside_ |= !rule().ball && (std::abs(frame.position.y) > 4650.f || std::abs(frame.position.x) > 3500.f);
            return false;
        }
        if (scene_ != Scene::moving) return false;
        if (attempt_.update(frame, dt, world)) finishRep(progress);
        return false;
    }

    // The player pressed reset. Nothing is counted.
    void restart()
    {
        if (scene_ != Scene::moving && scene_ != Scene::result && scene_ != Scene::ready && scene_ != Scene::countdown) return;
        if (scene_ == Scene::result) { next_ = true; return; }
        const bool waiting = scene_ == Scene::ready || scene_ == Scene::countdown;
        waitForPlayer(waiting ? line_.words : mode_ == Mode::horse ? text::horseTurn : text::step(drill_).yourTurn,
                      waiting ? line_.tone : Tone::plain);
    }

    // How long a line stays up: time to notice it, then read it at an easy pace.
    static float reading(std::string_view words) { return std::clamp(1.8f + .08f * static_cast<float>(words.size()), 3.2f, 9.f); }

private:
    // The landing step throws the car by itself after this long. A player who never rolled is left to start the next one.
    static constexpr float throwAfter = 1.3f;
    // Scenes where a step can be left without losing a rep.
    bool settledScene() const
    {
        return scene_ == Scene::talk || scene_ == Scene::demo || scene_ == Scene::ready || scene_ == Scene::countdown
            || scene_ == Scene::offer || scene_ == Scene::side || scene_ == Scene::bind;
    }
    bool missedShot() const { return rule().ball && !report_.results.empty() && !report_.clean(); }
    float lookSeconds() const { return !missedShot() ? resultSeconds : mode_ == Mode::horse ? missedHorseSeconds : missedShotSeconds; }
    bool newLineNext() const
    {
        return mode_ == Mode::horse || (misses_ && misses_ % missesBeforeDemo == 0)
            || (mode_ == Mode::lesson && report_.clean() && towards_ >= rule().reps);
    }
    void enter(Scene scene) { scene_ = scene; time_ = 0.f; next_ = false; }
    void say(std::string words, Tone tone = Tone::plain, const char* spoken = nullptr)
    {
        if (words != line_.words) ++lineCount_;
        line_ = {std::move(words), spoken, tone};
        lineAge_ = 0.f;
    }

public:
    // What Sensei says about one missing bind. Air roll keeps its recorded line.
    static std::string bindLineFor(unsigned bind)
    {
        return bind == bindRoll ? std::string(text::bindLine) : std::string("You need a ") + text::bindName(bind) + text::bindOther;
    }
private:
    // Before the first line: the button the mechanic needs, then the side to learn it on.
    void openSetup(const Progress& progress, bool bindDone = false)
    {
        const bool lesson = mode_ == Mode::lesson || mode_ == Mode::practice;
        if (lesson && !bindDone && missing()) {
            enter(Scene::bind);
            asking_ = firstBind(missing());
            say(bindLineFor(asking_));
            return;
        }
        // The speed flip and air roll start with this choice every time. The others ask once.
        const bool first = mode_ == Mode::lesson && (mechanic_ == Mechanic::speedFlip || mechanic_ == Mechanic::airRoll) && stage() == 0;
        if (lesson && !asked_ && hasSide(mechanic_) && (first || !progress.rollSide)) {
            enter(Scene::side);
            say(mechanic_ == Mechanic::airRoll ? text::sideRollLine : text::sideLine);
            return;
        }
        if (bindDone) openDrill(drill_, progress);
    }

    void openDrill(Drill drill, const Progress& progress)
    {
        drill_ = drill;
        mechanic_ = rules(drill).mechanic;
        attempt_ = Attempt{drill};
        report_ = {};
        clean_ = tries_ = towards_ = 0;
        misses_ = 0;
        idle_ = last_ = passed_ = false;
        intro_ = 0;
        queued_.clear();
        done_ = progress.of(mechanic_).steps;
        side_ = progress.rollSide;
        // Sensei rolls the way the player does. H-O-R-S-E calls its own side.
        if (mode_ != Mode::horse && hasSide(mechanic_)) {
            const int his = demo::rollSide(drill);
            mirrored_ = demo::canMirror(drill) && side_ && his && his != side_;
        }
        walking_ = false;
        if (mode_ == Mode::practice) { waitForPlayer(text::step(drill).yourTurn); return; }
        if (mode_ == Mode::lesson && drill == Drill::popReset) { showPart(0); return; }
        introduce();
    }

    void introduce()
    {
        intro_ = 0;
        events_.reset = true;
        enter(Scene::talk);
        explain(text::step(drill_).intro[0]);
    }

    // One step of the walkthrough, then back to the full drill once they have all been shown.
    void showPart(std::size_t part)
    {
        part_ = part;
        walking_ = part_ < popParts.size();
        drill_ = walking_ ? popParts[part_] : Drill::popReset;
        attempt_ = Attempt{drill_};
        slow_ = false;
        introduce();
    }

    // One of his explanation lines, with whatever the player added to follow it.
    void explain(const char* words)
    {
        say(words);
        queued_ = addedAfter && mode_ != Mode::horse ? addedAfter(words) : std::vector<std::string>{};
    }

    void callShot(const Progress& progress)
    {
        const auto& next = horseShot();
        mirrored_ = next.mirrored;
        openDrill(next.drill, progress);
        say(horseCall(next));
    }

public:
    // Facing the goal you attack, the recordings go up the left wall.
    // "Flip Reset, from the left wall. Watch closely."
    static std::string horseCall(const HorseShot& next)
    {
        const bool wall = nodeOf(rules(next.drill).mechanic).branch == Branch::wall;
        return std::string(text::mechanics[static_cast<std::size_t>(rules(next.drill).mechanic)].name)
            + (wall ? next.mirrored ? text::horseRight : text::horseLeft : text::horseMiddle);
    }

private:
    void endTalk()
    {
        // Scenarios explain themselves. A race then waits for the player to press Start, so they can look around first.
        if (mode_ != Mode::lesson || rule().kind == Kind::scenario) waitForPlayer(text::step(drill_).yourTurn);
        else startDemo(false);
    }

    void startDemo(bool slowly)
    {
        slow_ = slowly;
        events_.reset = true; // Both of them, so the player sees the start again too.
        enter(Scene::demo);
        say("");
    }

    void waitForPlayer(std::string words, Tone tone = Tone::plain)
    {
        const char* spoken = words == line_.words ? line_.spoken : nullptr;
        slow_ = false;
        neutral_ = 0.f;
        outside_ = false;
        attempt_ = Attempt{drill_};
        events_.reset = true;
        speed_ = mode_ == Mode::lesson && !passed_ ? repSpeed(drill_, towards_) : 1.f;
        counted_ = -1;
        ease_ = 1.f;
        off_ = 0.f;
        enter(Scene::ready);
        say(std::move(words), tone, spoken);
    }

    void finishRep(Progress& progress)
    {
        const bool counts = !attempt_.neverTried();
        report_ = counts ? attempt_.report() : Report{};
        idle_ = !attempt_.rollSide;
        auto& entry = progress.of(mechanic_);
        const bool full = rule().kind == Kind::full;
        outside_ = false;
        enter(Scene::result);
        if (!counts) { say(text::tooFar); return; }
        ++tries_;
        events_.rep = report_.clean();
        if (full) ++entry.attempts;
        if (mode_ == Mode::horse) {
            if (report_.clean()) { ++matched_; ++entry.clean; say(text::horseMatched[(matched_ - 1) % text::horseMatched.size()], Tone::good); }
            else { ++letters_; say(whyMissed(), Tone::fix, text::check(report_.firstFault()->check).spoken); }
            events_.save = true;
            return;
        }
        if (report_.clean()) {
            ++clean_;
            ++towards_;
            misses_ = 0;
            if (full) ++entry.clean;
            if (rule().kind == Kind::scenario && drill_ != Drill::beatClock) {
                ++entry.wins;
                ++wins_;
                const float seconds = attempt_.elapsed;
                if (drill_ == Drill::race && (progress.raceBest <= 0.f || seconds < progress.raceBest)) progress.raceBest = seconds;
                const std::span<const char* const> words = versus(drill_) ? std::span<const char* const>(text::versusPraise)
                    : drill_ == Drill::rollBall ? std::span<const char* const>(text::praise) : text::scenarioPraise; // Nobody races for the floating ball.
                say(words[(entry.wins - 1) % words.size()], Tone::good);
            } else if (speed_ < 1.f) say(repSpeed(drill_, towards_) < 1.f ? text::faster : text::fullSpeed, Tone::good);
            else say(text::praise[(clean_ - 1) % text::praise.size()], Tone::good);
            if (full && clean_ >= rule().reps) entry.mastered = true;
        } else {
            ++misses_;
            if (full) clean_ = towards_ = 0; // The full mechanic is judged in a row.
            // Too fast for now: the hard steps drop back one speed.
            if (rule().slowStart && misses_ % missesBeforeDemo == 0 && towards_) --towards_;
            say(whyMissed(), Tone::fix, text::check(report_.firstFault()->check).spoken);
        }
        events_.save = true;
    }

    std::string whyMissed() const
    {
        const auto& fault = *report_.firstFault();
        auto words = correction(drill_, fault, attempt_.moves);
        if (const int least = flickGoal(drill_)) {
            if (fault.check == Check::shotSpeed)
                words = "That flick was " + std::to_string(fault.value) + " km/h. You need " + std::to_string(least)
                    + (drill_ == Drill::musty ? ". Let your tail swing all the way through." : ". Flick through the ball as it reaches your nose.");
            if (attempt_.world.goal) words = "Goal scored. " + words;
        }
        return words;
    }

    static std::string correction(Drill drill, const Result& fault, const Moves& moves)
    {
        auto reason = fault.check;
        if (reason == Check::cancelled && rules(drill).mechanic == Mechanic::speedFlip)
            return "Pull {back} as soon as you flip. Keep holding {roll} while you pull back.";
        if (reason == Check::scored && (flicks(rules(drill).mechanic) || rules(drill).mechanic == Mechanic::ceilingShot)) {
            reason = moves.miss;
            if (reason == Check::none)
                reason = flicks(rules(drill).mechanic) ? Check::flickMiss : Check::ceilingMiss;
        }
        // The ball rolls in here. There is nothing to get under until it pops up.
        if (drill == Drill::rollCatch && reason == Check::catchRoof && moves.firstCarryAt < 0.f)
            return "Boost a little into the ball so it pops up, then get under it.";
        if (reason == Check::carried || reason == Check::circle || reason == Check::catchRoof) {
            if (moves.firstCarryAt < 0.f) reason = Check::catchRoof;
            else if (moves.lost != Check::none) reason = moves.lost;
        }
        return advice({reason, false, fault.value, fault.at});
    }

    static std::string advice(const Result& fault)
    {
        std::string words = text::check(fault.check).advice;
        if (const auto at = words.find("%d"); at != std::string::npos) words.replace(at, 2, std::to_string(fault.value));
        return words;
    }

    void afterShot(Progress& progress)
    {
        if (report_.results.empty()) { waitForPlayer(text::horseTurn); return; }
        const bool lost = letters_ >= horseWord.size();
        if (!lost && shot_ + 1 < horseGameShots) { ++shot_; callShot(progress); return; }
        ++progress.horseGames;
        progress.horseWins += !lost;
        progress.horseLevel = lost ? level_ - (level_ > 0) : std::min<unsigned>(level_ + 1, horseLevels - 1);
        events_.game = !lost;
        progress.horseBest = std::max(progress.horseBest, matched_);
        events_.save = events_.reset = true;
        enter(Scene::offer);
        say(lost ? text::horseLost : letters_ ? text::horseWon : text::horsePerfect, lost ? Tone::plain : Tone::good);
    }

    void afterRep(Progress& progress)
    {
        if (mode_ == Mode::horse) { afterShot(progress); return; }
        if (report_.clean() && towards_ >= rule().reps && mode_ == Mode::lesson) {
            const auto drills = drillsFor(mechanic_);
            last_ = drill_ == drills.back();
            events_.reset = true;
            enter(Scene::offer);
            // The closing line names the mechanic. His recording of it doesn't.
            if (last_) say(text::closing(mechanic_), Tone::good, text::offerLast);
            else say(rule().kind == Kind::full ? text::offerFull
                : rule().kind == Kind::scenario && drill_ != Drill::beatClock && drill_ != Drill::rollBall ? text::offerScenario : text::offerStep, Tone::good);
            return;
        }
        if (misses_ && misses_ % missesBeforeDemo == 0 && rule().kind != Kind::scenario && !report_.results.empty()) {
            startDemo(slowDemo(drill_));
            return;
        }
        waitForPlayer(line_.words, line_.tone);
    }

    void answer(bool yes, Progress& progress)
    {
        if (mode_ == Mode::horse) {
            if (!yes) { events_.finished = true; return; }
            letters_ = matched_ = 0;
            shot_ = 0;
            level_ = progress.horseLevel;
            callShot(progress);
            return;
        }
        if (!yes) {
            if (rule().kind == Kind::full) clean_ = 0;
            towards_ = 0;
            passed_ = true; // No more slow motion once the step is done.
            waitForPlayer(text::step(drill_).yourTurn);
            return;
        }
        const auto drills = drillsFor(mechanic_);
        const auto at = stage();
        auto& entry = progress.of(mechanic_);
        entry.steps = std::max(entry.steps, static_cast<unsigned>(at + 1));
        events_.save = true;
        if (at + 1 < drills.size()) openDrill(drills[at + 1], progress);
        else events_.finished = true;
        events_.save = true;
    }

    Mode mode_ = Mode::lesson;
    Mechanic mechanic_ = Mechanic::halfFlip;
    Drill drill_ = Drill::backflip;
    Scene scene_ = Scene::idle;
    Attempt attempt_{};
    Report report_{};
    Line line_{};
    std::vector<std::string> queued_; // Added lines still to be said before the explanation goes on.
    Events events_{};
    float time_ = 0.f, lineAge_ = 0.f, neutral_ = 0.f, speed_ = 1.f, settle_ = settle;
    float off_ = 0.f, ease_ = 1.f;
    unsigned clean_ = 0, tries_ = 0, wins_ = 0, lineCount_ = 0;
    unsigned towards_ = 0;  // Clean reps towards moving on.
    unsigned done_ = 0;     // Steps of this mechanic finished before.
    unsigned letters_ = 0, matched_ = 0, level_ = 0;
    std::size_t shot_ = 0, part_ = 0;
    int misses_ = 0, intro_ = 0, counted_ = -1, side_ = 0;
    // Held when the lesson opens, so a button already down never counts as a press.
    Buttons held_{true, true, true, true};
    unsigned bound_ = bindAll, asking_ = 0;
    bool asked_ = false;
    bool walking_ = false, next_ = false;
    bool idle_ = false; // The last rep went by without an air roll.
    bool slow_ = false, passed_ = false, last_ = false, outside_ = false, mirrored_ = false, speaking_ = false, reviewing_ = false;
};

} // namespace ascend::lab
