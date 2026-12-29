// The parts every Stats page is built from: the row of headline numbers, the trend line and the list of setups.
// Included in TrainingWindow.cpp's anonymous namespace.

std::string statsDate(std::int64_t when)
{
    const std::time_t time = static_cast<std::time_t>(when);
    std::tm local{};
    localtime_s(&local, &time);
    char text[24];
    std::strftime(text, sizeof(text), "%b ", &local);
    return std::string{text} + std::to_string(local.tm_mday);
}

std::string statsPracticed(std::int64_t seconds)
{
    if (seconds < 60) return std::to_string(seconds) + " s";
    const auto minutes = (seconds + 30) / 60;
    return minutes < 60 ? std::to_string(minutes) + " min"
        : std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
}

std::string oneDecimal(float value)
{
    char text[24];
    std::snprintf(text, sizeof(text), "%.1f", value);
    return text;
}

ImU32 statsHairline(const Theme& theme) { return color(blend(theme.panel, theme.text, .13f)); }

void statsRight(float edge, float y, const std::string& text, ImU32 tint)
{
    ImGui::GetWindowDrawList()->AddText({edge - ImGui::CalcTextSize(text.c_str()).x, y}, tint, text.c_str());
}

struct StatsFigure { const char* label; std::string value; SummaryDelta delta; };

// Headline numbers, split by hairlines like the rest of the board.
void statsFigures(const Theme& theme, HeadingFont headings, std::span<const StatsFigure> figures, float width)
{
    auto& draw = *ImGui::GetWindowDrawList();
    const auto muted = color(theme.secondary), ink = color(theme.text);
    const auto top = ImGui::GetCursorScreenPos();
    const float column = std::floor(width / static_cast<float>(figures.size()));
    constexpr float height = 78.f;
    for (std::size_t i = 0; i < figures.size(); ++i) {
        const auto& f = figures[i];
        const float x = top.x + column * static_cast<float>(i) + (i ? 18.f : 0.f);
        if (i) draw.AddLine({x - 18.f, top.y + 6.f}, {x - 18.f, top.y + height - 8.f}, statsHairline(theme));
        draw.AddText({x, top.y}, muted, f.label);
        headings.paint(draw, f.value, 30.f, {x, top.y + 28.f}, ink);
        if (f.delta.text.empty()) continue;
        const float deltaX = x + headings.width(f.value, 30.f) + 14.f, deltaY = top.y + 36.f;
        const float mid = deltaY + ImGui::GetFontSize() * .5f, s = f.delta.tone > 0 ? 1.f : -1.f;
        const ImVec4 tone = f.delta.tone > 0 ? heatmapInk(theme, true) : f.delta.tone < 0 ? heatmapInk(theme, false) : theme.secondary;
        if (f.delta.tone)
            draw.AddTriangleFilled({deltaX, mid + s * 3.5f}, {deltaX + 8.f, mid + s * 3.5f}, {deltaX + 4.f, mid - s * 3.5f}, color(tone));
        draw.AddText({deltaX + (f.delta.tone ? 13.f : 0.f), deltaY}, f.delta.tone ? color(tone) : muted, f.delta.text.c_str());
    }
    ImGui::Dummy({width, height});
    menuRowDivider(theme, width);
}

inline constexpr float statsPlotTop = 46.f, statsPlotHeight = 130.f, statsChartHeight = statsPlotTop + statsPlotHeight + 56.f;

struct StatsTrendPoint {
    std::int64_t start = 0, end = 0;
    std::optional<float> value; // Empty when too little was played to say.
    std::string note;           // What hovering it says after the dates.
};

