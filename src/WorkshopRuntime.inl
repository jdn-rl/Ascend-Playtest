// Workshop maps in the game: loading one, knowing the game is on one, and leaving it. Included by AscendTraining.cpp.

namespace {
std::string plainText(const std::filesystem::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

// BakkesMod's console takes plain letters, so a folder with others in it goes by its short Windows name.
std::string consolePath(const std::filesystem::path& package)
{
    const auto whole = plainText(package);
    if (std::ranges::all_of(whole, [](unsigned char c) { return c < 128; })) return whole;
    wchar_t folder[MAX_PATH]{};
    const DWORD length = GetShortPathNameW(package.parent_path().c_str(), folder, MAX_PATH);
    return length && length < MAX_PATH ? plainText(std::filesystem::path(folder) / package.filename()) : whole;
}
} // namespace

void AscendTraining::StartWorkshopMaps()
{
    wchar_t program[MAX_PATH]{}; // ...\rocketleague\Binaries\Win64\RocketLeague.exe
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    const auto game = std::filesystem::path(program).parent_path().parent_path().parent_path();
    const auto folder = settingsPath_.parent_path() / "AscendWorkshop";
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    workshopMaps_ = std::make_shared<ascend::workshop::Service>(folder,
        std::vector<std::filesystem::path>{game / "TAGame" / "CookedPCConsole" / "mods"});
}

bool AscendTraining::OnWorkshopMap() const
{
    return workshop_.has_value() && InPractice();
}

bool AscendTraining::LaunchWorkshop(const std::string& id, bool warmup)
{
    const auto maps = workshopMaps_ ? workshopMaps_->snapshot() : nullptr;
    const auto* map = maps ? maps->onDisk(id) : nullptr;
    if (!map) {
        progress_.message = "That map is no longer installed.";
        return false;
    }
    if (InOnlineMatch()) {
        progress_.message = "Leave the online match before playing a map.";
        return false;
    }
    if (OnWorkshopMap() && !workshop_->leaving && workshop_->id == id) { // Already there.
        progress_.message = "";
        ResumeFreePlay();
        return true;
    }
    StopDefense();
    botMatch_.reset();
    Stop("Loading the map...");
    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    launchWorkshop_ = WorkshopLaunch{id, map->name, map->package, warmup, server ? server.memory_address : 0};
    launchDeadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    return true;
}

void AscendTraining::WorkshopLaunchFailed(const char* message)
{
    const bool warmup = launchWorkshop_ && launchWorkshop_->warmup;
    if (launchWorkshop_ && !warmup) gameWrapper->Toast("Workshop", message);
    launchWorkshop_.reset();
    progress_.message = message;
    cvarManager->log(std::string("Ascend Workshop: ") + message);
    if (warmup) SkipWarmupBlock(message);
}

// A warmup never waits on a map that will not load: it goes on to the next block, or ends.
void AscendTraining::SkipWarmupBlock(const char* message)
{
    if (!warmup_.active) return;
    announcement_.dismiss();
    warmup_.remaining = 0.f;
    gameWrapper->Toast("Warmup", message);
    if (warmup_.index + 1 < warmup_.queue.size() && !InOnlineMatch()) {
        warmup_.awaitingSummary = true;
        Queue(Action::advanceWarmup);
    } else warmup_.active = warmup_.awaitingSummary = false;
}

void AscendTraining::UpdateWorkshopLaunch(std::chrono::steady_clock::time_point now)
{
    auto& launch = *launchWorkshop_;
    if (InOnlineMatch() || now >= launchDeadline_) {
        WorkshopLaunchFailed("The map did not load. Press Play to try again.");
        return;
    }
    if (gameWrapper->IsInReplay() && !launch.issued) {
        if (!savedReplay_) ForceSkipActiveReplay();
        else if (!std::exchange(launch.leftReplay, true)) LoadFreePlay(); // BakkesMod won't leave a saved replay by itself.
        return;
    }
    const auto load = [&] {
        cvarManager->executeCommand("load_workshop \"" + consolePath(launch.package) + "\"", false);
        launch.retryAt = now + std::chrono::seconds(10);
    };
    if (!launch.issued) {
        if (launch.leftReplay && !InPractice()) return;
        std::error_code error;
        if (!std::filesystem::is_regular_file(launch.package, error)) {
            WorkshopLaunchFailed("That map is no longer installed.");
            return;
        }
        launch.issued = true;
        load();
        return;
    }
    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    if (!server) {
        launch.from = 0; // The old game is gone, so the next one is the map even at the same address.
        launch.readyAt = {};
        return;
    }
    if (server.memory_address == launch.from) {
        // The game sometimes drops a map load and stays in the Free Play it was in.
        if (now >= launch.retryAt) load();
        return;
    }
    if (launch.readyAt == std::chrono::steady_clock::time_point{}) launch.readyAt = now;
    // A map with a scene of its own can take a moment to hand over the car.
    if (!gameWrapper->GetLocalCar() && now - launch.readyAt < std::chrono::seconds(8)) return;
    const auto file = plainText(launch.package.stem()), current = gameWrapper->GetCurrentMap();
    if (_stricmp(file.c_str(), current.c_str()) != 0 && now - launch.readyAt < std::chrono::seconds(4)) return;
    workshop_ = WorkshopRuntime{launch.id, launch.name, launch.package, current, server.memory_address};
    cvarManager->log("Ascend Workshop: playing " + launch.name + " (" + current + ")");
    progress_.message = "";
    dailyActive_ = false;
    if (!launch.warmup) {
        warmup_.active = false;
        std::lock_guard lock(uiMutex_);
        settings_.workshopMap = launch.id;
    }
    launchWorkshop_.reset();
}

// Knows when the map has been left, whoever left it. A map may also restart itself, which stays on it.
void AscendTraining::UpdateWorkshop(std::chrono::steady_clock::time_point now)
{
    if (!workshop_) return;
    auto& map = *workshop_;
    if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) { workshop_.reset(); return; }
    if (gameWrapper->IsInReplay()) return; // A goal's replay on the map.
    auto server = InPractice() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    if (!server) { map.server = 0; return; }
    if (server.memory_address == map.server) {
        if (map.leaving && now >= map.leaveRetryAt) LoadFreePlay(map.leaveTo, map.leaveKeepsSelection);
        return;
    }
    if (map.leaving || _stricmp(gameWrapper->GetCurrentMap().c_str(), map.map.c_str()) != 0) workshop_.reset();
    else map.server = server.memory_address;
}

