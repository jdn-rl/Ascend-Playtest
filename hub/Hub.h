#pragma once
// The Ascend app's window contents and what it remembers. Windows itself (the window, tray, registry, the launcher
// engine) stays behind Host, so the screenshot review runs all of this without touching the PC.

#include "Saver.h"

#include "MenuNavigation.h"
#include "ReplayService.h"
#include "ReplayView.h"
#include "SharedMenu.h"
#include "WatchRequest.h"

#include <array>
#include <atomic>
#include <d3d11.h>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <wrl/client.h>

struct ImFont;
struct ImFontAtlas;

namespace ascend::hub {

// The keys that open the app from anywhere: Windows' MOD_ bits above the virtual key. 0 is no shortcut.
inline constexpr unsigned shortcutKeys(unsigned modifiers, unsigned key) { return modifiers << 16 | key; }
inline constexpr unsigned defaultShortcut = shortcutKeys(0x1 /* MOD_ALT */, 'L');
// The list players chose from before they could press their own, by the number that was stored.
inline constexpr std::array<unsigned, 4> oldShortcuts{0, defaultShortcut, shortcutKeys(0x1, 0xC0 /* VK_OEM_3 */), shortcutKeys(0x1, 'A')};
std::string shortcutName(unsigned keys);

struct Options { // Kept in the registry, where the launcher always kept them.
    bool button = true;            // Play with Ascend over the game's menus.
    bool steam = false;            // Only matters when both stores have the game.
    bool startWithWindows = false;
    unsigned shortcut = defaultShortcut;
    bool operator==(const Options&) const = default;
};

struct Host {
    std::function<void(const std::string&)> engine;      // One line to the launcher engine. Parts are split by tabs.
    std::function<void(const Options&)> keepOptions;
    std::function<void()> minimize, close, toFront, gameToFront;
    std::function<void(const std::wstring&)> open;       // A page in the browser.
    std::function<void(bool)> recordShortcut;            // Lets go of the shortcut while a new one is pressed.
    std::function<void(bool)> readKey;                   // Starts and stops looking for Epic's one-time code.
};

struct Input {
    unsigned events = 0; // training::MenuInput
    bool controller = false, playStation = false;
    float scroll = 0.f;
    int side = 0;        // The mouse's back and forward buttons.
};

struct FreeplayArena { std::string id, name; bool regular; };

enum class Page { play, replays, settings };
enum class Game { closed, unknown, offline, online };

class Hub {
public:
    static constexpr float width = 1300.f, height = 826.f;

    struct Folders {
        std::filesystem::path assets;   // Fonts, icons and rank art.
        std::filesystem::path data;     // Ascend's folder inside BakkesMod.
        std::filesystem::path game;     // TAGame.
        std::filesystem::path shared;   // menu.txt and watch.txt.
    };
    Hub(Folders folders, Saver& saver, Host host);
    ~Hub();

    void draw(ID3D11Device& device, const Input& input);
    void tick();                             // A few times a second, also while the window is hidden.
    void heard(const std::string& line);     // One line from the engine.
    void gotKey(const std::string& code);    // Epic's one-time code was found.
    void show(Page page);
    Page page() const { return page_; }
    void sharpen(float scale);               // The window is drawn this much bigger, so its letters need more detail.
    void engineStarted();                    // A new engine has to be told everything again.
    void opened() { arriving_ = true; }      // The window is shown again.

    Options options;
    bool epic = false, steam = false;        // Which stores have the game.
    bool shortcutTaken = false;              // Another app already has the chosen keys.
    std::string shortcutHolder;              // Its name, when Ascend can tell.
    void stopRecording();                    // The wait for new shortcut keys, if there is one.
    std::atomic<bool> switching = false;     // Read by the saver: a game being restarted hasn't been closed for good.
    bool dragging() const { return dragArea_; } // The mouse is on an empty part of the header.
    bool busy() const { return moving_; }    // Something is animating.
    const MenuLook& look() const { return look_; }
    training::MenuFocus& focusForReview() { return menuFocus_; }

private:
    using Texture = Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
    struct Picture { // Stands in for BakkesMod's ImageWrapper.
        std::filesystem::path file;
        std::wstring GetPathW() const { return file.wstring(); }
    };
    using PicturePtr = std::unique_ptr<Picture>;

    PicturePtr picture(const std::string& name) const;
    void loadPictures();
    void* iconTexture(Picture* image);
    void* smallIconTexture(Picture* image);
    void takeDevice(ID3D11Device& device);
    void bakeHeaderType();
    void changeLook(const MenuLook& look);
    void tellColor();
    void setOptions(const Options& next);
    void startWatching();
    std::filesystem::path TagameFolder() const { return folders_.game; }
    void PlayReplayFile(const std::filesystem::path& file, float seconds, std::string player);
    void leaveWatch(bool refresh);
    void dropWatch();
    void countMatches();

    Folders folders_;
    Saver& saver_;
    Host host_;

    // What the in-game page expects to find, by the names it uses.
    std::filesystem::path settingsPath_;
    Microsoft::WRL::ComPtr<ID3D11Device> menuDevice_;
    std::shared_ptr<void> menuDither_; // window/Dither.inl's state.
    std::shared_ptr<ImFontAtlas> headingFonts_;
    std::unique_ptr<replays::Service> replays_;
    replays::View replayView_;
    std::array<PicturePtr, 22> tierIcons_;
    std::unordered_map<std::string, Texture> arenaTextures_;

    Texture headingTexture_, watermark_;
    static constexpr float wordmarkPixels = 46.f;
    static constexpr float headerTabScale = 1.2f; // The header's tabs against the in-game menu's.
    const ImFont* tabFont_ = nullptr;      // Both live in headingFonts_.
    const ImFont* wordmarkFont_ = nullptr;
    std::unordered_map<Picture*, Texture> textures_, smallTextures_;
    PicturePtr logo_, playIcon_, onlineIcon_, settingsIcon_;
    std::array<PicturePtr, 2> stickIcons_;
    std::array<PicturePtr, 17> playStationIcons_;
    std::shared_ptr<const std::vector<FreeplayArena>> arenas_;
    std::filesystem::file_time_type arenasRead_{};

    training::MenuFocus menuFocus_;
    Page page_ = Page::play;
    std::optional<Page> shown_;
    double pageSince_ = 0.;
    int detail_ = 1;
    float tabPosition_ = -1.f;
    bool dragArea_ = false, moving_ = false, arriving_ = true;

    SharedMenu sharedMenu_;
    MenuLook look_, seenLook_;
    bool gameShared_ = false; // The game has written its whole look at least once.
    std::string toldColor_;

    Game game_ = Game::closed;
    std::string step_, stepDetail_, result_;
    std::string updateVersion_; // A newer Ascend that the engine found, or nothing.
    bool resultBad_ = false, desktopShortcut_ = false;
    std::optional<WatchRequest> watch_;
    long long watchLeft_ = 0;
    bool askRestart_ = false;
    bool askUpdate_ = false;
    bool countingMatches_ = false;

    bool settingUp_ = false, awaitingKey_ = false, pasteRefused_ = false, signingIn_ = false;
    bool epicConnected_ = false; // Signed in just now, so the Replays tab says the browser tab can go.
    double epicConnectedSince_ = 0.;
    bool keepRunning_ = true; // The switch on the setup page.
    bool recording_ = false, needsModifier_ = false; // Waiting for the new shortcut to be pressed.
    unsigned savedRevision_ = 0;
};

} // namespace ascend::hub
