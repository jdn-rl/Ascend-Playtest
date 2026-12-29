// Shared building blocks for result screens. Included in TrainingWindow.cpp's anonymous
// namespace, so it can use Theme, HeadingFont and the paint helpers.
//
//   SummaryView view{theme, headings, trophyTexture, flameTexture, width};
//   view.headline({...});                      one result, with its record on the right
//   view.stats(stats);                         two to four labelled numbers in one panel
//   view.comparison("Compared with", {"Shooting", "First try"}, rows);
//   view.records(records);                     personal bests, gold when just beaten
//
// Each call draws at the cursor, advances it, and draws nothing when it has nothing to show.
struct SummaryDelta {
    std::string text;
    int tone = 0; // 1 improved, -1 worse, 0 neither
};

struct SummaryStat {
    std::string label, value, detail;
    SummaryDelta delta;     // Says what it compares with, e.g. "+9% vs last run".
    int icon = 0;           // paintMetricIcon kind
};

struct SummaryHeadline {
    std::string label, value, detail;
    std::string record;      // "Best: 25 goals"
    bool newBest = false;
    std::string previous;    // "Previous best: 19", shown with a new best
};

struct SummaryRow {
    std::string label;                                     // "Last 7 days"
    std::vector<std::pair<std::string, SummaryDelta>> cells; // earlier value, change since then
};

struct SummaryRecord {
    std::string label, value;
    bool isNew = false;
};

// "+9% vs last run". Rounds first, so the sign always agrees with the digits shown.
SummaryDelta summaryDelta(float current, float earlier, const char* unit = "%", const char* suffix = "",
                          bool neutral = false)
{
    const int change = static_cast<int>(std::lround(current) - std::lround(earlier));
    char text[64];
    if (change) std::snprintf(text, sizeof(text), "%+d%s%s", change, unit, suffix);
    else std::snprintf(text, sizeof(text), "Same%s", *suffix ? suffix : "");
    return {text, neutral || !change ? 0 : change > 0 ? 1 : -1};
}

std::string summaryPercent(float value)
{
    return std::to_string(std::lround(value)) + "%";
}

