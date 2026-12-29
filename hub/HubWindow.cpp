// Draws the Ascend app's window with the in-game menu's own pieces: its colors, type, controls, motion and sounds.

#include "Hub.h"
#include "Http.h"

#include "BuildConfig.h"
#include "FreeplayTraining.h"
#include "Holiday.h"
#include "LauncherLink.h"
#include "Palette.h"
#include "ProjectChecklist.h"
#include "ReviewDesk.h"
#include "Training.h"
#include "WrappedText.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <initializer_list>
#include <random>
#include <ranges>
#include <set>
#include <span>
#include <tuple>
#include <utility>

#include "imgui.h"
#include "imgui_internal.h"
#include <shellapi.h>
#include <wincodec.h>
#include <d3dcompiler.h>

namespace {

#include "window/Dither.inl"

#include "window/Theme.inl"

#include "window/MenuInteraction.inl"

#include "window/Widgets.inl"

#include "window/ReplayIcons.inl"
#include "window/Cards.inl"

#include "window/Textures.inl"

#include "window/Controls.inl"

#include "window/ColorPicker.inl"
#include "window/ReviewDialog.inl"

const ImVec4 troubleInk{1.f, .48f, .42f, 1.f};

// "just now", "5 min ago", "3 h ago", "2 days ago".
std::string ago(long long then, long long now)
{
    const long long minutes = std::max(0LL, now - then) / 60;
    if (minutes < 1) return "just now";
    if (minutes < 60) return std::to_string(minutes) + " min ago";
    if (minutes < 60 * 24) return std::to_string(minutes / 60) + " h ago";
    const auto days = minutes / (60 * 24);
    return std::to_string(days) + (days == 1 ? " day ago" : " days ago");
}

std::string utf8(const std::filesystem::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

std::string clipboardText()
{
    const char* text = ImGui::GetClipboardText();
    return text ? text : "";
}

// One of the two ways to play. The one the game is in now says so.
bool modeCard(MenuInteraction& menu, const Theme& theme, HeadingFont headings, const char* id, ImTextureID icon, const char* title,
              const char* description, bool current, bool enabled, ImVec2 size)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    auto& draw = *ImGui::GetWindowDrawList();
    const bool pressed = menu.region(id, {origin, end});
    const bool hovered = !menu.controller() && (ImGui::IsItemHovered() || ImGui::IsItemFocused());
    const bool target = menu.controller() && menu.focused(id);
    const auto motion = controlMotion(ImGui::GetID(id), enabled && (hovered || target), hovered && ImGui::IsItemActive(), pressed, menu.animate());
    draw.AddRectFilled(origin, end, color(blend(theme.panel, theme.text, .04f + .045f * motion.highlight + .035f * motion.press)), boardRounding);
    draw.AddRect(origin, end, color(uiColor(training::board::divider)), boardRounding);
    if (target) edgeOutline(draw, origin, end, color(theme.text), boardRounding);
    else if (motion.highlight > 0.f) {
        auto outline = theme.accent;
        outline.w = motion.highlight;
        edgeOutline(draw, origin, end, color(outline), boardRounding);
    }
    constexpr float inset = 28.f, art = 100.f, top = 18.f;
    paintIconGlow(draw, {origin.x + inset, origin.y + top}, art, theme, iconGlow(icon));
    paintIcon(draw, icon, {origin.x + inset, origin.y + top}, art, theme);
    const float line = origin.y + top + art + 14.f;
    draw.AddRectFilled({origin.x + inset, line}, {origin.x + inset + 96.f + (menu.animate() ? 12.f * motion.highlight : 0.f), line + 2.f}, color(theme.accent));
    headings.paint(draw, title, 32.f, {origin.x + inset, line + 16.f}, color(enabled ? theme.text : theme.secondary));
    draw.AddText(ImGui::GetFont(), 21.f, {origin.x + inset, line + 62.f}, color(theme.secondary), description, nullptr, size.x - 2.f * inset);
    if (current) {
        const char* now = "Now playing";
        const float wide = ImGui::CalcTextSize(now).x + 22.f;
        const ImVec2 at{end.x - wide - 18.f, origin.y + 18.f};
        draw.AddRectFilled(at, {at.x + wide, at.y + 32.f}, color(theme.accent), boardRounding);
        draw.AddText({at.x + 11.f, at.y + (32.f - ImGui::GetFontSize()) * .5f}, color(selectedInk(theme)), now);
    }
    ImGui::Dummy(size);
    return pressed && enabled;
}

} // namespace

