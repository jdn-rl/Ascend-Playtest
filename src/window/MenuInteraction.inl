// MenuInteraction: focus, controller and pointer input for the menu. Included by TrainingWindow.cpp.

class MenuInteraction {
public:
    MenuInteraction(training::MenuFocus& focus, unsigned events, bool controller, bool playStation, const Theme& theme,
                    std::array<ImTextureID, 2> stickIcons, std::array<ImTextureID, 17> playStationIcons,
                    float scrollAxis, bool animate)
        : focus_(focus), events_(events), controller_(controller), playStation_(playStation), theme_(theme),
          stickIcons_(stickIcons), playStationIcons_(playStationIcons),
          scrollAxis_(focus.scrollSpeed.update(controller ? scrollAxis : 0.f, ImGui::GetIO().DeltaTime)),
          animate_(theme.board && animate)
    {
        constexpr unsigned directions = training::menuUp | training::menuDown | training::menuLeft | training::menuRight;
        const unsigned direction = events_ & directions;
        const bool sliderAdjust = volumeFocused() && (direction & (training::menuLeft | training::menuRight));
        // While a reorderable row is being set, up and down move the row instead of the focus.
        const bool moving = controller_ && focus_.reorder && focus_.reorder == focus_.editingSlider
            && focus_.reorder == focus_.id && (direction & (training::menuUp | training::menuDown));
        if (controller_ && !sliderAdjust && !moving && focus_.move(direction & (0u - direction)))
            sound = training::MenuSound::move;
        if (input(training::menuMaps) && focus_.switchMapSide()) sound = training::MenuSound::move;
        if (!controller_ || focus_.editingSlider != focus_.id) focus_.editingSlider = 0;
        if (!controller_ || focus_.slider != focus_.id) focus_.slider = 0;
        focus_.mapGridEntry = 0;
        focus_.rightByAccept = false;
        previousPopup = focus_.popup;
        reveal_ = sound.has_value();
    }

    bool input(training::MenuInput input) const { return controller_ && (events_ & input) != 0; }
    bool controller() const { return controller_; }
    bool unfocused() const { return !focus_.id; }
    bool pressed() const { return events_ != 0; }
    void markMapEntry() { if (!items_.empty()) focus_.mapGridEntry = items_.back().id; }
    void enterRightByAccept() { focus_.rightByAccept = true; }
    void markArenaCard() { if (!items_.empty()) items_.back().arenaCard = true; }
    // Whether focus was in this column of a two-sided page last frame.
    bool focusInColumn(int side) const
    {
        const auto item = std::ranges::find(focus_.items, focus_.id, &training::MenuItem::id);
        return item != focus_.items.end() && item->column == side;
    }
    void markHomeTile() { if (!items_.empty()) items_.back().homeTile = true; }
    bool playStation() const { return playStation_; }
    ImTextureID stickIcon(int button) const { return button == 3 || button == 4 ? stickIcons_[button - 3] : nullptr; }
    ImTextureID buttonIcon(int button) const
    {
        return (playStation_ || (button >= 5 && button <= 8)) && button > 0 && button < static_cast<int>(playStationIcons_.size())
            ? playStationIcons_[static_cast<std::size_t>(button)] : nullptr;
    }
    bool playShortcut(bool enter = true) const
    {
        return !previousPopup && (input(training::menuPlay) || (enter && (events_ & training::menuEnter)));
    }
    bool volumeFocused() const { return controller_ && focus_.slider && focus_.slider == focus_.id; }
    // -1 or 1 while this stepper is being set and up or down is pressed.
    int reorderStep(const char* label)
    {
        const auto id = ImGui::GetID(label);
        if (!controller_ || focus_.id != id || focus_.editingSlider != id) return 0;
        focus_.reorder = id;
        return input(training::menuUp) ? -1 : input(training::menuDown) ? 1 : 0;
    }
    void focusSlider(ImGuiID id) { focus_.slider = id; }
    float scroll(bool popup)
    {
        scrollItemStart_ = items_.size();
        if (!popup) focus_.scrollableContent = ImGui::GetScrollMaxY() > 0;
        return stickScroll(popup);
    }

