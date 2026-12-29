        // The Replays tab, over a made-up replay folder.
        if (training::developerFeaturesEnabled()) {
            const auto root = std::filesystem::temp_directory_path() / ("ascend-replay-review-" + std::to_string(GetCurrentProcessId())); // Two builds may run this at once.
            std::filesystem::remove_all(root);
            const auto game = root / "TAGame", data = root / "data";
            std::filesystem::create_directories(game / "DemosEpic");
            std::filesystem::create_directories(data / "AscendArenaArtwork");
            std::error_code ignored;
            const std::array maps{"woods_p", "eurostadium_p", "stadium_p", "neotokyo_standard_p", "cs_p"};
            const wchar_t* installed = _wgetenv(L"APPDATA");
            for (const auto* map : maps)
                if (installed)
                    std::filesystem::copy_file(std::filesystem::path(installed) / "bakkesmod/bakkesmod/data/AscendArenaPreviews" / (std::string{map} + ".png"),
                        data / "AscendArenaArtwork" / (std::string{map} + ".png"), ignored);
            std::ofstream log(data / "Ascend-match-log.txt");
            for (int i = 0; i < 24; ++i) {
                fixtures::File file;
                const int day = 21 - (i / 3) * 2 - (i > 14 ? 1 : 0);
                char date[32];
                std::snprintf(date, sizeof(date), "2026-12-%02d %02d-%02d-00", day, 21 - i % 3, 10 + i);
                file.date = date;
                file.id = "R" + std::to_string(i);
                file.guid = "G" + std::to_string(i);
                file.map = maps[static_cast<std::size_t>(i) % maps.size()];
                file.teamSize = i % 5 == 4 ? 3 : 2;
                file.blue = (i * 7) % 6;
                file.orange = file.blue + (i % 3 == 0 ? -1 : 1);
                if (file.orange < 0) file.orange = 0;
                if (i == 3) file.name = "the double tap";
                if (i == 0) { // As crowded as a real one.
                    file.goals = {980, 1500, 1870, 3300, 3560, 4050, 5970, 6700, 7300, 8650}; // The last two saves stack on goals.
                    file.marks = {{"Team1Save", 2900}, {"Team1Save", 4720}, {"Team0Save", 5420}, {"Team1Save", 6720}};
                    file.players[2].saves = 3;
                }
                if (i == 1) file.name = "2025-08-18.18.26 Player Ranked Doubles Loss";
                std::ofstream(game / "DemosEpic" / (file.id + ".replay"), std::ios::binary) << file.bytes();
                if (day >= 19) log << ascend::replays::formatMatch({20260000 + 1200 + day, 600 + i, 11, i % 3 == 0 ? 1 : -1,
                    i % 3 == 0 ? 9.f : -8.f, file.guid, i % 4 == 2 ? 0 : 13 + i % 7}) << '\n'; // Ranks, one in four unknown.
            }
            log.close();
            const auto previousSettings = plugin.settingsPath_;
            plugin.settingsPath_ = data / "settings.txt";
            plugin.arenaTextures_.clear();
            replayFolderForReview = game;
            plugin.replays_ = std::make_unique<ascend::replays::Service>(game, data, std::chrono::seconds(60));
            plugin.menuPage_ = AscendTraining::MenuPage::replays;
            plugin.menuUsingController_ = false;
            io.MousePos = {-1.f, -1.f};
            const auto settle = [&] {
                renderFrames(2);
                for (int i = 0; i < 500 && plugin.replays_->scanning(); ++i) Sleep(10);
                renderFrames(3);
            };
            settle();
            ok &= check(plugin.replays_->library()->replays.size() == 24, "The Replays tab reads the folder.");
            ok &= check(plugin.replayView_.selected == "R0", "The newest replay is selected on arrival.");
            dumpShot("50_replays.png");
            {
                // Every mark can be pointed at and picked, however close together they are.
                std::set<int> picked;
                std::set<ImGuiID> pointed;
                const ImVec2 rest = io.MousePos;
                ImVec2 line{};
                for (int i = 0; i < 200 && !plugin.replays_->details(game / "DemosEpic" / "R0.replay"); ++i) Sleep(10); // Read in the background.
                renderFrames(2);
                ok &= check(plugin.replayView_.goal == -1, "Nothing on the timeline is picked until the player picks it.");
                renderFrames(2);
                const auto items = plugin.menuFocus_.items; // Every frame writes it again.
                for (const auto& item : items)
                    if (item.column == 2 && item.bottom - item.top > 20.f && item.right - item.left < 25.f)
                        if (!pointed.contains(item.id)) {
                            pointed.insert(item.id);
                            line = {(item.left + item.right) * .5f, (item.top + item.bottom) * .5f};
                            io.MousePos = line;
                            renderFrames(2);
                            io.MouseDown[0] = true;
                            renderFrames(2);
                            io.MouseDown[0] = false;
                            renderFrames(2);
                            picked.insert(plugin.replayView_.goal);
                        }
                ok &= check(pointed.size() == 14 && picked.size() == 14, "Every goal and save on the timeline can be clicked.");
                plugin.replayView_.goal = 8;
                io.MousePos = {line.x - 150.f, line.y};
                renderFrames(3);
                dumpShot("65_replays_mark_hover.png");
                io.MousePos = rest;
                {
                    // The size it has in a 1920 x 1080 game.
                    const auto* window = ImGui::FindWindowByName("Ascend###rl_power_shots_v4");
                    const auto position = window->Pos, size = window->SizeFull;
                    const auto screen = io.DisplaySize;
                    io.DisplaySize = {1920.f, 1080.f};
                    ImGui::SetWindowPos("Ascend###rl_power_shots_v4", {381.f, 128.f}, ImGuiCond_Always);
                    ImGui::SetWindowSize("Ascend###rl_power_shots_v4", {1158.f, 824.f}, ImGuiCond_Always);
                    renderFrames(3);
                    std::vector<std::uint8_t> img;
                    rasterizeImGui(ImGui::GetDrawData(), 1920, 1080, img);
                    ok &= check(savePng(outDir / "66_replays_full_size.png", 1920, 1080, img), "Failed to save the full-size Replays page.");
                    io.DisplaySize = screen;
                    ImGui::SetWindowPos("Ascend###rl_power_shots_v4", position, ImGuiCond_Always);
                    ImGui::SetWindowSize("Ascend###rl_power_shots_v4", size, ImGuiCond_Always);
                    renderFrames(3);
                }
                plugin.replayView_.goal = -1;
            }
            // Clicks in the middle of the nth control that passes, counted top to bottom.
            const auto clickItem = [&](const auto& wanted, std::size_t nth) {
                std::vector<training::MenuItem> found;
                for (const auto& item : plugin.menuFocus_.items)
                    if (wanted(item)) found.push_back(item);
                std::ranges::sort(found, {}, [](const training::MenuItem& item) { return item.top * 10000.f + item.left; });
                if (nth >= found.size()) return false;
                io.MousePos = {(found[nth].left + found[nth].right) * .5f, (found[nth].top + found[nth].bottom) * .5f};
                renderFrames(2);
                io.MouseDown[0] = true;
                renderFrames(2);
                io.MouseDown[0] = false;
                renderFrames(3);
                return true;
            };
            // The filters' controls are the only ones of their height outside the lists: the first row, then the second.
            const auto filterControl = [](const training::MenuItem& item) {
                return !item.popup && item.column == 0 && std::abs(item.bottom - item.top - 28.f) < .5f;
            };
            const auto inMenu = [](const training::MenuItem& item) { return item.popup; };
            plugin.replayView_.filtersOpen = true;
            renderFrames(3);
            dumpShot("59_replays_filters.png");
            ok &= check(clickItem(filterControl, 2) && plugin.menuFocus_.popup, "The date filter opens a menu.");
            dumpShot("70_replays_date_menu.png");
            ok &= check(clickItem(inMenu, 4) && plugin.replayView_.pickingRange && plugin.menuFocus_.popup,
                        "Custom range turns the menu into a calendar.");
            {
                const auto day = [](const training::MenuItem& item) { return item.popup && item.bottom - item.top < 36.f && item.right - item.left < 45.f; };
                ok &= check(clickItem(day, 9), "A first day can be picked.");
                dumpShot("71_replays_date_range.png");
                ok &= check(clickItem(day, 2) && !plugin.menuFocus_.popup && plugin.replayView_.datePreset == 4
                            && plugin.replayView_.filter.from < plugin.replayView_.filter.to,
                            "The second day sets the range, in either order, and closes the menu.");
                plugin.replayView_.filter = {};
                plugin.replayView_.datePreset = 0;
                renderFrames(3);
                ok &= check(clickItem(filterControl, 2), "The date menu opens again.");
                plugin.menuPadEvents_ = training::menuEscape;
                renderFrames(3);
                ok &= check(!plugin.menuFocus_.popup && plugin.replayView_.filtersOpen, "Escape closes only the date menu.");
                ok &= check(clickItem(filterControl, 0) && plugin.menuFocus_.popup, "The mode filter opens a menu.");
                dumpShot("69_replays_mode_menu.png");
                ok &= check(clickItem(inMenu, 2) && !plugin.menuFocus_.popup && plugin.replayView_.filter.mode == 2,
                            "Picking a mode closes the menu.");
                ok &= check(clickItem(filterControl, 6) && plugin.replayView_.filter.mode == 0, "Clear filters puts the mode back.");
                io.MousePos = {-1.f, -1.f};
            }
            plugin.replayView_.filtersOpen = false;
            plugin.replayView_.filter.mode = 2;
            plugin.replayView_.filter.from = plugin.replayView_.filter.to = 20261221;
            plugin.replayView_.datePreset = 4;
            renderFrames(3);
            dumpShot("60_replays_filtered.png");
            plugin.replayView_.filter = {};
            plugin.replayView_.datePreset = 0;
            plugin.replayView_.goal = 1;
            plugin.replayView_.selected = "R3";
            renderFrames(3);
            dumpShot("51_replays_goal.png");
            plugin.replayView_.renaming = plugin.replayView_.focusRename = true;
            renderFrames(3);
            dumpShot("52_replays_rename.png");
            plugin.replayView_.renaming = false;
            renderFrames(2);
            const auto library = plugin.replays_->library();
            plugin.replays_->remove(library->replays.front());
            renderFrames(3);
            dumpShot("53_replays_undo.png");
            plugin.replays_->undoRemove();
            plugin.replayView_.calendar = true;
            plugin.replayView_.month = 202612;
            renderFrames(3);
            dumpShot("54_replays_calendar.png");
            {
                // The row above the month: the way out, the month's arrows and the four modes.
                const auto chips = [](const training::MenuItem& item) {
                    return !item.popup && item.column == 0 && std::abs(item.right - item.left - 104.f) < .5f;
                };
                ok &= check(clickItem(chips, 2) && plugin.replayView_.calendarMode == 2, "The calendar filters by mode.");
                dumpShot("54_replays_calendar_doubles.png");
                const auto thisMonth = [](const training::MenuItem& item) {
                    return !item.popup && item.column == 0 && std::abs(item.right - item.left - 50.f) < .5f;
                };
                const std::time_t clockNow = std::time(nullptr);
                std::tm local{};
                localtime_s(&local, &clockNow);
                plugin.replayView_.month = 202301;
                renderFrames(3);
                ok &= check(clickItem(thisMonth, 0) && plugin.replayView_.month == (local.tm_year + 1900) * 100 + local.tm_mon + 1,
                            "The month icon goes back to this month.");
                const auto monthName = [](const training::MenuItem& item) {
                    return !item.popup && item.column == 0 && std::abs(item.right - item.left - 170.f) < .5f;
                };
                const auto monthTile = [](const training::MenuItem& item) {
                    return item.popup && std::abs(item.right - item.left - 88.f) < .5f;
                };
                plugin.replayView_.month = 202612;
                renderFrames(3);
                ok &= check(clickItem(monthName, 0) && plugin.menuFocus_.popup, "The month's name opens the months.");
                renderFrames(3);
                dumpShot("54_replays_calendar_months.png");
                ok &= check(clickItem(monthTile, 10) && plugin.replayView_.month == 202611 && !plugin.menuFocus_.popup,
                            "Picking a month shows it and closes the months.");
                const auto close = [](const training::MenuItem& item) {
                    return !item.popup && item.column == 0 && std::abs(item.right - item.left - 240.f) < .5f;
                };
                ok &= check(clickItem(close, 0) && !plugin.replayView_.calendar, "Close Calendar returns to the list.");
                plugin.replayView_.calendarMode = 0;
                plugin.replayView_.calendar = true;
                renderFrames(3);
            }
            plugin.replayView_.calendar = false;
            plugin.replayView_.section = 1;
            renderFrames(3);
            dumpShot("55_replays_pro_key.png");
            plugin.replays_->setApiKey("not-a-real-key");
            ascend::replays::ProState pro;
            pro.searched = true;
            for (int i = 0; i < 9; ++i) {
                ascend::replays::ProReplay replay;
                replay.id = "pro" + std::to_string(i);
                replay.title = i % 3 ? "2026-12-13.21.34 someone Ranked Doubles Win" : "RLCS Grand Final G" + std::to_string(i + 1);
                replay.map = maps[static_cast<std::size_t>(i) % maps.size()];
                replay.playlist = "ranked-doubles";
                replay.date = 20261214 - i;
                replay.blueGoals = 3;
                replay.orangeGoals = i % 2 ? 2 : 4;
                replay.seconds = 344;
                replay.stats = i == 0;
                replay.rank = i == 4 ? 0 : 15 + i;
                replay.players = {{"some other tag", 0, 512, 2, 1, 1, 4, std::string{ascend::replays::pros[0].account}}, {"\xC4\xA6" "elper", 0, 300, 1, 0, 2, 3, "epic:a"},
                    {"smurfing", 1, 410, 1, 1, 0, 2, std::string{ascend::replays::pros[2].account}}, {"Rival Two", 1, 280, 1, 0, 1, 2, "epic:c"}};
                if (i == 2) replay.orange = "TEAM FALCONS", replay.players[2].account = "epic:b";
                pro.replays.push_back(std::move(replay));
            }
            {
                auto nobody = pro.replays.front();
                nobody.id = "nobody";
                nobody.date = 20261220;
                for (auto& player : nobody.players) player.account = "epic:" + player.name, player.pro = false;
                pro.replays.insert(pro.replays.begin(), std::move(nobody));
            }
            pro.listed = true;
            plugin.replayView_.proSelected = "nobody";
            plugin.replays_->showPro(pro);
            renderFrames(3);
            dumpShot("58_replays_pro.png");
            ok &= check(plugin.replayView_.proSelected == "pro0", "With nothing picked, only the listed pros' matches show.");
            {
                // The fullest scoreboard: four a side, long names, and only the scores in so far.
                auto full = pro;
                auto& replay = full.replays.at(1);
                replay.blue = "TEAM WITH A VERY LONG NAME ESPORTS CLUB";
                replay.stats = false;
                replay.players.clear();
                for (int i = 0; i < 8; ++i)
                    replay.players.push_back({i ? "Player " + std::to_string(i) : "WWWWWWWWWWWWWWWWWWWWWWWW", i / 4, 1200 - 137 * i});
                replay.players.back().account = ascend::replays::pros[1].account; // A listed pro, so the feed keeps it.
                plugin.replays_->showPro(full);
                renderFrames(3);
                dumpShot("81_replays_pro_scoreboard_full.png");
                plugin.replays_->showPro(pro);
                renderFrames(2);
            }
            pro.listed = false;
            pro.replays.erase(pro.replays.begin());
            pro.busy = true;
            plugin.replays_->showPro(pro);
            renderFrames(3);
            dumpShot("67_replays_loading.png");
            pro.more = true;
            plugin.replays_->showPro(pro);
            renderFrames(3);
            for (auto* window : GImGui->Windows)
                if (std::string_view{window->Name}.find("##pro_list") != std::string_view::npos) window->Scroll.y = window->ScrollMax.y;
            renderFrames(1);
            dumpShot("68_replays_loading_more.png");
            pro.busy = pro.more = false;
            pro.accounts = {std::string{ascend::replays::pros[0].account}};
            plugin.replayView_.proAccounts = pro.accounts;
            plugin.replays_->showPro(pro);
            renderFrames(3);
            dumpShot("62_replays_pro_chosen.png");
            plugin.replays_->toggleProFavorite(pro.replays[2]);
            plugin.replayView_.proShow = 1;
            renderFrames(3);
            dumpShot("72_replays_pro_favorites.png");
            ok &= check(plugin.replays_->proFavorites()->size() == 1 && plugin.replayView_.proSelected == pro.replays[2].id,
                        "Favorites lists the starred pro replay.");
            plugin.replayView_.proShow = 0;
            pro.badKey = true;
            pro.error = "ballchasing.com doesn't recognize that upload token.";
            plugin.replays_->showPro(pro);
            renderFrames(3);
            dumpShot("73_replays_pro_token.png");
            pro.badKey = false;
            pro.error.clear();
            plugin.replays_->showPro(pro);
            plugin.menuUsingController_ = true;
            plugin.menuFocus_ = {};
            plugin.replayView_.filtersOpen = true;
            renderFrames(3);
            {
                // Pros is the first control of the filters.
                float top = 1e9f, left = 1e9f;
                std::uint32_t pick = 0;
                for (const auto& item : plugin.menuFocus_.items)
                    if (filterControl(item) && (item.top < top - 1.f || (item.top < top + 1.f && item.left < left)))
                        top = item.top, left = item.left, pick = item.id;
                plugin.menuFocus_.id = pick;
            }
            renderFrames(2);
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(4);
            ok &= check(plugin.menuFocus_.popup, "Accept on Pros opens the pros menu.");
            dumpShot("63_replays_pros_menu.png");
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(3);
            plugin.menuUsingController_ = false;
            plugin.replayView_.filtersOpen = true;
            renderFrames(3);
            dumpShot("61_replays_pro_filters.png");
            {
                pro.busy = true; // So picking one asks ballchasing.com for nothing.
                plugin.replays_->showPro(pro);
                renderFrames(2);
                ok &= check(clickItem(filterControl, 1) && plugin.menuFocus_.popup, "The rank filter opens a menu.");
                ok &= check(std::ranges::count_if(plugin.menuFocus_.items, inMenu) == 23, "It offers every tier, and any.");
                dumpShot("79_replays_pro_ranks.png");
                // Any, then the tiers from Bronze I.
                ok &= check(clickItem(inMenu, 17) && !plugin.menuFocus_.popup && plugin.replayView_.proRank == 17,
                            "Picking a tier closes the menu.");
                dumpShot("80_replays_pro_rank_picked.png");
                plugin.replayView_.proRank = 0;
                plugin.replayView_.requery = false;
                ok &= check(clickItem(filterControl, 2) && plugin.menuFocus_.popup, "The type filter opens a menu.");
                dumpShot("74_replays_pro_kinds.png");
                ok &= check(clickItem(inMenu, 1) && !plugin.menuFocus_.popup && plugin.replayView_.proKind == 1,
                            "Picking a type closes the menu.");
                dumpShot("75_replays_pro_rlcs.png");
                plugin.replayView_.proKind = 0;
                pro.busy = false;
                plugin.replayView_.requery = false;
                plugin.replays_->showPro(pro);
                io.MousePos = {-1.f, -1.f};
                renderFrames(2); // The mouse leaving counts as moving it, which must not happen once the pad takes over.
            }
            plugin.replayView_.filtersOpen = false;
            plugin.replayView_.section = 0;
            plugin.menuUsingController_ = true;
            plugin.menuFocus_ = {};
            renderFrames(3);
            dumpShot("56_replays_controller.png");
            for (int i = 0; i < 20; ++i) {
                plugin.menuPadEvents_ = training::menuDown;
                renderFrames(2);
            }
            ok &= check(plugin.menuFocus_.id != 0, "Controller focus survives a long walk down.");
            dumpShot("57_replays_controller_down.png");
            // Accept on a row moves to its goals, accept there plays from ten seconds before the goal, and Back returns.
            plugin.replayView_.toList = true;
            renderFrames(3);
            plugin.menuPadEvents_ = training::menuRight;
            renderFrames(3);
            plugin.menuPadEvents_ = training::menuMaps;
            renderFrames(3);
            ok &= check(!plugin.replayView_.inDetails, "Moving right from a replay stays on the list.");
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(4);
            ok &= check(plugin.replayView_.inDetails, "Accept on a replay moves to its details.");
            ok &= check(plugin.replayView_.goal == -1 && replayTimeForReview < 0.f,
                        "Entering the details picks no mark and starts nothing.");
            dumpShot("64_replays_controller_details.png");
            plugin.menuPadEvents_ = training::menuBack;
            renderFrames(4);
            ok &= check(!plugin.replayView_.inDetails && plugin.menuPage_ == AscendTraining::MenuPage::replays,
                        "Back returns to the list of replays.");
            {
                const auto press = [&](unsigned events) {
                    plugin.menuPadEvents_ = events;
                    renderFrames(3);
                };
                const auto first = plugin.replayView_.selected;
                // The long walk left the pad on the last replay.
                press(training::menuDown);
                ok &= check(plugin.replayView_.selected == first, "Down on the last replay stays there.");
                press(training::menuUp);
                ok &= check(plugin.replayView_.selected != first, "The panel follows the controller up the list.");
                press(training::menuDown);
                ok &= check(plugin.replayView_.selected == first, "And back down.");
                press(training::menuAccept);
                const auto focusWidth = [&] {
                    for (const auto& item : plugin.menuFocus_.items)
                        if (item.id == plugin.menuFocus_.id) return item.right - item.left;
                    return 0.f;
                };
                ok &= check(plugin.replayView_.inDetails && focusWidth() > 250.f, "Accept on a replay lands on Watch.");
                press(training::menuLeft);
                press(training::menuMaps);
                ok &= check(plugin.replayView_.inDetails, "Left and Square don't leave the details.");
                for (int i = 0; i < 6; ++i) press(training::menuDown);
                ok &= check(plugin.replayView_.inDetails, "Walking down in the details stays in them.");
                press(training::menuUp);
                press(training::menuUp); // Whichever end the walk left it, this reaches the top row.
                press(training::menuUp);
                press(training::menuDown);
                press(training::menuRight);
                press(training::menuRight);
                ok &= check(plugin.replayView_.goal == 1, "Right steps through the timeline.");
                press(training::menuLeft);
                ok &= check(plugin.replayView_.goal == 0, "Left steps back.");
                dumpShot("76_replays_controller_timeline.png");
                replayTimeForReview = -1.f;
                press(training::menuAccept);
                ok &= check(replayTimeForReview >= 0.f, "Accept on the timeline watches the picked moment.");
                press(training::menuLeft);
                ok &= check(plugin.replayView_.goal == -1 && plugin.replayView_.inDetails, "Left past the first moment picks none.");
                press(training::menuBack);
                ok &= check(!plugin.replayView_.inDetails && plugin.replayView_.selected == first, "Back returns to the same replay.");
                replayTimeForReview = -1.f;
            }
            {
                // A replay shows its timeline once it is downloaded.
                plugin.menuUsingController_ = false;
                plugin.replayView_.section = 1;
                plugin.replayView_.proAccounts.clear();
                plugin.replayView_.proSelected = "pro0";
                pro.accounts.clear();
                plugin.replays_->showPro(pro);
                renderFrames(3);
                dumpShot("77_replays_download.png");
                // Watch on one that isn't here yet plays it as soon as it arrives.
                const auto press = [&](unsigned events) {
                    plugin.menuPadEvents_ = events;
                    renderFrames(3);
                };
                replayTimeForReview = -1.f;
                plugin.menuUsingController_ = true;
                plugin.menuFocus_ = {};
                plugin.replayView_.toList = true;
                renderFrames(3);
                press(training::menuAccept);
                press(training::menuAccept);
                ok &= check(plugin.replayView_.watchNext == "pro0" && replayTimeForReview < 0.f,
                            "Watch on a replay that isn't downloaded waits for it.");
                const auto file = game / "DemosEpic" / "AscendPro-pro0.replay";
                std::filesystem::copy_file(game / "DemosEpic" / "R0.replay", file);
                pro.replays.front().file = file;
                plugin.replays_->showPro(pro);
                renderFrames(3);
                ok &= check(replayTimeForReview >= 0.f && plugin.replayView_.watchNext.empty(), "It plays once it arrives.");
                press(training::menuBack);
                replayTimeForReview = -1.f;
                plugin.menuUsingController_ = false;
                io.MousePos = {-1.f, -1.f};
                for (int i = 0; i < 200 && !plugin.replays_->details(file); ++i) Sleep(10);
                renderFrames(3);
                dumpShot("78_replays_downloaded.png");
                plugin.replayView_.filtersOpen = true;
                plugin.replayView_.proKind = 2;
                plugin.replayView_.proRank = 17;
                renderFrames(3);
                ok &= check(clickItem(filterControl, 7) && plugin.replayView_.proKind == 0 && plugin.replayView_.proRank == 0,
                            "Clear filters puts every filter back.");
                io.MousePos = {-1.f, -1.f};
                plugin.replayView_.filtersOpen = false;
            }
#include "ReviewReview.inl"
            plugin.menuUsingController_ = false;
            plugin.replays_.reset();
            plugin.settingsPath_ = previousSettings;
            plugin.arenaTextures_.clear();
            std::filesystem::remove_all(root, ignored);
        }
