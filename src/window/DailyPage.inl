// Render: the Daily Challenge page. Included by TrainingWindow.cpp.

            const float availW = ImGui::GetContentRegionAvail().x;
            auto& dl = *ImGui::GetWindowDrawList();
            const int bracket = training::rankTierToBracket(progress.detectedRankTier);
            constexpr std::array bracketLabels{"Bronze - Platinum", "Diamond - Champion", "GC - SSL"};
            const auto rankIcon = smallIconTexture(rankIcons_[training::rankTierIconIndex(progress.detectedRankTier)].get());
            {
                const auto topMin = ImGui::GetCursorScreenPos();
                const ImVec2 topMax{topMin.x + availW, topMin.y + 84.f};
                fillGradient(dl, topMin, topMax, cardTint(theme, theme.light ? .12f : .19f),
                             blend(theme.panel, theme.background, .39f), 12.f);
                outlineGradient(dl, topMin, topMax, theme, 12.f);
                ImGui::SetCursorScreenPos({topMin.x + 14.f, topMin.y + 10.f});
                if (rankIcon) {
                    paintIconGlow(dl, ImGui::GetCursorScreenPos(), 40.f, theme, iconGlow(rankIcon));
                    ImGui::Image(rankIcon, {40, 40});
                    ImGui::SameLine(0, 12);
                }
                ImGui::BeginGroup();
                menuHeading(training::rankTierLabel(progress.detectedRankTier), 20.f / ImGui::GetFontSize(), theme.text, 22, headings);
                ImGui::TextDisabled("Bracket: %s", bracketLabels[bracket]);
                ImGui::EndGroup();

                const float rightArea = topMax.x - 16.f;
                char stBuf[48];
                std::snprintf(stBuf, sizeof(stBuf), "Streak: %d days  |  Best streak: %d", progress.dailyStreak, progress.dailyBestStreak);
                const float stW = ImGui::CalcTextSize(stBuf).x;
                paintStreakBadge(dl, {rightArea - stW - 38.f, topMin.y + 26.f}, 30.f, progress.dailyStreak, theme,
                                 smallIconTexture(warmupIcon_.get()));
                dl.AddText({rightArea - stW, topMin.y + 32.f}, color(theme.text), stBuf);
                ImGui::SetCursorScreenPos({topMin.x, topMax.y + 12.f});
            }
            if (progress.dailyStreakRestore.standing == training::DailyStreakStanding::restorable) {
                const int daysLeft = progress.dailyStreakRestore.daysUntilExpiry;
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme.accent, "Your %d-day streak ended. Restore it %s.", progress.dailyStreakLapsed,
                                   daysLeft > 1 ? "by tomorrow" : "today");
                ImGui::SameLine(0, 14.f);
                if (menu.button("Restore Streak", {150.f, 34.f})) restoreDailyStreakRequested_ = true;
                ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                ImGui::TextWrapped("One restore every 6 months.");
                ImGui::PopStyleColor();
                ImGui::Spacing();
            }

            const bool isRace = progress.dailyRace;
            const char* dayTitle = isRace ? "Today's Race" : "Today's Objectives";
            const char* daySubtitle = isRace
                ? "Finish all five drills as fast as you can. The clock runs while a shot is in play."
                : "Complete all five objectives in order. A goal only counts if it meets the objective.";
            menuHeading(dayTitle, 20.f / ImGui::GetFontSize(), theme.text, 26.f, headings);
            ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
            ImGui::TextWrapped("%s", daySubtitle);
            ImGui::PopStyleColor();
            ImGui::Spacing();
            constexpr std::array slotNames{"Striker", "Double Taps", "Aerial Shots", "Defense", "Ground Game", "Flip Reset", "Rebound"};
            const float gap = 10.f;
            const int tilesPerRow = std::clamp(static_cast<int>((availW + gap) / 132.f), 1, training::dailyChallengeTarget);
            const float tileW = (availW - gap * (tilesPerRow - 1)) / tilesPerRow;
            const float wrapW = std::max(40.f, tileW - 16.f);
            auto* font = ImGui::GetFont();
            const float objFontSize = ImGui::GetFontSize() * .88f;
            float maxObjH = 0.f;
            for (int s = 0; s < training::dailyChallengeTarget; ++s) {
                const int k = std::clamp(progress.dailyPlanKinds[s], 0, 6);
                const int objKind = (isRace && k < 3) ? 0 : k;
                const std::string objLabel = training::dailyObjectiveLabel(objKind);
                maxObjH = std::max(maxObjH, font->CalcTextSizeA(objFontSize, FLT_MAX, wrapW,
                                                                objLabel.data(), objLabel.data() + objLabel.size()).y);
            }
            const float tileH = std::max(146.f, 108.f + maxObjH);
            for (int s = 0; s < training::dailyChallengeTarget; ++s) {
                if (s % tilesPerRow != 0) ImGui::SameLine(0, gap);
                const int k = std::clamp(progress.dailyPlanKinds[s], 0, 6);
                const int objKind = (isRace && k < 3) ? 0 : k;
                const std::string objLabel = training::dailyObjectiveLabel(objKind);
                const int glyphKind = k == 5 ? 2 : k == 6 ? 1 : k;
                const bool specialObjective = !isRace && (k == 1 || k == 2 || k == 5 || k == 6);
                const auto pMin = ImGui::GetCursorScreenPos();
                const ImVec2 pMax{pMin.x + tileW, pMin.y + tileH};
                fillGradient(dl, pMin, pMax,
                             cardTint(theme, specialObjective ? .22f : .12f),
                             blend(theme.panel, theme.background, .35f), 12.f);
                outlineGradient(dl, pMin, pMax, theme, 12.f);
                char numLabel[8];
                std::snprintf(numLabel, sizeof(numLabel), "#%d", s + 1);
                dl.AddText({pMin.x + 10.f, pMin.y + 8.f}, color(theme.secondary), numLabel);
                const ImVec2 glyph{pMin.x + (tileW - 38.f) * .5f, pMin.y + 24.f};
                paintIconGlow(dl, glyph, 38.f, theme, glyphGlow(glyphKind));
                paintPlaylistGlyph(dl, glyph, 38.f, glyphKind, theme, warmupIcons);
                const char* sName = slotNames[k];
                const float nameSize = ImGui::GetFontSize() * .93f;
                const auto sExt = font->CalcTextSizeA(nameSize, FLT_MAX, wrapW, sName);
                dl.AddText(font, nameSize, {pMin.x + (tileW - sExt.x) * .5f, pMin.y + 76.f - sExt.y * .5f},
                           color(theme.text), sName, nullptr, wrapW);
                dl.AddLine({pMin.x + 10.f, pMin.y + 92.f}, {pMax.x - 10.f, pMin.y + 92.f},
                           color(tinted(theme, .22f)));
                const ImVec2 objSize = font->CalcTextSizeA(objFontSize, FLT_MAX, wrapW,
                                                           objLabel.data(), objLabel.data() + objLabel.size());
                const float objX = pMin.x + 8.f + std::max(0.f, (wrapW - objSize.x) * .5f);
                const ImU32 objInk = color(specialObjective ? theme.accent : (isRace ? theme.secondary : theme.text));
                dl.AddText(font, objFontSize, {objX, pMin.y + 98.f}, objInk,
                           objLabel.data(), objLabel.data() + objLabel.size(), wrapW);
                ImGui::Dummy({tileW, tileH});
            }
            ImGui::Spacing();
            const bool doneToday = progress.lastCompletedUtcDay > 0 && progress.lastCompletedUtcDay == progress.dailyTodayUtc;
            if (doneToday) {
                if (auto trophy = iconTexture(trophyIcon_.get())) {
                    ImGui::Image(trophy, {20, 20});
                    ImGui::SameLine(0, 8);
                }
                if (progress.dailyBestTime > 0) {
                    ImGui::TextColored(theme.accent, "Completed today  |  Best time: %.2f s", progress.dailyBestTime);
                } else {
                    ImGui::TextColored(theme.accent, "Completed today");
                }
            }
