// Ascend Freeplay in the game. Included by AscendTraining.cpp.

bool AscendTraining::StartFreeplay(const Settings& settings, int warmupMinutes)
{
    auto server = gameWrapper->GetGameEventAsServer();
    auto ball = server ? server.GetBall() : BallWrapper{0};
    auto car = gameWrapper->GetLocalCar();
    if (!InPractice() || !ball || !car || car.GetbReplayActor() || ball.GetbReplayActor()
        || !server.GetbRoundActive() || !CanDrawGameplay()) {
        progress_.message = "Wait for the next playable round to start Freeplay.";
        return false;
    }
    std::array<training::freeplay::Goal, 2> faces{};
    auto options = settings.freeplayOptions;
    const auto layout = targetGoal(server, 1.f);
    if (layout) {
        faces = {{{layout->target.x, layout->target.y}, {layout->opposite.x, layout->opposite.y}}};
    } else {
        options.barrier = training::Difficulty::fullGoal;
    }
    const bool reset = (warmupMinutes && warmupResetServer_ == server.memory_address)
        || (defense_ && defense_->server == server.memory_address)
        || (progress_.playlist.phase() != training::Phase::idle && serverAddress_ == server.memory_address);
    StopDefense();
    Stop("");
    if (reset) server.PlayerResetTraining();
    nativeGoalServer_ = 0;
    freeplay_.emplace(FreeplayRuntime{
        training::freeplay::Session{options, faces, std::random_device{}(), warmupMinutes},
        server.memory_address, 0, layout.has_value()});
    freeplay_->nativeGameSpeed = server.GetGameSpeed();
    const float speed = static_cast<float>(settings.freeplaySpeedPercent) / 100.f;
    // BakkesMod reapplies this value when resetting a Freeplay round.
    if (auto setting = cvarManager->getCvar("sv_soccar_gamespeed"); setting && std::abs(setting.getFloatValue() - speed) > .0001f) {
        freeplay_->nativeGameSpeedSetting = setting.getStringValue();
        setting.setValue(speed);
    }
    server.SetGameSpeed(speed);
    progress_.applied = settings;
    progress_.goals = 0;
    progress_.summaryReady = false;
    return true;
}

void AscendTraining::StopFreeplay()
{
    if (!freeplay_) return;
    dx11Barrier_.clear();
    if (freeplay_->nativeGameSpeedSetting) {
        auto setting = cvarManager->getCvar("sv_soccar_gamespeed");
        const float appliedSpeed = static_cast<float>(progress_.applied.freeplaySpeedPercent) / 100.f;
        if (setting && std::abs(setting.getFloatValue() - appliedSpeed) <= .0001f)
            setting.setValue(*freeplay_->nativeGameSpeedSetting);
    }
    if (InPractice()) {
        auto server = gameWrapper->GetGameEventAsServer();
        if (server && server.memory_address == freeplay_->server)
            server.SetGameSpeed(freeplay_->nativeGameSpeed);
    }
    freeplay_.reset();
}

bool AscendTraining::FreeplayContextValid() const
{
    if (!freeplay_ || InOnlineMatch() || gameWrapper->IsInCustomTraining()) return false;
    auto server = gameWrapper->GetGameEventAsServer();
    const bool owned = server && server.memory_address == freeplay_->server;
    if (owned && (gameWrapper->IsInFreeplay() || (freeplay_->session.goalPending() && gameWrapper->IsInGame())))
        return true;
    return freeplay_->session.goalPending() && (gameWrapper->IsInReplay()
        || (gameWrapper->IsInGame() && (!server || !server.GetBall() || server.GetBall().GetbReplayActor())));
}

bool AscendTraining::FreeplayPlayable() const
{
    if (!freeplay_ || freeplay_->session.goalPending() || menuOpen_ || !CanDrawGameplay()) return false;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != freeplay_->server || !server.GetbRoundActive()) return false;
    auto car = gameWrapper->GetLocalCar();
    auto ball = server.GetBall();
    return car && ball && !car.GetbReplayActor() && !ball.GetbReplayActor();
}

