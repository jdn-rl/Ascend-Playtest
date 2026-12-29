// Switches, pickers, button glyphs, bindings and combo boxes. Included by TrainingWindow.cpp.

void headingWithIcon(const char* text, float scale, void* texture, float iconSize, const Theme& theme,
                     HeadingFont headings, std::optional<training::Exercise> exercise = {}, bool brandLogo = false)
{
    if (texture) {
        auto& draw = *ImGui::GetWindowDrawList();
        const auto artwork = ImGui::GetCursorScreenPos();
        if (brandLogo) {
            const float width = iconSize * brandLogoAspect;
            draw.AddImage(texture, artwork, {artwork.x + width, artwork.y + iconSize},
                          {0, 0}, {1, 1}, color(theme.accent));
            ImGui::Dummy({width, iconSize});
        } else {
            paintIconGlow(draw, artwork, iconSize, theme, iconGlow(texture));
            paintIcon(draw, texture, artwork, iconSize, theme);
            if (exercise == training::Exercise::doubleTaps) paintBackboardMesh(draw, artwork, iconSize, theme);
            ImGui::Dummy({iconSize, iconSize});
        }
        ImGui::SameLine(0, 9);
    }
    menuHeading(text, scale, theme.text, iconSize, headings, true);
}

// A small window, for the settings of the menu itself. It is drawn with lines, so its glow is a few soft plates of the same shape.
void menuWindowIcon(const Theme& theme, float size)
{
    const auto at = ImGui::GetCursorScreenPos();
    auto& draw = *ImGui::GetWindowDrawList();
    auto plate = theme.accent;
    plate.w = .016f;
    for (float spread = 8.f; spread > 0.f; spread -= 1.f)
        draw.AddRectFilled({at.x + 2 - spread, at.y + 4 - spread}, {at.x + 25 + spread, at.y + 23 + spread}, color(plate), 3.f + spread);
    const auto ink = color(theme.accent);
    draw.AddRect({at.x + 2, at.y + 4}, {at.x + 25, at.y + 23}, ink, 3, ImDrawCornerFlags_All, 2);
    draw.AddLine({at.x + 2, at.y + 10}, {at.x + 25, at.y + 10}, ink, 2);
    draw.AddLine({at.x + 7, at.y + 15}, {at.x + 19, at.y + 15}, ink, 2);
    draw.AddLine({at.x + 7, at.y + 19}, {at.x + 15, at.y + 19}, ink, 2);
    ImGui::Dummy({size, size});
}

constexpr float switchWidth = training::board::enabled ? 76.f : 68.f;
constexpr float switchHeight = training::board::enabled ? 30.f : 27.f;

// Continues the heading just drawn, with a switch centered on its line.
void switchBeside(float x)
{
    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    ImGui::SameLine();
    ImGui::SetCursorPosX(x);
    ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x, std::floor((min.y + max.y - switchHeight) * .5f)});
}

bool toggleSwitch(MenuInteraction& menu, const char* id, bool& enabled, const Theme& theme)
{
    constexpr float height = switchHeight;
    const auto pos = ImGui::GetCursorScreenPos();
    const bool wasEnabled = enabled;
    const bool pressed = menu.invisible(id, {switchWidth, height}, true, false);
    if (pressed) enabled = !enabled;
    const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    const auto fill = tinted(theme, (enabled ? theme.selection : .09f) + (hovered ? .09f : 0));
    auto& draw = *ImGui::GetWindowDrawList();
    const ImVec2 end{pos.x + switchWidth, pos.y + height};
    const float center = pos.x + (enabled ? switchWidth - height * .5f : height * .5f);
    const float textX = pos.x + (enabled ? 10 : 31);
    if (theme.board) {
        const float position = approachMenuValue(ImGui::GetID(id) ^ 0x1aef5ba9u, enabled ? 1.f : 0.f,
                                                wasEnabled ? 1.f : 0.f, .12f, menu.animate());
        const float travel = position * position * (3.f - 2.f * position);
        const float knobX = pos.x + height * .5f + (switchWidth - height) * travel;
        const auto ink = selectedInk(theme);
        const auto onFill = theme.festive ? blend(secondAccent(theme), ImVec4{1, 1, 1, 1}, hovered ? .13f : 0.f)
                                          : tinted(theme, hovered ? 1.09f : 1.f);
        draw.AddRectFilled(pos, end, color(enabled ? onFill : tinted(theme, hovered ? .2f : .08f)), height * .5f);
        if (!enabled) draw.AddRect(pos, end, color(uiColor(training::board::rgb(109, 112, 117))), height * .5f,
                                   ImDrawCornerFlags_All, 2.f);
        draw.AddCircleFilled({knobX, pos.y + height * .5f}, 10, color(enabled ? ink : theme.secondary), 24);
        auto labelInk = enabled ? ink : theme.secondary;
        labelInk.w *= std::clamp(((enabled ? travel : 1.f - travel) - .7f) / .3f, 0.f, 1.f);
        draw.AddText({pos.x + (enabled ? 14.f : 36.f), pos.y + (height - ImGui::GetTextLineHeight()) * .5f
                         - capitalDrop(*ImGui::GetFont(), ImGui::GetFontSize())},
                     color(labelInk), enabled ? "On" : "Off");
        menu.paintFocus(id, menu.popupControls, height * .5f);
        return pressed;
    } else {
        draw.AddRectFilled(pos, end, color(fill), height * .5f);
        draw.AddRect(pos, end, color(tinted(theme, enabled || hovered ? .72f : .35f)), height * .5f);
        draw.AddCircleFilled({center, pos.y + height * .5f}, 8, color(enabled ? theme.text : theme.secondary), 20);
        draw.AddText({textX, pos.y + (height - ImGui::GetTextLineHeight()) * .5f}, color(theme.text), enabled ? "On" : "Off");
    }
    menu.paintFocus(id, menu.popupControls, height * .5f);
    return pressed;
}

