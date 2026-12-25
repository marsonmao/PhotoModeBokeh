#ifndef FIELD
#define FIELD 1
#endif
#ifndef SAMPLE_COUNT
#define SAMPLE_COUNT 128
#endif
#ifndef RADIUS_SCALE
#define RADIUS_SCALE 4.0
#endif
#ifndef MAX_RADIUS
#define MAX_RADIUS 80.0
#endif
#ifndef HL_THRESHOLD
#define HL_THRESHOLD 0.2
#endif
#ifndef HL_GAIN
#define HL_GAIN 8.0
#endif
#ifndef BLADES
#define BLADES 0
#endif
#ifndef BLADE_ROT
#define BLADE_ROT 0.0
#endif
#ifndef FILL
#define FILL 1
#endif
#ifndef EDGE_FIX
#define EDGE_FIX 1
#endif
#ifndef DEBUG_VIEW
#define DEBUG_VIEW 0
#endif
#ifndef EDGE_SOFT
#define EDGE_SOFT 0.5
#endif

#ifndef FAR_OWN
#define FAR_OWN EDGE_FIX
#endif
#ifndef BEHIND_OUT
#define BEHIND_OUT (FAR_OWN && LENS_COC)
#endif
#ifndef BOOST_CAP
#define BOOST_CAP 2.0
#endif
#ifndef LIGHT
#define LIGHT 0
#endif
#ifndef LIGHT_CAP
#define LIGHT_CAP 4.0
#endif
#ifndef SMALL_BLUR
#define SMALL_BLUR 1.25
#endif
#ifndef SOLID_DISC
#define SOLID_DISC FILL
#endif
#ifndef FILL_CELL
#define FILL_CELL 1.25
#endif
#define FILL_RINGS 4
#ifndef BEHIND_NEAR
#define BEHIND_NEAR 16.0
#endif
#ifndef BEHIND_CALM
#define BEHIND_CALM 8.0
#endif
#define SPREAD (SOLID_DISC && EDGE_FIX && DEBUG_VIEW == 0)

#ifndef CAT_EYE
#define CAT_EYE 0.0
#endif
#ifndef ANAMORPHIC
#define ANAMORPHIC 0.0
#endif
#ifndef DISC_EDGE
#define DISC_EDGE 0.0
#endif
#ifndef FRINGE
#define FRINGE 0.0
#endif
#ifndef POINTS
#define POINTS 25
#endif
#ifndef CELLS
#define CELLS 0
#endif
#ifndef GAP
#define GAP 0.5
#endif
#ifndef LOOK_EDGE
#define LOOK_EDGE 0.0
#endif
#ifndef FOCUS_SHARP
#define FOCUS_SHARP 0.2
#endif
#ifndef FOCUS_VIEW
#define FOCUS_VIEW 0
#endif

#if SAMPLE_COUNT >= 128
#define RINGS 6
#elif SAMPLE_COUNT >= 96
#define RINGS 5
#else
#define RINGS 4
#endif
#define RING_TAPS (1 + 3 * RINGS * (RINGS + 1))

#define GOLDEN_ANGLE 2.39996323
#define TWO_PI       6.28318531
#define PI           3.14159265

cbuffer COM : register(b6, space0)
{
    float4 g_c0;
    float4 g_c1;
    float4 g_c2;
    float2 g_c3;
    float4 g_look[4];
};

static float  Strength = RADIUS_SCALE, MaxRadius = MAX_RADIUS, HlGain = HL_GAIN, HlFrom = HL_THRESHOLD;
static int    Blades = BLADES;
static float  BladeRot = BLADE_ROT, Anamorphic = ANAMORPHIC, CatEye = CAT_EYE;
static float  DiscEdge = DISC_EDGE, Fringe = FRINGE, LookEdge = LOOK_EDGE, Gap = GAP;
static bool   FocusView = FOCUS_VIEW != 0;
static float  Frame = 0.0;
static float2 Squash = 1.0;
void LookFromPlugin()
{
    if (g_look[3].w == 1.0)
    {
        Strength = g_look[0].x; MaxRadius = g_look[0].y; HlGain = g_look[0].z; HlFrom = g_look[0].w;
        Blades = (int)g_look[1].x; BladeRot = g_look[1].y; Anamorphic = g_look[1].z; CatEye = g_look[1].w;
        DiscEdge = g_look[2].x; Fringe = g_look[2].y; LookEdge = g_look[2].z; Gap = g_look[2].w;
        FocusView = g_look[3].x > 0.5;
    }
    Frame = max(-g_c2.w - 1.0, 0.0);
    Squash = float2(1.0 - 0.5 * Anamorphic, 1.0);
}
bool Shaped() { return Blades >= 3 || Anamorphic != 0.0 || CatEye != 0.0 || DiscEdge != 0.0 || Fringe != 0.0 || LookEdge != 0.0; }
#define RUN(pass) [branch] if (Shaped()) pass; else { Blades = 0; Anamorphic = CatEye = DiscEdge = Fringe = LookEdge = 0.0; Squash = 1.0; pass; }
#define LOOK_TEXELS 5
#define LOOK_UNIT   1024.0
float3 LookTexel(uint i)
{
    const float3 v = i == 0 ? float3(Frame, Strength, MaxRadius) : i == 1 ? float3(HlGain, HlFrom, Blades) : i == 2 ? float3(BladeRot, Anamorphic, CatEye)
                   : i == 3 ? float3(DiscEdge, Fringe, LookEdge) : float3(Gap, 0.0, 1.0);
    return v / LOOK_UNIT;
}
bool IsLookTexel(uint2 px) { return px.y == 0 && px.x < LOOK_TEXELS; }
void LookFromTexels(Texture2D<float4> t)
{
    const float3 e = t.Load(int3(4, 0, 0)).rgb * LOOK_UNIT;
    Frame = t.Load(int3(0, 0, 0)).r * LOOK_UNIT;
    if (abs(e.z - 1.0) < 0.01)
    {
        const float3 a = t.Load(int3(0, 0, 0)).rgb * LOOK_UNIT, b = t.Load(int3(1, 0, 0)).rgb * LOOK_UNIT, c = t.Load(int3(2, 0, 0)).rgb * LOOK_UNIT, d = t.Load(int3(3, 0, 0)).rgb * LOOK_UNIT;
        Strength = a.y; MaxRadius = a.z; HlGain = b.x; HlFrom = b.y; Blades = (int)(b.z + 0.5);
        BladeRot = c.x; Anamorphic = c.y; CatEye = c.z; DiscEdge = d.x; Fringe = d.y; LookEdge = d.z;
        Gap = e.x;
    }
    Squash = float2(1.0 - 0.5 * Anamorphic, 1.0);
}

