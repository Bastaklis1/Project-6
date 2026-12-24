// Project 6 proof switch. Recolours the picture to one hue while keeping brightness.
// The hooked game shader runs several times per frame, so this MUST give the same
// result when applied twice: luminance(out) == luminance(in), and out depends only on it.
Texture2D<float4> Src : register(t100);

static const float3 LUMA = float3(0.2126, 0.7152, 0.0722);
static const float3 HUE  = float3(1.9, 0.55, 1.6);   // strong magenta

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    float4 c = Src.Load(int3(int2(pos.xy), 0));
    float3 tint = HUE / dot(HUE, LUMA);
    return float4(dot(c.rgb, LUMA) * tint, c.a);
}
