// Headings, the goal preview, rank guides and choice rows. Included by TrainingWindow.cpp.

struct HeadingFont {
    const ImFontAtlas* atlas = nullptr;
    bool brand = false;

    float scaled(float size) const
    {
        return training::board::enabled && !brand ? size * boardTypeScale : size;
    }

    const ImFont* nearest(float size) const
    {
        if (!atlas || !atlas->TexID) return nullptr;
        constexpr int menuFontCount = static_cast<int>(menuHeadingSizes.size());
        const int first = brand ? menuFontCount : 0;
        const int last = std::min(brand ? menuFontCount + brandFontCount : menuFontCount, atlas->Fonts.Size);
        if (first >= last) return nullptr;
        const ImFont* closest = atlas->Fonts[first];
        for (int i = first + 1; i < last; ++i) {
            const auto* font = atlas->Fonts[i];
            if (std::abs(font->FontSize - size) < std::abs(closest->FontSize - size)) closest = font;
        }
        return closest;
    }

    float width(std::string_view text, float size) const
    {
        const auto* font = nearest(scaled(size));
        if (font) size = font->FontSize;
        else font = ImGui::GetFont();
        return font->CalcTextSizeA(size, FLT_MAX, 0, text.data(), text.data() + text.size()).x;
    }

    void paint(ImDrawList& draw, std::string_view text, float size, ImVec2 origin, ImU32 tint) const
    {
        const auto* font = nearest(scaled(size));
        if (font) {
            origin.y += (size - font->FontSize) * .5f;
            size = font->FontSize;
            draw.PushTextureID(atlas->TexID);
        }
        draw.AddText(font ? font : ImGui::GetFont(), size,
                     {std::round(origin.x), std::round(origin.y)}, tint, text.data(), text.data() + text.size());
        if (font) draw.PopTextureID();
    }
};

// How far a font's capitals sit below the middle of its line.
float capitalDrop(const ImFont& font, float size)
{
    const auto* letter = font.FindGlyph('H');
    return letter ? ((letter->Y0 + letter->Y1) * .5f - font.FontSize * .5f) * size / font.FontSize : 0.f;
}

// centerCapitals lines the letters themselves up with a switch or button beside them.
void menuHeading(const char* text, float scale, ImVec4 tint, float minimumHeight = 0, HeadingFont font = {}, bool centerCapitals = false)
{
    const float size = ImGui::GetFontSize() * scale;
    auto origin = ImGui::GetCursorScreenPos();
    const float height = std::max(minimumHeight, font.scaled(size) + 3);
    origin.y += (height - size) * .5f;
    if (centerCapitals) {
        const auto* face = font.nearest(font.scaled(size));
        origin.y -= face ? capitalDrop(*face, face->FontSize) : capitalDrop(*ImGui::GetFont(), size);
    }
    font.paint(*ImGui::GetWindowDrawList(), text, size, origin, color(tint));
    ImGui::Dummy({font.width(text, size), height});
}

ImVec4 heatmapInk(const Theme& theme, bool scored)
{
    if (theme.light) return scored ? ImVec4{.08f, .47f, .30f, 1.f} : ImVec4{.70f, .19f, .22f, 1.f};
    return scored ? ImVec4{.22f, .86f, .52f, 1.f} : ImVec4{.96f, .34f, .34f, 1.f};
}

void paintLightRing(ImDrawList& draw, ImVec2 at, float radius, const Theme& theme)
{
    const ImVec4 composite{.045f, .061f, .081f, 1.f};
    draw.AddCircleFilled(at, radius, color(blend(composite, theme.accent, .27f)), 36);
    draw.AddCircleFilled(at, radius * .84f, color(blend(composite, theme.accent, .13f)), 36);
    constexpr float quarter = 1.5707963f;
    for (int segment = 0; segment < 4; ++segment) {
        draw.PathArcTo(at, radius * .72f, (segment + .4f) * quarter, (segment + .97f) * quarter, 8);
        draw.PathStroke(color(theme.accent), false, std::max(1.f, radius * .10f));
    }
    draw.AddCircleFilled(at, radius * .26f, color(theme.accent), 24);
}

