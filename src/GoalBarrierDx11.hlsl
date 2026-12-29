cbuffer Barrier : register(b0)
{
    float4 origin, horizontal, vertical;
    float4 mouth, mouthRadii, opening, openingRadii, tint;
    float4 depthTransform;
    uint keeperCount, openingVisible, openingEnclosed, linearOutput;
    uint useDepthSrv, reversedZFlag, solidOval, pad1;
    float4 keeper[64];
};

Texture2D<float4> SceneDepth : register(t0);

struct Vertex
{
    float4 clip : SV_Position;
    float2 goalPosition : TEXCOORD;
};

Vertex VS(uint id : SV_VertexID)
{
    const float2 corners[6] = {
        float2(0, 0), float2(0, 1), float2(1, 0),
        float2(1, 0), float2(0, 1), float2(1, 1)
    };
    Vertex v;
    v.goalPosition = lerp(mouth.xz - 8, mouth.yw + 8, corners[id]);
    v.clip = origin + horizontal * v.goalPosition.x + vertical * v.goalPosition.y;
    return v;
}

float roundedDistance(float2 p, float4 rectangle, float4 radii)
{
    float2 center = (rectangle.xz + rectangle.yw) * 0.5;
    float2 v = p - center;
    float radius = v.y > 0 ? (v.x > 0 ? radii.w : radii.z) : (v.x > 0 ? radii.y : radii.x);
    float2 delta = abs(v) - (rectangle.yw - center) + radius;
    return min(max(delta.x, delta.y), 0.0) + length(max(delta, 0.0)) - radius;
}

float keeperDistance(float2 p)
{
    float distanceSquared = 1e12;
    bool inside = false;
    float2 a = keeper[keeperCount - 1].xy;
    for (uint i = 0; i < keeperCount; ++i)
    {
        float2 b = keeper[i].xy;
        float2 edge = b - a;
        float2 fromEdge = p - a;
        float2 delta = fromEdge - edge * saturate(dot(fromEdge, edge) / max(dot(edge, edge), 1e-8));
        distanceSquared = min(distanceSquared, dot(delta, delta));
        if ((a.y > p.y) != (b.y > p.y))
            inside = inside != (p.x < a.x + edge.x * (p.y - a.y) / edge.y);
        a = b;
    }
    return sqrt(distanceSquared) * (inside ? -1 : 1);
}

