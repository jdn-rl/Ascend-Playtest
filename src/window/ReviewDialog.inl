// The popup that writes a mistake down: a box to type in and quick tags. Shared by the in-game menu, where it also
// opens on its own over a replay, and the Ascend app. True when it has just closed.

bool reviewDialog(MenuInteraction& menu, const Theme& theme, HeadingFont headings, ascend::review::Desk& desk, unsigned events)
{
    namespace rv = ascend::review;
    auto& popup = desk.popup;
    if (!popup.open) return false;
    const auto display = ImGui::GetIO().DisplaySize;
    const char* name = "Mark Mistake##review";
    ImGui::OpenPopup(name);
    ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(820.f, display.x - 32.f), 0.f}, ImGuiCond_Always);
    const auto id = ImGui::GetID(name);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, {.02f, .03f, .06f, popup.standalone ? .25f : .66f});
    const bool shown = ImGui::BeginPopupModal(name, nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor();
    if (!shown) return false;
    ImGui::SetWindowFontScale(1.1f);
    const bool outside = clickedOutsideDialog();
    const int frame = popup.frames++;
    const bool first = frame == 0;
    if (frame < 2) ImGui::GetIO().ClearInputCharacters(); // The key that opened it must not be the first letter.
    if (first) menu.sound = training::MenuSound::open;
    menu.openPopup(id, 0);
    menu.popupControls = true;
    auto& draw = *ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x, line = ImGui::GetFontSize();

    // When it happened, and the score then.
    const auto top = ImGui::GetCursorScreenPos();
    menuHeading(popup.editing ? "Edit Note" : "What went wrong?", 26.f / line, theme.text, 34.f, headings);
    {
        const auto& note = popup.note;
        const auto time = rv::clockText(note), blue = std::to_string(note.blue), orange = std::to_string(note.orange);
        constexpr float tall = 30.f, box = 30.f;
        const float middle = time.empty() ? 0.f : ImGui::CalcTextSize(time.c_str()).x + 24.f;
        float x = top.x + width - middle - 2.f * box;
        const auto put = [&](float wide, ImU32 fill, const std::string& text) {
            draw.AddRectFilled({x, top.y}, {x + wide, top.y + tall}, fill, 2.f);
            draw.AddText({x + (wide - ImGui::CalcTextSize(text.c_str()).x) * .5f, top.y + (tall - line) * .5f}, IM_COL32_WHITE, text.c_str());
            x += wide;
        };
        put(box, IM_COL32(37, 99, 196, 255), blue);
        if (middle > 0.f) put(middle, IM_COL32(14, 17, 24, 255), time);
        put(box, IM_COL32(196, 98, 28, 255), orange);
    }

    // Typing comes first: a tag saves straight away, along with whatever is in the box.
    if (frame < 3 && !menu.controller()) ImGui::SetKeyboardFocusHere(); // A window still taking its size lets go of it.
    auto& blink = ImGui::GetIO().ConfigInputTextCursorBlink;
    const bool blinked = std::exchange(blink, false);
    const bool entered = wrappedInput("##review_words", popup.words, {-1.f, line * 2.f + 24.f},
        popup.editing ? "Type a note" : "Type what happened, pick a tag, or both");
    blink = blinked;

    const auto words = rv::trimmed(popup.words.text);
    bool done = false;
    const auto keep = [&](const std::string& tag) {
        auto& note = popup.note;
        note.tag = tag;
        note.text = rv::trimmed(popup.words.text);
        std::erase(note.text, '\0');
        bool saved = false;
        if (popup.editing) saved = desk.book.change(note.id, note.tag, note.text);
        else {
            note.author = desk.coach ? "Coach" : "";
            if (note.id.empty()) note.id = rv::newId();
            saved = desk.book.add(note);
        }
        popup.failed = !saved;
        menu.sound = training::MenuSound::accept;
        if (!saved) return;
        desk.selected = note.id;
        done = true;
    };

    auto names = [] {
        std::vector<std::string> all;
        for (const auto& tag : rv::tags()) all.push_back(tag.name);
        return all;
    }();
    for (auto& own : desk.book.custom()) names.push_back(std::move(own));
    if (popup.editing && !popup.note.tag.empty() && popup.note.tag != rv::goodTag && std::ranges::find(names, popup.note.tag) == names.end())
        names.push_back(popup.note.tag);
    names.emplace_back(rv::goodTag);
    const int columns = width >= 640.f ? 4 : 3;
    constexpr float gap = 8.f, tall = 38.f;
    const float cell = std::floor((width - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
    const auto rows = static_cast<float>((names.size() + static_cast<std::size_t>(columns) - 1) / static_cast<std::size_t>(columns));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.f, 0.f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.f, 0.f, 0.f, 0.f});
    // Only a player with many tags of their own ever has to scroll.
    ImGui::BeginChild("##review_tags", {width, std::min(rows * (tall + gap), std::max(160.f, display.y - 330.f))}, false);
    const float scrolled = menu.scroll(true);
    if (first) menu.focusPopup(names.front().c_str());
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i % static_cast<std::size_t>(columns)) ImGui::SameLine();
        const bool on = popup.editing && popup.note.tag == names[i];
        if (on) pushPrimary(theme, theme.selection);
        const bool pressed = menu.button(names[i].c_str(), {cell, tall});
        if (on) ImGui::PopStyleColor(4);
        if (!pressed || outside) continue;
        if (popup.editing) popup.note.tag = on ? std::string{} : names[i];
        else keep(names[i]);
    }
    menu.anchorScrolledFocus(scrolled, true);
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    if (popup.failed) ImGui::TextColored({1.f, .48f, .42f, 1.f}, "Couldn't save this. Check that the disk isn't full.");

    // Who is writing, on the left. An older note keeps its author.
    const float footer = ImGui::GetCursorPosY(), left = ImGui::GetCursorPosX();
    constexpr float height = 38.f;
    if (!popup.editing) {
        for (const bool coach : {false, true}) {
            if (coach) ImGui::SameLine(0.f, 0.f);
            const bool on = desk.coach == coach;
            if (on) pushPrimary(theme, theme.selection);
            if (menu.button(coach ? "Coach##author" : "Me##author", {74.f, height})) desk.coach = coach;
            if (on) ImGui::PopStyleColor(4);
        }
    }
    const bool canSave = popup.editing ? !words.empty() || !popup.note.tag.empty() : !words.empty();
    constexpr float cancelWide = 112.f, tagWide = 178.f, saveWide = 112.f;
    ImGui::SetCursorPos({left + width - cancelWide - tagWide - saveWide - 2.f * gap, footer});
    const bool cancel = menu.actionButton("Cancel", "##review_cancel", {cancelWide, height}, 12, training::MenuSound::back, false)
        || menu.input(training::menuBack) || (events & training::menuBack);
    const auto dimmed = [](bool on, const auto& contents) {
        if (!on) {
            ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, .5f);
        }
        const bool pressed = contents();
        if (!on) {
            ImGui::PopStyleVar();
            ImGui::PopItemFlag();
        }
        return pressed && on;
    };
    ImGui::SetCursorPos({left + width - tagWide - saveWide - gap, footer});
    // A tag is a few words. Anything longer is a note.
    const bool asTag = dimmed(!words.empty() && words.size() <= 28 && words.find('\n') == std::string::npos,
        [&] { return menu.button("Save as New Tag", {tagWide, height}); });
    ImGui::SetCursorPos({left + width - saveWide, footer});
    const bool save = dimmed(canSave, [&] {
        pushPrimary(theme, theme.selection);
        const bool pressed = menu.actionButton("Save", "##review_save", {saveWide, height}, 14, training::MenuSound::accept, canSave, 0.f, training::menuPlay);
        ImGui::PopStyleColor(4);
        return pressed;
    }) || (canSave && (entered || (events & training::menuEnter)));

    if (!done && !first) {
        if (cancel || outside) {
            menu.sound = training::MenuSound::back;
            done = true;
        } else if (asTag) {
            const auto tag = desk.book.tagFor(words);
            popup.words.text.clear();
            keep(tag);
            if (popup.failed) popup.words.text = words;
        } else if (save) keep(popup.note.tag);
    }
    if (done) {
        popup.open = false;
        ImGui::CloseCurrentPopup();
        menu.dismissPopup = true;
    }
    menu.popupControls = false;
    ImGui::EndPopup();
    return done;
}
