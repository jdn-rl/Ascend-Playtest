// Mechanics Lab HUD. Included inside AscendTraining::Draw, so it draws with the same plates,
// text, icons, colors and HUD Location as every other mode.
//
//   screen edge    stick direction during directional air roll practice on a controller
//   top center     other input guides and Sensei's inputs in his demonstration
//                  Under it the timing of a flip cancel, and what the last rep did.
//   HUD corner     mechanic, step and clean reps, minimized like the other training HUDs
//   bottom center  Sensei with his line, and the choice. Empty while he shows the mechanic.

namespace lab = ascend::lab;
using lab::operator+, lab::operator*;
auto& session = mechanicsLab_;
const auto& tutor = session.tutor;
if (menuOpen_ || session.loading || !tutor.running() || (!CanDrawGameplay() && !pausedTraining)) {
    dx11Barrier_.clear();
    return;
}
const float scale = hudScreen.scale;
const auto scene = tutor.scene();
const auto drill = tutor.drill();
const auto& rule = tutor.rule();
const auto& controls = session.controls;
constexpr auto good = board::enabled ? goalAccent : training::UiColor{.36f, .86f, .55f};
constexpr auto bad = board::enabled ? missAccent : training::UiColor{.98f, .42f, .40f};
constexpr auto night = board::enabled ? board::ink : training::UiColor{.02f, .03f, .05f};
constexpr auto paper = board::enabled ? board::text : training::UiColor{.96f, .97f, 1.f};
const auto now = std::chrono::steady_clock::now();
const auto around = [](Vector2F at, float angle, float radius) {
    return Vector2F{at.X + std::cos(angle) * radius, at.Y + std::sin(angle) * radius};
};
const auto disc = [&](Vector2F at, float radius, LinearColor ink) {
    constexpr int sides = 28;
    ink.A *= fade;
    for (int i = 0; i < sides; ++i)
        canvas.FillTriangle(at, around(at, 6.2831853f * i / sides, radius), around(at, 6.2831853f * (i + 1) / sides, radius), ink);
};
const auto hoop = [&](Vector2F at, float radius, float width, LinearColor ink) {
    constexpr int sides = 36;
    ink.A *= fade;
    for (int i = 0; i < sides; ++i) {
        const float a = 6.2831853f * i / sides, b = 6.2831853f * (i + 1) / sides;
        const auto p = around(at, a, radius - width), q = around(at, a, radius), r = around(at, b, radius), t = around(at, b, radius - width);
        canvas.FillTriangle(p, q, r, ink);
        canvas.FillTriangle(p, r, t, ink);
    }
};

// ---- One of the player's controls, drawn as a glyph or a key ----
const auto controlWidth = [&](const lab::Control& control, float size) {
    if (control.button) return (control.button == 9 || control.button == 10 ? 29.f : 26.f) * size;
    return std::max(22.f * size, layoutTextSize(control.words, .92f * size).X + 13.f * size);
};
// state: 0 idle, 1 wanted, 2 wanted and held.
const auto drawControl = [&](const lab::Control& control, float left, float mid, float size, int state = 0) {
    const float width = controlWidth(control, size);
    const auto ink = state == 2 ? good : state == 1 ? palette.accent : palette.text;
    if (control.button) {
        drawPadGlyph(canvas, {left + width * .5f, mid}, .80f * size, control.button, playStationGlyphs_,
                     canvasColor(ink), canvasColor(palette.accent), stickIcon(control.button),
                     playStationIcon(control.button), hudAtlas_.get(), padLabel);
        if (state) hoop({left + width * .5f, mid}, 16.f * size, 2.f * size, canvasColor(ink));
        return;
    }
    const float height = 23.f * size, edge = std::max(1.f, 1.3f * size);
    box(left, mid - height * .5f, width, height, canvasColor(state ? ink : board::enabled ? boardDivider
        : training::blendColor(palette.panel, palette.text, .55f)));
    if (state != 2)
        box(left + edge, mid - height * .5f + edge, width - 2.f * edge, height - 2.f * edge,
            canvasColor(board::enabled ? board::control
                : training::blendColor(palette.background, ink, state ? .28f : .08f)));
    textAt(control.words, left + (width - textSize(control.words, .92f * size, false, bold).X) * .5f, mid, .92f * size,
           canvasColor(state == 2 ? night : palette.text), false, bold);
};
const bool leftBound = controls.rollLeft.button || controls.rollLeft.words != "Air Roll Left";
const bool rightBound = controls.rollRight.button || controls.rollRight.words != "Air Roll Right";
// One side at a time, so the air roll and the stick against it always match: what Sensei is doing while he
// shows it, then the side the player uses.
const int rollSide = [&] {
    const int shown = lab::demo::rollSide(drill, tutor.mirrored());
    if (scene == lab::Scene::demo && shown) return shown;
    if (tutor.attempt().rollSide) return tutor.attempt().rollSide;
    if (tutor.side() && tutor.mode() != lab::Mode::horse) return tutor.side();
    if (session.rollHabit) return session.rollHabit;
    if (leftBound != rightBound) return rightBound ? 1 : -1;
    return shown ? shown : 1;
}();
const bool pickSide = drill == lab::Drill::rollOver && !session.rollHabit && !tutor.side() && scene != lab::Scene::demo;
const auto key = [](const char* words) { return lab::Control{0, words}; };
const auto confirm = controls.gamepad ? lab::Control{11, {}} : key("Space");
const auto again = controls.gamepad ? lab::Control{12, {}} : key("Backspace");
const auto stepBack = controls.gamepad ? lab::Control{7, {}} : key("Left Arrow");
const auto stepOn = controls.gamepad ? lab::Control{8, {}} : key("Right Arrow");

