#include "Performance.h"
#include "WinMmControllers.h"
#include "AscendTraining.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <Windows.h>
#include <Xinput.h>

#include "bakkesmod/wrappers/SettingsWrapper.h"
#include "bakkesmod/wrappers/PlayerControllerWrapper.h"

namespace {

std::optional<training::ShotDirection> shotDirection(std::string_view action)
{
    std::string name;
    for (const unsigned char c : action) {
        if (std::isalnum(c)) {
            name += static_cast<char>(std::tolower(c));
        }
    }

    const auto has = [&](std::string_view text) { return name.find(text) != std::string::npos; };
    if (name == "nextshot" || name == "editornextround" || name == "editorprevround"
        || name == "previousshot" || name == "prevshot" || has("training")
        || has("customtrain")) {
        if (has("next")) {
            return training::ShotDirection::next;
        }
        if (has("prev")) {
            return training::ShotDirection::previous;
        }
    }
    return std::nullopt;
}

// Custom Training's Mirror Shot, which flips the setup in Freestyle.
constexpr std::string_view mirrorAction = "TrainingMirrorShot";

// Each of these happens once a press, however many names the game and Windows give the button.
std::optional<std::size_t> pressSlot(const std::optional<training::ShotDirection>& direction, bool mirror)
{
    if (mirror) return 2;
    if (direction) return *direction == training::ShotDirection::next ? 0 : 1;
    return std::nullopt;
}

bool resetAction(std::string_view action)
{
    return action == "ResetTraining" || action == "ResetShot" || action == "TrainingReset"
        || action == "FreePlayReset" || action == "ResetBall" || action == "TrainingEditorReset";
}

int virtualKey(std::string_view key)
{
    if (key.size() == 1 && std::isalnum(static_cast<unsigned char>(key[0]))) {
        return std::toupper(static_cast<unsigned char>(key[0]));
    }
    if (key.size() >= 2 && key.size() <= 3 && key.front() == 'F'
        && std::all_of(key.begin() + 1, key.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        const int number = std::stoi(std::string(key.substr(1)));
        return number >= 1 && number <= 24 ? VK_F1 + number - 1 : 0;
    }
    if (key == "LeftMouseButton") return VK_LBUTTON;
    if (key == "RightMouseButton") return VK_RBUTTON;
    if (key == "MiddleMouseButton") return VK_MBUTTON;
    if (key == "ThumbMouseButton") return VK_XBUTTON1;
    if (key == "ThumbMouseButton2") return VK_XBUTTON2;
    if (key == "LeftShift") return VK_LSHIFT;
    if (key == "RightShift") return VK_RSHIFT;
    if (key == "Tab") return VK_TAB;
    if (key == "Enter") return VK_RETURN;
    if (key == "Left") return VK_LEFT;
    if (key == "Right") return VK_RIGHT;
    if (key == "Up") return VK_UP;
    if (key == "Down") return VK_DOWN;
    if (key == "BackSpace" || key == "Backspace") return VK_BACK;
    if (key == "Home") return VK_HOME;
    if (key == "End") return VK_END;
    if (key == "Insert") return VK_INSERT;
    if (key == "PageUp") return VK_PRIOR;
    if (key == "PageDown") return VK_NEXT;
    if (key == "Space" || key == "SpaceBar") return VK_SPACE;
    if (key == "Delete") return VK_DELETE;
    if (key.starts_with("Num ") && key.size() == 5) {
        const char digit = key.back();
        if (digit >= '0' && digit <= '9') return VK_NUMPAD0 + (digit - '0');
    }
    constexpr std::pair<std::string_view, int> extraKeys[]{
        {"Num +", VK_ADD}, {"Num -", VK_SUBTRACT}, {"Num *", VK_MULTIPLY}, {"Num /", VK_DIVIDE},
        {"Num .", VK_DECIMAL}, {"`", VK_OEM_3}, {"-", VK_OEM_MINUS}, {"=", VK_OEM_PLUS},
        {"[", VK_OEM_4}, {"]", VK_OEM_6}, {"\\", VK_OEM_5}, {";", VK_OEM_1},
        {"'", VK_OEM_7}, {",", VK_OEM_COMMA}, {".", VK_OEM_PERIOD}, {"/", VK_OEM_2}
    };
    for (const auto& [name, vk] : extraKeys) {
        if (key == name) return vk;
    }
    return 0;
}

WORD gamepadButton(std::string_view key)
{
    if (key.ends_with("DPad_Left") || key.ends_with("DPadLeft")) return XINPUT_GAMEPAD_DPAD_LEFT;
    if (key.ends_with("DPad_Right") || key.ends_with("DPadRight")) return XINPUT_GAMEPAD_DPAD_RIGHT;
    if (key.ends_with("DPad_Up") || key.ends_with("DPadUp")) return XINPUT_GAMEPAD_DPAD_UP;
    if (key.ends_with("DPad_Down") || key.ends_with("DPadDown")) return XINPUT_GAMEPAD_DPAD_DOWN;
    if (key.ends_with("_LeftShoulder") || key.ends_with("_LeftBumper")) return XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (key.ends_with("_RightShoulder") || key.ends_with("_RightBumper")) return XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (key.ends_with("_A") || key.ends_with("FaceButton_Bottom")) return XINPUT_GAMEPAD_A;
    if (key.ends_with("_B") || key.ends_with("FaceButton_Right")) return XINPUT_GAMEPAD_B;
    if (key.ends_with("_X") || key.ends_with("FaceButton_Left")) return XINPUT_GAMEPAD_X;
    if (key.ends_with("_Y") || key.ends_with("FaceButton_Top")) return XINPUT_GAMEPAD_Y;
    if (key.ends_with("_LeftThumbstick") || key.ends_with("_LeftThumbstickButton")) return XINPUT_GAMEPAD_LEFT_THUMB;
    if (key.ends_with("_RightThumbstick") || key.ends_with("_RightThumbstickButton")) return XINPUT_GAMEPAD_RIGHT_THUMB;
    return 0;
}

#include "PadButtons.inl"

constexpr auto suppressedBind = "rlt_power_ignore_freeplay";
constexpr auto nextShotCommand = "rlt_power_next";
constexpr std::array aerialNextKeyboard{"Right", "Three"};
constexpr std::array aerialNextController{"XboxTypeS_DPad_Right", "Gamepad_DPad_Right"};

const char* aerialBindingCommand(std::string_view key)
{
    return gamepadButton(key) ? suppressedBind : nextShotCommand;
}

bool rocketLeagueFocused()
{
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    return foregroundProcess == GetCurrentProcessId();
}

bool edge(bool down, bool& held)
{
    const bool pressed = down && !held;
    held = down;
    return pressed;
}

} // namespace

int AscendTraining::EngineKeyIndex(const std::string& name)
{
    return engineKeyIndices_.find(name, [this](const std::string& key) {
        return gameWrapper->GetFNameIndexByString(key);
    });
}

void AscendTraining::WarmKeyIndices()
{
    // These names are looked up for every player, and some don't exist in the
    // game. Pay for the scans while loading instead of during a shot.
    for (const auto* key : {"Left", "Right", "Three", "BackSpace", "XboxTypeS_DPad_Left", "XboxTypeS_DPad_Right",
                            "Gamepad_DPad_Left", "Gamepad_DPad_Right"}) EngineKeyIndex(key);
}

void AscendTraining::RefreshStaleShotBindings()
{
    // Binds only change while the game is interrupted by a menu or an overlay.
    if (shotBindingsStale_ && CanDrawGameplay()) RefreshShotBindings();
}

void AscendTraining::SuppressFreePlayBind(const std::string& key)
{
    if (key.empty() || key == "None" || key == "Invalid") return;
    const auto original = cvarManager->getBindStringForKey(key);
    if (!training::freePlayOnlyBind(original)) return;
    const auto saved = std::find_if(freePlayBindings_.begin(), freePlayBindings_.end(),
        [&](const auto& item) { return item.first == key; });
    if (saved == freePlayBindings_.end()) freePlayBindings_.emplace_back(key, original);
    else saved->second = original;
    cvarManager->setBind(key, suppressedBind);
}

// Launching, defending or passing the ball belongs to Freeplay. Every other mode owns the ball itself.
void AscendTraining::SuppressFreePlayBinds()
{
    for (const auto* key : {"Up", "Down", "Left", "Right", "XboxTypeS_DPad_Up", "XboxTypeS_DPad_Down",
                            "XboxTypeS_DPad_Left", "XboxTypeS_DPad_Right", "Gamepad_DPad_Up",
                            "Gamepad_DPad_Down", "Gamepad_DPad_Left", "Gamepad_DPad_Right"}) SuppressFreePlayBind(key);
    auto settings = gameWrapper->GetSettings();
    for (const auto& bindings : {settings.GetAllPCBindings(), settings.GetAllGamepadBindings()})
        for (const auto& [first, second] : bindings) {
            SuppressFreePlayBind(first);
            SuppressFreePlayBind(second);
        }
}

// Rings and Mechanics Lab run without shot bindings, so they switch these off on their own.
void AscendTraining::HoldFreePlayBinds()
{
    const bool wanted = rings_ || mechanicsLab_.isRunning();
    if (wanted && (!freePlayBindsHeld_ || shotBindingsStale_) && CanDrawGameplay()) {
        SuppressFreePlayBinds();
        freePlayBindsHeld_ = true;
        shotBindingsStale_ = false;
    } else if (!wanted && std::exchange(freePlayBindsHeld_, false)
        && !defense_ && !freestyle_ && progress_.playlist.phase() != training::Phase::shooting) RestoreFreePlayBindings();
}

void AscendTraining::RefreshShotBindings()
{
    training::perf::Scope profile("RefreshShotBindings");
    auto previousBindings = std::move(shotBindings_);
    shotBindings_.clear();
    SuppressFreePlayBinds();

    auto settings = gameWrapper->GetSettings();
    const auto addKey = [this, &previousBindings](const std::string& name, std::optional<training::ShotDirection> direction,
                                                  bool mirror = false) {
        if (name.empty() || name == "None" || name == "Invalid") {
            return;
        }
        const auto existing = std::find_if(shotBindings_.begin(), shotBindings_.end(),
            [&](const ShotBinding& binding) { return binding.name == name; });
        if (existing != shotBindings_.end()) {
            if (direction) existing->direction = direction;
            existing->mirror |= mirror;
            return;
        }
        const int key = EngineKeyIndex(name);
        if (key > 0 || virtualKey(name) || gamepadButton(name)) {
            const auto prior = std::ranges::find(previousBindings, name, &ShotBinding::name);
            const bool held = prior != previousBindings.end() ? prior->held : key > 0 && gameWrapper->IsKeyPressed(key);
            shotBindings_.push_back({key, name, direction, held, mirror});
        }
    };

    // A Mirror Shot set in Settings takes the place of the game's own, on its device.
    const bool mirrors = MirrorsShots();
    const int mirrorKey = progress_.applied.mirrorKey;
    const std::string ownMirrorKey = mirrors && mirrorKey >= 0 && mirrorKey < static_cast<int>(training::menuKeys.size())
        ? training::menuKeys[mirrorKey] : "";
    const auto ownMirrorPad = mirrors ? menuButtonMasks.at(progress_.applied.mirrorButton) : 0u;
    runRestartMask_ = menuButtonMasks.at(progress_.applied.restartButton);

    const auto loadDevice = [&](const auto& bindings, bool ownMirror,
                                std::initializer_list<const char*> nextDefaults,
                                std::initializer_list<const char*> previousDefaults,
                                std::initializer_list<const char*> mirrorDefaults) {
        bool foundNext = false;
        bool foundPrevious = false;
        bool foundMirror = false;
        for (const auto& [first, second] : bindings) {
            if (mirrors && !ownMirror && (first == mirrorAction || second == mirrorAction)) {
                addKey(first == mirrorAction ? second : first, std::nullopt, true);
                foundMirror = true;
                continue;
            }
            const auto actionFirst = shotDirection(first);
            const auto actionSecond = shotDirection(second);
            if (const auto direction = actionFirst ? actionFirst : actionSecond) {
                addKey(actionFirst ? second : first, *direction);
                foundNext |= *direction == training::ShotDirection::next;
                foundPrevious |= *direction == training::ShotDirection::previous;
            } else if (resetAction(first) || resetAction(second)) {
                addKey(resetAction(first) ? second : first, std::nullopt);
            }
        }

        for (const auto& [first, second] : bindings) {
            for (const auto* key : {&first, &second}) {
                const auto bind = cvarManager->getBindStringForKey(*key);
                if (bind.find("sv_training_next") != std::string::npos || bind == "rlt_power_next") {
                    addKey(*key, training::ShotDirection::next);
                    foundNext = true;
                } else if (bind.find("sv_training_prev") != std::string::npos || bind == "rlt_power_prev") {
                    addKey(*key, training::ShotDirection::previous);
                    foundPrevious = true;
                } else if (bind.find("rlt_power_retry") != std::string::npos
                           || bind.find("sv_training_reset") != std::string::npos) {
                    addKey(*key, std::nullopt);
                }
                if (DefenseOwnsReset() && (resetAction(first) || resetAction(second)
                    || bind.find("rlt_power_retry") != std::string::npos
                    || bind.find("sv_training_reset") != std::string::npos)) {
                    const auto saved = std::find_if(freePlayBindings_.begin(), freePlayBindings_.end(),
                        [&](const auto& item) { return item.first == *key; });
                    if (saved == freePlayBindings_.end() && !bind.empty() && bind != suppressedBind) {
                        freePlayBindings_.emplace_back(*key, bind);
                        cvarManager->setBind(*key, suppressedBind);
                    }
                }
            }
        }
        if (!foundNext) {
            for (const auto* key : nextDefaults) {
                addKey(key, training::ShotDirection::next);
            }
        }
        if (!foundPrevious) {
            for (const auto* key : previousDefaults) {
                addKey(key, training::ShotDirection::previous);
            }
        }
        if (mirrors && !ownMirror && !foundMirror) {
            for (const auto* key : mirrorDefaults) {
                addKey(key, std::nullopt, true);
            }
        }
    };
    loadDevice(settings.GetAllPCBindings(), !ownMirrorKey.empty(), {"Right"}, {"Left"}, {"Down"});
    loadDevice(settings.GetAllGamepadBindings(), ownMirrorPad != 0, {"XboxTypeS_DPad_Right", "Gamepad_DPad_Right"},
               {"XboxTypeS_DPad_Left", "Gamepad_DPad_Left"}, {"XboxTypeS_DPad_Down", "Gamepad_DPad_Down"});
    if (DefenseOwnsReset()) {
        for (const auto* key : {"Right", "XboxTypeS_DPad_Right", "Gamepad_DPad_Right"})
            addKey(key, training::ShotDirection::next);
        for (const auto* key : {"Left", "XboxTypeS_DPad_Left", "Gamepad_DPad_Left"})
            addKey(key, training::ShotDirection::previous);
    }
    if (defense_ || freestyle_ || attemptSettings_.aerial()) {
        // Dispatch short keyboard presses through BakkesMod. Poll controllers
        // through the same engine and physical input paths as Previous Shot.
        const auto install = [this](const char* key) {
            const auto* command = aerialBindingCommand(key);
            const auto original = cvarManager->getBindStringForKey(key);
            if (original == command) return;
            const auto saved = std::find_if(aerialNextBindings_.begin(), aerialNextBindings_.end(),
                [key](const auto& binding) { return binding.first == key; });
            if (saved == aerialNextBindings_.end()) aerialNextBindings_.emplace_back(key, original);
            else saved->second = original;
            cvarManager->setBind(key, command);
        };
        for (const auto* key : aerialNextKeyboard) if (ownMirrorKey != key) install(key);
        for (const auto* key : aerialNextController) {
            install(key);
            addKey(key, training::ShotDirection::next);
        }
        std::erase_if(shotBindings_, [](const auto& binding) {
            return std::ranges::find(aerialNextKeyboard, binding.name) != aerialNextKeyboard.end();
        });
    }
    if (!ownMirrorKey.empty()) addKey(ownMirrorKey, std::nullopt, true);
    if (ownMirrorPad) {
        // Whatever else that button did here, it mirrors now.
        std::erase_if(shotBindings_, [&](const auto& binding) { return gamepadButton(binding.name) == ownMirrorPad; });
        const auto prior = std::ranges::find(previousBindings, std::string_view{"AscendMirrorPad"}, &ShotBinding::name);
        shotBindings_.push_back({0, "AscendMirrorPad", std::nullopt,
            prior != previousBindings.end() && prior->held, true, ownMirrorPad});
    }
    if (std::none_of(shotBindings_.begin(), shotBindings_.end(),
                     [](const ShotBinding& binding) { return !binding.direction && !binding.mirror; })) {
        addKey("BackSpace", std::nullopt);
    }
    shotBindingsStale_ = false;
}

void AscendTraining::RestoreFreePlayBindings()
{
    for (const auto& [key, original] : aerialNextBindings_) {
        if (cvarManager->getBindStringForKey(key) != aerialBindingCommand(key)) continue;
        if (original.empty()) cvarManager->removeBind(key);
        else cvarManager->setBind(key, original);
    }
    aerialNextBindings_.clear();
    for (const auto& [key, original] : freePlayBindings_) {
        if (cvarManager->getBindStringForKey(key) == suppressedBind) cvarManager->setBind(key, original);
    }
    freePlayBindings_.clear();
}

void AscendTraining::SuppressMenuBinds()
{
    if (InOnlineMatch()) return;
    const auto suppressKey = [this](const std::string& key) {
        if (key.empty() || key == "None" || key == "Invalid") return;
        const auto original = cvarManager->getBindStringForKey(key);
        if (original.empty() || original == suppressedBind
            || original.find("togglemenu rl_power_shots") != std::string::npos) return;
        const auto saved = std::find_if(menuSuppressedBindings_.begin(), menuSuppressedBindings_.end(),
            [&](const auto& item) { return item.first == key; });
        if (saved == menuSuppressedBindings_.end()) menuSuppressedBindings_.emplace_back(key, original);
        else saved->second = original;
        cvarManager->setBind(key, suppressedBind);
    };
    for (const auto* key : {
            "XboxTypeS_DPad_Up", "XboxTypeS_DPad_Down", "XboxTypeS_DPad_Left", "XboxTypeS_DPad_Right",
            "Gamepad_DPad_Up", "Gamepad_DPad_Down", "Gamepad_DPad_Left", "Gamepad_DPad_Right",
            "XboxTypeS_A", "XboxTypeS_B", "XboxTypeS_X", "XboxTypeS_Y",
            "XboxTypeS_LeftShoulder", "XboxTypeS_RightShoulder",
            "XboxTypeS_LeftThumbStick", "XboxTypeS_RightThumbStick",
            "XboxTypeS_Back", "XboxTypeS_Start", "XboxTypeS_LeftTrigger", "XboxTypeS_RightTrigger"}) {
        suppressKey(key);
    }
    auto settings = gameWrapper->GetSettings();
    for (const auto& [first, second] : settings.GetAllGamepadBindings()) {
        for (const auto& candidate : {first, second}) {
            if (candidate.starts_with("XboxTypeS_") || candidate.starts_with("Gamepad_")) {
                suppressKey(candidate);
            }
        }
    }
    for (const auto& [first, second] : settings.GetAllPCBindings()) {
        suppressKey(first);
        suppressKey(second);
    }
}

void AscendTraining::RestoreMenuBinds()
{
    for (const auto& [key, original] : menuSuppressedBindings_) {
        if (cvarManager->getBindStringForKey(key) == suppressedBind) cvarManager->setBind(key, original);
    }
    menuSuppressedBindings_.clear();
}

bool AscendTraining::CanNavigate() const
{
    if (progress_.summaryReady) return false;
    if (defense_) return CanNavigateDefense();
    if (freestyle_) return !menuInputSuppressed_ && !InOnlineMatch() && !gameWrapper->IsInCustomTraining()
        && (FreestyleAfterGoal() || (!GamePaused() && InPractice()));
    if (attemptSettings_.mode == 3 && survivalHearts_ <= 0) return false;
    const auto phase = progress_.playlist.phase();
    return (phase == training::Phase::shooting || phase == training::Phase::afterGoal)
        && !menuInputSuppressed_ && (phase == training::Phase::afterGoal || !GamePaused())
        && !InOnlineMatch() && !gameWrapper->IsInCustomTraining();
}

void AscendTraining::StartControllerPolling()
{
    controllerPoller_.start([nextDetection = std::chrono::steady_clock::time_point{}, playStation = false]() mutable {
        training::ControllerSample sample;
        sample.focused = rocketLeagueFocused();
        if (sample.focused) {
            const auto now = std::chrono::steady_clock::now();
            sample.buttons = pressedControllerButtons(sample.xinput, sample.rightStickY, sample.shotButtons, now);
            if (now >= nextDetection) {
                playStation = !sample.xinput && hasPlayStationPad();
                nextDetection = now + std::chrono::seconds(2);
            }
            sample.playStation = playStation;
        }
        return sample;
    });
}

void AscendTraining::PollMenuBindings(const Settings& settings)
{
    training::perf::Scope profile("PollMenuBindings");
    const auto now = std::chrono::steady_clock::now();
    const auto key = training::menuKeys.at(settings.menuKey);
    const bool focused = inputFocused_ = rocketLeagueFocused();
    const auto keyDown = [&](int vk) { return focused && (GetAsyncKeyState(vk) & 0x8000) != 0; };

    const bool keyboardDown = keyDown(virtualKey(key));
    if (previousMenuKey_ != settings.menuKey) {
        previousMenuKey_ = settings.menuKey;
        menuKeyHeld_ = keyboardDown;
    }

    const bool open = menuOpen_.load();
    const auto capture = open ? bindingCapture_.load() : BindingCapture::none;
    const auto pad = controllerPoller_.latest();
    const bool padCurrent = focused && pad.current(now);
    const auto rightStickY = padCurrent ? pad.rightStickY : 0.f;
    shotControllerButtons_ = padCurrent ? pad.shotButtons | (pad.buttons & (leftTrigger | rightTrigger)) : 0;
    auto buttons = padCurrent ? pad.buttons : 0u;
    if (!focused) {
        menuViewportButtons_ = 0;
        menuViewportObserved_ = 0;
    }
    if (padCurrent) playStationGlyphs_ = pad.playStation;
    if (focused && (!padCurrent || !pad.xinput)) {
        const auto observed = menuViewportObserved_.load();
        const auto held = menuViewportButtons_.load();
        for (std::size_t i = 1; i < engineControllerKeys_.size(); ++i) {
            const auto bit = 1u << i;
            if ((held & bit) || (!(observed & bit) && engineControllerKeys_[i] > 0
                && gameWrapper->IsKeyPressed(engineControllerKeys_[i])))
                buttons |= menuButtonMasks[i];
        }
    }
    padButtonsHeld_ = buttons;
    const auto menuButton = menuButtonMasks.at(settings.controllerButton);
    const bool reserveChecklistLeft = training::developerFeaturesEnabled() && !InOnlineMatch();
    const bool leftDown = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
    const bool checklistAvailable = reserveChecklistLeft && focused && capture == BindingCapture::none
        && (open ? !checklistHoldBlocked_ : !menuInputSuppressed_);
    const bool previousTapPending = checklistControllerHold_.pendingTap();
    const bool checklistHeld = checklistControllerHold_.update(leftDown, checklistAvailable, now);
    checklistLeftTap_ = checklistAvailable && !leftDown && previousTapPending;
    checklistLeftConsumed_ = leftDown && (checklistHeld || checklistLeftConsumed_);
    const bool controllerDown = (buttons & menuButton) != 0;
    const bool openKeyPressed = edge(keyboardDown, menuKeyHeld_);
    // The typing flag keeps its last value after the menu closes, so it only counts while the menu is open.
    const bool toggleKey = openKeyPressed && (!open || !menuWantTextInput_.load()) && !InOnlineMatch();
    const bool fromKey = !open && toggleKey;
    const bool closeFromKey = open && toggleKey;
    const bool escapeDown = keyDown(VK_ESCAPE);
    const bool escapePressed = edge(escapeDown, menuEscapeHeld_);
    const bool enterDown = keyDown(VK_RETURN);
    const bool fromEnter = edge(enterDown, playKeyHeld_) && open;
    const bool directionalShortcut = (menuButton & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN
        | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)) != 0;
    const bool canToggleController = !InOnlineMatch() && settings.controllerButton != 0
        && !(reserveChecklistLeft && menuButton == XINPUT_GAMEPAD_DPAD_LEFT)
        && (!open || (!directionalShortcut && settings.controllerButton != 11 && settings.controllerButton != 12));
    const bool controllerActive = focused && canToggleController
        && previousControllerButton_ == settings.controllerButton
        && open == menuWasOpen_ && !toggleKey && capture == BindingCapture::none;
    previousControllerButton_ = settings.controllerButton;
    const bool fromController = controllerMenuHold_.update(
        controllerDown, controllerActive, now);
    menuShortcutHoldProgress_ = fromController ? 0.f : controllerMenuHold_.progress();
    if (!open && controllerMenuHold_.peeked()) hudPeekUntil_ = now + std::chrono::milliseconds(300);
    const bool fromLobbyClick = !open && lobbyClickOpenRequested_.exchange(false);