float4 PS(Vertex v) : SV_Target
{
    const float2 p = v.goalPosition;
    float outer;
    if (solidOval) {
        const float2 radii = (mouth.yw - mouth.xz) * 0.5;
        const float2 center = (mouth.xz + mouth.yw) * 0.5;
        outer = (length((p - center) / radii) - 1.0) * min(radii.x, radii.y);
    } else {
        outer = keeperCount ? keeperDistance(p) : roundedDistance(p, mouth, mouthRadii);
    }
    float hole = openingVisible ? roundedDistance(p, opening, openingRadii) : 1e5;
    float outerPx = outer / max(fwidth(outer), 0.001);
    float holePx = hole / max(fwidth(hole), 0.001);
    float panel = saturate(0.5 - outerPx) * saturate(0.5 + holePx);
    // Put the keeper's bright rim on the inside, where it stays visible
    // when the field or a post occludes the outside of a grounded edge.
    float rimOffset = keeperCount ? 0.75 : 0.0;
    float border = saturate(1.5 - abs(outerPx + rimOffset)) * saturate(holePx);
    if (openingVisible)
        border = max(border, saturate(1.5 - abs(holePx)) * saturate(-outerPx - 0.5));

    // Same 59-unit radius and staggered centers as goalHexEdges().
    const float2 cell = float2(102.190998, 177.0);
    float2 a = (frac(p / cell + 0.5) - 0.5) * cell;
    float2 b = (frac(p / cell) - 0.5) * cell;
    float2 h = abs(dot(a,a) < dot(b,b) ? a : b);
    const float2 diagonal = float2(0.5, 0.8660254);
    float projection = dot(h, diagonal);
    float gap = cell.x * 0.5 - max(h.x, projection);
    float2 normal = h.x > projection ? float2(1, 0) : diagonal;
    float grid = saturate(1.0 - gap / max(dot(fwidth(p), normal), 0.001));

    // Compute pixel widths before any lane is discarded by scene depth.
    // The panel's floor edge lies in the field's own depth plane. Testing it
    // against scene depth makes the rim z-fight with the floor into dots, and
    // nothing can legitimately hide a pixel that low in the goal.
    if (useDepthSrv && p.y > 6.0)
    {
        int2 coord = int2(v.clip.xy * depthTransform.xy + depthTransform.zw);
        float sceneDepth = SceneDepth.Load(int3(coord, 0)).r;
        float eps = (reversedZFlag ? v.clip.z : (1.0 - v.clip.z)) * 0.0005;
        // The outer rim lies against the posts, crossbar and their curves. With
        // the usual tolerance it z-fights with them and flickers, so those
        // pixels have to be clearly in front of the panel to hide it.
        if (outer > -30.0)
            eps *= 8.0;
        if (reversedZFlag ? (v.clip.z + eps < sceneDepth) : (v.clip.z - eps > sceneDepth))
            discard;
    }

    float fillAlpha = panel * (166.0 / 255.0) * lerp(1.0, 0.78, tint.a);
    float lineAlpha = panel * grid * (180.0 / 255.0) * lerp(1.0, 0.87, tint.a);
    float edgeAlpha = border * (235.0 / 255.0) * lerp(1.0, 0.87, tint.a);
    float3 fillColor = tint.rgb;
    float3 lineColor = tint.rgb * 0.81;
    float3 edgeColor = saturate(44.0 / 255.0 + 0.82 * tint.rgb);
    if (linearOutput)
    {
        fillColor = pow(max(fillColor, 0.0), 2.2);
        lineColor = pow(max(lineColor, 0.0), 2.2);
        edgeColor = pow(max(edgeColor, 0.0), 2.2);
    }
    float3 rgb = lerp(fillColor * fillAlpha, lineColor, lineAlpha);
    rgb = lerp(rgb, edgeColor, edgeAlpha);
    float alpha = 1 - (1 - fillAlpha) * (1 - lineAlpha) * (1 - edgeAlpha);
    return float4(rgb, alpha);
}

// ---- Rings ----
// The layers and trail passes come from training::rings, which the menu preview draws from too.

bool behindScene(float4 position, float4 mapping, uint reversed)
{
    int2 coord = int2(position.xy * mapping.xy + mapping.zw);
    float sceneDepth = SceneDepth.Load(int3(coord, 0)).r;
    float eps = (reversed ? position.z : (1.0 - position.z)) * 0.0005;
    return reversed ? position.z + eps < sceneDepth : position.z - eps > sceneDepth;
}

cbuffer Ring : register(b1)
{
    float4 ringOrigin, ringHorizontal, ringVertical, ringTint; // ringTint.a is the ring's strength.
    float4 ringMapping;
    uint ringLinear, ringUseDepth, ringReversed, ringPad;
    float4 ringShape[7]; // inner, outer, alpha, white
    float4 ringSoft[7];  // feather
};

struct RingVertex
{
    float4 clip : SV_Position;
    float2 at : TEXCOORD;
};

RingVertex RingVS(uint id : SV_VertexID)
{
    const float2 corners[6] = {
        float2(-1, -1), float2(-1, 1), float2(1, -1),
        float2(1, -1), float2(-1, 1), float2(1, 1)
    };
    RingVertex v;
    v.at = corners[id] * 1.15;
    v.clip = ringOrigin + ringHorizontal * v.at.x + ringVertical * v.at.y;
    return v;
}

