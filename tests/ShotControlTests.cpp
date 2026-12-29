#include "BotPlayback.h"
#include "ControllerPoller.h"
#include "ShotControl.h"

#include <cstdlib>
#include <future>
#include <iostream>
#include <semaphore>

using namespace training;

namespace {

void require(bool condition, const char* description)
{
    if (condition) return;
    std::cerr << description << '\n';
    std::exit(1);
}

void stalledControllerRead()
{
    using namespace std::chrono_literals;
    std::binary_semaphore stalled{0};
    std::binary_semaphore release{0};
    ControllerPoller poller;
    poller.start([&, reads = 0]() mutable {
        if (reads++ == 1) {
            stalled.release();
            release.acquire();
        }
        return ControllerSample{.buttons = 4, .focused = true};
    });
    const bool blocked = stalled.try_acquire_for(2s);
    auto frame = std::async(std::launch::async, [&] { return poller.latest(); });
    const bool frameReturned = frame.wait_for(500ms) == std::future_status::ready;
    release.release();
    const auto snapshot = frame.get();
    poller.stop();
    require(blocked && frameReturned && snapshot.buttons == 4, "A stalled Windows poll cannot stop a game frame.");
    require(snapshot.current(snapshot.sampledAt + 100ms) && !snapshot.current(snapshot.sampledAt + 151ms),
            "A stalled poll cannot keep old buttons held indefinitely.");
}

void feedRelease()
{
    require(!startsPlay({}), "An idle car keeps the ball held");
    require(startsPlay({.throttle = .08f}), "A light trigger pull starts the shot");
    require(startsPlay({.throttle = -1.f}) && startsPlay({.steer = .2f}) && startsPlay({.jump = true})
            && startsPlay({.boost = true}), "Every driving control starts the shot");
    require(!startsPlay({.steer = .1f}), "Stick drift doesn't start the shot");
    require(!startsPlay({.pitch = 1.f, .yaw = 1.f}) && startsPlay({.pitch = 1.f, .grounded = false}),
            "Air controls count only in the air");
    require(!startsPlay({.throttle = .02f, .groundDrift = 5.f}) && startsPlay({.throttle = .02f, .groundDrift = 25.f}),
            "A car that has crept away from the start releases the ball");
    require(!startsPlay({.groundDrift = 200.f}), "Settling or sliding without input keeps the ball held");

    FeedStart feed;
    feed.observePress(true);
    require(!feed.sample(true, false, false).release, "A reset still gets a tick to arm");
    require(feed.sample(true, false, false).release, "A short press on the arming tick is carried through");
    feed = {};
    feed.observePress(true);
    require(!feed.sample(false, false, true).release && !feed.pending(), "A blocked feed discards input");
    require(!feed.sample(true, false, true).release, "An idle car still waits when the hold ends");
}

// Plays the game's side: a press starts boost, a hold continues it, and only
// the press event of a real click is sent by itself.
struct BoostButton {
    HeldBoost held;
    bool active = false, wasDown = false, liveHold = false;
    void tick(bool down)
    {
        bool press = down && !wasDown;
        if (press) liveHold = true;
        if (!down) liveHold = false;
        wasDown = down;
        bool hold = liveHold;
        if (held.update(hold, down, active)) press = hold = true;
        active = hold && (active || press);
    }
};

void heldBoost()
{
    BoostButton button;
    for (int i = 0; i < 5; ++i) button.tick(true);
    require(button.active, "Pressing boost starts it");
    button.active = false;
    button.tick(true);
    require(!button.active, "Without a new press the game leaves a held button dead");

    button.held.reset();
    button.tick(true);
    require(button.active, "Held boost burns again right after a reset");
    for (int i = 0; i < 40; ++i) button.tick(true);
    require(button.active && !button.held.pending(), "The normal hold takes over once boost has settled");

    button.held.reset(); // Deactivated a few ticks after the setup was placed.
    for (int i = 0; i < 3; ++i) button.tick(true);
    button.active = false;
    button.tick(true);
    require(button.active, "A late deactivation is recovered too");

    button.held.reset();
    button.liveHold = button.active = false; // The reset cleared the controller's input.
    for (int i = 0; i < 60; ++i) button.tick(true);
    require(button.active, "Boost keeps burning when the reset also cleared the hold");
    button.tick(false);
    require(!button.active && !button.held.pending(), "Letting go stops boost");
    for (int i = 0; i < 5; ++i) button.tick(false);
    require(!button.active, "Boost never starts without the button");

    button.held.reset();
    button.tick(false);
    require(!button.active && !button.held.pending(), "A reset with boost released changes nothing");
    button.tick(true);
    require(button.active, "The next press works normally");

    HeldBoost menu;
    menu.interrupted();
    require(!menu.update(false, true, false), "A stale latch can't start boost after a menu closes");
    menu.interrupted();
    require(menu.update(true, true, false), "A live hold resumes after a menu closes");
}

void keyLookups()
{
    KeyIndexCache cache;
    int scans = 0;
    const auto lookup = [&](const std::string& name) { ++scans; return name == "Right" ? 41 : -1; };
    for (int i = 0; i < 100; ++i) {
        require(cache.find("Right", lookup) == 41, "A known key keeps its index");
        require(cache.find("Gamepad_DPad_Right", lookup) == -1, "A missing key stays missing");
    }
    require(scans == 2, "Every name is scanned once, including names the game doesn't have");
}

QuatSample aroundZ(float angle) { return {std::cos(angle / 2), 0.f, 0.f, std::sin(angle / 2)}; }

// Drives a simulated body along an arc at several frame rates.
void trackFollowing()
{
    using namespace bot_playback;
    for (const float fps : {30.f, 60.f, 144.f, 240.f}) {
        constexpr float physicsStep = 1.f / 120.f, radius = 900.f, rate = 1.4f;
        const auto track = [](float t) {
            Motion m{};
            m.position = {radius * std::cos(rate * t), radius * std::sin(rate * t), 17.f};
            m.velocity = {-radius * rate * std::sin(rate * t), radius * rate * std::cos(rate * t), 0.f};
            m.angularVelocity = {0.f, 0.f, rate};
            m.rotation = aroundZ(rate * t + 1.5707963f);
            return m;
        };
        Motion body = track(0.f);
        body.position.x += 30.f;
        float heading = 1.5707963f, physics = 0.f, lastUpdate = 0.f;
        int placements = 0;
        float worst = 0.f;
        for (float now = 0.f; now < 4.f; now += 1.f / fps) {
            while (physics + physicsStep <= now) {
                body.position.x += body.velocity.x * physicsStep;
                body.position.y += body.velocity.y * physicsStep;
                heading += body.angularVelocity.z * physicsStep;
                body.rotation = aroundZ(heading);
                physics += physicsStep;
            }
            if (physics == lastUpdate) continue;
            const auto target = track(physics);
            const auto steer = steerToTrack(body, target, physics - lastUpdate);
            lastUpdate = physics;
            placements += steer.place;
            body.velocity = steer.velocity;
            body.angularVelocity = steer.angularVelocity;
            if (now > .5f) worst = std::max(worst, std::hypot(target.position.x - body.position.x,
                                                             target.position.y - body.position.y));
        }
        require(placements == 0, "A car near its track is never teleported");
        require(worst < 6.f, "The car stays on its recorded track at every frame rate");
    }

    Motion here{}, there{};
    here.rotation = there.rotation = {1, 0, 0, 0};
    there.position.x = 400.f;
    require(steerToTrack(here, there, .01f).place, "A respawned car is placed back on the track");
    there = here;
    there.rotation = aroundZ(2.f);
    require(steerToTrack(here, there, .01f).place, "A spun car is placed back on the track");
    there.rotation = aroundZ(.1f);
    const auto turn = steerToTrack(here, there, .01f);
    require(!turn.place && turn.angularVelocity.z > 0.f, "A small turn is steered the short way");
    there.rotation = {-std::cos(.05f), 0.f, 0.f, -std::sin(.05f)};
    require(steerToTrack(here, there, .01f).angularVelocity.z > 0.f, "Opposite quaternion signs mean the same turn");
}

} // namespace

int main()
{
    require(freePlayOnlyBind("default_up") && freePlayOnlyBind("default_left;") && freePlayOnlyBind("rollto ; ballontop")
            && freePlayOnlyBind("ballontop"), "The D-pad's Freeplay binds are recognized, however BakkesMod writes them.");
    require(!freePlayOnlyBind("") && !freePlayOnlyBind(";") && !freePlayOnlyBind("sv_training_next")
            && !freePlayOnlyBind("rollto;sv_training_next") && !freePlayOnlyBind("togglemenu rl_power_shots"),
            "A bind that does something else as well is left alone.");
    stalledControllerRead();
    feedRelease();
    heldBoost();
    keyLookups();
    trackFollowing();
    std::cout << "Shot control and bot playback tests passed\n";
}
