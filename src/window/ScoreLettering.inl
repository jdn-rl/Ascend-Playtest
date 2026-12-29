// The slanted lettering of the Freestyle HUD, drawn on the menu from the same atlas. Included by TrainingWindow.cpp.

const ImVec4 scoreGold{.98f, .74f, .28f, 1.f};

std::string scoreCommas(int value)
{
    auto text = std::to_string(value);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(static_cast<std::size_t>(i), ",");
    return text;
}

// The big set holds only the score's digits, and small lettering samples a halved copy so it doesn't shimmer.
const training::score::atlas::GlyphSet& letteringSet(std::string_view text, float px)
{
    namespace atlas = training::score::atlas;
    if (px > 40.f && text.find_first_not_of(atlas::bigChars) == std::string_view::npos) return atlas::big;
    return px > 34.f ? atlas::text : atlas::tiny;
}

int letteringGlyph(const training::score::atlas::GlyphSet& set, char ch)
{
    namespace atlas = training::score::atlas;
    if (&set == &atlas::big) return static_cast<int>(std::string_view(atlas::bigChars).find(ch));
    const int code = std::toupper(static_cast<unsigned char>(ch));
    return code >= 32 && code < 96 ? code - 32 : '?' - 32;
}

float letteringAdvance(const training::score::atlas::GlyphSet& set, int glyph)
{
    namespace atlas = training::score::atlas;
    if (&set == &atlas::big) return static_cast<float>(atlas::bigAdvances[glyph]);
    return atlas::textAdvances[glyph] * (&set == &atlas::tiny ? .5f : 1.f);
}

// px is the pixel height of the lettering.
float letteringWidth(std::string_view text, float px, ImTextureID font)
{
    if (!font) return ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0.f, text.data(), text.data() + text.size()).x;
    const auto& set = letteringSet(text, px);
    float total = 0.f;
    for (char ch : text) total += letteringAdvance(set, letteringGlyph(set, ch));
    return total * px / set.fontPixels;
}

// A soft shadow, a glow in the ink's own color, a thin round edge, the face and then a lighter top, as in the game.
void paintLettering(ImDrawList& draw, ImTextureID font, std::string_view text, float x, float mid, float px, ImVec4 ink,
                    float glow)
{
    namespace atlas = training::score::atlas;
    if (!font) {
        draw.AddText(ImGui::GetFont(), px, {x, mid - px * .5f}, ImGui::ColorConvertFloat4ToU32(ink), text.data(),
                     text.data() + text.size());
        return;
    }
    const auto& set = letteringSet(text, px);
    const float unit = px / set.fontPixels;
    constexpr float side = 2048.f;
    const ImVec4 shadow{.05f, .04f, .03f, 1.f};
    const auto paint = [&](int layer, ImVec4 tint, float opacity, float drop) {
        tint.w = opacity;
        float left = x;
        for (char ch : text) {
            const int glyph = letteringGlyph(set, ch);
            const float advance = letteringAdvance(set, glyph);
            if (ch != ' ') {
                const float cut = advance + 2.f * set.pad;
                const ImVec2 from{left - set.pad * unit, mid - set.cellHeight * unit * .5f + drop};
                const ImVec2 cell{static_cast<float>(glyph % set.columns * set.cellWidth),
                                  static_cast<float>(set.y + (layer * set.rows + glyph / set.columns) * set.cellHeight)};
                draw.AddImage(font, from, {from.x + cut * unit, from.y + set.cellHeight * unit},
                              {cell.x / side, cell.y / side}, {(cell.x + cut) / side, (cell.y + set.cellHeight) / side},
                              ImGui::ColorConvertFloat4ToU32(tint));
            }
            left += advance * unit;
        }
    };
    const int edge = set.shines ? atlas::outline : atlas::outline - 1;
    const int halo = set.shines ? atlas::halo : atlas::halo - 1;
    paint(halo, shadow, .6f, .05f * px);
    if (glow > 0.f) paint(halo, ink, std::min(1.f, glow), 0.f);
    paint(edge, shadow, .72f, 0.f);
    paint(atlas::face, ink, 1.f, 0.f);
    if (set.shines) paint(atlas::shine, {ink.x + (1.f - ink.x) * .6f, ink.y + (1.f - ink.y) * .6f, ink.z + (1.f - ink.z) * .6f, 1.f}, 1.f, 0.f);
}
