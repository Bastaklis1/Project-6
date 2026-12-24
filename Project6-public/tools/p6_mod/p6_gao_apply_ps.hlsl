// Project 6 AO, pass 2: depth-aware 4x4 blur, then combine with the game's AO into our own texture.
Texture1D<float4> IniParams : register(t120);
Texture2D<float>  DAfter : register(t102);
Texture2D<float4> Raw    : register(t105);
Texture2D<float4> GameAO : register(t106);

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    uint w, h, dw, dh;
    Raw.GetDimensions(w, h);
    DAfter.GetDimensions(dw, dh);
    float2 full = float2(dw, dh), size = float2(w, h);
    int2 p = int2(pos.xy);
    float d0 = DAfter.Load(int3(int2(min(uv * full, full - 1)), 0));
    float sum = 0, total = 0;
    for (int y = -2; y < 2; y++)
        for (int x = -2; x < 2; x++)
        {
            int2 q = clamp(p + int2(x, y), int2(0, 0), int2(size) - 1);
            float d = DAfter.Load(int3(int2(min((float2(q) + 0.5) / size * full, full - 1)), 0));
            float weight = exp(-abs(d - d0) / (0.02 * d0 + 1e-7)) + 1e-4;
            sum += Raw.Load(int3(q, 0)).r * weight;
            total += weight;
        }
    float ao = saturate(sum / total);
    int mode = (int)(IniParams[1].x + 0.5);
    if (mode == 3) ao = pow(ao, 4.0);                 // exaggerated
    float4 g = GameAO.Load(int3(p, 0));
    return float4((mode == 2 ? float3(1, 1, 1) : g.rgb) * ao, g.a);
}
