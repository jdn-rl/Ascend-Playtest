#pragma once
// Test-only software canvas. HudReviewCheck links the real GoalOverlay.cpp against
// these wrapper definitions, so the HUD can be rendered and measured without the game.

#include <filesystem>
#include <string>
#include <vector>

namespace hudstub {

struct Texture {
    int width = 0, height = 0;
    std::vector<unsigned char> bgra;
    bool load(const std::filesystem::path& path);
};

struct World {
    int width = 1920, height = 1080;
    std::vector<unsigned char> pixels;   // BGRA
    std::vector<unsigned char> painted;  // Set where Draw touched a pixel.
    std::filesystem::path assets;
    bool inFreeplay = true, inGame = true, paused = false, inReplay = false, bright = false;
    std::string topMenu;
    bool camera = false;      // A camera at the origin looking along X.
    bool laneCamera = false;
    float laneX = 0.f, laneY = 0.f, laneZ = 0.f;
    bool arenaReady = true;   // Whether the arena renderer has drawn lately.
    int ringsSent = 0;        // Rings in the last scene sent to it, 0 after a clear.
    int linesSent = 0;        // And lines.
    int solidsSent = 0; bool cutoutSent = false;       // And solid things, such as the ghost car.

    void clear();
    bool save(const std::filesystem::path& path, int scale = 1) const;
    bool save(const std::filesystem::path& path, int x, int y, int w, int h, int zoom) const;
};

World& world();

} // namespace hudstub
