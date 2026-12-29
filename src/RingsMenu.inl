// Rings page parts. Include in TrainingWindow.cpp's anonymous namespace after FreeplayOptions.inl.

training::UiColor ringColorFor(const training::rings::RingColor& ring, training::UiColor menuColor)
{
    return ring.followMenu ? menuColor : training::board::rgb(ring.r, ring.g, ring.b);
}

// What the run asks for, shown under the modes. One short line per mode.
const char* ringsModeHint(const training::rings::Options& options)
{
    switch (options.mode) {
    case training::rings::Mode::classic: return "Fly through as many rings as you can. A touch or straying starts you over.";
    case training::rings::Mode::sprint: return "Speedrun 20 rings. A touch restarts the run.";
    case training::rings::Mode::chase: return "Same 20 rings, against your best run.";
    case training::rings::Mode::timeAttack: return "See how long you can last. Gain time by touching a ring.";
    }
    return "";
}

// Mode with its description and, in Chase Your Best, where the course stands under it. Then Difficulty, Boost and Speed
// with their names beside the choices, so the Ring Color and its preview still fit under them.
bool renderRingsOptions(MenuInteraction& menu, const Theme& theme, training::rings::Options& options, bool& stickGuide, float width,
                        const std::string& standing, void* trophy)
{
    namespace rings = training::rings;
    bool changed = false;
    const auto row = [&](const char* label) {
        ImGui::TextUnformatted(label);
    };
    (void)trophy;
    row("Mode");
    if (options.mode == rings::Mode::chase) options.mode = rings::Mode::classic;
    int mode = static_cast<int>(options.mode);
    ImGui::PushID("rings_mode");
    const auto spacing = ImGui::GetStyle().ItemSpacing;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, spacing);
    if (modeChoiceButtons(menu, rings::modeNames.data(), static_cast<int>(rings::modeNames.size()) - 1, mode, theme, width,
                          nullptr)) {
        options.mode = static_cast<rings::Mode>(mode);
        changed = true;
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled("%s", ringsModeHint(options));
    if (!standing.empty()) ImGui::TextColored(theme.accent, "%s", standing.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Dummy({0.f, 4.f});
    constexpr float labelColumn = 112.f;
    const auto beside = [&](const char* label) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(labelColumn);
    };
    beside("Difficulty");
    if (options.mode == rings::Mode::timeAttack) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Gets harder the longer you last.");
    } else {
        int difficulty = static_cast<int>(options.difficulty);
        ImGui::PushID("rings_difficulty");
        if (choiceButtons(menu, rings::difficultyNames.data(), static_cast<int>(rings::difficultyNames.size()), difficulty,
                          theme, width - labelColumn)) {
            options.difficulty = static_cast<rings::Difficulty>(difficulty);
            changed = true;
        }
        ImGui::PopID();
    }
    beside("Boost");
    int boost = static_cast<int>(options.boost);
    ImGui::PushID("rings_boost");
    if (choiceButtons(menu, rings::boostNames.data(), static_cast<int>(rings::boostNames.size()), boost, theme, width - labelColumn)) {
        options.boost = static_cast<rings::Boost>(boost);
        changed = true;
    }
    ImGui::PopID();
    beside("Game Speed");
    changed |= menu.percentSlider("##rings_speed", options.speed, std::max(70.f, width - labelColumn), rings::slowestSpeed, rings::speedStep, true);
    if (!training::sharableMode())
        changed |= settingSwitch(menu, "Show ideal stick movement", stickGuide, theme, width);
    return changed;
}

