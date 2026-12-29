#pragma once

#include "ScreenOcclusion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

namespace training {

template<class Masks, class Paint>
void canvasBarrierRows(const Polygon& outer, const ScreenOcclusion& aperture, const Masks& masks,
                       ScreenPoint viewport, Paint&& paint)
{
    const auto drawSegment = [&](Line segment, auto paint) {
        constexpr std::size_t maxIntervals = std::tuple_size_v<Masks> * 4;
        struct Interval { float first, last; int opacity; };
        std::array<Interval, maxIntervals> intervals{};
        std::array<float, 2 * maxIntervals + 2> cuts{};
        cuts[1] = 1.f;
        std::size_t count = 0, cutCount = 2;
        for (const auto& mask : masks) {
            for (std::size_t i = 0; i < mask.bands.size(); ++i) {
                if (const auto range = mask.bands[i].coveredInterval(segment)) {
                    const auto [first, last] = *range;
                    intervals[count++] = {first, last, 3 - static_cast<int>(i)};
                    cuts[cutCount++] = first;
                    cuts[cutCount++] = last;
                }
            }
        }
        const auto pixelX = [&](float t) {
            return std::ceil(segment.first.x + t * (segment.last.x - segment.first.x) - .5f);
        };
        if (count == 0) {
            const auto left = pixelX(0.f);
            const auto right = pixelX(1.f);
            if (right > left) paint(left, right - left, 4);
            return;
        }
        std::sort(cuts.begin(), cuts.begin() + cutCount);
        for (std::size_t i = 1; i < cutCount; ++i) {
            const float left = pixelX(cuts[i - 1]), right = pixelX(cuts[i]);
            if (right <= left) continue;
            const float middle = (cuts[i - 1] + cuts[i]) * .5f;
            int opacity = 4;
            for (std::size_t j = 0; j < count; ++j) {
                const auto& interval = intervals[j];
                if (interval.first <= middle && middle <= interval.last) opacity = std::min(opacity, interval.opacity);
            }
            if (opacity > 0) paint(left, right - left, opacity);
        }
    };
    float low = viewport.y, high = 0;
    for (auto p : outer) {
        low = std::min(low, p.y);
        high = std::max(high, p.y);
    }
    for (int row = static_cast<int>(std::ceil(std::max(0.f, low) - .5f));
         row < std::min(high, viewport.y) - .5f; ++row) {
        const float y = row + .5f;
        float left = viewport.x, right = 0;
        auto a = outer.back();
        for (auto b : outer) {
            if ((a.y > y) != (b.y > y)) {
                const float x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
                left = std::min(left, x);
                right = std::max(right, x);
            }
            a = b;
        }
        left = std::max(0.f, left);
        right = std::min(viewport.x, right);
        if (left >= right) continue;
        const auto paintSpan = [&](float x, float width, int opacity) { paint(row, x, width, opacity); };
        const Line span{{left, y}, {right, y}};
        if (const auto covered = aperture.coveredInterval(span)) {
            const auto [first, last] = *covered;
            if (first > 0.f) drawSegment(Line{span.first, {left + (right - left) * first, y}}, paintSpan);
            if (last < 1.f) drawSegment(Line{{left + (right - left) * last, y}, span.last}, paintSpan);
        } else {
            drawSegment(span, paintSpan);
        }
    }

}

} // namespace training
