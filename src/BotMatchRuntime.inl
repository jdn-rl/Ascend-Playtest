// Bot Matches: the game runs its own offline match and Ascend drives the bots. Included by Defense.cpp.

namespace {
// What the SSL bot reads of a car beyond its physics. The game keeps no dodge clock or direction that the SDK can
// read, so they are followed from the jump and dodge parts as they switch on.
template <class Seat>
void reportCar(CarWrapper& car, const training::neural_bot::Car& seen, int frame, Seat& seat)
{
    namespace qm = training::question_mark;
    auto jump = car.GetJumpComponent();
    auto dodge = car.GetDodgeComponent();
    auto second = car.GetDoubleJumpComponent();
    const bool jumping = jump && jump.GetbActive(), dodging = dodge && dodge.GetbActive(), doubling = second && second.GetbActive();
    const bool grounded = seen.onGround && !jumping && !dodging;
    auto& report = seat.reported;
    const auto input = car.GetInput();
    if (grounded) {
        seat.dodged = seat.doubled = false;
        seat.jumpEnd = -1;
    }
    if (seat.jumping && !jumping) seat.jumpEnd = frame;
    seat.jumping = jumping;
    if (dodging && !seat.dodged) {
        seat.dodged = true;
        seat.dodgeStart = frame;
        const float length = std::hypot(input.DodgeForward, input.DodgeStrafe);
        report.dodgeForward = length > .01f ? input.DodgeForward / length : 0.f;
        report.dodgeRight = length > .01f ? input.DodgeStrafe / length : 0.f;
    }
    if (!seat.dodged && (doubling || car.GetbDoubleJumped())) seat.doubled = true;
    if (!seat.dodged) report.dodgeForward = report.dodgeRight = 0.f;

    report.team = car.GetTeamNum2() == 1 ? 1 : 0;
    report.physics = seen.physics;
    report.forward = seen.forward;
    report.up = seen.up;
    report.boost = seen.boost * 100.f;
    report.demoLeft = -1.f;
    seat.demoStart = -1;
    report.supersonic = car.GetbSuperSonic() != 0;
    report.hasJumped = car.GetbJumped() != 0;
    report.hasDoubleJumped = seat.doubled;
    report.hasDodged = seat.dodged;
    report.dodgeElapsed = seat.dodged ? static_cast<float>(frame - seat.dodgeStart) / 120.f : 0.f;
    float timeLeft = -1.f;
    if (report.hasJumped && !grounded && !seat.dodged && !seat.doubled) {
        if (jumping) timeLeft = 1.25f;
        else if (seat.jumpEnd >= 0) timeLeft = 1.25f - static_cast<float>(frame - seat.jumpEnd) / 120.f;
    }
    report.dodgeTimeout = timeLeft > 0.f ? timeLeft : -1.f;
    report.airState = jumping ? qm::jumping : dodging ? qm::dodging : doubling ? qm::doubleJumping
        : seen.onGround ? qm::onGround : qm::inAir;
    const auto extent = car.GetLocalCollisionExtent(); // Half of each side.
    const auto offset = car.GetLocalCollisionOffset();
    report.hitbox = {extent.X * 2.f, extent.Y * 2.f, extent.Z * 2.f};
    report.hitboxOffset = {offset.X, offset.Y, offset.Z};
    report.lastInput = {input.Throttle, input.Steer, input.Pitch, input.Yaw, input.Roll, input.Jump != 0,
                        input.HoldingBoost != 0 || input.ActivateBoost != 0, input.Handbrake != 0};
    report.isBot = seat.bot;
}
}

