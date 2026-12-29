#include <random>
#include "Defense.h"
#include "DeveloperShotTrials.h"
#include "DefenseRecordedTracks.h"
#include "AscendTraining.h"
#include "LauncherLink.h"
#include "ReviewDesk.h"
#include "FreeplayTraining.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <initializer_list>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "MechanicsLabStage.h"
#include "ScoreGlyphs.h"
#include <shellapi.h>
#include <wincodec.h>
#include <d3dcompiler.h>
#include <xinput.h>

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

#include "FreeplayOptions.inl"
#include "window/RoutineTools.inl"
#include "window/ScoreLettering.inl"
#include "RingsMenu.inl"
#include "SummaryView.inl"
#include "window/StatsCharts.inl"
} // namespace

std::string AscendTraining::GetMenuName() { return "rl_power_shots"; }
std::string AscendTraining::GetMenuTitle() { return "Ascend"; }
std::string AscendTraining::MarkHint(const Settings& settings, bool pad)
{
    if (!pad || !settings.markButton) return std::string{"Press "} + training::menuKeys.at(settings.markKey);
    constexpr std::array playStation{"", "Create", "Options", "L3", "R3", "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right",
                                     "L1", "R1", "Cross", "Circle", "Square", "Triangle", "L2", "R2"};
    const auto at = static_cast<std::size_t>(settings.markButton);
    if (!playStationGlyphs_ && (at == 3 || at == 4)) return at == 3 ? "Press the left stick" : "Press the right stick";
    return std::string{"Press "} + (playStationGlyphs_ ? playStation.at(at) : training::controllerButtons.at(at));
}
float AscendTraining::TrialTested(int exercise, int tier) const
{
    std::vector<training::PackShot> shots;
    for (const auto* row : training::developerTrials(exercise, tier)) shots.push_back(row->shot);
    std::lock_guard lock(testedMutex_);
    return training::testedCount(tested_, "trial:" + std::to_string(exercise), tier, shots,
                                 static_cast<int>(shots.size())).share();
}

bool AscendTraining::IsActiveOverlay() { return true; }
bool AscendTraining::ShouldBlockInput()
{
    return menuOpen_ || menuInputSuppressed_;
}
void AscendTraining::OnOpen()
{
    const auto device = menuOpenDevice_.exchange(0);
    menuUsingController_ = device ? device > 0 : usingController_.load();
    menuInputSuppressed_ = true;
    menuPadEvents_ = 0;
    menuFreePlayAllowed_ = false;
    resetMenuFocus_ = true;
    restoreFreeplaySelectionOnOpen_ = true;
    benchmarkPreview_ = -1; // The builder previews nothing until a mechanic is pointed at.
    menuOpen_ = true;
    RefreshMenuInputHook();
}
void AscendTraining::OnClose()
{
    // Hand BakkesMod's cursor setting back the way it was found.
    if (ImGui::GetCurrentContext()) cursorKeeper_.release(ImGui::GetIO().MouseDrawCursor, ImGui::GetStyle().MouseCursorScale);
    menuOpen_ = false;
    replayView_.active = replayView_.typing = false; // Read the folders again next time.
    flagModalOpen_ = flagStandalone_ = false;
    ideasModalOpen_ = notesStandalone_ = false;
    checklistOpen_ = checklistStandalone_ = false;
    linesModalOpen_ = linesStandalone_ = false; // Standalone modals never wait behind a closed menu.
    if (replayView_.review) replayView_.review->popup.open = false;
    {
        std::lock_guard lock(uiMutex_);
        pendingMark_.reset();
    }
    openFlagModalOnOpen_ = false;
    openIdeasModalOnOpen_ = openStandaloneNotes_ = false;
    openLinesRequested_ = openStandaloneLines_ = false;
    openChecklistRequested_ = openStandaloneChecklist_ = false;
    l3FlagHoldStarted_.reset();
    l3FlagHoldProgress_ = 0.f;
    mechanicsLab_.editingLines = false;
    resetArenaScroll_ = true;
    RefreshMenuInputHook();
    menuPadEvents_ = 0;
    menuFreePlayAllowed_ = false;
    menuFreePlayProgress_ = 0;
    menuScrollAxis_ = 0;
    sideMouseNavigation_ = 0;
    bindingCapture_ = BindingCapture::none;
    labClip_.close();
    if (!view_.labRunning) senseiVoice_.hush();
}

void AscendTraining::LoadTrainingNotes()
{
    if (trainingNotesLoaded_) return;
    const auto folder = settingsPath_.parent_path();
    const auto path = folder / "BetterTraining-notes.txt";
    std::error_code error;
    const bool hasNotesFile = std::filesystem::exists(path, error);
    std::vector<TrainingNote> loaded;
    if (!error && hasNotesFile) {
        std::ifstream notes(path);
        while (notes >> std::ws && notes.peek() != std::char_traits<char>::eof()) {
            TrainingNote note{};
            std::string category;
            if (!(notes >> category >> std::quoted(note.text))) {
                trainingNotesError_ = "Could not read saved notes.";
                return;
            }
            if (category.starts_with("\xEF\xBB\xBF")) category.erase(0, 3);
            // Optional second quoted field. The next record starts with an unquoted category.
            if (notes >> std::ws; notes.peek() == '"' && !(notes >> std::quoted(note.origin))) {
                trainingNotesError_ = "Could not read saved notes.";
                return;
            }
            if (category == "1") continue; // Completed in the legacy format.
            if (category.starts_with("done-")) {
                note.done = true; // Checked off in the Notes tab; kept, struck through, until it is cleaned out.
                category.erase(0, 5);
            }
            if (category == "0") note.kind = NoteKind::unfinished;
            else {
                const auto kind = std::ranges::find(noteKindWords, category);
                if (kind == noteKindWords.end()) {
                    trainingNotesError_ = "Could not read saved notes.";
                    return;
                }
                note.kind = static_cast<NoteKind>(kind - noteKindWords.begin());
            }
            loaded.push_back(std::move(note));
        }
        if (!notes.is_open() || notes.bad() || (notes.fail() && !notes.eof())) {
            trainingNotesError_ = "Could not read saved notes.";
            return;
        }
    } else if (!error) {
        const auto legacyPath = folder / "BetterTraining-ideas.txt";
        const bool hasLegacyFile = std::filesystem::exists(legacyPath, error);
        if (!error && hasLegacyFile) {
            std::ifstream notes(legacyPath);
            std::string note;
            for (std::string line; std::getline(notes, line);) {
                if (line.empty()) {
                    if (!note.empty()) loaded.push_back({NoteKind::unfinished, std::exchange(note, {})});
                } else {
                    if (!note.empty()) note += '\n';
                    note += line;
                }
            }
            if (!note.empty()) loaded.push_back({NoteKind::unfinished, std::move(note)});
            if (!notes.is_open() || !notes.eof()) error = std::make_error_code(std::errc::io_error);
        }
    }
    if (error) {
        trainingNotesError_ = "Could not read saved notes.";
        return;
    }
    trainingNotes_ = std::move(loaded);
    trainingNotesLoaded_ = true;
    trainingNotesError_.clear();
}

bool AscendTraining::SaveTrainingNotes()
{
    const auto folder = settingsPath_.parent_path();
    const auto staged = folder / "BetterTraining-notes.tmp";
    std::ofstream notes(staged, std::ios::trunc);
    for (const auto& note : trainingNotes_) {
        notes << (note.done ? "done-" : "") << noteKindWords[static_cast<int>(note.kind)] << ' ' << std::quoted(note.text);
        if (!note.origin.empty()) notes << ' ' << std::quoted(note.origin);
        notes << '\n';
    }
    notes.close();
    std::error_code error;
    if (notes) std::filesystem::rename(staged, folder / "BetterTraining-notes.txt", error);
    if (!notes || error) {
        trainingNotesError_ = "Could not save notes. Try again.";
        return false;
    }
    trainingNotesError_.clear();
    return true;
}

namespace {
std::optional<std::vector<std::string>> readFlagLines(const std::filesystem::path& path)
{
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error) return std::nullopt;
    std::vector<std::string> lines;
    if (!exists) return lines;
    std::ifstream flags(path);
    for (std::string line; std::getline(flags, line);) lines.push_back(std::move(line));
    if (!flags.eof() || flags.bad()) return std::nullopt;
    return lines;
}
}

void AscendTraining::LoadFlags()
{
    const std::lock_guard lock(flagFileMutex_);
    savedFlags_.clear();
    flagFileAtLoad_.clear();
    flagsError_.clear();
    auto lines = readFlagLines(settingsPath_.parent_path() / "BetterTrainingFlags.jsonl");
    if (!lines) {
        flagsError_ = "Could not read previous flags.";
        return;
    }
    flagFileAtLoad_ = std::move(*lines);
    for (const auto& line : flagFileAtLoad_)
        savedFlags_.push_back({line, training::parseShotFlagJson(line)});
}

