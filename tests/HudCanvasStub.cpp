#include "HudCanvasStub.h"
#include "AscendTraining.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <wincodec.h>
#include <wrl/client.h>

#include "bakkesmod/wrappers/ArrayWrapper.h"
#include "bakkesmod/wrappers/CanvasWrapper.h"
#include "bakkesmod/wrappers/MenuStackWrapper.h"
#include "bakkesmod/wrappers/ReplayServerWrapper.h"
#include "bakkesmod/wrappers/GameEvent/ReplayDirectorWrapper.h"
#include "bakkesmod/wrappers/GameObject/CameraWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/VehicleSimWrapper.h"
#include "bakkesmod/wrappers/GameObject/CarComponent/WheelWrapper.h"

namespace hudstub {
namespace {

Microsoft::WRL::ComPtr<IWICImagingFactory> factory()
{
    static Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    if (!wic) CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    return wic;
}

float toLinear(float v) { return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); }
float toDisplay(float v)
{
    v = std::clamp(v, 0.f, 1.f);
    return v <= .0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - .055f;
}

Vector2F cursor{};
LinearColor ink{255, 255, 255, 255};

void blend(int x, int y, float r, float g, float b, float a)
{
    auto& w = world();
    if (x < 0 || y < 0 || x >= w.width || y >= w.height || a <= 0.f) return;
    a = std::min(a, 1.f);
    const auto i = static_cast<std::size_t>(y) * w.width + x;
    if (a > .02f) w.painted[i] = 1;
    const std::array channel{b, g, r};
    for (int c = 0; c < 3; ++c) {
        auto& dst = w.pixels[i * 4 + c];
        dst = static_cast<unsigned char>(std::clamp(channel[c] * a * 255.f + dst * (1.f - a) + .5f, 0.f, 255.f));
    }
}

void quad(float x, float y, float width, float height, LinearColor color)
{
    for (int py = static_cast<int>(std::ceil(y - .5f)); py < y + height - .5f; ++py)
        for (int px = static_cast<int>(std::ceil(x - .5f)); px < x + width - .5f; ++px)
            blend(px, py, color.R / 255.f, color.G / 255.f, color.B / 255.f, color.A / 255.f);
}

void triangle(Vector2F a, Vector2F b, Vector2F c, LinearColor color)
{
    const float area = (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X);
    if (std::abs(area) < 1e-5f) return;
    const int x0 = static_cast<int>(std::floor(std::min({a.X, b.X, c.X}))), x1 = static_cast<int>(std::ceil(std::max({a.X, b.X, c.X})));
    const int y0 = static_cast<int>(std::floor(std::min({a.Y, b.Y, c.Y}))), y1 = static_cast<int>(std::ceil(std::max({a.Y, b.Y, c.Y})));
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
        const float px = x + .5f, py = y + .5f;
        const float u = ((b.X - px) * (c.Y - py) - (b.Y - py) * (c.X - px)) / area;
        const float v = ((c.X - px) * (a.Y - py) - (c.Y - py) * (a.X - px)) / area;
        if (u < 0.f || v < 0.f || u + v >= 1.f) continue;
        blend(x, y, color.R / 255.f, color.G / 255.f, color.B / 255.f, color.A / 255.f);
    }
}

void line(Vector2F a, Vector2F b, float width)
{
    const float dx = b.X - a.X, dy = b.Y - a.Y, length = std::hypot(dx, dy);
    if (length < .01f) return;
    const float ox = -dy / length * width * .5f, oy = dx / length * width * .5f;
    const Vector2F p{a.X + ox, a.Y + oy}, q{b.X + ox, b.Y + oy}, r{b.X - ox, b.Y - oy}, s{a.X - ox, a.Y - oy};
    triangle(p, q, r, ink);
    triangle(p, r, s, ink);
}

} // namespace

World& world()
{
    static World value;
    return value;
}

bool Texture::load(const std::filesystem::path& path)
{
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    auto wic = factory();
    if (!wic || FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))
        || FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&converter))
        || FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom))) return false;
    UINT w = 0, h = 0;
    converter->GetSize(&w, &h);
    width = static_cast<int>(w);
    height = static_cast<int>(h);
    bgra.resize(static_cast<std::size_t>(w) * h * 4);
    return SUCCEEDED(converter->CopyPixels(nullptr, w * 4, static_cast<UINT>(bgra.size()), bgra.data()));
}