// ---- Dribble finish ----
// An Easy ring from the Rings course lying on the ground, white, with a low glow standing on it. Like the course's own
// rings it is part of the arena: the ball and the cars cover what is behind them, and it stays up while paused.
// It is sent every frame whether or not the renderer is ready, because drawing it is what makes the renderer ready.
bool finishSent = false;
if (auto camera = gameWrapper->GetCamera(); camera && lab::endsInCircle(drill)) {
    static_assert(lab::circleRadius == training::rings::presets[0].radius);
    if (const auto view = barrierProjection(canvas, camera)) {
        const auto centre = lab::demo::dribbleCircle(drill, tutor.mirrored());
        training::GoalBarrierScene arena{};
        // Whoever is carrying the ball, Sensei or the player, lights it by bringing the ball inside.
        const auto carriedIn = [&] {
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            if (!ball || session.cameraBall) return false;
            const auto at = ball.GetLocation();
            return at.Z > 120.f && std::hypot(at.X - centre.x, at.Y - centre.y) < lab::circleRadius;
        }();
        // Reached is reached: it stays lit until the next rep, whatever the ball does after that.
        if (scene == lab::Scene::demo || scene == lab::Scene::moving || scene == lab::Scene::result) session.circleLit |= carriedIn;
        const auto lit = palette.accent;
        const std::array<float, 3> litColor{lit.r, lit.g, lit.b};
        arena.rings.push_back(training::groundRing(centre.x, centre.y, lab::circleRadius,
            std::chrono::duration<double>(now.time_since_epoch()).count(), session.circleLit ? &litColor : nullptr));
        arena.view = *view;
        dx11Barrier_.submit(std::move(arena));
        finishSent = true;
    }
}
const bool flying = scene == lab::Scene::ready || scene == lab::Scene::moving || scene == lab::Scene::demo;
if (flying && lab::ringRoute(drill)) {
    auto gates = lab::route(drill, tutor.mirrored());
    if (scene == lab::Scene::demo) {
        const auto y = lab::demo::sample(drill, tutor.senseiTime().value_or(0.f), tutor.mirrored()).position.y;
        while (!gates.empty() && gates.front().center.y <= y) gates = gates.subspan(1);
    } else gates = gates.subspan(tutor.attempt().ring);
    finishSent = drawRingCourse(gates, static_cast<int>(lab::route(drill).size()), false, {});
}
const bool matching = flying && drill == lab::Drill::rollPuzzle;
if (tutor.wallShown()) {
#include "MechanicsLabWall.inl"
}
if (!finishSent) dx11Barrier_.clear();

// ---- World markers ----
if (auto camera = gameWrapper->GetCamera(); camera && !pausedTraining) {
    const auto pov = camera.GetPOV();
    const auto forward = RotateVectorWithQuat({1.f, 0.f, 0.f}, RotatorToQuat(pov.rotation));
    const auto line = [&](Vector a, Vector b, float width) {
        const auto visible = [&](Vector p) {
            const auto gap = p - pov.location;
            return gap.X * forward.X + gap.Y * forward.Y + gap.Z * forward.Z > 120.f;
        };
        if (visible(a) && visible(b)) canvas.DrawLine(canvas.ProjectF(a), canvas.ProjectF(b), width);
    };
    const auto circle = [&](lab::Vec at, float radius, float width) {
        constexpr int sides = 40;
        for (int i = 0; i < sides; ++i) {
            const float a = 6.2831853f * i / sides, b = 6.2831853f * (i + 1) / sides;
            line({at.x + std::cos(a) * radius, at.y, at.z + std::sin(a) * radius},
                 {at.x + std::cos(b) * radius, at.y, at.z + std::sin(b) * radius}, width);
        }
    };
    if (drill == lab::Drill::race) {
        canvas.SetColor(canvasColor(palette.accent, 235.f));
        for (const float x : {-lab::raceHalfWidth, lab::raceHalfWidth})
            line({x, lab::raceFinish, 5.f}, {x, lab::raceFinish, 260.f}, 4.f * scale);
        for (float x = -lab::raceHalfWidth; x < lab::raceHalfWidth; x += 150.f)
            line({x, lab::raceFinish, 5.f}, {x + 110.f, lab::raceFinish, 5.f}, 4.f * scale);
        canvas.SetColor(canvasColor(paper, 120.f));
        for (const float x : {-lab::raceHalfWidth, lab::raceHalfWidth})
            for (float y = lab::raceFinish; y < lab::raceStart; y += 350.f) line({x, y, 4.f}, {x, y + 170.f, 4.f}, 2.f * scale);
    }
    // Where the nose belongs while steering through a spin, and where it points now.
    if ((scene == lab::Scene::ready && drill == lab::Drill::rollPoint)
        || (scene == lab::Scene::moving && drill == lab::Drill::rollCircle)
        || (scene == lab::Scene::moving && (drill == lab::Drill::rollPoint || drill == lab::Drill::rollSteer || drill == lab::Drill::rollBall))) {
        canvas.SetColor(canvasColor(palette.accent));
        circle(session.frame.position + tutor.attempt().aim(session.frame).nose * 1300.f, 60.f, 3.f * scale);
        canvas.SetColor(canvasColor(paper, 200.f));
        circle(session.frame.position + session.frame.forward * 1300.f, 22.f, 3.f * scale);
    }
}

