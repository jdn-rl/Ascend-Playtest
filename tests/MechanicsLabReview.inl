// Mechanics Lab pages, opened from Home. Included by UiReviewCheck.cpp.
{
    using Page = ascend::lab::Session::Page;
    using ascend::lab::Mechanic;
    auto& session = plugin.mechanicsLab_;
    const auto open = [&](Page page, float turn = 2.f) {
        session.menu.page = page;
        session.menu.turn = turn;
        session.menu.row = -1;
        plugin.menuFocus_ = {};
        // A clip needs a moment to decode its first picture.
        renderFrames(3);
        for (int i = 0; page != Page::path && i < 60 && !plugin.labClipTexture_ && !plugin.labClip_.failed(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            renderFrames(1);
        }
        for (int i = 0; page != Page::path && i < 45; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            renderFrames(1);
        }
    };
    open(Page::path);
    dumpShot("mechanics_lab.png");
    open(Page::path, .12f);
    dumpShot("lab_path_arriving.png");
    session.progress.of(Mechanic::halfFlip) = {.steps = 7, .mastered = true, .clean = 14, .attempts = 22, .wins = 3};
    session.progress.of(Mechanic::speedFlip) = {.steps = 3};
    session.progress.of(Mechanic::fastAerial) = {.placed = true};
    session.progress.raceBest = 2.61f;
    open(Page::path);
    dumpShot("lab_path_progress.png");
    plugin.menuUsingController_ = true;
    open(Page::path);
    dumpShot("lab_path_controller.png");
    plugin.menuUsingController_ = false;
    for (const auto& [mechanic, name] : {std::pair{Mechanic::halfFlip, "half_flip"}, {Mechanic::speedFlip, "speed_flip"},
                                         {Mechanic::fastAerial, "fast_aerial"}, {Mechanic::dribble, "dribble"}, {Mechanic::ceilingShot, "ceiling"},
                                         {Mechanic::airRoll, "air_roll"}, {Mechanic::flipReset, "flip_reset"}, {Mechanic::flick45, "flick"},
                                         {Mechanic::frontFlick, "front_flick"}, {Mechanic::musty, "musty"}, {Mechanic::groundAirDribble, "ground_air_dribble"}}) {
        session.menu.mechanic = mechanic;
        open(Page::mechanic);
        dumpShot((std::string("lab_") + name + ".png").c_str());
        ok &= check(!plugin.menuFreePlayAllowed_.load(), "No Freeplay shortcut below the Lab's first page.");
    }
    const auto play = [&] {
        session.request.reset();
        plugin.menuPadEvents_.fetch_or(training::menuStart);
        renderFrames(2);
        plugin.menuPadEvents_ = 0;
        if (!session.request) click({mainWin->Pos.x + mainWin->Size.x - 90.f, mainWin->Pos.y + mainWin->Size.y - 36.f});
    };
    if (!training::sharableMode()) {
        open(Page::horse);
        dumpShot("lab_horse.png");
        session.progress.horseGames = 4; session.progress.horseWins = 1; session.progress.horseBest = 7;
        plugin.menuUsingController_ = true;
        open(Page::horse);
        dumpShot("lab_horse_controller.png");
        plugin.menuUsingController_ = false;
        play();
        ok &= check(session.request && session.request->mode == ascend::lab::Mode::horse, "Play starts H-O-R-S-E.");
    }
    // The primary action reaches the game thread right away, with the menu still open.
    session.menu.mechanic = Mechanic::halfFlip;
    open(Page::mechanic);
    play();
    ok &= check(session.request && session.request->kind == ascend::lab::Request::Kind::start
                && session.request->mechanic == Mechanic::halfFlip, "Learn starts the lesson.");
    session.request.reset();
    plugin.menuUsingController_ = true;
    plugin.menuPadEvents_.fetch_or(training::menuBack);
    renderFrames(2);
    ok &= check(session.menu.page == Page::path && plugin.menuPage_ == AscendTraining::MenuPage::lab, "Back returns to the path.");
    plugin.menuUsingController_ = false;
    plugin.view_.labRunning = true;
    plugin.view_.labStep = "Cancel the flip";
    open(Page::path);
    dumpShot("lab_running.png");
    plugin.view_.labRunning = false;
    // Sensei's Lines: the popup on B, on the line he just said, with its lesson around it.
    {
        const auto file = std::filesystem::temp_directory_path() / "AscendUiReviewLines.txt";
        std::filesystem::remove(file);
        auto& book = plugin.senseiVoice_.lines();
        book.load(file);
        const std::string intro = ascend::lab::text::step(ascend::lab::fullDrill(Mechanic::halfFlip)).intro[0];
        const std::string opening = ascend::lab::text::step(ascend::lab::drillsFor(Mechanic::halfFlip).front()).intro[0];
        const std::string why = ascend::lab::text::mechanics[static_cast<std::size_t>(Mechanic::halfFlip)].why;
        const auto typeText = [&](std::string_view words) {
            for (const char c : words) io.AddInputCharacter(static_cast<ImWchar>(c));
            renderFrames(2);
        };
        const auto enter = [&] {
            plugin.menuPadEvents_.fetch_or(training::menuEnter);
            renderFrames(2);
        };
        const auto popup = [] {
            const ImGuiWindow* found = nullptr;
            for (const auto* window : ImGui::GetCurrentContext()->Windows)
                if (window->Active && std::string_view(window->Name) == "Sensei Lines##modal") found = window;
            return found;
        };
        session.menu.mechanic = Mechanic::halfFlip;
        open(Page::mechanic);
        book.heard(why);
        plugin.linesModalOpen_ = true;
        renderFrames(8);
        dumpShot("lab_lines.png");
        ok &= check(popup() && session.menu.editor.group == static_cast<int>(Mechanic::halfFlip), "The popup opens on this lesson's lines.");
        ok &= check(session.menu.editor.current == why && io.WantTextInput, "The line he just said is ready to type over.");
        ok &= check(session.editingLines.load(), "The lesson holds while the popup is up.");
        // Typing for real: what is selected is replaced, and leaving the box keeps the words.
        typeText("Zq");
        dumpShot("lab_lines_typing.png");
        const auto* window = popup();
        click({window->Pos.x + window->Size.x * .5f, window->Pos.y + 30.f});
        renderFrames(2);
        ok &= check(book.saidFor(why) == std::optional<std::string>{"Zq"} && book.saved(), "Typing replaces the line and leaving the box saves it.");
        // A box clicked into later saves too.
        const std::string second = ascend::lab::text::step(ascend::lab::drillsFor(Mechanic::halfFlip).front()).yourTurn;
        const auto middle = [&] { return ImVec2{popup()->Pos.x + popup()->Size.x * .5f, popup()->Pos.y + 30.f}; };
        click({640.f, 450.f}); // The second line of the first lesson, in the 1280x720 review window.
        renderFrames(2);
        typeText("Fixed.");
        click(middle());
        renderFrames(2);
        ok &= check(book.saidFor(second).has_value() && book.saidFor(second)->find("Fixed.") != std::string::npos,
                    "A second box saves what was typed into it.");
        book.restore(second);
        // A cut, a new line, and a changed one together.
        book.mark(opening, true);
        book.add(opening, "Watch my nose as I turn.");
        renderFrames(3);
        dumpShot("lab_lines_changes.png");
        // Step requests: a new step with a name and a line, and one to remove.
        {
            const int m = static_cast<int>(Mechanic::halfFlip);
            const auto drills = ascend::lab::drillsFor(Mechanic::halfFlip);
            const auto fresh = book.addStep(m, ascend::lab::stepKey(drills[0]));
            book.setStepName(fresh, "Land it clean");
            book.add(fresh, "Land on all four wheels.");
            book.drop(ascend::lab::stepKey(drills[1]), true);
            renderFrames(3);
            dumpShot("lab_lines_steps.png");
            session.menu.editor.focus = "name:" + fresh;
            renderFrames(3);
            dumpShot("lab_lines_new_step.png");
            session.menu.editor.group = -1;
            renderFrames(3);
            dumpShot("lab_lines_step_summary.png");
            session.menu.editor.group = m;
            book.removeStep(fresh);
            book.drop(ascend::lab::stepKey(drills[1]), false);
        }
        plugin.menuUsingController_ = true;
        plugin.menuPadEvents_.fetch_or(training::menuBack);
        renderFrames(3);
        ok &= check(!plugin.linesModalOpen_ && !session.editingLines.load(), "Back closes the popup and the lesson goes on.");
        plugin.menuUsingController_ = false;
        // Add Line under the line he said, type, save. Then start another and throw it away before saving.
        const ImVec2 addOnTop{889.f, 152.f}, deleteSecond{986.f, 255.f}; // In the 1280x720 review window.
        book.restore(why);
        plugin.linesModalOpen_ = true;
        renderFrames(8);
        const auto before = book.additions().size();
        click(addOnTop);
        renderFrames(4);
        typeText("One more thing.");
        dumpShot("lab_lines_adding.png");
        click({popup()->Pos.x + popup()->Size.x * .5f, popup()->Pos.y + 30.f});
        renderFrames(2);
        ok &= check(book.additions().size() == before + 1 && book.addedAfter(why) == std::vector<std::string>{"One more thing."},
                    "Add Line writes a new line after the one above it.");
        click(addOnTop);
        renderFrames(4);
        typeText("Never wanted.");
        click(deleteSecond);
        renderFrames(3);
        ok &= check(book.additions().size() == before + 1 && session.menu.editor.newAfter.empty(), "Delete throws away a line still being written.");
        book.set(why, "Zq");
        plugin.linesModalOpen_ = false;
        renderFrames(2);
        // A click outside drops what was being typed.
        plugin.linesModalOpen_ = true;
        renderFrames(8);
        typeText("Never kept");
        click({20.f, 20.f});
        renderFrames(2);
        ok &= check(!plugin.linesModalOpen_ && book.saidFor(why) == std::optional<std::string>{"Zq"}, "A click outside saves no draft.");
        // B with the menu shut: only the popup, and Enter saves.
        if (training::developerFeaturesEnabled()) {
            book.restoreAll();
            book.heard(intro);
            open(Page::path);
            plugin.openStandaloneLines_ = true;
            plugin.openLinesRequested_ = true;
            renderFrames(8);
            ok &= check(popup() && session.menu.editor.current == intro, "B opens on the line he just said.");
            typeText("Back up, then flip over.");
            dumpShot("lab_lines_standalone.png");
            // Enter, as it arrives in the game: from ImGui and from the game's own input.
            const int enterWas = std::exchange(io.KeyMap[ImGuiKey_Enter], VK_RETURN);
            io.KeysDown[VK_RETURN] = true;
            enter();
            io.KeysDown[VK_RETURN] = false;
            renderFrames(30);
            ok &= check(plugin.linesModalOpen_ && book.saidFor(intro) == std::optional<std::string>{"Back up, then flip over."},
                        "Enter saves and keeps the popup up.");
            enter();
            ok &= check(!plugin.linesModalOpen_ && !plugin.linesStandalone_, "A second Enter closes it.");
            io.KeyMap[ImGuiKey_Enter] = enterWas;
            book.load(file.parent_path() / "no such folder" / "lines.txt");
            book.set(why, "This one cannot be written.");
            plugin.linesStandalone_ = false;
            plugin.linesModalOpen_ = true;
            renderFrames(8);
            dumpShot("lab_lines_save_failed.png");
            plugin.linesModalOpen_ = false;
            renderFrames(2);
            book.restoreAll();
            book.load(file);
        }
        open(Page::path);
        std::filesystem::remove(file);
    }
    session.progress = {};
}
