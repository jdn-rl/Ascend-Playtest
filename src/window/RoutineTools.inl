// The pieces the Warmup and Benchmark pages share: the icon buttons, the list down the left and the warmup lineup.
// Included by TrainingWindow.cpp.

constexpr std::array drillNames{"Striker", "Double Taps", "Aerial Shots", "Defense", "Ground Game", "Offense", "Freeplay",
                                "Rings", "The Benchmark", "Bot Matches", "Workshop", "Aim Trainer"};

const char* drillName(int target)
{
    return drillNames[std::clamp(target, 0, static_cast<int>(drillNames.size()) - 1)];
}

int drillGlyph(int target)
{
    if (target == training::freeplay::warmupTarget) return training::freeplay::glyph;
    if (target == training::rings::warmupTarget) return training::rings::glyph;
    if (target == training::benchmark::warmupTarget) return training::benchmark::glyph;
    if (target == training::bot_match::warmupTarget) return training::bot_match::glyph;
    if (target == training::aimWarmupTarget) return training::aim::glyph;
    if (target == training::workshopWarmupTarget) return training::workshopGlyph;
    return target;
}

// What a drill is set to, in a few words.
std::string drillSummary(const training::WarmupBlock& block,
                         std::span<const training::benchmark::Saved> savedBenchmarks = {},
                         const ascend::workshop::Snapshot* workshop = nullptr)
{
    std::string text;
    const auto add = [&](std::string_view part) {
        if (!text.empty()) text += ", ";
        text.append(part);
    };
    const int tier = std::clamp(block.tier, 0, 2);
    if (block.target == 0) add(training::tierNames[tier]);
    else if (block.target <= 2) add(training::mechanicsTierNames[tier]);
    else if (block.target == 3) add(defense::recorded::tierLabels[tier]);
    else if (block.target == training::rings::warmupTarget) {
        const int mode = std::clamp(block.playMode, 0, static_cast<int>(training::rings::modeNames.size()) - 1);
        add(training::rings::modeNames[mode]);
        if (mode != static_cast<int>(training::rings::Mode::timeAttack))
            add(training::rings::difficultyNames[tier]);
        if (!block.unlimitedBoost) add("refill boost");
    } else if (block.target == training::benchmark::warmupTarget) {
        if (block.tier > 0 && block.tier <= static_cast<int>(savedBenchmarks.size()))
            add(savedBenchmarks[static_cast<std::size_t>(block.tier - 1)].name);
        else add("most recent");
    } else if (block.target == training::bot_match::warmupTarget) {
        add(training::bot_match::sizeNames[std::clamp(block.playMode, 0, 2)]);
        add(training::bot_match::rankNames[std::clamp(block.tier, 0, 7)]);
    } else if (block.target == training::aimWarmupTarget) {
        add(training::aim::surfaces[block.playMode]);
        add(training::aim::distances[tier]);
    } else if (block.target == training::workshopWarmupTarget) {
        const auto* map = workshop ? workshop->find(block.mapId()) : nullptr;
        add(block.mapId().empty() ? "random map" : block.mapId() == training::workshopRandomFavorite ? "random favorite"
            : map ? std::string_view(map->name) : std::string_view("map not installed"));
    }
    if (block.target <= 2 && block.playMode > 0 && block.playMode < static_cast<int>(training::playModeNames.size()))
        add(training::playModeNames[block.playMode]);
    if (block.target <= 2 || block.target == training::freeplay::warmupTarget) {
        if (training::targetUp(block.barrier, block.movingBarrier)) add("goal target");
        else if (training::barrierUp(block.barrier, block.movingBarrier))
            add(block.movingBarrier == training::MovingBarrierMode::off ? "barrier"
                : block.movingBarrier == training::MovingBarrierMode::realisticKeeper ? "keeper" : "moving barrier");
    }
    return text;
}

// The drills of a lineup take turns through shades of the Menu Color, so neighbors stay apart.
ImVec4 lineupShade(const Theme& theme, int index)
{
    constexpr std::array<float, 4> lift{0.f, .36f, .66f, .18f};
    return blend(theme.accent, theme.text, lift[static_cast<std::size_t>(index) % lift.size()]);
}

struct LineupPart {
    int target = 0;
    int minutes = 0;
};

// Where each drill of a lineup starts and ends: by its share of the minutes, but never too narrow for its icon.
std::vector<std::pair<float, float>> lineupSpans(std::span<const LineupPart> parts, float left, float width, float gap, float narrowest)
{
    std::vector<std::pair<float, float>> spans;
    if (parts.empty()) return spans;
    int total = 0;
    for (const auto& part : parts) total += part.minutes;
    const float room = width - gap * static_cast<float>(parts.size() - 1);
    const float least = std::min(narrowest, room / static_cast<float>(parts.size()));
    std::vector<float> widths;
    float spare = 0.f, over = 0.f;
    for (const auto& part : parts) {
        widths.push_back(room * static_cast<float>(part.minutes) / static_cast<float>(std::max(1, total)));
        if (widths.back() < least) spare += least - widths.back();
        else over += widths.back() - least;
    }
    float x = left;
    for (auto wide : widths) {
        if (wide < least) wide = least;
        else if (over > 0.f) wide -= spare * (wide - least) / over;
        spans.emplace_back(x, x + wide);
        x += wide + gap;
    }
    return spans;
}

