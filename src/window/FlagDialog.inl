// Render: the flag shot dialog. Included by TrainingWindow.cpp.

        if (flagModalOpen_) {
            ImGui::OpenPopup("Flag Shot##modal");
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(680.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        }
        const auto flagPopupId = ImGui::GetID("Flag Shot##modal");
        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg,
                              {0.02f, 0.03f, 0.06f, flagStandalone_ ? 0.f : .66f});
        const bool showFlags = ImGui::BeginPopupModal("Flag Shot##modal", &flagModalOpen_,
                                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleColor();
        if (showFlags) {
            if (ImGui::IsWindowAppearing()) {
                LoadFlags();
                flagEditing_.reset();
                previousFlagsTab_ = false;
                menu.sound = training::MenuSound::open;
            }
            menu.openPopup(flagPopupId, ImGui::GetID("Bad Spawn"));
            menu.popupControls = true;
            menuHeading(flagEditing_ ? "Edit Flag" : "Flag Shot", 25.f / ImGui::GetFontSize(), theme.text, 31.f, headings);
            const float flagContentWidth = ImGui::GetContentRegionAvail().x;
            const auto describe = [](const std::string& mode, const std::string& tier, int shot, bool mirrored) {
                return mode + "  |  " + tier + "  |  Shot " + std::to_string(shot) + (mirrored ? " (Mirrored)" : "");
            };
            constexpr std::array tagLabels{
                "Bad Spawn", "Weird Bounce", "Unreachable", "Bot Laggy",
                "Wrong Angle", "Too Easy", "Too Hard", "Barrier Issue",
                "Low Boost", "Too Close", "Needs Speed", "Wrong Drill",
                "Rolls Away", "Too Far", "Early Reset", "Bot Invisible",
                "Less Variance", "Bot Gives Up", "Bot Bad Timing", "Bot Misses Ball"
            };
            const auto selectedTags = [&] {
                std::vector<std::string> tags;
                for (std::size_t i = 0; i < tagLabels.size(); ++i)
                    if (flagTagState_[i]) tags.emplace_back(tagLabels[i]);
                return tags;
            };
            const auto closeFlags = [&] {
                flagModalOpen_ = false;
                if (flagStandalone_) { flagStandalone_ = false; open = false; }
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            };
            if (!flagEditing_) {
                const auto previous = "Previous  " + std::to_string(std::ranges::count_if(savedFlags_, [](const auto& flag) {
                    return flag.entry.has_value(); })) + "###flags_previous";
                const std::array flagTabs{"This shot###flags_new", previous.c_str()};
                int tab = previousFlagsTab_ ? 1 : 0;
                if (choiceButtons(menu, flagTabs.data(), 2, tab, theme, std::min(340.f, flagContentWidth))) previousFlagsTab_ = tab == 1;
            }
            const bool outsideClick = clickedOutsideDialog();
            if (previousFlagsTab_ && !flagEditing_) {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.panel);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.f, 8.f});
                ImGui::BeginChild("##saved_flags", {0.f, std::clamp(display.y - 290.f, 140.f, 420.f)}, true);
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
                const float flagsScroll = menu.scroll(true);
                std::optional<std::size_t> deleteFlag;
                bool anyFlag = false;
                for (std::size_t i = savedFlags_.size(); i-- > 0;) {
                    if (!savedFlags_[i].entry) continue;
                    const auto& flag = *savedFlags_[i].entry;
                    if (std::exchange(anyFlag, true)) ImGui::Separator();
                    ImGui::PushID(static_cast<int>(i));
                    const auto rowTop = ImGui::GetCursorScreenPos();
                    const float rowRight = rowTop.x + ImGui::GetContentRegionAvail().x;
                    constexpr float actions = 94.f;
                    const float width = std::max(1.f, rowRight - rowTop.x - actions - 16.f);
                    std::string tags;
                    for (const auto& tag : flag.tags) tags += (tags.empty() ? "" : ", ") + tag;
                    ImGui::BeginGroup();
                    ImGui::AlignTextToFramePadding();
                    paintTrainingNote(describe(flag.mode, flag.tier, flag.shotNumber, flag.mirrored), theme.secondary, width);
                    if (!tags.empty()) paintTrainingNote(tags, theme.accent, width);
                    if (!flag.description.empty()) paintTrainingNote(flag.description, theme.text, width);
                    ImGui::EndGroup();
                    const float rowBottom = std::max(rowTop.y + 30.f, ImGui::GetItemRectMax().y);
                    ImGui::SetCursorScreenPos({rowRight - actions, rowTop.y});
                    if (menu.button("Edit", {58.f, 30.f})) {
                        flagEditing_ = i;
                        flagNote_.text = flag.description;
                        for (std::size_t t = 0; t < tagLabels.size(); ++t)
                            flagTagState_[t] = std::ranges::find(flag.tags, tagLabels[t]) != flag.tags.end();
                    }
                    ImGui::SameLine(0.f, 6.f);
                    if (menu.button("##delete_flag", {30.f, 30.f}, training::MenuSound::accept, true)) deleteFlag = i;
                    drawTrash(ImGui::GetItemRectMin(), color(theme.secondary));
                    ImGui::SetCursorScreenPos({rowTop.x, rowBottom + 6.f});
                    ImGui::PopID();
                }
                if (!anyFlag) ImGui::TextDisabled("%s", "No flags.");
                if (deleteFlag) {
                    const auto before = savedFlags_;
                    savedFlags_.erase(savedFlags_.begin() + *deleteFlag);
                    if (!SaveFlags()) savedFlags_ = before;
                }
                menu.anchorScrolledFocus(flagsScroll, true);
                ImGui::EndChild();
                if (!flagsError_.empty()) ImGui::TextWrapped("%s", flagsError_.c_str());
                ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 100.f);
                if (menu.actionButton("Close", "##flag_cancel", {100, 34}, 12, training::MenuSound::back, false)
                    || menu.input(training::menuBack) || outsideClick) {
                    menu.sound = training::MenuSound::back;
                    closeFlags();
                }
            } else {
                if (flagEditing_) {
                    const auto& flag = *savedFlags_[*flagEditing_].entry;
                    ImGui::TextUnformatted(describe(flag.mode, flag.tier, flag.shotNumber, flag.mirrored).c_str());
                } else {
                    ImGui::TextUnformatted(describe(progress.activeModeLabel, progress.activeTierLabel,
                                                    progress.activeShotNumber, progress.activeMirrored).c_str());
                    if (!progress.activeTrialReason.empty()) ImGui::TextWrapped("%s", progress.activeTrialReason.c_str());
                }
                ImGui::Spacing();
                const int tagColumns = flagContentWidth >= 450.f ? 4 : 2;
                const float tagWidth = (flagContentWidth - (tagColumns - 1) * ImGui::GetStyle().ItemSpacing.x) / tagColumns;
                for (std::size_t i = 0; i < tagLabels.size(); ++i) {
                    if (i % tagColumns != 0) ImGui::SameLine();
                    const bool selected = flagTagState_[i];
                    if (selected) {
                        ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
                        ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
                    }
                    if (menu.button(tagLabels[i], {tagWidth, 32})) flagTagState_[i] = !flagTagState_[i];
                    if (selected) ImGui::PopStyleColor(2);
                }
                ImGui::Spacing();
                const bool submitFlag = wrappedInput("##flag_note", flagNote_, {-1.f, 112.f}, "What's wrong? (optional)");
                if (!flagsError_.empty()) ImGui::TextWrapped("%s", flagsError_.c_str());
                ImGui::Spacing();
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + flagContentWidth - 242.f);
                const bool cancel = menu.actionButton("Cancel", "##flag_cancel", {100, 34}, 12, training::MenuSound::back, false)
                    || menu.input(training::menuBack);
                ImGui::SameLine();
                const bool submit = menu.actionButton(flagEditing_ ? "Save Flag" : "Submit Flag", "##flag_submit", {130, 34}, 14,
                                                      training::MenuSound::accept, flagEditing_.has_value() || progress.canFlag, 0.f, training::menuPlay)
                    || submitFlag || (events & training::menuEnter);
                const auto leaveEditor = [&] {
                    flagEditing_.reset();
                    flagTagState_.fill(false);
                    flagNote_.text.clear();
                };
                if (outsideClick || (cancel && !flagEditing_)) {
                    menu.sound = training::MenuSound::back;
                    closeFlags();
                } else if (cancel) {
                    menu.sound = training::MenuSound::back;
                    leaveEditor();
                } else if (submit && flagEditing_) {
                    const auto before = savedFlags_;
                    auto& flag = savedFlags_[*flagEditing_];
                    // A tag this version doesn't offer stays.
                    auto tags = selectedTags();
                    for (const auto& tag : flag.entry->tags)
                        if (std::ranges::find(tagLabels, tag) == tagLabels.end()) tags.push_back(tag);
                    flag.entry->tags = std::move(tags);
                    flag.entry->description = flagNote_.text;
                    flag.line = training::formatShotFlagJson(*flag.entry);
                    if (SaveFlags()) leaveEditor();
                    else savedFlags_ = before;
                    menu.sound = training::MenuSound::accept;
                } else if (submit && progress.canFlag) {
                    std::lock_guard lock(uiMutex_);
                    pendingFlag_ = PendingFlag{selectedTags(), flagNote_.text};
                    menu.sound = training::MenuSound::accept;
                    closeFlags();
                }
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
