// Painted icons, backdrops, tabs, Home cards and tiles. Included by TrainingWindow.cpp.

void paintIcon(ImDrawList& draw, void* texture, ImVec2 origin, float size, const Theme& theme)
{
    if (!texture) return;
    draw.AddImage(texture, origin, {origin.x + size, origin.y + size}, {0, 0}, {1, 1}, color(theme.accent));
}

void paintBackboardMesh(ImDrawList& draw, ImVec2 origin, float size, const Theme& theme)
{
    const training::ScreenOcclusion board{{{.502f, .236f}, {.963f, .079f}, {.963f, .521f}, {.502f, .445f}}};
    const training::ScreenOcclusion impact{{{.58f, .385f}, {.69f, .319f}, {.77f, .379f},
                                             {.76f, .494f}, {.65f, .489f}}};
    const auto screen = [=](training::ScreenPoint point) { return ImVec2{origin.x + size * point.x, origin.y + size * point.y}; };
    constexpr float radius = .039f, row = radius * .8660254f;
    constexpr std::array corners{training::ScreenPoint{-radius, 0}, training::ScreenPoint{-radius * .5f, -row},
        training::ScreenPoint{radius * .5f, -row}, training::ScreenPoint{radius, 0},
        training::ScreenPoint{radius * .5f, row}, training::ScreenPoint{-radius * .5f, row}};
    auto meshTint = blend(theme.accent, theme.panel, .43f);
    meshTint.w = theme.accent.w;
    const auto mesh = color(meshTint);
    for (int column = 0; column < 10; ++column) {
        const float x = .49f + column * radius * 1.5f;
        for (int tier = 0; tier < 8; ++tier) {
            const float y = .07f + (2 * tier + column % 2) * row;
            for (int edge = 0; edge < 3; ++edge) {
                const auto a = corners[edge], b = corners[edge + 1];
                const training::Line line{{x + a.x, y + a.y}, {x + b.x, y + b.y}};
                if (const auto inside = board.coveredInterval(line)) {
                    const auto at = [&](float t) { return training::ScreenPoint{
                        line.first.x + (line.last.x - line.first.x) * t, line.first.y + (line.last.y - line.first.y) * t}; };
                    const training::Line segment{at(inside->first), at(inside->second)};
                    for (const auto part : impact.visibleParts(segment))
                        draw.AddLine(screen(part.first), screen(part.last), mesh, std::max(1.f, size * .011f));
                }
            }
        }
    }
}

// `scale` sizes the whole tab, and `face` is type baked for that size.
bool menuTab(MenuInteraction& menu, const char* label, void* texture, float width, bool selected, const Theme& theme, bool focusable = false,
             bool videoGlyph = false, float scale = 1.f, const ImFont* face = nullptr)
{
    const float height = 36 * scale;
    const float iconSize = 23 * scale;
    const float gap = 7 * scale;
    const auto pos = ImGui::GetCursorScreenPos();
    const bool pressed = menu.invisible(label, {width, height}, focusable);
    const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    auto& draw = *ImGui::GetWindowDrawList();
    float emphasis = hovered ? 1.f : 0.f;
    const float tint = selected ? theme.selection * .75f : hovered ? theme.control : 0.f;
    const ImVec2 end{pos.x + width, pos.y + height};
    if (theme.board) {
        const auto motion = controlMotion(ImGui::GetItemID(), hovered, hovered && ImGui::IsItemActive(), pressed, menu.animate());
        emphasis = std::max(motion.highlight, motion.press);
        auto hoverFill = theme.text;
        hoverFill.w = .042f * motion.highlight + .05f * motion.press;
        draw.AddRectFilled(pos, end, color(hoverFill), boardRounding);
    } else if (!selected && !hovered) {
        fillGradient(draw, pos, end, theme.panel, blend(theme.panel, theme.background, .35f), 8.f);
        outlineGradient(draw, pos, end, theme, 8.f);
    } else {
        draw.AddRectFilled(pos, end, color(tinted(theme, tint)), 8);
        draw.AddRect(pos, end,
                     color(tinted(theme, selected ? .80f : .44f)), 8);
    }
    const auto textSize = face ? face->CalcTextSizeA(face->FontSize, FLT_MAX, 0, label, ImGui::FindRenderedTextEnd(label))
                               : ImGui::CalcTextSize(label);
    const float iconWidth = texture || videoGlyph ? iconSize + gap : 0.f;
    const float left = pos.x + (width - textSize.x - iconWidth) * .5f;
    const ImVec2 icon{left, pos.y + (height - iconSize) * .5f};
    paintIconGlow(draw, icon, iconSize, theme, iconGlow(texture));
    if (videoGlyph) paintVideoIcon(draw, icon, iconSize, color(theme.accent));
    else paintIcon(draw, texture, icon, iconSize, theme);
    const auto ink = color(theme.board && !selected ? blend(theme.secondary, theme.text, emphasis) : theme.text);
    if (face) {
        // Its capitals sit level with the middle of the icon.
        const float y = pos.y + (height - face->FontSize) * .5f - capitalDrop(*face, face->FontSize);
        draw.PushTextureID(face->ContainerAtlas->TexID);
        draw.AddText(face, face->FontSize, {std::round(left + iconWidth), std::round(y)}, ink, label,
                     ImGui::FindRenderedTextEnd(label));
        draw.PopTextureID();
    } else draw.AddText({left + iconWidth, pos.y + (height - textSize.y) * .5f}, ink, label);
    return pressed;
}

// A play triangle with rounded corners, as tall as `size`.
void paintPlay(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const float wide = size * .85f, radius = size * .11f;
    // Clockwise on screen, which the smooth edge of a filled path needs.
    const ImVec2 corners[]{{centre.x - wide * .5f, centre.y - size * .5f}, {centre.x + wide * .5f, centre.y},
                           {centre.x - wide * .5f, centre.y + size * .5f}};
    for (int i = 0; i < 3; ++i) {
        const auto corner = corners[i];
        const auto toward = [corner](ImVec2 to) {
            const float x = to.x - corner.x, y = to.y - corner.y, length = std::sqrt(x * x + y * y);
            return ImVec2{x / length, y / length};
        };
        const auto back = toward(corners[(i + 2) % 3]), ahead = toward(corners[(i + 1) % 3]);
        const float half = std::acos(std::clamp(back.x * ahead.x + back.y * ahead.y, -1.f, 1.f)) * .5f;
        const float along = radius / std::tan(half), in = radius / std::sin(half);
        const ImVec2 middle{back.x + ahead.x, back.y + ahead.y};
        const float length = std::sqrt(middle.x * middle.x + middle.y * middle.y);
        const ImVec2 hub{corner.x + middle.x / length * in, corner.y + middle.y / length * in};
        const float from = std::atan2(corner.y + back.y * along - hub.y, corner.x + back.x * along - hub.x);
        const float to = std::atan2(corner.y + ahead.y * along - hub.y, corner.x + ahead.x * along - hub.x);
        draw.PathArcTo(hub, radius, from, from + std::remainder(to - from, 2.f * IM_PI), 8);
    }
    draw.PathFillConvex(ink);
}