// A few rings of a course drawn like the game's: the next one in the Ring Color with its haze pulsing,
// the ones after it white.
void ringPreview(const Theme& theme, training::UiColor ring, float width, float height, training::rings::Mode mode,
                 training::rings::Difficulty difficulty)
{
    namespace rings = training::rings;
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + width, origin.y + height};
    auto& draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(origin, end, true);
    // A night sky over the stadium, so light and dark Ring Colors can both be judged.
    draw.AddRectFilledMultiColor(origin, end, IM_COL32(20, 28, 48, 255), IM_COL32(20, 28, 48, 255),
                                 IM_COL32(58, 70, 92, 255), IM_COL32(58, 70, 92, 255));
    const float horizon = origin.y + height * .8f;
    draw.AddRectFilled({origin.x, horizon}, end, IM_COL32(44, 50, 60, 255));
    draw.AddLine({origin.x, horizon}, {end.x, horizon}, IM_COL32(120, 150, 190, 90), 1.f);
    const float time = static_cast<float>(std::fmod(ImGui::GetTime(), 600.0));
    const ImVec2 center{origin.x + width * .5f, origin.y + height * .56f};
    const float focal = std::min(height, width * .5f) * 1.5f;
    const auto project = [&](rings::Vec p) {
        return ImVec2{center.x + p.x / p.y * focal, center.y - p.z / p.y * focal};
    };
    std::array<rings::Ring, 4> course{};
    for (int i = 0; i < 4; ++i) {
        const float y = 1500.f + i * 1500.f;
        // The radius each Difficulty plays with. Time Attack starts at Easy's.
        const float radius = rings::presets[mode == rings::Mode::timeAttack ? 0 : static_cast<std::size_t>(difficulty)].radius;
        course[i] = {{std::sin(i * 1.2f) * 560.f, y, std::cos(i * .9f) * 90.f - 90.f - i * 20.f}, {0.f, 1.f, 0.f}, radius, i + 1};
    }
    for (int i = 0; i < 3; ++i)
        course[i].normal = rings::unit(course[i + 1].center - course[i].center);
    course[3].normal = course[2].normal;
    const ImVec4 white{1.f, 1.f, 1.f, 1.f};
    const auto mix = [](ImVec4 a, ImVec4 b, float t) {
        return ImVec4{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1.f};
    };
    const ImVec4 ringColor = uiColor(ring);
    for (int i = 3; i >= 0; --i) {
        const auto& r = course[i];
        const bool next = i == 0;
        const float strength = rings::fadeAhead(i);
        const auto u = rings::unit(rings::cross(r.normal, {0.f, 0.f, 1.f}));
        const auto v = rings::cross(r.normal, u);
        const auto base = next ? ringColor : mix(white, ringColor, .08f);
        const float pixels = r.radius / r.center.y * focal;
        // One loop at a share of the radius, as wide as the band it stands for.
        const auto loop = [&](float inner, float outer, ImVec4 c, float alpha) {
            constexpr int sides = 56;
            ImVec2 points[sides];
            const float mid = (inner + outer) * .5f;
            for (int k = 0; k < sides; ++k) {
                const float a = 6.2831853f * k / sides;
                points[k] = project(r.center + u * (std::cos(a) * r.radius * mid) + v * (std::sin(a) * r.radius * mid));
            }
            c.w = alpha * strength;
            draw.AddPolyline(points, sides, color(c), true, std::max(1.f, (outer - inner) * pixels));
        };
        for (const auto& layer : rings::ringLayers(next, time, rings::bullseyeMatters(mode))) {
            if (layer.alpha > 0.f) loop(layer.inner, layer.outer, mix(base, white, layer.white), layer.alpha);
        }
        if (i < 3) {
            // The glowing white trail to the following ring.
            const auto& after = course[i + 1];
            const auto control = r.center + r.normal * (rings::length(after.center - r.center) * .45f);
            const auto bezier = [&](float t) {
                return r.center * ((1.f - t) * (1.f - t)) + control * (2.f * (1.f - t) * t) + after.center * (t * t);
            };
            for (const auto& [lineWidth, alpha] : rings::trailPasses) {
                auto c = white;
                c.w = alpha * rings::fadeAhead(i + 1);
                for (int k = 2; k < 16; ++k)
                    draw.AddLine(project(bezier(k / 18.f)), project(bezier((k + 1) / 18.f)), color(c), lineWidth);
            }
        }
    }
    draw.PopClipRect();
    draw.AddRect(origin, end, color(uiColor(training::board::divider)), boardRounding);
    ImGui::Dummy({width, height});
}
