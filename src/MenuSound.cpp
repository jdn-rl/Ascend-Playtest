#include "MenuNavigation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <mutex>
#include <numbers>
#include <tuple>
#include <Windows.h>
#include <wrl/client.h>
#include <xaudio2.h>

namespace training {
namespace {

struct Cue {
    WAVEFORMATEX format{};
    std::vector<BYTE> samples;
    IXAudio2SourceVoice* voice = nullptr;
};

struct MenuAudio {
    std::mutex mutex;
    Microsoft::WRL::ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* output = nullptr;
    std::array<Cue, static_cast<std::size_t>(MenuSound::noGoal) + 1> cues;
    std::array<Cue, 17> rings; // Eight chime steps, the same eight as bullseyes, then the touch.
    std::array<Cue, 8> points; // Freestyle's gains, smallest first.
};

MenuAudio audio;

WAVEFORMATEX pcmFormat(int rate, int channels)
{
    const auto blockSize = static_cast<WORD>(channels * sizeof(std::int16_t));
    return {WAVE_FORMAT_PCM, static_cast<WORD>(channels), static_cast<DWORD>(rate),
        static_cast<DWORD>(rate) * blockSize, blockSize, 16, 0};
}

bool loadCue(Cue& cue, const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    char riff[12];
    if (!file.read(riff, sizeof(riff)) || std::memcmp(riff, "RIFF", 4) || std::memcmp(riff + 8, "WAVE", 4))
        return false;

    bool hasFormat = false;
    char chunk[8];
    while (file.read(chunk, sizeof(chunk))) {
        DWORD length;
        std::memcpy(&length, chunk + 4, sizeof(length));
        if (length > 1024 * 1024) return false;
        const auto next = file.tellg() + static_cast<std::streamoff>(length + (length & 1));
        if (std::memcmp(chunk, "fmt ", 4) == 0 && length >= 16) {
            if (!file.read(reinterpret_cast<char*>(&cue.format), 16)) return false;
            hasFormat = cue.format.wFormatTag == WAVE_FORMAT_PCM && cue.format.wBitsPerSample == 16
                && cue.format.nChannels >= 1 && cue.format.nChannels <= 2
                && cue.format.nSamplesPerSec >= 8000 && cue.format.nSamplesPerSec <= 96000
                && cue.format.nBlockAlign == cue.format.nChannels * 2
                && cue.format.nAvgBytesPerSec == cue.format.nSamplesPerSec * cue.format.nBlockAlign;
        } else if (std::memcmp(chunk, "data", 4) == 0 && hasFormat) {
            if (length == 0 || length % cue.format.nBlockAlign) return false;
            cue.samples.resize(length);
            return static_cast<bool>(file.read(reinterpret_cast<char*>(cue.samples.data()), length));
        }
        file.seekg(next);
    }
    return false;
}

void synthesize(Cue& cue, int milliseconds, float fromHz, float toHz, float volume)
{
    constexpr int rate = 22050;
    cue.format = pcmFormat(rate, 1);
    const int samples = rate * milliseconds / 1000;
    cue.samples.resize(samples * sizeof(std::int16_t));
    float phase = 0;
    for (int i = 0; i < samples; ++i) {
        const float t = static_cast<float>(i) / (samples - 1);
        const float remaining = 1.f - t;
        const float envelope = std::min(1.f, t * 24) * remaining * remaining;
        const float tone = std::sin(phase) + .19f * std::sin(phase * 2);
        const auto sample = static_cast<std::int16_t>(32767 * volume * envelope * tone);
        std::memcpy(cue.samples.data() + i * sizeof(sample), &sample, sizeof(sample));
        phase += 2 * std::numbers::pi_v<float> * (fromHz + (toHz - fromHz) * t) / rate;
    }
}

// A clock's tick-tock: short clicks, alternately higher and lower, with no pitch that slides like the other cues.
void synthesizeClock(Cue& cue, int ticks, int spacingMs, float volume)
{
    constexpr int rate = 22050, clickSamples = rate * 35 / 1000;
    cue.format = pcmFormat(rate, 1);
    const int spacing = rate * spacingMs / 1000;
    const int total = spacing * (ticks - 1) + clickSamples;
    cue.samples.assign(total * sizeof(std::int16_t), {});
    for (int tick = 0; tick < ticks; ++tick) {
        const float pitch = tick % 2 ? 1750.f : 2400.f;
        std::uint32_t noise = 0x1234567u;
        for (int i = 0; i < clickSamples; ++i) {
            const float seconds = static_cast<float>(i) / rate;
            const float angle = 2 * std::numbers::pi_v<float> * pitch * seconds;
            noise = noise * 1664525u + 1013904223u;
            const float hiss = static_cast<float>(noise >> 16) / 32767.5f - 1.f;
            const float click = .45f * hiss * std::exp(-seconds / .0015f)
                + (.65f * std::sin(angle) + .30f * std::sin(angle * 1.83f)) * std::exp(-seconds / .0055f);
            const auto sample = static_cast<std::int16_t>(32767 * volume * std::clamp(click, -1.f, 1.f));
            std::memcpy(cue.samples.data() + (tick * spacing + i) * sizeof(sample), &sample, sizeof(sample));
        }
    }
}

// Someone starting to talk: two soft wooden taps a fourth apart, like a chat bubble opening.
void synthesizeBubble(Cue& cue, float volume)
{
    constexpr int rate = 22050, second = rate * 70 / 1000, total = rate * 260 / 1000;
    cue.format = pcmFormat(rate, 1);
    cue.samples.resize(total * sizeof(std::int16_t));
    const auto tap = [](float seconds, float pitch) {
        if (seconds < 0.f) return 0.f;
        const float angle = 2 * std::numbers::pi_v<float> * pitch * seconds;
        const float attack = std::min(1.f, seconds / .006f);
        // A rounded pop with a quiet octave, like a quick-chat blip, not a sharp tap.
        return attack * (std::sin(angle) * std::exp(-seconds / .05f) + .16f * std::sin(angle * 2.f) * std::exp(-seconds / .03f));
    };
    for (int i = 0; i < total; ++i) {
        const float level = .75f * tap(static_cast<float>(i) / rate, 523.f) + tap(static_cast<float>(i - second) / rate, 698.f);
        const auto sample = static_cast<std::int16_t>(32767 * volume * std::clamp(level * .7f, -1.f, 1.f));
        std::memcpy(cue.samples.data() + i * sizeof(sample), &sample, sizeof(sample));
    }
}

// An original bright ring pickup: two quick bell notes a fourth apart, panned apart, with a soft sparkle.
// The bullseye adds a third note an octave above the first and a longer shimmer.
void synthesizeRing(Cue& cue, float semitones, bool bullseye, float volume)
{
    constexpr int rate = 44100;
    cue.format = pcmFormat(rate, 2);
    const float base = 1046.5f * std::pow(2.f, semitones / 12.f);
    const int total = rate * (bullseye ? 620 : 420) / 1000;
    cue.samples.assign(static_cast<std::size_t>(total) * 2 * sizeof(std::int16_t), {});
    struct Note { float start, pitch, gain, pan; };
    const std::array<Note, 3> notes{{{0.f, base, .9f, -.35f}, {.062f, base * 1.3348f, 1.f, .35f}, {.13f, base * 2.f, bullseye ? .7f : 0.f, 0.f}}};
    const float twoPi = 2 * std::numbers::pi_v<float>;
    std::uint32_t noise = 0x9e3779b9u;
    for (int i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / rate;
        float left = 0.f, right = 0.f;
        for (const auto& note : notes) {
            const float s = t - note.start;
            if (s < 0.f || note.gain <= 0.f) continue;
            const float a = twoPi * note.pitch * s;
            const float attack = std::min(1.f, s / .002f);
            // Bell partials decay faster the higher they are.
            const float bell = std::sin(a) * std::exp(-s / .16f) + .42f * std::sin(a * 2.76f) * std::exp(-s / .06f)
                + .22f * std::sin(a * 5.40f) * std::exp(-s / .025f) + .12f * std::sin(a * 8.93f) * std::exp(-s / .012f);
            const float v = attack * bell * note.gain;
            left += v * (1.f - note.pan) * .5f;
            right += v * (1.f + note.pan) * .5f;
        }
        noise = noise * 1664525u + 1013904223u;
        const float hiss = static_cast<float>(noise >> 16) / 32767.5f - 1.f;
        const float sparkle = hiss * .05f * std::exp(-t / (bullseye ? .22f : .08f)) * std::sin(twoPi * 7.f * t + 1.f);
        left += sparkle;
        right -= sparkle;
        const auto l = static_cast<std::int16_t>(32767 * volume * std::clamp(left * .55f, -1.f, 1.f));
        const auto r = static_cast<std::int16_t>(32767 * volume * std::clamp(right * .55f, -1.f, 1.f));
        std::memcpy(cue.samples.data() + (i * 2) * sizeof(l), &l, sizeof(l));
        std::memcpy(cue.samples.data() + (i * 2 + 1) * sizeof(r), &r, sizeof(r));
    }
}

// Touching the ground in Rings: a short soft thud that drops, so it reads as a setback without being harsh.
void synthesizeRingTouch(Cue& cue, float volume)
{
    constexpr int rate = 44100;
    cue.format = pcmFormat(rate, 2);
    const int total = rate * 260 / 1000;
    cue.samples.assign(static_cast<std::size_t>(total) * 2 * sizeof(std::int16_t), {});
    float phase = 0.f;
    for (int i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / rate;
        phase += 2 * std::numbers::pi_v<float> * (300.f - 170.f * std::min(1.f, t / .2f)) / rate;
        const float v = std::min(1.f, t / .004f) * std::exp(-t / .07f) * (std::sin(phase) + .3f * std::sin(phase * 2.f));
        const auto s = static_cast<std::int16_t>(32767 * volume * std::clamp(v * .6f, -1.f, 1.f));
        std::memcpy(cue.samples.data() + (i * 2) * sizeof(s), &s, sizeof(s));
        std::memcpy(cue.samples.data() + (i * 2 + 1) * sizeof(s), &s, sizeof(s));
    }
}

// Freestyle's points: the more a gain is worth, the higher it starts, the more notes climb it and the longer it rings.
void synthesizePoints(Cue& cue, int level, float volume)
{
    constexpr int rate = 44100;
    constexpr std::array steps{0, 2, 4, 7, 9, 12, 14, 16};             // Up a pentatonic scale, in semitones.
    constexpr std::array chord{1.f, 1.259921f, 1.498307f, 2.f};        // Root, third, fifth and octave.
    constexpr float spacing = .045f;
    cue.format = pcmFormat(rate, 1);
    const float base = 523.25f * std::pow(2.f, steps[static_cast<std::size_t>(level)] / 12.f);
    const int notes = 1 + level / 2;
    const float ring = .06f + .016f * level;
    const float length = spacing * (notes - 1) + ring * 4.f;
    std::vector<float> wave(static_cast<std::size_t>(rate * length));
    const float twoPi = 2 * std::numbers::pi_v<float>;
    float peak = 0.f;
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const float t = static_cast<float>(i) / rate;
        float value = 0.f;
        for (int note = 0; note < notes; ++note) {
            const float s = t - spacing * note;
            if (s < 0.f) continue;
            const float a = twoPi * base * chord[static_cast<std::size_t>(note)] * s;
            value += std::min(1.f, s / .003f) * (std::sin(a) * std::exp(-s / ring) + .3f * std::sin(a * 2.f) * std::exp(-s / (ring * .5f))
                + .12f * std::sin(a * 3.f) * std::exp(-s / (ring * .3f)));
        }
        wave[i] = value * std::min(1.f, (length - t) / .01f); // No click at the end.
        peak = std::max(peak, std::abs(wave[i]));
    }
    cue.samples.resize(wave.size() * sizeof(std::int16_t));
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const auto sample = static_cast<std::int16_t>(32767 * volume * wave[i] / peak);
        std::memcpy(cue.samples.data() + i * sizeof(sample), &sample, sizeof(sample));
    }
}