// The warmup as one bar: every drill as long as its share of the minutes, with the clock underneath.
void paintLineup(ImDrawList& draw, const Theme& theme, ImVec2 origin, float width, float height,
                 std::span<const LineupPart> parts, std::span<void* const> icons, bool ticks)
{
    constexpr float gap = 3.f, pad = 9.f;
    const float text = ImGui::GetFontSize();
    if (parts.empty()) {
        draw.AddRectFilled(origin, {origin.x + width, origin.y + height}, color(cardTint(theme, .12f)), boardRounding);
        const char* words = "No drills in the lineup yet";
        draw.AddText({origin.x + (width - ImGui::CalcTextSize(words).x) * .5f, origin.y + (height - text) * .5f},
                     color(theme.secondary), words);
        return;
    }
    const float icon = std::min(28.f, height - 8.f);
    const auto spans = lineupSpans(parts, origin.x, width, gap, icon + 10.f);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto [from, to] = spans[i];
        const auto face = lineupShade(theme, static_cast<int>(i));
        draw.AddRectFilled({from, origin.y}, {to, origin.y + height}, color(face), boardRounding);
        const char* name = drillName(parts[i].target);
        const bool named = to - from >= icon + ImGui::CalcTextSize(name).x + 2.f * pad + 8.f;
        auto dark = theme;
        dark.accent = dark.text = selectedInk(theme);
        dark.panel = face;
        dark.onFill = true;
        const float x = named ? from + pad : std::floor((from + to - icon) * .5f);
        paintPlaylistGlyph(draw, {x, std::floor(origin.y + (height - icon) * .5f)}, icon, drillGlyph(parts[i].target), dark, icons);
        if (named)
            draw.AddText({x + icon + 8.f, std::floor(origin.y + (height - text) * .5f)}, color(selectedInk(theme)), name);
    }
    if (!ticks) return;
    // Start and Kickoff at the ends, and the minute each drill takes over at its left edge.
    const float fine = std::floor(text * .82f), y = origin.y + height + 4.f;
    const auto wide = [&](const std::string& words) { return ImGui::GetFont()->CalcTextSizeA(fine, FLT_MAX, 0.f, words.c_str()).x; };
    const auto put = [&](float x, const std::string& words) {
        draw.AddText(ImGui::GetFont(), fine, {std::floor(x), y}, color(theme.secondary), words.c_str());
    };
    const float kickoff = origin.x + width - wide("Kickoff");
    put(origin.x, "Start");
    put(kickoff, "Kickoff");
    float taken = origin.x + wide("Start") + 12.f;
    int minute = 0;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        minute += parts[i].minutes;
        const auto words = std::to_string(minute) + " min";
        const float x = spans[i + 1].first - wide(words) * .5f;
        if (x < taken || x + wide(words) + 12.f > kickoff) continue;
        put(x, words);
        taken = x + wide(words) + 12.f;
    }
}

// A thin version of the lineup, for the list.
void paintLineupMini(ImDrawList& draw, const Theme& theme, ImVec2 origin, float width, std::span<const LineupPart> parts)
{
    constexpr float tall = 5.f;
    const auto spans = lineupSpans(parts, origin.x, width, 2.f, 6.f);
    for (std::size_t i = 0; i < spans.size(); ++i)
        draw.AddRectFilled({spans[i].first, origin.y}, {spans[i].second, origin.y + tall},
                           color(lineupShade(theme, static_cast<int>(i))), 1.f);
}

// One entry of the list down the left of a page. The caller draws what is on it over the item's rectangle.
bool railItem(MenuInteraction& menu, const Theme& theme, const char* id, ImVec2 size, bool selected)
{
    const ImVec4 clear{theme.panel.x, theme.panel.y, theme.panel.z, 0.f};
    const ImVec4 face = blend(theme.panel, theme.accent, .17f);
    ImGui::PushStyleColor(ImGuiCol_Button, selected ? face : clear);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, selected ? face : cardTint(theme, .24f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, selected ? face : cardTint(theme, .30f));
    const bool pressed = menu.button(id, size);
    ImGui::PopStyleColor(3);
    if (selected) {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        edgeOutline(*ImGui::GetWindowDrawList(), min, max, color(theme.accent), boardRounding);
        menu.paintFocus(ImGui::GetID(id), min, max);
    }
    return pressed;
}

// Text on one line, ended with dots when it does not fit.
void paintClipped(ImDrawList& draw, ImVec2 at, float right, const std::string& text, ImVec4 ink)
{
    const ImVec2 limit{right, at.y + ImGui::GetTextLineHeight() + 4.f}; // Room for descenders.
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    ImGui::RenderTextEllipsis(&draw, at, limit, limit.x, limit.x, text.c_str(), nullptr, nullptr);
    ImGui::PopStyleColor();
}