void AscendTraining::RequestBotMatch(const Settings& settings)
{
    namespace match = training::bot_match;
    auto map = settings.botMatchArena;
    if (map.size() > 3 && _strnicmp(map.c_str(), "ko_", 3) == 0) map = "Stadium_P"; // Nothing to score in there.
    if (settings.botMatchRandomFavorite && freeplayArenas_) {
        std::vector<const FreeplayArena*> eligible;
        for (const auto& arena : *freeplayArenas_)
            if (arena.regular && std::ranges::find(settings.favoriteArenas, arena.id) != settings.favoriteArenas.end())
                eligible.push_back(&arena);
        if (eligible.empty()) {
            progress_.message = "Star a standard map to use Random Favorite.";
            return;
        }
        std::mt19937 generator{std::random_device{}()};
        map = eligible[std::uniform_int_distribution<std::size_t>{0, eligible.size() - 1}(generator)]->id;
    }
    const auto command = match::launchCommand(map, settings.botMatchSize);
    if (command.empty() || InOnlineMatch()) {
        progress_.message = "Bot Matches can't start here.";
        return;
    }
    if (!teamBotModel_.ready()) {
        progress_.message = "The match bots are missing. Reinstall Ascend.";
        return;
    }
    if (settings.botMatchRank == match::topRank && !questionRuntime_.ready()
        && !questionRuntime_.load(gameWrapper->GetDataFolder() / "bots" / "question")) {
        progress_.message = "The SSL bot is missing. Reinstall Ascend.";
        return;
    }
    StopDefense();
    Stop("Preparing the match...");
    StopFreeplay();
    botMatch_.emplace();
    auto& session = *botMatch_;
    session.pilots[1].stagger(training::question_mark::interval / 2);
    session.map = map;
    session.rank = settings.botMatchRank;
    session.teamSize = std::clamp(settings.botMatchSize, 1, 3);
    session.seed = std::random_device{}();
    session.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    auto before = gameWrapper->GetGameEventAsServer();
    session.leaving = before ? before.memory_address : 0;
    progress_.applied = settings;
    cvarManager->log("Bot match: " + command);
    gameWrapper->ExecuteUnrealCommand(command);
}

void AscendTraining::UpdateBotMatch()
{
    if (!botMatch_) return;
    auto& session = *botMatch_;
    const auto now = std::chrono::steady_clock::now();
    if (warmup_.awaitingSummary) {
        session.deadline = now + std::chrono::seconds(10);
        return;
    }
    if (InOnlineMatch() || gameWrapper->IsInCustomTraining()) {
        botMatch_.reset();
        warmup_.active = false;
        return;
    }
    auto server = gameWrapper->GetGameEventAsServer();
    const bool here = server && server.memory_address != session.leaving && !gameWrapper->IsInFreeplay()
        && _stricmp(gameWrapper->GetCurrentMap().c_str(), session.map.c_str()) == 0;
    if (!here) {
        session.joined = false;
        // After the final whistle the game moves on to a map of its own, with its own bots. Play the same match again.
        if (session.server && server && server.memory_address != session.server && !gameWrapper->IsInFreeplay()
            && !session.menuSeen) {
            cvarManager->log("Bot match: again");
            const auto again = progress_.applied;
            RequestBotMatch(again);
            return;
        }
        if (_strnicmp(gameWrapper->GetCurrentMap().c_str(), "MENU", 4) == 0) session.menuSeen = true;
        // Loading, or the player left.
        if (now < session.deadline) return;
        if (!session.server) {
            progress_.message = "The match did not start. Press Play to try again.";
            gameWrapper->Toast("Bot Match", progress_.message);
        }
        cvarManager->log(session.server ? "Bot match: left" : "Bot match: did not start");
        botMatch_.reset();
        warmup_.active = false;
        return;
    }
    session.deadline = now + std::chrono::seconds(10);
    // The game asks for a side first. Play means play, so the player joins Blue; the pause menu still changes sides.
    if (!session.joined && now >= session.nextJoin) {
        session.nextJoin = now + std::chrono::milliseconds(500);
        auto controller = gameWrapper->GetPlayerController();
        auto pri = controller ? controller.GetPRI() : PriWrapper{0};
        if (pri && pri.GetTeamNum2() <= 1) session.joined = true;
        else if (pri) controller.ChangeTeam(0);
    }
    if (session.server == server.memory_address) {
        auto teams = server.GetTeams();
        if (teams.Count() >= 2) {
            session.blueScore = teams.Get(0).GetScore();
            session.orangeScore = teams.Get(1).GetScore();
        }
        return;
    }
    session.server = server.memory_address;
    session.leaving = 0;
    session.live = false;
    session.joined = session.menuSeen = false;
    session.roster.clear();
    progress_.message = "";
    if (server.GetMaxTeamSize() != session.teamSize) server.SetMaxTeamSize(session.teamSize);
    if (!server.GetbFillWithAI()) server.SetbFillWithAI(1);
    gameWrapper->Toast("Bot Match", std::string(training::bot_match::sizeNames[session.teamSize - 1]) + ", "
        + training::bot_match::rangeText(session.rank));
}