std::string summaryClock(double seconds)
{
    const int total = std::max(0, static_cast<int>(std::lround(seconds)));
    char text[24];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

class SummaryView {
public:
    SummaryView(const Theme& theme, HeadingFont headings, ImTextureID trophy, ImTextureID flame, float width)
        : theme_(theme), headings_(headings), trophy_(trophy), flame_(flame), width_(width) {}

    void headline(const SummaryHeadline& h)
    {
        auto& draw = *ImGui::GetWindowDrawList();
        const float height = h.newBest ? 92.f : 84.f;
        const auto min = ImGui::GetCursorScreenPos();
        const ImVec2 max{min.x + width_, min.y + height};
        fillGradient(draw, min, max, cardTint(theme_, .20f), cardTint(theme_, .09f), 12.f);
        draw.AddRect(min, max, h.newBest ? gold(.85f) : color(tinted(theme_, .34f)),
                     12.f, ImDrawCornerFlags_All, h.newBest ? 1.6f : 1.f);
        text(draw, {min.x + pad, min.y + 12.f}, h.label, theme_.secondary);
        const ImVec2 value{min.x + pad, min.y + height - 48.f};
        headings_.paint(draw, h.value, 32.f, value, color(theme_.text));
        if (!h.detail.empty())
            text(draw, {value.x + headings_.width(h.value, 32.f) + 12.f, value.y + 14.f}, h.detail, theme_.secondary);

        if (h.newBest) {
            const char* badge = "New best";
            const float badgeW = headings_.width(badge, 18.f) + 44.f;
            const ImVec2 at{max.x - pad - badgeW, min.y + 14.f};
            draw.AddRectFilled(at, {at.x + badgeW, at.y + 30.f}, gold(1.f), 8.f);
            if (trophy_) draw.AddImage(trophy_, {at.x + 9.f, at.y + 7.f}, {at.x + 25.f, at.y + 23.f},
                                       {0, 0}, {1, 1}, IM_COL32(40, 28, 0, 255));
            headings_.paint(draw, badge, 18.f, {at.x + 32.f, at.y + 5.f}, IM_COL32(32, 22, 0, 255));
            rightText(draw, max.x - pad, min.y + 58.f, h.previous, theme_.secondary);
        } else if (!h.record.empty()) {
            const float recordW = ImGui::CalcTextSize(h.record.c_str()).x;
            const float y = min.y + 12.f;
            if (trophy_) draw.AddImage(trophy_, {max.x - pad - recordW - 24.f, y}, {max.x - pad - recordW - 8.f, y + 16.f});
            text(draw, {max.x - pad - recordW, y}, h.record, theme_.text);
        }
        advance(min, height);
    }

    void stats(const std::vector<SummaryStat>& items)
    {
        if (items.empty()) return;
        auto& draw = *ImGui::GetWindowDrawList();
        const bool details = std::ranges::any_of(items, [](const auto& s) { return !s.detail.empty(); });
        const bool deltas = std::ranges::any_of(items, [](const auto& s) { return !s.delta.text.empty(); });
        const float height = 70.f + (details ? 20.f : 0.f) + (deltas ? 20.f : 0.f);
        const auto min = surface(height);
        const float column = width_ / static_cast<float>(items.size());
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& stat = items[i];
            const float x = min.x + column * static_cast<float>(i);
            if (i) draw.AddLine({x, min.y + 14.f}, {x, min.y + height - 14.f}, color(tinted(theme_, .20f)));
            const float left = x + pad;
            if (stat.icon == 2 && flame_) paintIcon(draw, flame_, {left - 1.f, min.y + 11.f}, 19.f, theme_);
            else paintMetricIcon(draw, {left, min.y + 12.f}, 17.f, stat.icon, color(theme_.accent));
            text(draw, {left + 24.f, min.y + 12.f}, stat.label, theme_.secondary);
            headings_.paint(draw, stat.value, 26.f, {left, min.y + 34.f}, color(theme_.text));
            float y = min.y + 66.f;
            if (details) {
                text(draw, {left, y}, stat.detail, theme_.secondary);
                y += 20.f;
            }
            if (!stat.delta.text.empty()) change(draw, {left, y}, stat.delta);
        }
        advance(min, height);
    }

    void comparison(const char* title, const std::vector<std::string>& columns, const std::vector<SummaryRow>& rows)
    {
        if (rows.empty() || columns.empty()) return;
        auto& draw = *ImGui::GetWindowDrawList();
        const float height = 40.f + 24.f * static_cast<float>(rows.size());
        const auto min = surface(height);
        const float first = width_ * .30f;
        const float column = (width_ - first) / static_cast<float>(columns.size());
        text(draw, {min.x + pad, min.y + 10.f}, title, theme_.secondary);
        for (std::size_t c = 0; c < columns.size(); ++c)
            text(draw, {min.x + first + column * c, min.y + 10.f}, columns[c], theme_.secondary);
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const float y = min.y + 34.f + 24.f * static_cast<float>(r);
            text(draw, {min.x + pad, y}, rows[r].label, theme_.text);
            for (std::size_t c = 0; c < columns.size() && c < rows[r].cells.size(); ++c) {
                const auto& [was, delta] = rows[r].cells[c];
                if (was.empty()) continue;
                const float x = min.x + first + column * c;
                change(draw, {x, y}, delta);
                text(draw, {x + 66.f, y}, was, theme_.secondary);
            }
        }
        advance(min, height);
    }

    void records(const std::vector<SummaryRecord>& items, const char* title = "Your records",
                 const std::string& note = {}, bool streaks = false)
    {
        if (items.empty()) return;
        auto& draw = *ImGui::GetWindowDrawList();
        constexpr float height = 58.f;
        const auto min = surface(height);
        // A continued list has no title, so it repeats no icon either.
        if (streaks && *title) paintIcon(draw, flame_, {min.x + pad - 1.f, min.y + 19.f}, 20.f, theme_);
        else if (!streaks && trophy_) draw.AddImage(trophy_, {min.x + pad, min.y + 20.f}, {min.x + pad + 18.f, min.y + 38.f});
        text(draw, {min.x + pad + 26.f, min.y + (note.empty() ? 21.f : 12.f)}, title, theme_.text);
        if (!note.empty()) text(draw, {min.x + pad + 26.f, min.y + 31.f}, note, theme_.secondary);
        const float first = width_ * .30f;
        const float column = (width_ - first) / static_cast<float>(items.size());
        for (std::size_t i = 0; i < items.size(); ++i) {
            const float x = min.x + first + column * static_cast<float>(i);
            const bool flame = flame_ && std::string_view{items[i].label} == "Best streak";
            if (flame) paintIcon(draw, flame_, {x - 1.f, min.y + 5.f}, 18.f, theme_);
            text(draw, {x + (flame ? 21.f : 0.f), min.y + 6.f}, items[i].label, theme_.secondary);
            headings_.paint(draw, items[i].value, 18.f, {x, min.y + 30.f}, items[i].isNew ? gold(1.f) : color(theme_.text));
            if (items[i].isNew) {
                const float tagX = x + headings_.width(items[i].value, 18.f) + 8.f;
                const float tagW = ImGui::CalcTextSize("New").x + 12.f;
                const float tagTop = min.y + 29.f;
                draw.AddRect({tagX, tagTop}, {tagX + tagW, tagTop + ImGui::GetFontSize() + 2.f}, gold(.9f), 6.f);
                text(draw, {tagX + 6.f, tagTop + 1.f}, "New", goldInk());
            }
        }
        advance(min, height);
    }

    // A quiet panel for mode-specific content. Pair with advance().
    ImVec2 surface(float height)
    {
        auto& draw = *ImGui::GetWindowDrawList();
        const auto min = ImGui::GetCursorScreenPos();
        const ImVec2 max{min.x + width_, min.y + height};
        draw.AddRectFilled(min, max, color(blend(theme_.background, theme_.panel, .45f)), 10.f);
        draw.AddRect(min, max, color(tinted(theme_, .20f)), 10.f);
        return min;
    }

    void advance(ImVec2 min, float height)
    {
        ImGui::SetCursorScreenPos(min);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.f, gap});
        ImGui::Dummy({width_, height});
        ImGui::PopStyleVar();
        height_ += height + (height_ > 0.f ? gap : 0.f);
    }

    float width() const { return width_; }
    float height() const { return height_; } // Everything drawn so far, gaps included.
    const HeadingFont& headings() const { return headings_; }

    static constexpr float pad = 14.f, gap = 8.f;

