// A replay was asked for while the game is open without Ascend. Included by HubWindow.cpp.

    if (std::exchange(askRestart_, false) && watch_) ImGui::OpenPopup("Restart##watch");
    ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({520.f, 0.f}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4{0, 0, 0, .55f});
    const bool asking = ImGui::BeginPopupModal("Restart##watch", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    if (asking) {
        menu.openPopup(0, ImGui::GetID("###restart_cancel"));
        menu.popupControls = true;
        ImGui::SetWindowFontScale(1.18f);
        menuHeading("Restart Rocket League?", 24.f / ImGui::GetFontSize(), theme.text, 30.f, headings);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("It will close and open again with Ascend.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy({0, 4});
        const bool cancel = menu.actionButton("Cancel", "restart_cancel", {130.f, 40.f}, 12, training::MenuSound::back, true);
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 220.f);
        pushPrimary(theme, theme.selection);
        const bool go = menu.actionButton("Restart and Watch", "restart_go", {220.f, 40.f}, 14, training::MenuSound::accept, true, 0.f, training::menuPlay);
        ImGui::PopStyleColor(4);
        if (go || cancel || (events & training::menuBack)) {
            if (go) startWatching();
            else watch_.reset();
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }

// Installing an update closes the game, so it is asked first.
    if (std::exchange(askUpdate_, false)) ImGui::OpenPopup("Update##ascend");
    ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({520.f, 0.f}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4{0, 0, 0, .55f});
    const bool offering = ImGui::BeginPopupModal("Update##ascend", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    if (offering) {
        menu.openPopup(0, ImGui::GetID("###update_cancel"));
        menu.popupControls = true;
        ImGui::SetWindowFontScale(1.18f);
        const auto title = "Update to " + updateVersion_ + "?";
        menuHeading(title.c_str(), 24.f / ImGui::GetFontSize(), theme.text, 30.f, headings);
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted(game_ == Game::closed ? "Ascend will close, install the update and reopen."
            : "Rocket League will close and restart. Finish your match first.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy({0, 4});
        const bool cancel = menu.actionButton("Cancel", "update_cancel", {130.f, 40.f}, 12, training::MenuSound::back, true);
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 220.f);
        pushPrimary(theme, theme.selection);
        const bool go = menu.actionButton(game_ == Game::closed ? "Update###update_go" : "Update and Restart###update_go",
            "update_go", {220.f, 40.f}, 14, training::MenuSound::accept, true, 0.f, training::menuPlay);
        ImGui::PopStyleColor(4);
        if (go || cancel || (events & training::menuBack)) {
            if (go && host_.engine) host_.engine("update");
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }
