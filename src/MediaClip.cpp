#include "MediaClip.h"

#include <algorithm>
#include <cstring>
#include <fstream>

#include <Windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <sapi.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xaudio2.h>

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
constexpr auto audioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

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

// Windows' speech voice, an English man if there is one.
ComPtr<ISpVoice> windowsVoice()
{
    ComPtr<ISpVoice> speech;
    if (FAILED(CoCreateInstance(__uuidof(SpVoice), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&speech)))) return {};
    ComPtr<ISpObjectTokenCategory> voices;
    ComPtr<IEnumSpObjectTokens> found;
    ComPtr<ISpObjectToken> token;
    if (SUCCEEDED(CoCreateInstance(__uuidof(SpObjectTokenCategory), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voices)))
        && SUCCEEDED(voices->SetId(SPCAT_VOICES, FALSE)) && SUCCEEDED(voices->EnumTokens(L"Language=409", L"Gender=Male", &found))
        && found && found->Next(1, &token, nullptr) == S_OK)
        speech->SetVoice(token.Get());
    return speech;
}

std::wstring wide(const std::string& words)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, words.data(), static_cast<int>(words.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(std::max(length, 0)), L'\0');
    if (length > 0) MultiByteToWideChar(CP_UTF8, 0, words.data(), static_cast<int>(words.size()), result.data(), length);
    return result;
}

} // namespace

bool available()
{
    static const bool found = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)
        && LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return found;
}

std::optional<Sound> decodeSound(std::span<const std::byte> file)
{
    const Platform platform;
    if (!platform.media || file.empty()) return {};
    ComPtr<IStream> memory;
    memory.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(file.data()), static_cast<UINT>(file.size())));
    ComPtr<IMFByteStream> bytes;
    ComPtr<IMFSourceReader> reader;
    if (!memory || FAILED(MFCreateMFByteStreamOnStream(memory.Get(), &bytes))) return {};
    if (ComPtr<IMFAttributes> about; SUCCEEDED(bytes.As(&about))) about->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"audio/mpeg");
    if (FAILED(MFCreateSourceReaderFromByteStream(bytes.Get(), nullptr, &reader))) return {};
    const auto wanted = typeOf(MFMediaType_Audio, MFAudioFormat_PCM);
    if (!wanted || FAILED(wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || FAILED(reader->SetCurrentMediaType(audioStream, nullptr, wanted.Get()))) return {};
    ComPtr<IMFMediaType> actual;
    UINT32 rate = 0, channels = 0;
    if (FAILED(reader->GetCurrentMediaType(audioStream, &actual)) || FAILED(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate))
        || FAILED(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || !rate || !channels) return {};
    Sound sound;
    sound.rate = rate;
    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(audioStream, 0, nullptr, &flags, nullptr, &sample))) return {};
        if (sample) {
            ComPtr<IMFMediaBuffer> buffer;
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &length))) return {};
            const auto* values = reinterpret_cast<const std::int16_t*>(data);
            for (DWORD i = 0; i < length / 2; i += channels) sound.samples.push_back(values[i]);
            buffer->Unlock();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    return sound.samples.empty() ? std::nullopt : std::optional{std::move(sound)};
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

// ---- Voice ----

std::uint64_t VoicePack::hash(std::string_view words)
{
    std::uint64_t value = 0xcbf29ce484222325ull;
    for (const unsigned char c : words) value = (value ^ c) * 0x100000001b3ull;
    return value;
}

bool VoicePack::load(const std::filesystem::path& file)
{
    lines_.clear();
    file_ = file;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    const auto size = input ? static_cast<std::uint64_t>(input.tellg()) : 0;
    input.seekg(0);
    char magic[4];
    std::uint32_t count = 0;
    if (!input.read(magic, 4) || std::memcmp(magic, "ASV1", 4) || !input.read(reinterpret_cast<char*>(&count), 4) || count > 20000) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint64_t key = 0;
        Entry entry{};
        if (!input.read(reinterpret_cast<char*>(&key), 8) || !input.read(reinterpret_cast<char*>(&entry), sizeof entry)
            || static_cast<std::uint64_t>(entry.offset) + entry.size > size) { lines_.clear(); return false; }
        lines_.emplace(key, entry);
    }
    return true;
}

float VoicePack::seconds(std::string_view words) const
{
    const auto found = lines_.find(hash(words));
    return found == lines_.end() ? 0.f : found->second.milliseconds / 1000.f;
}

