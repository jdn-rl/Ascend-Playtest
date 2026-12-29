int UiReviewRunner::run()
{
    // One entry per minimized/expanded HUD the plugin can show.
    struct HudScene { const char* name; void (*setup)(UiReviewRunner&); };
    const HudScene hudScenes[]{
        {"practice", [](UiReviewRunner& r) { r.reset(); }},
        {"timed", [](UiReviewRunner& r) { r.reset(); r.timed(); }},
        {"time_attack", [](UiReviewRunner& r) { r.reset(); r.p.attemptSettings_.mode = 2; }},
        {"survival", [](UiReviewRunner& r) { r.reset(); r.p.attemptSettings_.mode = 3; }},
        {"benchmark", [](UiReviewRunner& r) { r.reset(); r.benchmark(); }},
        {"benchmark_hint", [](UiReviewRunner& r) {
            r.reset();
            r.benchmark();
            r.p.benchmarkRun_.hintShown = true;
            r.p.benchmarkRun_.last.open = true;
            r.p.benchmarkRun_.last.made = false;
            r.p.benchmarkRun_.last.scored = true;
            r.p.usingController_ = true;
        }},
        {"benchmark_intro", [](UiReviewRunner& r) {
            r.reset();
            r.benchmark();
            r.p.benchmarkRun_.introAlpha = 1.f;
            r.p.benchmarkRun_.introDismissed = false;
            r.p.usingController_ = true;
        }},
        {"aerial", [](UiReviewRunner& r) { r.reset(); r.p.attemptSettings_.exercise = training::Exercise::aerialShots; }},
        {"aerial_setup", [](UiReviewRunner& r) {
            r.reset();
            r.p.attemptSettings_.exercise = training::Exercise::aerialShots;
            r.p.attemptSettings_.aerialSetups = 1 << 5;
            r.p.attemptShot_.ball.y = -4500.f;
            r.p.sessionPlayedSeconds_ = 754.6;
        }},
        {"warmup_shots", [](UiReviewRunner& r) { r.reset(); r.warmup(); }},
        {"freeplay", [](UiReviewRunner& r) { r.reset(); r.freeplay(0); }},
        {"freeplay_timed", [](UiReviewRunner& r) { r.reset(); r.freeplay(5); }},
        {"warmup_freeplay", [](UiReviewRunner& r) { r.reset(); r.warmup(); r.p.warmup_.index = 0; r.freeplay(5); }},
        {"daily", [](UiReviewRunner& r) { r.reset(); r.p.dailyActive_ = true; r.p.dailyElapsed_ = 83.25; r.p.progress_.dailyShotType = "Double Tap"; }},
        {"defense", [](UiReviewRunner& r) { r.reset(); r.defense(AscendTraining::DefenseSession::Kind::bots); }},
        {"focused", [](UiReviewRunner& r) {
            r.reset();
            r.defense(AscendTraining::DefenseSession::Kind::recorded);
            auto& d = *r.p.defense_;
            d.openings = defense::recorded::focusedOpenings(0);
            d.play = defense::recorded::buildPlay(*d.openings[0].special, 0, {});
            d.playlist.start(d.openings.size());
            d.order.resize(d.openings.size());
            r.p.sessionBestStreak_ = 4;
        }},
        {"ground", [](UiReviewRunner& r) { r.reset(); r.defense(AscendTraining::DefenseSession::Kind::groundGame); }},
        {"offense", [](UiReviewRunner& r) { r.reset(); r.defense(AscendTraining::DefenseSession::Kind::matchFlow); }},
    };

    auto& w = hudstub::world();
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        if (!ok) { ++failures; std::cerr << "FAILED: " << what << '\n'; }
    };
    check(p.hudAtlas_->IsLoadedForCanvas(), "HUD atlas failed to load");
    const auto expansion = [&]() -> float& { return p.freeplay_ ? p.freeplay_->hudExpansion : p.trainingHudExpansion_; };
    // Draws a frame as if a quarter second passed.
    const auto step = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            const auto before = Clock::now() - std::chrono::milliseconds(250);
            p.trainingHudLastFrame_ = before;
            if (p.freeplay_) p.freeplay_->hudLastFrame = before;
            frame();
        }
    };
    const auto result = [&](AscendTraining::Outcome outcome) {
        p.lastHudShotResult_ = outcome;
        p.hudShotResultUntil_ = Clock::now() + std::chrono::seconds(5);
    };
    const auto card = [&](training::hud::Announcement next, float age) {
        p.announcement_.show(std::move(next));
        p.announcement_.advance(age);
    };
    using training::hud::Icon;

    // Only Freeplay minimizes by default.
    for (const auto& scene : hudScenes) {
        scene.setup(*this);
        expand(1.f);
        const auto longAgo = Clock::now() - std::chrono::minutes(2);
        p.trainingHudOpened_ = longAgo;
        if (p.freeplay_) p.freeplay_->hudOpened = longAgo;
        step(4);
        check(expansion() == (p.freeplay_ ? 0.f : 1.f), std::string{scene.name} + " minimized by the wrong rule");
        p.dailyActive_ = false;
    }
    // The other modes keep their small layouts, so the rest of the review still covers them.
    training::hud::minimizeOutsideFreeplay = true;

    for (const auto& scene : hudScenes) {
        const std::string name = scene.name;
        scene.setup(*this);
        crop("full_" + name, 0, 0, 480, 420);
        if (name == "focused") {
            const int x = w.width / 2 - 125, y = w.height / 5 - 60;
            const auto popupPixels = [&] {
                int count = 0;
                for (int row = y; row < y + 120; ++row)
                    for (int col = x; col < x + 250; ++col)
                        count += w.painted[row * w.width + col] != 0;
                return count;
            };
            const int base = popupPixels();
            auto& retryAt = p.defense_->retryPopupAt;
            retryAt = Clock::now() - std::chrono::milliseconds(60);
            crop("focused_retry_enter", x, y, 250, 120);
            retryAt = Clock::now() - std::chrono::milliseconds(420);
            crop("focused_retry", x, y, 250, 120);
            check(popupPixels() > base && popupPixels() < 3500, "Focused retry paints lettering without a panel");
            retryAt = Clock::now() - std::chrono::milliseconds(1000);
            crop("focused_retry_exit", x, y, 250, 120);
            retryAt = Clock::now() - std::chrono::seconds(2);
            frame();
            check(popupPixels() == base, "Focused retry popup expires");
            retryAt = {};
        }
        expand(0.f);
        crop("mini_" + name, 0, 0, 240, 105, 4);

        // Results tint the minimized HUD and never open it.
        result(AscendTraining::Outcome::goal);
        p.progress_.noticeUntil = Clock::now() + std::chrono::seconds(5);
        if (p.freeplay_) {
            p.freeplay_->barrierFeedbackUntil[0] = Clock::now() + std::chrono::seconds(5);
            p.freeplay_->barrierFeedbackColor[0] = training::scoredBlockerIndex;
        }
        step(4);
        check(expansion() == 0.f, name + " opened on a goal or record");
        result(AscendTraining::Outcome::missed);
        step(4);
        check(expansion() == 0.f, name + " opened on a miss");

        // Holding the menu bind leaves it shut. Letting go before the menu opens shows it, and so does pausing.
        p.menuHintButton_ = 2;
        p.menuShortcutHoldProgress_ = .5f;
        step(4);
        check(expansion() == 0.f, name + " opened while the menu bind was still held");
        p.menuShortcutHoldProgress_ = 0.f;
        p.hudPeekUntil_ = Clock::now() + std::chrono::seconds(5);
        step(4);
        check(expansion() == 1.f, name + " stayed minimized after the menu bind was let go early");
        p.hudPeekUntil_ = {};
        scene.setup(*this);
        expand(0.f);
        w.paused = true;
        step(4);
        check(expansion() == 1.f, name + " stayed minimized while paused");
        w.paused = false;
        p.dailyActive_ = false;
    }

    // A workshop map's warmup clock stays open, as Bot Matches' does.
    reset();
    warmup();
    p.progress_.playlist.stop();
    p.warmup_.queue[1] = training::workshopWarmupBlock;
    p.workshop_ = AscendTraining::WorkshopRuntime{"map", "Dribble Challenge 2", {}, "N", 1};
    crop("warmup_workshop", 0, 0, 480, 420, 2);

    // Every button as a HUD prompt, for both controller types.
    for (const bool playStation : {true, false}) {
        for (int button = 1; button <= 16; ++button) {
            reset();
            p.playStationGlyphs_ = playStation;
            p.menuHintButton_ = button;
            p.menuHint_.clear();
            p.menuShortcutHoldProgress_ = .5f;
            crop((playStation ? "pad_ps_" : "pad_xbox_") + std::to_string(button), 0, 0, 480, 420, 1);
        }
    }
    p.playStationGlyphs_ = false;

    reset(); timed(); expand(0.f); p.timedSessionRemaining_ = 20.5f; step(4);
    check(expansion() == 0.f, "timed opened before 20 seconds");
    p.timedSessionRemaining_ = 19.9f; step(4);
    check(expansion() == 1.f, "timed stayed minimized at 20 seconds");

    reset(); timed(); expand(0.f); result(AscendTraining::Outcome::goal); crop("tint_mini_goal", 0, 0, 240, 105, 4);
    result(AscendTraining::Outcome::missed); crop("tint_mini_miss", 0, 0, 240, 105, 4);
    expand(1.f); crop("tint_full_miss", 0, 0, 480, 420);
    result(AscendTraining::Outcome::goal); crop("tint_full_goal", 0, 0, 480, 420);
    reset(); freeplay(5); p.freeplay_->barrierFeedbackUntil[0] = Clock::now() + std::chrono::seconds(5);
    p.freeplay_->barrierFeedbackColor[0] = training::blockedBlockerIndex;
    crop("tint_freeplay_miss", 0, 0, 480, 420);
    expand(0.f); crop("tint_freeplay_mini_miss", 0, 0, 240, 105, 4);
    for (int color : {0, 2, 3, 4}) { reset(); timed(); accent(color); crop("color_" + std::to_string(color), 0, 0, 480, 420); }

    // The live board HUD always receives the Dark palette.
    const int appearances = training::board::enabled ? 1 : static_cast<int>(training::appearanceNames.size());
    for (int appearance = 0; appearance < appearances; ++appearance) {
        reset(); timed(); p.hudPalette_ = training::menuPalette(appearance, 1);
        crop("appearance_" + std::to_string(appearance), 0, 0, 480, 420);
    }

    reset(); timed(); p.timedSessionRemaining_ = 3.92f; crop("countdown_3s", 0, 0, 480, 420);
    p.timedSessionRemaining_ = 0.f; p.timedFinalShotActive_ = true; crop("countdown_zero", 0, 0, 480, 420);
    reset(); freeplay(5); p.freeplay_->session.advance(224., true); crop("countdown_freeplay", 0, 0, 480, 420);

    for (int i = 0; i <= 5; ++i) {
        reset(); timed(); expand(i * .2f);
        // Capture the requested expansion phase independent of canvas clear time.
        p.trainingHudLastFrame_ = {};
        crop("expand_" + std::to_string(i), 0, 0, 480, 420);
    }

    const char* corners[]{"tl", "tr", "bl", "br"};
    const training::HudCorner cornerValues[]{training::HudCorner::topLeft, training::HudCorner::topRight,
                                             training::HudCorner::bottomLeft, training::HudCorner::bottomRight};
    for (int c = 0; c < 4; ++c) {
        reset(); timed(); p.hudCorner_ = cornerValues[c]; p.menuHintButton_ = 2; p.menuShortcutHoldProgress_ = .6f;
        shot(std::string{"corner_hold_"} + corners[c]);
        reset(); freeplay(5); p.hudCorner_ = cornerValues[c]; w.paused = true; p.menuHintButton_ = 2;
        shot(std::string{"corner_paused_"} + corners[c]);
        w.paused = false;
    }
    for (const auto& [width, height] : {std::pair{1280, 720}, std::pair{1024, 768}}) {
        w.width = width; w.height = height;
        reset(); p.attemptSettings_.mode = 2; p.hudCorner_ = training::HudCorner::topRight;
        p.menuHintButton_ = 2; p.menuShortcutHoldProgress_ = .6f;
        p.progress_.noticeUntil = Clock::now() + std::chrono::seconds(5);
        shot("size_" + std::to_string(width));
        reset(); freeplay(5);
        card({.icon = Icon::aerial, .title = "Fast Aerial Redirects", .lead = "Up next", .detail = "Block 3 of 12   Grand Champion"}, 1.f);
        shot("size_card_" + std::to_string(width));
    }
    w.width = 1920; w.height = 1080;

    const training::hud::Announcement next{.icon = Icon::doubleTaps, .title = "Double Taps", .lead = "Up next", .detail = "Drill 2 of 4   3 min"};
    for (int ms : {40, 120, 200, 280, 380, 900, 2450, 2540}) {
        reset(); warmup(); card(next, ms / 1000.f);
        crop("card_" + std::to_string(ms), 660, 0, 600, 140, 1);
    }
    reset(); warmup(); card(next, 1.f); shot("card_screen");
    for (const bool goals : {false, true}) {
        reset();
        if (goals) timed();
        p.progress_.streak = 12;
        p.progress_.noticeUntil = Clock::now() + std::chrono::seconds(5);
        crop(goals ? "record_goals" : "record_streak", 660, 0, 600, 140, 1);
    }
    const std::pair<Icon, const char*> icons[]{{Icon::striker, "Striker"}, {Icon::defense, "Defense"}, {Icon::ground, "Ground Game"},
                                               {Icon::offense, "Offense"}, {Icon::freeplay, "Freeplay"}, {Icon::warmup, "Warmup"}};
    for (const auto& [icon, title] : icons) {
        reset(); card({.icon = icon, .title = title, .lead = "Up next", .detail = "Block 2 of 4"}, 1.f);
        crop(std::string{"icon_"} + title, 760, 0, 400, 140, 1);
    }
    if constexpr (training::board::enabled) {
        w.bright = true;
        w.width = 1280; w.height = 720;
        for (int color = 0; color < static_cast<int>(training::accentNames.size()); ++color) {
            reset(); timed(); accent(color);
            crop(std::string{"bright_"} + training::accentNames[color], 0, 0, 245, 275, 1);
            // Sample the flat plate below the icon stack inside its left padding.
            constexpr auto alpha = training::board::hudOpacity;
            const auto sample = (61 * w.width + 24) * 4;
            check(std::abs(w.pixels[sample + 2] - (23.f * alpha + 255.f * (1.f - alpha))) < 2.f,
                  "HUD panel did not blend at its configured opacity");
        }
        reset(); timed(); accent(training::yellowAccent); result(AscendTraining::Outcome::goal);
        crop("bright_goal", 0, 0, 245, 275, 1);
        result(AscendTraining::Outcome::missed);
        crop("bright_miss", 0, 0, 245, 275, 1);
        expand(0.f);
        crop("bright_mini_miss", 0, 0, 160, 100, 1);

        reset(); accent(training::yellowAccent); p.hudCorner_ = training::HudCorner::topRight;
        p.l3FlagHoldProgress_ = .6f; w.paused = false;
        crop("bright_flag_prompt", 495, 0, 290, 110, 1);
        p.l3FlagHoldProgress_ = 0.f;
        w.paused = true;
        crop("bright_pause_launcher", 0, 0, 250, 90, 1);

        reset(); accent(6); p.attemptSettings_.mode = 2;
        p.progress_.timeAttackDeltaUntil = Clock::now() + std::chrono::seconds(1);
        p.progress_.timeAttackDeltaAmount = 3.f;
        p.progress_.timeAttackBonusFlags = training::timeAttackCleanBonusFlag | training::timeAttackPowerBonusFlag;
        crop("bright_time_attack_bonus", 465, 0, 350, 114, 1);
        p.progress_.timeAttackDeltaAmount = -2.f;
        result(AscendTraining::Outcome::missed);
        crop("bright_time_attack_penalty", 465, 0, 350, 114, 1);

        reset(); p.dailyActive_ = true; p.progress_.dailyRace = true; p.dailyElapsed_ = 83.25;
        p.progress_.dailyShotType = "Double Tap";
        crop("bright_daily_race", 0, 0, 270, 355, 1);
        reset(); card(next, 1.f); accent(7);
        crop("bright_warmup_card", 435, 0, 410, 120, 1);

        // Exercise the high-resolution glyphs above 2x without downscaling the capture.
        w.width = 3840; w.height = 2160;
        reset(); timed(); accent(training::yellowAccent);
        crop("bright_timed_2160p", 0, 0, 620, 720, 1);
        w.width = 1920; w.height = 1080;

        reset(); timed(); christmas();
        crop("christmas_timed", 0, 0, 330, 240, 3);
        reset(); christmas(); card(next, 1.f);
        crop("christmas_card", 435, 0, 410, 120, 2);
        reset(); freeplay(0); christmas(); expand(1.f);
        crop("christmas_freeplay", 0, 0, 330, 240, 3);
        w.bright = false;
    }
    // Freestyle: the score and its popups left of the car, a miss, a new best and the wait before a go.
    const auto freestyle = [&](int width, int height) {
        reset();
        w.width = width; w.height = height;
        p.progress_.playlist.stop();
        p.progress_.freestyleRecords.set("own-1", {1140, 6});
        auto& run = p.freestyle_.emplace();
        run.server = 1;
        run.waiting = false;
        return &run;
    };
    for (const int mode : {training::aim::unlimited, training::aim::timed}) {
        auto& run = *freestyle(1280, 720);
        auto& aim = run.aim.emplace();
        aim.options.mode = mode;
        aim.hits = 8;
        aim.chain = aim.longest = mode == training::aim::timed ? 7 : 4;
        aim.points = 1125;
        aim.misses = 1;
        aim.prior = mode == 2 ? 1400 : 9;
        aim.elapsed = 22.f;
        aim.attempt.main.spot = {350.f, 400.f, 110.f};
        shot(mode == training::aim::timed ? "aim_timed" : "aim_unlimited");
        run.endedAt = Clock::now() - std::chrono::milliseconds(110);
        aim.attempt.hit = true;
        aim.attempt.triple = mode == training::aim::timed;
        aim.attempt.gain = 450;
        shot(mode == training::aim::timed ? "aim_triple" : "aim_hit");
        aim.attempt.hit = false;
        if (mode == training::aim::unlimited) {
            run.aimMissAt = Clock::now() - std::chrono::milliseconds(120);
            aim.chain = 0;
            shot("aim_miss");
        }
    }
    const auto earn = [&](AscendTraining::FreestyleRuntime& run, float secondsAgo, const char* words, int points, bool big = false) {
        run.lines.push_back({static_cast<int>(run.lines.size()) + 1, words, points,
            Clock::now() - std::chrono::milliseconds(static_cast<int>(secondsAgo * 1000.f)), big});
        run.hudScore = static_cast<float>(run.shown += points);
    };
    for (const auto& [name, width, height] : {std::tuple{"freestyle_run", 1920, 1080}, {"freestyle_run_720p", 1280, 720}, {"freestyle_run_1440p_wide", 3440, 1440}}) {
        auto& run = *freestyle(width, height);
        earn(run, 9.f, "AIR HIT", 20);
        earn(run, 2.6f, "AIR ROLL x4", 40);
        earn(run, 1.7f, "FLIP RESET", 100, true);
        earn(run, 1.f, "AIR HIT x2", 25);
        earn(run, .6f, "MAKTUF RESET", 260, true);
        earn(run, .3f, "AIR ROLL x2", 20);
        shot(name);
    }
    {
        auto& run = *freestyle(1920, 1080);
        earn(run, .5f, "BACKBOARD", 80);
        earn(run, .4f, "DOUBLE TAP", 120, true);
        earn(run, .3f, "GOAL 118 KM/H", 140, true);
        earn(run, .3f, "TARGET", 100, true);
        run.shown = 1290; run.hudScore = 1290.f; run.newBest = true;
        run.result = ascend::freestyle::End::goal;
        crop("freestyle_new_best", 200, 260, 700, 500);
        w.bright = true; // Against a lit wall or the sky.
        crop("freestyle_bright", 200, 260, 700, 500);
        w.bright = false;
    }
    {
        auto& run = *freestyle(1920, 1080);
        run.lines.push_back({1, "NO GOAL", 0, Clock::now() - std::chrono::milliseconds(300)});
        run.result = ascend::freestyle::End::missed;
        crop("freestyle_no_goal", 200, 260, 700, 500);
    }
    {
        auto& run = *freestyle(1920, 1080);
        run.waiting = true;
        run.setup = 14;
        crop("freestyle_ready", 200, 260, 700, 500);
    }
    {
        // The goal replay: every line is up again, long after they faded in play.
        auto& run = *freestyle(1920, 1080);
        earn(run, 8.f, "FLIP RESET", 100, true);
        earn(run, 7.f, "BACKBOARD", 80);
        earn(run, 6.f, "GOAL 118 KM/H", 140, true);
        run.result = ascend::freestyle::End::goal;
        w.inReplay = true;
        shot("freestyle_goal_replay");
    }
    w.width = 1920; w.height = 1080;
    // Rings: the Reset Run row, the New Record banner, and yellow instead of red when a record run ends.
    const auto rings = [&](training::rings::Mode mode) {
        reset();
        p.progress_.playlist.stop();
        p.restartHint_ = "Reset Run";
        p.restartHintButton_ = 6;
        p.progress_.ringsRecords.classicRings = {12, 0, 0};
        p.progress_.ringsRecords.timeAttackSeconds = 40.;
        p.rings_.emplace(AscendTraining::RingsRuntime{training::rings::Session{{mode}, 1}, 1});
    };
    const auto ends = [&](bool record) {
        p.rings_->feedback = training::rings::Event::respawn;
        p.rings_->feedbackUntil = Clock::now() + std::chrono::seconds(5);
        p.rings_->recordEnded = record;
    };
    rings(training::rings::Mode::classic);
    crop("rings_plate", 0, 0, 480, 420);
    p.rings_->noticeUntil = Clock::now() + std::chrono::seconds(5);
    crop("rings_record_banner", 660, 0, 600, 140, 1);
    rings(training::rings::Mode::classic); ends(true); crop("rings_record_end", 0, 0, 480, 420);
    rings(training::rings::Mode::classic); ends(false); crop("rings_miss_end", 0, 0, 480, 420);
    rings(training::rings::Mode::timeAttack); p.rings_->streakBest = true; crop("rings_time_attack", 0, 0, 480, 420);
    // Slowed down, with the peripheral glow on a pad and the key guide on a keyboard.
    for (const bool keys : {false, true}) {
        using ascend::lab::guide::Stick;
        rings(training::rings::Mode::classic);
        p.rings_->session.adjust(training::rings::Difficulty::intermediate, training::rings::Boost::unlimited, 75);
        p.rings_->stick = AscendTraining::RingsRuntime::StickGuide{keys ? Stick{-.8f, -.6f} : Stick{.75f, .6f}, {.1f, -.8f}, keys, 1.f};
        shot(keys ? "rings_guide_keys" : "rings_guide_pad");
        const auto painted = [&](int x, int y) { return w.painted[y * w.width + x] != 0; };
        const bool plate = painted(w.width / 2 + 30, 48);
        check(plate == keys, "Only the Rings keyboard guide should have a top-center plate");
        if (!keys) {
            const auto want = p.rings_->stick->want;
            const float reach = std::min(w.width, w.height) * .36f / want.size();
            const int dx = static_cast<int>(std::lround(want.x * reach));
            const int dy = static_cast<int>(std::lround(-want.y * reach));
            const int x = w.width / 2, y = w.height / 2;
            check(painted(x + dx, y + dy) && !painted(x - dx, y - dy) && !painted(x, y),
                  "The Rings glow should cover the suggested direction without a full circle or center mark");
            // The player's own stick: red where it points away, green once it matches.
            const auto on = [&](ascend::lab::guide::Stick stick) {
                const float out = std::min(w.width, w.height) * .36f / stick.size();
                const int px = x + static_cast<int>(std::lround(stick.x * out));
                const int py = y - static_cast<int>(std::lround(stick.y * out));
                return &w.pixels[(py * w.width + px) * 4]; // BGRA
            };
            const auto* off = on(p.rings_->stick->live);
            check(off[2] > off[1] + 60, "The player's stick glow should be red away from the suggestion");
            p.rings_->stick->live = want;
            p.rings_->stick->miss = 0.f;
            shot("rings_guide_close");
            const auto* close = on(want);
            check(close[1] > close[2] + 30, "The player's stick glow should be green on the suggestion");
            p.rings_->stick->live = {.1f, -.8f};
            w.paused = true;
            frame();
            check(!painted(x + dx, y + dy), "The Rings glow should be hidden while paused");
            w.paused = false;
            p.rings_->stick->want = {.05f, .05f};
            frame();
            check(!painted(x + dx, y - dy), "The Rings glow should be hidden near neutral");
        }
    }
    p.rings_.reset();
#include "MechanicsLabHudReview.inl"
    return failures ? 1 : 0;
}
