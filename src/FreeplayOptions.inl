// Include in TrainingWindow.cpp's anonymous namespace after its menu helpers.
bool sessionLengthOptions(MenuInteraction& menu, const Theme& theme, HeadingFont headings,
                          int& minutes, float width, int& keyboardOwner)
{
    minutes = training::clampTimedMinutes(minutes);
    menuHeading("Session Length", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
    ImGui::PushID("timed_duration");
    const bool changed = menu.durationControl("##timed_duration", minutes,
                                            {std::min(198.f, width), ImGui::GetFrameHeight() + 3.f},
                                            0, keyboardOwner, training::minimumTimedMinutes,
                                            training::maximumTimedMinutes);
    ImGui::PopID();
    return changed;
}

bool renderFreeplayModeOptions(MenuInteraction& menu, const Theme& theme, HeadingFont headings,
                              training::freeplay::Options& options, float width, float labelColumn,
                              int& keyboardDuration)
{
    using namespace training::freeplay;
    bool changed = false;
    if (labelColumn > 0.f) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Mode");
        ImGui::SameLine(labelColumn);
    } else {
        menuHeading("Mode", 22.f / ImGui::GetFontSize(), theme.text, 0, headings);
    }
    int mode = static_cast<int>(options.mode);
    ImGui::PushID("mode");
    if (modeChoiceButtons(menu, training::playModeNames.data(), 2, mode, theme, width - labelColumn)) {
        options.mode = static_cast<Mode>(mode);
        changed = true;
    }
    ImGui::PopID();
    if (options.mode == Mode::timed) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Session Length");
        ImGui::SameLine(labelColumn > 0.f ? labelColumn : 126.f);
        changed |= menu.durationControl("##freeplay_duration", options.minutes,
                                        {std::min(198.f, ImGui::GetContentRegionAvail().x), ImGui::GetFrameHeight()},
                                        0, keyboardDuration, minimumMinutes, maximumMinutes);
    }
    return changed;
}

