// Geometry and timing rules behind the canvas HUD, checked without the game.
#include "HudAnnouncement.h"
#include "HudLayout.h"

#include <array>
#include <iostream>
#include <string>
#include <utility>

using namespace training;
using namespace training::hud;

namespace {
int failures = 0;
void check(bool ok, const std::string& what)
{
    if (ok) return;
    ++failures;
    std::cerr << "FAILED: " << what << '\n';
}
bool inside(const Box& box, const Screen& screen)
{
    return box.x >= 0.f && box.y >= 0.f && box.right() <= screen.width && box.bottom() <= screen.height;
}

void corners()
{
    constexpr std::array sizes{std::pair{1024.f, 768.f}, std::pair{1280.f, 720.f}, std::pair{1440.f, 1080.f},
                               std::pair{1920.f, 1080.f}, std::pair{2560.f, 1440.f}, std::pair{3440.f, 1440.f},
                               std::pair{3840.f, 2160.f}};
    constexpr std::array all{HudCorner::topLeft, HudCorner::topRight, HudCorner::bottomLeft, HudCorner::bottomRight};
    for (const auto& [width, height] : sizes) for (const auto corner : all) for (const bool withBadge : {false, true}) {
        const Screen screen{width, height, corner, hudScale(height)};
        const float scale = screen.scale, prompt = promptScale(height);
        const auto name = std::to_string(static_cast<int>(width)) + "x" + std::to_string(static_cast<int>(height))
            + " corner " + std::to_string(static_cast<int>(corner));
        const Box center{(width - 180.f * scale) * .5f, 0.f, 180.f * scale, 140.f * scale};
        // From the minimized Freeplay tile to the tallest panel the plugin shows.
        for (const auto& [w, h] : {std::pair{54.f, 50.f}, std::pair{214.f, 91.f}, std::pair{250.f, 330.f}}) {
            const auto hud = screen.anchored(w * scale, h * scale, withBadge);
            const auto hold = promptBox(screen, 54.f * scale, 50.f * scale);
            const auto launcher = launcherBox(width, height, corner, true, 205.f * prompt);
            check(inside(hud, screen), name + ": HUD leaves the screen");
            check(inside(hold, screen), name + ": hold prompt leaves the screen");
            check(inside(launcher, screen), name + ": launcher leaves the screen");
            check((hold.x < width * .5f) == hudOnRight(corner), name + ": hold prompt is not opposite the HUD");
            check(!overlaps(hold, hud), name + ": hold prompt covers the HUD");
            check(!overlaps(hold, center), name + ": hold prompt covers the center clock");
            check(!overlaps(launcher, hud), name + ": launcher covers the HUD");
            if (withBadge) {
                const auto badge = screen.badge(170.f * scale);
                check(!overlaps(badge, hud), name + ": shot badge covers the HUD");
                check(!overlaps(badge, hold), name + ": shot badge covers the hold prompt");
            }
        }
    }
}

void expansion()
{
    check(!ExpandReasons{}.any(), "Nothing pending keeps the HUD minimized.");
    check(ExpandReasons{.paused = true}.any() && ExpandReasons{.menuPeek = true}.any()
        && ExpandReasons{.flagPrompt = true}.any() && ExpandReasons{.timeNearlyUp = true}.any(),
        "Pausing, the menu, its hold prompt and the last 20 seconds open the HUD.");
    const Expansion closed{0.f}, open{1.f};
    check(closed.plate == 0.f && closed.full == 0.f && closed.mini == 1.f, "Fully minimized shows only the small layout.");
    check(open.plate == 1.f && open.full == 1.f && open.mini == 0.f, "Fully open shows only the panel.");
    for (int i = 0; i <= 100; ++i) {
        const Expansion view{i / 100.f};
        check(view.full == 0.f || view.mini == 0.f, "The two layouts never show at once.");
        check(view.full == 0.f || view.plate > .98f, "Panel text waits for its plate.");
    }
}

void countdown()
{
    check(!Countdown{5.1f}.closing && Countdown{5.f}.closing && Countdown{0.f}.closing, "The last five seconds close.");
    check(Countdown{4.f}.pulse == 1.f && Countdown{3.5f}.pulse == 0.f, "Each second lands once, then settles.");
    check(Countdown{0.f}.pulse == 0.f, "0:00 holds still.");
}

void announcement()
{
    AnnouncementState state;
    check(!state.active() && !state.holding(), "Nothing shows at first.");
    state.show({.title = "Double Taps"});
    check(state.active() && state.holding() && !state.visible(), "A queued card holds before its first frame.");
    state.advance(1.5f);
    check(state.holding() && state.visible() && state.pose().opacity == 1.f, "The hold outlasts the entrance.");
    state.advance(.2f);
    check(!state.holding() && state.active(), "Play resumes while the card is still readable.");
    state.advance(5.f);
    check(!state.active() && state.pose().opacity == 0.f, "The card leaves on time.");
    state.show({.title = "Freeplay", .holdSeconds = 0.f});
    check(state.active() && !state.holding(), "A card can show without holding play.");
    state.show({.title = "Long", .holdSeconds = 6.f});
    state.advance(5.9f);
    check(state.holding(), "A long hold extends the card.");
    state.dismiss();
    check(!state.holding(), "Dismissing releases the hold.");
    check(announcementPose(0.f, 2.f).opacity == 0.f && announcementPose(2.f, 2.f).opacity == 0.f, "The card starts and ends clear.");
}
} // namespace

int main()
{
    corners();
    expansion();
    countdown();
    announcement();
    if (!failures) std::cout << "HUD layout checks passed.\n";
    return failures != 0;
}