// A labelled box that is ticked or not. All of `area` is its target.
bool checkBox(MenuInteraction& menu, const Theme& theme, const char* label, bool& checked, ImRect area)
{
    const bool pressed = menu.region(label, area);
    if (pressed) checked = !checked;
    const bool hovered = ImGui::IsItemHovered();
    auto& draw = *ImGui::GetWindowDrawList();
    constexpr float side = 20.f;
    const float middle = (area.Min.y + area.Max.y) * .5f;
    const ImVec2 min{area.Min.x + 6.f, std::floor(middle - side * .5f)}, max{min.x + side, min.y + side};
    if (checked) {
        draw.AddRectFilled(min, max, color(tinted(theme, hovered ? 1.09f : 1.f)), 5.f);
        ImGui::RenderCheckMark({min.x + 4.f, min.y + 4.f}, color(selectedInk(theme)), side - 8.f);
    } else {
        draw.AddRect(min, max, color(hovered ? theme.text : theme.secondary), 5.f, ImDrawCornerFlags_All, 2.f);
    }
    draw.AddText({max.x + 10.f, std::floor(middle - ImGui::GetTextLineHeight() * .5f)
                      - capitalDrop(*ImGui::GetFont(), ImGui::GetFontSize())},
                 color(checked ? theme.text : theme.secondary), label);
    menu.paintFocus(ImGui::GetID(label), area.Min, area.Max, false, 8.f);
    return pressed;
}

bool settingSwitch(MenuInteraction& menu, const char* label, bool& enabled, const Theme& theme, float widthLimit = 344)
{
    const float width = std::min(widthLimit, ImGui::GetContentRegionAvail().x);
    const float labelWidth = ImGui::CalcTextSize(label).x, left = ImGui::GetCursorPosX();
    menuHeading(label, 1.f, theme.text, switchHeight, {}, true);
    switchBeside(left + std::max(labelWidth + 8.f, width - switchWidth));
    return toggleSwitch(menu, label, enabled, theme);
}

