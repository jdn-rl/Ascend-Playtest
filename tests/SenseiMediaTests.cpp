// The mechanic clips are small and play through the real decoder.
// Run as: SenseiMediaTests <assets folder>

#include "../src/MediaClip.h"

#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    using namespace ascend;
    if (argc < 2) return 2;
    const std::filesystem::path assets(argv[1]);
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) { if (!ok) { ++failures; std::cout << "FAILED: " << what << '\n'; } };

    if (!media::available()) {
        std::cout << "This Windows has no Media Foundation, so playback was not tested.\n";
        return 0;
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
    std::cout << clips << " clips are complete.\n";
}
