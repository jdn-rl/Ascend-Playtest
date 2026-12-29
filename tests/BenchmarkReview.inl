// The Benchmark's pages. Included by UiReviewCheck.cpp with its home screen open.
{
    namespace bench = training::benchmark;
    using View = AscendTraining::BenchmarkView;
    const auto savedView = plugin.view_;
    const bool savedController = plugin.menuUsingController_;
    constexpr long long day = 86400, now = 1765600000;
    {
        training::PackCatalog powerShotsPool;
        const training::PackShot sample{{0.f, -2000.f, 17.f}, {0.f, 0.f, 93.f}, {}, 0, 16384, 0, "DEMO", 1};
        for (auto& tier : powerShotsPool) tier.push_back(sample);
        bench::setPowerPool(powerShotsPool);
    }

    const auto entryIndex = [&](std::string_view id) {
        const int idx = bench::findEntry(id);
        ok &= check(idx >= 0, "Expected catalog entry exists.");
        return idx < 0 ? 0 : idx;
    };
    const int powerShots = entryIndex("power-shots");
    const int flickMusty = entryIndex("flick-musty");
    const int flipReset = entryIndex("flip-reset");

    const auto run = [&](long long time, int powerGoals, int mustyGoals, int resetGoals, bool complete = true) {
        const bench::Barrier open, keeper{training::Difficulty::hard, training::MovingBarrierMode::movingOpening};
        bench::Run value{time, complete, {}};
        bench::MechanicResult power{"power-shots", keeper, powerGoals, 12, 12, 3 + powerGoals / 3, 95.f};
        power.tier = 1;
        value.mechanics.push_back(power);

        bench::MechanicResult musty{"flick-musty", open, mustyGoals, 12, 12, 2 + mustyGoals / 4, 105.f};
        musty.misses[static_cast<int>(bench::Fail::noseNotDown)] = std::max(0, 12 - mustyGoals - 1);
        musty.misses[static_cast<int>(bench::Fail::noGoal)] = std::min(1, 12 - mustyGoals);
        musty.counted = 1;
        musty.uncounted = 2;
        value.mechanics.push_back(musty);

        bench::MechanicResult reset{"flip-reset", open, resetGoals, complete ? 6 : 3, 6, 2, 85.f};
        reset.tier = 0;
        reset.bounces = false;
        reset.misses[static_cast<int>(bench::Fail::fewResets)] = complete ? std::max(0, 6 - resetGoals) : 1;
        value.mechanics.push_back(reset);
        return value;
    };

    const auto clickAt = [&](float x, float y) {
        io.MousePos = {x, y};
        renderFrames(2);
        io.MouseDown[0] = true;
        renderFrames(2);
        io.MouseDown[0] = false;
        renderFrames(2);
    };
    const auto contentWindow = [&]() -> ImGuiWindow* {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
            if (w->Active && (w->Flags & ImGuiWindowFlags_ChildWindow)
                && std::string_view(w->Name).find("##menu_content") != std::string_view::npos)
                return w;
        }
        return nullptr;
    };
    // The builder's mechanic cards live in the scroller of their own column.
    const auto mechanicsWindow = [&]() -> ImGuiWindow* {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && std::string_view(w->Name).find("##benchmark_mechanics") != std::string_view::npos) return w;
        return nullptr;
    };
    const auto findItem = [&](std::string_view label, ImGuiID scope = 0) -> const training::MenuItem* {
        const ImGuiID id = scope ? ImHashStr(label.data(), label.size(), scope) : 0;
        for (const auto& item : plugin.menuFocus_.items) {
            if (id && item.id == id) return &item;
        }
        return nullptr;
    };

    // 0. Home before anything is saved: one way in, to the builder.
    ok &= check(plugin.benchmarkView_ == View::home, "The benchmark opens on its home screen.");
    renderFrames(3);
    dumpShot("benchmark_home_empty.png");
    // Past runs with nothing saved: the history clock sits beside Start Building.
    plugin.benchmarkHistory_.runs = {bench::Run{}};
    renderFrames(3);
    dumpShot("benchmark_home_empty_history.png");
    if (const auto* clock = findItem("###benchmark_home_history", contentWindow() ? contentWindow()->ID : 0))
        clickAt((clock->left + clock->right) * .5f, (clock->top + clock->bottom) * .5f);
    ok &= check(plugin.benchmarkView_ == View::history, "The clock on the empty home opens History.");
    plugin.benchmarkHistory_.runs.clear();
    plugin.BenchmarkBack();
    renderFrames(3);
    plugin.menuUsingController_ = true;
    renderFrames(3);
    plugin.menuPadEvents_ = training::menuAccept;
    renderFrames(3);
    ok &= check(plugin.benchmarkView_ == View::plan, "Start Building opens the builder.");
    plugin.menuUsingController_ = false;
    renderFrames(3);

    // 1. Collapsed plan page
    ok &= check(plugin.benchmarkHistory_.plan.order().empty() && !plugin.benchmarkSelectedOnly_,
                "Nothing is picked and the Selected filter is off at first.");
    renderFrames(3);
    ok &= check(plugin.benchmarkGroup_ == 0, "The first category is open when none was chosen.");
    ok &= check(plugin.benchmarkPreview_ == -1, "The builder opens with nothing previewed.");
    dumpShot("benchmark_collapsed.png");

    plugin.menuUsingController_ = true;
    renderFrames(3);
    {
        const auto* first = findItem("###category", ImHashStr("Movement", 0, contentWindow() ? contentWindow()->ID : 0));
        ok &= check(first && plugin.menuFocus_.id == first->id, "The controller starts on the open category.");
    }
    dumpShot("benchmark_controller.png");
    plugin.menuUsingController_ = false;

    // 2. Open Shooting, pick a tiered mechanic with a barrier of its own, check both settings dialogs
    plugin.benchmarkGroup_ = bench::shooting;
    plugin.benchmarkDropdown_.clear();
    renderFrames(3);
    ok &= check(plugin.benchmarkPreview_ == -1, "Opening a category previews nothing by itself.");
    plugin.benchmarkHistory_.plan.barriers[bench::shooting] = {training::Difficulty::hard, training::MovingBarrierMode::movingOpening};
    plugin.benchmarkHistory_.plan.choice(powerShots).selected = true;
    plugin.benchmarkHistory_.plan.choice(powerShots).tier = 1;
    plugin.benchmarkHistory_.plan.choice(powerShots).attempts = 12;
    plugin.benchmarkHistory_.plan.setBarrier(powerShots, {training::Difficulty::easy, training::MovingBarrierMode::off});
    ok &= check(plugin.benchmarkHistory_.plan.customized(powerShots), "A barrier of its own marks the mechanic custom.");
    plugin.benchmarkPreview_ = powerShots;
    renderFrames(3);
    dumpShot("benchmark_shooting.png");

    // A right click on the attempts stepper types the number.
    const int powerRow = 100 + powerShots;
    const auto* powerCard = [&]() -> const training::MenuItem* {
        const auto* list = mechanicsWindow();
        return list ? findItem("###mechanic", ImHashData(&powerRow, sizeof(powerRow), list->ID)) : nullptr;
    }();
    ok &= check(powerCard, "The picked card is a controller stop.");
    if (powerCard) {
        io.MousePos = {powerCard->left + 12.f + 95.f, powerCard->top + 38.f + 17.f};
        renderFrames(2);
        io.MouseDown[1] = true;
        renderFrames(2);
        io.MouseDown[1] = false;
        renderFrames(3);
        io.AddInputCharactersUTF8("7");
        renderFrames(2);
        dumpShot("benchmark_typed_attempts.png");
        const int savedEnter = std::exchange(io.KeyMap[ImGuiKey_Enter], VK_RETURN); // As BakkesMod maps it.
        io.KeysDown[VK_RETURN] = true;
        renderFrames(2);
        io.KeysDown[VK_RETURN] = false;
        renderFrames(3);
        io.KeyMap[ImGuiKey_Enter] = savedEnter;
        ok &= check(plugin.benchmarkHistory_.plan.choice(powerShots).attempts == 7, "A typed number sets the attempts.");
        ok &= check(plugin.benchmarkHistory_.plan.choice(powerShots).selected, "Right clicking the stepper leaves the mechanic picked.");
    }
    io.MousePos = {-1.f, -1.f};
    plugin.benchmarkHistory_.plan.choice(powerShots).attempts = 12;
    renderFrames(2);

    // A picked card is one controller stop: left and right set its attempts, and down reaches its settings gear.
    if (const auto* list = mechanicsWindow()) {
        const ImGuiID cardScope = ImHashData(&powerRow, sizeof(powerRow), list->ID);
        const auto press = [&](unsigned button) {
            plugin.menuPadEvents_ = button;
            renderFrames(3);
        };
        plugin.menuUsingController_ = true;
        renderFrames(3);
        const auto* card = findItem("###mechanic", cardScope);
        ok &= check(card, "The picked card takes controller focus.");
        if (card) {
            const auto cardId = card->id;
            auto& attempts = plugin.benchmarkHistory_.plan.choice(powerShots).attempts;
            plugin.menuFocus_.id = cardId;
            renderFrames(3);
            press(training::menuRight);
            ok &= check(attempts == 13 && plugin.menuFocus_.id == cardId, "Right adds an attempt without pressing into the card.");
            press(training::menuLeft);
            ok &= check(attempts == 12 && plugin.menuFocus_.id == cardId, "Left takes one off again.");
            dumpShot("benchmark_controller_attempts.png");
            press(training::menuDown);
            const auto* gear = findItem("###mechanic_settings", cardScope);
            ok &= check(gear && plugin.menuFocus_.id == gear->id, "Down from a picked card reaches its settings gear.");
            dumpShot("benchmark_controller_gear.png");
            const auto columnOf = [&](ImGuiID id) {
                for (const auto& item : plugin.menuFocus_.items)
                    if (item.id == id && !item.popup) return static_cast<int>(item.column);
                return -1;
            };
            press(training::menuLeft);
            ok &= check(columnOf(plugin.menuFocus_.id) == 1 && attempts == 12,
                        "Left from the gear leaves the mechanics column for the categories.");
            press(training::menuRight);
            ok &= check(columnOf(plugin.menuFocus_.id) == 2, "Right goes from the categories into the mechanics.");
            plugin.menuFocus_.id = cardId;
            renderFrames(3);
            press(training::menuDown);
            ok &= check(plugin.menuFocus_.id != cardId, "Down still moves on from a picked card.");
        }
        plugin.menuUsingController_ = false;
        renderFrames(2);
    }

    // The category gear opens the settings every Shooting mechanic shares.
    plugin.menuUsingController_ = true;
    if (const auto* content = contentWindow()) {
        if (const auto* gear = findItem("###category_settings", content->ID)) {
            plugin.menuFocus_.id = gear->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(4);
        }
    }
    ok &= check(GImGui->OpenPopupStack.Size == 1 && plugin.benchmarkSettingsCategory_ == bench::shooting,
                "The category gear opens its settings dialog.");
    dumpShot("benchmark_category_settings.png");
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && plugin.benchmarkSettingsCategory_ < 0, "Back closes the category settings.");

    // A mechanic's gear opens settings for that mechanic alone.
    if (const auto* list = mechanicsWindow()) {
        if (const auto* gear = findItem("###mechanic_settings", ImHashData(&powerRow, sizeof(powerRow), list->ID))) {
            plugin.menuFocus_.id = gear->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(4);
        }
    }
    ok &= check(GImGui->OpenPopupStack.Size == 1 && plugin.benchmarkSettingsEntry_ == powerShots,
                "A mechanic's gear opens its settings dialog.");
    dumpShot("benchmark_mechanic_settings.png");
    {
        // Its own barrier is kept apart from the category's, and one button returns it.
        const auto& plan = plugin.benchmarkHistory_.plan;
        ok &= check(plan.barrierFor(powerShots).difficulty == training::Difficulty::easy
                        && plan.barriers[bench::shooting].difficulty == training::Difficulty::hard,
                    "Opening the mechanic's settings changes nothing.");
    }
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && plugin.benchmarkSettingsEntry_ < 0, "Back closes the mechanic settings.");
    plugin.menuUsingController_ = false;
    plugin.benchmarkHistory_.plan.clearOverrides(powerShots);
    ok &= check(!plugin.benchmarkHistory_.plan.customized(powerShots), "Clearing the overrides follows the category again.");
    plugin.benchmarkHistory_.plan.setBarrier(powerShots, {training::Difficulty::easy, training::MovingBarrierMode::off});

    // 3. Category with a dropdown open (Dribbling -> Flicks, and Aerial Shots -> Flip Resets)
    plugin.benchmarkGroup_ = bench::dribbling;
    plugin.benchmarkDropdown_ = "Flicks";
    plugin.benchmarkHistory_.plan.choice(flickMusty).selected = true;
    plugin.benchmarkPreview_ = flickMusty;
    renderFrames(3);
    dumpShot("benchmark_dropdown.png");

    // Click to toggle a mechanic in the open dropdown and verify pointing updates preview
    if (const auto* contentWin = [&]() -> ImGuiWindow* {
        for (int wi = 0; wi < ImGui::GetCurrentContext()->Windows.Size; ++wi) {
            ImGuiWindow* w = ImGui::GetCurrentContext()->Windows[wi];
            if (w->Active && (w->Flags & ImGuiWindowFlags_ChildWindow)
                && std::string_view(w->Name).find("##menu_content") != std::string_view::npos)
                return w;
        }
        return nullptr;
    }()) {
        const int frontFlick = entryIndex("flick-front");
        const auto items = plugin.menuFocus_.items; // A copy: every render replaces the live list.
        for (const auto& item : items) {
            if (item.content && !item.popup && item.column == 2 && item.right - item.left > 100.f) {
                io.MousePos = {(item.left + item.right) * .5f, (item.top + item.bottom) * .5f};
                renderFrames(2);
                if (plugin.benchmarkPreview_ == frontFlick) {
                    clickAt(io.MousePos.x, io.MousePos.y);
                    break;
                }
            }
        }
        ok &= check(plugin.benchmarkHistory_.plan.choice(frontFlick).selected, "Clicking a dropdown mechanic toggles it.");
        ok &= check(plugin.benchmarkPreview_ == frontFlick, "Pointing at a mechanic updates the preview.");
        io.MousePos = {-1.f, -1.f};
        renderFrames(3);
        dumpShot("benchmark_no_recording.png");
        plugin.benchmarkHistory_.plan.choice(frontFlick).selected = false;
    }

    plugin.benchmarkGroup_ = bench::aerialShots;
    plugin.benchmarkDropdown_ = "Flip Resets";
    plugin.benchmarkHistory_.plan.choice(flipReset).selected = true;
    plugin.benchmarkPreview_ = flipReset;
    renderFrames(3);
    dumpShot("benchmark_aerial_dropdown.png");

    // The foot of a category's list adds a mechanic of your own to it.
    plugin.benchmarkGroup_ = bench::pinches;
    plugin.benchmarkDropdown_.clear();
    renderFrames(3);
    clickAt(998.f, 196.f); // The history icon beside Options.
    ok &= check(plugin.benchmarkView_ == View::history, "The history icon opens History.");
    plugin.menuUsingController_ = true;
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(plugin.benchmarkView_ == View::plan, "Back from there returns to the builder.");
    plugin.menuUsingController_ = false;
    plugin.benchmarkGroup_ = bench::pinches;
    renderFrames(3);
    for (int i = 0; i < 12; ++i) { io.MousePos = {640.f, 400.f}; io.MouseWheel = -2.f; renderFrames(1); }
    io.MouseWheel = 0.f;
    renderFrames(2);
    dumpShot("benchmark_add_own.png");
    if (const auto* list = mechanicsWindow()) {
        const int category = bench::pinches;
        if (const auto* add = findItem("###add_own", ImHashData(&category, sizeof(category), list->ID)))
            clickAt((add->left + add->right) * .5f, (add->top + add->bottom) * .5f);
    }
    ok &= check(plugin.benchmarkAddOpen_ && plugin.benchmarkDraft_.category == bench::pinches,
                "Add Your Own starts a mechanic in the list it sits under.");
    plugin.benchmarkAddOpen_ = false;
    io.MousePos = {-1.f, -1.f};
    renderFrames(3);

    // The Selected filter lists only what is picked, each with where it comes from.
    plugin.benchmarkSelectedOnly_ = true;
    plugin.benchmarkPreview_ = flickMusty;
    renderFrames(3);
    dumpShot("benchmark_selected.png");
    plugin.benchmarkSelectedOnly_ = false;
    renderFrames(2);

    // 4. Search: flat results across categories and dropdowns, controller focus not trapped
    std::snprintf(plugin.benchmarkSearch_, sizeof(plugin.benchmarkSearch_), "%s", "musty");
    renderFrames(3);
    dumpShot("benchmark_search.png");
    // Verify controller browsing works without getting trapped in the search box
    plugin.menuUsingController_ = true;
    plugin.menuFocus_.id = 0;
    renderFrames(2);
    plugin.menuPadEvents_ = training::menuDown;
    renderFrames(2);
    ok &= check(plugin.menuFocus_.id != 0, "Controller D-pad browses search results without trapping focus.");
    plugin.menuUsingController_ = false;
    plugin.benchmarkSearch_[0] = '\0';
    renderFrames(2);

    // 5. Add Mechanic dialog + save & delete consistency
    plugin.benchmarkDraft_ = {};
    plugin.benchmarkDraft_.name = "Dash Recovery";
    plugin.benchmarkDraft_.description = "Land clean and recover fast";
    plugin.benchmarkDraft_.category = bench::movement;
    plugin.benchmarkDraft_.setup = "ground-to-air";
    plugin.benchmarkDraft_.goal = false;
    plugin.benchmarkDraft_.resets = 1;
    plugin.benchmarkDraft_.airTouches = 2;
    plugin.benchmarkAddOpen_ = true;
    renderFrames(4);
    ok &= check(GImGui->OpenPopupStack.Size == 1, "Add Mechanic opens its dialog.");
    dumpShot("benchmark_add_dialog.png");

    plugin.menuUsingController_ = true;
    plugin.menuPadEvents_ = training::menuPlay;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && !plugin.benchmarkAddOpen_, "Save closes Add Mechanic.");
    ok &= check(plugin.benchmarkHistory_.custom.size() == 1
                && bench::entries().size() == bench::builtinCount + 1
                && plugin.benchmarkHistory_.plan.choices.size() == bench::entries().size(),
                "Saving adds custom mechanic and keeps plan choices sized.");
    plugin.menuUsingController_ = false;

    // Delete the custom mechanic via its trash button
    plugin.benchmarkGroup_ = bench::movement;
    renderFrames(3);
    for (const auto& item : plugin.menuFocus_.items) {
        if (item.content && !item.popup && (item.right - item.left) <= 31.f && item.top > 200.f && item.bottom < 640.f) {
            clickAt((item.left + item.right) * .5f, (item.top + item.bottom) * .5f);
            break;
        }
    }
    ok &= check(plugin.benchmarkHistory_.custom.empty()
                && bench::entries().size() == bench::builtinCount
                && plugin.benchmarkHistory_.plan.choices.size() == bench::builtinCount,
                "Deleting a custom mechanic erases its entry and plan choice.");

    // 6. Gear Options dialog (Count It / Don't Count bindings)
    io.MousePos = {-100.f, -100.f};
    renderFrames(2);
    plugin.menuUsingController_ = true;
    plugin.benchmarkOptionsOpen_ = true;
    renderFrames(4);
    ok &= check(GImGui->OpenPopupStack.Size == 1, "The gear opens Benchmark Options.");
    dumpShot("benchmark_options.png");
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && plugin.menuPage_ == AscendTraining::MenuPage::benchmark,
                "Back closes Benchmark Options and stays on the benchmark.");
    plugin.benchmarkOptionsOpen_ = true;
    renderFrames(3);
    plugin.pending_.reset();
    plugin.menuPadEvents_ = training::menuPlay;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && !plugin.pending_,
                "Done closes Benchmark Options without starting a run.");
    plugin.menuUsingController_ = false;

    // 7. History and Summary with new-format data
    plugin.benchmarkHistory_.runs = {
        run(now - 60 * day, 6, 4, 2),
        run(now - 40 * day, 7, 5, 3),
        run(now - 9 * day, 8, 6, 3),
        run(now - 5 * day, 9, 7, 4),
        run(now - 2 * day, 8, 6, 2, false),
        run(now - day, 10, 8, 4),
        run(now, 11, 9, 5)
    };
    plugin.benchmarkShown_ = 6;
    plugin.benchmarkView_ = View::summary;
    renderFrames(3);
    dumpShot("benchmark_summary.png");
    for (int i = 0; i < 12; ++i) { io.MousePos = {640.f, 400.f}; io.MouseWheel = -2.f; renderFrames(1); }
    io.MouseWheel = 0.f;
    renderFrames(2);
    dumpShot("benchmark_summary_end.png");
    plugin.benchmarkShown_ = 4;
    renderFrames(3);
    dumpShot("benchmark_summary_partial.png");
    plugin.benchmarkShown_ = 0;
    renderFrames(3);
    dumpShot("benchmark_summary_first.png");

    plugin.benchmarkView_ = View::plan;
    plugin.benchmarkGroup_ = bench::shooting;
    plugin.benchmarkPreview_ = powerShots;
    io.MousePos = {-1.f, -1.f};
    renderFrames(3);
    dumpShot("benchmark_plan.png");

    plugin.benchmarkView_ = View::history;
    plugin.benchmarkLegacy_ = {{1, "Evening practice", {}, {{now - 90 * day, {{3, 8}, {1, 6}}}}}};
    renderFrames(3);
    dumpShot("benchmark_history.png");
    plugin.menuUsingController_ = true;
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(plugin.menuPage_ == AscendTraining::MenuPage::benchmark && plugin.benchmarkView_ == View::home,
                "Back from History opened directly returns home.");

    // Saved benchmarks: the last one played is ready on home, with its history behind the stats button.
    {
        bench::Plan mine;
        mine.choice(powerShots) = {true, 12, 1};
        mine.choice(flickMusty) = {true, 12, 0};
        mine.choice(flipReset) = {true, 6, 0};
        mine.barriers[bench::shooting] = {training::Difficulty::hard, training::MovingBarrierMode::movingOpening};
        mine.bounces[bench::aerialShots] = false;
        auto& history = plugin.benchmarkHistory_;
        history.saved = {{"Evening set", mine, true}};
        bench::Plan big;
        for (int i = 0, picked = 0; i < static_cast<int>(bench::entries().size()) && picked < 30; ++i)
            if (!bench::shotsFor(bench::entries()[i], 1).empty()) big.choice(i) = {true, 6, 1}, ++picked;
        history.saved.push_back({"Everything", big});
        history.last = 0;
        ok &= check(bench::runsOf(history, mine).size() == 6, "Its finished runs are counted.");
        plugin.menuUsingController_ = false;
        plugin.benchmarkView_ = View::home;
        plugin.benchmarkTrail_.clear();
        renderFrames(3);
        dumpShot("benchmark_home.png");
        plugin.menuUsingController_ = true;
        renderFrames(3);
        dumpShot("benchmark_home_controller.png");

        plugin.benchmarkStats_ = 0;
        plugin.benchmarkTrail_ = {View::home};
        plugin.benchmarkView_ = View::progress;
        renderFrames(3);
        dumpShot("benchmark_stats.png");
        plugin.menuPadEvents_ = training::menuBack;
        renderFrames(3);
        ok &= check(plugin.benchmarkView_ == View::home, "Back from the stats returns home.");

        plugin.menuUsingController_ = false;
        renderFrames(3);

        // The sort button reorders the list. Recent puts the one played lately first, Name goes A to Z.
        {
            plugin.benchmarkSort_ = 2;
            renderFrames(3);
            dumpShot("benchmark_home_sort_name.png");
            plugin.benchmarkSort_ = 1;
            renderFrames(3);
            plugin.benchmarkSort_ = 0;
            renderFrames(3);
        }

        // Delete takes a hold. Letting go early keeps the benchmark, holding to the end removes it.
        if (const auto* content = contentWindow()) {
            const auto kept = history.saved;
            const int row = 0; // "Evening set", the one picked in the list.
            plugin.benchmarkSelected_ = row;
            renderFrames(3);
            const ImGuiID trashScope = ImHashData(&row, sizeof(row), content->ID);
            const ImGuiID trashId = ImHashStr("###delete_benchmark", 0, trashScope);
            const auto trash = [&] { return findItem("###delete_benchmark", trashScope); };
            const auto* bin = trash();
            ok &= check(bin, "Each saved benchmark has a delete button.");
            if (bin) {
                io.MousePos = {(bin->left + bin->right) * .5f, (bin->top + bin->bottom) * .5f};
                renderFrames(2);
                ok &= check(plugin.trashHold_.id == 0 && history.saved.size() == 2, "Hovering alone keeps the benchmark.");
                io.MouseDown[0] = true;
                renderFrames(2);
                ok &= check(plugin.trashHold_.id == trashId && history.saved.size() == 2, "A press starts the hold without deleting.");
                plugin.trashHold_.since = std::chrono::steady_clock::now() - std::chrono::milliseconds(300);
                renderFrames(1);
                dumpShot("benchmark_delete_hold.png");
                io.MouseDown[0] = false;
                renderFrames(3);
                ok &= check(history.saved.size() == 2 && plugin.trashHold_.id == 0, "Letting go early cancels the delete.");

                const auto binCenter = io.MousePos;
                io.MouseDown[0] = true;
                renderFrames(2);
                io.MousePos.x = 0.f;
                renderFrames(2);
                io.MousePos = binCenter;
                renderFrames(2);
                ok &= check(history.saved.size() == 2 && plugin.trashHold_.id == 0,
                            "Moving off the trash cancels the hold even if the mouse returns while down.");
                io.MouseDown[0] = false;
                renderFrames(2);

                io.MouseDown[0] = true;
                renderFrames(2);
                plugin.trashHold_.since = std::chrono::steady_clock::now() - std::chrono::milliseconds(700);
                renderFrames(1);
                io.MouseDown[0] = false;
                renderFrames(3);
                ok &= check(history.saved.size() == 1 && history.saved[0].name == "Everything", "Holding to the end deletes it.");
                io.MousePos = {-1.f, -1.f};
                history.saved = kept;
                plugin.benchmarkSelected_ = row;
                renderFrames(3);

                // A controller must keep confirm held while the trash has focus.
                plugin.menuUsingController_ = true;
                renderFrames(3);
                if (const auto* controllerBin = trash()) {
                    const auto deleteFocus = controllerBin->id;
                    plugin.menuFocus_.id = deleteFocus;
                    renderFrames(2);
                    const auto pressConfirm = [&] {
                        plugin.menuAcceptHeld_ = true;
                        plugin.menuPadEvents_ = training::menuAccept;
                        renderFrames(1);
                    };
                    for (int tap = 0; tap < 2; ++tap) {
                        pressConfirm();
                        ok &= check(history.saved.size() == 2 && plugin.trashHold_.id == trashId,
                                    "A controller press starts the hold.");
                        plugin.menuAcceptHeld_ = false;
                        renderFrames(1);
                    }
                    ok &= check(history.saved.size() == 2 && plugin.trashHold_.id == 0,
                                "Two controller taps leave the benchmark intact.");
                    pressConfirm();
                    plugin.menuPadEvents_ = training::menuLeft;
                    renderFrames(1);
                    ok &= check(plugin.menuFocus_.id != deleteFocus && plugin.trashHold_.id == 0,
                                "Moving controller focus away cancels the hold.");
                    plugin.menuFocus_.id = deleteFocus;
                    renderFrames(1);
                    ok &= check(plugin.trashHold_.id == 0, "Returning focus while held does not start a new hold.");
                    plugin.menuAcceptHeld_ = false;
                    renderFrames(1);
                    pressConfirm();
                    plugin.trashHold_.since = std::chrono::steady_clock::now() - std::chrono::milliseconds(300);
                    renderFrames(1);
                    dumpShot("benchmark_delete_controller_hold.png");
                    plugin.trashHold_.since = std::chrono::steady_clock::now() - std::chrono::milliseconds(700);
                    renderFrames(1);
                    ok &= check(history.saved.size() == 1 && history.saved[0].name == "Everything",
                                "Holding confirm deletes the focused benchmark.");
                    plugin.menuAcceptHeld_ = false;
                }
                plugin.menuUsingController_ = false;
                history.saved = kept;
                plugin.benchmarkSelected_ = row;
                plugin.trashHold_.id = 0;
                renderFrames(3);
            }
        }

        history.last = 1;
        plugin.benchmarkSelected_ = -1;
        plugin.benchmarkTrail_.clear();
        plugin.benchmarkView_ = View::home;
        renderFrames(3);
        dumpShot("benchmark_home_long.png");

        // The main button plays what home shows.
        history.last = 0;
        plugin.benchmarkSelected_ = -1;
        history.plan = {};
        plugin.menuUsingController_ = true;
        plugin.menuFocus_ = {}; // As when the page is first opened.
        renderFrames(3);
        plugin.menuPadEvents_ = training::menuAccept;
        renderFrames(3);
        ok &= check(plugin.resetArenaScroll_.exchange(false) && bench::sameSetup(history.plan, mine) && history.last == 0,
                    "Play on home starts the benchmark shown.");
        {
            std::lock_guard lock(plugin.uiMutex_);
            ok &= check(plugin.pending_ == AscendTraining::Action::benchmark, "As a benchmark run.");
            plugin.pending_.reset();
        }
        plugin.menuOpen_ = true;
        history.saved.clear();
        history.last = -1;
        plugin.benchmarkView_ = View::plan;
        plugin.benchmarkTrail_.clear();
        renderFrames(3);
    }

    // 8. A paused run: any unfinished mechanic can be picked next, and Quit asks first.
    const int frontFlick = entryIndex("flick-front");
    for (auto& c : plugin.benchmarkHistory_.plan.choices) c.selected = false;
    plugin.benchmarkHistory_.plan.choice(powerShots) = {true, 12, 1};
    plugin.benchmarkHistory_.plan.choice(flickMusty) = {true, 12, 0};
    plugin.benchmarkHistory_.plan.choice(flipReset) = {true, 6, 0};
    plugin.benchmarkHistory_.plan.choice(frontFlick) = {true, 6, 0};
    plugin.view_.benchmarkRunning = true;
    plugin.view_.canFlag = true;
    plugin.view_.benchmarkPlan = plugin.benchmarkHistory_.plan;
    plugin.view_.benchmarkPlan.setBarrier(powerShots, {training::Difficulty::easy, training::MovingBarrierMode::off});
    plugin.view_.benchmarkPlan.setBounces(flipReset, false);
    // Played in this order: Power Shots is done, Flip Reset was left part way, Musty Flick is on, Front Flick has not started.
    plugin.view_.benchmarkSteps = {{powerShots, 10, 12, 12, true, false}, {flipReset, 2, 3, 6, false, false},
                                   {flickMusty, 6, 8, 12, false, true}, {frontFlick, 0, 0, 6, false, false}};
    plugin.view_.benchmarkSoFar = run(now, 10, 6, 2);
    plugin.view_.benchmarkSoFar.mechanics[1].attempts = 8;
    plugin.view_.benchmarkSoFar.mechanics[2].goals = 2;
    plugin.view_.benchmarkSoFar.mechanics[2].attempts = 3;
    plugin.view_.benchmarkStep = plugin.view_.benchmarkSoFar.mechanics[1].name();
    plugin.view_.benchmarkMechanics = 4;
    plugin.menuUsingController_ = false;
    renderFrames(3);
    dumpShot("benchmark_running.png");

    plugin.menuUsingController_ = true;
    plugin.menuFocus_ = {};
    renderFrames(3);
    dumpShot("benchmark_running_controller.png");
    if (const auto* content = contentWindow()) {
        const int step = 1;
        const auto* next = findItem("###play_next", ImHashData(&step, sizeof(step), content->ID));
        ok &= check(next, "An unfinished mechanic is a button.");
        const int done = 0, current = 2;
        ok &= check(!findItem("###play_next", ImHashData(&done, sizeof(done), content->ID))
                        && !findItem("###play_next", ImHashData(&current, sizeof(current), content->ID)),
                    "Finished and current mechanics are not buttons.");
        if (next) {
            plugin.menuFocus_.id = next->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(3);
            ok &= check(plugin.benchmarkJump_ == step, "Picking an unfinished mechanic asks to play it.");
            ok &= check(plugin.resetArenaScroll_.exchange(false), "Picking an unfinished mechanic resumes the game.");
            plugin.benchmarkJump_ = -1;
            plugin.menuOpen_ = true;
        }
        if (const auto* end = findItem("###benchmark_end_save", content->ID)) {
            plugin.menuFocus_.id = end->id;
            plugin.menuPadEvents_ = training::menuAccept;
            renderFrames(3);
            ok &= check(plugin.benchmarkQuit_ == AscendTraining::BenchmarkQuit::save && plugin.menuOpen_,
                        "End & Save keeps what was played.");
            plugin.benchmarkQuit_ = AscendTraining::BenchmarkQuit::none;
        } else {
            ok &= check(false, "End & Save is on the page.");
        }
    }

    plugin.menuUsingController_ = true;
    plugin.benchmarkQuitOpen_ = true;
    renderFrames(4);
    dumpShot("benchmark_quit.png");
    ok &= check(plugin.benchmarkQuit_ == AscendTraining::BenchmarkQuit::none, "Opening Quit does not end the run.");
    plugin.menuPadEvents_ = training::menuPlay;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 1 && plugin.menuOpen_, "The footer's Resume button waits behind the quit prompt.");
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(GImGui->OpenPopupStack.Size == 0 && plugin.benchmarkQuit_ == AscendTraining::BenchmarkQuit::none,
                "Back in the quit prompt keeps playing.");

    plugin.benchmarkQuitOpen_ = true;
    renderFrames(3);
    plugin.menuPadEvents_ = training::menuAccept;
    renderFrames(2);
    ok &= check(plugin.benchmarkQuit_ == AscendTraining::BenchmarkQuit::save && plugin.menuOpen_,
                "Save answers while the menu stays open.");
    plugin.benchmarkQuit_ = AscendTraining::BenchmarkQuit::none;

    // Left for another mode: the prompt must be answered, then that mode starts.
    plugin.view_ = savedView;
    const auto before = plugin.benchmarkHistory_.runs.size();
    plugin.benchmarkUnsaved_ = run(now, 10, 6, 1, false);
    plugin.benchmarkNext_ = AscendTraining::Action::startFreeplayMode;
    renderFrames(4);
    dumpShot("benchmark_unsaved.png");
    plugin.menuPadEvents_ = training::menuBack;
    renderFrames(3);
    ok &= check(plugin.benchmarkUnsaved_.has_value() && GImGui->OpenPopupStack.Size == 1, "Back cannot discard unsaved attempts.");
    plugin.menuUsingController_ = true;
    renderFrames(2);
    plugin.menuPadEvents_ = training::menuAccept;
    renderFrames(3);
    ok &= check(!plugin.benchmarkUnsaved_ && plugin.benchmarkHistory_.runs.size() == before + 1
                && !plugin.benchmarkHistory_.runs.back().complete, "Save keeps the attempts as a partial run.");
    ok &= check(!plugin.benchmarkNext_, "The chosen mode follows the answer.");

    plugin.menuUsingController_ = savedController;
    plugin.menuOpen_ = true;
    bench::setPowerPool({});
    bench::setCustomEntries({});
    plugin.benchmarkHistory_ = {};
    plugin.benchmarkLegacy_.clear();
    plugin.benchmarkView_ = View::home;
    plugin.benchmarkTrail_.clear();
    plugin.benchmarkEditing_ = plugin.benchmarkStats_ = -1;
    plugin.benchmarkPreview_ = -1;
    plugin.benchmarkGroup_ = -1;
    plugin.benchmarkDropdown_.clear();
    plugin.benchmarkSearch_[0] = '\0';
    plugin.benchmarkAddOpen_ = false;
    plugin.benchmarkDraft_ = {};
    plugin.view_ = savedView;
    {
        std::lock_guard lock(plugin.uiMutex_);
        plugin.pending_.reset();
    }
    io.MousePos = {-100.f, -100.f};
}