float4 RingPS(RingVertex v) : SV_Target
{
    const float d = length(v.at);
    const float width = max(fwidth(d), 1e-5);
    if (ringUseDepth && behindScene(v.clip, ringMapping, ringReversed)) discard;
    float3 rgb = 0;
    float alpha = 0;
    [unroll] for (uint i = 0; i < 7; ++i)
    {
        const float4 shape = ringShape[i];
        const float soft = max(ringSoft[i].x, width);
        const float cover = saturate((d - shape.x) / soft + 0.5) * saturate((shape.y - d) / soft + 0.5);
        const float a = shape.z * cover * ringTint.a;
        float3 ink = lerp(ringTint.rgb, float3(1, 1, 1), shape.w);
        if (ringLinear) ink = pow(max(ink, 0.0), 2.2);
        rgb = ink * a + rgb * (1 - a);
        alpha = a + alpha * (1 - a);
    }
    return float4(rgb, alpha);
}

// A glow standing on the middle of a ring's tube, strongest where it leaves the ring.
cbuffer Wall : register(b3)
{
    float4 wallOrigin, wallHorizontal, wallVertical, wallUp, wallTint;
    float4 wallMapping;
    uint wallLinear, wallUseDepth, wallReversed;
    float wallSteps;
};

struct WallVertex
{
    float4 clip : SV_Position;
    float height : TEXCOORD;
};

WallVertex WallVS(uint id : SV_VertexID)
{
    const float angle = (id / 2) / wallSteps * 6.2831853;
    WallVertex v;
    v.height = id & 1;
    v.clip = wallOrigin + (wallHorizontal * cos(angle) + wallVertical * sin(angle)) * 0.9625 + wallUp * v.height;
    return v;
}

float4 WallPS(WallVertex v) : SV_Target
{
    if (wallUseDepth && behindScene(v.clip, wallMapping, wallReversed)) discard;
    const float left = saturate(1 - v.height);
    const float alpha = wallTint.a * left;
    float3 ink = wallTint.rgb;
    if (wallLinear) ink = pow(max(ink, 0.0), 2.2);
    return float4(ink * alpha, alpha);
}

cbuffer Trail : register(b2)
{
    float4 trailClip[66];
    float4 trailAt[66];  // across, along
    float4 trailTint;    // pixels per preview pixel, strength, half width in pixels
    float4 trailMapping;
    uint trailLinear, trailUseDepth, trailReversed, trailPad;
    float4 trailPass[4]; // width, alpha
    float4 trailInk;
};

struct TrailVertex
{
    float4 clip : SV_Position;
    float2 at : TEXCOORD;
};

TrailVertex TrailVS(uint id : SV_VertexID)
{
    TrailVertex v;
    v.clip = trailClip[id];
    v.at = trailAt[id].xy;
    return v;
}

float4 TrailPS(TrailVertex v) : SV_Target
{
    if (trailUseDepth && behindScene(v.clip, trailMapping, trailReversed)) discard;
    const float from = abs(v.at.x) * trailTint.z;
    float alpha = 0;
    [unroll] for (uint i = 0; i < 4; ++i)
    {
        const float a = trailPass[i].y * saturate(trailPass[i].x * trailTint.x * 0.5 - from + 0.5);
        alpha = a + alpha * (1 - a);
    }
    // Fades out short of both rings.
    alpha *= trailTint.y * smoothstep(0.06, 0.2, v.at.y) * smoothstep(0.06, 0.2, 1 - v.at.y);
    float3 ink = trailInk.rgb;
    if (trailLinear) ink = pow(max(ink, 0.0), 2.2);
    return float4(ink * alpha, alpha);
}

// ---- Solids ----
// Freestyle's target: painted boards in a metal rim. Every surface is made up here, laid out from
// where the point is on the object, so that the paint stays put as it swings and breaks apart.

cbuffer Solid : register(b4)
{
    float4 solidMapping;
    uint solidLinear, solidUseDepth, solidReversed, solidPad;
};

struct SolidIn
{
    float4 clip : POSITION;
    float3 normal : NORMAL;
    float3 surface : TEXCOORD0; // Across, deep and up, in radii of the target.
    float3 toEye : TEXCOORD1;
    float4 data : TEXCOORD2;    // Material, opacity, flash.
    float3 accent : COLOR0;
};

struct SolidVertex
{
    float4 clip : SV_Position;
    float3 normal : NORMAL;
    float3 surface : TEXCOORD0;
    float3 toEye : TEXCOORD1;
    float4 data : TEXCOORD2;
    nointerpolation float3 accent : COLOR0;
};