    if (!open && !buttons && rightStickY == 0.f && !escapeDown && !keyboardDown
        && !enterDown && !keyDown(VK_LBUTTON) && !keyDown(VK_RBUTTON)) {
        menuInputSuppressed_ = false;
        menuViewportButtons_ = 0;
        menuViewportObserved_ = 0;
    }
    RefreshMenuInputHook();
    if (open || menuInputSuppressed_) SuppressMenuBinds();
    else RestoreMenuBinds();
    const bool menuInput = open && focused && capture == BindingCapture::none;
    const bool freePlayAllowed = menuInput && menuFreePlayAllowed_ && CanUseMenuFreePlay();
    const auto navigationButtons = (checklistAvailable || checklistLeftConsumed_) ? buttons & ~XINPUT_GAMEPAD_DPAD_LEFT : buttons;
    auto menuEvents = menuPad_.update(menuPadButtons(navigationButtons), menuInput, now, menuVolumeFocused_, freePlayAllowed);
    menuAcceptHeld_ = menuPad_.acceptHeld();
    if (menuInput && checklistLeftTap_) menuEvents |= training::menuLeft;
    menuFreePlayProgress_ = menuPad_.freePlayProgress();
    menuScrollAxis_ = menuInput ? rightStickY : 0.f;
    if (menuEvents || (menuInput && (rightStickY != 0 || menuPad_.freePlayHeld()))) {
        menuUsingController_ = true;
        menuPadEvents_.fetch_or(menuEvents);
    }
    if (menuInput && escapePressed) menuPadEvents_.fetch_or(training::menuEscape);
    if (fromEnter && !toggleKey && capture == BindingCapture::none) {
        menuUsingController_ = false;
        menuPadEvents_.fetch_or(training::menuEnter);
    }
    if (!open || !focused || capture != BindingCapture::none) menuPadEvents_ = 0;

