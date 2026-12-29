// The icons of the Replays tab. Included in TrainingWindow.cpp's anonymous namespace.

// The video camera from the header of the game's own Saved Replays.
void paintVideoIcon(ImDrawList& draw, ImVec2 origin, float size, ImU32 ink)
{
    const auto at = [&](float x, float y) { return ImVec2{origin.x + size * x, origin.y + size * y}; };
    draw.AddRectFilled(at(.02f, .22f), at(.64f, .78f), ink, size * .09f);
    const ImVec2 lens[]{at(.68f, .44f), at(.97f, .22f), at(.97f, .78f), at(.68f, .56f)};
    draw.AddConvexPolyFilled(lens, 4, ink);
}

// Blue is team 0 and orange team 1, in the shades of the game's replay timeline.
ImU32 teamInk(int team, bool bright = false)
{
    if (bright) return team ? IM_COL32(255, 196, 150, 255) : IM_COL32(160, 194, 255, 255);
    return team ? IM_COL32(255, 145, 82, 255) : IM_COL32(84, 133, 255, 255);
}

// How far the timeline's marks reach above and below their centre.
float markAbove(bool save, float radius) { return radius * (save ? 1.08f : .87f); }
float markBelow(bool save, float radius) { return radius * (save ? .94f : .98f); }

// The two marks of the game's replay timeline: a ball bursting for a goal, a ball under a halo for a save.
void paintGoalMark(ImDrawList& draw, ImVec2 centre, float radius, ImU32 ink, ImU32 behind)
{
    constexpr std::array spikes{1.f, .80f, .92f, .78f, 1.f, .80f, .94f, .80f, 1.02f, .84f};
    constexpr float turn = 2.f * IM_PI;
    const auto at = [&](float angle, float reach) {
        return ImVec2{centre.x + std::cos(angle) * radius * reach, centre.y + std::sin(angle) * radius * reach};
    };
    const float step = turn / static_cast<float>(spikes.size());
    for (std::size_t i = 0; i < spikes.size(); ++i) {
        const float angle = .38f + step * static_cast<float>(i);
        draw.AddTriangleFilled(at(angle - step * .52f, .56f), at(angle, spikes[i] * 1.06f), at(angle + step * .52f, .56f), ink);
    }
    draw.AddCircleFilled(centre, radius * .62f, ink, 24);
    draw.AddCircleFilled(centre, radius * .46f, behind, 24);
    ImVec2 middle[5];
    for (int i = 0; i < 5; ++i) {
        const float angle = -IM_PI * .5f + turn * static_cast<float>(i) / 5.f;
        middle[i] = at(angle, .22f);
        draw.AddLine(middle[i], at(angle, .50f), ink, std::max(1.f, radius * .11f));
    }
    draw.AddPolyline(middle, 5, ink, true, std::max(1.f, radius * .11f));
}

void paintSaveMark(ImDrawList& draw, ImVec2 centre, float radius, ImU32 ink, ImU32 behind)
{
    const ImVec2 ball{centre.x, centre.y + radius * .20f};
    const float size = radius * .74f, seam = std::max(1.f, radius * .10f);
    draw.AddCircleFilled(ball, size, ink, 24);
    ImVec2 middle[5];
    for (int i = 0; i < 5; ++i) {
        const float angle = -IM_PI * .5f + 2.f * IM_PI * static_cast<float>(i) / 5.f;
        const auto at = [&](float turn, float reach) { return ImVec2{ball.x + std::cos(angle + turn) * size * reach, ball.y + std::sin(angle + turn) * size * reach}; };
        middle[i] = at(0.f, .42f);
        draw.AddLine(middle[i], at(0.f, .72f), behind, seam);
        draw.AddLine(at(0.f, .72f), at(.34f, .96f), behind, seam);
        draw.AddLine(at(0.f, .72f), at(-.34f, .96f), behind, seam);
    }
    draw.AddPolyline(middle, 5, behind, true, seam);
    ImVec2 halo[18];
    for (int i = 0; i < 18; ++i) {
        const float angle = 2.f * IM_PI * static_cast<float>(i) / 18.f;
        halo[i] = {centre.x + std::cos(angle) * radius * .66f, centre.y - radius * .84f + std::sin(angle) * radius * .20f};
    }
    draw.AddPolyline(halo, 18, ink, true, std::max(1.2f, radius * .12f));
}