// ---- Input guide ----
const bool driving = scene == lab::Scene::moving || scene == lab::Scene::result;
float underGuide = 18.f * scale;
if (!pausedTraining && (scene == lab::Scene::demo || (tutor.guideShown() && (driving || scene == lab::Scene::ready)))) {
    const bool demo = scene == lab::Scene::demo, keys = !controls.gamepad;
    lab::guide::Suggestion want;
    lab::guide::Stick live{};
    if (demo) {
        const auto at = tutor.senseiTime();
        const auto pose = lab::demo::sample(drill, at.value_or(0.f), tutor.mirrored(), tutor.replayDemo());
        want.stick = {pose.stickX, pose.stickY};
        if (at) { want.roll = pose.roll; want.jump = pose.jump; want.boost = pose.boost; }
    } else {
        want = lab::guide::suggest(tutor.attempt(), session.frame, driving, rollSide);
        const auto& f = session.frame;
        live = {std::abs(f.yaw) < .05f ? f.steer : f.yaw, -f.pitch};
    }
    const float off = lab::guide::error(want, live, keys);
    const auto help = lab::guide::helpFor(drill, tutor.clean());
    const bool showHelp = demo || help == lab::guide::Help::full
        || (help == lab::guide::Help::whenLost && driving && (off > .9f || tutor.attempt().elapsed < .4f));
    const bool peripheralGuide = !demo && !keys && rule.mechanic == lab::Mechanic::airRoll;
    if (showHelp && peripheralGuide) {
        // Only while air roll is held, or while matching a cutout.
        if (scene == lab::Scene::moving && !session.frame.grounded
            && (ascend::lab::ringguide::holdingRoll(session.frame) || matching)) {
            drawStickDirectionGlow(canvas, hudScreen, glowDot_.get(), want.stick, palette.accent);
            drawPlayerStickGlow(canvas, hudScreen, glowDot_.get(), live, stickMiss(want.stick, live));
        }
    } else if (showHelp) {
        const bool replay = demo && tutor.replayDemo();
        // Player practice shows direction only. The demonstration also shows Sensei's buttons.
        const bool rollRight = (want.roll ? want.roll : rollSide) > 0;
        const bool rollKnown = rollRight ? rightBound : leftBound;
        const lab::Control unbound = key("?");
        const lab::Control* rollControl = !rollKnown ? &unbound : rollRight ? &controls.rollRight : &controls.rollLeft;
        struct Button { const lab::Control* control; const char* label; bool pressed; };
        std::vector<Button> buttons;
        if (demo) {
            buttons.push_back({&controls.jump, "Jump", want.jump});
            if (!replay) buttons.push_back({rollControl, rollRight ? "Roll Right" : "Roll Left", want.roll != 0});
            buttons.push_back({&controls.boost, "Boost", want.boost});
        } else if (matching || lab::ringRoute(drill)) {
            if (!lab::uprightRoute(drill)) buttons.push_back({rollControl, want.roll ? "Roll" : "Release", want.roll != 0});
            if (!matching) buttons.push_back({&controls.boost, "Boost", want.boost});
        }

        // The same plate as the corner HUD: a big stick, then each button, which lights up while he holds it.
        const float pad = 13.f * scale, gap = 14.f * scale, tiny = .91f * scale, glyph = 1.25f * scale;
        const float radius = (demo ? replay ? 27.f : 38.f : 46.f) * scale, tall = 2.f * radius;
        const float stickWide = replay ? 0.f : 2.f * radius;
        std::vector<float> cells;
        float cellsWide = 0.f;
        for (const auto& b : buttons) {
            cells.push_back(std::max(layoutTextSize(b.label, tiny).X, controlWidth(*b.control, glyph) + 8.f * scale));
            cellsWide += cells.back() + (cells.size() > 1 ? gap : 0.f);
        }
        const float head = demo ? 19.f * scale : 0.f;
        const float width = std::max(2.f * pad + stickWide + (buttons.empty() ? 0.f : cellsWide + (replay ? 0.f : gap)), demo ? 210.f * scale : 0.f);
        const float height = head + tall + 2.f * pad - (demo ? 4.f * scale : 0.f);
        // Ball Cam puts a rising ball directly behind the usual top-center guide.
        const bool wallDemo = demo && rule.mechanic == lab::Mechanic::ceilingShot;
        const float left = wallDemo ? 24.f * scale : (hudScreen.width - width) * .5f;
        const float top = (wallDemo ? 146.f : 14.f) * scale;
        if (!wallDemo) claimCenter(width, top + height);
        noticeTop = top + height + 10.f * scale;
        underGuide = noticeTop;
        drawPlate(left, top, width, height, scale, palette.accent, light ? .09f : .17f, 1.f, HudPlate::panel);

        // Whose inputs these are, so his demonstration never looks like something to press.
        if (demo) {
            const float mid = top + 17.f * scale;
            textAt(replay ? "Match replay" : "Sensei's inputs", left + pad, mid, tiny, canvasColor(secondaryText), false, bold);
            if (tutor.slow()) {
                const std::string note = "Slow motion";
                textAt(note, left + width - pad - textSize(note, tiny, false, bold).X, mid, tiny, canvasColor(palette.accent), false, bold);
            }
        }

        const float middle = top + height - pad - radius;
        const Vector2F gate{left + pad + stickWide * .5f, middle};
        const bool matched = !demo && off < .45f, rest = want.stick.size() < .22f;
        const auto inkWant = matched ? good : palette.accent;
        if (!replay && !keys) {
            const auto picture = [&](ImageWrapper* image, Vector2F at, float half) {
                if (!image || !image->IsLoadedForCanvas()) { disc(at, half, canvasColor(palette.secondary)); return; }
                const auto size = image->GetSizeF();
                canvas.SetColor(255, 255, 255, 255);
                canvas.SetPosition(Vector2F{at.X - half, at.Y - half});
                canvas.DrawTile(image, 2.f * half, 2.f * half, 0, 0, size.X, size.Y, LinearColor{1.f, 1.f, 1.f, fade}, 0, 2);
            };
            hoop(gate, radius, 1.6f * scale, canvasColor(board::enabled ? boardDivider : training::blendColor(palette.panel, palette.text, .4f)));
            // The part of the rim the stick has to point at.
            if (!rest) {
                const float aim = std::atan2(-want.stick.y, want.stick.x), in = radius - 3.6f * scale;
                auto ink = canvasColor(inkWant);
                ink.A *= fade;
                constexpr int steps = 8;
                for (int i = 0; i < steps; ++i) {
                    const float a = aim + .9f * (static_cast<float>(i) / steps - .5f), b = a + .9f / steps;
                    const auto p = around(gate, a, in), q = around(gate, a, radius), r = around(gate, b, radius), t = around(gate, b, in);
                    canvas.FillTriangle(p, q, r, ink);
                    canvas.FillTriangle(p, r, t, ink);
                }
            }
            picture(labStick_[0].get(), gate, radius * .82f);
            const auto at = [&](lab::guide::Stick stick) {
                const float reach = radius * .34f / std::max(1.f, stick.size());
                return Vector2F{gate.X + stick.x * reach, gate.Y - stick.y * reach};
            };
            const float cap = radius * .52f;
            // Where the stick has to go is an open ring. The stick itself is the player's, or Sensei's in his demonstration.
            if (!demo) hoop(at(want.stick), cap + 3.f * scale, 2.4f * scale, canvasColor(inkWant));
            picture(labStick_[1].get(), at(demo ? want.stick : live), cap);
        } else if (!replay) {
            const auto ideal = lab::guide::toKeys(want.stick);
            const auto pressed = demo ? ideal : lab::guide::toKeys(live);
            const float cell = radius * .62f, pitch = cell + 2.f * scale;
            struct Cap { const lab::Control* control; float column, line; bool wanted, held; };
            const std::array<Cap, 4> caps{{
                {&controls.pitchDown, 0.f, -1.f, ideal.y > 0.f, pressed.y > 0.f}, {&controls.yawLeft, -1.f, 0.f, ideal.x < 0.f, pressed.x < 0.f},
                {&controls.pitchUp, 0.f, 0.f, ideal.y < 0.f, pressed.y < 0.f}, {&controls.yawRight, 1.f, 0.f, ideal.x > 0.f, pressed.x > 0.f},
            }};
            for (const auto& cap : caps) {
                const float x = gate.X + cap.column * pitch - cell * .5f, y = gate.Y + 1.f * scale + cap.line * pitch;
                const auto ink = cap.wanted && cap.held ? demo ? palette.accent : good : cap.wanted ? palette.accent : cap.held ? bad : palette.text;
                const bool on = cap.held || cap.wanted;
                const float edge = std::max(1.f, (on ? 1.6f : 1.f) * scale);
                box(x, y, cell, cell, canvasColor(on ? ink : training::blendColor(palette.panel, palette.text, .30f)));
                if (!cap.held) box(x + edge, y + edge, cell - 2.f * edge, cell - 2.f * edge, canvasColor(board::enabled ? board::control : palette.background));
                // A long key name, such as an arrow key, is left off. Its place already says the direction.
                const std::string name = cap.control->words.size() <= 2 ? cap.control->words : "";
                textAt(name, x + (cell - textSize(name, tiny, false, bold).X) * .5f, y + cell * .5f, tiny,
                       canvasColor(cap.held ? night : palette.text), false, bold);
            }
        }

        float x = left + width - pad - cellsWide;
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            const auto& b = buttons[i];
            drawControl(*b.control, x + (cells[i] - controlWidth(*b.control, glyph)) * .5f, middle - 10.f * scale, glyph, b.pressed ? 1 : 0);
            textAt(b.label, x + (cells[i] - textSize(b.label, tiny, false, b.pressed ? bold : HudWeight::regular).X) * .5f, middle + 20.f * scale, tiny,
                   canvasColor(b.pressed ? palette.accent : secondaryText), false, b.pressed ? bold : HudWeight::regular);
            x += cells[i] + gap;
        }
    }
}

