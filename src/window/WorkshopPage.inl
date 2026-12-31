// Render: the Workshop page. Included by TrainingWindow.cpp.
// Maps to look through on the left, the picked one on the right. The footer has the button that gets it or plays it.

            namespace ws = ascend::workshop;
            if (!workshopTabPicked_) {
                workshopTabPicked_ = true;
                workshopFavoritesOnly_ = false;
                workshopInstalledTab_ = !workshop->installed.empty();
            }
            // The controller starts on the maps, once they are here, not on the tabs above them.
            if (menu.unfocused()) workshopLanding_ = true;
            else if (menu.pressed()) workshopLanding_ = false;
            const auto land = [&](const char* label) { if (std::exchange(workshopLanding_, false)) menu.focus(label); };
            constexpr float gap = 28.f;
            const auto origin = ImGui::GetCursorScreenPos();
            const float across = ImGui::GetContentRegionAvail().x;
            // The maps get the room: the picked one only needs enough to show its picture and name.
            const float detailWidth = std::clamp(std::floor(across * .27f), 240.f, 320.f), listWidth = across - detailWidth - gap;
            const float bodyHeight = bodyEnd.y - origin.y - 13.f;
            const float divideX = origin.x + listWidth + gap * .5f;
            ImGui::GetWindowDrawList()->AddLine({divideX, origin.y + 4.f}, {divideX, origin.y + bodyHeight}, color(tinted(theme, .18f)));

            // ---- The list ----
            menu.column = 1;
            ImGui::BeginGroup();
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, 7.f});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8.f, 8.f});
            const auto installedTab = workshop->installed.empty() ? std::string("Installed###workshop_installed")
                : "Installed (" + std::to_string(workshop->installed.size()) + ")###workshop_installed";
            const std::array<const char*, 3> tabs{"Browse", installedTab.c_str(), "Favorites"};
            const float tabsWidth = 84.f + ImGui::CalcTextSize("Browse").x + ImGui::CalcTextSize("Favorites").x
                + ImGui::CalcTextSize(installedTab.c_str(), nullptr, true).x;
            int tab = workshopFavoritesOnly_ ? 2 : workshopInstalledTab_ ? 1 : 0;
            if (choiceButtons(menu, tabs.data(), 3, tab, theme, tabsWidth)) {
                if (workshopInstalledTab_ != (tab != 0)) workshopSearch_[0] = '\0';
                workshopInstalledTab_ = tab != 0;
                workshopFavoritesOnly_ = tab == 2;
                workshopScrollTop_ = true;
                workshopDeleteAsked_ = false;
            }
            const float sortWidth = workshopInstalledTab_ ? 0.f : 176.f;
            ImGui::SameLine();
            ImGui::SetNextItemWidth(listWidth - tabsWidth - 8.f - (sortWidth > 0.f ? sortWidth + 8.f : 0.f));
            if (ImGui::InputTextWithHint("##workshop_search", workshopInstalledTab_ ? "Search your maps" : "Search",
                                         workshopSearch_, sizeof(workshopSearch_)))
                workshopTypedAt_ = ImGui::GetTime();
            if (!workshopInstalledTab_) {
                ImGui::SameLine();
                if (preferenceCombo(menu, "##workshop_sort", ws::sortNames, settings.workshopSort, -1, sortWidth)) {
                    changed = true;
                    workshopScrollTop_ = true;
                }
                // A search goes out once the typing stops.
                if (ImGui::GetTime() - workshopTypedAt_ > .5 && workshopMaps_) {
                    const std::string words = workshopSearch_;
                    if (words != workshopSearched_) { workshopSearched_ = words; workshopScrollTop_ = true; }
                    workshopMaps_->search(words, settings.workshopSort);
                }
            }
            std::vector<const ws::Map*> shown;
            const auto lower = [](std::string text) {
                for (char& c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                return text;
            };
            const auto starred = [&](const std::string& id) {
                return std::ranges::find(settings.workshopFavorites, id) != settings.workshopFavorites.end();
            };
            if (workshopInstalledTab_) {
                const auto words = lower(workshopSearch_);
                for (const auto& map : workshop->installed)
                    if ((!workshopFavoritesOnly_ || starred(map.id)) && (lower(map.name).find(words) != std::string::npos
                        || lower(map.author).find(words) != std::string::npos))
                        shown.push_back(&map);
                std::ranges::stable_partition(shown, [&](const auto* map) { return starred(map->id); });
            } else for (const auto& map : workshop->results) {
                const auto* own = workshop->onDisk(map.id);
                shown.push_back(own ? own : &map);
            }
            // The page opens on the map that is on, then on the last one played.
            const auto listed = [&](const std::string& id) { return std::ranges::any_of(shown, [&](const auto* map) { return map->id == id; }); };
            if (!shown.empty() && !listed(workshopSelected_)) {
                workshopDeleteAsked_ = false;
                workshopSelected_ = !progress.workshopMap.empty() && listed(progress.workshopMap) ? progress.workshopMap
                    : listed(settings.workshopMap) ? settings.workshopMap : shown.front()->id;
            }
            const auto removeMap = [&](const ws::Map& gone) {
                workshopDeleteAsked_ = false;
                const bool playing = progress.workshopMap == gone.id || progress.workshopLoading;
                if (workshopMaps_ && !workshopMaps_->remove(gone.id, playing ? gone.package : std::filesystem::path{}))
                    workshopNotice_ = "Leave this map to delete it.";
                else workshopTextures_.erase(gone.id);
            };
            if (shown.empty()) workshopSelected_.clear();
            const float gridHeight = std::max(80.f, origin.y + bodyHeight - ImGui::GetCursorScreenPos().y);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::BeginChild("##workshop_grid", {listWidth, gridHeight}, false);
            ImGui::PopStyleColor();
            const float listScroll = menu.scrollSide(1);
            if (std::exchange(workshopScrollTop_, false)) ImGui::SetScrollY(0.f);
            {
                constexpr int columns = 3;
                constexpr float tileGap = 12.f, nameSize = 17.f, words = 58.f;
                const float gutter = ImGui::GetCurrentWindow()->ScrollbarY ? 0.f : ImGui::GetStyle().ScrollbarSize;
                const float tileWidth = std::floor((ImGui::GetContentRegionAvail().x - gutter - (columns - 1) * tileGap) / columns);
                const float photoHeight = std::floor(tileWidth * .5f), tileHeight = photoHeight + words;
                const auto grid = ImGui::GetCursorScreenPos();
                auto& draw = *ImGui::GetWindowDrawList();
                const float fine = std::floor(ImGui::GetFontSize() * .84f);
                const auto place = [&](int at) {
                    return ImVec2{grid.x + (at % columns) * (tileWidth + tileGap), grid.y + (at / columns) * (tileHeight + tileGap)};
                };
                const auto blank = [&](ImVec2 min) {
                    draw.AddRectFilled(min, {min.x + tileWidth, min.y + tileHeight}, color(cardTint(theme, .10f)), boardRounding);
                };
                // A word on the picture, from its lower left corner.
                const auto chip = [&](ImVec2 corner, const char* text, ImU32 back, ImVec4 ink) {
                    const float wide = ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, text).x;
                    draw.AddRectFilled({corner.x, corner.y - fine - 8.f}, {corner.x + wide + 14.f, corner.y}, back, boardRounding);
                    draw.AddText(ImGui::GetFont(), fine, {corner.x + 7.f, corner.y - fine - 4.f}, color(ink), text);
                };
                const ImVec4 warn = heatmapInk(theme, false);
                int count = static_cast<int>(shown.size());
                for (int i = 0; i < count; ++i) {
                    const auto& map = *shown[i];
                    const ImVec2 min = place(i), max{min.x + tileWidth, min.y + tileHeight};
                    const float foot = min.y + photoHeight;
                    ImGui::PushID(map.id.c_str());
                    const ImRect card{min, max}, star{{max.x - 38.f, min.y + 6.f}, {max.x - 6.f, min.y + 38.f}};
                    const ImRect trash{{max.x - 44.f, foot + 11.f}, {max.x - 8.f, foot + 47.f}};
                    const bool picked = workshopSelected_ == map.id;
                    const bool asking = picked && workshopDeleteAsked_ && map.removable;
                    const bool hovered = ImGui::IsWindowHovered() && card.Contains(ImGui::GetIO().MousePos);
                    const bool pointing = hovered && !menu.controller();
                    const bool starHovered = map.installed && pointing && star.Contains(ImGui::GetIO().MousePos);
                    const bool trashHovered = map.removable && !asking && pointing && trash.Contains(ImGui::GetIO().MousePos);
                    const auto select = [&] {
                        if (workshopSelected_ == map.id) return;
                        workshopSelected_ = map.id;
                        workshopDeleteAsked_ = false;
                        workshopNotice_.clear();
                    };
                    // The question opens with Keep in hand, so a second press does not delete.
                    const auto ask = [&] {
                        select();
                        workshopDeleteAsked_ = true;
                        workshopNotice_.clear();
                        if (menu.controller()) menu.focus("Keep###workshop_keep");
                    };
                    if (picked) land(asking ? "Keep###workshop_keep" : "##map");
                    const bool starClicked = map.installed && !menu.controller() && menu.region("##star", star, false);
                    bool trashClicked = false, mapFocused = false;
                    if (!asking) {
                        trashClicked = map.removable && !menu.controller() && menu.region("##trash", trash, false);
                        const bool pressed = starHovered || trashHovered
                            ? menu.track(ImGui::GetID("##map"), min, max) : menu.region("##map", card);
                        mapFocused = menu.controller() && menu.focused("##map");
                        // Under the controller the details follow the focus, so confirm is left to get the map or play it.
                        if (mapFocused) select();
                        if (pressed && !starClicked && !trashClicked) {
                            if (menu.controller() && picked) workshopConfirmed_ = true;
                            select();
                        }
                        // Square asks to delete the map in hand.
                        if (mapFocused && map.removable && menu.input(training::menuMaps)) trashClicked = true;
                    }
                    if (starClicked) {
                        if (!std::erase(settings.workshopFavorites, map.id) && settings.workshopFavorites.size() < 512)
                            settings.workshopFavorites.push_back(map.id);
                        changed = true;
                    }
                    if (ImGui::IsRectVisible(min, max)) {
                        draw.AddRectFilled(min, max, color(picked ? blend(theme.panel, theme.accent, .17f) : cardTint(theme, hovered ? .26f : .14f)), boardRounding);
                        // The picture leans in a little under the pointer or the focus.
                        float& lean = *ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("lean"), 0.f);
                        lean += ((hovered || mapFocused ? 1.f : 0.f) - lean) * std::min(1.f, ImGui::GetIO().DeltaTime * 12.f);
                        workshopPicture(draw, map, min, {max.x, foot}, true, lean * .07f);
                        if (progress.workshopMap == map.id)
                            chip({min.x + 8.f, foot - 8.f}, "Playing", color(theme.accent), selectedInk(theme));
                        else if (map.installed && !workshopInstalledTab_)
                            chip({min.x + 8.f, foot - 8.f}, "Installed", IM_COL32(8, 10, 14, 205), ImVec4{1.f, 1.f, 1.f, 1.f});
                        if (const auto& job = workshop->progress(map.id); job.active()) {
                            if (job.transfer == ws::Transfer::waiting)
                                chip({min.x + 8.f, foot - 8.f}, "Queued", IM_COL32(8, 10, 14, 205), theme.text);
                            const float share = job.transfer == ws::Transfer::installing ? 1.f
                                : job.size ? static_cast<float>(static_cast<double>(job.done) / static_cast<double>(job.size)) : 0.f;
                            draw.AddRectFilled({min.x, foot - 6.f}, {max.x, foot}, IM_COL32(0, 0, 0, 190));
                            draw.AddRectFilled({min.x, foot - 6.f}, {min.x + tileWidth * std::min(1.f, share), foot}, color(theme.accent));
                        }
                        if (map.installed) {
                            const bool filled = starred(map.id);
                            if (filled || hovered || (menu.controller() && picked)) {
                                draw.AddRectFilled(star.Min, star.Max, IM_COL32(8, 10, 14, 170), boardRounding);
                                paintStar(draw, star.GetCenter(), filled || starHovered, filled || starHovered ? color(theme.accent) : IM_COL32_WHITE);
                            }
                        }
                        if (!asking) {
                            const bool hint = mapFocused && map.removable;
                            const float right = !map.removable ? max.x - 10.f : trash.Min.x - (hint ? 34.f : 6.f);
                            const auto* face = headings.nearest(headings.scaled(nameSize));
                            if (face) ImGui::PushFont(const_cast<ImFont*>(face));
                            paintClipped(draw, {min.x + 10.f, std::floor(foot + 8.f)}, right, map.name, theme.text);
                            if (face) ImGui::PopFont();
                            std::string under = map.author.empty() ? std::string("On this PC") : map.author;
                            const float available = right - min.x - 10.f;
                            const auto fits = [&](const std::string& text) {
                                return ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, text.c_str()).x <= available;
                            };
                            if (map.downloads > 0) {
                                const auto withCount = under + ",  " + ws::countText(map.downloads) + (map.downloads == 1 ? " download" : " downloads");
                                if (fits(withCount)) under = withCount;
                            }
                            const bool refused = picked && !workshopNotice_.empty();
                            if (refused) under = workshopNotice_;
                            if (!fits(under)) {
                                const char* end = nullptr;
                                const float dots = ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, "...").x;
                                ImGui::GetFont()->CalcTextSizeA(fine, available - dots, 0.f, under.c_str(), nullptr, &end);
                                if (end) under = under.substr(0, end - under.c_str()) + "...";
                            }
                            draw.PushClipRect(min, {right, max.y}, true);
                            draw.AddText(ImGui::GetFont(), fine, {min.x + 10.f, foot + 35.f}, color(refused ? warn : theme.secondary), under.c_str());
                            draw.PopClipRect();
                            if (map.removable) {
                                draw.AddRectFilled(trash.Min, trash.Max, color(trashHovered ? blend(theme.panel, warn, .38f) : cardTint(theme, .34f)), boardRounding);
                                drawTrash({trash.Min.x + 3.f, trash.Min.y + 3.f}, color(trashHovered ? warn : theme.text));
                                if (hint) buttonGlyph(draw, {trash.Min.x - 14.f, trash.GetCenter().y}, 13, theme, menu.playStation(), nullptr,
                                                      menu.buttonIcon(13));
                            }
                        }
                        if (picked) edgeOutline(draw, min, max, color(asking ? warn : theme.accent), boardRounding);
                        else outlineGradient(draw, min, max, theme, boardRounding);
                        if (!asking) menu.paintFocus(ImGui::GetID("##map"), min, max);
                    }
                    if (trashClicked) ask();
                    else if (asking) {
                        constexpr float deleteWidth = 76.f, keepWidth = 62.f;
                        const float y = foot + 19.f, keepAt = max.x - 8.f - keepWidth;
                        paintClipped(draw, {min.x + 10.f, foot - 3.f},
                                     max.x - 8.f, "Delete map?", theme.text);
                        ImGui::SetCursorScreenPos({keepAt - 6.f - deleteWidth, y});
                        ImGui::PushStyleColor(ImGuiCol_Button, blend(theme.panel, warn, .38f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(theme.panel, warn, .52f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(theme.panel, warn, .64f));
                        const bool confirmed = menu.button("Delete###workshop_delete", {deleteWidth, 34.f});
                        ImGui::PopStyleColor(3);
                        ImGui::SetCursorScreenPos({keepAt, y});
                        if (menu.button("Keep###workshop_keep", {keepWidth, 34.f})) workshopDeleteAsked_ = false;
                        if (confirmed) removeMap(map);
                    }
                    ImGui::PopID();
                }
                const bool loading = !workshopInstalledTab_ && (workshop->browse == ws::Browse::loading || workshop->browse == ws::Browse::idle);
                if (loading) {
                    const int upTo = count ? (count + columns - 1) / columns * columns + columns : 4 * columns;
                    for (int i = count; i < upTo; ++i) blank(place(i));
                    count = upTo;
                }
                const int rows = (count + columns - 1) / columns;
                ImGui::SetCursorScreenPos(grid);
                if (rows) ImGui::Dummy({tileWidth, rows * (tileHeight + tileGap) - tileGap});
                // The next page is fetched when the end of this one comes near.
                if (!workshopInstalledTab_ && workshop->more() && !shown.empty() && workshopMaps_
                    && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.5f * tileHeight) workshopMaps_->more();

                const bool unreachable = !workshopInstalledTab_ && (workshop->browse == ws::Browse::offline || workshop->browse == ws::Browse::busy);
                const char* say = unreachable ? (workshop->browse == ws::Browse::busy ? "ModifyApp is busy. Try again in a few minutes." : "Can't reach ModifyApp.")
                    : count ? nullptr : workshopFavoritesOnly_ && !workshopSearch_[0] ? "No favorites yet" : workshopInstalledTab_ && !workshopSearch_[0] ? "No maps installed" : "No maps found";
                if (say) {
                    const char* fix = unreachable ? "Try Again###workshop_fix" : workshopInstalledTab_ && !workshopFavoritesOnly_ && !workshopSearch_[0] ? "Browse Maps###workshop_fix" : nullptr;
                    const float middle = count ? ImGui::GetCursorScreenPos().y + 34.f : std::floor(grid.y + gridHeight * .40f);
                    const float wide = headings.width(say, 21.f);
                    headings.paint(draw, say, 21.f, {std::floor(grid.x + (listWidth - gutter - wide) * .5f), middle - 24.f}, color(theme.text));
                    if (fix) {
                        constexpr float fixWidth = 150.f;
                        ImGui::SetCursorScreenPos({std::floor(grid.x + (listWidth - gutter - fixWidth) * .5f), middle + 12.f});
                        land(fix);
                        if (menu.button(fix, {fixWidth, 40.f})) {
                            if (unreachable) { if (workshopMaps_) workshopMaps_->retrySearch(); }
                            else workshopInstalledTab_ = false;
                        }
                    }
                }
            }
            menu.anchorScrolledFocus(listScroll);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::EndGroup();

            // ---- The picked map ----
            const ws::Map* map = shown.empty() ? nullptr : workshop->find(workshopSelected_);
            if (map && !map->detailed && workshopMaps_) {
                // A page is read for a map someone stops on, not for every one passed.
                if (workshopRestingOn_ != map->id) { workshopRestingOn_ = map->id; workshopRestedAt_ = ImGui::GetTime(); }
                else if (ImGui::GetTime() - workshopRestedAt_ > .35) workshopMaps_->details(map->id);
            }
            menu.column = 2;
            ImGui::SetCursorScreenPos({divideX + gap * .5f, origin.y});
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::BeginChild("##workshop_map", {detailWidth, bodyHeight}, false);
            ImGui::PopStyleColor();
            const float mapScroll = menu.scrollSide(2);
            if (map) {
                auto& draw = *ImGui::GetWindowDrawList();
                const auto at = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x;
                const float photo = std::floor(width * .5625f);
                draw.AddRectFilled(at, {at.x + width, at.y + photo}, color(cardTint(theme, .14f)), boardRounding);
                workshopPicture(draw, *map, at, {at.x + width, at.y + photo}, false);
                outlineGradient(draw, at, {at.x + width, at.y + photo}, theme, boardRounding);
                ImGui::SetCursorScreenPos({at.x, at.y + photo + 14.f});
                {
                    const auto* face = headings.nearest(headings.scaled(21.f));
                    if (face) ImGui::PushFont(const_cast<ImFont*>(face));
                    ImGui::PushTextWrapPos(width);
                    ImGui::TextWrapped("%s", map->name.c_str());
                    ImGui::PopTextWrapPos();
                    if (face) ImGui::PopFont();
                }
                ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                if (!map->author.empty()) ImGui::TextWrapped("by %s", map->author.c_str());
                std::string facts = map->bytes ? ws::sizeText(map->bytes) : "";
                if (map->downloads > 0)
                    facts += (facts.empty() ? "" : ",  ") + ws::countText(map->downloads) + (map->downloads == 1 ? " download" : " downloads");
                ImGui::TextUnformatted(facts.c_str());
                ImGui::PopStyleColor();
                ImGui::Dummy({0.f, 6.f});
                const auto& job = workshop->progress(map->id);
                if (job.transfer == ws::Transfer::failed) {
                    ImGui::PushStyleColor(ImGuiCol_Text, heatmapInk(theme, false));
                    ImGui::TextWrapped("%s", job.problem.c_str());
                    ImGui::PopStyleColor();
                } else if (job.active()) {
                    const bool installing = job.transfer == ws::Transfer::installing;
                    const float share = installing ? 1.f : job.size
                        ? std::min(1.f, static_cast<float>(static_cast<double>(job.done) / static_cast<double>(job.size))) : 0.f;
                    const auto bar = ImGui::GetCursorScreenPos();
                    draw.AddRectFilled(bar, {bar.x + width, bar.y + 8.f}, color(cardTint(theme, .30f)), 2.f);
                    if (share > 0.f) draw.AddRectFilled(bar, {bar.x + width * share, bar.y + 8.f}, color(theme.accent), 2.f);
                    ImGui::Dummy({width, 12.f});
                    const auto done = installing ? std::string("Installing") : job.transfer == ws::Transfer::waiting ? std::string("Queued")
                        : std::to_string(job.done >> 20) + " of " + ws::sizeText(job.size);
                    ImGui::TextUnformatted(done.c_str());
                }
                if (!map->summary.empty()) {
                    ImGui::Dummy({0.f, 4.f});
                    ImGui::TextWrapped("%s", map->summary.c_str());
                }
            }
            menu.anchorScrolledFocus(mapScroll);
            ImGui::EndChild();
            menu.column = 0;
