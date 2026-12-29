#pragma once

#include <windows.h>
#include <xinput.h>
#include <dinput.h>
#include <array>

namespace training::MenuInputHook {
void start();
void stop();
void ensureHooks();
void setSuppressed(bool value);
bool isSuppressed();

DWORD neutralizeXInputState(bool suppressed, DWORD result, XINPUT_STATE* state);
LONG axisCenter(LONG minimum, LONG maximum);
void neutralizeDirectInputJoystickState(DWORD bytes, void* state, const std::array<LONG, 8>& centers);
}