private:
    static void text(ImDrawList& draw, ImVec2 at, std::string_view value, ImVec4 ink)
    {
        draw.AddText(at, color(ink), value.data(), value.data() + value.size());
    }
    static void rightText(ImDrawList& draw, float right, float y, const std::string& value, ImVec4 ink)
    {
        text(draw, {right - ImGui::CalcTextSize(value.c_str()).x, y}, value, ink);
    }
    ImVec4 goldInk() const { return theme_.light ? ImVec4{.54f, .36f, 0.f, 1.f} : ImVec4{1.f, .82f, .25f, 1.f}; }
    ImU32 gold(float strength) const { return color(blend(theme_.panel, goldInk(), strength)); }

    // Colour is backed by a direction mark, so the change never relies on hue alone.
    void change(ImDrawList& draw, ImVec2 at, const SummaryDelta& delta) const
    {
        const ImVec4 ink = delta.tone > 0 ? (theme_.light ? ImVec4{.08f, .47f, .25f, 1.f} : ImVec4{.30f, .88f, .56f, 1.f})
            : delta.tone < 0 ? (theme_.light ? ImVec4{.72f, .17f, .17f, 1.f} : ImVec4{1.f, .47f, .47f, 1.f})
            : theme_.secondary;
        if (delta.tone) {
            const float mid = at.y + ImGui::GetFontSize() * .5f, s = delta.tone > 0 ? 1.f : -1.f;
            const ImVec2 a{at.x, mid + s * 3.5f}, b{at.x + 8.f, mid + s * 3.5f}, c{at.x + 4.f, mid - s * 3.5f};
            draw.AddTriangleFilled(a, b, c, color(ink));
            at.x += 13.f;
        }
        text(draw, at, delta.text, ink);
    }

    const Theme& theme_;
    HeadingFont headings_;
    ImTextureID trophy_;
    ImTextureID flame_ = nullptr;
    float width_;
    float height_ = 0.f;
};