    if (benchmarkRun_.id) {
        training::benchmark::Binds binds;
        {
            std::lock_guard lock(benchmarkMutex_);
            binds = benchmarkHistory_.binds;
        }
        const bool live = !open && focused && capture == BindingCapture::none;
        PollBenchmarkOverrides(live && keyDown(virtualKey(training::menuKeys.at(binds.countKey % training::menuKeys.size()))),
            live && keyDown(virtualKey(training::menuKeys.at(binds.dontKey % training::menuKeys.size()))),
            live ? buttons : 0, menuButtonMasks.at(binds.countButton), menuButtonMasks.at(binds.dontButton));
    }
    const bool restartKeyDown = keyDown(virtualKey(training::menuKeys.at(settings.restartKey)));
    const bool restartButtonDown = (buttons & menuButtonMasks.at(settings.restartButton)) != 0;
    const bool restartPressed = edge(restartKeyDown, restartKeyHeld_);
    const bool notesPressed = edge(keyDown('N'), notesKeyHeld_);
    const bool linesPressed = edge(keyDown('B'), linesKeyHeld_);
    const bool markKeyPressed = edge(keyDown(virtualKey(training::menuKeys.at(settings.markKey))), markKeyHeld_);
    const bool markButtonPressed = edge((buttons & menuButtonMasks.at(settings.markButton)) != 0, markButtonHeld_);
    const bool ringsRun = rings_ && !progress_.summaryReady && !menuInputSuppressed_ && InPractice() && !GamePaused();
    const bool canRestart = !open && focused && capture == BindingCapture::none
        && !(reserveChecklistLeft && menuButtonMasks.at(settings.restartButton) == XINPUT_GAMEPAD_DPAD_LEFT)
        && (ringsRun || (!defense_ && !freestyle_ && CanNavigate() && !dailyActive_ && attemptSettings_.mode >= 2));
    const bool restartHeld = restartControllerHold_.update(restartButtonDown, canRestart, now);
    restartShortcutHoldProgress_ = restartHeld ? 0.f : restartControllerHold_.progress();
    bool controller = usingController_.load();
    if (auto player = gameWrapper->GetPlayerController()) gameUsesPad_ = controller = player.GetbUsingGamepad();
    if (fromKey || restartKeyDown) controller = false;
    else if ((controllerDown && controllerActive) || fromController || restartButtonDown || (!gameWrapper->IsInGame() && buttons)) controller = true;
    usingController_ = controller;
    menuHintButton_ = controller ? settings.controllerButton : 0;
    restartHintButton_ = controller ? settings.restartButton : 0;
    menuHint_ = controller ? std::string{} : key;
    restartHint_ = controller
        ? (restartHintButton_ ? "Reset Run" : "")
        : std::string{"Reset Run ["} + training::menuKeys.at(settings.restartKey) + "]";
    if (canRestart && (restartPressed || restartHeld)) {
        std::lock_guard lock(uiMutex_);
        pending_ = ringsRun ? Action::retry : Action::restartTimed;
    }
    const bool back = edge(keyDown(VK_XBUTTON1), mouseBackHeld_);
    const bool forward = edge(keyDown(VK_XBUTTON2), mouseForwardHeld_);
    if (menuOpen_ && (back || forward)) sideMouseNavigation_ = back ? -1 : 1;

