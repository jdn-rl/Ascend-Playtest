// Menu colors, frames, motion and holiday paint. Included by TrainingWindow.cpp.

struct Theme {
    ImVec4 background, panel, accent, text, secondary;
    float selection, control;
    bool light;
    bool board = false; // Flat charcoal surfaces and a solid Menu Color.
    bool onFill = false; // Artwork drawn dark on a solid Menu Color.
    bool festive = false; // Christmas lights and snow.
};

bool clickedOutsideDialog()
{
    if (!ImGui::IsMouseClicked(0) || ImGui::IsWindowAppearing()) return false;
    const auto& context = *ImGui::GetCurrentContext();
    // A child popup gets the click before its parent can dismiss.
    if (context.OpenPopupStack.Size > context.BeginPopupStack.Size) return false;
    const auto pos = ImGui::GetWindowPos();
    const auto size = ImGui::GetWindowSize();
    return !ImGui::IsMouseHoveringRect(pos, {pos.x + size.x, pos.y + size.y}, false);
}

bool wrappedInput(const char* label, training::WrappedText& draft, ImVec2 size, const char* hint,
                  bool* selectAll = nullptr)
{
    const auto& style = ImGui::GetStyle();
    const float width = std::max(1.f, (size.x > 0.f ? size.x : ImGui::GetContentRegionAvail().x)
        - 2.f * style.FramePadding.x - style.ScrollbarSize - 2.f);
    struct Edit {
        training::WrappedText& draft;
        std::string& buffer;
        ImFont* font;
        float scale, width;
        bool* selectAll; // Set to have everything selected once the box has the keyboard.
        bool typed = false; // A character got in this frame, before `draft` has heard of it.
        const char* lineEnd(const char* begin, const char* end) const {
            return font->CalcWordWrapPositionA(scale, begin, end, width);
        }
    };
    // Wrapping can reallocate draft.shown inside the edit callback. ImGui still reads its own buffer afterward.
    std::string buffer;
    Edit edit{draft, buffer, ImGui::GetFont(), ImGui::GetFontSize() / ImGui::GetFont()->FontSize, width, selectAll};
    const auto id = ImGui::GetID(label);
    if (ImGui::GetActiveID() != id) draft.wrap([&](auto from, auto to) { return edit.lineEnd(from, to); });
    buffer = draft.shown;
    // Shift+Enter starts a new line as Ctrl+Enter does. ImGui 1.75 only reads Ctrl for that, so stand it in.
    auto& io = ImGui::GetIO();
    const int enterKey = ImGui::GetKeyIndex(ImGuiKey_Enter);
    const bool shiftEnter = ImGui::GetActiveID() == id && io.KeyShift && !io.KeyCtrl && enterKey >= 0
        && ImGui::IsKeyPressed(enterKey);
    if (shiftEnter) io.KeyCtrl = true;
    const bool submit = ImGui::InputTextMultiline(label, buffer.data(), buffer.capacity() + 1, size,
        ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_NoUndoRedo
        | ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_NoHorizontalScroll
        | ImGuiInputTextFlags_CallbackCharFilter,
        [](ImGuiInputTextCallbackData* data) {
            auto& edit = *static_cast<Edit*>(data->UserData);
            auto& draft = edit.draft;
            // A key held while the box opens can send a character the font draws as "?", or a literal "?"
            // (Windows' stand-in for one it can't convert). Nothing a player writes starts with either.
            if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter) {
                const bool keep = data->EventChar == '\n'
                    || (data->EventChar >= 32 && edit.font->FindGlyphNoFallback(data->EventChar)
                        && !(data->EventChar == '?' && draft.text.empty() && !edit.typed));
                edit.typed |= keep;
                return keep ? 0 : 1;
            }
            if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                edit.buffer.resize(data->BufTextLen);
                data->Buf = edit.buffer.data();
                return 0;
            }
            if (edit.selectAll && *edit.selectAll) {
                *edit.selectAll = false;
                data->SelectionStart = 0;
                data->SelectionEnd = data->CursorPos = data->BufTextLen;
            }
            const std::string_view entered(data->Buf, data->BufTextLen);
            if (entered == draft.shown) {
                draft.moved(data->CursorPos);
                return 0;
            }
            const int cursor = draft.edited(entered, data->CursorPos);
            draft.wrap([&](auto from, auto to) { return edit.lineEnd(from, to); }, cursor);
            if (entered != draft.shown) {
                data->DeleteChars(0, data->BufTextLen);
                data->InsertChars(0, draft.shown.data(), draft.shown.data() + draft.shown.size());
                data->SelectionStart = data->SelectionEnd = data->CursorPos = draft.cursor;
            }
            return 0;
        }, &edit);
    if (shiftEnter) io.KeyCtrl = false;
    if (draft.text.empty() && !ImGui::IsItemActive()) {
        const auto start = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText({start.x + style.FramePadding.x, start.y + style.FramePadding.y},
            ImGui::GetColorU32(ImGuiCol_TextDisabled), hint);
    }
    return submit;
}