namespace ascend::hub {

void* Hub::iconTexture(Picture* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = textures_.try_emplace(image);
    if (inserted) it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), 0, 0, false, true);
    return it->second.Get();
}

void* Hub::smallIconTexture(Picture* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = smallTextures_.try_emplace(image);
    if (inserted) it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), 42, 0, false, true);
    return it->second.Get();
}

// The header's tabs and wordmark are bigger than anything the in-game menu bakes.
void Hub::bakeHeaderType()
{
    const auto add = [&](const std::filesystem::path& file, float size, int across) -> const ImFont* {
        std::error_code missing;
        if (!std::filesystem::is_regular_file(file, missing)) return nullptr;
        ImFontConfig config;
        config.OversampleH = across * detail_;
        config.OversampleV = detail_;
        const auto utf8 = file.u8string();
        return headingFonts_->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()), size, &config);
    };
    wchar_t root[MAX_PATH]{};
    const auto length = GetWindowsDirectoryW(root, MAX_PATH);
    const auto fonts = length && length < MAX_PATH ? std::filesystem::path(root) / "Fonts" : std::filesystem::path{};
    tabFont_ = add(folders_.assets / "BarlowSemiCondensed-SemiBold.ttf", boardBodySize * headerTabScale, 2);
    wordmarkFont_ = add(fonts / "COPRGTB.TTF", wordmarkPixels, 2);
    if (!wordmarkFont_) wordmarkFont_ = add(fonts / "seguisb.ttf", wordmarkPixels, 2);
}

void Hub::takeDevice(ID3D11Device& device)
{
    if (menuDevice_.Get() == &device && headingFonts_) return;
    if (menuDevice_.Get() != &device) {
        textures_.clear();
        smallTextures_.clear();
        arenaTextures_.clear();
        watermark_.Reset();
        menuDevice_ = &device;
    }
    headingTexture_.Reset();
    if (!headingFonts_) {
        headingFonts_ = std::make_shared<ImFontAtlas>();
        bakeMenuHeadings(*headingFonts_, folders_.assets, detail_);
        bakeHeaderType();
    }
    unsigned char* pixels = nullptr;
    int wide = 0, tall = 0;
    headingFonts_->GetTexDataAsRGBA32(&pixels, &wide, &tall);
    if (pixels && wide > 0 && tall > 0) headingTexture_ = uploadMenuTexture(device, wide, tall, pixels);
    headingFonts_->SetTexID(headingTexture_.Get());
}

std::string shortcutName(unsigned keys)
{
    if (!keys) return "Off";
    const unsigned held = keys >> 16, key = keys & 0xFFFF;
    std::string name;
    if (held & MOD_WIN) name += "Win + ";
    if (held & MOD_CONTROL) name += "Ctrl + ";
    if (held & MOD_ALT) name += "Alt + ";
    if (held & MOD_SHIFT) name += "Shift + ";
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return name + static_cast<char>(key);
    if (key >= VK_F1 && key <= VK_F24) return name + "F" + std::to_string(key - VK_F1 + 1);
    if (key == VK_OEM_3) return name + "`";
    // Windows knows the rest by their place on the keyboard. The arrow block is marked apart from the number pad.
    const LONG place = static_cast<LONG>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16
        | (key >= VK_PRIOR && key <= VK_DELETE ? 1u << 24 : 0u));
    wchar_t text[64]{};
    const int length = GetKeyNameTextW(place, text, static_cast<int>(std::size(text)));
    return name + (length > 0 ? narrow(std::wstring_view{text, static_cast<std::size_t>(length)}) : "Key " + std::to_string(key));
}