bool playButton(MenuInteraction& menu, const char* label, const Theme& theme, float width = 144.f, bool target = false,
                bool triangle = false, bool enter = true)
{
    const auto channel = [](float value) {
        return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
    };
    const float luminance = .2126f * channel(theme.accent.x) + .7152f * channel(theme.accent.y)
        + .0722f * channel(theme.accent.z);
    const ImVec4 black{0, 0, 0, 1}, white{1, 1, 1, 1};
    const bool darkText = theme.board || luminance > .179f;
    const auto highlight = darkText ? white : black;
    const auto lettering = theme.board ? selectedInk(theme) : darkText ? black : white;
    ImGui::PushStyleColor(ImGuiCol_Text, lettering);
    ImGui::PushStyleColor(ImGuiCol_Button, theme.accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(theme.accent, highlight, .13f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(theme.accent, highlight, .23f));
    auto actionTheme = theme;
    actionTheme.text = lettering;
    const auto origin = ImGui::GetCursorScreenPos();
    const auto text = std::string(label) + "###playlist_action";
    // Play has its own button, so the D-pad only stops here where the page asks for it.
    // A controller's button or the play triangle goes ahead of the words, so those are drawn by hand then.
    const bool drawn = menu.controller() || triangle;
    const bool pressed = menu.button(drawn ? "###playlist_action" : text.c_str(), {width, 42}, training::MenuSound::accept, target);
    if (drawn) {
        auto& draw = *ImGui::GetWindowDrawList();
        const auto extent = ImGui::CalcTextSize(label);
        const float glyph = menu.controller() ? 31.f : 0.f, mark = triangle && !menu.controller() ? 23.f : 0.f;
        float left = origin.x + (width - extent.x - glyph - mark) * .5f;
        if (menu.controller())
            buttonGlyph(draw, {left + 11, origin.y + 21}, 14, actionTheme, menu.playStation(), nullptr, menu.buttonIcon(14));
        left += glyph;
        if (mark > 0.f) paintPlay(draw, {left + 7.f, origin.y + 21}, 16.f, color(actionTheme.text));
        draw.AddText({left + mark, origin.y + (42 - extent.y) * .5f}, color(actionTheme.text), label);
    }
    ImGui::PopStyleColor(4);
    if (menu.playShortcut(enter)) menu.sound = training::MenuSound::accept;
    return pressed || menu.playShortcut(enter);
}

void paintDefenseIcon(ImDrawList& draw, ImVec2 origin, float size, const Theme& theme)
{
    origin.x += .05f * size;
    origin.y += .05f * size;
    size *= .90f;
    // Stroke the outer shield so its gap is transparent on any surface.
    const auto traceShield = [&](float inset) {
        const float edge = size * (1 - 2 * inset);
        const auto p = [&](float x, float y) {
            return ImVec2{origin.x + size * inset + x * edge, origin.y + size * inset + y * edge};
        };
        draw.PathLineTo(p(.5f, .02f));
        draw.PathBezierCurveTo(p(.63f,.16f), p(.77f,.18f), p(.92f,.18f), 12);
        draw.PathBezierCurveTo(p(.96f,.55f), p(.82f,.84f), p(.5f,.98f), 16);
        draw.PathBezierCurveTo(p(.18f,.84f), p(.04f,.55f), p(.08f,.18f), 16);
        draw.PathBezierCurveTo(p(.23f,.18f), p(.37f,.16f), p(.5f,.02f), 12);
        draw._Path.pop_back();
    };
    const auto ink = color(theme.accent);
    traceShield(.022f);
    draw.PathStroke(ink, true, std::max(1.f, size * .036f));
    traceShield(.09f);
    // A fan supports the concave shoulders without bridging their curves.
    const auto center = ImVec2{origin.x + size * .5f, origin.y + size * .5f};
    const auto outline = draw._Path;
    draw.PathClear();
    const auto flags = draw.Flags;
    draw.Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (int i = 0; i < outline.Size; ++i)
        draw.AddTriangleFilled(center, outline[i], outline[(i + 1) % outline.Size], ink);
    draw.Flags = flags;
    draw.AddPolyline(outline.Data, outline.Size, ink, true, 1.f);
}

void paintStar(ImDrawList& draw, ImVec2 center, bool favorite, ImU32 ink)
{
    ImVec2 points[10];
    for (int i = 0; i < IM_ARRAYSIZE(points); ++i) {
        const float angle = -IM_PI * .5f + i * IM_PI / 5;
        const float radius = i % 2 == 0 ? 11.5f : 5.3f;
        points[i] = {center.x + std::cos(angle) * radius, center.y + std::sin(angle) * radius};
    }
    if (favorite) {
        // Anti-aliasing each fan triangle blends its shared edges twice, drawing spokes.
        const auto flags = draw.Flags;
        draw.Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (int i = 0; i < IM_ARRAYSIZE(points); ++i)
            draw.AddTriangleFilled(center, points[i], points[(i + 1) % IM_ARRAYSIZE(points)], ink);
        draw.Flags = flags;
    }
    draw.AddPolyline(points, IM_ARRAYSIZE(points), ink, true, 1.6f);
}

void paintRoundStroke(ImDrawList& draw, std::initializer_list<ImVec2> points, ImU32 ink, float width)
{
    draw.AddPolyline(points.begin(), static_cast<int>(points.size()), ink, false, width);
    for (const auto point : points) draw.AddCircleFilled(point, width * .5f, ink, 12);
}

void paintDailyIcon(ImDrawList& draw, ImVec2 origin, float size, const Theme& theme)
{
    const auto ink = color(theme.accent);
    const auto p = [&](float x, float y) { return ImVec2{origin.x + size * x / 208.f, origin.y + size * y / 208.f}; };
    const float thick = std::max(1.f, size * 4.5f / 208.f);
    // Match the supplied tear-off calendar: stacked sheets and a front page that curls left.
    draw.PathLineTo(p(22, 191));
    draw.PathLineTo(p(22, 199));
    draw.PathBezierCurveTo(p(22, 202), p(24, 203), p(28, 203), 4);
    draw.PathLineTo(p(170, 203));
    draw.PathBezierCurveTo(p(183, 203), p(180, 166), p(181, 134), 12);
    draw.PathStroke(ink, false, thick);
    draw.PathLineTo(p(13, 179));
    draw.PathBezierCurveTo(p(9, 189), p(10, 190), p(18, 190), 6);
    draw.PathLineTo(p(168, 190));
    draw.PathBezierCurveTo(p(178, 187), p(180, 137), p(182, 100), 12);
    draw.PathStroke(ink, false, thick);
    draw.PathLineTo(p(25, 64));
    draw.PathLineTo(p(25, 43));
    draw.PathBezierCurveTo(p(25, 34), p(29, 29), p(37, 29), 6);
    draw.PathLineTo(p(171, 29));
    draw.PathBezierCurveTo(p(181, 29), p(184, 34), p(184, 43), 6);
    draw.PathLineTo(p(184, 67));
    draw.PathBezierCurveTo(p(184, 108), p(176, 153), p(163, 174), 18);
    draw.PathBezierCurveTo(p(162, 177), p(160, 178), p(155, 178), 5);
    draw.PathLineTo(p(12, 178));
    draw.PathBezierCurveTo(p(6, 178), p(5, 175), p(7, 170), 6);
    draw.PathBezierCurveTo(p(17, 139), p(25, 98), p(25, 64), 18);
    draw.PathStroke(ink, true, thick);
    draw.AddLine(p(25, 64), p(184, 64), ink, thick);
    for (const float x : {63.f, 145.f})
        paintRoundStroke(draw, {p(x, 16), p(x, 42)}, ink, size * 12.f / 208.f);
    for (int row = 0; row < 3; ++row) {
        for (int col = row == 0 ? 1 : 0; col < (row == 2 ? 3 : 4); ++col) {
            const float x = 40.f + col * 35.f - row * (row == 2 ? 8.f : 4.f);
            const float y = 77.f + row * 31.f;
            const float lean = 2.f + row * 2.f;
            draw.PathLineTo(p(x + 4, y));
            draw.PathLineTo(p(x + 24, y));
            draw.PathBezierCurveTo(p(x + 28, y), p(x + 29, y + 2), p(x + 29, y + 6), 4);
            draw.PathLineTo(p(x + 29 - lean, y + 20));
            draw.PathBezierCurveTo(p(x + 28 - lean, y + 24), p(x + 26 - lean, y + 25), p(x + 22 - lean, y + 25), 4);
            draw.PathLineTo(p(x + 3 - lean, y + 25));
            draw.PathBezierCurveTo(p(x - 1 - lean, y + 25), p(x - 1 - lean, y + 23), p(x - lean, y + 19), 4);
            draw.PathLineTo(p(x, y + 5));
            draw.PathBezierCurveTo(p(x + 1, y + 2), p(x + 2, y), p(x + 4, y), 4);
            draw.PathFillConvex(ink);
        }
    }
}

// The Warmup flame, lit in the Menu Color while a streak is alive and muted when there is none.
void paintStreakBadge(ImDrawList& draw, ImVec2 origin, float size, int streak, const Theme& theme, ImTextureID flame)
{
    if (!flame) return;
    draw.AddImage(flame, origin, {origin.x + size, origin.y + size}, {0, 0}, {1, 1},
                  color(streak > 0 ? theme.accent : blend(theme.panel, theme.secondary, .55f)));
}

// The same concentric rings as the in-world target, in the current menu ink.
void aimIcon(ImDrawList& draw, ImVec2 at, float side, const Theme& theme)
{
    const ImVec2 center{at.x + side * .5f, at.y + side * .5f};
    const auto ink = color(theme.accent);
    draw.AddCircle(center, side * .395f, ink, 64, side * .072f);
    draw.AddCircle(center, side * .236f, ink, 48, side * .072f);
    draw.AddCircleFilled(center, side * .105f, ink, 32);
}

void paintPlaylistGlyph(ImDrawList& draw, ImVec2 origin, float size, int kind, const Theme& theme,
                        std::span<void* const> icons)
{
    if (kind == training::aim::glyph) aimIcon(draw, origin, size, theme);
    else if (kind == 3) paintDefenseIcon(draw, origin, size, theme);
    else if (kind == 7) paintDailyIcon(draw, origin, size, theme);
    else if (kind >= 0 && kind < static_cast<int>(icons.size())) {
        paintIcon(draw, icons[kind], origin, size, theme);
        if (kind == 1 && icons[kind]) paintBackboardMesh(draw, origin, size, theme);
    }
}

void rotateArtwork(ImDrawList& draw, int first, ImVec2 center, float radians)
{
    const float c = std::cos(radians), s = std::sin(radians);
    for (int i = first; i < draw.VtxBuffer.Size; ++i) {
        auto& p = draw.VtxBuffer[i].pos;
        const float x = p.x - center.x, y = p.y - center.y;
        p = {center.x + x * c - y * s, center.y + x * s + y * c};
    }
}

void paintWatermark(ImDrawList& draw, ImVec2 center, float size, int kind, const Theme& theme,
                    std::span<void* const> icons, float tilt)
{
    const int first = draw.VtxBuffer.Size;
    paintPlaylistGlyph(draw, {center.x - size * .5f, center.y - size * .5f}, size, kind, theme, icons);
    rotateArtwork(draw, first, center, tilt);
}

void paintBackdrop(ImDrawList& draw, ImRect space, ImTextureID texture, const Theme& theme,
                   float aspect, float tilt, float maxWidth, float strength = 1.f)
{
    if (!texture || space.GetWidth() < 90.f || space.GetHeight() < 80.f) return;
    const float sine = std::abs(std::sin(tilt)), cosine = std::abs(std::cos(tilt));
    const float width = std::min({maxWidth, space.GetWidth() / (cosine + sine / aspect),
                                space.GetHeight() / (sine + cosine / aspect)});
    const auto center = space.GetCenter();
    const ImVec2 half{width * .5f, width * .5f / aspect};
    auto tint = theme.accent;
    if (theme.board) {
        // A shade darker than the panel it sits on, not a wash of the Menu Color.
        tint = blend(ImVec4{0, 0, 0, 1}, theme.accent, .05f);
        tint.w = std::min(.50f, .40f * strength);
    } else tint.w = strength * (theme.light ? (aspect > 1.f ? .032f : .046f) : (aspect > 1.f ? .048f : .079f));
    const Dithered dithered{draw, theme.panel};
    const int first = draw.VtxBuffer.Size;
    draw.AddImage(texture, {center.x - half.x, center.y - half.y},
                   {center.x + half.x, center.y + half.y}, {0, 0}, {1, 1}, color(tint));
    rotateArtwork(draw, first, center, tilt);
}

void paintStageBackdrop(ImDrawList& draw, ImVec2 art, float paneWidth, float stageWidth, float stageHeight,
                        ImTextureID texture, const Theme& theme)
{
    if (!texture) return;
    constexpr float tilt = .15f;
    const float side = std::floor(std::min({stageWidth * .72f, stageHeight * 1.45f, 600.f}));
    const ImVec2 center{art.x + paneWidth * .28f, art.y + stageHeight * .16f};
    const float span = side * (std::abs(std::sin(tilt)) + std::abs(std::cos(tilt))) + 2.f;
    paintBackdrop(draw, {{center.x - span * .5f, center.y - span * .5f},
                         {center.x + span * .5f, center.y + span * .5f}},
                  texture, theme, 1.f, tilt, side);
}

void paintMetricIcon(ImDrawList& draw, ImVec2 origin, float size, int kind, ImU32 ink)
{
    const ImVec2 c{origin.x + size * .5f, origin.y + size * .5f};
    const float thick = std::max(1.5f, size * .09f);
    const auto p = [&](float x, float y) { return ImVec2{origin.x + size * x / 24.f, origin.y + size * y / 24.f}; };
    if (kind == 0) {
        draw.AddRect({origin.x + size * .14f, origin.y + size * .24f},
                     {origin.x + size * .86f, origin.y + size * .82f}, ink, 2.5f, ImDrawCornerFlags_All, thick);
        draw.AddCircleFilled({c.x, origin.y + size * .55f}, size * .13f, ink, 14);
    } else if (kind == 1) {
        for (float radius : {10.f, 6.f}) {
            draw.PathArcTo(c, size * radius / 24.f, -.24f, 5.05f, 28);
            draw.PathStroke(ink, false, thick);
        }
        draw.AddCircleFilled(c, size * 2.f / 24.f, ink, 12);
        draw.AddLine(c, p(20, 4), ink, thick);
        draw.AddTriangleFilled(p(16, 4), p(23, 1), p(20, 8), ink);
    } else if (kind == 2) {
        // A leaning tip with a lick on its left, as an outline to stay legible at stat size.
        draw.PathClear();
        draw.PathLineTo(p(13.5f, 2.5f));
        draw.PathBezierCurveTo(p(14, 6.5f), p(19.5f, 9.2f), p(19.5f, 14.6f), 10);
        draw.PathBezierCurveTo(p(19.5f, 18.8f), p(16.2f, 21.5f), p(12, 21.5f), 10);
        draw.PathBezierCurveTo(p(7.8f, 21.5f), p(4.5f, 18.8f), p(4.5f, 14.6f), 10);
        draw.PathBezierCurveTo(p(4.5f, 11.6f), p(6, 9.6f), p(7.4f, 8), 8);
        draw.PathBezierCurveTo(p(7.8f, 9.8f), p(8.6f, 10.8f), p(9.8f, 11.2f), 6);
        draw.PathBezierCurveTo(p(9.6f, 7.6f), p(11, 4.6f), p(13.5f, 2.5f), 8);
        draw.PathStroke(ink, false, thick);
    } else if (kind == 4) {
        // Shooting %: ticks through a small ring, with a dot in the middle.
        draw.AddCircle(p(12, 12), size * 6.5f / 24.f, ink, 32, thick);
        draw.AddLine(p(12, 1.8f), p(12, 7.4f), ink, thick);
        draw.AddLine(p(12, 16.6f), p(12, 22.2f), ink, thick);
        draw.AddLine(p(1.8f, 12), p(7.4f, 12), ink, thick);
        draw.AddLine(p(16.6f, 12), p(22.2f, 12), ink, thick);
        draw.AddCircleFilled(p(12, 12), size * 1.7f / 24.f, ink, 12);
    } else if (kind == 5) {
        // A flat-topped bolt, filled as two overlapping convex halves.
        const std::array upper{p(9, 1.5f), p(17.5f, 1.5f), p(14, 8.8f), p(10.5f, 13), p(5.2f, 13)};
        const std::array lower{p(12.5f, 8.8f), p(19.5f, 8.8f), p(7.5f, 22.5f), p(11.13f, 11)};
        draw.AddConvexPolyFilled(upper.data(), static_cast<int>(upper.size()), ink);
        draw.AddConvexPolyFilled(lower.data(), static_cast<int>(lower.size()), ink);
    } else if (kind == 6) {
        // Floor bounce arc
        draw.AddLine({origin.x + size * .12f, origin.y + size * .84f},
                     {origin.x + size * .88f, origin.y + size * .84f}, ink, thick);
        draw.AddBezierCurve({origin.x + size * .18f, origin.y + size * .46f},
                            {origin.x + size * .32f, origin.y + size * .82f},
                            {origin.x + size * .44f, origin.y + size * .82f},
                            {origin.x + size * .54f, origin.y + size * .48f}, ink, thick, 10);
        draw.AddBezierCurve({origin.x + size * .54f, origin.y + size * .48f},
                            {origin.x + size * .64f, origin.y + size * .22f},
                            {origin.x + size * .76f, origin.y + size * .26f},
                            {origin.x + size * .82f, origin.y + size * .48f}, ink, thick, 10);
        draw.AddCircleFilled({origin.x + size * .82f, origin.y + size * .42f}, size * .10f, ink, 12);
    } else {
        // Goal Speed: a half dial whose needle breaks through the rim.
        const auto hub = p(12, 16.4f);
        const float rim = size * 9.5f / 24.f;
        draw.PathArcTo(hub, rim, IM_PI, IM_PI * 1.667f, 24);
        draw.PathStroke(ink, false, thick);
        draw.PathArcTo(hub, rim, IM_PI * 1.8f, IM_PI * 2.f, 10);
        draw.PathStroke(ink, false, thick);
        draw.AddTriangleFilled(p(18.8f, 6.9f), p(13.6f, 17.5f), p(10, 14.7f), ink);
        draw.AddCircleFilled(p(11.9f, 16), size * 2.3f / 24.f, ink, 16);
    }
}

void paintModeIcon(ImDrawList& draw, ImVec2 origin, float size, int mode, const Theme& theme, bool selected)
{
    // Mode icons follow the Menu Color like every other menu icon.
    const ImU32 ink = color(blend(theme.accent, theme.text, selected ? .25f : 0.f));
    const ImVec2 c{origin.x + size * .5f, origin.y + size * .5f};
    const float thick = std::max(1.6f, size * .10f);
    if (mode == 0) {
        constexpr int steps = 40;
        std::array<ImVec2, steps> pts{};
        const float rx = size * .39f;
        const float ry = size * .23f;
        for (int i = 0; i < steps; ++i) {
            const float a = static_cast<float>(i) * 2.f * IM_PI / static_cast<float>(steps);
            const float s = std::sin(a);
            const float cs = std::cos(a);
            const float denom = 1.f + s * s;
            pts[i] = {c.x + rx * cs / denom, c.y + ry * 2.828f * s * cs / denom};
        }
        draw.AddPolyline(pts.data(), steps, ink, true, thick);
    } else if (mode == 1) {
        const auto p = [&](float x, float y) { return ImVec2{origin.x + size * x / 24.f, origin.y + size * y / 24.f}; };
        const auto center = p(12, 14);
        paintRoundStroke(draw, {p(9.5f, 2), p(14.5f, 2)}, ink, thick);
        draw.AddLine(p(12, 2), p(12, 5), ink, thick);
        draw.AddLine(p(17.5f, 7.5f), p(19.2f, 5.8f), ink, thick);
        draw.AddCircle(center, size * 8.4f / 24.f, ink, 32, thick);
        draw.PathLineTo(center);
        draw.PathArcTo(center, size * 5.8f / 24.f, -IM_PI * .5f, 0.f, 8);
        draw.PathFillConvex(ink);
    } else if (mode == 2) {
        const auto p = [&](float x, float y) { return ImVec2{origin.x + size * x / 24.f, origin.y + size * y / 24.f}; };
        paintRoundStroke(draw, {p(4.5f, 2), p(19.5f, 2)}, ink, thick);
        paintRoundStroke(draw, {p(4.5f, 22), p(19.5f, 22)}, ink, thick);
        for (const float dir : {-1.f, 1.f}) {
            const auto side = [&](float x, float y) { return p(12.f + dir * x, y); };
            draw.PathLineTo(side(6, 2));
            draw.PathBezierCurveTo(side(7, 8), side(1.f, 9), side(1.f, 12), 8);
            draw.PathBezierCurveTo(side(1.f, 15), side(7, 16), side(6, 22), 8);
            draw.PathStroke(ink, false, thick * .72f);
        }
        draw.AddTriangleFilled(p(8.f, 7.7f), p(16.f, 7.7f), p(12.f, 11.7f), ink);
        draw.AddTriangleFilled(p(7.4f, 20.8f), p(12.f, 16.6f), p(16.6f, 20.8f), ink);
    } else {
        const auto& rows = training::survivalHeartPixels;
        const float cell = std::max(1.f, std::floor(size / 16.f));
        const float left = std::round(origin.x + (size - 16.f * cell) * .5f);
        const float top = std::round(origin.y + (size - 15.f * cell) * .5f);
        for (int r = 0; r < 15; ++r) {
            for (int col = 0; col < 16; ++col) {
                const char ch = rows[r][col];
                if (ch == '.') continue;
                const ImVec4 black{0, 0, 0, 1}, white{1, 1, 1, 1};
                ImU32 pxCol = IM_COL32(0, 0, 0, 255);
                if (ch == 'R') pxCol = color(theme.accent);
                else if (ch == 'D') pxCol = color(blend(theme.accent, black, .10f));
                else if (ch == 'S') pxCol = color(blend(theme.accent, black, .24f));
                else if (ch == 'L') pxCol = color(blend(theme.accent, white, .32f));
                else if (ch == 'W') pxCol = color(blend(theme.accent, white, .80f));
                const ImVec2 p0{left + col * cell, top + r * cell};
                draw.AddRectFilled(p0, {p0.x + cell, p0.y + cell}, pxCol);
            }
        }
    }
}

bool modeChoiceButtons(MenuInteraction& menu, const char* const* labels, int count, int& selection,
                       const Theme& theme, float widthLimit, void* lastIcon = nullptr)
{
    if (selection >= 0 && selection < count) {
        menu.prefer((std::string("###mode_") + std::to_string(selection)).c_str());
    }
    const auto& style = ImGui::GetStyle();
    const float available = widthLimit > 0 ? widthLimit : ImGui::GetContentRegionAvail().x;
    constexpr float iconSize = 18.f;
    constexpr float iconGap = training::board::enabled ? 5.f : 7.f;
    constexpr float sidePad = training::board::enabled ? 6.f : 10.f;
    const auto natural = [&](int i) { return iconSize + iconGap + ImGui::CalcTextSize(labels[i]).x + sidePad; };
    float needed = (count - 1) * style.ItemSpacing.x;
    for (int i = 0; i < count; ++i) needed += natural(i);
    const float bare = needed - count * (iconSize + iconGap);
    const bool icons = !theme.board || available >= needed || available < bare;
    const bool strip = theme.board && available >= (icons ? needed : bare);
    const int cols = strip ? count : (count >= 2 && available >= 250.f) ? 2 : 1;
    const float btnW = (available - (cols - 1) * style.ItemSpacing.x) / static_cast<float>(cols);
    const float btnH = ImGui::GetFrameHeight() + 4.f;
    bool changed = false;
    auto& draw = *ImGui::GetWindowDrawList();
    for (int i = 0; i < count; ++i) {
        if (cols > 1 && i % cols != 0) ImGui::SameLine();
        const bool selected = selection == i;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tinted(theme, theme.selection + .09f));
        }
        const std::string btnId = "###mode_" + std::to_string(i);
        const float width = !strip ? btnW
            : icons ? natural(i) + (available - needed) / count
                    : natural(i) - iconSize - iconGap + (available - bare) / count;
        const bool pressed = menu.button(btnId.c_str(), {width, btnH});
        const ImVec2 rMin = ImGui::GetItemRectMin();
        const ImVec2 rMax = ImGui::GetItemRectMax();
        const ImVec2 textExt = ImGui::CalcTextSize(labels[i]);
        const float lead = icons ? iconSize + iconGap : 0.f;
        const float contentW = lead + textExt.x;
        const float startX = std::max(rMin.x + (strip ? 3.f : 8.f), rMin.x + (width - contentW) * .5f);
        const float cy = (rMin.y + rMax.y) * .5f;
        auto iconTheme = theme;
        const bool onFill = selected && theme.board;
        if (onFill) iconTheme.accent = iconTheme.text = selectedInk(theme);
        if (icons && lastIcon && i == count - 1)
            draw.AddImage(lastIcon, {startX, cy - iconSize * .5f}, {startX + iconSize, cy + iconSize * .5f});
        else if (icons) paintModeIcon(draw, {startX, cy - iconSize * .5f}, iconSize, i, iconTheme, selected);
        draw.AddText({startX + lead, cy - textExt.y * .5f},
                     color(onFill ? selectedInk(theme) : theme.text), labels[i]);
        if (pressed && !selected) {
            selection = i;
            changed = true;
        }
        if (selected) {
            if (!theme.board) draw.AddRect(rMin, rMax, color(theme.accent), style.FrameRounding, ImDrawCornerFlags_All, 1.5f);
            ImGui::PopStyleColor(2);
        }
    }
    return changed;
}