bool AscendTraining::SaveFlags()
{
    const std::lock_guard lock(flagFileMutex_);
    const auto folder = settingsPath_.parent_path();
    const auto path = folder / "BetterTrainingFlags.jsonl";
    const auto current = readFlagLines(path);
    if (!current || *current != flagFileAtLoad_) {
        flagsError_ = "Previous flags changed. Reopen Flag Shot and try again.";
        return false;
    }
    const auto staged = folder / "BetterTrainingFlags.tmp";
    std::ofstream flags(staged, std::ios::trunc);
    for (const auto& flag : savedFlags_) flags << flag.line << '\n';
    flags.close();
    std::error_code error;
    if (flags) std::filesystem::rename(staged, path, error);
    if (!flags || error) {
        flagsError_ = "Could not save flags. Try again.";
        return false;
    }
    flagFileAtLoad_.clear();
    for (const auto& flag : savedFlags_) flagFileAtLoad_.push_back(flag.line);
    flagsError_.clear();
    return true;
}

void AscendTraining::SetImGuiContext(uintptr_t context)
{
    ImGui::SetCurrentContext(reinterpret_cast<ImGuiContext*>(context));
}

// BakkesMod's DX11 ImGui backend stores shader resource views in ImTextureID.
// Loading here keeps the complete upload within Render(), including on hot reload.
void* AscendTraining::iconTexture(ImageWrapper* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = menuTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), 0, 0, false, true);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

// The Freestyle HUD's lettering, as the menu draws it. No glow: the atlas carries its own.
void* AscendTraining::scoreFontTexture()
{
    if (!scoreFont_ || !menuDevice_) return nullptr;
    auto [it, inserted] = menuTextures_.try_emplace(scoreFont_.get());
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), scoreFont_->GetPathW());
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

void* AscendTraining::benchmarkArtTexture()
{
    if (!benchmarkArt_ && benchmarkIcon_ && menuDevice_) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            // Its source size. The other places draw it small and prefilter it down.
            benchmarkArt_ = loadMenuTexture(*menuDevice_.Get(), benchmarkIcon_->GetPathW(), 256, 0, false, true);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return benchmarkArt_.Get();
}

void* AscendTraining::smallIconTexture(ImageWrapper* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = smallMenuTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), 42, 0, false, true);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

void* AscendTraining::lineArtTexture(ImageWrapper* image)
{
    // The other icons are plain shapes that read the same in either ink.
    if (!image || !menuDevice_ || (image != strikerIcon_.get() && image != doubleIcon_.get() && image != aerialIcon_.get()
            && image != groundGameIcon_.get() && image != offenceIcon_.get())) return nullptr;
    auto [it, inserted] = lineArtTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), lineArtPixels, 0, true);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

// Home tile artwork, prefiltered at the size it is drawn.
void* AscendTraining::tileIconTexture(ImageWrapper* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = tileIconTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), homeTileIcon, 0, false, true);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

// Rank art is 256-316px; without mipmaps the GPU aliases it badly at guide size, so prefilter it.
void* AscendTraining::rankTexture(ImageWrapper* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = rankMenuTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), rankGuideIconPixels);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

// Sensei's faces are drawn well below their source size, so they are filtered once for it.
void* AscendTraining::portraitTexture(ImageWrapper* image)
{
    if (!image || !menuDevice_) return nullptr;
    auto [it, inserted] = portraitTextures_.try_emplace(image);
    if (inserted) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            it->second = loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), 112);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return it->second.Get();
}

void* AscendTraining::labClipTexture(const std::filesystem::path& file)
{
    if (!menuDevice_) return nullptr;
    if (labClip_.file() != file) {
        labClip_.open(file);
        labClipTexture_.Reset();
    }
    unsigned width = 0, height = 0;
    if (!labClip_.frame(labClipPixels_, width, height)) return labClipTexture_.Get();
    ComPtr<ID3D11Resource> picture;
    if (!labClipTexture_ || width != labClipWidth_ || height != labClipHeight_) {
        labClipTexture_.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(menuDevice_->CreateTexture2D(&desc, nullptr, &texture))
            || FAILED(menuDevice_->CreateShaderResourceView(texture.Get(), nullptr, &labClipTexture_))) return nullptr;
        labClipWidth_ = width;
        labClipHeight_ = height;
    }
    labClipTexture_->GetResource(&picture);
    ComPtr<ID3D11DeviceContext> context;
    menuDevice_->GetImmediateContext(&context);
    D3D11_MAPPED_SUBRESOURCE target{};
    if (FAILED(context->Map(picture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &target))) return nullptr;
    for (unsigned y = 0; y < height; ++y)
        std::memcpy(static_cast<BYTE*>(target.pData) + static_cast<std::size_t>(y) * target.RowPitch,
                    labClipPixels_.data() + static_cast<std::size_t>(y) * width * 4, width * 4);
    context->Unmap(picture.Get(), 0);
    return labClipTexture_.Get();
}

void* AscendTraining::watermarkTexture(int kind, ImageWrapper* image)
{
    if (!menuDevice_) return nullptr;
    auto& texture = menuWatermarks_.at(kind);
    if (!texture && (kind == 3 || kind == 7)) {
        texture = proceduralWatermark(*menuDevice_.Get(), kind);
    } else if (!texture && image) {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE)
            // The brand mark is drawn several hundred pixels wide, so it keeps more of its source.
            texture = kind == brandWatermarkSlot
                ? loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), brandWatermarkResolution, brandWatermarkRadius)
                : loadMenuTexture(*menuDevice_.Get(), image->GetPathW(), watermarkResolution, trainingWatermarkRadius);
        if (SUCCEEDED(init)) CoUninitialize();
    }
    return texture.Get();
}

void* AscendTraining::drawnGlyphGlow(int kind)
{
    if (!menuDevice_) return nullptr;
    auto& glow = drawnGlyphGlows_[kind == 3 ? 0 : 1];
    if (!glow) glow = glowFromIcon(*menuDevice_.Get(), drawnGlyphMask(kind, 0.f), watermarkResolution, watermarkResolution);
    return glow.Get();
}