// Freestyle's target knocked back on its hinge: the ring of the hit, the clack as it lands flat and two smaller ones as
// it drops back after each bounce. The times are those of its swing in FreestyleTarget.h.
void synthesizeKnockdown(Cue& cue, float volume)
{
    constexpr int rate = 44100;
    constexpr float length = .8f;
    cue.format = pcmFormat(rate, 1);
    std::vector<float> wave(static_cast<std::size_t>(rate * length));
    const float twoPi = 2 * std::numbers::pi_v<float>;
    std::uint32_t seed = 0x9e3779b9u;
    const auto noise = [&] {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return static_cast<float>(seed) / 2147483648.f - 1.f;
    };
    struct Ring { float hz, level, fades; };
    constexpr std::array plate{Ring{1180.f, .42f, .16f}, Ring{1783.f, .28f, .12f}, Ring{2657.f, .18f, .08f}, Ring{3920.f, .09f, .05f}};
    float low = 0.f;
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const float t = static_cast<float>(i) / rate;
        const float hiss = noise();
        low += .2f * (hiss - low);
        float value = (hiss - low) * std::exp(-t / .006f) * .8f; // The ball on the plate.
        for (const auto& partial : plate) value += partial.level * std::sin(twoPi * partial.hz * t) * std::exp(-t / partial.fades);
        wave[i] = value;
    }
    struct Clack { float at, loud; };
    for (const auto clack : {Clack{.13f, 1.f}, Clack{.29f, .45f}, Clack{.39f, .2f}}) {
        const auto from = static_cast<std::size_t>(clack.at * rate);
        for (std::size_t i = from; i < std::min(wave.size(), from + rate / 8); ++i) {
            const float s = static_cast<float>(i - from) / rate;
            wave[i] += clack.loud * (std::sin(twoPi * 190.f * s) * std::exp(-s / .028f) + .55f * std::sin(twoPi * 505.f * s) * std::exp(-s / .018f)
                                     + .7f * noise() * std::exp(-s / .004f) + .12f * std::sin(twoPi * 1180.f * s) * std::exp(-s / .07f));
        }
    }
    float peak = 0.f;
    for (std::size_t i = 0; i < wave.size(); ++i) {
        wave[i] *= std::min(1.f, (length - static_cast<float>(i) / rate) / .05f);
        peak = std::max(peak, std::abs(wave[i]));
    }
    cue.samples.resize(wave.size() * sizeof(std::int16_t));
    for (std::size_t i = 0; i < wave.size(); ++i) {
        const auto sample = static_cast<std::int16_t>(32767 * volume * wave[i] / peak);
        std::memcpy(cue.samples.data() + i * sizeof(sample), &sample, sizeof(sample));
    }
}

