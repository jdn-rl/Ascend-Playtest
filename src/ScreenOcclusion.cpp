#include "ScreenOcclusion.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace training {

namespace {

float side(Line edge, ScreenPoint point)
{
    return (edge.last.x - edge.first.x) * (point.y - edge.first.y)
         - (edge.last.y - edge.first.y) * (point.x - edge.first.x);
}

ScreenPoint mix(Line line, float t)
{
    return {line.first.x + (line.last.x - line.first.x) * t,
            line.first.y + (line.last.y - line.first.y) * t};
}

std::pair<ScreenPoint, ScreenPoint> bounds(const Polygon& polygon)
{
    auto low = polygon.front();
    auto high = low;
    for (const auto p : polygon) {
        low.x = std::min(low.x, p.x);
        low.y = std::min(low.y, p.y);
        high.x = std::max(high.x, p.x);
        high.y = std::max(high.y, p.y);
    }
    return {low, high};
}

} // namespace

Polygon clipPolygon(const Polygon& polygon, Line edge, bool keepInside)
{
    if (polygon.empty()) {
        return {};
    }
    const float sign = keepInside ? 1.0f : -1.0f;
    Polygon result;
    auto previous = polygon.back();
    for (const auto point : polygon) {
        const float first = side(edge, previous) * sign;
        const float last = side(edge, point) * sign;
        if ((first < 0) != (last < 0)) {
            result.push_back(mix({previous, point}, first / (first - last)));
        }
        if (last >= 0) {
            result.push_back(point);
        }
        previous = point;
    }
    return result;
}

std::optional<Line> clipToViewport(Line line, ScreenPoint viewport)
{
    const auto [a, b] = line;
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)
        || viewport.x <= 0 || viewport.y <= 0) {
        return std::nullopt;
    }
    float start = 0;
    float end = 1;
    const auto clipAxis = [&](float first, float last, float limit) {
        if (first == last) {
            return first >= 0 && first <= limit;
        }
        const float low = -first / (last - first);
        const float high = (limit - first) / (last - first);
        start = std::max(start, std::min(low, high));
        end = std::min(end, std::max(low, high));
        return start < end;
    };
    if (!clipAxis(a.x, b.x, viewport.x) || !clipAxis(a.y, b.y, viewport.y)) {
        return std::nullopt;
    }
    return Line{mix(line, start), mix(line, end)};
}

ScreenOcclusion::ScreenOcclusion(Polygon outline) : outline_(std::move(outline))
{
    if (outline_.size() < 3) {
        outline_.clear();
        return;
    }
    auto [low, high] = bounds(outline_);
    low_ = low;
    high_ = high;
    if (side({outline_[0], outline_[1]}, outline_[2]) < 0) {
        std::reverse(outline_.begin(), outline_.end());
    }
}

bool ScreenOcclusion::overlaps(ScreenPoint low, ScreenPoint high) const
{
    return !outline_.empty() && low.x <= high_.x && low.y <= high_.y
        && high.x >= low_.x && high.y >= low_.y;
}

std::optional<std::pair<float, float>> ScreenOcclusion::coveredInterval(Line line) const
{
    const auto [a, b] = line;
    if (!overlaps({std::min(a.x, b.x), std::min(a.y, b.y)},
                  {std::max(a.x, b.x), std::max(a.y, b.y)})) {
        return std::nullopt;
    }

    float entry = 0;
    float exit = 1;
    auto previous = outline_.back();
    for (const auto point : outline_) {
        const Line edge{previous, point};
        const float start = side(edge, a);
        const float end = side(edge, b);
        if (start < 0 && end < 0) {
            return std::nullopt;
        }
        if (start < 0) {
            entry = std::max(entry, start / (start - end));
        } else if (end < 0) {
            exit = std::min(exit, start / (start - end));
        }
        if (entry >= exit) {
            return std::nullopt;
        }
        previous = point;
    }

    return std::pair{entry, exit};
}

std::vector<Line> ScreenOcclusion::visibleParts(Line line) const
{
    const auto covered = coveredInterval(line);
    if (!covered) return {line};
    const auto [entry, exit] = *covered;
    std::vector<Line> visible;
    if (entry > 0) {
        visible.push_back({line.first, mix(line, entry)});
    }
    if (exit < 1) {
        visible.push_back({mix(line, exit), line.last});
    }
    return visible;
}

std::vector<Polygon> ScreenOcclusion::visibleParts(const Polygon& polygon) const
{
    if (polygon.size() < 3) {
        return {};
    }
    const auto [low, high] = bounds(polygon);
    if (!overlaps(low, high)) {
        return {polygon};
    }

    // Split off disjoint pieces outside each successive silhouette edge.
    auto remainder = polygon;
    std::vector<Polygon> result;
    auto previous = outline_.back();
    for (const auto point : outline_) {
        const Line edge{previous, point};
        if (auto outside = clipPolygon(remainder, edge, false); outside.size() >= 3) {
            result.push_back(std::move(outside));
        }
        remainder = clipPolygon(remainder, edge);
        if (remainder.size() < 3) {
            break;
        }
        previous = point;
    }
    return result;
}

Polygon ScreenOcclusion::coveredPart(const Polygon& polygon) const
{
    if (polygon.size() < 3) {
        return {};
    }
    const auto [low, high] = bounds(polygon);
    if (!overlaps(low, high)) {
        return {};
    }
    auto covered = polygon;
    auto previous = outline_.back();
    for (const auto point : outline_) {
        covered = clipPolygon(covered, {previous, point});
        if (covered.size() < 3) {
            return {};
        }
        previous = point;
    }
    return covered;
}

} // namespace training
