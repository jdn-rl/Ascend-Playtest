// The Benchmark's part of the menu footer: what is still missing on the left, the main action on the right.
{
    std::lock_guard benchmarkLock(benchmarkMutex_);
    const auto& history = benchmarkHistory_;
    const bool planning = benchmarkView_ == BenchmarkView::plan;
    const int chosen = static_cast<int>(history.plan.order().size());
    if (progress.benchmarkRunning) {
        if (training::developerFeaturesEnabled() && progress.canFlag) {
            ImGui::SetCursorScreenPos({footerLeft, footerY(36.f)});
            if (menu.button("Flag Shot", {112.f, 36.f})) {
                flagModalOpen_ = true;
                flagStandalone_ = false;
                flagTagState_.fill(false);
                flagNote_.text.clear();
            }
            if (std::chrono::steady_clock::now() < progress.flagNoticeUntil && !progress.flagNotice.empty()) {
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme.accent, "%s", progress.flagNotice.c_str());
            }
        }
        ImGui::SetCursorScreenPos({footerRight - 144.f, footerY(42.f)});
        primaryDrawn = true;
        if (playButton(menu, "Resume", theme)) open = false;
    } else if (benchmarkView_ == BenchmarkView::progress) {
        if (benchmarkStats_ >= 0 && benchmarkStats_ < static_cast<int>(history.saved.size())) {
            ImGui::SetCursorScreenPos({footerRight - 144.f, footerY(42.f)});
            primaryDrawn = true;
            if (playButton(menu, "Play", theme) && !benchmarkUnsaved_) {
                benchmarkHistory_.plan = history.saved[benchmarkStats_].plan;
                benchmarkHistory_.last = benchmarkStats_;
                practicePlan_.reset();
                SaveBenchmarks();
                request = Action::benchmark;
                open = false;
            }
        }
    } else if (planning || benchmarkView_ == BenchmarkView::summary) {
        const bool editing = benchmarkEditing_ >= 0 && benchmarkEditing_ < static_cast<int>(history.saved.size());
        if (planning && chosen && (editing || history.saved.size() < training::benchmark::maximumSaved)) {
            ImGui::SetCursorScreenPos({footerRight - 328.f, footerY(42.f)});
            if (menu.actionButton("Save Benchmark", "##benchmark_name_save", {172.f, 42.f}, 2,
                                  training::MenuSound::accept, false) || menu.input(training::menuStart)) {
                benchmarkName_ = editing ? history.saved[benchmarkEditing_].name : std::string{};
                benchmarkNameOpen_ = true;
                menu.sound = training::MenuSound::open;
            }
        }
        if (planning && !chosen) {
            ImGui::SetCursorScreenPos({footerLeft, footerY(ImGui::GetFontSize())});
            ImGui::TextDisabled("Open a category and click a mechanic to add it.");
        }
        // After a run, straight to the mode that trains its weakest mechanic, if one does.
        if (!planning && benchmarkShown_ < history.runs.size()) {
            const auto& run = history.runs[benchmarkShown_];
            const auto weakest = std::ranges::min_element(run.mechanics, {}, [](const auto& m) { return m.attempts ? m.percent() : 101.; });
            const int index = weakest == run.mechanics.end() || !weakest->attempts ? -1 : training::benchmark::findEntry(weakest->id);
            if (index >= 0) {
                const auto& entry = training::benchmark::entries()[index];
                const int mode = entry.feed == training::benchmark::Feed::powerShots ? 0 : entry.group == "Double Taps" ? 1
                    : entry.category == training::benchmark::aerialShots ? 2 : -1;
                if (mode >= 0) {
                    constexpr std::array modes{"Practice Striker", "Practice Double Taps", "Practice Aerial Shots"};
                    const float wide = ImGui::CalcTextSize(modes[mode]).x + 32.f;
                    ImGui::SetCursorScreenPos({footerRight - 156.f - wide, footerY(42.f)});
                    if (menu.button(modes[mode], {wide, 42.f})) {
                        settings.selectExercise(static_cast<training::Exercise>(mode));
                        settings.tier = entry.tiers ? weakest->tier : settings.tier;
                        changed = true;
                        navigate(MenuPage::shooting);
                    }
                }
            }
        }
        const bool practiced = !planning && benchmarkShown_ < history.runs.size() && history.runs[benchmarkShown_].time == practiceRunTime_;
        if (chosen || (practiced && !training::benchmark::planOf(history.runs[benchmarkShown_], {}).order().empty())) {
            ImGui::SetCursorScreenPos({footerRight - 144.f, footerY(42.f)});
            primaryDrawn = true;
            if (playButton(menu, planning ? "Play" : "Play Again", theme) && !benchmarkUnsaved_) {
                if (const auto& runs = history.runs; !planning && benchmarkShown_ < runs.size())
                    (practiced ? practicePlan_.emplace() : benchmarkHistory_.plan)
                        = training::benchmark::planOf(runs[benchmarkShown_], benchmarkHistory_.plan);
                if (!practiced) {
                    practicePlan_.reset();
                    training::benchmark::remember(benchmarkHistory_, benchmarkHistory_.plan);
                    SaveBenchmarks();
                }
                benchmarkView_ = BenchmarkView::home;
                benchmarkTrail_.clear();
                request = Action::benchmark;
                open = false;
            }
        }
    }
}
