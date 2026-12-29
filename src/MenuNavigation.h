#pragma once

#include "MenuPreferences.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <vector>

namespace training {

enum MenuInput : unsigned {
    menuUp = 1, menuDown = 2, menuLeft = 4, menuRight = 8,
    menuAccept = 16, menuBack = 32, menuTraining = 64, menuSettings = 128,
    menuPlay = 256, menuEnter = 512, menuFavorite = 1024, menuFreePlay = 2048, menuEscape = 4096,
    menuStart = 8192, menuAllArenas = 16384, menuFavoriteArenas = 32768,
    menuMaps = 65536,
    menuClose = 131072 // Sent with menuEscape by the menu keybind: puts the menu away from any page.
};

class MenuPad {
public:
    using Clock = std::chrono::steady_clock;

    unsigned update(unsigned down, bool enabled, Clock::time_point now, bool accelerateHorizontal = false,
                    bool freePlayAllowed = false)
    {
        if (!enabled || !armed_ || !freePlayAllowed || !(down & menuFreePlay)) {
            freePlayStart_.reset();
            freePlayProgress_ = 0;
        }
        if (!enabled) {
            armed_ = false;
            held_ = 0;
            direction_ = 0;
            return 0;
        }
        if (!armed_) {
            armed_ = down == 0;
            return 0;
        }
        constexpr unsigned directions = menuUp | menuDown | menuLeft | menuRight;
        const unsigned pressed = down & ~held_;
        unsigned events = pressed & ~(directions | menuFreePlay);
        if (freePlayAllowed && (pressed & menuFreePlay)) freePlayStart_ = now;
        if (freePlayStart_ && freePlayProgress_ < 1) {
            freePlayProgress_ = holdIndicator(std::chrono::duration<float>(now - *freePlayStart_).count(), .65f);
            if (freePlayProgress_ >= 1) events |= menuFreePlay;
        }
        held_ = down;
        const unsigned directional = down & directions;
        const unsigned direction = directional & (0u - directional);
        if (direction != direction_) {
            direction_ = direction;
            heldSince_ = now;
            repeatAt_ = now + std::chrono::milliseconds(320);
            events |= direction;
        } else if (direction && now >= repeatAt_) {
            const auto heldFor = now - heldSince_;
            const bool accelerate = accelerateHorizontal && (direction & (menuLeft | menuRight));
            const int interval = !accelerate ? 100 : heldFor >= std::chrono::seconds(2) ? 22
                : heldFor >= std::chrono::seconds(1) ? 42 : 75;
            repeatAt_ = now + std::chrono::milliseconds(interval);
            events |= direction;
        }
        return events;
    }

    float freePlayProgress() const { return freePlayProgress_; }
    bool freePlayHeld() const { return freePlayStart_.has_value(); }
    bool acceptHeld() const { return (held_ & menuAccept) != 0; }

private:
    bool armed_ = false;
    unsigned held_ = 0, direction_ = 0;
    Clock::time_point repeatAt_{};
    Clock::time_point heldSince_{};
    std::optional<Clock::time_point> freePlayStart_;
    float freePlayProgress_ = 0;
};

struct MenuItem {
    std::uint32_t id;
    float left, top, right, bottom;
    bool popup, content;
    std::uint8_t column = 0; // 0 = shared/full-width, 1 = left column, 2 = right column
    bool arenaCard = false;
    bool homeTile = false;
};

struct MenuScrollSpeed {
    float fullSpeedSeconds = 0.f;
    int direction = 0;

    float update(float axis, float delta)
    {
        const int next = axis >= .95f ? 1 : axis <= -.95f ? -1 : 0;
        if (next != direction) fullSpeedSeconds = 0.f;
        direction = next;
        if (direction) fullSpeedSeconds += delta;
        return fullSpeedSeconds >= 2.f ? axis * 2.8f : axis;
    }
};

struct MenuFocus {
    MenuScrollSpeed scrollSpeed;
    std::vector<MenuItem> items;
    std::uint32_t id = 0;
    std::uint32_t popupOwner = 0;
    std::uint32_t slider = 0;
    std::uint32_t editingSlider = 0;
    std::uint32_t reorder = 0; // A stepper whose row moves with up and down while it is set.
    std::uint32_t mapGridEntry = 0; // Where Square enters the Freeplay map list.
    std::uint32_t mapReturn = 0;    // The control Square goes back to.
    std::uint32_t sideReturn = 0;   // The right-column control Square goes back to on 2-column menus.
    std::uint32_t hoveredId = 0;
    bool popup = false;
    bool scrollableContent = false;
    std::uint8_t scrollSides = 0; // Which sides of a two-sided page held more than fit last frame, a bit per column.
    // The right column is entered by opening something on the left and left again with Back, never by moving.
    bool rightByAccept = false;