if (!pausedTraining && scene != lab::Scene::demo && flying && (matching || lab::ringRoute(drill))) {
    const auto& run = tutor.attempt();
    const bool holding = matching && run.cutout.held > 0.f;
    const auto words = matching
        ? "Match " + std::to_string(run.cutout.matched + 1) + "/3   " + (holding ? "Hold still" :
            std::to_string(static_cast<int>(std::round(run.cutout.error(session.frame, rollSide)))) + " deg")
        : "Rings  " + std::to_string(run.ring) + "/" + std::to_string(lab::route(drill).size());
    const float size = 1.05f * scale, tall = 31.f * scale, wide = (matching ? 194.f : 118.f) * scale;
    const float x = (hudScreen.width - wide) * .5f, y = underGuide - 5.f * scale;
    drawPlate(x, y, wide, tall, scale, palette.accent, .13f, 1.f, HudPlate::panel);
    textAt(words, x + (wide - textSize(words, size, false, bold).X) * .5f, y + tall * .5f, size,
           canvasColor(holding ? good : palette.text), false, bold);
    claimCenter(wide, y + tall);
    noticeTop = underGuide = y + tall + 10.f * scale;
}

// ---- Beat the clock ----
if (drill == lab::Drill::beatClock && !pausedTraining && (scene == lab::Scene::ready || scene == lab::Scene::countdown || driving)) {
    const float left = std::max(0.f, lab::beatClockSeconds - (driving ? tutor.attempt().elapsed : 0.f));
    char words[16];
    std::snprintf(words, sizeof words, "%.2f", left);
    const bool made = scene == lab::Scene::result && tutor.attempt().world.playerTouched;
    const float size = 2.1f * scale, tall = 44.f * scale, wide = textSize("0.00", size, true).X + 30.f * scale;
    const float x = (hudScreen.width - wide) * .5f;
    drawPlate(x, underGuide, wide, tall, scale, palette.accent, .13f, 1.f, HudPlate::panel,
              made ? HudPlateTone::goal : left <= 0.f ? HudPlateTone::miss : HudPlateTone::neutral);
    textAt(words, x + (wide - textSize(words, size, true).X) * .5f, underGuide + tall * .5f, size, canvasColor(made ? good : left <= 0.f ? bad : palette.text), true);
    claimCenter(wide, underGuide + tall);
    underGuide += tall + 10.f * scale;
    noticeTop = underGuide;
}

