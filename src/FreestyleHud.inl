// Freestyle HUD and the target in the goal. Included inside AscendTraining::Draw, so it shares the text helpers.
//
//   in the world   a solid red and white target hung in the top half of the goal, which swings back flat on its hinge
//                  when the ball strikes it. DX11 draws it in the scene, so the ball and the car pass in front of it; the Canvas draws
//                  its outline until that is ready.
//   left of the car   the score of this go, counting up, with what earned it stacked above. A line fades 2.4 seconds
//                     after it last grew. The setup's best score sits underneath.
//   bottom left       which setup this is, out of how many.
//   in the goal replay   the score again, each line going up as the replay gets to where it was earned, and the target
//                        standing until the replay ball knocks it down. The net behind is left open.

namespace style = ascend::freestyle;
const bool replaying = gameWrapper->IsInReplay() || (freestyle_ && freestyle_->replaying);
if (!freestyle_ || (!CanDrawGameplay() && !barrierPaused && !replaying)) {
    dx11Barrier_.clear();
    return;
}
if (!replaying || GamePaused()) {
    // As in Rings: the pause menu may keep it, every other game menu hides it.
    const auto menuStack = gameWrapper->GetMenuStack();
    const std::string topMenu = menuStack.IsNull() ? std::string{} : menuStack.GetTopMenu();
    if (!topMenu.empty() && topMenu != "None" && topMenu != "MidGameMenuMovie") {
        dx11Barrier_.clear();
        return;
    }
}
auto& runtime = *freestyle_;
const float scale = .65f * hudScreen.scale; // The score, under the other HUDs.
const auto now = std::chrono::steady_clock::now();
const auto age = [&](std::chrono::steady_clock::time_point then) { return std::chrono::duration<float>(now - then).count(); };

// ---- The target ----
bool submitted = false;
if (auto camera = gameWrapper->GetCamera(); camera) {
    std::optional<float> down;
    if (runtime.targetHit) down = age(runtime.targetHitAt);
    const auto view = barrierProjection(canvas, camera);
    training::GoalBarrierScene scene{};
    if (runtime.aim) {
        const auto& a = runtime.aim->attempt;
        const bool wall = runtime.aim->options.wall();
        if (view && wall) training::appendAimWall(scene, a);
        if (view && runtime.aimMissAt != std::chrono::steady_clock::time_point{})
            training::appendAimMissGlow(scene, a, wall, age(runtime.aimMissAt));
        const auto submit = [&](const training::aim::Target& target, bool bonus) {
            const auto& s = target.spot;
            const bool hit = a.hit && a.triple == bonus;
            const auto center = training::aim::world({a.center + s.x, a.plane + style::target::faceBehindLine, s.z}, a.direction);
            if (view) {
                scene.solids.push_back(training::aim::targetSolid(s, a.center, a.plane, a.direction, training::aim::practiceCasing,
                    hit ? std::optional{age(runtime.endedAt)} : std::nullopt,
                    {palette.accent.r, palette.accent.g, palette.accent.b}));
            }
            if ((!view || !dx11Barrier_.isReady()) && !hit && !barrierPaused)
                drawTargetStandIn(canvas, camera, {center.x, center.y, center.z}, s.radius, canvasColor(palette.accent));
        };
        submit(a.main, false);
        if (a.bonus) submit(*a.bonus, true);
    } else {
        // The net behind the player is closed, as in the other drills.
        if (!replaying)
            scene.goals[1] = training::GoalBarrierPlane{runtime.closedCenterX, runtime.closedPlane, runtime.closedPlane < 0.f ? -1.f : 1.f,
                                                        {}, {}, blockerColor_, 0.f, {}, customBlockerColor_};
        const auto spotOfTarget = runtime.attempt.scorer().target();
        const auto eye = camera.GetPOV().location;
        scene.solids = style::target::model(spotOfTarget, down, {eye.X, eye.Y, eye.Z});
        // The Canvas stand-in is only for play.
        if (!replaying && !barrierPaused && (!view || !dx11Barrier_.isReady())) {
            if (panelTile_ && !panelTile_->IsLoadedForCanvas()) panelTile_->LoadForCanvas();
            if (auto server = gameWrapper->GetGameEventAsServer(); server && panelTile_ && panelTile_->IsLoadedForCanvas()) {
                auto ball = server.GetBall();
                auto car = gameWrapper->GetLocalCar();
                std::optional<Vector> ballCenter;
                if (ball) ballCenter = ball.GetLocation();
                drawBlockers(canvas, camera, {}, nullptr, car, ballCenter, training::standardRadius, runtime.closedPlane,
                             runtime.closedCenterX, scene.goals[1]->fieldSign, blockerColor_, *panelTile_, customBlockerColor_);
            }
            if (!down)
                drawTargetStandIn(canvas, camera, {spotOfTarget.x, style::goalPlane + style::target::faceBehindLine, spotOfTarget.z},
                                  style::target::radius);
        }
    }
    if (view) {
        scene.view = *view;
        dx11Barrier_.submit(std::move(scene));
        submitted = true;
    }
}
if (!submitted) dx11Barrier_.clear();
if (menuOpen_) return;