SolidVertex SolidVS(SolidIn input)
{
    SolidVertex v;
    v.clip = input.clip;
    v.normal = input.normal;
    v.surface = input.surface;
    v.toEye = input.toEye;
    v.data = input.data;
    v.accent = input.accent;
    return v;
}

float grain(float2 p)
{
    const float2 cell = floor(p), f = frac(p);
    const float2 s = f * f * (3 - 2 * f);
    #define SPECK(at) frac(sin(dot(at, float2(127.1, 311.7))) * 43758.5453)
    const float low = lerp(SPECK(cell), SPECK(cell + float2(1, 0)), s.x);
    const float high = lerp(SPECK(cell + float2(0, 1)), SPECK(cell + float2(1, 1)), s.x);
    #undef SPECK
    return lerp(low, high, s.y) - 0.5;
}

// Detail finer than a pixel would only shimmer, so it fades out as its cells shrink toward one.
float fine(float2 p)
{
    const float2 size = fwidth(p);
    return grain(p) * saturate(1.6 - max(size.x, size.y) * 1.6);
}

float4 SolidPS(SolidVertex v) : SV_Target
{
    const float2 at = v.surface.xz;
    const float deep = v.surface.y;
    const float r = length(at);
    const float turn = atan2(at.y, at.x);
    const float width = max(fwidth(r), 1e-4);
    uint material = (uint)(v.data.x + 0.5);

    // Grain first: derivatives have to be taken the same way for every pixel of a quad.
    const float mottle = fine(at * 5.0);
    const float speckle = fine(at * 34.0);
    const float boards = fine(float2(at.x * 4.0, at.y * 55.0));
    const float scratch = fine(float2(dot(at, float2(0.8, 0.6)) * 3.0, dot(at, float2(-0.6, 0.8)) * 42.0));
    const float brushed = fine(float2(turn * 5.0, r * 70.0 + deep * 90.0));
    const float planks = fine(float2(at.x * 48.0, at.y * 5.0));

    float3 ink;
    float shine = 0.06, gloss = 12, inlay = 0;
    if (material == 0) // Paint on boards.
    {
        const float3 red = float3(0.78, 0.07, 0.08), white = float3(0.93, 0.90, 0.83);
        const float ring = saturate((r - 0.34) / width + 0.5) - saturate((r - 0.64) / width + 0.5);
        ink = lerp(red, white, ring);
        const float groove = max(saturate(1.5 - abs(r - 0.34) / max(width, 0.012)), saturate(1.5 - abs(r - 0.64) / max(width, 0.012)));
        ink *= 1 - 0.34 * groove;
        ink *= 1 + 0.20 * mottle + 0.16 * speckle + 0.14 * boards;
        ink = lerp(ink, float3(0.72, 0.62, 0.48), saturate((scratch - 0.24) * 2.6) * 0.55); // Wood showing through.
        const float seam = abs(frac(at.y * 2.3 + 0.5) - 0.5) / 2.3;
        ink *= 1 - 0.16 * saturate(1.0 - seam / max(fwidth(at.y), 0.008));
        ink *= 1 - 0.20 * smoothstep(0.66, 0.86, r); // In the shade of the rim.
    }
    else if (material == 1 || material == 2) // The rim and its outside wall.
    {
        ink = material == 1 ? float3(0.52, 0.54, 0.58) : float3(0.44, 0.46, 0.51);
        ink *= 1 + 0.34 * brushed + 0.12 * mottle;
        shine = 0.55;
        gloss = 28;
        if (material == 2) ink *= 1 - 0.45 * saturate(1 - abs(deep - 0.02) / 0.035); // A groove around the middle.
        // Eight bolts around the face of it.
        const float step = 6.2831853 / 8;
        const float nearest = (floor(turn / step) + 0.5) * step;
        const float bolt = length(at - 0.925 * float2(cos(nearest), sin(nearest)));
        if (material == 1 && bolt < 0.032)
        {
            ink = lerp(float3(0.78, 0.80, 0.84), float3(0.16, 0.17, 0.19), smoothstep(0.016, 0.030, bolt));
            shine = 0.8;
        }
    }
    else if (material == 4) // A plain color of its own, carried where the other solids carry their surface.
    {
        ink = v.surface;
        shine = 0.2;
        gloss = 24;
    }
    else if (material >= 5 && material <= 7) // Aim Trainer's floating cases.
    {
        const float outer = smoothstep(.84 - width, .84 + width, r);
        const float disc = 1 - smoothstep(.26 - width, .26 + width, r);
        if (material == 5) // Satin enamel over a molded navy case.
        {
            float3 navy = float3(.08, .19, .27);
            float3 enamel = float3(.92, .96, .95);
            float3 coral = float3(1., .34, .15);
            const float band = smoothstep(.54 - width, .54 + width, r) - smoothstep(.71 - width, .71 + width, r);
            ink = lerp(enamel, coral, max(disc, band));
            ink = lerp(ink, navy, outer);
            ink *= 1 + .14 * speckle + .12 * mottle;
            shine = .46;
            gloss = 30;
        }
        else if (material == 6) // High-visibility rubber with shallow molded ribs.
        {
            const float rib = abs(frac(turn * 3.82 + .12 * sin(r * 20.0)) - .5);
            const float ribs = 1 - .25 * smoothstep(.25, .45, rib) * outer;
            const float trim = smoothstep(.74 - width, .74 + width, r) - outer;
            ink = lerp(float3(.16, .09, .09), float3(1., .49, .075), max(disc, trim));
            ink = lerp(ink, float3(.52, .18, .06), outer) * ribs;
            ink *= 1 + .22 * speckle + .1 * mottle;
            shine = .15;
        }
        else // Light Ring's inlays match Menu Color. The composite shell still responds to arena lights.
        {
            const float ring = smoothstep(.67 - width, .67 + width, r) - smoothstep(.77 - width, .77 + width, r);
            const float sectors = smoothstep(.16, .24, abs(frac(turn * .6366 + .25) - .5));
            ink = (float3(.045, .061, .081) + v.accent * lerp(.12, .25, outer)) * (1 + .24 * speckle);
            inlay = max(disc, ring * sectors);
            shine = .42;
            gloss = 42;
        }
    }
    else if (material == 8) // End wall. Blue boards below a fine honeycomb, with a darker rail at the floor.
    {
        const float2 stride = float2(1., 1.73205);
        const float2 a = frac(at / stride + .5) * stride - .5 * stride;
        const float2 b = frac((at - .5 * stride) / stride + .5) * stride - .5 * stride;
        const float2 hex = abs(dot(a, a) < dot(b, b) ? a : b);
        const float edge = max(hex.x, dot(hex, float2(.5, .866025)));
        const float seam = smoothstep(.46, .5, edge) * saturate(1.25 - max(fwidth(at.x), fwidth(at.y)));
        const float board = 1 - smoothstep(2.8, 3.05, at.y);
        const float cap = 1 - smoothstep(.045, .14, abs(at.y - 2.86));
        const float kick = 1 - smoothstep(.40, .58, at.y);
        const float3 upper = lerp(float3(.12, .21, .33), float3(.23, .37, .50), seam * .56);
        const float3 lower = float3(.075, .16, .26) * (1 + .16 * mottle + .11 * speckle);
        ink = lerp(upper, lower, board);
        ink = lerp(ink, float3(.32, .49, .63), cap * .8);
        ink = lerp(ink, float3(.052, .09, .14), kick);
        shine = .14;
        gloss = 19;
    }
    else // The back: bare boards in a steel flange, held by two crossed straps.
    {
        ink = float3(0.66, 0.47, 0.27) * (1 + 0.42 * planks + 0.22 * mottle + 0.14 * speckle);
        const float seam = abs(frac(at.x * 3.0 + 0.5) - 0.5) / 3.0;
        ink *= 1 - 0.5 * saturate(1.5 - seam / max(fwidth(at.x), 0.006));
        const float2 across = float2(at.x + at.y, at.y - at.x) * 0.7071;
        const float strap = min(abs(across.x), abs(across.y));
        ink *= 1 - 0.3 * saturate(1 - (strap - 0.09) / 0.05); // Their shadow on the boards.
        const bool flange = r > 0.82, hub = r < 0.22;
        if (strap < 0.09 || flange || hub)
        {
            ink = float3(0.60, 0.63, 0.69) * (1 + 0.28 * brushed + 0.12 * mottle);
            shine = 0.5;
            gloss = 28;
            const float edge = flange ? r - 0.82 : hub ? 0.22 - r : 0.09 - strap;
            ink *= 0.68 + 0.32 * saturate(edge / 0.02);
            // A bolt on each strap and between them on the flange.
            const float step = 6.2831853 / 8;
            const float nearest = floor(turn / step + 0.5) * step;
            const float bolt = min(length(at - 0.885 * float2(cos(nearest), sin(nearest))),
                                   max(abs(max(abs(across.x), abs(across.y)) - 0.62), strap));
            const float boss = hub ? r - 0.08 : 1;
            if (bolt < 0.035 || boss < 0)
                ink = lerp(float3(0.82, 0.84, 0.88), float3(0.20, 0.21, 0.24), smoothstep(0.55, 1.0, hub ? r / 0.08 : bolt / 0.035));
        }
    }

    // Lit from above and from the field's side.
    const float3 normal = normalize(v.normal);
    const float3 light = normalize(float3(0.35, -0.55, 0.76));
    const float3 halfway = normalize(light + normalize(v.toEye));
    const float facing = max(dot(normal, light), 0.0);
    const float bounce = max(dot(normal, normalize(float3(-0.8, -0.35, -0.2))), 0.0); // Off the pitch, from the other side.
    // The back faces away from both lights, so the net's own glow fills it in.
    const float fill = material == 3 ? 0.42 : 0.0;
    float3 rgb = ink * (0.46 + 0.64 * facing + 0.30 * bounce + fill) + shine * pow(max(dot(normal, halfway), 0.0), gloss);
    rgb = lerp(rgb, v.accent, inlay);
    rgb = saturate(lerp(rgb, float3(1.0, 0.97, 0.88), v.data.z));
    if (solidLinear) rgb = pow(max(rgb, 0.0), 2.2);
    if (solidUseDepth && behindScene(v.clip, solidMapping, solidReversed)) discard;
    return float4(rgb * v.data.y, v.data.y);
}

