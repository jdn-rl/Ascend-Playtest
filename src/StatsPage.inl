// The Stats tab. Included inside the page switch in TrainingWindow.cpp.
// StatsHistory.h owns the numbers. This file only lays them out.
            // Practice Time, or Modes with a tab for each. Defense shows while the mode is offered. Its tab number stays its own either way.
            constexpr std::array statsTabs{"Practice Time", "Striker", "Double Taps", "Aerial Shots", "Defense", "Freeplay", "H-O-R-S-E", "Mechanics Lab"};
            constexpr int firstActivityTab = 4, horseTab = 6;
            const float statsWidth = ImGui::GetContentRegionAvail().x;
            const bool statsWide = statsWidth >= 860.f;
            const float statsButton = ImGui::GetFrameHeight() + 3.f;
            if ((statsTab_ == firstActivityTab && !training::modeOffered(3))
                || (statsTab_ == horseTab && training::sharableMode())) statsTab_ = 0;
            if (statsTab_ > 0) statsMode_ = statsTab_;
            ImGui::PushID("stats_tabs");
            constexpr std::array statsSections{"Practice Time", "Modes"};
            int section = statsTab_ > 0;
            if (choiceButtons(menu, statsSections.data(), 2, section, theme, 280.f)) statsTab_ = section ? statsMode_ : 0;
            ImGui::PopID();
            // L2 and R2 step the time range on every Stats page.
            const auto rangeButtons = [&](const auto& names, int& range, float width) {
                stepWithTriggers(menu, range, static_cast<int>(names.size()), names.data());
                const float badges = menu.controller() ? 2.f * (30.f + ImGui::GetStyle().ItemSpacing.x) : 0.f;
                if (menu.controller()) {
                    triggerBadge(menu, theme, 15, statsButton);
                    ImGui::SameLine();
                }
                choiceButtons(menu, names.data(), static_cast<int>(names.size()), range, theme, width - badges);
                if (menu.controller()) {
                    ImGui::SameLine();
                    triggerBadge(menu, theme, 16, statsButton);
                }
            };
            if (statsTab_ > 0) {
                const float rangeWidth = menu.controller() ? 500.f : 420.f;
                ImGui::SameLine(ImGui::GetCursorPosX() + statsWidth - rangeWidth - (statsTab_ < firstActivityTab ? statsButton + ImGui::GetStyle().ItemSpacing.x : 0.f));
                constexpr std::array rangeNames{"7 days", "30 days", "90 days", "All time"};
                ImGui::PushID("stats_range");
                rangeButtons(rangeNames, statsRange_, rangeWidth);
                ImGui::PopID();
                if (statsTab_ < firstActivityTab) {
                    ImGui::SameLine(ImGui::GetCursorPosX() + statsWidth - statsButton);
                    filterToggle(menu, theme, "##stats_filters", statsFiltersOpen_, statsChoice_ != decltype(statsChoice_){}, statsButton);
                }
            }
            if (statsTab_ > 0) {
                std::vector<int> offeredTabs;
                std::vector<const char*> tabNames;
                for (int i = 1; i < static_cast<int>(statsTabs.size()); ++i)
                    if ((i != firstActivityTab || training::modeOffered(3)) && (i != horseTab || !training::sharableMode())) {
                        offeredTabs.push_back(i);
                        tabNames.push_back(statsTabs[static_cast<std::size_t>(i)]);
                    }
                ImGui::PushID("stats_modes");
                int shownTab = static_cast<int>(std::ranges::find(offeredTabs, statsTab_) - offeredTabs.begin());
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.f, ImGui::GetStyle().ItemSpacing.y});
                // Each mode's own icon, where it has one. H-O-R-S-E has none.
                constexpr float tabIcon = 22.f, tabIconRoom = tabIcon + 4.f;
                const auto paintTabIcon = [&](int i, ImVec2 left, ImVec4 lettering) {
                    constexpr std::array glyphs{-1, 0, 1, 2, 3, 8, -1, -1};
                    const int tab = offeredTabs[static_cast<std::size_t>(i)];
                    auto ink = theme;
                    if (i == shownTab && theme.board) ink.accent = lettering; // The selected tab is already Menu Color.
                    const ImVec2 at{left.x, left.y - tabIcon * .5f};
                    auto& art = *ImGui::GetWindowDrawList();
                    if (glyphs[static_cast<std::size_t>(tab)] >= 0)
                        paintPlaylistGlyph(art, at, tabIcon, glyphs[static_cast<std::size_t>(tab)], ink, playlistIcons);
                    else if (tab == static_cast<int>(statsTabs.size()) - 1) paintIcon(art, iconTexture(labIcon_.get()), at, tabIcon, ink);
                };
                unsigned bare = 0;
                for (std::size_t i = 0; i < offeredTabs.size(); ++i)
                    if (std::string_view(tabNames[i]) == "H-O-R-S-E") bare |= 1u << i;
                if (choiceButtons(menu, tabNames.data(), static_cast<int>(tabNames.size()), shownTab, theme, statsWidth, {}, {}, 0,
                                  tabIconRoom, paintTabIcon, bare)) statsTab_ = offeredTabs[static_cast<std::size_t>(shownTab)];
                ImGui::PopStyleVar();
                ImGui::PopID();
            }
            if (statsTab_ >= firstActivityTab) {
#include "ActivityPage.inl"
            } else if (statsTab_ > 0) {
                const int exercise = statsTab_ - 1;

                constexpr std::array modes{"All modes", "Unlimited", "Timed", "Time Attack", "Survival", "Warmup"};
                constexpr std::array strikerTiers{"All difficulties", "Beginner", "Intermediate", "Advanced"};
                constexpr std::array tapTiers{"All difficulties", "Easy", "Intermediate", "Advanced"};
                constexpr std::array barriers{"Any goal", "Easy barrier", "Medium barrier", "Hard barrier", "Open goal",
                                              "Easy target", "Medium target", "Hard target"};
                constexpr std::array movements{"Still or moving", "Still", "Default movement", "Realistic Keeper"};
                auto& pick = statsChoice_; // Mode, difficulty, barrier, movement. 0 takes everything.
                if (statsFiltersOpen_) {
                const float gap = ImGui::GetStyle().ItemSpacing.x;
                const float comboWidth = std::floor((statsWidth - 3.f * gap) / 4.f);
                preferenceCombo(menu, "##stats_mode", modes, pick[0], -1, comboWidth);
                ImGui::SameLine();
                preferenceCombo(menu, "##stats_tier", exercise != 1 ? strikerTiers : tapTiers, pick[1], -1, comboWidth);
                ImGui::SameLine();
                preferenceCombo(menu, "##stats_barrier", barriers, pick[2], -1, comboWidth);
                if (pick[2] >= 4) pick[3] = 0; // An open goal and a target have no barrier to move.
                else {
                    ImGui::SameLine();
                    preferenceCombo(menu, "##stats_moving", movements, pick[3], -1, comboWidth);
                }
                }
                constexpr std::array openings{-1, static_cast<int>(training::Difficulty::easy), static_cast<int>(training::Difficulty::medium),
                                              static_cast<int>(training::Difficulty::hard), static_cast<int>(training::Difficulty::fullGoal),
                                              4, 5, 6}; // goalSlot of the targets.
                const training::StatsFilter filter{exercise, pick[0] - 1, pick[1] - 1, openings[static_cast<std::size_t>(pick[2])], pick[3] - 1};
                const int days = training::statsRanges[static_cast<std::size_t>(std::clamp(statsRange_, 0, 3))];
                const auto& runs = progress.stats;
                const auto minute = static_cast<std::int64_t>(std::time(nullptr)) / 60;
                if (runs != statsSource_ || !(filter == statsFilter_) || days != statsDays_ || minute != statsMinute_) {
                    statsReport_ = training::statsReport(runs ? std::span{*runs} : std::span<const training::StatsSession>{},
                                                         filter, days, minute * 60 + 59);
                    statsSource_ = runs;
                    statsFilter_ = filter;
                    statsDays_ = days;
                    statsMinute_ = minute;
                }
                const auto& report = statsReport_;
                auto& draw = *ImGui::GetWindowDrawList();
                const auto muted = color(theme.secondary), ink = color(theme.text);
                const auto hairline = statsHairline(theme);
                ImGui::Spacing();

                if (!report.now.runs) {
                    const bool filtered = pick != decltype(statsChoice_){};
                    const std::string name = statsTabs[static_cast<std::size_t>(statsTab_)];
                    ImGui::Dummy({0.f, 26.f});
                    menuHeading(!report.everRuns ? ("No " + name + " runs yet").c_str()
                                : filtered ? "Nothing matches these filters" : ("No " + name + " runs in this time").c_str(),
                                24.f / ImGui::GetFontSize(), theme.text, 0, headings);
                    ImGui::Spacing();
                    if (!report.everRuns) {
                        if (menu.button(("Play " + name).c_str(), {190.f, 42.f})) {
                            settings.selectExercise(static_cast<training::Exercise>(exercise));
                            changed = true;
                            navigate(MenuPage::shooting);
                        }
                    } else if (filtered) {
                        if (menu.button("Clear filters", {170.f, 42.f})) pick = {};
                    } else if (menu.button("Show all time", {170.f, 42.f})) statsRange_ = 3;
                } else {
                    // Headline numbers, split by hairlines like the rest of the board.
                    const auto shooting = report.now.shooting(), firstTry = report.now.firstTry();
                    const auto change = [](const std::optional<float>& points) {
                        return points ? summaryDelta(*points, 0.f, "%", "") : SummaryDelta{};
                    };
                    const std::array figures{
                        StatsFigure{"Shooting %", shooting ? summaryPercent(*shooting) : "--", shooting ? change(report.shootingChange) : SummaryDelta{}},
                        StatsFigure{"First try %", firstTry ? summaryPercent(*firstTry) : "--", firstTry ? change(report.firstTryChange) : SummaryDelta{}},
                        StatsFigure{"Practice time", report.now.seconds ? statsPracticed(report.now.seconds) : "--", {}},
                    };
                    statsFigures(theme, headings, figures, statsWidth);

                    const float leftWidth = statsWide ? std::floor(statsWidth * .62f) : statsWidth;
                    const float rightX = leftWidth + 40.f, rightWidth = statsWidth - rightX;
                    const auto sectionTop = ImGui::GetCursorScreenPos();
                    const auto title = [&](const char* text, float x, float y) {
                        headings.paint(draw, text, 22.f, {x, y}, ink);
                    };

                    constexpr float plotTop = statsPlotTop, plotHeight = statsPlotHeight, chartHeight = statsChartHeight;
                    std::vector<StatsTrendPoint> trend;
                    for (const auto& t : report.trend)
                        trend.push_back({t.start, t.end, training::successRate(t.totals.goals, t.totals.attempts, training::minimumRunShots),
                                         std::to_string(t.totals.goals) + " of " + std::to_string(t.totals.attempts) + " attempts"});
                    statsTrend(menu, theme, headings, "Shooting over time", "Play on two days to see a trend.",
                               trend, true, sectionTop, leftWidth);

                    // Where goals went in, as seen by the shooter.
                    const auto placement = [&](float x, float y, float width) {
                        title("Where goals go in", x, y);
                        if (!report.now.placed) {
                            draw.AddText({x, y + 38.f}, muted, "Play a run to fill this in.");
                            return;
                        }
                        const float w = width, h = std::min(plotHeight + 2.f, w * .42f);
                        const ImVec2 goal{x, y + plotTop};
                        const int most = std::max(1, *std::ranges::max_element(report.now.placement));
                        for (int zone = 0; zone < 9; ++zone) {
                            const ImVec2 a{goal.x + w / 3.f * static_cast<float>(zone % 3), goal.y + h / 3.f * static_cast<float>(zone / 3)};
                            const ImVec2 b{a.x + w / 3.f - 2.f, a.y + h / 3.f - 2.f};
                            const float share = static_cast<float>(report.now.placement[zone]) / static_cast<float>(most);
                            const auto fill = blend(blend(theme.background, theme.panel, .9f), theme.accent, .06f + .74f * share * share);
                            const bool bright = .2126f * fill.x + .7152f * fill.y + .0722f * fill.z > .42f;
                            draw.AddRectFilled(a, b, color(fill), 3.f);
                            if (report.now.placement[zone] != most) continue; // Only the favorite spot is named.
                            const auto text = std::to_string(std::lround(100.f * report.now.placement[zone] / report.now.placed)) + "%";
                            const auto size = ImGui::CalcTextSize(text.c_str());
                            draw.AddText({(a.x + b.x - size.x) * .5f, (a.y + b.y - size.y) * .5f},
                                         bright ? color(selectedInk(theme)) : ink, text.c_str());
                        }
                    };

                    const auto records = [&](float x, float y, float width) {
                        title("Records", x, y);
                        std::vector<std::pair<const char*, std::string>> rows;
                        float bestShooting = report.bestShooting, bestFirst = report.bestFirstTry;
                        int streak = report.bestStreak, timed = report.bestTimed, survival = 0;
                        double attack = 0.;
                        if (pick[3] == 0 && progress.sessionBests)
                            for (const auto& b : *progress.sessionBests)
                                if (b.key.exercise == exercise && (filter.tier < 0 || b.key.tier == filter.tier)
                                    && (filter.mode < 0 || b.key.mode == filter.mode) && (filter.opening < 0 || b.key.opening == filter.opening)) {
                                    bestShooting = std::max(bestShooting, b.shooting);
                                    bestFirst = std::max(bestFirst, b.firstTry);
                                    streak = std::max(streak, b.streak);
                                }
                        if (pick[3] == 0)
                            for (int tier = 0; tier < 3; ++tier) {
                                if (filter.tier >= 0 && filter.tier != tier) continue;
                                Settings key;
                                key.exercise = static_cast<training::Exercise>(exercise);
                                key.tier = tier;
                                if (filter.opening < 0) timed = std::max(timed, progress.timedBestGoals[exercise][tier]);
                                for (int barrier = 0; barrier < training::goalSlots; ++barrier) {
                                    if (filter.opening >= 0 && filter.opening != barrier) continue;
                                    if (filter.mode <= 0) streak = std::max(streak, progress.bestStreak[key.recordTier()][barrier]);
                                    attack = std::max(attack, progress.bestTimeAttackDuration[key.recordTier()][barrier]);
                                    survival = std::max(survival, progress.bestSurvival[key.recordTier()][barrier]);
                                }
                            }
                        if (bestShooting >= 0.f) rows.emplace_back("Shooting in one run", summaryPercent(bestShooting));
                        if (bestFirst >= 0.f) rows.emplace_back("First try in one run", summaryPercent(bestFirst));
                        if (streak > 0) rows.emplace_back("Goals in a row", std::to_string(streak));
                        if (timed > 0 && (filter.mode < 0 || filter.mode == 1)) rows.emplace_back("Timed", std::to_string(timed) + " goals");
                        if (attack > 0. && (filter.mode < 0 || filter.mode == 2)) rows.emplace_back("Time Attack", summaryClock(attack));
                        if (survival > 0 && (filter.mode < 0 || filter.mode == 3)) rows.emplace_back("Survival", std::to_string(survival) + " goals");
                        float at = y + 42.f;
                        if (rows.empty()) draw.AddText({x, at}, muted, "Set in runs of 10 or more attempts.");
                        for (const auto& [label, value] : rows) {
                            draw.AddText({x, at}, muted, label);
                            statsRight(x + width, at, value, ink);
                            if (label != rows.back().first) draw.AddLine({x, at + 29.f}, {x + width, at + 29.f}, hairline);
                            at += 37.f;
                        }
                        return at - y;
                    };

                    // Which shots go in least, from the latest tries at each. The time range does not apply: it needs every one it can get.
                    const auto missed = [&](float x, float y, float width) {
                        std::vector<StatsSetup> setups;
                        {
                            namespace bench = training::benchmark;
                            std::lock_guard benchmarkLock(benchmarkMutex_);
                            auto scores = AreaScores();
                            std::erase_if(scores, [&](const bench::AreaScore& s) {
                                const auto& id = bench::entries()[static_cast<std::size_t>(s.entry)].id;
                                const int area = id == "double-tap" ? 1 : id.starts_with("setup-") ? 2 : id == "power-shots" || id == "redirects" ? 0 : -1;
                                return area != exercise || (filter.tier >= 0 && s.tier != filter.tier);
                            });
                            std::ranges::stable_sort(scores, [](const bench::AreaScore& a, const bench::AreaScore& b) {
                                const bool enoughA = a.tried >= training::minimumAverageShots, enoughB = b.tried >= training::minimumAverageShots;
                                return enoughA != enoughB ? enoughA : 1LL * a.made * b.tried < 1LL * b.made * a.tried;
                            });
                            for (const auto& s : scores) setups.push_back({s.name(), s.made, s.tried});
                        }
                        return statsSetups(theme, headings, "Most-missed setups", "Nothing to compare yet.", setups, {x, y}, width, 3);
                    };

                    if (statsWide) {
                        placement(sectionTop.x + rightX, sectionTop.y, rightWidth);
                        const float lower = sectionTop.y + chartHeight;
                        draw.AddLine({sectionTop.x, lower - 4.f}, {sectionTop.x + statsWidth, lower - 4.f}, hairline);
                        const float a = records(sectionTop.x, lower + 14.f, leftWidth);
                        const float b = missed(sectionTop.x + rightX, lower + 14.f, rightWidth);
                        const float height = chartHeight + 14.f + std::max(a, b);
                        draw.AddLine({sectionTop.x + leftWidth + 20.f, sectionTop.y}, {sectionTop.x + leftWidth + 20.f, sectionTop.y + height}, hairline);
                        ImGui::Dummy({statsWidth, height});
                    } else {
                        float y = sectionTop.y + chartHeight + 6.f;
                        placement(sectionTop.x, y, statsWidth);
                        y += statsPlotTop + statsPlotHeight + 24.f;
                        y += records(sectionTop.x, y, statsWidth) + 18.f;
                        y += missed(sectionTop.x, y, statsWidth);
                        ImGui::Dummy({statsWidth, y - sectionTop.y});
                    }
                }
            } else {
            ImGui::Spacing();
            const auto formatTime = [](double seconds) {
                const auto minutes = static_cast<long long>(seconds) / 60;
                if (minutes == 0) return seconds > 0. ? std::string{"< 1 min"} : std::string{"0 min"};
                if (minutes < 60) return std::to_string(minutes) + " min";
                return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
            };
            {
                // Training streak: days with five or more minutes of active practice.
                auto& dl = *ImGui::GetWindowDrawList();
                const auto cardMin = ImGui::GetCursorScreenPos();
                const float cardWidth = std::min(520.f, ImGui::GetContentRegionAvail().x);
                const ImVec2 cardMax{cardMin.x + cardWidth, cardMin.y + 72.f};
                fillGradient(dl, cardMin, cardMax, cardTint(theme, theme.light ? .12f : .18f),
                             blend(theme.panel, theme.background, .39f), 12.f);
                outlineGradient(dl, cardMin, cardMax, theme, 12.f);
                paintStreakBadge(dl, {cardMin.x + 16.f, cardMin.y + 16.f}, 40.f, progress.trainingStreak, theme,
                                 smallIconTexture(warmupIcon_.get()));
                const std::string days = std::to_string(progress.trainingStreak) + " day training streak";
                headings.paint(dl, days, 22.f, {cardMin.x + 68.f, cardMin.y + 8.f}, color(theme.text));
                const int todaySeconds = static_cast<int>(std::min(progress.trainingStreakToday,
                                                                   training::streakSecondsPerDay));
                const bool counted = progress.trainingStreakToday >= training::streakSecondsPerDay;
                char today[96];
                if (counted)
                    std::snprintf(today, sizeof(today), "Best: %d", progress.trainingStreakBest);
                else
                    std::snprintf(today, sizeof(today), "Today %d:%02d of 5:00  |  Best: %d",
                                  todaySeconds / 60, todaySeconds % 60, progress.trainingStreakBest);
                dl.AddText({cardMin.x + 68.f, cardMin.y + 36.f}, color(theme.secondary), today);
                ImGui::Dummy({cardWidth, 72.f});
                ImGui::Spacing();
            }
            double total = 0.;
            constexpr std::array ranges{"All time", "7 days", "14 days"};
            rangeButtons(ranges, trainingRange_, std::min(420.f, statsWidth - 130.f));
            ImGui::SameLine(ImGui::GetCursorPosX() + statsWidth - 110.f);
            if (menu.button("Export", {110.f, statsButton})) {
                const auto file = settingsPath_.parent_path() / "Ascend-stats.csv";
                std::ofstream out(file, std::ios::trunc);
                training::activity::writeCsv(out, progress.stats ? *progress.stats : std::vector<training::StatsSession>{},
                                             progress.activity ? *progress.activity : std::vector<training::activity::Entry>{});
                out.flush();
                const auto path = file.u8string();
                statsExported_ = out ? 1 : -1;
                if (out) ImGui::SetClipboardText(reinterpret_cast<const char*>(path.c_str()));
            }
            if (statsExported_) ImGui::TextDisabled(statsExported_ > 0 ? "Saved as Ascend-stats.csv. Its location is copied."
                                                                       : "Couldn't save the file. Close it if it's open, then try again.");
            const auto& times = trainingRange_ == 1 ? progress.lastWeek
                : trainingRange_ == 2 ? progress.lastFortnight : progress.trainingSeconds;
            for (const auto seconds : times) total += seconds;
            menuHeading(formatTime(total).c_str(), 32.f / ImGui::GetFontSize(), theme.text, 0, headings);
            ImGui::Spacing();
            auto& bars = *ImGui::GetWindowDrawList();
            const double longest = std::max(1., *std::ranges::max_element(times));
            for (std::size_t i = 0; i < training::trainingTimeLabels.size(); ++i) {
                if (times[i] == 0.) continue;
                constexpr float labelWidth = 170.f, timeWidth = 120.f, rowHeight = 34.f;
                const auto at = ImGui::GetCursorScreenPos();
                const float width = std::min(760.f, statsWidth), bar = width - labelWidth - timeWidth;
                bars.AddText(at, color(theme.text), training::trainingTimeLabels[i]);
                bars.AddRectFilled({at.x + labelWidth, at.y + 5.f},
                    {at.x + labelWidth + std::max(3.f, bar * static_cast<float>(times[i] / longest)), at.y + 19.f}, color(theme.accent), 3.f);
                statsRight(at.x + width, at.y, formatTime(times[i]), color(theme.secondary));
                ImGui::Dummy({width, rowHeight - ImGui::GetStyle().ItemSpacing.y});
            }
            }