SamplerState g_smp : register(s11, space0);

float FieldCoc(float2 tile)
{
#if FIELD
    return tile.y;
#else
    return tile.x;
#endif
}

float Ign(uint2 p)
{
    return frac(52.9829189 * frac(dot(float2(p), float2(0.06711056, 0.00583715))));
}

float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

float OwnMask(float ownCoc)
{
#if EDGE_FIX
    return saturate(ownCoc / EDGE_SOFT);
#else
    return ownCoc < 0.0 ? 0.0 : 1.0;
#endif
}

float ShapeScale(float ang)
{
    float k = 1.0;
    [branch] if (Blades >= 3)
    {
        const float seg = TWO_PI / (float)max(Blades, 3);
        float a = ang - BladeRot;
        a = a - seg * floor(a / seg);
        k = cos(seg * 0.5) / cos(a - seg * 0.5);
    }
    return k;
}
float ShapeAt(float2 v)
{
    float k = 1.0;
    [branch] if (Blades >= 3) k = ShapeScale(atan2(-v.y, -v.x - 1e-6));
    return k;
}

float RingAngle(uint j, uint i) { return TWO_PI * ((float)i + ((j & 1) ? 0.5 : 0.0)) / (6.0 * (float)max(j, 1)) + 0.35 * (float)j; }

#if CELLS
static bool   s_cells = false;
static float2 s_point = 0.0;
#define LENS_ORDER(n) ((POINTS == 22 ? (n) * 3 + 5 : (n) * 7 + 6) % POINTS)
float2 LensPointAt(uint n)
{
    n = LENS_ORDER(n);
    const float l = sqrt(((float)n + 0.5) / POINTS), a = (float)n * GOLDEN_ANGLE;
    return -float2(cos(a), sin(a)) * (l * ShapeScale(a));
}
float Phi(float2 v)
{
    v /= max(ShapeAt(v), 1e-3);
    return saturate(1.0 - dot(v, v) / (Gap * Gap));
}
void CellFrame()
{
    const uint n1 = (uint)(Frame + 0.5);
    s_cells = n1 >= 1 && n1 <= POINTS;
    s_point = LensPointAt(max(n1, 1) - 1);
}
float2 CellPlace(float2 q, out float2 x)
{
    x = s_point + q * Gap * ShapeAt(q);
    return x / max(ShapeAt(x), 1e-3);
}
float CellProfile(float2 q, float2 uv, float tapR)
{
    float2 x; const float2 p = CellPlace(q, x);
    const float l = length(p), full = tapR / Gap;
    float w = saturate(1.0 - dot(q, q)) * saturate((1.0 - l) * full + 0.5);
    [branch] if (w > 0.0)
    {
        float sum = 0.0;
        [loop] for (uint m = 0; m < POINTS; ++m) sum += Phi(x - LensPointAt(m));
        w /= max(sum, 1e-3);
    }
    if (LookEdge < 0.0) w *= 1.0 + LookEdge * saturate(l * l);
    if (LookEdge > 0.0) w *= 1.0 + 3.0 * LookEdge * smoothstep(0.6, 0.9, l);
    if (CatEye > 0.0)
    {
        const float2 shift = (uv - 0.5) * float2(1.743, 0.981) * (1.1 * CatEye);
        w *= saturate((1.0 - length(p - shift)) * max(full * 0.5, 2.0) + 0.5);
    }
    return w;
}
#endif

float DiscProfile(float2 q, float2 uv, float tapR)
{
#if CELLS
    [branch] if (s_cells) return CellProfile(q, uv, tapR);
#endif
    float w = 1.0;
    const float l = length(q);
    if (DiscEdge < 0.0) w *= 1.0 + DiscEdge * saturate(l * l);
    if (DiscEdge > 0.0) w *= 1.0 + 3.0 * DiscEdge * smoothstep(0.6, 0.9, l);
    if (CatEye > 0.0)
    {
        const float2 shift = (uv - 0.5) * float2(1.743, 0.981) * (1.1 * CatEye);
        w *= saturate((1.0 - length(q - shift)) * max(tapR * 0.5, 2.0) + 0.5);
    }
    return w;
}
float DiscMean(float2 uv)
{
    float m = DiscEdge < 0.0 ? 1.0 + 0.5 * DiscEdge : 1.0 + 1.3 * DiscEdge;
    if (CatEye > 0.0)
    {
        const float k = min(length((uv - 0.5) * float2(1.743, 0.981)) * 1.1 * CatEye, 1.9);
        m *= (2.0 * acos(k * 0.5) - k * 0.5 * sqrt(4.0 - k * k)) / PI;
    }
    return m;
}
float3 FringeTint(float l) { return 1.0 + Fringe * 1.4 * (saturate(l) - 0.667) * float3(1.0, 0.0, -1.0); }
float3 FringeTint2(float2 q)
{
#if CELLS
    if (Fringe > 0.0 && s_cells) { float2 x; return FringeTint(length(CellPlace(q, x))); }
#endif
    return FringeTint(length(q));
}

Texture2D<float4>   g_colorCoc : register(t0, space0);
Texture2D<float2>   g_tileCoc  : register(t1, space0);
RWTexture2D<float4> g_outReal  : register(u0, space0);
RWTexture2D<float4> g_outImag  : register(u1, space0);
void PutImag(uint2 px, float4 v)
{
    if (IsLookTexel(px)) v.rgb = LookTexel(px.x);
    g_outImag[px] = v;
}