// ---- Cutout ----
// A wall with the shape of a car cut out of it. The car is a real one, drawn by the game at the wall, so what it covers
// in the scene's depth is the opening: the player's own car from any angle, without a model of it here.

cbuffer Cutout : register(b5)
{
    float4 cutOrigin, cutAcross, cutUp;    // Clip space: the wall's middle, and half of it each way.
    float4 cutMiddle, cutRight, cutTop;    // The same in the world, from the eye.
    float4 cutNormal;                      // Out of the wall, and how far the car reaches either side of it.
    float4 cutForward;                     // Where the camera looks, and pixels for each pixel of a 1080p picture.
    float4 cutTint;                        // The edge's color, and how green it has gone.
    float4 cutMapping;
    float4 cutSize;                        // Half the wall's width and height, in the world.
    uint cutLinear, cutReversed, cutPad0, cutPad1;
};

struct CutVertex
{
    float4 clip : SV_Position;
    float2 at : TEXCOORD0;    // -1 to 1.
    float3 world : TEXCOORD1; // From the eye.
};

CutVertex CutVS(uint id : SV_VertexID)
{
    const float2 at = float2(id & 1 ? 1 : -1, id & 2 ? 1 : -1);
    CutVertex v;
    v.at = at;
    v.clip = cutOrigin + cutAcross * at.x + cutUp * at.y;
    v.world = cutMiddle.xyz + cutRight.xyz * at.x + cutTop.xyz * at.y;
    return v;
}

