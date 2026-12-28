#ifndef HISTORY
#define HISTORY 0
#endif
#if HISTORY
RWByteAddressBuffer g_past : register(u5, space77);
#define SHARE_TOP 511
#define LOOK_TOP  127
#define SEEN_TOP  31
uint2  HairSize()                { return g_past.Load2(0); }
void   SetHairSize(uint2 full)   { g_past.Store2(0, full); }
uint2  HairTurn()                { return g_past.Load2(8); }
uint   HairSizeKey(uint2 full)   { return full.x | full.y << 16; }
void   NextHairTurn(uint2 full)  { g_past.Store2(8, uint2(HairSizeKey(full), HairTurn().y + 1)); }
uint   HairAt(uint2 q, uint2 full) { return 16 + (q.y * full.x + q.x) * 4; }
#define HAIR_SHARP(h) ((h) >> 23)
#define HAIR_SOFT(h)  (((h) >> 14) & SHARE_TOP)
#define HAIR_EDGE(h)  (((h) >> 12) & 3)
#define HAIR_LOOK(h)  (((h) >> 5) & LOOK_TOP)
#define HAIR_SEEN(h)  ((h) & SEEN_TOP)
#define HAIR_COVER(h) (HAIR_SHARP(h) + HAIR_SOFT(h))
#define HAIR_STAYS_SHARP(h) (HAIR_SHARP(h) == SHARE_TOP)
#define HAIR_WORD(sharp, soft, edge, look, seen) (((sharp) << 23) | ((soft) << 14) | ((edge) << 12) | ((look) << 5) | (seen))
float3 HairShares(uint h) { const float2 a = float2(HAIR_SHARP(h), HAIR_SOFT(h)) / float(SHARE_TOP); return float3(a, max(1.0 - a.x - a.y, 0.0)); }
#endif
#define FAR_STEPS 13
#define FAR_ZERO  1024
#define FAR_LAST  15360
float FarOfCodes(uint codes) { codes += FAR_ZERO; return -f16tof32(codes + (codes >= FAR_LAST)); }
bool  HasCodes(float a) { return a < 0.0 && a != -1.0; }
uint  CodeOfFar(float a, uint2 at)
{
    uint code = f32tof16(-a); code -= FAR_ZERO + (code > FAR_LAST);
    const uint k = (at.x & 1) + 2 * (at.y & 1); code = k & 2 ? code / (FAR_STEPS * FAR_STEPS) : code; return (k & 1 ? code / FAR_STEPS : code) % FAR_STEPS;
}
uint  FarCode(float open) { return 1 + uint(open * (FAR_STEPS - 2) + 0.5); }
float OpenOfCode(uint code) { return float(code - 1) / (FAR_STEPS - 2); }

Texture2D<float4>   f_real : register(t0, space0);
Texture2D<float4>   f_imag : register(t1, space0);
Texture2D<float2>   f_tile : register(t2, space0);
RWTexture2D<float4> f_out  : register(u0, space0);
float  HairCover(float cover) { return -cover; }
float4 CoverOf(float4 a)      { return max(a, 0.0); }
float4 HairCoverOf(float4 a)  { return max(-a, 0.0); }
static float4 Filled = 0.0;
static float  Pack = 0.0;

#if SMOOTH_BEHIND && FIELD
float Behind(float a) { return saturate(-a * BEHIND_UNIT); }
float Share(float a) { return a < 0.0 ? BEHIND_FEW * (1.0 - Behind(a)) : a; }
#else
float Share(float a) { return a; }
#endif

