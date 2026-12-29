// Render: the main window's footer buttons. Included by TrainingWindow.cpp.

        const auto footerY = [&](float height) { return footerTop + (footerHeight - height) * .5f; };
        // Freeplay stays one press away on Home and every page one level below it, including
        // while another drill is running. An active Ascend Freeplay keeps Resume instead.
        const float freePlayWidth = ImGui::CalcTextSize("Freeplay").x + (menu.controller() ? 54.f : 24.f);
        const bool showFreePlay = freePlayLevel() && progress.showFreePlay
            && !(progress.freePlayPaused && progress.ascendFreeplayActive);
        const auto freePlayButton = [&](float right) {
            constexpr float height = 36.f;
            ImGui::SetCursorScreenPos({right - freePlayWidth, footerY(height)});
            const bool pressed = menu.actionButton("Freeplay", "##freeplay", {freePlayWidth, height}, 3,
                                                   training::MenuSound::accept, false, menuFreePlayProgress_);
            freePlayOffered = true;
            if (pressed || (!menu.previousPopup && menu.input(training::menuFreePlay))) {
                restoreFreeplaySelection();
                request = Action::startFreeplayMode;
                open = false;
                menu.sound = training::MenuSound::accept;
            }
        };
        if (home && menuPage_ == MenuPage::home) {
            constexpr float buttonHeight = 36;
            const float padding = menu.controller() ? 54.f : 24.f;
            const float resumeSpace = progress.freePlayPaused ? 156.f : 0.f;
            const float freePlayLeft = footerRight - resumeSpace - (showFreePlay ? freePlayWidth : 0.f);
            const float y = footerY(buttonHeight);
            const float notesRight = footerLeft + (training::developerFeaturesEnabled() ? 110.f : 0.f);
            const bool showPlayOnline = progress.launcherFound && !progress.warmupActive;
            // As wide as its words need, and wider only while it has something longer to say.
            const bool shareHoldsOnline = settings.controllerButton != 1;
            const char* playOnlineText = [&] {
                const double sent = playOnlineHold_.sent;
                return !sent ? "Play Online" : playOnlineFailed_ ? "Launcher not found"
                    : ImGui::GetTime() < sent + 10. ? "Opening launcher..." : "Launcher didn't respond";
            }();
            const bool playOnlineGlyph = menu.controller() && shareHoldsOnline && !playOnlineHold_.sent;
            const float playOnlineWidth = std::ceil(ImGui::CalcTextSize(playOnlineText).x)
                + (playOnlineGlyph ? 54.f : 24.f);
            const float playOnlineLeft = notesRight + (notesRight > footerLeft ? ImGui::GetStyle().ItemSpacing.x : 0.f);
            const bool showUpdate = !progress.updateVersion.empty() && !progress.warmupActive;
            const auto updateLabel = [&]() -> std::string {
                const double now = ImGui::GetTime();
                if (updatePress_.sent) return updateFailed_ ? "Launcher not found" : now < updatePress_.sent + 60. ? "Updating..." : "Launcher didn't respond";
                return updatePress_.asked ? "Confirm: Rocket League will restart" : "Update to " + progress.updateVersion;
            };
            const float onlineRight = showPlayOnline ? playOnlineLeft + playOnlineWidth : notesRight;
            const float updateLeft = onlineRight + (onlineRight > footerLeft ? ImGui::GetStyle().ItemSpacing.x : 0.f);
            const float updateWidth = std::ceil(ImGui::CalcTextSize(updateLabel().c_str()).x) + 24.f;
            const float devToolsRight = showUpdate ? updateLeft + updateWidth : onlineRight;
            // With a mouse the playlist card already has its own heart, so this is for controllers.
            if (favoriteTarget && menu.controller()
                && freePlayLeft - padding - ImGui::CalcTextSize("Unfavorite").x >= devToolsRight + 12.f) {
                const char* label = (settings.favorites & *favoriteTarget) ? "Unfavorite" : "Favorite";
                const float favoriteWidth = ImGui::CalcTextSize("Unfavorite").x + padding;
                const float gap = showFreePlay ? ImGui::GetStyle().ItemSpacing.x : 0.f;
                ImGui::SetCursorScreenPos({freePlayLeft - gap - favoriteWidth, y});
                if (menu.actionButton(label, "##favorite_playlist", {favoriteWidth, buttonHeight}, 4,
                                      training::MenuSound::accept, false) || menu.input(training::menuFavorite)) {
                    settings.favorites ^= *favoriteTarget;
                    changed = true;
                    menu.sound = training::MenuSound::accept;
                }
            }
            if (showFreePlay) freePlayButton(footerRight - resumeSpace);
            ImGui::SetCursorScreenPos({footerLeft, y});
            if (!progress.warmupActive && training::developerFeaturesEnabled() && menu.button("Notes   [N]", {110, buttonHeight})) {
                ideasModalOpen_ = true;
                noteSavedThisOpen_ = false; // An unsaved draft stays in the box for next time.
            }
            if (showUpdate) {
                auto& press = updatePress_;
                const double now = ImGui::GetTime();
                if (press.frame != ImGui::GetFrameCount() - 1 || (press.asked && !press.sent && now > press.asked + 5.)) press = {};
                press.frame = ImGui::GetFrameCount();
                ImGui::SetCursorScreenPos({updateLeft, y});
                const auto label = updateLabel() + "###update_ascend";
                if (menu.button(label.c_str(), {updateWidth, buttonHeight}) && (!press.sent || updateFailed_ || now > press.sent + 60.)) {
                    if (press.asked && !press.sent) { press.sent = now; updateFailed_ = false; updateRequested_ = true; }
                    else press = {press.frame, now, 0};
                }
            }
            if (showPlayOnline) {
                constexpr const char* id = "###play_online";
                constexpr double holdSeconds = 1., replySeconds = 10.;
                auto& hold = playOnlineHold_;
                const double time = ImGui::GetTime();
                if (hold.frame != ImGui::GetFrameCount() - 1) {
                    hold = {};
                    playOnlineFailed_ = false;
                }
                hold.frame = ImGui::GetFrameCount();
                ImGui::SetCursorScreenPos({playOnlineLeft, y});
                // The pressed color is the Menu Color, which would hide the fill.
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
                menu.button(id, {playOnlineWidth, buttonHeight}, training::MenuSound::accept, false);
                ImGui::PopStyleColor();
                // Share holds it from anywhere on the page, unless Share already closes the menu.
                const bool share = shareHoldsOnline;
                const unsigned pad = padButtonsHeld_;
                const bool down = !menu.previousPopup && ((ImGui::IsItemActive() && ImGui::IsMouseDown(0))
                    || (share && (pad & XINPUT_GAMEPAD_BACK)));
                // The game closes within moments of a request, so still being here means nothing answered.
                const bool opening = hold.sent && !playOnlineFailed_ && time < hold.sent + replySeconds;
                if (!down) {
                    hold.started = 0;
                    hold.armed = !opening;
                } else if (hold.armed && !hold.started) {
                    hold.started = time;
                    hold.sent = 0;
                    playOnlineFailed_ = false;
                }
                float filled = hold.started ? static_cast<float>(std::min(1., (time - hold.started) / holdSeconds)) : opening ? 1.f : 0.f;
                if (hold.started && filled >= 1.f) {
                    hold = {hold.frame, false, 0, time};
                    playOnlineRequested_ = true;
                    menu.sound = training::MenuSound::accept;
                }
                const char* label = playOnlineText;
                const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                const auto extent = ImGui::CalcTextSize(label);
                constexpr int glyph = 1;
                const float glyphSpace = playOnlineGlyph ? 32.f : 0.f;
                const float textLeft = std::floor((min.x + max.x - extent.x + glyphSpace) * .5f);
                const auto paintLabel = [&](ImVec4 ink) {
                    auto lettering = theme;
                    lettering.text = ink;
                    if (glyphSpace) buttonGlyph(*ImGui::GetWindowDrawList(), {textLeft - 18.f, (min.y + max.y) * .5f}, glyph, lettering,
                                                playStation, nullptr, menu.buttonIcon(glyph));
                    ImGui::GetWindowDrawList()->AddText({textLeft, (min.y + max.y - extent.y) * .5f}, color(ink), label);
                };
                paintLabel(ImGui::GetStyleColorVec4(ImGuiCol_Text));
                if (filled > 0.f) {
                    // The fill passes under the label, which turns dark as it goes.
                    auto& draw = *ImGui::GetWindowDrawList();
                    draw.PushClipRect(min, {min.x + (max.x - min.x) * filled, max.y}, true);
                    draw.AddRectFilled(min, max, color(theme.accent), std::min(ImGui::GetStyle().FrameRounding, boardRounding));
                    paintLabel(selectedInk(theme));
                    draw.PopClipRect();
                }
            }
        }
        if (home && progress.warmupActive && progress.warmupNextLabel != "Finish" && !progress.warmupNextLabel.empty()) {
            ImGui::SetCursorScreenPos({footerLeft, footerY(38.f)});
            if (menu.button("Next Warmup Mode", {168.f, 38.f})) {
                request = Action::advanceWarmup;
                open = false;
            }
        }
        float arenaFavoriteWidth = 0.f;
        if ((freeplayPage || ringsPage || matchPage) && menu.controller() && arenaFavoriteTarget) {
            const auto& starred = ringsPage ? settings.ringsFavoriteArenas : settings.favoriteArenas;
            const bool pinned = std::ranges::find(starred, arenaFavoriteTarget->id) != starred.end();
            arenaFavoriteWidth = ImGui::CalcTextSize("Unfavorite").x + (menu.controller() ? 54.f : 24.f);
            ImGui::SetCursorScreenPos({footerRight - 144.f - arenaFavoriteWidth - 10.f, footerY(42.f)});
            if (menu.actionButton(pinned ? "Unfavorite" : "Favorite", "##favorite_arena",
                                  {arenaFavoriteWidth, 42.f}, 4, training::MenuSound::accept, false)
                || (!menu.previousPopup && menu.input(training::menuFavorite))) {
                changed |= toggleArenaFavorite(settings, ringsPage, pendingArenaPins_, arenaFavoriteTarget->id);
                menu.sound = training::MenuSound::accept;
            }
        }
        // On the Workshop page Favorite stars the picked map, once it is installed.
        if (const auto* own = workshopPage && menu.controller() ? workshop->onDisk(workshopSelected_) : nullptr) {
            const bool pinned = std::ranges::find(settings.workshopFavorites, own->id) != settings.workshopFavorites.end();
            arenaFavoriteWidth = ImGui::CalcTextSize("Unfavorite").x + 54.f;
            ImGui::SetCursorScreenPos({footerRight - 144.f - arenaFavoriteWidth - 10.f, footerY(42.f)});
            if (menu.actionButton(pinned ? "Unfavorite" : "Favorite", "##favorite_workshop", {arenaFavoriteWidth, 42.f}, 4,
                                  training::MenuSound::accept, false)
                || (!menu.previousPopup && menu.input(training::menuFavorite))) {
                if (!std::erase(settings.workshopFavorites, own->id) && settings.workshopFavorites.size() < 512)
                    settings.workshopFavorites.push_back(own->id);
                changed = true;
                menu.sound = training::MenuSound::accept;
            }
        }
        const bool emptyFilter = shooting && settings.filteredAerial() && (settings.aerialSetups == training::noAerialSetups
            || (aerialCatalog_ && std::ranges::none_of(aerialCatalog_->at(settings.tier), [&](const auto& shot) {
                return training::matchesAerialSetups(shot, settings.aerialSetups);
            })));
        bool primaryDrawn = false; // Play or Resume in the bottom-right corner.
        float primaryWidth = 144.f; // What it took, so the next button stays clear of it.
        if (shooting || defense || groundPage || flowPage || warmupPage || dailyPage || freeplayPage || ringsPage || matchPage || freestylePage || workshopPage || aimPage) {
            float footerCursorX = footerLeft;
            const auto advanceFooterLeft = [&] {
                footerCursorX = std::max(footerCursorX, ImGui::GetItemRectMax().x + 14.f);
            };
            if (aimPage && progress.aimActive) {
                ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                if (menu.button("End Run", {104, 36})) { request = Action::endRun; open = false; }
                advanceFooterLeft();
            }
            if (aimPage) {
                ImGui::SetCursorScreenPos({footerCursorX, footerY(24)});
                ImGui::TextColored(theme.secondary, "%s", settings.aim.mode == training::aim::timed
                    ? "Bonus targets pay triple. A miss resets your streak." : "A miss resets your streak.");
            }
            // Classic has no finish of its own, so this is how its summary is reached.
            if (ringsPage && progress.ringsActive && progress.applied.ringsOptions.mode == training::rings::Mode::classic) {
                ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                if (menu.button("End Run", {96, 36})) request = Action::endRun;
                advanceFooterLeft();
            }
            // Chase Your Best keeps its course until it is asked for a new one, and asks back first.
            if (!ringsPage || settings.ringsOptions.mode != training::rings::Mode::chase) newCourseAsked_.reset();
            else if (const auto key = ChaseSelection(settings, progress.applied, progress.ringsActive, arenas.get());
                     key && std::ranges::any_of(progress.chaseCourses, [&](const auto& course) { return course.first == *key; })) {
                const bool asking = newCourseAsked_ == key;
                ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                if (menu.button(asking ? "Confirm###new_course" : "New Course###new_course", {118, 36})) {
                    if (asking) request = Action::newRingsCourse;
                    newCourseAsked_ = asking ? std::nullopt : key;
                }
                advanceFooterLeft();
                if (newCourseAsked_) {
                    ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("This clears the course and your best run on it.");
                    advanceFooterLeft();
                }
            } else newCourseAsked_.reset();
            if ((shooting || defense || groundPage || flowPage || dailyPage) && progress.canFlag) {
                ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                if (shooting && active && progress.applied.mode == 0) {
                    if (menu.button("End Run", {96, 36})) {
                        request = Action::endRun;
                    }
                    advanceFooterLeft();
                }
                if (std::chrono::steady_clock::now() < progress.flagNoticeUntil && !progress.flagNotice.empty()) {
                    ImGui::SetCursorScreenPos({footerCursorX, footerY(36)});
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(theme.accent, "%s", progress.flagNotice.c_str());
                    advanceFooterLeft();
                }
            }
            const bool resumeFreeplay = freeplayPage && progress.ascendFreeplayActive
                && training::freeplay::resumesSession(
                    {progress.applied.freeplayOptions, progress.applied.freeplayRandomFavorite},
                    {settings.freeplayOptions, settings.freeplayRandomFavorite},
                    settings.freeplayArena == progress.applied.freeplayArena);
            const bool resumeRings = ringsPage && progress.ringsActive && training::rings::sameRun(settings.ringsOptions, progress.applied.ringsOptions)
                && settings.ringsRandomFavorite == progress.applied.ringsRandomFavorite
                && (settings.ringsRandomFavorite || settings.ringsArena == progress.applied.ringsArena);
            // Workshop: the one button gets the picked map, stops that, or plays it.
            namespace ws = ascend::workshop;
            const auto* picked = workshopPage ? workshop->find(workshopSelected_) : nullptr;
            const bool transferring = workshop->transfer != ws::Transfer::none && workshop->transfer != ws::Transfer::failed;
            const bool pickedTransfer = picked && transferring && workshop->transferId == picked->id;
            if (transferring && workshopPage && !pickedTransfer) {
                const auto* other = workshop->find(workshop->transferId);
                const int percent = workshop->size ? static_cast<int>(workshop->done * 100 / workshop->size) : 0;
                const auto words = "Downloading " + (other ? other->name : std::string("a map")) + "  " + std::to_string(percent) + "%";
                paintClipped(*ImGui::GetWindowDrawList(), {footerCursorX, footerY(42) + 21.f - ImGui::GetFontSize() * .5f},
                             footerRight - 160.f - arenaFavoriteWidth - 14.f, words, theme.secondary);
            }
            const auto* action = warmupIntro ? nullptr
                : workshopPage ? (!picked ? nullptr : pickedTransfer ? "Cancel" : picked->installed
                    ? (progress.workshopMap == picked->id && !progress.warmupActive ? "Resume" : "Play")
                    : workshop->transfer == ws::Transfer::failed && workshop->transferId == picked->id ? "Try Again" : "Download")
                : aimPage ? (progress.aimActive && progress.applied.aim == settings.aim ? "Resume" : "Play")
                : resumeRings ? "Resume"
                : freestylePage && progress.freestyleActive ? "Resume"
                : ringsPage || matchPage || freestylePage ? "Play"
                : resumeFreeplay ? "Resume"
                : defense ? (settings.defenseMode ? "Play Live" : "Start Drill")
                : (groundPage || flowPage || warmupBuilder || dailyPage || freeplayPage) ? "Play" : startLabel();
            const bool editingWarmup = warmupEditingSlot_ >= 0
                && static_cast<std::size_t>(warmupEditingSlot_) < settings.warmupRoutines.size();
            const bool showWarmupSave = warmupBuilder && (editingWarmup || settings.warmupRoutines.size() < 24);
            if (showWarmupSave) {
                ImGui::SetCursorScreenPos({footerRight - 296.f, footerY(42)});
                if (menu.actionButton("Save Routine", "##warmup_save", {140.f, 42.f}, 2,
                                      training::MenuSound::accept, false) || menu.input(training::menuStart)) {
                    warmupDraftName_ = editingWarmup ? settings.warmupRoutines[warmupEditingSlot_].name : std::string{};
                    warmupSavePopupOpen_ = true;
                    menu.sound = training::MenuSound::open;
                }
            }
            // The bots know the standard field only.
            const bool oddMap = matchPage && !settings.botMatchRandomFavorite && arenas
                && std::ranges::any_of(*arenas, [&](const auto& arena) { return arena.id == settings.botMatchArena && !arena.regular; });
            const bool ready = !oddMap && !emptyFilter && (!warmupBuilder || hasPlayableWarmup(settings.warmupBlocks))
                && (!workshopPage || pickedTransfer || (picked && picked->installed) || !transferring);
            const float rightReserved = (action ? 160.f : 0.f) + arenaFavoriteWidth
                + (showFreePlay ? freePlayWidth + 12.f : 0.f) + (showWarmupSave ? 152.f : 0.f);
            if (action) {
                if (!ready) {
                    if (!workshopPage) {
                    const float statusRight = footerRight - rightReserved;
                    if (statusRight > footerCursorX + 40.f) {
                        ImGui::SetCursorScreenPos({footerCursorX, footerY(42) + 12.f});
                        ImGui::PushTextWrapPos(statusRight - ImGui::GetWindowPos().x);
                        ImGui::TextDisabled("%s", oddMap ? "Choose a standard map to play." : emptyFilter ? "Select a setup to play."
                            : !workshopReady(settings.warmupBlocks) ? "Choose a workshop map to play." : "Set a duration to play.");
                        ImGui::PopTextWrapPos();
                    }
                    }
                    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .45f);
                    ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
                }
                ImGui::SetCursorScreenPos({footerRight - 144, footerY(42)});
                const bool playPressed = playButton(menu, action, theme) || std::exchange(workshopConfirmed_, false);
                primaryDrawn = true;
                if (!ready) { ImGui::PopItemFlag(); ImGui::PopStyleVar(); }
                if (playPressed && ready && workshopPage && !picked->installed) {
                    if (pickedTransfer) workshopMaps_->cancel();
                    else workshopMaps_->download(picked->id);
                } else if (playPressed && ready) {
                    if (workshopPage) {
                        settings.workshopMap = picked->id;
                        changed = true;
                        request = Action::startWorkshop;
                    }
                    else if (defense) request = Action::startDefense;
                    else if (groundPage) request = Action::startGroundGame;
                    else if (flowPage) request = Action::startMatchFlow;
                    else if (warmupPage) {
                        if (editingWarmup && settings.warmupBlocks == settings.warmupRoutines[warmupEditingSlot_].blocks) {
                            settings.lastWarmupRoutine = warmupEditingSlot_;
                            changed = true;
                        }
                        request = Action::startWarmup;
                    }
                    else if (freeplayPage) request = Action::startFreeplayMode;
                    else if (ringsPage) request = Action::startRings;
                    else if (matchPage) request = Action::startBotMatch;
                    else if (aimPage) request = Action::startAim;
                    else if (freestylePage) request = Action::startFreestyle;
                    else if (dailyPage) request = Action::startDaily;
                    else request = Action::start;
                    open = false;
                }
            }
            if (defense && footerRight - rightReserved - footerCursorX > 455.f) {
                auto& keys = *ImGui::GetWindowDrawList();
                const float mid = footerY(42) + 21.f;
                float at = footerCursorX;
                for (const auto& [button, label] : {std::pair{7, "Previous"}, std::pair{8, "Next"}}) {
                    if (!settings.defenseMode && button == 7) continue;
                    if (auto icon = menu.buttonIcon(button)) {
                        buttonGlyph(keys, {at+17.f, mid}, button, theme, menu.playStation(), nullptr, icon);
                        at += 40.f;
                    }
                    keys.AddText({at, mid - ImGui::GetFontSize() * .5f}, color(theme.text), label);
                    at += ImGui::CalcTextSize(label).x + 20.f;
                }
                keys.AddText({at, mid - ImGui::GetFontSize() * .5f}, color(theme.secondary), settings.defenseMode ? "Reset retries this shot" : "Reset on first attempt only");
            }
            // Which setup Freestyle starts on, with its best score.
            if (freestylePage) {
                namespace style = ascend::freestyle;
                const std::size_t start = style::setupById(settings.freestyleSetup);
                const float middle = footerY(42) + 21.f, text = ImGui::GetFontSize();
                auto& draw = *ImGui::GetWindowDrawList();
                draw.AddText({footerCursorX, std::floor(middle - text * .5f)}, color(theme.secondary), "Start on");
                float x = footerCursorX + ImGui::CalcTextSize("Start on").x + 12.f;
                const auto step = [&](const char* id, bool forward) {
                    ImGui::SetCursorScreenPos({x, footerY(42)});
                    if (menu.button(id, {38.f, 42.f})) {
                        settings.freestyleSetup = style::setupPicks[style::neighbor(start, forward)].id;
                        changed = true;
                    }
                    const float tip = forward ? 4.f : -4.f;
                    const ImVec2 chevron[]{{x + 19.f - tip, middle - 7.f}, {x + 19.f + tip, middle}, {x + 19.f - tip, middle + 7.f}};
                    draw.AddPolyline(chevron, 3, color(theme.text), false, 2.4f);
                    x += 38.f;
                };
                step("###freestyle_previous", false);
                constexpr float nameWidth = 92.f;
                const char* name = style::setupPicks[start].name;
                draw.AddRectFilled({x, footerY(42)}, {x + nameWidth, footerY(42) + 42.f}, color(cardTint(theme, .16f)));
                draw.AddText({std::floor(x + (nameWidth - ImGui::CalcTextSize(name).x) * .5f), std::floor(middle - text * .5f)},
                             color(theme.text), name);
                x += nameWidth;
                step("###freestyle_next", true);
                // Only something the game has to say goes beside it, such as why a start failed.
                const float right = footerRight - rightReserved;
                const std::string_view message = progress.message;
                if (right > x + 110.f && !active && !message.empty() && message != "Choose a playlist and press Play.") {
                    const float room = right - x - 28.f;
                    const auto extent = ImGui::GetFont()->CalcTextSizeA(text * .84f, FLT_MAX, room, progress.message);
                    draw.AddText(ImGui::GetFont(), text * .84f, {x + 14.f, std::floor(middle - extent.y * .5f)},
                                 color(theme.secondary), progress.message, nullptr, room);
                }
            }
            if ((shooting || freeplayPage || ringsPage || matchPage) && !active && !progress.canFlag && (!action || ready)) {
                const float messageRight = footerRight - rightReserved;
                if (messageRight > footerCursorX + 40.f) {
                    ImGui::SetCursorScreenPos({footerCursorX, footerY(42) + 6});
                    ImGui::PushTextWrapPos(messageRight - ImGui::GetWindowPos().x);
                    if (phase != training::Phase::complete && std::string_view(progress.message) != "Choose a playlist and press Play.")
                        ImGui::TextWrapped("%s", progress.message);
                    ImGui::PopTextWrapPos();
                }
            }
        }
        if (home && progress.freePlayPaused) {
            ImGui::SetCursorScreenPos({footerRight - 144, footerY(42)});
            if (playButton(menu, "Resume", theme)) {
                request = Action::resume;
                open = false;
            }
        }
        if (menuPage_ == MenuPage::benchmark) {
#include "BenchmarkFooter.inl"
        }
        if (menuPage_ == MenuPage::lab) {
#include "MechanicsLabFooter.inl"
        }
        if (showFreePlay && menuPage_ != MenuPage::home)
            freePlayButton(footerRight - (primaryDrawn ? primaryWidth + 12.f : 0.f));