struct ToolRow {
    bool favorite = false, edit = false, share = false, import = false, remove = false;
    std::string caption; // What the button under the controller does, or how the last share went.
};

constexpr float toolWidth = 44.f, toolHeight = 40.f, toolGap = 6.f, toolBreak = 14.f;

float routineToolsWidth(bool sharing)
{
    const int buttons = sharing ? 4 : 2;
    return buttons * toolWidth + (buttons - 1) * toolGap + toolBreak + toolWidth;
}

// Star, edit, share and import side by side, then the trash on its own. copied is 1 just after a share worked, -1 just
// after it failed. The caller scopes the ids to what the buttons act on.
ToolRow routineTools(MenuInteraction& menu, const Theme& theme, ImVec2 topRight, bool isFavorite, bool sharing, int copied,
                     training::TrashHold& hold, bool acceptHeld, const char* deleteId)
{
    ToolRow row;
    auto& draw = *ImGui::GetWindowDrawList();
    float x = topRight.x - routineToolsWidth(sharing);
    const auto tool = [&](const char* id, const char* name, const auto& paint) {
        ImGui::SetCursorScreenPos({x, topRight.y});
        const bool pressed = menu.button(id, {toolWidth, toolHeight});
        paint(ImVec2{x + toolWidth * .5f, topRight.y + toolHeight * .5f});
        if (menu.controller() && menu.focused(id)) row.caption = name;
        x += toolWidth + toolGap;
        return pressed;
    };
    const ImU32 ink = color(theme.text);
    row.favorite = tool("###favorite", isFavorite ? "Unfavorite" : "Favorite", [&](ImVec2 at) {
        paintStar(draw, {at.x, at.y + .5f}, isFavorite, isFavorite ? color(theme.accent) : ink);
    });
    row.edit = tool("###edit", "Edit", [&](ImVec2 at) { paintPencil(draw, at, 24.f, ink); });
    if (sharing) {
        row.share = tool("###share_code", "Share: copy a code", [&](ImVec2 at) {
            if (copied > 0) {
                const ImVec2 tick[]{{at.x - 8.f, at.y}, {at.x - 2.f, at.y + 6.f}, {at.x + 9.f, at.y - 6.f}};
                draw.AddPolyline(tick, 3, color(theme.accent), false, 2.6f);
            } else paintShare(draw, at, 22.f, ink);
        });
        row.import = tool("###import_code", "Import a code", [&](ImVec2 at) { paintDownload(draw, at, 22.f, ink); });
    }
    if (copied) row.caption = copied > 0 ? "Code copied" : "Could not copy. Try again.";

    // Delete takes a hold.
    x += toolBreak - toolGap;
    constexpr float holdSeconds = .6f;
    const int frame = ImGui::GetFrameCount();
    if (hold.frame != frame - 1 && hold.frame != frame) hold.id = 0;
    hold.frame = frame;
    ImGui::SetCursorScreenPos({x, topRight.y});
    const bool pressed = menu.button(deleteId, {toolWidth, toolHeight}, training::MenuSound::back);
    const ImGuiID id = ImGui::GetID(deleteId);
    const bool hovered = ImGui::IsItemHovered();
    const bool focused = menu.controller() && !menu.previousPopup && menu.focused(deleteId);
    const bool mouseDown = !menu.controller() && !menu.previousPopup && hovered && ImGui::IsItemActive() && ImGui::IsMouseDown(0);
    const bool down = mouseDown || (focused && acceptHeld);
    const bool started = down && (menu.controller() ? pressed : ImGui::IsItemActivated());
    const auto bin = ImGui::GetItemRectMin(), binEnd = ImGui::GetItemRectMax();
    const auto now = std::chrono::steady_clock::now();
    float fill = 0.f;
    if (started) {
        hold.id = id;
        hold.since = now;
    }
    if (hold.id == id) {
        if (down) {
            fill = std::min(1.f, std::chrono::duration<float>(now - hold.since).count() / holdSeconds);
            if (fill >= 1.f) {
                row.remove = true;
                hold.id = 0;
            }
        } else hold.id = 0;
    }
    const ImVec4 red = heatmapInk(theme, false);
    if (fill > 0.f) {
        // A plain dark face under the fill, so the pressed button color does not show through.
        const float rise = std::floor((binEnd.y - bin.y) * fill);
        draw.AddRectFilled(bin, binEnd, color(blend(theme.background, theme.panel, .5f)), boardRounding);
        draw.AddRectFilled({bin.x, binEnd.y - rise}, binEnd, color(blend(theme.background, red, .72f)),
                           boardRounding, fill >= .98f ? ImDrawCornerFlags_All : ImDrawCornerFlags_Bot);
        edgeOutline(draw, bin, binEnd, color(red), boardRounding);
    }
    paintTrash(draw, {(bin.x + binEnd.x) * .5f, (bin.y + binEnd.y) * .5f}, 23.f,
               color(fill > 0.f ? theme.text : hovered || focused ? red : theme.secondary));
    // Pressing without holding says why nothing happened.
    if (focused || mouseDown) row.caption = "Hold to delete";
    return row;
}