// Where the shots went, beside the zones missed most often.
void paintShotMap(SummaryView& view, const training::RunSummary& s, const Theme& theme)
{
    if (!s.hasHeatmap || s.sessionHeatmap.empty()) return;
    auto& draw = *ImGui::GetWindowDrawList();
    constexpr float height = 150.f, pad = SummaryView::pad;
    const auto min = view.surface(height);
    const float leftW = std::floor(view.width() * .5f);
    const float goalW = leftW - pad * 2.f;
    const float ratio = (training::goalHeight * 1.31f) / (2.f * training::goalHalfWidth * 1.24f);
    const float goalH = std::min(height - 44.f, goalW * ratio);
    const ImVec2 goal{min.x + pad, min.y + 32.f};
    draw.AddText({min.x + pad, min.y + 9.f}, color(theme.secondary),
                 training::playtestBuild ? "Where your shots went" : "Goal Placement");
    const auto tint = training::resolveBlockerColor(s.blockerColor, s.customBlockerColor);
    const auto gap = training::targetOpening(s.openingDifficulty, 3, false, 2);
    std::optional<training::GoalTargetSpot> target;
    if (s.openingTarget) target = training::goalTargetEdgeSpot(s.openingDifficulty, .25f, true);
    paintGoal(draw, goal, {goalW, goalH}, theme, target ? training::goalMouth : gap, nullptr,
              {tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 1.f}, blend(theme.background, theme.panel, .2f), true,
              s.sessionHeatmap, std::nullopt, std::nullopt, false, target);
    draw.AddLine({goal.x, goal.y + goalH}, {goal.x + goalW, goal.y + goalH}, color(blend(theme.panel, theme.secondary, .45f)));

    const float x = min.x + leftW + 8.f, w = view.width() - leftW - 8.f - pad;
    draw.AddText({x, min.y + 9.f}, color(theme.secondary), "Most common misses");
    if (s.commonMisses.empty()) {
        draw.AddText({x, min.y + 36.f}, color(theme.text), "No shots missed the target.");
    } else {
        const int top = std::max(1, s.commonMisses.front().count);
        float y = min.y + 34.f;
        for (std::size_t i = 0; i < std::min<std::size_t>(3, s.commonMisses.size()); ++i, y += 37.f) {
            const auto& zone = s.commonMisses[i];
            const auto count = std::to_string(zone.count) + (zone.count == 1 ? " miss" : " misses");
            draw.AddText({x, y}, color(theme.text), zone.label.c_str());
            draw.AddText({x + w - ImGui::CalcTextSize(count.c_str()).x, y}, color(theme.secondary), count.c_str());
            draw.AddRectFilled({x, y + 20.f}, {x + w, y + 26.f}, color(blend(theme.panel, theme.secondary, .18f)), 3.f);
            draw.AddRectFilled({x, y + 20.f}, {x + std::max(6.f, w * zone.count / top), y + 26.f},
                               color(heatmapInk(theme, false)), 3.f);
        }
    }
    view.advance(min, height);
}

