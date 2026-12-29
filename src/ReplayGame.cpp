// The Replays tab's jobs that need the game: finding its folder, opening a replay and marking a mistake in one.

#include "AscendTraining.h"

#include <ShlObj.h>

#include <algorithm>

std::filesystem::path AscendTraining::TagameFolder()
{
    PWSTR documents = nullptr;
    std::filesystem::path out;
    // Asked of Windows, because the folder is often moved into OneDrive.
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents)))
        out = std::filesystem::path{documents} / L"My Games" / L"Rocket League" / L"TAGame";
    CoTaskMemFree(documents);
    return out;
}

// A saved replay is a replay from its first moment. An online match is live before its first goal replay,
// and stays a match through that replay.
void AscendTraining::WatchForSavedReplay()
{
    const auto now = std::chrono::steady_clock::now();
    if (!gameWrapper->IsInOnlineGame()) {
        savedReplay_ = liveMatchSeen_ = false;
        liveMatchSince_ = {};
    } else if (gameWrapper->IsInReplay()) {
        if (!liveMatchSeen_) savedReplay_ = true;
    } else {
        savedReplay_ = false;
        if (liveMatchSince_ == std::chrono::steady_clock::time_point{}) liveMatchSince_ = now;
        // Loading a replay can look live for a moment.
        if (now - liveMatchSince_ > std::chrono::seconds(3)) liveMatchSeen_ = true;
    }
}

void AscendTraining::PlayReplayFile(const std::filesystem::path& file, float seconds, std::string player)
{
    gameWrapper->Execute([this, file, seconds, player = std::move(player)](GameWrapper*) {
        if (InOnlineMatch()) {
            cvarManager->log("Ascend: leave the online match before watching a replay.");
            return;
        }
        std::error_code error;
        if (!std::filesystem::exists(file, error)) return;
        // Whatever Ascend is running ends here, as it would on any other map change.
        StopLab();
        StopDefense();
        Stop("Opening a replay...");
        warmup_.active = dailyActive_ = false;
        if (menuOpen_) cvarManager->executeCommand("togglemenu rl_power_shots", false);
        replayAim_.reset();
        if (!player.empty()) {
            const auto now = std::chrono::steady_clock::now();
            replayAim_ = ReplayAim{player, now + std::chrono::seconds(45)};
            if (auto open = gameWrapper->GetGameEventAsReplay()) {
                replayAim_->from = open.memory_address;
                replayAim_->fromUntil = now + std::chrono::seconds(5);
            }
        }
        const auto path = file.u8string();
        openedReplay_ = {{path.begin(), path.end()}, {}};
        if (seconds > 0.f) gameWrapper->PlayReplayFromTime(file.wstring(), seconds);
        else gameWrapper->PlayReplay(file.wstring());
    });
}

// Puts the viewer in the player's own view once, as the replay opens. After that the camera is the viewer's.
void AscendTraining::AimReplayCamera()
{
    if (!replayAim_) return;
    const auto now = std::chrono::steady_clock::now();
    if (now > replayAim_->until) { replayAim_.reset(); return; }
    if (now < replayAim_->next || !gameWrapper->IsInReplay()) return;
    replayAim_->next = now + std::chrono::milliseconds(100);
    auto server = gameWrapper->GetGameEventAsReplay();
    auto controller = gameWrapper->GetPlayerController();
    if (!server || !controller || (server.memory_address == replayAim_->from && now < replayAim_->fromUntil)) return;
    auto hud = controller.GetSpectatorHud();
    if (!hud) return;
    auto view = hud.GetViewerData();
    if (!view) return;
    auto players = server.GetPRIs();
    for (int i = 0; i < players.Count(); ++i) {
        auto pri = players.Get(i);
        if (!pri || pri.GetPlayerName().ToString() != replayAim_->player || !pri.GetCar()) continue;
        const auto modes = view.GetCameraModes();
        const auto mode = std::ranges::find_if(modes, [](const LocalizedCameraMode& entry) {
            return entry.name.find("PlayerView") != std::string::npos || entry.label.find("Player View") != std::string::npos;
        });
        if (mode == modes.end()) return;
        const auto id = pri.GetUniqueIdWrapper().GetIdString();
        if (replayAim_->held == 0) {
            std::string names;
            for (const auto& entry : modes) names += entry.name + " (" + entry.label + ") ";
            cvarManager->log("Ascend replay camera: " + names + "focus " + view.GetFocusActorString() + " player " + id);
        }
        const auto focus = "Player_" + id;
        if (view.GetFocusActorString() != focus) hud.SetFocusActorString(focus);
        if (view.GetCameraMode() != mode->name) view.SetCameraMode(mode->name);
        // The viewer sets its own camera while it starts, so the choice is held for a moment.
        if (++replayAim_->held >= 10) replayAim_.reset();
        return;
    }
}

