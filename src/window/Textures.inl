// Builds menu textures: headings, glows, icons and watermarks. Included by TrainingWindow.cpp.

using Microsoft::WRL::ComPtr;

ComPtr<ID3D11ShaderResourceView> uploadMenuTexture(ID3D11Device& device, UINT width, UINT height, const void* pixels)
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels, width * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    if (SUCCEEDED(device.CreateTexture2D(&desc, &data, &texture)))
        device.CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
}

// Headings, then the Copperplate wordmark sizes, then on the board one body size.
// `detail` bakes that many times the pixels, for a window that is drawn bigger than its size.
void bakeMenuHeadings(ImFontAtlas& atlas, const std::filesystem::path& fontDir, int detail = 1)
{
    wchar_t root[MAX_PATH]{};
    const auto length = GetWindowsDirectoryW(root, MAX_PATH);
    const auto path = length && length < MAX_PATH
        ? std::filesystem::path(root) / "Fonts" / "seguisb.ttf" : std::filesystem::path{};
    std::error_code error;
    const bool hasFont = !path.empty() && std::filesystem::is_regular_file(path, error);
    // Latin with accents and typographic punctuation, for notes and checklist text.
    static constexpr ImWchar boardRanges[]{0x0020, 0x024F, 0x2010, 0x2027, 0x2032, 0x2044, 0x2190, 0x2193, 0};
    const auto addBoard = [&](const char* name, float size) {
        const auto file = fontDir / name;
        std::error_code missing;
        if (!training::board::enabled || fontDir.empty() || !std::filesystem::is_regular_file(file, missing)) return false;
        ImFontConfig config;
        config.SizePixels = size;
        config.OversampleH = 2 * detail;
        config.OversampleV = detail;
        config.PixelSnapH = true;
        const auto utf8 = file.u8string();
        return atlas.AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()), size, &config, boardRanges) != nullptr;
    };
    for (const float size : menuHeadingSizes) {
        ImFontConfig config;
        config.SizePixels = size;
        config.OversampleH = config.OversampleV = detail;
        config.PixelSnapH = true;
        if (addBoard("BarlowSemiCondensed-Bold.ttf", size * boardTypeScale)) continue;
        if (!hasFont || !atlas.AddFontFromFileTTF(path.string().c_str(), size, &config))
            atlas.AddFontDefault(&config);
    }
    const auto brandPath = path.parent_path() / "COPRGTB.TTF";
    const bool hasBrandFont = !path.empty() && std::filesystem::is_regular_file(brandPath, error);
    for (const float size : brandFontSizes) {
        ImFontConfig config;
        config.SizePixels = size;
        config.OversampleH = config.OversampleV = 2 * detail;
        if (!hasBrandFont || !atlas.AddFontFromFileTTF(brandPath.string().c_str(), size, &config)) {
            if (!hasFont || !atlas.AddFontFromFileTTF(path.string().c_str(), size, &config))
                atlas.AddFontDefault(&config);
        }
    }
    // Pages draw at 1.18 window scale, so this lands on its baked pixels and stays sharp.
    if (addBoard("BarlowSemiCondensed-SemiBold.ttf", boardBodySize)) {
        // Player names use letters Barlow doesn't have. Windows' own fonts fill those in.
        static constexpr ImWchar nameRanges[]{0x0100, 0x052F, 0x1E00, 0x1FFF, 0x2010, 0x2122, 0x2190, 0x21FF, 0x2460, 0x27BF,
            0x3000, 0x30FF, 0xFF01, 0xFF9F, 0};
        for (const auto* name : {"seguisb.ttf", "seguisym.ttf", "YuGothB.ttc"}) {
            const auto file = path.parent_path() / name;
            if (path.empty() || !std::filesystem::is_regular_file(file, error)) continue;
            ImFontConfig config;
            config.MergeMode = true;
            config.OversampleH = 2 * detail;
            config.OversampleV = detail;
            config.PixelSnapH = true;
            atlas.AddFontFromFileTTF(file.string().c_str(), boardBodySize * .84f, &config, nameRanges);
        }
        atlas.Fonts.back()->Scale = 1.f / 1.18f;
    }
    // The same size in bold, for names picked out on a card.
    if (addBoard("BarlowSemiCondensed-Bold.ttf", boardBodySize)) {
        static constexpr ImWchar boldRanges[]{0x0100, 0x052F, 0x1E00, 0x1FFF, 0x2010, 0x2122, 0x2190, 0x21FF, 0x2460, 0x27BF,
            0x3000, 0x30FF, 0xFF01, 0xFF9F, 0};
        for (const auto* name : {"segoeuib.ttf", "seguisym.ttf", "YuGothB.ttc"}) {
            const auto file = path.parent_path() / name;
            if (path.empty() || !std::filesystem::is_regular_file(file, error)) continue;
            ImFontConfig config;
            config.MergeMode = true;
            config.OversampleH = 2 * detail;
            config.OversampleV = detail;
            config.PixelSnapH = true;
            atlas.AddFontFromFileTTF(file.string().c_str(), boardBodySize * .84f, &config, boldRanges);
        }
        atlas.Fonts.back()->Scale = 1.f / 1.18f;
    }
}