// Selects what a checklist item needs on the page Take me there opens.
template<class Settings>
bool applyChecklistSettings(Settings& settings, training::ChecklistTarget target,
                            const std::vector<std::pair<std::string, std::string>>& wanted)
{
    using Target = training::ChecklistTarget;
    const auto before = settings;
    const auto pick = [](std::string_view value, const auto& names) -> std::optional<int> {
        const auto found = std::ranges::find(names, value);
        return found == std::ranges::end(names) ? std::nullopt : std::optional{static_cast<int>(found - std::ranges::begin(names))};
    };
    const auto pickList = [&](std::string_view value, std::initializer_list<std::string_view> names) -> std::optional<int> {
        return pick(value, names);
    };
    const bool freeplay = target == Target::freeplay;
    const int boostSlot = target == Target::defense ? 3 : target == Target::groundGame ? 4
        : target == Target::offense ? 5 : settings.exerciseIndex();
    for (const auto& [name, value] : wanted) {
        if (target == Target::aim) {
            if (name == "surface") settings.aim.surface = value == "wall";
            if (name == "mode") settings.aim.mode = 1 + pickList(value == "streak" ? "unlimited" : value, {"unlimited", "timed"}).value_or(settings.aim.mode - 1);
            continue;
        }
        if (name == "mode") {
            if (const auto mode = pickList(value, {"unlimited", "timed", "time-attack", "survival"})) {
                if (freeplay) settings.freeplayOptions.mode = *mode == 1 ? training::freeplay::Mode::timed : training::freeplay::Mode::unlimited;
                else if (!settings.aerial() || *mode < 2) settings.mode = *mode;
            }
        } else if (name == "minutes") {
            int minutes = 0;
            std::from_chars(value.data(), value.data() + value.size(), minutes);
            if (minutes > 0 && freeplay) settings.freeplayOptions.minutes = training::freeplay::clampMinutes(minutes);
            else if (minutes > 0) settings.timedMinutes = training::clampTimedMinutes(minutes);
        } else if (name == "difficulty") {
            if (const auto tier = pickList(value, {"easy", "intermediate", "advanced"})) {
                if (target == Target::defense) settings.defenseTier = *tier;
                else if (target == Target::offense) settings.matchFlowRank = training::offenseBotRanks[*tier];
                else if (target != Target::groundGame) settings.tier = *tier;
            }
        } else if (name == "barrier") {
            if (const auto barrier = pickList(value, {"easy", "medium", "hard", "off"})) {
                (freeplay ? settings.freeplayOptions.barrier : settings.difficulty) = static_cast<training::Difficulty>(*barrier);
                auto& movement = freeplay ? settings.freeplayOptions.movement : settings.movingBarrier;
                if (movement == training::MovingBarrierMode::target) movement = training::MovingBarrierMode::off;
            }
        } else if (name == "target") {
            if (const auto size = pickList(value, {"easy", "medium", "hard", "off"})) {
                (freeplay ? settings.freeplayOptions.barrier : settings.difficulty) = static_cast<training::Difficulty>(*size);
                (freeplay ? settings.freeplayOptions.movement : settings.movingBarrier) = training::MovingBarrierMode::target;
                training::keepGoalSetting(freeplay ? settings.freeplayOptions.barrier : settings.difficulty,
                                          freeplay ? settings.freeplayOptions.movement : settings.movingBarrier);
            }
        } else if (name == "moving") {
            if (const auto moving = pickList(value, {"static", "default", "keeper"}))
                (freeplay ? settings.freeplayOptions.movement : settings.movingBarrier) = static_cast<training::MovingBarrierMode>(*moving);
        } else if (name == "variance") {
            if (const auto variance = pickList(value, {"off", "on"})) {
                settings.shotVariance = *variance * 100;
            } else {
                int strength = 0;
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, strength);
                if (parsed.ec == std::errc{} && parsed.ptr == end && strength >= 0 && strength <= 100)
                    settings.shotVariance = strength;
            }
        } else if (name == "bounces") {
            if (const auto bounces = pickList(value, {"off", "on"})) settings.allowBounces = *bounces == 1;
        } else if (name == "boost") {
            if (const auto boost = pickList(value, {"full", "realistic", "unlimited"})) {
                settings.unlimitedBoost[boostSlot] = *boost == 2;
                if (*boost != 2) settings.realisticBoost[boostSlot] = *boost == 1;
            }
        } else if (name == "setups" && target == Target::aerial) {
            int mask = 0;
            constexpr std::array legacyIds{"wall-entries", "ground-to-air", "own-half", "cross-map", "own-corner", "backwall"};
            for (std::size_t at = 0; at <= value.size();) {
                const auto end = std::min(value.find('+', at), value.size());
                const auto token = std::string_view(value).substr(at, end - at);
                if (token == "all") {
                    mask = 0;
                    break;
                }
                if (token == "none") {
                    mask = training::noAerialSetups;
                } else if (const auto setup = pick(token, training::aerialSetupIds)) {
                    mask |= 1 << *setup;
                } else if (const auto old = pick(token, legacyIds)) {
                    mask |= training::decodeAerialSetups(*old + 1);
                }
                at = end + 1;
            }
            settings.aerialSetups = mask;
        } else if (name == "test" && training::developerFeaturesEnabled()) {
            if (const auto trial = pickList(value, {"off", "new"})) settings.trial = *trial != 0;
        }
    }
    return !(settings == before);
}

