// Render: the training notes dialog. Included by TrainingWindow.cpp.

        if (!training::developerFeaturesEnabled()) ideasModalOpen_ = notesStandalone_ = false;
        if (ideasModalOpen_) {
            ImGui::OpenPopup("Training Notes");
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(680.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        }
        const auto notesPopupId = ImGui::GetID("Training Notes");
        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg,
                              {0.02f, 0.03f, 0.06f, notesStandalone_ ? 0.f : .66f});
        const bool showNotes = ImGui::BeginPopupModal("Training Notes", &ideasModalOpen_,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleColor();
        if (showNotes) {
            const bool outsideClick = clickedOutsideDialog();
            if (ImGui::IsWindowAppearing()) {
                ImGui::GetIO().ClearInputCharacters();
                // Reread every time: notes completed outside the game must not be overwritten.
                trainingNotesLoaded_ = false;
                trainingNotes_.clear();
                LoadTrainingNotes();
                noteEditing_.reset();
                // Where the user was when they started writing, so the note needs no explanation.
                std::string session;
                if (progress.labRunning) session = "Mechanics Lab / " + progress.labStep;
                else if (progress.benchmarkRunning) session = "Benchmark " + progress.benchmarkStep;
                else {
                    if (progress.warmupActive)
                        session = "Warmup " + std::to_string(progress.warmupIndex + 1) + "/"
                            + std::to_string(progress.warmupTotal);
                    else if (progress.dailyActive) session = "Daily Challenge";
                    const auto mode = !progress.activeModeLabel.empty() ? progress.activeModeLabel
                        : progress.warmupActive ? progress.warmupCurrentLabel : std::string{};
                    if (!mode.empty()) session += (session.empty() ? "" : " / ") + mode;
                }
                if (!session.empty() && !progress.labRunning) {
                    if (progress.activeModeLabel != "Freeplay" && !progress.activeModeLabel.empty()) {
                        if (!progress.activeTierLabel.empty()) session += " / " + progress.activeTierLabel;
                        if (progress.activeShotNumber > 0) session += " / shot " + std::to_string(progress.activeShotNumber);
                        if (progress.activeMirrored) session += " (mirrored)";
                    }
                }
                std::string page;
                if (progress.summaryReady) page = "Run summary (" + std::string(progress.applied.title()) + ")";
                else if (!notesStandalone_) {
                    switch (menuPage_) {
                    case MenuPage::home: page = "Home"; break;
                    case MenuPage::shooting: page = settings.exercise == training::Exercise::striker
                        ? "Striker" : std::string(settings.title()); break;
                    case MenuPage::defense: page = "Defense"; break;
                    case MenuPage::groundGame: page = "Ground Game"; break;
                    case MenuPage::matchFlow: page = "Offense"; break;
                    case MenuPage::warmup: page = warmupBuilderOpen_ ? "Warmup builder"
                        : "Warmup"; break;
                    case MenuPage::daily: page = "Daily Challenge"; break;
                    case MenuPage::freeplay: page = "Freeplay"; break;
                    case MenuPage::rings: page = "Rings"; break;
                    case MenuPage::botMatch: page = "Bot Matches"; break;
                    case MenuPage::aim: page = "Aim Trainer"; break;
                    case MenuPage::freestyle: page = "Freestyle"; break;
                    case MenuPage::workshop: page = "Workshop"; break;
                    case MenuPage::settings: page = "Settings"; break;
                    case MenuPage::stats: page = "Stats"; break;
                    case MenuPage::benchmark: page = benchmarkView_ == BenchmarkView::summary ? "Benchmark summary"
                        : benchmarkView_ == BenchmarkView::plan ? "Benchmark builder"
                        : benchmarkView_ == BenchmarkView::progress ? "Benchmark stats"
                        : benchmarkView_ == BenchmarkView::history ? "Benchmark history" : "The Benchmark"; break;
                    case MenuPage::lab: page = "Mechanics Lab"; break;
                    }
                    page += " menu";
                }
                noteOrigin_ = page.empty() ? session : session.empty() ? page : page + ", during " + session;
                if (noteOrigin_.empty()) noteOrigin_ = "Notes shortcut, no drill running";
                menu.sound = training::MenuSound::open;
            }
            menu.openPopup(notesPopupId, ImGui::GetID("#####notes_back"));
            menu.popupControls = true;
            menuHeading("Notes", 26.f / ImGui::GetFontSize(), theme.text, 32.f, headings);
            std::array<int, 3> kindCounts{};
            for (const auto& note : trainingNotes_) ++kindCounts[static_cast<int>(note.kind)];
            std::array<std::string, 3> tabText;
            for (int k = 0; k < 3; ++k)
                tabText[k] = std::string(noteKindNames[k]) + "  " + std::to_string(kindCounts[k]) + "###notes_tab_" + noteKindWords[k];
            const std::array noteTabs{tabText[0].c_str(), tabText[1].c_str(), tabText[2].c_str()};
            choiceButtons(menu, noteTabs.data(), 3, notesTab_, theme, std::min(520.f, ImGui::GetContentRegionAvail().x));
            const auto shownKind = static_cast<NoteKind>(notesTab_);
            const auto openEditor = [&](std::size_t i) {
                noteEditing_ = i;
                ideaNote_.text = trainingNotes_[i].text;
                noteSavedThisOpen_ = false;
                focusNote_ = true;
            };
            std::vector<std::size_t> noteOrder;
            for (std::size_t i = trainingNotes_.size(); i-- > 0;)
                if (trainingNotes_[i].kind == shownKind) noteOrder.push_back(i);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.panel);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.f, 8.f});
            // One height for every tab, so the box below never moves.
            ImGui::BeginChild("##saved_notes", {0.f, std::clamp(display.y - 490.f, 96.f, 340.f)}, true);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
            const float notesScroll = menu.scroll(true);
            if (noteOrder.empty() && trainingNotesLoaded_)
                ImGui::TextDisabled("%s", shownKind == NoteKind::fix ? "Nothing to fix." : shownKind == NoteKind::implement
                    ? "Nothing to implement." : "No unfinished ideas.");
            std::optional<std::size_t> deleteNote;
            for (std::size_t row = 0; row < noteOrder.size(); ++row) {
                const auto i = noteOrder[row];
                auto& note = trainingNotes_[i];
                ImGui::PushID(static_cast<int>(i));
                const auto rowTop = ImGui::GetCursorScreenPos();
                const float rowRight = rowTop.x + ImGui::GetContentRegionAvail().x;
                constexpr float editWidth = 58.f, implementWidth = 104.f, trashWidth = 30.f, checkWidth = 34.f, gap = 6.f;
                const bool promotes = note.kind == NoteKind::unfinished;
                const float actions = checkWidth + gap + editWidth + gap + trashWidth + (promotes ? implementWidth + gap : 0.f);
                ImGui::BeginGroup();
                ImGui::AlignTextToFramePadding();
                const float noteWidth = std::max(1.f, rowRight - rowTop.x - actions - 16.f);
                auto noteInk = noteEditing_ == i ? theme.accent : theme.text;
                if (note.done) noteInk.w *= .55f;
                paintTrainingNote(note.text, noteInk, noteWidth, note.done);
                if (!note.origin.empty()) {
                    const float fontScale = ImGui::GetCurrentWindow()->FontWindowScale;
                    ImGui::SetWindowFontScale(fontScale * (theme.board ? .95f : .84f));
                    auto quiet = theme.secondary;
                    quiet.w *= .78f;
                    paintTrainingNote(note.origin, quiet, noteWidth);
                    ImGui::SetWindowFontScale(fontScale);
                }
                ImGui::EndGroup();
                const float rowBottom = std::max(rowTop.y + 30.f, ImGui::GetItemRectMax().y);
                ImGui::SetCursorScreenPos({rowRight - actions, rowTop.y});
                if (promotes) {
                    if (menu.button("Implement", {implementWidth, 30.f})) {
                        note.kind = NoteKind::implement;
                        if (!SaveTrainingNotes()) note.kind = NoteKind::unfinished;
                        else if (noteEditing_ == i) notesTab_ = static_cast<int>(NoteKind::implement);
                    }
                    ImGui::SameLine(0.f, gap);
                }
                if (menu.button("##done_note", {checkWidth, 30.f}, training::MenuSound::accept, true)) {
                    note.done = !note.done;
                    if (!SaveTrainingNotes()) note.done = !note.done;
                }
                {
                    const auto box = ImGui::GetItemRectMin();
                    auto* draw = ImGui::GetWindowDrawList();
                    const ImVec2 low{box.x + 9.f, box.y + 7.f}, high{box.x + checkWidth - 9.f, box.y + 23.f};
                    if (note.done) {
                        draw->AddRectFilled(low, high, color(theme.accent), 2.f);
                        const auto ink = color(selectedInk(theme));
                        draw->AddLine({low.x + 3.f, low.y + 8.f}, {low.x + 6.5f, low.y + 11.f}, ink, 2.f);
                        draw->AddLine({low.x + 6.5f, low.y + 11.f}, {high.x - 2.5f, low.y + 4.f}, ink, 2.f);
                    } else draw->AddRect(low, high, color(theme.secondary), 2.f, 0, 1.5f);
                }
                ImGui::SameLine(0.f, gap);
                if (menu.button("Edit", {editWidth, 30.f})) openEditor(i);
                ImGui::SameLine(0.f, gap);
                if (menu.button("##delete_note", {trashWidth, 30.f}, training::MenuSound::accept, true)) deleteNote = i;
                drawTrash(ImGui::GetItemRectMin(), color(theme.secondary));
                ImGui::SetCursorScreenPos({rowTop.x, rowBottom + 6.f});
                ImGui::PopID();
                if (row + 1 < noteOrder.size()) ImGui::Separator();
            }
            if (deleteNote) {
                auto removed = trainingNotes_[*deleteNote];
                trainingNotes_.erase(trainingNotes_.begin() + *deleteNote);
                if (!SaveTrainingNotes()) trainingNotes_.insert(trainingNotes_.begin() + *deleteNote, std::move(removed));
                else if (noteEditing_ == deleteNote) {
                    noteEditing_.reset();
                    ideaNote_.text.clear();
                } else if (noteEditing_ && *noteEditing_ > *deleteNote) --*noteEditing_;
            }
            menu.anchorScrolledFocus(notesScroll, true);
            ImGui::EndChild();
            ImGui::TextUnformatted(noteEditing_ ? "Edit note" : "New note");
            if (std::exchange(focusNote_, false) && !menu.controller()) ImGui::SetKeyboardFocusHere();
            auto& cursorBlink = ImGui::GetIO().ConfigInputTextCursorBlink;
            const bool wasBlinking = std::exchange(cursorBlink, false);
            const bool submitNote = wrappedInput("##new_note", ideaNote_, {-1.f, 112.f}, "Enter saves, Shift+Enter starts a new line");
            cursorBlink = wasBlinking;
            if (!trainingNotesError_.empty()) ImGui::TextWrapped("%s", trainingNotesError_.c_str());
            ImGui::Separator();
            // A note is saved as the tab that is open. Saving an edit from another tab moves it there.
            ImGui::Dummy({0.f, 36.f});
            if (noteSavedThisOpen_ && ImGui::GetTime() - noteSavedAt_ < 2.5) {
                ImGui::SameLine(0.f, 0.f);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme.accent, "Saved");
            }
            const std::string_view draft{ideaNote_.text};
            const auto first = draft.find_first_not_of(" \t\r\n");
            const bool canSave = trainingNotesLoaded_ && first != std::string_view::npos;
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 116.f - 92.f - ImGui::GetStyle().ItemSpacing.x);
            if (!canSave) {
                ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .55f);
            }
            if (canSave) {
                ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
                ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
            }
            const bool saveNote = menu.actionButton("Save Note", "Save Note", {116.f, 36.f}, 14, training::MenuSound::accept,
                                                    canSave, 0.f, training::menuPlay)
                || (canSave && (submitNote || (events & training::menuEnter)));
            if (saveNote && !outsideClick) {
                const auto last = draft.find_last_not_of(" \t\r\n");
                std::string text(draft.substr(first, last - first + 1));
                std::erase(text, '\0');
                const auto before = trainingNotes_;
                if (noteEditing_) {
                    trainingNotes_[*noteEditing_].text = std::move(text);
                    trainingNotes_[*noteEditing_].kind = static_cast<NoteKind>(notesTab_);
                } else trainingNotes_.push_back({static_cast<NoteKind>(notesTab_), std::move(text), noteOrigin_});
                if (SaveTrainingNotes()) {
                    ideaNote_.text.clear();
                    noteEditing_.reset();
                    noteSavedThisOpen_ = true;
                    noteSavedAt_ = ImGui::GetTime();
                    menu.sound = training::MenuSound::accept;
                }
                else trainingNotes_ = before;
            }
            if (canSave) ImGui::PopStyleColor(2);
            else {
                ImGui::PopStyleVar();
                ImGui::PopItemFlag();
            }
            ImGui::SameLine();
            const bool back = menu.actionButton(noteSavedThisOpen_ && !noteEditing_ ? "Done" : "Cancel", "##notes_back", {92.f, 36.f}, 12,
                                                training::MenuSound::back, false) || menu.input(training::menuBack);
            // One press can arrive twice, a frame apart, so the one that saved the note never also closes.
            const bool enterCloses = noteSavedThisOpen_ && !noteEditing_ && first == std::string_view::npos && !saveNote
                && (submitNote || (events & training::menuEnter)) && ImGui::GetTime() - noteSavedAt_ > .25;
            if (back && noteEditing_) { // Leaves the note as it was.
                noteEditing_.reset();
                ideaNote_.text.clear();
                menu.sound = training::MenuSound::back;
            } else if (back || enterCloses || outsideClick) {
                menu.sound = training::MenuSound::back;
                ideasModalOpen_ = false;
                if (std::exchange(notesStandalone_, false)) open = false;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
