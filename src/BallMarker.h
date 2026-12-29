#pragma once

// The game's white circle on the ground under the ball is a decal among the ball's effects. When the ball is resized
// the game multiplies the circle by the new scale and never undoes it: a ball shrunk to a hundredth and grown back
// keeps a circle a hundredth of its size, until a native reset swaps in a new ball. This gives it its size back.
//
// Field positions come from the public class dump (github.com/ObscuritySRL/RocketLeagueSDK, September 2026) and can
// move with a game update. Every read is checked, a part only counts when the game itself names its class, and a
// size that does not look like a shrunken circle is left alone.

#include "bakkesmod/wrappers/GameWrapper.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>

namespace training::ball_marker {

inline constexpr float fullSize = 192.f; // Of an untouched ball, read in game on December 21, 2026.

inline bool usable(std::uintptr_t at, std::size_t size, bool write = false)
{
    if (at < 0x10000) return false;
    MEMORY_BASIC_INFORMATION page{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &page, sizeof(page)) || page.State != MEM_COMMIT) return false;
    if (page.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    constexpr DWORD writable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (write && !(page.Protect & writable)) return false;
    return at + size <= reinterpret_cast<std::uintptr_t>(page.BaseAddress) + page.RegionSize;
}

template <class T> std::optional<T> read(std::uintptr_t at)
{
    if (!usable(at, sizeof(T))) return {};
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(at), sizeof(T));
    return value;
}

inline std::string className(GameWrapper& game, std::uintptr_t object)
{
    const auto type = read<std::uintptr_t>(object + 0x50);
    const auto name = type ? read<std::int32_t>(*type + 0x48) : std::nullopt;
    return name && *name > 0 && *name < 5'000'000 ? game.GetFNameByIndex(*name) : std::string{};
}

// Returns the circle's width after the repair, or nothing when the effects have no circle.
inline std::optional<float> restore(GameWrapper& game, std::uintptr_t effects)
{
    const auto data = effects ? read<std::uintptr_t>(effects + 0x80) : std::nullopt; // What is attached now.
    const auto count = effects ? read<std::int32_t>(effects + 0x88) : std::nullopt;
    if (!data || !count || *count <= 0 || *count > 64) return {};
    for (int i = 0; i < *count; ++i) {
        const auto part = read<std::uintptr_t>(*data + i * sizeof(std::uintptr_t));
        if (!part || !*part || className(game, *part) != "DecalComponent") continue;
        const auto width = read<float>(*part + 0x268), height = read<float>(*part + 0x26c);
        if (!width || !height || !std::isfinite(*width) || *width != *height || *width < 0.f) return {};
        if (*width >= fullSize * .5f) return width;
        if (!usable(*part + 0x268, 2 * sizeof(float), true)) return {};
        const float size[2]{fullSize, fullSize};
        std::memcpy(reinterpret_cast<void*>(*part + 0x268), size, sizeof(size));
        return fullSize;
    }
    return {};
}

} // namespace training::ball_marker
