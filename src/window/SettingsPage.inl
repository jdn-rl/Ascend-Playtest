// Render: the Settings page. Included by TrainingWindow.cpp.

            const float sectionScale = sectionTitleSize / ImGui::GetFontSize();
            constexpr float sectionIconSize = 27;
            const auto sectionHeading = [&](const char* label, void* texture) {
                headingWithIcon(label, sectionScale, texture, sectionIconSize, theme, headings);
            };
#if BT_DEV_BUILD
            sectionHeading("Developer", iconTexture(settingsIcon_.get()));
            bool preview = training::sharablePreview.load(std::memory_order_relaxed);
            if (!preview && (progress.canFlag || progress.warmupActive || progress.dailyActive)) {
                ImGui::TextDisabled("End the current training session to enable Sharable Preview.");
            } else if (settingSwitch(menu, "Sharable Preview", preview, theme)) {
                training::sharablePreview.store(preview, std::memory_order_relaxed);
                menuFocus_ = {};
            }
            ImGui::Dummy({0, 8});
#endif
            menuWindowIcon(theme, sectionIconSize);
            ImGui::SameLine(0, 9);
            sectionHeading("Menu & HUD", nullptr);
            const float settingLeft = ImGui::GetCursorPosX();
            const auto settingLabel = [&](const char* label) {
                const float labelWidth = std::max(142.f, ImGui::CalcTextSize(label).x + 13.f);
                const bool fitsInline = ImGui::GetContentRegionAvail().x >= labelWidth + 164.f;
                if (fitsInline) ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label);
                if (fitsInline) ImGui::SameLine(settingLeft + labelWidth);
            };
            const auto clearDeletedSelection = [&](const training::CustomColor& deleted) {
                if (settings.customAccent.enabled && settings.customAccent.r == deleted.r
                    && settings.customAccent.g == deleted.g && settings.customAccent.b == deleted.b) {
                    settings.customAccent.enabled = false;
                }
            };
            constexpr auto accentOrder = training::presetAccents;
            std::array<training::UiColor, accentOrder.size()> accentPresets{};
            for (std::size_t i = 0; i < accentOrder.size(); ++i)
                accentPresets[i] = training::accentColor(training::defaultAppearance, accentOrder[i]);
            const int accentChoice = [&]() {
                const auto it = std::ranges::find(accentOrder, settings.accent);
                return it == accentOrder.end() ? -1 : static_cast<int>(it - accentOrder.begin());
            }();
            const training::UiColor activeAccent = training::accentColor(training::defaultAppearance, settings.accent, settings.customAccent);
            settingLabel("Christmas Theme");
            changed |= toggleSwitch(menu, "###christmas_theme", settings.christmasTheme, theme);
            // Christmas picks its own color, so the Menu Color comes back when it is switched off.
            if (!settings.christmasTheme) {
            settingLabel("Menu Color");
            int chosenAccent = accentChoice;
            std::optional<training::CustomColor> chosenSavedAccent;
            std::optional<training::CustomColor> deletedAccent;
            bool accentCustomClicked = false;
            ImGuiID accentButtonId = 0;
            if (colorDropdownPicker(menu, "##accent_color", activeAccent, accentPresets, accentChoice,
                                    settings.customAccent,
                                    settings.savedCustomColors, chosenAccent, chosenSavedAccent,
                                    deletedAccent, accentCustomClicked, accentButtonId)) {
                if (deletedAccent) {
                    clearDeletedSelection(*deletedAccent);
                } else if (chosenSavedAccent) {
                    settings.customAccent = *chosenSavedAccent;
                } else if (chosenAccent >= 0 && chosenAccent < static_cast<int>(accentOrder.size())) {
                    settings.accent = accentOrder[static_cast<std::size_t>(chosenAccent)];
                    settings.customAccent.enabled = false;
                }
                changed = true;
            }
            if (chosenSavedAccent) {
                colorPickerState.open(1, accentButtonId, training::board::rgb(chosenSavedAccent->r, chosenSavedAccent->g, chosenSavedAccent->b));
                colorPickerState.replacing = *chosenSavedAccent;
            }
            if (accentCustomClicked) {
                colorPickerState.open(1, accentButtonId, activeAccent);
                menu.sound = training::MenuSound::open;
            }
            }
            settingLabel("Menu Sounds");
            changed |= menu.volumeSlider(settings.menuVolume, std::min(210.f, ImGui::GetContentRegionAvail().x));
            if (theme.board) {
                settingLabel("Menu Animations");
                changed |= toggleSwitch(menu, "###menu_animations", settings.menuAnimations, theme);
            }
            if constexpr (ascend::media::senseiSpeaks) {
                settingLabel("Sensei's Voice");
                if (toggleSwitch(menu, "###sensei_voice", settings.senseiVoice, theme)) {
                    changed = true;
                    if (!settings.senseiVoice) senseiVoice_.hush();
                }
                if (settings.senseiVoice) {
                    settingLabel("Voice Volume");
                    changed |= menu.percentSlider("##sensei_volume", settings.senseiVolume, std::min(210.f, ImGui::GetContentRegionAvail().x), 5, 5);
                }
            }
            menuHeading("HUD Location", 1.f, theme.text);
            changed |= chooseHudCorner(menu, settings.hudCorner, theme);
            changed |= settingSwitch(menu, "Show Ball Speed", settings.showBallSpeed, theme);

            ImGui::Dummy({0, 8});
            sectionHeading("Controls", iconTexture(keyboardIcon_.get()));
            const float rowLeft = ImGui::GetCursorPosX();
            const float width = std::min(650.f, ImGui::GetContentRegionAvail().x);
            const auto benchmarkBinds = [&] {
                std::lock_guard lock(benchmarkMutex_);
                return benchmarkHistory_.binds;
            }();
            const auto overrides = benchmarkBindingRows(benchmarkBinds);
            std::vector<BindingRow> rows{
                BindingRow{"Open Menu", "##menu_keyboard", "##menu_controller",
                    BindingCapture::keyboard, BindingCapture::controller, settings.menuKey, settings.controllerButton},
                BindingRow{"Reset Run",
                    "##restart_keyboard", "##restart_controller", BindingCapture::restartKeyboard,
                    BindingCapture::restartController, settings.restartKey, settings.restartButton},
                BindingRow{"Mirror Shot",
                    "##mirror_keyboard", "##mirror_controller", BindingCapture::mirrorKeyboard,
                    BindingCapture::mirrorController, settings.mirrorKey, settings.mirrorButton, "Default"},
            };
            if (!training::sharableMode()) {
                rows.push_back(overrides[0]);
                rows.push_back(overrides[1]);
            }
            if (training::developerFeaturesEnabled())
                rows.push_back({"Mark Mistake", "##mark_keyboard", "##mark_controller", BindingCapture::markKeyboard,
                    BindingCapture::markController, settings.markKey, settings.markButton});
            const auto target = bindingCapture_.load();
            drawBindingRows(rows, width, 10.f);
            // Which buttons the Mechanics Lab lessons show. The same two-icon switch as in the Lab.
            ImGui::Dummy({0, 6});
            ImGui::SetCursorPosX(rowLeft + 10);
            menuHeading("Preferred Input", 1.f, theme.text);
            ImGui::SetCursorPosX(rowLeft + 10);
            {
                const bool playsWithPad = gameUsesPad_.load();
                const bool pads = settings.labPrompts < 0 ? playsWithPad : settings.labPrompts == 0;
                for (const int choice : {0, 1}) {
                    const auto at = ImGui::GetCursorScreenPos();
                    const ImVec2 size{48.f, 34.f}, end{at.x + size.x, at.y + size.y};
                    const char* id = choice ? "###settings_prompt_keyboard" : "###settings_prompt_controller";
                    const bool on = pads == (choice == 0);
                    if (menu.invisible(id, size, true, false) && (!on || settings.labPrompts < 0)) {
                        settings.labPrompts = choice;
                        mechanicsLab_.promptsChanged = changed = true;
                    }
                    auto& dl = *ImGui::GetWindowDrawList();
                    const auto corners = choice ? ImDrawCornerFlags_Right : ImDrawCornerFlags_Left;
                    const float hover = ImGui::IsItemHovered() || ImGui::IsItemFocused() ? .10f : 0.f;
                    dl.AddRectFilled(at, end, color(on ? theme.accent : blend(theme.panel, theme.text, .06f + hover)), 6.f, corners);
                    if (!on) dl.AddRect(at, end, color(uiColor(training::board::divider)), 6.f, corners);
                    if (auto* icon = iconTexture((choice ? promptKeyboardIcon_ : promptControllerIcon_).get()))
                        dl.AddImage(icon, {at.x + 10.f, at.y + 3.f}, {at.x + 38.f, at.y + 31.f}, {0, 0}, {1, 1},
                                    color(on ? selectedInk(theme) : theme.secondary));
                    menu.paintFocus(id, menu.popupControls, 6.f);
                    ImGui::SetCursorScreenPos({end.x, at.y});
                }
                ImGui::NewLine();
            }
            if (capturesKeyboard(target))
                ImGui::TextDisabled("Esc or [B] to cancel");
            else if (target != BindingCapture::none) {
                if (menu.actionButton("Cancel", "##capture_cancel", {106.f, 32.f}, 12,
                                      training::MenuSound::back, false, captureCancelProgress_))
                    bindingCapture_ = BindingCapture::none;
                ImGui::SameLine();
                ImGui::TextDisabled("Esc to cancel  |  Backspace to clear");
            }