    // As scroll, for one side (1 left, 2 right) of a two-sided page. Each side scrolls on its own, and the stick works
    // the one the focus is on. With nothing to scroll there it works the other, the right one first when the focus is
    // on neither.
    float scrollSide(int side)
    {
        scrollItemStart_ = items_.size();
        const bool overflows = ImGui::GetScrollMaxY() > 0;
        if (overflows) scrollSides_ |= static_cast<std::uint8_t>(1u << side);
        const int focused = focusInColumn(1) ? 1 : focusInColumn(2) ? 2 : 0;
        int target = focused ? focused : 2;
        if (!(focus_.scrollSides & (1u << target))) target = 3 - target;
        if (side == (focused ? focused : target)) focus_.scrollableContent = overflows;
        return side == target ? stickScroll(false) : 0.f;
    }

private:
    float stickScroll(bool popup)
    {
        if (scrollAxis_ == 0 || previousPopup != popup || ImGui::GetScrollMaxY() <= 0) return 0.f;
        auto* window = ImGui::GetCurrentWindow();
        const float wheelStep = std::floor(std::min(5 * ImGui::GetFontSize(), window->InnerRect.GetHeight() * .67f));
        const float offset = scrollAxis_ * 11 * wheelStep * ImGui::GetIO().DeltaTime;
        const float target = std::clamp(ImGui::GetScrollY() + offset, 0.f, ImGui::GetScrollMaxY());
        // ImGui 1.75 snaps small top-aligned targets into the window padding.
        // A centered target preserves wheel-sized increments at both bounds.
        const float viewport = window->SizeFull.y - window->ScrollbarSizes.y
            - window->TitleBarHeight() - window->MenuBarHeight();
        window->ScrollTarget.y = target + viewport * .5f;
        window->ScrollTargetCenterRatio.y = .5f;
        return target - ImGui::GetScrollY();
    }

public:
    // Right-stick scrolling takes the focus along, so the next D-pad press carries on from what is on screen instead
    // of from a row left behind, which would scroll the page back to it. Call it after the list's last item.
    // mapGrid is the arena picker, where scrolling from the options side leaves the focus there.
    void anchorScrolledFocus(float offset, bool popup = false, bool mapGrid = false)
    {
        const auto cards = std::span{items_}.subspan(scrollItemStart_);
        const auto& clip = ImGui::GetCurrentWindow()->ClipRect;
        const auto visible = [&](const training::MenuItem& item) {
            return item.top - offset >= clip.Min.y - .5f && item.bottom - offset <= clip.Max.y + .5f;
        };
        if (mapGrid)
            if (const auto first = std::ranges::find_if(cards, visible); first != cards.end())
                focus_.mapGridEntry = first->id;
        if (offset == 0.f || previousPopup != popup) return;
        // Scrolling the maps from the options side leaves the focus there. Only Square changes sides.
        if (const auto focused = std::ranges::find(items_, focus_.id, &training::MenuItem::id);
            mapGrid && focused != items_.end() && focused->column == 1) return;
        const auto previous = std::ranges::find(cards, focus_.id, &training::MenuItem::id);
        // A list's scroll never takes the focus off a footer or header button.
        if (!mapGrid && previous == cards.end()
            && std::ranges::find(items_, focus_.id, &training::MenuItem::id) != items_.end()) return;
        if (previous != cards.end() && visible(*previous)) return;
        const float x = previous == cards.end() ? clip.Min.x : previous->left;
        float best = FLT_MAX;
        std::uint32_t closest = 0;
        for (const auto& card : cards) {
            if (!visible(card)) continue;
            const float edgeDistance = offset > 0.f ? card.top - offset - clip.Min.y
                                                   : clip.Max.y - (card.bottom - offset);
            const float distance = edgeDistance + std::abs(card.left - x) * .5f;
            if (distance < best) {
                best = distance;
                closest = card.id;
            }
        }
        if (closest) focus_.id = closest;
    }

    void prefer(const char* label)
    {
        // The page behind an open popup must not take the focus the popup is about to give out.
        if (!focus_.id && content && (!focus_.popup || popupControls)) focus_.id = ImGui::GetID(label);
    }