constexpr int homeTileIcon = 92;

enum class HomeCardKind { striker, doubleTaps, aerialShots, defense, groundGame, matchFlow, warmup, daily, freeplay, benchmark, lab, rings, botMatch, freestyle, workshop, aim };


struct TrainingCardInput {
    bool open;
    bool toggleFavorite;
    bool favoriteTarget;
};

TrainingCardInput trainingCard(MenuInteraction& menu, const Theme& theme, std::span<void* const> icons, HomeCardKind kind,
                               HeadingFont headings, const char* title, const char* description,
                               float width, bool favorite, ImTextureID glow)
{
    const auto origin = ImGui::GetCursorScreenPos();
    auto* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float descriptionHeight = font->CalcTextSizeA(fontSize, width, width - 44, description).y;
    const float height = std::max(width, 178 + descriptionHeight + 20);
    auto& draw = *ImGui::GetWindowDrawList();
    const ImVec2 end{origin.x + width, origin.y + height};
    const ImRect star{{end.x - 51, origin.y + 9}, {end.x - 9, origin.y + 51}};
    ImGui::PushID(title);
    menu.prefer("##open");
    const bool toggleFavorite = menu.region("##favorite", star, false);
    const bool starHovered = !menu.controller() && ImGui::IsItemHovered();
    const bool selected = menu.region("##open", {origin, end}) && !toggleFavorite;
    menu.markHomeTile();
    const bool target = menu.favoriteTarget("##open", starHovered || ImGui::IsItemHovered());
    const bool controllerFocus = menu.controller() && target;
    constexpr float rounding = 14;
    const auto outline = controllerFocus ? theme.text : tinted(theme, target ? .75f : .22f);
    fillGradient(draw, origin, end, tinted(theme, target ? .22f : .12f),
                 blend(theme.panel, theme.background, .37f), rounding);
    auto watermark = theme;
    watermark.accent.w = theme.light ? .041f : .058f;
    watermark.panel.w = 0.f;
    constexpr std::array watermarkTilts{.17f, -.21f, .11f, .19f, -.16f, .20f, -.12f, -.15f, .13f};
    const std::array<ImVec2, 9> watermarkAnchors{{
        {.72f, .24f}, {.81f, .27f}, {.19f, .22f}, {.77f, .25f}, {.78f, .34f},
        {.32f, .27f}, {.57f, .15f}, {.66f, .31f}, {.41f, .27f}
    }};
    const int glyph = static_cast<int>(kind);
    const auto anchor = watermarkAnchors[glyph];
    draw.PushClipRect({origin.x + 5.f, origin.y + 5.f}, {end.x - 5.f, end.y - 5.f}, true);
    paintWatermark(draw, {origin.x + width * anchor.x, origin.y + height * anchor.y},
                   width * .82f, glyph, watermark, icons, watermarkTilts[glyph]);
    draw.PopClipRect();
    draw.AddRect(origin, end, color(outline), rounding, ImDrawCornerFlags_All, controllerFocus ? 2.f : 1.f);
    paintIconGlow(draw, {origin.x + 14, origin.y + 12}, 102.f, theme, glow);
    paintPlaylistGlyph(draw, {origin.x + 14, origin.y + 12}, 102, static_cast<int>(kind), theme, icons);
    draw.AddLine({origin.x + 22, origin.y + 123}, {origin.x + width * .48f, origin.y + 123}, color(theme.accent), 2.5f);
    headings.paint(draw, title, fontSize * 1.5f, {origin.x + 22, origin.y + 138}, color(theme.text));
    draw.AddText(font, fontSize, {origin.x + 22, origin.y + 178},
                 color(theme.secondary), description, nullptr, width - 44);
    const bool pinned = favorite != toggleFavorite;
    paintStar(draw, star.GetCenter(), pinned, color(pinned || starHovered ? theme.accent : theme.secondary));
    ImGui::PopID();
    ImGui::Dummy({width, height});
    return {selected, toggleFavorite, target};
}