    // The map list beside the Freeplay options is a side of its own that only Square enters and leaves.
    bool mapsAreSeparate() const
    {
        return mapGridEntry && std::any_of(items.begin(), items.end(), [this](const MenuItem& item) {
            return item.id == mapGridEntry && item.column == 2;
        });
    }

    bool switchMapSide()
    {
        if (popup || rightByAccept) return false;
        const auto find = [this](auto matches) { return std::find_if(items.begin(), items.end(), matches); };
        const auto from = find([this](const MenuItem& item) { return item.id == id && !item.popup; });
        if (mapsAreSeparate()) {
            if (from == items.end() || from->column != 2) {
                mapReturn = from == items.end() ? 0 : id;
                id = mapGridEntry;
                return true;
            }
            auto back = find([this](const MenuItem& item) { return item.id == mapReturn && !item.popup && item.column != 2; });
            if (back == items.end()) back = find([](const MenuItem& item) { return !item.popup && item.column == 1; });
            if (back == items.end()) return false;
            id = back->id;
            return true;
        }
        const bool hasLeft = find([](const MenuItem& item) { return !item.popup && item.column == 1; }) != items.end();
        const bool hasRight = find([](const MenuItem& item) { return !item.popup && item.column == 2; }) != items.end();
        if (!hasLeft || !hasRight) return false;
        const auto nearestInColumn = [&](int col) {
            const float targetY = from == items.end() ? 0.f : (from->top + from->bottom) * .5f;
            float best = std::numeric_limits<float>::infinity();
            std::uint32_t chosen = 0;
            for (const auto& item : items) {
                if (item.popup || item.column != col) continue;
                const float dy = from == items.end() ? item.top : std::abs((item.top + item.bottom) * .5f - targetY);
                if (dy < best) {
                    best = dy;
                    chosen = item.id;
                }
            }
            return chosen;
        };
        if (from == items.end() || from->column != 2) {
            if (from != items.end() && from->column == 1) mapReturn = id;
            auto target = find([this](const MenuItem& item) { return item.id == sideReturn && !item.popup && item.column == 2; });
            if (target != items.end()) { id = target->id; return true; }
            if (const auto next = nearestInColumn(2)) { id = next; return true; }
            return false;
        }
        sideReturn = id;
        auto back = find([this](const MenuItem& item) { return item.id == mapReturn && !item.popup && item.column == 1; });
        if (back != items.end()) { id = back->id; return true; }
        if (const auto next = nearestInColumn(1)) { id = next; return true; }
        return false;
    }

    // Down past the last control starts again at the top, on the same side of the Freeplay page.
    bool move(unsigned direction) { return step(direction) || (direction == menuDown && wrapToTop()); }

    bool wrapToTop()
    {
        const auto from = std::find_if(items.begin(), items.end(), [this](const MenuItem& item) {
            return item.id == id && item.popup == popup;
        });
        if (from == items.end()) return false;
        // A long list that opens a panel stops at its end. Rows scrolled out above it would otherwise pass for the top.
        if (!popup && rightByAccept && from->column == 1) return false;
        const bool maps = !popup && mapsAreSeparate();
        const auto* top = &*from;
        const auto center = [](const MenuItem& item) { return (item.left + item.right) * .5f; };
        for (const auto& item : items) {
            if (!popup && rightByAccept && (item.column == 2) != (from->column == 2)) continue;
            if (item.popup != popup || (!popup && !item.content) || (maps && (item.column == 2) != (from->column == 2))) continue;
            if (item.top < top->top - 4.f || (item.top < top->top + 4.f
                && std::abs(center(item) - center(*from)) < std::abs(center(*top) - center(*from)))) top = &item;
        }
        if (top->id == id) return false;
        id = top->id;
        return true;
    }

