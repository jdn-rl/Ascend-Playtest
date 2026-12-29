// The Replays tab's Review section: what goes wrong most, every note by match, and the picked one's play.
// Included by ReplaysPage.inl.
                namespace rv = ascend::review;
                const auto column = ImGui::GetCursorScreenPos();
                const float height = paneHeight(), panelHeight = height + column.y - top.y;
                const auto& notes = desk.book.notes();

                // The match a note is from: one of the player's own, a downloaded one, or whatever the note remembers.
                struct Source { std::filesystem::path file; std::string title, player; int date = 0, minute = 0; const rp::Replay* own = nullptr; };
                const auto sourceOf = [&](const rv::Note& note) {
                    Source out;
                    out.player = note.player;
                    out.date = note.date;
                    for (const auto& replay : library->replays) {
                        if (replay.id != note.replay) continue;
                        out.own = &replay;
                        out.file = replay.files.front();
                        std::tie(out.date, out.minute) = kickoff(replay);
                        out.title = marks.nameOf(replay);
                        if (out.title.empty()) out.title = !replay.label.empty() ? replay.label : mapName(replay.map);
                        if (out.player.empty()) out.player = !replay.self.empty() ? replay.self : replay.owner;
                        return out;
                    }
                    const auto text = std::u8string{note.file.begin(), note.file.end()};
                    std::error_code error;
                    if (!text.empty() && std::filesystem::is_regular_file(std::filesystem::path{text}, error)) out.file = std::filesystem::path{text};
                    out.title = !note.match.empty() ? note.match : !note.map.empty() ? mapName(note.map) : "Replay";
                    return out;
                };

                // Newest match first, and a match's notes in the order they happened.
                std::map<std::string, Source> sources;
                std::vector<const rv::Note*> shown;
                for (const auto& note : notes) {
                    if (!sources.contains(note.replay)) sources.emplace(note.replay, sourceOf(note));
                    if (desk.filter.empty() || note.kind() == desk.filter) shown.push_back(&note);
                }
                std::map<std::string, long long> written;
                for (const auto& note : notes) written[note.replay] = std::max(written[note.replay], note.written);
                std::ranges::stable_sort(shown, [&](const rv::Note* a, const rv::Note* b) {
                    if (a->replay != b->replay) {
                        const auto &one = sources.at(a->replay), &two = sources.at(b->replay);
                        return std::tie(one.date, one.minute, written.at(a->replay), a->replay)
                            > std::tie(two.date, two.minute, written.at(b->replay), b->replay);
                    }
                    return a->frame < b->frame;
                });
                const rv::Note* selected = nullptr;
                for (const auto* note : shown) if (note->id == desk.selected) selected = note;
                if (!selected && !shown.empty()) desk.selected = (selected = shown.front())->id;

                // ---- Counts and notes ----
                const bool inDetails = view.inDetails = menu.focusInColumn(2);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.f, 0.f, 0.f, 0.f});
                ImGui::BeginChild("##review_list", {listWidth, height}, false);
                ImGui::PopStyleColor();
                ImGui::SetWindowFontScale(1.05f);
                menu.column = 1;
                const float listScroll = inDetails ? 0.f : menu.scroll(false);
                auto& list = *ImGui::GetWindowDrawList();
                const float wide = ImGui::GetContentRegionAvail().x - 4.f, line = ImGui::GetFontSize();
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.f, 0.f});
                if (notes.empty()) {
                    ImGui::Dummy({wide, 18.f});
                    menuHeading("No notes yet", 24.f / line, theme.text, 34.f, headings);
                    ImGui::Dummy({wide, 6.f});
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wide - 20.f);
                    ImGui::TextColored(theme.secondary, "%s", desk.hint.empty()
                        ? "Watch a replay in Rocket League with Ascend running, and mark each mistake as you see it."
                        : ("Watch a replay. " + desk.hint + " when you see a mistake.").c_str());
                    ImGui::Dummy({wide, 6.f});
                    ImGui::TextColored(theme.secondary, "%s", "Each one is kept here with the play it came from, and Ascend counts what goes wrong most.");
                    ImGui::PopTextWrapPos();
                } else {
                    const auto counts = rv::summary(notes);
                    int mistakes = 0;
                    for (const auto& count : counts) mistakes += count.times;
                    const int matches = std::min(rv::reviewed(notes), static_cast<int>(rv::recentReplays));
                    if (!counts.empty()) {
                        const auto at = ImGui::GetCursorScreenPos();
                        menuHeading("Work on these", 22.f / line, theme.text, 32.f, headings);
                        const auto tally = std::to_string(mistakes) + (mistakes == 1 ? " mistake in " : " mistakes in ")
                            + std::to_string(matches) + (matches == 1 ? " replay" : " replays");
                        const float headingWide = headings.width("Work on these", 22.f) + 16.f;
                        const float moreWide = counts.size() > 3 ? 104.f : 0.f;
                        clipped(list, {at.x + headingWide, at.y + (32.f - line) * .5f + 1.f}, wide - headingWide - moreWide - 10.f, muted, tally);
                        if (moreWide > 0.f) {
                            ImGui::SetCursorScreenPos({at.x + wide - moreWide, at.y + 2.f});
                            pushBare();
                            if (menu.button(desk.everyCount ? "Show Less###counts" : "Show All###counts", {moreWide, control})) desk.everyCount = !desk.everyCount;
                            ImGui::PopStyleColor(3);
                        }
                        ImGui::SetCursorScreenPos({at.x, at.y + 38.f});
                        const auto rows = desk.everyCount ? counts.size() : std::min<std::size_t>(3, counts.size());
                        constexpr float number = 62.f;
                        for (std::size_t i = 0; i < rows; ++i) {
                            const auto& count = counts[i];
                            const float room = wide - number - 12.f;
                            const float words = count.fix.empty() ? 0.f : ImGui::CalcTextSize(count.fix.c_str(), nullptr, false, room).y + 4.f;
                            const float tall = std::max(44.f, line + words + 22.f);
                            ImGui::PushID(count.tag.c_str());
                            const auto card = ImGui::GetCursorScreenPos();
                            const ImVec2 end{card.x + wide, card.y + tall - 6.f};
                            const bool on = desk.filter == count.tag;
                            if (menu.region("##count", {card, end})) desk.filter = on ? std::string{} : count.tag;
                            const bool hovered = !rowsByPad && ImGui::IsItemHovered();
                            list.AddRectFilled(card, end, color(on ? tinted(theme, theme.selection) : blend(theme.panel, theme.text, hovered ? .13f : .08f)), 4.f);
                            const auto text = on ? color(selectedInk(theme)) : ink;
                            const auto times = std::to_string(count.times) + "x";
                            headings.paint(list, times, 26.f, {card.x + (number - headings.width(times, 26.f)) * .5f, card.y + (tall - 6.f - 26.f) * .5f},
                                           on ? text : color(theme.accent));
                            const ImVec2 at{card.x + number, std::floor((card.y + end.y - line - words) * .5f)};
                            writeLine(list, at, room, text, on, {{count.tag}});
                            if (words > 0.f)
                                list.AddText(ImGui::GetFont(), line, {at.x, at.y + line + 4.f}, on ? text : muted, count.fix.c_str(), nullptr, room);
                            menu.paintFocus(ImGui::GetID("##count"), card, end, false, 4.f);
                            ImGui::SetCursorScreenPos(card);
                            ImGui::Dummy({wide, tall});
                            ImGui::PopID();
                        }
                        ImGui::Dummy({wide, 10.f});
                    }
                    {
                        const auto at = ImGui::GetCursorScreenPos();
                        menuHeading(desk.filter.empty() ? "Notes" : desk.filter.c_str(), 22.f / line, theme.text, 32.f, headings);
                        if (!desk.filter.empty()) {
                            const auto many = std::to_string(shown.size()) + (shown.size() == 1 ? " note" : " notes");
                            clipped(list, {at.x + headings.width(desk.filter, 22.f) + 14.f, at.y + (32.f - line) * .5f + 1.f}, 120.f, muted, many);
                            if (clearLink("###clear_tag", "Show every note", true, at.x + wide, at.y + 2.f)) desk.filter.clear();
                        }
                        ImGui::SetCursorScreenPos({at.x, at.y + 36.f});
                    }
                    if (shown.empty()) ImGui::TextColored(theme.secondary, "%s", "No notes with this tag.");
                    std::string match;
                    for (const auto* note : shown) {
                        if (match != note->replay) {
                            const bool leading = match.empty();
                            match = note->replay;
                            const auto& source = sources.at(match);
                            if (!leading) ImGui::Dummy({wide, 8.f});
                            const auto at = ImGui::GetCursorScreenPos();
                            const auto day = source.date ? fullDate(source.date) : std::string{};
                            const float dayWide = ImGui::CalcTextSize(day.c_str()).x;
                            clipped(list, {at.x + 2.f, at.y + 4.f}, wide - dayWide - 20.f, muted, source.title);
                            list.AddText({at.x + wide - dayWide - 2.f, at.y + 4.f}, muted, day.c_str());
                            ImGui::Dummy({wide, line + 12.f});
                        }
                        ImGui::PushID(note->id.c_str());
                        constexpr float tall = 46.f;
                        const auto at = ImGui::GetCursorScreenPos();
                        const ImVec2 end{at.x + wide, at.y + tall - 5.f};
                        const bool chosen = note == selected;
                        if (view.toList && chosen) {
                            menu.focus("##note");
                            view.toList = false;
                        }
                        const bool pressed = menu.region("##note", {at, end});
                        const bool hovered = !rowsByPad && ImGui::IsItemHovered();
                        if (pressed) {
                            desk.selected = note->id;
                            view.toDetails = rowsByPad;
                            view.toList = false;
                        } else if (rowsByPad && !inDetails && menu.focused("##note")) desk.selected = note->id; // The panel follows the pad.
                        list.AddRectFilled(at, end, color(chosen ? tinted(theme, theme.selection) : blend(theme.panel, theme.text, hovered ? .09f : .045f)), 4.f);
                        const auto text = chosen ? color(selectedInk(theme)) : ink, soft = chosen ? text : muted;
                        const float y = (at.y + end.y - line) * .5f;
                        list.AddText({at.x + 12.f, y}, soft, rv::clockText(*note).c_str());
                        float right = end.x - 12.f;
                        if (!note->author.empty()) {
                            const float label = ImGui::CalcTextSize(note->author.c_str()).x;
                            list.AddText({right - label, y}, soft, note->author.c_str());
                            right -= label + 12.f;
                        }
                        const float x = at.x + 78.f;
                        auto words = note->text;
                        std::ranges::replace(words, '\n', ' ');
                        if (note->tag.empty()) clipped(list, {x, y}, right - x, text, words);
                        else {
                            const float tagWide = std::min(right - x, ImGui::CalcTextSize(note->tag.c_str()).x + 1.f);
                            clipped(list, {x, y}, tagWide, note->good() && !chosen ? winInk : text, note->tag);
                            if (!words.empty() && right - x - tagWide > 60.f) clipped(list, {x + tagWide + 14.f, y}, right - x - tagWide - 14.f, soft, words);
                        }
                        menu.paintFocus(ImGui::GetID("##note"), at, end, false, 4.f);
                        ImGui::SetCursorScreenPos(at);
                        ImGui::Dummy({wide, tall});
                        ImGui::PopID();
                    }
                }
                ImGui::PopStyleVar();
                menu.anchorScrolledFocus(listScroll);
                ImGui::EndChild();

                // ---- The picked note ----
                ImGui::SetCursorScreenPos({column.x + listWidth + spacing.x, top.y});
                menu.column = 2;
                menu.enterRightByAccept();
                bool askToEdit = false, askToRemove = false;
                std::optional<rv::Note> open; // A copy: the buttons below change the list it is in.
                for (const auto* note : shown) if (note->id == desk.selected) open = *note;
                ImGui::BeginChild("##review_details", {0.f, panelHeight}, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                ImGui::SetWindowFontScale(1.05f);
                if (open) {
                    const auto& note = *open;
                    const auto& source = sources.at(note.replay);
                    auto& panel = *ImGui::GetWindowDrawList();
                    const float width = ImGui::GetContentRegionAvail().x, text = ImGui::GetFontSize();
                    ImGui::PushID(note.id.c_str());
                    const auto head = ImGui::GetCursorScreenPos();
                    const auto title = note.tag.empty() ? std::string{"Note"} : note.tag;
                    headings.paint(panel, title, 25.f, {head.x, head.y + (tool - 25.f) * .5f}, note.good() ? winInk : ink);
                    if (!note.author.empty())
                        panel.AddText({head.x + headings.width(title, 25.f) + 12.f, head.y + (tool - text) * .5f + 2.f}, muted, ("by " + note.author).c_str());
                    ImGui::SetCursorScreenPos({head.x + width - 2.f * tool - 6.f, head.y});
                    askToEdit = iconButton("###edit_note", [&](ImDrawList& icons, ImVec2 centre) { paintPencil(icons, centre, tool * .66f, ink); });
                    ImGui::SameLine(0.f, 6.f);
                    askToRemove = iconButton("###delete_note", [&](ImDrawList& icons, ImVec2 centre) { paintTrash(icons, centre, tool * .62f, ink); });

                    // The play itself, from ten seconds before.
                    const auto wanted = note.id + "\n" + source.player;
                    if (desk.clipOf != wanted) {
                        desk.clip = {};
                        desk.unreadable = source.file.empty();
                        desk.time = 0.f;
                        desk.playing = true;
                        if (source.file.empty()) desk.clipOf = wanted;
                        else if (const auto match = desk.reel.match(source.file)) {
                            desk.clipOf = wanted;
                            if (match->track) desk.clip = rv::Clip{*match->track, note.frame, source.player};
                            desk.unreadable = !desk.clip.ready();
                        }
                    }
                    constexpr float bar = 36.f;
                    const float words = note.text.empty() ? 0.f : ImGui::CalcTextSize(note.text.c_str(), nullptr, false, width).y;
                    const auto known = std::ranges::find(rv::tags(), note.tag, &rv::Tag::name);
                    const auto fix = known == rv::tags().end() ? std::string{} : known->fix;
                    const float fixHeight = fix.empty() ? 0.f : ImGui::CalcTextSize(fix.c_str(), nullptr, false, width).y;
                    // Long notes scroll under the picture. It keeps its shape and only then gives up room.
                    const float under = bar + text + 14.f + std::min(words + fixHeight + 20.f, 150.f) + 42.f + 4.f * spacing.y;
                    const float room = panelHeight - (head.y - ImGui::GetWindowPos().y) - tool - under - spacing.y;
                    const ImVec2 size{width, std::floor(std::clamp(room, 140.f, width * 9.f / 16.f))};
                    ImGui::SetCursorScreenPos({head.x, head.y + tool + spacing.y});
                    const auto screen = ImGui::GetCursorScreenPos();
                    const ImVec2 corner{screen.x + size.x, screen.y + size.y};
                    const bool ready = desk.clip.ready() && desk.clipOf == wanted;
                    if (ready) {
                        if (menu.region("##screen", {screen, corner}, false)) desk.playing = !desk.playing;
                        if (desk.playing) {
                            desk.time += std::min(ImGui::GetIO().DeltaTime, .1f) * (desk.slow ? .5f : 1.f);
                            if (desk.time > desk.clip.length + .7f) desk.time = 0.f; // It rests on the last frame before starting over.
                        }
                        desk.clip.draw(panel, screen, corner, std::min(desk.time, desk.clip.length), theme.panel, theme.accent);
                        if (!desk.playing && !desk.scrubbing) {
                            const ImVec2 middle{(screen.x + corner.x) * .5f, (screen.y + corner.y) * .5f};
                            panel.AddCircleFilled(middle, 30.f, IM_COL32(0, 0, 0, 150), 40);
                            paintPlay(panel, {middle.x + 3.f, middle.y}, 26.f, IM_COL32(255, 255, 255, 235));
                        }
                        desk.animating = desk.playing;
                    } else {
                        panel.AddRectFilled(screen, corner, color(blend(theme.panel, theme.background, .5f)), 4.f);
                        ImGui::SetCursorScreenPos(screen);
                        message(!desk.unreadable ? "Loading the play..." : source.file.empty() ? "This replay isn't on this PC anymore." : "This replay can't be played here.",
                                !desk.unreadable, size.y);
                        desk.animating = !desk.unreadable;
                    }
                    panel.AddRect(screen, corner, hairline, 4.f);

                    // Play, the line to drag along, and half speed.
                    const ImVec2 controls{head.x, corner.y + spacing.y * .5f};
                    if (ready) {
                        constexpr float side = 34.f, slowWide = 58.f;
                        ImGui::SetCursorScreenPos(controls);
                        if (menu.button("###play_pause", {side, side})) desk.playing = !desk.playing;
                        const ImVec2 button{controls.x + side * .5f, controls.y + side * .5f};
                        if (desk.playing)
                            for (const float x : {-6.f, 2.f}) panel.AddRectFilled({button.x + x, button.y - 7.f}, {button.x + x + 4.f, button.y + 7.f}, ink, 1.f);
                        else paintPlay(panel, {button.x + 1.f, button.y}, 14.f, ink);
                        const float from = controls.x + side + 16.f, to = head.x + width - slowWide - 16.f, y = button.y;
                        const auto place = [&](float t) { return from + (to - from) * std::clamp(t / desk.clip.length, 0.f, 1.f); };
                        const ImRect area{{from - 8.f, controls.y}, {to + 8.f, controls.y + side}};
                        const bool pressed = menu.region("##scrub", area);
                        desk.scrubbing = ImGui::IsItemActive() || (rowsByPad && menu.focused("##scrub"));
                        if (ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {
                            desk.time = std::clamp((ImGui::GetIO().MousePos.x - from) / (to - from), 0.f, 1.f) * desk.clip.length;
                            desk.playing = false;
                        } else if (ImGui::IsItemDeactivated() && !rowsByPad) desk.playing = true;
                        if (menu.focused("##scrub") && rowsByPad) {
                            menu.focusSlider(ImGui::GetID("##scrub"));
                            const float step = menu.input(training::menuRight) ? 1.f : menu.input(training::menuLeft) ? -1.f : 0.f;
                            if (step != 0.f) desk.time = std::clamp(std::min(desk.time, desk.clip.length) + step, 0.f, desk.clip.length);
                            if (pressed) desk.playing = !desk.playing;
                        }
                        const float now = place(desk.time), marked = place(desk.clip.moment);
                        panel.AddRectFilled({from, y - 2.5f}, {to, y + 2.5f}, color(blend(theme.panel, theme.text, .22f)), 2.5f);
                        panel.AddRectFilled({from, y - 2.5f}, {now, y + 2.5f}, color(theme.accent), 2.5f);
                        for (const auto& goal : desk.clip.goals) paintGoalMark(panel, {place(goal.t), y - 10.f}, 7.f, teamInk(goal.team, true), color(theme.panel));
                        panel.AddRectFilled({marked - 2.f, y - 10.f}, {marked + 2.f, y + 10.f}, lossInk, 2.f); // Where it went wrong.
                        panel.AddCircleFilled({now, y}, 7.f, ink, 24);
                        menu.paintFocus(ImGui::GetID("##scrub"), area.Min, area.Max, false, 6.f);
                        ImGui::SetCursorScreenPos({head.x + width - slowWide, controls.y});
                        const bool slow = desk.slow;
                        if (slow) pushPrimary(theme, theme.selection);
                        if (menu.button("0.5x###slow", {slowWide, side})) desk.slow = !slow;
                        if (slow) ImGui::PopStyleColor(4);
                    }

                    // When it was, the words, and what to do about it.
                    ImGui::SetCursorScreenPos({head.x, controls.y + bar + 6.f});
                    {
                        const auto at = ImGui::GetCursorScreenPos();
                        const auto when = rv::clockText(note);
                        float x = at.x;
                        const auto put = [&](const std::string& what, ImU32 tint, float gap) {
                            panel.AddText({x, at.y}, tint, what.c_str());
                            x += ImGui::CalcTextSize(what.c_str()).x + gap;
                        };
                        if (!when.empty()) put(when, ink, 14.f);
                        put(std::to_string(note.blue), teamInk(0, true), 6.f);
                        put("-", muted, 6.f);
                        put(std::to_string(note.orange), teamInk(1, true), 14.f);
                        clipped(panel, {x, at.y}, head.x + width - x, muted, source.title + (source.date ? ", " + fullDate(source.date) : ""));
                        ImGui::Dummy({width, text});
                    }
                    const float left = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - 42.f - spacing.y - ImGui::GetCursorPosY();
                    if (left > 20.f && (!note.text.empty() || !fix.empty())) {
                        ImGui::BeginChild("##note_words", {width, left}, false);
                        ImGui::SetWindowFontScale(1.05f);
                        ImGui::PushTextWrapPos(0.f);
                        if (!note.text.empty()) ImGui::TextUnformatted(note.text.c_str());
                        if (!fix.empty()) ImGui::TextColored(note.text.empty() ? theme.text : theme.secondary, "%s", fix.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::EndChild();
                    }
                    atBottom();
                    if (std::exchange(view.toDetails, false)) menu.focus(source.file.empty() ? "###edit_note" : "###playlist_action");
                    if (!source.file.empty()
                        && playButton(menu, replaysNeedLaunch ? "Launch and Watch from 10s Before" : "Watch from 10s Before", theme,
                                      ImGui::GetContentRegionAvail().x, true, true, false) && !typed) {
                        const float fps = source.own && source.own->fps > 0.f ? source.own->fps : 30.f;
                        PlayReplayFile(source.file, std::max(0.f, static_cast<float>(note.frame) / fps - rv::clipBefore), source.player);
                    }
                    ImGui::PopID();
                } else if (!notes.empty()) ImGui::TextColored(theme.secondary, "Nothing selected.");
                ImGui::EndChild();
                menu.column = 0;

                if (askToEdit && open) desk.ask(*open, true, false);
                if (askToRemove && open) {
                    const auto here = std::ranges::find(shown, open->id, [](const rv::Note* note) { return note->id; });
                    if (here != shown.end() && shown.size() > 1) desk.selected = (*(here + 1 != shown.end() ? here + 1 : here - 1))->id;
                    view.toList = rowsByPad;
                    if (desk.book.remove(open->id)) {
                        desk.removed = *open;
                        desk.removedAt = ImGui::GetTime();
                    }
                }
                if (desk.popup.open && !desk.popup.standalone && reviewDialog(menu, theme, headings, desk, events)) view.toDetails = false;