// ---- The score ----
constexpr training::UiColor recordGold{.98f, .74f, .28f};
constexpr float lineStays = 2.4f, lineFades = .4f;
const auto commas = [](int value) {
    auto text = std::to_string(value);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(static_cast<std::size_t>(i), ",");
    return text;
};
#include "CanvasLettering.inl"

// Left of the middle and below it, where it is read without looking away. The car sits in the middle of the screen,
// so nothing reaches within a fifth of the screen's height of it: a long row shrinks instead.
const float middle = hudScreen.width * .5f;
const float left = std::max(hudScreen.gutter(), middle - .49f * hudScreen.height);
const float carEdge = middle - .22f * hudScreen.height;
const auto fit = [&](float x, float wanted) { return wanted > 0.f ? std::min(1.f, (carEdge - x) / wanted) : 1.f; };
const float totalMid = .63f * hudScreen.height;
if (runtime.aim) {
    if (warmup_.active && !warmup_.queue.empty())
        drawWarmupStrip(hudScreen.gutter(), hudScreen.gutter(), 280.f * hudScreen.scale, palette.accent);
    const auto& run = *runtime.aim;
    const auto& a = run.attempt;
    const auto mode = run.options.mode;
    const bool timed = mode == training::aim::timed;
    const bool best = run.newBest && (timed || (run.chain > 0 && run.chain == run.longest));
    const float bump = a.hit ? std::max(0.f, 1.f - age(runtime.endedAt) / .28f) : 0.f;
    const float streakY = hudScreen.height * .86f;
    const float streakSize = 36.f * scale * (1.f + .18f * std::sin(bump * 3.14159f));
    const auto centered = [&](const std::string& text, float y, float size, training::UiColor ink, float halo) {
        glowing(text, middle - width(text, size) * .5f, y, size, ink, 1.f, halo);
    };
    const bool missed = run.chain == 0 && runtime.aimMissAt != std::chrono::steady_clock::time_point{}
        && age(runtime.aimMissAt) < .83f;
    const auto streakInk = missed ? missAccent : run.chain >= 5 ? recordGold : run.chain >= 2 ? palette.accent : palette.text;
    centered(commas(run.chain) + " STREAK", streakY, streakSize, streakInk,
             missed ? .9f : run.chain >= 2 ? .65f + .35f * bump : .24f);
    const int streakBest = timed ? run.longest : std::max(run.prior, run.longest);
    if (streakBest > 0)
        centered((!timed && best ? "NEW BEST  " : "BEST  ") + commas(streakBest),
                 streakY + 29.f * scale, 21.f * scale, !timed && best ? recordGold : palette.text, .17f);
    const auto line = [&](const std::string& text, float offset, float height, training::UiColor ink) {
        const float size = height * scale;
        glowing(text, left, totalMid + offset * scale, size * fit(left, width(text, size)), ink, 1.f, .14f);
    };
    if (timed) {
        const auto tally = commas(run.points);
        const float px = 58.f * scale * (1.f + .12f * std::sin(bump * 3.14159f));
        line(clockText(run.remaining()), -46.f, 23.f, palette.text);
        glowing(tally, left, totalMid, px * fit(left, width(tally, px)), best ? recordGold : palette.accent, 1.f, .65f);
    }
    const auto record = std::max(run.prior, run.score());
    if (timed && record) line((best ? "NEW BEST SCORE  " : "BEST SCORE  ") + commas(record), 46.f, 20.f,
                              best ? recordGold : palette.text);
    if (a.hit) {
        const std::string reward = a.triple ? "TRIPLE" : a.bull ? "BULLSEYE" : "HIT";
        centered(timed ? reward + "  +" + commas(a.gain) : reward,
                 streakY - 39.f * scale, 24.f * scale, recordGold, .30f);
    } else if (a.bonus && !a.complete) line("SMALL TARGET  x3", -85.f, 19.f, recordGold);
    return;
}
const auto& pick = style::setupPicks[runtime.setup];
const bool missed = runtime.result == style::End::missed;
const float pulse = .5f + .5f * std::sin(static_cast<float>(std::fmod(
    std::chrono::duration<double>(now.time_since_epoch()).count(), 6.283185307 / 5.) * 5.));