// One series, so the title says what the line is. Percentages run to 100, anything else to a round number above its highest.
void statsTrend(MenuInteraction& menu, const Theme& theme, HeadingFont headings, const char* title, const char* empty,
                std::span<const StatsTrendPoint> trend, bool percent, ImVec2 origin, float width)
{
    auto& draw = *ImGui::GetWindowDrawList();
    const auto muted = color(theme.secondary), ink = color(theme.text), line = color(theme.accent);
    headings.paint(draw, title, 22.f, origin, ink);
    const float x0 = origin.x + 60.f, x1 = origin.x + width - 12.f, y0 = origin.y + statsPlotTop, y1 = y0 + statsPlotHeight;
    float most = 100.f;
    if (!percent) {
        most = 4.f;
        for (const auto& t : trend) while (t.value && *t.value > most) most *= most < 10.f ? 2.5f : 2.f;
    }
    const auto words = [&](float value) { return std::to_string(std::lround(value)) + (percent ? "%" : ""); };
    for (const float share : {0.f, .5f, 1.f}) {
        const float y = std::floor(y1 - statsPlotHeight * share) + .5f;
        draw.AddLine({x0, y}, {x1, y}, statsHairline(theme));
        statsRight(x0 - 10.f, y - ImGui::GetFontSize() * .5f, words(most * share), muted);
    }
    const float step = (x1 - x0) / static_cast<float>(trend.size());
    const auto point = [&](std::size_t i) {
        return ImVec2{x0 + step * (static_cast<float>(i) + .5f), y1 - statsPlotHeight * std::min(1.f, *trend[i].value / most)};
    };
    std::vector<std::size_t> shown;
    for (std::size_t i = 0; i < trend.size(); ++i) if (trend[i].value) shown.push_back(i);
    for (std::size_t i = 1; i < shown.size(); ++i) draw.AddLine(point(shown[i - 1]), point(shown[i]), line, 2.f);
    for (const auto i : shown) {
        draw.AddCircleFilled(point(i), 6.f, color(theme.background), 20);
        draw.AddCircleFilled(point(i), 4.f, line, 20);
    }
    // Only the latest point is labelled. Hovering names any other.
    std::optional<std::size_t> named = shown.empty() ? std::nullopt : std::optional{shown.back()};
    const auto mouse = ImGui::GetIO().MousePos;
    if (!menu.controller() && ImGui::IsWindowHovered() && mouse.y >= y0 - 8.f && mouse.y <= y1 + 24.f)
        for (const auto i : shown) if (std::abs(mouse.x - point(i).x) <= step * .5f) {
            named = i;
            draw.AddLine({point(i).x, y0}, {point(i).x, y1}, color(blend(theme.panel, theme.text, .3f)));
            draw.AddCircleFilled(point(i), 5.5f, line, 20);
            statsRight(x1, origin.y + 2.f, statsDate(trend[i].start) + " to " + statsDate(trend[i].end - 1) + ":  " + trend[i].note, muted);
        }
    if (shown.size() < 2) {
        const auto size = ImGui::CalcTextSize(empty);
        draw.AddText({(x0 + x1 - size.x) * .5f, y0 + statsPlotHeight * .25f - size.y * .5f}, muted, empty);
    }
    if (named) {
        const auto p = point(*named);
        const auto text = words(*trend[*named].value);
        const float w = headings.width(text, 18.f);
        const bool above = p.y - 28.f >= y0 - 12.f;
        headings.paint(draw, text, 18.f, {std::clamp(p.x - w * .5f, x0, x1 - w), above ? p.y - 28.f : p.y + 10.f}, ink);
    }
    draw.AddText({x0, y1 + 10.f}, muted, statsDate(trend.front().start).c_str());
    statsRight(x1, y1 + 10.f, "Today", muted);
}

struct StatsSetup { std::string name; int made = 0, tried = 0; };

// The setups that go worst, lowest first. Returns the height used.
float statsSetups(const Theme& theme, HeadingFont headings, const char* title, const char* empty, std::span<const StatsSetup> setups,
                  ImVec2 origin, float width, std::size_t most)
{
    auto& draw = *ImGui::GetWindowDrawList();
    const auto muted = color(theme.secondary), ink = color(theme.text);
    headings.paint(draw, title, 22.f, origin, ink);
    float at = origin.y + 42.f;
    if (setups.empty()) {
        draw.AddText({origin.x, at}, muted, empty);
        return at + 30.f - origin.y;
    }
    for (std::size_t i = 0; i < std::min(most, setups.size()); ++i) {
        const auto& s = setups[i];
        if (i) draw.AddLine({origin.x, at - 8.f}, {origin.x + width, at - 8.f}, statsHairline(theme));
        const auto rate = training::successRate(s.made, s.tried, training::minimumAverageShots);
        const float rateX = origin.x + width;
        draw.PushClipRect({origin.x, at - 4.f}, {rateX - 58.f, at + 30.f}, true);
        draw.AddText({origin.x, at}, ink, s.name.c_str());
        draw.PopClipRect();
        statsRight(rateX, at, rate ? summaryPercent(*rate) : "--", rate ? ink : muted);
        at += 37.f;
    }
    return at - origin.y;
}
