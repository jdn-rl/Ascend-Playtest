#pragma once
#include <array>

// Barlow Semi Condensed SemiBold, ASCII 32 through 126, atlas pixel advances.
inline constexpr std::array glyphAdvances{
    6, 10, 10, 21, 16, 26, 20, 5, 10, 10, 12, 15, 7, 12, 8, 13,
    16, 10, 16, 15, 17, 15, 15, 14, 15, 15, 10, 9, 15, 15, 15, 15,
    25, 18, 17, 17, 17, 16, 16, 17, 18, 8, 16, 18, 16, 20, 19, 17,
    17, 17, 17, 16, 17, 18, 17, 25, 17, 17, 15, 12, 13, 12, 14, 15,
    7, 15, 16, 15, 16, 15, 11, 16, 16, 8, 7, 15, 7, 24, 16, 16,
    16, 16, 11, 14, 10, 16, 15, 22, 15, 14, 13, 11, 6, 11, 16
};

// Barlow Semi Condensed SemiBold at 64 px, rasterized for menu headings.
inline constexpr int headingGlyphSize = 64;
inline constexpr int headingGlyphHeight = 80;
inline constexpr std::array headingGlyphAdvances{
    13, 19, 20, 41, 32, 51, 41, 10, 19, 19, 24, 30, 15, 23, 15, 27,
    33, 20, 31, 31, 33, 31, 31, 28, 31, 31, 19, 17, 30, 30, 30, 29,
    50, 35, 35, 34, 35, 33, 31, 34, 36, 16, 33, 35, 32, 40, 38, 35,
    34, 33, 34, 33, 33, 36, 35, 49, 34, 34, 31, 23, 27, 23, 28, 29,
    14, 31, 32, 31, 32, 31, 21, 31, 31, 15, 15, 31, 14, 48, 31, 31,
    32, 32, 22, 29, 21, 31, 29, 43, 30, 29, 26, 21, 12, 21, 32,
};
