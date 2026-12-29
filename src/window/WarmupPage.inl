// Render: the Warmup page. Included by TrainingWindow.cpp.
// Saved routines are listed down the left with the picked one beside the list. With none, the way to build the first.

            const ImVec2 areaMin = ImGui::GetCursorScreenPos();
            const ImVec2 areaSize = ImGui::GetContentRegionAvail();
            auto& introDraw = *ImGui::GetWindowDrawList();
            const bool sharing = training::developerFeaturesEnabled();
            if (settings.warmupRoutines.empty()) {
                const float stageW = std::min(860.f, areaSize.x - 8.f);
                const bool wide = stageW >= 615.f;
                const float pad = wide ? 30.f : 18.f;
                const float contentWidth = std::min(324.f, stageW - 2.f * pad);
                const float copyHeight = 150.f;
                const float stageH = std::max(copyHeight + 2.f * pad, std::min(areaSize.y - 16.f, 400.f));
                const ImVec2 stageMin{std::floor(areaMin.x + (areaSize.x - stageW) * .5f),
                                      std::floor(areaMin.y + std::max(6.f, (areaSize.y - stageH) * .45f))};
                const ImVec2 stageMax{stageMin.x + stageW, stageMin.y + stageH};
                fillGradient(introDraw, stageMin, stageMax, cardTint(theme, theme.light ? .09f : .20f),
                             blend(theme.panel, theme.background, .45f), 16.f);
                if (wide) {
                    const float paneLeft = stageMin.x + 2.f * pad + contentWidth;
                    const float paneWidth = stageMax.x - paneLeft;
                    const ImVec2 art{paneLeft + paneWidth * .5f, stageMin.y + stageH * .5f};
                    const float glyph = std::floor(std::min({paneWidth * .72f, stageH * .66f, 270.f}));
                    paintStageBackdrop(introDraw, art, paneWidth, stageW, stageH,
                                       watermarkTexture(6, warmupIcon_.get()), theme);
                    outlineGradient(introDraw, stageMin, stageMax, theme, 16.f);
                    ImTextureID glow = iconGlow(playlistIcons[6]);
                    if (!glow) glow = glyphGlow(6);
                    paintIconGlow(introDraw, {art.x - glyph * .5f, art.y - glyph * .5f}, glyph, theme, glow);
                    paintPlaylistGlyph(introDraw, {art.x - glyph * .5f, art.y - glyph * .5f}, glyph, 6, theme, playlistIcons);
                } else {
                    outlineGradient(introDraw, stageMin, stageMax, theme, 16.f);
                    paintPlaylistGlyph(introDraw, {stageMax.x - pad - 64.f, stageMin.y + pad}, 64.f, 6, theme, playlistIcons);
                }
                const float copyX = stageMin.x + pad;
                const float copyY = std::floor(stageMin.y + (stageH - copyHeight) * .5f);
                headings.paint(introDraw, "Build Your Warmup", wide ? 32.f : 26.f, {copyX, copyY}, color(theme.text));
                introDraw.AddText(ImGui::GetFont(), ImGui::GetFontSize(), {copyX, copyY + 43.f}, color(theme.secondary),
                                  "Pick your drills and set a duration for each.", nullptr, contentWidth);
                constexpr float buttonHeight = 42.f;
                const float buildWidth = std::min(220.f, stageW - 40.f);
                ImGui::SetCursorScreenPos({copyX, copyY + 108.f});
                pushPrimary(theme, theme.light ? .21f : .40f);
                if (sharing) {
                    constexpr auto label = "Start Building###warmup_intro_build";
                    menu.prefer(label);
                    const bool build = menu.button(label, {buildWidth, buttonHeight});
                    ImGui::PopStyleColor(4);
                    ImGui::SetCursorScreenPos({copyX + buildWidth + 10.f, copyY + 108.f});
                    if (menu.button("###import_code", {toolWidth, buttonHeight})) openImport(training::share::Kind::warmup);
                    paintDownload(introDraw, {copyX + buildWidth + 10.f + toolWidth * .5f, copyY + 108.f + buttonHeight * .5f},
                                  22.f, color(theme.text));
                    if (menu.controller() && menu.focused("###import_code"))
                        introDraw.AddText({copyX, copyY + 108.f + buttonHeight + 8.f}, color(theme.secondary), "Import a code");
                    if (build) newWarmup();
                } else {
                    const bool build = menu.actionButton("Start Building", "##warmup_intro_build", {buildWidth, buttonHeight}, 11,
                                                         training::MenuSound::accept, false);
                    ImGui::PopStyleColor(4);
                    if (build || menu.input(training::menuAccept)) newWarmup();
                }
            } else {
                const int count = static_cast<int>(settings.warmupRoutines.size());
                const int recent = settings.lastWarmupRoutine >= 0 && settings.lastWarmupRoutine < count
                    ? settings.lastWarmupRoutine : count - 1;
                if (warmupSelected_ < 0 || warmupSelected_ >= count) warmupSelected_ = recent;
                // What Play will run, drill by drill.
                const auto lineup = [](const training::WarmupRoutine& routine) {
                    std::vector<LineupPart> parts;
                    for (const auto& block : training::inRunOrder(routine.blocks))
                        if (block.enabled && block.minutes > 0 && training::modeOffered(block.target))
                            parts.push_back({block.target, block.minutes});
                    return parts;
                };
                const auto totalOf = [](const std::vector<LineupPart>& parts) {
                    int minutes = 0;
                    for (const auto& part : parts) minutes += part.minutes;
                    return minutes;
                };

                constexpr float railWidth = 250.f, gap = 24.f, playHeight = 50.f;
                const float detailX = areaMin.x + railWidth + gap, detailWidth = areaSize.x - railWidth - gap;
                const float bottom = areaMin.y + areaSize.y;
                const float body = ImGui::GetFontSize(), fine = std::floor(body * .82f);
                introDraw.AddLine({areaMin.x + railWidth + gap * .5f, areaMin.y},
                                  {areaMin.x + railWidth + gap * .5f, bottom}, color(uiColor(training::board::divider)));
                const bool playable = hasPlayableWarmup(settings.warmupRoutines[warmupSelected_].blocks);
                const char* playLabel = playable ? "Play warmup###warmup_recent" : "Edit warmup###warmup_recent";
                menu.prefer(playLabel);
                const ImGuiID playId = ImGui::GetID(playLabel);

                // ---- The list ----
                std::vector<int> order;
                for (bool favorite : {true, false})
                    for (int i = count; i-- > 0;)
                        if (settings.warmupRoutines[i].favorite == favorite) order.push_back(i);
                bool jumpToPlay = false;
                ImGui::SetCursorScreenPos(areaMin);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{});
                ImGui::BeginChild("##warmup_rail", {railWidth, areaSize.y}, false);
                ImGui::PopStyleColor();
                const float railScroll = menu.scrollSide(1);
                {
                    auto& rail = *ImGui::GetWindowDrawList();
                    const float wide = ImGui::GetContentRegionAvail().x;
                    constexpr float itemHeight = 68.f, newHeight = 40.f;
                    menu.column = 1;
                    for (const int index : order) {
                        const auto& routine = settings.warmupRoutines[index];
                        const auto parts = lineup(routine);
                        ImGui::PushID(index);
                        const bool selected = index == warmupSelected_;
                        const bool pressed = railItem(menu, theme, "###routine", {wide, itemHeight}, selected);
                        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                        if (selected && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
                        paintClipped(rail, {min.x + 12.f, min.y + 8.f}, max.x - (routine.favorite ? 32.f : 10.f), routine.name, theme.text);
                        if (routine.favorite) paintStar(rail, {max.x - 19.f, min.y + 19.f}, true, color(theme.accent));
                        const auto drills = parts.empty() ? std::string("No drills yet")
                            : std::to_string(parts.size()) + (parts.size() == 1 ? " drill" : " drills");
                        rail.AddText(ImGui::GetFont(), fine, {min.x + 12.f, min.y + 36.f}, color(theme.secondary), drills.c_str());
                        if (!parts.empty()) {
                            const auto minutes = std::to_string(totalOf(parts)) + " min";
                            const float across = ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, minutes.c_str()).x;
                            rail.AddText(ImGui::GetFont(), fine, {max.x - 12.f - across, min.y + 36.f}, color(theme.secondary), minutes.c_str());
                            paintLineupMini(rail, theme, {min.x + 12.f, max.y - 9.f}, wide - 24.f, parts);
                        }
                        // Under the controller, confirm also moves on to Play.
                        if (pressed) {
                            warmupSelected_ = index;
                            jumpToPlay = menu.controller();
                        }
                        ImGui::PopID();
                    }
                    const float listEnd = ImGui::GetCursorScreenPos().y;
                    const float windowEnd = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - newHeight;
                    ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, std::max(listEnd, windowEnd - ImGui::GetScrollY())});
                    if (menu.button("+ New warmup###new_warmup", {wide, newHeight})) newWarmup();
                    menu.column = 0;
                }
                menu.anchorScrolledFocus(railScroll);
                ImGui::EndChild();
                if (jumpToPlay) menu.focusId(playId);

                // ---- The picked routine ----
                auto& routine = settings.warmupRoutines[warmupSelected_];
                const auto parts = lineup(routine);
                const float toolsWidth = routineToolsWidth(sharing);
                {
                    // The name takes what the buttons leave it.
                    const float room = detailWidth - toolsWidth - 16.f;
                    float size = 28.f;
                    while (size > 20.f && headings.width(routine.name, size) > room) size -= 2.f;
                    std::string name = routine.name;
                    if (headings.width(name, size) > room) {
                        while (!name.empty() && headings.width(name + "...", size) > room) {
                            name.pop_back();
                            while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
                        }
                        name += "...";
                    }
                    headings.paint(introDraw, name, size, {detailX, areaMin.y + 2.f}, color(theme.text));
                }
                const int minutes = totalOf(parts);
                const auto kickoff = minutes == 0 ? std::string("No drills yet")
                    : std::to_string(minutes) + (minutes == 1 ? " minute to kickoff" : " minutes to kickoff");
                headings.paint(introDraw, kickoff, 20.f, {detailX, areaMin.y + 40.f}, color(minutes ? theme.accent : theme.secondary));

                const bool fresh = std::chrono::steady_clock::now() < shareCopiedUntil_;
                const int copied = !fresh ? 0 : shareCopied_ == warmupSelected_ ? 1 : shareCopied_ == warmupSelected_ + 1000 ? -1 : 0;
                menu.column = 2;
                ImGui::PushID(warmupSelected_);
                const auto tools = routineTools(menu, theme, {detailX + detailWidth, areaMin.y}, routine.favorite, sharing, copied,
                                                trashHold_, menuAcceptHeld_.load(), "###delete_routine");
                ImGui::PopID();
                if (!tools.caption.empty())
                    introDraw.AddText(ImGui::GetFont(), fine,
                        {detailX + detailWidth - ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, tools.caption.c_str()).x,
                         areaMin.y + toolHeight + 7.f}, color(theme.secondary), tools.caption.c_str());

                const float stripTop = areaMin.y + 74.f, stripHeight = 50.f;
                paintLineup(introDraw, theme, {detailX, stripTop}, detailWidth, stripHeight, parts, warmupIcons, true);

                const float listTop = stripTop + stripHeight + (parts.empty() ? 12.f : 30.f);
                const float listRoom = bottom - playHeight - 8.f - listTop;
                const float rowHeight = parts.empty() ? 0.f
                    : std::clamp(std::floor(listRoom / static_cast<float>(parts.size())), 28.f, 46.f);
                float rowY = listTop;
                std::vector<training::benchmark::Saved> savedBenchmarks;
                {
                    std::lock_guard lock(benchmarkMutex_);
                    savedBenchmarks = benchmarkHistory_.saved;
                }
                for (const auto& block : training::inRunOrder(routine.blocks)) {
                    if (!block.enabled || block.minutes <= 0 || !training::modeOffered(block.target)) continue;
                    introDraw.AddLine({detailX, rowY}, {detailX + detailWidth, rowY}, color(uiColor(training::board::divider)));
                    const float textY = std::floor(rowY + (rowHeight - body) * .5f);
                    const float icon = std::min(28.f, rowHeight - 6.f);
                    paintPlaylistGlyph(introDraw, {detailX + 2.f, std::floor(rowY + (rowHeight - icon) * .5f)}, icon,
                                       drillGlyph(block.target), theme, warmupIcons);
                    const char* name = drillName(block.target);
                    introDraw.AddText({detailX + 40.f, textY}, color(theme.text), name);
                    const auto amount = std::to_string(block.minutes) + " min";
                    const float amountX = detailX + detailWidth - ImGui::CalcTextSize(amount.c_str()).x;
                    introDraw.AddText({amountX, textY}, color(theme.text), amount.c_str());
                    paintClipped(introDraw, {detailX + 40.f + ImGui::CalcTextSize(name).x + 12.f, textY}, amountX - 14.f,
                                 drillSummary(block, savedBenchmarks, workshop.get()), theme.secondary);
                    rowY += rowHeight;
                }

                ImGui::SetCursorScreenPos({detailX, bottom - playHeight});
                pushPrimary(theme, theme.light ? .26f : .44f);
                const bool quickStart = menu.button(playLabel, {detailWidth, playHeight});
                ImGui::PopStyleColor(4);
                menu.column = 0;

                if (quickStart) openWarmup(static_cast<std::size_t>(warmupSelected_), true);
                if (tools.favorite) {
                    routine.favorite = !routine.favorite;
                    changed = true;
                }
                if (tools.edit) openWarmup(static_cast<std::size_t>(warmupSelected_), false);
                if (tools.share) copyCode(warmupSelected_, training::share::warmupCode(routine));
                if (tools.import) openImport(training::share::Kind::warmup);
                if (tools.remove) {
                    const int erased = warmupSelected_;
                    settings.warmupRoutines.erase(settings.warmupRoutines.begin() + erased);
                    if (settings.lastWarmupRoutine == erased) settings.lastWarmupRoutine = -1;
                    else if (settings.lastWarmupRoutine > erased) --settings.lastWarmupRoutine;
                    if (warmupEditingSlot_ == erased) warmupEditingSlot_ = -1;
                    else if (warmupEditingSlot_ > erased) --warmupEditingSlot_;
                    if (settings.warmupRoutines.empty()) settings.hasWarmupPreset = false;
                    warmupSelected_ = -1;
                    changed = true;
                    menu.reset();
                }
            }
