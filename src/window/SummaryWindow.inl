// Render: the run summary window. Included by TrainingWindow.cpp.

        const auto& s = progress.lastSummary;
        constexpr float summaryFooterH = training::board::enabled ? 48.f : 52.f;
        constexpr float summaryHeaderH = training::board::enabled ? 60.f : 54.f;
        const float minSummaryW = s.isWarmupBlock ? std::min(620.f, display.x - 40.f) : 560.f;
        const float summaryW = std::clamp(menuLastWidth_ * .72f, minSummaryW, 700.f);
        const float summaryMaxH = std::clamp(menuLastHeight_, 420.f, 820.f);
        // The window fits its content. The first frame only measures, so it stays off screen.
        const bool measuring = summaryContentHeight_ <= 0.f;
        const float summaryH = measuring ? summaryMaxH : std::min(summaryMaxH,
            summaryContentHeight_ + summaryHeaderH + summaryFooterH + 2.f * ImGui::GetStyle().WindowPadding.y);
        ImGui::SetNextWindowSize({summaryW, summaryH}, ImGuiCond_Always);
        ImGui::SetNextWindowPos({measuring ? -2.f * display.x : display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        if (ImGui::Begin("Run Summary###rl_power_shots_summary", &open,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar
                         | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar
                         | ImGuiWindowFlags_NoScrollWithMouse)) {
            const bool outsideClick = clickedOutsideDialog();
            ImGui::SetWindowFontScale(1.15f);
            const float availW = ImGui::GetContentRegionAvail().x;
            const auto headerPos = ImGui::GetCursorScreenPos();
            if (s.iconKind == training::aim::glyph) aimIcon(*ImGui::GetWindowDrawList(), headerPos, 40.f, theme);
            else if (s.iconKind == training::rings::glyph) paintIcon(*ImGui::GetWindowDrawList(), iconTexture(ringsIcon_.get()), headerPos, 40.f, theme);
            else if (s.iconKind == training::benchmark::glyph) paintIcon(*ImGui::GetWindowDrawList(), iconTexture(benchmarkIcon_.get()), headerPos, 40.f, theme);
            else if (s.iconKind == training::workshopGlyph) paintIcon(*ImGui::GetWindowDrawList(), iconTexture(workshopIcon_.get()), headerPos, 40.f, theme);
            else paintPlaylistGlyph(*ImGui::GetWindowDrawList(), headerPos, 40.f, s.iconKind, theme, warmupIcons);
            ImGui::Dummy({40.f, 40.f});
            ImGui::SameLine(0, 11);
            ImGui::BeginGroup();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 2.f});
            menuHeading(s.iconKind == static_cast<int>(training::Exercise::striker) ? "Striker" : s.modeLabel.c_str(),
                        24.f / ImGui::GetFontSize(), theme.text, 24.f, headings);
            if (!s.tierLabel.empty()) ImGui::TextDisabled("%s", s.tierLabel.c_str());
            ImGui::PopStyleVar();
            ImGui::EndGroup();
            if (training::developerFeaturesEnabled()) {
                ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - checklistButtonWidth);
                if (menu.button("Checklist", {checklistButtonWidth, 36.f})) openChecklist(false);
            }
            const auto panelMin = ImVec2{headerPos.x, headerPos.y + summaryHeaderH};
            const ImVec2 panelMax{panelMin.x + availW, headerPos.y + ImGui::GetWindowContentRegionMax().y - ImGui::GetWindowContentRegionMin().y};
            ImGui::SetCursorScreenPos(panelMin);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
            ImGui::BeginChild("##summary_body", {0, -summaryFooterH}, false);
            ImGui::PopStyleColor();
            SummaryView view{theme, headings, iconTexture(trophyIcon_.get()), smallIconTexture(warmupIcon_.get()),
                             ImGui::GetContentRegionAvail().x};
            paintRunSummary(view, s, theme);
            summaryContentHeight_ = view.height() + SummaryView::gap;
            ImGui::EndChild();

            const float fTop = panelMax.y - summaryFooterH;
            menu.content = true;
            const bool warmupContinue = s.isWarmupBlock && s.warmupHasNext;
            const std::string primaryLabel = warmupContinue
                ? (std::string{"Next: "} + s.warmupNextTitle)
                : std::string{"Play Again"};
            const char* closeLabel = warmupContinue ? "Exit" : "Continue";
            const float closeW = warmupContinue ? (menu.controller() ? 104.f : 96.f) : (s.isWarmupBlock ? 130.f : 140.f);
            const float leftPlayW = s.isWarmupBlock && !warmupContinue ? 142.f : 150.f;
            const std::string extendLabel = std::to_string(progress.warmupPickedMinutes)
                + (progress.warmupPickedMinutes == 1 ? " more minute" : " more minutes");
            const float extendW = s.isWarmupBlock
                ? std::max(140.f, ImGui::CalcTextSize(extendLabel.c_str()).x + (menu.controller() ? 56.f : 28.f)) : 0.f;
            const float primaryW = warmupContinue
                ? std::clamp(ImGui::CalcTextSize(primaryLabel.c_str()).x + (menu.controller() ? 58.f : 36.f),
                             156.f, std::max(156.f, availW - closeW - extendW - 24.f))
                : leftPlayW;
            const float fY = fTop + summaryFooterH - 40.f;
            ImGui::SetCursorScreenPos({warmupContinue ? panelMax.x - primaryW : panelMin.x, fY});
            // Space always takes the onward action, so between warmup modes it means Next.
            const int space = ImGui::GetKeyIndex(ImGuiKey_Space);
            const bool spacePressed = space >= 0 && ImGui::IsKeyPressed(space, false);
            if (theme.board) pushPrimary(theme, 0.f);
            const bool primaryPressed = menu.actionButton(primaryLabel.c_str(), "##summary_primary", {primaryW, 40},
                                                          warmupContinue ? 11 : 14,
                                                          training::MenuSound::accept, false);
            if (theme.board) ImGui::PopStyleColor(4);
            // Cross is also jump, so a press left over from play must not skip the summary as it appears.
            const bool settled = ImGui::GetTime() - summaryOpenedAt_ >= .5;
            const bool playAgain = primaryPressed || (warmupContinue
                ? spacePressed || (settled && menu.input(training::menuAccept)) : menu.input(training::menuPlay));
            if (playAgain && !outsideClick) {
                menu.sound = training::MenuSound::accept;
                dismissSummary = true;
                progress.summaryReady = false;
                { std::lock_guard lock(uiMutex_); view_.summaryReady = false; }
                if (warmupContinue) request = Action::advanceWarmup;
                else if (s.isWarmupBlock || s.iconKind == 6) request = Action::startWarmup;
                else if (s.iconKind == training::freeplay::glyph) {
                    restoreFreeplaySelection();
                    request = Action::startFreeplayMode;
                }
                else if (s.iconKind == training::aim::glyph) { settings.aim = progress.applied.aim; changed = true; request = Action::startAim; }
                else if (s.iconKind == training::rings::glyph) request = Action::replayRings;
                else if (s.iconKind == 7) request = Action::startDaily;
                else if (s.iconKind == 5) request = Action::startMatchFlow;
                else if (s.iconKind == 4) request = Action::startGroundGame;
                else if (s.iconKind == 3) request = Action::startDefense;
                else request = Action::start;
                open = false;
            }
            if (s.isWarmupBlock) {
                const float leftEnd = panelMin.x + (warmupContinue ? closeW : primaryW);
                const float rightStart = panelMax.x - (warmupContinue ? primaryW : closeW);
                ImGui::SetCursorScreenPos({std::clamp(std::floor((leftEnd + rightStart - extendW) * .5f),
                                                      leftEnd + 8.f, std::max(leftEnd + 8.f, rightStart - extendW - 8.f)), fY});
                const bool extendPressed = menu.actionButton(extendLabel.c_str(), "##summary_extend", {extendW, 40.f}, 13,
                                                             training::MenuSound::accept, false);
                if ((extendPressed || (settled && menu.input(training::menuMaps))) && !outsideClick) {
                    menu.sound = training::MenuSound::accept;
                    dismissSummary = true;
                    progress.summaryReady = false;
                    {
                        std::lock_guard lock(uiMutex_);
                        view_.summaryReady = false;
                    }
                    request = Action::extendWarmup;
                    open = false;
                }
            }
            const bool hasStats = !s.isWarmupBlock && s.attempts > 0 && s.iconKind >= 0 && s.iconKind <= 2;
            if (hasStats) {
                constexpr float statsW = 140.f;
                ImGui::SetCursorScreenPos({std::floor((panelMin.x + panelMax.x - statsW) * .5f), fY});
                if ((menu.actionButton("All Stats", "##summary_stats", {statsW, 40}, 13, training::MenuSound::accept, false)
                        || menu.input(training::menuMaps)) && !outsideClick) {
                    menu.sound = training::MenuSound::accept;
                    dismissSummary = true;
                    progress.summaryReady = false;
                    { std::lock_guard lock(uiMutex_); view_.summaryReady = false; }
                    resetMenuFocus_ = true;
                    trainingPage_ = MenuPage::shooting;
                    menuPage_ = MenuPage::stats;
                    statsTab_ = 1 + s.iconKind;
                    statsChoice_ = {};
                }
            }
            ImGui::SetCursorScreenPos({warmupContinue ? panelMin.x : panelMax.x - closeW, fY});
            // Between warmup modes only the labelled Circle exits.
            const bool closeAccept = !warmupContinue && (((!s.isWarmupBlock || settled) && menu.input(training::menuAccept)) || spacePressed);
            if (menu.actionButton(closeLabel, "##summary_close", {closeW, 40}, warmupContinue ? 12 : 11, training::MenuSound::back, false)
                || closeAccept || outsideClick) {
                menu.sound = training::MenuSound::back;
                dismissSummary = true;
                progress.summaryReady = false;
                {
                    std::lock_guard lock(uiMutex_);
                    view_.summaryReady = false;
                    if (s.isWarmupBlock) view_.warmupActive = false;
                }
                if (s.isWarmupBlock) {
                    progress.warmupActive = false;
                    leaveSummary(true);
                }
                else resetMenuFocus_ = true;
                switch (s.isWarmupBlock ? 6 : s.iconKind) {
                case 3: menuPage_ = MenuPage::defense; break;
                case 4: menuPage_ = MenuPage::groundGame; break;
                case 5: menuPage_ = MenuPage::matchFlow; break;
                case 6: menuPage_ = MenuPage::home; break;
                case 7: menuPage_ = MenuPage::daily; break;
                case training::freeplay::glyph: menuPage_ = MenuPage::freeplay; break;
                case training::aim::glyph: menuPage_ = MenuPage::aim; break;
                case training::rings::glyph: menuPage_ = MenuPage::rings; break;
                default: menuPage_ = MenuPage::shooting; break;
                }
            }
        }
        ImGui::End();
