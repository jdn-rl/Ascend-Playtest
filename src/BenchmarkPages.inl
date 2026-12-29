// The Benchmark's pages. Included inside the menu body, so controls share its input, focus and scrolling.
// Plan is the page Home opens. History and a run's summary sit one level deeper.
{
    namespace bench = training::benchmark;
    std::lock_guard benchmarkLock(benchmarkMutex_);
    auto& history = benchmarkHistory_;
    auto& dl = *ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    constexpr std::array categoryGlyphs{6, 0, 4, 1, 2}; // Movement, Shooting, Dribbling, Pinches, Aerial Shots.
    const auto glyph = [&](ImVec2 at, float size, int category) {
        const int kind = category >= 0 && category < static_cast<int>(categoryGlyphs.size())
            ? categoryGlyphs[static_cast<std::size_t>(category)] : 0;
        paintPlaylistGlyph(dl, at, size, kind, theme, warmupIcons);
    };
    const auto dateText = [](long long time) {
        const std::time_t stamp = static_cast<std::time_t>(time);
        std::tm local{};
        char text[40]{};
        if (localtime_s(&local, &stamp) == 0) std::strftime(text, sizeof(text), "%b %d, %I:%M %p", &local);
        return std::string(text);
    };
    const float body = ImGui::GetFontSize(), fine = std::floor(body * .84f);
    const ImVec4 quiet = blend(theme.secondary, theme.text, .25f);
    const auto put = [&](ImVec2 at, std::string_view words, ImVec4 ink, float size, float room = 0.f) {
        ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), size, {std::round(at.x), std::round(at.y)}, color(ink), words.data(), words.data() + words.size(), room);
    };
    const auto extent = [&](std::string_view words, float size, float room = 0.f) {
        return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, room, words.data(), words.data() + words.size());
    };
    const auto putRight = [&](float right, float y, std::string_view words, ImVec4 ink, float size) {
        put({right - extent(words, size).x, y}, words, ink, size);
    };
    const auto whole = [](double value) { return std::to_string(std::lround(value)); };
    const auto made = [](int goals, int attempts) { return std::to_string(goals) + " of " + std::to_string(attempts); };

    const auto show = [&](BenchmarkView view) {
        benchmarkTrail_.push_back(benchmarkView_.load());
        benchmarkView_ = view;
        benchmarkDelete_ = -1;
        menu.reset();
    };
    // Opens the builder on a saved benchmark, or on an empty one for -1.
    const auto build = [&](int slot) {
        history.plan = slot < 0 ? bench::Plan{} : history.saved[slot].plan;
        benchmarkEditing_ = slot;
        benchmarkPreview_ = -1;
        benchmarkGroup_ = -1;
        benchmarkDropdown_.clear();
        benchmarkSearch_[0] = '\0';
        SaveBenchmarks();
        show(BenchmarkView::plan);
    };
    const auto play = [&](int slot) {
        if (benchmarkUnsaved_) return;
        history.plan = history.saved[slot].plan;
        history.last = slot;
        practicePlan_.reset();
        SaveBenchmarks();
        request = Action::benchmark;
        open = false;
    };
    const auto statsButton = [&](const char* id, ImVec2 size) {
        const bool pressed = menu.button(id, size);
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec2 middle{(min.x + max.x) * .5f, (min.y + max.y) * .5f};
        if (auto* icon = smallIconTexture(statsIcon_.get()))
            dl.AddImage(icon, {middle.x - 10.f, middle.y - 10.f}, {middle.x + 10.f, middle.y + 10.f},
                        {0, 0}, {1, 1}, color(theme.accent));
        return pressed;
    };
    const auto openStats = [&](int slot) {
        benchmarkStats_ = slot;
        show(BenchmarkView::progress);
    };
    const auto timesPlayed = [](std::size_t times) {
        return times == 0 ? std::string("Not finished yet")
            : "Played " + std::to_string(times) + (times == 1 ? " time" : " times");
    };
    const auto mechanicNames = [&](const bench::Plan& plan) {
        std::string names;
        for (const int i : plan.order()) names += (names.empty() ? "" : ", ") + bench::entries()[i].name;
        return names;
    };
    // One line of text, ended with dots when it does not fit.
    const auto cut = [&](ImVec2 at, float right, const std::string& text, ImVec4 ink) {
        const ImVec2 limit{right, at.y + ImGui::GetTextLineHeight()};
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        ImGui::RenderTextEllipsis(&dl, at, limit, limit.x, limit.x, text.c_str(), nullptr, nullptr);
        ImGui::PopStyleColor();
    };

    // Scores over time, for runs of one benchmark, oldest first.
    const auto scoreChart = [&](std::vector<const bench::Run*> line, const char* caption) {
        if (line.size() > 20) line.erase(line.begin(), line.end() - 20);
        if (line.size() < 2) return;
        const auto at = ImGui::GetCursorScreenPos();
        constexpr float tall = 142.f, left = 34.f;
        const float top = at.y + 32.f, floor = at.y + tall - 22.f, right = at.x + width - 48.f;
        // Only the part of the scale the scores use, in round steps, so a real change is visible.
        const auto [worst, best] = std::ranges::minmax_element(line, {}, [](const bench::Run* run) { return run->score(); });
        const int lowest = std::max(0, static_cast<int>(std::floor(((*worst)->score() - 4.) / 10.)) * 10);
        const int highest = std::clamp(static_cast<int>(std::ceil(((*best)->score() + 4.) / 10.)) * 10, lowest + 20, 100);
        const auto level = [&](double score) { return floor + (top - floor) * static_cast<float>((score - lowest) / (highest - lowest)); };
        for (const int mark : {lowest, highest}) {
            dl.AddLine({at.x + left, level(mark)}, {right, level(mark)}, color(blend(theme.background, theme.text, .14f)));
            const auto words = std::to_string(mark);
            putRight(at.x + left - 8.f, level(mark) - fine * .5f, words, quiet, fine);
        }
        std::vector<ImVec2> points;
        for (std::size_t i = 0; i < line.size(); ++i)
            points.push_back({at.x + left + 8.f + (right - at.x - left - 16.f) * static_cast<float>(i) / static_cast<float>(line.size() - 1), level(line[i]->score())});
        dl.AddPolyline(points.data(), static_cast<int>(points.size()), color(theme.accent), false, 2.f);
        for (const auto& point : points) {
            dl.AddCircleFilled(point, 6.f, color(theme.background), 20);
            dl.AddCircleFilled(point, 4.f, color(theme.accent), 20);
        }
        put({points.back().x + 12.f, points.back().y - body * .5f}, whole(line.back()->score()), theme.text, body);
        const auto day = [&](const bench::Run* run) { return dateText(run->time).substr(0, 6); };
        put({points.front().x - 8.f, floor + 4.f}, day(line.front()), quiet, fine);
        putRight(points.back().x + 8.f, floor + 4.f, day(line.back()), quiet, fine);
        put({at.x, at.y}, "Score", theme.text, body);
        put({at.x + extent("Score", body).x + 12.f, at.y + body - fine}, caption, quiet, fine);
        ImGui::Dummy({width, tall});
    };
    const auto cells = [&](ImVec2 min, float height, const std::string& date, const std::string& score,
                           const std::string& detail, bool muted) {
        const float y = min.y + (height - ImGui::GetFontSize()) * .5f;
        dl.AddText({min.x + 12.f, y}, color(theme.secondary), date.c_str());
        dl.AddText({min.x + width * .26f, y}, color(muted ? theme.secondary : theme.text), score.c_str());
        dl.AddText({min.x + width * .46f, y}, color(theme.secondary), detail.c_str());
    };
    const auto runRow = [&](std::size_t n) {
        const auto& run = history.runs[n];
        ImGui::PushID(static_cast<int>(n));
        const auto min = ImGui::GetCursorScreenPos();
        if (menu.button("###open_run", {width, 34.f})) {
            benchmarkShown_ = n;
            show(BenchmarkView::summary);
        }
        const auto kinds = std::to_string(run.mechanics.size()) + (run.mechanics.size() == 1 ? " mechanic" : " mechanics");
        cells(min, 34.f, dateText(run.time), run.complete ? "Score " + std::to_string(std::lround(run.score())) : "Partial run",
              kinds + ",  " + made(run.goals(), run.attempts()) + " made", !run.complete);
        ImGui::PopID();
    };

    if (benchmarkReadError_) {
        ImGui::PushStyleColor(ImGuiCol_Text, heatmapInk(theme, false));
        ImGui::TextWrapped("Your saved runs could not be read, so new runs won't be kept. Fix or remove Ascend-benchmark-runs.txt, then reload Ascend.");
        ImGui::PopStyleColor();
    }

    {
        const ImGuiID viewKey = ImGui::GetID("###benchmark_view_state");
        const int activeView = progress.benchmarkRunning ? 3 : static_cast<int>(benchmarkView_.load());
        auto* storage = ImGui::GetStateStorage();
        if (storage->GetInt(viewKey, -1) != activeView) {
            storage->SetInt(viewKey, activeView);
            ImGui::SetScrollY(0.f);
        }
    }

    if (progress.benchmarkRunning) {
        // A paused run: what is done, what is on, what is left. Any unfinished mechanic can be played next.
        benchmarkAddOpen_ = false;
        const auto& running = progress.benchmarkPlan;
        const auto& steps = progress.benchmarkSteps;
        menuHeading("Benchmark in progress", 22.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
        {
            const int played = progress.benchmarkSoFar.attempts(), total = std::max(1, running.total());
            const auto at = ImGui::GetCursorScreenPos();
            const auto words = std::to_string(std::min(played, total)) + " of " + std::to_string(total) + " attempts";
            const float bar = width - extent(words, body).x - 16.f, y = at.y + body * .5f;
            dl.AddRectFilled({at.x, y - 4.f}, {at.x + bar, y + 4.f}, color(blend(theme.panel, theme.text, .12f)), 4.f);
            if (played) dl.AddRectFilled({at.x, y - 4.f}, {at.x + std::max(8.f, bar * std::min(1.f, static_cast<float>(played) / total)), y + 4.f}, color(theme.accent), 4.f);
            putRight(at.x + width, at.y, words, quiet, body);
            ImGui::Dummy({width, body + 8.f});
        }
        ImGui::PushStyleColor(ImGuiCol_Text, quiet);
        ImGui::TextUnformatted("Pick any unfinished mechanic to play it next.");
        ImGui::PopStyleColor();
        ImGui::Dummy({0.f, 2.f});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 6.f});
        constexpr float stepHeight = 54.f;
        for (std::size_t n = 0; n < steps.size(); ++n) {
            const auto& step = steps[n];
            if (step.entry < 0 || step.entry >= static_cast<int>(bench::entries().size())) continue;
            const auto& entry = bench::entries()[step.entry];
            const std::string displayName = entry.tiers
                ? entry.name + " (" + training::tierNames[running.tierFor(step.entry)] + ")" : entry.name;
            const int left = std::max(0, step.planned - step.attempts);
            const bool started = step.attempts > 0;
            const auto count = made(step.goals, step.attempts);
            const auto status = step.finished ? count + " made"
                : step.current ? "Playing  " + count + ", " + std::to_string(left) + " left"
                : started ? count + ", " + std::to_string(left) + " left"
                : std::to_string(step.planned) + " attempts";
            const auto min = ImGui::GetCursorScreenPos();
            const ImVec2 max{min.x + width, min.y + stepHeight};
            const float rounding = cornerRounding(theme, 8.f);
            if (step.finished || step.current) {
                dl.AddRectFilled(min, max, color(blend(theme.background, step.current ? theme.accent : theme.panel,
                                                       step.current ? .24f : .55f)), rounding);
                if (step.current) edgeOutline(dl, min, max, color(theme.accent), rounding);
                ImGui::Dummy({width, stepHeight});
            } else {
                ImGui::PushID(static_cast<int>(n));
                if (menu.button("###play_next", {width, stepHeight})) {
                    benchmarkJump_ = static_cast<int>(n);
                    open = false;
                }
                ImGui::PopID();
            }
            glyph({min.x + 12.f, min.y + (stepHeight - 22.f) * .5f}, 22.f, entry.category);
            const float statusW = extent(status, body).x;
            const float checkRoom = step.finished ? 26.f : 0.f;
            const float nameRoom = std::max(40.f, width - 46.f - statusW - checkRoom - 28.f);
            const auto options = bench::optionsText(running, step.entry);
            const float fit = std::min(1.f, nameRoom / std::max(1.f, extent(displayName, body).x));
            const float optionFit = std::min(1.f, nameRoom / std::max(1.f, extent(options, fine).x));
            const float blockH = body * fit + 2.f + fine * optionFit;
            const float top = min.y + (stepHeight - blockH) * .5f;
            put({min.x + 46.f, top}, displayName, theme.text, body * fit);
            put({min.x + 46.f, top + body * fit + 2.f}, options, quiet, fine * optionFit);
            const ImVec4 statusInk = step.finished || step.current || started ? theme.text : theme.secondary;
            putRight(max.x - 14.f - checkRoom, min.y + (stepHeight - body) * .5f, status, statusInk, body);
            if (step.finished) {
                const ImVec2 c{max.x - 22.f, min.y + stepHeight * .5f};
                const ImVec2 tick[]{{c.x - 6.f, c.y}, {c.x - 2.f, c.y + 4.f}, {c.x + 6.f, c.y - 5.f}};
                dl.AddPolyline(tick, 3, color(theme.accent), false, 2.2f);
            }
        }
        ImGui::PopStyleVar();
        ImGui::Dummy({0.f, 2.f});
        pushPrimary(theme, theme.light ? .26f : .44f);
        const bool endSave = menu.button("End & Save###benchmark_end_save", {170.f, 38.f});
        ImGui::PopStyleColor(4);
        // Nothing played yet means nothing to save.
        if (endSave) benchmarkQuit_ = progress.benchmarkSoFar.attempts() > 0 ? BenchmarkQuit::save : BenchmarkQuit::discard;
        ImGui::SameLine();
        if (menu.button("Quit Benchmark", {170.f, 38.f}, training::MenuSound::back)) {
            if (progress.benchmarkSoFar.attempts() > 0) benchmarkQuitOpen_ = true;
            else benchmarkQuit_ = BenchmarkQuit::discard;
        }
    } else if (benchmarkView_ == BenchmarkView::history) {
        menuHeading("History", 22.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 5.f});
        if (history.runs.empty() && benchmarkLegacy_.empty()) ImGui::TextDisabled("Finished runs appear here.");
        // Scores over time, for the runs that can be compared with the latest finished one.
        std::vector<const bench::Run*> line;
        for (auto run = history.runs.rbegin(); run != history.runs.rend(); ++run)
            if (run->complete && (line.empty() || bench::comparable(*run, *line.front()))) line.push_back(&*run);
        std::ranges::reverse(line);
        scoreChart(std::move(line), "Finished runs with the same setup as your latest");
        for (std::size_t n = history.runs.size(); n-- > 0;) runRow(n);
        bool legacyHeading = false;
        for (const auto& test : benchmarkLegacy_) {
            for (auto run = test.history.rbegin(); run != test.history.rend(); ++run) {
                if (!std::exchange(legacyHeading, true)) {
                    ImGui::Dummy({0.f, 4.f});
                    menuHeading("Earlier timed tests", 18.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
                    ImGui::TextDisabled("Scored by time, so they aren't compared with new runs.");
                }
                const auto total = run->total();
                const auto min = ImGui::GetCursorScreenPos();
                cells(min, 26.f, dateText(run->time), test.name, made(total.goals, total.attempts) + " made", true);
                ImGui::Dummy({width, 26.f});
            }
        }
        ImGui::PopStyleVar();
    } else if (benchmarkView_ == BenchmarkView::summary && benchmarkShown_ < history.runs.size()) {
        const auto& run = history.runs[benchmarkShown_];
        const std::span<const bench::Run> earlier{history.runs.data(), benchmarkShown_};
        const float pageScale = ImGui::GetCurrentWindow()->FontWindowScale;
        ImGui::SetWindowFontScale(1.f); // The size the shared result panels are laid out for.
        SummaryView view{theme, headings, iconTexture(trophyIcon_.get()), smallIconTexture(warmupIcon_.get()), width};

        SummaryHeadline headline;
        if (run.complete) {
            const auto best = bench::scoreRecord(earlier, run);
            headline.label = "Run Score";
            headline.value = whole(run.score());
            headline.detail = "of 100, the average of your mechanics.  " + made(run.goals(), run.attempts()) + " made";
            headline.newBest = best && std::lround(run.score()) > std::lround(*best);
            if (headline.newBest) headline.previous = "Previous best: " + whole(*best);
            else if (best) headline.record = "Best: " + whole(std::max(*best, run.score()));
        } else {
            headline.label = "Partial Run";
            headline.value = made(run.goals(), run.attempts());
            headline.detail = "made.  Ended early, so it sets no records.";
        }
        view.headline(headline);

        // Side by side: what to practice, weakest first, and how it is going.
        const auto review = bench::review(earlier, run);
        const float column = (width - SummaryView::gap) * .5f, inner = column - 2.f * SummaryView::pad;
        const auto textHeight = [&](const std::string& text) { return ImGui::CalcTextSize(text.c_str(), nullptr, false, inner).y; };
        constexpr float itemTitle = 20.f, itemGap = 8.f;
        float workHeight = -itemGap;
        for (const auto& item : review.work) workHeight += itemTitle + textHeight(item.detail) + itemGap;
        const float noteHeight = 48.f + std::max(workHeight, textHeight(review.progress));
        const auto note = [&](ImVec2 at, const char* title, int icon) {
            const ImVec2 end{at.x + column, at.y + noteHeight};
            dl.AddRectFilled(at, end, color(blend(theme.background, theme.panel, .45f)), 10.f);
            dl.AddRect(at, end, color(tinted(theme, .20f)), 10.f);
            paintMetricIcon(dl, {at.x + SummaryView::pad, at.y + 12.f}, 17.f, icon, color(theme.accent));
            headings.paint(dl, title, 18.f, {at.x + SummaryView::pad + 25.f, at.y + 11.f}, color(theme.text));
        };
        const auto paragraph = [&](ImVec2 at, const std::string& text, const ImVec4& tint) {
            dl.AddText(ImGui::GetFont(), ImGui::GetFontSize(), at, color(tint), text.c_str(), nullptr, inner);
        };
        const auto notes = ImGui::GetCursorScreenPos();
        note(notes, "What to work on", 4);
        ImVec2 line{notes.x + SummaryView::pad, notes.y + 37.f};
        for (const auto& item : review.work) {
            paragraph(line, item.title, theme.accent);
            line.y += itemTitle;
            paragraph(line, item.detail, theme.text);
            line.y += textHeight(item.detail) + itemGap;
        }
        note({notes.x + column + SummaryView::gap, notes.y}, "Your progress", 7);
        paragraph({notes.x + column + SummaryView::gap + SummaryView::pad, notes.y + 37.f}, review.progress, theme.text);
        view.advance(notes, noteHeight);

        const auto overrideText = [](const bench::MechanicResult& m) {
            std::string text;
            if (m.counted > 0) text += std::to_string(m.counted) + " counted by you";
            if (m.uncounted > 0) {
                if (!text.empty()) text += " / ";
                text += std::to_string(m.uncounted) + " rejected by you";
            }
            return text;
        };
        // Two stats per row leaves enough room for tiered names and Count It / Don't Count totals.
        for (std::size_t first = 0; first < run.mechanics.size(); first += 2) {
            const std::size_t count = std::min<std::size_t>(2, run.mechanics.size() - first);
            const float statRoom = width / static_cast<float>(count) - 2.f * SummaryView::pad;
            std::vector<SummaryStat> stats;
            std::vector<std::pair<std::string, std::string>> overflowOverrides;
            for (std::size_t i = first; i < first + count; ++i) {
                const auto& m = run.mechanics[i];
                const std::string title = m.name();
                SummaryStat stat{title, m.attempts ? summaryPercent(static_cast<float>(m.percent())) : "--",
                                 made(m.goals, m.attempts) + " made", {}, 1};
                if (m.barrier.on()) stat.detail += ",  " + m.barrier.label() + (m.barrier.target() ? " target" : "");
                if (!m.bounces) {
                    const int idx = bench::findEntry(m.id);
                    if (idx >= 0 && bench::hasBounces(bench::entries()[idx].category)) stat.detail += ",  no bounces";
                }
                if (const auto before = bench::mechanicBaseline(earlier, run, m, bench::Period::previous))
                    stat.delta = summaryDelta(static_cast<float>(m.percent()), static_cast<float>(before->score), "%", " vs last run");
                if (const auto overrides = overrideText(m); !overrides.empty()) {
                    const std::string combined = stat.detail + ",  " + overrides;
                    if (ImGui::CalcTextSize(combined.c_str()).x <= statRoom) stat.detail = combined;
                    else if (stat.delta.text.empty()) stat.delta = {overrides, 0};
                    else overflowOverrides.emplace_back(title, overrides);
                }
                stats.push_back(std::move(stat));
            }
            view.stats(stats);
            if (!overflowOverrides.empty()) {
                const float lineH = ImGui::GetFontSize() + 4.f;
                const float boxH = 16.f + lineH * static_cast<float>(overflowOverrides.size());
                const auto box = view.surface(boxH);
                float oy = box.y + 8.f;
                for (const auto& [title, overrides] : overflowOverrides) {
                    const std::string rowText = title + ": " + overrides;
                    dl.AddText({box.x + SummaryView::pad, oy}, color(theme.secondary), rowText.c_str());
                    oy += lineH;
                }
                view.advance(box, boxH);
            }
        }

        std::vector<SummaryRow> rows;
        for (const auto period : {bench::Period::previous, bench::Period::fortnight, bench::Period::quarter}) {
            const auto before = bench::runBaseline(earlier, run, period);
            if (!before) continue; // Not enough runs yet to say anything.
            const float rate = 100.f * run.goals() / std::max(1, run.attempts()), was = 100.f * before->goals / std::max(1, before->attempts);
            rows.push_back({bench::periodNames[static_cast<int>(period)],
                {{"from " + whole(before->score), summaryDelta(static_cast<float>(run.score()), static_cast<float>(before->score), "")},
                 {"from " + summaryPercent(was), summaryDelta(rate, was)}}});
        }
        view.comparison("Compared with", {"Run score", "Shots made"}, rows);

        for (std::size_t first = 0; first < run.mechanics.size(); first += 2) {
            std::vector<SummaryRecord> records;
            for (std::size_t i = first; i < std::min(first + 2, run.mechanics.size()); ++i) {
                const auto& m = run.mechanics[i];
                const int best = bench::streakRecord(earlier, m);
                const bool isNew = run.complete && best > 0 && m.bestStreak > best;
                records.push_back({m.name(), std::to_string(run.complete ? std::max(best, m.bestStreak) : best), isNew});
            }
            view.records(records, first ? "" : "Best streaks", {}, true);
        }
        ImGui::SetWindowFontScale(pageScale);
    } else if (benchmarkView_ == BenchmarkView::progress && benchmarkStats_ >= 0
               && benchmarkStats_ < static_cast<int>(history.saved.size())) {
        const auto& saved = history.saved[benchmarkStats_];
        const auto played = bench::runsOf(history, saved.plan);
        menuHeading(saved.name.c_str(), 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
        {
            const auto at = ImGui::GetCursorScreenPos();
            cut(at, at.x + width, mechanicNames(saved.plan), quiet);
            ImGui::Dummy({width, ImGui::GetTextLineHeight()});
        }
        {
            constexpr float big = 34.f;
            const auto at = ImGui::GetCursorScreenPos();
            float x = at.x;
            const auto figure = [&](const std::string& value, const char* unit) {
                headings.paint(dl, value.c_str(), big, {x, at.y}, color(theme.text));
                x += headings.width(value, big) + 8.f;
                put({x, at.y + big - body - 3.f}, unit, quiet, body);
                x += extent(unit, body).x + 30.f;
            };
            figure(std::to_string(played.size()), played.size() == 1 ? "time played" : "times played");
            if (!played.empty()) {
                double best = 0.;
                for (const auto n : played) best = std::max(best, history.runs[n].score());
                figure(whole(best), "best score");
                figure(whole(history.runs[played.back()].score()), "latest");
            }
            if (played.size() > 1) {
                const long change = std::lround(history.runs[played.back()].score())
                    - std::lround(history.runs[played.front()].score());
                figure((change > 0 ? "+" : "") + std::to_string(change), "since your first run");
            }
            ImGui::Dummy({width, big + 4.f});
        }
        if (played.size() < 2)
            ImGui::TextDisabled("%s", played.empty() ? "Finish this benchmark to start tracking your improvement."
                                                     : "Finish it once more to see how you are improving.");
        std::vector<const bench::Run*> line;
        for (const auto n : played) line.push_back(&history.runs[n]);
        scoreChart(std::move(line), "Every finished run of this benchmark");
        if (!played.empty()) {
            ImGui::Dummy({0.f, 4.f});
            menuHeading("Mechanics", 20.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            const std::array columns{width - 250.f, width - 140.f, width - 16.f}; // Right edges.
            {
                const auto at = ImGui::GetCursorScreenPos();
                putRight(at.x + columns[0], at.y, "First", quiet, fine);
                putRight(at.x + columns[1], at.y, "Latest", quiet, fine);
                putRight(at.x + columns[2], at.y, "Change", quiet, fine);
                ImGui::Dummy({width, fine + 2.f});
            }
            for (const auto& latest : history.runs[played.back()].mechanics) {
                // The first run of this benchmark that had a go at it.
                const bench::MechanicResult* first = nullptr;
                for (const auto n : played) {
                    for (const auto& m : history.runs[n].mechanics)
                        if (m.sameTest(latest) && m.attempts) { first = &m; break; }
                    if (first) break;
                }
                const auto at = ImGui::GetCursorScreenPos();
                const float y = at.y + (30.f - body) * .5f;
                dl.AddLine(at, {at.x + width, at.y}, color(blend(theme.background, theme.text, .14f)));
                cut({at.x + 12.f, y}, at.x + columns[0] - 80.f, latest.name(), theme.text);
                const auto rate = [](const bench::MechanicResult* m) {
                    return m && m->attempts ? bench::rateText(m->percent()) : std::string("--");
                };
                putRight(at.x + columns[0], y, rate(first), theme.secondary, body);
                putRight(at.x + columns[1], y, rate(&latest), theme.text, body);
                if (played.size() > 1 && first && latest.attempts) {
                    const long change = std::lround(latest.percent()) - std::lround(first->percent());
                    putRight(at.x + columns[2], y, (change > 0 ? "+" : "") + std::to_string(change) + "%",
                             change > 0 ? theme.accent : change < 0 ? heatmapInk(theme, false) : theme.secondary, body);
                }
                ImGui::Dummy({width, 30.f});
            }
            ImGui::Dummy({0.f, 4.f});
            menuHeading("Runs", 20.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 5.f});
            for (auto n = played.rbegin(); n != played.rend(); ++n) runRow(*n);
            ImGui::PopStyleVar();
        }
    } else if (benchmarkView_ != BenchmarkView::plan) {
        // Home: the saved benchmarks down the left and the picked one beside the list. With none, the way to the first.
        const auto areaMin = ImGui::GetCursorScreenPos();
        const auto areaSize = ImGui::GetContentRegionAvail();
        const int count = static_cast<int>(history.saved.size());
        const bool sharing = training::developerFeaturesEnabled();
        // Runs from before benchmarks were saved are still worth looking at.
        const bool pastRuns = !history.runs.empty() || !benchmarkLegacy_.empty();
        if (count == 0) {
            constexpr const char* pitch =
                "Receive a score for a custom playlist of mechanics. Play it regularly and visualize your improvement over time.";
            const float stageW = std::min(860.f, areaSize.x - 8.f);
            const bool wide = stageW >= 615.f;
            const float pad = wide ? 30.f : 18.f;
            const float contentWidth = std::min(400.f, stageW - 2.f * pad);
            // The foot of the card shows what there is to pick from.
            const float footHeight = wide ? 70.f : 0.f;
            const float stageH = std::max(200.f + 2.f * pad + footHeight, std::min(areaSize.y - 16.f, 400.f + footHeight));
            const ImVec2 stageMin{std::floor(areaMin.x + (areaSize.x - stageW) * .5f),
                                  std::floor(areaMin.y + std::max(6.f, (areaSize.y - stageH) * .45f))};
            const ImVec2 stageMax{stageMin.x + stageW, stageMin.y + stageH};
            fillGradient(dl, stageMin, stageMax, cardTint(theme, theme.light ? .09f : .20f),
                         blend(theme.panel, theme.background, .45f), 16.f);
            if (wide) {
                const float paneLeft = stageMin.x + 2.f * pad + contentWidth;
                const float paneWidth = stageMax.x - paneLeft;
                const ImVec2 art{paneLeft + paneWidth * .5f, stageMin.y + (stageH - footHeight) * .5f};
                const float size = std::floor(std::min({paneWidth * .6f, stageH * .55f, 220.f}));
                paintStageBackdrop(dl, art, paneWidth, stageW, stageH - footHeight,
                                   watermarkTexture(benchmarkWatermarkSlot, benchmarkIcon_.get()), theme);
                outlineGradient(dl, stageMin, stageMax, theme, 16.f);
                if (auto* mark = benchmarkArtTexture()) {
                    const ImVec2 min{art.x - size * .5f, art.y - size * .5f};
                    paintIconGlow(dl, min, size, theme, iconGlow(mark));
                    dl.AddImage(mark, min, {min.x + size, min.y + size}, {0, 0}, {1, 1}, color(theme.accent));
                }
            } else {
                outlineGradient(dl, stageMin, stageMax, theme, 16.f);
            }
            const float copyX = stageMin.x + pad;
            const float titleSize = wide ? 36.f : 26.f;
            const float pitchHeight = extent(pitch, ImGui::GetFontSize(), contentWidth).y;
            const float blockHeight = titleSize + 14.f + pitchHeight + 24.f + 46.f + (sharing ? 49.f : 0.f);
            const float top = std::floor(stageMin.y + (stageH - footHeight - blockHeight) * .5f);
            headings.paint(dl, "Build Your Benchmark", titleSize, {copyX, top}, color(theme.text));
            dl.AddText(ImGui::GetFont(), ImGui::GetFontSize(), {copyX, top + titleSize + 14.f}, color(theme.secondary),
                       pitch, nullptr, contentWidth);
            // Import and the clock sit beside it as icons, and it takes the room of any that are missing.
            const float buildWidth = std::min(250.f, stageW - 2.f * pad - 112.f);
            const float buttonY = top + titleSize + 14.f + pitchHeight + 24.f;
            ImGui::SetCursorScreenPos({copyX, buttonY});
            menu.prefer("###benchmark_build_first");
            pushPrimary(theme, theme.light ? .21f : .40f);
            const bool first = menu.button("Start Building###benchmark_build_first",
                                           {buildWidth + (sharing ? 0.f : 56.f) + (pastRuns ? 0.f : 56.f), 46.f});
            ImGui::PopStyleColor(4);
            if (first) build(-1);
            float iconX = ImGui::GetItemRectMax().x + 10.f;
            if (sharing) {
                ImGui::SetCursorScreenPos({iconX, buttonY});
                if (menu.button("###import_code", {46.f, 46.f})) openImport(training::share::Kind::benchmark);
                paintDownload(dl, {iconX + 23.f, buttonY + 23.f}, 24.f, color(theme.text));
                iconX += 56.f;
            }
            if (pastRuns) {
                ImGui::SetCursorScreenPos({iconX, buttonY});
                if (menu.button("###benchmark_home_history", {46.f, 46.f})) show(BenchmarkView::history);
                if (auto* clock = iconTexture(historyIcon_.get()))
                    dl.AddImage(clock, {iconX + 11.f, buttonY + 11.f}, {iconX + 35.f, buttonY + 35.f},
                                {0, 0}, {1, 1}, color(theme.accent));
            }
            if (sharing) {
                ImGui::SetCursorScreenPos({copyX, buttonY + 56.f});
                if (menu.button("My Weaknesses", {buildWidth, 39.f})) weaknessOpen_ = true;
                if (menu.controller() && menu.focused("###import_code"))
                    put({copyX, buttonY + 102.f}, "Import a code", quiet, fine);
            }
            if (footHeight > 0.f) {
                const float footTop = stageMax.y - footHeight;
                dl.AddLine({stageMin.x + pad, footTop}, {stageMax.x - pad, footTop}, color(tinted(theme, .26f)));
                const float slot = (stageW - 2.f * pad) / bench::categoryCount;
                for (int i = 0; i < bench::categoryCount; ++i) {
                    const char* name = bench::categories[i];
                    const float x = std::floor(stageMin.x + pad + slot * i + (slot - 32.f - extent(name, body).x) * .5f);
                    glyph({x, footTop + (footHeight - 26.f) * .5f}, 26.f, i);
                    put({x + 32.f, footTop + (footHeight - body) * .5f}, name, theme.secondary, body);
                }
            }
        } else {
            const int recent = history.last >= 0 && history.last < count ? history.last : count - 1;
            if (benchmarkSelected_ < 0 || benchmarkSelected_ >= count) benchmarkSelected_ = recent;
            const int picked = benchmarkSelected_;
            // The best finished score of a saved benchmark, or -1.
            const auto bestOf = [&](const bench::Plan& plan) {
                double best = -1.;
                for (const auto n : bench::runsOf(history, plan))
                    if (history.runs[n].complete) best = std::max(best, history.runs[n].score());
                return best;
            };

            constexpr float railWidth = 250.f, gap = 24.f, playHeight = 50.f;
            const float detailX = areaMin.x + railWidth + gap, detailWidth = areaSize.x - railWidth - gap;
            const float bottom = areaMin.y + areaSize.y;
            dl.AddLine({areaMin.x + railWidth + gap * .5f, areaMin.y}, {areaMin.x + railWidth + gap * .5f, bottom},
                       color(uiColor(training::board::divider)));
            const bool playable = history.saved[picked].plan.total() > 0;
            const char* playLabel = playable ? "Play benchmark###benchmark_recent" : "Edit benchmark###benchmark_recent";
            menu.prefer(playLabel);
            const ImGuiID playId = ImGui::GetID(playLabel);

            // ---- The list ----
            benchmarkSort_ = std::clamp(benchmarkSort_, 0, 2);
            std::vector<int> order;
            for (int i = count; i-- > 0;) order.push_back(i);
            if (benchmarkSort_ == 0) {
                std::ranges::stable_partition(order, [&](int i) { return history.saved[i].favorite; });
            } else if (benchmarkSort_ == 1) {
                const auto newest = [&](int i) {
                    const auto played = bench::runsOf(history, history.saved[i].plan);
                    return played.empty() ? -1LL : history.runs[played.back()].time;
                };
                std::ranges::stable_sort(order, [&](int a, int b) { return newest(a) > newest(b); });
            } else {
                const auto folded = [](std::string text) {
                    for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    return text;
                };
                std::ranges::stable_sort(order, [&](int a, int b) { return folded(history.saved[a].name) < folded(history.saved[b].name); });
            }
            bool jumpToPlay = false, startNew = false, weakness = false, allRuns = false;
            ImGui::SetCursorScreenPos(areaMin);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{});
            ImGui::BeginChild("##benchmark_rail", {railWidth, areaSize.y}, false);
            ImGui::PopStyleColor();
            const float railScroll = menu.scrollSide(1);
            {
                auto& rail = *ImGui::GetWindowDrawList();
                const float wide = ImGui::GetContentRegionAvail().x;
                constexpr float itemHeight = 58.f, buttonHeight = 36.f, buttonGap = 6.f;
                menu.column = 1;
                if (count > 1) {
                    constexpr std::array sortNames{"Favorites", "Recent", "Name"};
                    const auto words = std::string("Sort: ") + sortNames[static_cast<std::size_t>(benchmarkSort_)] + "###benchmark_sort";
                    if (menu.button(words.c_str(), {wide, 30.f})) benchmarkSort_ = (benchmarkSort_ + 1) % 3;
                }
                for (const int index : order) {
                    const auto& saved = history.saved[index];
                    ImGui::PushID(index);
                    const bool selected = index == picked;
                    const bool pressed = railItem(menu, theme, "###benchmark", {wide, itemHeight}, selected);
                    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                    if (selected && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
                    const double best = bestOf(saved.plan);
                    const auto score = best >= 0. ? whole(best) : std::string{};
                    const float scoreLeft = max.x - 10.f - (score.empty() ? 0.f : ImGui::CalcTextSize(score.c_str()).x + 8.f);
                    float nameX = min.x + 12.f;
                    if (saved.favorite) {
                        paintStar(rail, {nameX + 8.f, min.y + 18.f}, true, color(theme.accent));
                        nameX += 24.f;
                    }
                    paintClipped(rail, {nameX, min.y + 7.f}, scoreLeft, saved.name, theme.text);
                    if (!score.empty())
                        rail.AddText({max.x - 10.f - ImGui::CalcTextSize(score.c_str()).x, min.y + 7.f}, color(theme.accent), score.c_str());
                    const auto size = std::to_string(saved.plan.total()) + " attempts, "
                        + bench::estimateText(bench::estimate(history, saved.plan));
                    rail.AddText(ImGui::GetFont(), fine, {min.x + 12.f, max.y - fine - 8.f}, color(theme.secondary), size.c_str());
                    // Under the controller, confirm also moves on to Play.
                    if (pressed) {
                        benchmarkSelected_ = index;
                        jumpToPlay = menu.controller();
                    }
                    ImGui::PopID();
                }
                const int buttons = sharing ? 3 : 2;
                const float block = buttons * buttonHeight + (buttons - 1) * buttonGap;
                const float listEnd = ImGui::GetCursorScreenPos().y;
                const float windowEnd = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - block;
                const float x = ImGui::GetCursorScreenPos().x;
                float y = std::max(listEnd, windowEnd - ImGui::GetScrollY());
                const auto foot = [&](const char* label) {
                    ImGui::SetCursorScreenPos({x, y});
                    y += buttonHeight + buttonGap;
                    return menu.button(label, {wide, buttonHeight});
                };
                startNew = foot("+ New benchmark###new_benchmark");
                if (sharing) weakness = foot("Build from my weaknesses###benchmark_weakness");
                allRuns = foot("All runs###benchmark_all_runs");
                menu.column = 0;
            }
            menu.anchorScrolledFocus(railScroll);
            ImGui::EndChild();
            if (jumpToPlay) menu.focusId(playId);

            // ---- The picked benchmark ----
            auto& saved = history.saved[picked];
            const auto played = bench::runsOf(history, saved.plan);
            std::vector<const bench::Run*> finished;
            for (const auto n : played)
                if (history.runs[n].complete) finished.push_back(&history.runs[n]);
            const float toolsWidth = routineToolsWidth(sharing);
            {
                const float room = detailWidth - toolsWidth - 16.f;
                float size = 28.f;
                while (size > 20.f && headings.width(saved.name, size) > room) size -= 2.f;
                std::string name = saved.name;
                if (headings.width(name, size) > room) {
                    while (!name.empty() && headings.width(name + "...", size) > room) {
                        name.pop_back();
                        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
                    }
                    name += "...";
                }
                headings.paint(dl, name, size, {detailX, areaMin.y + 2.f}, color(theme.text));
            }
            {
                const float seconds = bench::estimate(history, saved.plan);
                const auto figure = bench::estimateFigure(seconds);
                const auto words = std::to_string(saved.plan.total()) + " attempts, about " + figure
                    + (seconds < 52.5f ? " seconds" : figure == "1" ? " minute" : " minutes");
                put({detailX, areaMin.y + 42.f}, words, theme.secondary, body);
            }
            const bool fresh = std::chrono::steady_clock::now() < shareCopiedUntil_;
            const int copied = !fresh ? 0 : shareCopied_ == picked ? 1 : shareCopied_ == picked + 1000 ? -1 : 0;
            menu.column = 2;
            ImGui::PushID(picked);
            const auto tools = routineTools(menu, theme, {detailX + detailWidth, areaMin.y}, saved.favorite, sharing, copied,
                                            trashHold_, menuAcceptHeld_.load(), "###delete_benchmark");
            ImGui::PopID();
            if (!tools.caption.empty())
                putRight(detailX + detailWidth, areaMin.y + toolHeight + 7.f, tools.caption, theme.secondary, fine);

            // The best score on a dial, and how it has been going beside it.
            double best = -1.;
            for (const auto* run : finished) best = std::max(best, run->score());
            const ImVec2 middle{detailX + 64.f, areaMin.y + 134.f};
            {
                constexpr float radius = 52.f, stroke = 11.f, from = IM_PI * .75f, sweep = IM_PI * 1.5f;
                const auto arc = [&](float share, ImU32 ink) {
                    dl.PathArcTo(middle, radius, from, from + sweep * share, 48);
                    dl.PathStroke(ink, false, stroke);
                    for (const float at : {from, from + sweep * share})
                        dl.AddCircleFilled({middle.x + std::cos(at) * radius, middle.y + std::sin(at) * radius}, stroke * .5f, ink, 12);
                };
                arc(1.f, color(uiColor(training::board::divider)));
                if (best > 0.) arc(std::clamp(static_cast<float>(best / 100.), 0.f, 1.f), color(theme.accent));
                const auto number = best >= 0. ? whole(best) : std::string("--");
                headings.paint(dl, number, 32.f, {middle.x - headings.width(number, 32.f) * .5f, middle.y - 22.f}, color(theme.text));
                const char* caption = best >= 0. ? "best" : "no score";
                put({middle.x - extent(caption, fine).x * .5f, middle.y + 20.f}, caption, theme.secondary, fine);
            }
            const float sideX = detailX + 148.f;
            {
                std::string headline = "Not finished yet", trend = "Play it once to set your score.";
                if (!finished.empty()) {
                    const long latest = std::lround(finished.back()->score());
                    headline = finished.size() > 1 && latest >= std::lround(best) && latest > std::lround(finished.front()->score())
                        ? "New personal best last run" : "Last run " + std::to_string(latest);
                    const long change = latest - std::lround(finished.front()->score());
                    trend = finished.size() == 1 ? "1 run so far"
                        : std::to_string(finished.size()) + " runs, "
                            + (change > 0 ? "up " + std::to_string(change) + " since your first"
                               : change < 0 ? "down " + std::to_string(-change) + " since your first" : std::string("level with your first"));
                }
                headings.paint(dl, headline, 22.f, {sideX, areaMin.y + 90.f}, color(theme.text));
                put({sideX, areaMin.y + 122.f}, trend, theme.secondary, body);
                ImGui::SetCursorScreenPos({sideX, areaMin.y + 152.f});
            }
            const bool progressPressed = menu.button("See progress###saved_stats", {150.f, 34.f});

            // Each mechanic with how the last run that had a go at it went, the weakest one marked.
            const auto mechanics = saved.plan.order();
            std::vector<double> rates(mechanics.size(), -1.);
            for (std::size_t i = 0; i < mechanics.size(); ++i) {
                const auto& entry = bench::entries()[mechanics[i]];
                for (auto n = played.rbegin(); n != played.rend() && rates[i] < 0.; ++n)
                    for (const auto& m : history.runs[*n].mechanics)
                        if (m.id == entry.id && m.attempts) { rates[i] = m.percent(); break; }
            }
            int weakest = -1, rated = 0;
            for (std::size_t i = 0; i < rates.size(); ++i) {
                if (rates[i] < 0.) continue;
                ++rated;
                if (weakest < 0 || rates[i] < rates[static_cast<std::size_t>(weakest)]) weakest = static_cast<int>(i);
            }
            if (rated < 2 || rates[static_cast<std::size_t>(weakest)] >= 100.) weakest = -1;
            const ImVec4 warn{1.f, .61f, .38f, 1.f};
            const float listTop = areaMin.y + 194.f;
            const float listRoom = bottom - playHeight - 8.f - listTop;
            const int total = static_cast<int>(mechanics.size());
            const int single = std::max(1, static_cast<int>(listRoom / 34.f));
            // Too long for one column: two narrow ones, without the bars.
            const bool halves = total > single;
            const float rowHeight = halves ? std::floor(listRoom / static_cast<float>(single))
                : std::clamp(std::floor(listRoom / static_cast<float>(std::max(1, total))), 34.f, 44.f);
            const float columnWidth = halves ? std::floor((detailWidth - 20.f) * .5f) : detailWidth;
            const int room = halves ? single * 2 : total;
            const int shown = total <= room ? total : room - 1;
            // The column the names need, difficulty included, so the marks and bars line up after it.
            const auto titleOf = [&](int index) {
                const auto& entry = bench::entries()[index];
                return entry.tiers ? entry.name + " (" + training::tierNames[saved.plan.tierFor(index)] + ")" : entry.name;
            };
            float nameColumn = 120.f;
            for (const int i : mechanics) nameColumn = std::max(nameColumn, extent(titleOf(i).c_str(), body).x + 16.f);
            nameColumn = std::min(nameColumn, detailWidth * .46f);
            for (int slot = 0; slot < shown; ++slot) {
                // The weakest is never one of those left out.
                const int i = weakest >= shown && slot == shown - 1 ? weakest : slot;
                const int index = mechanics[static_cast<std::size_t>(i)];
                const auto& entry = bench::entries()[index];
                const float x = detailX + (halves && slot >= single ? columnWidth + 20.f : 0.f);
                const float y = listTop + rowHeight * static_cast<float>(halves ? slot % single : slot);
                const float textY = std::floor(y + (rowHeight - body) * .5f);
                const double rate = rates[static_cast<std::size_t>(i)];
                const bool weak = i == weakest;
                dl.AddLine({x, y}, {x + columnWidth, y}, color(uiColor(training::board::divider)));
                const float icon = std::min(24.f, rowHeight - 8.f);
                glyph({x + 2.f, std::floor(y + (rowHeight - icon) * .5f)}, icon, entry.category);
                const auto name = titleOf(index);
                const auto percent = rate >= 0. ? bench::rateText(rate) : std::string("--");
                putRight(x + columnWidth, textY, percent, weak ? warn : theme.text, body);
                if (halves) {
                    paintClipped(dl, {x + 34.f, textY}, x + columnWidth - extent(percent, body).x - 10.f, name, weak ? warn : theme.text);
                    continue;
                }
                paintClipped(dl, {x + 34.f, textY}, x + 34.f + nameColumn - 6.f, name, theme.text);
                constexpr std::string_view chip = "Work on this";
                const float chipLeft = x + 34.f + nameColumn, chipWidth = extent(chip, fine).x + 14.f;
                if (weak) {
                    const ImVec2 min{chipLeft, std::floor(y + (rowHeight - fine - 6.f) * .5f)};
                    dl.AddRect(min, {min.x + chipWidth, min.y + fine + 6.f}, color(blend(theme.panel, warn, .55f)), boardRounding);
                    put({min.x + 7.f, min.y + 2.f}, chip, warn, fine);
                }
                const float barLeft = chipLeft + chipWidth + 12.f, barRight = x + columnWidth - 58.f;
                if (barRight - barLeft > 30.f) {
                    const float barY = std::floor(y + rowHeight * .5f - 4.f);
                    dl.AddRectFilled({barLeft, barY}, {barRight, barY + 8.f}, color(cardTint(theme, .30f)), 4.f);
                    if (rate > 0.)
                        dl.AddRectFilled({barLeft, barY}, {barLeft + (barRight - barLeft) * static_cast<float>(rate / 100.), barY + 8.f},
                                         color(weak ? warn : theme.accent), 4.f);
                }
            }
            if (shown < total) {
                const auto more = "and " + std::to_string(total - shown) + " more";
                const float x = detailX + columnWidth + 20.f, y = listTop + rowHeight * static_cast<float>(single - 1);
                dl.AddLine({x, y}, {x + columnWidth, y}, color(uiColor(training::board::divider)));
                put({x + 34.f, std::floor(y + (rowHeight - body) * .5f)}, more, theme.secondary, body);
            }

            ImGui::SetCursorScreenPos({detailX, bottom - playHeight});
            pushPrimary(theme, theme.light ? .26f : .44f);
            const bool quickStart = menu.button(playLabel, {detailWidth, playHeight});
            ImGui::PopStyleColor(4);
            menu.column = 0;

            if (quickStart) {
                if (playable) play(picked);
                else build(picked);
            }
            if (progressPressed) openStats(picked);
            if (tools.favorite) {
                saved.favorite = !saved.favorite;
                SaveBenchmarks();
            }
            if (tools.edit) build(picked);
            if (tools.share) copyCode(picked, training::share::benchmarkCode(saved, history.custom));
            if (tools.import) openImport(training::share::Kind::benchmark);
            if (tools.remove) {
                bench::eraseSaved(history, picked);
                benchmarkSelected_ = benchmarkEditing_ = benchmarkStats_ = -1;
                SaveBenchmarks(); // Its runs stay in History.
                menu.reset();
            }
            if (startNew) build(-1);
            if (weakness) weaknessOpen_ = true;
            if (allRuns) show(BenchmarkView::history);
        }
    } else {
        auto& plan = history.plan;
        bool planChanged = false;
        const int entryCount = static_cast<int>(bench::entries().size());
        benchmarkPreview_ = std::clamp(benchmarkPreview_, -1, entryCount - 1);
        const auto origin = ImGui::GetCursorScreenPos();
        const float viewport = ImGui::GetContentRegionAvail().y;

        // ---- Top line: how big the run is, then History and Options ----
        constexpr float iconWidth = 44.f, big = 34.f;
        const float topHeight = ImGui::GetFrameHeight() + 2.f;
        const float iconsLeft = origin.x + width - 2.f * iconWidth - 10.f;
        constexpr float resetWidth = 76.f;
        const float resetLeft = iconsLeft - resetWidth - 10.f;
        const auto iconButton = [&](const char* id, float x, ImTextureID icon) {
            ImGui::SetCursorScreenPos({x, origin.y});
            const bool pressed = menu.button(id, {iconWidth, topHeight});
            const ImVec2 middle{x + iconWidth * .5f, origin.y + topHeight * .5f};
            if (icon)
                dl.AddImage(icon, {middle.x - 11.f, middle.y - 11.f}, {middle.x + 11.f, middle.y + 11.f},
                            {0, 0}, {1, 1}, color(theme.accent));
            return pressed;
        };
        // The controller starts on the open category, not on the buttons above it.
        if (benchmarkGroup_ < 0 || benchmarkGroup_ >= bench::categoryCount) benchmarkGroup_ = 0;
        ImGui::PushID(benchmarkSelectedOnly_ && benchmarkSearch_[0] == '\0' ? "selected" : bench::categories[benchmarkGroup_]);
        menu.prefer("###category");
        ImGui::PopID();
        if (iconButton("###benchmark_history", iconsLeft, iconTexture(historyIcon_.get()))) show(BenchmarkView::history);
        if (iconButton("###benchmark_options", origin.x + width - iconWidth, iconTexture(settingsIcon_.get())))
            benchmarkOptionsOpen_ = true;
        if (!plan.order().empty()) {
            ImGui::SetCursorScreenPos({resetLeft, origin.y});
            if (menu.button("Reset###benchmark_reset", {resetWidth, topHeight})) plan = bench::Plan{};
        }

        const float headY = origin.y + std::floor((topHeight - big) * .5f);
        const int chosen = static_cast<int>(plan.order().size());
        {
            float x = origin.x;
            const auto figure = [&](const std::string& value, const char* unit) {
                headings.paint(dl, value.c_str(), big, {x, headY}, color(theme.text));
                x += headings.width(value, big) + 8.f;
                put({x, headY + big - body - 3.f}, unit, quiet, body);
                x += extent(unit, body).x + 30.f;
            };
            if (chosen) {
                const float seconds = bench::estimate(history, plan);
                figure(std::to_string(plan.total()), "attempts");
                const auto amount = bench::estimateFigure(seconds);
                put({x - 18.f, headY + big - body - 3.f}, "about " + amount
                        + (seconds < 52.5f ? " seconds" : amount == "1" ? " minute" : " minutes"), quiet, body);
            } else {
                headings.paint(dl, "Pick your mechanics", big, {x, headY}, color(theme.text));
            }
        }

        // ---- Three columns: categories, mechanics, preview. One search box spans the first two ----
        const float bodyTop = origin.y + std::max(topHeight, big) + 14.f, gap = 16.f;
        constexpr float categoryWidth = 190.f, searchIndent = 40.f, between = 8.f, stepper = 190.f;
        const float remaining = width - categoryWidth - 2.f * gap;
        const float mechanicWidth = std::floor(remaining * .52f);
        const float mechanicLeft = origin.x + categoryWidth + gap, previewLeft = mechanicLeft + mechanicWidth + gap;
        const float previewWidth = origin.x + width - previewLeft;
        const ImU32 divider = color(uiColor(training::board::divider));
        {
            const bool typed = benchmarkSearch_[0] != '\0';
            const float searchWidth = categoryWidth + gap + mechanicWidth;
            const ImVec4 inset = blend(theme.background, {0.f, 0.f, 0.f, 1.f}, .35f);
            ImGui::SetCursorScreenPos({origin.x, bodyTop});
            // Typing takes a keyboard, so the controller passes straight over the box.
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {searchIndent, (topHeight - body) * .5f});
            ImGui::PushStyleColor(ImGuiCol_FrameBg, inset);
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, inset);
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, inset);
            ImGui::SetNextItemWidth(typed ? searchWidth - topHeight - 6.f : searchWidth);
            ImGui::InputTextWithHint("##benchmark_search", "Search mechanics...", benchmarkSearch_, sizeof(benchmarkSearch_));
            const bool typing = ImGui::IsItemActive();
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar();
            ImGui::PopItemFlag();
            dl.AddRect({origin.x, bodyTop}, {origin.x + (typed ? searchWidth - topHeight - 6.f : searchWidth), bodyTop + topHeight},
                       typing ? color(theme.accent) : divider, cornerRounding(theme, 8.f));
            const ImVec2 lens{origin.x + 20.f, bodyTop + topHeight * .5f};
            dl.AddCircle({lens.x - 2.f, lens.y - 2.f}, 6.2f, color(theme.accent), 20, 2.f);
            dl.AddLine({lens.x + 2.4f, lens.y + 2.4f}, {lens.x + 7.8f, lens.y + 7.8f}, color(theme.accent), 2.2f);
            if (typed) {
                ImGui::SetCursorScreenPos({origin.x + searchWidth - topHeight, bodyTop});
                menu.column = 1;
                if (menu.button("###benchmark_search_clear", {topHeight, topHeight})) benchmarkSearch_[0] = '\0';
                menu.column = 0;
                const ImVec2 c{origin.x + searchWidth - topHeight * .5f, bodyTop + topHeight * .5f};
                const ImU32 ink = color(theme.secondary);
                dl.AddLine({c.x - 4.8f, c.y - 4.8f}, {c.x + 4.8f, c.y + 4.8f}, ink, 1.8f);
                dl.AddLine({c.x - 4.8f, c.y + 4.8f}, {c.x + 4.8f, c.y - 4.8f}, ink, 1.8f);
            }
        }

        const auto lower = [](std::string_view text) {
            std::string out;
            out.reserve(text.size());
            for (char ch : text)
                out.push_back(ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch);
            return out;
        };
        const std::string query = lower(benchmarkSearch_);
        const bool searching = !query.empty();
        const int category = benchmarkGroup_;
        const bool selectedList = benchmarkSelectedOnly_ && !searching;
        const ImGuiID settingsOwnerKey = ImGui::GetID("###benchmark_settings_owner");
        auto* const pageStorage = ImGui::GetStateStorage(); // The dialogs read it, so a gear in the list writes here.
        const float columnsTop = bodyTop + topHeight + 10.f;
        int deleteEntry = -1;
        float columnsBottom = columnsTop;

        // A small gear button that opens a settings dialog, remembering where focus returns to.
        const auto gearButton = [&](const char* id, ImVec2 at, float size) {
            ImGui::SetCursorScreenPos(at);
            const bool pressed = menu.button(id, {size, size});
            const ImVec2 middle{at.x + size * .5f, at.y + size * .5f};
            const float half = std::floor(size * .32f);
            if (auto* icon = iconTexture(settingsIcon_.get()))
                ImGui::GetWindowDrawList()->AddImage(icon, {middle.x - half, middle.y - half}, {middle.x + half, middle.y + half},
                                                     {0, 0}, {1, 1}, color(theme.accent));
            if (pressed) pageStorage->SetInt(settingsOwnerKey, static_cast<int>(ImGui::GetItemID()));
            return pressed;
        };

        // ---- Column 1: Selected, then one item per category ----
        {
            constexpr float itemHeight = 42.f, itemGap = 6.f;
            float y = columnsTop;
            menu.column = 1;
            const auto item = [&](const char* id, int kind, const char* name, int count, bool active) {
                const ImVec2 min{origin.x, y}, max{origin.x + categoryWidth, y + itemHeight};
                const float rounding = cornerRounding(theme, 8.f);
                dl.AddRectFilled(min, max, color(active ? blend(theme.panel, theme.accent, .20f) : cardTint(theme, .16f)), rounding);
                if (active) edgeOutline(dl, min, max, color(theme.accent), rounding);
                ImGui::PushID(id);
                ImGui::SetCursorScreenPos(min);
                const bool pressed = menu.invisible("###category", {categoryWidth, itemHeight}, true, false);
                menu.paintFocus("###category", false, rounding);
                if (ImGui::IsItemHovered() && !menu.controller()) edgeOutline(dl, min, max, active ? color(theme.accent) : divider, rounding);
                ImGui::PopID();
                if (kind < 0) {
                    const ImVec2 c{min.x + 23.f, min.y + itemHeight * .5f};
                    const ImVec2 tick[]{{c.x - 7.f, c.y}, {c.x - 2.f, c.y + 5.f}, {c.x + 7.f, c.y - 6.f}};
                    dl.AddPolyline(tick, 3, color(theme.accent), false, 2.4f);
                } else {
                    glyph({min.x + 12.f, min.y + (itemHeight - 24.f) * .5f}, 24.f, kind);
                }
                const float badge = count > 0 || kind < 0 ? extent(std::to_string(count), body).x + 12.f : 0.f;
                headings.paint(dl, name, 19.f, {min.x + 46.f, min.y + (itemHeight - 19.f) * .5f - 1.f}, color(theme.text));
                if (badge > 0.f)
                    putRight(max.x - 12.f, min.y + (itemHeight - body) * .5f, std::to_string(count), count > 0 ? theme.accent : quiet, body);
                y += itemHeight + itemGap;
                return pressed;
            };
            if (item("selected", -1, "Selected", static_cast<int>(plan.picked().size()), selectedList)) {
                benchmarkSelectedOnly_ = true;
                benchmarkSearch_[0] = '\0';
            }
            for (int c = 0; c < bench::categoryCount; ++c) {
                int picked = 0;
                for (int i = 0; i < entryCount; ++i)
                    picked += bench::entries()[i].category == c && plan.choice(i).selected;
                if (item(bench::categories[c], c, bench::categories[c], picked, !searching && !selectedList && category == c)) {
                    benchmarkGroup_ = c;
                    benchmarkSelectedOnly_ = false;
                    benchmarkSearch_[0] = '\0';
                    benchmarkDropdown_.clear();
                }
            }
            menu.column = 0;
            columnsBottom = y - itemGap;
        }

        // ---- Column 2: the mechanics of one category, the picked ones, or flat search matches ----
        float y = columnsTop;
        const bool categoryOptions = !searching && !selectedList && (bench::hasBounces(category) || bench::hasBarrier(category));
        menu.column = 2;
        {
            const std::string title = searching ? "Results" : selectedList ? "Selected" : bench::categories[category];
            constexpr float headHeight = 34.f;
            headings.paint(dl, title, 24.f, {mechanicLeft, y + (headHeight - 24.f) * .5f - 1.f}, color(theme.text));
            if (categoryOptions) {
                if (gearButton("###category_settings", {mechanicLeft + mechanicWidth - headHeight, y}, headHeight))
                    benchmarkSettingsCategory_ = category;
                // What the gear holds, so a changed playlist-wide setting shows without opening it.
                std::string summary;
                if (bench::hasBarrier(category) && plan.barriers[category].on()) summary = std::string(plan.barriers[category].kind()) + " " + plan.barriers[category].label();
                if (bench::hasBounces(category) && !plan.bounces[category]) summary += (summary.empty() ? "" : ", ") + std::string("no bounces");
                if (!summary.empty() && extent(title, 24.f).x + extent(summary, fine).x + 70.f < mechanicWidth)
                    putRight(mechanicLeft + mechanicWidth - headHeight - 10.f, y + (headHeight - fine) * .5f, summary, quiet, fine);
            }
            y += headHeight + between;
        }

        // The list scrolls on its own under that title; the categories and the preview stay where they are.
        const float listBottom = origin.y + viewport - 2.f;
        ImGui::SetCursorScreenPos({mechanicLeft, y});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{});
        // Each list keeps its own place. The scrollbar sits in the gap before the preview.
        ImGui::BeginChild(("##benchmark_mechanics " + std::string(searching ? "Results" : selectedList ? "Selected"
                               : bench::categories[category])).c_str(),
                          {mechanicWidth + gap - 1.f, std::max(80.f, listBottom - y)}, false);
        ImGui::PopStyleColor();
        const float mechanicScroll = menu.scrollSide(2);
        y = ImGui::GetCursorScreenPos().y;
        auto& list = *ImGui::GetWindowDrawList();

        const auto drawMechanicRow = [&](int i, float rowX, float rowW, bool showOrigin) {
            const auto& entry = bench::entries()[i];
            auto& choice = plan.choice(i);
            const bool on = choice.selected;
            const bool canDelete = entry.custom && !progress.benchmarkRunning;
            const bool hasOptions = bench::hasBounces(entry.category) || bench::hasBarrier(entry.category);
            const float delSize = canDelete ? 30.f : 0.f;
            const float delSpace = canDelete ? delSize + 6.f : 0.f;
            const bool custom = on && plan.customized(i);
            const float tagWidth = custom ? extent("Custom", fine).x + 14.f : 0.f;
            const float headH = showOrigin ? 52.f : 40.f;
            const float topH = on ? headH + 42.f : headH;
            const float tierH = (on && entry.tiers) ? 46.f : 0.f;
            const float cardH = topH + tierH;
            const ImVec2 min{rowX, y}, max{rowX + rowW, y + cardH};
            const float rounding = cornerRounding(theme, 8.f);
            ImGui::PushID(100 + i);
            list.AddRectFilled(min, max, color(on ? blend(theme.panel, theme.accent, .20f) : cardTint(theme, .16f)), rounding);
            if (on) edgeOutline(list, min, max, color(theme.accent), rounding);
            ImGui::SetCursorScreenPos(min);
            if (menu.invisible("###mechanic", {std::max(40.f, rowW - delSpace), headH}, true, false)) {
                choice.selected = !on;
                planChanged = true;
            }
            // Focus rings the whole card, not just the part that toggles it.
            const ImGuiID card = ImGui::GetID("###mechanic");
            menu.paintFocus(card, min, max, false, rounding);
            const bool over = ImGui::IsItemHovered() || (on && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max));
            if (menu.favoriteTarget("###mechanic", over)) benchmarkPreview_ = i;
            // An unpicked card has no stepper, so left and right move on from it again.
            if (!on && menu.focused("###mechanic")) menu.focusSlider(0);
            if (over && !menu.controller()) edgeOutline(list, min, max, color(theme.accent), rounding);

            const float nameRoom = std::max(40.f, rowW - 30.f - delSpace - (tagWidth ? tagWidth + 8.f : 0.f));
            const float fit = std::min(1.f, nameRoom / std::max(1.f, extent(entry.name, body).x));
            const float nameW = extent(entry.name, body).x * fit;
            float nameY;
            if (!showOrigin) {
                nameY = y + (headH - body * fit) * .5f - 1.f;
                put({rowX + 16.f, nameY}, entry.name, theme.text, body * fit);
            } else {
                const float blockH = body * fit + fine + 1.f;
                nameY = y + (headH - blockH) * .5f - 1.f;
                put({rowX + 16.f, nameY}, entry.name, theme.text, body * fit);
                std::string where = bench::categories[entry.category];
                if (!entry.group.empty()) where += " / " + entry.group;
                else if (entry.custom) where += " / Custom";
                const float subFit = std::min(1.f, nameRoom / std::max(1.f, extent(where, fine).x));
                put({rowX + 16.f, nameY + body * fit + 1.f}, where, quiet, fine * subFit);
            }
            if (custom) {
                const ImVec2 tag{rowX + 16.f + nameW + 8.f, nameY + (body * fit - fine) * .5f - 3.f};
                list.AddRect(tag, {tag.x + tagWidth, tag.y + fine + 6.f}, color(theme.accent), 3.f);
                put({tag.x + 7.f, tag.y + 3.f}, "Custom", theme.accent, fine);
            }

            if (on) {
                const float controlsY = std::ceil(y + headH);
                ImGui::SetCursorScreenPos({rowX + 12.f, controlsY});
                planChanged |= menu.durationControl("##attempts", choice.attempts, {stepper, 34.f}, i, benchmarkKeyboard_,
                                                    bench::fewestAttempts, bench::maximumAttempts, bench::stepAttempts, false, " attempts", true, card);
                if (menu.favoriteTarget("###mechanic", ImGui::IsItemHovered())) benchmarkPreview_ = i;
                if (hasOptions) {
                    if (gearButton("###mechanic_settings", {rowX + 12.f + stepper + 8.f, controlsY}, 34.f))
                        benchmarkSettingsEntry_ = i;
                    if (menu.favoriteTarget("###mechanic_settings", ImGui::IsItemHovered())) benchmarkPreview_ = i;
                }
            }
            if (canDelete) {
                ImGui::SetCursorScreenPos({max.x - delSize - 8.f, std::floor(y + (headH - delSize) * .5f)});
                if (menu.button("###delete_custom", {delSize, delSize}, training::MenuSound::back)) deleteEntry = i;
                const auto bMin = ImGui::GetItemRectMin();
                drawTrash(bMin, color(ImGui::IsItemHovered() ? heatmapInk(theme, false) : theme.secondary));
            }
            if (on && entry.tiers) {
                // One segmented control: a dark track, with only the chosen level filled. Smaller type fits the column.
                const float pageScale = ImGui::GetCurrentWindow()->FontWindowScale;
                ImGui::SetWindowFontScale(pageScale * .88f);
                const float segment = ImGui::GetFontSize() + 8.f + 3.f; // choiceButtons' height at this padding.
                list.AddRectFilled({rowX + 12.f, y + topH}, {max.x - 10.f, y + topH + segment + 6.f},
                                 color(blend(theme.background, {0.f, 0.f, 0.f, 1.f}, .25f)), rounding);
                ImGui::SetCursorScreenPos({rowX + 15.f, y + topH + 3.f});
                ImGui::PushStyleColor(ImGuiCol_Button, {0.f, 0.f, 0.f, 0.f});
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5.f, 4.f});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {3.f, 4.f});
                ImGui::PushID("tier");
                if (choiceButtons(menu, training::tierNames.data(), static_cast<int>(training::tierNames.size()),
                                  choice.tier, theme, rowW - 28.f)) {
                    planChanged = true;
                }
                if (ImGui::IsItemHovered()) benchmarkPreview_ = i;
                ImGui::PopID();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor();
                ImGui::SetWindowFontScale(pageScale);
            }
            ImGui::PopID();
            y += cardH + between;
        };

        if (searching || selectedList) {
            int matches = 0;
            for (int i = 0; i < entryCount; ++i) {
                if (searching ? lower(bench::entries()[i].name).find(query) == std::string::npos : !plan.choice(i).selected) continue;
                if (bench::entries()[i].hidden && !plan.choice(i).selected) continue;
                drawMechanicRow(i, mechanicLeft, mechanicWidth, true);
                ++matches;
            }
            if (!matches) {
                ImGui::SetCursorScreenPos({mechanicLeft, y});
                if (searching) ImGui::TextDisabled("No mechanics match \"%s\".", benchmarkSearch_);
                else ImGui::TextDisabled("Nothing picked yet.");
                y += body + 12.f;
            }
        } else {
            const float catX = mechanicLeft, catW = mechanicWidth;
            std::vector<std::string_view> seenGroups;
            for (int i = 0; i < entryCount; ++i) {
                const auto& entry = bench::entries()[i];
                if (entry.category != category || (entry.hidden && !plan.choice(i).selected)) continue;
                if (entry.group.empty()) {
                    drawMechanicRow(i, catX, catW, false);
                    continue;
                }
                if (std::ranges::find(seenGroups, std::string_view(entry.group)) != seenGroups.end()) continue;
                seenGroups.push_back(entry.group);
                const std::string groupName = entry.group;
                int groupPicked = 0;
                for (int j = i; j < entryCount; ++j)
                    groupPicked += bench::entries()[j].category == category && bench::entries()[j].group == groupName && plan.choice(j).selected;
                const bool dropOpen = benchmarkDropdown_ == groupName;
                constexpr float dropH = 42.f;
                ImGui::PushID(groupName.c_str());
                ImGui::SetCursorScreenPos({catX, y});
                if (menu.button("###dropdown", {catW, dropH}))
                    benchmarkDropdown_ = dropOpen ? std::string{} : groupName;
                ImGui::PopID();
                put({catX + 14.f, y + (dropH - body) * .5f - 1.f}, groupName, theme.text, body);
                const ImVec2 dArrow{catX + catW - 18.f, y + dropH * .5f};
                if (dropOpen) list.AddTriangleFilled({dArrow.x - 5.f, dArrow.y - 3.f}, {dArrow.x + 5.f, dArrow.y - 3.f}, {dArrow.x, dArrow.y + 4.f}, color(theme.accent));
                else list.AddTriangleFilled({dArrow.x - 3.f, dArrow.y - 5.f}, {dArrow.x - 3.f, dArrow.y + 5.f}, {dArrow.x + 4.f, dArrow.y}, color(quiet));
                if (groupPicked) putRight(dArrow.x - 14.f, y + (dropH - body) * .5f - 1.f, std::to_string(groupPicked) + " picked", theme.accent, body);
                y += dropH + between;
                if (dropOpen) {
                    const float subX = catX + 16.f, subW = catW - 16.f;
                    const float subStart = y - between * .5f;
                    for (int j = i; j < entryCount; ++j) {
                        if (bench::entries()[j].category == category && bench::entries()[j].group == groupName)
                            drawMechanicRow(j, subX, subW, false);
                    }
                    list.AddLine({catX + 6.f, subStart}, {catX + 6.f, y - between}, divider, 2.f);
                }
            }
            // The player's own mechanics are added from the foot of the list they belong in.
            {
                constexpr float addHeight = 38.f;
                const bool canAdd = !progress.benchmarkRunning && history.custom.size() < 64;
                if (!canAdd) {
                    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .45f);
                    ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
                }
                ImGui::PushID(category);
                ImGui::SetCursorScreenPos({catX, y});
                if (menu.button("###add_own", {catW, addHeight}) && canAdd) {
                    benchmarkDraft_ = {};
                    benchmarkDraft_.category = category;
                    benchmarkAddOpen_ = true;
                }
                ImGui::PopID();
                constexpr std::string_view words = "Add Your Own";
                const float wordsWidth = extent(words, body).x;
                const float start = catX + std::floor((catW - wordsWidth - 22.f) * .5f);
                put({start, y + (addHeight - body) * .5f - 1.f}, words, theme.text, body);
                const ImVec2 plus{start + wordsWidth + 16.f, y + addHeight * .5f};
                list.AddLine({plus.x - 6.f, plus.y}, {plus.x + 6.f, plus.y}, color(theme.accent), 2.f);
                list.AddLine({plus.x, plus.y - 6.f}, {plus.x, plus.y + 6.f}, color(theme.accent), 2.f);
                if (!canAdd) {
                    ImGui::PopItemFlag();
                    ImGui::PopStyleVar();
                }
                y += addHeight + between;
            }
        }
        ImGui::Dummy({0.f, 0.f});
        menu.anchorScrolledFocus(mechanicScroll);
        ImGui::EndChild();
        menu.column = 0;

        if (deleteEntry >= static_cast<int>(bench::builtinCount) && !progress.benchmarkRunning) {
            const std::size_t customIdx = static_cast<std::size_t>(deleteEntry) - bench::builtinCount;
            if (customIdx < history.custom.size()) {
                history.custom.erase(history.custom.begin() + static_cast<std::ptrdiff_t>(customIdx));
                // Saved benchmarks index the same catalog. One left with nothing to play goes too.
                const auto drop = [&](bench::Plan& from) {
                    if (static_cast<std::size_t>(deleteEntry) < from.choices.size())
                        from.choices.erase(from.choices.begin() + deleteEntry);
                };
                drop(plan);
                for (int n = static_cast<int>(history.saved.size()); n-- > 0;) {
                    drop(history.saved[n].plan);
                    if (!history.saved[n].plan.picked().empty()) continue;
                    bench::eraseSaved(history, n);
                    if (benchmarkEditing_ == n) benchmarkEditing_ = -1;
                    else if (benchmarkEditing_ > n) --benchmarkEditing_;
                }
                bench::setCustomEntries(history.custom);
                plan.choices.resize(bench::entries().size());
                if (benchmarkPreview_ == deleteEntry) benchmarkPreview_ = -1;
                else if (benchmarkPreview_ > deleteEntry) --benchmarkPreview_;
                planChanged = true;
            }
        }

        // ---- Column 3: the mechanic last pointed at: recording, last result, how to do it, what counts ----
        // In a window of its own, so a long description never moves the other columns.
        const float previewHeight = origin.y + viewport - bodyTop - 2.f;
        ImGui::SetCursorScreenPos({previewLeft, bodyTop});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{});
        ImGui::BeginChild("##benchmark_preview", {previewWidth + ImGui::GetStyle().ScrollbarSize, previewHeight}, false);
        ImGui::PopStyleColor();
        auto& card = *ImGui::GetWindowDrawList();
        float ty = bodyTop - ImGui::GetScrollY();
        if (benchmarkPreview_ >= 0 && benchmarkPreview_ < static_cast<int>(bench::entries().size())) {
            const int previewIdx = benchmarkPreview_;
            const auto& shown = bench::entries()[previewIdx];
            const float tx = previewLeft, room = previewWidth;
            std::string lastText;
            for (auto run = history.runs.rbegin(); run != history.runs.rend(); ++run) {
                const auto last = std::ranges::find(run->mechanics, std::string_view(shown.id), &bench::MechanicResult::id);
                if (last == run->mechanics.end() || !last->attempts) continue;
                lastText = "Last time: " + made(last->goals, last->attempts);
                break;
            }
            std::string criteria = shown.counts;
            if (bench::hasBounces(shown.category) && !plan.bouncesFor(previewIdx)
                    && shown.need.special != bench::Special::pogoFloor && shown.need.special != bench::Special::pogoCeiling)
                criteria += shown.category == bench::aerialShots ? " A floor bounce after the ball is up fails it."
                                                                 : " A floor bounce after your touch fails it.";
            const std::string options = plan.choice(previewIdx).selected ? bench::optionsText(plan, previewIdx) : std::string{};
            const float labelHeight = 22.f, blockGap = 8.f;
            const float titleSize = 24.f * std::min(1.f, room / std::max(1.f, headings.width(shown.name, 24.f)));
            const float setupHeight = extent(shown.setup, body, room).y, countsHeight = extent(criteria, body, room).y;
            const float textBlock = 30.f + (lastText.empty() ? 0.f : body + 8.f) + labelHeight + setupHeight + blockGap
                + labelHeight + countsHeight + (options.empty() ? 0.f : 10.f + extent(options, fine, room).y);
            // Only a real recording is shown. A mechanic without one has no picture at all.
            const bool recorded = !shown.clip.empty();
            const float picture = recorded
                ? std::min(std::floor(room * 9.f / 16.f), std::max(110.f, previewHeight - textBlock - 16.f)) : 0.f;
            const float previewTop = ty;
            if (recorded) {
                const ImVec2 min{tx, previewTop}, max{tx + room, previewTop + picture};
                card.AddRectFilled(min, max, color(blend(theme.background, {0.f, 0.f, 0.f, 1.f}, .45f)), cornerRounding(theme, 8.f));
                if (void* frame = labClipTexture(menuFontDir_ / shown.clip)) {
                    const float share = std::min(1.f, picture / (room * 9.f / 16.f)), cut = (1.f - share) * .5f;
                    card.AddImageRounded(frame, min, max, {0.f, cut}, {1.f, 1.f - cut}, IM_COL32_WHITE, cornerRounding(theme, 8.f));
                }
                card.AddRect(min, max, divider, cornerRounding(theme, 8.f));
                ty = max.y + 14.f;
            } else if (!labClip_.file().empty()) {
                labClip_.close();
            }
            headings.paint(card, shown.name, titleSize, {tx, ty}, color(theme.text));
            ty += 30.f;
            if (!lastText.empty()) {
                put({tx, ty - 2.f}, lastText, quiet, body);
                ty += body + 8.f;
            }
            const auto block = [&](const char* label, const std::string& words, float height) {
                headings.paint(card, label, 17.f, {tx, ty}, color(theme.accent));
                ty += labelHeight;
                put({tx, ty}, words, theme.text, body, room);
                ty += height;
            };
            block("How to do it", shown.setup, setupHeight);
            ty += blockGap;
            block("Counts when", criteria, countsHeight);
            if (!options.empty()) {
                ty += 10.f;
                put({tx, ty}, options, quiet, fine, room);
                ty += extent(options, fine, room).y;
            }
        } else {
            if (!labClip_.file().empty()) labClip_.close();
            put({previewLeft, ty + 4.f}, "Point at a mechanic to preview it.", quiet, body, previewWidth);
            ty += 4.f + extent("Point at a mechanic to preview it.", body, previewWidth).y;
        }
        ImGui::SetCursorScreenPos({previewLeft, ty});
        ImGui::Dummy({previewWidth, 0.f}); // What was drawn, for the column to scroll to.
        ImGui::EndChild();

        // ---- Dialogs 1 and 2: settings for a whole category, or for one mechanic that differs from it ----
        const auto settingsDialog = [&](const char* name, int& which, bool single) {
            if (which < 0) return;
            if (which >= (single ? entryCount : bench::categoryCount)) {
                which = -1;
                return;
            }
            const int dialogCategory = single ? bench::entries()[which].category : which;
            if (!ImGui::IsPopupOpen(name)) ImGui::OpenPopup(name);
            ImGui::SetNextWindowSize({std::min(500.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
            if (!ImGui::BeginPopupModal(name, nullptr,
                                        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize))
                return;
            const ImGuiID owner = static_cast<ImGuiID>(ImGui::GetStateStorage()->GetInt(settingsOwnerKey, 0));
            menu.openPopup(owner, 0);
            menu.popupControls = true;
            const std::string title = single ? bench::entries()[which].name : std::string(bench::categories[dialogCategory]) + " Settings";
            menuHeading(title.c_str(), 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            const float available = ImGui::GetContentRegionAvail().x;
            ImGui::PushID(dialogCategory);
            if (bench::hasBounces(dialogCategory)) {
                bool bounces = single ? plan.bouncesFor(which) : plan.bounces[dialogCategory];
                if (settingSwitch(menu, "Allow Bounces", bounces, theme, available)) {
                    if (single) plan.setBounces(which, bounces);
                    else plan.bounces[dialogCategory] = bounces;
                    planChanged = true;
                }
            }
            if (bench::hasBounces(dialogCategory) && bench::hasBarrier(dialogCategory)) menuRowDivider(theme, available);
            if (bench::hasBarrier(dialogCategory)) {
                bench::Barrier barrier = single ? plan.barrierFor(which) : plan.barriers[dialogCategory];
                auto lastDifficulty = training::Difficulty::medium;
                auto lastMovement = training::MovingBarrierMode::movingOpening;
                if (barrierOptions(menu, theme, headings, barrier.difficulty, barrier.movement, lastDifficulty, lastMovement, available)) {
                    if (single) plan.setBarrier(which, barrier);
                    else plan.barriers[dialogCategory] = barrier;
                    planChanged = true;
                }
                barrierPreview(theme, barrier.difficulty, barrier.movement, settings.blockerColor, available, 130.f,
                               {}, {}, false, 220.f, settings.customBlockerColor);
            }
            ImGui::PopID();
            ImGui::Dummy({0.f, 2.f});
            if (single && plan.customized(which)) {
                const std::string reset = std::string("Use ") + bench::categories[dialogCategory] + " settings###use_category_settings";
                if (menu.button(reset.c_str(), {0.f, 36.f})) {
                    plan.clearOverrides(which);
                    planChanged = true;
                }
                ImGui::SameLine();
            }
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
            const bool done = menu.actionButton("Done", "##benchmark_settings_done", {118.f, 36.f}, 14,
                                                training::MenuSound::accept, true, 0.f, training::menuPlay);
            if (done || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog()) {
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
                which = -1;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        };
        settingsDialog("Category Settings", benchmarkSettingsCategory_, false);
        settingsDialog("Mechanic Settings", benchmarkSettingsEntry_, true);

        // ---- Dialog 2: Gear (Count It / Don't Count bindings) ----
        const auto popupOwner = ImGui::GetID("###benchmark_options");
        if (std::exchange(benchmarkOptionsOpen_, false)) ImGui::OpenPopup("Benchmark Options");
        if (ImGui::IsPopupOpen("Benchmark Options")) {
            ImGui::SetNextWindowSize({std::min(500.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        }
        if (ImGui::BeginPopupModal("Benchmark Options", nullptr,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
            menu.openPopup(popupOwner, ImGui::GetID("##benchmark_options_done"));
            menu.popupControls = true;
            menuHeading("Benchmark options", 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            const float available = ImGui::GetContentRegionAvail().x;
            menuHeading("Attempt Overrides", 20.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            const auto target = bindingCapture_.load();
            const auto rows = benchmarkBindingRows(history.binds);
            drawBindingRows(rows, available, 4.f);
            if (capturesKeyboard(target)) {
                ImGui::TextDisabled("Esc or [B] to cancel");
            } else if (target != BindingCapture::none) {
                if (menu.actionButton("Cancel", "##bench_capture_cancel", {106.f, 32.f}, 12,
                                      training::MenuSound::back, false, captureCancelProgress_))
                    bindingCapture_ = BindingCapture::none;
                ImGui::SameLine();
                ImGui::TextDisabled("Esc to cancel  |  Backspace to clear");
            }
            ImGui::Dummy({0.f, 4.f});
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
            const bool done = menu.actionButton("Done", "##benchmark_options_done", {118.f, 36.f}, 14,
                                                training::MenuSound::accept, true, 0.f, training::menuPlay);
            if (done || (target == BindingCapture::none && (menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog()))) {
                bindingCapture_ = BindingCapture::none;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }

        // ---- Dialog: name and keep this benchmark ----
        const auto nameOwner = ImGui::GetID("###benchmark_name_popup");
        if (std::exchange(benchmarkNameOpen_, false)) ImGui::OpenPopup("Name Benchmark");
        if (ImGui::IsPopupOpen("Name Benchmark")) {
            ImGui::SetNextWindowSize({std::min(460.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        }
        if (ImGui::BeginPopupModal("Name Benchmark", nullptr,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
            menu.openPopup(nameOwner, ImGui::GetID("##benchmark_name"));
            menu.popupControls = true;
            menuHeading("Save Benchmark", 25.f / ImGui::GetFontSize(), theme.text, 32.f, headings);
            if (ImGui::IsWindowAppearing() && !menu.controller()) ImGui::SetKeyboardFocusHere();
            char nameBuffer[64]{};
            std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", benchmarkName_.c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::InputTextWithHint("##benchmark_name", "Benchmark name", nameBuffer, sizeof(nameBuffer)))
                benchmarkName_ = nameBuffer;
            menu.lastItem(ImGui::GetID("##benchmark_name"), false, true, training::MenuSound::accept, false);
            menu.paintFocus("##benchmark_name", true);
            const bool cancel = menu.actionButton("Cancel", "##benchmark_name_cancel", {112.f, 36.f}, 12,
                                                   training::MenuSound::back, false)
                || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog();
            ImGui::SameLine();
            const bool confirm = menu.actionButton("Save", "##benchmark_name_confirm", {112.f, 36.f}, 14,
                                                    training::MenuSound::accept, true, 0.f, training::menuPlay)
                || (events & training::menuEnter);
            if (cancel) {
                menu.sound = training::MenuSound::back;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            } else if (confirm) {
                const auto first = benchmarkName_.find_first_not_of(" \t\r\n");
                const auto last = benchmarkName_.find_last_not_of(" \t\r\n");
                const bool editing = benchmarkEditing_ >= 0
                    && benchmarkEditing_ < static_cast<int>(history.saved.size());
                const std::string name = first != std::string::npos ? benchmarkName_.substr(first, last - first + 1)
                    : editing ? history.saved[benchmarkEditing_].name : bench::defaultName(history);
                if (editing) history.saved[benchmarkEditing_] = {name, plan, history.saved[benchmarkEditing_].favorite};
                else benchmarkEditing_ = bench::addSaved(history, {name, plan});
                history.last = benchmarkSelected_ = benchmarkEditing_;
                benchmarkName_.clear();
                SaveBenchmarks();
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }

        // ---- Dialog 3: Add Mechanic ----
        if (progress.benchmarkRunning) benchmarkAddOpen_ = false;
        const auto addPopupOwner = ImGui::GetID("###benchmark_add");
        if (benchmarkAddOpen_ && !ImGui::IsPopupOpen("Add Mechanic")) ImGui::OpenPopup("Add Mechanic");
        if (benchmarkAddOpen_) {
            ImGui::SetNextWindowSize({std::min(580.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        }
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.f, 7.f});
        if (ImGui::BeginPopupModal("Add Mechanic", &benchmarkAddOpen_,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
            if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
            auto& modalDl = *ImGui::GetWindowDrawList();
            const float available = ImGui::GetContentRegionAvail().x;
            benchmarkDraft_.category = std::clamp(benchmarkDraft_.category, 0, bench::categoryCount - 1);
            menu.openPopup(addPopupOwner, ImGui::GetID(bench::categories[benchmarkDraft_.category]));
            menu.popupControls = true;
            menuHeading("Add Your Own", 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);

            const float labelW = 164.f, fieldW = std::max(140.f, available - labelW);
            const float fieldX = ImGui::GetCursorPosX() + labelW;
            const auto rowLabel = [&](const char* text) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(text);
                ImGui::SameLine(fieldX);
            };

            rowLabel("Name");
            if (ImGui::IsWindowAppearing() && !menu.controller()) ImGui::SetKeyboardFocusHere();
            char nameBuf[65]{};
            std::snprintf(nameBuf, sizeof(nameBuf), "%s", benchmarkDraft_.name.c_str());
            ImGui::SetNextItemWidth(fieldW);
            if (ImGui::InputTextWithHint("##add_name", "Required (max 64 chars)", nameBuf, sizeof(nameBuf)))
                benchmarkDraft_.name = nameBuf;

            rowLabel("Description");
            char descBuf[257]{};
            std::snprintf(descBuf, sizeof(descBuf), "%s", benchmarkDraft_.description.c_str());
            ImGui::SetNextItemWidth(fieldW);
            if (ImGui::InputTextWithHint("##add_desc", "Description (optional)", descBuf, sizeof(descBuf)))
                benchmarkDraft_.description = descBuf;

            ImGui::TextUnformatted("Category");
            ImGui::PushID("add_category");
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {7.f, 5.f});
            choiceButtons(menu, bench::categories.data(), bench::categoryCount, benchmarkDraft_.category, theme, available);
            ImGui::PopStyleVar();
            ImGui::PopID();

            rowLabel("Setup type");
            const auto* setup = &bench::setupType(benchmarkDraft_.setup);
            benchmarkDraft_.setup = setup->id;
            {
                const auto pos = ImGui::GetCursorScreenPos();
                const ImVec2 end{pos.x + fieldW, pos.y + ImGui::GetFrameHeight()};
                const auto comboId = ImGui::GetID("##add_setup_type");
                const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, end);
                if (!menu.previousPopup && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) && ImGui::IsMouseHoveringRect(pos, end))
                    menu.sound = training::MenuSound::accept;
                if (menu.track(comboId, pos, end, false, true)) ImGui::OpenPopup("##add_setup_type");
                ImGui::SetNextItemWidth(fieldW);
                const auto& style = ImGui::GetStyle();
                controlFrame(modalDl, pos, end, style.Colors[hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg], theme, style.FrameRounding);
                const float arrowX = end.x - ImGui::GetFrameHeight();
                modalDl.AddLine({arrowX, pos.y + 7.f}, {arrowX, end.y - 7.f}, color(tinted(theme, .30f)));
                const ImVec4 transparent{0, 0, 0, 0};
                ImGui::PushStyleColor(ImGuiCol_FrameBg, transparent);
                ImGui::PushStyleColor(ImGuiCol_Button, transparent);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, transparent);
                const bool opened = ImGui::BeginCombo("##add_setup_type", setup->name, ImGuiComboFlags_HeightLarge);
                ImGui::PopStyleColor(3);
                if (!opened) {
                    menu.paintFocus(comboId, pos, end, true);
                } else {
                    menu.openPopup(comboId, ImGui::GetID(setup->name));
                    const float listScroll = menu.scroll(true);
                    if (menu.input(training::menuBack)) {
                        ImGui::CloseCurrentPopup();
                        menu.dismissPopup = true;
                        menu.sound = training::MenuSound::back;
                    }
                    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0.f, .5f});
                    ImGui::PushStyleColor(ImGuiCol_Header, transparent);
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, transparent);
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, transparent);
                    for (const auto& type : bench::setupTypes) {
                        const auto row = ImGui::GetCursorScreenPos();
                        const ImVec2 size{ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() + 10.f};
                        const ImVec2 rowEnd{row.x + size.x, row.y + size.y};
                        auto& popupDraw = *ImGui::GetWindowDrawList();
                        const bool selected = setup == &type;
                        const bool rowHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row, rowEnd);
                        if (selected || rowHovered)
                            controlFrame(popupDraw, {row.x - 4.f, row.y}, rowEnd,
                                         tinted(theme, theme.board && selected ? 1.f : selected ? .24f : .13f), theme, 6.f);
                        const bool onFill = theme.board && selected;
                        if (onFill) ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
                        const bool clicked = ImGui::Selectable(type.name, selected, 0, size);
                        const ImGuiID itemId = ImGui::GetID(type.name);
                        if (onFill) ImGui::PopStyleColor();
                        if (selected)
                            ImGui::RenderCheckMark({rowEnd.x - 15.f, row.y + (size.y - 9.f) * .5f},
                                                   color(onFill ? selectedInk(theme) : theme.accent), 9.f);
                        if (menu.lastItem(itemId, clicked, true)) {
                            benchmarkDraft_.setup = type.id;
                            if (type.feed == bench::Feed::halfFlip) { // Nothing to hit, so nothing to score.
                                benchmarkDraft_.goal = benchmarkDraft_.backboard = false;
                                benchmarkDraft_.resets = benchmarkDraft_.airTouches = 0;
                            }
                            ImGui::CloseCurrentPopup();
                            menu.dismissPopup = true;
                        }
                        menu.paintFocus(itemId, {row.x - 4.f, row.y}, rowEnd, true, cornerRounding(theme, 6.f));
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::PopStyleVar();
                    menu.anchorScrolledFocus(listScroll, true);
                    ImGui::EndCombo();
                }
            }

            menuRowDivider(theme, available);
            menuHeading("Requirements", 20.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
            const float halfW = std::floor((available - 20.f) * .5f);
            const float rowStart = ImGui::GetCursorPosX();
            settingSwitch(menu, "Scores a goal", benchmarkDraft_.goal, theme, halfW);
            ImGui::SameLine(rowStart + halfW + 20.f);
            settingSwitch(menu, "Backboard touch", benchmarkDraft_.backboard, theme, halfW);

            const float stepperW = std::min(138.f, halfW - 102.f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Flip resets");
            ImGui::SameLine(rowStart + halfW - stepperW);
            benchmarkDraft_.resets = std::clamp(benchmarkDraft_.resets, 0, 9);
            menu.durationControl("##add_resets", benchmarkDraft_.resets, {stepperW, ImGui::GetFrameHeight()},
                                 200, benchmarkKeyboard_, 0, 9, nullptr, true, "");
            ImGui::SameLine(rowStart + halfW + 20.f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Air touches");
            ImGui::SameLine(rowStart + available - stepperW);
            benchmarkDraft_.airTouches = std::clamp(benchmarkDraft_.airTouches, 0, 20);
            menu.durationControl("##add_air_touches", benchmarkDraft_.airTouches, {stepperW, ImGui::GetFrameHeight()},
                                 201, benchmarkKeyboard_, 0, 20, nullptr, true, "");

            rowLabel("Flip direction");
            int flipChoice = benchmarkDraft_.flipRequired ? static_cast<int>(benchmarkDraft_.flip) + 1 : 0;
            constexpr std::array flipOptions{"None", "Any", "Front flip", "Backflip", "Side flip", "Diagonal flip"};
            static_assert(flipOptions.size() == bench::flipNames.size() + 1);
            {
                const auto pos = ImGui::GetCursorScreenPos();
                const ImVec2 end{pos.x + fieldW, pos.y + ImGui::GetFrameHeight()};
                const auto comboId = ImGui::GetID("##add_flip_dir");
                const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, end);
                if (!menu.previousPopup && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) && ImGui::IsMouseHoveringRect(pos, end))
                    menu.sound = training::MenuSound::accept;
                if (menu.track(comboId, pos, end, false, true)) ImGui::OpenPopup("##add_flip_dir");
                ImGui::SetNextItemWidth(fieldW);
                const auto& style = ImGui::GetStyle();
                controlFrame(modalDl, pos, end, style.Colors[hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg], theme, style.FrameRounding);
                const float arrowX = end.x - ImGui::GetFrameHeight();
                modalDl.AddLine({arrowX, pos.y + 7.f}, {arrowX, end.y - 7.f}, color(tinted(theme, .30f)));
                const ImVec4 transparent{0, 0, 0, 0};
                ImGui::PushStyleColor(ImGuiCol_FrameBg, transparent);
                ImGui::PushStyleColor(ImGuiCol_Button, transparent);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, transparent);
                const bool opened = ImGui::BeginCombo("##add_flip_dir", flipOptions[std::clamp(flipChoice, 0, 5)], ImGuiComboFlags_HeightLarge);
                ImGui::PopStyleColor(3);
                if (!opened) {
                    menu.paintFocus(comboId, pos, end, true);
                } else {
                    menu.openPopup(comboId, ImGui::GetID(flipOptions[std::clamp(flipChoice, 0, 5)]));
                    const float listScroll = menu.scroll(true);
                    if (menu.input(training::menuBack)) {
                        ImGui::CloseCurrentPopup();
                        menu.dismissPopup = true;
                        menu.sound = training::MenuSound::back;
                    }
                    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0.f, .5f});
                    ImGui::PushStyleColor(ImGuiCol_Header, transparent);
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, transparent);
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, transparent);
                    for (int i = 0; i < static_cast<int>(flipOptions.size()); ++i) {
                        const auto row = ImGui::GetCursorScreenPos();
                        const ImVec2 size{ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() + 10.f};
                        const ImVec2 rowEnd{row.x + size.x, row.y + size.y};
                        auto& popupDraw = *ImGui::GetWindowDrawList();
                        const bool selected = flipChoice == i;
                        const bool rowHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row, rowEnd);
                        if (selected || rowHovered)
                            controlFrame(popupDraw, {row.x - 4.f, row.y}, rowEnd,
                                         tinted(theme, theme.board && selected ? 1.f : selected ? .24f : .13f), theme, 6.f);
                        const bool onFill = theme.board && selected;
                        if (onFill) ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
                        const bool clicked = ImGui::Selectable(flipOptions[i], selected, 0, size);
                        if (onFill) ImGui::PopStyleColor();
                        if (selected)
                            ImGui::RenderCheckMark({rowEnd.x - 15.f, row.y + (size.y - 9.f) * .5f},
                                                   color(onFill ? selectedInk(theme) : theme.accent), 9.f);
                        if (menu.lastItem(ImGui::GetID(flipOptions[i]), clicked, true)) {
                            benchmarkDraft_.flipRequired = i > 0;
                            benchmarkDraft_.flip = i > 0 ? static_cast<bench::Flip>(i - 1) : bench::Flip::any;
                            ImGui::CloseCurrentPopup();
                            menu.dismissPopup = true;
                        }
                        menu.paintFocus(ImGui::GetID(flipOptions[i]), {row.x - 4.f, row.y}, rowEnd, true, cornerRounding(theme, 6.f));
                    }
                    ImGui::PopStyleColor(3);
                    ImGui::PopStyleVar();
                    menu.anchorScrolledFocus(listScroll, true);
                    ImGui::EndCombo();
                }
            }

            const bool noRequirements = !benchmarkDraft_.goal && !benchmarkDraft_.backboard
                && !benchmarkDraft_.resets && !benchmarkDraft_.airTouches && !benchmarkDraft_.flipRequired;
            ImGui::PushStyleColor(ImGuiCol_Text, noRequirements ? theme.accent : theme.secondary);
            ImGui::TextWrapped("%s", noRequirements
                ? "No requirements set: you'll mark attempts yourself with Count It."
                : "With no requirements, the player marks attempts with Count It.");
            ImGui::PopStyleColor();

            const auto trim = [](std::string_view text) {
                const auto first = text.find_first_not_of(" \t\r\n");
                if (first == std::string_view::npos) return std::string{};
                const auto last = text.find_last_not_of(" \t\r\n");
                return std::string(text.substr(first, last - first + 1));
            };
            const std::string trimmedName = trim(benchmarkDraft_.name);
            const bool validName = !trimmedName.empty() && trimmedName.size() <= 64
                && benchmarkDraft_.description.size() <= 256
                && history.custom.size() < 64 && !progress.benchmarkRunning;

            const bool cancelAdd = menu.actionButton("Cancel", "##add_cancel", {112.f, 36.f}, 12,
                                                     training::MenuSound::back, false)
                || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog();
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
            if (!validName) {
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .45f);
                ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
            }
            pushPrimary(theme, theme.light ? .24f : .43f);
            const bool saveAdd = menu.actionButton("Save", "##add_save", {118.f, 36.f}, 14,
                                                   training::MenuSound::accept, validName, 0.f, training::menuPlay);
            ImGui::PopStyleColor(4);
            if (!validName) {
                ImGui::PopItemFlag();
                ImGui::PopStyleVar();
            }
            if (cancelAdd) {
                menu.sound = training::MenuSound::back;
                benchmarkAddOpen_ = false;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            } else if (saveAdd && validName) {
                bench::Custom saved = benchmarkDraft_;
                saved.name = trimmedName;
                saved.description = trim(saved.description);
                if (bench::setupType(saved.setup).feed == bench::Feed::halfFlip) {
                    saved.goal = saved.backboard = false;
                    saved.resets = saved.airTouches = 0;
                }
                int maxNumber = 0;
                for (const auto& existing : history.custom) maxNumber = std::max(maxNumber, existing.number);
                saved.number = maxNumber + 1;
                history.custom.push_back(std::move(saved));
                bench::setCustomEntries(history.custom);
                plan.choices.resize(bench::entries().size());
                benchmarkPreview_ = static_cast<int>(bench::entries().size()) - 1;
                benchmarkGroup_ = history.custom.back().category;
                benchmarkDropdown_.clear();
                SaveBenchmarks();
                benchmarkAddOpen_ = false;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();

        if (planChanged) SaveBenchmarks();
    }

    // Build My Weakness Benchmark: the lowest-scoring areas, as an ordinary saved benchmark that then stays as it is.
    if (std::exchange(weaknessOpen_, false)) ImGui::OpenPopup("Weakness Benchmark");
    if (ImGui::IsPopupOpen("Weakness Benchmark")) {
        ImGui::SetNextWindowSize({std::min(520.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    }
    if (ImGui::BeginPopupModal("Weakness Benchmark", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        menu.openPopup(ImGui::GetID("Weakness Benchmark Owner"), 0);
        menu.popupControls = true;
        if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
        auto& popup = *ImGui::GetWindowDrawList();
        const auto words = [&](ImVec2 at, std::string_view text, ImVec4 ink) {
            popup.AddText({std::round(at.x), std::round(at.y)}, color(ink), text.data(), text.data() + text.size());
        };
        menuHeading("Your Weakness Benchmark", 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
        const auto& scores = AreaScores();
        const auto ranked = bench::weakest(scores);
        const int ready = static_cast<int>(ranked.size());
        const bool full = history.saved.size() >= bench::maximumSaved, enough = ready >= bench::fewestWeaknesses;
        // One area to a line: its name, then a figure at the right edge.
        const auto areaLine = [&](const std::string& name, const std::string& figure, ImVec4 ink) {
            const auto at = ImGui::GetCursorScreenPos();
            const float across = ImGui::GetContentRegionAvail().x, tall = ImGui::GetFontSize() + 12.f;
            popup.AddLine({at.x, at.y + tall}, {at.x + across, at.y + tall}, color(blend(theme.background, theme.text, .14f)));
            const float wide = ImGui::CalcTextSize(figure.c_str()).x;
            const ImVec2 limit{at.x + across - wide - 14.f, at.y + tall};
            ImGui::PushStyleColor(ImGuiCol_Text, theme.text);
            ImGui::RenderTextEllipsis(&popup, {at.x, at.y + 6.f}, limit, limit.x, limit.x, name.c_str(), nullptr, nullptr);
            ImGui::PopStyleColor();
            words({at.x + across - wide, at.y + 6.f}, figure, ink);
            ImGui::Dummy({across, tall});
        };
        if (full) {
            ImGui::TextWrapped("You already have %d saved benchmarks. Delete one, then build this again.", static_cast<int>(bench::maximumSaved));
        } else if (!enough) {
            ImGui::TextWrapped("This needs %d kinds of shot with at least %d attempts each. You have %d so far.",
                               bench::fewestWeaknesses, bench::weaknessNeeds, ready);
            std::vector<bench::AreaScore> nearest = scores;
            std::erase_if(nearest, [](const auto& s) { return s.tried >= bench::weaknessNeeds; });
            std::ranges::stable_sort(nearest, std::greater{}, &bench::AreaScore::tried);
            if (nearest.size() > 4) nearest.resize(4);
            if (!nearest.empty()) {
                ImGui::TextDisabled("Closest to ready");
                for (const auto& s : nearest) areaLine(s.name(), std::to_string(bench::weaknessNeeds - s.tried) + " more to go", theme.secondary);
            } else {
                ImGui::TextDisabled("Play Striker, Double Taps, Aerial Shots or a benchmark.");
            }
        } else {
            const int most = std::min(ready, bench::mostWeaknesses);
            weaknessCount_ = std::clamp(weaknessCount_, bench::fewestWeaknesses, most);
            ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
            ImGui::TextWrapped("Your lowest-scoring shots. It won't change after you build it, so you can replay it and compare.");
            ImGui::PopStyleColor();
            const auto option = [&](const char* label, auto&& control) {
                const float left = ImGui::GetCursorPosX();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(label);
                ImGui::SameLine(left + 170.f);
                control();
            };
            if (most > bench::fewestWeaknesses)
                option("Shot types", [&] {
                    constexpr std::array<const char*, 3> counts{"3", "4", "5"};
                    int choice = weaknessCount_ - bench::fewestWeaknesses;
                    ImGui::PushID("weakness_count");
                    choiceButtons(menu, counts.data(), most - bench::fewestWeaknesses + 1, choice, theme, 240.f);
                    ImGui::PopID();
                    weaknessCount_ = choice + bench::fewestWeaknesses;
                });
            option("Attempts each", [&] {
                menu.durationControl("##weakness_attempts", weaknessAttempts_, {180.f, ImGui::GetFrameHeight()}, 0, weaknessKeyboard_,
                                     bench::fewestAttempts, bench::maximumAttempts, bench::stepAttempts, false, "", true);
            });
            ImGui::Dummy({0.f, 2.f});
            for (int i = 0; i < weaknessCount_; ++i)
                areaLine(ranked[i].name(), bench::rateText(ranked[i].percent()) + " of " + std::to_string(ranked[i].tried), theme.accent);
        }
        ImGui::Dummy({0.f, 4.f});
        const bool canBuild = enough && !full;
        const bool cancel = menu.actionButton(canBuild ? "Cancel" : "Close", "##weakness_cancel", {112.f, 36.f}, 12, training::MenuSound::back, false)
            || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog();
        bool buildIt = false;
        if (canBuild) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
            pushPrimary(theme, theme.light ? .24f : .43f);
            buildIt = menu.actionButton("Build", "##weakness_build", {118.f, 36.f}, 14, training::MenuSound::accept, true, 0.f, training::menuPlay);
            ImGui::PopStyleColor(4);
        }
        if (buildIt && bench::buildWeakness(history, ranked, weaknessCount_, weaknessAttempts_, std::time(nullptr)) >= 0) {
            SaveBenchmarks();
            benchmarkView_ = BenchmarkView::home; // Where it is waiting with Play, Edit and its stats.
            benchmarkTrail_.clear();
        }
        if (cancel || buildIt) {
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }

    // Save or Don't save. Either the player pressed Quit, or they left the run some other way and it is already over.
    if (!progress.benchmarkRunning) benchmarkQuitOpen_ = false;
    const bool over = benchmarkUnsaved_.has_value();
    const auto promptOwner = ImGui::GetID("Quit Benchmark");
    if ((over || benchmarkQuitOpen_) && !ImGui::IsPopupOpen("Save Benchmark")) ImGui::OpenPopup("Save Benchmark");
    if (over || benchmarkQuitOpen_) {
        ImGui::SetNextWindowSize({std::min(500.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    }
    if (ImGui::BeginPopupModal("Save Benchmark", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        menu.openPopup(promptOwner, 0);
        menu.popupControls = true;
        const auto& partial = over ? *benchmarkUnsaved_ : progress.benchmarkSoFar;
        menuHeading("Save this run?", 24.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
        ImGui::TextWrapped(over ? "You made %s before leaving." : "You've made %s so far.", made(partial.goals(), partial.attempts()).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
        ImGui::TextWrapped("A saved partial run stays in History. It never sets a record or counts in comparisons.");
        ImGui::PopStyleColor();
        ImGui::Dummy({0.f, 2.f});
        const bool save = menu.button("Save", {126.f, 38.f});
        ImGui::SameLine();
        const bool discard = menu.button("Don't Save", {126.f, 38.f}, training::MenuSound::back);
        bool keep = false;
        if (!over) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 144.f);
            keep = menu.button("Keep Playing", {144.f, 38.f}) || menu.input(training::menuBack)
                || (events & training::menuEscape) || clickedOutsideDialog();
        }
        if (save || discard) {
            if (!over) {
                // The game thread owns the running benchmark, so it ends the run and stores this answer.
                benchmarkQuit_ = save ? BenchmarkQuit::save : BenchmarkQuit::discard;
            } else {
                auto finished = std::move(*benchmarkUnsaved_);
                benchmarkUnsaved_.reset();
                if (save) KeepBenchmarkRun(std::move(finished));
                if (benchmarkNext_) { // Continue to the mode the player picked during the run.
                    request = std::exchange(benchmarkNext_, std::nullopt);
                    open = false;
                }
            }
        }
        if (save || discard || keep) {
            benchmarkQuitOpen_ = false;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }
}