// Ascend's own modes need a normal arena, so starting one from a workshop map loads that first and then starts it.
bool AscendTraining::LeaveWorkshopFor(Action action, std::chrono::steady_clock::time_point now)
{
    if (!OnWorkshopMap()) return false;
    leavingWorkshop_ = {action, now + std::chrono::seconds(60)};
    progress_.message = "Loading Free Play...";
    if (!workshop_->leaving) LoadFreePlay();
    return true;
}

// True while the arena is still loading. Hands the held start back once it can go.
bool AscendTraining::UpdateLeavingWorkshop(std::optional<Action>& request, std::chrono::steady_clock::time_point now)
{
    if (!leavingWorkshop_) return false;
    if (InOnlineMatch() || now >= leavingWorkshop_->second) {
        leavingWorkshop_.reset();
        progress_.message = "Free Play did not load. Press Play to try again.";
        return false;
    }
    if (request && *request != Action::resume && *request != Action::retry) leavingWorkshop_->first = *request; // Something else was picked meanwhile.
    auto server = InPractice() && !OnWorkshopMap() ? gameWrapper->GetGameEventAsServer() : ServerWrapper{0};
    if (!server || !server.GetBall() || !gameWrapper->GetLocalCar()) {
        request.reset();
        return true;
    }
    request = leavingWorkshop_->first;
    leavingWorkshop_.reset();
    return false;
}

void AscendTraining::FinishWorkshopBlock(int volume)
{
    const auto& block = warmup_.queue[warmup_.index];
    const bool hasNext = warmup_.index + 1 < warmup_.queue.size();
    training::RunSummary s;
    s.iconKind = training::workshopGlyph;
    s.modeLabel = "Workshop";
    s.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size());
    s.headlineLabel = "Time played";
    s.elapsedSeconds = std::clamp(block.minutes * 60. - warmup_.remaining, 0., block.minutes * 60.);
    s.headlineValue = clockText(s.elapsedSeconds);
    if (workshop_) s.headlineDetail = "on " + workshop_->name;
    s.isWarmupBlock = true;
    s.warmupHasNext = hasNext;
    if (hasNext) s.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
    training::playMenuSound(training::MenuSound::accept, volume);
    progress_.message = hasNext ? "Warmup block complete!" : "Warmup complete!";
    warmup_.awaitingSummary = true;
    warmup_.pendingCleanup = true; // The summary can add minutes, so nothing is put away yet.
    progress_.lastSummary = std::move(s);
    progress_.summaryReady = true;
    if (!menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}