// ---- When to cancel ----
// A marker runs along the bar and the bright part is the moment to push or pull the other way. It sits right under the
// input guide, clear of the car, and its place is kept free through the whole rep so nothing under it jumps.
if (!pausedTraining && (driving || (scene == lab::Scene::demo && tutor.senseiTime()))) {
    using State = lab::CancelCue::State;
    const auto cue = scene == lab::Scene::demo ? lab::cancelCue(drill, *tutor.senseiTime()) : lab::cancelCue(tutor.attempt());
    if (cue.state != State::none) {
        const auto ink = cue.state == State::good ? good : cue.state == State::early || cue.state == State::late ? bad : palette.accent;
        const char* words = cue.state == State::ready ? "Get ready" : cue.state == State::now ? "Cancel now"
            : cue.state == State::early ? "Too early" : cue.state == State::late ? "Too late" : scene == lab::Scene::demo ? "Flip cancel" : "Good timing";
        const float cueScale = .85f * scale;
        const float wide = 250.f * cueScale, tall = 54.f * cueScale, size = 1.24f * cueScale, inset = 14.f * cueScale;
        const float x = (hudScreen.width - wide) * .5f, y = underGuide;
        drawPlate(x, y, wide, tall, cueScale, ink, cue.state == State::now ? .30f : .13f, 1.f, HudPlate::panel,
                  cue.state == State::good ? HudPlateTone::goal : cue.state == State::early || cue.state == State::late ? HudPlateTone::miss
                  : cue.state == State::now ? HudPlateTone::active : HudPlateTone::neutral);
        textAt(words, x + (wide - textSize(words, size, false, bold).X) * .5f, y + 18.f * cueScale, size, canvasColor(cue.state == State::ready ? palette.text : ink), false, bold);
        const float bar = wide - 2.f * inset, by = y + 36.f * cueScale, thick = 7.f * cueScale;
        box(x + inset, by, bar, thick, canvasColor(training::blendColor(palette.panel, palette.text, .22f)));
        box(x + inset + bar * cue.from, by, bar * (cue.to - cue.from), thick,
            canvasColor(cue.state == State::early || cue.state == State::late ? training::blendColor(palette.panel, palette.text, .55f) : ink));
        box(x + inset + bar * cue.marker - 2.f * cueScale, by - 4.f * cueScale, 4.f * cueScale, thick + 8.f * cueScale, canvasColor(paper));
    }
}
if (lab::cancels(drill) && (driving || scene == lab::Scene::ready || scene == lab::Scene::countdown || scene == lab::Scene::demo))
    underGuide += 56.f * scale;

// ---- Corner panel ----
{
    const auto& words = lab::text::step(drill);
    const std::string mechanic = lab::text::mechanics[static_cast<std::size_t>(rule.mechanic)].name;
    const bool practice = tutor.mode() == lab::Mode::practice;
    const bool horse = tutor.mode() == lab::Mode::horse;
    const std::string title = horse ? "H-O-R-S-E" : mechanic, under = horse ? mechanic : words.title;
    const std::string stage = tutor.sideOrBind() ? "Before you start" : horse ? "Shot " + std::to_string(tutor.shot() + 1) + " of " + std::to_string(lab::horseGameShots) : practice ? "Practice"
        : "Step " + std::to_string(tutor.stage() + 1) + " of " + std::to_string(tutor.stages())
            + (tutor.gameSpeed() < 1.f ? ",  " + std::to_string(static_cast<int>(std::lround(tutor.gameSpeed() * 100.f))) + "% speed" : "");
    const unsigned total = horse ? static_cast<unsigned>(lab::horseWord.size()) : tutor.wanted(), done = tutor.towards();
    const std::string tally = horse ? tutor.letters() ? std::string(lab::horseWord.substr(0, tutor.letters())) : "0" : practice ? std::to_string(tutor.clean()) : std::to_string(done) + "/" + std::to_string(total);
    const hud::ExpandReasons reasons{.paused = pausedTraining, .menuPeek = now < hudPeekUntil_};
    // A new step or a choice is worth reading, so it opens the panel too.
    if (reasons.any() || tutor.asking() || scene == lab::Scene::talk) session.hudOpened = now;
    const bool expanded = !hud::minimizeOutsideFreeplay
        || std::chrono::duration<float>(now - session.hudOpened).count() < hud::minimizeAfterSeconds;
    const float step = std::clamp(std::chrono::duration<float>(now - session.hudFrame).count(), 0.f, .25f) * hud::expansionPerSecond;
    session.hudFrame = now;
    session.hudExpansion += std::clamp((expanded ? 1.f : 0.f) - session.hudExpansion, -step, step);
    const hud::Expansion view{session.hudExpansion};
    const auto resultTone = scene != lab::Scene::result ? HudPlateTone::neutral
        : tutor.line().tone == lab::Tone::good ? HudPlateTone::goal
        : tutor.line().tone == lab::Tone::fix ? HudPlateTone::miss : HudPlateTone::neutral;
    const auto tint = resultTone == HudPlateTone::goal ? good : resultTone == HudPlateTone::miss ? bad : palette.accent;
    const float inset = 13.f * scale, titleScale = 1.36f * scale, stepScale = 1.04f * scale, smallScale = .91f * scale;
    const float width = std::max({214.f * scale, layoutTextSize(title, titleScale).X + 35.f * scale + 2.f * inset,
                                  layoutTextSize(under, stepScale).X + 2.f * inset,
                                  layoutTextSize(stage, smallScale).X + (practice ? 90.f : 19.f * total + 22.f) * scale + 2.f * inset});
    hudBox = hudScreen.anchored(width, 104.f * scale, false);
    const auto mini = hudScreen.anchored(std::max(54.f * scale, layoutTextSize(tally, .92f * scale, true).X + 16.f * scale),
                                         50.f * scale, false);
    const auto plate = hud::lerp(mini, hudBox, view.plate);
    drawPlate(plate.x, plate.y, plate.w, plate.h, scale, tint, light ? .09f : .17f, 1.f, HudPlate::panel, resultTone);
    iconAt(hudLabIcon_.get(), std::lerp(mini.x + (mini.w - 27.f * scale) * .5f, hudBox.x + inset, view.plate),
           std::lerp(mini.y + 18.f * scale, hudBox.y + 23.f * scale, view.plate), 27.f * scale, tint);
    if (view.mini > 0.f) {
        fade = view.mini;
        textAt(tally, mini.x + (mini.w - textSize(tally, .92f * scale, true).X) * .5f, mini.y + 38.f * scale, .92f * scale,
               canvasColor(palette.text), true);
    }
    if (view.full > 0.f) {
        fade = view.full;
        const float mid = hudBox.y + 82.f * scale;
        textAt(title, hudBox.x + inset + 35.f * scale, hudBox.y + 23.f * scale, titleScale, canvasColor(palette.text), false, bold);
        textAt(under, hudBox.x + inset, hudBox.y + 54.f * scale, stepScale, canvasColor(palette.text), false, bold);
        textAt(stage, hudBox.x + inset, mid, smallScale, canvasColor(secondaryText));
        if (practice) {
            const auto count = std::to_string(tutor.clean()) + (rule.kind == lab::Kind::scenario ? " won" : " in a row");
            textAt(count, hudBox.right() - inset - textSize(count, smallScale, false, bold).X, mid, smallScale,
                   canvasColor(palette.text), false, bold);
        } else if (horse) {
            // The word fills in as the letters arrive.
            float right = hudBox.right() - inset;
            for (std::size_t i = lab::horseWord.size(); i-- > 0;) {
                const std::string letter(lab::horseWord.substr(i, 1));
                const bool got = i < tutor.letters();
                right -= textSize(letter, 1.12f * scale, false, bold).X;
                textAt(letter, right, mid, 1.12f * scale, canvasColor(got ? bad : palette.secondary, got ? 255.f : 120.f), false, bold);
                right -= 5.f * scale;
            }
        } else for (unsigned i = 0; i < total; ++i) {
            const Vector2F at{hudBox.right() - inset - 7.f * scale - (total - 1 - i) * 19.f * scale, mid};
            if (i < done) disc(at, 6.5f * scale, canvasColor(good));
            else hoop(at, 6.5f * scale, 1.6f * scale, canvasColor(palette.secondary));
        }
    }
    fade = 1.f;
}
if (pausedTraining || now < session.briefingCameraDeadline) return;

