// The Replays tab before it is set up: what it does, then the login. Included by HubWindow.cpp.

        constexpr float textWidth = 640.f;
        const float left = std::floor((ImGui::GetWindowWidth() - textWidth) * .5f);
        const auto say = [&](const std::string& text, ImVec4 ink) {
            ImGui::SetCursorPosX(left);
            ImGui::PushTextWrapPos(left + textWidth);
            ImGui::TextColored(ink, "%s", text.c_str());
            ImGui::PopTextWrapPos();
        };
        ImGui::SetCursorPos({left, settingUp_ ? 96.f : 150.f});
        if (!settingUp_) {
            const auto at = ImGui::GetCursorScreenPos();
            paintVideoIcon(*ImGui::GetWindowDrawList(), {at.x, at.y - 2.f}, 52.f, color(theme.accent));
            ImGui::Dummy({52.f, 48.f});
            ImGui::SetCursorPosX(left);
            menuHeading("Ascend Replays", 34.f / ImGui::GetFontSize(), theme.text, 0, headings);
            say("Ascend Replays saves your online match replays after you close Rocket League, so you can watch them any time.", theme.text);
            say("It's optional.", theme.secondary);
            if (!status.error.empty()) say(status.error, troubleInk);
            ImGui::Dummy({0, 10});
            ImGui::SetCursorPosX(left);
            menu.prefer("Set up Replays");
            pushPrimary(theme, theme.selection);
            const bool start = menu.button("Set up Replays", {210.f, 44.f});
            ImGui::PopStyleColor(4);
            ImGui::SameLine();
            if (menu.button("Not now", {130.f, 44.f}, training::MenuSound::back)) {
                config.later = true;
                menu.reset();
            }
            if (start) {
                settingUp_ = true;
                menu.reset();
            }
        } else {
            menuHeading("Log in with Epic Games", 34.f / ImGui::GetFontSize(), theme.text, 0, headings);
            say("You log in on epicgames.com. Ascend never sees your login info.", theme.text);
            say("Epic then gives Ascend a key that keeps you signed in and lets it get your replays.", theme.text);
            ImGui::Dummy({0, 4});
            ImGui::SetCursorPosX(left);
            const bool working = signingIn_ || !status.busy.empty();
            menu.prefer("Open Epic Games###open_epic");
            const bool learn = menu.button("Learn more", {130.f, 36.f}, training::MenuSound::open);
            const auto learnButton = ImGui::GetItemID();
            const ImVec2 learnAt{ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 6.f};
            ImGui::Dummy({0, 6});
            ImGui::SetCursorPosX(left);
            settingSwitch(menu, "Keep saving in the background", keepRunning_, theme, textWidth);
            say("Starts Ascend with Windows.", theme.secondary);
            ImGui::Dummy({0, 10});
            ImGui::SetCursorPosX(left);
            pushPrimary(theme, theme.selection);
            const bool openEpic = menu.button(awaitingKey_ ? "Open Epic Games Again###open_epic" : "Open Epic Games###open_epic", {250.f, 44.f});
            ImGui::PopStyleColor(4);
            ImGui::SameLine();
            const bool paste = awaitingKey_ && menu.button("Paste Key", {130.f, 44.f});
            if (awaitingKey_) ImGui::SameLine();
            const bool leave = menu.button("Back##setup", {110.f, 44.f}, training::MenuSound::back);
            ImGui::Dummy({0, 6});
            if (working) say(status.busy.empty() ? "Signing in..." : status.busy, theme.accent);
            else if (pasteRefused_) say("There's no key on the clipboard. On Epic's page press Ctrl+A, then Ctrl+C.", troubleInk);
            else if (awaitingKey_) {
                say("Waiting for the key. Ascend comes back by itself once Epic shows it.", theme.accent);
                say("If nothing happens, press Ctrl+A then Ctrl+C on the page with the key.", theme.secondary);
            } else if (!status.error.empty()) say(status.error, troubleInk);
            if (openEpic && !working) {
                awaitingKey_ = true;
                pasteRefused_ = false;
                if (host_.readKey) host_.readKey(true);
                if (host_.open) host_.open(widen(loginPage()));
            }
            if (paste && !working) {
                const auto code = findCode(clipboardText(), true);
                pasteRefused_ = code.empty();
                gotKey(code);
            }
            if (leave) stopSettingUp();
            if (learn) ImGui::OpenPopup("##learn");
            ImGui::SetNextWindowPos(learnAt, ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18.f, 16.f});
            if (ImGui::BeginPopup("##learn", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
                ImGui::SetWindowFontScale(1.18f);
                menu.openPopup(learnButton, ImGui::GetID("Done##learn"));
                menu.popupControls = true;
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 600.f);
                for (const char* line : {"A key like this can use your Epic account, so never give one to anyone else.",
                                         "Ascend keeps it on this PC, locked to your Windows account. It only uses it to read your match history and download your replays.",
                                         "To pick the key up for you, Ascend reads the text of Epic's key page while it waits. It doesn't read any other page, and never the login page.",
                                         "Sign out on the Replays tab to delete the key."})
                    ImGui::TextUnformatted(line);
                ImGui::PopTextWrapPos();
                if (menu.button("Done##learn", {110.f, 38.f}) || (events & training::menuBack) || clickedOutsideDialog()) {
                    ImGui::CloseCurrentPopup();
                    menu.dismissPopup = true;
                }
                menu.popupControls = false;
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar();
        }