void synthesizeNoGoal(Cue& cue, float volume)
{
    constexpr int rate = 44100;
    cue.format = pcmFormat(rate, 1);
    const int total = rate * 520 / 1000;
    cue.samples.assign(static_cast<std::size_t>(total) * sizeof(std::int16_t), {});
    const float twoPi = 2 * std::numbers::pi_v<float>;
    for (int i = 0; i < total; ++i) {
        const float t = static_cast<float>(i) / rate;
        const bool second = t >= .19f;
        const float s = second ? t - .19f : t, lasts = second ? .33f : .15f, hz = second ? 147.f : 196.f;
        if (s > lasts) continue;
        // A few odd harmonics give it the edge of a buzzer without the harshness of a square wave.
        const float a = twoPi * hz * s;
        const float tone = std::sin(a) + .45f * std::sin(3.f * a) + .22f * std::sin(5.f * a);
        const float shape = std::min({1.f, s / .008f, (lasts - s) / .05f});
        const auto sample = static_cast<std::int16_t>(32767 * volume * std::clamp(tone * shape * .7f, -1.f, 1.f));
        std::memcpy(cue.samples.data() + i * sizeof(sample), &sample, sizeof(sample));
    }
}

// From the top, cutting off whatever the cue was still playing.
void restart(Cue& cue, int volume)
{
    if (!cue.voice) return;
    cue.voice->Stop();
    cue.voice->FlushSourceBuffers();
    cue.voice->SetVolume(volume / 100.f);
    XAUDIO2_BUFFER buffer{};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(cue.samples.size());
    buffer.pAudioData = cue.samples.data();
    cue.voice->SubmitSourceBuffer(&buffer);
    cue.voice->Start();
}

} // namespace

