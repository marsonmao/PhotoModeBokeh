#ifndef PREP_SPLIT
#define PREP_SPLIT 1
#endif
#ifndef PREP_ERODE
#define PREP_ERODE (EDGE_FIX && !LENS_COC)
#endif

cbuffer SPC : register(b12, space0) { float4 g12[157]; };
SamplerState         p_pt     : register(s0, space0);
SamplerState         p_lin    : register(s1, space0);
Texture2D<float>     p_depth  : register(t0, space0);
Texture2D<float4>    p_colour : register(t1, space0);
RWTexture2D<float4>  p_near   : register(u0, space0);
RWTexture2D<float4>  p_far    : register(u1, space0);
RWTexture2D<float2>  p_coc    : register(u2, space0);

float2 NearFar(float z)
{
    float2 nf;
    [branch] if (OWN_LENS)
    {
        const float c = 1.0 - LENS_FOCUS / max(z, 0.02);
        nf = float2(-c - ZONE, (c - ZONE) / (1.0 - ZONE)) * LENS_BLUR;
    }
    else
    {
    const float F = 0.5 * (GAME_NEAR_LIMIT + GAME_FAR_LIMIT);
    const float n0 = F * (1.0 - FOCUS_SHARP), f0 = F * (1.0 + FOCUS_SHARP);
    const float lens = (z - f0) * 5.0 * GAME_FAR_SLOPE / max(z, 0.02);
    const float farC = lerp(lens, (z - f0) * GAME_FAR_SLOPE, saturate(F - 1.0));
    nf = float2((n0 - z) * GAME_NEAR_SLOPE, farC);
    }
    return clamp(nf, 0.0, float2(OWN_LENS ? max(MAX_COC, MaxRadius / max(Strength * COC_TEXELS, 1e-3)) : MAX_COC, MAX_COC));
}
float4 NearC4(float4 z) { return float4(NearFar(z.x).x, NearFar(z.y).x, NearFar(z.z).x, NearFar(z.w).x) * COC_TEXELS; }
float4 FarC4(float4 z)  { return float4(NearFar(z.x).y, NearFar(z.y).y, NearFar(z.z).y, NearFar(z.w).y) * COC_TEXELS; }

float3 FitGuide(float3 c) { return log2(max(c, 0.0) + 0.004); }
float FitWeight(float3 a, float3 b)
{
    const float3 d = a - b;
    const float  w = 1.0 / (dot(d, d) + 0.02);
    return w * w;
}

