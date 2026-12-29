// Render: the Freeplay page. Included by TrainingWindow.cpp.

            auto& options = settings.freeplayOptions;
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
            ImGui::BeginChild("##freeplay_options", {width, bodyHeight - 6.f}, false);
            const float optionsScroll = menu.scrollSide(1);
            ImGui::SetWindowFontScale(1.18f);
            constexpr float labelColumn = 138.f;
            const float scrollbarGutter = ImGui::GetCurrentWindow()->ScrollbarY ? 0.f : ImGui::GetStyle().ScrollbarSize;
            const float controlWidth = ImGui::GetContentRegionAvail().x - scrollbarGutter;
            changed |= renderFreeplayModeOptions(menu, theme, headings, options, controlWidth,
                                                controlWidth >= 376.f ? labelColumn : 0.f, freeplayKeyboardDuration_);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Game Speed");
            ImGui::SameLine(labelColumn);
            changed |= menu.percentSlider("##freeplay_speed", settings.freeplaySpeedPercent,
                                          std::max(70.f, controlWidth - labelColumn), 25, 5, true);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 12.f);
            changed |= barrierOptions(menu, theme, headings, options.barrier, options.movement,
                                      lastFreeplayBarrierDifficulty_, lastFreeplayMovingMode_, controlWidth, 0.f, true);
            const float previewSpace = ImGui::GetWindowHeight() - ImGui::GetCursorPosY();
            const float previewHeight = std::clamp(previewSpace - 5.f, 55.f, 155.f);
            barrierPreview(theme, options.barrier, options.movement, settings.blockerColor,
                           controlWidth, previewHeight, {}, std::nullopt, false, 90.f, settings.customBlockerColor);
            menu.anchorScrolledFocus(optionsScroll);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
            ImGui::SameLine(0.f, gap);
            menu.column = 2;
            ImGui::BeginGroup();
            changed |= renderArenaPicker(menu, theme, headings, arenas.get(), settings,
                                         {settings.freeplayArena, settings.freeplayRandomFavorite, settings.recentArenas},
                                         arenaSearch_, arenaFiltersOpen_, arenaFavoritesTab_, pendingArenaPins_,
                                         arenaFavoriteTarget, resetArenaScroll_.exchange(false), width, bodyHeight, arenaTexture);
            ImGui::EndGroup();
            menu.column = 0;
            sideSwitchBadge(menu, theme, {divideX, std::floor(origin.y + bodyHeight * .5f)});