MenuSoundStatus prepareMenuSound(const std::filesystem::path& data)
{
    std::lock_guard lock(audio.mutex);
    if (FAILED(XAudio2Create(audio.engine.GetAddressOf()))
        || FAILED(audio.engine->CreateMasteringVoice(&audio.output, XAUDIO2_DEFAULT_CHANNELS,
            XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects))) return {};
    struct SoundFile {
        const char* name;
        int milliseconds;
        float fromHz, toHz, volume;
    };
    constexpr std::array sounds{
        SoundFile{"open.wav", 105, 420, 710, .17f},
        SoundFile{"move.wav", 46, 460, 360, .105f},
        SoundFile{"accept.wav", 50, 720, 920, .105f},
        SoundFile{"back.wav", 78, 560, 320, .14f}
    };
    const auto folder = data / "BetterTrainingMenuSounds";
    const auto startVoice = [](Cue& cue) {
        if (FAILED(audio.engine->CreateSourceVoice(&cue.voice, &cue.format, XAUDIO2_VOICE_NOPITCH))) return false;
        if (SUCCEEDED(cue.voice->Start())) return true;
        cue.voice->DestroyVoice();
        cue.voice = nullptr;
        return false;
    };
    MenuSoundStatus status{true, true};
    for (std::size_t i = 0; i < sounds.size(); ++i) {
        auto& cue = audio.cues[i];
        const auto& sound = sounds[i];
        if (!loadCue(cue, folder / sound.name)) {
            synthesize(cue, sound.milliseconds, sound.fromHz, sound.toHz, sound.volume);
            status.native = false;
        }
        if (!startVoice(cue)) status.native = false;
    }
    for (const auto& [sound, name] : {std::pair{MenuSound::newRecord, "new-record.wav"},
                                     std::pair{MenuSound::extendRecord, "extend-record.wav"}}) {
        auto& cue = audio.cues[static_cast<std::size_t>(sound)];
        if (!loadCue(cue, folder / name) || !startVoice(cue)) status.records = false;
    }
    struct SynthSpec {
        MenuSound id;
        int ms;
        float fromHz, toHz, vol;
    };
    constexpr std::array extraCues{
        SynthSpec{MenuSound::streakTier, 115, 587.f, 880.f, .11f},
        SynthSpec{MenuSound::timeBonus, 65, 820.f, 1080.f, .1875f},
        SynthSpec{MenuSound::timePenalty, 60, 320.f, 210.f, .15f},
        SynthSpec{MenuSound::heartLost, 230, 510.f, 175.f, .28f},
        SynthSpec{MenuSound::heartHeal, 90, 523.f, 784.f, .09f},
        // Three short beeps on one note, then a longer one an octave up.
        SynthSpec{MenuSound::countTick, 190, 440.f, 440.f, .24f},
        SynthSpec{MenuSound::countGo, 520, 880.f, 880.f, .26f},
    };
    for (const auto& spec : extraCues) {
        auto& cue = audio.cues[static_cast<std::size_t>(spec.id)];
        synthesize(cue, spec.ms, spec.fromHz, spec.toHz, spec.vol);
        startVoice(cue);
    }
    {
        auto& cue = audio.cues[static_cast<std::size_t>(MenuSound::subtitle)];
        synthesizeBubble(cue, .46f);
        startVoice(cue);
    }
    {
        auto& knock = audio.cues[static_cast<std::size_t>(MenuSound::targetKnock)];
        synthesizeKnockdown(knock, .5f);
        startVoice(knock);
        auto& buzz = audio.cues[static_cast<std::size_t>(MenuSound::noGoal)];
        synthesizeNoGoal(buzz, .22f);
        startVoice(buzz);
    }
    // Played once a second, so four ticks run on without a gap.
    for (const auto& [sound, ticks, spacing] : {std::tuple{MenuSound::clockTick, 4, 250},
                                                std::tuple{MenuSound::warmupWarn, 12, 125}}) {
        auto& cue = audio.cues[static_cast<std::size_t>(sound)];
        synthesizeClock(cue, ticks, spacing, .30f);
        startVoice(cue);
    }
    for (int step = 0; step < 8; ++step) {
        for (const bool bullseye : {false, true}) {
            auto& cue = audio.rings[static_cast<std::size_t>(step + (bullseye ? 8 : 0))];
            synthesizeRing(cue, static_cast<float>(step), bullseye, bullseye ? .26f : .22f);
            startVoice(cue);
        }
    }
    synthesizeRingTouch(audio.rings[16], .3f);
    startVoice(audio.rings[16]);
    for (int level = 0; level < static_cast<int>(audio.points.size()); ++level) {
        auto& cue = audio.points[static_cast<std::size_t>(level)];
        synthesizePoints(cue, level, .2f + .02f * level);
        startVoice(cue);
    }
    return status;
}