    // Like prefer, and scrolls to the item too.
    void resume(const char* label)
    {
        if (focus_.id) return;
        prefer(label);
        if (focus_.id) reveal_ = true;
    }

    bool focused(const char* label) const { return focus_.id == ImGui::GetID(label); }

    void focus(const char* label)
    {
        focus_.id = ImGui::GetID(label);
        focus_.popup = false;
        reveal_ = true;
    }

    // As focus, for an item drawn under another ID scope.
    void focusId(ImGuiID id)
    {
        focus_.id = id;
        focus_.popup = false;
        reveal_ = true;
    }

    bool homeButton(ImVec2 size, const char* label = "Home")
    {
        const auto wasContent = content;
        content = false;
        const bool pressed = actionButton(label, "##back", size, 12, training::MenuSound::back, false);
        content = wasContent;
        return pressed;
    }

    void reset()
    {
        focus_ = {};
        items_.clear();
        events_ &= ~(training::menuAccept | training::menuPlay | training::menuEnter);
    }

    bool button(const char* label, ImVec2 size = {}, training::MenuSound cue = training::MenuSound::accept,
                bool controllerTarget = true, unsigned alternateInput = 0)
    {
        auto* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;
        const auto& style = ImGui::GetStyle();
        const auto id = window->GetID(label);
        const auto labelSize = ImGui::CalcTextSize(label, nullptr, true);
        size = ImGui::CalcItemSize(size, labelSize.x + 2.f * style.FramePadding.x,
                                   labelSize.y + 2.f * style.FramePadding.y);
        if (theme_.board && labelSize.x > 0.f) size.x = std::max(size.x, labelSize.x + 2.f * style.FramePadding.x);
        const auto pos = window->DC.CursorPos;
        const ImRect bounds{pos, {pos.x + size.x, pos.y + size.y}};
        if (!controllerTarget) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        ImGui::ItemSize(size, style.FramePadding.y);
        const bool visible = ImGui::ItemAdd(bounds, id);
        bool hovered = false, held = false;
        const auto flags = (window->DC.ItemFlags & ImGuiItemFlags_ButtonRepeat) ? ImGuiButtonFlags_Repeat : ImGuiButtonFlags_None;
        const bool clicked = visible && ImGui::ButtonBehavior(bounds, id, &hovered, &held, flags);
        trackHover(id);
        bool pressed = clicked;
        if (!controllerTarget) {
            ImGui::PopItemFlag();
            if (ImGui::IsItemActivated() && ImGui::IsMouseDown(0)) sound = cue;
        } else {
            pressed = lastItem(id, clicked, popupControls, cue, true, alternateInput);
        }
        if (visible) {
            auto face = style.Colors[held && hovered ? ImGuiCol_ButtonActive : hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button];
            if (theme_.board) {
                const bool controllerFocus = controllerTarget && controller_ && focus_.id == id && focus_.popup == popupControls;
                const auto motion = controlMotion(id, hovered || controllerFocus, held && hovered, pressed, animate_);
                face = ImLerp(ImLerp(style.Colors[ImGuiCol_Button], style.Colors[ImGuiCol_ButtonHovered], motion.highlight),
                              style.Colors[ImGuiCol_ButtonActive], motion.press);
            }
            ImGui::RenderNavHighlight(bounds, id);
            controlFrame(*window->DrawList, bounds.Min, bounds.Max, face, theme_, style.FrameRounding);
            const float inset = theme_.board ? 0.f : style.FramePadding.y;
            ImGui::RenderTextClipped({pos.x + style.FramePadding.x, pos.y + inset},
                                    {bounds.Max.x - style.FramePadding.x, bounds.Max.y - inset},
                                    label, nullptr, &labelSize, style.ButtonTextAlign, &bounds);
        }
        if (controllerTarget) paintFocus(id, bounds.Min, bounds.Max, popupControls);
        return pressed;
    }

