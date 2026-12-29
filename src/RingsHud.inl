// Rings HUD and the rings themselves. Included inside AscendTraining::Draw, so it shares the plates,
// text and HUD Location of the other modes.
//
//   in the world   rings drawn like the game's own Aerial Targets: a thin glowing tube with a pale core and a faint haze
//                  inside. The next ring is in the Ring Color with its haze gently pulsing; the ones after it are
//                  white. A subtle glowing white trail runs from ring to ring. DX11 draws them in the scene, so the
//                  car and the arena hide what is behind them; the Canvas draws a plain version until that is ready.
//   HUD corner     Rings, the mode, the count and the best, with the clock tab under it.
//   center         +time, -time and Bullseye for a moment after each ring or touch, and the New Record banner.
// The plate turns yellow instead of red when the run that is ending has beaten a best.

namespace rings = training::rings;
// The rings are part of the arena, so like the goal barrier they stay up while the game is paused, under either menu.
if (!rings_ || (!CanDrawGameplay() && !barrierPaused)) {
    dx11Barrier_.clear();
    return;
}
// The game's own menus (the main menu keeps the arena behind it for a moment) are no place for rings or the plate.
// The pause menu is the one exception: the plate stays up behind it.
{
    const auto menuStack = gameWrapper->GetMenuStack();
    const std::string topMenu = menuStack.IsNull() ? std::string{} : menuStack.GetTopMenu();
    if (!topMenu.empty() && topMenu != "None" && topMenu != "MidGameMenuMovie") {
        dx11Barrier_.clear();
        return;
    }
}
auto& runtime = *rings_;
const auto& session = runtime.session;
const float scale = hudScreen.scale;
const auto now = std::chrono::steady_clock::now();
const auto ghost = runtime.best && session.started() ? rings::ghostAt(*runtime.best, session.elapsed()) : std::nullopt;

if (!drawRingCourse(session.rings(), rings::isRace(session.options().mode) ? rings::sprintRings : 0,
                    rings::bullseyeMatters(session.options().mode), ghost)) dx11Barrier_.clear();
if (menuOpen_) return;

constexpr training::UiColor recordGold{.98f, .74f, .28f};

// ---- Stick guide ----
if (runtime.stick && !pausedTraining) {
    const auto& guide = *runtime.stick;
    if (guide.keys) {
        const float radius = 40.f * scale, pad = 11.f * scale, side = 2.f * (radius + pad);
        const Vector2F gate{hudScreen.width * .5f, 14.f * scale + side * .5f};
        drawPlate(gate.X - side * .5f, gate.Y - side * .5f, side, side, scale, palette.accent, light ? .09f : .17f, 1.f, HudPlate::panel);
        const auto wanted = ascend::lab::guide::toKeys(guide.want), held = ascend::lab::guide::toKeys(guide.live);
        const float cell = radius * .62f, pitch = cell + 2.f * scale;
        struct Key { float x, y; bool wanted, held; };
        for (const auto& key : {Key{0.f, -1.f, wanted.y > 0.f, held.y > 0.f}, Key{-1.f, 0.f, wanted.x < 0.f, held.x < 0.f},
                                Key{0.f, 0.f, wanted.y < 0.f, held.y < 0.f}, Key{1.f, 0.f, wanted.x > 0.f, held.x > 0.f}}) {
            const float x = gate.X + key.x * pitch - cell * .5f, y = gate.Y + key.y * pitch, edge = std::max(1.f, 1.6f * scale);
            const auto line = key.wanted && key.held ? goalAccent : key.wanted ? palette.accent : key.held ? missAccent
                : training::blendColor(palette.panel, palette.text, .3f);
            box(x, y, cell, cell, canvasColor(line));
            if (!key.held) box(x + edge, y + edge, cell - 2.f * edge, cell - 2.f * edge, canvasColor(palette.background));
        }
        noticeTop = std::max(noticeTop, gate.Y + side * .5f + 10.f * scale);
    } else {
        drawStickDirectionGlow(canvas, hudScreen, glowDot_.get(), guide.want, palette.accent);
        drawPlayerStickGlow(canvas, hudScreen, glowDot_.get(), guide.live, guide.miss);
    }
}