void World::clear()
{
    pixels.resize(static_cast<std::size_t>(width) * height * 4);
    painted.assign(static_cast<std::size_t>(width) * height, 0);
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        // Alternate bright floor/sky tones to reveal how the plate blends over arena lighting.
        auto* p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
        if (bright) {
            const bool sun = (x / 46 + y / 72) % 2 == 0;
            p[0] = sun ? 250 : 184;
            p[1] = sun ? 247 : 209;
            p[2] = sun ? 255 : 227;
            p[3] = 255;
            continue;
        }
        const float t = static_cast<float>(y) / height, s = .5f + .5f * std::sin(x * .006f + y * .003f);
        p[0] = static_cast<unsigned char>(120 - 50 * t + 18 * s);
        p[1] = static_cast<unsigned char>(82 + 30 * t);
        p[2] = static_cast<unsigned char>(66 + 24 * s);
        p[3] = 255;
    }
}

bool World::save(const std::filesystem::path& path, int) const { return save(path, 0, 0, width, height, 1); }

bool World::save(const std::filesystem::path& path, int x, int y, int w, int h, int zoom) const
{
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    w = std::min(w, width - x);
    h = std::min(h, height - y);
    std::vector<unsigned char> out(static_cast<std::size_t>(w) * h * zoom * zoom * 4);
    for (int oy = 0; oy < h * zoom; ++oy) for (int ox = 0; ox < w * zoom; ++ox)
        std::copy_n(&pixels[(static_cast<std::size_t>(y + oy / zoom) * width + x + ox / zoom) * 4], 4,
                    &out[(static_cast<std::size_t>(oy) * w * zoom + ox) * 4]);
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
    auto wic = factory();
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return wic && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
        && SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
        && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
        && SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr))
        && SUCCEEDED(frame->SetSize(w * zoom, h * zoom)) && SUCCEEDED(frame->SetPixelFormat(&format))
        && SUCCEEDED(frame->WritePixels(h * zoom, w * zoom * 4, static_cast<UINT>(out.size()), out.data()))
        && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

} // namespace hudstub

using namespace hudstub;

ObjectWrapper::ObjectWrapper(std::uintptr_t mem) : memory_address(mem) {}

struct ImageWrapper::Impl { Texture texture; bool loaded = false; };
ImageWrapper::ImageWrapper(std::string, bool, bool) {}
ImageWrapper::ImageWrapper(std::wstring, bool, bool) {}
ImageWrapper::ImageWrapper(std::filesystem::path path, bool canvas, bool) : pimpl(std::make_unique<Impl>())
{
    pimpl->loaded = canvas && pimpl->texture.load(path);
}
ImageWrapper::~ImageWrapper() = default;
bool ImageWrapper::LoadForCanvas() { return pimpl->loaded; }
bool ImageWrapper::IsLoadedForCanvas() { return pimpl && pimpl->loaded; }
Vector2F ImageWrapper::GetSizeF() { return {static_cast<float>(pimpl->texture.width), static_cast<float>(pimpl->texture.height)}; }