void AscendTraining::Render()
{
    auto* atlas = static_cast<ID3D11ShaderResourceView*>(ImGui::GetIO().Fonts->TexID);
    ComPtr<ID3D11Device> device;
    if (atlas) atlas->GetDevice(&device);
    if (menuDevice_.Get() != device.Get()) {
        menuTextures_.clear();
        benchmarkArt_.Reset();
        smallMenuTextures_.clear();
        tileIconTextures_.clear();
        lineArtTextures_.clear();
        rankMenuTextures_.clear();
        portraitTextures_.clear();
        labClip_.close();
        labClipTexture_.Reset();
        for (auto& watermark : menuWatermarks_) watermark.Reset();
        for (auto& glow : drawnGlyphGlows_) glow.Reset();
        headingTexture_.Reset();
        menuDevice_ = std::move(device);
        if (menuDevice_) {
            // BakkesMod owns the shared atlas. Bake headings at their actual draw sizes in a private atlas.
            if (!headingFonts_) {
                headingFonts_ = std::make_shared<ImFontAtlas>();
                bakeMenuHeadings(*headingFonts_, menuFontDir_);
            }
            unsigned char* pixels = nullptr;
            int width = 0, height = 0;
            headingFonts_->GetTexDataAsRGBA32(&pixels, &width, &height);
            if (pixels && width > 0 && height > 0)
                headingTexture_ = uploadMenuTexture(*menuDevice_.Get(), width, height, pixels);
        }
        if (headingFonts_) headingFonts_->SetTexID(headingTexture_.Get());
    }
    if (!menuDither_) menuDither_ = std::make_shared<MenuDither>();
    menuDither = static_cast<MenuDither*>(menuDither_.get());
    menuDither->prepare(menuDevice_.Get());
    const BodyFont bodyFont{headingFonts_.get()};
    Settings settings;
    Progress progress;
    std::shared_ptr<const std::vector<FreeplayArena>> arenas;
    {
        std::lock_guard lock(uiMutex_);
        settings = settings_;
        progress = view_;
        arenas = freeplayArenas_;
    }
    if (openFlagModalOnOpen_.exchange(false) && !progress.summaryReady) {
        flagModalOpen_ = true;
        flagStandalone_ = true;
        flagTagState_.fill(false);
        flagNote_.text.clear();
    }
    if (openIdeasModalOnOpen_.exchange(false) && training::developerFeaturesEnabled() && !progress.summaryReady) {
        ideasModalOpen_ = true;
        notesStandalone_ = openStandaloneNotes_.exchange(false);
        noteSavedThisOpen_ = false; // An unsaved draft stays in the box for next time.
    }
    if (openLinesRequested_.exchange(false) && training::developerFeaturesEnabled() && !progress.summaryReady) {
        linesModalOpen_ = true;
        linesStandalone_ = openStandaloneLines_.exchange(false);
    }
    if (!replayView_.review && !settingsPath_.empty()) replayView_.review = std::make_shared<ascend::review::Desk>(settingsPath_.parent_path());
    std::optional<ascend::review::Note> marked;
    {
        std::lock_guard lock(uiMutex_);
        marked.swap(pendingMark_);
    }
    if (replayView_.review) {
        auto& desk = *replayView_.review;
        desk.hint = MarkHint(settings, menuUsingController_);
        if (marked) {
            desk.book.refresh();
            desk.ask(std::move(*marked), false, true);
        }
    }
    const bool marking = replayView_.review && replayView_.review->popup.open;
    const bool markingAlone = marking && replayView_.review->popup.standalone;
    constexpr float checklistButtonWidth = 112.f;
    const auto openChecklist = [&](bool standalone) {
        checklistOpen_ = true;
        checklistStandalone_ = standalone;
        checklistEditing_.reset();
        checklistItems_.clear();
        training::loadProjectChecklist(settingsPath_.parent_path(), checklistItems_, checklistError_);
    };
    if (openChecklistRequested_.exchange(false)) {
        const bool standalone = openStandaloneChecklist_.exchange(false);
        if (training::developerFeaturesEnabled()) openChecklist(standalone);
    }

    std::optional<Action> request;
    bool dismissSummary = false;
    bool freePlayOffered = false;
    // Home and the pages one level below it; never a builder, library, editor or the Freeplay page.
    const auto freePlayLevel = [&] {
        switch (menuPage_) {
        case MenuPage::freeplay: case MenuPage::rings: case MenuPage::botMatch: case MenuPage::replays: case MenuPage::freestyle: case MenuPage::workshop: case MenuPage::aim: return false;
        case MenuPage::warmup: return !warmupBuilderOpen_;
        case MenuPage::benchmark: return progress.benchmarkRunning || benchmarkView_ == BenchmarkView::home;
        case MenuPage::lab: return progress.labRunning || mechanicsLab_.menu.page == ascend::lab::Session::Page::path;
        default: return true;
        }
    };
    bool changed = false;
    static const auto noMaps = std::make_shared<const ascend::workshop::Snapshot>();
    const auto workshop = workshopMaps_ ? workshopMaps_->snapshot() : noMaps;
    bool resetSettings = false;
    bool open = true;
    static ColorPickerState colorPickerState;
    static int shootingDurationOwner = 0;
    const auto display = ImGui::GetIO().DisplaySize;
    // The menu shows the color being picked. Only Apply keeps it: this copy of the settings is otherwise dropped.
    if (!resetMenuFocus_.load()) {
        if (colorPickerState.target == 1) settings.customAccent = colorPickerState.previewed();
        else if (colorPickerState.target == 3)
            settings.ringColor = {false, colorPickerState.r, colorPickerState.g, colorPickerState.b};
    }
    const auto theme = uiTheme(training::defaultAppearance, settings.accent, settings.customAccent,
        settings.christmasTheme);
    training::followMenuColor(settings.accent, settings.customAccent, settings.christmasTheme,
        settings.blockerColor, settings.customBlockerColor);
    const bool lightTheme = theme.light;
    const HeadingFont headings{headingFonts_.get()};
    const HeadingFont brandHeadings{headingFonts_.get(), true};
    const auto restoreFreeplaySelection = [&] {
        if (settings.recentArenas.empty()) return;
        const bool canUseRandom = settings.lastFreeplayRandomFavorite && !settings.favoriteArenas.empty()
            && (!arenas || std::ranges::any_of(*arenas, [&](const FreeplayArena& arena) {
                return settings.freeplayMaps.shows(arena.regular)
                    && std::ranges::find(settings.favoriteArenas, arena.id) != settings.favoriteArenas.end();
            }));
        const auto& lastMap = settings.recentArenas.front();
        if (settings.freeplayArena != lastMap || settings.freeplayRandomFavorite != canUseRandom) {
            pendingArenaPins_.clear();
            settings.freeplayArena = lastMap;
            settings.freeplayRandomFavorite = canUseRandom;
            changed = true;
        }
        if (menuPage_ == MenuPage::freeplay) {
            arenaFavoritesTab_ = canUseRandom;
            arenaSearch_[0] = '\0';
        }
    };
    if (restoreFreeplaySelectionOnOpen_.exchange(false) && menuPage_ == MenuPage::freeplay)
        restoreFreeplaySelection();
    const bool opening = resetMenuFocus_.exchange(false);
    if (opening) {
        menuTabPosition_ = -1.f;
        colorPickerState = {};
        shootingDurationOwner = 0;
        menuFocus_ = {};
        const bool benchmarkUnsaved = [&] { std::lock_guard lock(benchmarkMutex_); return benchmarkUnsaved_.has_value(); }();
        if (openBenchmark_.exchange(false) || progress.benchmarkRunning || benchmarkUnsaved) menuPage_ = MenuPage::benchmark;
        else if (mechanicsLab_.reopen.exchange(false) || progress.labRunning) menuPage_ = MenuPage::lab;
        else if (progress.warmupActive) menuPage_ = MenuPage::warmup;
        else if (progress.dailyActive) menuPage_ = MenuPage::daily;
        else if (progress.activeModeLabel == "Defense") menuPage_ = MenuPage::defense;
        else if (progress.activeModeLabel == "Ground Game") menuPage_ = MenuPage::groundGame;
        else if (progress.activeModeLabel == "Offense") menuPage_ = MenuPage::matchFlow;
        else if (progress.activeModeLabel == "Freeplay") menuPage_ = MenuPage::freeplay;
        else if (progress.activeModeLabel == "Rings") menuPage_ = MenuPage::rings;
        else if (progress.aimActive) menuPage_ = MenuPage::aim;
        else if (progress.activeModeLabel == "Freestyle") menuPage_ = MenuPage::freestyle;
        else if (progress.activeModeLabel == "Workshop") menuPage_ = MenuPage::workshop;
        else if (progress.activeModeLabel == "Warmup") menuPage_ = MenuPage::warmup;
        else if (progress.activeModeLabel == "Daily Challenge") menuPage_ = MenuPage::daily;
        else if (progress.activeModeLabel == "Striker" || progress.activeModeLabel == "Shooting Accuracy"
                 || progress.activeModeLabel == "Double Taps" || progress.activeModeLabel == "Aerial Shots") {
            menuPage_ = MenuPage::shooting;
            if (settings.exercise != progress.applied.exercise) {
                settings.selectExercise(progress.applied.exercise);
                changed = true;
            }
        }
    }
    auto events = menuPadEvents_.exchange(0);
    const auto& io = ImGui::GetIO();
    if ((events & training::menuEscape) && !(events & training::menuClose)) {
        // The game's input and the keyboard check both report a press, sometimes a frame apart. Count it once.
        const double now = ImGui::GetTime();
        if (menuEscapedAt_ >= 0. && now - menuEscapedAt_ < .15) events &= ~training::menuEscape;
        else {
            menuEscapedAt_ = now;
            // An open popup takes it as Back.
            if (menuFocus_.popup) events = (events & ~training::menuEscape) | training::menuBack;
        }
    }
    menuWantTextInput_ = io.WantTextInput || marking || flagModalOpen_ || ideasModalOpen_ || linesModalOpen_ || checklistOpen_
        || progress.summaryReady;
    const int enterKey = ImGui::GetKeyIndex(ImGuiKey_Enter);
    if (!opening && enterKey >= 0 && !io.WantTextInput && bindingCapture_ == BindingCapture::none
        && ImGui::IsKeyPressed(enterKey, false)) events |= training::menuEnter;
    if (events & training::menuEnter) menuUsingController_ = false;
    const bool mouseMoved = std::hypot(io.MouseDelta.x, io.MouseDelta.y) > 2.f;
    if (!opening && !events && (mouseMoved || ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || io.MouseWheel != 0))
        menuUsingController_ = false;
    const bool playStation = playStationGlyphs_.load();
    std::array<ImTextureID, 17> playStationTextures{};
    for (std::size_t i = 1; i < playStationTextures.size(); ++i)
        playStationTextures[i] = iconTexture(playStationIcons_[i].get());
    MenuInteraction menu{menuFocus_, events, menuUsingController_.load(), playStation, theme,
        {iconTexture(stickIcons_[0].get()), iconTexture(stickIcons_[1].get())}, playStationTextures,
        menuScrollAxis_.load(), settings.menuAnimations};
    const ImVec2 preferredMenuSize{1160.f, 826.f};
    const float menuHeight = std::min(preferredMenuSize.y, display.y - 44.f);
    const float menuWidth = std::min(preferredMenuSize.x * menuHeight / preferredMenuSize.y, display.x - 48.f);
    // Replays grows to the right for its panel, so the header's tabs stay where they were.
    const float replayExtra = menuPage_ == MenuPage::replays
        ? std::max(0.f, std::min(140.f * menuHeight / preferredMenuSize.y, display.x - 48.f - menuWidth)) : 0.f;
    const float menuLeft = std::min((display.x - menuWidth) / 2, display.x - 24.f - menuWidth - replayExtra);
    ImGui::SetNextWindowSize({menuWidth + replayExtra, menuHeight}, ImGuiCond_Always);
    ImGui::SetNextWindowPos({menuLeft + (menuWidth + replayExtra) / 2, display.y / 2}, ImGuiCond_Always, {0.5f, 0.5f});
    const bool hideMainForStandalone = markingAlone || (flagStandalone_ && flagModalOpen_) || (notesStandalone_ && ideasModalOpen_)
        || (linesStandalone_ && linesModalOpen_) || (checklistStandalone_ && checklistOpen_)
        || (checklistOpen_ && progress.summaryReady);
    ImGui::SetNextWindowBgAlpha(hideMainForStandalone ? 0.f : 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 19});
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {9, 8});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12, 11});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,
                        hideMainForStandalone ? 0.f : (lightTheme ? 2.f : ImGui::GetStyle().WindowBorderSize));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 8);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, cornerRounding(theme, 8.f));
    const std::array palette{
        std::pair{ImGuiCol_Text, theme.text},
        std::pair{ImGuiCol_TextDisabled, theme.secondary},
        std::pair{ImGuiCol_WindowBg, theme.background},
        std::pair{ImGuiCol_ChildBg, theme.panel},
        std::pair{ImGuiCol_PopupBg, blend(theme.background, theme.panel, lightTheme ? .94f : .54f)},
        std::pair{ImGuiCol_FrameBg, tinted(theme, theme.control)},
        std::pair{ImGuiCol_FrameBgHovered, tinted(theme, theme.control + .09f)},
        std::pair{ImGuiCol_FrameBgActive, tinted(theme, theme.control + .15f)},
        std::pair{ImGuiCol_SliderGrab, secondAccent(theme)},
        std::pair{ImGuiCol_SliderGrabActive, blend(secondAccent(theme), theme.text, .22f)},
        std::pair{ImGuiCol_Button, tinted(theme, theme.control)},
        std::pair{ImGuiCol_ButtonHovered, tinted(theme, theme.control + .11f)},
        std::pair{ImGuiCol_ButtonActive, tinted(theme, theme.selection)},
        std::pair{ImGuiCol_Header, tinted(theme, .18f)},
        std::pair{ImGuiCol_HeaderHovered, tinted(theme, .26f)},
        std::pair{ImGuiCol_HeaderActive, tinted(theme, theme.selection)},
        std::pair{ImGuiCol_Tab, theme.panel},
        std::pair{ImGuiCol_TabHovered, tinted(theme, .24f)},
        std::pair{ImGuiCol_TabActive, tinted(theme, theme.selection * .75f)},
        std::pair{ImGuiCol_Border, tinted(theme, lightTheme ? .66f : .22f)},
        std::pair{ImGuiCol_Separator, tinted(theme, .24f)},
        std::pair{ImGuiCol_CheckMark, secondAccent(theme)},
        std::pair{ImGuiCol_NavHighlight, theme.accent},
        std::pair{ImGuiCol_ResizeGrip, tinted(theme, .45f)},
        std::pair{ImGuiCol_ResizeGripHovered, tinted(theme, .75f)},
        std::pair{ImGuiCol_ResizeGripActive, theme.accent},
        std::pair{ImGuiCol_ScrollbarBg, ImVec4{0, 0, 0, 0}},
        std::pair{ImGuiCol_ScrollbarGrab, tinted(theme, lightTheme ? .53f : .43f)},
        std::pair{ImGuiCol_ScrollbarGrabHovered, tinted(theme, .72f)},
        std::pair{ImGuiCol_ScrollbarGrabActive, secondAccent(theme)},
    };
    for (const auto& [slot, shade] : palette) ImGui::PushStyleColor(slot, shade);

    struct BindingRow {
        const char* label;
        const char* keyboardId;
        const char* controllerId;
        BindingCapture keyboardCapture;
        BindingCapture controllerCapture;
        int key;
        int button;
        const char* unset = nullptr; // Shown for a binding that follows something else until one is set.
    };
    const auto benchmarkBindingRows = [](const training::benchmark::Binds& binds) {
        return std::array{
            BindingRow{"Count It",
                "##count_keyboard", "##count_controller", BindingCapture::countKeyboard, BindingCapture::countController,
                binds.countKey, binds.countButton},
            BindingRow{"Don't Count",
                "##dont_keyboard", "##dont_controller", BindingCapture::dontKeyboard, BindingCapture::dontController,
                binds.dontKey, binds.dontButton},
        };
    };
    const auto drawBindingRows = [&](std::span<const BindingRow> rows, float width, float labelInset) {
        const float bindingWidth = std::clamp(width * .28f, 88.f, 158.f);
        const float left = ImGui::GetCursorPosX();
        const float keyboardX = left + width - 2.f * bindingWidth - 8.f;
        const float controllerX = keyboardX + bindingWidth + 8.f;
        constexpr float captionScale = .91f;
        const auto captionX = [&](float column, const char* label) {
            return column + (bindingWidth - ImGui::CalcTextSize(label).x * captionScale) * .5f;
        };
        ImGui::SetCursorPosX(captionX(keyboardX, "Keyboard"));
        menuHeading("Keyboard", captionScale, theme.secondary);
        ImGui::SameLine(captionX(controllerX, "Controller"));
        menuHeading("Controller", captionScale, theme.secondary);

        const auto capture = bindingCapture_.load();
        bool bindHovered = false;
        for (const auto& row : rows) {
            ImGui::SetCursorPosX(left + labelInset);
            menuHeading(row.label, 1.f, theme.text, 36.f);
            ImGui::SameLine(keyboardX);
            if (bindingButton(menu, row.keyboardId, bindingWidth, capture == row.keyboardCapture,
                              row.unset && row.key < 0 ? row.unset : training::menuKeys.at(row.key), 0, theme)) {
                bindingCapture_ = capture == row.keyboardCapture ? BindingCapture::none : row.keyboardCapture;
            }
            bindHovered |= ImGui::IsItemHovered();
            ImGui::SameLine(controllerX);
            if (bindingButton(menu, row.controllerId, bindingWidth, capture == row.controllerCapture,
                              row.unset && row.button == 0 && capture != row.controllerCapture ? row.unset : nullptr,
                              row.button, theme)) {
                bindingCapture_ = capture == row.controllerCapture ? BindingCapture::none : row.controllerCapture;
            }
            bindHovered |= ImGui::IsItemHovered();
        }
        if (ImGui::IsMouseClicked(0) && !bindHovered && (!menu.previousPopup || menu.popupControls))
            bindingCapture_ = BindingCapture::none;
    };

    // Home keeps its place: the row of the page just left takes the focus.
    const auto rememberHomeRow = [&] {
        const auto page = tabPage(menuPage_) ? trainingPage_ : menuPage_;
        switch (page) {
        case MenuPage::shooting: homeRow_ = settings.exerciseIndex(); break;
        case MenuPage::defense: homeRow_ = 3; break;
        case MenuPage::groundGame: homeRow_ = 4; break;
        case MenuPage::matchFlow: homeRow_ = 5; break;
        case MenuPage::warmup: homeRow_ = 6; break;
        case MenuPage::daily: homeRow_ = 7; break;
        case MenuPage::freeplay: homeRow_ = 8; break;
        case MenuPage::benchmark: homeRow_ = 9; break;
        case MenuPage::lab: homeRow_ = 10; break;
        case MenuPage::rings: homeRow_ = 11; break;
        case MenuPage::botMatch: homeRow_ = 12; break;
        case MenuPage::freestyle: homeRow_ = 13; break;
        case MenuPage::workshop: homeRow_ = 14; break;
        case MenuPage::aim: homeRow_ = 15; break;
        default: break;
        }
    };
    const auto back = [&] {
        bindingCapture_ = BindingCapture::none;
        menu.reset();
        if (menuPage_ == MenuPage::home) {
            open = false;
            return;
        }
        if (menuPage_ == MenuPage::warmup && warmupBuilderOpen_) {
            warmupBuilderOpen_ = false;
            return;
        }
        if (menuPage_ == MenuPage::workshop && std::exchange(workshopFromWarmup_, false)) {
            menuPage_ = MenuPage::warmup;
            return;
        }
        if (menuPage_ == MenuPage::benchmark && !progress.benchmarkRunning && BenchmarkBack()) return;
        if (menuPage_ == MenuPage::lab && mechanicsLab_.menu.page != ascend::lab::Session::Page::path) {
            mechanicsLab_.menu.page = ascend::lab::Session::Page::path;
            mechanicsLab_.menu.turn = 0.f;
            mechanicsLab_.menu.row = -1;
            if (!progress.labRunning) senseiVoice_.hush();
            return;
        }
        rememberHomeRow();
        forwardPages_.push_back(menuPage_);
        menuPage_ = tabPage(menuPage_) ? trainingPage_ : MenuPage::home;
    };
    const auto navigate = [&](MenuPage page) {
        bindingCapture_ = BindingCapture::none;
        menu.reset();
        if (tabPage(page) && !tabPage(menuPage_)) trainingPage_ = menuPage_;
        if (page == MenuPage::home) rememberHomeRow();
        const bool enteringFreeplay = page == MenuPage::freeplay && menuPage_ == MenuPage::home;
        if (page == MenuPage::warmup && menuPage_ == MenuPage::home) {
            warmupBuilderOpen_ = false;
            warmupSelected_ = -1;
        }
        if (page == MenuPage::benchmark && menuPage_ == MenuPage::home) benchmarkSelected_ = -1;
        if (page == MenuPage::freestyle && menuPage_ == MenuPage::home) freestyleShot_ = 0;
        if (page == MenuPage::workshop) {
            workshopTabPicked_ = workshopDeleteAsked_ = workshopFromWarmup_ = false;
            workshopNotice_.clear();
        }
        const bool enteringRings = page == MenuPage::rings && menuPage_ == MenuPage::home;
        const bool enteringMatch = page == MenuPage::botMatch && menuPage_ == MenuPage::home;
        menuPage_ = page;
        if (enteringFreeplay) restoreFreeplaySelection();
        if (enteringRings || enteringMatch) {
            pendingArenaPins_.clear();
            arenaFavoritesTab_ = enteringRings ? settings.ringsRandomFavorite : settings.botMatchRandomFavorite;
            arenaSearch_[0] = '\0';
        }
        forwardPages_.clear();
    };
    const int mouseNavigation = sideMouseNavigation_.exchange(0);
    if (mouseNavigation < 0 && !checklistOpen_) {
        back();
        menu.sound = training::MenuSound::back;
    }
    if (mouseNavigation > 0 && !checklistOpen_ && !forwardPages_.empty()) {
        bindingCapture_ = BindingCapture::none;
        menuPage_ = forwardPages_.back();
        if (menuPage_ == MenuPage::freeplay) restoreFreeplaySelection();
        forwardPages_.pop_back();
        menu.reset();
    }
    // Leaving a warmup summary opens Home. Reopening logic would pick the Warmup page instead,
    // because the routine stays active until the next game tick.
    const auto leaveSummary = [&](bool warmup) {
        open = warmup;
        if (warmup) {
            menuPage_ = MenuPage::home;
            menu.reset();
        } else resetMenuFocus_ = true;
    };
    if (menuPage_ != MenuPage::replays) replayView_.active = replayView_.typing = false;
    const auto controllerCanClose = [&] { return menuPage_ == MenuPage::home; };
    // Escape and Circle: up one level, and out of the menu only from Home.
    const auto stepBack = [&] {
        if (controllerCanClose()) open = false;
        else if (menuPage_ == MenuPage::replays && replayView_.typing) replayView_.renaming = false; // The box takes it.
        else if (menuPage_ == MenuPage::replays && replayView_.calendar) {
            replayView_.calendar = false;
            replayView_.toCalendar = menu.controller();
        }
        else if (menuPage_ == MenuPage::replays && menu.controller() && replayView_.inDetails) {
            replayView_.toList = true;
            replayView_.toDetails = false;
        }
        else if (menuPage_ == MenuPage::stats && statsFiltersOpen_) statsFiltersOpen_ = false;
        else if (menuPage_ == MenuPage::workshop && workshopDeleteAsked_) workshopDeleteAsked_ = false;
        else if (tabPage(menuPage_)) navigate(MenuPage::home);
        else back();
    };
    if (marking) {
        // Its own popup takes Escape and Circle.
    } else if ((events & training::menuEscape) && !checklistOpen_) {
        if ((menuPage_ == MenuPage::freeplay || menuPage_ == MenuPage::rings || menuPage_ == MenuPage::botMatch) && arenaFiltersOpen_) {
            arenaFiltersOpen_ = false;
            menu.sound = training::MenuSound::back;
        } else if (menuPage_ == MenuPage::replays && replayView_.filtersOpen && !replayView_.typing) {
            replayView_.filtersOpen = false;
            menu.sound = training::MenuSound::back;
        } else if (ideasModalOpen_) {
            ideasModalOpen_ = false;
            if (std::exchange(notesStandalone_, false)) open = false;
            menu.sound = training::MenuSound::back;
        } else if (linesModalOpen_) {
            linesModalOpen_ = false; // Drops whatever is still being typed.
            if (std::exchange(linesStandalone_, false)) open = false;
            menu.sound = training::MenuSound::back;
        } else if (flagModalOpen_) {
            flagModalOpen_ = false;
            if (flagStandalone_) { flagStandalone_ = false; open = false; }
            menu.sound = training::MenuSound::back;
        } else if (progress.summaryReady && !io.WantTextInput) {
            dismissSummary = true;
            progress.summaryReady = false;
            {
                std::lock_guard lock(uiMutex_);
                view_.summaryReady = false;
                if (progress.lastSummary.isWarmupBlock) view_.warmupActive = false;
            }
            if (progress.lastSummary.isWarmupBlock) progress.warmupActive = false;
            leaveSummary(progress.lastSummary.isWarmupBlock);
            menu.sound = training::MenuSound::back;
        } else if (!((menuPage_ == MenuPage::warmup || menuPage_ == MenuPage::benchmark) && menu.previousPopup)) {
            if (events & training::menuClose) open = false;
            else stepBack();
            menu.sound = training::MenuSound::back;
        }
    } else if (!menu.previousPopup && !checklistOpen_) {
        if (menu.input(training::menuBack)) {
            if (ideasModalOpen_) {
                ideasModalOpen_ = false;
                if (std::exchange(notesStandalone_, false)) open = false;
            }
            else if (linesModalOpen_) {
                linesModalOpen_ = false;
                if (std::exchange(linesStandalone_, false)) open = false;
            }
            else if (flagModalOpen_) { flagModalOpen_ = false; if (flagStandalone_) { flagStandalone_ = false; open = false; } }
            else if (progress.summaryReady && !io.WantTextInput) {
                dismissSummary = true;
                progress.summaryReady = false;
                {
                    std::lock_guard lock(uiMutex_);
                    view_.summaryReady = false;
                    if (progress.lastSummary.isWarmupBlock) view_.warmupActive = false;
                }
                if (progress.lastSummary.isWarmupBlock) progress.warmupActive = false;
                leaveSummary(progress.lastSummary.isWarmupBlock);
            }
            else if ((menuPage_ == MenuPage::freeplay || menuPage_ == MenuPage::rings || menuPage_ == MenuPage::botMatch) && arenaFiltersOpen_) arenaFiltersOpen_ = false;
            // From a replay's details Back goes to the list first.
            else if (menuPage_ == MenuPage::replays && replayView_.filtersOpen && !replayView_.calendar
                     && !(menu.controller() && replayView_.inDetails)) {
                replayView_.filtersOpen = false;
                replayView_.toFilters = menu.controller();
            }
            else stepBack();
            menu.sound = training::MenuSound::back;
        }
        else if (menu.input(training::menuTraining) || menu.input(training::menuSettings)) {
            // L1/R1 step through the whole tab strip and wrap, so every tab is reachable either way.
            const auto order = tabOrder();
            const auto found = std::ranges::find(order, menuPage_);
            const auto current = found == order.end() ? 0 : static_cast<std::size_t>(found - order.begin());
            const auto next = (current + (menu.input(training::menuSettings) ? 1 : order.size() - 1)) % order.size();
            navigate(next ? order[next] : trainingPage_);
            menu.sound = training::MenuSound::accept;
        }
    }

    const std::array<ImageWrapper*, 9> glyphImages{
        strikerIcon_.get(), doubleIcon_.get(), aerialIcon_.get(), nullptr, groundGameIcon_.get(),
        offenceIcon_.get(), warmupIcon_.get(), nullptr, freeplayIcon_.get()
    };
    std::array<void*, 9> playlistIcons{};
    for (std::size_t i = 0; i < glyphImages.size(); ++i) playlistIcons[i] = iconTexture(glyphImages[i]);
    const auto backdrop = [&](ImRect bounds, int kind, float maxWidth, float strength = 1.f) {
        const auto region = ImGui::GetCurrentWindow()->InnerRect;
        bounds.ClipWith(region);
        if (bounds.GetWidth() < 90.f || bounds.GetHeight() < 80.f) return;
        const bool brand = kind == brandWatermarkSlot;
        auto* image = brand ? trainingIcon_.get() : kind == clockWatermarkSlot ? clockIcon_.get() : glyphImages.at(kind);
        paintBackdrop(*ImGui::GetWindowDrawList(), bounds, watermarkTexture(kind, image), theme,
                      brand ? brandLogoAspect : 1.f, kind % 2 ? -.13f : .15f, maxWidth * 1.18f, strength);
    };
    const std::array<void*, 15> warmupIcons{
        smallIconTexture(strikerIcon_.get()), smallIconTexture(doubleIcon_.get()), smallIconTexture(aerialIcon_.get()), nullptr,
        smallIconTexture(groundGameIcon_.get()), smallIconTexture(offenceIcon_.get()), smallIconTexture(warmupIcon_.get()), nullptr,
        smallIconTexture(freeplayIcon_.get()), nullptr, nullptr, smallIconTexture(ringsIcon_.get()),
        smallIconTexture(benchmarkIcon_.get()), smallIconTexture(offenceIcon_.get()), smallIconTexture(workshopIcon_.get())};
    const auto glyphGlow = [&](int kind) -> ImTextureID {
        if (kind == 3 || kind == 7) return drawnGlyphGlow(kind);
        return kind >= 0 && kind < static_cast<int>(warmupIcons.size()) ? iconGlow(warmupIcons[kind]) : nullptr;
    };
    const auto rankGuides = [&]<std::size_t N>(const std::array<std::pair<int, int>, N>& pairs,
                                              const std::array<const char*, N>& labels) {
        std::array<RankGuide, N> guides{};
        for (std::size_t i = 0; i < N; ++i) {
            const auto [low, high] = pairs[i];
            guides[i] = {rankTexture(rankIcons_[low].get()), rankTexture(rankIcons_[high].get()), labels[i]};
        }
        return guides;
    };

    if (progress.summaryReady && !summaryModalOpen_) {
        menu.sound = training::MenuSound::open;
        summaryContentHeight_ = 0.f;
        summaryOpenedAt_ = ImGui::GetTime();
    }
    summaryModalOpen_ = progress.summaryReady;
    if (progress.summaryReady && !checklistOpen_) {
#include "window/SummaryWindow.inl"
    } else if (ImGui::Begin("Ascend###rl_power_shots_v4", &open,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar
                     | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
#include "window/MenuHeader.inl"

        menu.content = true;
        const bool home = menuPage_ == MenuPage::home;
        const bool shooting = menuPage_ == MenuPage::shooting;
        const bool defense = menuPage_ == MenuPage::defense;
        const bool groundPage = menuPage_ == MenuPage::groundGame;
        const bool flowPage = menuPage_ == MenuPage::matchFlow;
        const bool warmupPage = menuPage_ == MenuPage::warmup;
        const bool warmupBuilder = warmupPage && warmupBuilderOpen_;
        const bool warmupIntro = warmupPage && !warmupBuilder;
        const bool dailyPage = menuPage_ == MenuPage::daily;
        const bool freeplayPage = menuPage_ == MenuPage::freeplay;
        const bool ringsPage = menuPage_ == MenuPage::rings;
        const bool matchPage = menuPage_ == MenuPage::botMatch;
        const bool freestylePage = menuPage_ == MenuPage::freestyle;
        if (menuPage_ == MenuPage::aim && training::playtestBuild) menuPage_ = MenuPage::home;
        const bool aimPage = menuPage_ == MenuPage::aim;
        const bool workshopPage = menuPage_ == MenuPage::workshop;
        const bool showSettingsFooter = menuPage_ == MenuPage::settings;
        int subpage = 0, lesson = 0;
        if (shooting) subpage = settings.exerciseIndex();
        else if (warmupBuilder) subpage = 1;
        else if (menuPage_ == MenuPage::benchmark) subpage = static_cast<int>(benchmarkView_.load());
        else if (menuPage_ == MenuPage::lab) {
            subpage = static_cast<int>(mechanicsLab_.menu.page);
            if (!freePlayLevel()) lesson = static_cast<int>(mechanicsLab_.menu.mechanic);
        }
        const std::array surface{static_cast<int>(menuPage_), subpage, lesson};
        const double menuTime = ImGui::GetTime();
        if (opening || (menuSurface_ && *menuSurface_ != surface)) menuSurfaceChangedAt_ = menuTime;
        menuSurface_ = surface;
        const float remaining = menu.animate()
            ? std::clamp(1.f - static_cast<float>((menuTime - menuSurfaceChangedAt_) / .16), 0.f, 1.f) : 0.f;
        const float pageOpacity = 1.f - .14f * remaining * remaining * remaining;
        std::optional<unsigned> favoriteTarget;
        const FreeplayArena* arenaFavoriteTarget = nullptr;
        ImGui::PushID(static_cast<int>(menuPage_));

        ImGuiID pointsInfoId = 0; // Where focus goes back to when How points work closes.
        // The Replays tab already names its page and has no footer, so its lists get that room.
        const bool replaysPage = menuPage_ == MenuPage::replays;
        if (!home && !replaysPage) {
            // The board style leaves the title on the panel itself and gives it more room.
            const float headerBottom = tabsBottom + (theme.board ? 64.f : 56.f);
            const float titleSize = theme.board ? 34.f : pageTitleSize;
            const float titleIcon = theme.board ? 40.f : 36.f;
            if (!theme.board)
                panel.AddRectFilled({panelMin.x + 1.f, tabsBottom + 1.f},
                                    {panelMax.x - 1.f, headerBottom}, color(headerColor));
            ImGui::SetCursorScreenPos({panelMin.x + panelPadding, tabsBottom + (theme.board ? 11.f : 9.f)});
            const bool benchmarkSubpage = (menuPage_ == MenuPage::benchmark || menuPage_ == MenuPage::lab) && !freePlayLevel();
            const bool showBackButton = !showSettingsFooter && !tabPage(menuPage_);
            if (showBackButton && menu.homeButton(theme.board ? ImVec2{108, 40} : ImVec2{94, 38}, (warmupPage && !warmupIntro) || benchmarkSubpage || (workshopPage && workshopFromWarmup_) ? "Back" : "Home")) {
                back();
            }
            if (showBackButton && ImGui::GetContentRegionAvail().x >= 260) ImGui::SameLine();
            const char* pageTitle = defense ? "Defense"
                : groundPage ? "Ground Game (1v1)"
                : flowPage ? "Offense"
                : warmupPage ? (warmupBuilder ? "Build Your Warmup" : "Warmup")
                : freeplayPage ? "Freeplay"
                : ringsPage ? "Rings"
                : matchPage ? "Bot Matches"
                : freestylePage ? "Freestyle"
                : aimPage ? "Aim Trainer"
                : workshopPage ? "Workshop"
                : dailyPage ? "Daily Challenge"
                : showSettingsFooter ? "Settings"
                : menuPage_ == MenuPage::benchmark ? (progress.benchmarkRunning ? "The Benchmark"
                    : benchmarkView_ == BenchmarkView::plan ? "Build Your Benchmark" : "The Benchmark")
                : menuPage_ == MenuPage::lab ? (freePlayLevel() ? "Mechanics Lab"
                    : mechanicsLab_.menu.page == ascend::lab::Session::Page::horse ? "H-O-R-S-E"
                    : ascend::lab::text::mechanics[static_cast<std::size_t>(mechanicsLab_.menu.mechanic)].name)
                : menuPage_ == MenuPage::stats ? "Stats"
                : (settings.exercise == training::Exercise::striker ? "Striker" : settings.title());
            const int headerKind = defense ? 3 : groundPage ? 4 : flowPage || matchPage ? 5 : warmupPage ? 6 : dailyPage ? 7 : freeplayPage ? 8 : settings.exerciseIndex();
            const int titleStart = panel.VtxBuffer.Size;
            if (aimPage) {
                aimIcon(panel, ImGui::GetCursorScreenPos(), titleIcon, theme);
                ImGui::Dummy({titleIcon, titleIcon});
                ImGui::SameLine(0, 9);
                menuHeading(pageTitle, titleSize / ImGui::GetFontSize(), theme.text, titleIcon, headings);
            } else if (menuPage_ == MenuPage::stats || menuPage_ == MenuPage::benchmark || menuPage_ == MenuPage::lab || ringsPage || freestylePage || workshopPage) {
                headingWithIcon(pageTitle, titleSize / ImGui::GetFontSize(),
                    iconTexture(menuPage_ == MenuPage::stats ? statsIcon_.get()
                        : menuPage_ == MenuPage::lab ? labIcon_.get() : ringsPage ? ringsIcon_.get() : freestylePage ? freestyleIcon_.get() : workshopPage ? workshopIcon_.get() : benchmarkIcon_.get()), titleIcon, theme, headings);
            } else if (showSettingsFooter) {
                headingWithIcon("Settings", titleSize / ImGui::GetFontSize(), gearTexture, titleIcon, theme, headings);
            } else {
                const auto iconOrigin = ImGui::GetCursorScreenPos();
                paintIconGlow(panel, iconOrigin, titleIcon, theme, glyphGlow(headerKind));
                paintPlaylistGlyph(panel, iconOrigin, titleIcon, headerKind, theme, warmupIcons);
                ImGui::Dummy({titleIcon, titleIcon});
                ImGui::SameLine(0, 9);
                menuHeading(pageTitle, titleSize / ImGui::GetFontSize(), theme.text, titleIcon, headings);
            }
            // Freestyle keeps its points and rules behind the info button.
            if (freestylePage) {
                constexpr float wide = 44.f, tall = 40.f;
                const ImVec2 at{panelMax.x - panelPadding - wide, tabsBottom + 11.f};
                ImGui::SetCursorScreenPos(at);
                const bool wasContent = std::exchange(menu.content, false);
                if (menu.button("###points_info", {wide, tall})) freestyleInfoOpen_ = true;
                menu.content = wasContent;
                pointsInfoId = ImGui::GetID("###points_info");
                const ImVec2 middle{at.x + wide * .5f, at.y + tall * .5f};
                const ImU32 ink = color(theme.text);
                panel.AddCircle(middle, 11.f, ink, 28, 2.f);
                panel.AddCircleFilled({middle.x, middle.y - 5.f}, 1.8f, ink, 10);
                panel.AddLine({middle.x, middle.y - 1.f}, {middle.x, middle.y + 6.5f}, ink, 2.4f);
                if (menu.controller() && menu.focused("###points_info"))
                    panel.AddText({at.x - ImGui::CalcTextSize("How points work").x - 10.f,
                                   std::floor(middle.y - ImGui::GetFontSize() * .5f)}, color(theme.secondary), "How points work");
            }
            if (pageOpacity < 1.f) fadeMenuVertices(panel, titleStart, pageOpacity);
            divider(headerBottom);
            ImGui::SetCursorScreenPos({panelMin.x, headerBottom + 1.f});
        }

        const float footerHeight = replaysPage ? 8.f : (shooting || defense || groundPage || flowPage || warmupPage || dailyPage || freeplayPage || ringsPage || matchPage || freestylePage || workshopPage || aimPage) ? 67.f : 60.f;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
        const ImGuiWindowFlags bodyFlags = ImGuiWindowFlags_AlwaysUseWindowPadding
            | (freeplayPage || ringsPage || matchPage || freestylePage || workshopPage || replaysPage ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : 0);
        // Map tiles on the Freeplay and Rings pages.
        const auto arenaTexture = [&](const std::string& id) -> ImTextureID {
            if (!menuDevice_ || settingsPath_.empty() || id.empty()
                || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos)
                return nullptr;
            auto [entry, inserted] = arenaTextures_.try_emplace(id);
            if (inserted) {
                const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (SUCCEEDED(init) || init == RPC_E_CHANGED_MODE) {
                    const auto assetFolder = menuFontDir_.empty() ? settingsPath_.parent_path() : menuFontDir_;
                    const auto path = assetFolder / "AscendArenaPreviews" / (id + ".png");
                    entry->second = loadMenuTexture(*menuDevice_.Get(), path.wstring(), 640);
                    if (!entry->second) {
                        const auto bundled = assetFolder / "AscendArenaArtwork" / (id + ".png");
                        entry->second = loadMenuTexture(*menuDevice_.Get(), bundled.wstring(), 640);
                    }
                }
                if (SUCCEEDED(init)) CoUninitialize();
            }
            return entry->second.Get();
        };
        // A map's picture, filling its frame. The pictures arrive from the Workshop service one by one.
        const auto workshopPicture = [&](ImDrawList& draw, const ascend::workshop::Map& map, ImVec2 min, ImVec2 max, bool tile, float lean = 0.f) {
            auto found = workshopTextures_.find(map.id);
            if (found == workshopTextures_.end() && workshopMaps_ && menuDevice_ && workshopUploadFrame_ != ImGui::GetFrameCount()) {
                if (const auto picture = workshopMaps_->picture(map)) {
                    workshopUploadFrame_ = ImGui::GetFrameCount(); // One a frame keeps the menu smooth.
                    if (workshopTextures_.size() >= 120)
                        workshopTextures_.erase(std::ranges::min_element(workshopTextures_, {}, [](const auto& entry) { return entry.second.seen; }));
                    const UINT width = static_cast<UINT>(picture->width), height = static_cast<UINT>(picture->height);
                    WorkshopTexture texture;
                    texture.aspect = static_cast<float>(width) / static_cast<float>(height);
                    texture.full = uploadMenuTexture(*menuDevice_.Get(), width, height, picture->rgba.data());
                    // Half the size for the tiles, so small pictures stay clean.
                    const UINT halfWidth = std::max(1u, width / 2), halfHeight = std::max(1u, height / 2);
                    std::vector<unsigned char> half(static_cast<std::size_t>(halfWidth) * halfHeight * 4);
                    for (UINT y = 0; y < halfHeight; ++y) for (UINT x = 0; x < halfWidth; ++x) for (UINT c = 0; c < 4; ++c) {
                        const auto sample = [&](UINT sx, UINT sy) {
                            return static_cast<unsigned>(picture->rgba[(static_cast<std::size_t>(std::min(sy, height - 1)) * width + std::min(sx, width - 1)) * 4 + c]);
                        };
                        half[(static_cast<std::size_t>(y) * halfWidth + x) * 4 + c] = static_cast<unsigned char>((sample(2 * x, 2 * y)
                            + sample(2 * x + 1, 2 * y) + sample(2 * x, 2 * y + 1) + sample(2 * x + 1, 2 * y + 1) + 2) / 4);
                    }
                    texture.tile = uploadMenuTexture(*menuDevice_.Get(), halfWidth, halfHeight, half.data());
                    found = workshopTextures_.emplace(map.id, std::move(texture)).first;
                }
            }
            auto* view = found == workshopTextures_.end() ? nullptr : (tile ? found->second.tile : found->second.full).Get();
            if (!view) { // The Workshop icon stands in.
                const float side = std::floor((max.y - min.y) * .46f);
                auto faint = theme;
                faint.accent = blend(theme.panel, theme.secondary, .45f);
                paintIcon(draw, iconTexture(workshopIcon_.get()), {std::floor((min.x + max.x - side) * .5f), std::floor((min.y + max.y - side) * .5f)}, side, faint);
                return;
            }
            found->second.seen = ImGui::GetFrameCount();
            const float frame = (max.x - min.x) / (max.y - min.y), aspect = found->second.aspect;
            float insetX = aspect > frame ? (1.f - frame / aspect) * .5f : 0.f, insetY = aspect < frame ? (1.f - aspect / frame) * .5f : 0.f;
            insetX += (1.f - 2.f * insetX) * lean * .5f;
            insetY += (1.f - 2.f * insetY) * lean * .5f;
            draw.AddImageRounded(view, min, max, {insetX, insetY}, {1.f - insetX, 1.f - insetY}, IM_COL32_WHITE, boardRounding,
                                 tile ? ImDrawCornerFlags_Top : ImDrawCornerFlags_All);
        };
        const bool boardHome = training::board::enabled && home;
        if (boardHome) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.f, 10.f});
        // The board panel is wider and taller than the window's content region, so size the body to it.
        const ImVec2 bodySize = theme.board
            ? ImVec2{panelMax.x - panelMin.x, panelMax.y - footerHeight - ImGui::GetCursorScreenPos().y}
            : ImVec2{0, -footerHeight};
        // The window clips at half its padding, which would cut into the scrollbar.
        ImGui::PushClipRect(panelMin, panelMax, hideMainForStandalone);
        ImGui::BeginChild("##menu_content", bodySize, false, bodyFlags);
        ImGui::PopStyleColor();
        if (boardHome) ImGui::PopStyleVar();
        ImGui::SetWindowFontScale(1.18f);
        const float bodyScroll = !freeplayPage && !ringsPage && !matchPage && !freestylePage && !workshopPage && !replaysPage
            ? menu.scroll(false) : 0.f;
        const auto bodyEnd = ImGui::GetCurrentWindow()->InnerRect.Max;
        // Page watermarks belong to the viewport, never to the scrolling content. Their size and
        // position come only from the body window's fixed rectangle, so scrolling cannot move them.
        {
            const auto* body = ImGui::GetCurrentWindowRead();
            const ImVec2 min = body->Pos, max{min.x + body->Size.x, min.y + body->Size.y};
            const float left = min.x + ImGui::GetStyle().WindowPadding.x;
            const float contentWidth = ImGui::GetContentRegionAvail().x;
            const auto corner = [&](int kind, float side) {
                backdrop({{max.x - side - 24.f, max.y - side - 8.f}, {max.x - 24.f, max.y - 8.f}}, kind, side);
            };
            if (home) {
                backdrop({{min.x + 6.f, min.y + 6.f}, {max.x - 6.f, max.y - 6.f}}, brandWatermarkSlot,
                         body->Size.x * .86f, 1.9f);
            } else if (shooting) {
                const PracticeColumns columns{menuHeight};
                if (columns.wide)
                    backdrop({{left + 12.f, max.y - 355.f}, {left + columns.controls - 8.f, max.y - 6.f}},
                             settings.exerciseIndex(), 350.f);
                else corner(settings.exerciseIndex(), 260.f);
            } else if (groundPage || flowPage) {
                backdrop({{left + std::min(560.f, contentWidth) + 20.f, min.y + 24.f},
                          {max.x - 24.f, max.y - 20.f}}, groundPage ? 4 : 5, 420.f);
            } else if (dailyPage) {
                corner(7, 270.f);
            } else if (showSettingsFooter) {
                backdrop({{left + 440.f, min.y + 9.f}, {max.x - 12.f, max.y - 24.f}}, brandWatermarkSlot, 715.f);
            } else if (menuPage_ == MenuPage::stats) {
                if (statsTab_ == 0) backdrop({{left + 620.f, min.y + 9.f}, {max.x - 12.f, max.y - 24.f}}, clockWatermarkSlot, 420.f);
            } else if (freeplayPage) {
                backdrop({{min.x + 6.f, max.y - 390.f}, {left + contentWidth * .5f, max.y - 6.f}}, 8, 360.f);
            } else if ((menuPage_ == MenuPage::benchmark && benchmarkView_ != BenchmarkView::home)
                       || menuPage_ == MenuPage::lab) {
                backdrop({{left + contentWidth * .42f, min.y + 9.f}, {max.x - 12.f, max.y - 24.f}}, brandWatermarkSlot, 600.f);
            }
        }
        const int bodyStart = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        // A warmup with a Workshop block can only start once there is a map for it.
        const auto workshopReady = [&](const auto& blocks) {
            return std::ranges::none_of(blocks, [&](const auto& block) {
                return block.target == training::workshopWarmupTarget && block.minutes > 0
                    && ascend::workshop::choose(block.mapId(), settings.workshopFavorites, *workshop).empty();
            });
        };
        const auto hasPlayableWarmup = [&](const auto& blocks) {
            return std::ranges::any_of(blocks, [](const auto& block) {
                return block.minutes > 0 && training::modeOffered(block.target);
            }) && workshopReady(blocks);
        };
        const auto newWarmup = [&] {
            settings.warmupBlocks = Settings{}.warmupBlocks;
            warmupBuilderOpen_ = true;
            warmupBuilderDrill_ = -1;
            warmupEditingSlot_ = -1;
            warmupKeyboardBlock_ = 0;
            warmupDraftName_.clear();
            changed = true;
            menu.reset();
        };
        // Share codes: the Share button shows for a moment whether Windows took the code.
        const auto copyCode = [&](int row, const std::string& code) {
            ImGui::SetClipboardText(code.c_str());
            const char* held = ImGui::GetClipboardText(); // Another app can hold the clipboard, and then nothing was copied.
            shareCopied_ = held && code == held ? row : row + 1000;
            shareCopiedUntil_ = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        };
        const auto openImport = [&](training::share::Kind kind) {
            shareKind_ = kind;
            shareRead_.clear();
            shareText_.clear();
            // A code already copied is shown right away.
            if (const char* held = ImGui::GetClipboardText(); held && std::string_view(held).size() < training::share::longestCode
                && std::string_view(held).find("ASC-") != std::string_view::npos) shareText_ = held;
            shareOpen_ = true;
        };
        const auto openWarmup = [&](std::size_t index, bool play) {
            settings.warmupBlocks = settings.warmupRoutines[index].blocks;
            changed = true;
            if (play && hasPlayableWarmup(settings.warmupBlocks)) {
                settings.lastWarmupRoutine = static_cast<int>(index);
                request = Action::startWarmup;
                open = false;
            } else {
                warmupBuilderOpen_ = true;
                warmupBuilderDrill_ = -1;
                warmupEditingSlot_ = static_cast<int>(index);
                warmupKeyboardBlock_ = 0;
                warmupDraftName_.clear();
                menu.reset();
            }
        };
        if (showSettingsFooter) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {12, 8});
        const auto phase = progress.playlist.phase();
        const bool active = phase == training::Phase::shooting || phase == training::Phase::afterGoal;
        const auto startLabel = [&]() -> const char* {
            if (!active) return "Play";
            const auto& applied = progress.applied;
            if (settings.exercise != applied.exercise || settings.tier != applied.tier || settings.trial != applied.trial
                || (settings.aerial() && settings.aerialSetups != applied.aerialSetups)
                || settings.trainingTimer != applied.trainingTimer
                || settings.mode != applied.mode
                || (settings.mode == 1 && settings.timedMinutes != applied.timedMinutes)
                || (settings.doubleTaps() && settings.allowBounces != applied.allowBounces)
                || settings.movingBarrier != applied.movingBarrier
                || settings.boostUnlimited(settings.exerciseIndex()) != applied.boostUnlimited(applied.exerciseIndex())
                || settings.boostRealistic(settings.exerciseIndex()) != applied.boostRealistic(applied.exerciseIndex())
                || settings.difficulty != applied.difficulty) return "Apply";
            return progress.freePlayPaused ? "Resume" : nullptr;
        };
        if (home) {
#include "window/HomePage.inl"
        } else if (freeplayPage) {
#include "window/FreeplayPage.inl"
        } else if (ringsPage) {
#include "window/RingsPage.inl"
        } else if (matchPage) {
#include "window/BotMatchPage.inl"
        } else if (aimPage) {
#include "window/AimPage.inl"
        } else if (freestylePage) {
#include "window/FreestylePage.inl"
        } else if (workshopPage) {
#include "window/WorkshopPage.inl"
        } else if (groundPage || flowPage) {
#include "window/OpponentPage.inl"
        } else if (warmupIntro) {
#include "window/WarmupPage.inl"
        } else if (warmupBuilder) {
#include "window/WarmupBuilderPage.inl"
        } else if (dailyPage) {
#include "window/DailyPage.inl"
        } else if (shooting || defense) {
#include "window/ShootingPage.inl"
        } else if (menuPage_ == MenuPage::benchmark) {
#include "BenchmarkPages.inl"
        } else if (menuPage_ == MenuPage::lab) {
#include "MechanicsLabMenu.inl"
        } else if (menuPage_ == MenuPage::replays) {
            constexpr bool replaysNeedLaunch = false;
#include "ReplaysPage.inl"
        } else if (menuPage_ == MenuPage::stats) {
#include "StatsPage.inl"
        } else if (menuPage_ == MenuPage::settings) {
#include "window/SettingsPage.inl"
        }
        if (showSettingsFooter) ImGui::PopStyleVar();
        if (pageOpacity < 1.f) fadeMenuBody(*ImGui::GetCurrentWindow(), bodyStart, pageOpacity);
        menu.anchorScrolledFocus(bodyScroll);
        ImGui::EndChild();
        ImGui::PopClipRect();
        ImGui::PopID();
        const float footerTop = panelMax.y - footerHeight;
        if (!replaysPage) divider(footerTop);
        const float footerLeft = panelMin.x + panelPadding;
        const float footerRight = panelMax.x - panelPadding;
