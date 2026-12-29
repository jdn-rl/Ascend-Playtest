// Plays Ascend by itself in the real game, from lines left in data/AscendLive.txt. Included by AscendTraining.cpp in
// the filming build (-DASCEND_LAB_STUDIO=ON) only, never in a release.
//   shot <exercise 0-2> <tier> <slot from 0> [trial 0|1]
//   drive <ms> <throttle> <steer> <boost> <jump> [pitch] : held on the player's car, traced to the log
//   fuzz <ms> [seed] : random controls, resets and next shots until the car's position is no longer a real one
//   record <ms> : every physics tick into data/AscendLiveTicks.txt
//   fly <ms> : through the rings of the run that is on, off-center | wait <ms> | retry | trace <ms> | rings | stop | resume | map <name> | native (the game's own reset) | menu
//   probe x|y|z <c0> <c1> <step> <r0> <r1> <row step> <from> <to> <file> : small balls fired down or sideways over a grid;
//       data/<file> gets "column row hit"
//   rings [map] [difficulty 0-2] | freeplay [map] | arenas (the special maps the pickers list) | selected
//   run <console command> | clock <seconds left in the match>
//   lab <mechanic id> [step from 0] [walk 0|1] | leave | inspect (the ball's effects) | ball <x> <y> <z> | car <x> <y> <z> <yaw degrees>

namespace { // From RingsRuntime.inl.
training::rings::Vec ringsVec(const Vector& v);
Vector ringsVector(const training::rings::Vec& v);
Rotator ringsRotation(const training::rings::Vec& forward);
}

namespace live {
struct Drive {
    float throttle = 0.f, steer = 0.f, pitch = 0.f;
    bool boost = false, jump = false, jumped = false;
    std::chrono::steady_clock::time_point until{}, traceUntil{}, nextTrace{};
};
inline Drive drive;
inline std::chrono::steady_clock::time_point recordUntil{}, fuzzUntil{}, fuzzNext{}, fuzzStep{};
inline std::mt19937 fuzz{7};
inline std::deque<std::string> ticks; // The car's last physics ticks, written out when it breaks.
inline std::ofstream tickFile;
inline std::chrono::steady_clock::time_point flyUntil{}, flySaid{};
inline float flyWall = 1e9f; // The closest the hidden ball came to a wall.
inline bool broken = false;
inline unsigned skip = 0; // Bits that switch single steps off, to find which one does the damage.
inline std::chrono::steady_clock::time_point lookUntil{}; // The picture shows Sensei's car from close by.
inline Vector lookFrom{190.f, 160.f, 110.f};
inline int team = 57, accent = 0;
inline int decal = 0; // A decal to try on Sensei instead of his own.
inline int slot = -1; // The New Shots or catalog setup to begin the next playlist with.

// The map's shape, read by firing balls at it a row at a time: straight down (columns x, rows y), or sideways along
// x (columns y, rows z) or along y (columns x, rows z).
struct Probe {
    int axis = 2; // The way the balls travel: 0 x, 1 y, 2 down.
    float x0 = 0.f, x1 = 0.f, y1 = 0.f, step = 200.f, rowStep = 200.f, from = 2000.f, to = -500.f, y = 0.f;
    Vector park{-1900.f, 3075.f, 40.f}; // Where idle balls wait: inside the arena, or the game takes them away.
    struct Ball { std::uintptr_t at = 0; float x = 0.f, z = 0.f; int age = 0; bool busy = false, falling = false; };
    std::vector<Ball> balls;
    std::uintptr_t server = 0;
    std::ofstream out;
    bool running = false;
    int next = 0, columns = 0;
};
inline Probe probe;
inline constexpr float probeSpeed = 3000.f, probeScale = .4f, probeRadius = 92.75f * probeScale;
inline constexpr int probeBalls = 48;

inline void note(const std::string& words)
{
    if (tickFile.is_open()) tickFile << "-- " << words << std::endl;
}

inline void press(ControllerInput& input)
{
    if (const auto now = std::chrono::steady_clock::now(); now < fuzzUntil && now >= fuzzNext) {
        fuzzNext = now + std::chrono::milliseconds(60 + fuzz() % 350);
        const auto stick = [] { const int v = static_cast<int>(fuzz() % 5) - 2; return v / 2.f; };
        drive = {fuzz() % 4 ? 1.f : stick(), stick(), stick(), fuzz() % 2 == 0, fuzz() % 3 == 0, false, fuzzNext + std::chrono::milliseconds(50)};
    }
    if (std::chrono::steady_clock::now() >= drive.until) return;
    input = {};
    input.Throttle = drive.throttle;
    input.Steer = input.Yaw = input.DodgeStrafe = drive.steer;
    input.Pitch = drive.pitch;
    input.DodgeForward = -drive.pitch;
    input.HoldingBoost = input.ActivateBoost = drive.boost;
    input.Jump = drive.jump;
    input.Jumped = drive.jump && !drive.jumped;
    drive.jumped = drive.jump;
}
} // namespace live