void GatherNearSpread(uint2 px)
{
    const float2 texel  = g_c0.xy;
    const float2 uv     = (float2(px) + 0.5) * texel;
    const float4 centre = g_colorCoc.Load(int3(px, 0));
    const float  tileR  = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);

    float R = tileR;
    {
        uint ring = 1, slot = 0;
        [loop]
        for (uint i = 1; i < 61; ++i)
        {
            const float dist = (float)ring / 4.5 * MaxRadius;
            float s, c;
            sincos(RingAngle(ring, slot), s, c);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            const float r = min(g_tileCoc.SampleLevel(g_smp, saturate(uv + float2(c, s) * dist * texel), 0.0).x * Strength, MaxRadius);
            if (r + MaxRadius / 4.5 >= dist) R = max(R, r);
        }
    }
    [branch]
    if (R < 0.5)
    {
        g_outReal[px] = float4(0.0, 0.0, 0.0, 0.0);
        PutImag(px, float4(centre.rgb, 0.0));
        return;
    }

    float2 layerSize;
    g_colorCoc.GetDimensions(layerSize.x, layerSize.y);
    float3 fg = 0.0, bg = 0.0;
    float  fw = 0.0, bw = 0.0, cov = 0.0, mean = 0.0;
    uint ring = 0, slot = 0;
    [loop]
    for (uint i = 0; i < RING_TAPS; ++i)
    {
        const float r01 = (float)ring / ((float)RINGS + 0.5);
        const float ang = ring > 0 ? RingAngle(ring, slot) : 0.0;
        if (++slot >= 6 * ring) { slot = 0; ++ring; }
        float s, c;
        sincos(ang, s, c);
        const float  dist = r01 * R;
        const float2 suv  = saturate(uv + float2(c, s) * Squash * (dist * ShapeScale(ang)) * texel);
        const float4 tap  = g_colorCoc.Load(int3(min(int2(suv * layerSize), int2(layerSize) - 1), 0));
        const float  tapR = clamp(tap.a * Strength, 1.0, MaxRadius);
#if CELLS
        mean += DiscProfile(float2(c, s) * r01, uv, R);
#endif
        const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * min(R * R / ((float)RING_TAPS * tapR * tapR), 1.0)
                          * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);
        const float  hw   = w * (1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0));
        fg += tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * hw; fw += hw; cov += w;
        const float  b    = g_tileCoc.SampleLevel(g_smp, suv, 0.0).x > 0.0 ? 0.0 : 1.0 - 0.8 * r01;
        bg += tap.rgb * b; bw += b;
    }
#if CELLS
    cov = saturate(cov / (s_cells ? max(mean / (float)RING_TAPS, 1e-3) : DiscMean(uv)));
#else
    cov = saturate(cov / DiscMean(uv));
#endif
    fg  = fw > 1e-6 ? fg / fw : centre.rgb;
    bg  = bw > 1e-3 ? bg / bw : fg;
    bg  = lerp(centre.rgb, bg, saturate((tileR - 2.0) / 4.0));
    g_outReal[px] = float4(fg * cov, cov);
    PutImag(px, float4(bg, R));
}

void Gather(uint2 px)
{
#if CELLS
    CellFrame();
#endif
#if SPREAD && !FIELD
    GatherNearSpread(px);
#else
    const float2 texel = g_c0.xy;
    const float2 uv    = (float2(px) + 0.5) * texel;
    float        tile   = FieldCoc(g_tileCoc.SampleLevel(g_smp, uv, 0.0));
    const float4 centre = g_colorCoc.SampleLevel(g_smp, uv, 0.0);
#if DEBUG_VIEW
    {
        if (DEBUG_VIEW == 3) { g_outReal[px] = float4(centre.rgb, tile); PutImag(px, float4(0.0, 0.0, 0.0, tile)); return; }
        const float v = DEBUG_VIEW == 1 ? centre.a : tile;
        g_outReal[px] = float4(saturate(v * 0.05), 0.0, 1.0, tile);
        PutImag(px, float4(0.0, 0.0, 0.0, tile));
        return;
    }
#endif

#if SPREAD && FIELD
    float3 bCol = 0.0, fCol = 0.0; float bW = 0.0, fW = 0.0, fCoc = 0.0;
    const float nearR = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);
    [branch]
    if (nearR > 0.5 && !(centre.a > 0.0))
    {
        float2 ls; g_colorCoc.GetDimensions(ls.x, ls.y);
        uint ring = 1, slot = 0;
        float first = -1.0;
        [loop]
        for (uint i = 1; i < 127; ++i)
        {
            const float r01 = (float)ring / 6.0;
            float s, c;
            sincos(RingAngle(ring, slot), s, c);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            const float2 suv = saturate(uv + float2(c, s) * (r01 * (nearR + 3.0)) * texel);
            if (g_tileCoc.SampleLevel(g_smp, suv, 0.0).x > 0.0) continue;
            const float4 tap = g_colorCoc.Load(int3(min(int2(suv * ls), int2(ls) - 1), 0));
            if (tap.a < 0.0) continue;
            if (first < 0.0) first = r01;
            const float  w   = exp2(-BEHIND_NEAR * (r01 - first));
            if (tap.a > 0.0) { fCol += tap.rgb * w; fCoc += tap.a * w; fW += w; } else { bCol += tap.rgb * (w / (1.0 + BEHIND_CALM * Luma(tap.rgb))); bW += w; }
        }
        if (fW > 0.0) tile = max(tile, fCoc / fW);
    }
    const float hidden = bW + fW;
    if (bW > 0.0) bCol *= 1.0 / max(1.0 - BEHIND_CALM * Luma(bCol) / bW, 0.02);
#endif
    [branch]
    if (!(tile > 0.0))
    {
#if SPREAD && FIELD
        if (bW > 0.0) { g_outReal[px] = float4(bCol / bW, 0.0); PutImag(px, 0.0); return; }
#endif
        g_outReal[px] = float4(centre.rgb, 0.0);
        PutImag(px, float4(centre.rgb, 0.0));
        return;
    }

#if FAR_OWN && FIELD
    const float radius = min((centre.a > 0.0 ? centre.a : tile) * Strength, MaxRadius);
#else
    const float radius = min(tile * Strength, MaxRadius);
#endif
    const float rot = Ign(px) * TWO_PI;

    float2 layerSize;
    g_colorCoc.GetDimensions(layerSize.x, layerSize.y);
    float  wc   = (1.0 + HlGain * max(Luma(centre.rgb) - HlFrom, 0.0)) * OwnMask(centre.a);
    float3 acc  = centre.rgb * wc;
    float  wsum = wc;
#if LENS_COC
    wsum = OwnMask(centre.a); acc = centre.rgb * wsum;
    float  bFull = wc - wsum, bSoft = bFull, wFlat = wsum;
