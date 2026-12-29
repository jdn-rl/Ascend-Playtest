// Practice This Next, the weakness benchmark and share codes. Included by UiReviewCheck.cpp after the Benchmark's pages.
{
    namespace bench = training::benchmark;
    namespace share = training::share;
    using View = AscendTraining::BenchmarkView;
    const auto savedView = plugin.view_;
    const auto savedSettings = plugin.settings_;
    // The harness keeps its own clipboard, so a review never touches the real one.
    static std::string clipboard;
    const auto setClipboard = io.SetClipboardTextFn;
    const auto getClipboard = io.GetClipboardTextFn;
    io.SetClipboardTextFn = [](void*, const char* text) { clipboard = text; };
    io.GetClipboardTextFn = [](void*) -> const char* { return clipboard.c_str(); };
    {
        training::PackCatalog pool;
        const training::PackShot sample{{0.f, -2000.f, 17.f}, {0.f, 0.f, 93.f}, {}, 0, 16384, 0, "DEMO", 1};
        for (auto& tier : pool) tier.push_back(sample);
        bench::setPowerPool(pool);
        bench::setDoubleTapPool(pool);
    }
    const auto log = [&](std::initializer_list<std::tuple<const char*, int, int, int>> areas) {
        plugin.areaLog_ = {};
        for (const auto& [id, tier, made, tried] : areas)
            for (int i = 0; i < tried; ++i) training::areas::add(plugin.areaLog_, id, tier, {1'800'000'000 + i, i < made});
        ++plugin.areaRevision_;
    };
    const auto itemIn = [&](const char* window, const char* id) -> ImVec2 {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
            if (!w->Active || std::string_view(w->Name).find(window) == std::string_view::npos) continue;
            for (const auto& item : plugin.menuFocus_.items)
                if (item.id == w->GetID(id)) return {(item.left + item.right) * .5f, (item.top + item.bottom) * .5f};
        }
        return {-1.f, -1.f};
    };
    const auto press = [&](const char* window, const char* id) {
        const auto at = itemIn(window, id);
        ok &= check(at.x > 0.f, (std::string("Button is on the page: ") + id).c_str());
        if (at.x > 0.f) click(at);
        io.MousePos = {-100.f, -100.f};
        renderFrames(2);
    };
    const auto dismiss = [&] { // A click outside the menu closes the dialog.
        click({5.f, 5.f});
        io.MousePos = {-100.f, -100.f};
        renderFrames(2);
        ok &= check(ImGui::GetCurrentContext()->OpenPopupStack.Size == 0 && plugin.menuOpen_, "A click outside closes only the dialog.");
    };
    const auto home = [&](const char* file) {
        plugin.menuPage_ = AscendTraining::MenuPage::home;
        plugin.menuFocus_ = {};
        renderFrames(3);
        dumpShot(file);
    };

    if constexpr (bench::practiceNextOnHome) {
        // Home: nothing yet, nearly enough, and a weakness to practice.
        log({});
        home("progress_home_empty.png");
        ok &= check(itemIn("##menu_content", "##practice_next").x < 0.f, "With no results there is nothing to press.");
        log({{"power-shots", 2, 5, 12}});
        home("progress_home_nearly.png");
        log({{"power-shots", 2, 12, 40}, {"double-tap", 1, 4, 13}, {"flick-musty", 0, 22, 25}});
        home("progress_home_weakness.png");
        const auto builder = plugin.benchmarkHistory_.plan;
        plugin.pending_.reset();
        press("##menu_content", "##practice_next");
        ok &= check(plugin.pending_ == AscendTraining::Action::benchmark && plugin.practicePlan_ && plugin.practicePlan_->total() == 25
                        && plugin.practicePlan_->picked() == std::vector{bench::findEntry("power-shots")}
                        && plugin.practicePlan_->tierFor(bench::findEntry("power-shots")) == 2,
                    "Practice This Next plays 25 attempts of the lowest area.");
        ok &= check(bench::sameSetup(plugin.benchmarkHistory_.plan, builder) && plugin.benchmarkHistory_.saved.empty(),
                    "It leaves the builder and the saved benchmarks alone.");
        plugin.pending_.reset();
        plugin.practicePlan_.reset();
        plugin.menuOpen_ = true;
        plugin.menuUsingController_ = true;
        home("progress_home_controller.png");
        for (int i = 0; i < 12 && itemIn("##menu_content", "##practice_next").x > 0.f; ++i) {
            auto* w = [&]() -> ImGuiWindow* {
                for (ImGuiWindow* one : ImGui::GetCurrentContext()->Windows)
                    if (one->Active && std::string_view(one->Name).find("##menu_content") != std::string_view::npos) return one;
                return nullptr;
            }();
            if (w && plugin.menuFocus_.id == w->GetID("##practice_next")) break;
            plugin.menuPadEvents_ = i % 3 == 2 ? training::menuRight : training::menuDown;
            renderFrames(2);
        }
        dumpShot("progress_home_card_focus.png");
        plugin.menuUsingController_ = false;
    } else {
        log({{"power-shots", 2, 12, 40}});
        home("progress_home_weakness.png");
        ok &= check(itemIn("##menu_content", "##practice_next").x < 0.f, "Home has no Practice This Next card while it is off.");
    }

    // The weakness benchmark: too little data, then a choice of three to five.
    plugin.menuPage_ = AscendTraining::MenuPage::benchmark;
    plugin.benchmarkView_ = View::home;
    renderFrames(3);
    dumpShot("progress_benchmark_empty.png");
    press("##menu_content", "My Weaknesses");
    dumpShot("progress_weakness_early.png");
    dismiss();
    log({{"power-shots", 2, 12, 40}, {"double-tap", 1, 9, 23}, {"flick-musty", 0, 22, 25}, {"basic-carry", 0, 14, 31}, {"zen", 0, 3, 20}});
    press("##menu_content", "My Weaknesses");
    dumpShot("progress_weakness.png");
    plugin.weaknessCount_ = 5;
    renderFrames(2);
    dumpShot("progress_weakness_five.png");
    press("Weakness Benchmark", "Build#####weakness_build");
    ok &= check(plugin.benchmarkHistory_.saved.size() == 1 && plugin.benchmarkHistory_.saved[0].plan.picked().size() == 5
                    && plugin.benchmarkHistory_.saved[0].plan.total() == 125 && plugin.benchmarkView_ == View::home,
                "Build saves five areas of 25 and shows them on the Benchmark's home.");
    dumpShot("progress_weakness_built.png");

    // Sharing from home, then importing the same code.
    plugin.benchmarkView_ = View::home;
    plugin.benchmarkSelected_ = 0;
    renderFrames(3);
    dumpShot("progress_benchmark_saved.png");
    // A button of the picked entry, which scopes it by its number.
    const auto tool = [&](const char* id, int row) {
        ImGuiWindow* content = nullptr;
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && std::string_view(w->Name).find("##menu_content") != std::string_view::npos) { content = w; break; }
        const ImGuiID wanted = content ? ImHashStr(id, 0, ImHashData(&row, sizeof(row), content->ID)) : 0;
        bool found = false;
        for (const auto& item : plugin.menuFocus_.items)
            if (item.id == wanted) {
                click({(item.left + item.right) * .5f, (item.top + item.bottom) * .5f});
                found = true;
                break;
            }
        ok &= check(found, (std::string("Button is beside the name: ") + id).c_str());
        io.MousePos = {-100.f, -100.f};
        renderFrames(2);
    };
    tool("###share_code", 0);
    ok &= check(clipboard.starts_with("ASC-B1-"), "Share copies a Benchmark code.");
    dumpShot("progress_benchmark_copied.png");
    tool("###import_code", 0);
    ok &= check(plugin.shareBenchmark_.has_value(), "Import reads the copied code by itself.");
    dumpShot("progress_import_benchmark.png");
    press("Import Code", "Import#####share_import");
    ok &= check(plugin.benchmarkHistory_.saved.size() == 2 && plugin.benchmarkHistory_.saved[1].name.ends_with("(2)"), "Import adds a copy.");
    {
        // A code with a mechanic from a newer Ascend, and one with the sender's own.
        bench::Custom own{3, "Pogo Off The Wall", "", bench::dribbling, "wall"};
        bench::setCustomEntries({own});
        bench::Saved theirs{"Team Session", {}};
        for (const char* id : {"power-shots", "double-tap", "custom-3"}) theirs.plan.choice(bench::findEntry(id)).selected = true;
        clipboard = share::benchmarkCode(theirs, {own});
        bench::setCustomEntries({});
        tool("###import_code", plugin.benchmarkSelected_);
        if (plugin.shareBenchmark_) {
            plugin.shareBenchmark_->picks[0].id = "future-move";
            plugin.shareBenchmark_->picks[0].name = "Future Move";
        }
        renderFrames(2);
        dumpShot("progress_import_missing.png");
        dismiss();
        clipboard.pop_back();
        tool("###import_code", plugin.benchmarkSelected_);
        ok &= check(plugin.shareProblem_ == share::Problem::damaged && !plugin.shareBenchmark_, "A cut-off code is refused.");
        dumpShot("progress_import_damaged.png");
        plugin.menuPadEvents_ = training::menuPlay;
        renderFrames(2);
        ok &= check(plugin.benchmarkHistory_.saved.size() == 2, "A refused code cannot be imported.");
        dismiss();
    }

    // The same for warmups, from the empty page.
    training::WarmupRoutine routine{"Before Ranked"};
    routine.blocks[0].minutes = 3;
    routine.blocks[1] = {1, 1, 4};
    for (int i = 2; i < 6; ++i) routine.blocks[i].enabled = false;
    clipboard = share::warmupCode(routine);
    plugin.settings_.warmupRoutines.clear();
    plugin.menuPage_ = AscendTraining::MenuPage::warmup;
    plugin.menuFocus_ = {};
    renderFrames(3);
    dumpShot("progress_warmup_empty.png");
    press("##menu_content", "###import_code");
    dumpShot("progress_import_warmup.png");
    press("Import Code", "Import#####share_import");
    ok &= check(plugin.settings_.warmupRoutines.size() == 1 && plugin.settings_.warmupRoutines[0].name == "Before Ranked", "The warmup is added.");
    dumpShot("progress_warmup_imported.png");
    clipboard = "just some text";
    tool("###import_code", plugin.warmupSelected_);
    dumpShot("progress_import_blank.png");
    dismiss();

    io.SetClipboardTextFn = setClipboard;
    io.GetClipboardTextFn = getClipboard;
    plugin.areaLog_ = {};
    ++plugin.areaRevision_;
    bench::setPowerPool({});
    bench::setDoubleTapPool({});
    plugin.benchmarkHistory_ = {};
    plugin.benchmarkView_ = View::home;
    plugin.benchmarkTrail_.clear();
    plugin.settings_ = savedSettings;
    plugin.view_ = savedView;
    plugin.menuFocus_ = {};
    plugin.pending_.reset();
    io.MousePos = {-100.f, -100.f};
}
