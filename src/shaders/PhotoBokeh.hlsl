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
#define BEHIND_FEW 0.3
#define BEHIND_RINGS 8
#endif
#define SPREAD (SOLID_DISC && EDGE_FIX && DEBUG_VIEW == 0)
#define SMOOTH_BEHIND SPREAD
#define BEHIND_UNIT 16.0
#if EDGE_FIX && !LENS_COC
#define HAIR 1
#else
#define HAIR 0
#endif
#ifndef FRONT
#define FRONT (HAIR && SPREAD)
#endif
#define FRONT_FROM 1.3
#if HISTORY
#define MASK_LOOP [loop]
#else
#define MASK_LOOP [unroll]
#endif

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
#ifndef MOVE
#define MOVE 1.0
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
#define TEXEL           g_c0.xy
#define HALF_TEXEL      g_c0.zw
#define MAX_COC         g_c2.x
#define COC_TEXELS      g_c2.y
#define USED_PART       g_c3.xy
#define GAME_NEAR_SLOPE g_c1.x
#define GAME_NEAR_LIMIT g_c1.y
#define GAME_FAR_SLOPE  g_c1.z
#define GAME_FAR_LIMIT  g_c1.w
#define OWN_LENS        (g_c2.w < 0.0)
#define SHIFT           float2(g_c1.x, g_c1.w)
#define LENS_FOCUS      g_c1.y
#define LENS_BLUR       g_c1.z
#define ZONE            g_c2.z
#define LENS_FRAME      max(-g_c2.w - 1.0, 0.0)
#define LOOK_FOCUS_VIEW (g_look[3].x > 0.5)
#define PHOTO_HELD      g_look[3].y
#define HAIR_STILL      (g_look[3].y > 0.0)
#define HAIR_ROOM       g_look[3].z
#define LOOK_VALID      (g_look[3].w == 1.0)

static float  Strength = RADIUS_SCALE, MaxRadius = MAX_RADIUS, HlGain = HL_GAIN, HlFrom = HL_THRESHOLD;
static int    Blades = BLADES;
static float  BladeRot = BLADE_ROT, Anamorphic = ANAMORPHIC, CatEye = CAT_EYE;
static float  DiscEdge = DISC_EDGE, Fringe = FRINGE, LookEdge = LOOK_EDGE, Gap = GAP;
static float  Move = MOVE;
static bool   FocusView = FOCUS_VIEW != 0;
static float  Frame = 0.0;
static float2 Squash = 1.0;
static float  Shares = 0.0;
void LookFromPlugin()
{
    if (LOOK_VALID)
    {
        Strength = g_look[0].x; MaxRadius = g_look[0].y; HlGain = g_look[0].z; HlFrom = g_look[0].w;
        Blades = (int)g_look[1].x; BladeRot = g_look[1].y; Anamorphic = g_look[1].z; CatEye = g_look[1].w;
        DiscEdge = g_look[2].x; Fringe = g_look[2].y; LookEdge = g_look[2].z; Gap = g_look[2].w;
        FocusView = LOOK_FOCUS_VIEW;
#if LENS_COC
        Move = 1.0 - PHOTO_HELD;
#endif
    }
    Frame = LENS_FRAME;
    Squash = float2(1.0 - 0.5 * Anamorphic, 1.0);
}
bool Shaped() { return Blades >= 3 || Anamorphic != 0.0 || CatEye != 0.0 || DiscEdge != 0.0 || Fringe != 0.0 || LookEdge != 0.0; }
#define RUN(pass) [branch] if (Shaped()) pass; else { Blades = 0; Anamorphic = CatEye = DiscEdge = Fringe = LookEdge = 0.0; Squash = 1.0; pass; }
#define LOOK_TEXELS 6
#define LOOK_UNIT   1024.0
float3 LookTexel(uint i)
{
    const float3 v = i == 0 ? float3(Frame, Strength, MaxRadius) : i == 1 ? float3(HlGain, HlFrom, Blades) : i == 2 ? float3(BladeRot, Anamorphic, CatEye)
                   : i == 3 ? float3(DiscEdge, Fringe, LookEdge) : i == 4 ? float3(Gap, Shares, 1.0) : float3(Move, 0.0, 0.0);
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
        Gap = e.x; Shares = e.y; Move = t.Load(int3(5, 0, 0)).r * LOOK_UNIT;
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

#define IN_FRONT    31u
#define SHARE_STEPS 30.0
uint  NearBits(float a) { return f32tof16(a) & IN_FRONT; }
float PackShare(float a, float share) { const uint h = f32tof16(a); return a > 0.0 ? f16tof32((h & ~IN_FRONT) | uint(share > 1.0 ? float(IN_FRONT) : saturate(share) * SHARE_STEPS + 0.5)) : 0.0; }
float NearCoc(float a) { return PackShare(a, 2.0); }
float HairCoc(float a, float share, bool front) { return PackShare(a, front ? 2.0 * (share > 0.98) + share : share); }
float ShareOf(float a) { return Shares > 0.5 && a > 0.0 ? min(float(NearBits(a)) / SHARE_STEPS, 1.0) : 1.0; }
float RadiusOf(float a, float most) { const float r = clamp(a * Strength, 1.0, MaxRadius); return HAIR && Shares > 0.5 && r > 0.969 * most ? most : r; }
bool  IsBehind(float a) { return Shares > 0.5 && a > 0.0 && NearBits(a) < IN_FRONT; }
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
static float  s_move = 1.0, s_gap = 1.0;
#define LENS_ORDER(n) ((POINTS == 22 ? (n) * 3 + 5 : (n) * 7 + 6) % POINTS)
float2 LensPointAt(uint n)
{
    n = LENS_ORDER(n);
    const float l = sqrt(((float)n + 0.5) / POINTS), a = (float)n * GOLDEN_ANGLE;
    return -float2(cos(a), sin(a)) * (l * ShapeScale(a) * Move);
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
    s_move = Move; s_gap = Gap;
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
float CellReach(float a)
{
#if !CELLS
    return 1.0;
#else
    const float k = clamp(a * Strength / MaxRadius, 1.0, 1.0 / s_move);
    s_point *= s_move * k / Move; Move = s_move * k; Gap = 1.0 - (1.0 - s_gap) * k;
    return Gap / s_gap;
#endif
}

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
#define ONLY_BEHIND (-1.0 / BEHIND_UNIT)
void PutKnown(uint2 px, float known, bool lone = false) { PutImag(px, float4(lone ? 2.0 : 0.0, 0.0, 0.0, known)); }
bool IsLone(float4 im) { return im.r > 1.0; }
bool IsHairLayer(float4 im) { return im.r > 0.5; }

void GatherNearSpread(uint2 px)
{
    const float2 texel  = TEXEL;
    const float2 uv     = (float2(px) + 0.5) * texel;
    const float4 centre = g_colorCoc.Load(int3(px, 0));
    const float  tile   = g_tileCoc.SampleLevel(g_smp, uv, 0.0).x, tileR = min(tile * Strength, MaxRadius);

    float wide = tileR, nearest = tile, R = tileR * CellReach(tile);
    {
        uint ring = 1, slot = 0;
        [loop]
        for (uint i = 1; i < 61; ++i)
        {
            const float dist = (float)ring / 4.5 * MaxRadius;
            float s, c;
            sincos(RingAngle(ring, slot), s, c);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            const float a = g_tileCoc.SampleLevel(g_smp, saturate(uv + float2(c, s) * dist * texel), 0.0).x, r = min(a * Strength, MaxRadius);
            if (r + MaxRadius / 4.5 >= dist) { wide = max(wide, r); nearest = max(nearest, a); R = max(R, r * CellReach(a)); }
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
    float  fw = 0.0, bw = 0.0, cov = 0.0, mean = 0.0, behind = 0.0, hiddenCov = 0.0;
    float4 hidden = 0.0;
    [branch] if (Shares > 0.5 && R <= 3.0)
    {
        uint ring = 0, slot = 0;
        [loop]
        for (uint i = 0; i < 37; ++i)
        {
            const float r01 = (float)ring / (3.0 + 0.5);
            const float ang = ring > 0 ? RingAngle(ring, slot) : 0.0;
            if (++slot >= 6 * ring) { slot = 0; ++ring; }
            float s, c;
            sincos(ang, s, c);
            const float  dist = r01 * R;
            const float2 suv  = saturate(uv + float2(c, s) * Squash * (dist * ShapeScale(ang)) * texel);
            const float4 tap  = g_colorCoc.Load(int3(min(int2(suv * layerSize), int2(layerSize) - 1), 0));
            const float  most = RadiusOf(tap.a, wide);
    #if CELLS
            const float own = CellReach(nearest); mean += DiscProfile(float2(c, s) * r01, uv, wide * own) * own * own;
    #endif
            const float  tapR = most * CellReach(tap.a);
            const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * ShareOf(tap.a) * min(R * R / ((float)37 * most * most), 1.0)
                              * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);
            const float  hw   = w * (1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0));
            fg += tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * hw; fw += hw; cov += w; if (IsBehind(tap.a)) behind += w;
        }
    }
    else
    {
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
            const float  most = RadiusOf(tap.a, wide);
    #if CELLS
            const float own = CellReach(nearest); mean += DiscProfile(float2(c, s) * r01, uv, wide * own) * own * own;
    #endif
            const float  tapR = most * CellReach(tap.a);
            const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * ShareOf(tap.a) * min(R * R / ((float)RING_TAPS * most * most), 1.0)
                              * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);
            const float  hw   = w * (1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0));
            const float3 lit  = tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * hw;
            fg += lit; fw += hw; cov += w; if (IsBehind(tap.a)) behind += w;
            const float  back = (1.0 - most / wide) * (1.0 - most / wide);
            hidden += float4(lit, hw) * back; hiddenCov += w * back;
            const float  b    = g_tileCoc.SampleLevel(g_smp, suv, 0.0).x > 0.0 ? 0.0 : 1.0 - 0.8 * r01;
            bg += tap.rgb * b; bw += b;
        }
    }
    behind = behind > 0.5 * cov ? 1.0 : 0.0;
