#pragma once

// Everything the plugin keeps for the Mechanics Lab. The menu thread only touches the
// members guarded by `ui` and the Menu block. The rest belongs to the game thread.

#include "MechanicsLabCue.h"
#include "MechanicsLabKeeper.h"
#include "MechanicsLabTutor.h"
#include "MegabyteControls.h"
#include "NeuralBot.h"
#include "WrappedText.h"

#include <atomic>
#include <bitset>
#include <chrono>
#include <map>
#include <mutex>

namespace ascend::lab {

// How far Sensei's mouth is open while he talks, 0 to 1. Two slow waves and a small opening, so it stays calm.
inline float mouthOpen(float seconds)
{
    const float wave = .5f + .22f * std::sin(seconds * 7.5f) + .14f * std::sin(seconds * 4.6f + 1.f);
    return .32f * std::clamp(wave, 0.f, 1.f);
}

struct Request {
    enum class Kind { start, stop, place } kind = Kind::start;
    Mode mode = Mode::lesson;
    Mechanic mechanic = Mechanic::halfFlip;
    std::optional<Drill> drill;
    bool mirrored = false;  // Practice from the other wall.
};

// One of the player's own controls, as the HUD shows it.
struct Control {
    int button = 0;         // Index in training::controllerButtons, or 0 for a key.
    std::string words;      // Key name, or a spoken name such as "stick back".
};

// A button worth giving to air roll left or right, and why.
struct RollTip {
    Control control;
    const char* why = "";
};

struct Controls {
    bool gamepad = true;
    bool rollBound = true;  // Air roll left or right exists on this device.
    std::vector<RollTip> rollTips; // Where to put one when it doesn't, the best first.
    unsigned bound = 31;    // The Bind bits (MechanicsLabTutor.h) the player has a button for.
    std::vector<RollTip> otherTips[5]; // The same for the other binds, by bit position: jump, boost, powerslide, ball cam.
    Control jump{11, "Jump"}, boost{12, "Boost"}, rollLeft{9, "Air Roll Left"}, rollRight{10, "Air Roll Right"};
    Control pitchUp{0, "S"}, pitchDown{0, "W"}, yawLeft{0, "A"}, yawRight{0, "D"}; // Keyboard only.
};

struct Session {
    // ---- Shared with the menu ----
    std::mutex ui;
    std::optional<Request> request;
    Progress progress;
    std::string status;                 // Why the last start did not work.
    bool progressLoaded = false, progressDirty = false;

    // ---- Menu thread only ----
    enum class Page : std::uint8_t { path, mechanic, horse };
    // The popup where the player rewrites, cuts and adds Sensei's lines. A row is named by his original
    // text, or "+number" for one the player added, or "+" for one that has no words yet.
    struct Editor {
        int group = -2;                     // -2 just heard, -1 the player's changes, then lineGroups().
        std::string current;                // The line he had just said when the popup opened.
        std::string focus;                  // The row to bring into view and type into.
        int focusFrames = 0;
        std::string select;                 // The row whose words get selected as it takes the keyboard.
        std::string active;                 // The row whose box had the keyboard last frame.
        std::map<std::string, training::WrappedText> drafts;
        std::string problemRow, problem;    // Words that could not be kept, and why.
        std::string newAfter;               // The line, or new step, a new line is being written behind.
        std::string noting;                 // The step whose empty note box was asked for.
        unsigned newBehind = 0;             // Or behind which added line.
        std::array<char, 64> search{};
        bool confirmRestoreAll = false;
        double savedAt = -1.;
    };
    struct Menu {
        Page page = Page::path;
        Mechanic mechanic = Mechanic::halfFlip;
        bool browsing = false;              // Reading other pages while a lesson waits.
        float turn = 0.f;                   // Seconds since this page opened.
        std::chrono::steady_clock::time_point drawn{}; // The last frame this page was on screen, so reopening it starts the motion again.
        int row = -1;                       // The step or shot under the pointer or the controller's focus.
        std::bitset<mechanicCount + 2> heard; // Pages Sensei has introduced since the game started.
        Editor editor;
    } menu;
    std::atomic_bool promptsChanged = false; // Read the binds again now, not in two seconds.
    std::atomic_bool reopen = false;        // Open the menu on the Lab after a finished lesson.
    std::atomic_bool editingLines = false;  // The line editor is up, so the lesson holds still.

    // ---- Game thread only ----
    Tutor tutor;
    Request running{};
    bool active = false, loading = false;
    demo::Pose seat{};                  // Where the player watches Sensei from.
    bool beside = false;                // The player is at that seat, not at the start of a rep.
    bool jumpHeld = false;              // Jump answered Sensei and has not been let go yet.
    bool confirmDown = false;           // The answer button itself is still down, so the game may not have read it yet.
    bool answerHeld = false;            // Ignore the answer buttons until the line editor's last press is let go.
    std::optional<bool> ownBallCam;     // The player's view before Ball Cam was turned on for them.
    bool ballCamWanted = false;         // Ball Cam is being held on for the lesson.
    std::chrono::steady_clock::time_point ballCamAim{}, ballCamBack{}; // When to switch it off, and back on, to aim it.
    std::chrono::steady_clock::time_point briefingCameraDeadline{}; // The first line waits for the camera to face Sensei.
    struct CameraBall {
        std::uintptr_t actor, effects = 0;
        float scale;
        unsigned long effectsHidden = 0;
        bool floats = false; // Its gravity was switched off. Only then is it switched back on.
    };
    std::optional<CameraBall> cameraBall;
    bool senseiJumped = false;
    bool circleLit = false;             // The ball reached the finish circle this rep, so it stays lit.
    int rollHabit = 0;                  // The air roll side the player last used: -1 left, 1 right.
    std::uintptr_t server = 0, player = 0, sensei = 0, senseiPri = 0;
    // The copy of the player's car standing in the wall while that step is on.
    struct Double {
        std::uintptr_t car = 0, pri = 0;
        std::chrono::steady_clock::time_point asked{}; // For the bot. The game takes a moment to make one.
        bool ready = false;                            // It wears the player's body and is full size.
        demo::Pose pose{};
    } copy;
    std::chrono::steady_clock::time_point deadline{}, senseiLost{}, bindingsRead{}, nextSkip{};
    bool spawned = false, place = false;
    bool kept = false;                      // The next lesson uses the arena and the Sensei that are already there.
    float ballSide = 1.f;                   // The side the ball rolls in from after a half flip.
    World world{};
    Frame frame{};                          // The player's latest sample, inputs included.
    Controls controls{};
    unsigned lineHeard = 0;                 // The last subtitle that played its sound.
    float playerClock = -1.f, senseiClock = -1.f;
    demo::PlaybackTime demoTime;
    bool playerHit = false;                 // The player hit the ball since the last sample.
    std::optional<training::neural_bot::NeuralBot> rival;                     // Sensei's brain when he defends.
    training::megabyte::Controls megabyteControls;
    std::array<std::int64_t, training::neural_bot::padCount> padFrames{};
    bool ballFree = false;                  // Somebody touched the floating ball.
    bool ballHidden = false;                // The Lab has hidden the ball for a drill.
    float nativeSpeed = 1.f;                // Game speed before the lesson.
    std::optional<unsigned long> nativeReplays;

    // HUD, drawn on the game thread.
    float hudExpansion = 1.f;
    std::chrono::steady_clock::time_point hudOpened{}, hudFrame{};

    // The roll to suggest before the player has started one.
    int side() const { return tutor.side() ? tutor.side() : rollHabit ? rollHabit : 1; }

    bool isRunning() const { return active; }
};

} // namespace ascend::lab
