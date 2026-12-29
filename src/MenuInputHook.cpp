#include "MenuInputHook.h"
#include <delayimp.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

namespace training::MenuInputHook {
namespace {
std::atomic_bool suppressed{false};
std::atomic_uint inFlight{0};
struct InFlightGuard {
    InFlightGuard() { ++inFlight; }
    ~InFlightGuard() { --inFlight; }
};

struct Patch {
    void** slot;
    void* original;
    void* replacement;
};
std::mutex tableMutex, lifecycleMutex;
std::vector<Patch> patches;
bool running = false;
bool probedA = false, probedW = false;
HMODULE directInputModule = nullptr;
std::chrono::steady_clock::time_point nextScan{};

bool exchangeSlot(void** slot, void* from, void* to)
{
    DWORD protection;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) return false;
    const auto previous = InterlockedCompareExchangePointer(slot, to, from);
    DWORD ignored;
    VirtualProtect(slot, sizeof(void*), protection, &ignored);
    return previous == from;
}

// Called under tableMutex. Publish the original before exposing the callback.
void patchSlot(void** slot, void* replacement, void* expected = nullptr)
{
    if (!running || !*slot || *slot == replacement) return;
    for (const auto& p : patches) if (p.slot == slot) return;
    auto original = expected ? expected : *slot;
    patches.push_back({slot, original, replacement});
    if (!exchangeSlot(slot, original, replacement)) patches.pop_back();
}

template<class Fn>
Fn originalMethod(void* object, unsigned index)
{
    auto slot = *static_cast<void***>(object) + index;
    std::lock_guard lock(tableMutex);
    for (const auto& patch : patches)
        if (patch.slot == slot) return reinterpret_cast<Fn>(patch.original);
    return nullptr;
}

using Device = IDirectInputDevice8W;
// These four COM methods have identical A/W layouts and calling conventions.
bool isController(Device* device)
{
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(caps);
    if (FAILED(device->GetCapabilities(&caps))) return false;
    const auto type = GET_DIDEVICE_TYPE(caps.dwDevType);
    return type >= DI8DEVTYPE_JOYSTICK && type <= DI8DEVTYPE_1STPERSON;
}

HRESULT STDMETHODCALLTYPE readState(Device* device, DWORD bytes, void* state)
{
    InFlightGuard guard;
    const auto original = originalMethod<decltype(&readState)>(device, 9);
    if (!original) return DIERR_GENERIC;
    const auto result = original(device, bytes, state);
    if (!suppressed || FAILED(result) || !state ||
        (bytes != sizeof(DIJOYSTATE) && bytes != sizeof(DIJOYSTATE2)) || !isController(device))
        return result;
    DIDEVICEINSTANCEW info{};
    info.dwSize = sizeof(info);
    const bool sonyPad = SUCCEEDED(device->GetDeviceInfo(&info))
        && (info.guidProduct.Data1 & 0xffffu) == 0x054cu;
    std::array<LONG, 8> centers{};
    DIPROPDWORD mode{};
    mode.diph = {sizeof(mode), sizeof(mode.diph), 0, DIPH_DEVICE};
    const bool relative = SUCCEEDED(device->GetProperty(DIPROP_AXISMODE, &mode.diph))
        && mode.dwData == DIPROPAXISMODE_REL;
    for (DWORD axis = 0; !relative && axis < centers.size(); ++axis) {
        DIPROPRANGE range{};
        range.diph = {sizeof(range), sizeof(range.diph), axis * static_cast<DWORD>(sizeof(LONG)), DIPH_BYOFFSET};
        const bool hasRange = SUCCEEDED(device->GetProperty(DIPROP_RANGE, &range.diph));
        if (sonyPad && (axis == 3 || axis == 4)) {
            centers[axis] = hasRange ? range.lMin : 0;
        } else {
            centers[axis] = hasRange ? axisCenter(range.lMin, range.lMax) : 32768;
        }
    }
    neutralizeDirectInputJoystickState(bytes, state, centers);
    return result;
}

HRESULT STDMETHODCALLTYPE readData(Device* device, DWORD bytes, DIDEVICEOBJECTDATA* events,
                                   DWORD* count, DWORD flags)
{
    InFlightGuard guard;
    const auto original = originalMethod<decltype(&readData)>(device, 10);
    if (!original) return DIERR_GENERIC;
    if (!suppressed || !count || !isController(device))
        return original(device, bytes, events, count, flags);
    // Flush even on peek/count queries so hidden edges cannot replay after close.
    DWORD discarded = INFINITE;
    const auto result = original(device, bytes, nullptr, &discarded, 0);
    *count = 0;
    return SUCCEEDED(result) ? DI_OK : result;
}

using CreateDeviceFn = HRESULT (STDMETHODCALLTYPE*)(void*, REFGUID, void**, IUnknown*);
void hookDevice(void* device)
{
    auto table = *static_cast<void***>(device);
    std::lock_guard lock(tableMutex);
    patchSlot(table + 9, reinterpret_cast<void*>(&readState));
    patchSlot(table + 10, reinterpret_cast<void*>(&readData));
}
HRESULT STDMETHODCALLTYPE createDevice(void* root, REFGUID guid, void** out, IUnknown* outer)
{
    InFlightGuard guard;
    const auto original = originalMethod<CreateDeviceFn>(root, 3);
    if (!original) return DIERR_GENERIC;
    const auto result = original(root, guid, out, outer);
    if (SUCCEEDED(result) && out && *out) hookDevice(*out);
    return result;
}
void hookRoot(void* root)
{
    std::lock_guard lock(tableMutex);
    patchSlot(*static_cast<void***>(root) + 3, reinterpret_cast<void*>(&createDevice));
}

using Factory = decltype(&DirectInput8Create);
Factory originalFactory{};
HRESULT WINAPI createInput(HINSTANCE module, DWORD version, REFIID iid, void** out, IUnknown* outer)
{
    InFlightGuard guard;
    if (!originalFactory) return DIERR_GENERIC;
    const auto result = originalFactory(module, version, iid, out, outer);
    if (SUCCEEDED(result) && out && *out && (iid == IID_IDirectInput8W || iid == IID_IDirectInput8A))
        hookRoot(*out);
    return result;
}

template<class Root, class Instance, class DeviceType>
BOOL CALLBACK probeController(const Instance* instance, void* context)
{
    DeviceType* device{};
    if (SUCCEEDED(static_cast<Root*>(context)->CreateDevice(instance->guidInstance, &device, nullptr))) {
        hookDevice(device);
        device->Release();
    }
    return DIENUM_CONTINUE;
}
template<class Root, class Instance, class DeviceType>
bool probe(Factory factory, REFIID iid)
{
    Root* root{};
    if (FAILED(factory(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, iid,
                       reinterpret_cast<void**>(&root), nullptr))) return false;
    DeviceType* keyboard{};
    if (SUCCEEDED(root->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr))) {
        hookDevice(keyboard);
        keyboard->Release();
    }
    root->EnumDevices(DI8DEVCLASS_GAMECTRL, &probeController<Root, Instance, DeviceType>, root, DIEDFL_ATTACHEDONLY);
    hookRoot(root);
    root->Release();
    return true;
}

