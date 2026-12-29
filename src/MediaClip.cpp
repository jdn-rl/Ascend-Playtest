#include "MediaClip.h"

#include <algorithm>
#include <cstring>

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace ascend::media {
namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

// COM and Media Foundation for as long as one worker thread needs them.
struct Platform {
    bool com = false, media = false;
    Platform()
    {
        com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        media = available() && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    }
    ~Platform()
    {
        if (media) MFShutdown();
        if (com) CoUninitialize();
    }
};

constexpr auto videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

ComPtr<IMFMediaType> typeOf(const GUID& major, const GUID& sub)
{
    ComPtr<IMFMediaType> type;
    if (FAILED(MFCreateMediaType(&type)) || FAILED(type->SetGUID(MF_MT_MAJOR_TYPE, major)) || FAILED(type->SetGUID(MF_MT_SUBTYPE, sub))) return {};
    return type;
}

// Copies one decoded picture into rows that start at the top, whatever way the decoder stores them.
bool copyPicture(IMFSample& sample, LONG stride, unsigned width, unsigned height, std::vector<std::uint8_t>& pixels)
{
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(sample.ConvertToContiguousBuffer(&buffer))) return false;
    pixels.resize(static_cast<std::size_t>(width) * height * 4);
    const auto copy = [&](const BYTE* row, LONG pitch) {
        for (unsigned y = 0; y < height; ++y, row += pitch) std::memcpy(pixels.data() + static_cast<std::size_t>(y) * width * 4, row, width * 4);
        for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    };
    ComPtr<IMF2DBuffer> picture;
    BYTE* start = nullptr;
    LONG pitch = 0;
    if (SUCCEEDED(buffer.As(&picture)) && SUCCEEDED(picture->Lock2D(&start, &pitch))) {
        copy(start, pitch);
        picture->Unlock2D();
        return true;
    }
    DWORD length = 0;
    if (FAILED(buffer->Lock(&start, nullptr, &length))) return false;
    const auto rows = static_cast<std::size_t>(std::abs(stride)) * height;
    if (length >= rows) copy(stride < 0 ? start + rows + stride : start, stride);
    buffer->Unlock();
    return length >= rows;
}

} // namespace

bool available()
{
    static const bool found = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)
        && LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return found;
}

// ---- Clips ----

void Clip::open(const std::filesystem::path& file)
{
    if (file == file_) return;
    close();
    file_ = file;
    failed_ = false;
    seconds_ = 0.f;
    asked_ = Clock::now();
    worker_ = std::thread([this, file] { run(file); });
}

void Clip::close()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
    std::lock_guard lock(mutex_);
    stop_ = fresh_ = false;
    newest_.clear();
    file_.clear();
}

bool Clip::frame(std::vector<std::uint8_t>& pixels, unsigned& width, unsigned& height)
{
    std::lock_guard lock(mutex_);
    asked_ = Clock::now();
    wake_.notify_all();
    if (!fresh_) return false;
    fresh_ = false;
    pixels = newest_;
    width = width_;
    height = height_;
    return true;
}

void Clip::run(std::filesystem::path file)
{
    const Platform platform;
    ComPtr<IMFSourceReader> reader;
    ComPtr<IMFMediaType> actual;
    UINT32 width = 0, height = 0;
    UINT32 shown = 0; // Rows of real picture. A 360 line video is decoded as 368, the last eight of them green.
    LONG stride = 0;
    // The size of the pictures, asked again if the video changes it part way.
    const auto measure = [&] {
        if (FAILED(reader->GetCurrentMediaType(videoStream, &actual))
            || FAILED(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height)) || !width || !height || width > 4096 || height > 4096) return false;
        UINT32 raw = 0;
        stride = SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &raw)) ? static_cast<LONG>(raw) : static_cast<LONG>(width * 4);
        MFVideoArea area{};
        shown = height;
        if (SUCCEEDED(actual->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof area, nullptr))
            && area.Area.cy > 0 && static_cast<UINT32>(area.Area.cy) < height) shown = static_cast<UINT32>(area.Area.cy);
        return true;
    };
    const auto start = [&] {
        ComPtr<IMFAttributes> options;
        if (!platform.media || FAILED(MFCreateAttributes(&options, 1)) || FAILED(options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE))
            || FAILED(MFCreateSourceReaderFromURL(file.c_str(), options.Get(), &reader))) return false;
        const auto wanted = typeOf(MFMediaType_Video, MFVideoFormat_RGB32);
        return wanted && SUCCEEDED(reader->SetCurrentMediaType(videoStream, nullptr, wanted.Get())) && measure();
    };
    if (!start()) { failed_ = true; return; }
    std::vector<std::uint8_t> pixels;
    auto began = Clock::now();
    bool first = true;
    for (;;) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(videoStream, 0, nullptr, &flags, &time, &sample))) { failed_ = true; return; }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            PROPVARIANT zero;
            PropVariantInit(&zero);
            zero.vt = VT_I8;
            if (first || FAILED(reader->SetCurrentPosition(GUID_NULL, zero))) { failed_ = first; return; }
            {
                // Clips fade out to black. Stay there 3 seconds before starting over, so a preview is easy to follow.
                std::unique_lock lock(mutex_);
                if (wake_.wait_for(lock, std::chrono::seconds(3), [&] { return stop_; })) return;
            }
            first = true;
            continue;
        }
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !measure()) { failed_ = true; return; }
        if (!sample || !copyPicture(*sample.Get(), stride, width, height, pixels)) continue;
        const auto due = std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(time * 100));
        if (first) { began = Clock::now() - due; first = false; }
        std::unique_lock lock(mutex_);
        wake_.wait_until(lock, began + due, [&] { return stop_; });
        // Nobody is looking: wait here, and carry on from this picture later.
        if (!stop_ && Clock::now() - asked_ > std::chrono::milliseconds(400)) {
            wake_.wait(lock, [&] { return stop_ || Clock::now() - asked_ < std::chrono::milliseconds(200); });
            began = Clock::now() - due;
        }
        if (stop_) return;
        pixels.resize(static_cast<std::size_t>(width) * shown * 4); // Top row first, so the padding is at the end.
        newest_.swap(pixels);
        width_ = width;
        height_ = shown;
        fresh_ = true;
        seconds_ = static_cast<float>(static_cast<double>(time) * 1e-7);
    }
}

} // namespace ascend::media