struct CanvasWrapper::Impl {};
CanvasWrapper::CanvasWrapper(std::uintptr_t) {}
CanvasWrapper::CanvasWrapper(const CanvasWrapper&) {}
CanvasWrapper::~CanvasWrapper() = default;
void CanvasWrapper::SetPosition(Vector2F pos) { cursor = pos; }
Vector2F CanvasWrapper::GetPositionFloat() { return cursor; }
void CanvasWrapper::SetColor(char r, char g, char b, char a)
{
    ink = {static_cast<float>(static_cast<unsigned char>(r)), static_cast<float>(static_cast<unsigned char>(g)),
           static_cast<float>(static_cast<unsigned char>(b)), static_cast<float>(static_cast<unsigned char>(a))};
}
void CanvasWrapper::SetColor(LinearColor color) { ink = color; }
LinearColor CanvasWrapper::GetColor() { return ink; }
void CanvasWrapper::FillBox(Vector2F size) { quad(cursor.X, cursor.Y, size.X, size.Y, ink); }
void CanvasWrapper::DrawBox(Vector2F size) { DrawRect(cursor, Vector2F{cursor.X + size.X, cursor.Y + size.Y}); }
void CanvasWrapper::DrawRect(Vector2F a, Vector2F b)
{
    line(a, {b.X, a.Y}, 1.f); line({b.X, a.Y}, b, 1.f); line(b, {a.X, b.Y}, 1.f); line({a.X, b.Y}, a, 1.f);
}
void CanvasWrapper::FillTriangle(Vector2F a, Vector2F b, Vector2F c, LinearColor color) { triangle(a, b, c, color); }
void CanvasWrapper::DrawLine(Vector2F a, Vector2F b, float width) { line(a, b, std::max(width, 1.f)); }
void CanvasWrapper::DrawString(std::string text, float sx, float sy, bool, bool)
{
    // The game font is unavailable here. Boxes keep the measured extent visible.
    for (std::size_t i = 0; i < text.size(); ++i)
        if (text[i] != ' ') quad(cursor.X + i * 8.f * sx, cursor.Y + 4.f * sy, 6.f * sx, 10.f * sy, ink);
}
Vector2F CanvasWrapper::GetStringSize(std::string text, float sx, float sy) { return {text.size() * 8.f * sx, 18.f * sy}; }
void CanvasWrapper::DrawTile(ImageWrapper* image, float width, float height, float u, float v, float ul, float vl,
                             LinearColor tint, unsigned, unsigned char)
{
    if (!image || !image->IsLoadedForCanvas() || width <= 0.f || height <= 0.f) return;
    struct Access : ImageWrapper { using ImageWrapper::ImageWrapper; };
    const Texture& texture = *static_cast<const Texture*>(image->GetCanvasTex());
    const auto texel = [&](int x, int y, int c) {
        x = std::clamp(x, 0, texture.width - 1);
        y = std::clamp(y, 0, texture.height - 1);
        return texture.bgra[(static_cast<std::size_t>(y) * texture.width + x) * 4 + c] / 255.f;
    };
    for (int py = static_cast<int>(std::ceil(cursor.Y - .5f)); py < cursor.Y + height - .5f; ++py) {
        for (int px = static_cast<int>(std::ceil(cursor.X - .5f)); px < cursor.X + width - .5f; ++px) {
            const float tx = u + (px + .5f - cursor.X) / width * ul - .5f;
            const float ty = v + (py + .5f - cursor.Y) / height * vl - .5f;
            const int x = static_cast<int>(std::floor(tx)), y = static_cast<int>(std::floor(ty));
            const float fx = tx - x, fy = ty - y;
            const auto sample = [&](int c) {
                return (texel(x, y, c) * (1 - fx) + texel(x + 1, y, c) * fx) * (1 - fy)
                    + (texel(x, y + 1, c) * (1 - fx) + texel(x + 1, y + 1, c) * fx) * fy;
            };
            // Matches the live client: tile tints are linear, then shown through a display curve.
            blend(px, py, toDisplay(toLinear(sample(2)) * tint.R), toDisplay(toLinear(sample(1)) * tint.G),
                  toDisplay(toLinear(sample(0)) * tint.B), sample(3) * tint.A);
        }
    }
}
void* ImageWrapper::GetCanvasTex() { return &pimpl->texture; }
Vector2F CanvasWrapper::ProjectF(Vector p)
{
    if (world().laneCamera) p = {p.Y - world().laneY, world().laneX - p.X, p.Z - world().laneZ};
    if (!world().camera || p.X < 1.f) return {};
    const float half = world().width * .5f;
    return {half + p.Y / p.X * half, world().height * .5f - p.Z / p.X * half};
}
Vector2 CanvasWrapper::GetSize() { return {world().width, world().height}; }

bool GameWrapper::IsInGame() { return world().inGame; }
bool GameWrapper::IsInOnlineGame() { return false; }
bool GameWrapper::IsInFreeplay() { return world().inFreeplay; }
bool GameWrapper::IsInReplay() { return world().inReplay; }
bool GameWrapper::IsInCustomTraining() { return false; }
bool GameWrapper::IsPaused() { return world().paused; }
ServerWrapper GameWrapper::GetGameEventAsServer() { return ServerWrapper{world().inFreeplay ? 1u : 0u}; }
ReplayServerWrapper GameWrapper::GetGameEventAsReplay() { return ReplayServerWrapper{0, 0, 0}; }
CarWrapper GameWrapper::GetLocalCar() { return CarWrapper{0}; }
CameraWrapper GameWrapper::GetCamera() { return CameraWrapper{world().camera ? 1u : 0u}; }
MenuStackWrapper GameWrapper::GetMenuStack() const { return MenuStackWrapper{1}; }
std::filesystem::path GameWrapper::GetDataFolder() { return world().assets; }

#define STUB_WRAPPER(Type, Base) \
    struct Type::Impl {}; \
    Type::Type(std::uintptr_t mem) : Base(mem) {} \
    Type::Type(const Type& other) : Base(other) {} \
    Type::~Type() = default;
