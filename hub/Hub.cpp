// What the Ascend app does behind its window: following the game, the menu's look and the replays asked for.

#include "Hub.h"

#include "Palette.h"
#include "Training.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace ascend::hub {

namespace fs = std::filesystem;

Hub::Hub(Folders folders, Saver& saver, Host host)
    : folders_(std::move(folders)), saver_(saver), host_(std::move(host)), settingsPath_(folders_.data / "AscendTraining-settings.txt"),
      sharedMenu_(folders_.shared.empty() ? fs::path{} : folders_.shared / "menu.txt")
{
    // Until the game has shared its look, its color still comes from where the launcher always read it.
    if (std::ifstream in(settingsPath_); in) {
        std::array<int, 12> value{};
        bool fine = true;
        for (auto& v : value) fine = fine && in >> v;
        if (fine && value[0] >= 10 && value[11] >= 0 && value[11] < static_cast<int>(training::accentNames.size())) look_.accent = value[11];
    }
    gameShared_ = sharedMenu_.complete();
    seenLook_ = look_;
    if (const auto look = sharedMenu_.changed(look_)) look_ = *look;
    if (gameShared_) seenLook_ = look_;
    savedRevision_ = saver_.status().revision;
    loadPictures();
}

Hub::~Hub() = default;

Hub::PicturePtr Hub::picture(const std::string& name) const
{
    std::error_code error;
    for (const auto& folder : {folders_.assets, folders_.data})
        if (!folder.empty() && fs::is_regular_file(folder / name, error)) return std::make_unique<Picture>(Picture{folder / name});
    return {};
}

void Hub::loadPictures()
{
    logo_ = picture("AscendAccent.png");
    playIcon_ = picture("BetterTrainingCustomTraining.png");
    onlineIcon_ = picture("BetterTrainingOffence.png");
    settingsIcon_ = picture("BetterTrainingSettings.png");
    stickIcons_ = {picture("BetterTrainingLeftStick.png"), picture("BetterTrainingRightStick.png")};
    // In the order of training::controllerButtons.
    constexpr std::array files{"", "playstation4_button_share.png", "playstation4_button_options.png", "playstation_button_l3.png",
        "playstation_button_r3.png", "dpad_up.png", "dpad_down.png", "dpad_left.png", "dpad_right.png", "playstation_trigger_l1.png",
        "playstation_trigger_r1.png", "playstation_button_color_cross.png", "playstation_button_color_circle.png",
        "playstation_button_color_square.png", "playstation_button_color_triangle.png", "playstation_trigger_l2.png", "playstation_trigger_r2.png"};
    for (std::size_t i = 1; i < files.size(); ++i)
        playStationIcons_[i] = picture(std::string{i >= 5 && i <= 8 ? "ControllerDpad/" : "KenneyPlayStation/"} + files[i]);
    for (std::size_t i = 0; i < tierIcons_.size(); ++i)
        tierIcons_[i] = picture("BetterTrainingRanks/" + training::rankTierFile(static_cast<int>(i) + 1));
}

void Hub::show(Page page)
{
    if (page_ != page) menuFocus_ = {};
    page_ = page;
}

void Hub::sharpen(float scale)
{
    const int detail = scale > 1.02f ? 2 : 1;
    if (std::exchange(detail_, detail) != detail) headingFonts_.reset();
}

void Hub::engineStarted()
{
    toldColor_.clear();
    countingMatches_ = false;
}

void Hub::changeLook(const MenuLook& look)
{
    if (look == look_) return;
    look_ = look;
    gameShared_ = gameShared_ || sharedMenu_.complete();
    sharedMenu_.write(look_, gameShared_ ? nullptr : &seenLook_);
    tellColor();
}

// The engine's card, in-game button and icons wear the Menu Color too.
void Hub::tellColor()
{
    const auto accent = training::menuPalette(training::defaultAppearance, look_.accent, look_.custom, look_.christmas).accent;
    char color[16];
    const auto part = [](float value) { return static_cast<int>(std::clamp(value, 0.f, 1.f) * 255.f + .5f); };
    std::snprintf(color, sizeof(color), "%02X%02X%02X", part(accent.r), part(accent.g), part(accent.b));
    if (toldColor_ == color) return;
    toldColor_ = color;
    if (host_.engine) host_.engine("color\t" + toldColor_);
}

void Hub::setOptions(const Options& next)
{
    if (next == options) return;
    const auto before = std::exchange(options, next);
    if (host_.keepOptions) host_.keepOptions(options);
    if (!host_.engine) return;
    if (before.button != next.button) host_.engine(next.button ? "button\t1" : "button\t0");
    if (before.steam != next.steam) host_.engine(next.steam ? "steam\t1" : "steam\t0");
}

