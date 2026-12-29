// The Replays tab. Included inside the page switch in TrainingWindow.cpp.
// ReplayLibrary.h owns the rules and ReplayService.h the files and downloads. This only lays them out.
            namespace rp = ascend::replays;
            auto& view = replayView_;
            if (!replays_) replays_ = std::make_unique<rp::Service>(TagameFolder(), settingsPath_.parent_path());
            auto& service = *replays_;
            if (!view.active) {
                view.active = true;
                view.renaming = false;
                view.toDetails = false;
                view.toList = menu.controller(); // The pad starts on the list.
                service.rescan();
            }
            if (!view.review) view.review = std::make_shared<ascend::review::Desk>(settingsPath_.parent_path());
            auto& desk = *view.review;
            desk.look(ImGui::GetTime());
            desk.animating = false;
            const auto library = service.library();
            const auto marks = service.marks();
            auto& draw = *ImGui::GetWindowDrawList();
            const float fullWidth = ImGui::GetContentRegionAvail().x;
            const auto spacing = ImGui::GetStyle().ItemSpacing;
            const auto muted = color(theme.secondary), ink = color(theme.text);
            const auto hairline = color(blend(theme.panel, theme.text, .13f));
            const auto winInk = IM_COL32(111, 207, 127, 255), lossInk = IM_COL32(255, 122, 107, 255);
            const float rowButton = ImGui::GetFrameHeight() + 3.f;

            constexpr std::array months{"January", "February", "March", "April", "May", "June", "July",
                                        "August", "September", "October", "November", "December"};
            constexpr std::array weekdays{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
            std::tm local{};
            const std::time_t now = std::time(nullptr);
            localtime_s(&local, &now);
            const int today = (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
            const auto shortDate = [&months](int date) {
                return date ? std::string{months[static_cast<std::size_t>(date / 100 % 100 - 1) % 12]}.substr(0, 3) + " "
                    + std::to_string(date % 100) : std::string{"Unknown date"};
            };
            const auto fullDate = [&](int date) {
                return shortDate(date) + (date && date / 10000 != today / 10000 ? ", " + std::to_string(date / 10000) : "");
            };
            const auto clock = [](int minute) {
                char text[16];
                const int hour = minute / 60 % 24;
                std::snprintf(text, sizeof(text), "%d:%02d %s", hour % 12 ? hour % 12 : 12, minute % 60, hour < 12 ? "AM" : "PM");
                return std::string{text};
            };
            // The day and minute a game started. Its file is dated when it ended, which can be the next day.
            const auto kickoff = [](const rp::Replay& replay) {
                const int minute = replay.minute - replay.seconds() / 60;
                return minute >= 0 ? std::pair{replay.date, minute}
                                   : std::pair{rp::fromDays(rp::toDays(replay.date) - std::chrono::days{1}), minute + 1440};
            };
            const auto duration = [](int seconds) {
                char text[16];
                std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
                return std::string{text};
            };
            const auto mapName = [&](const std::string& id) {
                const auto wanted = rp::lower(id);
                if (arenas)
                    for (const auto& arena : *arenas)
                        if (rp::lower(arena.id) == wanted) return arena.name;
                if (wanted.empty() || wanted == "none") return std::string{"Unknown arena"};
                auto name = wanted.ends_with("_p") ? wanted.substr(0, wanted.size() - 2) : wanted;
                bool start = true;
                for (auto& c : name) {
                    if (c == '_') c = ' ';
                    else if (start && c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
                    start = c == ' ';
                }
                return name;
            };
            // `crop` trims the picture to the box rather than stretching it. The pictures are twice as wide as tall.
            const auto arenaImage = [&](ImDrawList& list, const std::string& map, ImVec2 min, ImVec2 size, bool crop = false) {
                const ImVec2 max{min.x + size.x, min.y + size.y};
                list.AddRectFilled(min, max, color(blend(theme.panel, theme.text, .07f)), 3.f);
                const float shape = size.x / std::max(1.f, size.y) / 2.f;
                const float u = crop && shape < 1.f ? (1.f - shape) * .5f : 0.f, v = crop && shape > 1.f ? (1.f - 1.f / shape) * .5f : 0.f;
                if (const auto texture = arenaTexture(rp::lower(map))) list.AddImageRounded(texture, min, max, {u, v}, {1.f - u, 1.f - v}, IM_COL32_WHITE, 3.f);
            };
            const auto clipped = [&](ImDrawList& list, ImVec2 at, float width, ImU32 tint, const std::string& text) {
                ImGui::PushStyleColor(ImGuiCol_Text, tint);
                const ImVec2 end{at.x + width, at.y + ImGui::GetFontSize()};
                ImGui::RenderTextEllipsis(&list, at, end, end.x, end.x, text.c_str(), nullptr, nullptr);
                ImGui::PopStyleColor();
            };
            const auto chip = [&](const std::string& label, bool selected, float width) {
                if (selected) pushPrimary(theme, theme.selection);
                const bool pressed = menu.button(label.c_str(), {width, rowButton});
                if (selected) ImGui::PopStyleColor(4);
                return pressed;
            };

            // Enter that ends typing must not also press Watch.
            const bool typed = view.typing;
            const bool rowsByPad = menu.controller();

            const ImVec4 trouble{1.f, .48f, .42f, 1.f};
            const auto clipboard = [] {
                const char* text = ImGui::GetClipboardText();
                std::string out = text ? text : "";
                while (!out.empty() && static_cast<unsigned char>(out.back()) <= ' ') out.pop_back();
                return out.substr(std::min(out.size(), out.find_first_not_of(" \t\r\n")));
            };
            // Only after Get Upload Token, and only something shaped like a token.
            const auto pickUpToken = [&](bool busy) {
                if (!view.awaitingKey || busy || GetClipboardSequenceNumber() == view.clipboard) return;
                view.clipboard = GetClipboardSequenceNumber();
                if (const auto key = clipboard(); rp::looksLikeApiKey(key)) {
                    view.connecting = true;
                    service.connect(key);
                }
            };
            const auto tokenButtons = [&](bool busy) {
                if (chip("Get Key##key", true, 200.f)) {
                    view.awaitingKey = true;
                    view.keyRefused = false;
                    view.clipboard = GetClipboardSequenceNumber();
                    ShellExecuteW(nullptr, L"open", L"https://ballchasing.com/upload", nullptr, nullptr, SW_SHOWNORMAL);
                }
                ImGui::SameLine();
                if (chip("Paste Key##key", false, 140.f) && !busy) {
                    const auto key = clipboard();
                    view.keyRefused = key.size() < 16 || key.size() > 128 || key.find_first_of(" \t\r\n") != std::string::npos;
                    if (!view.keyRefused) {
                        view.connecting = true;
                        service.connect(key);
                    }
                }
            };
            // Buttons that sit on a strip or a popup stand a clear step above it.
            const auto pushRaised = [&] {
                ImGui::PushStyleColor(ImGuiCol_Button, blend(theme.panel, theme.text, .20f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(theme.panel, theme.text, .29f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(theme.panel, theme.text, .34f));
            };

            // ---- Sections ----
            // L2 and R2 change the section, so the D-pad only visits what is below it.
            constexpr std::array sections{"My Replays", "Public Replays", "Review"};
            const bool sharableReplays = training::sharableMode();
            const int sectionCount = sharableReplays ? 2 : 3;
            if (view.section >= sectionCount) view.section = 0;
            const bool inCalendar = view.section == 0 && view.calendar; // It takes the tabs' place.
            if (!inCalendar) stepWithTriggers(menu, view.section, sectionCount, sections.data());
            // A jump to the list still waiting for its row must not pull the pad back once the player has moved on.
            if (events & (training::menuUp | training::menuDown | training::menuLeft | training::menuRight)) view.toList = false;
            // A token that stopped working is asked for again, above the whole pro side.
            if (view.section == 1 && !service.apiKey().empty() && service.badKey()) {
                const auto state = service.pro();
                pickUpToken(state.busy);
                const auto at = ImGui::GetCursorScreenPos();
                const float height = rowButton + 16.f;
                draw.AddRectFilled(at, {at.x + fullWidth, at.y + height}, color(blend(theme.panel, trouble, .16f)), 8.f);
                draw.AddRect(at, {at.x + fullWidth, at.y + height}, color(trouble), 8.f, 0, 1.5f);
                const char* text = state.busy ? "Checking the key..." : view.keyRefused ? "There's no upload token on the clipboard."
                    : view.awaitingKey ? "Waiting for you to copy the key..." : "ballchasing.com no longer accepts your key.";
                draw.AddText({at.x + 14.f, at.y + (height - ImGui::GetFontSize()) * .5f}, ink, text);
                ImGui::SetCursorScreenPos({at.x + fullWidth - 200.f - 140.f - spacing.x - 10.f, at.y + 8.f});
                tokenButtons(state.busy);
                ImGui::SetCursorScreenPos({at.x, at.y + height + spacing.y});
            }
            if (view.connecting && !service.apiKey().empty() && !service.badKey() && !service.pro().busy) {
                view.connecting = false;
                view.connected = true;
                view.connectedSince = 0.;
            }
            if (service.apiKey().empty()) view.connected = false;
            if (view.section == 1 && view.connected && connectedStrip(theme, view.connectedSince)) view.connected = false;
            // The search bar goes above them and both stay on the left, so the panel has the whole height beside them.
            const auto top = ImGui::GetCursorScreenPos();
            const float listWidth = std::floor((fullWidth - replayExtra) * .57f); // What the window grows by is the panel's.
            if (inCalendar) {
                const auto at = ImGui::GetCursorScreenPos();
                if (chip("Close Calendar##calendar", false, 240.f)) {
                    view.calendar = false;
                    view.toCalendar = rowsByPad;
                }
                if (rowsByPad) buttonGlyph(draw, {at.x + 21.f, at.y + rowButton * .5f}, 12, theme, menu.playStation(), nullptr, menu.buttonIcon(12));
            } else {
                if (view.section == 0 || (view.section == 1 && !service.apiKey().empty()))
                    ImGui::SetCursorScreenPos({top.x, top.y + rowButton + spacing.y});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6.f, spacing.y});
                if (rowsByPad) { triggerBadge(menu, theme, 15, rowButton); ImGui::SameLine(); }
                for (int i = 0; i < sectionCount; ++i) {
                    if (i) ImGui::SameLine();
                    const bool shown = view.section == i;
                    if (shown) pushPrimary(theme, theme.selection);
                    const float wide = std::max(128.f, ImGui::CalcTextSize(sections[static_cast<std::size_t>(i)]).x + 28.f);
                    if (menu.button(sections[static_cast<std::size_t>(i)], {wide, rowButton}, training::MenuSound::accept, !rowsByPad)) view.section = i;
                    if (shown) ImGui::PopStyleColor(4);
                }
                if (rowsByPad) { ImGui::SameLine(); triggerBadge(menu, theme, 16, rowButton); }
                ImGui::PopStyleVar();
            }
            if (view.section != view.lastSection) {
                view.lastSection = view.section;
                view.renaming = view.filtersOpen = view.calendar = false;
                view.toList = rowsByPad; // The pad starts on the list.
            }
            // The undo bar takes its room from the bottom so it never covers a button.
            const double undoLeft = desk.removed ? 1. - (ImGui::GetTime() - desk.removedAt) / ascend::review::undoSeconds : 0.;
            if (undoLeft <= 0.) desk.removed.reset();
            const bool noteRemoved = !sharableReplays && view.section == 2 && desk.removed;
            const auto undo = noteRemoved ? std::optional{static_cast<float>(undoLeft)} : service.undoRemaining();
            const auto notice = undo ? std::string{} : service.notice();
            const float undoHeight = undo || !notice.empty() ? 46.f : 0.f;
            const auto paneHeight = [&] { return std::max(160.f, ImGui::GetContentRegionAvail().y - undoHeight - 2.f); };

            // The list, and above it its filters. The panel beside them keeps its height.
            constexpr float control = 28.f, between = 6.f; // The height of a filter, and the gap after it.
            const auto searchBar = [&](const char* id, const char* hint, char* text, std::size_t size, float buttons) {
                ImGui::SetCursorScreenPos(top);
                ImGui::SetNextItemWidth(listWidth - buttons);
                ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, 9.5f});
                const bool entered = ImGui::InputTextWithHint(id, hint, text, size, ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::PopStyleVar();
                ImGui::PopItemFlag();
                ImGui::SameLine();
                return entered;
            };
            const auto pushBare = [&] {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.f, 0.f, 0.f, 0.f});
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(theme.panel, theme.text, .15f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(theme.panel, theme.text, .24f));
            };
            // One of a few choices shown side by side. True when another one was picked.
            const auto segments = [&](const char* id, const auto& names, int& value, ImVec2 at) {
                float total = 0.f;
                for (const auto* name : names) total += std::ceil(ImGui::CalcTextSize(name).x) + 22.f;
                auto& list = *ImGui::GetWindowDrawList();
                list.AddRectFilled(at, {at.x + total, at.y + control}, color(blend(theme.panel, theme.text, .06f)), 4.f);
                list.AddRect(at, {at.x + total, at.y + control}, color(blend(theme.panel, theme.text, .26f)), 4.f);
                bool changed = false;
                float x = at.x;
                for (int i = 0; i < static_cast<int>(names.size()); ++i) {
                    const auto* name = names[static_cast<std::size_t>(i)];
                    const float width = std::ceil(ImGui::CalcTextSize(name).x) + 22.f;
                    ImGui::SetCursorScreenPos({x, at.y});
                    const bool on = value == i;
                    if (on) pushPrimary(theme, theme.selection);
                    else pushBare();
                    if (menu.button((std::string{name} + "##" + id).c_str(), {width, control}) && !on) value = i, changed = true;
                    ImGui::PopStyleColor(on ? 4 : 3);
                    x += width;
                }
                return changed;
            };
            // Clearing is an action, not a filter, so it is a quiet line with a cross instead of another box.
            const auto clearLink = [&](const char* id, const char* words, bool anything, float right, float y) {
                const float width = std::ceil(ImGui::CalcTextSize(words).x) + 30.f;
                ImGui::SetCursorScreenPos({right - width, y});
                pushBare();
                const bool pressed = menu.button(id, {width, control});
                const bool hovered = !rowsByPad && ImGui::IsItemHovered();
                ImGui::PopStyleColor(3);
                auto& list = *ImGui::GetWindowDrawList();
                const auto tint = !anything ? color(blend(theme.panel, theme.text, .34f)) : hovered ? ink : muted;
                const ImVec2 cross{right - width + 11.f, y + control * .5f};
                list.AddLine({cross.x - 3.5f, cross.y - 3.5f}, {cross.x + 3.5f, cross.y + 3.5f}, tint, 1.5f);
                list.AddLine({cross.x + 3.5f, cross.y - 3.5f}, {cross.x - 3.5f, cross.y + 3.5f}, tint, 1.5f);
                list.AddText({right - width + 21.f, y + (control - ImGui::GetFontSize()) * .5f}, tint, words);
                return pressed && anything;
            };

            // A skill tier's emblem, from 1 (Bronze I) to 22. Nothing for an unknown one.
            const auto rankIcon = [&](ImDrawList& list, int tier, ImVec2 centre, float size) {
                if (tier < 1 || tier > static_cast<int>(tierIcons_.size())) return;
                if (auto* icon = smallIconTexture(tierIcons_[static_cast<std::size_t>(tier - 1)].get()))
                    list.AddImage(icon, {centre.x - size * .5f, centre.y - size * .5f}, {centre.x + size * .5f, centre.y + size * .5f});
            };

            // ---- What both lists share ----
            struct Piece {
                std::string text;
                bool marked = false; // A pro who was picked or searched for.
            };
            struct Row {
                std::string id;
                std::vector<Piece> title, detail;
                std::string map;
                int result = 0;                // 1 won, -1 lost.
                bool scored = false, decided = false;
                int mine = 0, theirs = 0;
                int star = -1;                 // -1 for none, otherwise whether it is a favorite.
                int rank = 0;                  // The lobby's average skill tier, or 0.
            };
            enum class RowInput { none, look, open, star }; // `look` is the pad resting on a row.
            const auto resultWord = [](int result) { return std::string{result > 0 ? "WIN" : result < 0 ? "LOSS" : "DRAW"}; };
            // One line of a card. A marked name is bold, in the Menu Color, or white where the card is filled with it.
            const auto writeLine = [&](ImDrawList& list, ImVec2 at, float width, ImU32 tint, bool chosen, const std::vector<Piece>& pieces) {
                const float right = at.x + width;
                float x = at.x;
                for (const auto& piece : pieces) {
                    if (right - x < 16.f) break;
                    ImFont* bold = piece.marked ? boldBodyFont(headingFonts_.get()) : nullptr;
                    if (bold) ImGui::PushFont(bold);
                    if (piece.marked && chosen) clipped(list, {x + 1.f, at.y + 1.f}, right - x, IM_COL32(0, 0, 0, 170), piece.text);
                    clipped(list, {x, at.y}, right - x, !piece.marked ? tint : chosen ? IM_COL32_WHITE : color(theme.accent), piece.text);
                    x += ImGui::CalcTextSize(piece.text.c_str()).x;
                    if (bold) ImGui::PopFont();
                }
            };
            const auto listRow = [&](const Row& row, bool chosen, float width, float height) {
                auto& list = *ImGui::GetWindowDrawList();
                auto input = RowInput::none;
                ImGui::PushID(row.id.c_str());
                const auto at = ImGui::GetCursorScreenPos();
                const ImVec2 end{at.x + width, at.y + height - 6.f};
                const float middle = (at.y + end.y) * .5f;
                const ImRect star{{end.x - 44.f, middle - 20.f}, {end.x - 4.f, middle + 20.f}};
                bool starHovered = false;
                if (row.star >= 0) {
                    if (menu.region("##star", star, false)) input = RowInput::star;
                    starHovered = !rowsByPad && ImGui::IsItemHovered();
                }
                if (view.toList && chosen) {
                    menu.focus("##row");
                    view.toList = false;
                }
                if (menu.region("##row", {at, end}) && input == RowInput::none) input = RowInput::open;
                const bool hovered = !rowsByPad && ImGui::IsItemHovered();
                if (row.star >= 0 && menu.focused("##row") && menu.input(training::menuFavorite)) input = RowInput::star;
                if (input == RowInput::none && rowsByPad && menu.focused("##row")) input = RowInput::look;
                list.AddRectFilled(at, end, color(chosen ? tinted(theme, theme.selection) : blend(theme.panel, theme.text, hovered ? .09f : .045f)), 4.f);
                const auto text = chosen ? color(selectedInk(theme)) : ink, soft = chosen ? text : muted;
                const float imageHeight = end.y - at.y - 12.f, imageWidth = std::floor(std::min(imageHeight * 1.65f, width * .22f));
                arenaImage(list, row.map, {at.x + 6.f, at.y + 6.f}, {imageWidth, imageHeight});
                // The rank keeps its place when unknown, so the names of every row line up.
                const float badge = std::floor(std::min(38.f, imageHeight * .7f));
                const ImVec2 emblem{at.x + 6.f + imageWidth + 6.f + badge * .5f, middle};
                rankIcon(list, row.rank, emblem, badge);
                const float x = emblem.x + badge * .5f + 10.f, line = ImGui::GetFontSize();
                const float right = row.star >= 0 ? end.x - 52.f : end.x - 14.f, results = right - 52.f;
                writeLine(list, {x, middle - line - 2.f}, results - x - 8.f, text, chosen, row.title);
                writeLine(list, {x, middle + 4.f}, results - x - 8.f, soft, chosen, row.detail);
                if (row.scored) {
                    const auto score = std::to_string(row.mine) + " - " + std::to_string(row.theirs);
                    const auto put = [&](const std::string& what, float y, ImU32 shade) {
                        headings.paint(list, what, 20.f, {right - headings.width(what, 20.f), y}, shade);
                    };
                    if (row.decided) put(resultWord(row.result), middle - 24.f, chosen ? text : row.result > 0 ? winInk : row.result < 0 ? lossInk : ink);
                    put(score, row.decided ? middle + 2.f : middle - 11.f, text);
                }
                if (row.star >= 0) {
                    const bool on = (row.star != 0) != (input == RowInput::star);
                    paintStar(list, star.GetCenter(), on, chosen ? text : color(on || starHovered ? theme.accent : theme.secondary));
                }
                menu.paintFocus(ImGui::GetID("##row"), at, end, false, 4.f);
                ImGui::SetCursorScreenPos(at);
                ImGui::Dummy({width, height});
                ImGui::PopID();
                return input;
            };
            // Six rows fit. Only the ones near the view are built: a page's margin keeps controller focus moving.
            const auto listRows = [&](std::size_t count, float height, const auto& build) {
                const float width = ImGui::GetContentRegionAvail().x, rowHeight = std::floor(std::max(height / 6.f, 72.f));
                const float top = ImGui::GetScrollY() - height, bottom = ImGui::GetScrollY() + 2.f * height;
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.f, 0.f});
                float gap = 0.f;
                for (std::size_t i = 0; i < count; ++i) {
                    const float y = static_cast<float>(i) * rowHeight;
                    if (y + rowHeight < top || y > bottom) { gap += rowHeight; continue; }
                    if (gap > 0.f) ImGui::Dummy({width, std::exchange(gap, 0.f)});
                    build(i, width, rowHeight);
                }
                if (gap > 0.f) ImGui::Dummy({width, gap});
                ImGui::PopStyleVar();
            };

            // The middle of the list when it has no rows, with a turning ring while something is on its way.
            const auto message = [&](const char* text, bool loading, float height) {
                auto& list = *ImGui::GetWindowDrawList();
                const auto at = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x, radius = std::min(17.f, height * .2f), line = ImGui::GetFontSize();
                const float x = at.x + width * .5f, y = at.y + (height - line - (loading ? 2.f * radius + 14.f : 0.f)) * .5f;
                if (loading) {
                    const ImVec2 centre{x, y + radius};
                    const auto turn = static_cast<float>(std::fmod(ImGui::GetTime() * 1.1, 1.)) * 2.f * IM_PI;
                    list.AddCircle(centre, radius, hairline, 40, 3.f);
                    list.PathArcTo(centre, radius, turn, turn + IM_PI * .6f, 20);
                    list.PathStroke(color(theme.accent), false, 3.f);
                }
                list.AddText({std::floor(x - ImGui::CalcTextSize(text).x * .5f), std::floor(y + (loading ? 2.f * radius + 14.f : 0.f))}, muted, text);
                ImGui::Dummy({width, height});
            };

            using Lines = std::vector<std::pair<std::string, std::string>>;
            struct Panel {
                std::string map, when, time, statsTitle;
                Lines stats, players;
                std::map<std::string, std::string> known; // What to call someone, by the name in the file.
                std::string note;                         // Why there is no timeline yet.
                bool bare = false;                        // Not downloaded: only the line and its ends.
                bool* download = nullptr;                 // Set by the button beside a bare line.
                int tools = 0;                            // How many buttons sit beside the date.
                bool editing = false;                     // A rename box stands where the date and buttons were.
                // Everyone in the match, in place of one player's stats: a block for each side.
                std::vector<rp::Player> board;            // Blue first, best score first.
                std::array<std::string, 2> sides;
                std::array<int, 2> goals{};
                bool counted = true;                      // Whether more than the scores has arrived.
            };
            constexpr float tool = 32.f; // A button beside the date, as tall as it.
            const auto iconButton = [&](const char* id, const auto& paint) {
                const bool pressed = menu.button(id, {tool, tool});
                const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                paint(*ImGui::GetWindowDrawList(), ImVec2{(min.x + max.x) * .5f, (min.y + max.y) * .5f});
                return pressed;
            };
            const auto hasTimeline = [](const rp::Details* details) {
                return details && details->replay.frames > 0 && (!details->replay.goals.empty() || !details->saves.empty());
            };
            // Laid out like the game's own Saved Replays panel, with what the list already says left out: date, map, timeline
            // and stats. Returns what is picked on the timeline; `watch` when Accept asked to play it.
            // With a pad the whole timeline is one stop, and left and right step through it in the order things happened.
            const auto paintPanel = [&](const Panel& panel, const rp::Details* details, int& picked, bool& watch,
                                        const auto& tools) -> std::optional<rp::Moment> {
                auto& list = *ImGui::GetWindowDrawList();
                const float width = ImGui::GetContentRegionAvail().x, line = ImGui::GetFontSize();
                std::vector<rp::Moment> marks;
                if (hasTimeline(details)) {
                    auto goals = details->replay.goals;
                    auto saves = details->saves;
                    auto players = details->replay.players;
                    const auto rename = [&panel](std::string& name) {
                        if (const auto known = panel.known.find(name); known != panel.known.end()) name = known->second;
                    };
                    // Twice over: the camera needs the names in the file, and the player reads the known ones.
                    marks = rp::moments(goals, saves, players);
                    for (auto& goal : goals) rename(goal.player);
                    for (auto& save : saves) rename(save.player);
                    for (auto& player : players) rename(player.name);
                    const auto shown = rp::moments(goals, saves, players);
                    for (std::size_t i = 0; i < marks.size(); ++i) marks[i].who = shown[i].who;
                }
                if (picked >= static_cast<int>(marks.size())) picked = -1;
                constexpr float headHeight = 26.f;
                // Each mark stays at its own moment; ones that would touch stack up, so every stem is straight.
                // Marks are far enough apart that none covers another, the picked one's ring included.
                constexpr float iconRadius = 9.6f, slot = 24.f, step = 27.f, stem = 7.f, inset = 16.f;
                std::vector<float> moment;
                for (const auto& mark : marks)
                    moment.push_back(inset + (width - 2.f * inset) * std::clamp(static_cast<float>(mark.frame) / static_cast<float>(details->replay.frames), 0.f, 1.f));
                const auto spots = rp::stacked(moment, slot);
                int levels = 1;
                for (const auto& spot : spots) levels = std::max(levels, spot.level + 1);
                const float depth = 33.f + step * static_cast<float>(levels - 1); // From the top of the marks to the line.
                const bool waiting = marks.empty() && (panel.bare || !panel.note.empty()); // It keeps the timeline's room.
                const float timeline = marks.empty() && !waiting ? 0.f : depth + 10.f + line + 6.f, button = 44.f;
                const float rows = static_cast<float>(panel.stats.size() + panel.players.size() + (panel.board.empty() ? 0 : panel.board.size() + 2));
                const float head = panel.stats.empty() && panel.board.empty() ? 0.f : headHeight;
                const float room = ImGui::GetContentRegionAvail().y, tightest = std::floor(line + 2.f);
                // The smallest window goes without the date, which the list has too.
                const float around = timeline + head + button + 4.f * spacing.y - 36.f;
                const bool needed = panel.tools > 0 || panel.editing; // The buttons stay however small the window is.
                const float dateHeight = !needed && room - around - rows * tightest < 100.f ? 0.f : tool, fixed = around + dateHeight;
                // A small window tightens the rows before it takes from the map.
                const float rowHeight = std::floor(std::clamp((room - fixed - width * .42f) / std::max(1.f, rows), tightest, 27.f)), rowGap = rowHeight < 26.f ? 2.f : 4.f;
                const float table = head + rows * rowHeight, below = fixed + table;
                const float mapHeight = std::clamp(room - below, 34.f, std::floor(width * .5f));
                if (panel.editing) tools(width);
                else if (dateHeight > 0.f) {
                    const auto box = ImGui::GetCursorScreenPos();
                    const float span = width - static_cast<float>(panel.tools) * (tool + 6.f);
                    list.AddRectFilled(box, {box.x + span, box.y + dateHeight}, color(blend(theme.panel, theme.accent, .12f)), 3.f);
                    const auto when = panel.when + (panel.time.empty() ? "" : "   " + panel.time);
                    const float wide = ImGui::CalcTextSize(when.c_str()).x + 28.f, left = box.x + (span - wide) * .5f;
                    paintCalendarIcon(list, {left + 9.f, box.y + dateHeight * .5f}, 18.f, ink);
                    list.AddText({left + 28.f, box.y + (dateHeight - line) * .5f}, ink, when.c_str());
                    ImGui::Dummy({span, dateHeight});
                    if (panel.tools) {
                        ImGui::SameLine(0.f, 6.f);
                        tools(width);
                    }
                }
                const auto map = ImGui::GetCursorScreenPos();
                const auto place = mapName(panel.map);
                arenaImage(list, panel.map, map, {width, mapHeight}, true);
                list.AddRectFilled(map, {map.x + width, map.y + line + 10.f}, IM_COL32(0, 0, 0, 170), 3.f, ImDrawCornerFlags_Top);
                list.AddText({map.x + (width - ImGui::CalcTextSize(place.c_str()).x) * .5f, map.y + 5.f}, IM_COL32(243, 241, 234, 255), place.c_str());
                ImGui::Dummy({width, mapHeight});

                const auto bar = ImGui::GetCursorScreenPos();
                if (!marks.empty()) {
                    const auto behind = color(blend(theme.panel, theme.background, .25f));
                    const float barY = bar.y + depth, lowest = barY - 2.f - stem - iconRadius;
                    const auto centre = [&](std::size_t n) {
                        return ImVec2{bar.x + spots[n].x, lowest - step * static_cast<float>(spots[n].level)};
                    };
                    int lit = -1;
                    for (int i = 0; i < static_cast<int>(marks.size()); ++i) {
                        const auto n = static_cast<std::size_t>(i);
                        const auto at = centre(n);
                        ImGui::PushID(i);
                        // The upper and lower edges overlap a little, so a controller can move along from any height.
                        const ImRect area{{at.x - slot * .5f, at.y - step * .5f - 1.f},
                                          {at.x + slot * .5f, spots[n].level ? at.y + step * .5f + 1.f : barY + 5.f}};
                        if (menu.region("##mark", area, !rowsByPad)) picked = picked == i ? -1 : i;
                        if (!rowsByPad && ImGui::IsItemHovered()) lit = i;
                        ImGui::PopID();
                    }
                    const ImRect whole{{bar.x, bar.y}, {bar.x + width, barY + 5.f}};
                    bool stepping = false;
                    if (rowsByPad) {
                        const bool pressed = menu.region("##timeline", whole);
                        if ((stepping = menu.focused("##timeline"))) {
                            menu.focusSlider(ImGui::GetID("##timeline")); // Left and right are the timeline's own here.
                            const int to = std::clamp(picked + (menu.input(training::menuRight) ? 1 : menu.input(training::menuLeft) ? -1 : 0),
                                                      -1, static_cast<int>(marks.size()) - 1);
                            if (to != picked) menu.sound = training::MenuSound::move;
                            picked = to;
                            watch |= pressed;
                        }
                    }
                    // A stack has one stem: from the top of the line to its lowest mark, and on from each mark to the one above.
                    for (std::size_t n = 0; n < spots.size(); ++n) {
                        if (spots[n].level) continue;
                        std::size_t end = n + 1;
                        while (end < spots.size() && spots[end].level) ++end;
                        const auto holds = [n, end](int i) { return i >= static_cast<int>(n) && i < static_cast<int>(end); };
                        const int told = holds(picked) ? picked : holds(lit) ? lit : static_cast<int>(n);
                        const bool bright = holds(picked) || holds(lit);
                        const float half = holds(picked) ? 1.5f : 1.f, x = bar.x + spots[n].x;
                        const auto ink = teamInk(marks[static_cast<std::size_t>(told)].team, bright);
                        list.AddRectFilled({x - half, lowest + iconRadius * .8f}, {x + half, barY - 2.f}, ink);
                        // These stop at the marks' own edges, which differ between a goal and a save.
                        for (std::size_t above = n + 1; above < end; ++above) {
                            const float from = centre(above).y + markBelow(marks[above].save, iconRadius);
                            const float to = centre(above - 1).y - markAbove(marks[above - 1].save, iconRadius);
                            list.AddRectFilled({x - half, from}, {x + half, to}, ink);
                        }
                    }
                    list.AddRectFilled({bar.x, barY - 2.f}, {bar.x + width, barY + 2.f}, IM_COL32(24, 92, 116, 255), 2.f);
                    if (picked >= 0)
                        list.AddRectFilled({bar.x, barY - 2.f}, {bar.x + spots[static_cast<std::size_t>(picked)].x, barY + 2.f},
                                           IM_COL32(94, 214, 240, 255), 2.f);
                    const auto paint = [&](int i) {
                        const auto n = static_cast<std::size_t>(i);
                        const auto at = centre(n);
                        const bool chosen = i == picked;
                        const auto team = teamInk(marks[n].team);
                        // The picked mark turns white on a disc of its team's color with a white ring.
                        if (chosen) {
                            list.AddCircleFilled(at, iconRadius + 2.5f, team, 32);
                            list.AddCircle(at, iconRadius + 3.f, IM_COL32_WHITE, 32, 1.8f);
                        }
                        const auto shade = chosen ? IM_COL32_WHITE : teamInk(marks[n].team, i == lit);
                        if (marks[n].save) paintSaveMark(list, at, iconRadius, shade, chosen ? team : behind);
                        else paintGoalMark(list, at, iconRadius, shade, chosen ? team : behind);
                    };
                    for (int i = 0; i < static_cast<int>(marks.size()); ++i)
                        if (i != lit && i != picked) paint(i);
                    if (lit >= 0 && lit != picked) paint(lit);
                    if (picked >= 0) paint(picked);
                    // What the pointed at mark is, or else the picked one.
                    if (const int told = lit >= 0 ? lit : picked; told >= 0) {
                        const auto& mark = marks[static_cast<std::size_t>(told)];
                        const std::string what = mark.save ? "Save by " : "Goal by ";
                        const auto time = "   " + duration(static_cast<int>(static_cast<float>(mark.frame) / details->replay.fps));
                        const float whatWidth = ImGui::CalcTextSize(what.c_str()).x, timeWidth = ImGui::CalcTextSize(time.c_str()).x;
                        const float whoWidth = std::min(ImGui::CalcTextSize(mark.who.c_str()).x + 1.f, width - whatWidth - timeWidth);
                        const float x = bar.x + std::floor((width - whatWidth - whoWidth - timeWidth) * .5f), y = barY + 7.f;
                        list.AddText({x, y}, ink, what.c_str());
                        clipped(list, {x + whatWidth, y}, whoWidth, teamInk(mark.team, true), mark.who);
                        list.AddText({x + whatWidth + whoWidth, y}, muted, time.c_str());
                    } else if (stepping) {
                        const char* hint = "Left and right pick a moment";
                        list.AddText({bar.x + std::floor((width - ImGui::CalcTextSize(hint).x) * .5f), barY + 7.f}, muted, hint);
                    }
                    if (stepping) menu.paintFocus(ImGui::GetID("##timeline"), whole.Min, whole.Max, false, 6.f);
                } else if (waiting) {
                    const float barY = bar.y + depth;
                    const auto teal = IM_COL32(24, 92, 116, 255);
                    const float side = std::floor(rowButton * .65f); // The download button.
                    const float lead = panel.download ? side + 10.f : 0.f, from = bar.x + lead, span = width - lead;
                    list.AddRectFilled({from, barY - 2.f}, {from + span, barY + 2.f}, teal, panel.bare ? 0.f : 2.f);
                    if (panel.bare)
                        for (const float x : {from, from + span - 3.f}) list.AddRectFilled({x, barY - 9.f}, {x + 3.f, barY + 9.f}, teal);
                    const float wide = std::min(span, ImGui::CalcTextSize(panel.note.c_str()).x + 1.f);
                    clipped(list, {from + std::floor((span - wide) * .5f), barY + 7.f}, wide, muted, panel.note);
                    if (panel.download) {
                        const ImVec2 corner{bar.x, std::floor(barY - side * .5f)};
                        ImGui::SetCursorScreenPos(corner);
                        *panel.download = menu.button("###download", {side, side});
                        paintDownload(*ImGui::GetWindowDrawList(), {corner.x + side * .5f, corner.y + side * .5f}, side * .55f,
                                      color(panel.note.empty() ? theme.text : theme.secondary));
                    }
                }
                ImGui::SetCursorScreenPos(bar);
                if (timeline > 0.f) ImGui::Dummy({width, timeline - spacing.y});

                const auto top = ImGui::GetCursorScreenPos();
                float y = top.y;
                if (!panel.stats.empty()) {
                    const float titleWidth = std::min(width, ImGui::CalcTextSize(panel.statsTitle.c_str()).x + 1.f);
                    clipped(list, {top.x + (width - titleWidth) * .5f, y}, titleWidth, muted, panel.statsTitle);
                    y += headHeight;
                }
                for (const auto* lines : {&panel.stats, &panel.players})
                    for (const auto& [label, value] : *lines) {
                        list.AddRectFilled({top.x, y}, {top.x + width, y + rowHeight - rowGap}, color(blend(theme.panel, theme.text, .06f)), 2.f);
                        const float textY = y + (rowHeight - rowGap - line) * .5f, labelWidth = ImGui::CalcTextSize(label.c_str()).x + 12.f;
                        list.AddText({top.x + 7.f, textY}, muted, label.c_str());
                        const float size = std::min(width - 14.f - labelWidth, ImGui::CalcTextSize(value.c_str()).x + 1.f);
                        clipped(list, {top.x + width - 7.f - size, textY}, size, ink, value);
                        y += rowHeight;
                    }
                if (!panel.board.empty()) {
                    constexpr std::array headings{"Score", "Goals", "Assists", "Saves", "Shots"};
                    const float minor = std::floor(line * .84f), pill = rowHeight - rowGap;
                    std::array<float, headings.size()> middle{};
                    float right = top.x + width - 3.f;
                    for (std::size_t i = headings.size(); i-- > 0;) {
                        const float wide = std::max(ImGui::CalcTextSize(headings[i]).x * minor / line, ImGui::CalcTextSize("0000").x) + 7.f;
                        middle[i] = right - wide * .5f;
                        right -= wide;
                        const float x = std::floor(middle[i] - ImGui::CalcTextSize(headings[i]).x * minor / line * .5f);
                        list.AddText(ImGui::GetFont(), minor, {x, y + (headHeight - minor) * .5f - 2.f}, muted, headings[i]);
                    }
                    const auto number = [&](std::size_t column, float textY, ImU32 tint, const std::string& value) {
                        list.AddText({std::floor(middle[column] - ImGui::CalcTextSize(value.c_str()).x * .5f), textY}, tint, value.c_str());
                    };
                    y += headHeight;
                    for (int side = 0; side < 2; ++side) {
                        const auto team = static_cast<std::size_t>(side);
                        const auto tint = ImGui::ColorConvertU32ToFloat4(teamInk(side));
                        list.AddRectFilled({top.x, y}, {top.x + width, y + pill}, color(blend(theme.panel, tint, .42f)), 2.f);
                        float textY = y + (pill - line) * .5f;
                        // The side's goals sit under Goals, so its name has the room up to there.
                        clipped(list, {top.x + 7.f, textY}, middle[1] - top.x - 24.f, ink, panel.sides[team]);
                        number(1, textY, ink, std::to_string(panel.goals[team]));
                        y += rowHeight;
                        for (const auto& player : panel.board) {
                            if (player.team != side) continue;
                            list.AddRectFilled({top.x, y}, {top.x + width, y + pill}, color(blend(theme.panel, theme.text, .06f)), 2.f);
                            textY = y + (pill - line) * .5f;
                            clipped(list, {top.x + 7.f, textY}, right - top.x - 10.f, ink, player.name);
                            const std::array values{player.score, player.goals, player.assists, player.saves, player.shots};
                            for (std::size_t i = 0; i < values.size(); ++i)
                                number(i, textY, ink, i && !panel.counted ? std::string{"..."} : std::to_string(values[i]));
                            y += rowHeight;
                        }
                    }
                }
                ImGui::Dummy({width, table - spacing.y + 4.f});

                if (picked < 0) return std::nullopt;
                return marks[static_cast<std::size_t>(picked)];
            };
            // The watch button stays at the foot of the panel, whatever is above it.
            const auto atBottom = [] {
                ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - 42.f));
            };
            // From ten seconds before it.
            const auto startOf = [](const rp::Moment& moment, float fps) { return std::max(0.f, static_cast<float>(moment.frame) / fps - 10.f); };
            // In the Ascend app the game may have to start first.
            const auto watchLabel = [&](const std::optional<rp::Moment>& moment) {
                if (!moment) return std::string{replaysNeedLaunch ? "Launch Rocket League and Watch" : "Watch Replay"};
                return (replaysNeedLaunch ? "Launch and Watch " : "Watch ") + std::string{moment->save ? "Save " : "Goal "} + std::to_string(moment->number);
            };
            const auto statRows = [](const rp::Player& player) {
                return Lines{{"Goals", std::to_string(player.goals)}, {"Assists", std::to_string(player.assists)},
                             {"Saves", std::to_string(player.saves)}, {"Shots", std::to_string(player.shots)}, {"Score", std::to_string(player.score)}};
            };
            // Who else was in the match, one row for each side.
            const auto lineup = [](const std::vector<rp::Player>& players, const rp::Player* self) {
                std::string with, against;
                for (const auto& player : players)
                    if (&player != self) {
                        auto& names = self && player.team == self->team ? with : against;
                        names += (names.empty() ? "" : ", ") + player.name;
                    }
                Lines lines;
                if (!with.empty()) lines.emplace_back("With", with);
                if (!against.empty()) lines.emplace_back("Against", against);
                return lines;
            };
            const auto topScorer = [](const std::vector<rp::Player>& players, int team) {
                const rp::Player* best = nullptr;
                for (const auto& player : players)
                    if ((team < 0 || player.team == team) && (!best || player.score > best->score)) best = &player;
                return best;
            };

            // A menu that opens under its button. `pivot` 1 puts its right edge at `at`, 0 its left.
            // `compact` is for the filters' menus.
            const auto popup = [&](const char* id, ImGuiID owner, const char* initial, ImVec2 at, float width, const auto& contents,
                                   bool done = true, float pivot = 1.f, bool compact = false) {
                bool shown = false;
                ImGui::SetNextWindowPos(at, ImGuiCond_Always, {pivot, 0.f});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, compact ? ImVec2{8.f, 8.f} : ImVec2{14.f, 12.f});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, compact ? ImVec2{4.f, 2.f} : spacing);
                if (ImGui::BeginPopup(id, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
                    shown = true;
                    ImGui::SetWindowFontScale(compact ? 1.f : 1.18f);
                    menu.openPopup(owner, ImGui::GetID(initial));
                    menu.popupControls = true;
                    pushRaised();
                    ImGui::Dummy({width, 0.f});
                    const bool finished = contents(width);
                    // Escape arrives as Back while a menu is open, from the keyboard too.
                    if ((done && chip("Done##popup", true, width)) || finished || (events & training::menuBack) || clickedOutsideDialog()) {
                        ImGui::CloseCurrentPopup();
                        menu.dismissPopup = true;
                        shown = false;
                    }
                    ImGui::PopStyleColor(3);
                    menu.popupControls = false;
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar(2);
                return shown;
            };

            // A filter: its name until something else is chosen, lit in the Menu Color while it is on.
            // Leaves the cursor where it was; `next` is where the filter beside it goes.
            struct Opened {
                bool pressed;
                ImGuiID owner;
                ImVec2 at, next;
            };
            const auto dropdown = [&](const char* id, const std::string& text, bool set) {
                const auto at = ImGui::GetCursorScreenPos();
                const float width = std::ceil(ImGui::CalcTextSize(text.c_str()).x) + 34.f;
                if (set) pushPrimary(theme, theme.selection);
                else {
                    ImGui::PushStyleColor(ImGuiCol_Button, blend(theme.panel, theme.text, .11f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, blend(theme.panel, theme.text, .19f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, blend(theme.panel, theme.text, .25f));
                }
                const bool pressed = menu.button(id, {width, control});
                const auto owner = ImGui::GetItemID();
                ImGui::PopStyleColor(set ? 4 : 3);
                auto& list = *ImGui::GetWindowDrawList();
                const auto lettering = set ? color(selectedInk(theme)) : ink;
                if (!set) list.AddRect(at, {at.x + width, at.y + control}, color(blend(theme.panel, theme.text, .26f)), 4.f);
                list.AddText({at.x + 10.f, at.y + (control - ImGui::GetFontSize()) * .5f}, lettering, text.c_str());
                const float x = at.x + width - 13.f, y = at.y + control * .5f;
                const ImVec2 chevron[]{{x - 4.f, y - 2.f}, {x, y + 2.f}, {x + 4.f, y - 2.f}};
                list.AddPolyline(chevron, 3, set ? lettering : muted, false, 1.6f);
                return Opened{pressed, owner, at, {at.x + width + between, at.y}};
            };
            // Where a menu of this size opens: under its button, kept on the screen.
            const auto under = [&](ImVec2 at, float width, float height) {
                const auto screen = ImGui::GetIO().DisplaySize;
                return ImVec2{std::max(8.f, std::min(at.x, screen.x - width - 24.f)),
                              std::max(8.f, std::min(at.y + control + 4.f, screen.y - height - 8.f))};
            };
            // A row of one of the small menus.
            const auto option = [&](const std::string& label, bool selected, float width) {
                if (selected) pushPrimary(theme, theme.selection);
                else ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.f, 0.f, 0.f, 0.f});
                ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.f, .5f});
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, 4.f});
                const bool pressed = menu.button(label.c_str(), {width, control});
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(selected ? 4 : 1);
                return pressed;
            };
            // A dropdown over a short list. `name` shows while the first choice is picked. True when another one is.
            const auto choiceMenu = [&](const std::string& id, const auto& choices, int& value, const char* name) {
                const auto button = dropdown(("###" + id + "_open").c_str(),
                    value || !name ? choices[static_cast<std::size_t>(value)] : name, value != 0);
                const auto popupId = "##" + id + "_menu", first = "###" + id + "_" + std::to_string(value);
                if (button.pressed) ImGui::OpenPopup(popupId.c_str());
                bool changed = false;
                popup(popupId.c_str(), button.owner, first.c_str(), under(button.at, 170.f, 30.f * static_cast<float>(choices.size()) + 20.f),
                      150.f, [&](float inside) {
                    for (int i = 0; i < static_cast<int>(choices.size()); ++i) {
                        const auto label = std::string{choices[static_cast<std::size_t>(i)]} + "###" + id + "_" + std::to_string(i);
                        if (!option(label, value == i, inside)) continue;
                        changed = value != i;
                        value = i;
                        return true;
                    }
                    return false;
                }, false, 0.f, true);
                ImGui::SetCursorScreenPos(button.next);
                return changed;
            };

            // The date filter: a dropdown that opens the ready-made ranges and a calendar for any other one.
            // True when the range changed.
            const auto dateSelect = [&](int& preset, int& from, int& to) {
                constexpr std::array names{"Any time", "Today", "Last 7 days", "Last 30 days"};
                const std::string shownRange = preset >= 4 ? shortDate(from) + (from == to ? "" : " - " + shortDate(to))
                                             : preset ? names[static_cast<std::size_t>(preset)] : "Date";
                const auto button = dropdown("###date_open", shownRange, preset != 0);
                if (button.pressed) {
                    view.pickingRange = false;
                    ImGui::OpenPopup("##date_menu");
                }
                bool changed = false;
                const std::string first = "###date_" + std::to_string(std::min(preset, 4));
                popup("##date_menu", button.owner, first.c_str(), under(button.at, 290.f, 320.f), view.pickingRange ? 270.f : 150.f, [&](float inside) {
                    if (!view.pickingRange) {
                        for (int i = 0; i < 5; ++i) {
                            const auto label = std::string{i < 4 ? names[static_cast<std::size_t>(i)] : "Custom range..."}
                                + "###date_" + std::to_string(i);
                            if (!option(label, std::min(preset, 4) == i, inside)) continue;
                            if (i == 4) {
                                view.pickingRange = true;
                                view.rangeStart = 0;
                                view.pickMonth = (preset >= 4 ? from : today) / 100;
                                menu.focusPopup("###prior_month");
                                return false;
                            }
                            preset = i;
                            const auto day = rp::toDays(today);
                            from = i == 1 ? today : i == 2 ? rp::fromDays(day - std::chrono::days{6})
                                : i == 3 ? rp::fromDays(day - std::chrono::days{29}) : 0;
                            to = 0;
                            changed = true;
                            return true;
                        }
                        return false;
                    }
                    const int year = view.pickMonth / 100, month = view.pickMonth % 100;
                    const auto step = [&](int by) {
                        int nextYear = year, next = month + by;
                        if (next < 1) next = 12, --nextYear;
                        if (next > 12) next = 1, ++nextYear;
                        view.pickMonth = nextYear * 100 + next;
                    };
                    const float cell = std::floor((inside - 6.f * 4.f) / 7.f);
                    auto& calendar = *ImGui::GetWindowDrawList();
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {4.f, 4.f});
                    if (chip("<###prior_month", false, cell)) step(-1);
                    ImGui::SameLine();
                    const auto title = std::string{months[static_cast<std::size_t>(month - 1)]} + " " + std::to_string(year);
                    const auto titleAt = ImGui::GetCursorScreenPos();
                    const float room = inside - 2.f * cell - 8.f;
                    calendar.AddText({titleAt.x + (room - ImGui::CalcTextSize(title.c_str()).x) * .5f,
                                      titleAt.y + (rowButton - ImGui::GetFontSize()) * .5f}, ink, title.c_str());
                    ImGui::Dummy({room, rowButton});
                    ImGui::SameLine();
                    if (chip(">###next_month", false, cell) && view.pickMonth < today / 100) step(1);
                    const int lead = rp::weekdayOf(view.pickMonth * 100 + 1), count = rp::daysInMonth(year, month);
                    bool picked = false;
                    for (int slot = 0; slot < lead + count; ++slot) {
                        if (slot % 7) ImGui::SameLine();
                        if (slot < lead) {
                            ImGui::Dummy({cell, cell * .8f});
                            continue;
                        }
                        const int date = view.pickMonth * 100 + slot - lead + 1;
                        const bool marked = date == view.rangeStart || (!view.rangeStart && preset >= 4 && date >= from && date <= to);
                        const auto label = std::to_string(slot - lead + 1) + "###day_" + std::to_string(date);
                        if (marked) pushPrimary(theme, theme.selection);
                        if (date > today) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .35f);
                        const bool pressed = menu.button(label.c_str(), {cell, cell * .8f});
                        if (date > today) ImGui::PopStyleVar();
                        if (marked) ImGui::PopStyleColor(4);
                        if (!pressed || date > today) continue;
                        if (!view.rangeStart) view.rangeStart = date;
                        else {
                            from = std::min(view.rangeStart, date);
                            to = std::max(view.rangeStart, date);
                            preset = 4;
                            picked = changed = true;
                        }
                    }
                    ImGui::PopStyleVar();
                    ImGui::TextColored(theme.secondary, "%s", view.rangeStart
                        ? ("From " + shortDate(view.rangeStart) + ". Pick the last day.").c_str() : "Pick the first day.");
                    return picked;
                }, false, 0.f, true);
                ImGui::SetCursorScreenPos(button.next);
                return changed;
            };
            // Menus belong to the filters, so putting those away closes them too.
            const auto closeMenus = [&](const char* id) {
                if (!ImGui::IsPopupOpen(id)) return;
                ImGui::ClosePopupToLevel(0, true);
                menu.dismissPopup = true;
            };
            if (!view.filtersOpen)
                for (const auto* id : {"##date_menu", "##mode_menu", "##result_menu", "##order_menu", "##pros_menu", "##rank_menu", "##kind_menu"})
                    closeMenus(id);

            if (view.section == 0 && view.calendar) {
                // ---- Calendar ----
                if (!view.month) view.month = today / 100;
                const auto step = [&](int by) {
                    int year = view.month / 100, month = view.month % 100 + by;
                    if (month < 1) month = 12, --year;
                    if (month > 12) month = 1, ++year;
                    view.month = year * 100 + month;
                };
                const int year = view.month / 100, month = view.month % 100;
                // A day or a month, laid out as Pikkit does it: one quiet green or red behind it, its name above the
                // change in the bright color, nothing behind one without games, and blue on the one aimed at. `fit` is
                // the size of the lettering, 0 to 2.
                const auto paintCell = [&](ImVec2 at, ImVec2 size, const std::string& head, const rp::Day* total, bool lit,
                                           bool outlined, int fit) {
                    auto& list = *ImGui::GetWindowDrawList();
                    const auto shade = [](int r, int g, int b) { return ImVec4{r / 255.f, g / 255.f, b / 255.f, 1.f}; };
                    const bool up = total && total->trend() > 0;
                    const ImVec2 end{at.x + size.x, at.y + size.y};
                    const float rounding = std::min(12.f, std::floor(size.y * .18f));
                    if (lit) list.AddRectFilled(at, end, color(blend(theme.panel, theme.accent, .32f)), rounding);
                    else if (total) list.AddRectFilled(at, end, color(up ? shade(31, 61, 44) : shade(52, 29, 32)), rounding);
                    if (outlined) list.AddRect(at, end, muted, rounding, ImDrawCornerFlags_All, 1.f);
                    // The name sits at the same height on every one, above room for the change and the record.
                    const auto at_fit = static_cast<std::size_t>(fit);
                    const float top_px = std::array{17.f, 20.f, 22.f}[at_fit], change_px = std::array{18.f, 21.f, 23.f}[at_fit];
                    const float under = std::array{15.f, 17.f, 18.f}[at_fit];
                    const float tall = headings.scaled(change_px);
                    const float first = std::floor(at.y + std::max(1.f, (size.y - top_px - tall - under) * .5f));
                    const auto centred = [&](float px, float y, ImU32 tint, const char* text) {
                        const float wide = ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0, text).x;
                        list.AddText(ImGui::GetFont(), px, {std::floor(at.x + (size.x - wide) * .5f), y}, tint, text);
                    };
                    centred(top_px, first, total ? color(shade(196, 201, 204)) : muted, head.c_str());
                    if (!total) return;
                    char change[24], record[24];
                    std::snprintf(change, sizeof(change), "%+d MMR", static_cast<int>(std::lround(total->mmr)));
                    std::snprintf(record, sizeof(record), "%d-%d", total->wins, total->losses);
                    // The rating, and right below it the games won and lost.
                    const auto bright = color(up ? shade(100, 211, 127) : shade(240, 80, 72));
                    headings.paint(list, change, change_px,
                        {std::floor(at.x + (size.x - headings.width(change, change_px)) * .5f), first + top_px + (tall - change_px) * .5f}, bright);
                    centred(under, first + top_px + tall - 1.f, bright, record);
                };
                if (chip("<##month_back", false, 44.f)) step(-1);
                ImGui::SameLine();
                const auto title = std::string{months[static_cast<std::size_t>(month - 1)]} + " " + std::to_string(year);
                const auto titleAt = ImGui::GetCursorScreenPos();
                if (chip("##month_pick", false, 170.f)) {
                    view.pickYear = year;
                    ImGui::OpenPopup("##month_menu");
                }
                const auto titleOwner = ImGui::GetItemID();
                {
                    const auto size = ImGui::CalcTextSize(title.c_str());
                    const float left = std::floor(titleAt.x + (170.f - size.x - 14.f) * .5f), middle = titleAt.y + rowButton * .5f;
                    draw.AddText({left, middle - size.y * .5f}, ink, title.c_str());
                    const float x = left + size.x + 10.f;
                    const ImVec2 chevron[]{{x - 4.f, middle - 2.f}, {x, middle + 2.f}, {x + 4.f, middle - 2.f}};
                    draw.AddPolyline(chevron, 3, muted, false, 1.6f);
                }
                {
                    constexpr float tileWidth = 88.f, tileHeight = 68.f, gap = 6.f;
                    constexpr float inner = 4.f * tileWidth + 3.f * gap;
                    const std::string first = "###pick_" + std::to_string(view.month);
                    popup("##month_menu", titleOwner, first.c_str(), {titleAt.x, titleAt.y + rowButton + 4.f}, inner, [&](float inside) {
                        const auto& all = library->days[0];
                        const int earliest = all.empty() ? today / 10000 : all.begin()->first / 10000;
                        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
                        const auto arrow = [&](const char* label, bool allowed) {
                            if (!allowed) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .35f);
                            const bool pressed = chip(label, false, 44.f);
                            if (!allowed) ImGui::PopStyleVar();
                            return pressed && allowed;
                        };
                        if (arrow("<###prior_year", view.pickYear > earliest)) --view.pickYear;
                        ImGui::SameLine();
                        {
                            const auto shown = std::to_string(view.pickYear);
                            const auto at = ImGui::GetCursorScreenPos();
                            const float room = inside - 2.f * (44.f + gap);
                            ImGui::GetWindowDrawList()->AddText({std::floor(at.x + (room - ImGui::CalcTextSize(shown.c_str()).x) * .5f),
                                at.y + (rowButton - ImGui::GetFontSize()) * .5f}, ink, shown.c_str());
                            ImGui::Dummy({room, rowButton});
                        }
                        ImGui::SameLine();
                        if (arrow(">###next_year", view.pickYear < today / 10000)) ++view.pickYear;

                        std::array<rp::Day, 12> totals{};
                        for (const auto& [date, day] : library->days[static_cast<std::size_t>(view.calendarMode)]) {
                            if (date / 10000 != view.pickYear) continue;
                            auto& total = totals[static_cast<std::size_t>(date / 100 % 100 - 1)];
                            total.games += day.games, total.wins += day.wins, total.losses += day.losses, total.mmr += day.mmr;
                        }
                        bool picked = false;
                        for (int i = 0; i < 12; ++i) {
                            if (i % 4) ImGui::SameLine();
                            const int key = view.pickYear * 100 + i + 1;
                            const std::string name{months[static_cast<std::size_t>(i)], 3};
                            const auto at = ImGui::GetCursorScreenPos();
                            const auto& total = totals[static_cast<std::size_t>(i)];
                            if (key > today / 100) { // Not reached yet.
                                ImGui::Dummy({tileWidth, tileHeight});
                                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .35f);
                                paintCell(at, {tileWidth, tileHeight}, name, nullptr, false, false, 1);
                                ImGui::PopStyleVar();
                                continue;
                            }
                            const auto label = "###pick_" + std::to_string(key);
                            if (menu.invisible(label.c_str(), {tileWidth, tileHeight}, true, false)) {
                                view.month = key;
                                picked = true;
                            }
                            const bool lit = ImGui::IsItemHovered() || (menu.controller() && menu.focused(label.c_str()));
                            paintCell(at, {tileWidth, tileHeight}, name, total.games ? &total : nullptr, lit, key == view.month, 1);
                        }
                        ImGui::PopStyleVar();
                        return picked;
                    }, false, 0.f, true);
                }
                ImGui::SameLine();
                if (chip(">##month_next", false, 44.f) && view.month < today / 100) step(1);
                {
                    // Back to this month, which the icon names.
                    ImGui::SameLine();
                    const auto at = ImGui::GetCursorScreenPos();
                    if (chip("##month_now", false, 50.f)) view.month = today / 100;
                    std::string now_month{months[static_cast<std::size_t>(today / 100 % 100 - 1)], 3};
                    for (auto& c : now_month) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    paintMonthIcon(draw, {at.x + 25.f, at.y + rowButton * .5f}, now_month.c_str(), ink);
                }
                {
                    float change = 0;
                    bool any = false;
                    for (const auto& [date, total] : library->days[static_cast<std::size_t>(view.calendarMode)])
                        if (date / 100 == view.month) change += total.mmr, any = true;
                    if (any) {
                        char sum[24];
                        std::snprintf(sum, sizeof(sum), "%+d MMR", static_cast<int>(std::lround(change)));
                        ImGui::SameLine();
                        const auto to = ImGui::GetCursorScreenPos();
                        draw.AddText({to.x, to.y + (rowButton - ImGui::GetFontSize()) * .5f}, muted, sum);
                        ImGui::Dummy({ImGui::CalcTextSize(sum).x, rowButton});
                    }
                }
                {
                    constexpr std::array kinds{"All##calendar_mode", "Duel##calendar_mode", "Doubles##calendar_mode", "Standard##calendar_mode"};
                    constexpr float kindWidth = 104.f;
                    ImGui::SameLine();
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x
                                         - 4.f * kindWidth - 3.f * spacing.x);
                    for (int i = 0; i < 4; ++i) {
                        if (i) ImGui::SameLine();
                        if (chip(kinds[static_cast<std::size_t>(i)], view.calendarMode == i, kindWidth)) view.calendarMode = i;
                    }
                }

                const auto& days = library->days[static_cast<std::size_t>(view.calendarMode)];
                int games = 0;
                for (const auto& [date, total] : days)
                    if (date / 100 == view.month) games += total.games;
                ImGui::TextColored(theme.secondary, "%d game%s", games, games == 1 ? "" : "s");

                const int lead = rp::weekdayOf(view.month * 100 + 1);
                const int count = rp::daysInMonth(year, month);
                const int weeks = (lead + count + 6) / 7;
                const float cellWidth = std::floor((fullWidth - 6.f * spacing.x) / 7.f);
                const auto head = ImGui::GetCursorScreenPos();
                for (int i = 0; i < 7; ++i) {
                    const std::string label = std::string{weekdays[static_cast<std::size_t>(i)]}.substr(0, 1);
                    const float middle = head.x + static_cast<float>(i) * (cellWidth + spacing.x) + cellWidth * .5f;
                    draw.AddText({std::floor(middle - ImGui::CalcTextSize(label.c_str()).x * .5f), head.y}, muted, label.c_str());
                }
                ImGui::Dummy({fullWidth, ImGui::GetFontSize()});
                const float cellHeight = std::clamp(std::floor((paneHeight() - static_cast<float>(weeks) * spacing.y) / static_cast<float>(weeks)), 34.f, 80.f);
                for (int slot = 0; slot < lead + count; ++slot) {
                    if (slot % 7) ImGui::SameLine();
                    if (slot < lead) {
                        ImGui::Dummy({cellWidth, cellHeight});
                        continue;
                    }
                    const int number = slot - lead + 1;
                    const int date = view.month * 100 + number;
                    const auto found = days.find(date);
                    const bool played = found != days.end();
                    const auto total = played ? found->second : rp::Day{};
                    const auto at = ImGui::GetCursorScreenPos();
                    const ImVec2 end{at.x + cellWidth, at.y + cellHeight};
                    ImGui::PushID(date);
                    // The fill would cover the usual focus outline; an aimed day turns blue instead.
                    if (menu.invisible("##day", {cellWidth, cellHeight}, true, false) && played) {
                        view.filter.from = view.filter.to = date;
                        view.filter.mode = view.calendarMode;
                        view.datePreset = 4;
                        view.calendar = false;
                        view.selected.clear();
                    }
                    const bool hovered = ImGui::IsItemHovered();
                    const bool aimed = menu.controller() && menu.focused("##day");
                    ImGui::PopID();
                    paintCell(at, {cellWidth, cellHeight}, std::to_string(number), played ? &total : nullptr,
                              aimed || (hovered && played), date == today,
                              cellHeight >= 70.f ? 2 : cellHeight >= 60.f ? 1 : 0);
                }
            } else if (view.section == 0) {
                // ---- My replays ----
                auto& filter = view.filter;
                const auto below = ImGui::GetCursorScreenPos();
                const float panelHeight = paneHeight() + below.y - top.y;
                constexpr float calendarWidth = 126.f;
                searchBar("##replay_search", "Search replay name...", view.search, sizeof(view.search), calendarWidth + rowButton + 2.f * spacing.x);
                filter.search = view.search;
                {
                    const auto at = ImGui::GetCursorScreenPos();
                    if (std::exchange(view.toCalendar, false)) menu.focus("###calendar_open");
                    if (menu.button("###calendar_open", {calendarWidth, rowButton})) view.calendar = true;
                    paintCalendarIcon(draw, {at.x + 21.f, at.y + rowButton * .5f}, 19.f, ink);
                    draw.AddText({at.x + 39.f, at.y + (rowButton - ImGui::GetFontSize()) * .5f}, ink, "Calendar");
                }
                ImGui::SameLine();
                if (std::exchange(view.toFilters, false)) menu.focus("##replay_filters");
                filterToggle(menu, theme, "##replay_filters", view.filtersOpen, filter.narrows() || view.oldestFirst, rowButton);

                constexpr std::array modes{"All modes", "Duel", "Doubles", "Standard", "Other"};
                constexpr std::array results{"Any result", "Wins", "Losses"};
                constexpr std::array orders{"Newest", "Oldest"};
                ImGui::SetCursorScreenPos(below);
                const auto column = below;
                const auto clearFilters = [&] {
                    filter = {};
                    filter.search = view.search;
                    view.datePreset = 0;
                    view.oldestFirst = false;
                };
                if (view.filtersOpen) {
                    choiceMenu("mode", modes, filter.mode, "Mode");
                    choiceMenu("result", results, filter.result, "Result");
                    dateSelect(view.datePreset, filter.from, filter.to);
                    int order = view.oldestFirst;
                    if (choiceMenu("order", orders, order, nullptr)) view.oldestFirst = order != 0;
                    const float second = below.y + control + between;
                    constexpr std::array shows{"All", "Favorites"};
                    int show = filter.favorites;
                    if (segments("only", shows, show, {below.x, second})) filter.favorites = show != 0;
                    if (clearLink("###clear_filters", "Clear filters", filter.narrows() || view.oldestFirst, below.x + listWidth, second))
                        clearFilters();
                    ImGui::SetCursorScreenPos({below.x, second + control + spacing.y});
                }

                std::vector<const rp::Replay*> shown;
                for (const auto& replay : library->replays)
                    if (rp::matches(replay, filter, marks)) shown.push_back(&replay);
                if (view.oldestFirst) std::ranges::reverse(shown);
                // With the filters put away, what they are doing stays readable and one press clears it.
                if (filter.narrows() && !view.filtersOpen) {
                    std::string summary = std::to_string(shown.size()) + " of " + std::to_string(library->replays.size());
                    const auto add = [&summary](const std::string& text) { summary += "  -  " + text; };
                    if (view.datePreset == 1) add("Today");
                    else if (view.datePreset == 2 || view.datePreset == 3) add(view.datePreset == 2 ? "Last 7 days" : "Last 30 days");
                    else if (filter.from) add(shortDate(filter.from) + (filter.from == filter.to ? "" : " to " + shortDate(filter.to)));
                    if (filter.mode) add(modes[static_cast<std::size_t>(filter.mode)]);
                    if (filter.result) add(results[static_cast<std::size_t>(filter.result)]);
                    if (filter.favorites) add("Favorites");
                    const auto line = ImGui::GetCursorScreenPos();
                    clipped(draw, {line.x, line.y + (control - ImGui::GetFontSize()) * .5f}, listWidth - 130.f, muted, summary);
                    if (clearLink("###clear_summary", "Clear filters", true, line.x + listWidth, line.y)) clearFilters();
                    ImGui::SetCursorScreenPos({line.x, line.y + control + spacing.y});
                }

                const rp::Replay* selected = nullptr;
                for (const auto* replay : shown)
                    if (replay->id == view.selected) selected = replay;
                const auto select = [&](const rp::Replay& replay) {
                    view.selected = replay.id;
                    view.goal = -1;
                    view.renaming = false;
                };
                if (!selected && !shown.empty()) select(*(selected = shown.front()));
                // Twelve at a time, and always as far as the replay that is picked.
                if (const auto here = std::ranges::find(shown, selected); here != shown.end())
                    view.mineShown = std::max(view.mineShown,
                                              (static_cast<std::size_t>(here - shown.begin()) / 12 + 1) * 12);
                const auto listed = std::min(shown.size(), view.mineShown);

                const float height = paneHeight();
                const bool inDetails = view.inDetails = menu.focusInColumn(2);
                ImGui::BeginChild("##replay_list", {listWidth, height}, false);
                ImGui::SetWindowFontScale(1.05f);
                menu.column = 1;
                const float listScroll = inDetails ? 0.f : menu.scroll(false);
                listRows(listed, height, [&](std::size_t i, float width, float rowHeight) {
                    const auto& replay = *shown[i];
                    Row row;
                    row.id = replay.id;
                    row.map = replay.map;
                    const auto name = marks.nameOf(replay);
                    const auto mode = replay.readable && replay.teamSize > 0 ? rp::modeWord(replay.teamSize) + "   " : std::string{};
                    const auto title = !name.empty() ? name + (service.renameFailed(replay.id) ? " (only in Ascend)" : "")
                        : !replay.label.empty() ? replay.label : mapName(replay.map);
                    const auto detail = (name.empty() ? std::string{} : mode) + shortDate(kickoff(replay).first)
                        + (replay.readable ? ", " + clock(kickoff(replay).second) : "");
                    row.title = {{title}};
                    row.detail = {{detail}};
                    row.rank = replay.rank;
                    row.scored = row.decided = replay.readable;
                    row.result = replay.result();
                    row.mine = replay.mine();
                    row.theirs = replay.theirs();
                    row.star = marks.favorites.contains(replay.id);
                    const auto input = listRow(row, &replay == selected, width, rowHeight);
                    if (input == RowInput::look && !inDetails && &replay != selected) select(*(selected = &replay)); // The panel follows the pad.
                    else if (input == RowInput::star) service.toggleFavorite(replay.id);
                    else if (input == RowInput::open) {
                        if (&replay != selected) select(*(selected = &replay));
                        view.toDetails = rowsByPad;
                        view.toList = false; // Still waiting when the row it meant was scrolled out of sight.
                    }
                });
                const bool reading = library->replays.empty() && service.scanning();
                if (shown.empty()) message(reading ? "Loading replays..." : library->replays.empty() ? "No saved replays yet." : "No replays match.",
                                           reading, height - 4.f);
                if (listed < shown.size() && chip("Show More##mine", false, ImGui::GetContentRegionAvail().x)) {
                    view.mineShown = listed + 12;
                    // The button moves down, so the pad waits on the replay above the new ones.
                    if (rowsByPad) {
                        select(*(selected = shown[listed - 1]));
                        view.toList = true;
                    }
                }
                menu.anchorScrolledFocus(listScroll);
                ImGui::EndChild();
                ImGui::SetCursorScreenPos({column.x + listWidth + spacing.x, top.y});

                menu.column = 2;
                menu.enterRightByAccept();
                ImGui::BeginChild("##replay_details", {0.f, panelHeight}, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                ImGui::SetWindowFontScale(1.05f);
                if (selected && selected->id == view.selected) {
                    const auto& replay = *selected;
                    ImGui::PushID(replay.id.c_str());
                    const auto details = replay.readable ? service.details(replay.files.front()) : nullptr;
                    const rp::Player* self = nullptr;
                    for (const auto& player : replay.players)
                        if (player.name == replay.self) self = &player;
                    const bool me = self != nullptr;
                    // Someone else's replay: whoever saved it, or the best of the side its result is told from.
                    for (const auto& player : replay.players)
                        if (!self && player.name == replay.owner) self = &player;
                    if (!self) self = topScorer(replay.players, replay.myTeam);
                    Panel panel;
                    panel.map = replay.map;
                    panel.when = fullDate(kickoff(replay).first);
                    if (replay.readable) {
                        panel.time = clock(kickoff(replay).second);
                        panel.players = lineup(replay.players, self);
                        if (self) {
                            panel.statsTitle = me ? "MY STATS" : self->name + "'s stats";
                            panel.stats = statRows(*self);
                        }
                    } else {
                        panel.players = {{"Details", "Couldn't be read"}};
                    }
                    panel.tools = 2;
                    panel.editing = view.renaming;
                    bool watch = false;
                    const auto moment = paintPanel(panel, details.get(), view.goal, watch, [&](float width) {
                        const auto name = marks.nameOf(replay);
                        if (view.renaming) {
                            if (view.focusRename) ImGui::SetKeyboardFocusHere();
                            view.focusRename = false;
                            ImGui::SetNextItemWidth(width);
                            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
                            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9.f, (tool - ImGui::GetFontSize()) * .5f});
                            const bool entered = ImGui::InputTextWithHint("##rename", "Replay name (Enter saves)", view.rename,
                                sizeof(view.rename), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                            ImGui::PopStyleVar();
                            ImGui::PopItemFlag();
                            if (entered) service.rename(replay.id, view.rename);
                            if (entered || ImGui::IsItemDeactivated()) view.renaming = false;
                            return;
                        }
                        if (iconButton("###rename_button", [&](ImDrawList& icons, ImVec2 centre) { paintPencil(icons, centre, tool * .66f, ink); })) {
                            view.renaming = view.focusRename = true;
                            std::snprintf(view.rename, sizeof(view.rename), "%s", name.c_str());
                        }
                        ImGui::SameLine(0.f, 6.f);
                        if (iconButton("###delete", [&](ImDrawList& icons, ImVec2 centre) { paintTrash(icons, centre, tool * .62f, ink); })) {
                            // The next one down takes its place, and the pad goes back to the list.
                            const auto here = std::ranges::find(shown, &replay);
                            if (here != shown.end() && shown.size() > 1) select(**(here + 1 != shown.end() ? here + 1 : here - 1));
                            view.toList = rowsByPad;
                            service.remove(replay);
                        }
                    });
                    // The star is on the replay's card; the pad's favorite button still works from here.
                    if (inDetails && !typed && menu.input(training::menuFavorite)) service.toggleFavorite(replay.id);
                    atBottom();
                    // Entering with a controller lands on Watch, so no mark is lit until the player goes to one.
                    if (std::exchange(view.toDetails, false)) menu.focus("###playlist_action");
                    // Through the eyes of whoever scored or saved.
                    if ((playButton(menu, watchLabel(moment).c_str(), theme, ImGui::GetContentRegionAvail().x, true, true, false) || watch)
                        && !typed)
                        PlayReplayFile(replay.files.front(), moment ? startOf(*moment, replay.fps) : 0.f,
                                       moment && !moment->player.empty() ? moment->player
                                       : replay.self.empty() ? library->me : replay.self);
                    ImGui::PopID();
                } else if (!reading) ImGui::TextColored(theme.secondary, "Nothing selected.");
                ImGui::EndChild();
                menu.column = 0;
            } else if (!sharableReplays && view.section == 2) {
#include "ReviewPage.inl"
            } else {
                // ---- Public replays ----
                const auto pro = service.pro();
                if (service.apiKey().empty()) {
                    pickUpToken(pro.busy);
                    ImGui::Dummy({0.f, 12.f});
                    menuHeading("Log in with Ballchasing", 24.f / ImGui::GetFontSize(), theme.text, 0, headings);
                    ImGui::TextUnformatted("You log in on Steam's own page. Ascend never sees your login info.");
                    ImGui::TextUnformatted("ballchasing then gives you a key that lets Ascend download public replays.");
                    ImGui::Dummy({0.f, 6.f});
                    ImGui::TextColored(theme.secondary, "1.  Press Get Key and log in with Steam. Any free Steam account works.");
                    ImGui::TextColored(theme.secondary, "2.  Copy the upload token shown on that page. That's the key.");
                    ImGui::TextColored(theme.secondary, "3.  Come back here. Ascend picks it up by itself.");
                    ImGui::Dummy({0.f, 6.f});
                    tokenButtons(pro.busy);
                    ImGui::Dummy({0.f, 4.f});
                    if (pro.busy) ImGui::TextColored(theme.secondary, "Checking the key...");
                    else if (view.keyRefused) ImGui::TextColored(trouble, "There's no key on the clipboard. Copy it first.");
                    else if (!pro.error.empty()) ImGui::TextColored(trouble, "%s", pro.error.c_str());
                    else if (view.awaitingKey) ImGui::TextColored(theme.accent, "Waiting for you to copy the key...");
                } else {
                    if (!pro.badKey) view.awaitingKey = view.keyRefused = false;
                    const auto query = [&] {
                        const bool dated = view.proPreset != 0;
                        service.searchPro({view.proAccounts, view.proSearch, dated ? view.proFrom : 0, dated ? view.proTo : 0,
                                           view.proKind, view.proRank});
                    };
                    if (!pro.searched && !pro.busy) query();
                    const auto below = ImGui::GetCursorScreenPos();
                    const float panelHeight = paneHeight() + below.y - top.y;
                    if (searchBar("##pro_search", "Search player's name...", view.proSearch, sizeof(view.proSearch), rowButton + spacing.x)) {
                        if (view.proShow == 0) { // Favorites and downloads filter as the player types.
                            if (view.proSearch[0]) view.proAccounts.clear(); // A typed name replaces the picked ones.
                            query();
                        }
                    }
                    if (std::exchange(view.toFilters, false)) menu.focus("##pro_filters");
                    const bool narrowed = !view.proAccounts.empty() || view.proRank || view.proKind || view.proPreset || view.proShow;
                    filterToggle(menu, theme, "##pro_filters", view.filtersOpen, narrowed, rowButton);
                    ImGui::SetCursorScreenPos(below);
                    const auto column = below;
                    bool prosShown = false;
                    if (view.filtersOpen) {
                        const auto prosButton = dropdown("###pros_open", "Pros", !view.proAccounts.empty());
                        if (prosButton.pressed) ImGui::OpenPopup("##pros_menu");
                        ImGui::SetCursorScreenPos(prosButton.next);

                        // Every skill tier, three to a rank, each with its emblem.
                        constexpr std::array ranks{"Bronze", "Silver", "Gold", "Platinum", "Diamond", "Champion", "Grand Champ"};
                        constexpr std::array shortRanks{"Bronze", "Silver", "Gold", "Plat", "Diamond", "Champ", "GC"};
                        constexpr std::array numerals{"I", "II", "III"};
                        const auto tierName = [&](int tier) {
                            return tier >= rp::topTier ? std::string{"SSL"} : std::string{shortRanks[static_cast<std::size_t>((tier - 1) / 3)]}
                                + " " + numerals[static_cast<std::size_t>((tier - 1) % 3)];
                        };
                        const auto rankButton = dropdown("###rank_open", view.proRank ? tierName(view.proRank) : "Rank", view.proRank != 0);
                        if (rankButton.pressed) ImGui::OpenPopup("##rank_menu");
                        const auto firstRank = "###rank_" + std::to_string(view.proRank);
                        popup("##rank_menu", rankButton.owner, firstRank.c_str(), under(rankButton.at, 304.f, 290.f), 278.f, [&](float inside) {
                            bool done = false;
                            const auto pick = [&](int tier) {
                                view.requery |= view.proRank != tier;
                                view.proRank = tier;
                                done = true;
                            };
                            if (option("Any rank###rank_0", !view.proRank, inside)) pick(0);
                            auto& list = *ImGui::GetWindowDrawList();
                            const auto cell = [&](int tier, ImVec2 at, float width, const char* words) {
                                const ImVec2 end{at.x + width, at.y + control};
                                const auto id = "###rank_" + std::to_string(tier);
                                ImGui::SetCursorScreenPos(at);
                                const bool pressed = menu.invisible(id.c_str(), {width, control}, true, false);
                                const bool hovered = !rowsByPad && ImGui::IsItemHovered(), on = view.proRank == tier;
                                list.AddRectFilled(at, end, color(on ? tinted(theme, theme.selection) : blend(theme.panel, theme.text, hovered ? .15f : .07f)), 3.f);
                                rankIcon(list, tier, {at.x + 15.f, at.y + control * .5f}, 24.f);
                                list.AddText({at.x + 32.f, at.y + (control - ImGui::GetFontSize()) * .5f}, on ? color(selectedInk(theme)) : ink, words);
                                menu.paintFocus(ImGui::GetID(id.c_str()), at, end, true, 3.f);
                                if (pressed) pick(tier);
                            };
                            const auto at = ImGui::GetCursorScreenPos();
                            constexpr float labels = 106.f, rows = control + 3.f;
                            const float wide = std::floor((inside - labels - 8.f) / 3.f);
                            for (int rank = 0; rank < static_cast<int>(ranks.size()); ++rank) {
                                const float y = at.y + rows * static_cast<float>(rank);
                                list.AddText({at.x + 9.f, y + (control - ImGui::GetFontSize()) * .5f}, muted, ranks[static_cast<std::size_t>(rank)]);
                                for (int i = 0; i < 3; ++i)
                                    cell(rank * 3 + i + 1, {at.x + labels + (wide + 4.f) * static_cast<float>(i), y}, wide, numerals[static_cast<std::size_t>(i)]);
                            }
                            const float last = at.y + rows * static_cast<float>(ranks.size());
                            cell(rp::topTier, {at.x + labels, last}, wide * 3.f + 8.f, "Supersonic Legend");
                            ImGui::SetCursorScreenPos({at.x, last});
                            ImGui::Dummy({inside, control});
                            return done;
                        }, false, 0.f, true);
                        ImGui::SetCursorScreenPos(rankButton.next);

                        constexpr std::array kinds{"All matches", "RLCS", "Ranked", "Casual", "Tournament", "Private"};
                        if (choiceMenu("kind", kinds, view.proKind, "Type")) view.requery = true;
                        if (dateSelect(view.proPreset, view.proFrom, view.proTo)) view.requery = true;

                        const float second = below.y + control + between;
                        constexpr std::array shows{"All", "Favorites", "Downloaded"};
                        segments("saved", shows, view.proShow, {below.x, second});
                        if (clearLink("###clear_filters", "Clear filters", narrowed, below.x + listWidth, second)) {
                            view.requery |= !view.proAccounts.empty() || view.proRank || view.proPreset || view.proKind;
                            view.proAccounts.clear();
                            view.proPreset = view.proFrom = view.proTo = view.proShow = view.proKind = view.proRank = 0;
                        }

                        prosShown = popup("##pros_menu", prosButton.owner, "##pro_0", under(prosButton.at, 450.f, 320.f), 426.f, [&](float width) {
                            constexpr int rows = 9;
                            constexpr float tall = 25.f, step = 27.f;
                            const float column = std::floor(width / 3.f);
                            const auto at = ImGui::GetCursorScreenPos();
                            auto& list = *ImGui::GetWindowDrawList();
                            for (int i = 0; i < static_cast<int>(rp::pros.size()); ++i) {
                                const auto& entry = rp::pros[static_cast<std::size_t>(i)];
                                const auto found = std::ranges::find(view.proAccounts, entry.account);
                                const bool on = found != view.proAccounts.end();
                                const ImVec2 cell{at.x + column * static_cast<float>(i / rows), at.y + step * static_cast<float>(i % rows)};
                                const ImVec2 cellEnd{cell.x + column - 4.f, cell.y + tall};
                                ImGui::SetCursorScreenPos(cell);
                                const auto id = "##pro_" + std::to_string(i);
                                const bool pressed = menu.invisible(id.c_str(), {column - 4.f, tall}, true, false);
                                const bool hovered = !rowsByPad && ImGui::IsItemHovered();
                                list.AddRectFilled(cell, cellEnd, color(on ? tinted(theme, theme.selection) : blend(theme.panel, theme.text, hovered ? .15f : .06f)), 3.f);
                                list.AddText({cell.x + 9.f, cell.y + (tall - ImGui::GetFontSize()) * .5f}, on ? color(selectedInk(theme)) : ink, entry.name);
                                menu.paintFocus(ImGui::GetID(id.c_str()), cell, cellEnd, true, 3.f);
                                if (pressed) {
                                    if (on) view.proAccounts.erase(found);
                                    else view.proAccounts.emplace_back(entry.account);
                                    view.prosChanged = true;
                                }
                            }
                            // The last column has two places spare: clearing and closing go there.
                            const float foot = at.y + step * (rows - 1);
                            const float right = at.x + column * 3.f - 4.f;
                            if (clearLink("###clear_pros", "Clear", !view.proAccounts.empty(), right - 66.f, foot)) {
                                view.proAccounts.clear();
                                view.prosChanged = true;
                            }
                            ImGui::SetCursorScreenPos({right - 62.f, foot});
                            pushPrimary(theme, theme.selection);
                            const bool done = menu.button("Done##pros", {62.f, tall});
                            ImGui::PopStyleColor(4);
                            ImGui::SetCursorScreenPos({at.x, at.y + step * rows - 2.f});
                            ImGui::Dummy({width, 0.f});
                            return done;
                        }, false, 0.f, true);
                        ImGui::SetCursorScreenPos({below.x, second + control + spacing.y});
                    }
                    // One search when the menu closes, not one for every name.
                    const bool idle = !pro.busy && pro.downloading.empty(); // A download holds the connection too.
                    if (!prosShown && view.prosChanged && idle) {
                        view.prosChanged = false;
                        view.proSearch[0] = '\0';
                        view.requery = false;
                        query();
                    }
                    if (view.requery && idle) {
                        view.requery = false;
                        query();
                    }
                    if (!pro.error.empty() && !pro.badKey) {
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + listWidth);
                        ImGui::TextColored(ImVec4{1.f, .48f, .42f, 1.f}, "%s", pro.error.c_str());
                        ImGui::PopTextWrapPos();
                    }

                    static const std::vector<rp::ProReplay> nothing;
                    const bool local = view.proShow != 0; // Favorites and downloads are already here; no search needed.
                    const auto saved = view.proShow == 2 ? service.downloads() : nullptr;
                    const auto favorites = service.proFavorites();
                    const auto& source = view.proShow == 1 ? *favorites : view.proShow == 2 ? (saved ? *saved : nothing) : pro.replays;
                    const auto& accounts = local ? view.proAccounts : pro.accounts;
                    const auto subjectOf = [&](const rp::ProReplay& replay) { return rp::findPlayer(replay, accounts, local ? "" : pro.name); };
                    // The pro's known name, whatever they were called that day.
                    const auto knownName = [&](const rp::Player& player) -> std::string {
                        const auto* known = rp::proPlaying(player.account, player.name, player.pro || view.proShow == 2);
                        return known ? std::string{known->name} : std::string{};
                    };
                    const auto nameOf = [&](const rp::Player& player) {
                        const auto known = knownName(player);
                        return known.empty() ? player.name : known;
                    };
                    const auto holds = [&](const rp::Player& player, const std::string& wanted) {
                        return rp::plainName(player.name).find(wanted) != std::string::npos
                            || rp::plainName(knownName(player)).find(wanted) != std::string::npos;
                    };
                    const auto typedIn = [&](const rp::ProReplay& replay) {
                        const auto wanted = rp::plainName(view.proSearch);
                        return wanted.empty() || std::ranges::any_of(replay.players, [&](const rp::Player& player) { return holds(player, wanted); });
                    };
                    std::vector<const rp::ProReplay*> shown;
                    for (const auto& replay : source) {
                        if (view.proKind && rp::proKind(replay) != view.proKind) continue;
                        // With nothing asked for, the listed pros' matches are all that shows.
                        if (!local && pro.listed && std::ranges::none_of(replay.players, [](const rp::Player& player) {
                                return rp::proPlaying(player.account, player.name, player.pro) != nullptr; })) continue;
                        if (local && ((!accounts.empty() && !subjectOf(replay)) || !typedIn(replay)
                                      || (view.proPreset && (replay.date < view.proFrom || (view.proTo && replay.date > view.proTo))))) continue;
                        // Last, so ranks are only asked for on matches that would show.
                        if (const int tier = service.lobbyRank(replay); view.proRank && tier != view.proRank) continue;
                        shown.push_back(&replay);
                    }
                    const rp::ProReplay* selected = nullptr;
                    for (const auto* replay : shown)
                        if (replay->id == view.proSelected) selected = replay;
                    const auto select = [&](const rp::ProReplay& replay) {
                        view.proSelected = replay.id;
                        view.proGoal = -1;
                    };
                    if (!selected && !shown.empty()) select(*(selected = shown.front()));
                    // Only who was picked or searched for is picked out.
                    const auto searched = rp::plainName(local ? std::string{view.proSearch} : pro.name);
                    const auto sought = [&](const rp::Player& player) {
                        return std::ranges::find(accounts, player.account) != accounts.end() || (!searched.empty() && holds(player, searched));
                    };
                    // One team on a card: its pros first, or else the team's own name.
                    const auto side = [&](const rp::ProReplay& replay, int team, const rp::Player* skip, std::vector<Piece>& out) {
                        std::vector<Piece> pros, others;
                        for (const auto& player : replay.players)
                            if (player.team == team && &player != skip)
                                (knownName(player).empty() ? others : pros).push_back({nameOf(player), sought(player)});
                        const auto& named = team ? replay.orange : replay.blue;
                        if (pros.empty() && !skip && !named.empty()) {
                            out.push_back({named});
                            return;
                        }
                        pros.insert(pros.end(), others.begin(), others.end());
                        for (std::size_t i = 0; i < pros.size(); ++i) {
                            if (i || skip) out.push_back({", "});
                            out.push_back(std::move(pros[i]));
                        }
                    };

                    const float height = paneHeight();
                    const bool inDetails = view.inDetails = menu.focusInColumn(2);
                    ImGui::BeginChild("##pro_list", {listWidth, height}, false);
                    ImGui::SetWindowFontScale(1.05f);
                    menu.column = 1;
                    const float proScroll = inDetails ? 0.f : menu.scroll(false);
                    // A new search takes the place of the old results. Show More only adds to them.
                    const bool searching = pro.busy && !pro.more && !local;
                    listRows(searching ? 0 : shown.size(), height, [&](std::size_t i, float width, float rowHeight) {
                        const auto& replay = *shown[i];
                        const auto* subject = subjectOf(replay);
                        Row row;
                        row.id = replay.id;
                        row.map = replay.map;
                        const auto event = rp::eventTitle(replay.title); // Only a title that names an event.
                        row.detail = {{fullDate(replay.date) + "   " + (event.empty() ? rp::matchKind(replay) : event)}};
                        row.scored = true;
                        row.star = std::ranges::find(*favorites, replay.id, &rp::ProReplay::id) != favorites->end();
                        row.rank = service.lobbyRank(replay);
                        const bool orange = subject && subject->team;
                        row.mine = orange ? replay.orangeGoals : replay.blueGoals;
                        row.theirs = orange ? replay.blueGoals : replay.orangeGoals;
                        if (subject) {
                            row.title = {{nameOf(*subject), sought(*subject)}};
                            side(replay, subject->team, subject, row.title);
                            row.title.push_back({"  vs  "});
                            side(replay, 1 - subject->team, nullptr, row.title);
                            row.result = row.mine > row.theirs ? 1 : row.mine < row.theirs ? -1 : 0;
                            row.decided = true;
                        } else {
                            side(replay, 0, nullptr, row.title);
                            row.title.push_back({"  vs  "});
                            side(replay, 1, nullptr, row.title);
                        }
                        const auto input = listRow(row, &replay == selected, width, rowHeight);
                        if (input == RowInput::look && !inDetails && &replay != selected) select(*(selected = &replay));
                        else if (input == RowInput::star) service.toggleProFavorite(replay);
                        else if (input == RowInput::open) {
                            if (&replay != selected) select(*(selected = &replay));
                            view.toDetails = rowsByPad;
                            view.toList = false;
                        }
                    });
                    if (searching) message("Loading replays...", true, height - 4.f);
                    else if (pro.busy && !local) message("Loading replays...", true, 84.f);
                    else if (!local && !pro.next.empty()) {
                        if (shown.empty()) message("None on this page.", false, 84.f);
                        if (chip("Show More##pro", false, ImGui::GetContentRegionAvail().x)) {
                            service.morePro();
                            // The button goes while they load, so the pad waits on the last replay.
                            if (rowsByPad && !shown.empty()) {
                                select(*(selected = shown.back()));
                                view.toList = true;
                            }
                        }
                    } else if (shown.empty() && (local || pro.error.empty()))
                        message(view.proShow == 1 ? "No favorite replays yet." : view.proShow == 2 ? "No downloaded replays." : "No replays found.",
                                false, height - 4.f);
                    menu.anchorScrolledFocus(proScroll);
                    ImGui::EndChild();
                    ImGui::SetCursorScreenPos({column.x + listWidth + spacing.x, top.y});
                    menu.column = 2;
                    menu.enterRightByAccept();
                    ImGui::BeginChild("##pro_details", {0.f, panelHeight}, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                    ImGui::SetWindowFontScale(1.05f);
                    if (selected && selected->id == view.proSelected) {
                        const auto& replay = *selected;
                        ImGui::PushID(replay.id.c_str());
                        const auto* subject = subjectOf(replay);
                        // The timeline is in the replay file, so it shows once the replay is downloaded.
                        // The stats a search leaves out are asked for once the selection rests.
                        if (view.statsFor != replay.id) {
                            view.statsFor = replay.id;
                            view.statsAt = ImGui::GetTime() + .4;
                        }
                        const auto details = replay.file.empty() ? nullptr : service.details(replay.file);
                        const auto event = rp::eventTitle(replay.title);
                        Panel panel;
                        const bool downloading = pro.downloading == replay.id;
                        bool download = false;
                        panel.bare = replay.file.empty();
                        if (panel.bare) panel.download = &download;
                        if (downloading) panel.note = "Downloading...";
                        else if (!details && !panel.bare) panel.note = "Loading timeline...";
                        panel.map = replay.map;
                        panel.when = fullDate(replay.date);
                        auto players = replay.players;
                        for (auto& player : players) {
                            const auto name = nameOf(player);
                            panel.known[std::exchange(player.name, name)] = name;
                        }
                        // The pro who was picked or searched for gets their own stats; with nobody, everyone is shown.
                        if (subject) {
                            const auto* self = &players[static_cast<std::size_t>(subject - replay.players.data())];
                            panel.players = lineup(players, self);
                            panel.statsTitle = self->name + "'s stats";
                            panel.stats = statRows(*self);
                            if (!replay.stats)
                                for (auto& [label, value] : panel.stats) if (label != "Score") value = "...";
                        } else {
                            panel.board = players;
                            std::ranges::stable_sort(panel.board, [](const rp::Player& a, const rp::Player& b) {
                                return a.team != b.team ? a.team < b.team : a.score > b.score;
                            });
                            panel.sides = {replay.blue.empty() ? "Blue" : replay.blue, replay.orange.empty() ? "Orange" : replay.orange};
                            panel.goals = {replay.blueGoals, replay.orangeGoals};
                            panel.counted = replay.stats;
                        }
                        // Only the score came with the search. The rest is asked for once the selection rests.
                        if (!replay.stats && ImGui::GetTime() > view.statsAt) service.loadStats(replay.id);
                        panel.tools = replay.file.empty() ? 0 : 1;
                        bool watch = false;
                        const auto moment = paintPanel(panel, details.get(), view.proGoal, watch, [&](float) {
                            if (iconButton("###delete", [&](ImDrawList& icons, ImVec2 centre) { paintTrash(icons, centre, tool * .62f, ink); })) {
                                view.toDetails = rowsByPad; // The button goes with the file.
                                service.removeFile(replay.file);
                            }
                        });
                        if (inDetails && !typed && menu.input(training::menuFavorite)) service.toggleProFavorite(replay);
                        atBottom();
                        if (std::exchange(view.toDetails, false)) menu.focus("###playlist_action");
                        const bool asked = (playButton(menu, watchLabel(moment).c_str(), theme, ImGui::GetContentRegionAvail().x,
                                                       true, true, false) || watch) && !typed;
                        if (download) {
                            view.watchNext.clear();
                            view.toDetails = rowsByPad; // The button goes once the file is here.
                        }
                        // A replay that was asked for is watched when it arrives, unless the player has moved on since.
                        if (view.watchNext != replay.id || ImGui::GetFrameCount() - view.watchFrame > 1) view.watchNext.clear();
                        if (asked && replay.file.empty()) view.watchNext = replay.id;
                        view.watchFrame = ImGui::GetFrameCount();
                        if ((download || (asked && replay.file.empty())) && !downloading) service.downloadPro(replay.id);
                        // Through the eyes of the pro who was searched for, even at someone else's goal.
                        if (asked && !replay.file.empty())
                            PlayReplayFile(replay.file, moment ? startOf(*moment, details->replay.fps) : 0.f,
                                           subject ? subject->name : moment ? moment->player : "");
                        else if (!replay.file.empty() && std::exchange(view.watchNext, {}) == replay.id)
                            PlayReplayFile(replay.file, 0.f, subject ? subject->name : "");
                        ImGui::PopID();
                    }
                    ImGui::EndChild();
                    menu.column = 0;
                }
            }
            if (undo) {
                const auto at = ImGui::GetCursorScreenPos();
                const float width = std::min(fullWidth, 440.f);
                const ImVec2 min{at.x + (fullWidth - width) * .5f, at.y + 2.f}, max{min.x + width, at.y + 42.f};
                draw.AddRectFilled(min, max, color(blend(theme.panel, theme.text, .12f)), 5.f);
                clipped(draw, {min.x + 12.f, min.y + (38.f - ImGui::GetFontSize()) * .5f}, width - (rowsByPad ? 146.f : 116.f), ink,
                        noteRemoved ? std::string{"Note deleted"} : service.removedLabel() + " moved to the Recycle Bin");
                draw.AddRectFilled({min.x + 4.f, max.y - 4.f}, {min.x + 4.f + (width - 8.f) * *undo, max.y - 1.f}, color(theme.accent), 2.f);
                // The list is too long to walk to the end of, so a pad has a button for it.
                if (rowsByPad) buttonGlyph(draw, {max.x - 112.f, min.y + 19.f}, 13, theme, menu.playStation(), nullptr, menu.buttonIcon(13));
                ImGui::SetCursorScreenPos({max.x - 96.f, min.y + 4.f});
                if (menu.button("Undo##delete", {90.f, 30.f}, training::MenuSound::accept, !rowsByPad) || menu.input(training::menuMaps)) {
                    if (noteRemoved) {
                        if (desk.book.add(*desk.removed)) desk.selected = desk.removed->id;
                        desk.removed.reset();
                        view.toList = rowsByPad;
                    } else if (const auto back = service.removedId(); !back.empty()) {
                        view.selected = back;
                        view.goal = -1;
                        view.toList = rowsByPad;
                    }
                    if (!noteRemoved) service.undoRemove();
                }
            }
            if (!notice.empty()) {
                const auto at = ImGui::GetCursorScreenPos();
                clipped(draw, {at.x, at.y + 12.f}, fullWidth, lossInk, notice);
            }
            view.typing = view.renaming || ImGui::GetIO().WantTextInput;
