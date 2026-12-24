// Project 6 AO preview: one rough AO, three choices of input, plus a self-check. Diagnostic only, no blur.
Texture1D<float4> IniParams : register(t120);
cbuffer Cam : register(b13) { float4 cam[64]; }     // rows 0-2 view matrix, 18/19 projection + jitter, 20.w near
Texture2D<float>  DBefore : register(t101);         // depth before the hair layer
Texture2D<float>  DAfter  : register(t102);         // depth after it
Texture2D<float4> Layer   : register(t103);         // layer normals (cleared to 128 grey)
Texture2D<float4> Solid   : register(t104);         // solid G-buffer detail normals, world space, n*0.5+0.5

static int Mode;
static float2 Size;

// fxc (the compiler the game uses) cannot pick between two textures with ?:
float depthAt(int2 p)
{
    float d = DAfter.Load(int3(p, 0));
    if (Mode == 3) d = DBefore.Load(int3(p, 0));
    return d;
}

float3 viewPos(int2 p, float d)
{
    float z = cam[20].w / d;                        // reverse-Z, infinite far
    float2 ndc = (float2(p) + 0.5) / Size * float2(2, -2) + float2(-1, 1);
    return float3((ndc.x + cam[18].z) * z / cam[18].x, (ndc.y + cam[19].z) * z / cam[19].y, -z);
}

float3 viewNormal(int2 p)
{
    float3 t = Solid.Load(int3(p, 0)).rgb;
    float3 l = Layer.Load(int3(p, 0)).rgb;
    bool merged = (Mode == 2 || Mode == 4);
    // use the layer's normal only where the layer drew AND it is what put this depth here
    if (merged && any(abs(l - 128.0 / 255.0) > 1.5 / 255.0) && DBefore.Load(int3(p, 0)) != DAfter.Load(int3(p, 0)))
        t = l;                                      // soft edges fade toward grey; normalising recovers direction
    float3 w = t * 2 - 1;
    float3 v = float3(dot(cam[0].xyz, w), dot(cam[1].xyz, w), dot(cam[2].xyz, w));
    return dot(v, v) > 1e-4 ? normalize(v) : float3(0, 0, 1);
}

// squares along the top: how many = which view
bool marker(float2 px)
{
    float2 q = px - float2(600, 70);
    return q.y >= 0 && q.y < 24 && q.x >= 0 && q.x < Mode * 40 && fmod(q.x, 40) < 24;
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    Mode = (int)(IniParams[1].x + 0.5);
    uint w, h;
    DAfter.GetDimensions(w, h);
    if (w == 0 || abs(cam[21].z + 1) > 0.01 || abs(cam[18].x) < 0.01)
        return float4(1, 0, 1, 1);                  // magenta = depth or camera not captured
    Size = float2(w, h);
    if (marker(pos.xy)) return float4(1, 1, 0, 1);
    int2 p = int2(min(uv * Size, Size - 1));
    float d = depthAt(p);
    if (d <= 0) return float4(1, 1, 1, 1);          // sky
    float3 P = viewPos(p, d);
    float3 N = viewNormal(p);
    // two-sided cards (grass, the inside of hair) store the far side's normal: turn it to face the camera
    if (dot(N, normalize(-P)) < -0.2) N = -N;

    if (Mode == 4)
    {
        // self-check: does the normal fit the depth? white = yes, red = no
        int2 ex = int2(1, 0), ey = int2(0, 1);
        float3 r = viewPos(p + ex, depthAt(p + ex)) - P, l = P - viewPos(p - ex, depthAt(p - ex));
        float3 b = viewPos(p + ey, depthAt(p + ey)) - P, t = P - viewPos(p - ey, depthAt(p - ey));
        float3 dx = abs(r.z) < abs(l.z) ? r : l;
        float3 dy = abs(b.z) < abs(t.z) ? b : t;
        float3 G = normalize(cross(dy, dx));
        float a = saturate(dot(G, N));
        return float4(1, a, a, 1);
    }

    const float R = 0.35;                            // world radius
    const int STEPS = 48;
    float rpx = clamp(R * cam[18].x / -P.z * 0.5 * Size.x, 4.0, 160.0);
    float spin = 6.2831853 * frac(52.9829189 * frac(dot(float2(p), float2(0.06711056, 0.00583715))));
    float occ = 0;
    [loop] for (int i = 0; i < STEPS; i++)
    {
        float k = (i + 0.5) / STEPS;
        float a = spin + i * 2.3999632;
        int2 q = clamp(p + int2(float2(cos(a), sin(a)) * sqrt(k) * rpx), int2(0, 0), int2(Size) - 1);
        float dq = depthAt(q);
        if (dq <= 0) continue;
        float3 v = viewPos(q, dq) - P;
        float len = max(length(v), 1e-5);
        occ += saturate(dot(v, N) / len - 0.08) * saturate(1 - len * len / (R * R));
    }
    float ao = saturate(1 - 3.0 * occ / STEPS);
    return float4(ao, ao, ao, 1);
}