#if CELLS
    {
        const float k = DiscProfile(float2(0.0, 0.0), uv, radius);
        wsum *= k; acc *= k; bSoft *= k;
    }
#endif
#if LIGHT && FIELD
    bSoft *= HlGain * max(min(Luma(centre.rgb), LIGHT_CAP) - HlFrom, 0.0) / max(HlGain * max(Luma(centre.rgb) - HlFrom, 0.0), 1e-4);
    float3 bAcc = centre.rgb * bSoft;
#else
    float3 bAcc = centre.rgb * min(1.0, BOOST_CAP / max(Luma(centre.rgb), 1e-4)) * bSoft;
#endif
#endif

#if SOLID_DISC
    uint ring = 1, slot = 0;
    [loop]
    for (uint i = 1; i < RING_TAPS; ++i)
    {
        const float r01 = (float)ring / ((float)RINGS + 0.5);
        const float ang = RingAngle(ring, slot);
        if (++slot == 6 * ring) { slot = 0; ++ring; }
#else
    [loop]
    for (uint i = 0; i < SAMPLE_COUNT; ++i)
    {
        const float r01 = sqrt(((float)i + 0.5) / (float)SAMPLE_COUNT);
        const float ang = (float)i * GOLDEN_ANGLE + rot;
#endif
        float s, c;
        sincos(ang, s, c);
        const float  dist = r01 * radius;
        const float2 suv  = saturate(uv + float2(c, s) * Squash * (dist * ShapeScale(ang)) * texel);

#if EDGE_FIX
        const float4 tap    = g_colorCoc.Load(int3(min(int2(suv * layerSize), int2(layerSize) - 1), 0));
#else
        const float4 tap    = g_colorCoc.SampleLevel(g_smp, suv, 0.0);
#endif
#if FAR_OWN && FIELD
        const float  tapR   = min(tap.a * Strength, MaxRadius);
#else
        const float  tapR   = min(FieldCoc(g_tileCoc.SampleLevel(g_smp, suv, 0.0)) * Strength, MaxRadius);
#endif
        float        cover  = saturate(tapR - dist + 1.0);
#if BEHIND_OUT && FIELD
        if (centre.a > 0.0) cover *= 1.0 - saturate((tap.a - centre.a) * Strength - 1.0) * smoothstep(1.3, 2.0, tap.a / centre.a);
#endif
#if LIGHT && FIELD
        const float  hw     = 1.0 + HlGain * max(min(Luma(tap.rgb), LIGHT_CAP) - HlFrom, 0.0);
#else
        const float  hw     = 1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0);
#endif
        const float  q      = dist / max(tapR, 1.0);
#if LENS_COC
        const float  flat   = cover * OwnMask(tap.a), w = flat * DiscProfile(float2(c, s) * -q, uv, tapR), e = hw - 1.0;
#if LIGHT && FIELD
        bAcc += tap.rgb * FringeTint2(float2(c, s) * -q) * (w * e);
#else
        bAcc += tap.rgb * FringeTint2(float2(c, s) * -q) * (min(1.0, BOOST_CAP / max(Luma(tap.rgb), 1e-4)) * w * e);
#endif
        bSoft += w * e; bFull += flat * e; wFlat += flat;
#else
        const float  w      = cover * hw * OwnMask(tap.a) * DiscProfile(float2(c, s) * -q, uv, tapR);
#endif
        acc  += tap.rgb * FringeTint2(float2(c, s) * -q) * w;
        wsum += w;
    }

#if LENS_COC
#if SPREAD && FIELD
    const float3 none = fW > 0.0 ? fCol / fW : centre.rgb;
#else
    const float3 none = centre.rgb;
#endif
    const float3 plain = wsum > 1e-3 ? acc / wsum : none;
#if LIGHT && FIELD
    float3 outc = wsum > 1e-3 ? (acc + bAcc) / (wsum + bSoft) : none;
    wsum = wFlat * (1.0 + bSoft / max(wsum, 1e-3));
#else
#if CELLS
    if (s_cells) { const float k = wFlat / max(wsum, 1e-3); acc *= k; bAcc *= k; bSoft *= k; wsum = wFlat; }
#endif
    float3 outc  = max(plain, (acc + bAcc + max(bFull - bSoft, 0.0) * plain) / max(wsum + bFull, 1e-3));
    wsum = wFlat;
#endif
#else
#if SPREAD && FIELD
    float3 outc = wsum > 1e-3 ? acc / wsum : fW > 0.0 ? fCol / fW : centre.rgb;
#else
    const float3 outc = wsum > 1e-3 ? acc / wsum : centre.rgb;
#endif
#endif
#if SPREAD && FIELD
    if (bW > 0.0) { outc = (outc * fW + bCol) / hidden; wsum *= fW / hidden; }
#endif
#if FAR_OWN && FIELD
    g_outReal[px] = float4(outc, radius / max(Strength, 1e-4));
#else
    g_outReal[px] = float4(outc, tile);
#endif
#if SOLID_DISC
    PutImag(px, float4(0.0, 0.0, 0.0, wsum / (float)RING_TAPS));
#else
    PutImag(px, float4(0.0, 0.0, 0.0, tile));
#endif
#endif
}

[numthreads(16, 16, 1)]
void main_gather(uint3 tid : SV_DispatchThreadID)
{
    LookFromTexels(g_colorCoc);
    RUN(Gather(tid.xy))
}

#ifndef HISTORY
#define HISTORY 0
#endif
#if HISTORY
RWByteAddressBuffer g_past : register(u5, space77);
#endif
#define PAST_HEAD 16
#define MASK_STEPS 12
#define HAIR (EDGE_FIX && !LENS_COC)

Texture2D<float4>   f_real : register(t0, space0);
Texture2D<float4>   f_imag : register(t1, space0);
Texture2D<float2>   f_tile : register(t2, space0);
RWTexture2D<float4> f_out  : register(u0, space0);
static float4 Filled = 0.0;
static float  Pack = 0.0;

void Fill(uint2 px)
{
    const float2 texel = g_c0.xy;
    const float2 uv    = (float2(px) + 0.5) * texel;
#if SPREAD && !FIELD
    float4 fg = f_real.Load(int3(px, 0));
    const float reach = f_imag.Load(int3(px, 0)).a;
    [branch]
    if (reach > 0.0)
    {
        const float2 cell = FILL_CELL * reach / ((float)RINGS + 0.5) * texel;
        float4 fa = fg; float ws = 1.0;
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
            const float  w   = 1.0 - r01 * r01;
            fa += f_real.SampleLevel(g_smp, suv, 0.0) * w;
            ws += w;
        }
        fg = fa / ws;
    }
    f_out[px] = fg;
    return;