    bool actionButton(const char* label, const char* id, ImVec2 size, int glyph, training::MenuSound cue,
                      bool controllerTarget = true, float holdProgress = 0, unsigned alternateInput = 0)
    {
        if (!controller_) return button((std::string(label) + "###" + id).c_str(), size, cue, controllerTarget, alternateInput);
        auto& draw = *ImGui::GetWindowDrawList();
        const bool directShortcut = alternateInput != 0 && controllerTarget;
        bool pressed = button((std::string("###") + id).c_str(), size, cue, controllerTarget && !directShortcut);
        if (directShortcut && (!previousPopup || popupControls)
            && input(static_cast<training::MenuInput>(alternateInput))) {
            pressed = true;
            events_ &= ~alternateInput;
            sound = cue;
        }
        const auto extent = ImGui::CalcTextSize(label);
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec2 center{(min.x + max.x) * .5f, (min.y + max.y) * .5f};
        const float radius = playStation_ && glyph >= 11 && glyph <= 14 ? 10.f : 12.f;
        const float iconSpace = 2 * radius + 8;
        const float left = center.x - (extent.x + iconSpace) * .5f;
        const ImVec2 iconCenter{left + radius, center.y};
        auto lettering = theme_;
        lettering.text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        buttonGlyph(draw, iconCenter, glyph, lettering, playStation_, stickIcon(glyph), buttonIcon(glyph));
        if (holdProgress > 0) {
            draw.AddCircle(iconCenter, 15, color(blend(theme_.panel, theme_.text, .26f)), 32, 1.5f);
            draw.PathArcTo(iconCenter, 15, -IM_PI * .5f, IM_PI * (2 * holdProgress - .5f), 32);
            draw.PathStroke(color(theme_.accent), false, 2);
        }
        draw.AddText({left + iconSpace, center.y - extent.y * .5f}, color(lettering.text), label);
        return pressed;
    }

    bool invisible(const char* label, ImVec2 size, bool controllerTarget = true, bool drawFocus = true)
    {
        const auto id = ImGui::GetID(label);
        if (!controllerTarget) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const bool clicked = ImGui::InvisibleButton(label, size);
        trackHover(id);
        if (!controllerTarget) {
            ImGui::PopItemFlag();
            if (ImGui::IsItemActivated() && ImGui::IsMouseDown(0)) sound = training::MenuSound::accept;
            return clicked;
        }
        const bool pressed = lastItem(id, clicked, popupControls);
        if (drawFocus) paintFocus(label, popupControls);
        return pressed;
    }

    bool region(const char* label, ImRect area, bool controllerTarget = true)
    {
        const auto id = ImGui::GetID(label);
        const bool visible = ImGui::ItemAdd(area, id);
        const bool clicked = visible && ImGui::ButtonBehavior(area, id, nullptr, nullptr);
        if (visible) trackHover(id);
        if (controllerTarget) return lastItem(id, clicked);
        if (visible && ImGui::IsItemActivated() && ImGui::IsMouseDown(0)) sound = training::MenuSound::accept;
        return clicked;
    }

    bool favoriteTarget(const char* label, bool hovered)
    {
        const auto id = ImGui::GetID(label);
        const auto movement = ImGui::GetIO().MouseDelta;
        if (!controller_ && hovered && (movement.x != 0 || movement.y != 0 || ImGui::IsMouseClicked(0)))
            focus_.id = id;
        return focus_.id == id;
    }