STUB_WRAPPER(MenuStackWrapper, ObjectWrapper)
std::string MenuStackWrapper::GetTopMenu() const { return world().topMenu; }
bool MenuStackWrapper::IsNull() const { return false; }
STUB_WRAPPER(ActorWrapper, ObjectWrapper)
ActorWrapper::operator bool() { return memory_address != 0; }
Vector ActorWrapper::GetLocation() { return {}; }
Vector ActorWrapper::GetVelocity() { return {1200.f, 900.f, 0.f}; }
Rotator ActorWrapper::GetRotation() { return {}; }
float ActorWrapper::GetGravityZ() { return -650.f; }
unsigned char ActorWrapper::GetTeamNum2() { return 0; }
STUB_WRAPPER(TeamInfoWrapper, ActorWrapper)
STUB_WRAPPER(TeamWrapper, TeamInfoWrapper)
LinearColor TeamWrapper::GetPrimaryColor() { return {0.f, 0.f, 0.f, 1.f}; }
template<> struct ArrayWrapper<TeamWrapper>::Impl {};
template<> ArrayWrapper<TeamWrapper>::~ArrayWrapper() {}
template<> int ArrayWrapper<TeamWrapper>::Count() { return 0; }
template<> TeamWrapper ArrayWrapper<TeamWrapper>::Get(int) { return TeamWrapper{0}; }
STUB_WRAPPER(RBActorWrapper, ActorWrapper)
unsigned long RBActorWrapper::GetbReplayActor() { return 0; }
STUB_WRAPPER(VehicleWrapper, RBActorWrapper)
VehicleSimWrapper VehicleWrapper::GetVehicleSim() { return VehicleSimWrapper{0}; }
Vector VehicleWrapper::GetLocalCollisionOffset() { return {}; }
Vector VehicleWrapper::GetLocalCollisionExtent() { return {}; }
STUB_WRAPPER(CarWrapper, VehicleWrapper)
CarWrapper& CarWrapper::operator=(CarWrapper other) { memory_address = other.memory_address; return *this; }
int CarWrapper::GetLoadoutBody() { return 23; }
STUB_WRAPPER(BallWrapper, RBActorWrapper)
BallWrapper& BallWrapper::operator=(BallWrapper other) { memory_address = other.memory_address; return *this; }
float BallWrapper::GetVisualRadius() { return 93.f; }
STUB_WRAPPER(VehicleSimWrapper, ObjectWrapper)
VehicleSimWrapper::operator bool() const { return false; }
STUB_WRAPPER(WheelWrapper, ObjectWrapper)
WheelWrapper::operator bool() const { return false; }
float WheelWrapper::GetWheelRadius() { return 0.f; }
Vector WheelWrapper::GetLocalRestPosition() { return {}; }
template<> struct ArrayWrapper<WheelWrapper>::Impl {};
template<> ArrayWrapper<WheelWrapper>::ArrayWrapper(std::uintptr_t) {}
template<> ArrayWrapper<WheelWrapper>::~ArrayWrapper() {}
template<> int ArrayWrapper<WheelWrapper>::Count() { return 0; }
template<> WheelWrapper ArrayWrapper<WheelWrapper>::Get(int) { return WheelWrapper{0}; }
ArrayWrapper<WheelWrapper> VehicleSimWrapper::GetWheels() { return ArrayWrapper<WheelWrapper>{0}; }
STUB_WRAPPER(BaseCameraWrapper, ActorWrapper)
STUB_WRAPPER(CameraXWrapper, BaseCameraWrapper)
STUB_WRAPPER(CameraWrapper, CameraXWrapper)
Rotator CameraWrapper::GetRotation() { return {}; }
Vector CameraWrapper::GetLocation() { return {}; }
POV CameraWrapper::GetPOV()
{
    POV pov{};
    if (world().laneCamera) {
        pov.location = {world().laneX, world().laneY, world().laneZ};
        pov.rotation = Rotator{0, 16384, 0};
    }
    return pov;
}
STUB_WRAPPER(GameEventWrapper, ActorWrapper)
STUB_WRAPPER(TeamGameEventWrapper, GameEventWrapper)
template<> ArrayWrapper<TeamWrapper>::ArrayWrapper(std::uintptr_t) {}
ArrayWrapper<TeamWrapper> TeamGameEventWrapper::GetTeams() { return ArrayWrapper<TeamWrapper>{0}; }
STUB_WRAPPER(ServerWrapper, TeamGameEventWrapper)
BallWrapper ServerWrapper::GetBall() { return BallWrapper{1}; }
ReplayDirectorWrapper ServerWrapper::GetReplayDirector() { return ReplayDirectorWrapper{0}; }
STUB_WRAPPER(ReplayDirectorWrapper, ActorWrapper)
ActorWrapper ReplayDirectorWrapper::GetFocusCar() { return ActorWrapper{0}; }
ActorWrapper ReplayDirectorWrapper::GetFocusBall() { return ActorWrapper{0}; }
struct ReplayServerWrapper::Impl {};
ReplayServerWrapper::ReplayServerWrapper(std::uintptr_t mem, std::uintptr_t, std::uintptr_t) : ServerWrapper(mem) {}
ReplayServerWrapper::ReplayServerWrapper(const ReplayServerWrapper& other) : ServerWrapper(other) {}
ReplayServerWrapper::~ReplayServerWrapper() = default;