void paintGoal(ImDrawList& draw, ImVec2 origin, ImVec2 size, const Theme& theme,
               training::Rectangle hole, const training::Polygon* keeperBlocker,
               ImVec4 panelColor, ImVec4 openingColor, bool zoomedOut,
               std::span<const training::GoalHitPoint> heatmap = {},
               std::optional<training::GoalHitPoint> heatmapFilter = std::nullopt,
               std::optional<ImRect> wallBounds = std::nullopt, bool closeUp = false,
               std::optional<training::GoalTargetSpot> target = std::nullopt, bool aimTarget = false)
{
    const float viewHalfW = training::goalHalfWidth * (closeUp ? 1.06f : zoomedOut ? 1.24f : 1.f);
    const float viewMaxZ = training::goalHeight * (closeUp ? 1.12f : zoomedOut ? 1.31f : 1.f);
    const auto point = [&](training::ScreenPoint p) {
        return ImVec2{origin.x + size.x * (viewHalfW - p.x) / (2 * viewHalfW),
                      origin.y + size.y * (1.f - p.y / viewMaxZ)};
    };
    const auto outline = training::roundedOutline(training::goalMouth, true);
    const bool keeperMode = keeperBlocker && keeperBlocker->size() >= 3;
    const auto opening = !keeperMode && hole.right > hole.left ? training::roundedOutline(hole, false) : training::Polygon{};
    const auto shape = [&](const training::Polygon& polygon, ImU32 tint, bool fill) {
        std::vector<ImVec2> points;
        points.reserve(polygon.size());
        for (auto p : polygon) points.push_back(point(p));
        if (fill) draw.AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), tint);
        else draw.AddPolyline(points.data(), static_cast<int>(points.size()), tint, true, 1.5f);
    };
    const auto net = color(openingColor);
    const bool enabled = !keeperMode && (hole.left > -training::goalHalfWidth || hole.right < training::goalHalfWidth
        || hole.bottom > 0 || hole.top < training::goalHeight);
    const training::ScreenOcclusion mouth{outline};
    const auto visibleOpening = !opening.empty() ? mouth.coveredPart(opening) : training::Polygon{};
    shape(outline, enabled ? color(blend(theme.background, panelColor, .65f)) : net, true);
    if (zoomedOut) {
        const ImRect bounds = wallBounds.value_or(ImRect{origin, {origin.x + size.x, origin.y + size.y}});
        const float radius = std::max(5.f, size.x / 15.f);
        const float halfHeight = radius * .8660254f;
        const auto worldPoint = [&](ImVec2 p) {
            return training::ScreenPoint{viewHalfW * (1.f - 2.f * (p.x - origin.x) / size.x),
                                         viewMaxZ * (1.f - (p.y - origin.y) / size.y)};
        };
        const training::ScreenOcclusion clearArea{outline};
        const ImU32 ink = color({theme.secondary.x, theme.secondary.y, theme.secondary.z, .34f});
        draw.PushClipRect(bounds.Min, bounds.Max, true);
        for (int col = -1; bounds.Min.x + col * 1.5f * radius < bounds.Max.x + radius; ++col) {
            const float x = bounds.Min.x + col * 1.5f * radius;
            const float firstY = bounds.Min.y - ((col % 2 == 0) ? 2.f : 1.f) * halfHeight;
            for (float y = firstY; y < bounds.Max.y; y += 2.f * halfHeight) {
                // Consecutive columns share the upper edges of these flat-top cells.
                const std::array<ImVec2, 4> edge{{{x + radius, y}, {x + radius * .5f, y + halfHeight},
                    {x - radius * .5f, y + halfHeight}, {x - radius, y}}};
                for (std::size_t i = 1; i < edge.size(); ++i) {
                    const training::Line line{worldPoint(edge[i - 1]), worldPoint(edge[i])};
                    for (const auto part : clearArea.visibleParts(line)) {
                        draw.AddLine(point(part.first), point(part.last), ink, 1.f);
                    }
                }
            }
        }
        draw.PopClipRect();
    }
    if (enabled) {
        const training::ScreenOcclusion aperture{opening};
        for (const auto edge : training::goalHexEdges()) {
            for (const auto part : aperture.visibleParts(edge)) {
                draw.AddLine(point(part.first), point(part.last), color(blend(theme.panel, panelColor, .40f)), 1.f);
            }
        }
        // One continuous barrier fill avoids antialiased seams between coplanar
        // pieces. The opening is clipped to the same rounded outer contour.
        if (visibleOpening.size() >= 3) {
            shape(visibleOpening, net, true);
            shape(visibleOpening, color(blend(panelColor, theme.text, .47f)), false);
        }
    } else if (keeperMode) {
        shape(*keeperBlocker, color(blend(theme.background, panelColor, .65f)), true);
        const training::ScreenOcclusion keeperMask{*keeperBlocker};
        for (const auto edge : training::goalHexEdges()) {
            if (const auto inside = keeperMask.coveredInterval(edge)) {
                const auto at = [&](float t) {
                    return training::ScreenPoint{edge.first.x + (edge.last.x - edge.first.x) * t,
                                                 edge.first.y + (edge.last.y - edge.first.y) * t};
                };
                draw.AddLine(point(at(inside->first)), point(at(inside->second)),
                             color(blend(theme.panel, panelColor, .40f)), 1.f);
            }
        }
        shape(*keeperBlocker, color(blend(panelColor, theme.text, .47f)), false);
    }
    if (!training::playtestBuild && !heatmap.empty()) {
        // Show where goals went. Wide, high and blocked attempts still count toward the rate in the caption.
        std::array<int, 9> goals{};
        const auto recent = heatmap.last(std::min(heatmap.size(), training::heatmapShots));
        for (const auto& pt : recent) {
            if (heatmapFilter && !pt.sameHeatmap(*heatmapFilter)) continue;
            if (pt.scored) ++goals[training::goalZone(pt.x, pt.z)];
        }
        const int busiest = *std::ranges::max_element(goals);
        if (busiest > 0) {
            constexpr float colWidth = 2.f * training::goalHalfWidth / 3.f;
            constexpr float rowHeight = training::goalHeight / 3.f;
            const auto cool = heatmapInk(theme, false), warm = heatmapInk(theme, true);
            auto base = blend(theme.background, theme.panel, .4f);
            if (enabled || keeperMode) base.w = .42f;
            shape(outline, color(base), true);
            for (int row = 0; row < 3; ++row) for (int col = 0; col < 3; ++col) {
                const float x = -training::goalHalfWidth + col * colWidth;
                const float z = training::goalHeight - (row + 1) * rowHeight;
                constexpr float gap = 4.f;
                const training::Polygon tile{{x + gap, z + gap}, {x + colWidth - gap, z + gap},
                    {x + colWidth - gap, z + rowHeight - gap}, {x + gap, z + rowHeight - gap}};
                const auto clipped = mouth.coveredPart(tile);
                if (clipped.size() < 3) continue;
                const float share = static_cast<float>(goals[row * 3 + col]) / busiest;
                auto tint = blend(base, blend(cool, warm, share), .37f + .37f * share);
                // The opening and keeper still move beneath the placement colors.
                tint.w = enabled || keeperMode ? .77f : 1.f;
                shape(clipped, color(tint), true);
            }
        }
    }
    shape(outline, color(tinted(theme, .66f)), false);
    if (target) {
        const ImVec2 at = point({target->x, target->z});
        const float radius = target->radius * size.x / (2.f * viewHalfW);
        constexpr ImU32 red = IM_COL32(219, 13, 23, 255), white = IM_COL32(245, 245, 245, 255);
        if (aimTarget) paintLightRing(draw, at, radius, theme);
        else {
            draw.AddCircleFilled(at, radius, red, 32);
            draw.AddCircleFilled(at, radius * .66f, white, 32);
            draw.AddCircleFilled(at, radius * .33f, red, 24);
        }
    }
    if (training::playtestBuild && !heatmap.empty()) {
        struct HeatCell { int hits = 0; int scored = 0; ImVec2 center{}; };
        constexpr int columns = 9, rows = 5;
        std::array<HeatCell, columns * rows> cells{};
        const std::size_t first = heatmap.size() > 50 ? heatmap.size() - 50 : 0;
        for (std::size_t i = first; i < heatmap.size(); ++i) {
            const auto& pt = heatmap[i];
            if (heatmapFilter && !pt.sameHeatmap(*heatmapFilter)) continue;
            const ImVec2 pos = point({pt.x * training::goalHalfWidth, pt.z * training::goalHeight});
            const int col = std::clamp(static_cast<int>((pt.x + 1.f) * .5f * columns), 0, columns - 1);
            const int row = std::clamp(static_cast<int>(pt.z * rows), 0, rows - 1);
            auto& cell = cells[static_cast<std::size_t>(row * columns + col)];
            if (std::abs(pt.x) <= 1.f && pt.z <= 1.f) { // Wide and high shots have a dot but no cell.
                ++cell.hits;
                cell.scored += pt.scored ? 1 : 0;
            }
            // Through point(), like the dots, so the glow is mirrored and zoomed with them.
            cell.center = point({((static_cast<float>(col) + .5f) * 2.f / columns - 1.f) * training::goalHalfWidth,
                                 (static_cast<float>(row) + .5f) / rows * training::goalHeight});
            const auto dotColor = heatmapInk(theme, pt.scored);
            const float recency = .55f + .45f * (static_cast<float>(i - first + 1) / static_cast<float>(heatmap.size() - first));
            draw.AddCircleFilled(pos, 7.5f, color({dotColor.x, dotColor.y, dotColor.z, .16f * recency}), 14);
            draw.AddCircleFilled(pos, 3.2f, color({dotColor.x, dotColor.y, dotColor.z, .85f * recency}), 12);
        }
        for (const auto& cell : cells) {
            if (!cell.hits) continue;
            const float madeRatio = static_cast<float>(cell.scored) / cell.hits;
            const auto tint = blend(heatmapInk(theme, false), heatmapInk(theme, true), madeRatio);
            const float radius = std::min(size.x / columns, size.y / rows) * (.20f + .055f * std::min(cell.hits, 6));
            draw.AddCircleFilled(cell.center, radius, color({tint.x, tint.y, tint.z, .12f + .035f * std::min(cell.hits, 6)}), 24);
            if (cell.hits > 1)
                draw.AddCircle(cell.center, radius, color({tint.x, tint.y, tint.z, .60f}), 24, 1.25f);
        }
    }

}