// Notes where the replay stands and opens the popup over it. The open menu holds the replay still.
void AscendTraining::MarkMistake(bool fromPad)
{
    auto server = gameWrapper->GetGameEventAsReplay();
    if (!server) return;
    auto replay = server.GetReplay();
    if (!replay) return;
    ascend::review::Note note;
    note.replay = replay.GetId().ToString();
    note.frame = std::max(0, server.GetCurrentReplayFrame());
    note.match = replay.GetReplayName().ToString();
    note.map = gameWrapper->GetCurrentMap();
    if (openedReplay_.id.empty() && !openedReplay_.file.empty()) openedReplay_.id = note.replay;
    if (openedReplay_.id == note.replay) note.file = openedReplay_.file;
    for (const char c : replay.GetDate().ToString()) { // "2026-12-20 21-10-00", or with colons.
        if (c == ' ') break;
        if (c >= '0' && c <= '9' && note.date < 10000000) note.date = note.date * 10 + (c - '0');
    }
    if (note.date < 20150000) note.date = 0;
    note.clock = std::max(0, server.GetSecondsRemaining());
    note.overtime = server.GetbOverTime() != 0;
    auto teams = server.GetTeams();
    for (int i = 0; i < teams.Count(); ++i)
        if (auto team = teams.Get(i)) (team.GetTeamNum() == 1 ? note.orange : note.blue) = team.GetScore();
    // The player themselves if they are in it, or else whoever saved it. Never just whoever the camera is on.
    const auto me = gameWrapper->GetUniqueID().GetIdString();
    auto players = server.GetPRIs();
    for (int i = 0; i < players.Count(); ++i)
        if (auto player = players.Get(i); player && player.GetUniqueIdWrapper().GetIdString() == me) note.player = player.GetPlayerName().ToString();
    if (note.player.empty()) note.player = replay.GetPlayerName().ToString();
    if (note.replay.empty()) {
        cvarManager->log("Ascend: this replay has no id, so a note can't be tied to it.");
        return;
    }
    cvarManager->log("Ascend mark: replay " + note.replay + " frame " + std::to_string(note.frame) + " clock " + ascend::review::clockText(note)
        + " score " + std::to_string(note.blue) + "-" + std::to_string(note.orange));
    {
        std::lock_guard lock(uiMutex_);
        pendingMark_ = std::move(note);
    }
    SuppressMenuBinds();
    menuOpenDevice_ = fromPad ? 1 : -1;
    cvarManager->executeCommand("togglemenu rl_power_shots", false);
}

// Says how to mark a mistake as a replay opens, and that one was saved.
void AscendTraining::TickReplayReview(const Settings& settings)
{
    const auto now = std::chrono::steady_clock::now();
    if (markSaved_.exchange(false)) {
        flagNotice_ = "Saved. See it in Replays, under Review.";
        flagNoticeUntil_ = now + std::chrono::seconds(3);
    }
    const bool watching = training::developerFeaturesEnabled() && savedReplay_ && gameWrapper->IsInReplay();
    if (!watching) markHintShown_ = false;
    else if (!markHintShown_ && !menuOpen_) {
        markHintShown_ = true;
        flagNotice_ = MarkHint(settings, usingController_) + " to mark a mistake";
        flagNoticeUntil_ = now + std::chrono::seconds(6);
    }
}
