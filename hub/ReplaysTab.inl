// The Replays tab once its introduction is done: a line about saving, then the in-game menu's own page.
// Included by HubWindow.cpp.

            {
                auto& strip = *ImGui::GetWindowDrawList();
                const auto at = ImGui::GetCursorScreenPos();
                const float wide = ImGui::GetContentRegionAvail().x;
                constexpr float tall = 46.f, control = 34.f;
                strip.AddRectFilled(at, {at.x + wide, at.y + tall}, color(blend(theme.panel, theme.text, .06f)), boardRounding);
                std::string text;
                auto ink = theme.secondary;
                const char* action = nullptr;
                std::function<void()> act;
                const auto setUp = [&] {
                    settingUp_ = true;
                    menu.reset();
                };
                if (!status.signedIn) {
                    const bool lost = !status.error.empty();
                    text = lost ? status.error : "Ascend can save your online matches after you close Rocket League.";
                    if (lost) ink = troubleInk;
                    action = lost ? "Log in again" : "Set up Replays";
                    act = setUp;
                } else if (!config.saving) {
                    text = "Saving is off.";
                    action = "Turn on";
                    act = [&] { config.saving = true; };
                } else if (!status.busy.empty()) {
                    text = status.busy;
                    ink = theme.accent;
                } else if (status.gameRunning || switching) {
                    text = !status.unsaved ? "Your matches save after you close Rocket League."
                        : std::to_string(status.unsaved) + (status.unsaved == 1 ? " match" : " matches") + " to save once you close Rocket League.";
                } else {
                    text = !status.error.empty() ? status.error : !status.note.empty() ? status.note
                        : status.lastCheck ? "Last check: " + ago(status.lastCheck, std::time(nullptr)) : "Not checked yet";
                    if (!status.error.empty()) ink = troubleInk;
                    action = "Check now";
                    act = [&] { saver_.checkNow(); };
                }
                float right = at.x + wide - 6.f;
                bool openRecent = false, openAccount = false;
                ImGuiID accountButton = 0;
                ImVec2 accountAt{};
                ImGuiID recentButton = 0;
                ImVec2 recentAt{};
                if (status.signedIn) {
                    // Who is signed in, and the way out.
                    const auto name = status.name.empty() ? std::string{"Signed in"} : status.name;
                    const float nameWide = std::min(ImGui::CalcTextSize(name.c_str()).x, 170.f), accountWidth = nameWide + 60.f;
                    right -= accountWidth;
                    const ImVec2 corner{right, at.y + 6.f};
                    ImGui::SetCursorScreenPos(corner);
                    openAccount = menu.button("###account", {accountWidth, control}, training::MenuSound::open);
                    accountButton = ImGui::GetItemID();
                    accountAt = {ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + 8.f};
                    const float middle = corner.y + control * .5f;
                    strip.AddCircleFilled({corner.x + 16.f, middle}, 4.f, IM_COL32(112, 207, 128, 255), 16);
                    ImGui::RenderTextEllipsis(&strip, {corner.x + 28.f, middle - ImGui::GetFontSize() * .5f}, {corner.x + 28.f + nameWide, corner.y + control},
                                              corner.x + 28.f + nameWide, corner.x + 28.f + nameWide, name.c_str(), nullptr, nullptr);
                    const float arrow = corner.x + accountWidth - 17.f;
                    const ImVec2 chevron[]{{arrow - 4.f, middle - 2.f}, {arrow, middle + 2.f}, {arrow + 4.f, middle - 2.f}};
                    strip.AddPolyline(chevron, 3, color(theme.text), false, 1.6f);
                    right -= 8.f;
                    constexpr float recentWidth = 156.f;
                    right -= recentWidth;
                    ImGui::SetCursorScreenPos({right, at.y + 6.f});
                    openRecent = menu.button("Recent Matches", {recentWidth, control}, training::MenuSound::open);
                    recentButton = ImGui::GetItemID();
                    recentAt = {ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + 8.f};
                    right -= 8.f;
                }
                if (action) {
                    const float actionWidth = ImGui::CalcTextSize(action).x + 28.f;
                    right -= actionWidth;
                    ImGui::SetCursorScreenPos({right, at.y + 6.f});
                    if (menu.button((std::string{action} + "###saver_action").c_str(), {actionWidth, control})) act();
                    right -= 14.f;
                }
                const ImVec2 textAt{at.x + 14.f, at.y + (tall - ImGui::GetFontSize()) * .5f};
                ImGui::PushStyleColor(ImGuiCol_Text, ink);
                ImGui::RenderTextEllipsis(&strip, textAt, {right, textAt.y + ImGui::GetFontSize()}, right, right, text.c_str(), nullptr, nullptr);
                ImGui::PopStyleColor();

                if (openAccount) ImGui::OpenPopup("##account_menu");
                ImGui::SetNextWindowPos(accountAt, ImGuiCond_Always, {1.f, 0.f});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 14.f});
                if (ImGui::BeginPopup("##account_menu", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
                    ImGui::SetWindowFontScale(1.18f);
                    menu.openPopup(accountButton, ImGui::GetID("Sign out##account"));
                    menu.popupControls = true;
                    ImGui::TextColored(theme.secondary, "Epic account");
                    const bool leave = menu.button("Sign out##account", {180.f, 38.f}, training::MenuSound::back);
                    if (leave) saver_.signOut();
                    if (leave || (events & training::menuBack) || clickedOutsideDialog()) {
                        ImGui::CloseCurrentPopup();
                        menu.dismissPopup = true;
                    }
                    menu.popupControls = false;
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();

                // ---- Recent matches: what was done with each, and a way to keep one that was skipped ----
                if (openRecent) ImGui::OpenPopup("##recent_matches");
                ImGui::SetNextWindowPos(recentAt, ImGuiCond_Always, {1.f, 0.f});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 14.f});
                if (ImGui::BeginPopup("##recent_matches", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
                    ImGui::SetWindowFontScale(1.18f);
                    menu.openPopup(recentButton, ImGui::GetID("Done##recent"));
                    menu.popupControls = true;
                    constexpr float listWide = 800.f, row = 40.f;
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12.f, 4.f});
                    if (status.recent.empty()) {
                        ImGui::TextUnformatted("No matches yet. Play one online, then close Rocket League.");
                        ImGui::Dummy({listWide, 4.f});
                    }
                    for (std::size_t i = 0; i < std::min<std::size_t>(status.recent.size(), 12); ++i) {
                        const auto& record = status.recent[i];
                        ImGui::PushID(record.guid.c_str());
                        const auto place = ImGui::GetCursorScreenPos();
                        auto& list = *ImGui::GetWindowDrawList();
                        list.AddRectFilled(place, {place.x + listWide, place.y + row}, color(blend(theme.panel, theme.text, .07f)), boardRounding);
                        const float y = place.y + (row - ImGui::GetFontSize()) * .5f;
                        const auto put = [&](float from, float to, ImVec4 tint, const std::string& words) {
                            ImGui::PushStyleColor(ImGuiCol_Text, tint);
                            ImGui::RenderTextEllipsis(&list, {place.x + from, y}, {place.x + to, y + ImGui::GetFontSize()}, place.x + to, place.x + to,
                                                      words.c_str(), nullptr, nullptr);
                            ImGui::PopStyleColor();
                        };
                        std::tm when{};
                        const std::time_t played = record.playedAt;
                        localtime_s(&when, &played);
                        const bool kept = record.status == "saved", waiting = saver_.waitingToSave(record.guid);
                        put(12.f, 180.f, theme.secondary, dateText(when, "%b %d, %I:%M %p"));
                        put(190.f, 340.f, theme.text, replays::modeNames(record.playlist));
                        put(350.f, 400.f, theme.text, record.score);
                        if (record.result == "WIN") put(410.f, 480.f, {.44f, .81f, .5f, 1.f}, "Win");
                        else if (record.result == "LOSS") put(410.f, 480.f, troubleInk, "Loss");
                        put(480.f, kept ? listWide - 12.f : listWide - 144.f, kept ? theme.accent : theme.secondary,
                            kept ? "Saved" : waiting ? "Will be saved" : record.reason.empty() ? "Not saved" : record.reason);
                        if (!kept && !waiting) {
                            ImGui::SetCursorScreenPos({place.x + listWide - 134.f, place.y + 3.f});
                            if (menu.button(record.status == "failed" ? "Try again" : "Save anyway", {130.f, row - 6.f})) saver_.saveAnyway(record.guid);
                        }
                        ImGui::SetCursorScreenPos(place);
                        ImGui::Dummy({listWide, row});
                        ImGui::PopID();
                    }
                    ImGui::PopStyleVar();
                    if (menu.button("Done##recent", {listWide, 38.f}) || (events & training::menuBack) || clickedOutsideDialog()) {
                        ImGui::CloseCurrentPopup();
                        menu.dismissPopup = true;
                    }
                    menu.popupControls = false;
                    ImGui::EndPopup();
                }
                ImGui::PopStyleVar();
                ImGui::SetCursorScreenPos({at.x, at.y + tall + 10.f});
                if (!status.signedIn) epicConnected_ = false;
                if (epicConnected_ && connectedStrip(theme, epicConnectedSince_)) epicConnected_ = false;
            }
            const auto& arenas = arenas_;
            const float replayExtra = 140.f;
            const auto arenaTexture = [&](const std::string& id) -> ImTextureID {
                if (id.empty() || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) return nullptr;
                auto [entry, inserted] = arenaTextures_.try_emplace(id);
                if (inserted)
                    for (const auto& base : {folders_.data, folders_.assets})
                        for (const auto* folder : {"AscendArenaPreviews", "AscendArenaArtwork"})
                            if (!entry->second) entry->second = loadMenuTexture(device, (base / folder / (id + ".png")).wstring(), 640);
                return entry->second.Get();
            };
            const bool replaysNeedLaunch = game_ != Game::offline;
#include "ReplaysPage.inl"
