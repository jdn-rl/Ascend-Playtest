// Render: the Freestyle page. Included by TrainingWindow.cpp.
// The picked shot and what earned it on the left, the best shots on the right. Points and rules sit behind the
// info button in the header. The setup to start on is picked in the footer.

            namespace style = ascend::freestyle;
            const ImVec2 areaMin = ImGui::GetCursorScreenPos();
            const ImVec2 areaSize{ImGui::GetContentRegionAvail().x, bodyEnd.y - areaMin.y - 8.f};
            auto& dl = *ImGui::GetWindowDrawList();
            const ImTextureID lettering = scoreFontTexture();
            const float body = ImGui::GetFontSize(), fine = std::floor(body * .82f);
            const auto& records = progress.freestyleRecords;
            const auto& shots = records.shots();
            const int count = static_cast<int>(shots.size());
            freestyleShot_ = std::clamp(freestyleShot_, 0, std::max(0, count - 1));
            const ImVec4 white{1.f, 1.f, 1.f, 1.f};
            const ImVec4 nameInk = blend(theme.accent, white, .12f), pointsInk = blend(theme.accent, white, .82f);
            const auto setupOf = [](const std::string& id, bool mirrored) {
                const auto index = style::setupById(id);
                return style::setupPicks[index].id == id ? style::displayName(index, mirrored) : std::string("Retired setup");
            };
            const auto dayOf = [](long long when) {
                const auto date = [](std::time_t stamp) {
                    std::tm local{};
                    char text[24]{};
                    if (localtime_s(&local, &stamp) == 0) std::strftime(text, sizeof(text), "%b %d", &local);
                    std::string words = text;
                    if (const auto zero = words.find(" 0"); zero != std::string::npos) words.erase(zero + 1, 1);
                    return words;
                };
                const auto day = date(static_cast<std::time_t>(when));
                return day == date(std::time(nullptr)) ? std::string("Today") : day;
            };
            const auto put = [&](ImVec2 at, const std::string& words, ImVec4 ink, float size, float wrap = 0.f) {
                dl.AddText(ImGui::GetFont(), size, {std::round(at.x), std::round(at.y)}, color(ink), words.c_str(), nullptr, wrap);
            };
            const auto wordsWidth = [&](const std::string& words, float size) {
                return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, words.c_str()).x;
            };
            const auto paysGold = [](style::Kind kind) {
                using style::Kind;
                return kind == Kind::reset || kind == Kind::ceiling || kind == Kind::musty || kind == Kind::resetMusty
                    || kind == Kind::ceilingShot || kind == Kind::pogo || kind == Kind::groundPinch || kind == Kind::ceilingPinch;
            };

            // ---- The picked shot ----
            const float cardWidth = std::min(334.f, std::floor(areaSize.x * .38f));
            const ImVec2 cardMin = areaMin, cardMax{areaMin.x + cardWidth, areaMin.y + areaSize.y};
            dl.AddRectFilled(cardMin, cardMax, color(cardTint(theme, .14f)), boardRounding);
            {
                // The arena behind it, darkened so the lettering reads.
                auto art = arenaTexture(settings.freeplayArena);
                if (!art) art = arenaTexture("stadium_p");
                if (art) {
                    ComPtr<ID3D11Resource> resource;
                    ComPtr<ID3D11Texture2D> picture;
                    D3D11_TEXTURE2D_DESC desc{};
                    static_cast<ID3D11ShaderResourceView*>(art)->GetResource(&resource);
                    if (resource && SUCCEEDED(resource.As(&picture))) picture->GetDesc(&desc);
                    if (desc.Width && desc.Height) {
                        const float share = std::min(1.f, (cardWidth / areaSize.y) * desc.Height / desc.Width);
                        dl.AddImageRounded(art, cardMin, cardMax, {.5f - share * .5f, 0.f}, {.5f + share * .5f, 1.f},
                                           IM_COL32_WHITE, boardRounding);
                        const ImU32 high = IM_COL32(20, 21, 24, 170), low = IM_COL32(20, 21, 24, 236);
                        dl.AddRectFilledMultiColor(cardMin, cardMax, high, high, low, low);
                    }
                }
            }
            dl.AddRect(cardMin, cardMax, color(uiColor(training::board::divider)), boardRounding);
            const float inner = cardWidth - 32.f, left = cardMin.x + 16.f;
            const style::Shot* shot = count ? &shots[static_cast<std::size_t>(freestyleShot_)] : nullptr;
            const std::string heading = freestyleShot_ == 0 ? "Your best shot" : "Your number " + std::to_string(freestyleShot_ + 1);
            headings.paint(dl, heading, 19.f, {left, cardMin.y + 10.f}, color(theme.text));
            const auto totalAt = [&](int score) {
                const auto words = scoreCommas(score);
                const float px = 66.f * std::min(1.f, inner / std::max(1.f, letteringWidth(words, 66.f, lettering)));
                paintLettering(dl, lettering, words, left, cardMax.y - 42.f, px, theme.accent, .75f);
            };
            if (shot) {
                const auto name = setupOf(shot->setup, shot->mirrored);
                put({cardMax.x - 16.f - wordsWidth(name, fine), cardMin.y + 14.f}, name, theme.secondary, fine);
                int kept = 0;
                for (const auto& award : shot->awards) kept += award.points;
                const float linesTop = cardMin.y + 46.f, linesBottom = cardMax.y - 104.f;
                constexpr float lineHeight = 29.f;
                const int fit = std::max(2, static_cast<int>((linesBottom - linesTop) / lineHeight));
                const int total = static_cast<int>(shot->awards.size());
                // With more than fit, the ones that paid most stay, still in the order they were earned.
                std::vector<int> listed(static_cast<std::size_t>(total));
                for (int i = 0; i < total; ++i) listed[static_cast<std::size_t>(i)] = i;
                if (total > fit) {
                    std::ranges::stable_sort(listed, [&](int a, int b) { return shot->awards[a].points > shot->awards[b].points; });
                    listed.resize(static_cast<std::size_t>(fit - 1));
                    std::ranges::sort(listed);
                }
                float mid = linesTop + lineHeight * .5f;
                for (const int i : listed) {
                    const auto& award = shot->awards[static_cast<std::size_t>(i)];
                    const bool gold = paysGold(award.kind);
                    const auto points = "+" + scoreCommas(award.points);
                    const auto words = style::label(award);
                    float size = gold ? 22.f : 19.f, pointsSize = gold ? 25.f : 22.f;
                    const float wanted = letteringWidth(points, pointsSize, lettering) + 9.f + letteringWidth(words, size, lettering);
                    const float shrink = std::min(1.f, inner / std::max(1.f, wanted));
                    size *= shrink;
                    pointsSize *= shrink;
                    paintLettering(dl, lettering, points, left, mid, pointsSize, pointsInk, .35f);
                    paintLettering(dl, lettering, words, left + letteringWidth(points, pointsSize, lettering) + 9.f, mid + 1.f, size,
                                   gold ? scoreGold : nameInk, gold ? .75f : .5f);
                    mid += lineHeight;
                }
                if (total > static_cast<int>(listed.size()))
                    put({left, mid - fine * .5f}, "and " + std::to_string(total - static_cast<int>(listed.size())) + " more",
                        theme.secondary, fine);
                if (shot->score > kept)
                    put({left, cardMax.y - 96.f}, "Plus " + scoreCommas(shot->score - kept) + " from air roll, hits and air time",
                        theme.secondary, std::min(fine, fine * inner / std::max(1.f, wordsWidth("Plus 0,000 from air roll, hits and air time", fine))));
                totalAt(shot->score);
            } else if (records.top() > 0) {
                // Scores from before shots were kept.
                for (const auto& [id, entry] : records.entries())
                    if (entry.best == records.top()) {
                        const auto [setup, mirrored] = style::recordSetup(id);
                        const auto name = setupOf(setup, mirrored);
                        put({cardMax.x - 16.f - wordsWidth(name, fine), cardMin.y + 14.f}, name, theme.secondary, fine);
                        break;
                    }
                put({left, cardMin.y + 50.f}, "Your next goals show here with everything that earned them.", theme.secondary, body, inner);
                totalAt(records.top());
            } else {
                put({left, cardMin.y + 50.f}, "No goals yet. Pick a setup below and press Play. Your best goals show here with what earned them.",
                    theme.secondary, body, inner);
            }

            // ---- The best shots ----
            const float listLeft = cardMax.x + 18.f, listWidth = areaMin.x + areaSize.x - listLeft;
            headings.paint(dl, shot || records.top() == 0 ? "Best shots" : "Best by setup", 24.f, {listLeft, areaMin.y + 2.f}, color(theme.text));
            constexpr float rowsTop = 40.f, rowGap = 6.f;
            const float rowHeight = std::clamp(std::floor((areaSize.y - rowsTop - rowGap * (style::shotsKept - 1)) / style::shotsKept), 56.f, 72.f);
            const auto hint = [&](const std::string& words) {
                const float x = listLeft + listWidth - wordsWidth(words, fine);
                if (x > listLeft + headings.width("Best by setup", 24.f) + 16.f) put({x, areaMin.y + 10.f}, words, theme.secondary, fine);
            };
            const auto rank = [&](ImVec2 min, int place) {
                headings.paint(dl, std::to_string(place + 1), 22.f, {min.x + 14.f, min.y + (rowHeight - 22.f) * .5f},
                               color(place == 0 ? scoreGold : theme.secondary));
            };
            const auto score = [&](ImVec2 min, int value) {
                paintLettering(dl, lettering, scoreCommas(value), min.x + 42.f, min.y + rowHeight * .5f, 30.f, theme.accent, .5f);
            };
            float y = areaMin.y + rowsTop;
            if (count) {
                for (int i = 0; i < count; ++i) {
                    const auto& row = shots[static_cast<std::size_t>(i)];
                    ImGui::PushID(i);
                    const ImVec2 min{listLeft, y}, max{listLeft + listWidth, y + rowHeight};
                    dl.AddRectFilled(min, max, color(cardTint(theme, .14f)), boardRounding);
                    dl.AddRect(min, max, color(uiColor(training::board::divider)), boardRounding);
                    ImGui::SetCursorScreenPos(min);
                    // Pointing at a shot shows what earned it; picking it plays that setup from the same side.
                    const bool pressed = railItem(menu, theme, "###shot", {listWidth, rowHeight}, i == freestyleShot_);
                    if (ImGui::IsItemHovered() || (menu.controller() && menu.focused("###shot"))) freestyleShot_ = i;
                    if (pressed && style::setupPicks[style::setupById(row.setup)].id == row.setup) {
                        settings.freestyleSetup = row.setup;
                        settings.freestyleMirror = row.mirrored;
                        changed = true;
                        request = Action::startFreestyle;
                        open = false;
                    }
                    rank(min, i);
                    score(min, row.score);
                    const float textLeft = min.x + 148.f;
                    const auto name = setupOf(row.setup, row.mirrored);
                    put({textLeft, min.y + 9.f}, name, theme.text, fine);
                    put({textLeft + wordsWidth(name, fine) + 10.f, min.y + 9.f}, dayOf(row.when), theme.secondary, fine);
                    // The two biggest getters and how hard it went in.
                    std::vector<const style::Award*> big;
                    const style::Award* goal = nullptr;
                    int others = 0;
                    for (const auto& award : row.awards) {
                        if (paysGold(award.kind)) big.push_back(&award);
                        else if (award.kind == style::Kind::goal) goal = &award;
                        else if (award.kind != style::Kind::target && award.kind != style::Kind::noBounce) ++others;
                    }
                    std::ranges::stable_sort(big, [](const auto* a, const auto* b) { return a->points > b->points; });
                    const float chipY = max.y - fine - 13.f;
                    float chipX = textLeft;
                    const auto chip = [&](const std::string& words, ImVec4 ink, ImVec4 edge) {
                        const float wide = wordsWidth(words, fine) + 14.f;
                        if (chipX + wide > max.x - 8.f) return false;
                        dl.AddRectFilled({chipX, chipY}, {chipX + wide, chipY + fine + 6.f}, color(blend(theme.panel, edge, .28f)), boardRounding);
                        dl.AddRect({chipX, chipY}, {chipX + wide, chipY + fine + 6.f}, color(blend(theme.panel, edge, .75f)), boardRounding);
                        put({chipX + 7.f, chipY + 2.f}, words, ink, fine);
                        chipX += wide + 5.f;
                        return true;
                    };
                    int hidden = others + static_cast<int>(big.size());
                    for (std::size_t n = 0; n < big.size() && n < 2; ++n) {
                        auto plain = *big[n];
                        plain.count = 1;
                        if (chip(style::label(plain), scoreGold, scoreGold)) --hidden;
                    }
                    if (goal) chip(style::label(*goal), blend(theme.accent, white, .6f), theme.accent);
                    if (hidden > 0) {
                        const auto more = "+" + std::to_string(hidden) + " more";
                        if (chipX + wordsWidth(more, fine) <= max.x - 6.f) put({chipX + 3.f, chipY + 2.f}, more, theme.secondary, fine);
                    }
                    ImGui::PopID();
                    y += rowHeight + rowGap;
                }
            } else if (records.top() > 0) {
                hint("From before shots were kept");
                std::vector<std::pair<int, std::string>> bests;
                for (const auto& [id, entry] : records.entries()) bests.emplace_back(entry.best, id);
                std::ranges::stable_sort(bests, [](const auto& a, const auto& b) { return a.first > b.first; });
                for (int i = 0; i < static_cast<int>(std::min(bests.size(), style::shotsKept)); ++i) {
                    const ImVec2 min{listLeft, y}, max{listLeft + listWidth, y + rowHeight};
                    dl.AddRectFilled(min, max, color(cardTint(theme, .14f)), boardRounding);
                    dl.AddRect(min, max, color(uiColor(training::board::divider)), boardRounding);
                    rank(min, i);
                    score(min, bests[static_cast<std::size_t>(i)].first);
                    const auto [setup, mirrored] = style::recordSetup(bests[static_cast<std::size_t>(i)].second);
                    put({min.x + 148.f, min.y + (rowHeight - body) * .5f}, setupOf(setup, mirrored), theme.text, body);
                    y += rowHeight + rowGap;
                }
            } else {
                put({listLeft, y + 4.f}, "Your five best goals are kept here.", theme.secondary, body, listWidth);
            }
            ImGui::SetCursorScreenPos(areaMin);
            ImGui::Dummy({areaSize.x, areaSize.y});

            // ---- How points work ----
            if (std::exchange(freestyleInfoOpen_, false)) ImGui::OpenPopup("How points work");
            if (ImGui::IsPopupOpen("How points work")) {
                ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
                ImGui::SetNextWindowSize({std::min(480.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
            }
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8.f, 4.f});
            if (ImGui::BeginPopupModal("How points work", nullptr,
                                       ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
                namespace pays = style::points;
                if (ImGui::IsWindowAppearing()) menu.sound = training::MenuSound::open;
                menu.openPopup(pointsInfoId, ImGui::GetID("###points_done"));
                menu.popupControls = true;
                menuHeading("How points work", 24.f / ImGui::GetFontSize(), theme.text, 30.f, headings);
                const auto number = [](int value) { return std::to_string(value); };
                const std::array<std::pair<const char*, std::string>, 15> rows{{
                    {"Flip or ceiling reset", number(pays::reset(1)) + ", then more each time"},
                    {"Named reset, like a Maktuf", "+" + number(pays::named)},
                    {"360 Maktuf", "+" + number(pays::spinning)},
                    {"Ceiling shot, on the goal", "The ceiling reset again"},
                    {"Musty / Reset musty", number(pays::musty) + " / " + number(pays::resetMusty)},
                    {"Pinch", number(pays::pinch)},
                    {"Double tap", number(pays::doubleTap)},
                    {"Pogo", number(pays::pogo)},
                    {"Backboard", number(pays::backboard)},
                    {"Reset flick", number(pays::flick)},
                    {"Goal, by speed", number(pays::slowGoal) + " to " + number(pays::speedPays.back())},
                    {"Target", number(pays::target)},
                    {"Never letting it bounce", number(pays::noBounce)},
                    {"Air hit / Air roll half turn", number(pays::airTouch) + " / " + number(pays::halfTurn)},
                    {"Air time, from 3 seconds", number(pays::airPay) + " and up"}}};
                auto& popup = *ImGui::GetWindowDrawList();
                const float across = ImGui::GetContentRegionAvail().x, tall = ImGui::GetFontSize() + 5.f;
                for (const auto& [name, points] : rows) {
                    const auto at = ImGui::GetCursorScreenPos();
                    popup.AddLine(at, {at.x + across, at.y}, color(uiColor(training::board::divider)));
                    popup.AddText({at.x, at.y + 3.f}, color(theme.secondary), name);
                    popup.AddText({at.x + across - ImGui::CalcTextSize(points.c_str()).x, at.y + 3.f}, color(theme.text), points.c_str());
                    ImGui::Dummy({across, tall});
                }
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + across);
                ImGui::TextWrapped("No goal, no score. Repeats pay more. Two bounces with no hit, or losing the ball, ends the go.");
                ImGui::PushStyleColor(ImGuiCol_Text, theme.secondary);
                ImGui::TextWrapped("In game, %s changes the setup and Mirror Shot flips it to the other side.",
                                   menu.controller() ? "left or right on the D-pad" : "the Left or Right key");
                ImGui::PopStyleColor();
                ImGui::PopTextWrapPos();
                ImGui::Dummy({0.f, 2.f});
                ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
                const bool done = menu.actionButton("Done", "points_done", {118.f, 36.f}, 14,
                                                    training::MenuSound::accept, true, 0.f, training::menuPlay);
                if (done || menu.input(training::menuBack) || (events & training::menuEscape) || clickedOutsideDialog()) {
                    ImGui::CloseCurrentPopup();
                    menu.dismissPopup = true;
                }
                menu.popupControls = false;
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar();
