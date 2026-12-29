// Aim Trainer. The same board rows, duration stepper and target preview as the shooting pages.
            namespace aim = training::aim;
            auto& o = settings.aim;
            const PracticeColumns columns{menuHeight};
            const float leftWidth = columns.controls, rightWidth = columns.preview;
            const auto start = ImGui::GetCursorScreenPos();
            const float labelWidth = 128.f;
            const float field = leftWidth - labelWidth;
            if (columns.wide) menu.column = 1;
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7.f, std::clamp((bodyEnd.y - start.y - 304.f) / 21.f, 3.f, 11.f)});
            ImGui::BeginGroup();
            const auto row = [&](const char* label, auto names, int& selected, bool modeIcons = false) {
                ImGui::PushID(label);
                const float x = ImGui::GetCursorPosX();
                menuHeading(label, 19.f / ImGui::GetFontSize(), theme.text, ImGui::GetFrameHeight() + 3.f, headings, true);
                ImGui::SameLine();
                ImGui::SetCursorPosX(x + labelWidth);
                ImGui::BeginGroup();
                if (modeIcons)
                    changed |= modeChoiceButtons(menu, names.data(), static_cast<int>(names.size()), selected, theme, field);
                else
                    changed |= choiceButtons(menu, names.data(), static_cast<int>(names.size()), selected, theme, field);
                ImGui::EndGroup();
                ImGui::PopID();
                menuRowDivider(theme, leftWidth);
            };
            row("Surface", aim::surfaces, o.surface);
            int mode = o.mode - aim::unlimited;
            row("Mode", aim::modes, mode, true);
            o.mode = mode + aim::unlimited;
            if (o.mode == aim::timed) {
                const float x = ImGui::GetCursorPosX();
                menuHeading("Duration", 19.f / ImGui::GetFontSize(), theme.text, 40.f, headings, true);
                ImGui::SameLine();
                ImGui::SetCursorPosX(x + labelWidth);
                changed |= menu.durationControl("##aim_minutes", o.minutes, {164.f, 40.f}, 0, shootingDurationOwner, 1, 60);
                menuRowDivider(theme, leftWidth);
            }
            row("Distance", aim::distances, o.level);
            int feed = o.feed == aim::mixed ? 1 : 0;
            row("Ball Feed", aim::feeds, feed);
            o.feed = feed ? aim::mixed : aim::still;
            const auto toggle = [&](const char* label, bool& value) {
                const float x = ImGui::GetCursorPosX();
                menuHeading(label, 19.f / ImGui::GetFontSize(), theme.text, 30.f, headings, true);
                switchBeside(x + labelWidth);
                changed |= toggleSwitch(menu, label, value, theme);
            };
            toggle("Allow Bounces", o.bounces);
            ImGui::EndGroup();
            ImGui::PopStyleVar();
            if (columns.wide) {
                const float x = start.x + leftWidth + PracticeColumns::gap * .5f;
                ImGui::GetWindowDrawList()->AddLine({x, start.y}, {x, bodyEnd.y - 16.f},
                                                    color(blend(theme.panel, theme.text, .13f)));
            }

            if (columns.wide) {
                ImGui::SameLine(0.f, PracticeColumns::gap);
                menu.column = 2;
            } else ImGui::Spacing();
            ImGui::BeginGroup();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7.f, 3.f});
            ImGui::PushID("Target Size");
            menuHeading("Target Size", 19.f / ImGui::GetFontSize(), theme.text, 24.f, headings, true);
            changed |= choiceButtons(menu, aim::sizes.data(), 3, o.size, theme, rightWidth);
            ImGui::PopID();
            menuRowDivider(theme, rightWidth);
            toggle("Moving Target", o.moving);
            toggle("Weak Spots", o.weak);
            menuRowDivider(theme, rightWidth);
            auto& draw = *ImGui::GetWindowDrawList();
            const float r = aim::targetRadius(o.size);
            const float travel = o.moving && settings.menuAnimations
                ? std::sin(static_cast<float>(ImGui::GetTime()) * aim::movementRate(o.level)) : 0.f;
            if (!o.wall()) {
                const training::GoalTargetSpot spot{-305.f + travel * 155.f, training::goalHeight - training::goalTargetMargin(r), r};
                goalPreview(theme, training::goalMouth, nullptr, settings.blockerColor, rightWidth, false,
                            {}, {}, "", 143.f, 165.f, true, settings.customBlockerColor, spot, true);
            } else {
                const auto p = ImGui::GetCursorScreenPos();
                const float h = std::min(120.f, rightWidth * .40f);
                const ImVec2 hi{p.x + rightWidth, p.y + h};
                draw.AddRectFilled(p, hi, IM_COL32(27, 44, 64, 255), 8.f);
                draw.PushClipRect({p.x + 6.f, p.y + 5.f}, {hi.x - 6.f, hi.y - 5.f}, true);
                constexpr float cell = 13.f, step = cell * .8660254f;
                const float rail = hi.y - 20.f;
                for (int column = 0; p.x + column * 1.5f * cell < hi.x + cell; ++column) {
                    const float x = p.x + column * 1.5f * cell;
                    for (float y = p.y + (column % 2) * step; y < rail + step; y += 2.f * step) {
                        constexpr ImU32 seam = IM_COL32(107, 139, 170, 65);
                        draw.AddLine({x - cell, y}, {x - cell * .5f, y + step}, seam);
                        draw.AddLine({x - cell * .5f, y + step}, {x + cell * .5f, y + step}, seam);
                        draw.AddLine({x + cell * .5f, y + step}, {x + cell, y}, seam);
                    }
                }
                draw.AddRectFilled({p.x, rail}, hi, IM_COL32(18, 31, 47, 255));
                draw.AddLine({p.x, rail}, {hi.x, rail}, IM_COL32(68, 101, 138, 255), 1.6f);
                draw.PopClipRect();
                draw.AddRect(p, hi, IM_COL32(65, 83, 104, 255), 8.f);
                const ImVec2 t{p.x + rightWidth * (.63f + travel * .09f), p.y + h * .46f};
                const float size = r * rightWidth / (4700.f);
                paintLightRing(draw, t, size, theme);
                ImGui::Dummy({rightWidth, h + 2.f});
            }
            ImGui::PopStyleVar();
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {7.f, 5.f});
            const auto stat = [&](const char* name, const std::string& value) {
                const auto p = ImGui::GetCursorScreenPos();
                draw.AddText(p, color(theme.secondary), name);
                headings.paint(draw, value, 21.f, {p.x + rightWidth - headings.width(value, 21.f), p.y + 2.f}, color(theme.text));
                ImGui::Dummy({rightWidth, 24.f});
            };
            const int best = progress.aimRecords->record(o);
            stat(o.mode == aim::timed ? "Best Score" : "Best Streak", best ? std::to_string(best) : "--");
            const auto& zones = progress.aimRecords->zones[o.surface];
            int tries = 0, hits = 0;
            for (const auto& z : zones) { tries += z.tries; hits += z.hits; }
            if (tries) {
                menuRowDivider(theme, rightWidth);
                stat(o.wall() ? "Wall Accuracy" : "Goal Accuracy", std::to_string(std::lround(100. * hits / tries)) + "%");
                const auto p = ImGui::GetCursorScreenPos();
                const float cell = rightWidth / 3.f, height = 26.f;
                for (int i = 0; i < 9; ++i) {
                    const auto& z = zones[i];
                    const ImVec2 at{p.x + (2 - i % 3) * cell, p.y + (2 - i / 3) * height};
                    draw.AddRectFilled(at, {at.x + cell - 2.f, at.y + height - 2.f},
                        color(blend(theme.panel, theme.accent, z.tries ? .08f + .32f * z.percent() / 100.f : .02f)), 2.f);
                    const auto text = z.tries ? std::to_string(z.percent()) + "%" : "-";
                    const auto size = ImGui::CalcTextSize(text.c_str());
                    draw.AddText({at.x + (cell - size.x) * .5f, at.y + (height - size.y) * .5f - 1.f},
                                 color(z.tries ? theme.text : theme.secondary), text.c_str());
                }
                ImGui::Dummy({rightWidth, height * 3.f});
            }
            ImGui::PopStyleVar();
            ImGui::EndGroup();
            menu.column = 0;