// ---- Subtitles ----
struct Piece { std::string words; std::optional<lab::Control> control; bool space = true; float width = 0.f; };
const float size = 1.28f * scale, rowHeight = 26.f * scale;
const float space = textSize("a b", size).X - textSize("ab", size).X;
const std::string line = senseiVoice_.lines().shown(tutor.line().words); // The player's words, if they rewrote it.
std::vector<Piece> pieces;
{
    bool gap = true; // A space goes before the next piece.
    const auto addWords = [&](std::string_view words) {
        while (!words.empty()) {
            if (words.front() == ' ') { gap = true; words.remove_prefix(1); continue; }
            const auto end = std::min(words.find(' '), words.size());
            pieces.push_back({std::string(words.substr(0, end)), {}, gap});
            gap = false;
            words.remove_prefix(end);
        }
    };
    const auto addControl = [&](const lab::Control& control) { pieces.push_back({{}, control, gap}); gap = false; };
    for (std::size_t at = 0; at < line.size();) {
        const auto open = std::min(line.find('{', at), line.size());
        addWords(std::string_view(line).substr(at, open - at));
        const auto close = line.find('}', open);
        if (open == line.size() || close == std::string::npos) break;
        const auto token = std::string_view(line).substr(open + 1, close - open - 1);
        const bool pad = controls.gamepad;
        const auto say = [&](std::string words) {
            if (open == 0) words[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(words[0])));
            addWords(words);
        };
        // What the control does, then the button for it: "air roll left (icon)".
        const auto named = [&](std::string name, const lab::Control& control) {
            say(std::move(name));
            gap = true;
            addWords("(");
            addControl(control);
            pieces.push_back({")", {}, false});
        };
        if (token == "jump") named("jump", controls.jump);
        else if (token == "boost") named("boost", controls.boost);
        else if (token == "roll") {
            const bool left = leftBound && (pickSide || rollSide < 0 || !rightBound), right = rightBound && (pickSide || rollSide > 0 || !leftBound);
            if (!left && !right) say(rollSide > 0 ? "air roll right (not bound)" : "air roll left (not bound)");
            if (left) named("air roll left", controls.rollLeft);
            if (left && right) { gap = true; addWords("or"); gap = true; }
            if (right) named("air roll right", controls.rollRight);
        }
        else if (token == "back") pad ? say("the stick back") : named("back", controls.pitchUp);
        else if (token == "forward") pad ? say("the stick forward") : named("forward", controls.pitchDown);
        else if (token == "letgo") pad ? say("the stick") : named("back", controls.pitchUp);
        else if (token == "against") pad ? say(rollSide > 0 ? "the stick left" : "the stick right")
            : named(rollSide > 0 ? "left" : "right", rollSide > 0 ? controls.yawLeft : controls.yawRight);
        else if (token == "confirm") addControl(confirm);
        else if (token == "again") addControl(again);
        at = close + 1;
    }
}
struct Row { std::size_t first, last; float width; };
std::vector<Row> rows;
const bool coached = std::ranges::all_of(senseiFaces_, [](const auto& face) { return face && face->IsLoadedForCanvas(); });
const float portrait = coached ? 62.f * scale : 0.f, tail = coached ? 11.f * scale : 0.f, pad = 15.f * scale;
const float nameScale = .94f * scale, nameHeight = 19.f * scale;
{
    // Balance two rows instead of leaving one word alone on the second.
    float all = 0.f;
    for (auto& piece : pieces) {
        piece.width = piece.control ? controlWidth(*piece.control, 1.12f * scale) : textSize(piece.words, size).X;
        all += piece.width + (piece.space ? space : 0.f);
    }
    const float limit = std::min(hudScreen.width * .56f, 900.f * scale);
    const float room = all <= limit ? limit : std::max(all / std::ceil(all / limit) + 60.f * scale, limit * .6f);
    float x = 0.f;
    std::size_t first = 0;
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        const float lead = i == first || !pieces[i].space ? 0.f : space;
        if (i > first && pieces[i].space && x + lead + pieces[i].width > room) {
            rows.push_back({first, i, x});
            first = i;
            x = pieces[i].width;
        } else x += lead + pieces[i].width;
    }
    rows.push_back({first, pieces.size(), x});
}
// His line clears once it is read while the player is driving. Anything held keeps it.
const float age = tutor.lineAge();
const bool speaking = senseiVoice_.speaking();
const float shown = line.empty() ? 0.f : std::min(age / .16f, 1.f) * (scene == lab::Scene::moving && !speaking
    ? std::clamp((lab::Tutor::reading(line) + 1.5f - age) / .35f, 0.f, 1.f) : 1.f);
