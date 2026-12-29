// The Settings tab: Ascend itself, then Replays. Included by HubWindow.cpp.

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 9.f});
        constexpr float line = 38.f, wide = 720.f, sectionIcon = 27.f;
        const float edge = ImGui::GetCursorPosX(), sectionScale = 24.f / ImGui::GetFontSize();
        // A label on the left and its control on the right, `size` wide.
        const auto label = [&](const char* text, float size) {
            const float y = ImGui::GetCursorPosY();
            ImGui::SetCursorPos({edge, y + (line - ImGui::GetFontSize()) * .5f});
            ImGui::TextUnformatted(text);
            ImGui::SetCursorPos({edge + wide - size, y});
        };
        const auto note = [&](const std::string& text, ImVec4 ink) {
            ImGui::SetCursorPosX(edge);
            ImGui::PushTextWrapPos(edge + wide);
            ImGui::TextColored(ink, "%s", text.c_str());
            ImGui::PopTextWrapPos();
        };
        const auto toggle = [&](const char* text, bool& on) {
            const float y = ImGui::GetCursorPosY();
            label(text, switchWidth);
            ImGui::SetCursorPosY(y + (line - switchHeight) * .5f);
            toggleSwitch(menu, (std::string{"###"} + text).c_str(), on, theme);
            ImGui::SetCursorPos({edge, y + line + 4.f});
        };
        const auto chip = [&](const char* text, bool on, float size) {
            if (on) pushPrimary(theme, theme.selection);
            const bool pressed = menu.button(text, {size, line - 2.f});
            if (on) ImGui::PopStyleColor(4);
            return pressed;
        };

        // ---- App ----
        menuWindowIcon(theme, sectionIcon);
        ImGui::SameLine(0, 9);
        headingWithIcon("App", sectionScale, nullptr, sectionIcon, theme, headings);
        if (!look.christmas) {
            constexpr auto accentOrder = training::presetAccents;
            std::array<training::UiColor, accentOrder.size()> presets{};
            for (std::size_t i = 0; i < accentOrder.size(); ++i) presets[i] = training::accentColor(training::defaultAppearance, accentOrder[i]);
            const auto found = std::ranges::find(accentOrder, look.accent);
            const int current = found == accentOrder.end() ? -1 : static_cast<int>(found - accentOrder.begin());
            const auto active = training::accentColor(training::defaultAppearance, look.accent, look.custom);
            int chosen = current;
            std::optional<training::CustomColor> chosenSaved, deleted;
            bool custom = false;
            ImGuiID owner = 0;
            const float y = ImGui::GetCursorPosY();
            label("Menu Color", 62.f);
            if (colorDropdownPicker(menu, "##accent_color", active, presets, current, look.custom, look.saved, chosen, chosenSaved, deleted, custom, owner)) {
                if (deleted) {
                    if (look.custom.enabled && look.custom.r == deleted->r && look.custom.g == deleted->g && look.custom.b == deleted->b) look.custom.enabled = false;
                } else if (chosenSaved) look.custom = *chosenSaved;
                else if (chosen >= 0 && chosen < static_cast<int>(accentOrder.size())) {
                    look.accent = accentOrder[static_cast<std::size_t>(chosen)];
                    look.custom.enabled = false;
                }
            }
            ImGui::SetCursorPos({edge, y + line + 4.f});
            if (chosenSaved) {
                colorPickerState.open(1, owner, training::board::rgb(chosenSaved->r, chosenSaved->g, chosenSaved->b));
                colorPickerState.replacing = *chosenSaved;
            }
            if (custom) {
                colorPickerState.open(1, owner, active);
                menu.sound = training::MenuSound::open;
            }
        }
        toggle("Christmas Theme", look.christmas);
        label("Menu Sounds", 210.f);
        menu.volumeSlider(look.volume, 210.f);
        toggle("Start with Windows", choices.startWithWindows);
        if (status.signedIn && config.saving && !choices.startWithWindows) note("Replays only save while Ascend is running.", theme.secondary);
        {
            label("Shortcut to open Ascend", 230.f);
            const auto name = recording_ ? std::string{"Press keys..."} : shortcutName(choices.shortcut);
            const bool start = chip((name + "###shortcut").c_str(), recording_, 230.f);
            if (start && !recording_) {
                recording_ = true;
                needsModifier_ = false;
                if (host_.recordShortcut) host_.recordShortcut(true);
            } else if (recording_ && !start && ImGui::IsMouseClicked(0) && !ImGui::IsItemHovered()) stopRecording();
            if (recording_)
                note(needsModifier_ ? "Hold Alt, Ctrl or Win with that key." : "Esc to cancel  |  Backspace to clear",
                     needsModifier_ ? theme.text : theme.secondary);
            else if (shortcutTaken && choices.shortcut == options.shortcut)
                note((shortcutHolder.empty() ? std::string{"Another app"} : shortcutHolder) + " already uses "
                         + shortcutName(choices.shortcut) + ". Try a different shortcut.", theme.text);
        }
        toggle("Enable launcher overlay in pause menus (requires borderless mode)", choices.button);
        note(choices.button ? "Allows you to switch to offline mode easily." : "To switch, click Ascend in the tray, then click Play with Ascend.", theme.secondary);
        if (epic && steam) toggle("Play through Steam", choices.steam);
        if (!desktopShortcut_) {
            ImGui::SetCursorPosX(edge);
            if (menu.button("Create Desktop Shortcut", {230.f, line - 2.f}) && host_.engine) host_.engine("desktop");
        }

        // ---- Replays ----
        ImGui::Dummy({0, 8});
        {
            const auto at = ImGui::GetCursorScreenPos();
            auto& draw = *ImGui::GetWindowDrawList();
            auto plate = theme.accent;
            plate.w = .016f;
            for (float spread = 8.f; spread > 0.f; spread -= 1.f)
                draw.AddRectFilled({at.x - spread, at.y + 6 - spread}, {at.x + 26 + spread, at.y + 21 + spread}, color(plate), 3.f + spread);
            paintVideoIcon(draw, at, sectionIcon, color(theme.accent));
            ImGui::Dummy({sectionIcon, sectionIcon});
            ImGui::SameLine(0, 9);
        }
        headingWithIcon("Replays", sectionScale, nullptr, sectionIcon, theme, headings);
        if (!status.signedIn) {
            ImGui::SetCursorPosX(edge);
            if (chip("Set up Replays", true, 190.f)) {
                settingUp_ = true;
                navigate(Page::replays);
            }
        } else {
            toggle("Save my online matches", config.saving);
            if (config.saving) {
                constexpr float choice = 170.f;
                label("Save:", 2.f * choice + 6.f);
                if (chip("All matches", !config.filters.rankedOnly, choice)) config.filters.rankedOnly = false;
                ImGui::SameLine(0.f, 6.f);
                if (chip("Ranked matches", config.filters.rankedOnly, choice)) config.filters.rankedOnly = true;
                if (const auto problem = saver_.configProblem(); !problem.empty()) note(problem, troubleInk);
                const auto example = sampleMatch();
                // A name of the player's own from the earlier app stays on the list while it is in use.
                std::array<std::string, namePresets.size() + 1> samples;
                for (std::size_t i = 0; i < namePresets.size(); ++i) samples[i] = buildName(namePresets[i], example);
                samples.back() = buildName(config.name, example);
                const auto preset = std::ranges::find_if(namePresets, [&](const char* name) { return config.name == name; });
                int chosen = static_cast<int>(preset - namePresets.begin());
                label("Replay name", 400.f);
                bool renamed = false;
                if (preset != namePresets.end()) {
                    const std::array names{samples[0].c_str(), samples[1].c_str(), samples[2].c_str()};
                    renamed = preferenceCombo(menu, "##name", names, chosen, -1, 400.f);
                } else {
                    const std::array names{samples[0].c_str(), samples[1].c_str(), samples[2].c_str(), samples[3].c_str()};
                    renamed = preferenceCombo(menu, "##name", names, chosen, -1, 400.f);
                }
                if (renamed && chosen < static_cast<int>(namePresets.size())) config.name = namePresets[static_cast<std::size_t>(chosen)];
            }
        }
        ImGui::PopStyleVar();