    bool lastItem(ImGuiID id, bool clicked, bool popup = false, training::MenuSound cue = training::MenuSound::accept,
                  bool accept = true, unsigned alternateInput = 0)
    {
        return track(id, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), clicked, popup, cue, accept, alternateInput);
    }

    bool volumeSlider(int& volume, float width)
    {
        return percentSlider("##menu_volume", volume, width, 0, 1);
    }

    bool percentSlider(const char* label, int& volume, float width, int minimum, int increment,
                       bool confirmToAdjust = false)
    {
        const auto id = ImGui::GetID(label);
        const int previous = volume;
        const bool editing = confirmToAdjust && focus_.editingSlider == id;
        const bool adjust = controller_ && focus_.id == id && focus_.popup == popupControls
            && (!confirmToAdjust || editing);
        if (adjust) {
            focus_.slider = id;
            const int step = input(training::menuLeft) ? -1 : input(training::menuRight) ? 1 : 0;
            volume = std::clamp(volume + step * increment, minimum, 100);
            if (volume != previous) sound = training::MenuSound::move;
        }
        ImGui::SetNextItemWidth(width);
        const auto pos = ImGui::GetCursorScreenPos();
        const ImVec2 end{pos.x + width, pos.y + ImGui::GetFrameHeight()};
        const auto& style = ImGui::GetStyle();
        const auto face = style.Colors[editing ? ImGuiCol_FrameBgActive
            : ImGui::IsMouseHoveringRect(pos, end) ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg];
        controlFrame(*ImGui::GetWindowDrawList(), pos, end, face, theme_, style.FrameRounding);
        const ImVec4 transparent{0, 0, 0, 0};
        ImGui::PushStyleColor(ImGuiCol_FrameBg, transparent);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, transparent);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, transparent);
        if (ImGui::SliderInt(label, &volume, minimum, 100, "%d%%"))
            volume = ((volume + increment / 2) / increment) * increment;
        ImGui::PopStyleColor(3);
        if (lastItem(id, false, popupControls, training::MenuSound::accept, confirmToAdjust)) {
            focus_.editingSlider = editing ? 0 : id;
            focus_.slider = editing ? 0 : id;
        }
        paintFocus(label, popupControls);
        return volume != previous;
    }

    bool durationControl(const char* label, int& minutes, ImVec2 size, int owner, int& keyboardOwner,
                         int minimum, int maximum, int (*stepValue)(int, int) = nullptr, bool confirmToAdjust = false,
                         const char* unit = " min", bool typed = false, ImGuiID card = 0)
    {
        // With a card, the whole card is the controller's one stop and its left and right step the number.
        const auto id = ImGui::GetID(label);
        const auto pos = ImGui::GetCursorScreenPos();
        const ImVec2 end{pos.x + size.x, pos.y + size.y};
        // A right click swaps the stepper for a box to type the number into.
        const ImGuiID typingKey = id ^ 0x54797065u, focusKey = id ^ 0x54466F63u;
        if (typed && ImGui::GetStateStorage()->GetBool(typingKey, false)) {
            auto& state = *ImGui::GetStateStorage();
            const int before = minutes;
            char text[8]{};
            std::snprintf(text, sizeof(text), "%d", minutes);
            const bool appearing = state.GetBool(focusKey, false);
            if (appearing) ImGui::SetKeyboardFocusHere();
            state.SetBool(focusKey, false);
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10.f, std::max(0.f, (size.y - ImGui::GetFontSize()) * .5f)});
            ImGui::PushID(label);
            ImGui::SetNextItemWidth(size.x);
            const bool entered = ImGui::InputText("##typed", text, sizeof(text), ImGuiInputTextFlags_CharsDecimal
                | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            const bool left = ImGui::IsItemDeactivated();
            const bool kept = entered || ImGui::IsItemDeactivatedAfterEdit();
            ImGui::PopID();
            ImGui::PopStyleVar();
            ImGui::PopItemFlag();
            if (kept && text[0]) minutes = std::clamp(std::atoi(text), minimum, maximum);
            if (entered || left || controller_) state.SetBool(typingKey, false);
            return minutes != before;
        }
        if (typed && !controller_ && !previousPopup && ImGui::IsMouseClicked(1) && ImGui::IsWindowHovered()
            && ImGui::IsMouseHoveringRect(pos, end)) {
            ImGui::GetStateStorage()->SetBool(typingKey, true);
            ImGui::GetStateStorage()->SetBool(focusKey, true);
        }
        if (card) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        const bool clicked = ImGui::InvisibleButton(label, size);
        if (card) ImGui::PopItemFlag();
        const bool hovered = ImGui::IsItemHovered();
        const bool itemActive = ImGui::IsItemActive();
        const bool activated = ImGui::IsItemActivated();
        if (!controller_ && (clicked || activated || ImGui::IsItemFocused())) keyboardOwner = owner;
        bool controllerAdjust = false;
        if (card) {
            // Not on the frame focus arrives, so a press of left that lands on the card does not also step it.
            controllerAdjust = volumeFocused() && focus_.id == card;
            if (controller_ && focus_.id == card) focus_.slider = card;
        } else {
            if (lastItem(id, clicked, false, training::MenuSound::accept, confirmToAdjust) && controller_)
                focus_.editingSlider = focus_.editingSlider == id ? 0 : id;
            if (controller_ && focus_.id == id && (!confirmToAdjust || focus_.editingSlider == id)) focus_.slider = id;
            else if (focus_.slider == id) focus_.slider = 0;
            controllerAdjust = volumeFocused() && focus_.id == id;
        }
        int step = controllerAdjust ? (input(training::menuLeft) ? -1 : input(training::menuRight) ? 1 : 0) : 0;
        const float endWidth = std::min(37.f, std::floor(size.x * .31f));
        auto& storage = *ImGui::GetStateStorage();
        const float now = static_cast<float>(ImGui::GetTime());
        const auto repeatInterval = [](float held) {
            return held >= 2.0f ? .022f : held >= 1.0f ? .042f : .095f;
        };
        // Accelerating hold for mouse clicks on the - / + ends.
        const ImGuiID mouseSideKey = id ^ 0x4D6F7573u;
        const ImGuiID mouseStartKey = id ^ 0x4D537472u;
        const ImGuiID mouseNextKey = id ^ 0x4D4E7874u;
        int mouseSide = storage.GetInt(mouseSideKey, 0);
        if (activated) {
            const float x = ImGui::GetIO().MousePos.x;
            mouseSide = x < pos.x + endWidth ? -1 : x > end.x - endWidth ? 1 : 0;
            storage.SetInt(mouseSideKey, mouseSide);
            if (mouseSide != 0) {
                step = mouseSide;
                storage.SetFloat(mouseStartKey, now);
                storage.SetFloat(mouseNextKey, now + .32f);
            }
        } else if (itemActive && ImGui::IsMouseDown(0) && mouseSide != 0) {
            const float x = ImGui::GetIO().MousePos.x;
            const bool overEnd = ImGui::IsMouseHoveringRect(pos, end)
                && (mouseSide < 0 ? x < pos.x + endWidth : x > end.x - endWidth);
            if (overEnd && now >= storage.GetFloat(mouseNextKey, now + 1.f)) {
                step = mouseSide;
                const float held = now - storage.GetFloat(mouseStartKey, now);
                storage.SetFloat(mouseNextKey, now + repeatInterval(held));
            }
        } else {
            if (clicked && hovered && mouseSide == 0) {
                const float x = ImGui::GetIO().MousePos.x;
                step = x < pos.x + endWidth ? -1 : x > end.x - endWidth ? 1 : 0;
            }
            if (!ImGui::IsMouseDown(0) || !itemActive) {
                mouseSide = 0;
                storage.SetInt(mouseSideKey, 0);
            }
        }
        // Accelerating hold for keyboard +/- keys.
        const ImGuiID keyDirKey = id ^ 0x4B657944u;
        const ImGuiID keyStartKey = id ^ 0x4B537472u;
        const ImGuiID keyNextKey = id ^ 0x4B4E7874u;
        if (!controller_ && !previousPopup && !ImGui::GetIO().WantTextInput && keyboardOwner == owner) {
            const bool plusDown = ImGui::IsKeyDown(VK_ADD) || ImGui::IsKeyDown(VK_OEM_PLUS);
            const bool minusDown = ImGui::IsKeyDown(VK_SUBTRACT) || ImGui::IsKeyDown(VK_OEM_MINUS);
            const int keyDir = plusDown && !minusDown ? 1 : minusDown && !plusDown ? -1 : 0;
            const int prevKeyDir = storage.GetInt(keyDirKey, 0);
            if (keyDir != prevKeyDir) {
                storage.SetInt(keyDirKey, keyDir);
                if (keyDir != 0) {
                    step = keyDir;
                    storage.SetFloat(keyStartKey, now);
                    storage.SetFloat(keyNextKey, now + .32f);
                }
            } else if (keyDir != 0 && now >= storage.GetFloat(keyNextKey, now + 1.f)) {
                step = keyDir;
                const float held = now - storage.GetFloat(keyStartKey, now);
                storage.SetFloat(keyNextKey, now + repeatInterval(held));
            }
        } else {
            storage.SetInt(keyDirKey, 0);
        }
        const int before = minutes;
        minutes = stepValue ? stepValue(minutes, step) : std::clamp(minutes + step, minimum, maximum);
        if (minutes != before) sound = training::MenuSound::move;
        auto& draw = *ImGui::GetWindowDrawList();
        controlFrame(draw, pos, end, tinted(theme_, controllerAdjust || hovered ? .22f : .105f), theme_, 9.f);
        // Light up the whole end that was pressed, briefly for a tap and for as long as a click is held.
        constexpr float flashSeconds = .18f;
        const float mouse = ImGui::GetIO().MousePos.x;
        const bool overMinus = !controller_ && hovered && mouse < pos.x + endWidth;
        const bool overPlus = !controller_ && hovered && mouse > end.x - endWidth;
        float endStrength[2]{};
        for (int side = 0; side < 2; ++side) {
            const auto key = id ^ static_cast<ImGuiID>(side ? 0x506C7573u : 0x4D696E75u);
            const bool over = side ? overPlus : overMinus;
            const bool down = (over || (itemActive && mouseSide == (side ? 1 : -1)))
                && ImGui::IsMouseDown(0) && ImGui::IsMouseHoveringRect(pos, end);
            if (step == (side ? 1 : -1) || down) storage.SetFloat(key, now + flashSeconds);
            const float flash = std::clamp((storage.GetFloat(key, 0.f) - now) / flashSeconds, 0.f, 1.f);
            endStrength[side] = std::max(over ? .34f : 0.f, flash > 0.f ? .45f + .50f * flash : 0.f);
            if (endStrength[side] <= 0.f) continue;
            const ImVec2 segmentMin{side ? end.x - endWidth : pos.x + 1.f, pos.y + 1.f};
            const ImVec2 segmentMax{side ? end.x - 1.f : pos.x + endWidth, end.y - 1.f};
            draw.AddRectFilled(segmentMin, segmentMax,
                               color(tinted(theme_, theme_.board && endStrength[side] > .55f ? 1.f : endStrength[side])),
                               theme_.board ? boardRounding : 8.f,
                               side ? ImDrawCornerFlags_Right : ImDrawCornerFlags_Left);
        }
        for (const float x : {pos.x + endWidth, end.x - endWidth}) {
            draw.AddLine({x, pos.y + 8.f}, {x, end.y - 8.f}, color(tinted(theme_, .30f)));
        }
        const auto paint = [&](const char* text, float x, ImVec4 ink) {
            const auto extent = ImGui::CalcTextSize(text);
            draw.AddText({x - extent.x * .5f, pos.y + (size.y - extent.y) * .5f}, color(ink), text);
        };
        const auto value = std::to_string(minutes) + unit;
        paint(value.c_str(), (pos.x + end.x) * .5f, theme_.text);
        // On a strong fill the glyph needs the opposite ink to stay readable.
        const float accentLuma = .2126f * theme_.accent.x + .7152f * theme_.accent.y + .0722f * theme_.accent.z;
        const ImVec4 pressedInk = theme_.board ? selectedInk(theme_)
            : accentLuma > .55f ? ImVec4{0, 0, 0, 1} : ImVec4{1, 1, 1, 1};
        const auto ink = [&](int side, bool limit) {
            return endStrength[side] > .55f ? pressedInk : limit && endStrength[side] <= 0.f ? theme_.secondary : theme_.text;
        };
        paint("-", pos.x + endWidth * .5f, ink(0, minutes == minimum));
        paint("+", end.x - endWidth * .5f, ink(1, minutes == maximum));
        if (!card) paintFocus(id, pos, end);
        return minutes != before;
    }

    bool track(ImGuiID id, ImVec2 min, ImVec2 max, bool clicked = false, bool popup = false,
               training::MenuSound cue = training::MenuSound::accept, bool accept = true,
               unsigned alternateInput = 0)
    {
        items_.push_back({id, min.x, min.y, max.x, max.y, popup, content, column});
        const bool visible = ImGui::IsRectVisible(min, max);
        if (!focus_.id && content && popup == focus_.popup && visible) focus_.id = id;
        const bool focused = controller_ && id == focus_.id && popup == focus_.popup;
        if (focused) {
            const auto* window = ImGui::GetCurrentWindowRead();
            const auto clip = window->ClipRect;
            if ((reveal_ || input(training::menuAccept)) && (min.y < clip.Min.y || max.y > clip.Max.y)
                && (window->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Popup)))
                ImGui::SetScrollFromPosY((min.y + max.y) * .5f - window->Pos.y);
        }
        const bool controllerActivate = accept && focused && visible && input(training::menuAccept);
        const bool alternateActivate = alternateInput && visible
            && (focused || (popup && popupControls))
            && input(static_cast<training::MenuInput>(alternateInput));
        const bool mousePress = ImGui::GetItemID() == id
            && ImGui::IsItemActivated() && ImGui::IsMouseDown(0);
        if (mousePress || controllerActivate || alternateActivate) sound = cue;
        const bool activate = clicked || controllerActivate || alternateActivate;
        if (activate) {
            events_ &= ~(training::menuAccept | alternateInput);
        }
        return activate;
    }

    void finish()
    {
        if (!popupDrawn || dismissPopup) {
            if (focus_.popup) focus_.id = focus_.popupOwner;
            focus_.popup = false;
        }
        const auto current = std::find_if(items_.begin(), items_.end(), [&](const training::MenuItem& item) {
            return item.id == focus_.id && item.popup == focus_.popup;
        });
        if (current == items_.end()) focus_.id = 0;
        focus_.hoveredId = nextHovered_;
        focus_.scrollSides = scrollSides_;
        focus_.items = std::move(items_);
    }

    void paintFocus(ImGuiID id, ImVec2 min, ImVec2 max, bool popup = false, float rounding = -1.f) const
    {
        if (!controller_ || id != focus_.id || popup != focus_.popup) return;
        auto& draw = *ImGui::GetWindowDrawList();
        constexpr float inset = 1.5f;
        const ImRect bounds{{min.x + inset, min.y + inset}, {max.x - inset, max.y - inset}};
        if (!ImGui::GetCurrentWindow()->ClipRect.Contains(bounds)) return;
        edgeOutline(draw, min, max, color(theme_.text), rounding < 0.f ? ImGui::GetStyle().FrameRounding : rounding);
    }

    void paintFocus(const char* label, bool popup = false, float rounding = -1.f) const
    {
        paintFocus(ImGui::GetID(label), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), popup, rounding);
    }

    // As focus, for a control inside the open popup.
    void focusPopup(const char* label)
    {
        focus_.id = ImGui::GetID(label);
        focus_.popup = true;
    }

    void openPopup(ImGuiID owner, ImGuiID initial)
    {
        popupDrawn = true;
        focus_.popupOwner = owner;
        if (focus_.popup) return;
        focus_.popup = true;
        focus_.id = initial;
        reveal_ = true;
    }

    const Theme& theme() const { return theme_; }
    bool animate() const { return animate_; }

    bool content = false;
    bool popupControls = false;
    std::uint8_t column = 0;
    bool previousPopup = false;
    bool dismissPopup = false;
    bool popupDrawn = false;
    std::optional<training::MenuSound> sound;

private:
    training::MenuFocus& focus_;
    unsigned events_;
    bool controller_;
    bool playStation_;
    const Theme& theme_;
    std::array<ImTextureID, 2> stickIcons_;
    std::array<ImTextureID, 17> playStationIcons_;
    float scrollAxis_;
    bool animate_;
    std::size_t scrollItemStart_ = 0;
    std::uint8_t scrollSides_ = 0;
    bool reveal_ = false;
    std::uint32_t nextHovered_ = 0;
    std::vector<training::MenuItem> items_;

    void trackHover(ImGuiID id)
    {
        if (controller_ || !ImGui::IsItemHovered()) return;
        nextHovered_ = id;
        const auto delta = ImGui::GetIO().MouseDelta;
        if ((delta.x != 0.f || delta.y != 0.f) && id != focus_.hoveredId && !sound)
            sound = training::MenuSound::move;
    }
};