// A pencil, drawn after the one the player sent: eraser, striped barrel, sharpened tip.
void paintPencil(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const auto at = [&](float along, float across) {
        constexpr float d = .7071f;
        return ImVec2{centre.x + (along * d + across * d) * size, centre.y + (-along * d + across * d) * size};
    };
    const float line = std::max(1.4f, size * .075f);
    const ImVec2 body[]{at(-.22f, -.18f), at(.44f, -.18f), at(.52f, -.10f), at(.52f, .10f), at(.44f, .18f), at(-.22f, .18f)};
    draw.AddPolyline(body, 6, ink, false, line);
    draw.AddLine(at(-.22f, -.18f), at(-.55f, 0.f), ink, line);
    draw.AddLine(at(-.22f, .18f), at(-.55f, 0.f), ink, line);
    draw.AddLine(at(-.22f, -.18f), at(-.22f, .18f), ink, line);
    draw.AddLine(at(.28f, -.18f), at(.28f, .18f), ink, line);
    draw.AddLine(at(-.22f, -.06f), at(.28f, -.06f), ink, line);
    draw.AddLine(at(-.22f, .06f), at(.28f, .06f), ink, line);
    draw.AddTriangleFilled(at(-.55f, 0.f), at(-.43f, -.065f), at(-.43f, .065f), ink);
}

void paintTrash(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const auto at = [&](float x, float y) { return ImVec2{centre.x + size * x, centre.y + size * y}; };
    const float line = std::max(1.4f, size * .08f);
    draw.AddLine(at(-.44f, -.28f), at(.44f, -.28f), ink, line);
    const ImVec2 handle[]{at(-.16f, -.28f), at(-.13f, -.46f), at(.13f, -.46f), at(.16f, -.28f)};
    draw.AddPolyline(handle, 4, ink, false, line);
    const ImVec2 can[]{at(-.33f, -.28f), at(-.26f, .48f), at(.26f, .48f), at(.33f, -.28f)};
    draw.AddPolyline(can, 4, ink, false, line);
    for (const float x : {-.11f, .11f}) draw.AddLine(at(x, -.10f), at(x * .9f, .30f), ink, line);
}

// An arrow down onto a line.
void paintDownload(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const auto at = [&](float x, float y) { return ImVec2{centre.x + size * x, centre.y + size * y}; };
    draw.AddRectFilled(at(-.11f, -.50f), at(.11f, -.04f), ink);
    draw.AddTriangleFilled(at(-.31f, -.07f), at(.31f, -.07f), at(0.f, .24f), ink);
    draw.AddRectFilled(at(-.42f, .37f), at(.42f, .49f), ink);
}

// The same icon with its arrow turned round, for sharing.
void paintShare(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const auto at = [&](float x, float y) { return ImVec2{centre.x + size * x, centre.y + size * y}; };
    draw.AddRectFilled(at(-.11f, -.22f), at(.11f, .24f), ink);
    draw.AddTriangleFilled(at(-.31f, -.19f), at(0.f, -.50f), at(.31f, -.19f), ink);
    draw.AddRectFilled(at(-.42f, .37f), at(.42f, .49f), ink);
}

// A calendar page with a month's short name on it, for the button that goes to that month.
void paintMonthIcon(ImDrawList& draw, ImVec2 centre, const char* month, ImU32 ink)
{
    const ImVec2 min{std::floor(centre.x) - 16.f, std::floor(centre.y) - 13.f}, max{min.x + 32.f, min.y + 30.f};
    draw.AddRect(min, max, ink, 6.f, ImDrawCornerFlags_All, 2.f);
    draw.AddLine({min.x, min.y + 8.f}, {max.x, min.y + 8.f}, ink, 2.f);
    for (const float x : {min.x + 9.f, max.x - 9.f}) draw.AddLine({x, min.y - 4.f}, {x, min.y + 4.f}, ink, 2.5f);
    constexpr float px = 15.f;
    const auto* font = ImGui::GetFont();
    const float wide = font->CalcTextSizeA(px, FLT_MAX, 0.f, month).x;
    draw.AddText(font, px, {std::floor(centre.x - wide * .5f), std::floor(min.y + 19.f - px * .5f)}, ink, month);
}

void paintCalendarIcon(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    const auto at = [&](float x, float y) { return ImVec2{centre.x + size * x, centre.y + size * y}; };
    const float line = std::max(1.4f, size * .08f);
    draw.AddRect(at(-.46f, -.36f), at(.46f, .48f), ink, size * .08f, 0, line);
    draw.AddRectFilled(at(-.46f, -.36f), at(.46f, -.14f), ink, size * .08f, ImDrawCornerFlags_Top);
    for (const float x : {-.24f, .24f}) draw.AddLine(at(x, -.50f), at(x, -.28f), ink, line * 1.3f);
    for (const float y : {.04f, .27f})
        for (const float x : {-.24f, 0.f, .24f}) draw.AddRectFilled(at(x - .06f, y - .06f), at(x + .06f, y + .06f), ink);
}
