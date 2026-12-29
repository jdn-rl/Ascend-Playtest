#pragma once

#include <chrono>
#include <vector>
#include <Windows.h>
#include <mmsystem.h>

namespace training {

class WinMmControllers {
public:
    template<class HandleState>
    void poll(bool readAxes, std::chrono::steady_clock::time_point now, HandleState handle)
    {
        const bool discover = now >= nextDiscovery_;
        if (discover) {
            devices_.resize(joyGetNumDevs());
            nextDiscovery_ = now + std::chrono::milliseconds(250);
        }
        for (UINT id = 0; id < devices_.size(); ++id) {
            auto& device = devices_[id];
            if (!discover && !device.connected) continue;
            JOYINFOEX state{};
            state.dwSize = sizeof(state);
            state.dwPOV = JOY_POVCENTERED;
            state.dwFlags = JOY_RETURNPOV;
            if (readAxes) state.dwFlags |= JOY_RETURNX | JOY_RETURNY | JOY_RETURNR | JOY_RETURNBUTTONS;
            device.connected = joyGetPosEx(id, &state) == JOYERR_NOERROR;
            if (!device.connected) {
                device.hasCaps = false;
                continue;
            }
            if (readAxes && (!device.hasCaps || discover))
                device.hasCaps = joyGetDevCapsW(id, &device.caps, sizeof(device.caps)) == JOYERR_NOERROR;
            handle(state, readAxes && device.hasCaps ? &device.caps : nullptr);
        }
    }

private:
    struct Device {
        JOYCAPSW caps{};
        bool hasCaps = false;
        bool connected = false;
    };
    std::vector<Device> devices_;
    std::chrono::steady_clock::time_point nextDiscovery_{};
};

} // namespace training
