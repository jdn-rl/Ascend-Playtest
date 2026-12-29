// Render: the Home page. Included by TrainingWindow.cpp.

            struct Card {
                const char* name;
                const char* description;
                HomeCardKind kind;
            };
            constexpr std::array cards{
                Card{"Striker", "Practice shot placement and power in realistic scenarios.", HomeCardKind::striker},
                Card{"Double Taps", "Practice double taps from a variety of situations.", HomeCardKind::doubleTaps},
                Card{"Aerial Shots", "Practice aerial shots from common in-game situations.", HomeCardKind::aerialShots},
                Card{"Defense", "Read a specific attack or defend a live 1v1.", HomeCardKind::defense},
                Card{"Ground Game", "1v1 dribbles, cuts, and flicks against a live reactive AI bot.", HomeCardKind::groundGame},
                Card{"Offense", "Practice real offense scenarios against an opponent.", HomeCardKind::matchFlow},
                Card{"Warmup", "Build and play a timed warmup routine before ranked.", HomeCardKind::warmup},
                Card{"Daily Challenge", "Complete the daily challenge to build your streak.", HomeCardKind::daily},
                Card{"Freeplay", "Practice freely with optional goal barriers.", HomeCardKind::freeplay},
                Card{"The Benchmark", "", HomeCardKind::benchmark},
                Card{"Mechanics Lab", "", HomeCardKind::lab},
                Card{"Rings", "Fly through rings without touching anything.", HomeCardKind::rings},
                Card{"Bot Matches", "Play full matches with and against bots at your rank.", HomeCardKind::botMatch},
                Card{"Freestyle", "Score as many points as you can in one shot.", HomeCardKind::freestyle},
                Card{"Workshop", "Download and play community maps.", HomeCardKind::workshop},
                Card{"Aim Trainer", "Hit goal or wall targets.", HomeCardKind::aim},
            };
            // A card's number is saved with the favorites, so keep the IDs stable when placing a new tile.
            constexpr std::array<unsigned, cards.size()> cardOrder{0, 1, 2, 13, 3, 4, 5, 6, 7, 8, 9, 10, 15, 11, 14, 12};
            const float available = ImGui::GetContentRegionAvail().x;
            const float gap = ImGui::GetStyle().ItemSpacing.x;
            const int columns = available >= (training::board::enabled ? 800.f : 890.f) ? 4 : available >= 700.f ? 3 : available >= 450.f ? 2 : 1;
            const float cardWidth = std::min(280.f, (available - (columns - 1) * gap) / columns);
            const unsigned currentFavorites = settings.favorites;
            // The Daily Challenge, Ground Game and Offense are set aside: their pages and data stay, but nothing leads to them.
            const auto hidden = [sharable = training::sharableMode()](unsigned index) {
                return index == 7u
                    || (sharable && index == 9u)
                    || (index == 15u && training::playtestBuild)
                    || (index == 12u && !training::developerFeaturesEnabled())
                    || (!training::board::enabled && index >= 9)
                    || (index < 6 && !training::modeOffered(static_cast<int>(index)));
            };
            const auto openDrillFirst = [&](bool pinned) -> const char* {
                for (const unsigned index : cardOrder)
                    if (!hidden(index) && ((currentFavorites & (1u << index)) != 0) == pinned) return cards[index].name;
                return nullptr;
            };
            // Coming back from a mode, the focus returns to that mode's row.
            if (homeRow_ >= 0 && homeRow_ < static_cast<int>(cards.size()) && !hidden(homeRow_)) {
                ImGui::PushID(cards[homeRow_].name);
                menu.resume("##open");
                ImGui::PopID();
            }
            // Controller focus starts on the first drill, not on the entry cards above it.
            const char* firstDrill = openDrillFirst(true);
            if (!firstDrill) firstDrill = openDrillFirst(false);
            if (firstDrill) {
                ImGui::PushID(firstDrill);
                menu.prefer("##open");
                ImGui::PopID();
            }
            const auto openCard = [&](HomeCardKind kind, unsigned index) {
                if (kind == HomeCardKind::defense) {
                    navigate(MenuPage::defense);
                } else if (kind == HomeCardKind::groundGame) {
                    navigate(MenuPage::groundGame);
                } else if (kind == HomeCardKind::matchFlow) {
                    navigate(MenuPage::matchFlow);
                } else if (kind == HomeCardKind::warmup) {
                    navigate(MenuPage::warmup);
                } else if (kind == HomeCardKind::daily) {
                    navigate(MenuPage::daily);
                } else if (kind == HomeCardKind::freeplay) {
                    navigate(MenuPage::freeplay);
                } else if (kind == HomeCardKind::benchmark) {
                    benchmarkView_ = BenchmarkView::home;
                    benchmarkTrail_.clear();
                    navigate(MenuPage::benchmark);
                } else if (kind == HomeCardKind::lab) {
                    navigate(MenuPage::lab);
                } else if (kind == HomeCardKind::rings) {
                    navigate(MenuPage::rings);
                } else if (kind == HomeCardKind::botMatch) {
                    navigate(MenuPage::botMatch);
                } else if (kind == HomeCardKind::freestyle) {
                    navigate(MenuPage::freestyle);
                } else if (kind == HomeCardKind::workshop) {
                    navigate(MenuPage::workshop);
                } else if (kind == HomeCardKind::aim) {
                    navigate(MenuPage::aim);
                } else {
                    settings.selectExercise(static_cast<training::Exercise>(index));
                    changed = true;
                    navigate(MenuPage::shooting);
                }
            };
            auto tileIcons = playlistIcons;
            void* benchmarkTile = nullptr;
            void* labTile = nullptr;
            void* ringsTile = nullptr;
            void* freestyleTile = nullptr;
            void* workshopTile = nullptr;
            if constexpr (training::board::enabled) {
                for (std::size_t i = 0; i < glyphImages.size(); ++i) tileIcons[i] = tileIconTexture(glyphImages[i]);
                benchmarkTile = tileIconTexture(benchmarkIcon_.get());
                labTile = tileIconTexture(labIcon_.get());
                ringsTile = tileIconTexture(ringsIcon_.get());
                freestyleTile = tileIconTexture(freestyleIcon_.get());
                workshopTile = tileIconTexture(workshopIcon_.get());
            } else {
                const float gridWidth = columns * cardWidth + (columns - 1) * gap;
                const bool sideBySide = columns >= 2;
                const float featureWidth = sideBySide ? (gridWidth - gap) * .5f : gridWidth;
                if (featureCard(menu, theme, iconTexture(benchmarkIcon_.get()), headings, "The Benchmark",
                                "Test your mechanics and track how you improve.", featureWidth))
                    openCard(HomeCardKind::benchmark, 9);
                if (sideBySide) ImGui::SameLine();
                if (featureCard(menu, theme, iconTexture(labIcon_.get()), headings, "Mechanics Lab",
                                "Learn mechanics with Sensei.", featureWidth))
                    openCard(HomeCardKind::lab, 10);
            }
            // Two lines each, so the tiles stay close to square.
            constexpr std::array<const char*, cards.size()> tileText{
                "Powerful shots in real scenarios.", "Double taps from any situation.", "Aerial shots from common situations.",
                "Read a specific attack or defend a live 1v1.", "Dribble and flick against a live bot.", "Attack against an opponent.",
                "A timed routine before ranked.", "Keep your daily streak alive.", "Practice freely with goal barriers.",
                "Test and track your mechanics.", "Learn mechanics with Sensei.", "Fly through rings in open sky.",
                "Full Duel, Doubles or Standard at any rank.",
                "One setup. Do your best shot.", "Download and play community maps.", "Hit goal or wall targets."};
            const int tileCount = static_cast<int>(std::ranges::count_if(std::views::iota(0u, static_cast<unsigned>(cards.size())),
                [&](unsigned index) { return !hidden(index); }));
            const int tileRows = (tileCount + columns - 1) / columns;
            // Practice This Next takes the free places after the last tile, or a line of its own when they are too few.
            const bool practiceNext = training::benchmark::practiceNextOnHome && training::board::enabled
                && training::developerFeaturesEnabled() && !progress.benchmarkRunning;
            const int freePlaces = tileRows * columns - tileCount;
            const bool practiceLine = practiceNext && freePlaces < 2;
            constexpr float practiceLineHeight = 66.f;
            const float tileHeight = std::clamp(std::floor((ImGui::GetContentRegionAvail().y
                - (practiceLine ? practiceLineHeight + ImGui::GetStyle().ItemSpacing.y : 0.f)
                - (tileRows - 1) * ImGui::GetStyle().ItemSpacing.y) / tileRows), homeTileMinHeight, homeTileHeight);
            const auto drawCard = [&](const Card& card, unsigned index, bool pinned) {
                if constexpr (training::board::enabled)
                {
                    // Christmas alternates red and green tiles like a checkerboard.
                    auto tileTheme = theme;
                    if (theme.festive && (index + index / columns) % 2) tileTheme.accent = secondAccent(theme);
                    return homeTile(menu, tileTheme, headings, card.name, tileText[index], cardWidth, tileHeight, pinned,
                        [&](ImDrawList& draw, ImVec2 at, float side, const Theme& ink, bool glow) {
                            if (card.kind == HomeCardKind::aim) {
                                aimIcon(draw, at, side, ink);
                            } else if (card.kind == HomeCardKind::benchmark || card.kind == HomeCardKind::lab || card.kind == HomeCardKind::rings) {
                                // These fill their whole picture; the others have a margin.
                                const float rim = side * .1f;
                                void* tile = card.kind == HomeCardKind::lab ? labTile : card.kind == HomeCardKind::rings ? ringsTile : benchmarkTile;
                                if (glow) paintIconGlow(draw, {at.x + rim, at.y + rim}, side - 2.f * rim, ink, iconGlow(tile));
                                paintIcon(draw, tile, {at.x + rim, at.y + rim}, side - 2.f * rim, ink);
                            } else if (card.kind == HomeCardKind::freestyle || card.kind == HomeCardKind::workshop) {
                                void* tile = card.kind == HomeCardKind::workshop ? workshopTile : freestyleTile;
                                if (glow) paintIconGlow(draw, at, side, ink, iconGlow(tile));
                                paintIcon(draw, tile, at, side, ink);
                            } else {
                                const int glyph = card.kind == HomeCardKind::botMatch ? 5 : static_cast<int>(card.kind);
                                if (glow) paintIconGlow(draw, at, side, ink, glyphGlow(glyph));
                                paintPlaylistGlyph(draw, at, side, glyph, ink, tileIcons);
                            }
                        });
                }
                else
                    return trainingCard(menu, theme, tileIcons, card.kind, headings,
                                        card.name, card.description, cardWidth, pinned, glyphGlow(static_cast<int>(card.kind)));
            };
            int position = 0;
            for (const bool pinned : {true, false}) {
                for (const unsigned index : cardOrder) {
                    if (hidden(index)) continue;
                    const unsigned bit = 1u << index;
                    if (((currentFavorites & bit) != 0) != pinned) continue;
                    const auto& card = cards[index];
                    if (position++ % columns != 0) ImGui::SameLine();
                    const auto cardInput = drawCard(card, index, pinned);
                    if (cardInput.favoriteTarget) favoriteTarget = bit;
                    if (cardInput.open) openCard(card.kind, index);
                    if (cardInput.toggleFavorite) {
                        settings.favorites ^= bit;
                        changed = true;
                    }
                }
            }
            if (practiceNext) {
                namespace bench = training::benchmark;
                std::lock_guard benchmarkLock(benchmarkMutex_);
                const auto& scores = AreaScores();
                const auto ranked = bench::weakest(scores);
                const float fill = practiceLine ? columns * cardWidth + (columns - 1) * gap : freePlaces * cardWidth + (freePlaces - 1) * gap;
                if (!practiceLine) ImGui::SameLine();
                std::string title = "Practice This Next", detail, figure, note;
                if (!ranked.empty()) {
                    const auto& lowest = ranked.front();
                    title = lowest.name();
                    figure = bench::rateText(lowest.percent());
                    note = "of your last " + std::to_string(lowest.tried);
                    detail = practiceLine ? "Lowest scoring of your last " + std::to_string(lowest.tried) + ". Practice " + std::to_string(bench::weaknessAttempts) + "."
                        : "Your lowest-scoring shot. Practice it for " + std::to_string(bench::weaknessAttempts) + " attempts.";
                } else if (const auto nearest = bench::closest(scores)) {
                    title = nearest->name();
                    detail = std::to_string(bench::weaknessNeeds - nearest->tried) + " more attempts and Ascend can start naming your lowest-scoring shot.";
                } else {
                    title = "Nothing to compare yet";
                    detail = "After " + std::to_string(bench::weaknessNeeds) + " attempts at one kind of shot, your lowest-scoring one shows here.";
                }
                if (practiceCard(menu, theme, headings, tileIconTexture(statsIcon_.get()), title, detail, figure, note,
                                 fill, practiceLine ? practiceLineHeight : tileHeight) && !benchmarkUnsaved_) {
                    practicePlan_ = bench::planFor(std::span(ranked).first(1), bench::weaknessAttempts, benchmarkHistory_.plan);
                    request = Action::benchmark;
                    open = false;
                }
            }
