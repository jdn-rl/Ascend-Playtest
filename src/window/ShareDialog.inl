// Render: importing a warmup or Benchmark from a share code. Included by TrainingWindow.cpp.
// A code is only previewed here. Nothing changes until Import, and that adds a copy.

        if (std::exchange(shareOpen_, false)) ImGui::OpenPopup("Import Code");
        if (ImGui::IsPopupOpen("Import Code")) {
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(520.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
        }
        if (ImGui::BeginPopupModal("Import Code", nullptr,
                                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
            namespace share = training::share;
            namespace bench = training::benchmark;
            std::lock_guard benchmarkLock(benchmarkMutex_);
            const bool warmup = shareKind_ == share::Kind::warmup;
            if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
            menu.openPopup(ImGui::GetID("Import Code Owner"), 0);
            menu.popupControls = true;
            menuHeading(warmup ? "Import a Warmup" : "Import a Benchmark", 25.f / ImGui::GetFontSize(), theme.text, 32.f, headings);
            constexpr float pasteWidth = 86.f;
            if (ImGui::IsWindowAppearing() && !menu.controller() && shareText_.empty()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - pasteWidth - ImGui::GetStyle().ItemSpacing.x);
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
            ImGui::InputTextWithHint("##share_code_box", "Paste a code here", shareText_.data(), shareText_.capacity() + 1,
                ImGuiInputTextFlags_CallbackResize, [](ImGuiInputTextCallbackData* data) {
                    auto& text = *static_cast<std::string*>(data->UserData);
                    text.resize(data->BufTextLen);
                    data->Buf = text.data();
                    return 0;
                }, &shareText_);
            ImGui::PopItemFlag();
            ImGui::SameLine();
            if (menu.button("Paste", {pasteWidth, ImGui::GetFrameHeight()}))
                if (const char* held = ImGui::GetClipboardText(); held && std::string_view(held).size() < share::longestCode) shareText_ = held;
            if (shareText_ != shareRead_) {
                shareRead_ = shareText_;
                shareWarmup_.reset();
                shareBenchmark_.reset();
                shareProblem_ = share::Problem::none;
                if (training::WarmupRoutine routine; !shareText_.empty() && warmup) {
                    shareProblem_ = share::readWarmup(shareText_, routine);
                    for (auto& block : routine.blocks) training::keepGoalSetting(block.barrier, block.movingBarrier);
                    if (shareProblem_ == share::Problem::none) shareWarmup_ = std::move(routine);
                } else if (share::Benchmark shared; !shareText_.empty()) {
                    shareProblem_ = share::readBenchmark(shareText_, shared);
                    if (shareProblem_ == share::Problem::none) shareBenchmark_ = std::move(shared);
                }
            } else if (shareText_.empty()) {
                shareWarmup_.reset();
                shareBenchmark_.reset();
                shareProblem_ = share::Problem::none;
            }

            auto& popup = *ImGui::GetWindowDrawList();
            // One thing the code holds: its name, then its length at the right edge.
            const auto line = [&](const std::string& name, const std::string& figure) {
                const auto at = ImGui::GetCursorScreenPos();
                const float across = ImGui::GetContentRegionAvail().x, tall = ImGui::GetFontSize() + 12.f;
                const float wide = ImGui::CalcTextSize(figure.c_str()).x;
                popup.AddLine({at.x, at.y + tall}, {at.x + across, at.y + tall}, color(blend(theme.background, theme.text, .14f)));
                const ImVec2 limit{at.x + across - wide - 14.f, at.y + tall};
                ImGui::RenderTextEllipsis(&popup, {at.x, at.y + 6.f}, limit, limit.x, limit.x, name.c_str(), nullptr, nullptr);
                popup.AddText({at.x + across - wide, at.y + 6.f}, color(theme.secondary), figure.c_str());
                ImGui::Dummy({across, tall});
            };
            std::string refused;
            if (shareWarmup_) {
                constexpr std::array modes{"Striker", "Double Taps", "Aerial Shots", "Defense", "Ground Game", "Offense", "Freeplay"};
                menuHeading(shareWarmup_->name.c_str(), 21.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
                bool any = false;
                for (const auto& block : shareWarmup_->blocks) {
                    if (!block.enabled || !training::modeOffered(block.target)) continue;
                    any = true;
                    const int tier = std::clamp(block.tier, 0, 2);
                    std::string name = modes[block.target];
                    if (block.target == 0) name += std::string(" (") + training::tierNames[tier] + ")";
                    else if (block.target <= 2) name += std::string(" (") + training::mechanicsTierNames[tier] + ")";
                    line(name, std::to_string(block.minutes) + " min");
                }
                if (!any) ImGui::TextDisabled("This routine has no drills yet.");
                if (settings.warmupRoutines.size() >= share::maximumRoutines)
                    refused = "You already have " + std::to_string(share::maximumRoutines) + " saved warmups. Delete one first.";
            } else if (shareBenchmark_) {
                const auto absent = share::missing(*shareBenchmark_);
                menuHeading(shareBenchmark_->name.c_str(), 21.f / ImGui::GetFontSize(), theme.text, 0.f, headings);
                constexpr int most = 7;
                int shown = 0, more = 0;
                for (const auto& pick : shareBenchmark_->picks) {
                    const auto* own = share::detail::customFor(shareBenchmark_->custom, pick.id);
                    const int entry = own ? -1 : bench::findEntry(pick.id);
                    if (!own && entry < 0) continue;
                    if (shown == most) { ++more; continue; }
                    ++shown;
                    const bool tiers = own ? bench::setupType(own->setup).tiers : bench::entries()[entry].tiers;
                    std::string name = own ? own->name : bench::entries()[entry].name;
                    if (tiers) name += std::string(" (") + training::tierNames[pick.choice.tier] + ")";
                    line(name, std::to_string(pick.choice.attempts) + (pick.choice.attempts == 1 ? " attempt" : " attempts"));
                }
                if (more) ImGui::TextDisabled("and %d more", more);
                if (!shareBenchmark_->custom.empty())
                    ImGui::TextDisabled(shareBenchmark_->custom.size() == 1 ? "Includes 1 custom mechanic."
                        : "Includes %d custom mechanics.", static_cast<int>(shareBenchmark_->custom.size()));
                if (!absent.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, theme.accent);
                    ImGui::TextWrapped("Left out, because your version doesn't have %s: %s.", absent.size() == 1 ? "it" : "them",
                                       bench::joinNames(absent).c_str());
                    ImGui::PopStyleColor();
                }
                refused = progress.benchmarkRunning ? "Finish the benchmark you're playing first." : share::blocked(benchmarkHistory_, *shareBenchmark_);
            } else if (shareProblem_ != share::Problem::none) {
                refused = share::problemText(shareProblem_, shareKind_);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                ImGui::TextWrapped("%s", warmup ? "You'll see the drills before anything is added." : "You'll see the mechanics before anything is added.");
                ImGui::PopStyleColor();
            }
            if (!refused.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, heatmapInk(theme, false));
                ImGui::TextWrapped("%s", refused.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::Dummy({0.f, 4.f});
            const bool ready = (shareWarmup_ || shareBenchmark_) && refused.empty();
            const bool cancel = menu.actionButton("Cancel", "##share_cancel", {112.f, 36.f}, 12, training::MenuSound::back, false)
                || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog();
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
            if (!ready) {
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .45f);
                ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
            }
            pushPrimary(theme, theme.light ? .24f : .43f);
            const bool add = menu.actionButton("Import", "##share_import", {118.f, 36.f}, 14, training::MenuSound::accept, ready, 0.f, training::menuPlay);
            ImGui::PopStyleColor(4);
            if (!ready) {
                ImGui::PopItemFlag();
                ImGui::PopStyleVar();
            }
            if (add && ready) {
                if (shareWarmup_) {
                    share::addWarmup(settings.warmupRoutines, *shareWarmup_);
                    warmupSelected_ = static_cast<int>(settings.warmupRoutines.size()) - 1; // Where it was added.
                    changed = true;
                } else {
                    share::addBenchmark(benchmarkHistory_, *shareBenchmark_);
                    benchmarkView_ = BenchmarkView::home;
                    benchmarkSelected_ = static_cast<int>(benchmarkHistory_.saved.size()) - 1;
                    benchmarkTrail_.clear();
                    SaveBenchmarks();
                }
                menu.reset();
            }
            if (cancel || (add && ready)) {
                shareText_.clear();
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            }
            menu.popupControls = false;
            ImGui::EndPopup();
        }
