#pragma once
// What the Review page and its popup have open. The in-game menu and the Ascend app each keep their own.

#include "ReviewClip.h"
#include "ReviewNotes.h"
#include "WrappedText.h"

#include <optional>

namespace ascend::review {

struct Desk {
    explicit Desk(const std::filesystem::path& data) : book(data / "AscendReviews.txt") {}

    Book book;
    Reel reel;
    std::string selected; // A note's id.
    std::string filter;   // Only this tag.
    bool everyCount = false, coach = false; // Every mistake counted, not only the top three; a coach is writing.
    std::string hint;     // How to mark a mistake in a replay, said by whoever knows the controls.
    double nextLook = 0.; // When the file is read again.

    // The play on show.
    std::string clipOf;
    Clip clip;
    bool unreadable = false, playing = true, slow = false, scrubbing = false;
    bool animating = false; // Something moved this frame.
    float time = 0.f;

    std::optional<Note> removed; // Can still be put back,
    double removedAt = 0.;       // for a few seconds.

    struct Popup {
        bool open = false, standalone = false, editing = false;
        int frames = 0; // Since it opened.
        Note note;
        training::WrappedText words;
        bool failed = false;
    } popup;

    void ask(Note note, bool editing, bool standalone)
    {
        popup = {};
        popup.open = true;
        popup.editing = editing;
        popup.standalone = standalone;
        popup.words.text = note.text;
        popup.note = std::move(note);
    }
    void look(double now)
    {
        if (now < nextLook) return;
        nextLook = now + 1.;
        book.refresh();
    }
};

inline constexpr double undoSeconds = 8.;

} // namespace ascend::review