#if CELLS
    const float whole = s_cells ? max(mean / (float)RING_TAPS, 1e-3) : DiscMean(uv);
#else
    const float whole = DiscMean(uv);
#endif
    hidden *= saturate((cov - whole) / max(hiddenCov, 1e-4));
    fg -= hidden.rgb; fw -= hidden.w;
    cov = saturate(cov / whole);
    fg  = fw > 1e-6 ? fg / fw : centre.rgb;
    bg  = bw > 1e-3 ? bg / bw : fg;
    bg  = lerp(centre.rgb, bg, saturate((tileR - 2.0) / 4.0));
    g_outReal[px] = float4(fg * cov, cov);
    PutImag(px, float4(Shares > 0.5 ? behind.xxx : bg, R));
}

void Gather(uint2 px)
{
#if CELLS
    CellFrame();
#endif
#if SPREAD && !FIELD
    GatherNearSpread(px);
#else
    const float2 texel = TEXEL;
    const float2 uv    = (float2(px) + 0.5) * texel;
    float        tile   = FieldCoc(g_tileCoc.SampleLevel(g_smp, uv, 0.0));
    const float4 centre = g_colorCoc.SampleLevel(g_smp, uv, 0.0);
#if DEBUG_VIEW
    {
        if (DEBUG_VIEW == 3) { g_outReal[px] = float4(centre.rgb, tile); PutKnown(px, tile); return; }
        const float v = DEBUG_VIEW == 1 ? centre.a : tile;
        g_outReal[px] = float4(saturate(v * 0.05), 0.0, 1.0, tile);
        PutKnown(px, tile);
        return;
    }
#endif

#if SPREAD && FIELD
    float3 bCol = 0.0, fCol = 0.0; float bW = 0.0, fW = 0.0, fAll = 0.0, fCoc = 0.0;
    const float nearR = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);
    [branch]
    if (nearR > 0.5 && !(centre.a > 0.0))
    {
        float2 ls; g_colorCoc.GetDimensions(ls.x, ls.y);
        uint ring = 1, slot = 0;
        float first = -1.0;
        const float reach = nearR + 3.0;
        const float wider = 1.2 * nearR / reach;
        [loop]
        for (uint i = 1; i < 127; ++i)
        {
            const float even = (float)ring / 6.0, r01 = even * (1.0 + wider * even * even);
            float s, c;
            sincos(RingAngle(ring, slot), s, c);
            if (++slot == 6 * ring) { slot = 0; ++ring; }
            [branch] if (Shares > 0.5 && first >= 0.0 && r01 > first + 0.34) break;
            const float2 suv = saturate(uv + float2(c, s) * (r01 * reach) * texel);
            const float over = g_tileCoc.SampleLevel(g_smp, suv, 0.0).x;
            if (over * Strength > 0.5 * nearR) continue;
            const float4 tap = g_colorCoc.Load(int3(min(int2(suv * ls), int2(ls) - 1), 0));
            if (tap.a < 0.0 && over <= 0.0) continue;
            if (first < 0.0) first = r01;
            const float  w   = exp2(-BEHIND_NEAR * (r01 - first));
            if (tap.a > 0.0) { const float f = w / (1.0 + tap.a * Strength); fCol += tap.rgb * f; fCoc += tap.a * f; fW += f; fAll += w; }
            else { bCol += tap.rgb * (w / (1.0 + BEHIND_CALM * Luma(tap.rgb))); bW += w; }
        }
        if (fW > 0.0) tile = max(tile, fCoc / fW);
    }
    if (bW > 0.0) fAll = lerp(fAll, fW, saturate(3.0 * bW / (bW + fAll)));
    const float hidden = bW + fAll;
    if (bW > 0.0) bCol *= 1.0 / max(1.0 - BEHIND_CALM * Luma(bCol) / bW, 0.02);