// How far ahead of the camera the scene is. The other way around from clipPoint in GoalBarrierDx11.cpp.
float sceneAhead(float2 pixel)
{
    const float z = SceneDepth.Load(int3(int2(pixel * cutMapping.xy + cutMapping.zw), 0)).r;
    return cutReversed ? 10.0 / max(z, 1e-6) : 10.0 / max(1.0 - z / 0.999, 1e-6);
}

float carAt(float2 pixel, float3 ray)
{
    const float3 there = ray * sceneAhead(pixel) - cutMiddle.xyz;
    return abs(dot(there, cutNormal.xyz)) < cutNormal.w && abs(dot(there, cutRight.xyz)) < dot(cutRight.xyz, cutRight.xyz)
        && abs(dot(there, cutTop.xyz)) < dot(cutTop.xyz, cutTop.xyz) ? 1.0 : 0.0;
}

// The share of the pixels around one that the car covers.
float carAround(float2 pixel, float3 ray, float reach, uint taps)
{
    float sum = 0;
    for (uint i = 0; i < taps; ++i)
    {
        const float turn = i * 2.39996323;
        sum += carAt(pixel + reach * sqrt((i + 0.5) / taps) * float2(cos(turn), sin(turn)), ray);
    }
    return sum / taps;
}

float4 CutPS(CutVertex v) : SV_Target
{
    const float2 p = v.at * cutSize.xy;
    const float corner = 34;
    const float2 past = abs(p) - cutSize.xy + corner;
    const float border = length(max(past, 0)) + min(max(past.x, past.y), 0) - corner; // Below 0 inside the wall.
    const float unitsPerPixel = max(fwidth(border), 1e-4);
    const float2 lineAt = p / 64;
    const float2 lineWidth = max(fwidth(lineAt), 1e-5);
    if (border > unitsPerPixel) discard;

    const float ahead = dot(v.world, cutForward.xyz);
    const float3 ray = v.world / max(ahead, 1e-3);
    const float inside = carAt(v.clip.xy, ray);
    if (inside < 0.5 && sceneAhead(v.clip.xy) < ahead) discard; // Somebody is in front of the wall.

    const float px = max(cutForward.w, 0.5);
    const float thin = carAround(v.clip.xy, ray, 2.6 * px, 20);
    const float wide = carAround(v.clip.xy, ray, 20 * px, 48);
    const float rim = smoothstep(0.12, 0.55, 1 - abs(2 * thin - 1));

    // The wall: dark steel panels with a lit frame.
    const float high = v.at.y * 0.5 + 0.5;
    float3 steel = lerp(float3(0.050, 0.060, 0.085), float3(0.105, 0.125, 0.170), high);
    const float2 seam = abs(frac(lineAt + 0.5) - 0.5) / lineWidth;
    steel *= 1 - 0.30 * saturate(1.4 - min(seam.x, seam.y));
    steel += 0.030 * smoothstep(0.20, 0.0, abs(frac((p.x * 0.8 + p.y) / 900 + 0.35) - 0.5)); // A sheen across it.
    const float trim = saturate(1.0 - abs(border + 13) / max(2.6, unitsPerPixel)) ;
    const float lip = smoothstep(-7, -3, border);
    steel = lerp(steel, float3(0.20, 0.23, 0.29), lip);
    steel += cutTint.rgb * (0.75 * trim + 0.10 * smoothstep(-70, -13, border) * (1 - lip));
    steel += cutTint.rgb * 0.75 * wide * wide * 1.6; // The opening lights the steel around it.

    // Through the opening: the car itself, dimmed and tinted, in the shade of the wall's edge.
    const float shade = 1 - wide;
    const float3 hollow = cutTint.rgb * lerp(0.13, 0.30, cutTint.a) * (1 - shade);
    const float veil = saturate(lerp(0.74, 0.62, cutTint.a) + 0.40 * shade);

    float3 ink = lerp(steel, hollow, inside);
    float alpha = lerp(0.96, veil, inside);
    ink = lerp(ink, lerp(cutTint.rgb, float3(1, 1, 1), 0.28), rim);
    alpha = lerp(alpha, 1, rim);
    alpha *= saturate(0.5 - border / unitsPerPixel);
    if (cutLinear) ink = pow(max(ink, 0.0), 2.2);
    return float4(ink * alpha, alpha);
}