// The one trash can, the player's own artwork (assets/AscendTrash.png), white so each button can ink it. Render()
// sets it before anything is drawn.
ImTextureID trashTexture{};

// size is the icon's height and width: the artwork is centred in a square.
void paintTrash(ImDrawList& draw, ImVec2 centre, float size, ImU32 ink)
{
    if (!trashTexture) return;
    const float side = std::round(size);
    const ImVec2 min{std::floor(centre.x - side * .5f), std::floor(centre.y - side * .5f)};
    draw.AddImage(trashTexture, min, {min.x + side, min.y + side}, {0.f, 0.f}, {1.f, 1.f}, ink);
}

// In the middle of a 30px button whose corner is min.
void drawTrash(ImVec2 min, ImU32 ink)
{
    paintTrash(*ImGui::GetWindowDrawList(), {min.x + 15.f, min.y + 15.f}, 19.f, ink);
}

void paintTrainingNote(std::string_view note, ImVec4 ink, float width, bool strike = false)
{
    auto* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.f, 0.f});
    while (!note.empty()) {
        const char* start = note.data();
        const auto newline = note.find('\n');
        const char* end = start + std::min(newline, note.size());
        const char* wrap = start == end ? end
            : font->CalcWordWrapPositionA(size / font->FontSize, start, end, width);
        if (wrap == start && start != end) {
            ++wrap;
            while (wrap != end && (static_cast<unsigned char>(*wrap) & 0xc0) == 0x80) ++wrap;
        }
        ImGui::TextUnformatted(start, wrap);
        if (strike && wrap != start) {
            const auto low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
            const float y = std::floor((low.y + high.y) * .5f) + .5f;
            ImGui::GetWindowDrawList()->AddLine({low.x, y}, {high.x, y}, ImGui::GetColorU32(ink), 1.5f);
        }
        note.remove_prefix(static_cast<std::size_t>(wrap - start));
        if (wrap == end && !note.empty()) note.remove_prefix(1);
        else while (!note.empty() && note.front() == ' ') note.remove_prefix(1);
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

ImVec4 uiColor(training::UiColor color)
{
    return {color.r, color.g, color.b, 1};
}

// Christmas pairs holly green with the berry red: green marks switches, sliders, tab underlines and
// every other home tile, and red keeps selections, the logo and the primary action.
ImVec4 secondAccent(const Theme& theme)
{
    return theme.festive ? ImVec4{training::holiday::holly.r / 255.f, training::holiday::holly.g / 255.f,
                                  training::holiday::holly.b / 255.f, 1.f}
                         : theme.accent;
}

Theme uiTheme(int appearance, int accent, const training::CustomColor& customAccent = {}, bool christmas = false)
{
    const auto palette = training::menuPalette(appearance, accent, customAccent, christmas);
    return {uiColor(palette.background), uiColor(palette.panel), uiColor(palette.accent),
            uiColor(palette.text), uiColor(palette.secondary), palette.selection, palette.control,
            appearance != training::defaultAppearance,
            training::board::enabled && appearance == training::defaultAppearance, false, palette.festive};
}

ImVec4 blend(ImVec4 a, ImVec4 b, float amount)
{
    return {a.x + (b.x - a.x) * amount, a.y + (b.y - a.y) * amount,
            a.z + (b.z - a.z) * amount, 1};
}

ImU32 color(ImVec4 value)
{
    return ImGui::ColorConvertFloat4ToU32(value);
}

// A surface carrying some of the Menu Color. The board style keeps surfaces neutral and saves the
// Menu Color for solid selections, so only a full amount turns it on.
ImVec4 tinted(const Theme& theme, float amount)
{
    if (!theme.board) return blend(theme.panel, theme.accent, amount);
    if (amount >= 1.f) return blend(theme.accent, theme.text, std::min(1.f, amount - 1.f));
    return blend(theme.panel, theme.text, std::min(amount * .8f, .34f));
}

// The face of a card or panel section. Board cards sit a small neutral step above the panel.
ImVec4 cardTint(const Theme& theme, float amount)
{
    return theme.board ? blend(theme.panel, theme.text, std::min(amount * .3f, .09f)) : tinted(theme, amount);
}

// Lettering on a selection: dark on the board's solid fill, the usual text color on the older tint.
ImVec4 selectedInk(const Theme& theme)
{
    return theme.board ? uiColor(training::board::ink) : theme.text;
}

// Colors a primary button: solid Menu Color and dark lettering on the board, a strong tint before it.
// Pushes four colors.
void pushPrimary(const Theme& theme, float strength)
{
    const auto white = ImVec4{1, 1, 1, 1};
    ImGui::PushStyleColor(ImGuiCol_Button, theme.board ? theme.accent : tinted(theme, strength));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          theme.board ? blend(theme.accent, white, .13f) : tinted(theme, strength + .09f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                          theme.board ? blend(theme.accent, white, .23f) : tinted(theme, strength + .15f));
    ImGui::PushStyleColor(ImGuiCol_Text, selectedInk(theme));
}

constexpr float boardRounding = 3.f;

// Every fill, border and focus outline on the board shares one corner, so they line up.
float cornerRounding(const Theme& theme, float classic) { return theme.board ? boardRounding : classic; }

// An outline that covers the edge of the shape it marks. Whole pixels keep the fill from showing outside it.
void edgeOutline(ImDrawList& draw, ImVec2 min, ImVec2 max, ImU32 ink, float rounding)
{
    constexpr float stroke = 2.f;
    const ImVec2 from{std::floor(min.x) + .5f, std::floor(min.y) + .5f}, to{std::ceil(max.x) - .5f, std::ceil(max.y) - .5f};
    draw.AddRect(from, to, ink, std::max(0.f, rounding - stroke * .5f), ImDrawCornerFlags_All, stroke);
}

void fillGradient(ImDrawList& draw, ImVec2 min, ImVec2 max, ImVec4 top, ImVec4 bottom, float rounding,
                  ImDrawCornerFlags corners = ImDrawCornerFlags_All)
{
    if constexpr (training::board::enabled) {
        draw.AddRectFilled(min, max, color(top), std::min(rounding, boardRounding), corners);
        return;
    }
    const int first = draw.VtxBuffer.Size;
    draw.AddRectFilled(min, max, IM_COL32_WHITE, rounding, corners);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(
        &draw, first, draw.VtxBuffer.Size, min, {min.x, max.y}, color(top), color(bottom));
}

void outlineGradient(ImDrawList& draw, ImVec2 min, ImVec2 max, const Theme& theme, float rounding)
{
    if (theme.board) {
        draw.AddRect(min, max, color(uiColor(training::board::divider)), std::min(rounding, boardRounding));
        return;
    }
    const int first = draw.VtxBuffer.Size;
    draw.AddRect(min, max, IM_COL32_WHITE, rounding);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(&draw, first, draw.VtxBuffer.Size, min, {min.x, max.y},
        color(tinted(theme, .43f)), color(blend(theme.background, theme.accent, .17f)));
}

void controlFrame(ImDrawList& draw, ImVec2 min, ImVec2 max, ImVec4 face, const Theme& theme, float rounding)
{
    fillGradient(draw, min, max, face, blend(face, theme.background, theme.light ? .055f : .13f), rounding);
    if (!theme.board) outlineGradient(draw, min, max, theme, rounding);
}

float approachMenuValue(ImGuiID key, float target, float initial, float seconds, bool animate)
{
    auto& state = *ImGui::GetStateStorage();
    const float before = state.GetFloat(key, initial);
    if (before == target) return target;
    const float step = ImGui::GetIO().DeltaTime / seconds;
    const float value = animate ? before + std::clamp(target - before, -step, step) : target;
    state.SetFloat(key, value);
    return value;
}

struct ControlMotion { float highlight, press; };

ControlMotion controlMotion(ImGuiID id, bool highlighted, bool held, bool pressed, bool animate)
{
    const float highlight = approachMenuValue(id ^ 0x28b36ad7u, highlighted ? 1.f : 0.f, 0.f, .10f, animate);
    const auto key = id ^ 0x83db21f3u;
    if (pressed && animate) ImGui::GetStateStorage()->SetFloat(key, 1.f);
    const float press = approachMenuValue(key, held || pressed ? 1.f : 0.f, 0.f, held ? .045f : .12f, animate);
    return {highlight, press};
}

void fadeMenuVertices(ImDrawList& draw, int first, float opacity)
{
    for (int i = first; i < draw.VtxBuffer.Size; ++i) {
        auto& ink = draw.VtxBuffer[i].col;
        const auto alpha = static_cast<ImU32>((ink >> IM_COL32_A_SHIFT) * opacity + .5f);
        ink = (ink & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
    }
}

void fadeMenuBody(ImGuiWindow& window, int first, float opacity)
{
    fadeMenuVertices(*window.DrawList, first, opacity);
    for (auto* child : window.DC.ChildWindows)
        if (!(child->Flags & ImGuiWindowFlags_Popup)) fadeMenuBody(*child, 0, opacity);
}

void paintGlow(ImDrawList& draw, ImVec2 center, ImVec2 radius, ImVec4 tint)
{
    if constexpr (training::board::enabled) tint.w *= .36f; // Barely there on the plainer board style.
    constexpr int segments = 32;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    draw.PrimReserve(segments * 3, segments + 1);
    const auto first = draw._VtxCurrentIdx;
    draw.PrimWriteVtx(center, uv, color(tint));
    tint.w = 0.f;
    const auto edge = color(tint);
    for (int i = 0; i < segments; ++i) {
        const float angle = 2.f * IM_PI * i / segments;
        draw.PrimWriteVtx({center.x + radius.x * std::cos(angle), center.y + radius.y * std::sin(angle)}, uv, edge);
        draw.PrimWriteIdx(static_cast<ImDrawIdx>(first));
        draw.PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + i));
        draw.PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + (i + 1) % segments));
    }
}