void goalPreview(const Theme& theme, training::Rectangle opening, const training::Polygon* keeperBlocker,
                 int colorIndex, float available, bool shotLegend,
                 std::span<const training::GoalHitPoint> heatmap = {},
                 std::optional<training::GoalHitPoint> heatmapFilter = std::nullopt,
                 const char* heatmapPrefix = "Last", float maxHeight = FLT_MAX, float minimumWidth = 220.f,
                 bool closeUp = false, const training::CustomColor& customColor = {},
                 std::optional<training::GoalTargetSpot> target = std::nullopt, bool aimTarget = false)
{
    const float viewRatio = closeUp ? (training::goalHeight * 1.12f) / (2.f * training::goalHalfWidth * 1.06f)
        : (training::goalHeight * 1.45f) / (2.f * training::goalHalfWidth * 1.35f);
    const float rowHeight = ImGui::GetFontSize();
    std::vector<training::GoalHitPoint> visibleHeatmap;
    visibleHeatmap.reserve(heatmap.size());
    for (const auto& hit : heatmap) {
        if (heatmapFilter && !hit.sameHeatmap(*heatmapFilter)) continue;
        visibleHeatmap.push_back(hit);
    }
    if (visibleHeatmap.size() > 50)
        visibleHeatmap.erase(visibleHeatmap.begin(), visibleHeatmap.end() - 50);
    const bool showLegend = shotLegend && !visibleHeatmap.empty();
    const float extraHeight = showLegend ? 37.f + 2.f * rowHeight : 22.f;
    const float heightLimitedWidth = std::max(minimumWidth, (maxHeight - extraHeight) / viewRatio);
    const float width = std::min({available - 28.f, 560.f, heightLimitedWidth});
    if (width <= 0) return;
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 size{width, width * viewRatio};
    const float height = size.y + extraHeight;
    const ImVec2 goal{origin.x + (available - width) * .5f, origin.y + 18.f};
    auto& draw = *ImGui::GetWindowDrawList();
    const float ground = goal.y + size.y;
    const ImVec2 end{origin.x + available, ground + 2.f};
    draw.AddRectFilled(origin, end, color(blend(theme.background, theme.panel, .30f)), 10);
    draw.AddRect(origin, end, color(blend(theme.panel, theme.secondary, .30f)), 10);
    draw.AddLine({origin.x + 10, ground}, {end.x - 10, ground},
                 color(blend(theme.panel, theme.secondary, .55f)));
    const auto tint = training::resolveBlockerColor(colorIndex, customColor);
    const ImRect wallBounds{{origin.x + 1.f, origin.y + 1.f}, {end.x - 1.f, ground}};
    paintGoal(draw, goal, size, theme, opening, keeperBlocker,
              {tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 1},
              blend(theme.background, theme.panel, .2f), true, visibleHeatmap, std::nullopt, wallBounds, closeUp, target, aimTarget);
    if (showLegend) {
        const std::size_t visibleHits = visibleHeatmap.size();
        const int visibleGoals = static_cast<int>(std::ranges::count_if(
            visibleHeatmap, [](const auto& hit) { return hit.scored; }));
        const int pct = visibleHits > 0 ? static_cast<int>(std::lround(100.0 * visibleGoals / visibleHits)) : 0;
        char shots[48]{};
        if (std::string_view{heatmapPrefix} == "Previous run") {
            std::snprintf(shots, sizeof(shots), "Previous run (%zu %s)", visibleHits, visibleHits == 1 ? "shot" : "shots");
        } else {
            std::snprintf(shots, sizeof(shots), "Last %zu shots", visibleHits);
        }
        char accuracy[32]{};
        std::snprintf(accuracy, sizeof(accuracy), "%d%% scored", pct);

        auto* font = ImGui::GetFont();
        const float captionSize = rowHeight * .91f;
        const float legendY = end.y + 8.f;
        const float left = origin.x + 9.f;
        const float right = end.x - 9.f;
        const auto textWidth = [&](const char* label, float size) {
            return font->CalcTextSizeA(size, FLT_MAX, 0.f, label).x;
        };
        if (training::playtestBuild) {
            const float missOffset = 30.f + textWidth("Goal", captionSize);
            const auto marker = [&](float x, const char* label, ImVec4 ink) {
                const ImVec2 dot{x + 4.f, legendY + captionSize * .54f};
                draw.AddCircleFilled(dot, 4.f, color(ink), 12);
                draw.AddCircle(dot, 4.f, color(blend(theme.background, theme.text, .37f)), 12);
                draw.AddText(font, captionSize, {x + 14.f, legendY}, color(theme.secondary), label);
            };
            marker(left, "Goal", heatmapInk(theme, true));
            marker(left + missOffset, "Miss", heatmapInk(theme, false));
            const float shotsY = left + missOffset + 26.f + textWidth("Miss", captionSize)
                    <= right - textWidth(shots, captionSize) ? legendY : legendY + rowHeight;
            draw.AddText(font, captionSize, {right - textWidth(shots, captionSize), shotsY}, color(theme.secondary), shots);
            const float accuracyY = shotsY == legendY ? shotsY + rowHeight : legendY;
            draw.AddText(font, captionSize, {right - textWidth(accuracy, captionSize), accuracyY}, color(theme.text), accuracy);
        } else {
            const auto scaleMark = [&](float x, const char* label, ImVec4 ink) {
                draw.AddRectFilled({x, legendY + 4.f}, {x + 9.f, legendY + 13.f}, color(ink), 2.f);
                draw.AddText(font, captionSize, {x + 14.f, legendY}, color(theme.secondary), label);
            };
            const char* fewer = "Fewer goals";
            const char* more = "More goals";
            const float moreX = left + 25.f + textWidth(fewer, captionSize);
            if (visibleGoals) {
                scaleMark(left, fewer, blend(theme.panel, heatmapInk(theme, false), .66f));
                scaleMark(moreX, more, blend(theme.panel, heatmapInk(theme, true), .76f));
            }
            const float statsY = visibleGoals ? legendY + rowHeight : legendY;
            draw.AddText(font, captionSize, {left, statsY}, color(theme.secondary), shots);
            draw.AddText(font, captionSize, {right - textWidth(accuracy, captionSize), statsY}, color(theme.text), accuracy);
        }
    }
    ImGui::Dummy({available, height});
}