    bool step(unsigned direction)
    {
        const auto from = std::find_if(items.begin(), items.end(), [this](const MenuItem& item) {
            return item.id == id && item.popup == popup;
        });
        if (from == items.end() || !direction) return false;
        const bool horizontal = direction == menuLeft || direction == menuRight;
        const bool mapsClosed = !popup && from->column != 2 && (rightByAccept || mapsAreSeparate());
        const float sign = direction == menuLeft || direction == menuUp ? -1.f : 1.f;
        const auto centerX = [](const MenuItem& item) { return (item.left + item.right) * .5f; };
        const auto centerY = [](const MenuItem& item) { return (item.top + item.bottom) * .5f; };
        const auto search = [&](bool requireContent, int columnFilter, bool requireRowOverlap) {
            float best = std::numeric_limits<float>::infinity();
            std::uint32_t chosen = from->id;
            for (const auto& item : items) {
                if (item.id == from->id || item.popup != popup) continue;
                if (requireContent && !item.content) continue;
                if (mapsClosed && item.column == 2) continue;
                if (columnFilter >= 0 && item.column != columnFilter) continue;
                const float dx = centerX(item) - centerX(*from);
                const float dy = centerY(item) - centerY(*from);
                const float forward = (horizontal ? dx : dy) * sign;
                if (forward <= 2.f) continue;
                if (horizontal && requireRowOverlap && (item.top >= from->bottom || item.bottom <= from->top)) continue;
                if (!horizontal && forward < .55f * std::min(item.bottom - item.top, from->bottom - from->top)) continue;
                const float lateral = std::abs(horizontal ? dy : dx);
                const float score = (horizontal && !requireRowOverlap)
                    ? lateral + forward * .05f
                    : forward + lateral * (horizontal ? 1.45f : .25f);
                if (score < best) {
                    best = score;
                    chosen = item.id;
                }
            }
            return chosen;
        };

        if (!popup && rightByAccept && from->column == 2) {
            const auto next = search(false, 2, horizontal);
            if (next == from->id) return false;
            id = next;
            return true;
        }

        if (!popup && from->column != 0) {
            if (!horizontal) {
                // Stay within the active column first before dropping to shared/footer controls.
                if (const auto sameCol = search(from->content && scrollableContent && direction == menuDown, from->column, true);
                    sameCol != from->id) {
                    id = sameCol;
                    return true;
                }
                if (from->content && scrollableContent && direction == menuDown) {
                    if (const auto sameColContent = search(true, from->column, true); sameColContent != from->id) {
                        id = sameColContent;
                        return true;
                    }
                }
                if (direction == menuDown) {
                    if (const auto shared = search(false, 0, true); shared != from->id) {
                        id = shared;
                        return true;
                    }
                } else {
                    if (const auto shared = search(false, 0, true); shared != from->id) {
                        id = shared;
                        return true;
                    }
                }
                return false;
            }
            // Horizontal within the same column first; at column edge, cross to the opposite column.
            if (const auto sameCol = search(false, from->column, true); sameCol != from->id) {
                id = sameCol;
                return true;
            }
            if (from->arenaCard) {
                const auto next = std::find_if(items.begin(), items.end(), [&](const MenuItem& item) {
                    const float dx = std::abs(centerX(item) - centerX(*from));
                    const float dy = (centerY(item) - centerY(*from)) * sign;
                    return item.arenaCard && dx < 3.f && dy > 2.f && dy < 2.f * (from->bottom - from->top);
                });
                if (next != items.end()) {
                    id = next->id;
                    return true;
                }
            }
            const int otherCol = (from->column == 1 && direction == menuRight) ? 2
                               : (from->column == 2 && direction == menuLeft) ? 1 : -1;
            if (otherCol > 0) {
                if (mapsAreSeparate()) return false;
                if (const auto aligned = search(false, otherCol, true); aligned != from->id) {
                    id = aligned;
                    return true;
                }
                if (const auto nearest = search(false, otherCol, false); nearest != from->id) {
                    id = nearest;
                    return true;
                }
            }
            return false;
        }

        if (!popup && from->content && scrollableContent && direction == menuDown) {
            const auto contentTarget = search(true, -1, true);
            if (contentTarget != from->id) {
                id = contentTarget;
                return true;
            }
        }
        id = search(false, -1, true);
        if (id != from->id) return true;
        if (horizontal && from->homeTile) {
            const MenuItem* wrapped = nullptr;
            if (direction == menuRight) {
                for (const auto& item : items) {
                    if (item.popup || !item.homeTile || item.top < from->bottom - 2.f) continue;
                    if (!wrapped || item.top < wrapped->top - 2.f
                        || (std::abs(item.top - wrapped->top) <= 2.f && item.left < wrapped->left))
                        wrapped = &item;
                }
                if (!wrapped) {
                    for (const auto& item : items) {
                        if (item.popup || !item.homeTile) continue;
                        if (!wrapped || item.top < wrapped->top - 2.f
                            || (std::abs(item.top - wrapped->top) <= 2.f && item.left < wrapped->left))
                            wrapped = &item;
                    }
                }
            } else {
                for (const auto& item : items) {
                    if (item.popup || !item.homeTile || item.bottom > from->top + 2.f) continue;
                    if (!wrapped || item.bottom > wrapped->bottom + 2.f
                        || (std::abs(item.bottom - wrapped->bottom) <= 2.f && item.right > wrapped->right))
                        wrapped = &item;
                }
                if (!wrapped) {
                    for (const auto& item : items) {
                        if (item.popup || !item.homeTile) continue;
                        if (!wrapped || item.bottom > wrapped->bottom + 2.f
                            || (std::abs(item.bottom - wrapped->bottom) <= 2.f && item.right > wrapped->right))
                            wrapped = &item;
                    }
                }
            }
            if (wrapped && wrapped->id != from->id) {
                id = wrapped->id;
                return true;
            }
        }
        return false;
    }
};

// Exactly one mouse cursor: the host's drawn arrow only stands in while Windows shows none.
// The host can switch its arrow back on after this frame's menu code, so the arrow loses its size
// as well. The game and the host also fight over the Windows cursor, so one missing frame is ignored.
struct CursorKeeper {
    static constexpr double graceSeconds = .5;
    std::optional<float> savedScale;
    bool switchedOff = false;
    double lastShowing = -graceSeconds;