float widest = textSize(lab::text::speaker, nameScale, false, bold).X;
for (const auto& row : rows) widest = std::max(widest, row.width);
const float bubbleWidth = widest + 2.f * pad;
const float bubbleHeight = std::max(portrait, nameHeight + rows.size() * rowHeight + 9.f * scale);
const bool answers = tutor.canGoBack() || tutor.canRewatch() || tutor.asking() || tutor.canAdvance() || tutor.canStart()
    || tutor.canSkipDemo() || tutor.canGoForward() || tutor.sideOrBind();
const float bottom = hudScreen.height - (answers ? 54.f : 8.f) * scale;
// How the rep went (a check or a miss) sits at the top, under the input guide, so it never covers the car.
const bool feedback = tutor.line().tone != lab::Tone::plain && !tutor.asking()
    && (scene == lab::Scene::ready || scene == lab::Scene::countdown || scene == lab::Scene::moving || scene == lab::Scene::result);
const float top = feedback ? underGuide : bottom - bubbleHeight;
if (shown > 0.f) {
    fade = shown;
    const float total = portrait + tail + bubbleWidth, left = (hudScreen.width - total) * .5f;
    // A new line pops up a little, so the eye finds it.
    const float rise = (1.f - std::pow(1.f - std::min(age / .22f, 1.f), 4.f) - 1.f) * -4.f * scale;
    const float y = feedback ? top - rise : top + rise, bubble = left + portrait + tail;
    if (feedback) claimCenter(total, y + bubbleHeight);
    const auto tone = tutor.line().tone;
    const auto frame = tone == lab::Tone::good ? HudPlateTone::goal : tone == lab::Tone::fix ? HudPlateTone::miss : HudPlateTone::neutral;
    const auto tint = tone == lab::Tone::good ? good : tone == lab::Tone::fix ? bad : palette.accent;
    if (coached) {
        const float face = y + bubbleHeight - portrait;
        drawPlate(left, face, portrait, portrait, scale, palette.accent, .12f, shown);
        // Only his mouth changes while the voice plays, a little at a time.
        const float mouth = speaking ? ascend::lab::mouthOpen(age) : 0.f;
        const int mood = tone == lab::Tone::good ? 2 : tone == lab::Tone::fix ? 3 : 0;
        auto* image = senseiFaces_[static_cast<std::size_t>(mood)].get();
        const auto source = image->GetSizeF();
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{left + 4.f * scale, face + 4.f * scale});
        canvas.DrawTile(image, portrait - 8.f * scale, portrait - 8.f * scale, 0, 0, source.X, source.Y, LinearColor{1.f, 1.f, 1.f, shown}, 0, 2);
        if (mouth > .02f) {
            auto* open = senseiFaces_[1].get();
            const auto all = open->GetSizeF();
            canvas.SetPosition(Vector2F{left + 4.f * scale, face + 4.f * scale});
            canvas.DrawTile(open, portrait - 8.f * scale, portrait - 8.f * scale, 0, 0, all.X, all.Y, LinearColor{1.f, 1.f, 1.f, shown * mouth}, 0, 2);
        }
        const float point = face + portrait * .5f;
        auto skin = canvasColor(frame == HudPlateTone::neutral ? palette.panel : training::blendColor(palette.panel, tint, .26f));
        skin.A *= shown;
        canvas.FillTriangle(Vector2F{bubble - tail + 3.f * scale, point}, Vector2F{bubble + 1.f, point - 9.f * scale},
                            Vector2F{bubble + 1.f, point + 9.f * scale}, skin);
    }
    drawPlate(bubble, y, bubbleWidth, bubbleHeight, scale, tint, .12f, shown, HudPlate::panel, frame);
    const float block = nameHeight + rows.size() * rowHeight, first = y + (bubbleHeight - block) * .5f - 1.f * scale;
    textAt(lab::text::speaker, bubble + pad, first + nameHeight * .5f, nameScale,
           canvasColor(training::blendColor(palette.accent, paper, light ? .45f : .10f)), false, bold);
    const auto ink = tone == lab::Tone::good ? training::blendColor(paper, good, .45f) : paper;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        float x = bubble + pad;
        const float mid = first + nameHeight + (r + .5f) * rowHeight;
        for (std::size_t i = rows[r].first; i < rows[r].last; ++i) {
            if (i > rows[r].first && pieces[i].space) x += space;
            if (pieces[i].control) drawControl(*pieces[i].control, x, mid, 1.12f * scale);
            else textAt(pieces[i].words, x, mid, size, canvasColor(ink));
            x += pieces[i].width;
        }
    }
    fade = 1.f;
}

