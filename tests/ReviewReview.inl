            // The Review section and its popup. Included by ReplayReview.inl, over the same made-up folder.
            {
                namespace rv = ascend::review;
                namespace rr = ascend::replays;
                const auto press = [&](unsigned events) {
                    plugin.menuPadEvents_ = events;
                    renderFrames(3);
                };
                // Four cars around a ball for thirteen seconds.
                const auto play = [] {
                    rr::MatchTrack track;
                    constexpr int frames = 30 * 20;
                    for (int f = 0; f < frames; ++f) {
                        const float t = static_cast<float>(f) / 30.f;
                        track.time.push_back(t);
                        track.clock.push_back(171 - static_cast<int>(t));
                        rr::BodyState ball;
                        ball.at = {1400.f * std::sin(t * .7f), -2600.f + 260.f * t, 93.f + 500.f * std::abs(std::sin(t * .9f))};
                        ball.here = true;
                        track.ball.push_back(ball);
                    }
                    const std::array names{"Jdnn", "Mate", "Rival", "Other"};
                    for (int p = 0; p < 4; ++p) {
                        rr::TrackPlayer player;
                        player.name = names[static_cast<std::size_t>(p)];
                        player.team = p / 2;
                        for (int f = 0; f < frames; ++f) {
                            const float t = static_cast<float>(f) / 30.f, phase = t * .8f + static_cast<float>(p) * 1.6f;
                            rr::BodyState car;
                            car.at = {1700.f * std::cos(phase) + (p % 2 ? 900.f : -600.f), -2300.f + 230.f * t + 900.f * std::sin(phase) + (p / 2) * 1100.f, 17.f};
                            car.forward = {-std::sin(phase), std::cos(phase), 0.f};
                            car.boost = 100.f - std::fmod(t * 9.f + static_cast<float>(p) * 20.f, 100.f);
                            car.here = true;
                            player.states.push_back(car);
                        }
                        track.players.push_back(player);
                    }
                    track.touches = {{200, 0}, {330, 2}};
                    track.demos = {{400, 1}};
                    return track;
                }();
                auto& view = plugin.replayView_;
                view.section = 2;
                view.review.reset(); // This folder's own notes, not the ones an earlier page opened.
                plugin.menuUsingController_ = false;
                plugin.menuFocus_ = {};
                renderFrames(3);
                ok &= check(view.review && view.review->book.notes().empty(), "The Review section opens with no notes.");
                dumpShot("95_review_empty.png");
                auto& desk = *view.review;
                struct Made { const char* replay; const char* tag; const char* text; const char* author; int frame, clock; };
                for (const auto& made : {Made{"R0", "Lazy challenge", "Jumped with no plan and gave them the 50. Should have waited for the bounce.", "", 330, 161},
                         Made{"R0", "Boost over the play", "", "", 1800, 122}, Made{"R0", "Lazy challenge", "", "Coach", 4100, 48},
                         Made{"R1", "Lazy challenge", "same thing, off the kickoff this time", "", 900, 280}, Made{"R1", "Bad clear", "", "", 2000, 233},
                         Made{"R1", "Good play", "read the backboard early", "", 2600, 201}, Made{"R2", "Bad clear", "middle again", "", 700, 270},
                         Made{"R2", "", "ask about the rotation here", "", 5000, 12}, Made{"R2", "Kickoff", "", "", 90, 300},
                         Made{"R3", "Hesitated", "", "", 90, 300}, Made{"gone", "Bad clear", "", "", 90, 300}}) {
                    rv::Note note;
                    note.replay = made.replay, note.tag = made.tag, note.text = made.text, note.author = made.author;
                    note.frame = made.frame, note.clock = made.clock, note.player = "Jdnn", note.blue = 1, note.orange = 2, note.date = 20260901;
                    note.map = "stadium_p";
                    ok &= check(desk.book.add(note), "A note saves.");
                }
                const auto show = [&] { // The fixtures have no recorded match, so one is lent to the picked note.
                    for (int i = 0; i < 300; ++i) {
                        renderFrames(1);
                        if (desk.unreadable) break;
                        Sleep(10);
                    }
                    desk.clip = rv::Clip{play, 330, "Jdnn"};
                    desk.unreadable = false;
                    desk.time = 9.4f;
                    desk.playing = false;
                    renderFrames(2);
                };
                show();
                ok &= check(desk.selected == desk.book.notes().front().id, "The newest match's first note is picked.");
                dumpShot("96_review.png");
                desk.playing = true;
                const float before = desk.time;
                renderFrames(3);
                ok &= check(desk.time > before && desk.animating, "The play moves.");
                replayTimeForReview = -1.f;
                {
                    const auto button = std::ranges::max_element(plugin.menuFocus_.items, {}, [](const training::MenuItem& item) {
                        return item.column == 2 ? item.bottom : 0.f; });
                    io.MousePos = {(button->left + button->right) * .5f, (button->top + button->bottom) * .5f};
                    renderFrames(2);
                    io.MouseDown[0] = true;
                    renderFrames(2);
                    io.MouseDown[0] = false;
                    renderFrames(2);
                    ok &= check(std::abs(replayTimeForReview - 1.f) < .5f, "Watch opens the replay ten seconds before the note.");
                }
                io.MousePos = {-1.f, -1.f};
                desk.playing = false;
                desk.filter = "Bad clear";
                show();
                dumpShot("97_review_filter.png");
                desk.filter.clear();
                desk.everyCount = true;
                renderFrames(3);
                dumpShot("98_review_all_counts.png");
                desk.everyCount = false;

                // By pad: down the list, into the panel, along the play and back.
                plugin.menuUsingController_ = true;
                plugin.menuFocus_ = {};
                view.toList = true;
                renderFrames(3);
                const auto was = desk.selected;
                press(training::menuDown);
                ok &= check(desk.selected != was, "The panel follows the pad down the notes.");
                show();
                dumpShot("99_review_pad.png");
                press(training::menuAccept);
                ok &= check(view.inDetails, "Accept on a note goes to its panel.");
                press(training::menuUp);
                const float at = desk.time;
                press(training::menuLeft);
                ok &= check(desk.time < at && view.inDetails, "Left on the line goes back a second.");
                dumpShot("100_review_pad_line.png");
                press(training::menuBack);
                ok &= check(!view.inDetails, "Back returns to the notes.");

                // Editing, then deleting and undoing.
                plugin.menuUsingController_ = false;
                desk.selected = desk.book.notes().front().id;
                show();
                desk.ask(desk.book.notes().front(), true, false);
                renderFrames(3);
                dumpShot("101_review_edit.png");
                press(training::menuBack);
                ok &= check(!desk.popup.open && !plugin.menuFocus_.popup && desk.book.notes().size() == 11, "Back leaves a note as it was.");

                // Marking on its own, over a replay.
                const auto mark = [&](bool pad) {
                    rv::Note note;
                    note.replay = "R0", note.frame = 2222, note.clock = 143, note.blue = 2, note.orange = 1, note.player = "Jdnn";
                    plugin.menuUsingController_ = pad;
                    plugin.menuOpen_ = true;
                    plugin.pendingMark_ = note;
                    renderFrames(4);
                };
                mark(false);
                ok &= check(desk.popup.open && desk.popup.standalone, "A marked moment opens the popup alone.");
                io.AddInputCharactersUTF8("Double committed with my mate");
                renderFrames(3);
                ok &= check(desk.popup.words.text == "Double committed with my mate", "It can be typed in straight away.");
                dumpShot("102_review_mark.png");
                const auto tagButton = [&](std::size_t nth) {
                    std::vector<training::MenuItem> found;
                    for (const auto& item : plugin.menuFocus_.items)
                        if (item.popup && std::abs(item.bottom - item.top - 38.f) < .5f) found.push_back(item);
                    return found.at(nth);
                };
                {
                    const auto tag = tagButton(1);
                    io.MousePos = {(tag.left + tag.right) * .5f, (tag.top + tag.bottom) * .5f};
                    renderFrames(2);
                    io.MouseDown[0] = true;
                    renderFrames(2);
                    io.MouseDown[0] = false;
                    renderFrames(3);
                    io.MousePos = {-1.f, -1.f};
                    renderFrames(2); // The pointer's own move must not put the pad away below.
                }
                const auto saved = desk.book.notes().back();
                ok &= check(!desk.popup.open && saved.tag == rv::tags()[1].name && saved.text == "Double committed with my mate" && saved.frame == 2222
                                && plugin.markSaved_.exchange(false), "One press on a tag saves it with what was typed.");
                mark(true);
                dumpShot("103_review_mark_pad.png");
                press(training::menuRight);
                press(training::menuAccept);
                ok &= check(!desk.popup.open && desk.book.notes().size() == 13 && desk.book.notes().back().tag == rv::tags()[1].name,
                            "A pad picks a tag in two presses.");
                mark(true);
                press(training::menuBack);
                ok &= check(!desk.popup.open && desk.book.notes().size() == 13, "Circle marks nothing.");
                plugin.menuOpen_ = true;
                plugin.markSaved_ = false;
                view.section = 0;
                view.toList = view.toDetails = false;
            }