constexpr UINT watermarkResolution = 256;
constexpr UINT brandWatermarkResolution = 768;
constexpr int trainingWatermarkRadius = training::board::enabled ? 9 : 5;
constexpr int brandWatermarkRadius = training::board::enabled ? 14 : 5;
constexpr int brandWatermarkSlot = 9;
constexpr int clockWatermarkSlot = 10;
constexpr int benchmarkWatermarkSlot = 11;

void softenMask(std::vector<BYTE>& pixels, UINT width, UINT height, int radius)
{
    std::vector<float> ink(width * height), horizontal(ink.size());
    for (std::size_t i = 0; i < ink.size(); ++i)
        ink[i] = pixels[i * 4] * pixels[i * 4 + 3] / 255.f;
    const float normalization = static_cast<float>((radius + 1) * (radius + 1));
    const int w = static_cast<int>(width), h = static_cast<int>(height);
    const auto sample = [&](const std::vector<float>& mask, int x, int y, bool vertical) {
        float result = 0.f;
        for (int step = -radius; step <= radius; ++step) {
            const int col = std::clamp(vertical ? x : x + step, 0, w - 1);
            const int row = std::clamp(vertical ? y + step : y, 0, h - 1);
            result += mask[row * w + col] * (radius + 1 - std::abs(step));
        }
        return result / normalization;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            horizontal[y * w + x] = sample(ink, x, y, false);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto i = 4 * (y * w + x);
            pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
            pixels[i + 3] = static_cast<BYTE>(std::lround(sample(horizontal, x, y, true)));
        }
    }
}

