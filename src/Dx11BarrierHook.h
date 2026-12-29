#pragma once

#include "GoalBarrierDx11.h"

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string_view>
#include <vector>

namespace training {

struct GoalBarrierPlane {
    float goalCenterX = 0.f;
    float goalPlaneY = blockerY;
    float fieldSign = 1.f;
    Rectangle opening{};
    Polygon keeper;
    int color = 0;
    float backboardPlaneY = 0.f;
    std::optional<Rectangle> backboardPanel;
    CustomColor customColor{};
};

struct GoalBarrierScene {
    GoalBarrierView view;
    std::array<std::optional<GoalBarrierPlane>, 2> goals;
    std::vector<SceneRing> rings; // Farthest along the course first.
    std::vector<SceneLine> lines; // Drawn over the rings.
    std::vector<SceneSolid> solids; // Drawn under the rings.
    std::optional<SceneCutout> cutout; // Drawn first.
};

struct GoalBarrierShapeView {
    Rectangle opening;
    const Polygon* keeper = nullptr;
};

class Dx11BarrierHook {
public:
    void start();
    void stop();

    void submit(GoalBarrierScene scene);
    void updateCamera(const std::array<float, 3>& eye, const std::array<float, 3>& forward,
                      const std::array<float, 3>& right, const std::array<float, 3>& up,
                      float cameraFov, std::span<const GoalBarrierShapeView> shapes);
    void clear();

    bool hasActiveScene() const;
    bool isActiveRecently() const;
    bool isReady() const;
    std::string_view stage() const;
};

} // namespace training