// ---- New Record ----
if (now < runtime.noticeUntil) {
    const bool timed = session.options().mode == rings::Mode::timeAttack;
    const auto title = timed ? "New Record: " + rings::clockText(session.elapsed())
        : "New Record: Streak of " + std::to_string(progress_.ringsRecords.classicRings[static_cast<std::size_t>(session.options().difficulty)]);
    constexpr float labelScale = 1.23f;
    const float iconSize = 31.f * scale, padding = 12.f * scale;
    const bool trophy = trophyIcon_ && trophyIcon_->IsLoadedForCanvas();
    const float iconSpace = trophy ? iconSize + padding : 0.f;
    const float width = 2.f * padding + iconSpace + textSize(title, labelScale * scale, false, bold).X;
    const float height = 46.f * scale;
    const float left = (hudScreen.width - width) * .5f;
    drawPlate(left, noticeTop, width, height, scale, recordGold, .18f, 1.f, HudPlate::panel, HudPlateTone::record);
    if (trophy) {
        const auto source = trophyIcon_->GetSizeF();
        canvas.SetColor(255, 255, 255, 255);
        canvas.SetPosition(Vector2F{left + padding, noticeTop + (height - iconSize) * .5f});
        canvas.DrawTile(trophyIcon_.get(), iconSize, iconSize, 0, 0, source.X, source.Y,
                        LinearColor{1, 1, 1, 1}, 0, 2);
    }
    textAt(title, left + padding + iconSpace, noticeTop + height * .5f, labelScale * scale, canvasColor(palette.text), false, bold);
}