// ---- What the buttons do right now ----
const auto option = [&](const lab::Control& control, const std::string& label, float left, float mid, bool strong, bool draw) {
    const float glyph = controlWidth(control, scale);
    const float width = layoutTextSize(label, 1.04f * scale).X + glyph + 35.f * scale;
    if (draw) {
        drawPlate(left, mid - 17.f * scale, width, 34.f * scale, scale, strong ? palette.accent : palette.secondary,
                  strong ? .26f : .05f, 1.f, HudPlate::panel, strong ? HudPlateTone::active : HudPlateTone::neutral);
        drawControl(control, left + 12.f * scale, mid, scale);
        textAt(label, left + glyph + 22.f * scale, mid, 1.04f * scale, canvasColor(palette.text));
    }
    return width;
};
struct Choice { lab::Control control; std::string label; bool strong; };
std::vector<Choice> choices;
if (scene == lab::Scene::side) {
    choices.push_back({stepBack, lab::text::sideLeft, false});
    choices.push_back({stepOn, lab::text::sideRight, false});
}
if (scene == lab::Scene::bind) choices.push_back({confirm, lab::text::bindSkip, false});
if (tutor.canStart()) choices.push_back({confirm, lab::text::startLabel, true});
if (tutor.canReview()) choices.push_back({stepBack, lab::text::reviewLabel, false});
if (tutor.canGoBack()) choices.push_back({stepBack, lab::text::previousLabel, false});
if (tutor.canRewatch()) choices.push_back({stepBack, lab::text::rewatchLabel, false});
if (tutor.asking()) {
    std::string onward = tutor.horseOver() ? lab::text::horseAgain : tutor.lastDrill() ? lab::text::finishLabel : lab::text::continueLabel;
    if (const auto left = tutor.movesOnIn()) onward += " (" + std::to_string(static_cast<int>(std::ceil(*left))) + ")";
    choices.push_back({confirm, onward, true});
    choices.push_back({again, tutor.horseOver() ? lab::text::finishLabel : lab::text::repeatLabel, false});
} else if (tutor.canAdvance()) choices.push_back({confirm, lab::text::nextLabel, true});
else if (tutor.canSkipDemo()) choices.push_back({stepOn, lab::text::skipLabel, false});
if (tutor.canGoForward()) choices.push_back({stepOn, lab::text::forwardLabel, false});
if (!choices.empty()) {
    const float gap = 12.f * scale, mid = bottom + 29.f * scale;
    float width = -gap;
    for (const auto& choice : choices) width += option(choice.control, choice.label, 0.f, 0.f, choice.strong, false) + gap;
    float left = (hudScreen.width - width) * .5f;
    for (const auto& choice : choices) left += option(choice.control, choice.label, left, mid, choice.strong, true) + gap;
}

// ---- The button the mechanic needs ----
if (scene == lab::Scene::bind) {
    const unsigned wanted = lab::firstBind(tutor.missing());
    std::size_t place = 0;
    while (wanted >> (place + 1)) ++place;
    const auto& tips = wanted == lab::bindRoll ? controls.rollTips : controls.otherTips[std::min<std::size_t>(place, 4)];
    const std::string need = std::string(lab::text::mechanics[static_cast<std::size_t>(tutor.mechanic())].name) + " needs " + lab::text::bindName(wanted);
    const float words = .96f * scale, glyph = 1.08f * scale, pad = 14.f * scale, badgeGap = 12.f * scale;
    float badgesWide = tips.empty() ? 0.f : -badgeGap;
    for (const auto& tip : tips) badgesWide += controlWidth(tip.control, glyph) + badgeGap;
    float wide = std::max(layoutTextSize(need, 1.08f * scale).X,
                          tips.empty() ? 0.f : std::max(layoutTextSize(lab::text::bindTips, words).X, badgesWide));
    wide += 2.f * pad;
    const float row = 32.f * scale;
    const float head = tips.empty() ? 36.f * scale : 54.f * scale;
    const float tall = head + (tips.empty() ? 0.f : row + 8.f * scale) + pad * .4f;
    const float left = (hudScreen.width - wide) * .5f, y = underGuide;
    claimCenter(wide, y + tall);
    drawPlate(left, y, wide, tall, scale, palette.accent, light ? .08f : .13f);
    textAt(need, left + pad, y + 20.f * scale, 1.08f * scale, canvasColor(palette.text), false, bold);
    if (!tips.empty()) {
        textAt(lab::text::bindTips, left + pad, y + 42.f * scale, words, canvasColor(secondaryText));
        float bx = left + (wide - badgesWide) * .5f;
        const float mid = y + head + row * .5f;
        for (const auto& tip : tips) {
            drawControl(tip.control, bx, mid, glyph);
            bx += controlWidth(tip.control, glyph) + badgeGap;
        }
    }
}

// ---- Three, two, one, go ----
if (const auto count = tutor.count()) {
    const float age = tutor.countAge(), pop = 1.f - std::min(age / .16f, 1.f);
    const std::string words = *count ? std::to_string(*count) : "Go!";
    const float digit = (4.8f + 1.4f * pop * pop) * scale;
    // High up, clear of the car and the ball. No panel: a thin crisp edge and a faint drop shadow keep it readable.
    const float middle = std::max(hudScreen.height * .17f, underGuide + 62.f * scale);
    const float left = (hudScreen.width - textSize(words, digit, false, bold).X) * .5f, edge = 1.7f * scale;
    fade = *count ? std::clamp((1.f - age) / .18f, 0.f, 1.f) : std::clamp((.8f - age) / .25f, 0.f, 1.f);
    const LinearColor shadow{0.f, 0.f, 0.f, 70.f}, dark{8.f, 12.f, 20.f, 200.f};
    textAt(words, left + edge, middle + edge * 2.2f, digit, shadow, false, bold);
    for (const auto& [x, y] : {std::pair{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}, {-.7f, -.7f}, {.7f, -.7f}, {-.7f, .7f}, {.7f, .7f}})
        textAt(words, left + x * edge, middle + y * edge, digit, dark, false, bold);
    textAt(words, left, middle, digit, *count ? LinearColor{255.f, 255.f, 255.f, 255.f} : canvasColor(good), false, bold);
    fade = 1.f;
}

return;