// The Shot Rotation dropdown. Closed, every shot plays; opening it starts with no setup picked, so it is open
// exactly while there is a filter. It offers only the setups in `available`, the ones this difficulty has.
bool aerialSetupPicker(MenuInteraction& menu, const Theme& theme, int& mask, int available, float width)
{
    const int before = mask;
    // Short menu labels in aerialSetupIds order. The HUD keeps the full setup names.
    constexpr std::array labels{"Mid-wall", "Ground to air", "Far ground to air", "Cross-map sidewall",
                                "Own-corner crossmap", "Own-backwall roll-up", "Airborne pickup", "Corner"};
    static_assert(labels.size() == training::aerialSetupIds.size());
    constexpr float gap = 6.f;
    const float rowHeight = std::max(36.f, ImGui::GetFrameHeight() - 4.f);
    auto& draw = *ImGui::GetWindowDrawList();
    const auto count = [](int bits) { return std::popcount(static_cast<unsigned>(bits)); };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    if (menu.button("###aerial_rotation", {width, rowHeight}))
        mask = mask == 0 ? training::noAerialSetups : 0;
    const bool open = mask != 0;
    {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float midY = (min.y + max.y) * .5f;
        const float textY = midY - ImGui::GetTextLineHeight() * .5f;
        const std::string summary = !open ? "All shots" : (mask & available) == 0 ? "None selected"
            : std::to_string(count(mask & available)) + " of " + std::to_string(count(available)) + " selected";
        draw.AddText({min.x + 12.f, textY}, color(theme.text), "Shot Rotation");
        draw.AddText({max.x - 38.f - ImGui::CalcTextSize(summary.c_str()).x, textY}, color(theme.secondary), summary.c_str());
        const float x = std::floor(max.x - 21.f), y = std::floor(midY), dip = open ? -2.5f : 2.5f;
        const std::array chevron{ImVec2{x - 5.f, y - dip}, ImVec2{x, y + dip}, ImVec2{x + 5.f, y - dip}};
        draw.AddPolyline(chevron.data(), static_cast<int>(chevron.size()), color(theme.text), false, 2.f);
    }
    if (open) {
        float labelWidth = 0;
        for (const char* label : labels) labelWidth = std::max(labelWidth, ImGui::CalcTextSize(label).x);
        const float half = std::floor((width - gap) * .5f);
        const bool twoColumns = half >= labelWidth + 52.f;
        int shown = 0;
        for (int i = 0; i < training::aerialSetupCount; ++i) {
            if ((available & (1 << i)) == 0) continue;
            const bool right = shown++ % 2 == 1 && twoColumns;
            if (right) ImGui::SameLine();
            const float tileWidth = twoColumns ? (right ? width - half - gap : half) : width;
            const bool selected = (mask & (1 << i)) != 0;
            if (selected) {
                const auto fill = blend(ImGui::GetStyleColorVec4(ImGuiCol_Button), theme.accent, .18f);
                ImGui::PushStyleColor(ImGuiCol_Button, fill);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(fill, theme.accent, .15f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(fill, theme.accent, .25f));
            }
            const std::string id = "###aerial_setup_" + std::string(training::aerialSetupIds[i]);
            const bool pressed = menu.button(id.c_str(), {tileWidth, rowHeight});
            if (selected) ImGui::PopStyleColor(3);
            // A setup picked at another difficulty drops out on the next pick here.
            if (pressed) mask = training::toggleAerialSetup(mask & available, i);
            const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
            const float midY = (min.y + max.y) * .5f;
            const float textY = midY - ImGui::GetTextLineHeight() * .5f;
            const ImVec2 mark{std::floor(max.x - 21.f), std::floor(midY)};
            draw.PushClipRect(min, max, true);
            draw.AddText({min.x + 12.f, textY}, color(selected ? theme.text : theme.secondary), labels[i]);
            if (selected != pressed) {
                // One joined line, so the two strokes of the tick meet cleanly.
                const std::array tick{ImVec2{mark.x - 6.f, mark.y}, ImVec2{mark.x - 2.f, mark.y + 4.f},
                                      ImVec2{mark.x + 6.f, mark.y - 4.f}};
                draw.AddPolyline(tick.data(), static_cast<int>(tick.size()), color(theme.accent), false, 2.f);
            } else {
                draw.AddRect({mark.x - 6.f, mark.y - 6.f}, {mark.x + 6.f, mark.y + 6.f},
                             color(theme.secondary), 2.f);
            }
            draw.PopClipRect();
        }
    }
    ImGui::PopStyleVar();
    return mask != before;
}

