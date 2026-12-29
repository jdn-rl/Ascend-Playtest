// The Mechanics Lab's part of the menu footer: the button prompts on the left, the page's main action on the right.
{
    namespace lab = ascend::lab;
    using Page = lab::Session::Page;
    auto& session = mechanicsLab_;
    lab::Progress saved;
    {
        std::lock_guard lock(session.ui);
        saved = session.progress;
    }
    const auto send = [&](lab::Request next) {
        std::lock_guard lock(session.ui);
        session.status.clear();
        session.request = next;
    };
    float leftEnd = footerLeft;
    {
        float promptsAt = footerLeft;
        if constexpr (ascend::media::senseiSpeaks) {
            const auto words = ImGui::CalcTextSize("Sensei's Voice");
            ImGui::GetWindowDrawList()->AddText({footerLeft, footerY(words.y)}, color(theme.text), "Sensei's Voice");
            ImGui::SetCursorScreenPos({footerLeft + words.x + 12.f, footerY(switchHeight)});
            if (toggleSwitch(menu, "###sensei_voice", settings.senseiVoice, theme)) {
                changed = true;
                // Turning him on says something, so the player hears what they switched on.
                if (settings.senseiVoice) senseiVoice_.say(lab::text::voiced(lab::text::praise[0]), std::max(settings.senseiVolume, 20) / 100.f);
                else senseiVoice_.hush();
            }
            promptsAt += words.x + 12.f + switchWidth + 22.f;
        }
        leftEnd = promptsAt + 96.f;
        // Which buttons the lessons show. Until the player picks one, it follows what they are holding.
        ImGui::SetCursorScreenPos({promptsAt, footerY(34.f)});
        // Until the player picks one, it follows the device the game itself is being played with. Using the mouse
        // in this menu says nothing about that.
        const bool playsWithPad = gameUsesPad_.load();
        const bool pads = settings.labPrompts < 0 ? playsWithPad : settings.labPrompts == 0;
        for (const int choice : {0, 1}) {
            const auto at = ImGui::GetCursorScreenPos();
            const ImVec2 size{48.f, 34.f}, end{at.x + size.x, at.y + size.y};
            const char* id = choice ? "###lab_keyboard" : "###lab_controller";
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
                dl.AddImage(icon, {at.x + 10.f, at.y + 3.f}, {at.x + 38.f, at.y + 31.f}, {0, 0}, {1, 1}, color(on ? selectedInk(theme) : theme.secondary));
            menu.paintFocus(id, menu.popupControls, 6.f);
            ImGui::SetCursorScreenPos({end.x, at.y});
        }
        if (session.menu.page == Page::path) {
            constexpr float editWide = 148.f;
            ImGui::SetCursorScreenPos({promptsAt + 108.f, footerY(34.f)});
            if (menu.button(training::developerFeaturesEnabled() ? "Edit Tutorial  (B)###lab_lines" : "Edit Tutorial###lab_lines",
                            {editWide, 34.f}))
                linesModalOpen_ = true;
            leftEnd = promptsAt + 108.f + editWide;
        }
    }
    if (progress.labRunning && session.menu.page == Page::path) {
    } else if (progress.labRunning && ((session.menu.page == Page::mechanic && progress.labMechanic == static_cast<int>(session.menu.mechanic))
        || (session.menu.page == Page::horse && progress.labMechanic < 0))) {
        ImGui::SetCursorScreenPos({footerRight - 144.f, footerY(42.f)});
        primaryDrawn = true;
        if (playButton(menu, "Resume", theme)) open = false;
    } else if (session.menu.page == Page::horse) {
        ImGui::SetCursorScreenPos({footerRight - 144.f, footerY(42.f)});
        primaryDrawn = true;
        if (playButton(menu, "Play", theme)) send({lab::Request::Kind::start, lab::Mode::horse, lab::Mechanic::flick45});
    } else {
        const bool path = session.menu.page == Page::path;
        const auto mechanic = path ? lab::nextFor(saved, training::sharableMode()) : session.menu.mechanic;
        const auto& entry = saved.of(mechanic);
        const bool finished = entry.steps >= lab::drillsFor(mechanic).size();
        primaryDrawn = true;
        std::string action = finished ? "Learn Again" : entry.steps ? "Continue" : path ? "Start" : "Learn";
        if (path && !finished) action += std::string(" ") + lab::text::mechanics[static_cast<std::size_t>(mechanic)].name;
        const float wide = std::max(144.f, ImGui::CalcTextSize(action.c_str()).x + (menuUsingController_ ? 62.f : 36.f));
        primaryWidth = wide;
        ImGui::SetCursorScreenPos({footerRight - wide, footerY(42.f)});
        if (playButton(menu, action.c_str(), theme, wide)) {
            // From the path this opens the mechanic first, so nobody lands in a lesson they have not seen.
            if (path) {
                session.menu.mechanic = mechanic;
                session.menu.page = Page::mechanic;
                session.menu.turn = 0.f;
                session.menu.row = -1;
                menu.reset();
            } else send({lab::Request::Kind::start, lab::Mode::lesson, mechanic});
        }
    }
}