// "Flip Resets: 3", most frequent first.
void paintGoalMix(SummaryView& view, const training::RunSummary& s, const Theme& theme)
{
    std::vector<std::pair<int, const char*>> types;
    if (s.showShotTypes)
        for (std::size_t i = 0; i < s.shotTypeCounts.size(); ++i)
            if (s.shotTypeCounts[i] > 0) types.emplace_back(s.shotTypeCounts[i], training::aerialShotTypeNames[i]);
    if (types.empty()) return;
    std::ranges::stable_sort(types, std::greater{}, [](const auto& type) { return type.first; });
    auto& draw = *ImGui::GetWindowDrawList();
    constexpr float pad = SummaryView::pad, rowH = 34.f;
    const float height = 36.f + rowH * static_cast<float>((types.size() + 1) / 2) + 2.f;
    const auto min = view.surface(height);
    draw.AddText({min.x + pad, min.y + 10.f}, color(theme.secondary), "How you scored");
    const float column = (view.width() - pad * 3.f) * .5f;
    for (std::size_t i = 0; i < types.size(); ++i) {
        const float x = min.x + pad + (column + pad) * static_cast<float>(i % 2);
        const float y = min.y + 34.f + rowH * static_cast<float>(i / 2);
        const std::string label = std::string(types[i].second) + ": ";
        const float share = static_cast<float>(types[i].first) / static_cast<float>(types.front().first);
        view.headings().paint(draw, label, 18.f, {x, y}, color(theme.text));
        view.headings().paint(draw, std::to_string(types[i].first), 18.f,
                              {x + view.headings().width(label, 18.f), y}, color(theme.accent));
        draw.AddRectFilled({x, y + 22.f}, {x + column, y + 26.f}, color(blend(theme.panel, theme.secondary, .18f)), 2.f);
        draw.AddRectFilled({x, y + 22.f}, {x + std::max(4.f, column * share), y + 26.f}, color(theme.accent), 2.f);
    }
    view.advance(min, height);
}

