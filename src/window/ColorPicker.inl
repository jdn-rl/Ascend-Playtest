// The color dropdown and custom color dialog. Included by TrainingWindow.cpp.

struct ColorPickerState {
    int target = 0; // 0 = none, 1 = menu accent, 2 = barrier color
    ImGuiID owner = 0;
    float h = 0.f, s = 1.f, v = 1.f;
    int r = 255, g = 176, b = 0;
    bool openRequested = false;
    int fromR = 0, fromG = 0, fromB = 0; // As opened, to tell whether anything was picked.
    std::optional<training::CustomColor> replacing; // The saved color being edited, replaced on Apply.
    training::CustomColor previewed() const { return {true, r, g, b}; }

    void open(int which, ImGuiID ownerId, training::UiColor initial)
    {
        target = which;
        owner = ownerId;
        replacing.reset();
        ImGui::ColorConvertRGBtoHSV(initial.r, initial.g, initial.b, h, s, v);
        r = std::clamp(static_cast<int>(std::lround(initial.r * 255.f)), 0, 255);
        g = std::clamp(static_cast<int>(std::lround(initial.g * 255.f)), 0, 255);
        b = std::clamp(static_cast<int>(std::lround(initial.b * 255.f)), 0, 255);
        fromR = r;
        fromG = g;
        fromB = b;
        openRequested = true;
    }

    void syncRgb()
    {
        float fr = 0.f, fg = 0.f, fb = 0.f;
        ImGui::ColorConvertHSVtoRGB(h, s, v, fr, fg, fb);
        r = std::clamp(static_cast<int>(std::lround(fr * 255.f)), 0, 255);
        g = std::clamp(static_cast<int>(std::lround(fg * 255.f)), 0, 255);
        b = std::clamp(static_cast<int>(std::lround(fb * 255.f)), 0, 255);
    }
};

void drawColorCheckmark(ImDrawList& draw, ImVec2 center, training::UiColor fill)
{
    const ImU32 ink = training::srgbLuminance(fill) > .32f
        ? color(uiColor(training::board::ink)) : IM_COL32(243, 241, 234, 255);
    const std::array<ImVec2, 3> tick{
        ImVec2{center.x - 5.f, center.y + .5f},
        ImVec2{center.x - 1.5f, center.y + 4.f},
        ImVec2{center.x + 5.5f, center.y - 3.5f}};
    draw.AddPolyline(tick.data(), static_cast<int>(tick.size()), ink, false, 2.2f);
}