    void update(bool& drawn, float& drawnScale, bool systemCursorShowing, double now)
    {
        if (systemCursorShowing) lastShowing = now;
        if (now - lastShowing >= graceSeconds) { release(drawn, drawnScale); return; }
        if (!savedScale) savedScale = drawnScale;
        drawnScale = 0.f;
        switchedOff |= drawn;
        drawn = false;
    }
    void release(bool& drawn, float& drawnScale)
    {
        drawn |= switchedOff;
        switchedOff = false;
        if (savedScale) drawnScale = *savedScale;
        savedScale.reset();
        lastShowing = -graceSeconds;
    }
};

enum class MenuSound {
    open, move, accept, back, newRecord, extendRecord,
    streakTier, timeBonus, timePenalty, clockTick, heartLost, heartHeal, warmupWarn, subtitle,
    countTick, countGo,
    targetKnock, noGoal // Freestyle's target knocked down, and a go that didn't count.
};
// Which trash button is being held, so that a tap never deletes.
struct TrashHold {
    std::uint32_t id = 0;
    int frame = -1;
    std::chrono::steady_clock::time_point since{};
};
struct MenuSoundStatus {
    bool native = false;
    bool records = false;
};
MenuSoundStatus prepareMenuSound(const std::filesystem::path& data);
void playMenuSound(MenuSound sound, int volume);
// Rings: the pickup chime climbs step semitones (0..7) with the streak. kind 0 ring, 1 bullseye, 2 touch.
void playRingSound(int step, int kind, int volume);
// Freestyle: the sound of a gain, level 0..7 from the smallest to the biggest.
void playPointsSound(int level, int volume);
void stopMenuSound();

} // namespace training