constexpr float homeTileHeight = 214.f, homeTileMinHeight = 160.f;

// Home tile of the board style. Every mode shares one size, so the rows line up. A shorter tile takes
// the difference out of its icon. paintArtwork's last argument asks for the glow behind the picture.
template <class Artwork>
TrainingCardInput homeTile(MenuInteraction& menu, const Theme& theme, HeadingFont headings, const char* title,
                           const char* description, float width, float height, bool favorite, const Artwork& paintArtwork)
{
    constexpr float inset = 14.f, textSize = 20.f;
    const float cut = homeTileHeight - height, iconSize = homeTileIcon - cut;
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + width, origin.y + height};
    const ImRect star{{end.x - 42.f, origin.y + 4.f}, {end.x - 4.f, origin.y + 42.f}};
    auto& draw = *ImGui::GetWindowDrawList();
    ImGui::PushID(title);
    const bool toggleFavorite = menu.region("##favorite", star, false);
    const bool starHovered = !menu.controller() && ImGui::IsItemHovered();
    const bool selected = menu.region("##open", {origin, end}) && !toggleFavorite;
    menu.markHomeTile();
    const bool hovered = !menu.controller() && (starHovered || ImGui::IsItemHovered());
    const bool target = menu.favoriteTarget("##open", hovered);
    const bool controllerFocus = menu.controller() && target;
    const auto motion = controlMotion(ImGui::GetID("##open"), hovered || controllerFocus,
        hovered && ImGui::IsItemActive(), selected, menu.animate());
    draw.AddRectFilled(origin, end, color(blend(theme.panel, theme.text,
        .04f + .045f * motion.highlight + .035f * motion.press)), boardRounding);
    draw.AddRect(origin, end, color(uiColor(training::board::divider)), boardRounding);
    auto faint = theme;
    faint.accent.w = .058f;
    faint.panel.w = 0.f;
    draw.PushClipRect({origin.x + 3.f, origin.y + 3.f}, {end.x - 3.f, end.y - 3.f}, true);
    const float mark = width * .8f;
    const int first = draw.VtxBuffer.Size;
    const ImVec2 center{origin.x + width * .76f, origin.y + height * .28f};
    paintArtwork(draw, {center.x - mark * .5f, center.y - mark * .5f}, mark, faint, false);
    rotateArtwork(draw, first, center, .15f);
    draw.PopClipRect();
    const float iconLift = menu.animate() ? 2.f * (motion.highlight - motion.press) : 0.f;
    const ImVec2 icon{origin.x + 10.f, origin.y + 10.f - iconLift};
    paintArtwork(draw, icon, iconSize, theme, true);
    const float ruleEnd = origin.x + width * .5f + (menu.animate() ? 10.f * motion.highlight : 0.f);
    draw.AddRectFilled({origin.x + inset, origin.y + 112.f - cut}, {ruleEnd, origin.y + 114.f - cut}, color(theme.accent));
    headings.paint(draw, title, 22.f, {origin.x + inset, origin.y + 125.f - cut}, color(theme.text));
    draw.AddText(ImGui::GetFont(), textSize, {origin.x + inset, origin.y + 156.f - cut}, color(theme.secondary),
                 description, nullptr, width - inset - 8.f);
    const bool pinned = favorite != toggleFavorite;
    paintStar(draw, star.GetCenter(), pinned, color(pinned || starHovered ? theme.accent : theme.secondary));
    if (controllerFocus) edgeOutline(draw, origin, end, color(theme.text), boardRounding);
    else if (!menu.controller() && motion.highlight > 0.f) {
        auto outline = theme.accent;
        outline.w = motion.highlight;
        edgeOutline(draw, origin, end, color(outline), boardRounding);
    }
    ImGui::PopID();
    ImGui::Dummy({width, height});
    return {selected, toggleFavorite, target};
}

