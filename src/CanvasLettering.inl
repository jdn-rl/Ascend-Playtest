// The arcade lettering of the Freestyle score: a soft shadow, an edge in the face's color and a lighter top.
// Included inside AscendTraining::Draw, by the HUDs that draw with it.
constexpr training::UiColor shadow{.05f, .04f, .03f}, white{1.f, 1.f, 1.f};
namespace lettering = training::score::atlas;
const bool lettered = scoreFont_ && scoreFont_->IsLoadedForCanvas();
// Sizes are the pixel height of the font. The big set holds only the score's digits, drawn from a sharper source;
// small lettering samples a halved copy, so that it doesn't shimmer.
const auto glyphSet = [&](std::string_view text, float px) -> const lettering::GlyphSet& {
    if (px > 40.f && text.find_first_not_of(lettering::bigChars) == std::string_view::npos) return lettering::big;
    return px > 34.f ? lettering::text : lettering::tiny;
};
const auto glyphOf = [](const lettering::GlyphSet& set, char ch) {
    if (&set == &lettering::big) return static_cast<int>(std::string_view(lettering::bigChars).find(ch));
    const int code = std::toupper(static_cast<unsigned char>(ch));
    return code >= 32 && code < 96 ? code - 32 : '?' - 32;
};
const auto advanceOf = [&](const lettering::GlyphSet& set, int glyph) {
    if (&set == &lettering::big) return static_cast<float>(lettering::bigAdvances[glyph]);
    return lettering::textAdvances[glyph] * (&set == &lettering::tiny ? .5f : 1.f);
};
const auto width = [&](const std::string& text, float px) {
    if (!lettered) return textSize(text, px / 21.6f, false, bold).X;
    const auto& set = glyphSet(text, px);
    float total = 0.f;
    for (char ch : text) total += advanceOf(set, glyphOf(set, ch));
    return total * px / set.fontPixels;
};
// A soft shadow for bright skies, a glow in the ink's own color, a thin round edge, the face and then a lighter top.
const auto glowing = [&](const std::string& text, float x, float mid, float px, training::UiColor ink, float alpha, float glow) {
    if (!lettered) {
        fade = alpha * alpha;
        textAt(text, x + .06f * px, mid + .06f * px, px / 21.6f, canvasColor(shadow), false, bold);
        fade = alpha;
        textAt(text, x, mid, px / 21.6f, canvasColor(ink), false, bold);
        fade = 1.f;
        return;
    }
    const auto& set = glyphSet(text, px);
    const float unit = px / set.fontPixels;
    const auto paint = [&](int layer, training::UiColor color, float opacity, float drop) {
        float left = x;
        canvas.SetColor(255, 255, 255, 255);
        for (char ch : text) {
            const int glyph = glyphOf(set, ch);
            const float advance = advanceOf(set, glyph);
            if (ch != ' ') {
                const float cut = advance + 2.f * set.pad;
                canvas.SetPosition(Vector2F{left - set.pad * unit, mid - set.cellHeight * unit * .5f + drop});
                canvas.DrawTile(scoreFont_.get(), cut * unit, set.cellHeight * unit,
                    float(glyph % set.columns * set.cellWidth),
                    float(set.y + (layer * set.rows + glyph / set.columns) * set.cellHeight),
                    cut, float(set.cellHeight), tileColor(color, opacity), 0, 2);
            }
            left += advance * unit;
        }
    };
    const int edge = set.shines ? lettering::outline : lettering::outline - 1;
    const int halo = set.shines ? lettering::halo : lettering::halo - 1;
    // Layers overlap, so the ones underneath fade faster than the face.
    paint(halo, shadow, .6f * alpha * alpha, .05f * px);
    if (glow > 0.f) paint(halo, ink, std::min(1.f, glow) * alpha * alpha, 0.f);
    paint(edge, shadow, .72f * alpha * alpha, 0.f);
    paint(lettering::face, ink, alpha, 0.f);
    if (set.shines) paint(lettering::shine, training::blendColor(ink, white, .6f), alpha, 0.f);
};