    if (capture == BindingCapture::none || !focused) {
        lastBindingCapture_ = BindingCapture::none;
        captureBackSince_.reset();
        captureCancelProgress_ = 0.f;
    }
    if (capture == BindingCapture::none) {
        const bool notesAvailable = training::developerFeaturesEnabled() && focused && !InOnlineMatch()
            && (!open || !menuWantTextInput_.load());
        if (checklistHeld) {
            openStandaloneChecklist_ = !open;
            openChecklistRequested_ = true;
            menuUsingController_ = true;
            if (!open) {
                SuppressMenuBinds();
                menuOpenDevice_ = 1;
                cvarManager->executeCommand("togglemenu rl_power_shots", false);
            }
            return;
        } else if ((markKeyPressed || markButtonPressed) && training::developerFeaturesEnabled() && focused && !open && !menuInputSuppressed_
                   && savedReplay_ && gameWrapper->IsInReplay()) {
            MarkMistake(!markKeyPressed);
        } else if ((notesPressed || linesPressed) && notesAvailable) {
            // N opens the notes. B opens Sensei's lines, on whatever he has just said.
            if (notesPressed) {
                openStandaloneNotes_ = !open;
                openIdeasModalOnOpen_ = true;
            } else {
                openStandaloneLines_ = !open;
                openLinesRequested_ = true;
            }
            if (!open) {
                SuppressMenuBinds();
                menuOpenDevice_ = -1;
                cvarManager->executeCommand("togglemenu rl_power_shots", false);
            }
        } else if ((fromKey || fromLobbyClick || (!open && fromController)) && !InOnlineMatch()) {
            SuppressMenuBinds();
            menuOpenDevice_ = fromController ? 1 : -1;
            cvarManager->executeCommand("togglemenu rl_power_shots", false);
        } else if (open && (closeFromKey || fromController)) {
            menuPadEvents_.fetch_or(training::menuEscape | training::menuClose);
        }
        const bool l3Down = training::developerFeaturesEnabled() && !open && focused && !InOnlineMatch() && CanDrawGameplay()
            && !benchmarkRun_.id // There the left stick is Count It.
            && (defense_.has_value() || progress_.playlist.phase() == training::Phase::shooting
                || progress_.playlist.phase() == training::Phase::afterGoal)
            && ((buttons & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
        if (!l3Down) {
            l3FlagHoldStarted_.reset();
            l3FlagTriggered_ = false;
            l3FlagHoldProgress_ = 0.f;
        } else if (!l3FlagTriggered_) {
            if (!l3FlagHoldStarted_) l3FlagHoldStarted_ = now;
            const float heldSec = std::chrono::duration<float>(now - *l3FlagHoldStarted_).count();
            l3FlagHoldProgress_ = training::holdIndicator(heldSec, .65f);
            if (heldSec >= .65f) {
                l3FlagTriggered_ = true;
                l3FlagHoldProgress_ = 0.f;
                openFlagModalOnOpen_ = true;
                SuppressMenuBinds();
                menuOpenDevice_ = 1;
                cvarManager->executeCommand("togglemenu rl_power_shots", false);
            }
        }
        return;
    }
    if (!focused) return;

    // Ignore anything already held when capture begins. The old shortcut and
    // the newly assigned one must both be released before toggling the menu.
    const bool armed = capture == lastBindingCapture_;
    lastBindingCapture_ = capture;
    if (!armed) captureBackSince_.reset();
    captureCancelProgress_ = 0.f;
    const bool backPressed = armed && (buttons & XINPUT_GAMEPAD_B) && !(captureButtonsHeld_ & XINPUT_GAMEPAD_B);
    bool cancel = edge(keyDown(VK_ESCAPE), captureEscapeHeld_) && armed;
    const bool clear = edge(keyDown(VK_BACK), captureClearHeld_) && armed;
    int selected = -1;
    if (capturesKeyboard(capture)) {
        cancel |= backPressed;
        for (int i = 0; i < static_cast<int>(training::menuKeys.size()); ++i) {
            if (edge(keyDown(virtualKey(training::menuKeys[i])), captureKeysHeld_[i]) && armed && selected < 0) {
                selected = i;
            }
        }
    } else {
        const auto pressed = armed ? (buttons & ~captureButtonsHeld_) & ~XINPUT_GAMEPAD_B : 0u;
        if (backPressed) captureBackSince_ = now;
        if (captureBackSince_) {
            if (!(buttons & XINPUT_GAMEPAD_B)) {
                selected = 12;
                captureBackSince_.reset();
            } else {
                const float fraction = std::chrono::duration<float>(now - *captureBackSince_).count() / .45f;
                captureCancelProgress_ = std::min(fraction, 1.f);
                cancel |= fraction >= 1.f;
            }
        }
        for (int i = 1; i < static_cast<int>(menuButtonMasks.size()); ++i) {
            if (pressed & menuButtonMasks[i]) {
                selected = i;
                break;
            }
        }
        if (clear) selected = 0;
    }
    captureButtonsHeld_ = buttons;
    if (!cancel && selected < 0) return;

    const bool benchmarkBind = capture == BindingCapture::countKeyboard || capture == BindingCapture::countController
        || capture == BindingCapture::dontKeyboard || capture == BindingCapture::dontController;
    if (benchmarkBind) {
        auto expected = capture;
        if (!bindingCapture_.compare_exchange_strong(expected, BindingCapture::none)) return;
        lastBindingCapture_ = BindingCapture::none;
        if (cancel) return;
        std::lock_guard lock(benchmarkMutex_);
        auto& binds = benchmarkHistory_.binds;
        (capture == BindingCapture::countKeyboard ? binds.countKey : capture == BindingCapture::dontKeyboard ? binds.dontKey
            : capture == BindingCapture::countController ? binds.countButton : binds.dontButton) = selected;
        SaveBenchmarks();
        return;
    }
    std::lock_guard lock(uiMutex_);
    auto expected = capture;
    if (bindingCapture_.compare_exchange_strong(expected, BindingCapture::none)) {
        lastBindingCapture_ = BindingCapture::none;
        if (!cancel) {
            if (capture == BindingCapture::keyboard) settings_.menuKey = selected;
            else if (capture == BindingCapture::controller) settings_.controllerButton = selected;
            else if (capture == BindingCapture::restartKeyboard) settings_.restartKey = selected;
            else if (capture == BindingCapture::mirrorKeyboard)
                settings_.mirrorKey = std::string_view{training::menuKeys[selected]} == "Backspace" ? -1 : selected;
            else if (capture == BindingCapture::mirrorController) settings_.mirrorButton = selected;
            else if (capture == BindingCapture::markKeyboard) settings_.markKey = selected;
            else if (capture == BindingCapture::markController) settings_.markButton = selected;
            else settings_.restartButton = selected;
            // A running session picks the change up at once.
            progress_.applied.mirrorKey = settings_.mirrorKey;
            progress_.applied.mirrorButton = settings_.mirrorButton;
            progress_.applied.restartButton = settings_.restartButton;
            shotBindingsStale_ = true;
        }
    }
}

void AscendTraining::PollShotBindings()
{
    training::perf::Scope profile("PollShotBindings");
    const bool usable = CanNavigate();
    const bool nativeRetryPlaced = std::exchange(nativeRetryPlaced_, false);
    const bool physicalInput = usable && inputFocused_;
    const auto buttons = physicalInput ? shotControllerButtons_ : 0u;
    bool leftTap = checklistLeftTap_;
    const auto forChecklist = [](const ShotBinding& binding) {
        return training::developerFeaturesEnabled() && gamepadButton(binding.name) == XINPUT_GAMEPAD_DPAD_LEFT;
    };
    std::array<bool, 3> down{}; // Next, previous and mirror, held since before this look.
    for (const auto& binding : shotBindings_)
        if (const auto slot = pressSlot(binding.direction, binding.mirror); slot && binding.held && !forChecklist(binding))
            down[*slot] = true;
    // Time Attack and Survival restart on a held button. Where Mirror Shot shares it, only a tap mirrors.
    const bool scoredRun = !defense_ && !freestyle_ && !dailyActive_ && attemptSettings_.mode >= 2;
    const auto now = std::chrono::steady_clock::now();
    bool tapped = false;
    for (auto& binding : shotBindings_) {
        const int vk = physicalInput ? virtualKey(binding.name) : 0;
        const std::uint32_t button = binding.pad ? binding.pad : gamepadButton(binding.name);
        const bool checklistKey = forChecklist(binding);
        const bool pressed = checklistKey ? (buttons & button) != 0 : (binding.key > 0 && gameWrapper->IsKeyPressed(binding.key))
            || (vk != 0 && (GetAsyncKeyState(vk) & 0x8000) != 0)
            || (buttons & button) != 0;
        if (binding.mirror && scoredRun && (button & runRestartMask_)) {
            if (pressed && !binding.held) binding.pressedAt = now;
            else if (!pressed && binding.held && usable && now - binding.pressedAt < std::chrono::milliseconds(300)
                && !std::exchange(tapped, true)) MirrorShot();
            binding.held = pressed;
            continue;
        }
        // Left is resolved on release so a hold can open Checklist. The engine can name the same button twice.
        if (usable && (checklistKey ? std::exchange(leftTap, false) : pressed && !binding.held)) {
            if (const auto slot = pressSlot(binding.direction, binding.mirror)) {
                if (!std::exchange(down[*slot], true)) {
                    if (binding.mirror) MirrorShot();
                    else if (!dailyActive_) RequestShot(*binding.direction);
                }
            } else if (defense_) {
                RetryDefense(true);
            } else if (freestyle_) {
                if (!nativeRetryPlaced) {
                    // In the goal or its replay, Reset Shot skips to another go at this setup.
                    if (FreestyleAfterGoal()) ChooseFreestyleSetup(freestyle_->placed);
                    else RestartFreestyle();
                }
            } else if (!nativeRetryPlaced) {
                CountManualShotReset();
                retryPending_ = true;
                navigation_.reset();
            }
        }
        binding.held = pressed;
    }
}

bool AscendTraining::MirrorsShots() const
{
    return freestyle_ ? !freestyle_->aim : (!defense_ && !dailyActive_ && !attemptSettings_.benchmark);
}

void AscendTraining::MirrorShot()
{
    if (freestyle_) {
        MirrorFreestyle();
        return;
    }
    if (!MirrorsShots() || !CanNavigate() || navigation_) return;
    const auto index = progress_.playlist.shot();
    if (index >= shotOrder_.size()) return;
    shotOrder_[index].mirrored = !shotOrder_[index].mirrored;
    CountManualShotReset(); // Flipping a shot under way gives it up, as Reset Shot does.
    retryPending_ = true;
}

void AscendTraining::RequestShot(training::ShotDirection direction)
{
    if (dailyActive_) return;
    if (defense_ && CanNavigateDefense()) {
        if (defense_->focused() && direction != training::ShotDirection::next) return;
        defense_->navigation = direction;
        return;
    }
    if (freestyle_) {
        if (CanNavigate()) StepFreestyleSetup(direction);
        return;
    }
    if (CanNavigate()) {
        navigation_ = direction;
        retryPending_ = false;
    }
}