bool barrierOptions(MenuInteraction& menu, const Theme& theme, HeadingFont headings,
                    training::Difficulty& difficulty, training::MovingBarrierMode& movement,
                    training::Difficulty& lastDifficulty, training::MovingBarrierMode& lastMovement,
                    float width, float sectionSpace = 0.f, bool compact = false, bool movingBeside = false)
{
    using training::Difficulty;
    using training::MovingBarrierMode;
    bool changed = false;
    if (!training::goalTargetsInDrills && movement == MovingBarrierMode::target) {
        training::keepGoalSetting(difficulty, movement);
        changed = true;
    }
    const float left = ImGui::GetCursorPosX();
    // The switches stand taller than the heading line, so leave room or the column clips the first one's top.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.f);
    const float nameColumn = std::max(114.f, headings.width("Goal Barrier", 22.f) + 16.f);
    float indent = 0.f; // Moving and its choices sit slightly to the right of the barrier they belong to.
    float lineTop = 0.f;
    const auto heading = [&](const char* label) {
        lineTop = ImGui::GetCursorPosY();
        menuHeading(label, 22.f / ImGui::GetFontSize(), theme.text, 27.f, headings, true);
        switchBeside(left + indent + nameColumn);
    };
    const auto besideSwitch = [&] {
        ImGui::SameLine();
        ImGui::SetCursorPosY(lineTop);
    };
    if (difficulty != Difficulty::fullGoal) lastDifficulty = difficulty;
    // The barrier and the target share the difficulty below, so only one of the two can ever be on:
    // turning one on puts the other away. They sit side by side where the page is wide enough.
    const float second = left + nameColumn + switchWidth + 28.f;
    const float targetName = headings.width("Goal Target", 22.f) + 16.f;
    const bool beside = second + targetName + switchWidth <= left + width;
    bool enabled = training::barrierUp(difficulty, movement);
    heading("Goal Barrier");
    if (toggleSwitch(menu, "##goal_barrier", enabled, theme)) {
        difficulty = enabled ? lastDifficulty : Difficulty::fullGoal;
        movement = movement == MovingBarrierMode::target ? MovingBarrierMode::off : movement;
        changed = true;
    }
    if constexpr (training::goalTargetsInDrills) {
        if (beside) {
            ImGui::SameLine(second);
            ImGui::SetCursorPosY(lineTop);
            menuHeading("Goal Target", 22.f / ImGui::GetFontSize(), theme.text, 27.f, headings, true);
            switchBeside(second + targetName);
        } else {
            heading("Goal Target");
        }
        bool target = training::targetUp(difficulty, movement);
        if (toggleSwitch(menu, "##goal_target", target, theme)) {
            difficulty = target ? lastDifficulty : Difficulty::fullGoal;
            movement = target ? MovingBarrierMode::target : MovingBarrierMode::off;
            changed = true;
        }
    }
    if (difficulty == Difficulty::fullGoal) return changed;

    constexpr std::array strengths{"Easy", "Medium", "Hard"};
    int strength = static_cast<int>(difficulty);
    ImGui::PushID("goal_strength");
    // Where height is short, Moving shares the difficulty's line.
    const float movingName = headings.width("Moving", 22.f) + 10.f, movingWide = movingName + switchWidth;
    const bool movingOnRow = movingBeside && training::barrierUp(difficulty, movement);
    if (choiceButtons(menu, strengths.data(), static_cast<int>(strengths.size()), strength, theme,
                      movingOnRow ? width - movingWide - 14.f : width)) {
        difficulty = lastDifficulty = static_cast<Difficulty>(strength);
        changed = true;
    }
    ImGui::PopID();
    if (!training::barrierUp(difficulty, movement)) return changed;

    // No divider between these two: Moving is part of the barrier.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + sectionSpace * .40f);
    bool moving = movement != MovingBarrierMode::off;
    if (moving) lastMovement = movement;
    if (movingOnRow) {
        const float rowHeight = ImGui::GetItemRectSize().y;
        ImGui::SameLine(left + width - movingWide);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::floor((rowHeight - 27.f) * .5f));
        menuHeading("Moving", 22.f / ImGui::GetFontSize(), theme.text, 27.f, headings, true);
        switchBeside(left + width - switchWidth);
    } else {
        indent = 18.f;
        ImGui::SetCursorPosX(left + indent);
        heading("Moving");
    }
    if (toggleSwitch(menu, "##moving_barrier", moving, theme)) {
        movement = moving ? lastMovement : MovingBarrierMode::off;
        changed = true;
    }
    if (moving) {
        int choice = movement == MovingBarrierMode::realisticKeeper ? 1 : 0;
        ImGui::PushID("moving_kind");
        const auto& names = training::movingBarrierNames;
        const auto& style = ImGui::GetStyle();
        const float inlineWidth = width - indent - nameColumn - switchWidth - style.ItemSpacing.x;
        const float choicesNeeded = ImGui::CalcTextSize(names[1]).x + ImGui::CalcTextSize(names[2]).x
            + 4.f * style.FramePadding.x + style.ItemSpacing.x;
        const bool inlineChoices = !movingOnRow && compact && inlineWidth >= choicesNeeded;
        if (inlineChoices) besideSwitch();
        else ImGui::SetCursorPosX(left + indent);
        if (choiceButtons(menu, names.data() + 1, 2, choice, theme, inlineChoices ? inlineWidth : width - indent)) {
            movement = lastMovement = choice == 1 ? MovingBarrierMode::realisticKeeper : MovingBarrierMode::movingOpening;
            changed = true;
        }
        ImGui::PopID();
    }
    return changed;
}