void AscendTraining::StepLiveProbe(CarWrapper& car)
{
    auto& p = live::probe;
    if (!p.running) return;
    auto server = gameWrapper->GetGameEventAsServer();
    const auto stop = [&](const std::string& why) {
        p.running = false;
        p.out.close();
        if (server) server.SetGameSpeed(1.f);
        cvarManager->log("live: probe " + why);
    };
    if (!server || server.memory_address != p.server) { stop("lost its map"); return; }
    car.SetLocation({0.f, -3075.f, 1960.f});
    car.SetVelocity({});
    const auto parked = [&](std::size_t i) { return Vector{p.park.X + 80.f * i, p.park.Y, p.park.Z}; };
    if (static_cast<int>(p.balls.size()) < std::min(live::probeBalls, p.columns)) {
        auto ball = server.SpawnBall(parked(p.balls.size()), true, false);
        if (ball) { ball.SetBallScale(live::probeScale); p.balls.push_back({ball.memory_address}); }
        return;
    }
    // A reset or a reload takes the balls away: an address kept from before must not be touched again.
    std::vector<std::uintptr_t> there;
    auto listed = server.GetGameBalls();
    for (int i = 0; i < listed.Count(); ++i) there.push_back(listed.Get(i).memory_address);
    for (const auto& slot : p.balls)
        if (std::ranges::find(there, slot.at) == there.end()) { stop("lost a ball, " + std::to_string(there.size()) + " in the game"); return; }
    const float way = p.to < p.from ? -1.f : 1.f;
    const auto place = [&](float column, float travel) {
        return p.axis == 0 ? Vector{travel, column, p.y} : p.axis == 1 ? Vector{column, travel, p.y} : Vector{column, p.y, travel};
    };
    const auto along = [&](const Vector& v) { return p.axis == 0 ? v.X : p.axis == 1 ? v.Y : v.Z; };
    bool busy = false;
    for (std::size_t i = 0; i < p.balls.size(); ++i) {
        auto& slot = p.balls[i];
        BallWrapper ball(slot.at);
        if (!slot.busy) { ball.SetLocation(parked(i)); ball.SetVelocity({}); continue; }
        const float at = along(ball.GetLocation());
        const bool fast = way * along(ball.GetVelocity()) > live::probeSpeed * .95f;
        float hit = -99999.f;
        ++slot.age;
        if (way * (at - p.from) < -50.f) slot.falling = false; // The move was undone: send it again.
        // A moved ball takes a tick or two to get there, so it only counts once it is seen leaving the start.
        if (!slot.falling) slot.falling = slot.age > 2 && fast && way * (at - p.from) >= -50.f && way * (at - p.from) < 600.f;
        if (slot.falling && !fast) hit = slot.z + way * live::probeRadius;
        else if (!slot.falling && slot.age > 90) hit = p.from; // Never got moving: nothing to be had here.
        else if (way * (p.to - at) > 0.f || !slot.falling) {
            if (!slot.falling) ball.SetLocation(place(slot.x, p.from));
            ball.SetVelocity(p.axis == 0 ? Vector{way * live::probeSpeed, 0.f, 0.f}
                : p.axis == 1 ? Vector{0.f, way * live::probeSpeed, 0.f} : Vector{0.f, 0.f, way * live::probeSpeed});
            ball.SetAngularVelocity({}, false);
            slot.z = slot.falling ? at : p.from;
            busy = true;
            continue;
        }
        p.out << slot.x << ' ' << p.y << ' ' << hit << '\n';
        slot.busy = false;
        ball.SetLocation(parked(i));
        ball.SetVelocity({});
    }
    if (busy) return;
    if (p.next >= p.columns) {
        p.next = 0;
        p.y += p.rowStep;
        if (p.y > p.y1) {
            for (std::size_t i = 0; i < p.balls.size(); ++i) BallWrapper(p.balls[i].at).SetLocation(parked(i));
            stop("done");
            return;
        }
    }
    for (auto& slot : p.balls) {
        if (p.next >= p.columns) break;
        slot.x = p.x0 + p.step * p.next++;
        slot.busy = true;
        slot.age = 0;
        slot.falling = false;
    }
}