bool colorDropdownPicker(MenuInteraction& menu, const char* id, training::UiColor activeColor,
                         std::span<const training::UiColor> presets, int selectedPreset,
                         const training::CustomColor& activeCustom,
                         std::vector<training::CustomColor>& savedCustomColors,
                         int& chosenPreset, std::optional<training::CustomColor>& chosenSaved,
                         std::optional<training::CustomColor>& deletedSaved,
                         bool& customClicked, ImGuiID& buttonIdOut)
{
    const Theme& theme = menu.theme();
    auto& draw = *ImGui::GetWindowDrawList();
    constexpr float buttonW = 62.f, buttonH = 32.f;
    const auto pos = ImGui::GetCursorScreenPos();
    const ImVec2 end{pos.x + buttonW, pos.y + buttonH};
    const ImGuiID btnId = ImGui::GetID(id);
    buttonIdOut = btnId;
    const bool pressed = menu.invisible(id, {buttonW, buttonH}, true, false);
    const bool hovered = !menu.controller() && ImGui::IsItemHovered();
    const bool focused = menu.controller() && menu.focused(id);
    controlFrame(draw, pos, end,
                 hovered || focused ? uiColor(training::board::controlHover) : uiColor(training::board::control),
                 theme, cornerRounding(theme, 6.f));
    const ImVec2 circleCenter{pos.x + 19.f, pos.y + buttonH * .5f};
    const ImVec4 activeVec = uiColor(activeColor);
    draw.AddCircleFilled(circleCenter, 10.f, color(activeVec), 28);
    draw.AddCircle(circleCenter, 10.f, color(blend(activeVec, theme.text, .20f)), 28, 1.f);
    const ImU32 chevronCol = color(hovered || focused ? theme.text : theme.secondary);
    const float cx = end.x - 16.f, cy = pos.y + buttonH * .5f;
    const std::array<ImVec2, 3> chevron{
        ImVec2{cx - 4.f, cy - 2.f}, ImVec2{cx, cy + 2.5f}, ImVec2{cx + 4.f, cy - 2.f}};
    draw.AddPolyline(chevron.data(), static_cast<int>(chevron.size()), chevronCol, false, 1.8f);
    menu.paintFocus(btnId, pos, end, true, cornerRounding(theme, 6.f));

    const std::string popupId = std::string(id) + "_popup";
    // A right click only offers the delete; only one dropdown is ever open.
    static std::optional<training::CustomColor> deleteOffered;
    if (pressed) {
        deleteOffered.reset();
        ImGui::OpenPopup(popupId.c_str());
        menu.sound = training::MenuSound::open;
    }

    bool changed = false;
    customClicked = false;
    chosenSaved.reset();
    deletedSaved.reset();

    ImGui::SetNextWindowPos({pos.x, end.y + 4.f}, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.f, 10.f});
    if (ImGui::BeginPopup(popupId.c_str(), ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        auto& popupDraw = *ImGui::GetWindowDrawList();
        // Start on the color in use, not the first one in the list.
        char initial[24]{"##default_0"};
        if (!activeCustom.enabled && selectedPreset > 0) std::snprintf(initial, sizeof(initial), "##default_%d", selectedPreset);
        if (activeCustom.enabled)
            for (int i = 0; i < static_cast<int>(savedCustomColors.size()); ++i) {
                const auto& saved = savedCustomColors[static_cast<std::size_t>(i)];
                if (saved.r == activeCustom.r && saved.g == activeCustom.g && saved.b == activeCustom.b)
                    std::snprintf(initial, sizeof(initial), "##saved_%d", i);
            }
        menu.openPopup(btnId, ImGui::GetID(initial));
        menu.popupControls = true;

        constexpr float dotSize = 30.f, radius = 12.f, gap = 8.f;
        constexpr int maxPerRow = 6;
        int col = 0;
        const auto advanceGrid = [&]() {
            if (col > 0 && col % maxPerRow != 0) ImGui::SameLine(0.f, gap);
            ++col;
        };
        const auto paintDot = [&](const char* dotId, bool selected, bool filled, training::UiColor fill, bool plusGlyph,
                                  bool& rightClicked) {
            advanceGrid();
            const auto dotPos = ImGui::GetCursorScreenPos();
            const ImVec2 center{dotPos.x + dotSize * .5f, dotPos.y + dotSize * .5f};
            const bool dotPressed = menu.invisible(dotId, {dotSize, dotSize}, true, false);
            const bool dotHovered = !menu.controller() && ImGui::IsItemHovered();
            rightClicked = dotHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
            const bool dotFocused = menu.controller() && menu.focused(dotId);
            if (filled) {
                const ImVec4 fillVec = uiColor(fill);
                popupDraw.AddCircleFilled(center, radius, color(fillVec), 28);
                popupDraw.AddCircle(center, radius, color(blend(fillVec, theme.text, .20f)), 28, 1.f);
                if (selected) drawColorCheckmark(popupDraw, center, fill);
            } else {
                popupDraw.AddCircleFilled(center, radius, color(uiColor(training::board::control)), 28);
                popupDraw.AddCircle(center, radius,
                                    color(dotHovered ? theme.text : uiColor(training::board::divider)), 28, 1.5f);
            }
            if (plusGlyph) {
                const ImU32 ink = color(theme.text);
                popupDraw.AddLine({center.x - 4.5f, center.y}, {center.x + 4.5f, center.y}, ink, 1.8f);
                popupDraw.AddLine({center.x, center.y - 4.5f}, {center.x, center.y + 4.5f}, ink, 1.8f);
            }
            if (dotHovered && !dotFocused)
                popupDraw.AddCircle(center, radius + 2.5f, color(theme.secondary), 28, 1.5f);
            if (dotFocused) {
                popupDraw.AddCircle(center, radius + 2.f, color(theme.panel), 28, 2.f);
                popupDraw.AddCircle(center, radius + 3.8f, color(theme.text), 28, 2.f);
            }
            return dotPressed;
        };

        for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
            char dotId[24];
            std::snprintf(dotId, sizeof(dotId), "##default_%d", i);
            bool ignoredRight = false;
            const bool selected = !activeCustom.enabled && selectedPreset == i;
            if (paintDot(dotId, selected, true, presets[static_cast<std::size_t>(i)], false, ignoredRight)) {
                chosenPreset = i;
                changed = true;
            }
        }

        for (int i = 0; i < static_cast<int>(savedCustomColors.size()); ++i) {
            const auto& saved = savedCustomColors[static_cast<std::size_t>(i)];
            const training::UiColor raw = training::board::rgb(saved.r, saved.g, saved.b);
            const bool selected = activeCustom.enabled && activeCustom.r == saved.r
                && activeCustom.g == saved.g && activeCustom.b == saved.b;
            char dotId[24];
            std::snprintf(dotId, sizeof(dotId), "##saved_%d", i);
            bool rightClicked = false;
            if (paintDot(dotId, selected, true, raw, false, rightClicked)) {
                // Picks the color and opens it on the color wheel to edit.
                chosenSaved = {true, saved.r, saved.g, saved.b};
                changed = true;
                ImGui::CloseCurrentPopup();
                menu.dismissPopup = true;
            } else if (rightClicked) {
                deleteOffered = saved;
                menu.sound = training::MenuSound::move;
            }
        }

        bool ignoredRight = false;
        if (paintDot("##custom_dot", false, false, {}, true, ignoredRight)) {
            customClicked = true;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }

        if (deleteOffered) {
            const auto offered = std::ranges::find_if(savedCustomColors, [&](const training::CustomColor& c) {
                return c.r == deleteOffered->r && c.g == deleteOffered->g && c.b == deleteOffered->b;
            });
            if (offered != savedCustomColors.end()
                && menu.actionButton("Delete Color", "delete_saved", {138.f, 32.f}, 12, training::MenuSound::back, true)) {
                deletedSaved = *offered;
                savedCustomColors.erase(offered);
                deleteOffered.reset();
                changed = true;
            }
        }

        if (menu.input(training::menuBack) || clickedOutsideDialog()) {
            menu.sound = training::MenuSound::back;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    return changed;
}

bool hsvChannelSlider(MenuInteraction& menu, const char* id, const char* label, float& value, int maxDisplay,
                      const char* unit, float width, bool isHue, float hue, float sat)
{
    const Theme& theme = menu.theme();
    const auto pos = ImGui::GetCursorScreenPos();
    const float barHeight = 26.f;
    const float valueWidth = 48.f;
    const float labelHeight = ImGui::GetFontSize() + 4.f;
    const float totalHeight = labelHeight + barHeight;
    const ImVec2 barMin{pos.x, pos.y + labelHeight};
    const ImVec2 barMax{pos.x + width - valueWidth - 8.f, barMin.y + barHeight};
    const float barWidth = std::max(40.f, barMax.x - barMin.x);
    const auto itemId = ImGui::GetID(id);
    const bool clicked = ImGui::InvisibleButton(id, {width, totalHeight});
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    menu.lastItem(itemId, clicked, true, training::MenuSound::move, false);
    const bool focused = menu.controller() && menu.focused(id);
    if (focused) menu.focusSlider(itemId);
    const float before = value;
    if (active && ImGui::IsMouseDown(0)) {
        value = std::clamp((ImGui::GetIO().MousePos.x - barMin.x) / barWidth, 0.f, 1.f);
    }
    if (focused) {
        const float step = 1.f / static_cast<float>(std::max(1, maxDisplay));
        if (menu.input(training::menuLeft)) value = std::clamp(value - step, 0.f, 1.f);
        if (menu.input(training::menuRight)) value = std::clamp(value + step, 0.f, 1.f);
    }
    if (value != before) menu.sound = training::MenuSound::move;

    auto& draw = *ImGui::GetWindowDrawList();
    draw.AddText(pos, color(focused || hovered ? theme.text : theme.secondary), label);
    char num[16];
    std::snprintf(num, sizeof(num), "%d%s", static_cast<int>(std::lround(value * maxDisplay)), unit);
    const auto numSize = ImGui::CalcTextSize(num);
    draw.AddText({pos.x + width - numSize.x, barMin.y + (barHeight - numSize.y) * .5f}, color(theme.text), num);

    const float trackTop = barMin.y + 6.f, trackBottom = barMax.y - 6.f;
    if (isHue) {
        constexpr std::array<ImU32, 7> stops{
            IM_COL32(255, 0, 0, 255), IM_COL32(255, 255, 0, 255), IM_COL32(0, 255, 0, 255),
            IM_COL32(0, 255, 255, 255), IM_COL32(0, 0, 255, 255), IM_COL32(255, 0, 255, 255),
            IM_COL32(255, 0, 0, 255)};
        for (int s = 0; s < 6; ++s) {
            const float x0 = barMin.x + barWidth * (s / 6.f);
            const float x1 = barMin.x + barWidth * ((s + 1) / 6.f);
            draw.AddRectFilledMultiColor({x0, trackTop}, {x1, trackBottom}, stops[s], stops[s + 1], stops[s + 1], stops[s]);
        }
    } else {
        float lr = 0.f, lg = 0.f, lb = 0.f, rr = 0.f, rg = 0.f, rb = 0.f;
        if (sat >= 0.f) {
            // Brightness slider: black -> hue at current saturation.
            ImGui::ColorConvertHSVtoRGB(hue, sat, 1.f, rr, rg, rb);
        } else {
            // Saturation slider: white -> pure hue.
            lr = lg = lb = 1.f;
            ImGui::ColorConvertHSVtoRGB(hue, 1.f, 1.f, rr, rg, rb);
        }
        const ImU32 leftCol = ImGui::ColorConvertFloat4ToU32({lr, lg, lb, 1.f});
        const ImU32 rightCol = ImGui::ColorConvertFloat4ToU32({rr, rg, rb, 1.f});
        draw.AddRectFilledMultiColor({barMin.x, trackTop}, {barMax.x, trackBottom}, leftCol, rightCol, rightCol, leftCol);
    }
    draw.AddRect({barMin.x, trackTop}, {barMax.x, trackBottom}, color(uiColor(training::board::divider)), 2.f);
    const float thumbX = barMin.x + value * barWidth;
    const float thumbY = (trackTop + trackBottom) * .5f;
    draw.AddCircleFilled({thumbX, thumbY}, 8.f, IM_COL32(243, 241, 234, 255), 24);
    draw.AddCircle({thumbX, thumbY}, 8.f, IM_COL32(15, 16, 18, 255), 24, 1.6f);
    menu.paintFocus(itemId, {pos.x - 3.f, pos.y - 2.f}, {pos.x + width + 3.f, pos.y + totalHeight + 2.f}, true);
    return value != before;
}

bool colorPickerModal(MenuInteraction& menu, const Theme& theme, HeadingFont headings, ImVec2 display,
                      ColorPickerState& state, training::CustomColor& targetColor,
                      std::vector<training::CustomColor>& savedCustomColors, bool contrastLift)
{
    if (!state.target) return false;
    if (state.openRequested) {
        ImGui::OpenPopup("Custom Color##picker");
        ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
        ImGui::SetNextWindowSize({std::min(404.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
    }
    bool applied = false;
    // The menu behind wears the color being picked, so it is not dimmed.
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, {0.f, 0.f, 0.f, 0.f});
    const bool shownModal = ImGui::BeginPopupModal("Custom Color##picker", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor();
    if (shownModal) {
        if (state.openRequested) {
            menu.sound = training::MenuSound::open;
            state.openRequested = false;
        }
        menu.openPopup(state.owner, ImGui::GetID("##picker_hue"));
        menu.popupControls = true;
        const float avail = ImGui::GetContentRegionAvail().x;
        menuHeading(state.target == 1 ? "Custom Menu Color" : state.target == 3 ? "Custom Ring Color" : "Custom Barrier Color",
                    24.f / ImGui::GetFontSize(), theme.text, 30.f, headings);
        const training::UiColor raw = training::board::rgb(state.r, state.g, state.b);
        const training::UiColor shown = contrastLift ? training::accessibleBoardAccent(raw) : raw;
        auto& draw = *ImGui::GetWindowDrawList();
        const auto headerEnd = ImGui::GetItemRectMax();
        const float swatchW = 86.f, swatchH = 28.f;
        const ImVec2 swatchMin{ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x - swatchW, headerEnd.y - swatchH};
        const ImVec2 swatchMax{swatchMin.x + swatchW, swatchMin.y + swatchH};
        draw.AddRectFilled(swatchMin, swatchMax, color(uiColor(shown)), boardRounding);
        draw.AddRect(swatchMin, swatchMax, color(uiColor(training::board::divider)), boardRounding);
        char hex[12];
        std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", state.r, state.g, state.b);
        const ImU32 hexInk = training::srgbLuminance(shown) > .32f
            ? color(uiColor(training::board::ink)) : IM_COL32(243, 241, 234, 255);
        const auto hexSize = ImGui::CalcTextSize(hex);
        draw.AddText({swatchMin.x + (swatchW - hexSize.x) * .5f, swatchMin.y + (swatchH - hexSize.y) * .5f}, hexInk, hex);

        // 2D Saturation-Value square + Hue bar for mouse picking.
        const float hueBarW = 26.f, gap = 12.f, svSize = std::max(140.f, avail - hueBarW - gap);
        const float svHeight = 148.f;
        const auto svOrigin = ImGui::GetCursorScreenPos();
        const ImVec2 svEnd{svOrigin.x + svSize, svOrigin.y + svHeight};
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        ImGui::InvisibleButton("##sv_square", {svSize, svHeight});
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {
            state.s = std::clamp((ImGui::GetIO().MousePos.x - svOrigin.x) / svSize, 0.f, 1.f);
            state.v = std::clamp(1.f - (ImGui::GetIO().MousePos.y - svOrigin.y) / svHeight, 0.f, 1.f);
            state.syncRgb();
        }
        float hr = 1.f, hg = 0.f, hb = 0.f;
        ImGui::ColorConvertHSVtoRGB(state.h, 1.f, 1.f, hr, hg, hb);
        const ImU32 pureHue = ImGui::ColorConvertFloat4ToU32({hr, hg, hb, 1.f});
        draw.AddRectFilledMultiColor(svOrigin, svEnd, IM_COL32(255, 255, 255, 255), pureHue, pureHue, IM_COL32(255, 255, 255, 255));
        draw.AddRectFilledMultiColor(svOrigin, svEnd, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                     IM_COL32(0, 0, 0, 255), IM_COL32(0, 0, 0, 255));
        draw.AddRect(svOrigin, svEnd, color(uiColor(training::board::divider)), boardRounding);
        const ImVec2 cursor{svOrigin.x + state.s * svSize, svOrigin.y + (1.f - state.v) * svHeight};
        draw.AddCircle(cursor, 6.f, IM_COL32(15, 16, 18, 255), 20, 2.2f);
        draw.AddCircle(cursor, 5.f, IM_COL32(243, 241, 234, 255), 20, 1.5f);

        ImGui::SameLine(0.f, gap);
        const auto hueOrigin = ImGui::GetCursorScreenPos();
        const ImVec2 hueEnd{hueOrigin.x + hueBarW, hueOrigin.y + svHeight};
        ImGui::InvisibleButton("##hue_bar", {hueBarW, svHeight});
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {
            state.h = std::clamp((ImGui::GetIO().MousePos.y - hueOrigin.y) / svHeight, 0.f, 1.f);
            state.syncRgb();
        }
        ImGui::PopItemFlag();
        constexpr std::array<ImU32, 7> hueStops{
            IM_COL32(255, 0, 0, 255), IM_COL32(255, 255, 0, 255), IM_COL32(0, 255, 0, 255),
            IM_COL32(0, 255, 255, 255), IM_COL32(0, 0, 255, 255), IM_COL32(255, 0, 255, 255),
            IM_COL32(255, 0, 0, 255)};
        for (int seg = 0; seg < 6; ++seg) {
            const float y0 = hueOrigin.y + svHeight * (seg / 6.f);
            const float y1 = hueOrigin.y + svHeight * ((seg + 1) / 6.f);
            draw.AddRectFilledMultiColor({hueOrigin.x, y0}, {hueEnd.x, y1},
                                         hueStops[seg], hueStops[seg], hueStops[seg + 1], hueStops[seg + 1]);
        }
        draw.AddRect(hueOrigin, hueEnd, color(uiColor(training::board::divider)), boardRounding);
        const float hueY = hueOrigin.y + state.h * svHeight;
        draw.AddRect({hueOrigin.x - 1.f, hueY - 3.f}, {hueEnd.x + 1.f, hueY + 3.f}, IM_COL32(243, 241, 234, 255), 1.f, 0, 1.5f);

        ImGui::Spacing();
        if (hsvChannelSlider(menu, "##picker_hue", "Hue", state.h, 360, "\xC2\xB0", avail, true, state.h, state.s))
            state.syncRgb();
        if (hsvChannelSlider(menu, "##picker_sat", "Saturation", state.s, 100, "%", avail, false, state.h, -1.f))
            state.syncRgb();
        if (hsvChannelSlider(menu, "##picker_val", "Brightness", state.v, 100, "%", avail, false, state.h, state.s))
            state.syncRgb();
        if (contrastLift && training::srgbLuminance(raw) < .220f)
            ImGui::TextDisabled("Dark picks are lifted so dark lettering stays readable.");
        ImGui::Spacing();
        const bool cancelPressed = menu.actionButton("Cancel", "##color_picker_cancel", {112.f, 36.f}, 12,
                                                     training::MenuSound::back, true);
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 118.f);
        pushPrimary(theme, theme.light ? .24f : .43f);
        const bool applyPressed = menu.actionButton("Apply", "##color_picker_apply", {118.f, 36.f}, 14,
                                                    training::MenuSound::accept, true, 0.f, training::menuPlay);
        ImGui::PopStyleColor(4);
        // Clicking off keeps a changed color, the same as Apply.
        const bool away = !applyPressed && !cancelPressed && clickedOutsideDialog();
        const bool changed = state.r != state.fromR || state.g != state.fromG || state.b != state.fromB;
        if (applyPressed || (away && changed)) {
            targetColor = state.previewed();
            const auto sameRgb = [&](const training::CustomColor& existing) {
                return existing.r == state.r && existing.g == state.g && existing.b == state.b;
            };
            auto edited = savedCustomColors.end();
            if (state.replacing)
                edited = std::ranges::find_if(savedCustomColors, [&](const training::CustomColor& c) {
                    return c.r == state.replacing->r && c.g == state.replacing->g && c.b == state.replacing->b;
                });
            const bool known = std::ranges::any_of(savedCustomColors, sameRgb);
            if (edited != savedCustomColors.end() && !known) *edited = targetColor;
            else if (!known) savedCustomColors.push_back(targetColor);
            applied = true;
            state.target = 0;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        } else if (cancelPressed || menu.input(training::menuBack) || away) {
            menu.sound = training::MenuSound::back;
            state.target = 0;
            ImGui::CloseCurrentPopup();
            menu.dismissPopup = true;
        }
        menu.popupControls = false;
        ImGui::EndPopup();
    } else {
        state.target = 0;
    }
    return applied;
}