// Practice This Next: the lowest-scoring area, in the space the home tiles leave free. Laid out like a tile when it
// is as tall as one, and on two lines when it is not. Without a figure it only informs, and cannot be opened.
bool practiceCard(MenuInteraction& menu, const Theme& theme, HeadingFont headings, ImTextureID icon, const std::string& title,
                  const std::string& detail, const std::string& figure, const std::string& figureNote, float width, float height)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + width, origin.y + height};
    auto& draw = *ImGui::GetWindowDrawList();
    auto* font = ImGui::GetFont();
    const bool active = !figure.empty();
    bool selected = false;
    float lit = 0.f, pressed = 0.f;
    if (active) {
        selected = menu.region("##practice_next", {origin, end});
        const bool hovered = !menu.controller() && ImGui::IsItemHovered();
        const bool target = menu.favoriteTarget("##practice_next", hovered) && menu.controller();
        const auto motion = controlMotion(ImGui::GetID("##practice_next"), hovered || target, hovered && ImGui::IsItemActive(), selected, menu.animate());
        lit = motion.highlight, pressed = motion.press;
        draw.AddRectFilled(origin, end, color(blend(theme.panel, theme.text, .04f + .045f * lit + .035f * pressed)), boardRounding);
        if (target) edgeOutline(draw, origin, end, color(theme.text), boardRounding);
        else {
            draw.AddRect(origin, end, color(uiColor(training::board::divider)), boardRounding);
            auto outline = theme.accent;
            outline.w = lit;
            if (lit > 0.f) edgeOutline(draw, origin, end, color(outline), boardRounding);
        }
    } else {
        draw.AddRect(origin, end, color(uiColor(training::board::divider)), boardRounding);
    }
    constexpr float inset = 14.f, textSize = 20.f;
    const bool tall = height >= homeTileMinHeight;
    const float figureSize = tall ? 54.f : 34.f;
    const float figureWidth = active ? std::max(headings.width(figure, figureSize), font->CalcTextSizeA(16.f, FLT_MAX, 0.f, figureNote.c_str()).x) : 0.f;
    const float right = end.x - inset - (active ? figureWidth + 24.f : 0.f);
    float x = origin.x + inset, titleY = origin.y + 10.f, detailY = origin.y + 36.f;
    if (tall) {
        // The same lines as the tiles beside it.
        const float cut = homeTileHeight - height, side = (homeTileIcon - cut) * .8f;
        paintIcon(draw, icon, {origin.x + inset, origin.y + 14.f}, side, theme);
        headings.paint(draw, "Practice This Next", 22.f, {origin.x + inset + side + 12.f, origin.y + 14.f + (side - 22.f) * .5f}, color(theme.secondary));
        draw.AddRectFilled({x, origin.y + 112.f - cut}, {x + 96.f + (menu.animate() ? 10.f * lit : 0.f), origin.y + 114.f - cut}, color(theme.accent));
        titleY = origin.y + 125.f - cut;
        detailY = origin.y + 156.f - cut;
    }
    const float fit = std::min(22.f, 22.f * (right - x) / std::max(1.f, headings.width(title, 22.f)));
    headings.paint(draw, title.c_str(), fit, {x, titleY}, color(theme.text));
    draw.PushClipRect(origin, {right, end.y}, true);
    draw.AddText(font, textSize, {x, detailY}, color(theme.secondary), detail.c_str(), nullptr, tall ? right - x : 0.f);
    draw.PopClipRect();
    if (active) {
        const float noteWidth = font->CalcTextSizeA(16.f, FLT_MAX, 0.f, figureNote.c_str()).x;
        const float block = figureSize + (tall ? 22.f : 0.f), top = origin.y + (height - block) * .5f;
        headings.paint(draw, figure.c_str(), figureSize, {end.x - inset - headings.width(figure, figureSize), top}, color(theme.accent));
        if (tall) draw.AddText(font, 16.f, {end.x - inset - noteWidth, top + figureSize + 4.f}, color(theme.secondary), figureNote.c_str());
    }
    ImGui::Dummy({width, height});
    return selected;
}

