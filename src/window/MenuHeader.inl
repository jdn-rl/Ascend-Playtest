// Render: the main window's brand, tabs and top buttons. Included by TrainingWindow.cpp.

        if (hideMainForStandalone) ImGui::PushClipRect({0, 0}, {0, 0}, true);
        const auto mainWinSize = ImGui::GetWindowSize();
        menuLastWidth_ = mainWinSize.x;
        menuLastHeight_ = mainWinSize.y;
        ImGui::SetWindowFontScale(1.18f);
        auto& chrome = *ImGui::GetWindowDrawList();
        const auto chromeMin = ImGui::GetWindowPos();
        const ImVec2 chromeMax{chromeMin.x + mainWinSize.x, chromeMin.y + mainWinSize.y};
        constexpr float panelPadding = 12;
        constexpr float tabHeight = 36;
        const auto gearTexture = iconTexture(settingsIcon_.get());
        const auto trainingTexture = iconTexture(customTrainingIcon_.get());
        const auto statsTexture = smallIconTexture(statsIcon_.get());
        auto* brandLogo = iconTexture(trainingIcon_.get());
        const bool controllerClose = menu.controller();
        constexpr float headerButtonHeight = 42.f, streakIconSize = 22.f;
        const float closeWidth = controllerClose ? 90.f : 42.f;
        char streakCount[12];
        std::snprintf(streakCount, sizeof(streakCount), "%d", progress.trainingStreak);
        const float streakChipW = 8.f + streakIconSize + 5.f + headings.width(streakCount, 19.f) + 10.f;
        const auto checklistButton = [&](float x, float y) {
            if (!training::developerFeaturesEnabled()) return;
            ImGui::SetCursorScreenPos({x, y});
            if (menu.button("Checklist", {checklistButtonWidth, headerButtonHeight})) openChecklist(false);
        };
        const auto streakButton = [&](float x, float y) {
            ImGui::SetCursorScreenPos({x, y});
            const auto chipMin = ImGui::GetCursorScreenPos();
            const ImVec2 chipMax{chipMin.x + streakChipW, chipMin.y + headerButtonHeight};
            auto& dl = *ImGui::GetWindowDrawList();
            if (!theme.board) {
                const bool activeStreak = progress.trainingStreak > 0;
                const ImVec4 chipTint = activeStreak ? theme.accent : theme.secondary;
                dl.AddRectFilled(chipMin, chipMax, color(blend(theme.panel, chipTint, .16f)), 10.f);
                dl.AddRect(chipMin, chipMax, color(blend(theme.panel, chipTint, .48f)), 10.f);
            }
            if (ImGui::InvisibleButton("##header_training_streak", {streakChipW, headerButtonHeight})) {
                navigate(MenuPage::stats);
                menu.sound = training::MenuSound::accept;
            }
            const float iconY = chipMin.y + (headerButtonHeight - streakIconSize) * .5f;
            if (theme.board && progress.trainingStreak > 0)
                paintIconGlow(dl, {chipMin.x + 8.f, iconY}, streakIconSize, theme, glyphGlow(6));
            paintStreakBadge(dl, {chipMin.x + 8.f, iconY}, streakIconSize, progress.trainingStreak, theme,
                             smallIconTexture(warmupIcon_.get()));
            headings.paint(dl, streakCount, 19.f, {chipMin.x + 8.f + streakIconSize + 5.f, iconY}, color(theme.text));
        };
        const auto closeButton = [&](float x, float y) {
            ImGui::SetCursorScreenPos({x, y});
            if (controllerClose && !controllerCanClose()) return;
            const bool closePressed = controllerClose && controllerCanClose()
                ? menu.actionButton("Close", "##close_menu", {closeWidth, headerButtonHeight},
                                    menuShortcutHoldProgress_ > 0.f ? settings.controllerButton : 12,
                                    training::MenuSound::back, false, menuShortcutHoldProgress_)
                : controllerClose && menuShortcutHoldProgress_ > 0.f
                    ? menu.actionButton("Close", "##close_menu", {closeWidth, headerButtonHeight}, settings.controllerButton,
                                        training::MenuSound::back, false, menuShortcutHoldProgress_)
                : menu.button(controllerClose ? "Close###close_menu" : "X###close_menu", {closeWidth, headerButtonHeight},
                              training::MenuSound::back, false);
            if (closePressed) open = false;
        };
        const auto developerTag = [&](ImVec2 at) {
#if BT_DEV_BUILD
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), 14.f, at, color(theme.secondary),
                training::developerFeaturesEnabled() ? "Developer" : "Developer - Sharable Preview");
#elif BT_PLAYTEST_BUILD
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), 14.f, at, color(theme.secondary), "Playtest");
#else
            (void)at;