void barrierPreview(const Theme& theme, training::Difficulty difficulty, training::MovingBarrierMode movement,
                    int blockerColor, float width, float maxHeight = FLT_MAX,
                    std::span<const training::GoalHitPoint> hits = {},
                    std::optional<training::GoalHitPoint> filter = std::nullopt, bool previousRun = false,
                    float minimumPreviewWidth = 220.f, const training::CustomColor& customColor = {})
{
    using training::Difficulty;
    using training::MovingBarrierMode;
    const float time = static_cast<float>(std::fmod(ImGui::GetTime(), 600.0));
    constexpr std::size_t previewShot = 4; // Shared centered example.
    constexpr int previewTier = 2;
    if (training::targetUp(difficulty, movement)) {
        const auto spot = training::goalTargetEdgeSpot(difficulty, .25f, true); // An example, by a top corner.
        goalPreview(theme, training::goalMouth, nullptr, blockerColor, width, true, hits, filter,
                    previousRun ? "Previous run" : "Last", maxHeight, minimumPreviewWidth, false, customColor, spot);
        return;
    }
    training::Polygon keeper;
    if (difficulty != Difficulty::fullGoal && movement == MovingBarrierMode::realisticKeeper)
        keeper = training::keeperBlockerPolygon(difficulty, time);
    const auto opening = movement == MovingBarrierMode::movingOpening
        ? training::movingTargetOpening(difficulty, previewShot, false, previewTier, 0.f, time)
        : training::targetOpening(keeper.empty() ? difficulty : Difficulty::fullGoal, previewShot, false, previewTier);
    goalPreview(theme, opening, keeper.empty() ? nullptr : &keeper, blockerColor, width, true,
                hits, filter, previousRun ? "Previous run" : "Last", maxHeight, minimumPreviewWidth, false, customColor);
}

// Stars or unstars a map. Rings keeps favorites of its own, apart from Freeplay's and Bot Matches'.
template<class Settings>
bool toggleArenaFavorite(Settings& settings, bool rings, std::vector<std::string>& pendingPins, const std::string& id)
{
    auto& favorites = rings ? settings.ringsFavoriteArenas : settings.favoriteArenas;
    if (std::erase(favorites, id)) {
        std::erase(pendingPins, id);
        if (favorites.empty()) {
            if (rings) settings.ringsRandomFavorite = false;
            else settings.freeplayRandomFavorite = settings.botMatchRandomFavorite = false;
        }
        return true;
    }
    if (favorites.size() >= 512) return false;
    favorites.push_back(id);
    pendingPins.push_back(id);
    return true;
}

// Square switches between a mode page's two sides, so its badge sits on the line between them.
void sideSwitchBadge(MenuInteraction& menu, const Theme& theme, ImVec2 middle)
{
    if (!menu.controller()) return;
    // Nothing is painted over the line: the panel behind it shades, so any patch shows as black bars.
    auto& lines = *ImGui::GetWindowDrawList();
    buttonGlyph(lines, middle, 13, theme, menu.playStation(), nullptr, menu.buttonIcon(13));
}

// The map a mode plays on. Freeplay and Rings share the picker; each has its own pick, favorites and filter.
struct ArenaChoice {
    std::string& id;
    bool& random; // Random Favorite.
    const std::vector<std::string>& recent;
    bool needsGoals = false; // Bot Matches: no Knockout maps, which have none, and the standard maps stay first.
    bool rings = false;      // Rings' favorites and filter rather than Freeplay's.
};

