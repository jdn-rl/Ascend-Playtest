// Render: the Rings page. Included by TrainingWindow.cpp.

            auto& options = settings.ringsOptions;
            constexpr float gap = 34.f;
            const float width = std::floor((ImGui::GetContentRegionAvail().x - gap) * .5f);
            const auto origin = ImGui::GetCursorScreenPos();
            const float bodyHeight = bodyEnd.y - origin.y - 7.f;
            const float divideX = origin.x + width + gap * .5f;
            ImGui::GetWindowDrawList()->AddLine({divideX, origin.y + 4.f},
                {divideX, origin.y + bodyHeight - 6.f}, color(tinted(theme, .18f)));
            menu.column = 1;
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, 7.f});
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10.f, 9.f});
            ImGui::BeginChild("##rings_options", {width, bodyHeight - 6.f}, false);
            const float optionsScroll = menu.scrollSide(1);
            ImGui::SetWindowFontScale(1.08f);
            const float controlWidth = ImGui::GetContentRegionAvail().x;
            std::string standing;
            if (options.mode == training::rings::Mode::chase) {
                const auto key = ChaseSelection(settings, progress.applied, progress.ringsActive, arenas.get());
                const auto course = std::ranges::find(progress.chaseCourses, key.value_or(training::rings::ChaseKey{}),
                                                      &std::pair<training::rings::ChaseKey, float>::first);
                if (key) standing = course != progress.chaseCourses.end() && course->second > 0.f
                    ? "Time to beat: " + training::rings::clockText(course->second, true)
                    : "Finish once to set the run to chase.";
            }
            changed |= renderRingsOptions(menu, theme, options, settings.ringsStickGuide, controlWidth, standing, iconTexture(trophyIcon_.get()));
            // Ring Color: preset dots and saved colors, or the custom picker. It follows the Menu Color until changed.
            std::array<training::UiColor, training::presetAccents.size()> ringPresets{};
            for (std::size_t i = 0; i < ringPresets.size(); ++i)
                ringPresets[i] = training::accentColor(training::defaultAppearance, training::presetAccents[i]);
            const auto toByte = [](float v) { return std::clamp(static_cast<int>(std::lround(v * 255.f)), 0, 255); };
            auto& ring = settings.ringColor;
            const auto ringInk = ringColorFor(ring, training::UiColor{theme.accent.x, theme.accent.y, theme.accent.z});
            const int ringChoice = [&] {
                if (ring.followMenu) return -1;
                for (std::size_t i = 0; i < ringPresets.size(); ++i)
                    if (toByte(ringPresets[i].r) == ring.r && toByte(ringPresets[i].g) == ring.g && toByte(ringPresets[i].b) == ring.b)
                        return static_cast<int>(i);
                return -1;
            }();
            const training::CustomColor ringCustom{!ring.followMenu && ringChoice < 0, ring.r, ring.g, ring.b};
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Ring Color");
            ImGui::SameLine(0.f, 14.f);
            int chosenRing = ringChoice;
            std::optional<training::CustomColor> chosenSavedRing, deletedRing;
            bool ringCustomClicked = false;
            ImGuiID ringButtonId = 0;
            if (colorDropdownPicker(menu, "##ring_color", ringInk, ringPresets, ringChoice, ringCustom,
                                    settings.savedCustomColors, chosenRing, chosenSavedRing, deletedRing,
                                    ringCustomClicked, ringButtonId)) {
                if (deletedRing) {
                    std::erase_if(settings.savedCustomColors, [&](const training::CustomColor& c) {
                        return c.r == deletedRing->r && c.g == deletedRing->g && c.b == deletedRing->b;
                    });
                } else if (chosenSavedRing) {
                    ring = {false, chosenSavedRing->r, chosenSavedRing->g, chosenSavedRing->b};
                } else if (chosenRing >= 0 && chosenRing < static_cast<int>(ringPresets.size())) {
                    const auto& c = ringPresets[static_cast<std::size_t>(chosenRing)];
                    ring = {false, toByte(c.r), toByte(c.g), toByte(c.b)};
                }
                changed = true;
            }
            if (chosenSavedRing) {
                colorPickerState.open(3, ringButtonId, training::board::rgb(chosenSavedRing->r, chosenSavedRing->g, chosenSavedRing->b));
                colorPickerState.replacing = *chosenSavedRing;
            }
            if (ringCustomClicked) {
                colorPickerState.open(3, ringButtonId, ringInk);
                menu.sound = training::MenuSound::open;
            }
            const float previewSpace = ImGui::GetWindowHeight() - ImGui::GetCursorPosY();
            ringPreview(theme, ringInk, controlWidth, std::clamp(previewSpace - 8.f, 56.f, 230.f),
                        settings.ringsOptions.mode, settings.ringsOptions.difficulty);
            menu.anchorScrolledFocus(optionsScroll);
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
            ImGui::SameLine(0.f, gap);
            menu.column = 2;
            ImGui::BeginGroup();
            changed |= renderArenaPicker(menu, theme, headings, arenas.get(), settings,
                                         {settings.ringsArena, settings.ringsRandomFavorite, settings.ringsRecentArenas, false, true},
                                         arenaSearch_, arenaFiltersOpen_, arenaFavoritesTab_, pendingArenaPins_,
                                         arenaFavoriteTarget, resetArenaScroll_.exchange(false), width, bodyHeight, arenaTexture);
            ImGui::EndGroup();
            menu.column = 0;
            sideSwitchBadge(menu, theme, {divideX, std::floor(origin.y + bodyHeight * .5f)});