ImU32 holidayInk(training::holiday::Rgb rgb, float alpha = 1.f)
{
    return IM_COL32(rgb.r, rgb.g, rgb.b, static_cast<int>(255.f * std::clamp(alpha, 0.f, 1.f)));
}

// Snow falls behind everything on the menu, and a low drift settles along the bottom edge.
void paintSnow(ImDrawList& draw, ImVec2 min, ImVec2 max, const Theme& theme, double seconds)
{
    namespace holiday = training::holiday;
    const float width = max.x - min.x, height = max.y - min.y;
    for (int i = 0; i < 90; ++i) {
        const auto flake = holiday::snowflake(i, seconds, width, height);
        draw.AddCircleFilled({min.x + flake.x, min.y + flake.y}, flake.radius,
                             holidayInk(holiday::snow, flake.alpha), 8);
    }
    const ImVec4 white{holiday::snow.r / 255.f, holiday::snow.g / 255.f, holiday::snow.b / 255.f, 1.f};
    const ImU32 drift = color(blend(theme.panel, white, .22f));
    // Deeper in the corners, and clear of the rounded window edge.
    constexpr float inset = 7.f;
    const float left = min.x + inset, span = width - 2.f * inset, floor = max.y - 2.f;
    const auto depth = [&](float x) {
        const float edge = std::min(x, span - x);
        return 3.f + 2.f * std::sin(x * .031f) + 1.2f * std::sin(x * .093f) + 9.f * std::exp(-edge / 55.f);
    };
    const int steps = std::max(1, static_cast<int>(span / 8.f));
    for (int i = 0; i < steps; ++i) {
        const float a = span * i / steps, b = span * (i + 1) / steps;
        draw.AddQuadFilled({left + a, floor - depth(a)}, {left + b, floor - depth(b)},
                           {left + b, floor}, {left + a, floor}, drift);
    }
}