template<class Arena, class Settings, class Texture>
bool renderArenaPicker(MenuInteraction& menu, const Theme& theme, HeadingFont headings,
                       const std::vector<Arena>* arenas, Settings& settings, ArenaChoice choice, char (&search)[96],
                       bool& filtersOpen, bool& favoritesOnly, std::vector<std::string>& pendingPins,
                       const Arena*& favoriteTarget, bool resetScroll, float width, float height, Texture arenaTexture)
{
    bool changed = false;
    auto& favorites = choice.rings ? settings.ringsFavoriteArenas : settings.favoriteArenas;
    auto& filter = choice.rings ? settings.ringsMaps : settings.freeplayMaps;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const auto headerY = ImGui::GetCursorScreenPos().y;
    const float filterSize = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(width - filterSize - gap);
    ImGui::InputTextWithHint("##arena_search", "Search maps", search, sizeof(search));
    ImGui::SameLine();
    filterToggle(menu, theme, "##arena_filters", filtersOpen, !filter.standard || !filter.special, filterSize);
    menu.markMapEntry(); // Used when no map matches. A visible map takes over below.
    auto& header = *ImGui::GetWindowDrawList();
    if (filtersOpen) {
        const auto row = ImGui::GetCursorScreenPos();
        constexpr float rowHeight = 41.f;
        constexpr float padding = 8.f;
        const ImVec2 end{row.x + width, row.y + rowHeight};
        controlFrame(header, row, end, tinted(theme, .12f), theme, 8.f);
        const float boxWidth = std::floor((width - 2.f * padding) * .5f), boxTop = row.y + 4.f;
        const float boxLeft = row.x + padding;
        changed |= checkBox(menu, theme, "Standard", filter.standard,
                            {{boxLeft, boxTop}, {boxLeft + boxWidth - 4.f, end.y - 4.f}});
        changed |= checkBox(menu, theme, "Special", filter.special,
                            {{boxLeft + boxWidth + 4.f, boxTop}, {end.x - padding, end.y - 4.f}});
        ImGui::SetCursorScreenPos({row.x, end.y + ImGui::GetStyle().ItemSpacing.y});
    }
    constexpr std::array tabs{"All Maps", "Favorites"};
    int selectedTab = favoritesOnly ? 1 : 0;
    const float tabLeft = ImGui::GetCursorScreenPos().x;
    const bool tabPressed = choiceButtons(menu, tabs.data(), 2, selectedTab, theme, width);
    // L2 and R2 belong to the map side of the page, which Square reaches.
    if (!menu.previousPopup && !ImGui::GetIO().WantTextInput && menu.focusInColumn(2)) {
        if (menu.input(training::menuAllArenas)) selectedTab = 0;
        if (menu.input(training::menuFavoriteArenas)) selectedTab = 1;
    }
    const bool tabChanged = tabPressed || favoritesOnly != (selectedTab == 1);
    favoritesOnly = selectedTab == 1;
    if (menu.controller()) {
        const auto end = ImGui::GetItemRectMax();
        const float mid = (end.y + ImGui::GetItemRectMin().y) * .5f;
        buttonGlyph(header, {tabLeft + 18.f, mid}, 15, theme, menu.playStation(), nullptr, menu.buttonIcon(15));
        buttonGlyph(header, {end.x - 18.f, mid}, 16, theme, menu.playStation(), nullptr, menu.buttonIcon(16));
    }

    if (!arenas) {
        ImGui::TextDisabled("Waiting for Rocket League's arena catalog.");
        return changed;
    }
    const auto lower = [](std::string value) {
        for (char& ch : value)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return value;
    };
    const auto query = lower(search);
    const auto favorite = [&](const Arena& arena) {
        return std::ranges::find(favorites, arena.id) != favorites.end();
    };
    std::unordered_map<std::string, std::size_t> recency;
    for (std::size_t i = 0; i < choice.recent.size(); ++i) recency.emplace(lower(choice.recent[i]), i);
    const auto sortKey = [&](const Arena& arena) {
        const auto recent = recency.find(lower(arena.id));
        const bool pinned = favorite(arena) && (favoritesOnly || std::ranges::find(pendingPins, arena.id) == pendingPins.end());
        // The special maps lead the list, except where a match needs a standard one.
        const bool later = !choice.needsGoals && arena.regular;
        return std::tuple{later, !pinned, recent == recency.end() ? recency.size() : recent->second};
    };
    std::vector<const Arena*> visible;
    bool hasEligibleFavorite = false;
    for (const auto& arena : *arenas) {
        if (!filter.shows(arena.regular) || (choice.needsGoals && arena.goalless)) continue;
        const bool starred = favorite(arena);
        hasEligibleFavorite |= starred;
        if ((!favoritesOnly || starred) && lower(arena.name).find(query) != std::string::npos)
            visible.push_back(&arena);
    }
    const auto selectArena = [&](const Arena& arena) {
        if (choice.random || _stricmp(choice.id.c_str(), arena.id.c_str()) != 0)
            pendingPins.clear();
        choice.random = false;
        choice.id = arena.id;
        changed = true;
    };
    std::ranges::stable_sort(visible, [&](const Arena* left, const Arena* right) {
        return sortKey(*left) < sortKey(*right);
    });

    const float gridHeight = std::max(70.f, height - ImGui::GetCursorScreenPos().y + headerY - 6.f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::BeginChild("##arena_grid", {width, gridHeight});
    ImGui::PopStyleColor();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, 8.f});
    const float scrollOffset = menu.scrollSide(2);
    if (tabChanged || changed || resetScroll) ImGui::SetScrollY(0.f);
    if (visible.empty()) ImGui::TextDisabled(favoritesOnly && query.empty() && filter.standard && filter.special
        ? "Star a map to add it here." : "No maps match your filters.");
    constexpr int columns = 2;
    const float scrollbarGutter = ImGui::GetCurrentWindow()->ScrollbarY ? 0.f : ImGui::GetStyle().ScrollbarSize;
    const float tileWidth = std::floor((ImGui::GetContentRegionAvail().x - scrollbarGutter - (columns - 1) * gap) / columns);
    const float photoHeight = std::floor(tileWidth * .40f);
    const float photoInset = (1.f - photoHeight * 2.f / tileWidth) * .5f;
    constexpr float nameSize = 17.f;
    const float rounding = cornerRounding(theme, 8.f);
    const float tileHeight = photoHeight + 2.f * nameSize + 6.f;
    const auto paintTile = [&](ImDrawList& draw, ImVec2 start, ImVec2 end, bool highlighted) {
        fillGradient(draw, start, end, cardTint(theme, highlighted ? .27f : .15f),
                     blend(theme.panel, theme.background, .22f), rounding);
        fillGradient(draw, {start.x, start.y + photoHeight}, end,
                     tinted(theme, highlighted ? .12f : .025f),
                     blend(theme.panel, theme.background, .40f), rounding, ImDrawCornerFlags_Bot);
    };
    const auto paintName = [&](ImDrawList& draw, const char* name, ImVec2 start, ImVec2 end) {
        const auto* font = headings.nearest(nameSize);
        if (font) draw.PushTextureID(headings.atlas->TexID);
        draw.PushClipRect(start, end, true);
        draw.AddText(font ? font : ImGui::GetFont(), nameSize, {start.x + 9.f, start.y + 5.f},
                     color(theme.text), name, nullptr, tileWidth - 18.f);
        draw.PopClipRect();
        if (font) draw.PopTextureID();
    };
    unsigned tile = 0;
    if (favoritesOnly) {
        const auto origin = ImGui::GetCursorScreenPos();
        const ImVec2 end{origin.x + tileWidth, origin.y + tileHeight};
        if (hasEligibleFavorite && menu.region("##random_favorite", {origin, end})) {
            if (!choice.random) pendingPins.clear();
            choice.random = true;
            changed = true;
        }
        auto& draw = *ImGui::GetWindowDrawList();
        const bool hovered = hasEligibleFavorite && ImRect{origin, end}.Contains(ImGui::GetIO().MousePos)
            && ImGui::IsWindowHovered();
        paintTile(draw, origin, end, hovered || choice.random);
        outlineGradient(draw, origin, end, theme, rounding);
        constexpr float stroke = 3.f;
        const float x = origin.x + tileWidth * .5f, y = origin.y + photoHeight * .5f;
        const auto ink = color(hasEligibleFavorite ? theme.accent : theme.secondary);
        draw.AddBezierCurve({x - 20.f, y + 12.f}, {x - 5.f, y + 12.f}, {x, y - 12.f}, {x + 15.f, y - 12.f}, ink, stroke);
        draw.AddBezierCurve({x - 20.f, y - 12.f}, {x - 13.f, y - 12.f}, {x - 10.f, y - 10.f}, {x - 6.f, y - 5.f}, ink, stroke);
        draw.AddBezierCurve({x + 3.f, y + 5.f}, {x + 7.f, y + 10.f}, {x + 9.f, y + 12.f}, {x + 15.f, y + 12.f}, ink, stroke);
        for (const float offset : {-12.f, 12.f})
            draw.AddTriangleFilled({x + 12.f, y + offset - 6.f}, {x + 21.f, y + offset}, {x + 12.f, y + offset + 6.f}, ink);
        paintName(draw, "Random Favorite", {origin.x, origin.y + photoHeight}, end);
        if (hasEligibleFavorite) {
            if (choice.random)
                edgeOutline(draw, origin, end, color(theme.accent), rounding);
            menu.paintFocus(ImGui::GetID("##random_favorite"), origin, end);
        }
        ImGui::Dummy({tileWidth, tileHeight});
        ++tile;
    }
    for (const auto* arena : visible) {
        if (tile++ % columns) ImGui::SameLine();
        ImGui::PushID(arena->id.c_str());
        const auto origin = ImGui::GetCursorScreenPos();
        const ImVec2 end{origin.x + tileWidth, origin.y + tileHeight};
        const ImRect card{origin, end};
        const ImRect star{{end.x - 31.f, origin.y + 3.f}, {end.x - 3.f, origin.y + 31.f}};
        const bool selected = !choice.random && _stricmp(choice.id.c_str(), arena->id.c_str()) == 0;
        const bool starred = favorite(*arena);
        const bool hovered = card.Contains(ImGui::GetIO().MousePos) && ImGui::IsWindowHovered();
        const bool starHovered = hovered && !menu.controller() && star.Contains(ImGui::GetIO().MousePos);
        const bool starClicked = !menu.controller() && menu.region("##arena_star", star, false);
        const bool cardClicked = starHovered
            ? menu.track(ImGui::GetID("##select"), origin, end)
            : menu.region("##select", card);
        menu.markArenaCard();
        if (cardClicked && !starClicked) selectArena(*arena);
        if (menu.favoriteTarget("##select", hovered) && ImGui::IsRectVisible(origin, end))
            favoriteTarget = arena;
        if (starClicked) changed |= toggleArenaFavorite(settings, choice.rings, pendingPins, arena->id);
        if (ImGui::IsRectVisible(origin, end)) {
            auto& draw = *ImGui::GetWindowDrawList();
            paintTile(draw, origin, end, selected || hovered);
            const ImVec2 photoEnd{end.x, origin.y + photoHeight};
            if (auto texture = arenaTexture(arena->id)) {
                draw.AddImageRounded(texture, origin, photoEnd, {0, photoInset}, {1, 1.f - photoInset},
                                     IM_COL32_WHITE, rounding, ImDrawCornerFlags_Top);
            } else {
                const ImVec2 center{origin.x + tileWidth * .5f, origin.y + photoHeight * .5f};
                const ImU32 ink = color(theme.secondary);
                draw.AddRect({center.x - 18.f, center.y - 12.f}, {center.x + 18.f, center.y + 12.f}, ink, 4.f);
                draw.AddLine({center.x, center.y - 12.f}, {center.x, center.y + 12.f}, ink);
                draw.AddCircle(center, 4.f, ink, 16);
            }
            const bool filled = favorite(*arena) || starHovered;
            paintStar(draw, star.GetCenter(), filled, filled ? color(theme.accent) : IM_COL32_WHITE);
            outlineGradient(draw, origin, end, theme, rounding);
            paintName(draw, arena->name.c_str(), {origin.x, photoEnd.y}, end);
            if (selected) edgeOutline(draw, origin, end, color(theme.accent), rounding);
            menu.paintFocus(ImGui::GetID("##select"), origin, end);
        }
        ImGui::Dummy({tileWidth, tileHeight});
        ImGui::PopID();
    }
    menu.anchorScrolledFocus(tabChanged || resetScroll ? 0.f : scrollOffset, false, true);
    ImGui::PopStyleVar();
    ImGui::EndChild();
    return changed;
}