struct RankGuide {
    void* low = nullptr;
    void* high = nullptr;
    const char* label = "";
};

constexpr UINT rankGuideIconPixels = 28;

void drawRankGuide(const RankGuide& guide, float width, const Theme& theme, bool controller)
{
    auto pos = ImGui::GetCursorScreenPos();
    // Tuck the ranks against their button so the pair reads as one choice.
    pos.y = std::floor(pos.y - 9.f);
    auto& draw = *ImGui::GetWindowDrawList();
    constexpr float iconSize = static_cast<float>(rankGuideIconPixels), dashGap = 20.f;
    if (guide.low && guide.high) {
        const bool single = guide.low == guide.high;
        const float groupWidth = single ? iconSize : 2.f * iconSize + dashGap;
        const float x = std::floor(pos.x + (width - groupWidth) * .5f);
        draw.AddImage(guide.low, {x, pos.y}, {x + iconSize, pos.y + iconSize});
        if (!single) {
            const float center = x + iconSize + dashGap * .5f;
            draw.AddLine({center - 4.f, pos.y + 14.f}, {center + 4.f, pos.y + 14.f}, color(theme.text), 2.f);
            const float right = x + iconSize + dashGap;
            draw.AddImage(guide.high, {right, pos.y}, {right + iconSize, pos.y + iconSize});
        }
        ImGui::Dummy({width, iconSize});
    } else {
        const auto* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize();
        const auto bounds = font->CalcTextSizeA(size, FLT_MAX, width, guide.label);
        const float height = std::max(iconSize, bounds.y);
        draw.AddText(font, size, {pos.x + (width - bounds.x) * .5f, pos.y + (height - bounds.y) * .5f},
                     color(theme.secondary), guide.label, nullptr, width);
        ImGui::Dummy({width, height});
    }
}

