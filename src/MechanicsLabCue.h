#pragma once

// When to cancel a flip, as a bar with a marker running through the right moment. The same cue is drawn while Sensei
// shows it and while the player drives.

#include "MechanicsLabTrack.h"

namespace ascend::lab {

struct CancelCue {
    enum class State : std::uint8_t { none, ready, now, good, early, late };
    State state = State::none;
    float marker = 0.f;          // Along the bar, 0 to 1. It stays where the cancel came.
    float from = 0.f, to = 1.f;  // The right moment on the bar.
};

// Seconds after the flip in which the cancel counts.
struct CancelWindow { float from, to; };
constexpr CancelWindow cancelWindow(Drill drill)
{
    if (rules(drill).mechanic == Mechanic::halfFlip) return {limits::cancelFrom, limits::cancelTo};
    return {0.f, drill == Drill::speedFlip ? limits::quickCancelFull : limits::quickCancelStep};
}

// Seconds since the first jump and since the flip, and from the flip to the cancel. -1 when it has not happened.
inline CancelCue cancelCue(Drill drill, float sinceJump, float sinceFlip, float cancel)
{
    using State = CancelCue::State;
    CancelCue cue;
    if (!cancels(drill)) return cue;
    const auto window = cancelWindow(drill);
    const bool quick = window.from <= 0.f;
    // The speed flip's cancel comes with the flip itself, so its bar starts at the first jump.
    const float start = quick ? -.10f : 0.f, length = quick ? .30f : .58f;
    const auto place = [&](float seconds) { return std::clamp((seconds - start) / length, 0.f, 1.f); };
    cue.from = place(window.from);
    cue.to = place(window.to);
    if (sinceFlip < 0.f) {
        if (!quick || sinceJump < 0.f || sinceJump > .6f) return cue;
        cue.state = State::ready;
        cue.marker = place(std::min(-.012f, start + sinceJump));
        return cue;
    }
    if (sinceFlip > 1.f) return cue;
    const bool done = cancel >= 0.f && sinceFlip >= cancel;
    const float at = done ? cancel : sinceFlip;
    cue.marker = place(at);
    if (at < window.from) cue.state = done ? State::early : State::ready;
    else if (at <= window.to) cue.state = done ? State::good : State::now;
    else cue.state = State::late;
    return cue;
}

// The player's own attempt.
inline CancelCue cancelCue(const Attempt& attempt)
{
    const auto since = [&](float at) { return at < 0.f ? -1.f : attempt.elapsed - at; };
    if (attempt.landAt >= 0.f && since(attempt.landAt) > .25f) return {};
    return cancelCue(attempt.drill(), since(attempt.jumpAt), since(attempt.dodgeAt),
                     attempt.cancelAt < 0.f ? -1.f : attempt.cancelAt - attempt.dodgeAt);
}

// Sensei's demonstration, on the recording's own clock.
inline CancelCue cancelCue(Drill drill, float seconds)
{
    if (!cancels(drill) || recorded(drill)) return {};
    const auto& marks = demo::marksOf(drill);
    const auto since = [&](float at) { return at < 0.f || seconds < at ? -1.f : seconds - at; };
    return cancelCue(drill, since(marks.jump), since(marks.flip), marks.cancel < 0.f ? -1.f : marks.cancel - marks.flip);
}

} // namespace ascend::lab
