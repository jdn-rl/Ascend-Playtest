// Render: the project checklist dialog. Included by TrainingWindow.cpp.

        if (!training::developerFeaturesEnabled()) checklistOpen_ = checklistStandalone_ = false;
        if (checklistOpen_) {
            ImGui::OpenPopup(checklistPopup);
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(620.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        }
        const auto checklistPopupId = ImGui::GetID(checklistPopup);
        ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, {0.02f, 0.03f, 0.06f, hideMainForStandalone ? 0.f : .66f});
        const bool showChecklist = ImGui::BeginPopupModal(checklistPopup, &checklistOpen_,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleColor();
        if (showChecklist) {
            const bool outsideClick = clickedOutsideDialog();
            if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
            menu.openPopup(checklistPopupId, ImGui::GetID("#####checklist_back"));
            menu.popupControls = true;
            menuHeading("Checklist", 26.f / ImGui::GetFontSize(), theme.text, 32.f, headings);
            const auto saveResponse = [&](training::ChecklistItem& item, bool completed, const std::string& comment) {
                auto updated = item;
                updated.completed = completed;
                updated.comment = comment;
                if (!training::saveChecklistResponse(settingsPath_.parent_path(), updated)) {
                    checklistError_ = "Couldn't save your response. Try again.";
                    return false;
                }
                item = std::move(updated);
                checklistError_.clear();
                return true;
            };
            const bool editing = checklistEditing_.has_value();
            const bool goBack = menu.input(training::menuBack) || (events & training::menuEscape);
            if (editing) {
                auto& item = checklistItems_[*checklistEditing_];
                menuHeading(item.title.c_str(), 18.f / ImGui::GetFontSize(), theme.text, 26.f, headings);
                ImGui::TextWrapped("Describe anything that needs work. Type check fixes in project chat when you're ready.");
                ImGui::Dummy({0.f, 2.f});
                if (std::exchange(focusChecklistComment_, false)) ImGui::SetKeyboardFocusHere();
                ImGui::InputTextMultiline("##checklist_comment", checklistDraft_.data(), checklistDraft_.capacity() + 1,
                    {-1.f, 130.f}, ImGuiInputTextFlags_CallbackResize, [](ImGuiInputTextCallbackData* data) {
                        auto& draft = *static_cast<std::string*>(data->UserData);
                        draft.resize(data->BufTextLen);
                        data->Buf = draft.data();
                        return 0;
                    }, &checklistDraft_);
                if (!checklistError_.empty()) ImGui::TextWrapped("%s", checklistError_.c_str());
                ImGui::Separator();
                const bool cancel = menu.actionButton("Cancel", "##checklist_back", {102.f, 36.f}, 12,
                                                     training::MenuSound::back, false);
                const float actionsWidth = item.completed ? 124.f : 282.f + ImGui::GetStyle().ItemSpacing.x;
                ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - actionsWidth);
                const bool save = menu.button("Save comment", {124.f, 36.f});
                bool complete = false;
                if (!item.completed) {
                    ImGui::SameLine();
                    ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
                    complete = menu.button("Save & complete", {158.f, 36.f});
                    ImGui::PopStyleColor();
                }
                if (cancel || goBack || outsideClick || ((save || complete) && saveResponse(item, item.completed || complete,
                        training::trimChecklistComment(checklistDraft_)))) {
                    checklistEditing_.reset();
                    checklistDraft_.clear();
                    if (cancel || goBack) checklistError_.clear();
                }
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                ImGui::TextWrapped("%s", "Completing without a comment means it passed.");
                ImGui::PopStyleColor();
                ImGui::PushStyleColor(ImGuiCol_ChildBg, theme.panel);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.f, 10.f});
                ImGui::BeginChild("##active_tasks",
                                  {0.f, std::clamp(display.y - 230.f, 120.f, 320.f)}, true);
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
                const float tasksScroll = menu.scroll(true);
                using Target = training::ChecklistTarget;
                auto destination = Target::none;
                std::vector<std::pair<std::string, std::string>> destinationSettings;
                bool hasVisibleItems = false;
                for (std::size_t i = 0; i < checklistItems_.size(); ++i) {
                    auto& item = checklistItems_[i];
                    if (item.completed) continue;
                    if (hasVisibleItems) ImGui::Separator();
                    hasVisibleItems = true;
                    ImGui::PushID(item.id.c_str());
                    const float fontScale = ImGui::GetCurrentWindow()->FontWindowScale;
                    ImGui::SetWindowFontScale(fontScale * 1.16f);
                    paintTrainingNote(item.title, theme.text, ImGui::GetContentRegionAvail().x);
                    ImGui::SetWindowFontScale(fontScale);
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::TextWrapped("%s", item.instructions.c_str());
                    ImGui::PopStyleColor();
                    if (!item.comment.empty()) ImGui::TextWrapped("Your feedback: %s", item.comment.c_str());
                    constexpr float commentWidth = 122.f, completeWidth = 104.f, jumpWidth = 126.f;
                    if (item.target != Target::none) {
                        ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
                        if (menu.button("Take me there", {jumpWidth, 32.f})) {
                            destination = item.target;
                            destinationSettings = item.settings;
                        }
                        ImGui::PopStyleColor();
                        const float rowWidth = jumpWidth + commentWidth + completeWidth + ImGui::GetStyle().ItemSpacing.x * 2.f;
                        if (ImGui::GetContentRegionAvail().x >= rowWidth) ImGui::SameLine();
                    }
                    if (menu.button(item.comment.empty() ? "Comment###edit" : "Edit comment###edit", {commentWidth, 32.f})) {
                        checklistEditing_ = i;
                        checklistDraft_ = item.comment;
                        focusChecklistComment_ = true;
                    }
                    ImGui::SameLine();
                    if (menu.button("Complete###state", {completeWidth, 32.f})) saveResponse(item, true, item.comment);
                    ImGui::PopID();
                }
                if (!hasVisibleItems && checklistError_.empty())
                    ImGui::TextDisabled("%s", "You're all caught up.");
                menu.anchorScrolledFocus(tasksScroll, true);
                ImGui::EndChild();
                if (!checklistError_.empty()) ImGui::TextWrapped("%s", checklistError_.c_str());
                ImGui::Separator();
                ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 88.f);
                const bool done = menu.actionButton("Done", "##checklist_back", {88.f, 36.f}, 12,
                                                    training::MenuSound::back, false) || goBack;
                if (done || destination != Target::none) {
                    checklistOpen_ = false;
                    if (std::exchange(checklistStandalone_, false) && done) open = false;
                    if (destination != Target::none && progress.summaryReady) {
                        dismissSummary = true;
                        progress.summaryReady = false;
                        { std::lock_guard lock(uiMutex_); view_.summaryReady = false; }
                    }
                    ImGui::CloseCurrentPopup();
                    menu.dismissPopup = true;
                    menu.sound = done ? training::MenuSound::back : training::MenuSound::accept;
                }
                const auto openShooting = [&](training::Exercise exercise) {
                    settings.selectExercise(exercise);
                    settings.trial = false;
                    changed = true;
                    navigate(MenuPage::shooting);
                };
                switch (destination) {
                case Target::defense: navigate(MenuPage::defense); break;
                case Target::offense: navigate(MenuPage::matchFlow); break;
                case Target::groundGame: navigate(MenuPage::groundGame); break;
                case Target::aim: navigate(MenuPage::aim); break;
                case Target::freeplay: navigate(MenuPage::freeplay); break;
                case Target::benchmark: navigate(MenuPage::benchmark); break;
                case Target::mechanicsLab: navigate(MenuPage::lab); break;
                case Target::stats: navigate(MenuPage::stats); break;
                case Target::settings: navigate(MenuPage::settings); break;
                case Target::warmup:
                    navigate(MenuPage::warmup);
                    warmupBuilderOpen_ = false;
                    break;
                case Target::shooting: openShooting(training::Exercise::striker); break;
                case Target::aerial: openShooting(training::Exercise::aerialShots); break;
                case Target::doubleTaps: openShooting(training::Exercise::doubleTaps); break;
                case Target::none: break;
                }
                if (destination != Target::none && !destinationSettings.empty())
                    changed |= applyChecklistSettings(settings, destination, destinationSettings);
            }
            if (outsideClick) {
                checklistOpen_ = false;
                if (std::exchange(checklistStandalone_, false)) open = false;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
                menu.sound = training::MenuSound::back;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