// The ball's effects actor and its decal, as the game holds them. Offsets as in BallMarker.h.
void AscendTraining::InspectLiveBall()
{
    namespace m = training::ball_marker;
    auto server = gameWrapper->GetGameEventAsServer();
    auto ball = server ? server.GetBall() : BallWrapper{0};
    auto fx = ball ? ball.GetFXActor() : FXActorWrapper{0};
    if (!fx) { cvarManager->log("live: no ball effects"); return; }
    char row[900];
    const auto word = [](std::uintptr_t at) { return m::read<std::uint32_t>(at).value_or(0); };
    const auto real = [](std::uintptr_t at) { return m::read<float>(at).value_or(-999.f); };
    const auto at = ball.GetLocation();
    const auto fxAt = fx.GetLocation();
    cvarManager->log("live: ball radius " + std::to_string(ball.GetRadius()) + " taken as " + std::to_string(BallRadius(ball)) + " replicated scale " + std::to_string(ball.GetReplicatedBallScale())
        + " map " + gameWrapper->GetCurrentMap());
    std::snprintf(row, sizeof(row), "live: ball %llx z%.0f hidden%d scale%.2f draw%.2f | fx %s hidden%d active%d at %.0f %.0f %.0f flags%x air%x fade%.2f/%.2f states%d attach%llx",
        static_cast<unsigned long long>(ball.memory_address), at.Z, static_cast<int>(ball.GetbHidden()), ball.GetReplicatedBallScale(), ball.GetDrawScale(),
        m::className(*gameWrapper, fx.memory_address).c_str(), static_cast<int>(fx.GetbHidden()), static_cast<int>(fx.GetbActive()), fxAt.X, fxAt.Y, fxAt.Z,
        word(fx.memory_address + 0x294), word(fx.memory_address + 0x3c4), real(fx.memory_address + 0x390), real(fx.memory_address + 0x394),
        static_cast<int>(word(fx.memory_address + 0x2b0)), static_cast<unsigned long long>(m::read<std::uintptr_t>(fx.memory_address + 0x2a0).value_or(0)));
    cvarManager->log(row);
    for (const std::uintptr_t list : {0x70, 0x80}) {
        const auto data = m::read<std::uintptr_t>(fx.memory_address + list);
        const int count = static_cast<int>(word(fx.memory_address + list + 8));
        for (int i = 0; data && i < count && i < 32; ++i) {
            const auto part = m::read<std::uintptr_t>(*data + i * 8).value_or(0);
            if (!part) continue;
            const auto name = m::className(*gameWrapper, part);
            const auto material = m::read<std::uintptr_t>(part + 0x260).value_or(0);
            const auto materialName = material ? m::read<std::int32_t>(material + 0x48).value_or(0) : 0;
            const bool decal = name.starts_with("Decal");
            std::snprintf(row, sizeof(row), "live:   list%x %s %llx scene%llx flags%x w%.1f h%.1f near%.1f far%.1f loc %.0f %.0f %.0f dflags%x receivers%u material %s owner%llx", static_cast<int>(list), name.c_str(),
                static_cast<unsigned long long>(part), static_cast<unsigned long long>(m::read<std::uintptr_t>(part + 0xc0).value_or(0)), word(part + 0x18c),
                decal ? real(part + 0x268) : 0.f, decal ? real(part + 0x26c) : 0.f, decal ? real(part + 0x288) : 0.f, decal ? real(part + 0x28c) : 0.f,
                decal ? real(part + 0x290) : 0.f, decal ? real(part + 0x294) : 0.f, decal ? real(part + 0x298) : 0.f, decal ? word(part + 0x2d8) : 0,
                decal ? word(part + 0x318) : 0, decal && materialName > 0 ? gameWrapper->GetFNameByIndex(materialName).c_str() : "-",
                static_cast<unsigned long long>(m::read<std::uintptr_t>(part + 0x68).value_or(0)));
            cvarManager->log(row);
        }
    }
}

