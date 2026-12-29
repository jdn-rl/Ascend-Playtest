// Sensei's voice pack covers every line he can say and plays through the real decoder, and so do the clips.
// Run as: SenseiMediaTests <assets folder> <file with one voice line per row>

#include "../src/MechanicsLabText.h"
#include "../src/MediaClip.h"

#include <cmath>
#include <fstream>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace ascend;
    if (argc < 3) return 2;
    const std::filesystem::path assets(argv[1]);
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) { if (!ok) { ++failures; std::cout << "FAILED: " << what << '\n'; } };

    media::VoicePack pack;
    check(pack.load(assets / "Sensei" / "SenseiVoice.pak"), "the voice pack opens");
    std::ifstream lines(argv[2]);
    std::size_t count = 0;
    float total = 0.f;
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        // While his voice is shelved, new wording has no recording.
        if (!ascend::media::senseiSpeaks && !pack.has(line)) continue;
        ++count;
        check(pack.has(line), "recorded: " + line);
        const float seconds = pack.seconds(line);
        check(seconds > .25f && seconds < 9.f, "a sensible length: " + line + " " + std::to_string(seconds));
        total += seconds;
    }
    check(!ascend::media::senseiSpeaks || (count > 300 && count == pack.size()), "no line is missing and none is left over, " + std::to_string(count) + " against " + std::to_string(pack.size()));
    if (!media::available()) {
        std::cout << "This Windows has no Media Foundation, so playback was not tested.\n";
        return failures ? 1 : 0;
    }
    const std::string words = lab::text::faster;
    const auto sound = media::decodeSound(pack.read(words));
    check(sound && sound->rate == 24000 && std::abs(sound->samples.size() / 24000.f - pack.seconds(words)) < .15f, "a line decodes to its full length");
    if (sound) {
        double energy = 0.;
        for (const auto s : sound->samples) energy += static_cast<double>(s) * s;
        check(std::sqrt(energy / sound->samples.size()) > 800., "and it can be heard");
    }
    unsigned clips = 0;
    if (std::filesystem::exists(assets / "MechanicsLab"))
        for (const auto& entry : std::filesystem::directory_iterator(assets / "MechanicsLab")) {
            if (entry.path().extension() != ".mp4") continue;
            ++clips;
            check(entry.file_size() < 700'000, "small enough: " + entry.path().filename().string());
            media::Clip clip;
            clip.open(entry.path());
            std::vector<std::uint8_t> pixels;
            unsigned width = 0, height = 0;
            bool seen = false;
            for (int i = 0; i < 200 && !seen && !clip.failed(); ++i) {
                seen = clip.frame(pixels, width, height);
                if (!seen) std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            check(seen && width >= 320 && height >= 180 && pixels.size() == static_cast<std::size_t>(width) * height * 4, "plays: " + entry.path().filename().string());
        }
    if (failures) { std::cout << failures << " Sensei media checks failed.\n"; return 1; }
    std::cout << count << " voice lines (" << static_cast<int>(total) << " s) and " << clips << " clips are complete.\n";
}
