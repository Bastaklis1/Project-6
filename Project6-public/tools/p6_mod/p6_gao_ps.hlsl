// Project 6 AO, pass 1: compute raw AO at the size of the game's own AO texture.
Texture1D<float4> IniParams : register(t120);
cbuffer Cam : register(b13) { float4 cam[64]; }     // rows 0-2 view matrix, 18/19 projection + jitter, 20.w near
Texture2D<float>  DBefore : register(t101);         // depth before the hair layer
Texture2D<float>  DAfter  : register(t102);         // depth after it
Texture2D<float4> Layer   : register(t103);         // layer normals (cleared to 128 grey)
Texture2D<float4> Solid   : register(t104);         // solid G-buffer normals, world space

static float2 Size;

float3 viewPos(int2 p, float d)
{
    float z = cam[20].w / d;
    float2 ndc = (float2(p) + 0.5) / Size * float2(2, -2) + float2(-1, 1);
    return float3((ndc.x + cam[18].z) * z / cam[18].x, (ndc.y + cam[19].z) * z / cam[19].y, -z);
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    uint w, h;
    DAfter.GetDimensions(w, h);
    if (w == 0 || abs(cam[21].z + 1) > 0.01 || abs(cam[18].x) < 0.01)
        return float4(1, 1, 1, 1);                  // missing input: change nothing
    Size = float2(w, h);
    int2 p = int2(min(uv * Size, Size - 1));
    float d = DAfter.Load(int3(p, 0));
    if (d <= 0) return float4(1, 1, 1, 1);
    float3 P = viewPos(p, d);

    // the hair rule: where the layer put this depth here, use the layer's normal
    float3 t = Solid.Load(int3(p, 0)).rgb;
    float3 l = Layer.Load(int3(p, 0)).rgb;
    if (any(abs(l - 128.0 / 255.0) > 1.5 / 255.0) && DBefore.Load(int3(p, 0)) != d)
        t = l;
    float3 n = t * 2 - 1;
    float3 N = float3(dot(cam[0].xyz, n), dot(cam[1].xyz, n), dot(cam[2].xyz, n));
    N = dot(N, N) > 1e-4 ? normalize(N) : float3(0, 0, 1);
    if (dot(N, normalize(-P)) < -0.2) N = -N;       // two-sided cards store the far side's normal

    const float R = 0.35;
    const int STEPS = 32;
    float rpx = clamp(R * cam[18].x / -P.z * 0.5 * Size.x, 4.0, 160.0);
    // a 4x4 pattern, so the 4x4 blur in pass 2 averages it out exactly
    int2 cell = int2(pos.xy) & 3;
    float spin = (cell.x * 4 + cell.y) * (6.2831853 / 16.0);
    float occ = 0;
    [loop] for (int i = 0; i < STEPS; i++)
    {
        float k = (i + 0.5) / STEPS;
        float a = spin + i * 2.3999632;
        int2 q = clamp(p + int2(float2(cos(a), sin(a)) * sqrt(k) * rpx), int2(0, 0), int2(Size) - 1);
        float dq = DAfter.Load(int3(q, 0));
        if (dq <= 0) continue;
        float3 v = viewPos(q, dq) - P;
        float len = max(length(v), 1e-5);
        occ += saturate(dot(v, N) / len - 0.08) * saturate(1 - len * len / (R * R));
    }
    float ao = saturate(1 - 2.0 * occ / STEPS);
    ao = lerp(ao, 1.0, saturate((-P.z - 40) / 20));  // fade out far away, where it is only noise
    return float4(ao, ao, ao, 1);
}