std::vector<std::byte> VoicePack::read(std::string_view words) const
{
    const auto found = lines_.find(hash(words));
    if (found == lines_.end()) return {};
    std::vector<std::byte> data(found->second.size);
    std::ifstream input(file_, std::ios::binary);
    input.seekg(found->second.offset);
    if (!input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()))) return {};
    return data;
}

void Voice::say(std::string words, float volume)
{
    // A rewritten line never plays its old recording.
    if (auto mine = lines_.forRecording(words)) speak(std::move(*mine), volume);
    else record(std::move(words), volume);
}

void Voice::speak(std::string words, float volume)
{
    if (volume <= 0.f || words.empty()) { hush(); return; }
    start(std::move(words), volume, true);
}

void Voice::record(std::string words, float volume)
{
    if (volume <= 0.f || !pack_.has(words)) { hush(); return; }
    start(std::move(words), volume, false);
}

void Voice::start(std::string words, float volume, bool windows)
{
    if (!senseiSpeaks) return;
    {
        std::lock_guard lock(mutex_);
        next_ = std::move(words);
        volume_ = volume;
        windows_ = windows;
        waiting_ = true;
        hush_ = false;
        speaking_ = true;
        if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
    }
    wake_.notify_all();
}

void Voice::hush()
{
    {
        std::lock_guard lock(mutex_);
        if (!speaking_) return;
        waiting_ = false;
        hush_ = true;
    }
    wake_.notify_all();
}

void Voice::close()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
    std::lock_guard lock(mutex_);
    stop_ = waiting_ = hush_ = false;
    speaking_ = false;
}

void Voice::run()
{
    const Platform platform;
    ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* output = nullptr;
    const bool ready = platform.media && SUCCEEDED(XAudio2Create(engine.GetAddressOf()))
        && SUCCEEDED(engine->CreateMasteringVoice(&output, XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects));
    ComPtr<ISpVoice> speech; // Only made once a rewritten line is read.
    std::unique_lock lock(mutex_);
    while (!stop_) {
        if (!waiting_) {
            speaking_ = hush_ = false;
            wake_.wait(lock, [&] { return stop_ || waiting_; });
            continue;
        }
        waiting_ = hush_ = false;
        const auto words = std::move(next_);
        const float volume = volume_;
        const bool windows = windows_;
        lock.unlock();
        if (windows) {
            if (!speech) speech = windowsVoice();
            bool reading = false;
            if (speech) {
                speech->SetVolume(static_cast<USHORT>(std::min(volume, 1.f) * 100.f));
                // Never as markup: these are the player's own words.
                reading = SUCCEEDED(speech->Speak(wide(words).c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr));
            }
            speechFailed_ = !reading;
            lock.lock();
            while (reading && !stop_ && !waiting_ && !hush_) {
                lock.unlock();
                const bool done = speech->WaitUntilDone(15) == S_OK;
                lock.lock();
                if (done) reading = false;
            }
            if (reading) speech->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr); // Cut off.
            continue;
        }
        const auto file = ready ? pack_.read(words) : std::vector<std::byte>{};
        const auto sound = file.empty() ? std::nullopt : decodeSound(file);
        IXAudio2SourceVoice* source = nullptr;
        if (sound) {
            const WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, sound->rate, sound->rate * 2, 2, 16, 0};
            XAUDIO2_BUFFER buffer{};
            buffer.Flags = XAUDIO2_END_OF_STREAM;
            buffer.AudioBytes = static_cast<UINT32>(sound->samples.size() * 2);
            buffer.pAudioData = reinterpret_cast<const BYTE*>(sound->samples.data());
            if (SUCCEEDED(engine->CreateSourceVoice(&source, &format)) && source) {
                source->SetVolume(std::min(volume, 1.f));
                if (FAILED(source->SubmitSourceBuffer(&buffer)) || FAILED(source->Start())) { source->DestroyVoice(); source = nullptr; }
            }
        }
        lock.lock();
        while (source && !stop_ && !waiting_ && !hush_) {
            XAUDIO2_VOICE_STATE state{};
            source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!state.BuffersQueued) break;
            wake_.wait_for(lock, std::chrono::milliseconds(15));
        }
        if (source) {
            lock.unlock();
            source->DestroyVoice(); // Waits for the audio thread, so never with the lock held.
            lock.lock();
        }
    }
    speaking_ = false;
    lock.unlock();
    if (output) output->DestroyVoice();
}

} // namespace ascend::media
