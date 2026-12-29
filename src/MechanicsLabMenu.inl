// The Mechanics Lab's pages. Included inside the menu body, so controls share its input, focus and scrolling.
// Path is the page Home opens. A mechanic and H-O-R-S-E sit one level deeper. The main action is in the footer.
{
    namespace lab = ascend::lab;
    using Page = lab::Session::Page;
    auto& session = mechanicsLab_;
    auto& page = session.menu.page;
    auto& chosen = session.menu.mechanic;
    lab::Progress saved;
    std::string status;
    {
        std::lock_guard lock(session.ui);
        saved = session.progress;
        status = session.status;
    }
    const auto send = [&](lab::Request next) {
        std::lock_guard lock(session.ui);
        session.request = next;
        session.status.clear();
    };
    // A lesson waiting in the arena is shown on the path. The other pages can still be read.
    const bool sharableLab = training::sharableMode();
    if (!progress.labRunning) session.menu.browsing = false;
    else if (!session.menu.browsing) page = Page::path;
    if (sharableLab && page == Page::horse) page = Page::path;
    const auto go = [&](Page next) {
        page = next;
        session.menu.browsing = true;
        session.menu.turn = 0.f;
        session.menu.row = -1;
        menu.reset();
        menu.sound = training::MenuSound::accept;
    };
    auto& dl = *ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x, viewport = ImGui::GetContentRegionAvail().y;
    const auto origin = ImGui::GetCursorScreenPos();
    // The page settles again every time the Lab opens, not only the first time.
    if (const auto stamp = std::chrono::steady_clock::now(); stamp - session.menu.drawn > std::chrono::milliseconds(250)) {
        session.menu.turn = 0.f;
        session.menu.drawn = stamp;
    } else session.menu.drawn = stamp;
    session.menu.turn += ImGui::GetIO().DeltaTime;
    const float clock = session.menu.turn;
    const float body = ImGui::GetFontSize(), fine = std::floor(body * .84f);
    const ImVec4 done{.36f, .86f, .55f, 1.f};
    const ImVec4 quiet = blend(theme.secondary, theme.text, .25f);
    const lab::stage::Look look{theme.background, theme.panel, theme.accent, theme.text, theme.secondary, theme.light};

    // ---- Lettering ----
    const auto put = [&](ImVec2 at, std::string_view words, ImVec4 ink, float size, float room = 0.f) {
        dl.AddText(ImGui::GetFont(), size, {std::round(at.x), std::round(at.y)}, color(ink), words.data(), words.data() + words.size(), room);
    };
    const auto extent = [&](std::string_view words, float size, float room = 0.f) {
        return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, room, words.data(), words.data() + words.size());
    };
    const auto putRight = [&](float right, float y, std::string_view words, ImVec4 ink, float size) {
        put({right - extent(words, size).x, y}, words, ink, size);
    };
    const auto heading = [&](ImVec2 at, const char* words, float size) {
        ImGui::SetCursorScreenPos(at);
        menuHeading(words, size / ImGui::GetFontSize(), theme.text, 0.f, headings);
    };
    const auto tick = [&](ImVec2 at, float size, ImU32 ink) {
        dl.PathLineTo({at.x - size * .50f, at.y + size * .02f});
        dl.PathLineTo({at.x - size * .12f, at.y + size * .38f});
        dl.PathLineTo({at.x + size * .54f, at.y - size * .38f});
        dl.PathStroke(ink, false, size * .22f);
    };

    // ---- Motion ----
    // Everything drawn since `first` rises into place and fades in. One settle per page, then it is still.
    const auto arrive = [&](int first, float delay) {
        const float t = std::clamp((clock - delay) / .24f, 0.f, 1.f), left = std::pow(1.f - t, 4.f);
        if (left <= 0.f) return;
        for (int i = first; i < dl.VtxBuffer.Size; ++i) {
            auto& v = dl.VtxBuffer[i];
            v.pos.y += left * 12.f;
            const auto alpha = static_cast<ImU32>(((v.col >> IM_COL32_A_SHIFT) & 0xff) * (1.f - left));
            v.col = (v.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }
    };

    // ---- Sensei, with what he has to say in a bubble beside him ----
    const float portrait = 84.f;
    const auto coach = [&](ImVec2 at, float room, const std::string& line, int face) {
        // The player's own words for it, if they rewrote it, with any control named.
        const auto words = lab::text::spoken(senseiVoice_.lines().shown(line), !menuUsingController_);
        constexpr float pad = 14.f, tail = 11.f;
        const float left = at.x + portrait + 8.f + tail, inner = room - (left - at.x) - 2.f * pad;
        const auto block = extent(words, body * .96f, inner);
        const float tall = std::max(portrait, block.y + fine + 2.f * pad - 2.f);
        // His bubble carries the Menu Color, so it never looks like one of the mechanic buttons below it.
        const ImVec2 middleOf{at.x + portrait * .5f, at.y + portrait * .5f};
        dl.AddCircleFilled(middleOf, portrait * .5f, color(blend(theme.background, theme.accent, .30f)), 64);
        dl.AddCircle(middleOf, portrait * .5f - 1.f, color(theme.accent), 64, 2.f);
        if (auto* image = portraitTexture(senseiFaces_[face].get())) {
            const auto show = [&](ImTextureID picture, float strength) {
                dl.AddImageRounded(picture, {at.x + 3.f, at.y + 3.f}, {at.x + portrait - 3.f, at.y + portrait - 3.f}, {0, 0}, {1, 1},
                                   IM_COL32(255, 255, 255, static_cast<int>(255.f * strength)), portrait * .5f - 3.f);
            };
            show(image, 1.f);
            if (auto* open = senseiVoice_.speaking() ? portraitTexture(senseiFaces_[1].get()) : nullptr) show(open, lab::mouthOpen(static_cast<float>(ImGui::GetTime())));
        }
        else if (auto* icon = iconTexture(labIcon_.get()))
            dl.AddImage(icon, {at.x + 18.f, at.y + 18.f}, {at.x + portrait - 18.f, at.y + portrait - 18.f}, {0, 0}, {1, 1}, color(theme.accent));
        const auto face2 = color(blend(theme.background, theme.accent, .13f)), edge = color(blend(theme.background, theme.accent, .45f));
        const float middle = at.y + std::min(portrait, tall) * .5f;
        dl.AddRectFilled({left, at.y}, {at.x + room, at.y + tall}, face2, 12.f);
        dl.AddRect({left, at.y}, {at.x + room, at.y + tall}, edge, 12.f, ImDrawCornerFlags_All, 1.5f);
        dl.AddTriangleFilled({left - tail, middle}, {left + 2.f, middle - 9.f}, {left + 2.f, middle + 9.f}, face2);
        dl.AddLine({left - tail, middle}, {left + 1.f, middle - 9.f}, edge, 1.5f);
        dl.AddLine({left - tail, middle}, {left + 1.f, middle + 9.f}, edge, 1.5f);
        const float top = at.y + (tall - block.y - fine - 1.f) * .5f;
        put({left + pad, top}, lab::text::speaker, theme.accent, fine);
        put({left + pad, top + fine + 1.f}, words, theme.text, body * .96f, inner);
        return tall;
    };
    // He introduces a page out loud the first time it opens.
    const auto introduce = [&](std::size_t about, const char* words) {
        if (session.menu.heard[about] || clock < .25f || progress.labRunning) return;
        session.menu.heard.set(about);
        senseiVoice_.lines().heard(words);
        if (settings.senseiVoice) senseiVoice_.say(lab::text::voiced(words), settings.senseiVolume / 100.f);
    };

    // ---- The clip: Sensei in Rocket League ----
    const auto preview = [&](ImVec2 min, float wide, lab::Mechanic mechanic, bool mirrored) {
        const ImVec2 max{min.x + wide, min.y + std::floor(wide * 9.f / 16.f)};
        const auto drill = lab::fullDrill(mechanic);
        const auto file = menuFontDir_ / "MechanicsLab" / (std::string(lab::nodeOf(mechanic).id) + ".mp4");
        dl.AddRectFilled(min, max, color(blend(theme.background, {0.f, 0.f, 0.f, 1.f}, .45f)), cornerRounding(theme, 8.f));
        // The older flick clips show the moves another way, and the newer lessons have none. Use the same run as the lesson.
        if (lab::flicks(mechanic) || mechanic == lab::Mechanic::groundAirDribble) {
            const float at = mechanic == lab::Mechanic::flick45 ? 3.3f + std::fmod(clock * .48f, 1.4f)
                : lab::flicks(mechanic) ? 1.4f + std::fmod(clock * .6f, 2.4f) : std::fmod(clock * .7f, lab::demo::duration(drill));
            lab::stage::draw(dl, min, max, drill, at, look, true, .78f);
        } else if (auto* picture = labClipTexture(file)) {
            dl.AddImageRounded(picture, min, max, {mirrored ? 1.f : 0.f, 0.f}, {mirrored ? 0.f : 1.f, 1.f}, IM_COL32_WHITE, cornerRounding(theme, 8.f));
        } else if (labClip_.failed()) {
            lab::stage::draw(dl, min, max, drill, std::fmod(clock * .7f, lab::stage::loopLength(drill) + .5f), look, true);
        }
        dl.AddRect(min, max, color(uiColor(training::board::divider)), cornerRounding(theme, 8.f));
        return max.y;
    };
    if (page == Page::path && !labClip_.file().empty()) labClip_.close();

    if (page == Page::path) {
        // ---- The path: one column per branch, easiest at the top ----
        menu.prefer((std::string("###") + lab::nodeOf(lab::nextFor(saved, sharableLab)).id).c_str());
        float y = origin.y;
        {
            const float actions = 300.f, gap = 14.f;
            const auto next = lab::nextFor(saved, sharableLab);
            const auto& entry = saved.of(next);
            const std::size_t totalLessons = lab::lessonCountFor(sharableLab);
            unsigned learned = 0;
            for (const auto& node : lab::path)
                if (lab::onLessonPath(node.mechanic, sharableLab)) learned += saved.of(node.mechanic).known();
            std::string words = lab::text::welcome;
            int face = 0;
            if (!status.empty()) { words = status; face = 3; }
            else if (progress.labRunning) words = progress.labStep.empty() ? "Give me a second, I'm on my way." : "I'm still in the arena. We were on: " + progress.labStep + ".";
            else if (learned == totalLessons) { words = lab::text::allLearned; face = 2; }
            else if (learned || entry.steps) {
                const char* name = lab::text::mechanics[static_cast<std::size_t>(next)].name;
                words = entry.steps ? std::string("Let's get back to the ") + name + ". You're on step " + std::to_string(entry.steps + 1) + "."
                    : std::to_string(learned) + " down, " + std::to_string(totalLessons - learned) + " to go. I'd do the " + name + " next.";
                face = learned ? 2 : 0;
            }
            const int first = dl.VtxBuffer.Size;
            const bool showActionButtons = progress.labRunning || !sharableLab;
            const float tall = coach({origin.x, y}, showActionButtons ? width - actions - gap : width, words, face);
            arrive(first, 0.f);
            if (showActionButtons) {
                const float x = origin.x + width - actions, half = (portrait - 8.f) * .5f;
                ImGui::SetCursorScreenPos({x, y});
                if (progress.labRunning) {
                    if (menu.button("Continue lesson", {actions, half})) open = false;
                    ImGui::SetCursorScreenPos({x, y + half + 8.f});
                    if (menu.button("End lesson", {actions, half}, training::MenuSound::back)) send({lab::Request::Kind::stop});
                } else {
                    if (menu.button("H-O-R-S-E", {actions, half})) go(Page::horse);
                }
            }
            y += std::max(tall, portrait) + 16.f;
        }

        // Tech trees growing downward, side by side: a panel each for the ground, the ball and the air.
        constexpr auto fullLayout = lab::pathTree(false);
        constexpr auto sharableLayout = lab::pathTree(true);
        const auto& layout = sharableLab ? sharableLayout : fullLayout;
        constexpr int panels = static_cast<int>(lab::panelNames.size());
        constexpr float between = 10.f, inner = 4.f, head = 24.f;
        int columns = 0;
        for (const int wide : layout.columns) columns += wide;
        const float column = std::floor((width - (panels - 1) * between - 2.f * inner * panels) / columns);
        const float level = std::clamp(std::floor((viewport - (y - origin.y) - head - inner) / (lab::treeLevels - .18f)), 54.f, 84.f);
        const float tile = level - std::max(10.f, std::floor(level * .2f)), across = column - 8.f;
        const float tall = head + (lab::treeLevels - 1) * level + tile + inner;
        std::array<float, panels> left{};
        float edge = origin.x;
        for (int p = 0; p < panels; ++p) {
            left[p] = edge;
            edge += layout.columns[p] * column + 2.f * inner + between;
        }
        const auto spot = [&](std::size_t i) {
            const auto& at = layout.spots[i];
            return ImVec2{std::floor(left[at.panel] + inner + at.place * column - across * .5f), std::floor(y + head + at.level * level)};
        };
        const int first = dl.VtxBuffer.Size;
        for (int p = 0; p < panels; ++p) {
            const float wide = layout.columns[p] * column + 2.f * inner;
            dl.AddRectFilled({left[p], y}, {left[p] + wide, y + tall}, color(cardTint(theme, .14f)), cornerRounding(theme, 8.f));
            const float named = headings.width(lab::panelNames[p], 18.f);
            headings.paint(dl, lab::panelNames[p], 18.f, {std::round(left[p] + (wide - named) * .5f), y + 3.f}, color(quiet));
        }
        for (std::size_t i = 0; i < lab::path.size(); ++i) {
            if (!lab::onLessonPath(lab::path[i].mechanic, sharableLab)) continue;
            const int after = lab::visibleParent(lab::path[i], sharableLab);
            if (after < 0) continue;
            const auto from = spot(static_cast<std::size_t>(after)), to = spot(i);
            const bool lit = saved.of(lab::path[static_cast<std::size_t>(after)].mechanic).known();
            const auto ink = color(lit ? done : blend(theme.panel, theme.text, .34f));
            const float start = std::floor(from.x + across * .5f), end = std::floor(to.x + across * .5f);
            const float middle = std::floor(to.y - (level - tile) * .5f);
            dl.AddLine({start, from.y + tile}, {start, middle}, ink, 2.f);
            dl.AddLine({start, middle}, {end, middle}, ink, 2.f);
            dl.AddLine({end, middle}, {end, to.y}, ink, 2.f);
        }
        const auto next = lab::nextFor(saved, sharableLab);
        for (std::size_t i = 0; i < lab::path.size(); ++i) {
            const auto& node = lab::path[i];
            if (!lab::onLessonPath(node.mechanic, sharableLab)) continue;
            const auto& item = saved.of(node.mechanic);
            const auto& words = lab::text::mechanics[static_cast<std::size_t>(node.mechanic)];
            const auto min = spot(i);
            const ImVec2 max{min.x + across, min.y + tile};
            // Anything can be opened. Ones whose groundwork is not done yet are drawn quieter.
            const int parent = lab::visibleParent(node, sharableLab);
            const bool ready = item.known() || item.steps || parent < 0
                || saved.of(lab::path[static_cast<std::size_t>(parent)].mechanic).known();
            // Green once it is known, the Menu Color on the one in hand or up next.
            const bool current = !item.known() && (item.steps || node.mechanic == next);
            const ImVec4 face = item.known() ? blend(theme.panel, done, .20f)
                : blend(theme.panel, theme.text, ready ? .13f : .075f);
            ImGui::SetCursorScreenPos(min);
            const std::string id = std::string("###") + node.id;
            ImGui::PushStyleColor(ImGuiCol_Button, face);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(face, theme.text, .09f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(face, theme.text, .15f));
            const bool pressed = menu.button(id.c_str(), {across, tile});
            ImGui::PopStyleColor(3);
            if (pressed) {
                chosen = node.mechanic;
                go(Page::mechanic);
            }
            if (!menuUsingController_ && ImGui::IsItemHovered()) edgeOutline(dl, min, max, color(theme.accent), cornerRounding(theme, 8.f));
            else if (!(menuUsingController_ && menu.focused(id.c_str())) && (item.known() || current || ready))
                dl.AddRect(min, max, color(item.known() ? blend(theme.panel, done, .70f) : current ? theme.accent : blend(theme.panel, theme.text, .30f)),
                           cornerRounding(theme, 8.f), ImDrawCornerFlags_All, current ? 2.f : 1.f);
            if (!item.mastered && ImGui::BeginPopupContextItem((std::string("##ctx_") + node.id).c_str())) {
                if (ImGui::MenuItem(item.placed ? "Unmark learned" : "Mark learned"))
                    send({lab::Request::Kind::place, lab::Mode::lesson, node.mechanic});
                ImGui::EndPopup();
            }
            // A long name takes two lines, split where they come out most even.
            // Two lines, set close, fit a box.
            const float size = std::min(std::floor(body * .95f), std::floor((tile + 1.f) / 1.86f)), room = across - 6.f;
            const std::string_view name = words.name;
            std::string_view upper = name, lower = name.substr(name.size()); // Empty, but never null.
            if (extent(name, size).x > room) {
                float widest = FLT_MAX;
                for (auto at = name.find(' '); at != std::string_view::npos; at = name.find(' ', at + 1)) {
                    const float longer = std::max(extent(name.substr(0, at), size).x, extent(name.substr(at + 1), size).x);
                    if (longer >= widest) continue;
                    widest = longer;
                    upper = name.substr(0, at);
                    lower = name.substr(at + 1);
                }
            }
            const float fit = std::min(1.f, room / std::max(extent(upper, size).x, extent(lower, size).x));
            const float line = size * fit, top = min.y + (tile - line * (lower.empty() ? 1.f : 1.86f)) * .5f - 1.f;
            const auto centred = [&](std::string_view part, float at) {
                put({min.x + (across - extent(part, line).x) * .5f, at}, part, ready ? theme.text : quiet, line);
            };
            centred(upper, top);
            if (!lower.empty()) centred(lower, top + line * .86f);
            // A tick on the corner once it is known, an arc while it is being learned.
            if (item.known() || item.steps) {
                const ImVec2 badge{max.x - 3.f, min.y + 3.f};
                constexpr float radius = 9.f;
                if (item.known()) {
                    dl.AddCircleFilled(badge, radius, color(item.mastered ? done : blend(theme.panel, done, .72f)), 24);
                    tick(badge, 9.f, IM_COL32(8, 24, 16, 255));
                } else {
                    const float share = std::min(1.f, static_cast<float>(item.steps) / lab::drillsFor(node.mechanic).size())
                        * (1.f - std::pow(1.f - std::clamp(clock / .5f, 0.f, 1.f), 4.f));
                    dl.AddCircleFilled(badge, radius, color(theme.panel), 24);
                    dl.AddCircle(badge, radius - 2.f, color(blend(theme.panel, theme.text, .30f)), 24, 2.f);
                    dl.PathArcTo(badge, radius - 2.f, -IM_PI * .5f, IM_PI * (2.f * share - .5f), 24);
                    dl.PathStroke(color(theme.accent), false, 3.f);
                }
            }
        }
        arrive(first, .03f);
        if (!progress.labRunning && !saved.of(lab::nextFor(saved, sharableLab)).steps && std::ranges::none_of(saved.mechanics, [](const auto& m) { return m.known(); }))
            introduce(lab::mechanicCount, lab::text::welcome);
        ImGui::SetCursorScreenPos({origin.x, y + tall - 1.f});
        ImGui::Dummy({width, 1.f});
    } else if (page == Page::mechanic) {
        // ---- One mechanic: watch it, learn it, practice it ----
        const auto& text = lab::text::mechanics[static_cast<std::size_t>(chosen)];
        const auto& entry = saved.of(chosen);
        const auto steps = lab::drillsFor(chosen);
        const float left = std::floor(width * .55f), gap = 24.f, right = width - left - gap, x = origin.x + left + gap;
        int first = dl.VtxBuffer.Size;
        float bottom = preview(origin, left, chosen, false) + 14.f;
        bottom += coach({origin.x, bottom}, left, status.empty() ? text.why : status, status.empty() ? 0 : 3);
        // Hard ones are much easier after the one they build on, so offer it.
        if (const int before = lab::visibleParent(lab::nodeOf(chosen)); before >= 0 && !entry.known() && !entry.steps) {
            const auto& needed = lab::path[static_cast<std::size_t>(before)];
            if (!saved.of(needed.mechanic).known()) {
                const std::string words = std::string("Easier if you learn ") + lab::text::mechanics[static_cast<std::size_t>(needed.mechanic)].name + " first###learn_first";
                ImGui::SetCursorScreenPos({origin.x + portrait + 19.f, bottom + 10.f});
                if (menu.button(words.c_str(), {left - portrait - 19.f, 36.f})) {
                    chosen = needed.mechanic;
                    go(Page::mechanic);
                }
                bottom += 46.f;
            }
        }
        arrive(first, 0.f);
        introduce(static_cast<std::size_t>(chosen), text.why);

        first = dl.VtxBuffer.Size;
        float y = origin.y - 4.f;
        heading({x, y}, "Learn", 21.f);
        const unsigned at = entry.steps < steps.size() ? entry.steps : 0;
        if (!entry.mastered) {
            const std::string standing = entry.steps >= steps.size() ? "Every step done"
                : std::to_string(entry.steps) + " of " + std::to_string(steps.size()) + " steps";
            putRight(x + right, y + 6.f, standing, quiet, fine);
        }
        y += 36.f;
        // The step under the pointer opens up. Otherwise it is the one that comes next.
        const int open_ = session.menu.row >= 0 && session.menu.row < static_cast<int>(steps.size()) ? session.menu.row : static_cast<int>(at);
        const float plain = steps.size() > 5 ? 30.f : 36.f; // Long lessons leave room for Practice.
        int pointed = -1;
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const auto& words = lab::text::step(steps[i]);
            const bool unlocked = i <= entry.steps, finished = i < entry.steps, current = static_cast<int>(i) == open_;
            const auto detail = lab::text::spoken(words.menu, !menuUsingController_);
            const float room = right - 46.f - 10.f;
            const float tall = current ? plain + extent(detail, fine, room).y + 7.f : plain;
            const ImVec2 min{x, y}, max{x + right, y + tall};
            ImGui::SetCursorScreenPos(min);
            const std::string id = "###step_" + std::to_string(i);
            if (i == at) menu.prefer(id.c_str());
            if (current) dl.AddRectFilled(min, max, color(cardTint(theme, .30f)), cornerRounding(theme, 8.f));
            const bool pressed = menu.invisible(id.c_str(), {right, tall});
            if (ImGui::IsItemHovered() || (menuUsingController_ && menu.focused(id.c_str()))) pointed = static_cast<int>(i);
            if (pressed && unlocked) send({lab::Request::Kind::start, lab::Mode::lesson, chosen, steps[i]});
            const ImVec2 disc{x + 21.f, y + plain * .5f};
            constexpr float radius = 11.f;
            if (finished) {
                dl.AddCircleFilled(disc, radius, color(done), 26);
                tick(disc, 10.f, IM_COL32(8, 24, 16, 255));
            } else {
                const bool next = i == entry.steps;
                if (next) dl.AddCircleFilled(disc, radius, color(theme.accent), 26);
                else dl.AddCircle(disc, radius, color(blend(theme.panel, theme.text, .38f)), 26, 1.5f);
                const std::string n = std::to_string(i + 1);
                const auto size = extent(n, fine);
                put({disc.x - size.x * .5f, disc.y - size.y * .5f}, n, next ? selectedInk(theme) : quiet, fine);
            }
            const std::string hint = pointed != static_cast<int>(i) ? "" : unlocked ? finished ? "Do it again" : "Start here" : "Not yet";
            put({x + 46.f, y + (plain - body * .94f) * .5f - 1.f}, words.title, unlocked ? theme.text : quiet, body * .94f);
            if (!hint.empty()) putRight(x + right - 12.f, y + (plain - fine) * .5f, hint, unlocked ? theme.accent : quiet, fine);
            if (current) put({x + 46.f, y + plain - 3.f}, detail, quiet, fine, room);
            y += tall + 2.f;
        }
        session.menu.row = pointed >= 0 ? pointed : menuUsingController_ ? -1 : session.menu.row;

        y += 14.f;
        heading({x, y}, "Practice", 21.f);
        y += 36.f;
        const auto option = [&](const char* id, const char* title, const std::string& detail) {
            const float height = 54.f;
            ImGui::SetCursorScreenPos({x, y});
            const bool pressed = menu.button(id, {right, height});
            const float top = y + (height - body * .94f - fine - 1.f) * .5f - 1.f;
            put({x + 14.f, top}, title, theme.text, body * .94f);
            put({x + 14.f, top + body * .94f + 1.f}, detail, quiet, fine * std::min(1.f, (right - 28.f) / extent(detail, fine).x));
            y += height + 8.f;
            return pressed;
        };
        const bool airRoll = chosen == lab::Mechanic::airRoll;
        if (option("###practice_full", airRoll ? "Rolling through rings" : "As many in a row as you can",
                   airRoll ? "Repeat the five-ring route at full speed." : "Sensei checks every rep and tells you what to fix."))
            send({lab::Request::Kind::start, lab::Mode::practice, chosen});
        if (lab::nodeOf(chosen).branch == lab::Branch::wall)
            if (option("###practice_mirrored", "From the right wall", "Same shot, other side. Most people only learn one."))
                send({lab::Request::Kind::start, lab::Mode::practice, chosen, {}, true});
        for (const auto scenario : lab::drillsFor(chosen, lab::Kind::scenario)) {
            const auto& words = lab::text::step(scenario);
            std::string detail = words.menu;
            if (scenario == lab::Drill::race && saved.raceBest > 0.f) {
                char best[48];
                std::snprintf(best, sizeof best, "Your best is %.2f seconds.", saved.raceBest);
                detail = best;
            }
            const std::string id = "###scenario_" + std::to_string(static_cast<int>(scenario));
            if (option(id.c_str(), words.title, detail)) send({lab::Request::Kind::start, lab::Mode::practice, chosen, scenario});
        }
        // Air mechanics carry straight into the regular shot training, keeper included.
        if (chosen == lab::Mechanic::fastAerial || chosen == lab::Mechanic::airRoll)
            if (option("###aerial_shots", "Aerial Shots", "Real setups, with a Realistic Keeper if you like.")) {
                settings.selectExercise(training::Exercise::aerialShots);
                changed = true;
                navigate(MenuPage::shooting);
            }
        arrive(first, .05f);
        ImGui::SetCursorScreenPos({origin.x, std::max(bottom, y - 8.f)});
        ImGui::Dummy({width, 1.f});
    } else if (page == Page::horse) {
        // ---- H-O-R-S-E: the rules, the shots and the record ----
        const float left = std::floor(width * .55f), gap = 24.f, right = width - left - gap, x = origin.x + left + gap;
        const unsigned level = std::min(saved.horseLevel, lab::horseLevels - 1);
        std::array<lab::HorseShot, lab::horseGameShots> shots{};
        for (std::size_t i = 0; i < shots.size(); ++i) shots[i] = lab::horseShots[lab::horseGame[level][i]];
        const std::size_t shown = session.menu.row >= 0 ? static_cast<std::size_t>(session.menu.row) % shots.size()
            : static_cast<std::size_t>(clock / 9.f) % shots.size();
        const auto mechanicOf = [&](std::size_t i) { return lab::rules(shots[i].drill).mechanic; };
        int first = dl.VtxBuffer.Size;
        float bottom = preview(origin, left, mechanicOf(shown), shots[shown].mirrored) + 14.f;
        bottom += coach({origin.x, bottom}, left, status.empty() ? lab::text::horseRules : status, status.empty() ? 0 : 3);
        arrive(first, 0.f);
        introduce(lab::mechanicCount + 1, lab::text::horseRules);

        first = dl.VtxBuffer.Size;
        float y = origin.y - 4.f;
        heading({x, y}, "Sensei's shots", 21.f);
        putRight(x + right - 12.f, y + 4.f, "Level " + std::to_string(level + 1) + " of " + std::to_string(lab::horseLevels), quiet, fine);
        y += 36.f;
        int pointed = -1;
        const float row = std::clamp(std::floor((viewport - 130.f) / shots.size()) - 2.f, 33.f, 42.f);
        for (std::size_t i = 0; i < shots.size(); ++i) {
            const bool wall = lab::nodeOf(mechanicOf(i)).branch == lab::Branch::wall;
            const ImVec2 min{x, y}, max{x + right, y + row};
            ImGui::SetCursorScreenPos(min);
            const std::string id = "###shot_" + std::to_string(i);
            if (i == shown) dl.AddRectFilled(min, max, color(cardTint(theme, .30f)), cornerRounding(theme, 8.f));
            if (i == 0) menu.prefer(id.c_str());
            menu.invisible(id.c_str(), {right, row});
            if (ImGui::IsItemHovered() || (menuUsingController_ && menu.focused(id.c_str()))) pointed = static_cast<int>(i);
            const std::string n = std::to_string(i + 1);
            put({x + 21.f - extent(n, fine).x * .5f, y + (row - fine) * .5f}, n, quiet, fine);
            put({x + 46.f, y + (row - body * .94f) * .5f - 1.f}, lab::text::mechanics[static_cast<std::size_t>(mechanicOf(i))].name, theme.text, body * .94f);
            putRight(x + right - 12.f, y + (row - fine) * .5f, wall ? shots[i].mirrored ? "Right wall" : "Left wall" : shots[i].mirrored ? "Other way" : "Middle", quiet, fine);
            y += row + 2.f;
        }
        if (pointed >= 0) session.menu.row = pointed;
        y += 14.f;
        // Five letters, and what the player has done with them so far.
        constexpr float letter = 44.f;
        for (std::size_t i = 0; i < lab::horseWord.size(); ++i) {
            const ImVec2 min{x + i * (letter + 6.f), y}, max{min.x + letter, y + letter};
            dl.AddRect(min, max, color(blend(theme.panel, theme.text, .34f)), cornerRounding(theme, 8.f), ImDrawCornerFlags_All, 1.5f);
            const auto words = lab::horseWord.substr(i, 1);
            const float size = headings.width(words, 21.f);
            headings.paint(dl, words, 21.f, {min.x + (letter - size) * .5f, y + (letter - 21.f) * .5f}, color(theme.text));
        }
        y += letter + 10.f;
        const std::string record = saved.horseGames ? "Won " + std::to_string(saved.horseWins) + " of " + std::to_string(saved.horseGames)
            + (saved.horseGames == 1 ? " game" : " games") + ". Best: " + std::to_string(saved.horseBest) + " of " + std::to_string(shots.size()) + " shots matched."
                + (level + 1 < lab::horseLevels ? " Win to get harder shots." : "")
            : "Match every shot before you run out of letters. Win to get harder shots.";
        put({x, y}, record, quiet, fine, right);
        y += extent(record, fine, right).y;
        arrive(first, .05f);
        ImGui::SetCursorScreenPos({origin.x, std::max(bottom, y)});
        ImGui::Dummy({width, 1.f});
    }
}