float4 ViewZ(float4 d)
{
    return 1.0 / max((d * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7);
}

#ifndef PART
#define PART 0
#endif
float4 Raise(float4 r, float4 g, float4 b)
{
    const float4 top = max(max(r, max(g, b)), 1.0);
    return min(1.0 + (Highlights - 1.0) * (1.0 - 1.0 / top), max(60000.0 / top, 1.0));
}
float3 Lit(float3 c) { return c * Raise(c.r, c.g, c.b).x; }
float3 Sum(float4 w, float4 r, float4 g, float4 b) { return float3(dot(w, r), dot(w, g), dot(w, b)); }
void PutLayers(uint2 px, float2 most, float4 front, float4 back)
{
    p_coc[px]  = most;
    p_near[px] = IsLookTexel(px) ? float4(LookTexel(px.x), -1.0) : front;
    p_far[px]  = IsLookTexel(px) ? float4(LookTexel(px.x), -1.0) : back;
}

float ZoneMove(float z)
{
    const float c = 1.0 - LENS_FOCUS / max(z, 0.02);
    return c > ZONE ? c - (c - ZONE) / (1.0 - ZONE) : c < -ZONE ? -ZONE : c;
}
#ifndef ZONE_RIM
#define ZONE_RIM 0
#endif
float NearZ(Texture2D<float> depth, float2 uv, float2 texel)
{
#if !ZONE_RIM
    return ViewZ(depth.SampleLevel(p_pt, uv, 0.0).xxxx).x;
#endif
    float z = 1e9;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        const float4 q = ViewZ(depth.GatherRed(p_pt, uv + float2((k & 1) ? 0.5 : -0.5, (k & 2) ? 0.5 : -0.5) * texel));
        z = min(z, min(min(q.x, q.y), min(q.z, q.w)));
    }
    return z;
}
float2 ZoneUv(Texture2D<float> depth, float2 uv)
{
#if LENS_COC
    float2 sz; depth.GetDimensions(sz.x, sz.y);
    const float len = length(SHIFT * sz);
    float2 o = uv;
    [branch] if (OWN_LENS && len * ZONE >= 0.1)
    {
    const int   n = clamp((int)ceil(len * ZONE * 2.0), 1, 40);
    const float dt = ZONE / n, tol = max(0.75, len * dt * 0.75);
    float bestZ = 1e9, best = 0.0, farC = -1e9, farOff = 1e9, far = 0.0;
    [loop] for (int i = -n; i <= n; ++i)
    {
        const float t = i * dt, z = NearZ(depth, uv + SHIFT * t, 1.0 / sz), m = ZoneMove(z);
        const float c = 1.0 - LENS_FOCUS / max(z, 0.02), off = abs(m - t);
        if (c > farC + 0.05 || (c > farC - 0.05 && off < farOff)) { farC = max(farC, c); farOff = off; far = t; }
        [branch] if (abs(m - t) * len <= tol && z < bestZ)
        {
            const float z2 = NearZ(depth, uv + SHIFT * m, 1.0 / sz);
            if (abs(LENS_FOCUS / max(z2, 0.02) - LENS_FOCUS / max(z, 0.02)) * len < 1.0) { bestZ = z; best = m; }
        }
    }
    o = uv + SHIFT * (bestZ < 1e8 ? best : far);
    }
    return o;
#else
    return uv;
#endif
}
float3 SampleCrisp(Texture2D<float4> tex, Texture2D<float> depth, float2 uv)
{
    float2 sz; tex.GetDimensions(sz.x, sz.y);
    const float2 p = uv * sz - 0.5, b = floor(p), f = p - b;
    const float2 w[4] = { f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f), f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f) };
    float3 s = 0.0, lo = 1e9, hi = 0.0;
    [unroll] for (int y = 0; y < 4; ++y) [unroll] for (int x = 0; x < 4; ++x)
    {
        const float3 c = tex.Load(int3(clamp(int2(b) + int2(x, y) - 1, 0, int2(sz) - 1), 0)).rgb;
        s += c * w[x].x * w[y].y;
        if (x > 0 && x < 3 && y > 0 && y < 3) { lo = min(lo, c); hi = max(hi, c); }
    }
    const float4 z = ViewZ(depth.GatherRed(p_pt, uv));
    const float zn = min(min(z.x, z.y), min(z.z, z.w)), zf = max(max(z.x, z.y), max(z.z, z.w));
    const bool edge = abs(LENS_FOCUS / max(zn, 0.02) - LENS_FOCUS / max(zf, 0.02)) * length(SHIFT * sz) > 1.5;
    return edge && !ZONE_RIM ? tex.SampleLevel(p_pt, uv, 0.0).rgb : clamp(s, lo, hi);
}

#ifdef ZONE_TEST
[numthreads(8, 8, 1)]
void main_zone(uint3 tid : SV_DispatchThreadID)
{
    float2 sz; p_colour.GetDimensions(sz.x, sz.y);
    p_far[tid.xy] = float4(SampleCrisp(p_colour, p_depth, ZoneUv(p_depth, (float2(tid.xy) + 0.5) / sz)), 1.0);
}
#endif

#ifndef LEAK_FULL
#define LEAK_FULL 0.25
#endif
float ViewZ1(float d) { return 1.0 / max((d * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7); }
float2 CompMask(float z, float wide = 0.0)
{
    const float2 nf = NearFar(z);
    const float nearC = nf.x, farC = nf.y;
    float2 m = float2(pow(abs(farC), 0.0625), pow(abs(nearC), 0.0625));
#if SOLID_DISC
    m = max(m, pow(saturate(float2(farC, nearC) / max(MAX_COC * LEAK_FULL, 1e-6)), 0.0625));
#endif
#if FAR_OWN
    m.x = smoothstep(lerp(0.4, 2.0, wide), lerp(1.5, 6.0, wide), farC * COC_TEXELS * Strength);
#endif
    return m;
}

float4 LumaGuide(float4 l) { return log2(1.0 + max(l, 0.0) * 4.0); }
float3 Guide(float3 c) { return log2(1.0 + max(c, 0.0) * 4.0); }