// A string of colored bulbs looped along the top edge.
void paintStringLights(ImDrawList& draw, ImVec2 from, float width, double seconds)
{
    namespace holiday = training::holiday;
    const int count = std::max(1, static_cast<int>(width / 44.f));
    const float spacing = width / count;
    constexpr float sag = 5.f;
    for (int i = 0; i < count; ++i) {
        const float x = from.x + spacing * i;
        draw.AddBezierCurve({x, from.y}, {x + spacing * .25f, from.y + sag * 1.34f},
                            {x + spacing * .75f, from.y + sag * 1.34f}, {x + spacing, from.y},
                            holidayInk(holiday::wire), 1.5f);
        const ImVec2 socket{x + spacing * .5f, from.y + sag};
        const ImVec2 lamp{socket.x, socket.y + 5.f};
        const float glow = holiday::bulbGlow(i, seconds);
        draw.AddCircleFilled(lamp, 8.f, holidayInk(holiday::bulb(i), .10f * glow), 16);
        draw.AddRectFilled({socket.x - 1.5f, socket.y - 1.f}, {socket.x + 1.5f, socket.y + 2.f},
                           holidayInk(holiday::wire));
        draw.AddCircleFilled(lamp, 3.5f, holidayInk(holiday::bulb(i), glow), 12);
    }
}

