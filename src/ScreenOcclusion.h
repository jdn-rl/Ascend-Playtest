#pragma once

#include <optional>
#include <utility>
#include <vector>

namespace training {

struct ScreenPoint {
    float x, y;
};

using Polygon = std::vector<ScreenPoint>;

struct Line {
    ScreenPoint first, last;
};

Polygon clipPolygon(const Polygon& polygon, Line edge, bool keepInside = true);
std::optional<Line> clipToViewport(Line line, ScreenPoint viewport);

// Canvas draws after the 3D scene. Clip grid lines against the projected
// silhouette of a ball that is closer than the blocker.
class ScreenOcclusion {
public:
    explicit ScreenOcclusion(Polygon outline = {});
    // Parametric overlap with the input segment, from zero to one.
    std::optional<std::pair<float, float>> coveredInterval(Line line) const;
    std::vector<Line> visibleParts(Line line) const;
    std::vector<Polygon> visibleParts(const Polygon& polygon) const;
    Polygon coveredPart(const Polygon& polygon) const;

private:
    Polygon outline_;
    ScreenPoint low_{}, high_{};
    bool overlaps(ScreenPoint low, ScreenPoint high) const;
};

} // namespace training
