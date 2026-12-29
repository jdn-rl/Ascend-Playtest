// The Stats tab for Defense, Freeplay, H-O-R-S-E and the Mechanics Lab. Included inside StatsPage.inl.
// ActivityStats.h owns the numbers.
            {
                namespace activity = training::activity;
                const auto kind = static_cast<activity::Kind>(statsTab_ - firstActivityTab);
                const int days = training::statsRanges[static_cast<std::size_t>(std::clamp(statsRange_, 0, 3))];
                const auto minute = static_cast<std::int64_t>(std::time(nullptr)) / 60;
                const auto& log = progress.activity;
                if (const std::tuple key{log, statsTab_, days, minute}; key != activityKey_) {
                    activityReport_ = activity::report(log ? *log : std::vector<activity::Entry>{}, kind, days, minute * 60);
                    activityKey_ = key;
                }
                const auto& report = activityReport_;
                const std::string name = activity::kindNames[static_cast<std::size_t>(kind)];
                const bool freeplay = kind == activity::Kind::freeplay, horse = kind == activity::Kind::horse, defense = kind == activity::Kind::defense;
                ImGui::Spacing();
                if (!report.now.days) {
                    ImGui::Dummy({0.f, 26.f});
                    menuHeading((report.ever ? "No " + name + " in this time" : "Nothing from " + name + " yet").c_str(),
                                24.f / ImGui::GetFontSize(), theme.text, 0, headings);
                    ImGui::Spacing();
                    if (report.ever) {
                        if (menu.button("Show all time", {170.f, 42.f})) statsRange_ = 3;
                    } else if (menu.button(("Go to " + name).c_str(), {230.f, 42.f}))
                        navigate(defense ? MenuPage::defense : freeplay ? MenuPage::freeplay : MenuPage::lab);
                } else {
                    const auto& now = report.now;
                    const auto rate = training::successRate(now.made, now.tried, training::minimumAverageShots);
                    const auto change = activity::change(report);
                    const auto count = [](int n, const char* one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); };
                    const auto practiced = statsPracticed(std::llround(now.seconds));
                    const auto perTen = [](const activity::Totals& t) { return 600.f * static_cast<float>(t.made) / static_cast<float>(t.seconds); };
                    const StatsFigure time{"Practice time", now.seconds >= 1. ? practiced : "--", {}};
                    std::vector<StatsFigure> figures;
                    if (freeplay)
                        figures = {{"Goals", std::to_string(now.made), {}},
                                   {"Goals per 10 minutes", now.seconds >= 300. ? oneDecimal(perTen(now)) : "--",
                                    now.seconds >= 300. && report.before.seconds >= 300. ? summaryDelta(perTen(now), perTen(report.before), "", "") : SummaryDelta{}}};
                    else {
                        figures.push_back({defense ? "Saved" : horse ? "Shots matched" : "Clean reps", rate ? summaryPercent(*rate) : "--",
                            rate && change ? summaryDelta(*change, 0.f, "%", "") : SummaryDelta{}});
                        if (horse) figures.push_back({"Games won", std::to_string(report.wins) + " of " + std::to_string(report.games), {}});
                    }
                    figures.push_back(time);
                    statsFigures(theme, headings, figures, statsWidth);

                    std::vector<StatsTrendPoint> trend;
                    for (const auto& t : report.trend) {
                        auto& point = trend.emplace_back(StatsTrendPoint{t.start, t.end});
                        if (freeplay) {
                            if (t.totals.seconds >= 120.) point.value = perTen(t.totals);
                            point.note = count(t.totals.made, "goal") + " in " + statsPracticed(std::llround(t.totals.seconds));
                        } else {
                            point.value = training::successRate(t.totals.made, t.totals.tried, training::minimumRunShots);
                            point.note = std::to_string(t.totals.made) + " of " + std::to_string(t.totals.tried);
                        }
                    }
                    const auto origin = ImGui::GetCursorScreenPos();
                    const bool split = statsWide && !freeplay;
                    const float leftWidth = split ? std::floor(statsWidth * .58f) : statsWidth;
                    statsTrend(menu, theme, headings, freeplay ? "Goals per 10 minutes over time" : defense ? "Attacks saved over time"
                                   : horse ? "Shots matched over time" : "Clean reps over time",
                               "Play on two days to see a trend.",
                               trend, !freeplay, origin, leftWidth);
                    if (freeplay) ImGui::Dummy({statsWidth, statsChartHeight});
                    else {
                        std::vector<StatsSetup> setups;
                        for (const auto& s : report.setups) {
                            auto& row = setups.emplace_back(StatsSetup{s.what, s.made, s.tried});
                            if (defense) {
                                const auto attack = std::ranges::find(activity::attackIds, s.what);
                                row.name = s.what == activity::live ? "Live 1v1" : attack != activity::attackIds.end()
                                    ? activity::attackNames[static_cast<std::size_t>(attack - activity::attackIds.begin())] : s.what;
                                const auto focused = std::ranges::find(activity::focusedIds, s.what);
                                if (focused != activity::focusedIds.end())
                                    row.name = defense::recorded::focusedLabels[1 + (focused - activity::focusedIds.begin())];
                                if (s.what == activity::live || attack != activity::attackIds.end())
                                    row.name += std::string(" (") + defense::recorded::tierLabels[static_cast<std::size_t>(std::clamp(s.tier, 0, 2))] + ")";
                            } else for (const auto& node : ascend::lab::path) if (s.what == node.id)
                                row.name = ascend::lab::text::mechanics[static_cast<std::size_t>(node.mechanic)].name;
                        }
                        const float x = split ? origin.x + leftWidth + 40.f : origin.x, y = split ? origin.y : origin.y + statsChartHeight;
                        const float used = statsSetups(theme, headings, defense ? "Most-missed attacks" : horse ? "Most-missed shots" : "Hardest mechanics",
                                                       "Nothing to compare yet.", setups, {x, y}, split ? statsWidth - leftWidth - 40.f : statsWidth, 5);
                        if (split) ImGui::GetWindowDrawList()->AddLine({x - 20.f, origin.y}, {x - 20.f, origin.y + std::max(statsChartHeight, used)}, statsHairline(theme));
                        ImGui::Dummy({statsWidth, split ? std::max(statsChartHeight, used) : statsChartHeight + used});
                    }
                }
            }