// Closes one row of the board style's settings.
void menuRowDivider(const Theme& theme, float width)
{
    ImGui::Dummy({0.f, 1.f});
    const auto at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(at, {at.x + width, at.y},
        color(theme.board ? uiColor(training::board::divider) : tinted(theme, .22f)));
    ImGui::Dummy({0.f, 2.f});
}

// How much of a setup the developer has played: the ring closes as each shot is tried, and fills once all are.
void testedRing(ImDrawList& draw, ImVec2 centre, float share, ImU32 ink, ImU32 faint, float radius = 6.f)
{
    constexpr float turn = 6.28318530718f, top = -turn / 4.f;
    draw.AddCircle(centre, radius, faint, 24, 2.f);
    if (share <= 0.f) return;
    draw.PathArcTo(centre, radius, top, top + turn * std::min(share, 1.f), 24);
    draw.PathStroke(ink, false, 2.5f);
    if (share >= 1.f) draw.AddCircleFilled(centre, radius * .5f, ink, 12);
}

bool choiceButtons(MenuInteraction& menu, const char* const* labels, int count, int& selection, const Theme& theme,
                   float widthLimit = 0, std::span<const RankGuide> ranks = {}, std::span<const float> tested = {},
                   unsigned disabledMask = 0, float lead = 0,
                   const std::function<void(int, ImVec2, ImVec4)>& paintLead = {}, unsigned bareMask = 0)
{
    if (selection >= 0 && selection < count) menu.prefer(labels[selection]);
    const auto& style = ImGui::GetStyle();
    // Room ahead of the words, except on the buttons named in bareMask.
    const auto leadOf = [&](int i) { return bareMask >> i & 1u ? 0.f : lead; };
    const auto minWidth = [&](int i) {
        const float buttonWidth = ImGui::CalcTextSize(labels[i], nullptr, true).x + leadOf(i) + style.FramePadding.x * 2;
        return ranks.empty() ? buttonWidth : std::max(buttonWidth, 78.f);
    };
    const float gaps = (count - 1) * style.ItemSpacing.x;
    float needed = gaps;
    for (int i = 0; i < count; ++i) needed += minWidth(i);
    const float available = widthLimit > 0 ? widthLimit : ImGui::GetContentRegionAvail().x;
    const bool horizontal = available >= needed;
    const float extra = horizontal ? (available - needed) / count : 0;
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        if (horizontal && i > 0) ImGui::SameLine();
        if (!ranks.empty()) ImGui::BeginGroup();
        const bool selected = selection == i;
        const auto tint = theme.accent;
        if (selected) {
            const float strength = theme.selection;
            ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, strength));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tinted(theme, strength + .09f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, tinted(theme, strength + .15f));
            ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
        }
        const bool disabled = (disabledMask & (1u << i)) != 0;
        if (disabled) {
            ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .45f);
        }
        const float width = horizontal ? minWidth(i) + extra : available;
        // With something ahead of the words, both are drawn by hand so they center together.
        const auto lettering = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        if (paintLead) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{});
        if (menu.button(labels[i], {width, ImGui::GetFrameHeight() + 3}) && !selected && !disabled) {
            selection = i;
            changed = true;
        }
        if (paintLead) {
            ImGui::PopStyleColor();
            const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
            const auto words = ImGui::CalcTextSize(labels[i], nullptr, true);
            const float left = std::floor((min.x + max.x - words.x - leadOf(i)) * .5f);
            paintLead(i, {left, std::floor((min.y + max.y) * .5f)}, lettering);
            ImGui::GetWindowDrawList()->AddText({left + leadOf(i), (min.y + max.y - words.y) * .5f}, color(lettering), labels[i],
                                                ImGui::FindRenderedTextEnd(labels[i]));
        }
        if (disabled) {
            ImGui::PopStyleVar();
            ImGui::PopItemFlag();
        }
        if (selected && !theme.board) {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                color(tint), style.FrameRounding, ImDrawCornerFlags_All, 1.5f);
        }
        if (selected) ImGui::PopStyleColor(4);
        if (i < static_cast<int>(tested.size())) {
            const auto ink = selected ? selectedInk(theme) : theme.accent;
            testedRing(*ImGui::GetWindowDrawList(), {ImGui::GetItemRectMax().x - 8.f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * .5f},
                       tested[i], color(ink), color({ink.x, ink.y, ink.z, .3f}), 3.5f);
        }
        if (!ranks.empty()) {
            if (selected) drawRankGuide(ranks[i], width, theme, menu.controller());
            else ImGui::Dummy({width, 28.f});
            ImGui::EndGroup();
        }
    }
    return changed;
}