void AscendTraining::TickLiveTest()
{
    static std::deque<std::vector<std::string>> waiting;
    static std::chrono::steady_clock::time_point next{};
    const auto now = std::chrono::steady_clock::now();
    if (now < next) return;
    next = now + std::chrono::milliseconds(20);
    if (now < live::fuzzUntil && now >= live::fuzzStep) {
        live::fuzzStep = now + std::chrono::milliseconds(700 + live::fuzz() % 2500);
        const auto pick = live::fuzz() % 3;
        if (auto server = gameWrapper->GetGameEventAsServer(); pick == 0 && server) { live::note("native reset"); server.PlayerResetTraining(); }
        else if (pick == 1) { live::note("retry"); Queue(Action::retry); }
        else live::note("next"), RequestShot(training::ShotDirection::next);
    }
    if (waiting.empty()) {
        const auto note = gameWrapper->GetDataFolder() / "AscendLive.txt";
        if (std::ifstream file(note); file)
            for (std::string line; std::getline(file, line);) {
                std::istringstream in(line);
                std::vector<std::string> words;
                for (std::string word; in >> word;) words.push_back(word);
                if (!words.empty()) waiting.push_back(std::move(words));
            }
        std::error_code error;
        if (!waiting.empty()) std::filesystem::remove(note, error);
        return;
    }
    auto words = std::move(waiting.front());
    waiting.pop_front();
    words.insert(words.begin(), "live");
    std::string said;
    for (const auto& word : words) said += word + " ";
    live::note(said);
    {
        const auto number = [&](std::size_t i, float fallback) {
            try { return i < words.size() ? std::stof(words[i]) : fallback; } catch (...) { return fallback; }
        };
        if (words.size() < 2 || InOnlineMatch()) return;
        const auto lasting = [&](std::size_t i) { return now + std::chrono::milliseconds(static_cast<int>(number(i, 1000.f))); };
        if (words[1] == "shot") {
            {
                std::lock_guard lock(uiMutex_);
                settings_.exercise = static_cast<training::Exercise>(std::clamp(static_cast<int>(number(2, 0.f)), 0, 2));
                settings_.tier = static_cast<int>(number(3, 0.f));
                settings_.trial = number(5, 1.f) > 0.f;
                settings_.mode = 0;
                live::slot = static_cast<int>(number(4, 0.f));
            }
            Queue(Action::start);
        } else if (words[1] == "drive") {
            live::drive = {number(3, 1.f), number(4, 0.f), number(7, 0.f), number(5, 0.f) > 0.f, number(6, 0.f) > 0.f, false,
                           lasting(2), lasting(2) + std::chrono::milliseconds(300)};
        } else if (words[1] == "trace") live::drive.traceUntil = lasting(2);
        else if (words[1] == "retry") Queue(Action::retry);
        else if (words[1] == "rings") { // rings [map] [difficulty 0-2]
            if (words.size() > 2) {
                std::lock_guard lock(uiMutex_);
                settings_.ringsArena = words[2];
                settings_.ringsRandomFavorite = false;
                settings_.ringsOptions.difficulty = static_cast<training::rings::Difficulty>(std::clamp(static_cast<int>(number(3, 1.f)), 0, 2));
            }
            Queue(Action::startRings);
        }
        else if (words[1] == "fly") { live::flyUntil = lasting(2); live::flyWall = 1e9f; }
        else if (words[1] == "arenas") { // The maps the pickers list.
            std::string listed;
            if (freeplayArenas_)
                for (const auto& arena : *freeplayArenas_)
                    if (!arena.regular) listed += arena.id + "=" + arena.name + (arena.goalless ? "(goalless) " : " ");
            cvarManager->log("Live: special maps " + listed);
        }
        else if (words[1] == "selected") { // The game's own Free Play map, and the one being played.
            auto menu = gameWrapper->GetGfxTrainingData();
            cvarManager->log("Live: selected " + (menu ? menu.GetSelectedFreeplayMap() : std::string{"?"}) + " playing " + gameWrapper->GetCurrentMap());
        }
        else if (words[1] == "freeplay") { // freeplay [map]: Play on the Freeplay page, with that pick or none.
            {
                std::lock_guard lock(uiMutex_);
                settings_.freeplayArena = words.size() > 2 ? words[2] : std::string{};
                settings_.freeplayRandomFavorite = false;
            }
            Queue(Action::startFreeplayMode);
        }
        else if (words[1] == "workshop" && words.size() > 2) { // workshop <map>: Play on the Workshop page.
            { std::lock_guard lock(uiMutex_); settings_.workshopMap = words[2]; }
            Queue(Action::startWorkshop);
        }
        else if (words[1] == "find" && workshopMaps_) workshopMaps_->search(words.size() > 2 ? words[2] : "", 0);
        else if (words[1] == "getmap" && words.size() > 2 && workshopMaps_) workshopMaps_->download(words[2]);
        else if (words[1] == "delmap" && words.size() > 2 && workshopMaps_)
            cvarManager->log("Live: deleted " + std::to_string(workshopMaps_->remove(words[2], workshop_ ? workshop_->package : std::filesystem::path{})));
        else if (words[1] == "warmup") { // warmup <target>:<minutes>[:<map>]...
            {
                std::lock_guard lock(uiMutex_);
                for (auto& block : settings_.warmupBlocks) block.enabled = false, block.minutes = 0;
                for (std::size_t i = 2; i < words.size(); ++i) {
                    auto& block = settings_.warmupBlocks[std::clamp(std::atoi(words[i].c_str()), 0, training::warmupTargetCount - 1)];
                    const auto first = words[i].find(':'), second = first == std::string::npos ? first : words[i].find(':', first + 1);
                    block.minutes = first == std::string::npos ? 1 : std::atoi(words[i].c_str() + first + 1);
                    block.enabled = true;
                    if (second != std::string::npos) block.setMap(words[i].substr(second + 1));
                }
            }
            Queue(Action::startWarmup);
        }
        else if (words[1] == "swap") { // swap <i> <j>: two blocks of the running warmup trade places.
            const auto i = static_cast<std::size_t>(number(2, 0.f)), j = static_cast<std::size_t>(number(3, 1.f));
            if (i < warmup_.queue.size() && j < warmup_.queue.size()) std::swap(warmup_.queue[i], warmup_.queue[j]);
        }
        else if (words[1] == "remain") warmup_.remaining = number(2, 3.f);
        else if (words[1] == "next" || words[1] == "more") { // The summary's Next and "more minutes" buttons.
            dismissSummaryRequested_ = true;
            {
                std::lock_guard lock(uiMutex_);
                view_.summaryReady = false;
                pending_ = words[1] == "next" ? Action::advanceWarmup : Action::extendWarmup;
            }
            if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        }
        else if (words[1] == "wstate") {
            const auto maps = workshopMaps_ ? workshopMaps_->snapshot() : nullptr;
            cvarManager->log("Live: map " + gameWrapper->GetCurrentMap() + " workshop " + (workshop_ ? workshop_->name : "-") + " loading "
                + std::to_string(launchWorkshop_.has_value()) + " warmup " + std::to_string(warmup_.active) + " block " + std::to_string(warmup_.index)
                + "/" + std::to_string(warmup_.queue.size()) + " left " + std::to_string(warmup_.remaining) + " summary " + std::to_string(warmup_.awaitingSummary)
                + " rings " + std::to_string(rings_.has_value()) + " freeplay " + std::to_string(freeplay_.has_value()) + " installed "
                + (maps ? std::to_string(maps->installed.size()) + " results " + std::to_string(maps->results.size()) + " transfer "
                    + std::to_string(static_cast<int>(maps->transfer)) + " " + std::to_string(maps->done >> 20) + "MB " + maps->problem : "-")
                + " | " + progress_.message);
        }
        else if (words[1] == "stop") Queue(Action::endRun);
        else if (words[1] == "resume") ResumeFreePlay();
        else if (words[1] == "map" && words.size() > 2) LoadFreePlay(words[2]);
        else if (words[1] == "inspect") InspectLiveBall();
        else if (words[1] == "lab" && words.size() > 2) {
            namespace lab = ascend::lab;
            for (const auto& node : lab::path) {
                if (words[2] != node.id) continue;
                lab::studio::walking = number(4, 0.f) > 0.f;
                lab::Request request{lab::Request::Kind::start, lab::Mode::lesson, node.mechanic};
                const auto drills = lab::drillsFor(node.mechanic);
                if (const auto at = static_cast<std::size_t>(number(3, 0.f)); at < drills.size()) request.drill = drills[at];
                StartLab(request);
            }
        } else if (words[1] == "replay" && words.size() > 2) { // replay <file name> [goal from 0]
            const auto file = TagameFolder() / "DemosEpic" / (words[2] + ".replay");
            std::ifstream in(file, std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(in), {}};
            ascend::replays::Replay replay;
            if (ascend::replays::parseHeader(std::string_view{bytes}.substr(8, ascend::replays::headerBytes(bytes)), replay) && !replay.goals.empty()) {
                const auto& goal = replay.goals[std::min(replay.goals.size() - 1, static_cast<std::size_t>(number(3, 0.f)))];
                cvarManager->log("Live: replay for " + goal.player + " at frame " + std::to_string(goal.frame));
                PlayReplayFile(file, std::max(0.f, static_cast<float>(goal.frame) / replay.fps - 10.f), goal.player);
            }
        } else if (words[1] == "state") {
            std::string view;
            if (auto controller = gameWrapper->GetPlayerController())
                if (auto hud = controller.GetSpectatorHud())
                    if (auto data = hud.GetViewerData()) view = " mode " + data.GetCameraMode() + " focus " + data.GetFocusActorString();
            cvarManager->log("Live: online " + std::to_string(gameWrapper->IsInOnlineGame()) + " replay " + std::to_string(gameWrapper->IsInReplay())
                + " saved " + std::to_string(savedReplay_) + " freeplay " + std::to_string(gameWrapper->IsInFreeplay()) + " paused "
                + std::to_string(GamePaused()) + " menu " + std::to_string(menuOpen_) + " top " + TopNativeMenu() + view);
        } else if (words[1] == "leave") StopLab();
        else if (words[1] == "ball") {
            if (auto server = gameWrapper->GetGameEventAsServer())
                if (auto ball = server.GetBall()) { ball.SetLocation({number(2, 0.f), number(3, 0.f), number(4, 100.f)}); ball.SetVelocity({}); }
        } else if (words[1] == "car") {
            if (auto car = gameWrapper->GetLocalCar()) {
                car.SetLocation({number(2, 0.f), number(3, 0.f), number(4, 17.f)});
                car.SetCarRotation(Rotator{0, static_cast<int>(number(5, 0.f) * 182.04f), 0});
                car.Stop();
            }
        } else if (words[1] == "words") { // words fx|ball <from hex> <to hex>
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            const auto base = words[2] == "fx" ? ball.GetFXActor().memory_address : ball.memory_address;
            for (std::uintptr_t at = std::stoul(words[3], nullptr, 16); at < std::stoul(words[4], nullptr, 16); at += 4) {
                const auto v = training::ball_marker::read<std::uint32_t>(base + at);
                const auto q = at % 8 ? std::nullopt : training::ball_marker::read<std::uintptr_t>(base + at);
                const auto name = q ? training::ball_marker::className(*gameWrapper, *q) : std::string{};
                char row[160];
                std::snprintf(row, sizeof(row), "live: +%llx %08x %g %s%s", static_cast<unsigned long long>(at), v.value_or(0), training::ball_marker::read<float>(base + at).value_or(0), name.c_str(), q && *q == ball.memory_address ? " <- ball" : "");
                cvarManager->log(row);
            }
        } else if (words[1] == "poke") { // poke fx|ball <offset hex> f|p <value>
            auto server = gameWrapper->GetGameEventAsServer();
            auto ball = server ? server.GetBall() : BallWrapper{0};
            const auto at = (words[2] == "fx" ? ball.GetFXActor().memory_address : ball.memory_address) + std::stoul(words[3], nullptr, 16);
            const float f = number(5, 0.f);
            const std::uintptr_t q = words[4] == "p" ? static_cast<std::uintptr_t>(std::stoull(words[5], nullptr, 16)) : 0;
            if (words[4] == "p") std::memcpy(reinterpret_cast<void*>(at), &q, 8);
            else std::memcpy(reinterpret_cast<void*>(at), &f, 4);
        } else if (words[1] == "fxoff" || words[1] == "fxon") {
            auto server = gameWrapper->GetGameEventAsServer();
            if (auto effects = server ? server.GetBall().GetFXActor() : FXActorWrapper{0}; effects) { if (words[1] == "fxoff") effects.Deactivate2(); else effects.Activate2(); }
        } else if (words[1] == "skip") live::skip = static_cast<unsigned>(number(2, 0.f));
        else if (words[1] == "run" && words.size() > 2) {
            std::string command;
            for (std::size_t i = 2; i < words.size(); ++i) command += (i > 2 ? " " : "") + words[i];
            cvarManager->log("live: run " + command);
            cvarManager->executeCommand(command, false);
        }
        else if (words[1] == "binds") {
            std::string said = "live: binds";
            for (const auto* key : {"XboxTypeS_DPad_Up", "XboxTypeS_DPad_Down", "XboxTypeS_DPad_Left", "XboxTypeS_DPad_Right"})
                said += " [" + cvarManager->getBindStringForKey(key) + "]";
            cvarManager->log(said);
        }
        else if (words[1] == "decal") live::decal = static_cast<int>(number(2, 0.f)), live::team = static_cast<int>(number(3, 57.f)), live::accent = static_cast<int>(number(4, 0.f));
        else if (words[1] == "paint" && mechanicsLab_.sensei) {
            CarWrapper{mechanicsLab_.sensei}.SetCarColor({number(2, .8f), number(3, .8f), number(4, .8f), 1.f}, {number(5, .03f), number(6, .03f), number(7, .03f), 1.f});
        } else if (words[1] == "look") {
            live::lookUntil = lasting(2);
            live::lookFrom = {number(3, 190.f), number(4, 160.f), number(5, 110.f)};
        } else if (words[1] == "items") { // Every decal: id, name, the car it needs.
            std::ofstream out(gameWrapper->GetDataFolder() / "AscendLiveItems.txt", std::ios::trunc);
            auto items = gameWrapper->GetItemsWrapper();
            auto all = items.GetAllProducts();
            for (int i = 0; i < all.Count(); ++i) {
                auto product = all.Get(i);
                if (!product) continue;
                auto slot = product.GetSlot();
                if (!slot || slot.GetSlotIndex() != 1) continue;
                auto needs = product.GetRequiredProduct();
                out << product.GetID() << '\t' << product.GetLabel().ToString() << '\t' << (needs ? needs.GetLabel().ToString() : "any")
                    << '\t' << product.GetAssetPackageName() << '\t' << static_cast<int>(product.GetQuality()) << '\n';
            }
        } else if (words[1] == "probe" && words.size() > 11) {
            auto server = gameWrapper->GetGameEventAsServer();
            if (!server) return;
            auto& p = live::probe;
            p = {};
            p.axis = words[2] == "x" ? 0 : words[2] == "y" ? 1 : 2;
            p.x0 = number(3, 0.f); p.x1 = number(4, 0.f); p.step = std::max(80.f, number(5, 200.f));
            p.y = number(6, 0.f); p.y1 = number(7, 0.f); p.rowStep = std::max(50.f, number(8, 200.f));
            p.from = number(9, 1900.f); p.to = number(10, -500.f);
            p.columns = static_cast<int>((p.x1 - p.x0) / p.step) + 1;
            p.server = server.memory_address;
            p.out.open(gameWrapper->GetDataFolder() / words[11], std::ios::trunc);
            p.running = true;
            server.SetGameSpeed(4.f);
        } else if (words[1] == "clock") {
            if (auto server = gameWrapper->GetGameEventAsServer()) server.SetGameTimeRemaining(number(2, 5.f));
        } else if (words[1] == "native") {
            if (auto server = gameWrapper->GetGameEventAsServer()) server.PlayerResetTraining();
        } else if (words[1] == "mark") { // mark [pad 0|1] : as the button does
            MarkMistake(number(2, 0.f) > 0.f);
        } else if (words[1] == "press") { // press <menu input bits>
            menuUsingController_ = true;
            menuPadEvents_ = static_cast<unsigned>(number(2, 0.f));
        } else if (words[1] == "where") {
            if (auto server = gameWrapper->GetGameEventAsReplay()) {
                auto replay = server.GetReplay();
                cvarManager->log("Live: frame " + std::to_string(server.GetCurrentReplayFrame()) + " / " + std::to_string(replay ? replay.GetCurrentFrame() : -1)
                    + " elapsed " + std::to_string(server.GetReplayTimeElapsed()) + " fps " + std::to_string(server.GetReplayFPS()) + " clock "
                    + std::to_string(server.GetSecondsRemaining()) + " overtime " + std::to_string(server.GetbOverTime()) + " paused "
                    + std::to_string(GamePaused()) + " focused " + std::to_string(inputFocused_) + " id " + (replay ? replay.GetId().ToString() : ""));
            } else cvarManager->log("Live: no replay");
        } else if (words[1] == "menu") cvarManager->executeCommand("togglemenu rl_power_shots", false);
        else if (words[1] == "record") { live::recordUntil = lasting(2); live::broken = false; live::ticks.clear(); }
        else if (words[1] == "fuzz") {
            live::fuzz.seed(static_cast<unsigned>(number(3, 7.f)));
            live::fuzzUntil = lasting(2);
            live::broken = false;
            live::ticks.clear();
        } else if (words[1] == "wait") next = lasting(2);
    }
}

