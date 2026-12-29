// Mechanics Lab HUD scenes for HudReviewCheck: subtitles, stick guide, rep checks, choice and corner panel.
// Drives the real tutor, so every frame is a state the player can reach.
{
    using namespace ascend::lab;
    auto& session = p.mechanicsLab_;
    reset();
    p.progress_.playlist.stop();
    p.hudLabIcon_ = std::make_unique<ImageWrapper>(hudstub::world().assets / "BetterTrainingLab.png", true, false);
    constexpr std::array faces{"Sensei/SenseiNeutral.png", "Sensei/SenseiTalk.png", "Sensei/SenseiHappy.png", "Sensei/SenseiFix.png"};
    p.labStick_[0] = std::make_unique<ImageWrapper>(hudstub::world().assets / "MechanicsLabStick/Well.png", true, false);
    p.labStick_[1] = std::make_unique<ImageWrapper>(hudstub::world().assets / "MechanicsLabStick/Cap.png", true, false);
    for (std::size_t i = 0; i < faces.size(); ++i) p.senseiFaces_[i] = std::make_unique<ImageWrapper>(hudstub::world().assets / faces[i], true, false);
    const auto begin = [&](Mode mode, Drill drill, bool pad) {
        session.active = true;
        session.loading = false;
        session.controls = {};
        session.controls.gamepad = pad;
        if (!pad) {
            session.controls.gamepad = false;
            session.controls.jump = {0, "Right Mouse"};
            session.controls.boost = {0, "Left Mouse"};
            session.controls.rollLeft = {0, "Q"};
            session.controls.rollRight = {0, "E"};
        }
        session.hudExpansion = 1.f;
        session.hudOpened = session.hudFrame = Clock::now();
        session.frame = {};
        session.progress = {};
        session.progress.rollSide = 1;
        session.tutor.begin(mode, rules(drill).mechanic, drill, session.progress);
    };
    const auto wait = [&](float seconds) { for (float t = 0.f; t < seconds; t += 1.f / 60.f) session.tutor.update(1.f / 60.f, {}, session.progress); };
    const auto press = [&](Buttons buttons) { wait(.5f); session.tutor.update(1.f / 60.f, buttons, session.progress); wait(.1f); };
    const auto until = [&](Scene scene) { for (int i = 0; i < 6000 && session.tutor.scene() != scene; ++i) session.tutor.scene() == Scene::side ? press({.skip = true}) : session.tutor.scene() == Scene::talk || session.tutor.canStart() ? press({.confirm = true}) : wait(1.f / 60.f); wait(.4f); };
    const auto frameAt = [&](float t) {
        const auto drill = session.tutor.drill();
        const auto pose = demo::sample(drill, t);
        const auto& marks = demo::marksOf(drill);
        Frame f;
        f.position = pose.position; f.velocity = pose.velocity; f.spin = pose.spin;
        f.forward = demo::rotate(pose.rotation, {1.f, 0.f, 0.f}); f.right = demo::rotate(pose.rotation, {0.f, 1.f, 0.f}); f.up = demo::rotate(pose.rotation, {0.f, 0.f, 1.f});
        f.pitch = -pose.stickY; f.yaw = pose.stickX; f.roll = static_cast<float>(pose.roll); f.throttle = 1.f;
        f.jump = pose.jump; f.boost = pose.boost; f.grounded = pose.position.z < 22.f && f.up.z > .9f;
        f.dodging = marks.flip >= 0.f && t >= marks.flip && t < marks.flip + .65f;
        return f;
    };
    const auto rep = [&](float stop, const std::function<void(Frame&, float)>& change = {}) {
        until(Scene::ready);
        for (int i = 0; i < 60; ++i) session.tutor.step({}, 1.f / 120.f, {}, session.progress);
        Frame push = frameAt(0.f);
        push.throttle = 1.f;
        if (uprightRoute(session.tutor.drill())) push.boost = true;
        else if (rules(session.tutor.drill()).launches) push.roll = 1.f;
        session.tutor.step(push, 1.f / 120.f, {}, session.progress);
        for (float t = 0.f; t < stop && session.tutor.scene() == Scene::moving; t += 1.f / 120.f) {
            auto f = frameAt(t);
            if (change) change(f, t);
            session.frame = f;
            session.tutor.step(f, 1.f / 120.f, {}, session.progress);
            session.tutor.update(1.f / 120.f, {}, session.progress);
        }
    };
    const auto& marks = demo::marksOf(Drill::speedFlip);
    const auto lateCancel = [&](Frame& f, float t) { if (t < marks.flip + .13f) f.pitch = std::min(f.pitch, 0.f); };

    begin(Mode::lesson, Drill::frontFlip, true);
    wait(.6f);
    shot("lab_side");
    session.controls.rollBound = false;
    session.controls.rollTips = {{{10, {}}, "Most common with pros. Your index finger holds it."},
                                 {{9, {}}, "Your left hand rolls, so your right thumb stays free."},
                                 {{13, {}}, "It can share with Powerslide, which only works on the ground."}};
    session.tutor.begin(Mode::lesson, Mechanic::speedFlip, {}, session.progress, false, false);
    wait(.6f);
    shot("lab_bind");
    begin(Mode::lesson, Drill::rollCancel, true);
    wait(.6f);
    shot("lab_talk");
    p.playStationGlyphs_ = true;
    p.playStationIcons_[11] = std::make_unique<ImageWrapper>(hudstub::world().assets / "KenneyPlayStation/playstation_button_color_cross.png", true, false);
    p.playStationIcons_[12] = std::make_unique<ImageWrapper>(hudstub::world().assets / "KenneyPlayStation/playstation_button_color_circle.png", true, false);
    crop("lab_talk_playstation", 820, 900, 280, 140, 4);
    until(Scene::demo);
    for (int i = 0; i < 2000 && !session.tutor.slow(); ++i) wait(1.f / 60.f);
    wait(1.95f);
    shot("lab_slow_replay");
    p.playStationGlyphs_ = false;
    begin(Mode::lesson, Drill::speedFlip, true);
    until(Scene::ready);
    shot("lab_ready_pad");
    rep(marks.flip + .10f, lateCancel);
    shot("lab_moving_pad");
    rep(5.f, lateCancel);
    wait(.2f);
    shot("lab_fix");
    begin(Mode::lesson, Drill::speedFlip, false);
    rep(marks.flip + .06f);
    shot("lab_moving_keys");
    begin(Mode::lesson, Drill::race, true);
    until(Scene::countdown);
    shot("lab_countdown");
    wait(2.8f);
    session.tutor.step({}, 1.f / 120.f, {}, session.progress);
    shot("lab_countdown_go");
    begin(Mode::lesson, Drill::rollLift, true);
    rep(.5f);
    shot("lab_roll_lift");
    begin(Mode::lesson, Drill::rollPoint, false);
    until(Scene::ready);
    shot("lab_roll_point_ready");
    session.controls.rollLeft = {0, "Air Roll Left"};
    begin(Mode::lesson, Drill::rollSave, true);
    rep(.5f);
    shot("lab_roll_save");
    {
        auto& world = hudstub::world();
        world.camera = world.laneCamera = true;
        world.arenaReady = false;
        const auto flight = [&](Drill step, bool pad, float t, const char* name) {
            begin(Mode::lesson, step, pad);
            session.copy.ready = step == Drill::rollPuzzle;
            rep(t);
            world.laneX = session.frame.position.x;
            world.laneY = session.frame.position.y - 280.f;
            world.laneZ = session.frame.position.z + 90.f;
            shot(name);
            if (session.tutor.scene() != Scene::moving ||
                (step == Drill::rollPuzzle ? !world.cutoutSent
                 : world.ringsSent != static_cast<int>(route(step).size() - session.tutor.attempt().ring))) {
                std::fprintf(stderr, "Missing world geometry in %s.\n", name);
                std::exit(1);
            }
        };
        flight(Drill::rollPuzzle, true, .04f, "lab_match");
        flight(Drill::rollPuzzle, false, 1.40f, "lab_match_keys");
        flight(Drill::rollPuzzle, true, 1.65f, "lab_match_last");
        flight(Drill::ringStraight, true, .20f, "lab_straight");
        flight(Drill::ringBend, true, 1.36f, "lab_bend");
        flight(Drill::ringInverted, true, 1.45f, "lab_inverted");
        flight(Drill::rollFlight, false, 1.15f, "lab_weave");
        world.camera = world.laneCamera = false;
        world.arenaReady = true;
    }
    begin(Mode::lesson, Drill::backflip, false);
    rep(5.f); until(Scene::ready); rep(5.f);
    until(Scene::offer);
    shot("lab_offer_keys");
    session.controls = {};
    shot("lab_offer_pad");
    // The separate button images don't load in the game, so the HUD must not need them.
    std::array<std::unique_ptr<ImageWrapper>, 17> icons;
    std::swap(icons, p.playStationIcons_);
    const bool pad = p.playStationGlyphs_;
    p.playStationGlyphs_ = true;
    shot("lab_offer_playstation");
    p.playStationGlyphs_ = pad;
    std::swap(icons, p.playStationIcons_);
    // A mechanic with the ball: his run with the inputs on screen, then the player's turn.
    begin(Mode::lesson, Drill::resetWheels, true);
    until(Scene::demo);
    for (int i = 0; i < 4000 && !session.tutor.slow(); ++i) wait(1.f / 60.f);
    wait(3.2f);
    shot("lab_recorded_replay");
    until(Scene::ready);
    shot("lab_recorded_ready");
    begin(Mode::lesson, Drill::ceilingPop, true);
    until(Scene::demo);
    wait(.6f);
    shot("lab_ceiling_demo");
    // When to cancel, while he shows it and while the player drives.
    begin(Mode::lesson, Drill::flipCancel, true);
    until(Scene::demo);
    for (int i = 0; i < 4000 && !(session.tutor.slow() && session.tutor.senseiTime().value_or(0.f) > .30f); ++i) wait(1.f / 60.f);
    shot("lab_cancel_ready");
    for (int i = 0; i < 400 && session.tutor.senseiTime().value_or(0.f) < .36f; ++i) wait(1.f / 60.f);
    shot("lab_cancel_now");
    begin(Mode::lesson, Drill::flipCancel, false);
    until(Scene::demo);
    for (int i = 0; i < 4000 && !(session.tutor.slow() && session.tutor.senseiTime().value_or(0.f) > .5f); ++i) wait(1.f / 60.f);
    shot("lab_cancel_keys");
    begin(Mode::lesson, Drill::halfFlip, true);
    const auto& half = demo::marksOf(Drill::halfFlip);
    rep(half.cancel + .15f);
    shot("lab_cancel_good");
    begin(Mode::lesson, Drill::halfFlip, true);
    rep(half.cancel + .25f, [&](Frame& f, float t) { if (t < half.cancel + .2f) f.pitch = std::max(f.pitch, 0.f); });
    shot("lab_cancel_late");
    begin(Mode::lesson, Drill::beatClock, true);
    rep(1.1f);
    shot("lab_beat_clock");
    begin(Mode::lesson, Drill::dribble, true);
    until(Scene::ready);
    // The finish ring has to be sent before the renderer has drawn anything, and stay while paused.
    {
        auto& world = hudstub::world();
        world.camera = true;
        world.arenaReady = false;
        frame();
        const int first = world.ringsSent;
        world.paused = true;
        frame();
        const int paused = world.ringsSent;
        world.paused = world.camera = false;
        world.arenaReady = true;
        if (first != 1 || paused != 1) {
            std::fprintf(stderr, "The dribble finish ring is not sent to the arena renderer (%d playing, %d paused).\n", first, paused);
            std::exit(1);
        }
    }
    // H-O-R-S-E from the call to the last letter. Driving off without trying is a miss once a rep has begun.
    begin(Mode::horse, Drill::flick45, true);
    wait(.6f);
    shot("lab_horse_call");
    const auto miss = [&] {
        until(Scene::ready);
        for (int i = 0; i < 60; ++i) session.tutor.step({}, 1.f / 120.f, {}, session.progress);
        Frame jump{};
        jump.jump = true; jump.throttle = 1.f;
        const auto before = session.tutor.letters();
        for (int i = 0; i < 4000 && session.tutor.letters() == before && session.tutor.scene() != Scene::offer; ++i) {
            jump.jump = i < 12;
            jump.grounded = i < 2 || i > 120;
            session.tutor.step(jump, 1.f / 120.f, {}, session.progress);
            session.tutor.update(1.f / 120.f, {}, session.progress);
        }
    };
    miss();
    shot("lab_horse_letter");
    wait(1.2f);
    shot("lab_horse_show_me");
    until(Scene::ready);
    shot("lab_horse_ready");
    for (int i = 0; i < 6 && !session.tutor.horseOver(); ++i) { miss(); wait(2.f); }
    wait(.5f);
    shot("lab_horse_over");
    begin(Mode::practice, Drill::rollFlight, true);
    session.controls.rollLeft = {0, "Air Roll Left"};
    rep(1.4f);
    session.hudExpansion = 0.f;
    session.hudOpened = Clock::now() - std::chrono::minutes(2);
    p.hudCorner_ = training::HudCorner::topRight;
    shot("lab_minimized");
    // No corner may put the panel under the guide or the subtitle.
    for (const auto corner : {training::HudCorner::topLeft, training::HudCorner::topRight, training::HudCorner::bottomLeft, training::HudCorner::bottomRight}) {
        p.hudCorner_ = corner;
        begin(Mode::lesson, Drill::speedFlip, false);
        rep(5.f, lateCancel);
        wait(.2f);
        shot("lab_corner_" + std::to_string(static_cast<int>(corner)));
    }
    auto& world = hudstub::world();
    world.width = 1280; world.height = 720;
    p.hudCorner_ = training::HudCorner::topLeft;
    begin(Mode::lesson, Drill::speedFlip, false);
    rep(5.f, lateCancel);
    wait(.2f);
    shot("lab_720p");
    if constexpr (training::board::enabled) {
        world.bright = true;
        accent(7);
        shot("bright_lab_720p");
        world.bright = false;
    }
    world.width = 1920; world.height = 1080;
    session.tutor.stop();
    session.active = false;
    reset();
}
