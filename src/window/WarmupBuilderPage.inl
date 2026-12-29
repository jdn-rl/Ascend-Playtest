// Render: the warmup routine builder. Included by TrainingWindow.cpp.
// The lineup across the top, the drills and their minutes on the left, and the picked drill's options beside them.

            const ImVec2 areaMin = ImGui::GetCursorScreenPos();
            const ImVec2 areaSize = ImGui::GetContentRegionAvail();
            auto& dl = *ImGui::GetWindowDrawList();
            const float body = ImGui::GetFontSize(), fine = std::floor(body * .82f);

            std::vector<std::size_t> visibleBlocks;
            std::vector<LineupPart> parts;
            int totalMinutes = 0;
            for (std::size_t i = 0; i < settings.warmupBlocks.size(); ++i) {
                const auto& block = settings.warmupBlocks[i];
                if (!training::modeOffered(block.target)) continue;
                visibleBlocks.push_back(i);
            }
            // The list reads top to bottom in the order the warmup plays.
            std::ranges::stable_sort(visibleBlocks, {}, [&](std::size_t i) { return settings.warmupBlocks[i].position; });
            for (const auto i : visibleBlocks) {
                const auto& block = settings.warmupBlocks[i];
                if (block.enabled && block.minutes > 0) {
                    parts.push_back({block.target, block.minutes});
                    totalMinutes += block.minutes;
                }
            }
            if (std::ranges::find(visibleBlocks, static_cast<std::size_t>(warmupBuilderDrill_)) == visibleBlocks.end()) {
                // It opens on the first drill already in the lineup.
                const auto first = std::ranges::find_if(visibleBlocks, [&](std::size_t i) { return settings.warmupBlocks[i].minutes > 0; });
                warmupBuilderDrill_ = static_cast<int>(first != visibleBlocks.end() ? *first : visibleBlocks.front());
            }

            constexpr float topHeight = 32.f, clearWidth = 82.f;
            const auto kickoff = totalMinutes == 0 ? std::string("Add minutes to a drill")
                : std::to_string(totalMinutes) + (totalMinutes == 1 ? " minute to kickoff" : " minutes to kickoff");
            headings.paint(dl, kickoff, 24.f, {areaMin.x, areaMin.y + 2.f}, color(totalMinutes ? theme.text : theme.secondary));
            // The controller starts on the picked drill's minutes, not on Clear.
            ImGui::PushID(warmupBuilderDrill_);
            menu.prefer("##warmup_duration");
            ImGui::PopID();
            ImGui::SetCursorScreenPos({areaMin.x + areaSize.x - clearWidth, areaMin.y});
            const bool clear = menu.button("Clear", {clearWidth, topHeight});
            constexpr float stripTop = topHeight + 8.f, stripHeight = 34.f;
            paintLineup(dl, theme, {areaMin.x, areaMin.y + stripTop}, areaSize.x, stripHeight, parts, warmupIcons, true);

            const float columnsTop = areaMin.y + stripTop + stripHeight + 32.f;
            const float columnsBottom = areaMin.y + areaSize.y;
            const float listWidth = std::min(330.f, std::floor(areaSize.x * .38f));
            const float rowGap = visibleBlocks.size() > 8 ? 3.f : visibleBlocks.size() > 6 ? 5.f : 6.f;
            constexpr float columnGap = 14.f;
            const float rowHeight = std::clamp(std::floor((columnsBottom - columnsTop - rowGap * (visibleBlocks.size() - 1))
                                                          / static_cast<float>(visibleBlocks.size())), 30.f, 56.f);
            const float stepperWidth = std::min(148.f, std::floor(listWidth * .46f));
            const float stepperHeight = std::min(36.f, rowHeight - 4.f);

            // ---- The drills ----
            float rowY = columnsTop;
            menu.column = 1;
            headings.paint(dl, menu.controller() ? "Top plays first. Select a drill, then up or down moves it."
                                                 : "Top plays first. Drag a drill to move it.",
                           15.f, {areaMin.x + headings.width(kickoff, 24.f) + 18.f, areaMin.y + 9.f}, color(theme.secondary));
            if (menu.controller() || !ImGui::IsMouseDown(0)) warmupDragged_ = -1;
            int moveFrom = -1, moveBy = 0; // Applied after the rows are drawn.
            for (std::size_t slot = 0; slot < visibleBlocks.size(); ++slot) {
                const auto i = visibleBlocks[slot];
                auto& block = settings.warmupBlocks[i];
                const int index = static_cast<int>(i);
                ImGui::PushID(index);
                const ImVec2 min{areaMin.x, rowY}, max{areaMin.x + listWidth, rowY + rowHeight};
                const bool selected = warmupBuilderDrill_ == index;
                dl.AddRectFilled(min, max, color(selected ? blend(theme.panel, theme.accent, .17f) : cardTint(theme, .14f)), boardRounding);
                if (selected) edgeOutline(dl, min, max, color(theme.accent), boardRounding);
                const float icon = std::min(32.f, rowHeight - 10.f);
                paintPlaylistGlyph(dl, {min.x + 10.f, std::floor(min.y + (rowHeight - icon) * .5f)}, icon,
                                   drillGlyph(block.target), theme, warmupIcons);
                headings.paint(dl, drillName(block.target), 19.f,
                               {min.x + 52.f, std::floor(min.y + (rowHeight - 19.f) * .5f)},
                               color(block.minutes > 0 ? theme.text : theme.secondary));
                // A click anywhere on the row picks its drill.
                if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) && ImGui::IsMouseHoveringRect(min, max)) {
                    warmupBuilderDrill_ = index;
                    warmupKeyboardBlock_ = index;
                    // The stepper has its own use for a press.
                    if (ImGui::GetIO().MousePos.x < max.x - stepperWidth - 8.f) warmupDragged_ = index;
                }
                if (warmupDragged_ == index && ImGui::IsMouseDragging(0)) {
                    const float y = ImGui::GetIO().MousePos.y;
                    edgeOutline(dl, min, max, color(theme.text), boardRounding);
                    if (y < min.y && slot > 0) moveFrom = static_cast<int>(slot), moveBy = -1;
                    else if (y > max.y && slot + 1 < visibleBlocks.size()) moveFrom = static_cast<int>(slot), moveBy = 1;
                }
                ImGui::SetCursorScreenPos({max.x - stepperWidth - 8.f, std::floor(min.y + (rowHeight - stepperHeight) * .5f)});
                if (menu.durationControl("##warmup_duration", block.minutes, {stepperWidth, stepperHeight},
                                         index, warmupKeyboardBlock_, 0, 15, nullptr, true)) {
                    block.enabled = block.minutes > 0;
                    warmupBuilderDrill_ = index;
                    changed = true;
                }
                // Under the controller the options follow the drill the focus is on.
                if (menu.controller() && menu.focused("##warmup_duration")) warmupBuilderDrill_ = index;
                if (const int step = menu.reorderStep("##warmup_duration");
                    (step < 0 && slot > 0) || (step > 0 && slot + 1 < visibleBlocks.size()))
                    moveFrom = static_cast<int>(slot), moveBy = step;
                ImGui::PopID();
                rowY += rowHeight + rowGap;
            }
            if (moveBy) {
                std::swap(visibleBlocks[static_cast<std::size_t>(moveFrom)], visibleBlocks[static_cast<std::size_t>(moveFrom + moveBy)]);
                for (std::size_t slot = 0; slot < visibleBlocks.size(); ++slot)
                    settings.warmupBlocks[visibleBlocks[slot]].position = static_cast<int>(slot);
                changed = true;
            }

            // ---- The picked drill's options ----
            bool browseWorkshop = false;
            auto& block = settings.warmupBlocks[static_cast<std::size_t>(warmupBuilderDrill_)];
            const ImVec2 paneMin{areaMin.x + listWidth + columnGap, columnsTop};
            const ImVec2 paneMax{areaMin.x + areaSize.x, columnsBottom};
            dl.AddRectFilled(paneMin, paneMax, color(cardTint(theme, .14f)), boardRounding);
            dl.AddRect(paneMin, paneMax, color(uiColor(training::board::divider)), boardRounding);
            menu.column = 2;
            ImGui::SetCursorScreenPos({paneMin.x + 14.f, paneMin.y + 8.f});
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8.f, 6.f});
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8.f, 5.f});
            ImGui::BeginChild("##warmup_options", {paneMax.x - paneMin.x - 22.f, paneMax.y - paneMin.y - 12.f}, false);
            ImGui::SetWindowFontScale(.94f);
            const float optionsScroll = menu.scrollSide(2);
            {
                ImGui::PushID(warmupBuilderDrill_);
                auto& pane = *ImGui::GetWindowDrawList();
                const float available = ImGui::GetContentRegionAvail().x - 6.f;
                const auto label = [&](const char* words) {
                    menuHeading(words, 17.f / ImGui::GetFontSize(), theme.secondary, 0, headings);
                };
                const auto title = ImGui::GetCursorScreenPos();
                constexpr float titleHeight = 32.f;
                paintPlaylistGlyph(pane, {title.x, title.y + 2.f}, 28.f, drillGlyph(block.target), theme, warmupIcons);
                headings.paint(pane, drillName(block.target), 22.f, {title.x + 38.f, title.y + 4.f}, color(theme.text));
                bool boostChanged = false;
                const bool hasBoostToggle = block.target <= 5 || block.target == training::rings::warmupTarget;
                if (hasBoostToggle) {
                    const float wide = ImGui::CalcTextSize("Unlimited Boost").x + 10.f + switchWidth;
                    ImGui::SetCursorScreenPos({title.x + available - wide, title.y + 1.f});
                    boostChanged = settingSwitch(menu, "Unlimited Boost", block.unlimitedBoost, theme, wide);
                    changed |= boostChanged;
                }
                ImGui::SetCursorScreenPos({title.x, title.y + titleHeight + 4.f});
                if (block.target <= 5 && !block.unlimitedBoost) {
                    int boost = block.realisticBoost ? 1 : 0;
                    if (boostChanged) menu.focus(training::limitedBoostNames[boost]);
                    if (choiceButtons(menu, training::limitedBoostNames.data(), 2, boost, theme, available)) {
                        block.realisticBoost = boost == 1;
                        changed = true;
                    }
                }
                if (block.target == training::rings::warmupTarget && !block.unlimitedBoost) {
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::TextUnformatted("Boost refills on each ring.");
                    ImGui::PopStyleColor();
                }
                if (block.target <= 2) {
                    const int first = block.target == 2 && aerialCatalog_ && aerialCatalog_->front().empty() ? 1 : 0;
                    const auto& names = block.target == 0 ? training::tierNames : training::mechanicsTierNames;
                    int tier = std::clamp(block.tier, first, 2) - first;
                    ImGui::PushID("warmup_difficulty");
                    label("Shot difficulty");
                    if (choiceButtons(menu, names.data() + first, 3 - first, tier, theme, available)) {
                        block.tier = tier + first;
                        changed = true;
                    }
                    ImGui::PopID();
                    // A block already runs for its own minutes, so there is no Timed here.
                    if (block.target != 2) {
                        constexpr std::array modes{0, 2, 3};
                        std::array<const char*, 3> names{};
                        for (std::size_t m = 0; m < modes.size(); ++m) names[m] = training::playModeNames[modes[m]];
                        int picked = block.playMode == 2 ? 1 : block.playMode == 3 ? 2 : 0;
                        label("Mode");
                        if (modeChoiceButtons(menu, names.data(), 3, picked, theme, available)) {
                            block.playMode = modes[static_cast<std::size_t>(picked)];
                            changed = true;
                        }
                    }
                    if (block.target == 1) changed |= settingSwitch(menu, "Allow Bounces", block.allowBounces, theme, available);
                }
                if (block.target == 3) {
                    label("Difficulty");
                    changed |= choiceButtons(menu, defense::recorded::tierLabels.data(), 3, block.tier, theme, available);
                }
                if (block.target == 4) {
                    constexpr std::array ranks{"Bronze", "Silver", "Gold", "Platinum", "Diamond",
                                               "Champion", "Grand Champion", "Supersonic Legend"};
                    label("Opponent rank");
                    changed |= preferenceCombo(menu, "##warmup_ground_rank", ranks, block.tier, -1, available);
                }
                if (block.target == 5) {
                    label("Opponent difficulty");
                    int tier = training::offenseDifficulty(block.tier);
                    if (choiceButtons(menu, training::mechanicsTierNames.data(), 3, tier, theme, available)) {
                        block.tier = training::offenseBotRanks[tier];
                        changed = true;
                    }
                }
                if (block.target == training::rings::warmupTarget) {
                    const int modeCount = static_cast<int>(training::rings::modeNames.size()) - !training::developerFeaturesEnabled();
                    int rMode = std::clamp(block.playMode, 0, modeCount - 1);
                    ImGui::PushID("warmup_rings_mode");
                    label("Mode");
                    if (modeChoiceButtons(menu, training::rings::modeNames.data(), modeCount, rMode, theme, available)) {
                        block.playMode = rMode;
                        changed = true;
                    }
                    ImGui::PopID();
                    if (rMode != static_cast<int>(training::rings::Mode::timeAttack)) {
                        label("Difficulty");
                        int rDiff = std::clamp(block.tier, 0, 2);
                        if (choiceButtons(menu, training::rings::difficultyNames.data(), 3, rDiff, theme, available)) {
                            block.tier = rDiff;
                            changed = true;
                        }
                    }
                    ImGui::Dummy({0.f, 4.f});
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::PushTextWrapPos(available);
                    ImGui::TextWrapped("%s", rMode == static_cast<int>(training::rings::Mode::timeAttack)
                        ? "Time Attack gets harder the longer you last."
                        : "Fly through rings above your Rings arena.");
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
                if (block.target == training::benchmark::warmupTarget) {
                    std::vector<std::string> benchmarkNames{"Most recent"};
                    std::string benchmarkInfo;
                    {
                        std::lock_guard lock(benchmarkMutex_);
                        for (const auto& saved : benchmarkHistory_.saved)
                            benchmarkNames.push_back(saved.name);
                        const int picked = std::clamp(block.tier, 0, static_cast<int>(benchmarkHistory_.saved.size()));
                        const training::benchmark::Plan& chosen = picked > 0
                            ? benchmarkHistory_.saved[static_cast<std::size_t>(picked - 1)].plan
                            : (benchmarkHistory_.last >= 0 && benchmarkHistory_.last < static_cast<int>(benchmarkHistory_.saved.size())
                                ? benchmarkHistory_.saved[static_cast<std::size_t>(benchmarkHistory_.last)].plan
                                : benchmarkHistory_.plan);
                        const auto order = chosen.order();
                        if (order.empty()) {
                            benchmarkInfo = "No mechanics selected on The Benchmark page yet.";
                        } else {
                            const int attempts = chosen.total();
                            benchmarkInfo = std::to_string(order.size()) + (order.size() == 1 ? " mechanic, " : " mechanics, ")
                                + std::to_string(attempts) + (attempts == 1 ? " attempt." : " attempts.");
                        }
                    }
                    label("Benchmark");
                    int picked = std::clamp(block.tier, 0, static_cast<int>(benchmarkNames.size()) - 1);
                    if (preferenceCombo(menu, "##warmup_benchmark_pick", benchmarkNames, picked, -1, available)) {
                        block.tier = picked;
                        changed = true;
                    }
                    ImGui::Dummy({0.f, 4.f});
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::PushTextWrapPos(available);
                    ImGui::TextWrapped("%s", benchmarkInfo.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
                if (block.target == training::bot_match::warmupTarget) {
                    label("Mode");
                    int matchSize = std::clamp(block.playMode, 0, 2);
                    if (choiceButtons(menu, training::bot_match::sizeNames.data(), 3, matchSize, theme, available)) {
                        block.playMode = matchSize;
                        changed = true;
                    }
                    constexpr std::array ranks{"Bronze", "Silver", "Gold", "Platinum", "Diamond",
                                               "Champion", "Grand Champion", "Supersonic Legend"};
                    label("Difficulty");
                    int matchRank = std::clamp(block.tier, 0, 7);
                    if (preferenceCombo(menu, "##warmup_bot_rank", ranks, matchRank, -1, available)) {
                        block.tier = matchRank;
                        changed = true;
                    }
                    ImGui::Dummy({0.f, 4.f});
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::PushTextWrapPos(available);
                    const auto note = "Play an offline match at " + training::bot_match::rangeText(matchRank) + ".";
                    ImGui::TextWrapped("%s", note.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
                if (block.target == training::aimWarmupTarget) {
                    label("Surface");
                    changed |= choiceButtons(menu, training::aim::surfaces.data(), 2, block.playMode, theme, available);
                    label("Start Distance");
                    changed |= choiceButtons(menu, training::aim::distances.data(), 3, block.tier, theme, available);
                    changed |= settingSwitch(menu, "Allow Bounces", block.allowBounces, theme, available);
                }
                if (block.target == training::workshopWarmupTarget) {
                    namespace ws = ascend::workshop;
                    const auto pick = std::string(block.mapId());
                    const auto* chosen = pick.empty() || pick == training::workshopRandomFavorite ? nullptr : workshop->find(pick);
                    const bool missing = !pick.empty() && pick != training::workshopRandomFavorite && !workshop->onDisk(pick);
                    std::vector<std::string> names{"Random", "Random Favorite"}, ids{"", std::string(training::workshopRandomFavorite)};
                    for (const auto& map : workshop->installed) {
                        names.push_back(map.name);
                        ids.push_back(map.id);
                    }
                    if (missing) { // Deleted since, or from a warmup someone shared.
                        if (!chosen && workshopMaps_) workshopMaps_->details(pick);
                        names.push_back(chosen ? chosen->name : "Map not installed");
                        ids.push_back(pick);
                    }
                    // Two maps can share a name, and a list needs different ones.
                    for (std::size_t i = 0; i < names.size(); ++i) names[i] += "##" + ids[i];
                    label("Map");
                    int at = static_cast<int>(std::ranges::find(ids, pick) - ids.begin());
                    const bool none = workshop->installed.empty() && !missing;
                    if (!none && preferenceCombo(menu, "##warmup_workshop_map", names, at, -1, available)) {
                        block.setMap(ids[static_cast<std::size_t>(at)]);
                        changed = true;
                    }
                    const bool transferring = workshop->transfer != ws::Transfer::none && workshop->transfer != ws::Transfer::failed;
                    if (missing && ws::downloadableId(pick)) {
                        if (transferring && workshop->transferId == pick) {
                            const float share = workshop->transfer == ws::Transfer::installing ? 1.f : workshop->size
                                ? static_cast<float>(static_cast<double>(workshop->done) / static_cast<double>(workshop->size)) : 0.f;
                            ImGui::Dummy({0.f, 4.f});
                            const auto bar = ImGui::GetCursorScreenPos();
                            pane.AddRectFilled(bar, {bar.x + available, bar.y + 8.f}, color(cardTint(theme, .34f)), 2.f);
                            if (share > 0.f) pane.AddRectFilled(bar, {bar.x + available * std::min(1.f, share), bar.y + 8.f}, color(theme.accent), 2.f);
                            ImGui::Dummy({available, 12.f});
                        } else if (menu.button("Download###warmup_workshop_get", {130.f, 38.f}) && workshopMaps_ && !transferring)
                            workshopMaps_->download(pick);
                        if (workshop->transfer == ws::Transfer::failed && workshop->transferId == pick)
                            ImGui::TextWrapped("%s", workshop->problem.c_str());
                    } else if (none || (missing && !ws::downloadableId(pick)) || (pick == training::workshopRandomFavorite && ws::choose(pick, settings.workshopFavorites, *workshop).empty())) {
                        ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                        ImGui::TextUnformatted(none ? "No maps installed" : missing ? "Map not installed" : "No favorite maps installed");
                        ImGui::PopStyleColor();
                        if (menu.button("Browse Maps###warmup_workshop_browse", {140.f, 38.f})) browseWorkshop = true;
                    }
                    if (const auto* shown = missing ? chosen : workshop->onDisk(pick)) {
                        ImGui::Dummy({0.f, 4.f});
                        const auto top = ImGui::GetCursorScreenPos();
                        const float room = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - top.y - 8.f;
                        const float height = std::min(room, available * .5625f);
                        if (height >= 60.f) {
                            const float width = std::floor(height / .5625f);
                            pane.AddRectFilled(top, {top.x + width, top.y + height}, color(cardTint(theme, .2f)), boardRounding);
                            workshopPicture(pane, *shown, top, {top.x + width, top.y + height}, false);
                        }
                    }
                }
                if (block.target <= 2 || block.target == training::freeplay::warmupTarget) {
                    ImGui::Dummy({0.f, 1.f});
                    auto lastDifficulty = training::Difficulty::medium;
                    auto lastMovement = training::MovingBarrierMode::movingOpening;
                    changed |= barrierOptions(menu, theme, headings, block.barrier, block.movingBarrier,
                                              lastDifficulty, lastMovement, available, 0.f, true, true);
                    // The picture of the goal takes whatever room is left.
                    const float room = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - ImGui::GetCursorScreenPos().y - 8.f;
                    if (room >= 48.f)
                        barrierPreview(theme, block.barrier, block.movingBarrier, settings.blockerColor, available, room,
                                       {}, std::nullopt, false, 60.f, settings.customBlockerColor);
                }
                if (block.target == 3 || block.target == 4 || block.target == 5) {
                    ImGui::Dummy({0.f, 4.f});
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                    ImGui::PushTextWrapPos(available);
                    ImGui::TextWrapped("%s", block.target == 3 ? "Save shots from attacks recorded in real games."
                                                               : "Play against a bot.");
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
                ImGui::PopID();
            }
            menu.anchorScrolledFocus(optionsScroll);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
            menu.column = 0;
            if (clear) {
                auto cleared = Settings{}.warmupBlocks; // The order is kept.
                for (std::size_t i = 0; i < cleared.size(); ++i) cleared[i].position = settings.warmupBlocks[i].position;
                settings.warmupBlocks = cleared;
                changed = true;
            }
            ImGui::SetCursorScreenPos(areaMin);
            ImGui::Dummy({areaSize.x, areaSize.y});
            if (browseWorkshop) {
                navigate(MenuPage::workshop);
                workshopFromWarmup_ = true;
            }