struct PracticeColumns {
    bool wide;
    float controls, preview, spacing;
    static constexpr float gap = 40.f;
    // The board style names each setting in a column of its own, so its controls get the wider side.
    static constexpr float labelColumn = 122.f;

    explicit PracticeColumns(float menuHeight)
    {
        // Reserve the same gutter whether the current options need to scroll or fit.
        const auto* child = ImGui::GetCurrentWindow();
        const float gutter = child->ScrollbarY ? 0.f : ImGui::GetStyle().ScrollbarSize;
        const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - gutter);
        wide = width >= 700.f;
        controls = wide ? std::max(320.f, width * .38f) : std::min(460.f, width);
        if (training::board::enabled && wide)
            // The settings take about 55% of the page, more where they would no longer fit on one row each.
            controls = width - std::clamp(std::min(width * .40f, width - 625.f), 300.f, 520.f) - gap;
        preview = wide ? width - controls - gap : width;
        spacing = wide ? std::clamp((menuHeight - 680.f) * .15f, 0.f, 22.f) : 0.f;
    }

    float previewHeight() const
    {
        return wide ? ImGui::GetCurrentWindow()->InnerRect.Max.y - ImGui::GetCursorScreenPos().y
                         - ImGui::GetScrollY() - ImGui::GetStyle().WindowPadding.y
                    : FLT_MAX;
    }
};
