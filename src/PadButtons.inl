// Reads the controllers Windows knows about and turns their buttons into menu input. Included in the anonymous
// namespace of ShotBindings.cpp and of the Ascend app's window.

constexpr uint32_t leftTrigger = 1u << 16;
constexpr uint32_t rightTrigger = 1u << 17;
constexpr std::array<uint32_t, training::controllerButtons.size()> menuButtonMasks{
    0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
    XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
    XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, leftTrigger, rightTrigger
};

// DirectInput-only pads expose the D-pad as a POV hat.
WORD povButtons(DWORD angle)
{
    if (angle >= 36000) return 0;
    const auto sector = ((angle + 2250) / 4500) % 8;
    WORD result = 0;
    if (sector == 7 || sector <= 1) result |= XINPUT_GAMEPAD_DPAD_UP;
    if (sector >= 1 && sector <= 3) result |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (sector >= 3 && sector <= 5) result |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (sector >= 5 && sector <= 7) result |= XINPUT_GAMEPAD_DPAD_LEFT;
    return result;
}

constexpr uint32_t stickUp = 1u << 18, stickDown = 1u << 19;
constexpr uint32_t stickLeft = 1u << 20, stickRight = 1u << 21;
constexpr uint32_t rightStickActive = 1u << 22;
constexpr uint32_t leftStickActive = 1u << 23;

uint32_t stickButtons(int x, int y)
{
    if (std::abs(x) >= std::abs(y) && std::abs(x) > 16000) return leftStickActive | (x < 0 ? stickLeft : stickRight);
    if (std::abs(y) > 16000) return leftStickActive | (y < 0 ? stickDown : stickUp);
    if (std::abs(x) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || std::abs(y) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE)
        return leftStickActive;
    return 0;
}

void readRightStick(float& vertical, int y)
{
    constexpr int deadzone = XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
    const float magnitude = std::clamp((std::abs(y) - deadzone) / (32767.f - deadzone), 0.f, 1.f);
    if (magnitude > std::abs(vertical)) vertical = std::copysign(magnitude, -static_cast<float>(y));
}

uint32_t sonyHidButtons(DWORD buttons)
{
    uint32_t mapped = 0;
    if (buttons & (1u << 0)) mapped |= XINPUT_GAMEPAD_X;
    if (buttons & (1u << 1)) mapped |= XINPUT_GAMEPAD_A;
    if (buttons & (1u << 2)) mapped |= XINPUT_GAMEPAD_B;
    if (buttons & (1u << 3)) mapped |= XINPUT_GAMEPAD_Y;
    if (buttons & (1u << 4)) mapped |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (buttons & (1u << 5)) mapped |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (buttons & (1u << 6)) mapped |= leftTrigger;
    if (buttons & (1u << 7)) mapped |= rightTrigger;
    if (buttons & (1u << 8)) mapped |= XINPUT_GAMEPAD_BACK;
    if (buttons & (1u << 9)) mapped |= XINPUT_GAMEPAD_START;
    if (buttons & (1u << 10)) mapped |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (buttons & (1u << 11)) mapped |= XINPUT_GAMEPAD_RIGHT_THUMB;
    return mapped;
}

uint32_t joystickButtons(bool readAxes, float& rightStickY, WORD& pov,
                         std::chrono::steady_clock::time_point now)
{
    static training::WinMmControllers controllers;
    uint32_t result = 0;
    controllers.poll(readAxes, now, [&](const JOYINFOEX& state, const JOYCAPSW* caps) {
        pov |= povButtons(state.dwPOV);
        if (!caps) return;
        const auto axis = [](DWORD value, UINT min, UINT max) {
            if (max <= min) return 0;
            return static_cast<int>(65534.0 * (static_cast<double>(value) - min) / (max - min) - 32767);
        };
        result |= stickButtons(axis(state.dwXpos, caps->wXmin, caps->wXmax),
                               -axis(state.dwYpos, caps->wYmin, caps->wYmax));
        if (caps->wCaps & JOYCAPS_HASR) readRightStick(rightStickY, -axis(state.dwRpos, caps->wRmin, caps->wRmax));
        if (caps->wMid == 0x054c) result |= sonyHidButtons(state.dwButtons);
    });
    return result;
}

uint32_t pressedControllerButtons(bool& hasXInput, float& rightStickY, std::uint16_t& shotButtons,
                                  std::chrono::steady_clock::time_point now)
{
    uint32_t buttons = 0;
    for (DWORD device = 0; device < XUSER_MAX_COUNT; ++device) {
        XINPUT_STATE state{};
        if (XInputGetState(device, &state) != ERROR_SUCCESS) continue;
        hasXInput = true;
        shotButtons |= state.Gamepad.wButtons;
        if (state.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) buttons |= leftTrigger;
        if (state.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) buttons |= rightTrigger;
        buttons |= stickButtons(state.Gamepad.sThumbLX, state.Gamepad.sThumbLY);
        readRightStick(rightStickY, state.Gamepad.sThumbRY);
        if (std::abs(static_cast<int>(state.Gamepad.sThumbRX)) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE
            || std::abs(static_cast<int>(state.Gamepad.sThumbRY)) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE)
            buttons |= rightStickActive;
    }
    WORD pov = 0;
    buttons |= joystickButtons(!hasXInput, rightStickY, pov, now);
    shotButtons |= pov;
    if (rightStickY != 0) buttons |= rightStickActive;
    return buttons | shotButtons;
}

bool hasPlayStationPad()
{
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0) return false;
    std::vector<RAWINPUTDEVICELIST> devices(count);
    const UINT read = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (read == UINT(-1)) return false;
    devices.resize(read);
    return std::ranges::any_of(devices, [](const RAWINPUTDEVICELIST& device) {
        if (device.dwType != RIM_TYPEHID) return false;
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT size = sizeof(info);
        return GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &size) != UINT(-1)
            && info.hid.dwVendorId == 0x054c && info.hid.usUsagePage == 1
            && (info.hid.usUsage == 4 || info.hid.usUsage == 5);
    });
}

unsigned menuPadButtons(uint32_t buttons)
{
    unsigned result = 0;
    if (buttons & (XINPUT_GAMEPAD_DPAD_UP | stickUp)) result |= training::menuUp;
    if (buttons & (XINPUT_GAMEPAD_DPAD_DOWN | stickDown)) result |= training::menuDown;
    if (buttons & (XINPUT_GAMEPAD_DPAD_LEFT | stickLeft)) result |= training::menuLeft;
    if (buttons & (XINPUT_GAMEPAD_DPAD_RIGHT | stickRight)) result |= training::menuRight;
    if (buttons & XINPUT_GAMEPAD_A) result |= training::menuAccept;
    if (buttons & XINPUT_GAMEPAD_B) result |= training::menuBack;
    if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) result |= training::menuTraining;
    if (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) result |= training::menuSettings;
    if (buttons & XINPUT_GAMEPAD_X) result |= training::menuMaps;
    if (buttons & XINPUT_GAMEPAD_Y) result |= training::menuPlay;
    if (buttons & XINPUT_GAMEPAD_START) result |= training::menuStart;
    if (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) result |= training::menuFavorite;
    if (buttons & leftTrigger) result |= training::menuAllArenas;
    if (buttons & rightTrigger) result |= training::menuFavoriteArenas;
    if (buttons & XINPUT_GAMEPAD_LEFT_THUMB) result |= training::menuFreePlay;
    return result;
}