// A Santa hat resting on the ball of the Ascend mark. The mark itself is drawn unchanged beneath it.
void paintSantaHat(ImDrawList& draw, ImVec2 brim, float width)
{
    namespace holiday = training::holiday;
    const float half = width * .5f;
    const ImVec2 tip{brim.x + width * .68f, brim.y - width * .36f};
    draw.PathLineTo({brim.x - half, brim.y});
    draw.PathBezierCurveTo({brim.x - half * .75f, brim.y - width * .62f}, {brim.x, brim.y - width * .86f},
                           {brim.x + half * .55f, brim.y - width * .66f});
    draw.PathLineTo(tip);
    draw.PathLineTo({brim.x + half, brim.y});
    draw.PathFillConvex(holidayInk(holiday::hat));
    draw.AddRectFilled({brim.x - half - 2.f, brim.y - 2.f}, {brim.x + half + 2.f, brim.y + 3.f},
                       holidayInk(holiday::snow), 2.5f);
    draw.AddCircleFilled(tip, width * .15f, holidayInk(holiday::snow), 12);
}

// Every menu icon texture carries a blurred copy of its own silhouette, so its glow follows its outline.
constexpr GUID iconGlowSlot{0x6f0c5c1e, 0x2d0b, 0x4c57, {0x9a, 0x41, 0x35, 0x7e, 0x1b, 0x88, 0xd2, 0x60}};
constexpr float iconGlowMargin = .36f; // Room around the icon on each side, as a share of its size.

ImTextureID iconGlow(ImTextureID icon)
{
    if (!icon) return nullptr;
    ID3D11ShaderResourceView* glow = nullptr;
    UINT bytes = sizeof(glow);
    if (FAILED(static_cast<ID3D11ShaderResourceView*>(icon)->GetPrivateData(iconGlowSlot, &bytes, &glow)) || !glow) return nullptr;
    glow->Release(); // The icon still holds it.
    return glow;
}

void paintIconGlow(ImDrawList& draw, ImVec2 origin, ImVec2 size, const Theme& theme, ImTextureID glow)
{
    if (!glow) return;
    auto tint = theme.accent;
    tint.w *= theme.light ? .16f : training::board::enabled ? .20f : .32f;
    const Dithered dithered{draw, theme.panel};
    const ImVec2 margin{size.x * iconGlowMargin, size.y * iconGlowMargin};
    draw.AddImage(glow, {origin.x - margin.x, origin.y - margin.y},
                  {origin.x + size.x + margin.x, origin.y + size.y + margin.y}, {0, 0}, {1, 1}, color(tint));
}

void paintIconGlow(ImDrawList& draw, ImVec2 origin, float size, const Theme& theme, ImTextureID glow)
{
    paintIconGlow(draw, origin, ImVec2{size, size}, theme, glow);
}

constexpr float brandLogoAspect = 2.f;
constexpr float pageTitleSize = 30.f;
constexpr float sectionTitleSize = 24.f;
constexpr std::array menuHeadingSizes{18.f, 22.f, sectionTitleSize, 26.f, pageTitleSize, 32.f};
constexpr std::array brandFontSizes{15.f, 20.f, 30.f, 40.f};
constexpr int brandFontCount = static_cast<int>(brandFontSizes.size());
// Barlow Semi Condensed, large enough to read from a seat. Headings grow by the same step.
constexpr float boardBodySize = 22.f;
constexpr float boardTypeScale = 1.2f;

// The body typeface in bold, or nothing when it wasn't baked.
ImFont* boldBodyFont(const ImFontAtlas* atlas)
{
    constexpr int index = static_cast<int>(menuHeadingSizes.size()) + brandFontCount + 1;
    return training::board::enabled && atlas && atlas->TexID && atlas->Fonts.Size > index ? atlas->Fonts[index] : nullptr;
}

// Puts the board's body typeface on for as long as it lives.
struct BodyFont {
    bool pushed = false;
    explicit BodyFont(const ImFontAtlas* atlas)
    {
        constexpr int index = static_cast<int>(menuHeadingSizes.size()) + brandFontCount;
        if (!training::board::enabled || !atlas || !atlas->TexID || atlas->Fonts.Size <= index) return;
        ImGui::PushFont(atlas->Fonts[index]);
        pushed = true;
    }
    ~BodyFont() { if (pushed) ImGui::PopFont(); }
    BodyFont(const BodyFont&) = delete;
    BodyFont& operator=(const BodyFont&) = delete;
};

void buttonGlyph(ImDrawList& draw, ImVec2 center, int button, const Theme& theme, bool playStation,
                 ImTextureID stickIcon = nullptr, ImTextureID playStationIcon = nullptr);