void Hub::stopRecording()
{
    if (!std::exchange(recording_, false)) return;
    if (host_.recordShortcut) host_.recordShortcut(false);
}

void Hub::draw(ID3D11Device& device, const Input& input)
{
    takeDevice(device);
    if (!menuDither_) menuDither_ = std::make_shared<MenuDither>();
    menuDither = static_cast<MenuDither*>(menuDither_.get());
    menuDither->prepare(&device);
    const BodyFont bodyFont{headingFonts_.get()};
    const auto& io = ImGui::GetIO();
    const auto display = io.DisplaySize;
    const auto status = saver_.status();
    auto config = saver_.config();
    const auto configBefore = config;
    auto choices = options;
    auto look = look_;
    static ColorPickerState colorPickerState;
    // The menu shows the color being picked. Only Apply keeps it.
    const auto theme = uiTheme(training::defaultAppearance, look.accent,
        colorPickerState.target == 1 ? colorPickerState.previewed() : look.custom, look.christmas);
    const HeadingFont headings{headingFonts_.get()}, brandHeadings{headingFonts_.get(), true};

    auto events = input.events;
    if (std::exchange(arriving_, false)) {
        events = 0;
        menuFocus_ = {};
        colorPickerState = {};
    }
    // While new shortcut keys are awaited, what is pressed goes to them and not to the menu.
    const bool recording = recording_;
    if (recording) {
        const auto& keys = ImGui::GetIO();
        const bool win = keys.KeysDown[VK_LWIN] || keys.KeysDown[VK_RWIN];
        if (page_ != Page::settings || (events & training::menuBack)) stopRecording();
        for (int key = VK_BACK; recording_ && key < 256; ++key) {
            const bool modifier = (key >= VK_SHIFT && key <= VK_MENU) || (key >= VK_LSHIFT && key <= VK_RMENU)
                || key == VK_LWIN || key == VK_RWIN || key == VK_CAPITAL;
            if (modifier || !ImGui::IsKeyPressed(key, false)) continue;
            const unsigned held = (keys.KeyAlt ? MOD_ALT : 0) | (keys.KeyCtrl ? MOD_CONTROL : 0) | (keys.KeyShift ? MOD_SHIFT : 0)
                | (win ? MOD_WIN : 0);
            if (key == VK_ESCAPE) stopRecording();
            else if (key == VK_BACK && !held) {
                choices.shortcut = 0;
                stopRecording();
            } else if (!(held & (MOD_ALT | MOD_CONTROL | MOD_WIN)) && (key < VK_F1 || key > VK_F24)) needsModifier_ = true;
            else {
                choices.shortcut = shortcutKeys(held, static_cast<unsigned>(key));
                stopRecording();
            }
        }
        events = 0;
    }
    // An open popup takes Escape as Back.
    if ((events & training::menuEscape) && menuFocus_.popup) events = (events & ~training::menuEscape) | training::menuBack;
    std::array<ImTextureID, 17> playStationTextures{};
    for (std::size_t i = 1; i < playStationTextures.size(); ++i) playStationTextures[i] = iconTexture(playStationIcons_[i].get());
    MenuInteraction menu{menuFocus_, events, input.controller, input.playStation, theme,
        {iconTexture(stickIcons_[0].get()), iconTexture(stickIcons_[1].get())}, playStationTextures, input.scroll, look.animations};

    ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({width, height}, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 19});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9, 8});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12, 11});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 8);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, cornerRounding(theme, 8.f));
    const std::array palette{
        std::pair{ImGuiCol_Text, theme.text}, std::pair{ImGuiCol_TextDisabled, theme.secondary},
        std::pair{ImGuiCol_WindowBg, theme.background}, std::pair{ImGuiCol_ChildBg, theme.panel},
        std::pair{ImGuiCol_PopupBg, blend(theme.background, theme.panel, .54f)},
        std::pair{ImGuiCol_FrameBg, tinted(theme, theme.control)}, std::pair{ImGuiCol_FrameBgHovered, tinted(theme, theme.control + .09f)},
        std::pair{ImGuiCol_FrameBgActive, tinted(theme, theme.control + .15f)}, std::pair{ImGuiCol_SliderGrab, secondAccent(theme)},
        std::pair{ImGuiCol_SliderGrabActive, blend(secondAccent(theme), theme.text, .22f)},
        std::pair{ImGuiCol_Button, tinted(theme, theme.control)}, std::pair{ImGuiCol_ButtonHovered, tinted(theme, theme.control + .11f)},
        std::pair{ImGuiCol_ButtonActive, tinted(theme, theme.selection)}, std::pair{ImGuiCol_Header, tinted(theme, .18f)},
        std::pair{ImGuiCol_HeaderHovered, tinted(theme, .26f)}, std::pair{ImGuiCol_HeaderActive, tinted(theme, theme.selection)},
        std::pair{ImGuiCol_Border, tinted(theme, .22f)}, std::pair{ImGuiCol_Separator, tinted(theme, .24f)},
        std::pair{ImGuiCol_CheckMark, secondAccent(theme)}, std::pair{ImGuiCol_NavHighlight, theme.accent},
        std::pair{ImGuiCol_ScrollbarBg, ImVec4{0, 0, 0, 0}}, std::pair{ImGuiCol_ScrollbarGrab, tinted(theme, .43f)},
        std::pair{ImGuiCol_ScrollbarGrabHovered, tinted(theme, .72f)}, std::pair{ImGuiCol_ScrollbarGrabActive, secondAccent(theme)},
    };
    for (const auto& [slot, shade] : palette) ImGui::PushStyleColor(slot, shade);

    // ---- Moving between pages ----
    constexpr std::array order{Page::play, Page::replays, Page::settings};
    const auto navigate = [&](Page page) {
        if (page == page_) return;
        menu.reset();
        page_ = page;
    };
    if (page_ != Page::replays) replayView_.active = replayView_.typing = false;
    const bool introducing = !status.signedIn && (settingUp_ || !config.later);
    const auto stopSettingUp = [&] {
        settingUp_ = awaitingKey_ = pasteRefused_ = false;
        if (host_.readKey) host_.readKey(false);
        menu.reset();
    };
    // Escape and Circle go up one level. They never close the app.
    const auto stepBack = [&]() -> bool {
        const bool list = page_ == Page::replays && !introducing;
        if (page_ == Page::replays && introducing && settingUp_) stopSettingUp();
        else if (list && replayView_.typing) replayView_.renaming = false;
        else if (list && replayView_.calendar) {
            replayView_.calendar = false;
            replayView_.toCalendar = menu.controller();
        } else if (list && menu.controller() && replayView_.inDetails) {
            replayView_.toList = true;
            replayView_.toDetails = false;
        } else if (list && replayView_.filtersOpen) {
            replayView_.filtersOpen = false;
            replayView_.toFilters = menu.controller();
        } else if (page_ != Page::play) navigate(Page::play);
        else return false;
        return true;
    };
    if (!menu.previousPopup && !recording) {
        if ((events & training::menuEscape) || menu.input(training::menuBack) || input.side < 0) {
            if (stepBack()) menu.sound = training::MenuSound::back;
        } else if ((menu.input(training::menuTraining) || menu.input(training::menuSettings)) && !io.WantTextInput) {
            const auto at = static_cast<std::size_t>(std::ranges::find(order, page_) - order.begin());
            navigate(order[(at + (menu.input(training::menuSettings) ? 1 : order.size() - 1)) % order.size()]);
            menu.sound = training::MenuSound::accept;
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("Ascend###ascend_hub", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    ImGui::SetWindowFontScale(1.18f);
    auto& panel = *ImGui::GetWindowDrawList();

    // ---- Header: the brand, the tabs and the window's buttons ----
    constexpr float border = 2.f, bandHeight = 84.f, tabScale = headerTabScale, tabHeight = 36.f * tabScale, panelPadding = 12.f;
    const ImVec2 panelMin{border, border + bandHeight}, panelMax{width - border, height - border};
    {
        const auto headerColor = theme.festive ? ImVec4{training::holiday::pineHeader.r / 255.f, training::holiday::pineHeader.g / 255.f,
                                                        training::holiday::pineHeader.b / 255.f, 1.f}
                                               : uiColor(training::board::header);
        constexpr float rounding = 9.f;
        panel.PushClipRect({0, 0}, display, false);
        panel.AddRectFilled({0, 0}, {width, height}, IM_COL32(8, 8, 9, 255));
        {
            const Dithered dithered{panel, theme.panel};
            const int wash = panel.VtxBuffer.Size;
            panel.AddRectFilled({1.f, 1.f}, {width - 1.f, height - 1.f}, IM_COL32_WHITE, rounding);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(&panel, wash, panel.VtxBuffer.Size, {0, panelMin.y}, {0, panelMax.y},
                color(blend(blend(theme.panel, theme.text, .03f), theme.accent, .026f)), color(theme.panel));
        }
        panel.AddRectFilled({1.f, 1.f}, {width - 1.f, panelMin.y}, color(headerColor), rounding, ImDrawCornerFlags_Top);
        const int edge = panel.VtxBuffer.Size;
        panel.AddRect({1.f, 1.f}, {width - 1.f, height - 1.f}, IM_COL32_WHITE, rounding);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(&panel, edge, panel.VtxBuffer.Size, {0, 0}, {0, 220.f},
            color(blend(theme.panel, secondAccent(theme), .42f)), color(blend(theme.panel, theme.text, .10f)));
        if (theme.festive) {
            const double now = ImGui::GetTime();
            paintSnow(panel, {2.f, 2.f}, {width - 2.f, height - 2.f}, theme, now);
            paintStringLights(panel, {12.f, 2.f}, width - 24.f, now);
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0, 0, 0, 0});
        constexpr float logoSize = 60.f;
        // The middle of the darker band, which the brand is centred on.
        const float middle = (panelMin.y + 1.f) * .5f;
        const float left = panelMin.x + panelPadding;
        auto* logo = iconTexture(logo_.get());
        const float logoWidth = logo ? logoSize * brandLogoAspect : 0.f;
        if (logo) {
            const float y = middle - logoSize * .5f;
            paintIconGlow(panel, {left, y}, ImVec2{logoWidth, logoSize}, theme, iconGlow(logo));
            panel.AddImage(logo, {left, y}, {left + logoWidth, y + logoSize}, {0, 0}, {1, 1}, color(theme.accent));
            if (theme.festive) paintSantaHat(panel, {left + logoWidth * .50f, y + logoSize * .33f}, logoSize * .36f);
        }
        const float wordLeft = left + logoWidth + 8.f;
        const ImFont* wordmark = wordmarkFont_ ? wordmarkFont_ : ImGui::GetFont();
        const float wordSize = wordmarkFont_ ? wordmarkFont_->FontSize : wordmarkPixels;
        // Centred by the letters themselves, not by the line they sit in.
        const auto* capital = wordmark->FindGlyph('A');
        const float inkMiddle = capital ? (capital->Y0 + capital->Y1) * .5f * wordSize / wordmark->FontSize : wordSize * .5f;
        if (wordmarkFont_) panel.PushTextureID(wordmarkFont_->ContainerAtlas->TexID);
        panel.AddText(wordmark, wordSize, {std::round(wordLeft), std::round(middle - inkMiddle)}, color(theme.text), "ASCEND");
        if (wordmarkFont_) panel.PopTextureID();
        const float wordWidth = wordmark->CalcTextSizeA(wordSize, FLT_MAX, 0, "ASCEND").x;
#if BT_PLAYTEST_BUILD
        panel.AddText(ImGui::GetFont(), 14.f, {std::round(wordLeft + 1.f), panelMin.y - 17.f}, color(theme.secondary), "Playtest");
#endif
        panel.PopClipRect();

        constexpr float tabWidth = 124.f * tabScale, button = 42.f;
        const float tabsLeft = wordLeft + wordWidth + 36.f;
        ImGui::SetCursorScreenPos({tabsLeft, border + (bandHeight - tabHeight) * .5f});
        const auto shoulder = [&](int which) {
            const auto pos = ImGui::GetCursorScreenPos();
            buttonGlyph(panel, {pos.x + 15, pos.y + tabHeight * .5f}, which, theme, menu.playStation(), nullptr, menu.buttonIcon(which));
            ImGui::Dummy({30, tabHeight});
        };
        if (menu.controller()) {
            shoulder(9);
            ImGui::SameLine();
        }
        const std::array names{"Play", "Replays", "Settings"};
        const std::array<void*, 3> icons{iconTexture(playIcon_.get()), nullptr, iconTexture(settingsIcon_.get())};
        const auto pageNow = page_;
        ImVec2 first;
        float step = 0.f, target = 0.f;
        for (std::size_t i = 0; i < order.size(); ++i) {
            if (i) ImGui::SameLine();
            const bool shown = pageNow == order[i];
            const bool pressed = menuTab(menu, names[i], icons[i], tabWidth, shown, theme, false, order[i] == Page::replays,
                                         tabScale, tabFont_);
            if (!i) first = ImGui::GetItemRectMin();
            if (i == 1) step = ImGui::GetItemRectMin().x - first.x;
            if (shown) target = static_cast<float>(i);
            if (pressed) navigate(order[i]);
        }
        if (menu.controller()) {
            ImGui::SameLine();
            shoulder(10);
        }
        const bool settled = !menu.animate() || tabPosition_ < 0.f || std::abs(tabPosition_ - target) < .004f;
        tabPosition_ = settled ? target : std::lerp(tabPosition_, target, 1.f - std::exp(-io.DeltaTime / .038f));
        moving_ = !settled;
        const float x = std::round(first.x + step * tabPosition_), y = panelMin.y - 6.f;
        panel.AddRectFilled({x, y}, {x + tabWidth, y + 4.f}, color(secondAccent(theme)));

        // Neither button is a stop for the controller. Closing only hides Ascend in the tray.
        const float top = border + (bandHeight - button) * .5f, close = panelMax.x - 8.f - button;
        ImGui::SetCursorScreenPos({close - button - 4.f, top});
        if (menu.button("###minimize", {button, button}, training::MenuSound::back, false) && host_.minimize) host_.minimize();
        panel.AddRectFilled({close - button + 10.f, top + 21.f}, {close - 18.f, top + 23.f}, color(theme.text));
        ImGui::SetCursorScreenPos({close, top});
        if (menu.button("X###close", {button, button}, training::MenuSound::back, false) && host_.close) host_.close();
        ImGui::PopStyleColor();
        if (!updateVersion_.empty() && !switching) {
            const auto label = "Update to " + updateVersion_ + "###update";
            const float wide = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 28.f;
            ImGui::SetCursorScreenPos({close - button - 16.f - wide, top + 3.f});
            if (menu.button(label.c_str(), {wide, button - 6.f})) askUpdate_ = true;
        }
        dragArea_ = io.MousePos.y >= 0.f && io.MousePos.y < panelMin.y && !ImGui::IsAnyItemHovered() && !menu.previousPopup;
    }

    menu.content = true;
    const double now = ImGui::GetTime();
    if (shown_ != page_) pageSince_ = now;
    shown_ = page_;
    const float remaining = menu.animate() ? std::clamp(1.f - static_cast<float>((now - pageSince_) / .16), 0.f, 1.f) : 0.f;
    const float pageOpacity = 1.f - .14f * remaining * remaining * remaining;
    moving_ |= remaining > 0.f || theme.festive;
    const auto page = page_; // A page may lead to another one while it is being drawn.
    ImGui::PushID(static_cast<int>(page));
    const bool replaysPage = page == Page::replays && !introducing;
    float bodyTop = panelMin.y + 1.f;
    if (page == Page::settings) {
        ImGui::SetCursorScreenPos({panelMin.x + panelPadding, panelMin.y + 11.f});
        const int titleStart = panel.VtxBuffer.Size;
        headingWithIcon("Settings", 34.f / ImGui::GetFontSize(), iconTexture(settingsIcon_.get()), 40.f, theme, headings);
        if (pageOpacity < 1.f) fadeMenuVertices(panel, titleStart, pageOpacity);
        bodyTop = panelMin.y + 64.f;
        panel.AddLine({panelMin.x + panelPadding, bodyTop}, {panelMax.x - panelPadding, bodyTop}, color(tinted(theme, .24f)));
        bodyTop += 1.f;
    }
    ImGui::SetCursorScreenPos({panelMin.x, bodyTop});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
    // The window clips at half its padding, which would cut into the page.
    ImGui::PushClipRect(panelMin, panelMax, false);
    ImGui::BeginChild("##menu_content", {panelMax.x - panelMin.x, panelMax.y - 8.f - bodyTop}, false,
        ImGuiWindowFlags_AlwaysUseWindowPadding | (replaysPage ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : 0));
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.18f);
    if (!replaysPage) {
        menu.scroll(false);
        if (!watermark_ && logo_) watermark_ = loadMenuTexture(device, logo_->GetPathW(), brandWatermarkResolution, brandWatermarkRadius);
        const auto* body = ImGui::GetCurrentWindowRead();
        paintBackdrop(*ImGui::GetWindowDrawList(), {{body->Pos.x + 6.f, body->Pos.y + 6.f},
            {body->Pos.x + body->Size.x - 6.f, body->Pos.y + body->Size.y - 6.f}}, watermark_.Get(), theme, brandLogoAspect, -.13f, 1100.f, 1.6f);
    }
    const int bodyStart = ImGui::GetWindowDrawList()->VtxBuffer.Size;
    if (page == Page::play) {
#include "PlayPage.inl"
    } else if (page == Page::settings) {
#include "SettingsPage.inl"
    } else if (introducing) {
#include "SetupPage.inl"
    } else {
#include "ReplaysTab.inl"
        moving_ |= replayView_.review->animating; // A play is being shown.
    }
    if (pageOpacity < 1.f) fadeMenuBody(*ImGui::GetCurrentWindow(), bodyStart, pageOpacity);
    ImGui::EndChild();
    ImGui::PopClipRect();
    ImGui::PopID();

    if (page_ != Page::settings) colorPickerState.target = 0;
    if (colorPickerState.target == 1) colorPickerModal(menu, theme, headings, display, colorPickerState, look.custom, look.saved, true);
#include "RestartDialog.inl"
    ImGui::End();
    menu.finish();
    if (menu.sound) training::playMenuSound(*menu.sound, look.volume);
    ImGui::PopStyleColor(static_cast<int>(palette.size()));
    ImGui::PopStyleVar(10);
    if (menu.controller()) ImGui::SetMouseCursor(ImGuiMouseCursor_None);

    if (!(config == configBefore)) saver_.setConfig(config);
    changeLook(look);
    setOptions(choices);
}

} // namespace ascend::hub
