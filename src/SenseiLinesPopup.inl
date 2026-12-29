// The tutorial editor: the popup on B, and behind the Lab's button. The line he had just said is selected and ready to
// type over, with the rest of its lesson listed step by step. Line changes are used straight away. Step changes
// (add, remove, move, note) are only kept, for the lessons to be rebuilt from. Included by TrainingWindow.cpp, inside the main window.
// A box is saved on Enter, or once it has been left and the mouse is up again: saving while a click is still held
// would move the rows out from under it. Escape and a click outside drop what is being typed.
{
    namespace lab = ascend::lab;
    auto& editor = mechanicsLab_.menu.editor;
    auto& book = senseiVoice_.lines();
    constexpr const char* title = "Sensei Lines##modal";
    constexpr const char* sample = "40"; // Stands for the measured number in a preview.

    if (linesModalOpen_) {
        ImGui::OpenPopup(title);
        ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({std::min(880.f, display.x - 32.f), std::min(780.f, display.y - 40.f)}, ImGuiCond_Always);
    }
    const auto popupId = ImGui::GetID(title);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, {0.02f, 0.03f, 0.06f, linesStandalone_ ? 0.f : .66f});
    const bool shown = ImGui::BeginPopupModal(title, &linesModalOpen_,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleColor();
    if (shown) {
        const auto& all = lab::lineCatalog();
        const auto& groupNames = lab::lineGroups();
        const int groups = static_cast<int>(groupNames.size());
        const auto lineNamed = [&](std::string_view original) -> const lab::LineInfo* {
            const auto found = std::ranges::find(all, original, &lab::LineInfo::original);
            return found == all.end() ? nullptr : &*found;
        };
        const auto addedRow = [](unsigned number) { return "+" + std::to_string(number); };

        // ---- Opening: the lesson being played, and what he just said in it ----
        if (ImGui::IsWindowAppearing()) {
            editor = {};
            const auto recent = book.recent();
            std::string heard = recent.empty() ? std::string{} : recent.front();
            std::string anchor = heard;
            std::string row = heard;
            for (const auto& added : book.additions())
                if (added.words == heard) {
                    anchor = added.after;
                    row = addedRow(added.number);
                }
            const auto* said = lineNamed(anchor);
            using Page = lab::Session::Page;
            const bool onLabPage = !linesStandalone_ && menuPage_ == MenuPage::lab && mechanicsLab_.menu.page != Page::path;
            const int horse = groups - 1;
            if (progress.labRunning) editor.group = progress.labMechanic >= 0 ? progress.labMechanic : horse;
            else if (onLabPage) editor.group = mechanicsLab_.menu.page == Page::horse ? horse : static_cast<int>(mechanicsLab_.menu.mechanic);
            else editor.group = said ? said->group : 0;
            if (!said || (!progress.labRunning && said->group != editor.group)) {
                const auto first = std::ranges::find(all, editor.group, &lab::LineInfo::group);
                row = anchor = first == all.end() ? std::string{} : first->original;
            }
            editor.current = anchor;
            editor.focus = row;
            menu.sound = training::MenuSound::open;
        }
        menu.openPopup(popupId, ImGui::GetID("Done###lines_done"));
        menu.popupControls = true;

        const int escapeKey = ImGui::GetKeyIndex(ImGuiKey_Escape);
        const bool outsideClick = clickedOutsideDialog();
        const bool cancelled = outsideClick || (escapeKey >= 0 && ImGui::IsKeyPressed(escapeKey, false));
        // A click away from the box being typed in has to leave it first, or the button clicked would miss it.
        if (ImGui::IsMouseClicked(0) && !editor.active.empty()
            && !ImGui::IsMouseHoveringRect({linesBox_[0], linesBox_[1]}, {linesBox_[2], linesBox_[3]}, false))
            ImGui::ClearActiveID();

        // ---- Which lesson, or a search through all of them ----
        const bool searching = editor.search[0] != '\0';
        int turn = 0, turnTo = -1;
        menuHeading("Tutorial Editor", 25.f / ImGui::GetFontSize(), theme.text, 31.f, headings);
        {
            const auto at = ImGui::GetCursorScreenPos();
            const float wide = ImGui::GetContentRegionAvail().x;
            constexpr float step = 40.f, tall = 34.f, label = 250.f;
            if (menu.button("<###lines_back", {step, tall})) turn = -1;
            const std::string name = searching ? "Search results" : editor.group == -2 ? "Just Heard" : editor.group == -1 ? "Your Changes"
                : groupNames[static_cast<std::size_t>(editor.group)];
            const auto size = ImGui::CalcTextSize(name.c_str());
            ImGui::GetWindowDrawList()->AddText({at.x + step + (label - size.x) * .5f, at.y + (tall - size.y) * .5f},
                                                color(theme.text), name.c_str());
            ImGui::SetCursorScreenPos({at.x + step + label, at.y});
            if (menu.button(">###lines_next", {step, tall})) turn = 1;
            const float searchWide = std::min(280.f, wide - 2.f * step - label - 20.f);
            ImGui::SetCursorScreenPos({at.x + wide - searchWide, at.y + (tall - ImGui::GetFrameHeight()) * .5f});
            ImGui::SetNextItemWidth(searchWide);
            ImGui::InputTextWithHint("##lines_search", "Search all lines", editor.search.data(), editor.search.size());
            ImGui::SetCursorScreenPos({at.x, at.y + tall + 10.f});
        }

        // ---- The rows ----
        enum class Sort { line, step, name, note, summary };
        struct Row {
            std::string key;
            const lab::LineInfo* line = nullptr; // His line, or the one an added line follows.
            unsigned number = 0, behind = 0;     // An added line, and where a new one goes.
            bool isAdded = false, isNew = false, justSaid = false;
            std::string words;                   // What is stored for it.
            Sort sort = Sort::line;
            std::string anchor, step;            // What added lines follow, and the step the row is about.
            std::string label;                   // A heading's words.
            int mechanic = 0, place = 0, of = 0;
        };
        std::vector<Row> rows;
        {
            const auto additions = book.additions();
            const auto lowered = [](std::string words) {
                for (auto& c : words) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return words;
            };
            const auto wanted = lowered(editor.search.data());
            const auto has = [&](const std::string& words) { return lowered(words).find(wanted) != std::string::npos; };
            const auto changed = [&](const lab::LineInfo& line) {
                return book.saidFor(line.original) || book.marked(line.original)
                    || std::ranges::any_of(additions, [&](const auto& added) { return added.after == line.original; });
            };
            // Lines added behind `anchor`, and the one being written there.
            const auto follow = [&](const std::string& anchor, const lab::LineInfo* line) {
                const auto pending = [&](unsigned behind) {
                    if (editor.newAfter == anchor && editor.newBehind == behind)
                        rows.push_back({"+", line, 0, behind, true, true, false, {}, Sort::line, anchor});
                };
                pending(0);
                for (const auto& added : additions) {
                    if (added.after != anchor) continue;
                    rows.push_back({addedRow(added.number), line, added.number, 0, true, false, false, added.words, Sort::line, anchor});
                    pending(added.number);
                }
            };
            std::vector<const lab::LineInfo*> shownLines; // A line used by two steps is listed under the first.
            const auto addLine = [&](const lab::LineInfo* line, bool said) {
                if (!line || std::ranges::find(shownLines, line) != shownLines.end()) return;
                shownLines.push_back(line);
                rows.push_back({line->original, line, 0, 0, false, false, said || line->original == editor.current,
                                book.saidFor(line->original).value_or(line->original), Sort::line, line->original});
                follow(line->original, line);
            };
            const bool lesson = !searching && editor.group >= 0 && editor.group < static_cast<int>(lab::mechanicCount);
            // What he just said may be feedback or praise, which belong to every lesson. It goes on top.
            if (!searching && editor.group >= 0)
                if (const auto* line = lineNamed(editor.current); line && line->group != editor.group) addLine(line, true);
            if (searching) {
                for (const auto& line : all)
                    if (has(line.original) || has(book.saidFor(line.original).value_or(line.original))
                        || std::ranges::any_of(additions, [&](const auto& added) { return added.after == line.original && has(added.words); }))
                        addLine(&line, false);
            } else if (editor.group == -2) {
                for (const auto& original : book.recent()) addLine(lineNamed(original), false);
            } else if (lesson) {
                const int m = editor.group;
                addLine(lineNamed(lab::text::mechanics[static_cast<std::size_t>(m)].why), false);
                const auto drills = lab::drillsFor(static_cast<lab::Mechanic>(m));
                const auto order = book.steps(m);
                std::vector<std::string> own; // The lesson's steps in the wanted order, to tell which have moved.
                for (const auto& step : order)
                    if (step.starts_with("step/")) own.push_back(step);
                for (std::size_t at = 0; at < order.size(); ++at) {
                    const auto& step = order[at];
                    const bool fresh = !step.starts_with("step/");
                    const auto drill = std::ranges::find_if(drills, [&](lab::Drill d) { return lab::stepKey(d) == step; });
                    std::string label = std::to_string(at + 1) + ". ";
                    if (fresh) label += "New step";
                    else {
                        label += lab::text::step(*drill).title;
                        const auto was = drill - drills.begin();
                        if (std::ranges::find(own, step) - own.begin() != was) label += "  (was " + std::to_string(was + 1) + ")";
                        if (book.dropped(step)) label += "  (to remove)";
                    }
                    Row head;
                    head.key = step;
                    head.sort = Sort::step;
                    head.step = step;
                    head.label = label;
                    head.mechanic = m;
                    head.place = static_cast<int>(at);
                    head.of = static_cast<int>(order.size());
                    rows.push_back(head);
                    if (fresh) {
                        Row name = head;
                        name.key = "name:" + step;
                        name.sort = Sort::name;
                        name.words = book.stepName(step);
                        rows.push_back(name);
                    }
                    if (fresh || editor.noting == step || !book.note(step).empty()) {
                        Row note = head;
                        note.key = "note:" + step;
                        note.sort = Sort::note;
                        note.words = book.note(step);
                        rows.push_back(note);
                    }
                    if (fresh) follow(step, nullptr);
                    else {
                        const auto& words = lab::text::step(*drill);
                        for (const char* line : {words.intro[0], words.intro[1], words.yourTurn}) addLine(lineNamed(line), false);
                    }
                }
            } else {
                // Step changes are listed first, each a way to the lesson it is in.
                if (editor.group == -1)
                    for (int m = 0; m < static_cast<int>(lab::mechanicCount); ++m) {
                        std::string what;
                        const auto count = [&](int n, const char* one) {
                            if (n) what += (what.empty() ? "" : ", ") + std::to_string(n) + " " + one;
                        };
                        int fresh = 0, cut = 0, noted = 0;
                        for (const auto& step : book.steps(m)) {
                            fresh += !step.starts_with("step/");
                            cut += book.dropped(step);
                            noted += !book.note(step).empty();
                        }
                        count(fresh, "new");
                        count(cut, "to remove");
                        count(noted, noted == 1 ? "note" : "notes");
                        if (book.reordered(m)) what += what.empty() ? "new order" : ", new order";
                        if (what.empty()) continue;
                        Row row;
                        row.key = "summary:" + std::to_string(m);
                        row.sort = Sort::summary;
                        row.mechanic = m;
                        row.label = groupNames[static_cast<std::size_t>(m)] + " steps: " + what;
                        rows.push_back(row);
                    }
                for (const auto& line : all)
                    if (editor.group == -1 ? changed(line) : line.group == editor.group) addLine(&line, false);
            }
        }

        const auto typed = [](const training::WrappedText& draft) {
            std::string words = draft.text;
            std::ranges::replace(words, '\n', ' ');
            const auto from = words.find_first_not_of(' '), to = words.find_last_not_of(' ');
            return from == std::string::npos ? std::string{} : words.substr(from, to - from + 1);
        };
        const auto dropNew = [&] {
            editor.newAfter.clear();
            editor.newBehind = 0;
            editor.drafts.erase("+");
        };
        const auto commit = [&](const Row& row) {
            const auto words = typed(editor.drafts[row.key]);
            if (editor.problemRow == row.key) editor.problemRow.clear();
            if (row.isNew && words.empty()) { dropNew(); return; }
            if (words == row.words) return;
            if (row.sort == Sort::name || row.sort == Sort::note) {
                const std::size_t longest = row.sort == Sort::name ? 60 : lab::LineBook::longest;
                if (words.size() > longest) {
                    editor.problemRow = row.key;
                    editor.problem = "Not saved. Keep it under " + std::to_string(longest) + " characters.";
                    return;
                }
                if (row.sort == Sort::name) book.setStepName(row.step, words);
                else book.setNote(row.step, words);
                editor.savedAt = ImGui::GetTime();
                editor.confirmRestoreAll = false;
                menu.sound = training::MenuSound::accept;
                return;
            }
            if (row.isAdded && !row.isNew && words.empty()) { book.setAdded(row.number, {}); return; }
            const auto problem = words.empty() ? std::string("To cut a line, press Remove.")
                : lab::LineBook::problem(row.isAdded ? std::string_view{} : std::string_view{row.line->original}, words);
            if (!problem.empty()) {
                editor.problemRow = row.key;
                editor.problem = "Not saved. " + problem;
                return;
            }
            if (row.isNew) {
                const auto number = book.add(row.anchor, words, row.behind);
                editor.drafts[addedRow(number)] = editor.drafts["+"];
                dropNew();
            } else if (row.isAdded) book.setAdded(row.number, words);
            else book.set(row.line->original, words);
            editor.savedAt = ImGui::GetTime();
            editor.confirmRestoreAll = false;
            menu.sound = training::MenuSound::accept;
        };

        const float footer = 46.f;
        const float listTall = std::max(120.f, ImGui::GetContentRegionAvail().y - footer);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.panel);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.f, 10.f});
        ImGui::BeginChild("##sensei_rows", {0.f, listTall}, true);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        const float rowsScroll = menu.scroll(true);

        std::optional<std::pair<std::string, unsigned>> addRequest;
        std::optional<unsigned> deleteRequest;
        bool dropRequest = false; // The row still being written is thrown away, after its box is done with its words.
        bool entered = false;
        std::optional<std::pair<int, std::string>> stepAfter; // A new step, by mechanic, behind this one.
        std::optional<std::string> stepGone;
        std::optional<std::pair<std::string, int>> stepMove;
        int stepMechanic = 0;
        const float boxTall = 2.f * ImGui::GetFontSize() + 2.f * ImGui::GetStyle().FramePadding.y + 2.f;
        const ImVec4 wrong{.98f, .52f, .46f, 1.f};
        for (const auto& row : rows) {
            ImGui::PushID(row.key.c_str());
            if (row.sort == Sort::step || row.sort == Sort::summary) {
                const auto top = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x;
                constexpr float tall = 30.f;
                auto* dl = ImGui::GetWindowDrawList();
                const bool step = row.sort == Sort::step;
                const bool added = step && !row.step.starts_with("step/");
                const bool gone = step && book.dropped(row.step);
                struct Act { const char* label; float wide; bool on; };
                const std::array acts{
                    Act{"Note###note", 64.f, step && !added && book.note(row.step).empty()},
                    Act{"Add Line###add", 92.f, added},
                    Act{"Add Step###step", 92.f, step},
                    Act{"Up###up", 46.f, step && row.place > 0},
                    Act{"Down###down", 64.f, step && row.place + 1 < row.of},
                    Act{added ? "Delete###cut" : gone ? "Keep###cut" : "Remove###cut", 88.f, step},
                    Act{"Open###open", 72.f, !step},
                };
                float x = top.x + width;
                for (const auto& act : acts)
                    if (act.on) x -= act.wide + 6.f;
                x += 6.f;
                const float room = std::max(1.f, x - top.x - 10.f);
                if (step) dl->AddLine({top.x, top.y - 7.f}, {top.x + width, top.y - 7.f}, color(theme.secondary) & 0x40FFFFFF, 1.f);
                ImGui::PushClipRect({top.x, top.y}, {top.x + room, top.y + tall}, true);
                dl->AddText({top.x, top.y + (tall - ImGui::GetFontSize()) * .5f}, color(gone ? wrong : theme.text), row.label.c_str());
                ImGui::PopClipRect();
                for (std::size_t i = 0; i < acts.size(); ++i) {
                    if (!acts[i].on) continue;
                    ImGui::SetCursorScreenPos({x, top.y});
                    const bool pressed = menu.button(acts[i].label, {acts[i].wide, tall});
                    x += acts[i].wide + 6.f;
                    if (!pressed) continue;
                    editor.confirmRestoreAll = false;
                    stepMechanic = row.mechanic;
                    if (i == 0) {
                        editor.noting = row.step;
                        editor.focus = "note:" + row.step;
                        editor.focusFrames = 0;
                    } else if (i == 1) {
                        const auto additions = book.additions(); // Behind the last of the step's lines.
                        unsigned last = 0;
                        for (const auto& line : additions)
                            if (line.after == row.step) last = line.number;
                        addRequest = {row.step, last};
                    } else if (i == 2) stepAfter = {row.mechanic, row.step};
                    else if (i == 3) stepMove = {row.step, -1};
                    else if (i == 4) stepMove = {row.step, 1};
                    else if (i == 5) {
                        if (added) stepGone = row.step;
                        else book.drop(row.step, !gone);
                    } else turnTo = row.mechanic;
                }
                ImGui::SetCursorScreenPos({top.x, top.y + tall + 14.f});
                ImGui::PopID();
                continue;
            }
            const bool isLine = row.sort == Sort::line;
            auto [found, fresh] = editor.drafts.try_emplace(row.key);
            auto& draft = found->second;
            if (fresh) draft.text = row.words;
            bool undone = false; // Restore or Delete was pressed, so what is in the box is not to be saved.
            const bool hisLine = isLine && !row.isAdded;
            const bool marked = hisLine && book.marked(row.line->original);
            const bool edited = hisLine && row.words != row.line->original;
            const bool inLesson = row.line && row.line->id.starts_with("step/") && (row.line->id.ends_with("/0") || row.line->id.ends_with("/1"));

            std::string about = row.sort == Sort::name ? "Name of the new step"
                : row.sort == Sort::note ? "Note: what should change, or what the player should do here"
                : !row.isAdded ? row.line->about
                : !row.line ? "New line for this step."
                : inLesson ? "New line. He says it in the lesson, after the one above." : "New line. Saved for his script.";
            if (row.justSaid) about = "Just said  |  " + about;
            std::string note;
            ImVec4 noteInk = theme.secondary;
            if (editor.problemRow == row.key) { note = editor.problem; noteInk = wrong; }
            else if (marked) { note = "Marked to remove. He still says it until it is cut from his script."; noteInk = wrong; }
            else if (edited) note = "Was: " + row.line->original;

            const auto top = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            constexpr float header = 30.f;
            const float noteTall = note.empty() ? 0.f : ImGui::CalcTextSize(note.c_str(), nullptr, false, width).y + 4.f;
            const float height = header + 4.f + boxTall + noteTall;
            if (editor.focus == row.key && editor.focusFrames == 0) ImGui::SetScrollHereY(.2f);
            // A broad search lists every line, so rows out of sight are only measured. The D-pad needs them all.
            if (rows.size() > 60 && !menu.controller() && editor.focus != row.key && editor.active != row.key
                && !ImGui::IsRectVisible(top, {top.x + width, top.y + height})) {
                ImGui::Dummy({width, height});
                ImGui::SetCursorScreenPos({top.x, top.y + height + 14.f});
                ImGui::PopID();
                continue;
            }
            auto* dl = ImGui::GetWindowDrawList();
            if (row.justSaid)
                dl->AddRectFilled({top.x - 8.f, top.y - 5.f}, {top.x + width + 8.f, top.y + height + 5.f},
                                  color(cardTint(theme, .22f)), cornerRounding(theme, 8.f));

            // His part of the row: where the line is heard, and what can be done with it.
            {
                struct Act { const char* label; float wide; bool on; };
                const std::array acts{
                    Act{"Play###play", 64.f, isLine && ascend::media::senseiSpeaks},
                    Act{"Add Line###add", 92.f, isLine && !row.isNew},
                    Act{"Restore###restore", 84.f, edited},
                    Act{row.isAdded ? "Delete###cut" : marked ? "Keep###cut" : "Remove###cut", 88.f, isLine},
                };
                float x = top.x + width;
                for (const auto& act : acts)
                    if (act.on) x -= act.wide + 6.f;
                x += 6.f;
                const float room = std::max(1.f, x - top.x - 10.f);
                ImGui::PushClipRect({top.x, top.y}, {top.x + room, top.y + header}, true);
                dl->AddText({top.x, top.y + (header - ImGui::GetFontSize()) * .5f},
                            color(row.justSaid ? theme.accent : theme.secondary), about.c_str());
                ImGui::PopClipRect();
                for (std::size_t i = 0; i < acts.size(); ++i) {
                    if (!acts[i].on) continue;
                    ImGui::SetCursorScreenPos({x, top.y});
                    const bool selected = i == 3 && marked;
                    if (selected) {
                        ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
                        ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
                    }
                    const bool pressed = menu.button(acts[i].label, {acts[i].wide, header});
                    if (selected) ImGui::PopStyleColor(2);
                    x += acts[i].wide + 6.f;
                    if (!pressed) continue;
                    if (i == 0) {
                        const float volume = std::max(settings.senseiVolume, 20) / 100.f; // Asked for, so heard even when he is off.
                        const auto words = typed(draft);
                        const auto recording = row.isAdded ? std::string{}
                            : lab::text::voiced(row.line->spoken.empty() ? row.line->original : row.line->spoken);
                        if (!row.isAdded && words == row.line->original && senseiVoice_.pack().has(recording))
                            senseiVoice_.record(recording, volume);
                        else senseiVoice_.speak(lab::text::voiced(lab::withNumber(words, sample)), volume);
                    } else if (i == 1) {
                        addRequest = {row.anchor, row.number};
                    } else if (i == 2) {
                        book.restore(row.line->original);
                        draft.text = row.line->original;
                        undone = true;
                        if (editor.problemRow == row.key) editor.problemRow.clear();
                        senseiVoice_.hush();
                    } else if (row.isNew) {
                        dropRequest = undone = true;
                    } else if (row.isAdded) {
                        deleteRequest = row.number;
                        undone = true;
                    } else book.mark(row.line->original, !marked);
                }
            }

            // The words.
            ImGui::SetCursorScreenPos({top.x, top.y + header + 4.f});
            if (editor.focus == row.key) {
                // The B that opened this must be up again, or it is typed over the line.
                if (editor.focusFrames++ > 0 && !(GetAsyncKeyState('B') & 0x8000)) {
                    if (!menu.controller()) {
                        ImGui::GetIO().InputQueueCharacters.resize(0);
                        ImGui::SetKeyboardFocusHere();
                        editor.select = row.key; // Typing replaces the line; an arrow key keeps it to add to.
                    }
                    editor.focus.clear();
                    editor.focusFrames = 0;
                }
            }
            const auto box = ImGui::GetID("##words");
            bool selectWords = editor.select == row.key;
            const bool submit = wrappedInput("##words", draft, {width, boxTall},
                row.sort == Sort::name ? "Name it" : row.sort == Sort::note ? "Write a note"
                    : row.isAdded ? "Type the new line" : "Type what he should say instead", &selectWords);
            if (editor.select == row.key && !selectWords) editor.select.clear();
            const auto boxMin = ImGui::GetItemRectMin(), boxMax = ImGui::GetItemRectMax();
            // Struck through, line by line as the box wraps them.
            if (marked) {
                const auto pad = ImGui::GetStyle().FramePadding;
                std::string_view rest = draft.shown;
                for (float y = boxMin.y + pad.y + ImGui::GetFontSize() * .55f; !rest.empty() && y < boxMax.y; y += ImGui::GetFontSize()) {
                    const auto end = rest.find('\n');
                    const auto part = rest.substr(0, end);
                    const float wide = ImGui::CalcTextSize(part.data(), part.data() + part.size()).x;
                    dl->AddLine({boxMin.x + pad.x, y}, {boxMin.x + pad.x + wide, y}, color(wrong), 1.5f);
                    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
                }
            }
            const bool typing = ImGui::GetActiveID() == box && !submit;
            if (cancelled) {
                draft.text = row.words;
            } else if (submit) {
                entered = true;
                commit(row);
            } else if (!typing && !undone && !ImGui::IsMouseDown(0) && editor.problemRow != row.key && typed(draft) != row.words) {
                commit(row);
            }
            if (typing) {
                editor.active = row.key;
                if (editor.problemRow == row.key) editor.problemRow.clear(); // Being fixed.
                linesBox_ = {boxMin.x, boxMin.y, boxMax.x, boxMax.y};
            } else if (editor.active == row.key) editor.active.clear();
            if (!note.empty()) {
                ImGui::SetCursorScreenPos({top.x, boxMax.y + 4.f});
                ImGui::PushTextWrapPos(0.f);
                ImGui::PushStyleColor(ImGuiCol_Text, noteInk);
                ImGui::TextUnformatted(note.c_str());
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
            }
            ImGui::SetCursorScreenPos({top.x, top.y + height + 14.f});
            ImGui::PopID();
        }
        if (rows.empty()) ImGui::TextDisabled("%s", searching ? "No line has those words."
            : editor.group == -2 ? "Nothing yet. Play a lesson and what he says shows up here." : "Nothing changed yet.");
        if (dropRequest) dropNew();
        if (stepMove) book.moveStep(stepMechanic, stepMove->first, stepMove->second);
        if (stepGone) {
            dropNew();
            book.removeStep(*stepGone);
        }
        if (stepAfter) {
            editor.focus = "name:" + book.addStep(stepAfter->first, stepAfter->second);
            editor.focusFrames = 0;
        }
        if (deleteRequest) book.setAdded(*deleteRequest, {});
        if (addRequest) {
            dropNew();
            editor.newAfter = addRequest->first;
            editor.newBehind = addRequest->second;
            editor.focus = "+";
            editor.focusFrames = 0;
        }
        ImGui::Dummy({1.f, 1.f});
        if (turn || turnTo >= 0) {
            editor.group = turnTo >= 0 ? turnTo : (editor.group + 2 + turn + groups + 2) % (groups + 2) - 2;
            editor.noting.clear();
            editor.search = {};
            editor.focus.clear();
            editor.confirmRestoreAll = false;
            dropNew();
            ImGui::SetScrollY(0.f);
        }
        menu.anchorScrolledFocus(rowsScroll, true);
        ImGui::EndChild();

        // ---- Footer ----
        const auto at = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        constexpr float tall = 34.f, doneWide = 100.f;
        const auto changes = book.changes();
        const std::string undo = editor.confirmRestoreAll ? "Press Again to Undo All " + std::to_string(changes)
                                                          : "Undo All (" + std::to_string(changes) + ")";
        const float undoWide = changes ? ImGui::CalcTextSize(undo.c_str()).x + 30.f : 0.f;
        const bool saveFailed = !book.saved();
        const std::string status = saveFailed ? "Could not save the file, so this only lasts until you close the game."
            : book.damaged() ? "Some saved lines could not be read. The old file is kept as a .bak copy."
            : senseiVoice_.speechFailed() ? "Windows has no speech voice here, so changed lines are subtitles only."
            : "Line changes apply now. Step changes are saved as requests.";
        const float retryWide = saveFailed ? 150.f : 0.f;
        constexpr float arrowWide = 40.f, arrowsWide = 2.f * arrowWide + 6.f;
        const float arrowsAt = at.x + wide - doneWide - (changes ? undoWide + 8.f : 0.f) - arrowsWide - 8.f;
        const float room = std::max(1.f, arrowsAt - at.x - retryWide - 16.f);
        const float statusTall = ImGui::CalcTextSize(status.c_str(), nullptr, false, room).y;
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {at.x, at.y + std::max(0.f, (tall - statusTall) * .5f)},
            color(saveFailed ? wrong : theme.secondary), status.c_str(), nullptr, room);
        if (saveFailed) {
            ImGui::SetCursorScreenPos({arrowsAt - retryWide - 8.f, at.y});
            if (menu.button("Try Saving Again###lines_retry", {retryWide, tall})) book.retry();
        }
        if (changes) {
            ImGui::SetCursorScreenPos({at.x + wide - doneWide - undoWide - 8.f, at.y});
            if (menu.button((undo + "###lines_undo_all").c_str(), {undoWide, tall})) {
                if (std::exchange(editor.confirmRestoreAll, !editor.confirmRestoreAll)) {
                    book.restoreAll();
                    editor.drafts.clear();
                    editor.active.clear();
                    senseiVoice_.hush();
                }
            }
        }
        // Undo and redo, one change at a time.
        for (const bool forward : {false, true}) {
            const ImVec2 min{arrowsAt + (forward ? arrowWide + 6.f : 0.f), at.y};
            const bool can = forward ? book.canRedo() : book.canUndo();
            ImGui::SetCursorScreenPos(min);
            const bool pressed = menu.button(forward ? "###lines_redo" : "###lines_undo", {arrowWide, tall});
            const ImU32 ink = color(can ? theme.text : blend(theme.panel, theme.text, .28f));
            const float way = forward ? 1.f : -1.f, x = min.x + arrowWide * .5f, y = min.y + tall * .5f;
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddLine({x - 8.f, y}, {x + 8.f, y}, ink, 2.f);
            draw->AddLine({x + 8.f * way, y}, {x + 2.f * way, y - 6.f}, ink, 2.f);
            draw->AddLine({x + 8.f * way, y}, {x + 2.f * way, y + 6.f}, ink, 2.f);
            if (pressed && can) {
                if (forward) book.redo();
                else book.undo();
                editor.drafts.clear();
                editor.active.clear();
                editor.confirmRestoreAll = false;
                senseiVoice_.hush();
            }
        }
        ImGui::SetCursorScreenPos({at.x + wide - doneWide, at.y});
        const bool done = menu.actionButton("Done", "###lines_done", {doneWide, tall}, 12, training::MenuSound::back, false)
            || menu.input(training::menuBack);
        // A second Enter, with nothing left to type, closes it. One press can arrive twice, a frame apart.
        const bool enterCloses = !entered && editor.active.empty() && ImGui::GetActiveID() == 0 && (events & training::menuEnter)
            && editor.savedAt >= 0. && ImGui::GetTime() - editor.savedAt > .25;
        if (done || enterCloses || outsideClick) {
            menu.sound = training::MenuSound::back;
            linesModalOpen_ = false;
            if (std::exchange(linesStandalone_, false)) open = false;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }
    mechanicsLab_.editingLines = linesModalOpen_;
}
