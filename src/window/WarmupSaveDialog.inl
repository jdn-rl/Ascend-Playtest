// Render: the save warmup dialog and the color picker's result. Included by TrainingWindow.cpp.

        if (warmupSavePopupOpen_) {
            ImGui::OpenPopup("Save Warmup Routine");
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(460.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        }
        const auto savePopupId = ImGui::GetID("Save Warmup Routine");
        if (ImGui::BeginPopupModal("Save Warmup Routine", &warmupSavePopupOpen_,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
            if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
            menu.openPopup(savePopupId, ImGui::GetID("##warmup_routine_name"));
            menu.popupControls = true;
            menuHeading("Save Routine", 25.f / ImGui::GetFontSize(), theme.text, 32.f, headings);
            if (ImGui::IsWindowAppearing() && !menu.controller()) ImGui::SetKeyboardFocusHere();
            char nameBuffer[64]{};
            std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", warmupDraftName_.c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::InputTextWithHint("##warmup_routine_name", "Routine name", nameBuffer, sizeof(nameBuffer)))
                warmupDraftName_ = nameBuffer;
            menu.lastItem(ImGui::GetID("##warmup_routine_name"), false, true,
                          training::MenuSound::accept, false);
            menu.paintFocus("##warmup_routine_name", true);
            const bool cancelSave = menu.actionButton("Cancel", "##warmup_save_cancel", {112.f, 36.f}, 12,
                                                       training::MenuSound::back, false)
                || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog();
            ImGui::SameLine();
            const bool savePressed = menu.actionButton("Save", "##warmup_save_confirm", {112.f, 36.f}, 14,
                                                        training::MenuSound::accept, true, 0.f, training::menuPlay)
                || (events & training::menuEnter);
            if (cancelSave) {
                menu.sound = training::MenuSound::back;
                warmupSavePopupOpen_ = false;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            } else if (savePressed) {
                const auto first = warmupDraftName_.find_first_not_of(" \t\r\n");
                const auto last = warmupDraftName_.find_last_not_of(" \t\r\n");
                const bool editing = warmupEditingSlot_ >= 0
                    && static_cast<std::size_t>(warmupEditingSlot_) < settings.warmupRoutines.size();
                const int fallbackNumber = editing ? warmupEditingSlot_ + 1
                                                    : static_cast<int>(settings.warmupRoutines.size() + 1);
                std::string routineName = first == std::string::npos
                    ? "Routine " + std::to_string(fallbackNumber)
                    : warmupDraftName_.substr(first, last - first + 1);
                const bool favorite = editing && settings.warmupRoutines[warmupEditingSlot_].favorite;
                training::WarmupRoutine routine{std::move(routineName), settings.warmupBlocks, favorite};
                if (editing) settings.warmupRoutines[warmupEditingSlot_] = std::move(routine);
                else {
                    settings.warmupRoutines.push_back(std::move(routine));
                    warmupEditingSlot_ = static_cast<int>(settings.warmupRoutines.size() - 1);
                }
                settings.lastWarmupRoutine = warmupEditingSlot_;
                warmupSelected_ = warmupEditingSlot_;
                warmupSavePopupOpen_ = false;
                warmupDraftName_.clear();
                changed = true;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
        if (flagStandalone_ && !flagModalOpen_) { flagStandalone_ = false; open = false; }
        if (colorPickerState.target == 1)
            changed |= colorPickerModal(menu, theme, headings, display, colorPickerState,
                                        settings.customAccent, settings.savedCustomColors, true);
        else if (colorPickerState.target == 3) {
            training::CustomColor picked{!settings.ringColor.followMenu, settings.ringColor.r, settings.ringColor.g, settings.ringColor.b};
            if (colorPickerModal(menu, theme, headings, display, colorPickerState, picked, settings.savedCustomColors, false)) {
                settings.ringColor = {false, picked.r, picked.g, picked.b};
                changed = true;
            }
        }
