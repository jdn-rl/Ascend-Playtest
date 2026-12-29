#pragma once
#include <array>
#include <cmath>

// The optional Christmas look: colors and where the lights and snow go, shared by the menu and the HUD.
namespace training::holiday {

struct Rgb { int r, g, b; };

inline constexpr Rgb berry{239, 91, 93};
inline constexpr Rgb holly{92, 192, 120};
inline constexpr Rgb pine{19, 30, 27};
inline constexpr Rgb pineHeader{27, 43, 37};
inline constexpr Rgb snow{236, 244, 250};
inline constexpr Rgb wire{74, 112, 86};
inline constexpr Rgb hat{196, 46, 56};
inline constexpr std::array bulbs{berry, Rgb{255, 201, 92}, holly, Rgb{104, 170, 255}};

constexpr Rgb bulb(int index) { return bulbs[static_cast<std::size_t>(index) % bulbs.size()]; }

// Each bulb breathes slowly, a little out of step with the ones beside it.
inline float bulbGlow(int index, double seconds)
{
    return .78f + .22f * static_cast<float>(std::sin(seconds * 1.7 + index * 2.4));
}

// A fixed scatter in [0, 1), so a flake keeps its own place and pace from frame to frame.
constexpr float scatter(unsigned index, unsigned salt)
{
    unsigned value = index * 374761393u + salt * 668265263u + 1u;
    value = (value ^ (value >> 13)) * 1274126177u;
    return static_cast<float>((value ^ (value >> 16)) & 0xffffu) / 65536.f;
}

struct Flake { float x, y, radius, alpha; };

// One falling flake inside a width by height area. Nearer flakes are larger, brighter and quicker.
inline Flake snowflake(int index, double seconds, float width, float height)
{
    const auto id = static_cast<unsigned>(index);
    const float depth = scatter(id, 1);
    const float radius = .9f + 1.8f * depth;
    const double speed = 12. + 24. * depth;
    const double span = static_cast<double>(height) + 2. * radius;
    const float y = static_cast<float>(std::fmod(scatter(id, 2) * span + seconds * speed, span)) - radius;
    const float sway = static_cast<float>(std::sin(seconds * (.35 + .5 * scatter(id, 3)) + index)) * (6.f + 14.f * depth);
    float x = std::fmod(scatter(id, 4) * width + sway, width);
    if (x < 0.f) x += width;
    return {x, y, radius, .12f + .26f * depth};
}

}