void playRingSound(int step, int kind, int volume)
{
    if (volume <= 0) return;
    std::lock_guard lock(audio.mutex);
    const std::size_t index = kind == 2 ? 16u : static_cast<std::size_t>(std::clamp(step, 0, 7) + (kind == 1 ? 8 : 0));
    restart(audio.rings[index], volume);
}

void playPointsSound(int level, int volume)
{
    if (volume <= 0) return;
    std::lock_guard lock(audio.mutex);
    restart(audio.points[static_cast<std::size_t>(std::clamp(level, 0, static_cast<int>(audio.points.size()) - 1))], volume);
}

void playMenuSound(MenuSound sound, int volume)
{
    if (volume <= 0) return;
    std::lock_guard lock(audio.mutex);
    const auto& cue = audio.cues.at(static_cast<unsigned>(sound));
    if (!cue.voice) return;
    XAUDIO2_VOICE_STATE state{};
    cue.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    const bool restart = state.BuffersQueued != 0;
    if (restart) {
        if (static_cast<unsigned>(sound) < static_cast<unsigned>(MenuSound::newRecord)) return;
        cue.voice->Stop();
        cue.voice->FlushSourceBuffers();
    }
    cue.voice->SetVolume(volume / 100.f);
    XAUDIO2_BUFFER buffer{};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(cue.samples.size());
    buffer.pAudioData = cue.samples.data();
    cue.voice->SubmitSourceBuffer(&buffer);
    if (restart) cue.voice->Start();
}

void stopMenuSound()
{
    std::lock_guard lock(audio.mutex);
    for (auto& cue : audio.cues) {
        if (cue.voice) cue.voice->DestroyVoice();
        cue = {};
    }
    for (auto& cue : audio.rings) {
        if (cue.voice) cue.voice->DestroyVoice();
        cue = {};
    }
    for (auto& cue : audio.points) {
        if (cue.voice) cue.voice->DestroyVoice();
        cue = {};
    }
    if (audio.output) audio.output->DestroyVoice();
    audio.output = nullptr;
    audio.engine.Reset();
}

} // namespace training