#endif
        };
        const auto tabs = [&](float tabWidth) {
            auto& draw = *ImGui::GetWindowDrawList();
            const auto shoulder = [&](int button) {
                const auto pos = ImGui::GetCursorScreenPos();
                buttonGlyph(draw, {pos.x + 15, pos.y + tabHeight * .5f}, button, theme, menu.playStation(), nullptr,
                            menu.buttonIcon(button));
                ImGui::Dummy({30, tabHeight});
            };
            // The shoulder glyphs bracket the whole strip; nothing sits between the tabs.
            if (menu.controller()) {
                shoulder(9);
                ImGui::SameLine();
            }
            if (menuTab(menu, "Training", trainingTexture, tabWidth,
                        !tabPage(menuPage_), theme) && menuPage_ != MenuPage::home) {
                navigate(tabPage(menuPage_) ? trainingPage_ : MenuPage::home);
            }
            const auto firstTab = ImGui::GetItemRectMin();
            const auto order = tabOrder();
            float underline = 0.f, step = 0.f;
            for (std::size_t i = 1; i < order.size(); ++i) {
                const auto page = order[i];
                const bool shown = menuPage_ == page;
                ImGui::SameLine();
                const bool pressed = page == MenuPage::replays
                    ? menuTab(menu, "Replays", nullptr, tabWidth, shown, theme, false, true)
                    : page == MenuPage::stats ? menuTab(menu, "Stats", statsTexture, tabWidth, shown, theme)
                    : menuTab(menu, "Settings", gearTexture, tabWidth, shown, theme);
                if (i == 1) step = ImGui::GetItemRectMin().x - firstTab.x;
                if (shown) underline = static_cast<float>(i);
                if (pressed && !shown) navigate(page);
            }
            if (menu.controller()) {
                ImGui::SameLine();
                shoulder(10);
            }
            if (theme.board) {
                const float target = underline;
                if (!menu.animate() || menuTabPosition_ < 0.f || std::abs(menuTabPosition_ - target) < .004f) {
                    menuTabPosition_ = target;
                } else {
                    menuTabPosition_ = std::lerp(menuTabPosition_, target, 1.f - std::exp(-io.DeltaTime / .038f));
                }
                const float x = std::round(firstTab.x + step * menuTabPosition_);
                const float y = firstTab.y + tabHeight + 9.f;
                draw.AddRectFilled({x, y}, {x + tabWidth, y + 4.f}, color(secondAccent(theme)));
            }
        };
        const int tabsShown = static_cast<int>(tabOrder().size());
        const float tabGaps = ImGui::GetStyle().ItemSpacing.x * static_cast<float>(menu.controller() ? tabsShown + 1 : tabsShown - 1);
        const float shoulderSpace = menu.controller() ? 60.f : 0.f;
        ImVec2 panelMin, panelMax;
        float tabsBottom = 0.f;
        ImVec4 headerColor;
        auto& panel = *ImGui::GetWindowDrawList();
        const auto divider = [&](float y) {
            panel.AddLine({panelMin.x + panelPadding, y}, {panelMax.x - panelPadding, y},
                          color(tinted(theme, .24f)));
        };
        if (theme.board) {
            // One band holds the brand, the tabs and the utilities.
            constexpr float border = 2.f, bandHeight = 66.f, logoSize = 40.f, wordmarkSize = 30.f;
            panelMin = {chromeMin.x + border, chromeMin.y + border + bandHeight};
            panelMax = {chromeMax.x - border, chromeMax.y - border};
            tabsBottom = panelMin.y;
            headerColor = theme.festive
                ? ImVec4{training::holiday::pineHeader.r / 255.f, training::holiday::pineHeader.g / 255.f,
                         training::holiday::pineHeader.b / 255.f, 1.f}
                : uiColor(training::board::header);
            const float bandTop = chromeMin.y + border;
            panel.PushClipRect({0.f, 0.f}, display, false);
            if (!hideMainForStandalone) {
                // A soft shadow lifts the menu off the arena. The edge itself is near black with a hairline
                // inside it that catches a little of the Menu Color along the top.
                constexpr float rounding = 10.f;
                for (int spread = 14; spread > 0; spread -= 2)
                    panel.AddRectFilled({chromeMin.x - spread, chromeMin.y - spread + 4.f},
                                        {chromeMax.x + spread, chromeMax.y + spread + 4.f},
                                        IM_COL32(0, 0, 0, 13), rounding + spread);
                panel.AddRectFilled(chromeMin, chromeMax, IM_COL32(8, 8, 9, 255), rounding);
                {
                    const Dithered dithered{panel, theme.panel};
                    const int wash = panel.VtxBuffer.Size;
                    panel.AddRectFilled({chromeMin.x + 1.f, chromeMin.y + 1.f}, {chromeMax.x - 1.f, chromeMax.y - 1.f},
                                        IM_COL32_WHITE, rounding - 1.f);
                    ImGui::ShadeVertsLinearColorGradientKeepAlpha(&panel, wash, panel.VtxBuffer.Size,
                        {chromeMin.x, tabsBottom}, {chromeMin.x, panelMax.y},
                        color(blend(blend(theme.panel, theme.text, .03f), theme.accent, .026f)), color(theme.panel));
                }
                panel.AddRectFilled({chromeMin.x + 1.f, chromeMin.y + 1.f}, {chromeMax.x - 1.f, tabsBottom},
                                    color(headerColor), rounding - 1.f, ImDrawCornerFlags_Top);
                const int edge = panel.VtxBuffer.Size;
                panel.AddRect({chromeMin.x + 1.f, chromeMin.y + 1.f}, {chromeMax.x - 1.f, chromeMax.y - 1.f},
                              IM_COL32_WHITE, rounding - 1.f);
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(&panel, edge, panel.VtxBuffer.Size,
                    chromeMin, {chromeMin.x, chromeMin.y + 220.f},
                    color(blend(theme.panel, secondAccent(theme), .42f)), color(blend(theme.panel, theme.text, .10f)));
                if (theme.festive) {
                    const double now = ImGui::GetTime();
                    paintSnow(panel, {chromeMin.x + 2.f, chromeMin.y + 2.f}, {chromeMax.x - 2.f, chromeMax.y - 2.f},
                              theme, now);
                    paintStringLights(panel, {chromeMin.x + 12.f, chromeMin.y + 2.f}, mainWinSize.x - 24.f, now);
                }
            }
            panel.PopClipRect();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0, 0, 0, 0});
            const float left = panelMin.x + panelPadding, right = panelMax.x - 8.f;
            const float buttonY = bandTop + (bandHeight - headerButtonHeight) * .5f;
            const float logoWidth = brandLogo ? logoSize * brandLogoAspect : 0.f;
            if (brandLogo) {
                const float y = bandTop + (bandHeight - logoSize) * .5f;
                panel.PushClipRect(chromeMin, chromeMax, hideMainForStandalone);
                paintIconGlow(panel, {left, y}, ImVec2{logoWidth, logoSize}, theme, iconGlow(brandLogo));
                panel.PopClipRect();
                panel.AddImage(brandLogo, {left, y}, {left + logoWidth, y + logoSize}, {0, 0}, {1, 1}, color(theme.accent));
                // The ball's top sits a little under a quarter of the way down the artwork.
                if (theme.festive && !hideMainForStandalone) {
                    panel.PushClipRect(chromeMin, chromeMax, false);
                    paintSantaHat(panel, {left + logoWidth * .50f, y + logoSize * .33f}, logoSize * .36f);
                    panel.PopClipRect();
                }
            }
            const float wordLeft = left + logoWidth + 6.f;
            brandHeadings.paint(panel, "ASCEND", wordmarkSize,
                                {wordLeft, bandTop + (bandHeight - wordmarkSize) * .5f - 2.f}, color(theme.text));
            developerTag({wordLeft + 1.f, bandTop + bandHeight - 17.f});
            const float closeX = right - closeWidth;
            // A controller only closes Ascend from Home. Elsewhere the others take the button's room.
            const float chipX = (controllerClose && !controllerCanClose() ? right : closeX - 6.f) - streakChipW;
            const float checklistX = chipX - (training::developerFeaturesEnabled() ? checklistButtonWidth + 6.f : 0.f);
            // A fourth tab, and the shoulder glyphs, need the room the wordmark's margin took.
            const float tabsLeft = wordLeft + brandHeadings.width("ASCEND", wordmarkSize) + (tabsShown > 3 ? 14.f : 40.f);
            const float tabWidth = std::clamp((checklistX - 6.f - tabsLeft - tabGaps - shoulderSpace) / static_cast<float>(tabsShown), 80.f, 124.f);
            ImGui::SetCursorScreenPos({tabsLeft, bandTop + (bandHeight - tabHeight) * .5f});
            const ImVec2 tabsAt = ImGui::GetCursorScreenPos();
            checklistButton(checklistX, buttonY);
            streakButton(chipX, buttonY);
            closeButton(closeX, buttonY);
            ImGui::SetCursorScreenPos(tabsAt);
            tabs(tabWidth);
            ImGui::PopStyleColor();
            ImGui::SetCursorScreenPos({panelMin.x, tabsBottom + 1});
        } else {
            chrome.PushClipRect(chromeMin, chromeMax, false);
            if (!hideMainForStandalone) {
                fillGradient(chrome, {chromeMin.x + 1.f, chromeMin.y + 1.f}, {chromeMax.x - 1.f, chromeMax.y - 1.f},
                             blend(theme.background, theme.accent, lightTheme ? .04f : .09f),
                             theme.background, 15.f);
            }
            chrome.PopClipRect();
            ImGui::SetCursorPosY(12.f);
            const float headerWidth = ImGui::GetContentRegionAvail().x;
            const float right = ImGui::GetCursorPosX() + headerWidth;
            constexpr float logoSize = 54.f;
            const float titleSpace = headerWidth - logoSize * brandLogoAspect - closeWidth - streakChipW - 35
                - (training::developerFeaturesEnabled() ? checklistButtonWidth + 12.f : 0.f);
            const float titleSize = brandHeadings.width("ASCEND", 40.f) + 11.f
                + brandHeadings.width("TRAINING", 20.f) <= titleSpace ? 40.f : 30.f;
            const float trainingSize = titleSize * .5f;
            const auto titleOrigin = ImGui::GetCursorScreenPos();
            auto headerGlow = theme.accent;
            headerGlow.w = lightTheme ? .06f : .12f;
            // The window draw list is clipped inside the padding; paint the glow against the whole
            // window and let it fade out before the edge so it never ends in a hard line.
            const float glowCenterX = titleOrigin.x + 65.f;
            chrome.PushClipRect(chromeMin, chromeMax, false);
            paintGlow(chrome, {glowCenterX, titleOrigin.y + 26.f},
                      {std::min(109.f, glowCenterX - chromeMin.x - 2.f), 36.f}, headerGlow);
            chrome.PopClipRect();
            headingWithIcon("ASCEND", titleSize / ImGui::GetFontSize(), brandLogo, logoSize, theme, brandHeadings, {}, true);
            const float titleLeft = titleOrigin.x + (brandLogo ? logoSize * brandLogoAspect + 9.f : 0.f);
            const auto inkBottom = [&](std::string_view text, float size) {
                const auto* font = brandHeadings.nearest(size);
                if (!font) font = ImGui::GetFont();
                float bottom = 0.f;
                for (const char letter : text) bottom = std::max(bottom, font->FindGlyph(letter)->Y1);
                return bottom * size / font->FontSize;
            };
            const float wordmarkBottom = titleOrigin.y + (logoSize - titleSize) * .5f + inkBottom("ASCEND", titleSize);
            brandHeadings.paint(chrome, "TRAINING", trainingSize,
                {titleLeft + brandHeadings.width("ASCEND", titleSize) + 11.f,
                 wordmarkBottom - inkBottom("TRAINING", trainingSize)}, color(theme.secondary));
            developerTag({titleOrigin.x + (brandLogo ? logoSize * brandLogoAspect + 9.f : 0.f),
                          titleOrigin.y + logoSize - 9.f});
            const float screenLeft = titleOrigin.x - ImGui::GetCursorStartPos().x;
            const float chipX = right - closeWidth - streakChipW - 10.f;
            const float rowY = titleOrigin.y + (logoSize - headerButtonHeight) * .5f;
            checklistButton(screenLeft + chipX - checklistButtonWidth - 12.f, rowY);
            streakButton(screenLeft + chipX, rowY);
            closeButton(screenLeft + right - closeWidth, rowY);
            ImGui::SetCursorScreenPos({titleOrigin.x, titleOrigin.y + logoSize + 6.f});
            panelMin = ImGui::GetCursorScreenPos();
            const auto panelSize = ImGui::GetContentRegionAvail();
            panelMax = {panelMin.x + panelSize.x, panelMin.y + panelSize.y};
            tabsBottom = panelMin.y + 2 * panelPadding + tabHeight;
            headerColor = lightTheme ? blend(theme.background, theme.panel, .34f)
                                     : blend(theme.background, theme.panel, .56f);
            fillGradient(panel, panelMin, panelMax, blend(theme.panel, theme.accent, lightTheme ? .09f : .17f),
                         blend(theme.panel, theme.background, lightTheme ? .06f : .25f), 12.f);
            panel.AddRectFilled(panelMin, {panelMax.x, tabsBottom}, color(headerColor), 12.f, ImDrawCornerFlags_Top);
            panel.AddRect(panelMin, panelMax, color(tinted(theme, .22f)), 12);
            ImGui::SetCursorScreenPos({panelMin.x + panelPadding, panelMin.y + panelPadding});
            tabs(std::min(148.f, (panelSize.x - 2 * panelPadding - tabGaps - shoulderSpace) / 3.f));
            divider(tabsBottom);
            ImGui::SetCursorScreenPos({panelMin.x, tabsBottom + 1});
        }
