// The Play tab: the launcher's two ways to start the game. Included by HubWindow.cpp.

        const float cardWidth = (ImGui::GetContentRegionAvail().x - 16.f) * .5f;
        const bool ready = !switching;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {16.f, 11.f});
        menu.prefer("##play_offline");
        if (modeCard(menu, theme, headings, "##play_offline", iconTexture(playIcon_.get()), "Play with Ascend",
                     "Train with Ascend. Anti-cheat off, BakkesMod on.", game_ == Game::offline, ready, {cardWidth, 238.f}) && host_.engine)
            host_.engine("offline");
        ImGui::SameLine();
        if (modeCard(menu, theme, headings, "##play_online", iconTexture(onlineIcon_.get()), "Play Online",
                     "Anti-cheat on. BakkesMod closes.", game_ == Game::online, ready, {cardWidth, 238.f}) && host_.engine)
            host_.engine("online");
        ImGui::PopStyleVar();
        ImGui::Dummy({0, 8});
        if (switching) {
            menuHeading(step_.c_str(), 24.f / ImGui::GetFontSize(), theme.text, 30.f, headings);
            ImGui::TextColored(theme.secondary, "%s", stepDetail_.empty() ? "This can take a minute." : stepDetail_.c_str());
            ImGui::Dummy({0, 2});
            if (menu.button("Cancel##switch", {130.f, 40.f}, training::MenuSound::back) && host_.engine) host_.engine("cancel");
        } else if (!result_.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 860.f);
            ImGui::TextColored(resultBad_ ? troubleInk : theme.secondary, "%s", result_.c_str());
            ImGui::PopTextWrapPos();
        }