bool chooseHudCorner(MenuInteraction& menu, training::HudCorner& corner, const Theme& theme)
{
    auto& draw = *ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetCursorScreenPos();
    const float width = std::min(206.f, ImGui::GetContentRegionAvail().x);
    constexpr float height = 98;
    constexpr float inset = 8;
    const ImVec2 item{std::min(64.f, (width - 3 * inset) * .5f), 36};
    const ImVec2 areaEnd{origin.x + width, origin.y + height};
    fillGradient(draw, origin, areaEnd, blend(theme.background, theme.panel, .73f),
                 blend(theme.background, theme.panel, .37f), 12.f);
    outlineGradient(draw, origin, areaEnd, theme, 12.f);
    bool changed = false;
    for (std::size_t i = 0; i < training::hudCornerNames.size(); ++i) {
        const auto choice = static_cast<training::HudCorner>(i);
        const bool right = training::hudOnRight(choice);
        const bool bottom = training::hudOnBottom(choice);
        const ImVec2 pos{origin.x + (right ? width - item.x - inset : inset),
                         origin.y + (bottom ? height - item.y - inset : inset)};
        ImGui::SetCursorScreenPos(pos);
        if (menu.invisible(training::hudCornerNames[i], item) && corner != choice) {
            corner = choice;
            changed = true;
        }
        const bool hovered = !menu.controller() && ImGui::IsItemHovered();
        const bool selected = corner == choice;
        const ImVec2 end{pos.x + item.x, pos.y + item.y};
        const auto fill = tinted(theme, selected ? theme.selection : (hovered ? .22f : .08f));
        const float rounding = cornerRounding(theme, 7.f);
        if (selected) {
            draw.AddRectFilled(pos, end, color(fill), rounding);
            if (!theme.board) draw.AddRect(pos, end, color(tinted(theme, .89f)), rounding);
        } else {
            fillGradient(draw, pos, end, fill, blend(fill, theme.background, .28f), 7.f);
            outlineGradient(draw, pos, end, theme, 7.f);
        }
        if (hovered) edgeOutline(draw, pos, end, color(theme.accent), rounding);
        menu.paintFocus(training::hudCornerNames[i], false, rounding);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({width, height});
    return changed;
}

void centeredLabel(ImDrawList& draw, ImVec2 center, const char* label, ImVec4 tint, float scale = 1.f)
{
    const auto extent = ImGui::CalcTextSize(label);
    draw.AddText(ImGui::GetFont(), ImGui::GetFontSize() * scale,
                 {center.x - extent.x * scale * .5f, center.y - extent.y * scale * .5f}, color(tint), label);
}

void buttonGlyph(ImDrawList& draw, ImVec2 center, int button, const Theme& theme, bool playStation,
                 ImTextureID stickIcon, ImTextureID playStationIcon)
{
    // Every controller button sits on the same dark, never a light plate.
    const ImU32 padBacking = training::board::enabled ? IM_COL32(34, 36, 40, 255) : IM_COL32(15, 19, 32, 255);
    const auto ink = color(theme.text);
    const auto symbol = training::controllerButtons.at(button);
    if (button >= 5 && button <= 8) {
        if (playStationIcon)
            draw.AddImage(playStationIcon, {center.x - 19.f, center.y - 19.f}, {center.x + 19.f, center.y + 19.f});
        return;
    }
    if (playStation && playStationIcon) {
        if (button >= 11 && button <= 14)
            draw.AddCircleFilled(center, 10.f, padBacking, 48);
        draw.AddImage(playStationIcon, {center.x - 14, center.y - 14}, {center.x + 14, center.y + 14});
        return;
    }
    if (playStation && button >= 11 && button <= 14) {
        const auto point = [=](float x, float y) { return ImVec2{center.x + x, center.y + y}; };
        draw.AddCircleFilled(center, 10.f, padBacking, 48);
        draw.AddCircle(center, 10, ink, 24, 1.2f);
        if (button == 11) {
            draw.AddLine(point(-4,-4), point(4,4), ink, 1.5f);
            draw.AddLine(point(-4,4), point(4,-4), ink, 1.5f);
        } else if (button == 12) {
            draw.AddCircle(center, 5, ink, 20, 1.5f);
        } else if (button == 13) {
            draw.AddRect(point(-4.5f,-4.5f), point(4.5f,4.5f), ink, 0, ImDrawCornerFlags_All, 1.5f);
        } else {
            draw.AddTriangle(point(0,-5.5f), point(5,4), point(-5,4), ink, 1.5f);
        }
    } else if (button == 9 || button == 10) {
        draw.AddRect({center.x - 13, center.y - 8}, {center.x + 13, center.y + 8}, ink, 3,
                     ImDrawCornerFlags_All, 1.2f);
        centeredLabel(draw, center, playStation ? (button == 9 ? "L1" : "R1") : symbol, theme.text, .74f);
    } else if (button == 1) {
        draw.AddRect({center.x - 4, center.y - 6}, {center.x + 7, center.y + 2}, ink, 1.5f);
        draw.AddRectFilled({center.x - 7, center.y - 2}, {center.x + 4, center.y + 6}, ink, 1.5f);
    } else if (button == 2) {
        for (float y : {-4.f, 0.f, 4.f}) {
            draw.AddLine({center.x - 6, center.y + y}, {center.x + 6, center.y + y}, ink, 1.6f);
        }
    } else if (button >= 5 && button <= 8) {
        draw.AddRectFilled({center.x - 3.4f, center.y - 10}, {center.x + 3.4f, center.y + 10}, ink, 2);
        draw.AddRectFilled({center.x - 10, center.y - 3.4f}, {center.x + 10, center.y + 3.4f}, ink, 2);
        const ImVec2 offsets[]{{0, -7}, {0, 7}, {-7, 0}, {7, 0}};
        const auto offset = offsets[button - 5];
        draw.AddCircleFilled({center.x + offset.x, center.y + offset.y}, 2.8f, color(theme.accent), 16);
    } else if (button == 3 || button == 4) {
        if (stickIcon) {
            draw.AddImage(stickIcon, {center.x - 13, center.y - 13}, {center.x + 13, center.y + 13},
                          {0, 0}, {1, 1}, ink);
        } else {
            const float offset = button == 3 ? -4.f : 4.f;
            draw.AddRect({center.x - 11, center.y - 7}, {center.x + 11, center.y + 7}, ink, 5);
            draw.AddCircleFilled({center.x + offset, center.y}, 3, ink, 16);
        }
    } else if (button >= 11 && button <= 14) {
        // Xbox's own button colors.
        constexpr std::array<ImU32, 4> tints{IM_COL32(118, 200, 88, 255), IM_COL32(240, 96, 88, 255),
                                             IM_COL32(92, 164, 240, 255), IM_COL32(245, 200, 72, 255)};
        const auto tint = tints[button - 11];
        draw.AddCircleFilled(center, 12, padBacking, 48);
        draw.AddCircle(center, 12, tint, 24, 1.3f);
        centeredLabel(draw, center, symbol, ImGui::ColorConvertU32ToFloat4(tint), .92f);
    } else {
        centeredLabel(draw, center, symbol, button == 0 ? theme.secondary : theme.text, .93f);
    }
}

bool bindingButton(MenuInteraction& menu, const char* id, float width, bool listening, const char* key, int button, const Theme& theme)
{
    const auto origin = ImGui::GetCursorScreenPos();
    constexpr float height = 36;
    const bool pressed = menu.invisible(id, {width, height});
    const bool focused = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    const ImVec2 end{origin.x + width, origin.y + height};
    const ImVec2 center{origin.x + width * .5f, origin.y + height * .5f};
    auto& draw = *ImGui::GetWindowDrawList();
    if (listening) {
        draw.AddRectFilled(origin, end, color(tinted(theme, listening ? theme.selection : .19f)), cornerRounding(theme, 8.f));
    }
    if (listening) {
        centeredLabel(draw, center, key ? "Press a key" : "Press a button", theme.text, .85f);
    } else {
        const float capWidth = key ? std::max(31.f, ImGui::CalcTextSize(key).x + 16) : 45.f;
        const ImVec2 capMin{center.x - capWidth * .5f, center.y - 14};
        const ImVec2 capMax{center.x + capWidth * .5f, center.y + 14};
        draw.AddRectFilled({capMin.x, capMin.y + 3}, {capMax.x, capMax.y + 3}, color(theme.background), 7);
        draw.AddRectFilled(capMin, capMax, color(tinted(theme, .18f)), 7);
        draw.AddRect(capMin, capMax, color(tinted(theme, focused ? .87f : .37f)), 7);
        if (key) centeredLabel(draw, center, key, theme.text, .93f);
        else buttonGlyph(draw, center, button, theme, menu.playStation(), menu.stickIcon(button), menu.buttonIcon(button));
    }
    return pressed;
}

template<class Names>
bool preferenceCombo(MenuInteraction& menu, const char* id, const Names& names, int& value, int defaultValue, float width = 320)
{
    if (names.empty()) return false;
    value = std::clamp(value, 0, static_cast<int>(names.size()) - 1);
    const auto option = [&](int index) {
        return std::string{names.at(index)} + (index == defaultValue ? " (Default)" : "");
    };
    width = std::min(width, ImGui::GetContentRegionAvail().x);
    const auto pos = ImGui::GetCursorScreenPos();
    const ImVec2 end{pos.x + width, pos.y + ImGui::GetFrameHeight()};
    const auto comboId = ImGui::GetID(id);
    const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, end);
    if (!menu.previousPopup && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0)
        && ImGui::IsMouseHoveringRect(pos, end)) menu.sound = training::MenuSound::accept;
    if (menu.track(comboId, pos, end)) ImGui::OpenPopup(id);
    ImGui::SetNextItemWidth(width);
    auto& draw = *ImGui::GetWindowDrawList();
    const auto& theme = menu.theme();
    const auto& style = ImGui::GetStyle();
    controlFrame(draw, pos, end, style.Colors[hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg], theme, style.FrameRounding);
    const float arrowX = end.x - ImGui::GetFrameHeight();
    draw.AddLine({arrowX, pos.y + 7.f}, {arrowX, end.y - 7.f},
                 color(tinted(theme, .30f)));
    const ImVec4 transparent{0, 0, 0, 0};
    ImGui::PushStyleColor(ImGuiCol_FrameBg, transparent);
    ImGui::PushStyleColor(ImGuiCol_Button, transparent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, transparent);
    const bool opened = ImGui::BeginCombo(id, option(value).c_str(), ImGuiComboFlags_HeightLarge);
    ImGui::PopStyleColor(3);
    if (!opened) {
        menu.paintFocus(comboId, pos, end);
        return false;
    }
    menu.openPopup(comboId, ImGui::GetID(option(value).c_str()));
    const float listScroll = menu.scroll(true);
    if (menu.input(training::menuBack)) {
        ImGui::CloseCurrentPopup();
        ImGui::EndCombo();
        menu.dismissPopup = true;
        menu.sound = training::MenuSound::back;
        return false;
    }
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, {0.f, .5f});
    ImGui::PushStyleColor(ImGuiCol_Header, transparent);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, transparent);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, transparent);
    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
        const auto label = option(i);
        const auto row = ImGui::GetCursorScreenPos();
        const ImVec2 size{ImGui::GetContentRegionAvail().x, ImGui::GetFontSize() + 10.f};
        const ImVec2 rowEnd{row.x + size.x, row.y + size.y};
        auto& popupDraw = *ImGui::GetWindowDrawList();
        const bool selected = value == i;
        const bool rowHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(row, rowEnd);
        if (selected || rowHovered) {
            const ImVec2 rowMin{row.x - 4.f, row.y};
            controlFrame(popupDraw, rowMin, rowEnd,
                         tinted(theme, theme.board && selected ? 1.f : selected ? .24f : .13f), theme, 6.f);
        }
        const bool onFill = theme.board && selected;
        if (onFill) ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
        const bool clicked = ImGui::Selectable(label.c_str(), selected, 0, size);
        if (onFill) ImGui::PopStyleColor();
        if (selected) {
            ImGui::RenderCheckMark({rowEnd.x - 15.f, row.y + (size.y - 9.f) * .5f},
                                   color(onFill ? selectedInk(theme) : theme.accent), 9.f);
        }
        if (menu.lastItem(ImGui::GetID(label.c_str()), clicked, true)) {
            changed = value != i;
            value = i;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.paintFocus(ImGui::GetID(label.c_str()), {row.x - 4.f, row.y}, rowEnd, true, cornerRounding(theme, 6.f));
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();
    menu.anchorScrolledFocus(listScroll, true);
    ImGui::EndCombo();
    return changed;
}

// The funnel button that opens a list's filters. It takes the Menu Color while a filter is on.
inline void filterToggle(MenuInteraction& menu, const Theme& theme, const char* id, bool& open, bool filtering, float size)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const bool shown = open;
    if (shown) {
        ImGui::PushStyleColor(ImGuiCol_Button, tinted(theme, theme.selection));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tinted(theme, theme.selection + .09f));
    }
    if (menu.button(id, {size, size})) open = !open;
    if (shown) ImGui::PopStyleColor(2);
    // Open, the button can be solid Menu Color, so the funnel takes the lettering that goes on a selection.
    const auto ink = color(shown ? selectedInk(theme) : filtering ? theme.accent : theme.text);
    const float x = origin.x + size * .5f;
    const float y = origin.y + size * .5f;
    const ImVec2 funnel[]{{x - 8.f, y - 7.f}, {x + 8.f, y - 7.f}, {x + 2.f, y},
                          {x + 2.f, y + 5.f}, {x - 2.f, y + 7.f}, {x - 2.f, y}};
    ImGui::GetWindowDrawList()->AddPolyline(funnel, static_cast<int>(std::size(funnel)), ink, true, 1.6f);
}