// A soft silhouette of the icon for its glow. The content is stretched to a box with its shorter side fixed,
// because the glow only has to land on the icon's rectangle.
ComPtr<ID3D11ShaderResourceView> glowFromIcon(ID3D11Device& device, const std::vector<BYTE>& pixels, UINT width, UINT height,
                                              bool backboard = false)
{
    constexpr UINT core = 64;
    constexpr int radius = 9;
    const float unit = static_cast<float>(core) / std::min(width, height);
    const UINT w = std::clamp(static_cast<UINT>(std::lround(width * unit)), core, 4 * core);
    const UINT h = std::clamp(static_cast<UINT>(std::lround(height * unit)), core, 4 * core);
    const UINT marginX = static_cast<UINT>(std::lround(w * iconGlowMargin)), marginY = static_cast<UINT>(std::lround(h * iconGlowMargin));
    const UINT fullW = w + 2 * marginX, fullH = h + 2 * marginY;
    std::vector<BYTE> glow(fullW * fullH * 4, 255);
    for (std::size_t i = 3; i < glow.size(); i += 4) glow[i] = 0;
    // The Double Taps backboard is drawn as a mesh over the picture, so it is added here. See paintBackboardMesh.
    const std::array board{ImVec2{.502f, .236f}, ImVec2{.963f, .079f}, ImVec2{.963f, .521f}, ImVec2{.502f, .445f}};
    const auto onBoard = [&](float x, float y) {
        for (std::size_t i = 0; i < board.size(); ++i) {
            const auto a = board[i], b = board[(i + 1) % board.size()];
            if ((b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x) < 0.f) return false;
        }
        return true;
    };
    for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
        const float u = (x + .5f) / w, v = (y + .5f) / h;
        const UINT left = x * width / w, right = std::max(left + 1, (x + 1) * width / w);
        const UINT top = y * height / h, bottom = std::max(top + 1, (y + 1) * height / h);
        float alpha = 0.f;
        for (UINT sy = top; sy < bottom; ++sy) for (UINT sx = left; sx < right; ++sx) alpha += pixels[(sy * width + sx) * 4 + 3];
        alpha /= static_cast<float>((right - left) * (bottom - top));
        if (backboard && onBoard(u, v)) alpha = std::max(alpha, 150.f);
        glow[((y + marginY) * fullW + x + marginX) * 4 + 3] = static_cast<BYTE>(std::lround(alpha));
    }
    for (int pass = 0; pass < 2; ++pass) softenMask(glow, fullW, fullH, radius);
    // Thin outlines blur away to little, so every icon is brought up to the same strength.
    BYTE peak = 1;
    for (std::size_t i = 3; i < glow.size(); i += 4) peak = std::max(peak, glow[i]);
    for (std::size_t i = 3; i < glow.size(); i += 4) glow[i] = static_cast<BYTE>(glow[i] * 255 / peak);
    return uploadMenuTexture(device, fullW, fullH, glow.data());
}

// Detailed art turns into a photo negative when its light fills are painted dark. On a solid Menu Color
// it is drawn as dark lines instead: an outline around the shape and the seams inside it.
constexpr UINT lineArtPixels = 252, lineArtMargin = 12, lineArtStep = 6;

void traceLineArt(std::vector<BYTE>& pixels, UINT& width, UINT& height)
{
    const int w = static_cast<int>(width + 2 * lineArtMargin), h = static_cast<int>(height + 2 * lineArtMargin);
    std::vector<float> fill(w * h, 0.f), shape(w * h, 0.f);
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const BYTE* p = &pixels[(y * width + x) * 4];
            const auto at = (y + lineArtMargin) * w + x + lineArtMargin;
            shape[at] = p[3] / 255.f;
            fill[at] = shape[at] * (.2126f * p[0] + .7152f * p[1] + .0722f * p[2]) / 255.f;
        }
    }
    const auto spread = [&](const std::vector<float>& from, int radius, bool grow) {
        auto result = from;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            float value = from[y * w + x];
            for (int dy = -radius; dy <= radius; ++dy) for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > radius * radius) continue;
                const int sx = x + dx, sy = y + dy;
                const float sample = sx < 0 || sy < 0 || sx >= w || sy >= h ? 0.f : from[sy * w + sx];
                value = grow ? std::max(value, sample) : std::min(value, sample);
            }
            result[y * w + x] = value;
        }
        return result;
    };
    auto body = spread(shape, 6, true);
    // Whatever the outside cannot reach belongs to the shape, so seams and panels inside it are inked.
    std::vector<char> outside(w * h, 0);
    std::vector<int> open{0};
    outside[0] = 1;
    while (!open.empty()) {
        const int at = open.back(), x = at % w, y = at / w;
        open.pop_back();
        const auto visit = [&](int nx, int ny) {
            if (nx < 0 || ny < 0 || nx >= w || ny >= h || outside[ny * w + nx] || body[ny * w + nx] >= .5f) return;
            outside[ny * w + nx] = 1;
            open.push_back(ny * w + nx);
        };
        visit(x - 1, y); visit(x + 1, y); visit(x, y - 1); visit(x, y + 1);
    }
    for (int i = 0; i < w * h; ++i) if (!outside[i]) body[i] = 1.f;
    const auto light = spread(fill, 1, false);
    width = static_cast<UINT>(w) / lineArtStep;
    height = static_cast<UINT>(h) / lineArtStep;
    pixels.assign(width * height * 4, 255);
    for (UINT y = 0; y < height; ++y) for (UINT x = 0; x < width; ++x) {
        float ink = 0.f;
        for (UINT dy = 0; dy < lineArtStep; ++dy) for (UINT dx = 0; dx < lineArtStep; ++dx) {
            const auto at = (y * lineArtStep + dy) * w + x * lineArtStep + dx;
            ink += std::max(0.f, body[at] - light[at]);
        }
        pixels[(y * width + x) * 4 + 3] = static_cast<BYTE>(std::lround(255.f * ink / (lineArtStep * lineArtStep)));
    }
}

