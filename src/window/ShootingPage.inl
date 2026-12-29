// Render: the Striker, Double Taps, Aerial and Defense pages. Included by TrainingWindow.cpp.

            const auto drawBoostSection = [&](int boostSlot, float widthLimit, float labelColumn = 0.f) {
                bool boostChanged = false;
                if (labelColumn > 0.f) {
                    const float x = ImGui::GetCursorPosX();
                    menuHeading("Unlimited Boost", 19.f / ImGui::GetFontSize(), theme.text, 30.f, headings, true);
                    switchBeside(x + labelColumn);
                    boostChanged = toggleSwitch(menu, "Unlimited Boost", settings.unlimitedBoost[boostSlot], theme);
                    if (!settings.unlimitedBoost[boostSlot]) ImGui::SameLine();
                } else {
                    ImGui::Spacing();
                    boostChanged = settingSwitch(menu, "Unlimited Boost", settings.unlimitedBoost[boostSlot], theme,
                                                 widthLimit);
                }
                changed |= boostChanged;
                if (!settings.unlimitedBoost[boostSlot]) {
                    int limitedChoice = settings.realisticBoost[boostSlot] ? 1 : 0;
                    ImGui::PushID("boost_amount");
                    if (boostChanged) menu.focus(training::limitedBoostNames[limitedChoice]);
                    if (choiceButtons(menu, training::limitedBoostNames.data(), 2, limitedChoice, theme, widthLimit)) {
                        settings.realisticBoost[boostSlot] = limitedChoice == 1;
                        changed = true;
                    }
                    ImGui::PopID();
                }
            };
            if (defense) {
                const float full = ImGui::GetContentRegionAvail().x;
                const float widthLimit = std::min(460.f, full);
                const bool wide = full >= 790.f;
                const auto start = ImGui::GetCursorScreenPos();
                menu.column = wide ? 1 : 0;
                ImGui::BeginGroup();
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.f, 7.f});
                constexpr std::array modes{"Focused Defense", "Live 1v1"};
                ImGui::PushID("defense_mode");
                changed |= choiceButtons(menu, modes.data(), 2, settings.defenseMode, theme, widthLimit);
                ImGui::PopID();
                const bool live = settings.defenseMode == 1;
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + widthLimit);
                ImGui::TextColored(theme.secondary, "%s", live
                    ? "Start from a ranked replay. The attacker reacts to your position and chooses the finish."
                    : "Move to start the recorded attack. The first goal you concede gives you one retry.");
                ImGui::PopTextWrapPos();
                ImGui::Spacing();
                if (live) {
                    menuHeading("Difficulty", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
                    constexpr std::array defRankPairs{std::pair{0, 1}, std::pair{2, 3}, std::pair{4, 6}};
                    const auto guides = rankGuides(defRankPairs, defense::recorded::rankRanges);
                    ImGui::PushID("defense_tier");
                    changed |= choiceButtons(menu, defense::recorded::tierLabels.data(), 3, settings.defenseTier, theme, widthLimit, guides);
                    ImGui::PopID();
                    drawBoostSection(3, widthLimit);
                } else {
                    changed |= settingSwitch(menu, "Unlimited Boost", settings.unlimitedBoost[3], theme, widthLimit);
                }
                if (training::developerFeaturesEnabled()) {
                    // Attacks from new replays, to be kept or rejected before they join Defense.
                    if (!candidatesShown_ || opening) candidatesShown_ = LoadCandidates();
                    const auto left = candidatesShown_->open(settings.defenseTier).size();
                    if (!progress.reviewedAttack.empty()) {
                        ImGui::TextColored(theme.text, "%s", progress.reviewedAttack.c_str());
                        const bool keep = menu.button("Keep", {110.f, 38.f});
                        ImGui::SameLine();
                        const bool reject = menu.button("Reject", {110.f, 38.f});
                        if (keep || reject) {
                            request = keep ? Action::keepAttack : Action::rejectAttack;
                            candidatesShown_.reset();
                            open = false;
                        }
                    } else if (left) {
                        const auto label = std::to_string(left) + (left == 1 ? " new attack" : " new attacks");
                        if (menu.button((label + "###review_attacks").c_str(), {230.f, 38.f})) {
                            request = Action::reviewDefense;
                            candidatesShown_.reset();
                            open = false;
                        }
                    }
                }

                ImGui::PopStyleVar();
                ImGui::EndGroup();
                if (wide) {
                    ImGui::SameLine(0.f, 40.f);
                    ImGui::SetCursorScreenPos({start.x + widthLimit + 40.f, start.y});
                }
                const float width = wide ? full - widthLimit - 40.f : full;
                ImGui::BeginGroup();
                menu.column = wide ? 2 : 0;
                auto& focus = live ? settings.defenseLiveFocus : settings.defenseFocus;
                namespace rec = defense::recorded;
                const auto countFor = [&](int id) {
                    return live ? rec::openingCount(settings.defenseTier, true, id) : rec::focusedCount(id);
                };
                if (!countFor(focus)) focus = 0;
                const auto heading = ImGui::GetCursorScreenPos();
                menuHeading(live ? "Opening" : "Scenario", 23.f / ImGui::GetFontSize(), theme.text, 0, headings);
                auto& listDraw = *ImGui::GetWindowDrawList();
                const char* total = live ? "Starts" : "Attacks";
                listDraw.AddText({heading.x + width - ImGui::CalcTextSize(total).x - 14.f, heading.y + 2.f},
                                 color(theme.secondary), total);
                constexpr std::array liveLabels{"Mixed", "Aerial setups", "Ground carries", "Shots and corners"};
                ImGui::PushID(live ? "live_openings" : "focused_reads");
                for (int id : live ? std::array{0, 2, 1, 3, 4} : std::array{0, 1, 2, 3, 4}) {
                    const int count = countFor(id);
                    if (!count) continue;
                    const auto label = live ? liveLabels.at(id) : rec::focusedLabels.at(id);
                    ImGui::PushID(id);
                    const bool selected = focus == id;
                    if (selected) {
                        ImGui::PushStyleColor(ImGuiCol_Button, theme.accent);
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tinted(theme, 1.09f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive, tinted(theme, 1.15f));
                    }
                    const auto at = ImGui::GetCursorScreenPos();
                    const float height = 48.f;
                    if (menu.button("##attack", {width, height})) {
                        focus = id;
                        changed = true;
                    }
                    if (selected) ImGui::PopStyleColor(3);
                    const auto ink = selected ? selectedInk(theme) : theme.text;
                    const auto y = at.y + (height - ImGui::GetFontSize()) * .5f;
                    const auto number = std::to_string(count);
                    if (selected) {
                        const float mid = at.y + height * .5f;
                        listDraw.AddLine({at.x+14,mid}, {at.x+20,mid+6}, color(ink), 2.6f);
                        listDraw.AddLine({at.x+20,mid+6}, {at.x+31,mid-6}, color(ink), 2.6f);
                    }
                    listDraw.AddText({at.x + 43.f, y}, color(ink), label);
                    listDraw.AddText({at.x + width - 14.f - ImGui::CalcTextSize(number.c_str()).x, y},
                                     color(selected ? ink : theme.secondary), number.c_str());
                    ImGui::PopID();
                }
                ImGui::PopID();
                menu.column = 0;
                ImGui::EndGroup();
            } else {
                const PracticeColumns columns{menuHeight};
                const bool wide = columns.wide;
                const float sectionAir = columns.spacing;
                const float optionsWidth = columns.controls;
                const float previewWidth = columns.preview;
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionAir);
                const float optionsLeft = ImGui::GetCursorPosX();
                menu.column = wide ? 1 : 0;
                const auto columnsAt = ImGui::GetCursorScreenPos();
                // Side by side, each column scrolls on its own and the page under them stays put.
                float optionsScroll = 0.f;
                // To the bottom of the page less its padding, or the page itself would scroll the two together.
                const float sideHeight = bodyEnd.y - columnsAt.y - ImGui::GetStyle().WindowPadding.y - 1.f;
                if (wide) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
                    ImGui::BeginChild("##shooting_options",
                        {optionsWidth + ImGui::GetStyle().ScrollbarSize, sideHeight}, false);
                    ImGui::PopStyleColor();
                    ImGui::SetWindowFontScale(1.18f);
                    optionsScroll = menu.scrollSide(1);
                }
                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(wide ? optionsWidth : optionsLeft + optionsWidth);
                // Board rows carry their name in a left column. The older style stacks name over controls.
                const bool rows = theme.board && wide;
                const float labelColumn = rows ? PracticeColumns::labelColumn : 0.f;
                const float fieldWidth = optionsWidth - labelColumn;
                const auto section = [&](const char* label, float controlHeight = 0.f) {
                    if (!rows) {
                        menuHeading(label, 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
                        return;
                    }
                    const float x = ImGui::GetCursorPosX();
                    const float height = controlHeight > 0.f ? controlHeight : ImGui::GetFrameHeight() + 3.f;
                    menuHeading(label, 19.f / ImGui::GetFontSize(), theme.text, height, headings, true);
                    // Not SameLine(x): that would add the enclosing group's indent a second time.
                    ImGui::SameLine();
                    ImGui::SetCursorPosX(x + labelColumn);
                    ImGui::BeginGroup();
                };
                const auto endSection = [&] {
                    if (!rows) return;
                    ImGui::EndGroup();
                    menuRowDivider(theme, optionsWidth);
                };
                if (rows) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.f, ImGui::GetStyle().ItemSpacing.y});
                // The mode's saved record: under the mode buttons, or beside the preview in board rows.
                struct PreviewStatRow { const char* label; std::string value; bool trophy = false; };
                std::vector<PreviewStatRow> records;
                const int barrier = training::goalSlot(settings.difficulty, settings.movingBarrier);
                if (settings.aerial() && settings.mode > 1) {
                    settings.mode = 0;
                    changed = true;
                }
                section("Mode");
                if (settings.trial) {
                    ImGui::TextUnformatted("Unlimited");
                    endSection();
                } else {
                    constexpr float inlineDurationWidth = 156.f, durationGap = 12.f;
                    const bool inlineDuration = rows && settings.aerial() && settings.mode == 1 && fieldWidth >= 390.f;
                    const auto drawDuration = [&](float width) {
                        ImGui::PushID("timed_duration");
                        changed |= menu.durationControl("##timed_duration", settings.timedMinutes,
                                                        {width, ImGui::GetFrameHeight() + (inlineDuration ? 4.f : 3.f)}, 0,
                                                        shootingDurationOwner, training::minimumTimedMinutes,
                                                        training::maximumTimedMinutes);
                        ImGui::PopID();
                    };
                    ImGui::PushID("mode");
                    changed |= modeChoiceButtons(menu, training::playModeNames.data(), settings.aerial() ? 2 : 4,
                                                 settings.mode, theme, inlineDuration
                                                     ? fieldWidth - inlineDurationWidth - durationGap : fieldWidth);
                    ImGui::PopID();
                    if (inlineDuration && settings.mode == 1) {
                        settings.timedMinutes = training::clampTimedMinutes(settings.timedMinutes);
                        ImGui::SameLine(0.f, durationGap);
                        drawDuration(inlineDurationWidth);
                    }
                    endSection();
                    const auto clock = [](double seconds) {
                        const int elapsed = static_cast<int>(std::lround(seconds));
                        char text[24];
                        std::snprintf(text, sizeof(text), "%d:%02d", elapsed / 60, elapsed % 60);
                        return std::string{text};
                    };
                    if (settings.mode <= 1) {
                        if (const int streak = progress.bestStreak[settings.recordTier()][barrier]; streak > 0)
                            records.push_back({"Best Streak", std::to_string(streak), true});
                    } else {
                        const auto& previous = progress.previousRunResults[settings.previousRunIndex()];
                        std::string best = "--", last = "--";
                        if (settings.mode == 2) {
                            const auto bestSeconds = progress.bestTimeAttackDuration[settings.recordTier()][barrier];
                            if (bestSeconds > 0) best = clock(bestSeconds);
                            if (previous.valid) last = clock(previous.seconds);
                        } else {
                            const int bestGoals = progress.bestSurvival[settings.recordTier()][barrier];
                            if (bestGoals > 0) best = std::to_string(bestGoals);
                            if (previous.valid) last = std::to_string(previous.goals);
                        }
                        if (best != "--") records.push_back({settings.mode == 2 ? "Best Time" : "Most Goals", best, true});
                        if (last != "--") records.push_back({settings.mode == 2 ? "Previous Time" : "Previous Score", last, false});
                    }
                    if (progress.stats && !progress.stats->empty()) {
                        const training::StatsFilter statsFilter{settings.exerciseIndex(), -1, settings.tier, -1, -1};
                        const auto report = training::statsReport(*progress.stats, statsFilter, 7,
                                                                  static_cast<std::int64_t>(std::time(nullptr)));
                        if (!settings.aerial()) {
                            if (const auto rate = report.now.shooting())
                                records.push_back({"Shooting (7d)", summaryPercent(*rate), false});
                        }
                        if (settings.exerciseIndex() != 0) {
                            if (const auto rate = report.now.firstTry())
                                records.push_back({"First try (7d)", summaryPercent(*rate), false});
                        }
                    }
                    if (!rows && !records.empty()) {
                        if (auto trophy = iconTexture(trophyIcon_.get())) {
                            ImGui::Image(trophy, {19, 19});
                            ImGui::SameLine(0, 6);
                        }
                        std::string line;
                        for (const auto& rec : records)
                            line += (line.empty() ? "" : "  |  ") + std::string(rec.label) + ": " + rec.value;
                        ImGui::TextDisabled("%s", line.c_str());
                    }
                    if (settings.mode == 1 && !inlineDuration) {
                        settings.timedMinutes = training::clampTimedMinutes(settings.timedMinutes);
                        if (rows) {
                            section("Session Length");
                            drawDuration(std::min(198.f, fieldWidth));
                            endSection();
                        } else {
                            ImGui::Spacing();
                            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionAir * .45f);
                            changed |= sessionLengthOptions(menu, theme, headings, settings.timedMinutes,
                                                            optionsWidth, shootingDurationOwner);
                        }
                    }
                }
                if (!rows) {
                    ImGui::Spacing();
                    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionAir * .65f);
                }
                constexpr std::array strikerRanges{"Bronze to Platinum", "Diamond to Champion", "Grand Champion to Supersonic Legend"};
                constexpr std::array strikerRanks{std::pair{0, 1}, std::pair{2, 3}, std::pair{4, 6}};
                // Every mode shows Striker's ranges; Aerial Shots only starts its Beginner tier higher.
                constexpr std::array aerialRanges{"Gold to Platinum", "Diamond to Champion", "Grand Champion to Supersonic Legend"};
                constexpr std::array aerialRanks{std::pair{5, 1}, std::pair{2, 3}, std::pair{4, 6}};
                const auto& ranges = settings.aerial() ? aerialRanges : strikerRanges;
                const auto& rankPairs = settings.aerial() ? aerialRanks : strikerRanks;
                const int firstTier = settings.aerial() && aerialCatalog_ && aerialCatalog_->front().empty() ? 1 : 0;
                if (settings.tier < firstTier) {
                    settings.tier = firstTier;
                    changed = true;
                }
                unsigned emptyTrialMask = 0;
                for (int t = 0; t < 3; ++t) {
                    if (training::developerTrials(settings.exerciseIndex(), t).empty()) emptyTrialMask |= (1u << t);
                }
                const bool newShots = training::developerFeaturesEnabled() && emptyTrialMask != 0b111u;
                if (!newShots || (settings.trial && (emptyTrialMask & (1u << settings.tier)))) settings.trial = false;
                int selection = settings.trial ? -1 : settings.tier - firstTier;
                const auto guides = rankGuides(rankPairs, ranges);
                section("Shot Difficulty");
                ImGui::PushID("shot_difficulty");
                if (choiceButtons(menu, settings.tierNames().data() + firstTier, 3 - firstTier, selection,
                                  theme, fieldWidth, std::span{guides}.subspan(firstTier))) {
                    settings.tier = firstTier + selection;
                    settings.trial = false;
                    changed = true;
                }
                ImGui::PopID();
                endSection();
                if (settings.aerial() && !settings.trial) {
                    if (!rows) ImGui::Spacing();
                    int available = aerialCatalog_ ? 0 : training::allAerialSetupBits;
                    if (aerialCatalog_)
                        for (const auto& shot : aerialCatalog_->at(settings.tier))
                            available |= 1 << (training::aerialSetupType(shot) - 1);
                    changed |= aerialSetupPicker(menu, theme, settings.aerialSetups, available, optionsWidth);
                    if (rows) endSection();
                }
                if (newShots) {
                    ImGui::PushID("new_shot_tests");
                    if (rows) section("New Shots");
                    else ImGui::TextUnformatted("New shots test");
                    int testTier = settings.trial ? settings.tier : -1;
                    std::array<float, 3> played{};
                    for (int t = 0; t < 3; ++t) played[t] = TrialTested(settings.exerciseIndex(), t);
                    if (choiceButtons(menu, settings.tierNames().data(), 3, testTier, theme, fieldWidth, {}, played,
                                      emptyTrialMask)) {
                        settings.tier = testTier;
                        settings.trial = true;
                        changed = true;
                    }
                    if (settings.trial) ImGui::TextWrapped("Shots from Prejump packs, in a fixed order.");
                    endSection();
                    ImGui::PopID();
                }
                if (settings.doubleTaps()) {
                    if (rows) {
                        section("Allow Bounces", 30.f);
                        changed |= toggleSwitch(menu, "Allow Bounces", settings.allowBounces, theme);
                        endSection();
                    } else {
                        ImGui::Spacing();
                        changed |= settingSwitch(menu, "Allow Bounces", settings.allowBounces, theme,
                                                 std::min(344.f, optionsWidth));
                    }
                }
                if (!training::sharableMode()) {
                    constexpr std::array speeds{"Any", "70 km/h", "90 km/h", "110 km/h"};
                    const auto found = std::ranges::find(training::minShotSpeeds, settings.minShotSpeed);
                    int speed = found == training::minShotSpeeds.end() ? 0
                        : static_cast<int>(found - training::minShotSpeeds.begin());
                    if (rows) section("Shot Speed");
                    else {
                        ImGui::Spacing();
                        menuHeading("Shot Speed", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
                    }
                    ImGui::PushID("min_shot_speed");
                    if (choiceButtons(menu, speeds.data(), 4, speed, theme, fieldWidth)) {
                        settings.minShotSpeed = training::minShotSpeeds[static_cast<std::size_t>(speed)];
                        changed = true;
                    }
                    ImGui::PopID();
                    if (rows) endSection();
                }
                if (!rows) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionAir * .8f);
                drawBoostSection(settings.exerciseIndex(), rows
                    ? fieldWidth - switchWidth - ImGui::GetStyle().ItemSpacing.x
                    : std::min(344.f, optionsWidth), labelColumn);
                if (rows) ImGui::PopStyleVar();
                ImGui::PopTextWrapPos();
                ImGui::EndGroup();
                if (wide) {
                    menu.anchorScrolledFocus(optionsScroll);
                    ImGui::EndChild();
                }
                menu.column = wide ? 2 : 0;

                {
                    float previewScroll = 0.f;
                    if (wide) {
                        ImGui::SameLine(optionsLeft + optionsWidth + PracticeColumns::gap);
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
                        ImGui::BeginChild("##shooting_preview",
                            {previewWidth + ImGui::GetStyle().ScrollbarSize, sideHeight}, false);
                        ImGui::PopStyleColor();
                        ImGui::SetWindowFontScale(1.18f);
                        previewScroll = menu.scrollSide(2);
                    } else ImGui::Spacing();
                    ImGui::BeginGroup();
                    // The barrier's settings sit right above the goal they change.
                    changed |= barrierOptions(menu, theme, headings, settings.difficulty, settings.movingBarrier,
                                              lastBarrierDifficulty_, lastMovingMode_, previewWidth, rows ? 0.f : sectionAir);
                    const training::GoalHitPoint filter{0.f, 0.f, false, settings.exerciseIndex(), settings.tier,
                                                        training::goalSlot(settings.difficulty, settings.movingBarrier), settings.mode};
                    const bool previousRun = settings.mode == 2 || settings.mode == 3;
                    const auto& hits = previousRun ? progress.previousRunHeatmaps[settings.previousRunIndex()]
                                                   : progress.heatmapHits;
                    if (!rows) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionAir * .65f);
                    const float recordRow = 34.f;
                    barrierPreview(theme, settings.difficulty, settings.movingBarrier, settings.blockerColor,
                                   previewWidth, rows ? std::max(160.f, columns.previewHeight() - records.size() * recordRow)
                                                      : columns.previewHeight(),
                                   hits ? std::span<const training::GoalHitPoint>(*hits) : std::span<const training::GoalHitPoint>{},
                                   previousRun ? std::nullopt : std::optional{filter}, previousRun, 220.f,
                                   settings.customBlockerColor);
                    if (rows) {
                        for (std::size_t i = 0; i < records.size(); ++i) {
                            const auto& rec = records[i];
                            const auto at = ImGui::GetCursorScreenPos();
                            auto& draw = *ImGui::GetWindowDrawList();
                            void* trophy = rec.trophy ? iconTexture(trophyIcon_.get()) : nullptr;
                            if (trophy) {
                                draw.AddImage(trophy, {at.x, at.y + 4.f}, {at.x + 21.f, at.y + 25.f},
                                              {0, 0}, {1, 1}, IM_COL32_WHITE);
                            }
                            draw.AddText({at.x + (trophy ? 28.f : 0.f), at.y + 4.f}, color(theme.text), rec.label);
                            headings.paint(draw, rec.value, 21.f,
                                           {at.x + previewWidth - headings.width(rec.value, 21.f), at.y + 6.f},
                                           color(theme.text));
                            ImGui::Dummy({previewWidth, recordRow - 4.f - ImGui::GetStyle().ItemSpacing.y});
                            if (i + 1 < records.size()) menuRowDivider(theme, previewWidth);
                        }
                    }
                    ImGui::EndGroup();
                    if (wide) {
                        menu.anchorScrolledFocus(previewScroll);
                        ImGui::EndChild();
                    }
                }
                if (wide) {
                    // Midway between the left column's scrollbar and the right column.
                    const float x = std::floor(columnsAt.x + optionsWidth
                        + (ImGui::GetStyle().ScrollbarSize + PracticeColumns::gap) * .5f);
                    const auto* body = ImGui::GetCurrentWindowRead();
                    ImGui::GetWindowDrawList()->AddLine({x, body->InnerRect.Min.y + 6.f}, {x, body->InnerRect.Max.y - 6.f},
                        color(blend(theme.panel, theme.text, .13f)));
                    sideSwitchBadge(menu, theme, {x, std::floor((body->InnerRect.Min.y + body->InnerRect.Max.y) * .5f)});
                }
                menu.column = 0;
            }