// Reads every car once per physics frame. A demolished car leaves the field, so its last place is kept.
void AscendTraining::ReadBotMatch(ServerWrapper& server, BallWrapper& ball, int frame)
{
    auto& session = *botMatch_;
    auto& world = session.world;
    world.ball = toNeuralPhysics(ball.GetCurrentRBState());
    const bool live = server.GetbRoundActive() != 0;
    if (live && !session.live) {
        session.padRespawnFrames.fill(0);
        session.roster.clear();
        world.cars.clear();
        session.kickoff = true;
    }
    for (auto& player : world.cars) player.car.isDemoed = true;
    auto cars = server.GetCars();
    for (int i = 0; i < cars.Count(); ++i) {
        auto car = cars.Get(i);
        if (!car || car.GetbDeleteMe()) continue;
        auto pri = car.GetPRI();
        if (!pri) continue;
        auto known = std::ranges::find(session.roster, pri.memory_address, &BotMatchSession::Seat::pri);
        if (known == session.roster.end()) {
            BotMatchSession::Seat seat;
            seat.pri = pri.memory_address;
            seat.bot = pri.GetbBot() != 0;
            // The same bot keeps its strength for the whole match.
            auto mixed = session.seed ^ static_cast<std::uint32_t>(pri.memory_address >> 4);
            mixed = (mixed ^ (mixed >> 16)) * 0x45d9f3bu;
            const auto seed = (mixed ^ (mixed >> 16)) * 0x45d9f3bu;
            seat.level = training::bot_match::levelFor(session.rank, (seed >> 13) ^ seed);
            seat.driver.reset(seed + static_cast<std::uint32_t>(frame), static_cast<int>(session.roster.size()));
            session.roster.push_back(seat);
            world.cars.emplace_back();
            known = std::prev(session.roster.end());
        }
        auto& player = world.cars[known - session.roster.begin()];
        player.car = buildNeuralCar(car);
        player.hasJumped = car.GetbJumped() != 0;
        player.team = car.GetTeamNum2() == 1 ? training::neural_bot::Team::Orange : training::neural_bot::Team::Blue;
        notePads(session.padRespawnFrames, frame, car);
        reportCar(car, player.car, frame, *known);
    }
    // A demolished car is gone from the list for the three seconds until it is back.
    for (std::size_t i = 0; i < world.cars.size(); ++i) {
        if (!world.cars[i].car.isDemoed) continue;
        auto& seat = session.roster[i];
        if (seat.demoStart < 0) seat.demoStart = frame;
        seat.reported.demoLeft = std::max(0.f, 3.f - static_cast<float>(frame - seat.demoStart) / 120.f);
    }
    for (std::size_t i = 0; i < world.pads.size(); ++i) {
        const auto left = std::max<std::int64_t>(0, session.padRespawnFrames[i] - frame);
        world.pads[i] = left ? 0.f : 1.f;
        world.padTimers[i] = static_cast<float>(left) / 120.f;
    }
    if (live && !training::team_bots::atKickoff(world.ball)) session.kickoff = false;
    if (live && !session.live) {
        cvarManager->log("Bot match: round of " + std::to_string(session.roster.size()) + " cars, "
            + std::to_string(std::ranges::count_if(session.roster, &BotMatchSession::Seat::bot)) + " of them bots");
    }
    if (live && !session.live) session.liveFrame = frame;
    if (!live && session.live)
        for (auto& pilot : session.pilots) pilot.reset();
    session.live = live;
    session.frame = frame;
    if (live && questionRuntime_.ready()) ThinkBotMatch(server, frame);
}

