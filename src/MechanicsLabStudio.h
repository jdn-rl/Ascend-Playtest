#pragma once

// Films the menu's mechanic clips inside Rocket League. Only in builds configured with -DASCEND_LAB_STUDIO=ON,
// never in a release. tools/film/film_clips.py names a mechanic, and Sensei plays its run once for a
// camera that follows a fixed path, with a colored square in the corner that marks when the run begins.

#ifdef ASCEND_LAB_STUDIO

#include "MechanicsLabTrack.h"

#include <vector>

namespace ascend::lab::studio {

struct Shot {
    Drill drill = Drill::halfFlip;
    bool on = false, rolling = false;
    float waited = 0.f;
};
inline Shot shot;

// Plays every step as the player with Sensei's own inputs and logs what the lesson says about it, so a check that
// the real game can never satisfy shows up. The first try is held to the recorded path, the second is inputs only.
struct Rehearsal {
    std::vector<Drill> drills;
    std::size_t at = 0;
    bool on = false, begun = false, free = false, jumped = false;
    float waited = 0.f, skipped = 0.f;
};
inline Rehearsal rehearsal;
inline bool walking = false; // A lesson that plays itself, to look at the real HUD.

struct View { Vec eye{}, at{}; float fov = 88.f; };

// Where the camera stands from what it follows, how far away, and how much it cares about the ball.
struct Angle { Vec from; float distance; float ball; };
inline Angle angleFor(Mechanic mechanic)
{
    using enum Mechanic;
    switch (mechanic) {
    case halfFlip: case speedFlip: return {{-.86f, .28f, .42f}, 560.f, 0.f};
    case wavedash: case zapDash: case stall: return {{-.94f, .16f, .30f}, 520.f, 0.f};
    case chainDash: return {{-.80f, .46f, .38f}, 560.f, 0.f};
    case fastAerial: return {{-.92f, -.24f, .16f}, 760.f, 0.f};
    case airRoll: return {{-.62f, -.74f, .26f}, 620.f, 0.f};
    case dribble: return {{-.80f, .48f, .36f}, 620.f, .35f};
    case powerShot: return {{-.88f, -.30f, .36f}, 820.f, .40f};
    case flick45: case musty: case breezi: return {{-.90f, .02f, .34f}, 700.f, .42f};
    case doubleTap: return {{-.82f, -.54f, .10f}, 1050.f, .42f};
    case ceilingShot: return {{-.80f, -.52f, -.14f}, 900.f, .40f};
    default: return {{-.84f, -.46f, .12f}, 800.f, .42f};
    }
}

inline View viewAt(Drill drill, float seconds, bool replay)
{
    // A Benchmark setup is seen from behind, the way it is played.
    const auto angle = demo::loadedRows.empty() ? angleFor(rules(drill).mechanic) : Angle{{-.30f, -.86f, .40f}, 820.f, .45f};
    Vec target{};
    float spread = 0.f, total = 0.f;
    // A wide average, so the car moves in the picture and the camera only drifts after it.
    for (int i = -10; i <= 10; ++i) {
        const float weight = 1.f - std::abs(i) / 11.f;
        const auto pose = demo::sample(drill, std::clamp(seconds + i * .06f, 0.f, demo::duration(drill, replay)), false, replay);
        const bool ball = rules(drill).ball;
        const Vec ballAt{pose.ball.x, std::min(pose.ball.y, 5300.f), pose.ball.z};
        target = target + (ball ? pose.position * (1.f - angle.ball) + ballAt * angle.ball : pose.position) * weight;
        if (ball) spread += std::min(length(ballAt - pose.position), rules(drill).mechanic == Mechanic::powerShot ? 1700.f : 900.f) * weight;
        total += weight;
    }
    target = target * (1.f / total);
    spread /= total;
    View view;
    view.at = target + Vec{0.f, 0.f, 20.f};
    view.eye = target + unit(angle.from) * (angle.distance + std::max(0.f, spread - 180.f) * .75f);
    view.eye.x = std::clamp(view.eye.x, -3900.f, 3900.f);
    view.eye.y = std::clamp(view.eye.y, -4950.f, 4950.f);
    view.eye.z = std::clamp(view.eye.z, 60.f, 1950.f);
    return view;
}

} // namespace ascend::lab::studio

#endif