#endif
    float3 col = f_real.SampleLevel(g_smp, uv, 0.0).rgb;
    float known = 0.0;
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
        float  wsum = f_imag.SampleLevel(g_smp, uv, 0.0).a;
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
            const float  w   = f_imag.SampleLevel(g_smp, suv, 0.0).a * (1.0 - r01 * r01);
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
        uint2 half_, full = g_past.Load2(0); f_out.GetDimensions(half_.x, half_.y);
        if (all(tid.xy == 0)) g_past.Store2(8, uint2(full.x | full.y << 16, g_past.Load(12) + 1));
        if (all(full == half_ * 2))
        {
            uint code = 0;
            [unroll] for (int k = 3; k >= 0; --k)
            {
                const uint2 q = tid.xy * 2 + uint2(k & 1, k >> 1);
                const uint  had = g_past.Load(PAST_HEAD + (q.y * full.x + q.x) * 4), step = (had >> 13) & 63;
                const float raw = float(had >> 19) / 8191.0;
                code = code * (MASK_STEPS + 1) + (step < 3 ? 0 : 1 + uint(((had & 31) ? lerp(raw, smoothstep(0.2, 1.0, raw), step / 63.0) : raw) * (MASK_STEPS - 1) + 0.5));
            }
            code += 1024;
            Pack = -f16tof32(code + (code >= 15360));
        }
    }
    if (Pack < 0.0) f_out[tid.xy] = float4(Filled.rgb, Pack);
    else f_out[tid.xy] = Filled;
#endif
}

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

#define OWN_LENS (g_c2.w < 0.0)
#define ZONE     g_c2.z
float2 NearFar(float z)
{
    float2 nf;
    [branch] if (OWN_LENS)
    {
        const float c = 1.0 - g_c1.y / max(z, 0.02);
        nf = float2(-c - ZONE, (c - ZONE) / (1.0 - ZONE)) * g_c1.z;
    }
    else
    {
    const float F = 0.5 * (g_c1.y + g_c1.w);
    const float n0 = F * (1.0 - FOCUS_SHARP), f0 = F * (1.0 + FOCUS_SHARP);
    const float lens = (z - f0) * 5.0 * g_c1.z / max(z, 0.02);
    const float farC = lerp(lens, (z - f0) * g_c1.z, saturate(F - 1.0));
    nf = float2((n0 - z) * g_c1.x, farC);
    }
    return clamp(nf, 0.0, float2(OWN_LENS ? max(g_c2.x, MaxRadius / max(Strength * g_c2.y, 1e-3)) : g_c2.x, g_c2.x));
}
float4 NearC4(float4 z) { return float4(NearFar(z.x).x, NearFar(z.y).x, NearFar(z.z).x, NearFar(z.w).x) * g_c2.y; }
float4 FarC4(float4 z)  { return float4(NearFar(z.x).y, NearFar(z.y).y, NearFar(z.z).y, NearFar(z.w).y) * g_c2.y; }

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
#define SHIFT float2(g_c1.x, g_c1.w)
float ZoneMove(float z)
{
    const float c = 1.0 - g_c1.y / max(z, 0.02);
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
        const float c = 1.0 - g_c1.y / max(z, 0.02), off = abs(m - t);
        if (c > farC + 0.05 || (c > farC - 0.05 && off < farOff)) { farC = max(farC, c); farOff = off; far = t; }
        [branch] if (abs(m - t) * len <= tol && z < bestZ)
        {
            const float z2 = NearZ(depth, uv + SHIFT * m, 1.0 / sz);
            if (abs(g_c1.y / max(z2, 0.02) - g_c1.y / max(z, 0.02)) * len < 1.0) { bestZ = z; best = m; }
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
    const bool edge = abs(g_c1.y / max(zn, 0.02) - g_c1.y / max(zf, 0.02)) * length(SHIFT * sz) > 1.5;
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
    m = max(m, pow(saturate(float2(farC, nearC) / max(g_c2.x * LEAK_FULL, 1e-6)), 0.0625));
#endif
#if FAR_OWN
    m.x = smoothstep(lerp(0.4, 2.0, wide), lerp(1.5, 6.0, wide), farC * g_c2.y * Strength);
#endif
    return m;
}

float3 Guide(float3 c) { return log2(1.0 + max(c, 0.0) * 4.0); }

struct Hair { float2 m; float2 range; float step; };
Hair HairMask(Texture2D<float> depth, Texture2D<float4> colour, float2 uv, float2 dsz, float3 scene, bool past)
{
    const float2 p = uv * dsz - 0.5, b = floor(p), f = p - b;
    float4 za[4]; float farMax = 0.0, farMin = 1e6;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        za[k] = ViewZ(depth.GatherRed(p_pt, (b + float2((k & 1) ? 2.0 : 0.0, (k & 2) ? 2.0 : 0.0)) / dsz));
        const float4 fc = FarC4(za[k]); farMax = max(farMax, max(max(fc.x, fc.y), max(fc.z, fc.w))); farMin = min(farMin, min(min(fc.x, fc.y), min(fc.z, fc.w)));
    }
    float2 mt[16], flat = 0.0; float sp[16], all = 0.0; Hair h; h.range = float2(1.0, 0.0); h.step = 0.0;
    [unroll] for (int i = 0; i < 16; ++i)
    {
        const int x = i & 3, y = i >> 2, q = (x >> 1) + (y & 2); const float4 g = za[q];
        const float z = (y & 1) ? ((x & 1) ? g.y : g.x) : ((x & 1) ? g.z : g.w);
        mt[i] = CompMask(z, smoothstep(2.0, 4.0, farMax / max(NearFar(z).y * g_c2.y, 1e-4)));
        const float2 d = abs(float2(x - 1, y - 1) - f);
        sp[i] = saturate(1.0 - d.x * 0.5) * saturate(1.0 - d.y * 0.5);
        flat += sp[i] * mt[i]; all += sp[i]; h.range = float2(min(h.range.x, mt[i].x), max(h.range.y, mt[i].x));
    }
    h.m = flat / all;
    [branch] if (h.range.y - h.range.x > 0.01)
    {
        const float3 gc = Guide(scene), fc = FitGuide(scene);
        float2 soft = 0.0, acc = 0.0, share = 0.0; float ss = 0.0, ws = 0.0;
        [unroll] for (int i = 0; i < 16; ++i)
        {
            const float2 t = clamp(b + float2(i & 3, i >> 2) - 1.0, 0.0, dsz - 1.0);
            const float3 c = colour.SampleLevel(p_lin, (t + 0.5) / dsz, 0.0).rgb, dg = Guide(c) - gc;
            const float  j = sp[i] * exp(-dot(dg, dg) / 0.245), w = (sp[i] + 0.1) * FitWeight(FitGuide(c), fc);
            soft += j * mt[i]; ss += j; acc += w * float2(mt[i].x, 1.0); share += (sp[i] + 0.1) * float2(mt[i].x, 1.0);
        }
        if (ss > 1e-4) h.m = soft / ss;
#if HAIR
        h.step = smoothstep(0.3, 0.8, h.range.y - h.range.x) * smoothstep(2.0, 5.0, (farMax - farMin) * Strength);
        [branch] if (h.step > 0.0)
        {
            float2 cover = 0.0;
            [unroll] for (int gy = -1; gy <= 1; ++gy)
            [unroll] for (int gx = -1; gx <= 1; ++gx)
            {
                const float2 c = b + 1.0 + 2.0 * float2(gx, gy);
                const float4 q = saturate(FarC4(ViewZ(depth.GatherRed(p_pt, c / dsz))) * Strength - 0.5);
                const float4 dx = abs(c.x + float4(-1.0, 0.0, 0.0, -1.0) - p.x), dy = abs(c.y + float4(0.0, 0.0, -1.0, -1.0) - p.y);
                const float4 k = saturate(1.0 - dx / 3.0) * saturate(1.0 - dy / 3.0);
                cover += float2(dot(k, q), dot(k, 1.0));
            }
            const float  part = cover.x / cover.y;
            const float2 mean = float2(acc.x, acc.y - acc.x) / max(float2(share.x, share.y - share.x), 1e-3);
            const float  side = sqrt(max(mean.y, 1e-6) / max(mean.x, 1e-6));
            const float cls = lerp(h.range.x, h.range.y, smoothstep(past ? 0.0 : 0.25, past ? 1.0 : 0.95, part / max(part + (1.0 - part) * side, 1e-6)));
            h.m.x = lerp(h.m.x, past ? cls : min(cls, h.m.x), h.step);
        }
#endif
    }
    return h;
}