const int best = progress_.freestyleRecords.best(style::recordKey(pick.id, runtime.mirrored));
const float footMid = totalMid + 47.f * scale;
// A replay keeps the news until the last of the score is back up.
const bool newBest = runtime.newBest && (!runtime.replaying || runtime.beat >= runtime.beats.size());
const std::string bestWords = newBest ? "NEW BEST!" : best ? "BEST " + commas(best) : "NO SCORE YET";
float footSize = 17.f * scale;
footSize *= fit(left, width(bestWords, footSize));
glowing(bestWords, left, footMid, footSize, newBest ? recordGold : palette.text, 1.f,
        newBest ? .45f + .5f * pulse : 0.f);
const float placeSize = 22.f * scale;
const auto place = "Setup " + std::to_string(runtime.setup + 1) + " / " + std::to_string(style::setupCount)
    + (runtime.mirrored ? ", Mirrored" : "");
glowing(place, hudScreen.gutter(),
        hudScreen.height - hudScreen.gutter() - .5f * placeSize, placeSize, palette.text, 1.f, 0.f);

const float frameTime = runtime.hudLastFrame == std::chrono::steady_clock::time_point{} ? 1.f : std::clamp(age(runtime.hudLastFrame), 0.f, .25f);
runtime.hudLastFrame = now;
runtime.hudScore += (runtime.shown - runtime.hudScore) * (1.f - std::exp(-14.f * frameTime));
if (std::abs(runtime.shown - runtime.hudScore) < 1.f) runtime.hudScore = static_cast<float>(runtime.shown);
float bump = 0.f; // The number swells and flares for a moment with every award.
for (const auto& line : runtime.lines) if (line.points) bump = std::max(bump, 1.f - age(line.at) / .22f);
bump = std::clamp(bump, 0.f, 1.f);
const auto total = commas(static_cast<int>(std::lround(runtime.hudScore)));
float totalSize = 62.f * scale * (1.f + .12f * std::sin(bump * 3.14159f));
totalSize *= fit(left, width(total, totalSize));
glowing(total, left, totalMid, totalSize, missed ? missAccent : newBest ? recordGold : palette.accent, 1.f,
        newBest ? .7f + .3f * pulse : .65f + .35f * bump);

// Newest at the bottom, next to the score. A line that fades lets the ones above it down.
const auto nameInk = training::blendColor(palette.accent, white, .12f);
const auto pointsInk = training::blendColor(palette.accent, white, .82f);
float mid = totalMid - 58.f * scale;
int shown = 0;
std::vector<const FreestyleRuntime::Line*> newest;
for (const auto& line : runtime.lines) if (replaying || age(line.at) < lineStays + lineFades) newest.push_back(&line);
std::ranges::stable_sort(newest, [](const auto* a, const auto* b) { return a->id > b->id; });
for (const auto* line : newest) {
    if (++shown > 7) break;
    const float old = replaying ? std::min(age(line->at), lineStays) : age(line->at); // A replay's lines stay up.
    const float alpha = std::clamp((lineStays + lineFades - old) / lineFades, 0.f, 1.f);
    const float landing = std::clamp(1.f - old / .16f, 0.f, 1.f);
    const float pop = 1.f + .35f * landing * landing;
    // Each row keeps its own step in from the edge, so the stack reads as a string of calls rather than a table.
    constexpr std::array steps{0.f, 20.f, 8.f, 28.f};
    const float x = left + (line->points ? steps[static_cast<std::size_t>(line->id) % steps.size()] : 0.f) * scale
        - 26.f * scale * landing * landing;
    float nameSize = (line->big ? 28.f : 22.f) * scale * pop, size = (line->big ? 33.f : 27.f) * scale * pop;
    const auto points = line->points ? "+" + commas(line->points) : std::string{};
    const float gap = line->points ? 9.f * scale : 0.f;
    if (!line->points) nameSize = size;
    const float shrink = fit(x + gap, (line->points ? width(points, size) : 0.f) + width(line->words, nameSize));
    size *= shrink;
    nameSize *= shrink;
    const float glow = (line->big ? .75f : .5f) + .4f * landing;
    float words = x;
    if (line->points) {
        glowing(points, x, mid, size, pointsInk, alpha, glow * .7f);
        words += width(points, size) + gap;
    }
    glowing(line->words, words, mid + (line->points ? 1.5f * scale : 0.f), nameSize,
            !line->points ? missAccent : line->big ? recordGold : nameInk, alpha, glow);
    mid -= (line->big ? 37.f : 31.f) * scale * hud::smooth(alpha);
}
return;
