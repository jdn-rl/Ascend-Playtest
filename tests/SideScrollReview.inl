// Two-sided pages: each side scrolls on its own. Included by UiReviewCheck.cpp.
{
    namespace bench = training::benchmark;
    using Page = AscendTraining::MenuPage;
    const auto savedSettings = plugin.settings_;
    const auto savedHistory = plugin.benchmarkHistory_;
    const auto savedDisplay = io.DisplaySize;
    const auto savedArenas = plugin.freeplayArenas_;
    using Arenas = std::remove_const_t<decltype(plugin.freeplayArenas_)::element_type>;
    plugin.freeplayArenas_ = std::make_shared<Arenas>(Arenas{{"Stadium_P", "DFH Stadium", true}, {"CS_P", "Champions Field", true},
        {"Park_P", "Beckwith Park", true}, {"Underwater_P", "AquaDome", true}, {"Farm_P", "Farmstead", true},
        {"Utopia_P", "Utopia Coliseum", true}, {"Eurostadium_P", "Mannfield", true}, {"Arc_P", "ARCtagon", false}});
    const auto named = [&](const char* what, ImVec2 size) {
        return std::string(what) + " at " + std::to_string(static_cast<int>(size.x)) + "x" + std::to_string(static_cast<int>(size.y));
    };

    bench::Plan big;
    big.choices.resize(bench::entries().size());
    for (std::size_t i = 0; i < std::min<std::size_t>(12, big.choices.size()); ++i) big.choices[i].selected = true;
    plugin.benchmarkHistory_.saved = {{"Everything", big}};
    plugin.benchmarkHistory_.plan = big;
    plugin.settings_.warmupRoutines = {{"Before Ranked", plugin.settings_.warmupBlocks}};

    // The page under two sides never scrolls, or one side would drag the other along.
    for (const auto size : {ImVec2{1280.f, 720.f}, ImVec2{1366.f, 768.f}, ImVec2{1920.f, 1080.f}}) {
        io.DisplaySize = size;
        const auto still = [&](const char* what) {
            plugin.menuFocus_ = {};
            renderFrames(4);
            const ImGuiWindow* page = windowNamed("##menu_content");
            const auto message = named(what, size) + " leaves the page itself nothing to scroll.";
            // The arena pages' body takes no wheel or stick at all, so what hangs past it cannot move.
            ok &= check(page && page->Scroll.y == 0.f
                        && (page->ScrollMax.y <= 0.f || (page->Flags & ImGuiWindowFlags_NoScrollWithMouse)), message.c_str());
        };
        plugin.menuPage_ = Page::shooting;
        for (const auto exercise : {training::Exercise::striker, training::Exercise::doubleTaps,
                                    training::Exercise::aerialShots})
            for (const int mode : {0, 1}) {
                plugin.settings_.exercise = exercise;
                plugin.settings_.mode = mode;
                still("A shot page");
            }
        plugin.menuPage_ = Page::freeplay;
        still("Freeplay");
        plugin.menuPage_ = Page::rings;
        still("Rings");
        plugin.menuPage_ = Page::workshop;
        still("Workshop");
        plugin.menuPage_ = Page::botMatch;
        still("Bot Matches");
        plugin.menuPage_ = Page::warmup;
        plugin.warmupBuilderOpen_ = false;
        still("Warmup");
        plugin.warmupBuilderOpen_ = true;
        still("The warmup builder");
        plugin.warmupBuilderOpen_ = false;
        plugin.menuPage_ = Page::benchmark;
        plugin.benchmarkView_ = AscendTraining::BenchmarkView::home;
        still("Benchmark");
        plugin.benchmarkView_ = AscendTraining::BenchmarkView::plan;
        plugin.benchmarkSelectedOnly_ = true;
        plugin.benchmarkPreview_ = -1;
        still("The benchmark builder");
        // Nor with any mechanic's preview showing beside an open category.
        plugin.benchmarkSelectedOnly_ = false;
        for (int i = 0; i < static_cast<int>(bench::entries().size()); ++i) {
            plugin.benchmarkGroup_ = bench::entries()[i].category;
            plugin.benchmarkPreview_ = i;
            still("A mechanic's preview");
        }
    }

    // The benchmark builder's mechanics scroll while its categories stay where they are.
    io.DisplaySize = {1280.f, 720.f};
    plugin.menuFocus_ = {};
    plugin.menuUsingController_ = true;
    renderFrames(4);
    const auto topsIn = [&](int column) {
        std::vector<std::pair<std::uint32_t, float>> tops;
        for (const auto& item : plugin.menuFocus_.items)
            if (!item.popup && item.content && item.column == column) tops.emplace_back(item.id, item.top);
        return tops;
    };
    const auto stick = [&](int column) {
        const auto side = topsIn(column);
        if (!side.empty()) plugin.menuFocus_.id = side.front().first;
        renderFrames(2);
        plugin.menuScrollAxis_ = 1.f;
        renderFrames(6);
        plugin.menuScrollAxis_ = 0.f;
        renderFrames(2);
    };
    const auto categories = topsIn(1);
    const ImGuiWindow* list = windowNamed("##benchmark_mechanics");
    ok &= check(list && list->ScrollMax.y > 0.f, "Twelve picked mechanics overflow their own column.");
    stick(1);
    list = windowNamed("##benchmark_mechanics");
    ok &= check(list && list->Scroll.y > 0.f && topsIn(1) == categories,
                "The stick scrolls the mechanics and leaves the categories where they are.");
    dumpShot("benchmark_sides_scrolled.png");

    // Where both sides overflow, the stick works the one the focus is on.
    io.DisplaySize = {1280.f, 480.f};
    plugin.menuPage_ = Page::freeplay;
    plugin.menuFocus_ = {};
    renderFrames(4);
    auto* options = windowNamed("##freeplay_options");
    auto* maps = windowNamed("##arena_grid");
    ok &= check(options && maps && options->ScrollMax.y > 0.f && maps->ScrollMax.y > 0.f,
                "A short screen leaves both Freeplay sides more than fits.");
    if (options && maps && options->ScrollMax.y > 0.f && maps->ScrollMax.y > 0.f) {
        ImGui::SetScrollY(options, 0.f);
        ImGui::SetScrollY(maps, 0.f);
        renderFrames(2);
        stick(1);
        ok &= check(options->Scroll.y > 0.f && maps->Scroll.y == 0.f, "From the options the stick scrolls only the options.");
        const float held = options->Scroll.y;
        stick(2);
        ok &= check(maps->Scroll.y > 0.f && options->Scroll.y == held, "From the maps it scrolls only the maps.");
        dumpShot("freeplay_sides_scrolled.png");
    }

    plugin.menuUsingController_ = false;
    plugin.freeplayArenas_ = savedArenas;
    plugin.benchmarkHistory_ = savedHistory;
    plugin.benchmarkView_ = AscendTraining::BenchmarkView::home;
    plugin.benchmarkSelectedOnly_ = false;
    plugin.settings_ = savedSettings;
    plugin.menuFocus_ = {};
    plugin.menuPage_ = Page::home;
    io.DisplaySize = savedDisplay;
    renderFrames(3);
}
