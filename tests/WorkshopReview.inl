// The Workshop page in every state, and its Warmup block. Included by UiReviewCheck.cpp.
// ASCEND_WORKSHOP_LIVE=1 fills it from ModifyApp instead, to see real names and pictures.
{
    namespace ws = ascend::workshop;
    const auto savedSize = io.DisplaySize;
    io.DisplaySize = ImVec2(static_cast<float>(W), static_cast<float>(H));
    using Page = AscendTraining::MenuPage;
    const auto savedSettings = plugin.settings_;
    const auto savedView = plugin.view_;
    const auto savedPage = plugin.menuPage_;
    const bool savedPad = plugin.menuUsingController_;
    const auto root = std::filesystem::temp_directory_path() / ("ascend-workshop-review-" + std::to_string(GetCurrentProcessId()));
    const bool real = std::getenv("ASCEND_WORKSHOP_LIVE") != nullptr;
    std::atomic<int> status{200};
    std::atomic<bool> hold{false}, empty{false};
    const std::array<const char*, 9> names{"Dribble Challenge 2", "Lethamyr's Neon Rings", "Air Dribble Hoops", "Obstacle Course",
        "The Longest Workshop Map Name Anyone Has Ever Put On ModifyApp", "Speed Jump: Rings 2", "Minigolf", "Escape Room", "Hoops Practice"};
    // A small colored bitmap, so tiles have something to draw without the network.
    const auto bitmap = [](int seed) {
        constexpr int wide = 96, tall = 54, stride = wide * 3;
        std::string bytes(54 + stride * tall, '\0');
        const auto put = [&](int at, int value) { for (int i = 0; i < 4; ++i) bytes[at + i] = static_cast<char>(value >> (8 * i)); };
        bytes[0] = 'B'; bytes[1] = 'M';
        put(2, static_cast<int>(bytes.size())); put(10, 54); put(14, 40); put(18, wide); put(22, tall);
        bytes[26] = 1; bytes[28] = 24; put(34, stride * tall);
        for (int y = 0; y < tall; ++y) for (int x = 0; x < wide; ++x) {
            const int at = 54 + y * stride + x * 3;
            bytes[at] = static_cast<char>(40 + (seed * 53 + x) % 150);
            bytes[at + 1] = static_cast<char>(30 + (seed * 31 + y * 2) % 130);
            bytes[at + 2] = static_cast<char>(30 + (seed * 97) % 160);
        }
        return bytes;
    };
    const auto idOf = [](int i) { return "map" + std::to_string(100 + i); };
    const auto fields = [&](int i) {
        return "\"publicId\":\"" + idOf(i) + "\",\"contentType\":\"map\",\"name\":\"" + names[i % names.size()] + "\",\"creditName\":\""
            + (i % 3 ? "Lethamyr" : "dmc") + "\",\"downloadCount\":" + std::to_string(134000 / (i + 1))
            + ",\"summary\":\"Carry the ball through a series of narrow turns and raised platforms.\",\"bannerUrl\":\"https://cdn.modifyapp.com/" + std::to_string(i) + ".bmp\"";
    };
    const ws::Fetch fake = [&](const std::string& path, const ws::Sink& sink, const std::atomic<bool>& cancel, const ws::Resume&) {
        ws::Answer answer;
        answer.retryAfter = 1;
        if (path.starts_with("https://")) {
            answer.status = 200;
            const auto bytes = bitmap(std::atoi(path.c_str() + 26));
            sink(bytes.data(), bytes.size(), bytes.size());
            return answer;
        }
        answer.status = status;
        if (status != 200) return answer;
        if (path.find("/games/") != std::string::npos) {
            if (hold) while (hold && !cancel) Sleep(2);
            if (empty) { answer.body = "{\"items\":[],\"total\":0}"; return answer; }
            const int from = path.find("page=2") != std::string::npos ? 24 : 0;
            answer.body = "{\"total\":40,\"items\":[";
            for (int i = from; i < std::min(40, from + 24); ++i) answer.body += (i > from ? ",{" : "{") + fields(i) + "}";
            answer.body += "]}";
        } else if (path.starts_with("/api/v2/mods/map")) {
            answer.body = "{" + fields(std::atoi(path.c_str() + 16) - 100) + ",\"releases\":[{\"submittedAt\":\"1\",\"files\":[{\"fileName\":\"a.zip\","
                "\"sizeBytes\":77594624,\"downloadUrl\":\"/api/v2/files/abc/download\"}]}]}";
        } else {
            const std::string part(1 << 20, 'x');
            for (int i = 0; i < 33; ++i) sink(part.data(), part.size(), 77594624);
            Sleep(100);
            sink(part.data(), part.size(), 77594624);
            while (!cancel) Sleep(2);
            answer.status = 0;
        }
        return answer;
    };
    const auto until = [&](auto condition) {
        for (int i = 0; i < (real ? 1500 : 400); ++i) {
            renderFrames(1);
            if (condition()) return true;
            Sleep(5);
        }
        return false;
    };
    const auto keep = [&](const char* folder, const char* name, const char* author) {
        std::filesystem::create_directories(root / folder);
        std::ofstream(root / folder / "m.udk", std::ios::binary) << std::string("\xC1\x83\x2A\x9E map", 8);
        std::ofstream(root / folder / "ascend-map.txt", std::ios::binary) << "1\n" << name << '\n' << author << "\nhttps://cdn.modifyapp.com/" << (folder[5] - '0')
            << ".bmp\n77594624\n6700\n";
    };
    const auto snap = [&] { return plugin.workshopMaps_->snapshot(); };
    const auto open = [&](bool installed) {
        plugin.menuFocus_ = {};
        plugin.workshopTabPicked_ = true;
        plugin.workshopInstalledTab_ = installed;
        plugin.menuPage_ = Page::workshop;
        renderFrames(4);
    };
    const auto pad = [&](unsigned input) {
        plugin.menuPadEvents_ = input;
        renderFrames(3);
    };
    const auto pictures = [&](std::size_t count) { return until([&] { return plugin.workshopTextures_.size() >= count; }); };
    io.MousePos = {-100.f, -100.f};
    plugin.menuUsingController_ = false;
    plugin.pending_.reset();
    plugin.view_.summaryReady = false;
    plugin.view_.warmupActive = false;
    plugin.view_.activeModeLabel.clear();
    plugin.view_.canFlag = false;
    plugin.workshopMaps_ = std::make_shared<ws::Service>(root, std::vector<std::filesystem::path>{}, real ? ws::httpsFetch() : fake);

    // Nothing here yet: the page opens on Browse, and Installed points there.
    open(true);
    dumpShot("70_workshop_none_installed.png");
    plugin.workshopTabPicked_ = false;
    hold = true;
    renderFrames(2);
    ok &= check(!plugin.workshopInstalledTab_, "With no maps the Workshop page opens on Browse.");
    renderFrames(2);
    dumpShot("70a_workshop_loading.png");
    hold = false;
    ok &= check(until([&] { return snap()->browse == ws::Browse::ready; }), "The maps arrive.");
    ok &= check(pictures(4), "Their pictures arrive.");
    ok &= check(until([&] { const auto* map = snap()->find(plugin.workshopSelected_); return map && map->detailed; }), "The picked map's size is read.");
    renderFrames(3);
    dumpShot("71_workshop_browse.png");
    if (real) {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && std::string_view(w->Name).find("##workshop_grid") != std::string_view::npos) ImGui::SetScrollY(w, 500.f);
        until([] { return false; });
        dumpShot("71r_workshop_browse_down.png");
    } else {
        const ImGuiWindow* page = windowNamed("##menu_content");
        ok &= check(page && (page->ScrollMax.y <= 0.f || (page->Flags & ImGuiWindowFlags_NoScrollWithMouse)), "The Workshop page leaves its lists the scrolling.");
        const auto tile = [](const training::MenuItem& item) { return item.content && item.column == 1 && item.bottom - item.top > 80.f; };
        const auto first = std::ranges::find_if(plugin.menuFocus_.items, tile);
        const auto second = std::ranges::find_if(plugin.menuFocus_.items, [&](const auto& item) { return tile(item) && item.left > first->left + 1.f; });
        ok &= check(second != plugin.menuFocus_.items.end(), "There is a second map to click.");
        ok &= check(first != plugin.menuFocus_.items.end() && std::ranges::count_if(plugin.menuFocus_.items,
            [&](const auto& item) { return tile(item) && item.top == first->top; }) == 3, "Three maps per row.");
        if (second != plugin.menuFocus_.items.end()) click(middleOf(*second));
        ok &= check(plugin.workshopSelected_ == idOf(1), "A click picks a map.");
        ok &= check(!plugin.pending_, "And starts nothing.");
        if (auto* grid = windowNamed("##workshop_grid")) ImGui::SetScrollY(grid, grid->ScrollMax.y);
        ok &= check(until([&] { return snap()->results.size() == 40; }), "Scrolling to the end brings the next page.");
        dumpShot("71a_workshop_more.png");

        // Getting one: the footer's button starts it and stops it.
        plugin.workshopSelected_ = idOf(4);
        if (auto* grid = windowNamed("##workshop_grid")) ImGui::SetScrollY(grid, 0.f);
        until([&] { const auto* map = snap()->find(idOf(4)); return map && map->detailed; });
        renderFrames(3);
        dumpShot("72_workshop_long_name.png");
        const ImVec2 action{mainWin ? mainWin->Pos.x + mainWin->Size.x - 90.f : 1100.f, mainWin ? mainWin->Pos.y + mainWin->Size.y - 40.f : 660.f};
        click(action);
        ok &= check(until([&] { return snap()->progress(idOf(4)).transfer == ws::Transfer::downloading && snap()->progress(idOf(4)).done > (32u << 20); }), "Download starts one.");
        ok &= check(!plugin.pending_, "Without closing the menu or starting a map.");
        renderFrames(3);
        dumpShot("72a_workshop_downloading.png");
        plugin.workshopSelected_ = idOf(0);
        renderFrames(3);
        dumpShot("72b_workshop_downloading_other.png");
        click(action);
        ok &= check(until([&] { return snap()->progress(idOf(0)).transfer == ws::Transfer::downloading
            && snap()->progress(idOf(4)).active(); }), "Two maps download at once.");
        plugin.workshopSelected_ = idOf(4);
        renderFrames(2);
        click(action);
        ok &= check(until([&] { return snap()->progress(idOf(4)).transfer == ws::Transfer::none; }), "Cancel stops it.");
        ok &= check(snap()->progress(idOf(0)).active(), "Cancel leaves the other download alone.");
        plugin.workshopMaps_->cancel(idOf(0));
        status = 500;
        click(action);
        ok &= check(until([&] { return snap()->progress(idOf(4)).transfer == ws::Transfer::failed; }), "A failed one says so.");
        renderFrames(3);
        dumpShot("72c_workshop_failed.png");
        plugin.workshopMaps_->dismissProblem(idOf(4));

        // Searching: typed words go out by themselves, and what can go wrong has a way on.
        std::strcpy(plugin.workshopSearch_, "zzz");
        status = 200;
        empty = true;
        ok &= check(until([&] { return snap()->browse == ws::Browse::ready && snap()->results.empty(); }), "A search can find nothing.");
        renderFrames(3);
        dumpShot("73_workshop_no_results.png");
        status = 0;
        std::strcpy(plugin.workshopSearch_, "offline");
        ok &= check(until([&] { return snap()->browse == ws::Browse::offline; }), "No connection is noticed.");
        renderFrames(3);
        dumpShot("73a_workshop_offline.png");
        status = 200;
        empty = false;
        plugin.menuUsingController_ = true;
        plugin.menuFocus_ = {};
        renderFrames(3);
        dumpShot("73b_workshop_offline_controller.png");
        pad(training::menuAccept);
        ok &= check(until([&] { return snap()->browse == ws::Browse::ready && !snap()->results.empty(); }), "Try Again brings the maps back.");
        plugin.menuUsingController_ = false;
        plugin.workshopSearch_[0] = '\0';

        // The ones on this PC.
        keep("map100", names[0], "dmc");
        keep("map101", names[1], "Lethamyr");
        keep("map104", names[4], "Lethamyr");
        plugin.workshopMaps_->rescan();
        plugin.settings_.workshopFavorites = {"map101"};
        until([&] { return snap()->browse == ws::Browse::ready && !snap()->results.empty(); });
        open(false);
        pictures(4);
        renderFrames(3);
        dumpShot("74_workshop_browse_owned.png");
        open(true);
        pictures(4);
        renderFrames(3);
        dumpShot("74a_workshop_installed.png");
        plugin.workshopFavoritesOnly_ = true;
        renderFrames(3);
        ok &= check(plugin.workshopSelected_ == "map101" && std::ranges::count_if(plugin.menuFocus_.items, tile) == 1,
                    "Favorites shows just the starred map.");
        dumpShot("74c_workshop_favorites.png");
        plugin.workshopFavoritesOnly_ = false;
        plugin.workshopSelected_ = "map100";
        renderFrames(2);
        click(action);
        ok &= check(plugin.pending_ == AscendTraining::Action::startWorkshop && plugin.settings_.workshopMap == "map100", "Play starts the picked map.");
        plugin.pending_.reset();
        plugin.menuOpen_ = true;
        plugin.view_.workshopMap = "map100";
        plugin.view_.activeModeLabel = "Workshop";
        renderFrames(3);
        dumpShot("74b_workshop_resume.png");
        plugin.view_.workshopMap.clear();
        plugin.view_.activeModeLabel.clear();

        // By controller: the details follow the focus, Favorite stars, Square asks to delete, and Back drops the question.
        plugin.menuUsingController_ = true;
        plugin.menuFocus_ = {};
        renderFrames(3);
        dumpShot("75_workshop_controller.png");
        const auto before = plugin.workshopSelected_;
        pad(training::menuRight);
        if (plugin.workshopSelected_ == before) pad(training::menuLeft);
        ok &= check(plugin.workshopSelected_ != before, "The D-pad moves between maps and picks as it goes.");
        const auto stars = plugin.settings_.workshopFavorites.size();
        pad(training::menuFavorite);
        ok &= check(plugin.settings_.workshopFavorites.size() != stars, "Favorite stars the picked map.");
        const auto deleting = plugin.workshopSelected_;
        pad(training::menuMaps);
        ok &= check(plugin.workshopDeleteAsked_ && snap()->onDisk(deleting), "Delete asks first.");
        dumpShot("75a_workshop_delete.png");
        pad(training::menuAccept);
        ok &= check(!plugin.workshopDeleteAsked_ && snap()->onDisk(deleting), "The question opens on Keep.");
        pad(training::menuMaps);
        pad(training::menuBack);
        ok &= check(!plugin.workshopDeleteAsked_ && plugin.menuPage_ == Page::workshop, "Back keeps the map and the page.");
        pad(training::menuMaps);
        pad(training::menuLeft);
        pad(training::menuAccept);
        ok &= check(!snap()->onDisk(deleting), "Asked twice, it goes.");
        ok &= check(!plugin.pending_, "Deleting starts nothing.");
        pad(training::menuBack);
        ok &= check(plugin.menuPage_ == Page::home, "Back leaves for Home.");
        plugin.menuUsingController_ = false;

        // Warmup's block: every drill's row fits, a map is picked, and one that is missing can be fetched from there.
        plugin.menuPage_ = Page::warmup;
        plugin.warmupBuilderOpen_ = true;
        plugin.warmupBuilderDrill_ = training::workshopWarmupTarget;
        plugin.settings_.warmupBlocks = AscendTraining::Settings{}.warmupBlocks;
        auto& block = plugin.settings_.warmupBlocks[training::workshopWarmupTarget];
        block.minutes = 5;
        block.enabled = true;
        plugin.menuFocus_ = {};
        renderFrames(4);
        const ImGuiWindow* body = windowNamed("##menu_content");
        ok &= check(body && body->ScrollMax.y <= 0.f, "The warmup builder still fits with Workshop in it.");
        dumpShot("76_warmup_workshop_random.png");
        block.setMap(snap()->installed.front().id);
        renderFrames(4);
        dumpShot("76a_warmup_workshop_map.png");
        block.setMap("map107");
        until([&] { return snap()->find("map107") != nullptr; });
        plugin.pending_.reset();
        renderFrames(4);
        dumpShot("76b_warmup_workshop_missing.png");
        click(action);
        ok &= check(!plugin.pending_, "A warmup doesn't start without its map.");
        block.setMap("");
        renderFrames(3);
        click(action);
        ok &= check(plugin.pending_ == AscendTraining::Action::startWarmup, "With any map it does.");
        plugin.pending_.reset();
        plugin.menuOpen_ = true;
        plugin.workshopMaps_ = std::make_shared<ws::Service>(root / "nothing", std::vector<std::filesystem::path>{}, fake);
        renderFrames(4);
        dumpShot("76c_warmup_workshop_none.png");
        plugin.warmupBuilderOpen_ = false;
    }
    plugin.menuPage_ = Page::home;
    renderFrames(4);
    dumpShot("77_home_workshop.png");
    plugin.workshopMaps_.reset();
    plugin.workshopTextures_.clear();
    std::error_code gone;
    std::filesystem::remove_all(root, gone);
    plugin.settings_ = savedSettings;
    plugin.view_ = savedView;
    plugin.menuPage_ = savedPage;
    plugin.menuUsingController_ = savedPad;
    io.DisplaySize = savedSize;
    plugin.menuFocus_ = {};
    plugin.pending_.reset();
    renderFrames(3);
}
