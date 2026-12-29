// The dark wash, the watermark and the glows each span only a few of the screen's 256 shades,
// which some monitors show as stripes and rings. These draws get a shader that breaks the
// steps up with noise too fine to see. Included by TrainingWindow.cpp and HubWindow.cpp.

// Takes what imgui's own vertex shader hands on.
constexpr char ditherShader[] = R"(
cbuffer Dither : register(b0) { float4 behind; };
struct Pixel { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };
sampler sampler0;
Texture2D texture0;
float4 main(Pixel pixel) : SV_Target
{
    float4 color = pixel.col * texture0.Sample(sampler0, pixel.uv);
    // Interleaved gradient noise, reshaped so most pixels move by less than half a shade.
    float even = frac(52.9829189 * frac(dot(pixel.pos.xy, float2(0.06711056, 0.00583715)))) * 2 - 1;
    float noise = sign(even) * (1 - sqrt(1 - abs(even)));
    if (color.a > 0.999) color.rgb += noise / 255;
    else {
        // See-through paint moves the screen by its alpha, so the noise goes there,
        // sized by how many shades this paint can move what is behind it.
        float shades = max(abs(dot(color.rgb - behind.rgb, float3(0.2126, 0.7152, 0.0722))) * 255, 4);
        color.a = saturate(color.a + noise / shades * saturate(color.a * shades));
    }
    return color;
}
)";

struct MenuDither {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> shader, previous;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants, previousConstants;
    float behind[4]{};

    void prepare(ID3D11Device* next)
    {
        if (next == device.Get()) return;
        *this = {};
        if (!next) return;
        device = next;
        next->GetImmediateContext(&context);
        Microsoft::WRL::ComPtr<ID3DBlob> code;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = sizeof(behind);
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        // Without the shader everything still draws, only without the noise.
        if (FAILED(D3DCompile(ditherShader, sizeof(ditherShader) - 1, "Dither", nullptr, nullptr, "main", "ps_4_0",
                              0, 0, &code, nullptr))
            || FAILED(next->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))
            || FAILED(next->CreateBuffer(&desc, nullptr, &constants)))
            shader.Reset();
    }
};

// The window's own, set while it draws.
MenuDither* menuDither = nullptr;

void startDither(const ImDrawList*, const ImDrawCmd* command)
{
    auto& dither = *static_cast<MenuDither*>(command->UserCallbackData);
    dither.context->PSGetShader(&dither.previous, nullptr, nullptr);
    dither.context->PSGetConstantBuffers(0, 1, &dither.previousConstants);
    dither.context->UpdateSubresource(dither.constants.Get(), 0, nullptr, dither.behind, 0, 0);
    dither.context->PSSetShader(dither.shader.Get(), nullptr, 0);
    dither.context->PSSetConstantBuffers(0, 1, dither.constants.GetAddressOf());
}

void endDither(const ImDrawList*, const ImDrawCmd* command)
{
    auto& dither = *static_cast<MenuDither*>(command->UserCallbackData);
    dither.context->PSSetShader(dither.previous.Get(), nullptr, 0);
    dither.context->PSSetConstantBuffers(0, 1, dither.previousConstants.GetAddressOf());
    dither.previous.Reset();
    dither.previousConstants.Reset();
}

// What is drawn while one of these lives is dithered. `behind` is the surface it lies on.
struct Dithered {
    ImDrawList& draw;
    bool on;
    Dithered(ImDrawList& list, ImVec4 behind) : draw(list), on(menuDither && menuDither->shader)
    {
        if (!on) return;
        menuDither->behind[0] = behind.x;
        menuDither->behind[1] = behind.y;
        menuDither->behind[2] = behind.z;
        draw.AddCallback(startDither, menuDither);
    }
    ~Dithered() { if (on) draw.AddCallback(endDither, menuDither); }
    Dithered(const Dithered&) = delete;
    Dithered& operator=(const Dithered&) = delete;
};