#if HISTORY
#define PAST_YOUNG 8
#define PAST_TURNS 5
groupshared uint gs_moved, gs_young;
uint  PastLook(float3 c) { return (uint)clamp(log2(dot(max(c, 0.0), float3(0.2126, 0.7152, 0.0722)) + 0.004) * 16.0 + 128.0, 0.0, 255.0); }
void HairHistory(uint2 tid, uint2 group, uint index)
{
    uint2 half_, full, dsz; p_far.GetDimensions(half_.x, half_.y); p_colour.GetDimensions(full.x, full.y); p_depth.GetDimensions(dsz.x, dsz.y);
    const bool fits = g_look[3].w == 1.0 && all(full == half_ * 2) && float(full.x) * float(full.y) <= g_look[3].z && all(g_c3.xy == 1.0) && dsz.x < full.x * 0.9 && all(tid < half_);
    if (all(tid == 0)) g_past.Store2(0, fits ? full : 0);
    if (index == 0) gs_moved = gs_young = 0;
    GroupMemoryBarrierWithGroupSync();
    uint had[4], look[4]; float3 scene[4]; uint moved = 0, young = 0; int k;
    [branch] if (fits)
    {
        [unroll] for (k = 0; k < 4; ++k)
        {
            const uint2 q = tid * 2 + uint2(k & 1, k >> 1);
            scene[k] = p_colour.Load(int3(q, 0)).rgb; look[k] = PastLook(scene[k]); had[k] = g_past.Load(PAST_HEAD + (q.y * full.x + q.x) * 4);
            if (abs(int(look[k]) - int((had[k] >> 5) & 255)) > 8) ++moved;
            if ((had[k] & 31) < PAST_YOUNG) young = 1;
        }
        if (moved) InterlockedAdd(gs_moved, moved);
        if (moved + young) InterlockedOr(gs_young, 1);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 was = g_past.Load2(8);
    const bool  still = g_look[3].y > 0.0 && was.x == (full.x | full.y << 16) && gs_moved < 20;
    [branch] if (fits && !(still && gs_young == 0 && (group.x + 2 * group.y + was.y) % PAST_TURNS != 0))
    {
        const float2 centre = (float2(tid) + 0.5) / float2(half_), lo = floor(centre * dsz - 0.5 - 0.5 * float2(dsz) / float2(full)) - 1.0;
        float farMax = 0.0, farMin = 1e6;
        [unroll] for (k = 0; k < 9; ++k)
        {
            const float4 c = FarC4(ViewZ(p_depth.GatherRed(p_pt, (lo + 1.0 + 2.0 * float2(k % 3, k / 3)) / dsz)));
            farMax = max(farMax, max(max(c.x, c.y), max(c.z, c.w))); farMin = min(farMin, min(min(c.x, c.y), min(c.z, c.w)));
        }
        const bool edge = (farMax - farMin) * Strength > 2.0;
        Hair flat; flat.m = CompMask(ViewZ1(p_depth.SampleLevel(p_pt, centre, 0.0))); flat.range = flat.m.x; flat.step = 0.0;
        [loop] for (k = 0; k < 4; ++k)
        {
            const uint2 q = tid * 2 + uint2(k & 1, k >> 1);
            const bool  same = still && abs(int(look[k]) - int((had[k] >> 5) & 255)) <= 8;
            Hair h = flat;
            [branch] if (edge) h = HairMask(p_depth, p_colour, (float2(q) + 0.5) / float2(full), float2(dsz), scene[k], same);
            const float seen = same ? min(float(had[k] & 31) + 1.0, 31.0) : 0.0, keep = seen / (seen + 1.0), old = float(had[k] >> 19) / 8191.0;
            const float m = lerp(h.m.x, lerp(old, clamp(old, h.range.x, h.range.y), 0.05), keep);
            const float step = max(h.step, float((had[k] >> 13) & 63) / 63.0 * keep);
            g_past.Store(PAST_HEAD + (q.y * full.x + q.x) * 4, (uint(saturate(m) * 8191.0 + 0.5) << 19) | (uint(step * 63.0 + 0.5) << 13) | (look[k] << 5) | uint(seen));
        }
    }
}
#endif

[numthreads(16, 16, 1)]
void main_prep(uint3 tid : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    LookFromPlugin();
#if HISTORY
    HairHistory(tid.xy, group.xy, index);
#endif
    const float2 st = g_c0.xy / g_c3.xy;
    float2 p = float2(tid.xy);
#if LENS_COC
    {
        const float2 u0 = (p + 0.5) * st;
        float2 csz; p_colour.GetDimensions(csz.x, csz.y);
        p += round((ZoneUv(p_depth, u0) - u0) * csz) / csz / st;
    }
#endif
    const float2 uv = (p + 0.5) * st;

    const float3 tent = 0.2 * (p_colour.SampleLevel(p_lin, uv, 0).rgb
                            + p_colour.SampleLevel(p_lin, (p + 1.0) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, float2(p.x, p.y + 1.0) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, float2(p.x + 1.0, p.y) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, p * st, 0).rgb);

    const float4 z     = ViewZ(p_depth.GatherRed(p_pt, uv));
    const float4 nearC = NearC4(z);
    const float4 farC  = FarC4(z);

#if PREP_SPLIT
    const float4 r = p_colour.GatherRed(p_pt, uv), g = p_colour.GatherGreen(p_pt, uv), b = p_colour.GatherBlue(p_pt, uv);
    float4 wf = saturate(farC / EDGE_SOFT);
#if FAR_OWN
    {
        const float4 f4 = wf > 0.0 ? farC : 1e6;
        const float  lo = min(min(f4.x, f4.y), min(f4.z, f4.w));
        wf *= 1.0 - smoothstep(1.0, 3.0, lo * Strength) * saturate((farC - lo) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, lo / max(farC, 1e-4)));
    }
#endif
    const float4 wn = saturate(nearC / EDGE_SOFT);
    const float  sf = dot(wf, 1.0), sn = dot(wn, 1.0);

    float3 farCol = tent, nearCol = tent;
    float  farA = 0.0, nearA = 0.0;
    if (sf > 1e-4)
    {
        farA = dot(wf, farC) / sf;
        farCol = float3(dot(wf, r), dot(wf, g), dot(wf, b)) / sf;
#if PREP_ERODE
        {
            float2 dsz; p_depth.GetDimensions(dsz.x, dsz.y);
            const float2 o = 1.0 / dsz;
            float4 m = wf;
            float  nearest = farA;
            [unroll] for (int k = 0; k < 4; ++k)
            {
                const float2 d = float2((k & 1) ? 1.0 : -1.0, (k & 2) ? 1.0 : -1.0);
                const float4 zk = ViewZ(p_depth.GatherRed(p_pt, uv + d * o));
                const float4 ck = FarC4(zk);
                m = min(m, saturate(ck / EDGE_SOFT));
                nearest = min(nearest, min(min(ck.x, ck.y), min(ck.z, ck.w)));
            }
            const float own = farA;
            const float open = min(min(m.x, m.y), min(m.z, m.w));
            float sure = 0.0;
            float2 fsz; p_colour.GetDimensions(fsz.x, fsz.y);
            [branch] if (dsz.x < fsz.x * 0.9 && open < 1.0)
            {
                const float3 gc = FitGuide(farCol);
                const float2 b = floor(uv * dsz - 0.5);
                float2 acc = 0.0;
                [unroll] for (int y = -1; y <= 2; ++y)
                [unroll] for (int x = -1; x <= 2; ++x)
                {
                    const float2 q = (b + float2(x, y) + 0.5) * o;
                    const float  w = FitWeight(FitGuide(p_colour.SampleLevel(p_lin, q, 0).rgb), gc);
                    acc += w * float2(saturate(FarC4(ViewZ(p_depth.SampleLevel(p_pt, q, 0).xxxx)).x / EDGE_SOFT), 1.0);
                }
                sure = smoothstep(0.6, 0.9, acc.x / acc.y) * smoothstep(2.0, 5.0, (own - nearest) * Strength);
            }
            farA *= open;
#if FAR_OWN
            {
                const float e = saturate((own - nearest) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, nearest / max(own, 1e-4)));
                float2 csz; p_colour.GetDimensions(csz.x, csz.y);
                const float p = dsz.x > csz.x * 0.9 ? smoothstep(1.0, 3.0, nearest * Strength) : 0.0;
                farA = lerp(farA * (1.0 - e), lerp(own, nearest, e), p);
            }
#endif
            farA = max(farA, own * sure);
        }
#endif
    }
    if (sn > 1e-4)
    {
        nearA = max(max(nearC.x, nearC.y), max(nearC.z, nearC.w));
        nearCol = float3(dot(wn, r), dot(wn, g), dot(wn, b)) / sn;
    }
    float nearMax = max(max(nearC.x, nearC.y), max(nearC.z, nearC.w));
