#pragma once

#include "bakkesmod/wrappers/Engine/EnumWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarWrapper.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>

namespace ascend {

// The game's "demolishes nobody" setting, or nothing if this game version names it differently.
inline std::optional<unsigned char> noDemoTarget()
{
    static const auto found = []() -> std::optional<unsigned char> {
        const auto targets = EnumWrapper::GetDemolishTargets();
        if (!targets) return std::nullopt;
        for (auto [value, label] : targets.GetPossibleValues()) {
            std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (label.find("none") != std::string::npos) return value;
        }
        return std::nullopt;
    }();
    return found;
}

inline void preventDemos(CarWrapper& car)
{
    if (const auto none = noDemoTarget(); none && car && car.GetDemolishTarget() != *none) car.SetDemolishTarget(*none);
}

// Keeps the player's car from demolishing a practice partner, and gives back the original setting.
class DemoGuard {
public:
    void hold(CarWrapper& car)
    {
        if (!car || (car_ == car.memory_address && saved_)) return;
        if (!noDemoTarget()) return;
        car_ = car.memory_address;
        saved_ = car.GetDemolishTarget();
        preventDemos(car);
    }
    void release(CarWrapper& car)
    {
        if (car && saved_ && car_ == car.memory_address) car.SetDemolishTarget(*saved_);
        saved_.reset();
        car_ = 0;
    }

private:
    std::uintptr_t car_ = 0;
    std::optional<unsigned char> saved_;
};

} // namespace ascend
