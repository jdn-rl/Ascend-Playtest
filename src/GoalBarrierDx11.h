#pragma once

#include "RingsTraining.h"
#include "Training.h"

#include <array>
#include <d3d11_1.h>
#include <span>
#include <vector>
#include <wrl/client.h>

namespace training {

struct GoalBarrierFrame {
    // Homogeneous clip coordinates for goal-local (0,0), plus the change per
    // goal-local unit along horizontal X and vertical Z. Supply the scene's
    // own projection, including its near plane and any viewport offsets.
    std::array<float, 4> origin, horizontal, vertical;
    Rectangle opening;
    std::span<const ScreenPoint> keeper;
    int color = 0;
    // Optional source depth viewport when scene depth was rendered at a
    // different scale than the output viewport (e.g. UE3 screen percentage).
    D3D11_VIEWPORT depthViewport{};
    std::optional<Rectangle> solidPanel{};
    CustomColor customColor{};
};

struct GoalBarrierView {
    std::array<float, 3> eye{};
    std::array<float, 3> forward{};
    std::array<float, 3> right{};
    std::array<float, 3> up{};
    float scaleX = 1.f;
    float scaleY = 0.f;
    float cameraFov = 0.f;
    float centerNdcX = 0.f;
    float centerNdcY = 0.f;
};

// Clip coordinates of a point, given from the eye, or of a direction when offset is false.
std::array<float, 4> clipPoint(const GoalBarrierView& view, float sx, float sy,
                               const std::array<float, 3>& d, bool reversedZ, bool offset);

// A ring of the Rings course in the world, with the trail to the ring after it.
struct SceneRing {
    std::array<float, 3> center{};
    std::array<float, 3> u{}, v{}; // Across the ring, one radius long, square to each other.
    std::array<float, 3> color{1.f, 1.f, 1.f};
    float strength = 1.f;
    std::array<rings::RingLayer, rings::ringLayerCount> layers{};
    bool trail = false;
    std::array<float, 3> control{}, end{}; // The trail's curve from this center.
    float trailStrength = 0.f;
    float wall = 0.f;              // How far a glow stands up from the ring, along u x v. It fades to nothing at the top.
    float wallAlpha = 0.f;         // How strong it is where it leaves the ring.
};

// A straight glowing line in the world, as wide on screen as a trail wherever it is. The ghost car is made of these.
struct SceneLine {
    std::array<float, 3> from{}, to{};
    std::array<float, 3> color{1.f, 1.f, 1.f};
    float strength = 1.f;
    float width = 1.f; // A share of the trail's.
};

// A solid object in the world, lit and textured by the shader. Freestyle's target is made of these.
struct SceneVertex {
    std::array<float, 3> at{}, normal{};
    std::array<float, 3> surface{}; // Where this point is on the object itself, which the texture is laid out from.
    float material = 0.f;           // See SolidPS in the shader.
};
// Its sides facing away are left out, so each solid should be close to convex. Farther solids are drawn first.
struct SceneSolid {
    std::vector<SceneVertex> triangles; // Three to a triangle.
    std::array<float, 3> center{};
    float alpha = 1.f;
    float flash = 0.f; // How far it is washed out to white.
    int layer = 0; // Explicit stacking for parts that span more of the view than their centers.
    std::array<float, 3> accent{1.f, 1.f, 1.f}; // sRGB accent for materials with lit details.
};

// A wall with a car-shaped opening. The car is one the game draws at the middle of the wall; whatever of the scene lies
// within `reach` of the wall's plane is cut out of it. Needs a scene depth that can be read, and is left out without one.
struct SceneCutout {
    std::array<float, 3> center{};
    std::array<float, 3> across{}, up{}; // Half of the wall each way, square to each other.
    std::array<float, 3> color{1.f, 1.f, 1.f};
    float reach = 0.f;
    float fit = 0.f; // 0 to 1 as the player's car comes to match it.
};

// A white ring lying on the ground, in the look of the Rings course, with a low glow standing on it so that it is
// easy to see from a car. The Mechanics Lab's dribbles end in one.
inline constexpr float groundRingLift = 6.f;  // Clear of the grass.
inline constexpr float groundRingTop = 28.f;  // Half of a car standing on its wheels.
// It takes a color and a stronger glow once the ball has been carried into it.
inline SceneRing groundRing(float x, float y, float radius, double seconds,
                            const std::array<float, 3>* lit = nullptr)
{
    SceneRing ring{};
    ring.center = {x, y, groundRingLift};
    ring.u = {radius, 0.f, 0.f};
    ring.v = {0.f, radius, 0.f};
    ring.layers = rings::ringLayers(true, seconds);
    ring.wall = groundRingTop - groundRingLift;
    ring.wallAlpha = .85f;
    if (lit) {
        ring.color = *lit;
        ring.wallAlpha = 1.f;
        ring.wall *= 2.f;
    }
    return ring;
}

// One ring of the Rings course. Homogeneous clip coordinates of its center, plus the change for one
// radius along each of two directions in its plane, built the same way as a barrier's.
struct RingFrame {
    std::array<float, 4> origin, horizontal, vertical;
    std::array<float, 3> color;
    float strength = 1.f;
    std::array<rings::RingLayer, rings::ringLayerCount> layers{};
    D3D11_VIEWPORT depthViewport{};
};

// The glow standing on a ring, `up` being its whole height.
struct WallFrame {
    RingFrame ring;
    std::array<float, 4> up;
    float alpha = 0.f;
};
inline constexpr int wallSteps = 128;

// The trail between two rings: a strip of clip points, two per step, one on each side.
struct TrailPoint {
    std::array<float, 4> clip;
    float across; // -1 or 1.
    float along;  // 0 at the first ring, 1 at the second.
};
inline constexpr int trailSteps = 32;
inline constexpr int linesPerStrip = 2 * (trailSteps + 1) / 6; // Four corners each, and two to jump to the next.
struct TrailFrame {
    std::array<TrailPoint, 2 * (trailSteps + 1)> strip{};
    float strength = 1.f;
    float halfWidth = 4.f; // Pixels from the middle of the strip to its edge.
    float scale = 1.f;     // Pixels for each pixel of the menu preview's trail.
    std::array<float, 3> color{1.f, 1.f, 1.f};
    int points = 2 * (trailSteps + 1); // How much of the strip is used.
    D3D11_VIEWPORT depthViewport{};
};

class GoalBarrierDx11 {
public:
    // Call on the render thread with the verified pre-HUD scene attachments.
    bool draw(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color, ID3D11DepthStencilView& depth,
              const D3D11_VIEWPORT& viewport, bool reversedZ, const GoalBarrierFrame& frame);
    // Solids, farthest first, then rings and their trails as the camera sees them, in the order given, then the lines.
    bool drawRings(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color, ID3D11DepthStencilView& depth,
                   const D3D11_VIEWPORT& viewport, bool reversedZ, const GoalBarrierView& view,
                   std::span<const SceneRing> rings, const D3D11_VIEWPORT& depthViewport,
                   std::span<const SceneLine> lines = {}, std::span<const SceneSolid> solids = {},
                   const SceneCutout* cutout = nullptr);
    void reset();

private:
    // Checks the attachments and sets up this device's resources.
    bool prepare(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color, ID3D11DepthStencilView& depth,
                 const D3D11_VIEWPORT& viewport);
    struct Pass {
        ID3D11VertexShader* vertex;
        ID3D11PixelShader* pixel;
        ID3D11Buffer* constants;
        UINT slot;
        D3D11_PRIMITIVE_TOPOLOGY topology;
        UINT vertices;
    };
    void bindTargets(ID3D11DeviceContext1& context, ID3D11RenderTargetView& color, ID3D11DepthStencilView& depth,
                     const D3D11_VIEWPORT& viewport, bool reversedZ, ID3D11ShaderResourceView* depthSrv);
    void issue(ID3D11DeviceContext1& context, const Pass& pass);
    void drawRing(ID3D11DeviceContext1& context, const RingFrame& frame, bool linear,
                  const std::array<float, 4>& depthTransform, bool scaledDepth, bool reversedZ);
    void drawWall(ID3D11DeviceContext1& context, const WallFrame& frame, bool linear,
                  const std::array<float, 4>& depthTransform, bool scaledDepth, bool reversedZ);
    void drawTrail(ID3D11DeviceContext1& context, const TrailFrame& frame, bool linear,
                   const std::array<float, 4>& depthTransform, bool scaledDepth, bool reversedZ);
    bool drawSolids(ID3D11DeviceContext1& context, const GoalBarrierView& view, std::span<const SceneSolid> solids,
                    const D3D11_VIEWPORT& viewport, bool reversedZ, bool linear,
                    const std::array<float, 4>& depthTransform, bool scaledDepth);
    bool drawCutout(ID3D11DeviceContext1& context, const GoalBarrierView& view, const SceneCutout& cutout,
                    const D3D11_VIEWPORT& viewport, const D3D11_VIEWPORT& depthViewport, bool reversedZ, bool linear);
    bool initialize(ID3D11Device1& device);
    ID3D11ShaderResourceView* depthSrvFor(ID3D11Device& device, ID3D11DepthStencilView& depth);

    Microsoft::WRL::ComPtr<ID3D11Device1> device_;
    Microsoft::WRL::ComPtr<ID3DDeviceContextState> state_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertex_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixel_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> ringVertex_, trailVertex_, wallVertex_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ringPixel_, trailPixel_, wallPixel_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ringConstants_, trailConstants_, wallConstants_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> cutVertex_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> cutPixel_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cutConstants_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> solidVertex_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> solidPixel_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> solidLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> solidConstants_, solidVertices_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_;
    std::array<Microsoft::WRL::ComPtr<ID3D11DepthStencilState>, 3> depth_;
    Microsoft::WRL::ComPtr<ID3D11Resource> cachedDepthRes_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> cachedDepthSrv_;
};

} // namespace training
