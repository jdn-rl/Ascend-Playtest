// Render: the Ground Game and Offense pages. Included by TrainingWindow.cpp.

            menuHeading(groundPage ? "Opponent Rank" : "Opponent Difficulty",
                        22.f / ImGui::GetFontSize(), theme.text, 0, headings);
            const float rankWidth = std::min(760.f, ImGui::GetContentRegionAvail().x);
            if (flowPage) {
                int tier = training::offenseDifficulty(settings.matchFlowRank);
                if (choiceButtons(menu, training::mechanicsTierNames.data(), 3, tier, theme, rankWidth)) {
                    settings.matchFlowRank = training::offenseBotRanks[tier];
                    changed = true;
                }
            } else {
                constexpr std::array rankRanges{"Bronze-Gold", "Platinum-Diamond", "Champion-Grand Champion", "SSL"};
                constexpr std::array<int, 4> rangeLows{0, 3, 5, 7};
                constexpr std::array rankPairs{std::pair{0, 5}, std::pair{1, 2}, std::pair{3, 4}, std::pair{6, 6}};
                const int selectedRank = settings.groundRank;
                int band = selectedRank <= 2 ? 0 : selectedRank <= 4 ? 1 : selectedRank <= 6 ? 2 : 3;
                const auto guides = rankGuides(rankPairs, rankRanges);
                if (choiceButtons(menu, rankRanges.data(), static_cast<int>(rankRanges.size()), band, theme, rankWidth, guides)) {
                    settings.groundRank = rangeLows[band];
                    changed = true;
                }
            }
            ImGui::Spacing();
            const int bSlot = groundPage ? 4 : 5;
            const bool boostChanged = settingSwitch(menu, "Unlimited Boost", settings.unlimitedBoost[bSlot], theme, 344.f);
            changed |= boostChanged;
            if (!settings.unlimitedBoost[bSlot]) {
                int limitedChoice = settings.realisticBoost[bSlot] ? 1 : 0;
                ImGui::PushID("bot_boost_amount");
                if (boostChanged) menu.focus(training::limitedBoostNames[limitedChoice]);
                if (choiceButtons(menu, training::limitedBoostNames.data(), 2, limitedChoice, theme, 344.f)) {
                    settings.realisticBoost[bSlot] = limitedChoice == 1;
                    changed = true;
                }
                ImGui::PopID();
            }
