// Squares near the top: how many = which mode; green = AO folded into the game this frame, red = not.
Texture1D<float4> IniParams : register(t120);

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    float2 q = pos.xy - float2(600, 70);
    if (!(q.y >= 0 && q.y < 24 && q.x >= 0 && q.x < IniParams[1].x * 40 && fmod(q.x, 40) < 24))
        discard;
    return IniParams[2].x > 0.5 ? float4(0, 1, 0, 1) : float4(1, 0, 0, 1);
}