#if SPREAD
    if (sn <= 1e-4) nearCol = float3(dot(r, 0.25), dot(g, 0.25), dot(b, 0.25));
    {
        float2 dsz; p_depth.GetDimensions(dsz.x, dsz.y);
        [unroll] for (int k = 0; k < 4; ++k)
        {
            const float2 d = float2((k & 1) ? 1.0 : -1.0, (k & 2) ? 1.0 : -1.0) / dsz;
            const float4 n = NearC4(ViewZ(p_depth.GatherRed(p_pt, uv + d)));
            nearMax = max(nearMax, max(max(n.x, n.y), max(n.z, n.w)));
        }
    }
#endif
    p_coc[tid.xy]  = float2(nearMax, max(max(farC.x, farC.y), max(farC.z, farC.w)));
    p_near[tid.xy] = float4(nearCol, nearA);
    p_far[tid.xy]  = float4(farCol, farA);
#else
    p_coc[tid.xy]  = float2(nearC.x, farC.x);
    p_near[tid.xy] = float4(tent, nearC.x);
    p_far[tid.xy]  = float4(tent, farC.x);
#endif
    if (IsLookTexel(tid.xy)) p_far[tid.xy] = p_near[tid.xy] = float4(LookTexel(tid.x), -1.0);
}


Texture2D<float4> c_near  : register(t0, space0);
Texture2D<float4> c_far   : register(t1, space0);
Texture2D<float4> c_scene : register(t2, space0);
Texture2D<float>  c_depth : register(t3, space0);