#include "window/MenuFooter.inl"
        // A click in the game puts the menu away and carries on, unless a dialog or another window took it.
        if (menuPage_ != MenuPage::settings && !(menuPage_ == MenuPage::rings && colorPickerState.target == 3)) colorPickerState.target = 0;
        if (!opening && !hideMainForStandalone && !menu.previousPopup && !menuFocus_.popup && !marking && !flagModalOpen_ && !ideasModalOpen_
            && !linesModalOpen_ && !checklistOpen_ && !warmupSavePopupOpen_ && !colorPickerState.target && bindingCapture_ == BindingCapture::none
            && !ImGui::GetCurrentContext()->HoveredWindow && ImGui::GetCurrentContext()->OpenPopupStack.Size == 0
            && clickedOutsideDialog()) {
            if (progress.freePlayPaused) request = Action::resume;
            open = false;
            menu.sound = training::MenuSound::back;
        }
#include "window/WarmupSaveDialog.inl"
#include "window/ShareDialog.inl"
#include "window/NotesDialog.inl"
        if (flagStandalone_ && !flagModalOpen_) { flagStandalone_ = false; open = false; }
        const char* checklistPopup = "Project Checklist";
        if (notesStandalone_ && !ideasModalOpen_) { notesStandalone_ = false; open = false; }