// ---- Center feedback ----
const bool feedback = now < runtime.feedbackUntil;
if (feedback && runtime.feedback != rings::Event::none) {
    const float left = std::chrono::duration<float>(runtime.feedbackUntil - now).count();
    const float alpha = std::clamp(left / .3f, 0.f, 1.f);
    std::string words;
    if (runtime.feedback == rings::Event::bullseye) words = "BULLSEYE";
    if (runtime.feedback == rings::Event::respawn && runtime.strayed) words = "TOO FAR";
    if (std::abs(runtime.feedbackClock) > .01) {
        char change[24];
        std::snprintf(change, sizeof(change), "%+.1fs", runtime.feedbackClock);
        words += words.empty() ? change : std::string("  ") + change;
    }
    // Chase Your Best: how this ring went against the best run.
    const bool compared = runtime.feedback == rings::Event::ring && runtime.gap.has_value();
    if (compared) {
        words = rings::gapText(*runtime.gap);
        for (char& c : words) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    if (runtime.feedbackSeen != runtime.feedbackUntil) {
        runtime.feedbackSeen = runtime.feedbackUntil;
        runtime.feedbackAt = now;
    }
    if (!words.empty()) {
#include "CanvasLettering.inl"
        const auto ink = compared && *runtime.gap > 0. ? missAccent : runtime.feedback == rings::Event::respawn ? (runtime.recordEnded ? recordGold : missAccent)
            : runtime.feedback == rings::Event::bullseye ? ringInk : goalAccent;
        // It lands as a Freestyle score line does, left of the way ahead rather than over the next ring.
        const float old = std::chrono::duration<float>(now - runtime.feedbackAt).count();
        const float landing = std::clamp(1.f - old / .16f, 0.f, 1.f);
        const float size = 27.f * hudScreen.scale * (1.f + .35f * landing * landing);
        const float x = hudScreen.width * .5f - .16f * hudScreen.height - width(words, size)
            - 26.f * hudScreen.scale * landing * landing;
        glowing(words, std::max(hudScreen.gutter(), x), .44f * hudScreen.height, size, ink, alpha, .5f + .4f * landing);
    }
}

// ---- The HUD plate ----
const auto& options = session.options();
const hud::ExpandReasons reasons{.paused = pausedTraining, .menuPeek = now < hudPeekUntil_,
                                 .timeNearlyUp = options.mode == rings::Mode::timeAttack && session.remaining() <= 10.};
if (reasons.any() || runtime.held || !session.started()) runtime.hudOpened = now;
const bool expanded = std::chrono::duration<float>(now - runtime.hudOpened).count() < hud::minimizeAfterSeconds;
const float elapsedFrames = runtime.hudLastFrame == std::chrono::steady_clock::time_point{} ? 0.f
    : std::clamp(std::chrono::duration<float>(now - runtime.hudLastFrame).count(), 0.f, .25f);
runtime.hudLastFrame = now;
const float step = elapsedFrames * hud::expansionPerSecond;
runtime.hudExpansion += std::clamp((expanded ? 1.f : 0.f) - runtime.hudExpansion, -step, step);
const hud::Expansion view{runtime.hudExpansion};

auto tone = HudPlateTone::neutral;
auto frameAccent = palette.accent;
if (feedback && runtime.feedback == rings::Event::respawn && runtime.recordEnded) {
    tone = HudPlateTone::record;
    frameAccent = recordGold;
} else if (feedback && runtime.feedback == rings::Event::respawn) {
    tone = HudPlateTone::miss;
    frameAccent = missAccent;
} else if (feedback && runtime.feedback != rings::Event::none) {
    tone = HudPlateTone::goal;
    frameAccent = goalAccent;
}
const bool strip = warmup_.active && !warmup_.queue.empty();
const bool race = rings::isRace(options.mode), timeAttack = options.mode == rings::Mode::timeAttack;
const auto clock = strip ? clockText(warmup_.remaining) : rings::clockText(session.clock(), race);
const auto& records = progress_.ringsRecords;
const auto slot = static_cast<std::size_t>(options.difficulty);
std::string count, best;
auto bestInk = secondaryText;
if (race) {
    count = std::to_string(session.passed()) + " / " + std::to_string(rings::sprintRings);
    const double fastest = options.mode == rings::Mode::sprint ? records.sprintSeconds[slot] : runtime.best ? runtime.best->time() : 0.;
    if (runtime.gap) {
        best = rings::gapText(*runtime.gap);
        bestInk = *runtime.gap > 0. ? missAccent : goalAccent;
    } else if (fastest > 0.) best = "Best " + rings::clockText(fastest, true);
} else if (timeAttack) {
    count = std::to_string(session.passed()) + (session.passed() == 1 ? " ring" : " rings");
    if (records.timeAttackSeconds > 0.) best = "Best " + rings::clockText(records.timeAttackSeconds);
} else {
    count = std::to_string(session.passed()) + (session.passed() == 1 ? " ring" : " rings");
    if (records.classicRings[slot] > 0) best = "Best " + std::to_string(records.classicRings[slot]);
}
if (!session.ranked()) best = "Unranked"; // Difficulty changed partway, or slowed down.
const std::string subtitle = std::string(rings::modeNames.at(static_cast<std::size_t>(options.mode)))
    + (timeAttack ? "" : std::string("  |  ") + rings::difficultyNames.at(slot))
    + (options.speed < 100 ? "  |  " + std::to_string(options.speed) + "%" : "");
const float inset = 13.f * scale, titleHeight = 47.f * scale, rowHeight = 30.f * scale;
const float panelHeight = titleHeight + 3.f * rowHeight + (strip ? warmupStripHeight : 0.f);
const float timerHeight = 43.f * scale, timerJoin = 2.f * scale;
hudBox = hudScreen.anchored(234.f * scale, panelHeight + timerHeight - timerJoin, false);
const hud::Box panel{hudBox.x, hudBox.y, hudBox.w, panelHeight};
const auto mini = hudScreen.anchored(std::max(54.f * scale, layoutTextSize(count, .85f * scale, true).X + 16.f * scale), 50.f * scale, false);
const auto plate = hud::lerp(mini, panel, view.plate);
const bool showClock = options.mode != rings::Mode::classic || strip;
const hud::Countdown countdown{strip ? warmup_.remaining : timeAttack ? static_cast<float>(session.remaining()) : 60.f};
if (view.full > 0.f && showClock) {
    // The last seconds of a record run are yellow, not red.
    const auto timerAccent = countdown.closing ? (runtime.streakBest && !strip ? recordGold : closingColor) : frameAccent;
    const auto timerTone = countdown.closing && tone == HudPlateTone::neutral
        ? (runtime.streakBest && !strip ? HudPlateTone::record : HudPlateTone::miss) : tone;
    const float digitScale = 1.65f * scale * (1.f + .08f * countdown.pulse);
    const float clockWidth = textSize(clock, digitScale, true).X;
    const float timerBody = std::max(110.f * scale, layoutTextSize(clock, 1.65f * scale, true).X + 2.f * inset + (strip ? 26.f * scale : 0.f));
    const float timerTop = panel.bottom() - timerJoin - (1.f - hud::smooth(view.full)) * timerHeight * .45f;
    drawPlate(panel.x, timerTop, timerBody / .87f, timerHeight, scale, timerAccent,
              (light ? .09f : .18f) + .12f * countdown.pulse, view.full, HudPlate::angledTimer, timerTone, 1.f + .35f * countdown.pulse);
    fade = view.full;
    if (strip) modeIcon(hud::Icon::warmup, panel.x + 10.f * scale, timerTop + timerHeight * .5f, 23.f * scale, timerAccent);
    textAt(clock, panel.x + (timerBody - clockWidth) * .5f + (strip ? 10.f * scale : 0.f), timerTop + timerHeight * .5f, digitScale, canvasColor(palette.text), true);
    fade = 1.f;
}
drawPlate(plate.x, plate.y, plate.w, plate.h, scale, frameAccent, light ? .09f : .17f, 1.f, HudPlate::panel, tone);
const auto logo = [&](float left, float mid, float size) {
    if (hudRingsIcon_ && hudRingsIcon_->IsLoadedForCanvas()) iconAt(hudRingsIcon_.get(), left, mid, size, frameAccent);
    else modeIcon(hud::Icon::freeplay, left, mid, size, frameAccent);
};
logo(std::lerp(mini.x + (mini.w - 27.f * scale) * .5f, panel.x + inset, view.plate),
     std::lerp(mini.y + 18.f * scale, panel.y + 22.f * scale, view.plate), 27.f * scale);
if (view.mini > 0.f) {
    fade = view.mini;
    const auto shortCount = std::to_string(session.passed());
    textAt(shortCount, mini.x + (mini.w - textSize(shortCount, .85f * scale, true).X) * .5f, mini.y + 38.f * scale,
           .85f * scale, canvasColor(palette.text), true);
}
if (view.full > 0.f) {
    fade = view.full;
    textAt("Rings", panel.x + inset + 35.f * scale, panel.y + 22.f * scale, 1.65f * scale, canvasColor(palette.text), false, bold);
    if (strip) drawWarmupStrip(panel.x + inset, panel.y + titleHeight - 4.f * scale, panel.w - 2.f * inset, frameAccent);
    const float rowA = panel.y + titleHeight + (strip ? warmupStripHeight : 0.f) + rowHeight * .4f, rowB = rowA + rowHeight;
    textAt(subtitle, panel.x + inset, rowA, .91f * scale, canvasColor(secondaryText));
    textAt(count, panel.x + inset, rowB, 1.05f * scale, canvasColor(palette.text), true, bold);
    if (!best.empty())
        textAt(best, panel.x + panel.w - inset - textSize(best, .91f * scale).X, rowB, .91f * scale, canvasColor(bestInk));
    // Reset Run, with its button or key, as in the other timed modes.
    const float rowC = rowB + rowHeight;
    textAt(restartHint_, panel.x + inset, rowC, .91f * scale, canvasColor(secondaryText));
    if (restartHintButton_ && view.full > .5f) {
        const Vector2F center{panel.x + panel.w - inset - 11.f * scale, rowC};
        drawPadGlyph(canvas, center, .72f * scale, restartHintButton_, playStationGlyphs_, canvasColor(palette.text), canvasColor(frameAccent),
                     stickIcon(restartHintButton_), playStationIcon(restartHintButton_), hudAtlas_.get(), padLabel);
        drawHoldRing(center, .88f * scale, restartShortcutHoldProgress_);
    }
}
fade = 1.f;
return;