// Says an account was just connected from the browser. True once it has been up long enough to go; `since` starts at 0.
bool connectedStrip(const Theme& theme, double& since)
{
    const double now = ImGui::GetTime();
    if (since <= 0.) since = now;
    if (now - since >= 6.) return true;
    auto& draw = *ImGui::GetWindowDrawList();
    const auto at = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    constexpr float tall = 46.f;
    const ImVec4 green{112.f / 255.f, 207.f / 255.f, 128.f / 255.f, 1.f};
    draw.AddRectFilled(at, {at.x + wide, at.y + tall}, color(blend(theme.panel, green, .16f)), boardRounding);
    draw.AddRect(at, {at.x + wide, at.y + tall}, color(green), boardRounding, 0, 1.5f);
    draw.AddCircleFilled({at.x + 18.f, at.y + tall * .5f}, 5.f, color(green), 16);
    draw.AddText({at.x + 32.f, at.y + (tall - ImGui::GetFontSize()) * .5f}, color(theme.text),
                 "Account connected. You can close the browser tab.");
    ImGui::Dummy({wide, tall});
    return false;
}

// L2 and R2 step through the Stats ranges and wrap at both ends. Freeplay's map tabs read them on their own. Controller focus moves
// with the selection when it was already on that row.
bool stepWithTriggers(MenuInteraction& menu, int& selection, int count, const char* const* ids)
{
    if (menu.previousPopup || ImGui::GetIO().WantTextInput || count < 2) return false;
    const int step = menu.input(training::menuFavoriteArenas) ? 1 : menu.input(training::menuAllArenas) ? -1 : 0;
    if (!step) return false;
    bool onRow = false;
    for (int i = 0; i < count; ++i) onRow |= menu.focused(ids[i]);
    selection = selection < 0 || selection >= count ? 0 : (selection + step + count) % count;
    if (onRow) menu.focus(ids[selection]);
    menu.sound = training::MenuSound::accept;
    return true;
}

// The L2 or R2 badge, taking 30 pixels of a row.
void triggerBadge(MenuInteraction& menu, const Theme& theme, int button, float height)
{
    const auto at = ImGui::GetCursorScreenPos();
    buttonGlyph(*ImGui::GetWindowDrawList(), {at.x + 15.f, at.y + height * .5f}, button, theme, menu.playStation(),
                nullptr, menu.buttonIcon(button));
    ImGui::Dummy({30.f, height});
}
