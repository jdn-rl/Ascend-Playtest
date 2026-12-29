#include "DefenseRecordedTracks.h"

#include <cstring>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

extern "C" IMAGE_DOS_HEADER __ImageBase; // The program this is linked into, plugin DLL or test.

namespace defense::recorded {

bool loadSamples(SampleData data, std::initializer_list<std::span<Sample>> arrays)
{
    // data/*.bin holds Sample as it lies in memory; tools/replays/sample_data.py writes the same layout.
    static_assert(sizeof(Sample) == 60 && alignof(Sample) == 4);
    const auto module = reinterpret_cast<HMODULE>(&__ImageBase);
    const auto found = FindResourceW(module, MAKEINTRESOURCEW(static_cast<int>(data)), MAKEINTRESOURCEW(10)); // RT_RCDATA
    if (!found) return false;
    const auto loaded = LoadResource(module, found);
    const auto* bytes = loaded ? static_cast<const unsigned char*>(LockResource(loaded)) : nullptr;
    std::size_t wanted = 0;
    for (const auto& rows : arrays) wanted += rows.size_bytes();
    if (!bytes || SizeofResource(module, found) != wanted) return false;
    for (const auto& rows : arrays) {
        std::memcpy(rows.data(), bytes, rows.size_bytes());
        bytes += rows.size_bytes();
    }
    return true;
}

} // namespace defense::recorded
