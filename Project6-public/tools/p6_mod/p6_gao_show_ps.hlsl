// Mode 4: right half of the screen shows the AO map the game was handed; left half stays the finished picture.
Texture2D<float4> Map : register(t107);

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    if (uv.x < 0.5) discard;
    uint w, h;
    Map.GetDimensions(w, h);
    float v = Map.Load(int3(int2(uv * float2(w, h)), 0)).r;
    return float4(v, v, v, 1);
}