void AscendTraining::UpdateFreeplay(float delta, int volume)
{
    training::perf::Scope profile("UpdateFreeplay");
    auto& runtime = *freeplay_;
    auto& session = runtime.session;
    if (session.takeKnock()) training::playMenuSound(training::MenuSound::targetKnock, volume);
    const bool goalPending = session.goalPending();
    if (goalPending) session.advance(delta, !GamePaused());
    if (warmup_.active) warmup_.remaining = static_cast<float>(session.remaining());
    if (session.timed()) TickCountdown(static_cast<float>(session.remaining()), volume);
    if (session.timed() && !runtime.warnedEnd && session.remaining() <= (warmup_.active ? 10. : 20.)) {
        runtime.warnedEnd = true;
        training::playMenuSound(training::MenuSound::warmupWarn, volume);
    }
    auto server = gameWrapper->GetGameEventAsServer();
    if (!InPractice() || !server || server.memory_address != runtime.server) {
        session.resetBallSample();
        runtime.interruptedRound = true;
        return;
    }
    auto ball = server.GetBall();
    auto car = gameWrapper->GetLocalCar();
    if (!ball || !car || ball.GetbReplayActor() || car.GetbReplayActor() || !server.GetbRoundActive()) {
        if (session.goalPending()) runtime.interruptedRound = true;
        session.resetBallSample();
        return;
    }
    if (!CanDrawGameplay() || menuOpen_) {
        session.resetBallSample();
        return;
    }
    const float speed = static_cast<float>(progress_.applied.freeplaySpeedPercent) / 100.f;
    if (std::abs(server.GetGameSpeed() - speed) > .0001f) server.SetGameSpeed(speed);
    const auto position = fromGame(ball.GetLocation());
    const auto velocity = fromGame(ball.GetVelocity());
    const float reported = BallRadius(ball);
    const float radius = std::isfinite(reported) && reported > 0.f ? reported : training::standardRadius;
    if (session.goalPending()) {
        const bool kickoff = training::atFreePlayKickoff(position, velocity, radius);
        if (!runtime.roundStarted && !(kickoff && runtime.interruptedRound)
            && !training::resetToKickoff(runtime.lastPosition, position, velocity, radius)) return;
        session.resumeAfterGoal();
        nativeGoalServer_ = 0;
        runtime.roundStarted = runtime.interruptedRound = false;
    }
    if (runtime.ball != ball.memory_address) session.resetBallSample();
    runtime.ball = ball.memory_address;
    runtime.lastPosition = position;
    if (!goalPending) session.advance(delta, true); // Not reached while paused: CanDrawGameplay above.
    if (session.expired()) {
        if (BallAtShotFloor(ball, radius)) {
            FinishFreeplay(volume);
            return;
        }
        runtime.finalFlight = true;
    }
    if (const auto rebound = session.sampleBall(position, velocity, radius, delta)) {
        MarkFreeplayBarrier(rebound->location.y, training::blockedBlockerIndex);
        ball.SetLocation(toGame(rebound->location));
        ball.SetVelocity(toGame(rebound->velocity));
    }
}

void AscendTraining::MarkFreeplayBarrier(float fieldY, int color)
{
    if (!freeplay_->session.hasBarriers() && !freeplay_->session.hasTargets()) return;
    const auto& faces = freeplay_->session.goalFaces();
    const int face = std::abs(fieldY - faces[0].planeY) <= std::abs(fieldY - faces[1].planeY) ? 0 : 1;
    freeplay_->barrierFeedbackUntil[face] = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    freeplay_->barrierFeedbackColor[face] = color;
}

