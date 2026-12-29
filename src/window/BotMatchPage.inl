// Render: the Bot Matches page. Included by TrainingWindow.cpp.

            namespace match = training::bot_match;
            constexpr float gap = 34.f;
            const float width = std::floor((ImGui::GetContentRegionAvail().x - gap) * .5f);
            const auto origin = ImGui::GetCursorScreenPos();
            const float bodyHeight = bodyEnd.y - origin.y - 7.f;
            const float divideX = origin.x + width + gap * .5f;
            ImGui::GetWindowDrawList()->AddLine({divideX, origin.y + 4.f},
                {divideX, origin.y + bodyHeight - 6.f}, color(tinted(theme, .18f)));
            menu.column = 1;
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, 7.f});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.f, 9.f});
            ImGui::BeginChild("##match_options", {width, bodyHeight - 6.f}, false);
            const float optionsScroll = menu.scrollSide(1);
            ImGui::SetWindowFontScale(1.08f);
            const float controlWidth = ImGui::GetContentRegionAvail().x;
            menuHeading("Mode", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
            int size = settings.botMatchSize - 1;
            if (choiceButtons(menu, match::sizeNames.data(), static_cast<int>(match::sizeNames.size()), size, theme, controlWidth)) {
                settings.botMatchSize = size + 1;
                changed = true;
            }
            ImGui::Dummy({0.f, 8.f});
            menuHeading("Difficulty", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
            for (int row = 0; row < 2; ++row) {
                int rank = settings.botMatchRank / 4 == row ? settings.botMatchRank % 4 : -1;
                const int count = std::min(4, static_cast<int>(match::rankButtons.size()) - row * 4);
                if (choiceButtons(menu, match::rankButtons.data() + row * 4, count, rank, theme, controlWidth)) {
                    settings.botMatchRank = row * 4 + rank;
                    changed = true;
                }
            }
            ImGui::PushTextWrapPos(controlWidth);
            ImGui::TextWrapped("Every bot plays at %s.", match::rangeText(settings.botMatchRank).c_str());
            ImGui::TextDisabled("%s", settings.botMatchSize == 1 ? "Bot ranks are estimates."
                : "Your teammates are bots at the same rank. Bot ranks are estimates.");
            ImGui::PopTextWrapPos();
            menu.anchorScrolledFocus(optionsScroll);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
            ImGui::SameLine(0.f, gap);
            menu.column = 2;
            ImGui::BeginGroup();
            changed |= renderArenaPicker(menu, theme, headings, arenas.get(), settings,
                                         {settings.botMatchArena, settings.botMatchRandomFavorite, settings.recentArenas, true},
                                         arenaSearch_, arenaFiltersOpen_, arenaFavoritesTab_, pendingArenaPins_,
                                         arenaFavoriteTarget, resetArenaScroll_.exchange(false), width, bodyHeight, arenaTexture);
            ImGui::EndGroup();
            menu.column = 0;
            sideSwitchBadge(menu, theme, {divideX, std::floor(origin.y + bodyHeight * .5f)});