ComPtr<ID3D11ShaderResourceView> loadMenuTexture(ID3D11Device& device, const std::wstring& path,
                                              UINT preferredSize = 0, int blurRadius = 0, bool lineArt = false, bool glowing = false)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> premultiplied;
    ComPtr<IWICFormatConverter> rgba;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame))
        || FAILED(factory->CreateFormatConverter(&rgba))) return {};
    IWICBitmapSource* source = frame.Get();
    // Prefilter small icons at their display size for clear strokes.
    UINT targetSize = preferredSize;
    if (!targetSize && path.find(L"playstation_button_color_") != std::wstring::npos) targetSize = 28;
    if (!targetSize && path.ends_with(L"BetterTrainingKeyboard.png")) targetSize = 27;
    if (!targetSize && (path.ends_with(L"BetterTrainingStats.png") || path.ends_with(L"BetterTrainingLab.png")
            || path.ends_with(L"BetterTrainingBenchmark.png"))) targetSize = 64;
    UINT sourceWidth = 0, sourceHeight = 0;
    if (FAILED(frame->GetSize(&sourceWidth, &sourceHeight)) || !sourceWidth || !sourceHeight) return {};
    if (targetSize && SUCCEEDED(factory->CreateBitmapScaler(&scaler))) {
        const double scale = static_cast<double>(targetSize) / std::max(sourceWidth, sourceHeight);
        const UINT w = std::max(1u, static_cast<UINT>(std::lround(sourceWidth * scale)));
        const UINT h = std::max(1u, static_cast<UINT>(std::lround(sourceHeight * scale)));
        // Filter premultiplied pixels, or the colour of transparent texels bleeds into the edges.
        if (SUCCEEDED(factory->CreateFormatConverter(&premultiplied))
            && SUCCEEDED(premultiplied->Initialize(frame.Get(), GUID_WICPixelFormat32bppPRGBA,
                WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(scaler->Initialize(premultiplied.Get(), w, h, WICBitmapInterpolationModeFant)))
            source = scaler.Get();
    }
    if (FAILED(rgba->Initialize(source, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return {};

    UINT width = 0, height = 0;
    if (FAILED(rgba->GetSize(&width, &height)) || !width || !height || width > 4096 || height > 4096) return {};
    UINT pitch = width * 4;
    std::vector<BYTE> pixels(pitch * height);
    if (FAILED(rgba->CopyPixels(nullptr, pitch, static_cast<UINT>(pixels.size()), pixels.data()))) return {};
    ComPtr<ID3D11ShaderResourceView> glow;
    if (glowing) glow = glowFromIcon(device, pixels, width, height, path.ends_with(L"DoubleTaps.png"));
    if (lineArt) {
        traceLineArt(pixels, width, height);
    } else if (blurRadius) {
        if constexpr (training::board::enabled) {
            // Room for the wider blur to fade out instead of stopping at the picture's edge.
            const UINT marginX = width / 12, marginY = height / 12;
            const UINT paddedWidth = width + 2 * marginX, paddedHeight = height + 2 * marginY;
            std::vector<BYTE> padded(paddedWidth * 4 * paddedHeight);
            for (UINT y = 0; y < height; ++y)
                std::copy_n(pixels.begin() + y * pitch, pitch,
                            padded.begin() + ((y + marginY) * paddedWidth + marginX) * 4);
            pixels = std::move(padded);
            width = paddedWidth;
            height = paddedHeight;
            pitch = width * 4;
        }
        softenMask(pixels, width, height, blurRadius);
    } else if (path.ends_with(L"GroundGame.png") || path.ends_with(L"BetterTrainingOffence.png")) {
        // Preserve the detailed strokes while letting the surrounding surface
        // show through the original dark ink on both menu appearances.
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            const float luma = .2126f * pixels[i] + .7152f * pixels[i + 1] + .0722f * pixels[i + 2];
            pixels[i + 3] = static_cast<BYTE>(std::lround(pixels[i + 3] * luma / 255.f));
            pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
        }
    }
    auto view = uploadMenuTexture(device, width, height, pixels.data());
    if (view && glow) view->SetPrivateDataInterface(iconGlowSlot, glow.Get());
    return view;
}

// The glyphs drawn from shapes instead of a picture, as a white mask.
std::vector<BYTE> drawnGlyphMask(int kind, float inset)
{
    constexpr int side = static_cast<int>(watermarkResolution);
    ImDrawList glyph(ImGui::GetDrawListSharedData());
    glyph.Clear();
    glyph.PushClipRect({0.f, 0.f}, {static_cast<float>(side), static_cast<float>(side)});
    Theme stencil{};
    stencil.accent = {1, 1, 1, 1};
    paintPlaylistGlyph(glyph, {inset, inset}, side - 2.f * inset, kind, stencil, {});
    std::vector<BYTE> pixels(side * side * 4, 255);
    for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 0;
    const auto edge = [](ImVec2 a, ImVec2 b, ImVec2 p) {
        return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
    };
    const auto alpha = [](const ImDrawVert& v) { return static_cast<float>(v.col >> IM_COL32_A_SHIFT); };
    for (int i = 0; i + 2 < glyph.IdxBuffer.Size; i += 3) {
        const auto& a = glyph.VtxBuffer[glyph.IdxBuffer[i]];
        const auto& b = glyph.VtxBuffer[glyph.IdxBuffer[i + 1]];
        const auto& c = glyph.VtxBuffer[glyph.IdxBuffer[i + 2]];
        const float area = edge(a.pos, b.pos, c.pos);
        if (std::abs(area) < .001f) continue;
        const int left = std::max(0, static_cast<int>(std::floor(std::min({a.pos.x, b.pos.x, c.pos.x}))));
        const int top = std::max(0, static_cast<int>(std::floor(std::min({a.pos.y, b.pos.y, c.pos.y}))));
        const int right = std::min(side, static_cast<int>(std::ceil(std::max({a.pos.x, b.pos.x, c.pos.x}))));
        const int bottom = std::min(side, static_cast<int>(std::ceil(std::max({a.pos.y, b.pos.y, c.pos.y}))));
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                const ImVec2 p{x + .5f, y + .5f};
                const float u = edge(b.pos, c.pos, p) / area;
                const float v = edge(c.pos, a.pos, p) / area;
                const float w = 1.f - u - v;
                if (std::min({u, v, w}) < 0.f) continue;
                auto& mask = pixels[(y * side + x) * 4 + 3];
                const auto coverage = static_cast<BYTE>(std::lround(u * alpha(a) + v * alpha(b) + w * alpha(c)));
                mask = std::max(mask, coverage);
            }
        }
    }
    return pixels;
}

ComPtr<ID3D11ShaderResourceView> proceduralWatermark(ID3D11Device& device, int kind)
{
    auto pixels = drawnGlyphMask(kind, 4.f);
    softenMask(pixels, watermarkResolution, watermarkResolution, trainingWatermarkRadius);
    return uploadMenuTexture(device, watermarkResolution, watermarkResolution, pixels.data());
}