// Every training mode's result. Sections with too little data leave no gap behind.
void paintRunSummary(SummaryView& view, const training::RunSummary& s, const Theme& theme)
{
    const std::string record = s.recordValue.empty() ? "" : "Your best: " + s.recordValue;
    view.headline({s.headlineLabel, s.headlineValue, s.headlineDetail, record, s.isNewRecord,
                   s.previousValue.empty() ? "" : "Previous best: " + s.previousValue});
    if (s.iconKind == training::freeplay::glyph || s.iconKind == training::rings::glyph
        || s.iconKind == training::bot_match::glyph || s.iconKind == training::workshopGlyph || s.iconKind == 7) return;

    if (s.iconKind == training::aim::glyph) {
        if (s.attempts) {
            std::vector<SummaryStat> stats;
            stats.push_back({"Accuracy", std::to_string(std::lround(100. * s.goals / s.attempts)) + "%", "", {}, 4});
            stats.push_back({"Misses", std::to_string(s.attempts - s.goals), "", {}, 1});
            stats.push_back({"Hits", std::to_string(s.goals), "", {}, 2});
            view.stats(stats);
        }
        return;
    }
    const bool aerial = s.iconKind == 2; // Aerial Shots scores by first try, not by shooting percentage.
    const auto& past = s.history;
    const int setups = s.uniqueShots > 0 ? s.uniqueShots : s.attempts;
    // A percentage from a handful of tries is noise, so it is left out.
    const auto shooting = training::successRate(s.goals, s.attempts, training::minimumRunShots);
    const auto firstTry = training::successRate(s.firstTryGoals, setups, training::minimumRunSetups);
    constexpr const char* versus = " vs last run";
    const auto ratio = [](int made, int tries, const char* noun) {
        return std::to_string(made) + " of " + std::to_string(tries) + " " + noun;
    };
    std::vector<SummaryStat> stats;
    if (shooting && !aerial) {
        SummaryStat stat{s.scoreRateLabel, summaryPercent(*shooting), ratio(s.goals, s.attempts, "attempts"), {}, 4};
        if (past.previous)
            if (const auto before = training::successRate(past.previous->goals, past.previous->attempts, training::minimumRunShots))
                stat.delta = summaryDelta(*shooting, *before, "%", versus);
        stats.push_back(std::move(stat));
    }
    if (firstTry && s.iconKind != training::benchmark::glyph) {
        SummaryStat stat{"First try", summaryPercent(*firstTry), ratio(s.firstTryGoals, setups, "setups"), {}, 1};
        if (past.previous)
            if (const auto before = training::successRate(past.previous->firstTryGoals, past.previous->uniqueShots,
                                                          training::minimumRunSetups))
                stat.delta = summaryDelta(*firstTry, *before, "%", versus);
        stats.push_back(std::move(stat));
    }
    if (s.bestStreak > 1) {
        SummaryStat stat{"Best streak", std::to_string(s.bestStreak), s.outcomeNoun + " in a row", {}, 2};
        if (past.previous && past.previous->bestStreak >= 0)
            stat.delta = summaryDelta(static_cast<float>(s.bestStreak), static_cast<float>(past.previous->bestStreak), "", versus);
        stats.push_back(std::move(stat));
    }
    if (s.boostPerAttempt >= 0.f) {
        SummaryStat stat{"Boost per try", std::to_string(std::lround(s.boostPerAttempt)), "", {}, 5};
        // Less isn't always better, and different boost settings can't be compared.
        if (past.previous && past.previous->boostPerAttempt >= 0.f && past.previous->boostRule == s.boostRule)
            stat.delta = summaryDelta(s.boostPerAttempt, past.previous->boostPerAttempt, "", versus, true);
        stats.push_back(std::move(stat));
    } else if (s.iconKind == 0 && s.avgSpeedKph > 0.f) {
        stats.push_back({"Shot speed", std::to_string(std::lround(s.avgSpeedKph)) + " km/h",
                         "fastest " + std::to_string(std::lround(s.maxSpeedKph)), {}, 3});
    }
    view.stats(stats);

    if (s.iconKind == training::benchmark::glyph) return;
    std::vector<std::string> columns;
    if (!aerial) columns.push_back(s.scoreRateLabel);
    columns.push_back("First try");
    std::vector<SummaryRow> rows;
    for (const auto& window : past.windows) {
        SummaryRow row{window.days == 14 ? "Last 2 weeks" : "Last " + std::to_string(window.days) + " days", {}};
        const auto cell = [&](const std::optional<float>& now, const std::optional<float>& before) {
            if (now && before) row.cells.emplace_back("was " + summaryPercent(*before), summaryDelta(*now, *before));
            else row.cells.emplace_back();
        };
        if (!aerial) cell(shooting, window.totals.shooting());
        cell(firstTry, window.totals.firstTry());
        if (std::ranges::any_of(row.cells, [](const auto& c) { return !c.first.empty(); })) rows.push_back(std::move(row));
    }
    view.comparison("Against your average", columns, rows);

    std::vector<SummaryRecord> records;
    const auto percentRecord = [&](const char* label, const training::BestResult& best) {
        if (best.known()) records.push_back({label, summaryPercent(best.best), best.isNew});
    };
    if (!aerial) percentRecord(s.scoreRateLabel.c_str(), past.shooting);
    percentRecord("First try", past.firstTry);
    if (past.streak.best > 0.f)
        records.push_back({"Best streak", std::to_string(std::lround(past.streak.best)), past.streak.isNew});
    // Say why a percentage above the record did not replace it.
    std::string note;
    if (!aerial && shooting && past.shooting.known() && *shooting > past.shooting.best + .5f)
        note = "Needs " + std::to_string(training::minimumAverageShots) + "+ attempts";
    else if (firstTry && past.firstTry.known() && *firstTry > past.firstTry.best + .5f)
        note = "Needs " + std::to_string(training::minimumAverageSetups) + "+ setups";
    view.records(records, "Your records", note);

    paintShotMap(view, s, theme);
    paintGoalMix(view, s, theme);
}