void Fill(uint2 px)
{
    const float2 texel = TEXEL;
    const float2 uv    = (float2(px) + 0.5) * texel;
#if SPREAD && !FIELD
    float4 fg = f_real.Load(int3(px, 0));
    const float reach = f_imag.Load(int3(px, 0)).a;
    [branch]
    if (reach > 0.0)
    {
        const float2 cell = FILL_CELL * reach / ((float)RINGS + 0.5) * texel;
        float4 fa = fg; float ws = 1.0;
        const uint rings = clamp((uint)ceil(reach * 0.107 - 0.5), FILL_RINGS, 8);
        uint ring = 1, slot = 0;
        [loop]
        for (uint i = 1; i < 1 + 3 * rings * (rings + 1); ++i)
        {
            const float r01 = (float)ring / ((float)rings + 0.5);
            const float ang = RingAngle(ring, slot);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            float s, c;
            sincos(ang, s, c);
            const float2 suv = saturate(uv + float2(c, s) * (r01 * ShapeScale(ang)) * Squash * cell);
            const float  w   = 1.0 - r01 * r01;
            fa += f_real.SampleLevel(g_smp, suv, 0.0) * w;
            ws += w;
        }
        fg = fa / ws;
    }
    if (Shares > 0.5 && IsHairLayer(f_imag.Load(int3(px, 0))) && reach > 0.0) fg.a = HairCover(fg.a);
    f_out[px] = fg;
    return;
#endif
    float3 col = f_real.SampleLevel(g_smp, uv, 0.0).rgb;
    float known = FILL ? 0.0 : max(f_imag.SampleLevel(g_smp, uv, 0.0).a, 1e-3);
#if FILL
#if FAR_OWN && FIELD
    const float tile = f_real.Load(int3(px, 0)).a;
#else
    const float tile = FieldCoc(f_tile.SampleLevel(g_smp, uv, 0.0));
#endif
    [branch]
    if (tile > 0.0)
    {
        const float  radius = min(tile * Strength, MaxRadius);
#if SOLID_DISC
        const float2 cell = FILL_CELL * radius / ((float)RINGS + 0.5) * texel;
        float  wsum = Share(f_imag.SampleLevel(g_smp, uv, 0.0).a);
        float3 acc  = col * wsum; float all = 1.0;
        uint ring = 1, slot = 0;
        [loop]
        for (uint i = 1; i < 1 + 3 * FILL_RINGS * (FILL_RINGS + 1); ++i)
        {
            const float r01 = (float)ring / ((float)FILL_RINGS + 0.5);
            const float ang = RingAngle(ring, slot);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            float s, c;
            sincos(ang, s, c);
            const float2 suv = saturate(uv + float2(c, s) * (r01 * ShapeScale(ang)) * Squash * cell);
            const float  w   = Share(f_imag.SampleLevel(g_smp, suv, 0.0).a) * (1.0 - r01 * r01);
            acc  += f_real.SampleLevel(g_smp, suv, 0.0).rgb * w;
            wsum += w; all += 1.0 - r01 * r01;
        }
        if (wsum > 1e-4) col = acc / wsum;
        known = wsum / all;
#else
        const float2 step   = 0.5 * radius * sqrt(PI / (float)SAMPLE_COUNT) * texel;
        float3 acc = 0.0; float wsum = 0.0;
        [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            const float w = (x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0);
            acc  += f_real.SampleLevel(g_smp, saturate(uv + float2(x, y) * step), 0.0).rgb * w;
            wsum += w;
        }
        col = acc / wsum;
#endif
    }
#if SMOOTH_BEHIND && FIELD
    const float behind = Behind(f_imag.Load(int3(px, 0)).a);
    [branch]
    if (behind > 0.0)
    {
        const float2 cell = FILL_CELL * (min(f_tile.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius) + 3.0) / 6.0 * texel;
        const float own = IsLone(f_imag.Load(int3(px, 0))) ? 1e-3 : 1.0; float3 acc = f_real.Load(int3(px, 0)).rgb * own; float ws = own;
        uint ring = 1, slot = 0;
        [loop]
        for (uint i = 1; i < 1 + 3 * BEHIND_RINGS * (BEHIND_RINGS + 1); ++i)
        {
            const float r01 = (float)ring / ((float)BEHIND_RINGS + 0.5);
            float s, c;
            sincos(RingAngle(ring, slot), s, c);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            const float2 suv = saturate(uv + float2(c, s) * r01 * cell);
            const float4 im = f_imag.SampleLevel(g_smp, suv, 0.0);
            const float  a = im.a, w = (1.0 - r01 * r01) * max(Behind(a), Share(a) / BEHIND_FEW) * max(1.0 - im.r, 1e-3);
            acc += f_real.SampleLevel(g_smp, suv, 0.0).rgb * w; ws += w;
        }
        col = lerp(col, acc / ws, behind);
    }
#endif
#endif
#if HISTORY && FIELD
    Filled = float4(col, known);
#else
    f_out[px] = float4(col, known);
#endif
}

[numthreads(16, 16, 1)]
void main_fill(uint3 tid : SV_DispatchThreadID)
{
    LookFromTexels(f_imag);
    RUN(Fill(tid.xy))
#if HISTORY && FIELD
    {
        uint2 half_, full = HairSize(); f_out.GetDimensions(half_.x, half_.y);
        if (all(tid.xy == 0)) NextHairTurn(full);
        if (all(full == half_ * 2))
        {
            uint codes = 0;
            [unroll] for (int k = 3; k >= 0; --k)
            {
                const uint2 q = tid.xy * 2 + uint2(k & 1, k >> 1);
                const uint   had = g_past.Load(HairAt(q, full)), edge = HAIR_EDGE(had);
                const float open = 1.0 - HairShares(had).x;
                codes = codes * FAR_STEPS + (edge < 1 ? HAIR_STAYS_SHARP(had) ? 1 : 0 : FarCode(HAIR_SEEN(had) ? smoothstep(0.2, 1.0, open) : open));
            }
            Pack = FarOfCodes(codes);
        }
    }
    if (Pack < 0.0) f_out[tid.xy] = float4(Filled.rgb, Pack);
    else f_out[tid.xy] = Filled;
#endif
}