#endif
    [branch]
    if (!(tile > 0.0))
    {
#if SMOOTH_BEHIND && FIELD
        if (hidden <= 0.0 && nearR > 0.5 && centre.a < 0.0) { g_outReal[px] = float4(centre.rgb, 0.0); PutKnown(px, ONLY_BEHIND, true); return; }
#endif
#if SPREAD && FIELD
#if SMOOTH_BEHIND
        if (bW > 0.0) { g_outReal[px] = float4(bCol / bW, 0.0); PutKnown(px, ONLY_BEHIND); return; }
#else
        if (bW > 0.0) { g_outReal[px] = float4(bCol / bW, 0.0); PutImag(px, 0.0); return; }
#endif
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
#elif FRONT && FAR_OWN && FIELD
        if (centre.a > 0.0 && Shares > 0.5) cover *= 1.0 - saturate((tap.a - centre.a) * Strength - 1.0) * smoothstep(1.3, 2.0, tap.a / centre.a);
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
    if (bW > 0.0) { outc = (outc * fAll + bCol) / hidden; wsum *= fAll / hidden; }
#endif
#if FAR_OWN && FIELD
    g_outReal[px] = float4(outc, radius / max(Strength, 1e-4));
#else
    g_outReal[px] = float4(outc, tile);
#endif
#if SOLID_DISC
#if SMOOTH_BEHIND && FIELD
    if (hidden > 0.0 && wsum < BEHIND_FEW * (float)RING_TAPS) wsum = (wsum / (BEHIND_FEW * (float)RING_TAPS) - 1.0) * (float)RING_TAPS / BEHIND_UNIT;
    const bool lone = centre.a < 0.0 && hidden <= 0.0 && wsum <= 1e-3;
    if (lone) wsum = ONLY_BEHIND * (float)RING_TAPS;
#else
    const bool lone = false;
#endif
    PutKnown(px, wsum / (float)RING_TAPS, lone);
#else
    PutKnown(px, wsum / (float)SAMPLE_COUNT);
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
    return clamp(nf, 0.0, float2(OWN_LENS ? max(MAX_COC, MaxRadius / max(Strength * COC_TEXELS * Move, 1e-3)) : MAX_COC, MAX_COC));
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

struct Hair { float2 m; float3 share; float step; float4 sort; };
float3 Sorted(float4 sort, float blur)
{
    const float q = smoothstep(sort.x, sort.y, blur), u = smoothstep(sort.z, sort.w, blur);
    return float3((1.0 - q) * (1.0 - u), (1.0 - q) * u, q);
}
float4 Blur4(float4 z) { return (FarC4(z) - NearC4(z)) * Strength; }
float4 BlurD(float4 d)
{
    [branch] if (!OWN_LENS) return Blur4(ViewZ(d));
    const float4 c = 1.0 - LENS_FOCUS * clamp((d * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7, 50.0);
    const float  top = max(MAX_COC, MaxRadius / max(Strength * COC_TEXELS * Move, 1e-3));
    return (clamp((c - ZONE) / (1.0 - ZONE) * LENS_BLUR, 0.0, MAX_COC) - clamp((-c - ZONE) * LENS_BLUR, 0.0, top)) * (COC_TEXELS * Strength);
}
float2 WideBlur(Texture2D<float> depth, float2 uv, float reach)
{
    float2 w = float2(1e6, -1e6);
    [loop] for (int i = 0; i < 8; ++i)
    {
        float s, c; sincos((float)i * TWO_PI / 8.0, s, c);
        const float4 b = BlurD(depth.GatherRed(p_pt, uv + float2(c, s) * (reach * ((i & 1) ? 1.0 : 0.55)) * TEXEL));
        w = float2(min(w.x, min(min(b.x, b.y), min(b.z, b.w))), max(w.y, max(max(b.x, b.y), max(b.z, b.w))));
    }
    return w;
}
float Gulf(float front) { return max(2.0, min(abs(front) * 0.8 + 1.0, abs(front) * 0.25 + 4.0)); }
float Deep() { return 0.5 * min(NearFar(1e6).y * COC_TEXELS * Strength, MaxRadius); }
bool  Lone(float front, float wideMax) { return wideMax - front > 2.0 * Gulf(front) + 1.0 && wideMax > Deep(); }
float Behind(float4 b) { const float4 q = b >= FRONT_FROM ? b : 1e6; return min(min(q.x, q.y), min(q.z, q.w)); }
float3 Firm(float3 share, float lo, float hi)
{
    const float b = smoothstep(lo, hi, share.z);
    return float3(share.xy * (1.0 - b) / max(share.x + share.y, 1e-4), b);
}
Hair HairMask(Texture2D<float> depth, Texture2D<float4> colour, float2 uv, float2 dsz, float3 scene, bool past, float wideMax, bool whole)
{
    const float2 p = uv * dsz - 0.5, b = floor(p), f = p - b;
    float4 za[4]; float farMax = 0.0, blurMin = 1e6, blurMax = -1e6, behind = 1e6;
    MASK_LOOP for (int k = 0; k < 4; ++k)
    {
        za[k] = ViewZ(depth.GatherRed(p_pt, (b + float2((k & 1) ? 2.0 : 0.0, (k & 2) ? 2.0 : 0.0)) / dsz));
        const float4 fc = FarC4(za[k]), nc = NearC4(za[k]), bl = (fc - nc) * Strength; farMax = max(farMax, max(max(fc.x, fc.y), max(fc.z, fc.w)));
        blurMin = min(blurMin, min(min(bl.x, bl.y), min(bl.z, bl.w))); blurMax = max(blurMax, max(max(bl.x, bl.y), max(bl.z, bl.w))); behind = min(behind, Behind(bl));
    }
    float2 mt[16], flat = 0.0, range = float2(1.0, 0.0); float sp[16], bl[16], all = 0.0; Hair h; h.step = 0.0; h.sort = 0.0;
    MASK_LOOP for (int i = 0; i < 16; ++i)
    {
        const int x = i & 3, y = i >> 2, q = (x >> 1) + (y & 2); const float4 g = za[q];
        const float z = (y & 1) ? ((x & 1) ? g.y : g.x) : ((x & 1) ? g.z : g.w);
        const float2 nf = NearFar(z); bl[i] = (nf.y - nf.x) * COC_TEXELS * Strength;
        mt[i] = CompMask(z, smoothstep(2.0, 4.0, farMax / max(nf.y * COC_TEXELS, 1e-4)));
        const float2 d = abs(float2(x - 1, y - 1) - f);
        sp[i] = saturate(1.0 - d.x * 0.5) * saturate(1.0 - d.y * 0.5);
        flat += sp[i] * mt[i]; all += sp[i]; range = float2(min(range.x, mt[i].x), max(range.y, mt[i].x));
    }
    h.m = flat / all; h.share = float3(1.0 - h.m.x, 0.0, h.m.x);
#if HAIR
    const float wide = max(blurMax, wideMax);
    const bool  soft_ = FRONT && abs(blurMin) >= FRONT_FROM, split = FRONT && !soft_ && behind < 1e5 && Lone(behind, wide);
    const float front = split ? behind : blurMin, top = split ? wide : blurMax, gulf = top - front;
    h.step = soft_ && !Lone(front, wide) ? 0.0 : smoothstep(Gulf(front), 2.0 * Gulf(front) + 1.0, gulf);
#endif
    [branch] if (range.y - range.x > 0.01 || blurMax - blurMin > 2.0)
    {
        const float3 gc = Guide(scene), fc = FitGuide(scene);
#if HAIR
        const float2 far_ = split || soft_ || behind > 1e5 ? front + float2(0.35, 0.65) * max(gulf, 1e-3) : blurMin + float2(0.35, 0.65) * max(behind - blurMin, 1e-3);
        const bool shy = FRONT && !split && !soft_ && behind < Deep();
        h.sort = shy ? float4(2e6, 3e6, far_) : float4(far_, soft_ ? float2(-3e6, -2e6) : split ? (FRONT_FROM * float2(0.8, 1.2)) : float2(2e6, 3e6));
        float3 acc = 0.0, sum = 0.0, cover = 0.0;
#endif
        float2 soft = 0.0; float ss = 0.0;
        MASK_LOOP for (int i = 0; i < 16; ++i)
        {
            const float2 t = clamp(b + float2(i & 3, i >> 2) - 1.0, 0.0, dsz - 1.0);
            const float3 c = colour.SampleLevel(p_lin, (t + 0.5) / dsz, 0.0).rgb, dg = Guide(c) - gc;
            if (whole) { const float j = sp[i] * exp(-dot(dg, dg) / 0.245); soft += j * mt[i]; ss += j; }
#if HAIR
            const float3 w = (sp[i] + 0.1) * Sorted(h.sort, bl[i]);
            acc += w * FitWeight(FitGuide(c), fc); sum += w;
#endif
        }
        if (ss > 1e-4) h.m = soft / ss;
#if HAIR
        [branch] if (h.step > 0.0)
        {
            MASK_LOOP for (int g = 0; g < 9; ++g)
            {
                const float2 c = b + 1.0 + 2.0 * float2(g % 3 - 1, g / 3 - 1);
                const float4 v = BlurD(depth.GatherRed(p_pt, c / dsz)), q = smoothstep(h.sort.x, h.sort.y, v), u = smoothstep(h.sort.z, h.sort.w, v);
                const float4 dx = abs(c.x + float4(-1.0, 0.0, 0.0, -1.0) - p.x), dy = abs(c.y + float4(0.0, 0.0, -1.0, -1.0) - p.y);
                const float4 k = saturate(1.0 - dx / 3.0) * saturate(1.0 - dy / 3.0);
                cover += float3(dot(k, (1.0 - q) * (1.0 - u)), dot(k, (1.0 - q) * u), dot(k, q));
            }
            cover *= pow(max(acc / max(sum, 1e-3), 1e-6), past || soft_ ? 0.5 : 0.25);
            h.share = cover / dot(cover, 1.0);
            if (!past) h.share = Firm(h.share, soft_ ? 0.15 : 0.3, soft_ ? 0.95 : 1.0);
        }
#endif
    }
#if HAIR
    [branch] if (h.step > 0.0) h.m.x = lerp(h.m.x, past || soft_ || split ? 1.0 - h.share.x : min(1.0 - h.share.x, h.m.x), h.step);
    else if (soft_ && Lone(blurMin, wide)) { h.share = float3(0.0, 1.0, 0.0); h.m.x = 1.0; h.step = 1.0; h.sort = float4(2e6, 3e6, -3e6, -2e6); }
    else h.share = float3(1.0 - h.m.x, saturate(abs(blurMin) / 80.0), 0.0);
#endif
    return h;
}

#if HISTORY
#define PAST_YOUNG 8
#define PAST_TURNS 5
static float4 s_blur[9];
static float2 s_base = 0.0;
static float  s_wide = 0.0;
static bool   s_seen = false;
struct Quad { float4 m; float step; float4 sort; float3 share[4]; };
void HairQuad(Texture2D<float4> colour, float2 dsz, float2 to, float4 px, float4 py, float3 scene[4], bool4 past, float wideMax, out Quad h)
{
    const float2 b = s_base; const float4 fx = px - b.x, fy = py - b.y;
    float bl[16], blurMin = 1e6, blurMax = -1e6, behind = 1e6; int i, k;
    [unroll] for (i = 0; i < 16; ++i)
    {
        const int x = (i & 3) + 1, y = (i >> 2) + 1; const float4 g = s_blur[(x >> 1) + 3 * (y >> 1)];
        bl[i] = (y & 1) ? ((x & 1) ? g.y : g.x) : ((x & 1) ? g.z : g.w);
        blurMin = min(blurMin, bl[i]); blurMax = max(blurMax, bl[i]); if (bl[i] >= FRONT_FROM) behind = min(behind, bl[i]);
    }
    float4 flat = 0.0, sums = 0.0; float m[16]; float2 range = float2(1.0, 0.0);
    [unroll] for (i = 0; i < 16; ++i)
    {
        const float own = max(bl[i], 0.0), wide = smoothstep(2.0, 4.0, max(blurMax, 0.0) / max(own, 1e-4 * Strength)); m[i] = smoothstep(lerp(0.4, 2.0, wide), lerp(1.5, 6.0, wide), own);
        const float4 sp = saturate(1.0 - abs(float((i & 3) - 1) - fx) * 0.5) * saturate(1.0 - abs(float((i >> 2) - 1) - fy) * 0.5);
        flat += sp * m[i]; sums += sp; range = float2(min(range.x, m[i]), max(range.y, m[i]));
    }
    h.m = flat / sums; h.sort = 0.0;
    const float wide = max(blurMax, wideMax);
    const bool  soft_ = abs(blurMin) >= FRONT_FROM, split = !soft_ && behind < 1e5 && Lone(behind, wide);
    const float front = split ? behind : blurMin, top = split ? wide : blurMax, gulf = top - front;
    h.step = soft_ && !Lone(front, wide) ? 0.0 : smoothstep(Gulf(front), 2.0 * Gulf(front) + 1.0, gulf);
    [unroll] for (k = 0; k < 4; ++k) h.share[k] = float3(1.0 - h.m[k], saturate(abs(blurMin) / 80.0), 0.0);
    [branch] if (range.y - range.x > 0.01 || blurMax - blurMin > 2.0)
    {
        const float2 far_ = split || soft_ || behind > 1e5 ? front + float2(0.35, 0.65) * max(gulf, 1e-3) : blurMin + float2(0.35, 0.65) * max(behind - blurMin, 1e-3);
        h.sort = !split && !soft_ && behind < Deep() ? float4(2e6, 3e6, far_) : float4(far_, soft_ ? float2(-3e6, -2e6) : split ? (FRONT_FROM * float2(0.8, 1.2)) : float2(2e6, 3e6));
        [branch] if (h.step > 0.0)
        {
            const bool4 own = past || soft_; const float4 close = own ? 0.02 : 0.7, free = past ? 1.0 : 0.0; const float2 pace = 1.0 / (to * to);
            const float3 c0 = log2(max(scene[0], 0.0) + 0.015), c1 = log2(max(scene[1], 0.0) + 0.015), c2 = log2(max(scene[2], 0.0) + 0.015), c3 = log2(max(scene[3], 0.0) + 0.015); const float4 fr = float4(c0.r, c1.r, c2.r, c3.r), fg = float4(c0.g, c1.g, c2.g, c3.g), fb = float4(c0.b, c1.b, c2.b, c3.b);
            const float4 gs = LumaGuide(float4(Luma(scene[0]), Luma(scene[1]), Luma(scene[2]), Luma(scene[3])));
            float3x4 acc = 0.0, sum = 0.0, cover = 0.0; float4 like = 0.0, liked = 0.0; const bool least = !soft_ && !split && !all(past);
            [loop] for (i = 0; i < 16; ++i)
            {
                const float3 seen = colour.SampleLevel(p_lin, (clamp(b + float2(i & 3, i >> 2) - 1.0, 0.0, dsz - 1.0) + 0.5) / dsz, 0.0).rgb, c = log2(max(seen, 0.0) + 0.015), sort = Sorted(h.sort, bl[i]);
                const float2 ox = float((i & 3) - 1) - fx.xy, oy = float((i >> 2) - 1) - fy.xz, ax = saturate(1.0 - abs(ox) * 0.5), ay = saturate(1.0 - abs(oy) * 0.5), dx = ox * ox * pace.x, dy = oy * oy * pace.y;
                const float4 area = float4(ax * ay.x, ax * ay.y), other = max(smoothstep(0.25, 2.25, float4(dx + dy.x, dx + dy.y)), free);
                const float4 e = LumaGuide(Luma(seen)) - gs, d = area * other * exp(e * e * -12.0); like += d; liked += d * m[i];
                const float4 er = c.r - fr, eg = c.g - fg, eb = c.b - fb, fit = 1.0 / (er * er + eg * eg + eb * eb + close), w = (area + 0.1) * (other + 1e-4), l = w * fit * fit;
                acc[0] += sort.x * l; sum[0] += sort.x * w; acc[1] += sort.y * l; sum[1] += sort.y * w; acc[2] += sort.z * l; sum[2] += sort.z * w;
            }
            [loop] for (i = 0; i < 9; ++i)
            {
                const float2 c = b + 1.0 + 2.0 * float2(i % 3 - 1, i / 3 - 1);
                const float4 q = smoothstep(h.sort.x, h.sort.y, s_blur[i]), u = smoothstep(h.sort.z, h.sort.w, s_blur[i]), sharp = (1.0 - q) * (1.0 - u), mid = (1.0 - q) * u;
                const float4 tx = saturate(1.0 - abs(c.x + float4(-1.0, 0.0, -1.0, 0.0) - px.xxyy) / 3.0), ty = saturate(1.0 - abs(c.y + float4(-1.0, 0.0, -1.0, 0.0) - py.xxzz) / 3.0);
                const float2x4 row = { tx.xxzz * float4(sharp.wx, sharp.wx) + tx.yyww * float4(sharp.zy, sharp.zy), tx.xxzz * float4(mid.wx, mid.wx) + tx.yyww * float4(mid.zy, mid.zy) };
                cover[0] += float4(row[0].xz * ty.x + row[0].yw * ty.y, row[0].xz * ty.z + row[0].yw * ty.w); cover[1] += float4(row[1].xz * ty.x + row[1].yw * ty.y, row[1].xz * ty.z + row[1].yw * ty.w);
                const float2 wide_ = tx.xz + tx.yw; cover[2] += float4(wide_ * (ty.x + ty.y), wide_ * (ty.z + ty.w));
            }
            cover[2] = max(cover[2] - cover[0] - cover[1], 0.0);
            [unroll] for (k = 0; k < 4; ++k)
            {
                float3 v = float3(cover[0][k], cover[1][k], cover[2][k]);
                v *= pow(max(float3(acc[0][k], acc[1][k], acc[2][k]) / max(float3(sum[0][k], sum[1][k], sum[2][k]), 1e-7), own[k] ? 1e-6 : 0.02), own[k] ? 0.5 : 1.0); v /= dot(v, 1.0);
                h.share[k] = past[k] ? v : Firm(v, soft_ ? 0.15 : 0.3, soft_ ? 0.95 : 1.0);
                if (least && !past[k])
                {
                    const float was = 1.0 - h.share[k].x, now = min(was, like[k] > 1e-4 ? liked[k] / like[k] : h.m[k]);
                    h.share[k] = float3(1.0 - now, h.share[k].yz * (now / max(was, 1e-4)));
                }
            }
        }
    }
    [branch] if (h.step <= 0.0 && soft_ && Lone(blurMin, wide)) { [unroll] for (k = 0; k < 4; ++k) h.share[k] = float3(0.0, 1.0, 0.0); h.step = 1.0; h.sort = float4(2e6, 3e6, -3e6, -2e6); }
}
groupshared uint gs_moved, gs_young;
uint  PastLook(float3 c) { return (uint)clamp(log2(dot(max(c, 0.0), float3(0.2126, 0.7152, 0.0722)) + 0.004) * 8.0 + 64.0, 0.0, float(LOOK_TOP)); }
uint  PastRound(float v, uint top, float noise) { return min(uint(saturate(v) * float(top) + noise), top); }
void HairHistory(uint2 tid, uint2 group, uint index)
{
    uint2 half_, full, dsz; p_far.GetDimensions(half_.x, half_.y); p_colour.GetDimensions(full.x, full.y); p_depth.GetDimensions(dsz.x, dsz.y);
    const bool fits = LOOK_VALID && all(full == half_ * 2) && float(full.x) * float(full.y) <= HAIR_ROOM && all(USED_PART == 1.0) && dsz.x < full.x * 0.9 && all(tid < half_);
    if (all(tid == 0)) SetHairSize(fits ? full : 0);
    if (index == 0) gs_moved = gs_young = 0;
    GroupMemoryBarrierWithGroupSync();
    uint had[4], look[4]; float3 scene[4]; uint moved = 0, young = 0; int k;
    [branch] if (fits)
    {
        [unroll] for (k = 0; k < 4; ++k)
        {
            const uint2 q = tid * 2 + uint2(k & 1, k >> 1);
            scene[k] = p_colour.Load(int3(q, 0)).rgb; look[k] = PastLook(scene[k]); had[k] = g_past.Load(HairAt(q, full));
            if (abs(int(look[k]) - int(HAIR_LOOK(had[k]))) > 4) ++moved;
            if (HAIR_SEEN(had[k]) < PAST_YOUNG) young = 1;
        }
        if (moved) InterlockedAdd(gs_moved, moved);
        if (moved + young) InterlockedOr(gs_young, 1);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 was = HairTurn();
    const bool  still = HAIR_STILL && was.x == HairSizeKey(full) && gs_moved < 20;
    [branch] if (fits && !(still && gs_young == 0 && (group.x + 2 * group.y + was.y) % PAST_TURNS != 0))
    {
        const float2 centre = (float2(tid) + 0.5) / float2(half_); s_base = floor(centre * dsz - 0.5);
        float blurMin = 1e6, blurMax = -1e6, front = 1e6;
        [unroll] for (k = 0; k < 9; ++k)
        {
            const float4 c = s_blur[k] = BlurD(p_depth.GatherRed(p_pt, (s_base + 1.0 + 2.0 * float2(k % 3 - 1, k / 3 - 1)) / dsz));
            blurMax = max(blurMax, max(max(c.x, c.y), max(c.z, c.w))); blurMin = min(blurMin, min(min(c.x, c.y), min(c.z, c.w))); front = min(front, Behind(c));
        }
        if (abs(blurMin) >= FRONT_FROM || front > 1e5) front = blurMin;
        const bool edge = blurMax - blurMin > Gulf(blurMin); float wideMax = blurMax;
#if FRONT
        [branch] if (abs(front) >= FRONT_FROM && front < 0.4 * MaxRadius && !Lone(front, wideMax)) wideMax = max(wideMax, WideBlur(p_depth, centre, 2.0 * abs(front) + 3.0).y);
#endif
        s_seen = true; s_wide = wideMax;
        Hair flat; flat.m = CompMask(ViewZ1(p_depth.SampleLevel(p_pt, centre, 0.0))); flat.step = 0.0; flat.sort = 0.0; flat.share = float3(1.0 - flat.m.x, saturate(abs(blurMin) / 80.0), 0.0); bool sure = false; float3 kept = float3(1.0, 0.0, 0.0);
        if (!edge && FRONT && abs(blurMin) >= FRONT_FROM && Lone(blurMin, wideMax)) { flat.share = float3(0.0, 1.0, 0.0); flat.step = 1.0; }
        else [branch] if (!edge && any(HAIR_EDGE(uint4(had[0], had[1], had[2], had[3]))))
        {
            sure = blurMax < FRONT_FROM || blurMin > Deep(); if (blurMin > Deep()) kept = float3(0.0, 0.0, 1.0);
            [branch] if (!sure) { const float lead = WideBlur(p_depth, centre, min(2.0 * abs(blurMin) + 3.0, 12.0)).x; sure = lead >= FRONT_FROM && Lone(lead, blurMin); kept = float3(0.0, 0.0, 1.0); }
        }
        const bool4 as = still && abs(int4(look[0], look[1], look[2], look[3]) - int4(HAIR_LOOK(uint4(had[0], had[1], had[2], had[3])))) <= 4;
        Quad quad; quad.m = 0.0; quad.step = flat.step; quad.sort = flat.sort; [unroll] for (k = 0; k < 4; ++k) quad.share[k] = flat.share;
        [branch] if (edge)
        {
            const float2 to = float2(dsz) / float2(full), at = (float2(tid) * 2.0 + 0.5) * to - 0.5;
            HairQuad(p_colour, float2(dsz), to, at.x + float4(0.0, 1.0, 0.0, 1.0) * to.x, at.y + float4(0.0, 0.0, 1.0, 1.0) * to.y, scene, as, wideMax, quad);
        }
        [unroll] for (k = 0; k < 4; ++k)
        {
            const uint2 q = tid * 2 + uint2(k & 1, k >> 1);
            const bool  same = as[k];
            Hair h; h.m = 0.0; h.step = quad.step; h.sort = quad.sort; h.share = quad.share[k];
            const uint   before = same ? HAIR_EDGE(had[k]) : 0;
            const float  seen = same ? min(float(HAIR_SEEN(had[k])) + 1.0, float(SEEN_TOP)) : 0.0, keep = seen / (seen + 1.0);
            float3 old = HairShares(had[k]), now = h.step > 0.0 ? h.share : kept, share = h.share; float step = h.step;
            [flatten] if (before > 0)
            {
                share = h.step > 0.0 || sure ? lerp(now, old, keep) : old; step = max(h.step, float(before) / 3.0 * keep);
            }
            else if (same && h.step > 0.0) share = lerp(h.share, Sorted(h.sort, old.y * 80.0), keep);
            const float2 noise = frac(float2(0.7548777, 0.5698403) * float(was.y) + float2(q.x * 0.0671106 + q.y * 0.0058372, q.x * 0.0331733 + q.y * 0.0712341) * 7.3);
            const uint level = max(PastRound(step, 3, noise.x), h.step > 0.0 ? 1 : 0); if (level == 0) share = h.share;
            g_past.Store(HairAt(q, full), HAIR_WORD(PastRound(share.x, SHARE_TOP, noise.x), PastRound(share.y, SHARE_TOP, noise.y), level, look[k], uint(seen)));
        }
    }
}
#endif

float4 Unlike(float4 l, float high, float from = 0.5, float to = 1.5) { return high <= -1e3 ? 1.0 : smoothstep(from, to, log2(l + 0.004) - log2(high + 0.004)); }

#if HISTORY
float Pick(int x, int y) { const float4 g = s_blur[(x >> 1) + 3 * (y >> 1)]; return (y & 1) ? ((x & 1) ? g.y : g.x) : ((x & 1) ? g.z : g.w); }
void PrepLive(uint2 tid, float2 uv, float2 st, float2 dsz, float2 fsz)
{
    const float2 b0 = floor(uv * dsz - 0.5); int k;
    [branch] if (!s_seen) { [unroll] for (k = 0; k < 9; ++k) s_blur[k] = BlurD(p_depth.GatherRed(p_pt, (b0 + 1.0 + 2.0 * float2(k % 3 - 1, k / 3 - 1)) / dsz)); }
    const float4 v = s_blur[4], farC = max(v, 0.0) / Strength, nearC = max(-v, 0.0) / Strength;
    const float4 e0 = float4(s_blur[0].y, s_blur[1].xy, s_blur[2].x), e1 = float4(s_blur[3].yz, s_blur[5].xw), e2 = float4(s_blur[6].z, s_blur[7].zw, s_blur[8].w);
    const float4 lo4 = min(min(e0, e1), min(e2, v)), hi4 = max(max(e0, e1), max(e2, v)); const float lo = min(min(lo4.x, lo4.y), min(lo4.z, lo4.w)), hi = max(max(hi4.x, hi4.y), max(hi4.z, hi4.w));
    const float farMax = max(max(farC.x, farC.y), max(farC.z, farC.w)); float nearMax = max(-lo, 0.0) / Strength;
    const float4 r = p_colour.GatherRed(p_pt, uv), g = p_colour.GatherGreen(p_pt, uv), b = p_colour.GatherBlue(p_pt, uv), wn = saturate(nearC / EDGE_SOFT);
    const float  sn = dot(wn, 1.0); float3 nearCol = sn > 1e-4 ? float3(dot(wn, r), dot(wn, g), dot(wn, b)) / sn : float3(dot(r, 0.25), dot(g, 0.25), dot(b, 0.25)), farCol = float3(dot(r, 0.25), dot(g, 0.25), dot(b, 0.25));
    float nearA = NearCoc(sn > 1e-4 ? max(max(nearC.x, nearC.y), max(nearC.z, nearC.w)) : 0.0), farA = 0.0; bool lit = false, on = false; Shares = 1.0;

    float4 wf = saturate(farC / EDGE_SOFT);
    const float4 f4 = wf > 0.0 ? farC : 1e6; const float least = min(min(f4.x, f4.y), min(f4.z, f4.w));
    wf *= 1.0 - smoothstep(1.0, 3.0, least * Strength) * saturate((farC - least) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, least / max(farC, 1e-4)));
    const float sf = dot(wf, 1.0);
    if (sf > 1e-4) farCol = float3(dot(wf, r), dot(wf, g), dot(wf, b)) / sf;

    const uint2 full = uint2(fsz), q = tid * 2; const uint2 h0 = g_past.Load2(HairAt(q, full)), h1 = g_past.Load2(HairAt(uint2(q.x, q.y + 1), full)); const uint4 had = uint4(h1, h0.yx); const bool room = fsz.x * fsz.y <= HAIR_ROOM;
    [branch] if (HAIR_STILL && room && any(v >= FRONT_FROM && v < 0.5 * Deep()))
        [loop] for (int j = 0; j < 8 && !lit; ++j)
        {
            const int2 o = int2(j & 1 ? 1 : -1, j & 2 ? 1 : -1) * 6, at = clamp(int2(q) + (j < 4 ? o : j & 1 ? int2(o.x, 0) : int2(0, o.y)), 0, int2(full) - 1);
            const uint by = g_past.Load(HairAt(at, full));
            lit = HAIR_EDGE(by) > 0 && HAIR_COVER(by) < 480;
        }
    [branch] if (!room || lit || any(HAIR_EDGE(had)))
    {
        float4 mn = 1e6, mx = -1e6, bh = 1e6;
        [unroll] for (k = 0; k < 9; ++k) { mn = min(mn, s_blur[k]); mx = max(mx, s_blur[k]); bh = min(bh, s_blur[k] >= FRONT_FROM ? s_blur[k] : 1e6); }
        const float blurMin = min(min(mn.x, mn.y), min(mn.z, mn.w)); float blurMax = max(max(mx.x, mx.y), max(mx.z, mx.w)), front = min(min(bh.x, bh.y), min(bh.z, bh.w));
        float4 mid = 1.0, open = 0.0;
        if (abs(blurMin) >= FRONT_FROM || front > 1e5) front = blurMin;
        const float beside = blurMax;
        [branch] if (abs(front) >= FRONT_FROM && front < 0.4 * MaxRadius)
        {
            on = Lone(front, blurMax); const bool edge = blurMax - blurMin > Gulf(blurMin);
            [branch] if (!on) { blurMax = max(blurMax, s_seen ? s_wide : WideBlur(p_depth, uv, 2.0 * abs(front) + 3.0).y); on = Lone(front, blurMax); }
            [flatten] if (!on && lit && front < 0.5 * Deep()) { on = true; blurMax = max(blurMax, 2.0 * Deep()); }
            if (on && edge)
            {
                const bool4  known = room && HAIR_EDGE(had) > 0;
                const float4 w = smoothstep(0.35, 0.65, (v - front) / max(blurMax - front, 1e-3)), u = abs(blurMin) >= FRONT_FROM ? 1.0 : smoothstep(0.8 * FRONT_FROM, 1.2 * FRONT_FROM, v);
                mid  = known ? float4(HAIR_SOFT(had)) / float(SHARE_TOP) : (1.0 - w) * u;
                open = known ? saturate(1.0 - mid - float4(HAIR_SHARP(had)) / float(SHARE_TOP)) : w;
            }
        }
        [branch] if (on)
        {
            const float gulf = max(blurMax - front, 1e-3), from = abs(blurMin) >= FRONT_FROM ? -1e6 : FRONT_FROM; float4 fore = 0.0, back = 0.0; float2 seen = 0.0;
            [loop] for (int i = 0; i < 9; ++i)
            {
                const float2 t = (b0 + 1.0 + 2.0 * float2(i % 3 - 1, i / 3 - 1)) / dsz; const float4 at = s_blur[i], far_ = smoothstep(0.35, 0.65, (at - front) / gulf);
                const float w = i == 4 ? 0.2 : 0.05;
                const float4 cr = p_colour.GatherRed(p_pt, t), cg = p_colour.GatherGreen(p_pt, t), cb = p_colour.GatherBlue(p_pt, t);
                const float4 lum = 1.0 / (1.0 + 8.0 * (cr * 0.2126 + cg * 0.7152 + cb * 0.0722)), wa = (1.0 - far_) * w * lum * lum * (at >= from), wb = far_ * w;
                fore += float4(dot(wa, cr), dot(wa, cg), dot(wa, cb), dot(wa, 1.0)); back += float4(dot(wb, cr), dot(wb, cg), dot(wb, cb), dot(wb, 1.0));
                seen += w * float2(dot((1.0 - far_) * (at >= from), 0.25), dot(far_, 0.25));
            }
            const float4 lum = 1.0 / (1.0 + 8.0 * (r * 0.2126 + g * 0.7152 + b * 0.0722)), wa = mid * mid * lerp(lum * lum, 1.0, mid > 0.95), wb = open * open;
            fore += float4(dot(wa, r), dot(wa, g), dot(wa, b), dot(wa, 1.0)); back += float4(dot(wb, r), dot(wb, g), dot(wb, b), dot(wb, 1.0));
            seen = 0.1 * seen + float2(dot(mid, 0.25), dot(open, 0.25)); const float s = seen.x / max(seen.x + seen.y, 1e-4), blur = abs(front) / Strength;
            if (fore.w > 1e-6) nearCol = fore.rgb / fore.w;
            nearA = HairCoc(blur, s, blurMin <= -FRONT_FROM); nearMax = max(nearMax, blur);
            const float rest = dot(open, 0.25), dense = dot(mid, 0.25);
            [flatten] if (rest < 0.25 * dense && fore.w > 1e-6 && front >= FRONT_FROM) { farA = blur; farCol = nearCol; }
            else if (rest < 0.5 || back.w < 1e-6) farA = 0.0; else { farA = (beside > 0.0 ? beside : blurMax) / Strength; farCol = back.rgb / back.w; }
        }
    }
    [branch] if (!on)
    {
        [branch] if (sf > 1e-4)
        {
            const float own = dot(wf, farC) / sf, nearest = min(own, max(lo, 0.0) / Strength), open = min(min(saturate(max(lo, 0.0) / Strength / EDGE_SOFT), min(wf.x, wf.y)), min(wf.z, wf.w));
            float sure = 0.0;
            [branch] if (open < 1.0 && (own - nearest) * Strength > 2.0)
            {
                const float3 gc = FitGuide(farCol); float2 acc = 0.0; float high = -1e3;
                [loop] for (int i = 0; i < 16; ++i)
                {
                    const int2 at = int2(i & 3, i >> 2) - 1; const float3 c = p_colour.SampleLevel(p_lin, (b0 + float2(at) + 0.5) / dsz, 0).rgb; const float w = FitWeight(FitGuide(c), gc), f = saturate(Pick(at.x + 2, at.y + 2) / (Strength * EDGE_SOFT));
                    acc += w * float2(f, 1.0); if (f < 0.5) high = max(high, Luma(c));
                }
                const float4 settled = HAIR_STILL && HAIR_EDGE(had) > 0 && HAIR_SEEN(had) >= PAST_YOUNG ? smoothstep(0.8, 0.95, saturate(1.0 - float4(HAIR_COVER(had)) / float(SHARE_TOP))) : 0.0, keep = max(settled, max(Unlike(r * 0.2126 + g * 0.7152 + b * 0.0722, high, 4.0, 5.0), Unlike(r * 0.2126 + g * 0.7152 + b * 0.0722, high, 0.5, 1.5) * (HAIR_EDGE(had) > 0 ? smoothstep(0.5, 0.9, saturate(1.0 - float4(HAIR_COVER(had)) / float(SHARE_TOP))) : 1.0))), wk = wf * keep;
                if (dot(wk, 1.0) > 1e-3) farCol = float3(dot(wk, r), dot(wk, g), dot(wk, b)) / dot(wk, 1.0);
                sure = smoothstep(0.6, 0.9, acc.x / acc.y) * smoothstep(0.6, 0.98, dot(keep, 0.25)) * smoothstep(2.0, 5.0, (own - nearest) * Strength);
            }
            const float e = saturate((own - nearest) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, nearest / max(own, 1e-4)));
            farA = max(lerp(own * open * (1.0 - e), lerp(own, nearest, e), smoothstep(1.5, 3.0, nearest * Strength)), own * sure);
        }
    }
    [branch] if (farA <= 0.0 && farMax > 0.0 && room && all(HairSize() == full))
        [loop] for (k = 0; k < 4; ++k)
        {
            const uint2 a = q + uint2(k & 1, k >> 1); const uint at = HairAt(a, full), was = g_past.Load(at);
            if (HAIR_EDGE(was) == 0 && HAIR_SOFT(was) < 13) g_past.Store(at, was | HAIR_WORD(SHARE_TOP, 0, 0, 0, 0));
        }
    p_coc[tid]  = float2(nearMax, farMax);
    p_near[tid] = float4(nearCol, nearA);
    p_far[tid]  = float4(farCol, farA);
}
#endif


[numthreads(16, 16, 1)]
void main_prep(uint3 tid : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    LookFromPlugin();
#if HISTORY
    HairHistory(tid.xy, group.xy, index);
#endif
    const float2 st = TEXEL / USED_PART;
    float2 p = float2(tid.xy);
#if LENS_COC
    {
        const float2 u0 = (p + 0.5) * st;
        float2 csz; p_colour.GetDimensions(csz.x, csz.y);
        p += round((ZoneUv(p_depth, u0) - u0) * csz) / csz / st;
    }
#endif
    const float2 uv = (p + 0.5) * st;
#if HISTORY
    {
        float2 dsz, fsz; p_depth.GetDimensions(dsz.x, dsz.y); p_colour.GetDimensions(fsz.x, fsz.y);
        [branch] if (dsz.x < fsz.x * 0.9)
        {
            PrepLive(tid.xy, uv, st, dsz, fsz);
            if (IsLookTexel(tid.xy)) p_far[tid.xy] = p_near[tid.xy] = float4(LookTexel(tid.x), -1.0);
            return;
        }
    }
#endif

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
                const float2 b0 = floor(uv * dsz - 0.5);
                float2 acc = 0.0; float high = -1e3;
                [unroll] for (int y = -1; y <= 2; ++y)
                [unroll] for (int x = -1; x <= 2; ++x)
                {
                    const float2 q = (b0 + float2(x, y) + 0.5) * o;
                    const float3 at = p_colour.SampleLevel(p_lin, q, 0).rgb; const float w = FitWeight(FitGuide(at), gc), f = saturate(FarC4(ViewZ(p_depth.SampleLevel(p_pt, q, 0).xxxx)).x / EDGE_SOFT);
                    acc += w * float2(f, 1.0); if (f < 0.5) high = max(high, Luma(at));
                }
                const float4 keep = Unlike(r * 0.2126 + g * 0.7152 + b * 0.0722, high), wk = wf * keep;
                if (dot(wk, 1.0) > 1e-3) farCol = float3(dot(wk, r), dot(wk, g), dot(wk, b)) / dot(wk, 1.0);
                sure = smoothstep(0.6, 0.9, acc.x / acc.y) * smoothstep(0.6, 0.98, dot(keep, 0.25)) * smoothstep(2.0, 5.0, (own - nearest) * Strength);
            }
            farA *= open;
#if FAR_OWN
            {
                const float e = saturate((own - nearest) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, nearest / max(own, 1e-4)));
                float2 csz; p_colour.GetDimensions(csz.x, csz.y);
                const float p = FRONT || dsz.x > csz.x * 0.9 ? smoothstep(1.0, 3.0, nearest * Strength) : 0.0;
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
#if FRONT && !HISTORY
    {
        float2 dsz, fsz; p_depth.GetDimensions(dsz.x, dsz.y); p_colour.GetDimensions(fsz.x, fsz.y);
        [branch] if (dsz.x < fsz.x * 0.9)
        {
            Shares = 1.0; nearA = NearCoc(nearA); bool lit = false;
            {
            const float2 b0 = floor(uv * dsz - 0.5); float blurMin = 1e6, blurMax = -1e6, front = 1e6;
            float4 d9[9];
            [unroll] for (int k = 0; k < 9; ++k)
            {
                d9[k] = 
                        BlurD(p_depth.GatherRed(p_pt, (b0 + 1.0 + 2.0 * float2(k % 3 - 1, k / 3 - 1)) / dsz));
                blurMin = min(blurMin, min(min(d9[k].x, d9[k].y), min(d9[k].z, d9[k].w))); front = min(front, Behind(d9[k])); blurMax = max(blurMax, max(max(d9[k].x, d9[k].y), max(d9[k].z, d9[k].w)));
            }
            float4 mid = 1.0, open = 0.0; bool on = false, one = false;
            if (abs(blurMin) >= FRONT_FROM || front > 1e5) front = blurMin;
            const float beside = blurMax;
            [branch] if (abs(front) >= FRONT_FROM && front < 0.4 * MaxRadius)
            {
                on = Lone(front, blurMax); const bool edge = blurMax - blurMin > Gulf(blurMin);
                [branch] if (!on) { blurMax = max(blurMax, WideBlur(p_depth, uv, 2.0 * abs(front) + 3.0).y); on = Lone(front, blurMax); }
                [flatten] if (!on && lit && front < 0.5 * Deep()) { on = true; blurMax = max(blurMax, 2.0 * Deep()); }
                [branch] if (on && edge)
                {
                    const Hair h = HairMask(p_depth, p_colour, uv, dsz, float3(dot(r, 0.25), dot(g, 0.25), dot(b, 0.25)), false, blurMax, true);
                    const float4 v = Blur4(z), w = smoothstep(0.35, 0.65, (v - front) / max(blurMax - front, 1e-3)), u = abs(blurMin) >= FRONT_FROM ? 1.0 : smoothstep(0.8 * FRONT_FROM, 1.2 * FRONT_FROM, v);
                    mid = h.step > 0.0 ? h.share.y : (1.0 - w) * u; open = h.step > 0.0 ? h.share.z : w; one = true;
                }
            }
            [branch] if (on)
            {
                const float gulf = max(blurMax - front, 1e-3), least = abs(blurMin) >= FRONT_FROM ? -1e6 : FRONT_FROM; float4 fore = 0.0, back = 0.0; float2 seen = 0.0;
                MASK_LOOP for (int i = 0; i < 9; ++i)
                {
                    const float2 t = (b0 + 1.0 + 2.0 * float2(i % 3 - 1, i / 3 - 1)) / dsz; const float4 q = smoothstep(0.35, 0.65, (d9[i] - front) / gulf);
                    const float4 cr = p_colour.GatherRed(p_pt, t), cg = p_colour.GatherGreen(p_pt, t), cb = p_colour.GatherBlue(p_pt, t); const float w = i == 4 ? 0.2 : 0.05;
                    const float4 lum = 1.0 / (1.0 + 8.0 * (cr * 0.2126 + cg * 0.7152 + cb * 0.0722)), wa = (1.0 - q) * w * lum * lum * (d9[i] >= least), wb = q * w;
                    fore += float4(dot(wa, cr), dot(wa, cg), dot(wa, cb), dot(wa, 1.0)); back += float4(dot(wb, cr), dot(wb, cg), dot(wb, cb), dot(wb, 1.0));
                    seen += w * float2(dot((1.0 - q) * (d9[i] >= least), 0.25), dot(q, 0.25));
                }
                const float4 lum = 1.0 / (1.0 + 8.0 * (r * 0.2126 + g * 0.7152 + b * 0.0722)), wa = mid * mid * lerp(lum * lum, 1.0, mid > 0.95 && !one), wb = open * open;
                fore += float4(dot(wa, r), dot(wa, g), dot(wa, b), dot(wa, 1.0)); back += float4(dot(wb, r), dot(wb, g), dot(wb, b), dot(wb, 1.0));
                seen = 0.1 * seen + float2(dot(mid, 0.25), dot(open, 0.25)); const float s = seen.x / max(seen.x + seen.y, 1e-4), blur = abs(front) / Strength;
                if (fore.w > 1e-6) nearCol = fore.rgb / fore.w;
                nearA = HairCoc(blur, s, blurMin <= -FRONT_FROM); nearMax = max(nearMax, blur);
                const float rest = dot(open, 0.25), dense = dot(mid, 0.25);
                [flatten] if (rest < 0.25 * dense && fore.w > 1e-6 && front >= FRONT_FROM) { farA = blur; farCol = nearCol; }
                else if (rest < 0.5 || back.w < 1e-6) farA = 0.0; else { farA = (beside > 0.0 ? beside : blurMax) / Strength; farCol = back.rgb / back.w; }
            }
            }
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
    o.t1 = float4(uv - HALF_TEXEL, uv + HALF_TEXEL);
    o.t2 = float4(uv.x + HALF_TEXEL.x, uv.y - HALF_TEXEL.y, uv.x - HALF_TEXEL.x, uv.y + HALF_TEXEL.y);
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
    const float4 farA  = c_far.Sample(p_lin, uv * USED_PART);
    const float3 farL  = farA.rgb;
    float4 nearL = c_near.Sample(p_lin, uv * USED_PART);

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
        const bool packed = HasCodes(past);
        uint code = 0; if (packed) code = CodeOfFar(past, at);
        [branch] if (code > 0) { m = float2(OpenOfCode(code), 0.0); step = 1.0; }
        else if (!packed) { const Hair h = HairMask(c_depth, c_scene, uv, dsz, scene, false, -1e6, true); m = h.m; step = h.step; }
#else
        m = HairMask(c_depth, c_scene, uv, dsz, scene, false, -1e6, true).m;
#endif
    }
#endif
#if PART
    float big = smoothstep(SMALL_BLUR, 2.5 * SMALL_BLUR, NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).y * COC_TEXELS * Strength);
#endif
#if SPREAD
    {
        float n = NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).x;
#if EDGE_FIX
        if (dsz.x < ssz.x * 0.9)
            [unroll] for (int k = 0; k < 4; ++k)
            {
                const float4 q = NearC4(ViewZ(c_depth.GatherRed(p_pt, uv + float2((k & 1) ? 1.0 : -1.0, (k & 2) ? 1.0 : -1.0) / dsz)));
                n = max(n, max(max(q.x, q.y), max(q.z, q.w)) / COC_TEXELS);
            }
#endif
        m.x = max(m.x, saturate(n * COC_TEXELS * Strength - 0.5));
#if PART
        big = max(big, saturate(n * COC_TEXELS * Strength - 0.5));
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
    [branch] if (dsz.x < ssz.x * 0.9 && (step > 0.0 || SPREAD && any(nearL != 0.0)))
    {
        float2 nsz; c_near.GetDimensions(nsz.x, nsz.y);
        const float2 at_ = uv * USED_PART * nsz - 0.5, f = frac(at_);
        const float4 g = SPREAD ? c_near.GatherAlpha(p_lin, (floor(at_) + 1.0) / nsz) : 0.0, w = float4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y));
        const float  over = saturate(dot(w, CoverOf(g))), under = saturate(dot(w, HairCoverOf(g))), a = min(over + under, 1.0), hair = under / max(1.0 - over, 1e-3);
        const float3 near = nearL.rgb / max(a, 1e-3), front = near / (1.0 + max(near.r, max(near.g, near.b)));
        const float3 mixed = o / (1.0 + max(o.r, max(o.g, o.b))), s = scene / (1.0 + max(scene.r, max(scene.g, scene.b))), b = farL / (1.0 + max(farL.r, max(farL.g, farL.b)));
        const float  shown = saturate(hair) * m.x;
        const float3 t = lerp(lerp(mixed, front, shown), lerp(s, lerp(b, front, saturate(hair)), m.x), step) * (1.0 - over) + front * over;
        o = t / max(1.0 - max(t.r, max(t.g, t.b)), 1e-4);
    }
#if SPREAD
    else
#endif
#endif
#if SPREAD
    o = o * (1.0 - saturate(nearL.a)) + nearL.rgb;
#else
    o = lerp(o, nearL.rgb, m.y);
#endif
    [branch] if (FocusView)
    {
        const float2 nf = NearFar(ViewZ1(c_depth.Sample(p_pt, uv).x)) / max(MAX_COC, 1e-6);
        const float  sharp = saturate(1.0 - max(nf.x, nf.y) * 25.0);
        const float  l = dot(o, float3(0.2126, 0.7152, 0.0722));
        o = lerp(o, l * float3(0.35, 1.6, 0.5) + float3(0.0, 0.03, 0.005), 0.65 * sharp);
    }
    return float4(o, 1.0);
}