void AscendTraining::TraceLiveTest(CarWrapper& car, const ControllerInput& in)
{
    const auto now = std::chrono::steady_clock::now();
    StepLiveProbe(car);
    if (now < live::flyUntil && rings_ && !rings_->held && !rings_->session.rings().empty()) {
        using training::rings::Vec;
        const auto& ring = rings_->session.next();
        const auto at = ringsVec(car.GetLocation()), going = ringsVec(car.GetVelocity());
        const auto side = training::rings::unit(training::rings::cross(ring.normal, {0.f, 0.f, 1.f}));
        const auto gate = ring.center + side * (ring.radius * .6f * (ring.number % 3 - 1.f));
        // Aimed at a point ahead of the ring while far out, so the car goes through it about straight.
        const auto lead = gate - ring.normal * (training::rings::length(gate - at) * .35f);
        const auto want = training::rings::unit(training::rings::length(gate - at) > 500.f ? lead - at : gate + ring.normal * 300.f - at) * 1500.f;
        const auto next = going + (want - going) * .08f;
        car.SetVelocity(ringsVector(next));
        car.SetCarRotation(ringsRotation(training::rings::unit(next)));
        car.SetAngularVelocity({}, false);
        if (auto server = gameWrapper->GetGameEventAsServer())
            if (auto ball = server.GetBall()) {
                const auto b = ball.GetLocation();
                live::flyWall = std::min({live::flyWall, 4096.f - std::abs(b.X), 5120.f - std::abs(b.Y), 2044.f - b.Z,
                    (8064.f - std::abs(b.X) - std::abs(b.Y)) * .7071f});
                if (now > live::flySaid) {
                    live::flySaid = now + std::chrono::seconds(2);
                    char text[200];
                    std::snprintf(text, sizeof(text), "live: fly ring %d car %.0f %.0f %.0f ball %.0f %.0f %.0f, closest to a wall so far %.0f",
                        ring.number, at.x, at.y, at.z, b.X, b.Y, b.Z, live::flyWall);
                    cvarManager->log(text);
                }
            }
    }
    if (now < live::fuzzUntil + std::chrono::seconds(3) || now < live::recordUntil) {
        const auto r = car.GetCurrentRBState();
        auto tank = car.GetBoostComponent();
        auto dodge = car.GetDodgeComponent();
        char row[480];
        std::snprintf(row, sizeof(row), "t%.3f at %.0f %.0f %.0f v %.0f %.0f %.0f w %.2f %.2f %.2f q %.3f %.3f %.3f %.3f g%d wait%d thr%.1f st%.1f pi%.1f df%.1f ds%.1f b%d j%d/%d jumped%d dbl%d flip%d dodging%d tank%.2f sup%d",
            car.GetPhysicsTime(), r.Location.X, r.Location.Y, r.Location.Z, r.LinearVelocity.X, r.LinearVelocity.Y, r.LinearVelocity.Z,
            r.AngularVelocity.X, r.AngularVelocity.Y, r.AngularVelocity.Z, r.Quaternion.W, r.Quaternion.X, r.Quaternion.Y, r.Quaternion.Z,
            static_cast<int>(car.GetbOnGround()), waitingForInput_ ? 1 : 0, in.Throttle, in.Steer, in.Pitch, in.DodgeForward, in.DodgeStrafe,
            static_cast<int>(in.HoldingBoost), static_cast<int>(in.Jump), static_cast<int>(in.Jumped), static_cast<int>(car.GetbJumped()),
            static_cast<int>(car.GetbDoubleJumped()), static_cast<int>(car.HasFlip()), static_cast<int>(dodge && dodge.GetbActive()),
            tank ? tank.GetCurrentBoostAmount() : -1.f, static_cast<int>(car.GetbSuperSonic()));
        if (!live::tickFile.is_open()) live::tickFile.open(gameWrapper->GetDataFolder() / "AscendLiveTicks.txt", std::ios::trunc);
        std::string line = row;
        if (auto server = gameWrapper->GetGameEventAsServer())
            if (auto ball = server.GetBall()) {
                const auto b = ball.GetCurrentRBState();
                std::snprintf(row, sizeof(row), " | ball %.0f %.0f %.0f v %.0f %.0f %.0f w %.1f %.1f %.1f", b.Location.X, b.Location.Y, b.Location.Z,
                    b.LinearVelocity.X, b.LinearVelocity.Y, b.LinearVelocity.Z, b.AngularVelocity.X, b.AngularVelocity.Y, b.AngularVelocity.Z);
                line += row;
            }
        live::tickFile << line << std::endl; // Flushed, so a crash keeps it.
        live::ticks.push_back(line);
        if (live::ticks.size() > 90) live::ticks.pop_front();
        const bool fine = std::isfinite(r.Location.X + r.Location.Y + r.Location.Z + r.LinearVelocity.X + r.AngularVelocity.X + r.Quaternion.W)
            && std::abs(r.Location.X) < 6000.f && std::abs(r.Location.Y) < 7000.f && std::abs(r.Location.Z) < 3000.f;
        if (!fine && !live::broken) {
            live::broken = true;
            cvarManager->log("live: BROKEN on shot " + std::to_string(progress_.playlist.shot() + 1) + " " + attemptShot_.packCode + " round " + std::to_string(attemptShot_.sourceRound));
            for (const auto& line : live::ticks) cvarManager->log("live: " + line);
            live::fuzzUntil = {};
        }
    }
    if (now >= live::drive.traceUntil || now < live::drive.nextTrace) return;
    live::drive.nextTrace = now + std::chrono::milliseconds(100);
    const auto s = car.GetCurrentRBState();
    char text[320];
    std::snprintf(text, sizeof(text), "live: at %.0f %.0f %.0f vel %.0f %.0f %.0f spin %.1f %.1f %.1f quat %.2f %.2f %.2f %.2f g%d w%d",
        s.Location.X, s.Location.Y, s.Location.Z, s.LinearVelocity.X, s.LinearVelocity.Y, s.LinearVelocity.Z,
        s.AngularVelocity.X, s.AngularVelocity.Y, s.AngularVelocity.Z, s.Quaternion.W, s.Quaternion.X, s.Quaternion.Y, s.Quaternion.Z,
        static_cast<int>(car.GetbOnGround()), waitingForInput_ ? 1 : 0);
    cvarManager->log(text);
}