void Hub::tick()
{
    if (const auto look = sharedMenu_.changed(look_)) {
        look_ = *look;
        gameShared_ = gameShared_ || sharedMenu_.complete();
        if (gameShared_) seenLook_ = look_;
    }
    tellColor();
    countMatches();
    const auto status = saver_.status();
    if (std::exchange(savedRevision_, status.revision) != status.revision && replays_) replays_->rescan();
    if (signingIn_ && status.busy.empty() && (status.signedIn || !status.error.empty())) {
        signingIn_ = false;
        if (status.signedIn) {
            settingUp_ = false;
            epicConnected_ = true;
            epicConnectedSince_ = 0.;
            menuFocus_ = {};
            auto next = options;
            next.startWithWindows |= keepRunning_;
            setOptions(next);
            auto config = saver_.config();
            config.saving = true;
            config.later = false;
            saver_.setConfig(config);
        }
    }
    // The game writes its arena names here each time it has read them.
    std::error_code error;
    const auto names = folders_.data / "Ascend-arenas.txt";
    if (const auto time = fs::last_write_time(names, error); !error && time != arenasRead_) {
        arenasRead_ = time;
        auto arenas = std::make_shared<std::vector<FreeplayArena>>();
        std::ifstream in(names);
        for (std::string line; std::getline(in, line);)
            if (const auto tab = line.find('\t'); tab != std::string::npos) arenas->push_back({line.substr(0, tab), line.substr(tab + 1), true});
        if (!arenas->empty()) arenas_ = std::move(arenas);
    }
}

// The engine only listens for finished matches while they count towards something.
void Hub::countMatches()
{
    const auto status = saver_.status();
    const bool wanted = status.signedIn && saver_.config().saving;
    if (std::exchange(countingMatches_, wanted) != wanted && host_.engine) host_.engine(wanted ? "matches\t1" : "matches\t0");
}

void Hub::heard(const std::string& line)
{
    std::vector<std::string> parts;
    std::stringstream in(line);
    for (std::string part; std::getline(in, part, '\t');) parts.push_back(part);
    parts.resize(std::max<std::size_t>(parts.size(), 3));
    const auto& word = parts[0];
    if (word == "stores") epic = parts[1] == "1", steam = parts[2] == "1";
    else if (word == "mode") {
        game_ = parts[1] == "offline" ? Game::offline : parts[1] == "online" ? Game::online : parts[1] == "closed" ? Game::closed : Game::unknown;
        if ((game_ == Game::offline || game_ == Game::online) && !resultBad_) result_.clear(); // The game is up, so "starting" is over.
    }
    else if (word == "desktop") desktopShortcut_ = parts[1] == "1";
    else if (word == "update") updateVersion_ = parts[1];
    else if (word == "switching") {
        switching = true;
        step_ = parts[1] == "update" ? "Updating Ascend" : parts[1] == "online" ? "Switching to online" : "Switching to offline";
        stepDetail_.clear();
        result_.clear();
        if (parts[1] == "online") dropWatch();
    } else if (word == "step") {
        step_ = parts[1];
        stepDetail_ = parts[2];
        leaveWatch(true); // A store that is updating can hold the game back longer than a request lasts.
    } else if (word == "done" || word == "cancelled" || word == "failed") {
        switching = false;
        step_.clear();
        resultBad_ = word == "failed";
        result_ = word == "cancelled" ? "Cancelled." : parts[1];
        if (word == "done") leaveWatch(true);
        else dropWatch();
        watch_.reset();
        if (resultBad_) show(Page::play);
    } else if (word == "match") {
        auto id = parts[1];
        std::erase(id, '-');
        for (auto& c : id) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        saver_.matchEnded(id);
        // Epic's list holds 20 matches. Anything older than that is gone for good.
        if (const int waiting = saver_.status().unsaved; waiting >= 18 && host_.engine)
            host_.engine("card\t" + std::to_string(std::min(waiting, 20)) + " of 20 replay slots used\tClose Rocket League to save your replays.");
    }
}

void Hub::gotKey(const std::string& code)
{
    if (code.empty() || signingIn_ || !settingUp_) return;
    awaitingKey_ = pasteRefused_ = false;
    signingIn_ = true;
    if (host_.readKey) host_.readKey(false);
    saver_.signIn(code);
    if (host_.toFront) host_.toFront();
}

// ---- Watching a replay ----

void Hub::PlayReplayFile(const fs::path& file, float seconds, std::string player)
{
    watch_ = WatchRequest{file, seconds, std::move(player)};
    if (game_ == Game::closed || game_ == Game::offline) startWatching();
    else askRestart_ = true; // Online, or still starting: either way the game would have to restart.
}

void Hub::startWatching()
{
    leaveWatch(false);
    if (game_ == Game::offline) {
        watch_.reset();
        if (host_.gameToFront) host_.gameToFront();
    } else if (!switching && host_.engine) host_.engine("offline");
}

void Hub::leaveWatch(bool refresh)
{
    if (!watch_ || folders_.shared.empty()) return;
    const auto where = folders_.shared / "watch.txt";
    const long long now = std::time(nullptr);
    std::error_code error;
    // Gone means the game has already opened it.
    if (refresh && (now - watchLeft_ < 30 || !fs::exists(where, error))) return;
    if (leaveWatchRequest(where, *watch_, now)) watchLeft_ = now;
}

void Hub::dropWatch()
{
    if (!watch_ || folders_.shared.empty()) return;
    std::error_code error;
    fs::remove(folders_.shared / "watch.txt", error);
    watch_.reset();
}

} // namespace ascend::hub