#include "window/ChecklistDialog.inl"
        if (flagStandalone_ && !flagModalOpen_) { flagStandalone_ = false; open = false; }
        if (checklistStandalone_ && !checklistOpen_) { checklistStandalone_ = false; open = false; }
        if (hideMainForStandalone) ImGui::PopClipRect();
#include "SenseiLinesPopup.inl"
#include "window/FlagDialog.inl"
        if (markingAlone) {
            auto& desk = *replayView_.review;
            const auto selectedBefore = desk.selected;
            if (reviewDialog(menu, theme, headings, desk, events)) {
                if (desk.selected != selectedBefore) markSaved_ = true;
                open = false;
            }
        }
        if (flagStandalone_ && !flagModalOpen_) { flagStandalone_ = false; open = false; }
        if (showSettingsFooter) ImGui::SetCursorScreenPos({footerLeft, footerY(36)});
        if (showSettingsFooter && menu.button("Reset to Default", {0, 36})) {
            bindingCapture_ = BindingCapture::none;
            const auto favorites = settings.favorites;
            settings = Settings{};
            settings.menuVolume = menuVolumeDefault_;
            settings.favorites = favorites;
            {
                std::lock_guard lock(benchmarkMutex_);
                if (const training::benchmark::Binds defaults; benchmarkHistory_.binds != defaults) {
                    benchmarkHistory_.binds = defaults;
                    SaveBenchmarks();
                }
            }
            changed = resetSettings = true;
        }
    }
    ImGui::End();
    menu.finish();
    // The bind is live exactly where the button was drawn, and never behind a popup or modal.
    menuFreePlayAllowed_ = open && freePlayOffered && freePlayLevel() && !menu.previousPopup && !menuFocus_.popup
        && !marking && !flagModalOpen_ && !ideasModalOpen_ && !linesModalOpen_ && !checklistOpen_ && !warmupSavePopupOpen_ && !colorPickerState.target
        && !progress.summaryReady;
    checklistHoldBlocked_ = open && (menuPage_ == MenuPage::aim || io.WantTextInput || menuFocus_.popup || marking || flagModalOpen_
        || ideasModalOpen_ || linesModalOpen_ || checklistOpen_ || warmupSavePopupOpen_ || colorPickerState.target);
    menuVolumeFocused_ = open && menu.volumeFocused();
    if (menu.sound) training::playMenuSound(*menu.sound, settings.menuVolume);
    ImGui::PopStyleColor(static_cast<int>(palette.size()));
    ImGui::PopStyleVar(10);
    if (menu.controller()) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    // BakkesMod's drawn arrow sat on top of the Windows cursor, or of the game's own menu cursor,
    // which Windows doesn't report as showing.
    CURSORINFO cursor{sizeof(cursor)};
    if (open) cursorKeeper_.update(ImGui::GetIO().MouseDrawCursor, ImGui::GetStyle().MouseCursorScale,
        gameCursorShown_ || (GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING) && cursor.hCursor),
        ImGui::GetTime());
    else cursorKeeper_.release(ImGui::GetIO().MouseDrawCursor, ImGui::GetStyle().MouseCursorScale);

    if (changed || request || dismissSummary) {
        std::lock_guard lock(uiMutex_);
        if (changed) {
            if (!resetSettings) {
                settings.menuKey = settings_.menuKey;
                settings.controllerButton = settings_.controllerButton;
                settings.restartKey = settings_.restartKey;
                settings.restartButton = settings_.restartButton;
                settings.markKey = settings_.markKey;
                settings.markButton = settings_.markButton;
                settings.mirrorKey = settings_.mirrorKey;
                settings.mirrorButton = settings_.mirrorButton;
                settings.recentArenas = settings_.recentArenas;
                settings.lastFreeplayRandomFavorite = settings_.lastFreeplayRandomFavorite;
            }
            settings_ = settings;
        }
        if (request) pending_ = request;
        if (dismissSummary) dismissSummaryRequested_ = true;
    }
    if (!open) {
        resetArenaScroll_ = true;
        if (menuOpen_ && cvarManager) cvarManager->executeCommand("togglemenu rl_power_shots", false);
    }
}