constexpr float featureCardHeight = 104.f;

// Wide entry cards for the measured-practice pages, which are not favoritable drills.
bool featureCard(MenuInteraction& menu, const Theme& theme, ImTextureID icon, HeadingFont headings,
                 const char* title, const char* description, float width)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + width, origin.y + featureCardHeight};
    auto& draw = *ImGui::GetWindowDrawList();
    auto* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    ImGui::PushID(title);
    const bool selected = menu.region("##open", {origin, end});
    const bool target = menu.favoriteTarget("##open", ImGui::IsItemHovered());
    const bool controllerFocus = menu.controller() && target;
    constexpr float rounding = 14, iconSize = 58, textLeft = 100;
    const auto outline = controllerFocus ? theme.text : tinted(theme, target ? .75f : .30f);
    fillGradient(draw, origin, end, tinted(theme, target ? .24f : .15f),
                 blend(theme.panel, theme.background, .30f), rounding);
    draw.AddRect(origin, end, color(outline), rounding, ImDrawCornerFlags_All, controllerFocus ? 2.f : 1.f);
    const ImVec2 iconOrigin{origin.x + 22.f, origin.y + (featureCardHeight - iconSize) * .5f};
    paintIconGlow(draw, iconOrigin, iconSize, theme, iconGlow(icon));
    paintIcon(draw, icon, iconOrigin, iconSize, theme);
    const float titleSize = fontSize * 1.4f, textWidth = width - textLeft - 16.f;
    const float descriptionHeight = font->CalcTextSizeA(fontSize, textWidth, textWidth, description).y;
    const float top = origin.y + (featureCardHeight - titleSize - 8.f - descriptionHeight) * .5f;
    headings.paint(draw, title, titleSize, {origin.x + textLeft, top}, color(theme.text));
    draw.AddText(font, fontSize, {origin.x + textLeft, top + titleSize + 8.f}, color(theme.secondary),
                 description, nullptr, textWidth);
    ImGui::PopID();
    ImGui::Dummy({width, featureCardHeight});
    return selected;
}