using XGetState = decltype(&XInputGetState);
constexpr const char* xLibraries[] = {"XINPUT1_3.dll", "xinput1_4.dll", "xinput9_1_0.dll"};
XGetState originalX[3]{};
template<int Library>
DWORD WINAPI getState(DWORD index, XINPUT_STATE* state) noexcept
{
    InFlightGuard guard;
    if (!originalX[Library]) return ERROR_DEVICE_NOT_CONNECTED;
    const auto result = originalX[Library](index, state);
    return neutralizeXInputState(suppressed, result, state);
}
constexpr XGetState replacements[] = {getState<0>, getState<1>, getState<2>};

void scanSlots(BYTE* image, DWORD imageSize, const char* dll, DWORD names, DWORD slots)
{
    int library = 0;
    while (library < 3 && _stricmp(dll, xLibraries[library])) ++library;
    if (library == 3 && _stricmp(dll, "DINPUT8.dll")) return;
    if (!slots) return;
    auto module = GetModuleHandleA(dll);
    if (!module) return;
    const char* function = library == 3 ? "DirectInput8Create" : "XInputGetState";
    auto iat = reinterpret_cast<IMAGE_THUNK_DATA*>(image + slots);
    auto lookup = reinterpret_cast<IMAGE_THUNK_DATA*>(image + names);
    const auto base = reinterpret_cast<ULONG_PTR>(image);
    std::lock_guard lock(tableMutex);
    for (unsigned i = 0; iat[i].u1.Function; ++i) {
        auto address = iat[i].u1.Function;
        // Let the host delay loader acquire its own module reference first.
        if (address >= base && address - base < imageSize) continue;
        if (names) {
            const auto entry = lookup[i].u1.Ordinal;
            if (IMAGE_SNAP_BY_ORDINAL(entry)) {
                if (library == 3 || IMAGE_ORDINAL(entry) != 2) continue;
            } else if (strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(image + entry)->Name, function)) continue;
        } else if (address != reinterpret_cast<ULONG_PTR>(GetProcAddress(module, function))) continue;
        auto slot = reinterpret_cast<void**>(&iat[i].u1.Function);
        // Distinct DLLs can export different implementations. Only group slots
        // that dispatch to the same original.
        if (library == 3) {
            if (!originalFactory) originalFactory = reinterpret_cast<Factory>(address);
            if (address == reinterpret_cast<ULONG_PTR>(originalFactory))
                patchSlot(slot, reinterpret_cast<void*>(&createInput), reinterpret_cast<void*>(address));
        } else {
            if (!originalX[library]) originalX[library] = reinterpret_cast<XGetState>(address);
            if (address == reinterpret_cast<ULONG_PTR>(originalX[library]))
                patchSlot(slot, reinterpret_cast<void*>(replacements[library]), reinterpret_cast<void*>(address));
        }
    }
}