struct CompVSOut
{
    float4 pos : SV_Position;
    float4 t1  : TEXCOORD1;
    float4 t2  : TEXCOORD2;
    float2 uv  : TEXCOORD3;
};

CompVSOut main_composite_vs(uint id : SV_VertexID)
{
    const float2 pos[3] = { float2(-1.0, 3.0), float2(3.0, -1.0), float2(-1.0, -1.0) };
    const float2 tex[3] = { float2(0.0, -1.0), float2(2.0, 1.0), float2(0.0, 1.0) };
    const uint k = id % 3;
    CompVSOut o;
    o.pos = float4(pos[k], 0.5, 1.0);
    const float2 uv = tex[k];
    o.t1 = float4(uv - g_c0.zw, uv + g_c0.zw);
    o.t2 = float4(uv.x + g_c0.z, uv.y - g_c0.w, uv.x - g_c0.z, uv.y + g_c0.w);
    o.uv = uv;
    return o;
}


float4 main_composite(CompVSOut i) : SV_Target
{
    LookFromPlugin();
    const float2 uv = i.uv;
#if LENS_COC
    const float2 suv = ZoneUv(c_depth, uv);
    const float3 scene = any(suv != uv) ? SampleCrisp(c_scene, c_depth, suv) : c_scene.Sample(p_pt, uv).rgb;
#else
    const float2 suv = uv;
    const float3 scene = c_scene.Sample(p_pt, uv).rgb;
#endif
    const float4 farA  = c_far.Sample(p_lin, uv * g_c3.xy);
    const float3 farL  = farA.rgb;
    const float4 nearL = c_near.Sample(p_lin, uv * g_c3.xy);

    float2 m = CompMask(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x));
#if EDGE_FIX
    float2 dsz, ssz; float step = 0.0;
    c_depth.GetDimensions(dsz.x, dsz.y);
    c_scene.GetDimensions(ssz.x, ssz.y);
    [branch]
    if (dsz.x < ssz.x * 0.9)
    {
#if HAIR
        const int2 at = int2(i.pos.xy);
        const float past = c_far.Load(int3(at / 2, 0)).a;
        const bool packed = past < 0.0 && past != -1.0;
        uint code = 0;
        if (packed) { code = f32tof16(-past); code -= 1024 + (code > 15360); const uint k = (at.x & 1) + 2 * (at.y & 1); code = (k & 2 ? code / 169 : code); code = (k & 1 ? code / 13 : code) % 13; }
        [branch] if (code > 0) { m = float2(float(code - 1) / (MASK_STEPS - 1), 0.0); step = 1.0; }
        else { const Hair h = HairMask(c_depth, c_scene, uv, dsz, scene, false); m = h.m; step = packed ? 0.0 : h.step; }
#else
        m = HairMask(c_depth, c_scene, uv, dsz, scene, false).m;
#endif
    }
#endif
#if PART
    float big = smoothstep(SMALL_BLUR, 2.5 * SMALL_BLUR, NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).y * g_c2.y * Strength);
#endif
#if SPREAD
    {
        float n = NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).x;
#if EDGE_FIX
        if (dsz.x < ssz.x * 0.9)
            [unroll] for (int k = 0; k < 4; ++k)
            {
                const float4 q = NearC4(ViewZ(c_depth.GatherRed(p_pt, uv + float2((k & 1) ? 1.0 : -1.0, (k & 2) ? 1.0 : -1.0) / dsz)));
                n = max(n, max(max(q.x, q.y), max(q.z, q.w)) / g_c2.y);
            }
#endif
        m.x = max(m.x, saturate(n * g_c2.y * Strength - 0.5));
#if PART
        big = max(big, saturate(n * g_c2.y * Strength - 0.5));
#endif
    }
#endif
#if PART
#if SPREAD
    const float4 fg = float4(nearL.rgb, saturate(nearL.a));
#else
    const float4 fg = float4(nearL.rgb * m.y, m.y);
#endif
#if PART == 1
    return float4(farL, 1.0);
#elif PART == 2
    return float4(lerp(scene, farL, m.x * (1.0 - big) / max(1.0 - m.x * big, 1e-4)), 1.0);
#elif PART == 3
    return float4(fg.rgb, 1.0);
#else
    return float4(m.x * big, fg.a, farA.a, 1.0);
#endif
#endif
    float3 o = lerp(scene, farL, m.x);
#if HAIR
    [branch] if (dsz.x < ssz.x * 0.9)
    {
        const float3 t = lerp(scene / (1.0 + max(scene.r, max(scene.g, scene.b))), farL / (1.0 + max(farL.r, max(farL.g, farL.b))), m.x);
        o = lerp(o, t / max(1.0 - max(t.r, max(t.g, t.b)), 1e-4), step);
    }
#endif
#if SPREAD
#if HAIR
    [branch] if (dsz.x < ssz.x * 0.9 && nearL.a > 0.0)
    {
        const float  a = saturate(nearL.a);
        const float3 c = nearL.rgb / max(a, 1e-3), t = o / (1.0 + max(o.r, max(o.g, o.b))) * (1.0 - a) + c / (1.0 + max(c.r, max(c.g, c.b))) * a;
        o = t / max(1.0 - max(t.r, max(t.g, t.b)), 1e-4);
    }
    else
#endif
    o = o * (1.0 - saturate(nearL.a)) + nearL.rgb;
#else
    o = lerp(o, nearL.rgb, m.y);
#endif
    [branch] if (FocusView)
    {
        const float2 nf = NearFar(ViewZ1(c_depth.Sample(p_pt, uv).x)) / max(g_c2.x, 1e-6);
        const float  sharp = saturate(1.0 - max(nf.x, nf.y) * 25.0);
        const float  l = dot(o, float3(0.2126, 0.7152, 0.0722));
        o = lerp(o, l * float3(0.35, 1.6, 0.5) + float3(0.0, 0.03, 0.005), 0.65 * sharp);
    }
    return float4(o, 1.0);
}
