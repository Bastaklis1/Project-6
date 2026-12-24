// Project 6 hair probe: what the game's second layer (hair, water) does to depth.
// ps-t101 depth before the layer, t102 depth after, t103 layer normals, t104 current screen.
Texture2D<float>  DBefore : register(t101);
Texture2D<float>  DAfter  : register(t102);
Texture2D<float4> Layer   : register(t103);
Texture2D<float4> Screen  : register(t104);

Texture1D<float4> IniParams : register(t120);

int2 scaled(float2 uv, uint w, uint h) { return int2(min(uv * float2(w, h), float2(w - 1, h - 1))); }

float bands(float d) { return 0.15 + 0.85 * frac(log2(max(d, 1e-7)) * 24.0); }

float4 main(float4 pos : SV_Position, float2 uv0 : TEXCOORD0) : SV_Target0
{
    uint sw, sh, dw, dh;
    Screen.GetDimensions(sw, sh);
    DAfter.GetDimensions(dw, dh);
    float2 uv = pos.xy / float2(sw, sh);
    int2 p = scaled(uv, dw, dh);
    float before = DBefore.Load(int3(p, 0));
    float after  = DAfter.Load(int3(p, 0));
    float3 n = Layer.Load(int3(p, 0)).rgb;
    int view = (int)IniParams.Load(int2(0, 0)).x;

    if (view == 2) return float4(n, 1);
    if (view == 3) return float4(bands(after).xxx, 1);
    if (view == 4) return float4(bands(before).xxx, 1);

    bool covered = any(abs(n - 128.0 / 255.0) > 1.5 / 255.0);
    bool changed = before != after;
    float g = dot(Screen.Load(int3(int2(pos.xy), 0)).rgb, float3(0.2126, 0.7152, 0.0722)) * 0.35;
    float3 c = g.xxx;
    if (covered && changed)       c = float3(0.0, 1.0, 0.0);
    else if (covered)             c = float3(1.0, 0.1, 0.1);
    else if (changed)             c = float3(0.1, 0.4, 1.0);
    return float4(c, 1);
}
