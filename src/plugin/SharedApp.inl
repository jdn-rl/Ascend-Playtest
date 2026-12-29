// What the game shares with the Ascend app: the menu's look, and a replay to open. Included by AscendTraining.cpp.

ascend::MenuLook AscendTraining::LookOf(const Settings& settings)
{
    return {settings.accent, settings.customAccent, settings.savedCustomColors, settings.christmasTheme,
            settings.menuAnimations, settings.menuVolume};
}

void AscendTraining::ShareMenuLook()
{
    const auto folder = ascend::sharedFolder();
    if (folder.empty()) return;
    sharedMenu_ = ascend::SharedMenu{folder / "menu.txt"};
    sharedLook_ = LookOf(settings_);
    // The app may have changed it while the game was closed.
    const bool complete = sharedMenu_.complete();
    if (const auto look = sharedMenu_.changed(sharedLook_)) UseMenuLook(*look);
    if (!complete) sharedMenu_.write(sharedLook_);
}

void AscendTraining::UseMenuLook(const ascend::MenuLook& look)
{
    sharedLook_ = look;
    std::lock_guard lock(uiMutex_);
    settings_.accent = look.accent;
    settings_.customAccent = look.custom;
    settings_.savedCustomColors = look.saved;
    settings_.christmasTheme = look.christmas;
    settings_.menuAnimations = look.animations;
    settings_.menuVolume = look.volume;
}

// Once a second. A change made in the game goes out first, so the other side can't put the old one back.
void AscendTraining::TickSharedApp(const Settings& settings, std::chrono::steady_clock::time_point now)
{
    if (now < nextSharedRead_) return;
    nextSharedRead_ = now + std::chrono::seconds(1);
    if (const auto look = LookOf(settings); look != sharedLook_ && sharedMenu_.write(look)) sharedLook_ = look;
    if (const auto look = sharedMenu_.changed(sharedLook_)) UseMenuLook(*look);

    // A replay can't open until the game has loaded its main menu and settled.
    const auto map = gameWrapper->GetCurrentMap();
    const bool atMenu = _strnicmp(map.c_str(), "menu", 4) == 0;
    if (!atMenu && !gameWrapper->IsInFreeplay() && !gameWrapper->IsInReplay() && !gameWrapper->IsInCustomTraining()) {
        menuReadySince_ = {};
        return;
    }
    if (menuReadySince_ == std::chrono::steady_clock::time_point{}) menuReadySince_ = now;
    if (now - menuReadySince_ < std::chrono::seconds(3) || InOnlineMatch()) return;
    const auto folder = ascend::sharedFolder();
    if (folder.empty()) return;
    if (const auto request = ascend::takeWatchRequest(folder / "watch.txt"))
        PlayReplayFile(request->file, request->seconds, request->player);
}