void scanHost()
{
    auto image = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(image + dos->e_lfanew);
    const auto& header = nt->OptionalHeader;
    const auto imports = header.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (imports.VirtualAddress) {
        auto rows = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(image + imports.VirtualAddress);
        for (auto row = rows; row->Name; ++row)
            scanSlots(image, header.SizeOfImage, reinterpret_cast<char*>(image + row->Name),
                      row->OriginalFirstThunk, row->FirstThunk);
    }
    const auto delayed = header.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    if (delayed.VirtualAddress) {
        auto rows = reinterpret_cast<ImgDelayDescr*>(image + delayed.VirtualAddress);
        for (auto row = rows; row->rvaDLLName; ++row)
            if (row->grAttrs & dlattrRva)
                scanSlots(image, header.SizeOfImage, reinterpret_cast<char*>(image + row->rvaDLLName),
                          row->rvaINT, row->rvaIAT);
    }
}
} // namespace

DWORD neutralizeXInputState(bool block, DWORD result, XINPUT_STATE* state)
{
    if (block && result == ERROR_SUCCESS && state) state->Gamepad = {};
    return result;
}
LONG axisCenter(LONG minimum, LONG maximum)
{
    return static_cast<LONG>((static_cast<long long>(minimum) + maximum) / 2);
}
void neutralizeDirectInputJoystickState(DWORD bytes, void* state, const std::array<LONG, 8>& centers)
{
    if (!state || (bytes != sizeof(DIJOYSTATE) && bytes != sizeof(DIJOYSTATE2))) return;
    std::memset(state, 0, bytes);
    std::memcpy(state, centers.data(), sizeof(centers));
    static_assert(offsetof(DIJOYSTATE, rgdwPOV) == sizeof(centers));
    static_assert(offsetof(DIJOYSTATE2, rgdwPOV) == sizeof(centers));
    std::memset(static_cast<BYTE*>(state) + sizeof(centers), 0xff, 4 * sizeof(DWORD));
}
void setSuppressed(bool value) { suppressed = value; }
bool isSuppressed() { return suppressed; }

void ensureHooks()
{
    std::lock_guard lifecycle(lifecycleMutex);
    const auto now = std::chrono::steady_clock::now();
    if (!running || now < nextScan) return;
    nextScan = now + std::chrono::milliseconds(250);
    scanHost();
    if (!directInputModule) GetModuleHandleExW(0, L"dinput8.dll", &directInputModule);
    if (directInputModule && (!probedA || !probedW)) {
        auto factory = reinterpret_cast<Factory>(GetProcAddress(directInputModule, "DirectInput8Create"));
        if (!factory) return;
        if (!probedA) probedA = probe<IDirectInput8A, DIDEVICEINSTANCEA, IDirectInputDevice8A>(factory, IID_IDirectInput8A);
        if (!probedW) probedW = probe<IDirectInput8W, DIDEVICEINSTANCEW, IDirectInputDevice8W>(factory, IID_IDirectInput8W);
    }
}
void start()
{
    {
        std::scoped_lock lock(lifecycleMutex, tableMutex);
        running = true;
    }
    ensureHooks();
}
void stop()
{
    std::lock_guard lifecycle(lifecycleMutex);
    {
        std::lock_guard lock(tableMutex);
        running = false;
        suppressed = false;
        for (auto it = patches.rbegin(); it != patches.rend(); ++it)
            exchangeSlot(it->slot, it->replacement, it->original);
    }
    while (inFlight.load()) Sleep(1);
    std::lock_guard lock(tableMutex);
    patches.clear();
    originalFactory = nullptr;
    for (auto& fn : originalX) fn = nullptr;
    if (directInputModule) FreeLibrary(directInputModule);
    directInputModule = nullptr;
    probedA = probedW = false;
    nextScan = {};
}
}