// The SSL bots see the whole field at once, so each team's are asked together, once per physics frame.
void AscendTraining::ThinkBotMatch(ServerWrapper& server, int frame)
{
    auto& session = *botMatch_;
    std::array<std::vector<int>, 2> own;
    for (std::size_t i = 0; i < session.roster.size(); ++i) {
        const auto& seat = session.roster[i];
        if (seat.bot && seat.level == training::bot_match::sslLevel)
            own[seat.reported.team].push_back(static_cast<int>(i));
    }
    if (own[0].empty() && own[1].empty()) return;
    training::question_mark::Frame seen;
    seen.ball = session.world.ball;
    for (const auto& seat : session.roster) seen.players.push_back(seat.reported);
    seen.padTimers = session.world.padTimers;
    for (std::size_t i = 0; i < seen.padActive.size(); ++i) seen.padActive[i] = session.world.pads[i] > 0.f;
    seen.kickoff = session.kickoff;
    seen.overtime = server.GetbOverTime() != 0;
    seen.unlimited = server.GetbUnlimitedTime() != 0;
    seen.secondsElapsed = static_cast<float>(frame - session.liveFrame) / 120.f;
    seen.timeRemaining = static_cast<float>(server.GetSecondsRemaining());
    auto teams = server.GetTeams();
    if (teams.Count() > 1) {
        seen.blueScore = teams.Get(0).GetScore();
        seen.orangeScore = teams.Get(1).GetScore();
    }
    for (int team = 0; team < 2; ++team) {
        if (own[team].empty()) continue;
        std::vector<training::neural_bot::Action> commands(own[team].size());
        if (!session.pilots[team].tick(questionRuntime_, frame, seen, own[team], commands)) continue;
        for (std::size_t i = 0; i < commands.size(); ++i) session.roster[own[team][i]].command = commands[i];
    }
}

void AscendTraining::StepBotMatch(CarWrapper& car, ControllerInput& input)
{
    auto& session = *botMatch_;
    auto pri = car.GetPRI();
    if (!pri || !pri.GetbBot()) return;
    auto server = gameWrapper->GetGameEventAsServer();
    if (!server || server.memory_address != session.server) return;
    auto ball = server.GetBall();
    if (!ball || ball.GetbReplayActor() || car.GetbReplayActor()) return;
    training::perf::Scope profile("StepBotMatch");
    const int frame = ball.GetPhysicsFrame();
    if (frame != session.frame) ReadBotMatch(server, ball, frame);
    if (!session.live) {
        input = {}; // The countdown and the moments after a goal.
        return;
    }
    const auto seat = std::ranges::find(session.roster, pri.memory_address, &BotMatchSession::Seat::pri);
    if (seat == session.roster.end()) return;
    const std::array<const training::megabyte::Model*, 2> models{
        &teamBotModel_, megabyteModel_.ready() ? &megabyteModel_ : &teamBotModel_};
    const bool ssl = seat->level == training::bot_match::sslLevel && questionRuntime_.ready();
    const int index = static_cast<int>(seat - session.roster.begin());
    const auto cmd = seat->driver.step(frame, session.world, index, seat->level, session.teamSize, session.kickoff, models,
                                       ssl ? &seat->command : nullptr);
    if (ssl) session.pilots[seat->reported.team].sent(index, cmd);
    input = {};
    applyNeuralCommand(cmd, input, true);
}