void AscendTraining::FinishFreeplay(int volume)
{
    training::RunSummary summary;
    summary.iconKind = training::freeplay::glyph;
    summary.modeLabel = "Freeplay";
    summary.goals = freeplay_->session.goals();
    summary.headlineLabel = "Goals scored";
    summary.headlineValue = goalCount(summary.goals);
    summary.elapsedSeconds = freeplay_->session.elapsed();
    summary.headlineDetail = "in " + clockText(summary.elapsedSeconds);
    summary.isWarmupBlock = warmup_.active;
    if (warmup_.active) {
        summary.tierLabel = "Warmup " + std::to_string(warmup_.index + 1) + " of " + std::to_string(warmup_.queue.size());
        summary.warmupHasNext = warmup_.index + 1 < warmup_.queue.size();
        if (summary.warmupHasNext) {
            summary.warmupNextTitle = warmupTargetName(warmup_.queue[warmup_.index + 1].target);
        }
        warmup_.awaitingSummary = true;
        warmup_.pendingCleanup = true;
        progress_.message = summary.warmupHasNext ? "Warmup block complete!" : "Freeplay complete.";
    } else {
        Stop("Freeplay complete.");
    }
    progress_.lastSummary = std::move(summary);
    progress_.summaryReady = true;
    training::playMenuSound(training::MenuSound::accept, volume);
    if (!menuOpen_) {
        SuppressMenuBinds();
        cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}

void AscendTraining::SilenceNativeGoalSpeed(bool active)
{
    constexpr std::array names{"sv_freeplay_goalspeed", "sv_soccar_goalspeed"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        auto& saved = nativeGoalSpeedSettings_[i];
        if (active == saved.has_value()) continue;
        auto setting = cvarManager->getCvar(names[i]);
        if (setting.IsNull()) continue;
        if (active) {
            saved = setting.getStringValue();
            setting.setValue(0);
        } else {
            if (setting.getStringValue() == "0") setting.setValue(*saved);
            saved.reset();
        }
    }
}

void AscendTraining::ReadFreeplayArenas()
{
    auto catalog = gameWrapper->GetMapListWrapper();
    if (!catalog) return;
    auto maps = catalog.GetSortedMaps();
    if (maps.IsNull()) return;

    // The native catalog does not expose geometry. Filter known alternate layouts by
    // package ID so seasonal, weather and cosmetic Soccar variants stay in the list.
    constexpr std::array alternateLayouts{
        "arc_p", "neotokyo_p", "wasteland_p", "wasteland_night_p",
        "shattershot_p", "throwbackstadium_p", "throwbackhockey_p"
    };
    auto arenas = std::make_shared<std::vector<FreeplayArena>>();
    for (auto map : maps) {
        if (!map) continue;
        auto id = map.GetName();
        auto name = map.GetLocalizedName();
        if (id.empty() || name.empty() || std::ranges::any_of(*arenas, [&](const auto& row) {
                return _stricmp(row.id.c_str(), id.c_str()) == 0;
            })) continue;
        auto variant = map.GetLocalizedVariantName();
        if (!variant.empty()) {
            const auto qualifier = variant.front() == '(' ? variant : "(" + variant + ")";
            const bool alreadyNamed = name.size() >= qualifier.size()
                && _stricmp(name.c_str() + name.size() - qualifier.size(), qualifier.c_str()) == 0;
            if (!alreadyNamed && _stricmp(variant.c_str(), name.c_str()) != 0) name += " " + qualifier;
        }
        const bool alternateFamily = _strnicmp(id.c_str(), "labs_", 5) == 0
            || _strnicmp(id.c_str(), "hoops", 5) == 0 || _strnicmp(id.c_str(), "ko_", 3) == 0;
        const bool isRegular = !alternateFamily && std::ranges::none_of(alternateLayouts, [&](const char* package) {
            return _stricmp(id.c_str(), package) == 0;
        });
        arenas->push_back({std::move(id), std::move(name), isRegular});
    }
    // The game leaves the Knockout maps out of its Free Play list, but installs them and loads them when asked.
    if (!arenas->empty()) {
        wchar_t program[MAX_PATH]{};
        if (const auto length = GetModuleFileNameW(nullptr, program, MAX_PATH); length > 0 && length < MAX_PATH) {
            // Binaries/Win64/RocketLeague.exe, beside TAGame.
            const auto cooked = std::filesystem::path(program).parent_path().parent_path().parent_path() / "TAGame" / "CookedPCConsole";
            for (const auto& [id, name] : {std::pair{"KO_Calavera_P", "Calavera"}, {"KO_Carbon_P", "Carbon"}, {"KO_Quadron_P", "Quadron"}}) {
                std::error_code error;
                if (std::filesystem::exists(cooked / (std::string(id) + ".upk"), error)
                    && std::ranges::none_of(*arenas, [&](const auto& row) { return _stricmp(row.id.c_str(), id) == 0; }))
                    arenas->push_back({id, name, false, true});
            }
        }
    }
    if (!arenas->empty()) {
        // The Ascend app shows the same names, and can't ask the game for them.
        std::string names, before;
        for (const auto& arena : *arenas) names += arena.id + '\t' + arena.name + '\n';
        const auto file = settingsPath_.parent_path() / "Ascend-arenas.txt";
        if (std::ifstream in(file, std::ios::binary); in) before.assign(std::istreambuf_iterator<char>(in), {});
        if (names != before && !settingsPath_.empty()) std::ofstream(file, std::ios::binary | std::ios::trunc) << names;
        std::lock_guard lock(uiMutex_);
        freeplayArenas_ = std::move(arenas);
    }
}

void AscendTraining::LoadFreePlay(const std::string& arena, bool keepSelection)
{
    if (workshop_) {
        workshop_->leaving = true;
        workshop_->leaveTo = arena;
        workshop_->leaveKeepsSelection = keepSelection;
        workshop_->leaveRetryAt = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    }
    auto trainingMenu = gameWrapper->GetGfxTrainingData();
    const auto map = !arena.empty() ? arena : trainingMenu ? trainingMenu.GetSelectedFreeplayMap() : std::string{};
    const bool plain = std::ranges::all_of(map, [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
    if (savedReplay_) {
        // BakkesMod takes the replay viewer for an online game and refuses to leave it.
        gameWrapper->ExecuteUnrealCommand("start " + (map.empty() || !plain ? std::string{"Stadium_P"} : map)
                                          + "?Game=TAGame.GameInfo_Tutorial_TA?Freeplay?");
    } else if (trainingMenu && !keepSelection && !map.empty() && _strnicmp(map.c_str(), "ko_", 3) != 0) { // The game's menu refuses Knockout maps.
        trainingMenu.PlayFreeplayMap(map);
    } else if (!map.empty() && plain) {
        cvarManager->executeCommand("load_freeplay " + map, false);
    } else {
        cvarManager->executeCommand("load_freeplay", false);
    }
}

bool AscendTraining::ResumeFreePlay()
{
    if (!gameWrapper->IsPaused()) return true;
    if (pausedBeforeMenu_ && InPractice()) nativePauseMenu_.unpausing(TopNativeMenu());
    const auto now = std::chrono::steady_clock::now();
    if (now >= nextUnpause_) {
        nextUnpause_ = now + std::chrono::milliseconds(250);

        auto server = gameWrapper->GetGameEventAsServer();
        auto controller = gameWrapper->GetPlayerController();
        if (server && controller) {
            pluginUnpausing_ = true;
            server.SetPaused(controller, 0);
            if (gameWrapper->IsPaused()) gameWrapper->ExecuteUnrealCommand("Pause");
            pluginUnpausing_ = false;
        }
    }
    return !gameWrapper->IsPaused();
}
