// Photo Mode Bokeh: replacement for CP77's photo-mode depth-of-field blur passes.
// Compiled at runtime by the plugin (D3DCompile, cs_5_1) with the defines below. The look (blur size, disc shape ...) is not
// compiled in: it arrives with every frame, see "look settings". Registers mirror the game's own passes exactly (space 0), so the game's root signature,
// descriptor tables and constants stay valid.
//
//   main_gather : replaces the horizontal pass of the vanilla separable DoF (far: FIELD=1, near: FIELD=0)
//                 -> full 2D disc / polygon gather, written to u0
//   main_fill   : replaces the vertical pass -> copies (optionally 3x3-smooths) the gather result
//
// Every loop has a compile-time bound.

#ifndef FIELD
#define FIELD 1                 // 1 = far field (tile .y), 0 = near field (tile .x)
#endif
#ifndef SAMPLE_COUNT
#define SAMPLE_COUNT 128        // 16..128
#endif
#ifndef RADIUS_SCALE
#define RADIUS_SCALE 4.0        // blur size relative to vanilla
#endif
#ifndef MAX_RADIUS
#define MAX_RADIUS 80.0         // half-res texels
#endif
#ifndef HL_THRESHOLD
#define HL_THRESHOLD 0.2        // luma where highlight boost starts
#endif
#ifndef HL_GAIN
#define HL_GAIN 8.0             // 0 = plain average
#endif
#ifndef BLADES
#define BLADES 0                // 0 = round, 5..9 = polygonal aperture
#endif
#ifndef BLADE_ROT
#define BLADE_ROT 0.0           // radians
#endif
#ifndef FILL
#define FILL 1                  // 1 = 3x3 smoothing in the second pass
#endif
#ifndef EDGE_FIX
#define EDGE_FIX 1              // 1 = in-focus pixels (own CoC ~0) never enter the blur layer -> no ghost halo
#endif
#ifndef DEBUG_VIEW
#define DEBUG_VIEW 0            // 1 = own CoC (layer alpha) as grey, 2 = dilated tile CoC as grey, 3 = no blur (layer colour as is)
#endif
#ifndef POINT_TAPS
#define POINT_TAPS EDGE_FIX     // 1 = each gather tap reads exactly one texel (no bilinear mixing across edges); on with Clean edges
#endif
#ifndef EDGE_SOFT
#define EDGE_SOFT 0.5           // own CoC (half-res texels) at which a pixel counts fully as out of focus
#endif

#ifndef FAR_OWN
#define FAR_OWN EDGE_FIX        // 1 = behind the focus every pixel blurs with its own size instead of the largest one nearby. Blur grows with
                                // depth there, so nothing farther can spread over a pixel, and a nearer object only spreads by its own
                                // small size: no pale halo or dark rim around things just outside the sharp zone. On with Clean edges
#endif
#ifndef BEHIND_OUT
#define BEHIND_OUT (FAR_OWN && LENS_COC)
#endif
#ifndef SOFT_BOOST
#define SOFT_BOOST LENS_COC     // photo frames: the highlight boost keeps the soft shape of the disc. The plain boost makes every disc hard,
#endif                          // and 25 hard discs in a photo look like a flower
#ifndef BOOST_CAP
#define BOOST_CAP 2.0           // brightness up to which a boosted light counts there; its plain light is never reduced
#endif
#ifndef LIGHT
#define LIGHT 0                 // 1 = the frames are averaged by src/Light.h: every frame also hands over how much its light counts, so that the
#endif                          // frames together give the same disc as the live view's one gather
#ifndef LIGHT_CAP
#define LIGHT_CAP 4.0           // brightness from which light does not count more any longer
#endif
#ifndef SMALL_BLUR
#define SMALL_BLUR 1.25         // half-res texels of a photo frame's own blur (4 x that in pixels of the photo): see main_composite
#endif
#ifndef SOLID_DISC
#define SOLID_DISC FILL         // 1 = solid discs: the gather samples a fixed ring lattice (same for every pixel), the fill pass then
                                // blurs with a small disc one lattice cell wide -> the gaps between taps close, no grain
#endif
#ifndef FILL_CELL
#define FILL_CELL 1.25          // radius of that small disc, in lattice cells (ring spacings)
#endif
#define FILL_RINGS 4            // 61 taps
#ifndef NEAR_SPREAD
#define NEAR_SPREAD SOLID_DISC  // 1 = foreground blur spreads past the object's outline. The game only shows the near layer on the object's
                                // own pixels, so a blurred hand keeps a cut-out edge. Here the near layer carries its own coverage (alpha),
                                // and the scene hidden behind the soft edge is filled in from the surroundings.
#endif
#ifndef BEHIND_NEAR
#define BEHIND_NEAR 16.0        // how strongly the nearest visible part of the background is preferred there
#endif
#ifndef BEHIND_CALM
#define BEHIND_CALM 8.0
#endif
#ifndef BEHIND
#define BEHIND 1                // 1 = what a blurred foreground object hides near its soft edge comes from the far layer, blurred like the rest of
                                // the background. 0 = the near layer fills it with the unblurred picture (ragged, coloured edge in front of lights)
#endif
#define SPREAD (NEAR_SPREAD && SOLID_DISC && EDGE_FIX && DEBUG_VIEW == 0)

// ---- lens look (all 0 = plain discs)
#ifndef CAT_EYE
#define CAT_EYE 0.0             // 0..1: discs lose a slice towards the frame corners, like a fast lens (optical vignetting)
#endif
#ifndef ANAMORPHIC
#define ANAMORPHIC 0.0          // 0..1: discs get narrower (1 = half as wide as tall)
#endif
#ifndef DISC_EDGE
#define DISC_EDGE 0.0           // -1 = discs fade towards the rim, 1 = bright rim ("soap bubble")
#endif
#ifndef FRINGE
#define FRINGE 0.0              // 0..1: colour fringe, red rim / blue centre; neutral over even areas
#endif
#ifndef POINTS
#define POINTS 25                // lens points of a photo
#endif
// ---- photo frames: pictures from POINTS points of the lens, every one fills its own part of the disc (see CellProfile)
#ifndef CELLS
#define CELLS 0
#endif
#ifndef GAP
#define GAP 0.5                 // radius of that part, as a part of the disc
#endif
#ifndef LOOK_EDGE
#define LOOK_EDGE 0.0           // the Disc edge setting (DISC_EDGE is overridden in photo frames)
#endif
// ---- own focus distance
#ifndef FOCUS_SHARP
#define FOCUS_SHARP 0.2         // depth that stays fully sharp, as a part of the focus distance on each side (0.2 = vanilla)
#endif
#ifndef FOCUS_VIEW
#define FOCUS_VIEW 0            // tint what is in focus green
#endif

// ring lattice: 1 + 6 + 12 + ... + 6J taps, each stands for the same area; J chosen from the quality setting. Compiled in: a loop
// whose length is not known to the compiler takes a third longer
#if SAMPLE_COUNT >= 128
#define RINGS 6                 // 127 taps
#elif SAMPLE_COUNT >= 96
#define RINGS 5                 // 91
#else
#define RINGS 4                 // 61
#endif
#define RING_TAPS (1 + 3 * RINGS * (RINGS + 1))

#define GOLDEN_ANGLE 2.39996323
#define TWO_PI       6.28318531
#define PI           3.14159265

cbuffer COM : register(b6, space0)
{
    float4 g_c0;   // .xy = uv size of one output texel
    float4 g_c1;
    float4 g_c2;
    float2 g_c3;
    float4 g_look[4];                             // the plugin's: look settings (set_look in PhotoBokeh.cpp)
};

// ---------------------------------------------------------------- look settings
// They change while the game runs, so they are values and take effect in the next frame. The plugin writes them behind the game's own
// constants of the first and the last pass. The passes in between do not get those: main_prep hands the values on in the first texels
// of its layers, main_gather in those of its second output. The defines above are only what counts when nothing was handed over.
static float  Strength = RADIUS_SCALE, MaxRadius = MAX_RADIUS, HlGain = HL_GAIN, HlFrom = HL_THRESHOLD;
static int    Blades = BLADES;
static float  BladeRot = BLADE_ROT, Anamorphic = ANAMORPHIC, CatEye = CAT_EYE;
static float  DiscEdge = DISC_EDGE, Fringe = FRINGE, LookEdge = LOOK_EDGE, Gap = GAP;
static bool   FocusView = FOCUS_VIEW != 0;
static float  Frame = 0.0;                        // photo frame + 1, 0 = live view
static float2 Squash = 1.0;                       // squash applied to every tap offset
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
// Plain round discs are the usual case. RUN writes the pass out twice, and the compiler removes all the disc shaping from the second copy.
bool Shaped() { return Blades >= 3 || Anamorphic != 0.0 || CatEye != 0.0 || DiscEdge != 0.0 || Fringe != 0.0 || LookEdge != 0.0; }
#define RUN(pass) [branch] if (Shaped()) pass; else { Blades = 0; Anamorphic = CatEye = DiscEdge = Fringe = LookEdge = 0.0; Squash = 1.0; pass; }
#define LOOK_TEXELS 5
#define LOOK_UNIT   1024.0                        // stored this much smaller: nearly black, in case one is ever used as a colour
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

// weight of a tap by its own (undilated) CoC: 0 when in focus, 1 when clearly out of focus
float OwnMask(float ownCoc)
{
#if EDGE_FIX
    return saturate(ownCoc / EDGE_SOFT);
#else
    return ownCoc < 0.0 ? 0.0 : 1.0;                // < 0: a texel with the look settings
#endif
}

// polygon radius (1 at the corners' inscribed circle scale) for direction ang
float ShapeScale(float ang)
{
    float k = 1.0;
    [branch] if (Blades >= 3)
    {
        const float seg = TWO_PI / (float)max(Blades, 3);
        float a = ang - BladeRot;
        a = a - seg * floor(a / seg);              // 0..seg
        k = cos(seg * 0.5) / cos(a - seg * 0.5);
    }
    return k;
}
// the same for the place v in a disc (discs are upside down)
float ShapeAt(float2 v)
{
    float k = 1.0;
    [branch] if (Blades >= 3) k = ShapeScale(atan2(-v.y, -v.x - 1e-6));
    return k;
}

// direction of tap i on ring j (1-based); odd rings are offset by half a step
float RingAngle(uint j, uint i) { return TWO_PI * ((float)i + ((j & 1) ? 0.5 : 0.0)) / (6.0 * (float)max(j, 1)) + 0.35 * (float)j; }

#if CELLS
// A lamp shows up in frame n at the place of lens point n within its disc. If the frames only blurred that spot, the 25 spots
// would add up to a disc with a soft rim. So the spots share the disc: every place x in it belongs to the frames nearby
// (weights phi, divided by their sum), and nothing reaches past the rim. The average of all frames is then exactly the disc of the
// live view, with its rim, cat-eye and edge. MultiView.h (cell_samples) weights the frames by the size of their share.
static bool   s_cells = false;
static float2 s_point = 0.0;
#define LENS_ORDER(n) ((POINTS == 22 ? (n) * 3 + 5 : (n) * 7 + 6) % POINTS)      // see lens_order in MultiView.h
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
// q -> place in the whole disc, before the shape (length 1 = rim)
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

// light profile of one disc; q = offset from the disc centre in disc radii (before the squash)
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
        const float2 shift = (uv - 0.5) * float2(1.743, 0.981) * (1.1 * CatEye);      // length 1.1 x CatEye in the corners
        w *= saturate((1.0 - length(q - shift)) * max(tapR * 0.5, 2.0) + 0.5);
    }
    return w;
}
// mean of the profile over a disc (keeps the foreground's coverage right)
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

// ---------------------------------------------------------------- gather (first pass)
Texture2D<float4>   g_colorCoc : register(t0, space0);   // half-res colour (+CoC)
Texture2D<float2>   g_tileCoc  : register(t1, space0);   // dilated CoC (near, far)
RWTexture2D<float4> g_outReal  : register(u0, space0);
RWTexture2D<float4> g_outImag  : register(u1, space0);
void PutImag(uint2 px, float4 v)                  // the fill pass only uses .a, so the look settings travel in .rgb
{
    if (IsLookTexel(px)) v.rgb = LookTexel(px.x);
    g_outImag[px] = v;
}

// Near field with spread. Out: u0 = foreground colour x coverage, coverage; u1 = colour behind the foreground, search radius
void GatherNearSpread(uint2 px)
{
    const float2 texel  = g_c0.xy;
    const float2 uv     = (float2(px) + 0.5) * texel;
    const float4 centre = g_colorCoc.Load(int3(px, 0));
    const float  tileR  = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);

    // which blurred foreground can reach this pixel? coarse search over the largest possible radius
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
        // a tap stands for R^2/N of area and spreads its light over tapR^2
#if CELLS
        mean += DiscProfile(float2(c, s) * r01, uv, R);
#endif
        const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * min(R * R / ((float)RING_TAPS * tapR * tapR), 1.0)
                          * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);   // foreground discs are upside down: the cut is on the other side
        const float  hw   = w * (1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0));
        fg += tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * hw; fw += hw; cov += w;
        // clearly outside any foreground (dilated CoC = 0): what is behind it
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
    // barely blurred pixels keep their own colour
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
        g_outReal[px] = float4(saturate(v * 0.05), 0.0, 1.0, tile);   // R = CoC/20, G = 0, B = 1: easy to mask
        PutImag(px, float4(0.0, 0.0, 0.0, tile));
        return;
    }
#endif


#if BEHIND && SPREAD && FIELD
    // on a blurred foreground object: look past its edge for the background it hides. b* = sharp part, f* = blurred part of it
    float3 bCol = 0.0, fCol = 0.0; float bW = 0.0, fW = 0.0, fCoc = 0.0;
    const float nearR = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);
    [branch]
    if (nearR > 0.5 && !(centre.a > 0.0))
    {
        float2 ls; g_colorCoc.GetDimensions(ls.x, ls.y);
        uint ring = 1, slot = 0;
        float first = -1.0;                                 // the nearest visible part counts most: it continues behind the edge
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
            if (tap.a < 0.0) continue;                      // look settings
            if (first < 0.0) first = r01;
            const float  w   = exp2(-BEHIND_NEAR * (r01 - first));
            if (tap.a > 0.0) { fCol += tap.rgb * w; fCoc += tap.a * w; fW += w; } else { bCol += tap.rgb * (w / (1.0 + BEHIND_CALM * Luma(tap.rgb))); bW += w; }
        }
        if (fW > 0.0) tile = max(tile, fCoc / fW);
    }
    const float hidden = bW + fW;
    // averaged with bright spots held back, or a sharp light next to it would leave sparks
    if (bW > 0.0) bCol *= 1.0 / max(1.0 - BEHIND_CALM * Luma(bCol) / bW, 0.02);
#endif
    [branch]
    if (!(tile > 0.0))
    {
#if BEHIND && SPREAD && FIELD
        if (bW > 0.0) { g_outReal[px] = float4(bCol / bW, 0.0); PutImag(px, 0.0); return; }
#endif
        g_outReal[px] = float4(centre.rgb, 0.0);
        PutImag(px, float4(centre.rgb, 0.0));
        return;
    }

#if FAR_OWN && FIELD
    // a pixel in focus (own blur 0) still looks as far as the largest blur nearby, to find what is behind it
    const float radius = min((centre.a > 0.0 ? centre.a : tile) * Strength, MaxRadius);
#else
    const float radius = min(tile * Strength, MaxRadius);
#endif
    const float rot = Ign(px) * TWO_PI;

    // The tile CoC is dilated (3x3 max), so a sharp pixel next to a blurred one gets a large tile radius and
    // its colour would leak into the blur as a ghost copy of the silhouette. The layer's own alpha holds each
    // pixel's undilated CoC (pass 1): pixels in focus get weight 0. If that alpha were absent it reads 1.0,
    // the mask is then 1 everywhere and this degrades to the plain gather.
    float2 layerSize;
    g_colorCoc.GetDimensions(layerSize.x, layerSize.y);
    float  wc   = (1.0 + HlGain * max(Luma(centre.rgb) - HlFrom, 0.0)) * OwnMask(centre.a);
    float3 acc  = centre.rgb * wc;
    float  wsum = wc;
#if SOFT_BOOST
    // plain disc (acc, wsum); boosted light (bAcc) with its share of the soft disc (bSoft) and of a full one (bFull)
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
        const float  dist = r01 * radius;                       // in aperture-shape units
        const float2 suv  = saturate(uv + float2(c, s) * Squash * (dist * ShapeScale(ang)) * texel);

#if POINT_TAPS
        // one texel per tap: a bilinear tap straddling a sharp edge mixes the sharp colour with the
        // neighbour's out-of-focus CoC, so neither the CoC mask nor the highlight weight can reject it
        const float4 tap    = g_colorCoc.Load(int3(min(int2(suv * layerSize), int2(layerSize) - 1), 0));
#else
        const float4 tap    = g_colorCoc.SampleLevel(g_smp, suv, 0.0);
#endif
#if FAR_OWN && FIELD
        const float  tapR   = min(tap.a * Strength, MaxRadius);
#else
        const float  tapR   = min(FieldCoc(g_tileCoc.SampleLevel(g_smp, suv, 0.0)) * Strength, MaxRadius);
#endif
        float        cover  = saturate(tapR - dist + 1.0);     // scatter-as-gather: does the tap's disc reach us?
#if BEHIND_OUT && FIELD
        // what lies clearly behind a slightly blurred object is hidden by it; single sharp samples of it would sparkle there
        if (centre.a > 0.0) cover *= 1.0 - saturate((tap.a - centre.a) * Strength - 1.0) * smoothstep(1.3, 2.0, tap.a / centre.a);
#endif
#if LIGHT && FIELD
        const float  hw     = 1.0 + HlGain * max(min(Luma(tap.rgb), LIGHT_CAP) - HlFrom, 0.0);
#else
        const float  hw     = 1.0 + HlGain * max(Luma(tap.rgb) - HlFrom, 0.0);
#endif
        const float  q      = dist / max(tapR, 1.0);
#if SOFT_BOOST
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

    // nothing out of focus nearby (e.g. a sharp pixel ringed by sharp pixels): keep its own colour
#if SOFT_BOOST
#if BEHIND && SPREAD && FIELD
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
    if (s_cells) { const float k = wFlat / max(wsum, 1e-3); acc *= k; bAcc *= k; bSoft *= k; wsum = wFlat; }   // this frame's share of the disc: average 1
#endif
    float3 outc  = max(plain, (acc + bAcc + max(bFull - bSoft, 0.0) * plain) / max(wsum + bFull, 1e-3));
    wsum = wFlat;
#endif
#else
#if BEHIND && SPREAD && FIELD
    float3 outc = wsum > 1e-3 ? acc / wsum : fW > 0.0 ? fCol / fW : centre.rgb;
#else
    const float3 outc = wsum > 1e-3 ? acc / wsum : centre.rgb;
#endif
#endif
#if BEHIND && SPREAD && FIELD
    if (bW > 0.0) { outc = (outc * fW + bCol) / hidden; wsum *= fW / hidden; }
#endif
#if FAR_OWN && FIELD
    g_outReal[px] = float4(outc, radius / max(Strength, 1e-4));   // the fill pass uses the same size
#else
    g_outReal[px] = float4(outc, tile);
#endif
#if SOLID_DISC
    PutImag(px, float4(0.0, 0.0, 0.0, wsum / (float)RING_TAPS));   // total weight: lets the fill pass average exactly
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

// ---------------------------------------------------------------- fill (second pass)
Texture2D<float4>   f_real : register(t0, space0);   // gather result
Texture2D<float4>   f_imag : register(t1, space0);   // .a = the gather's total weight (SOLID_DISC)
Texture2D<float2>   f_tile : register(t2, space0);   // dilated CoC
RWTexture2D<float4> f_out  : register(u0, space0);

void Fill(uint2 px)
{
    const float2 texel = g_c0.xy;
    const float2 uv    = (float2(px) + 0.5) * texel;
#if SPREAD && !FIELD
    // out: premultiplied near layer; alpha = how much of the scene it hides
    float4 fg = f_real.Load(int3(px, 0));
    float4 bg = f_imag.Load(int3(px, 0));
    const float tileR = min(f_tile.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);
    [branch]
    if (bg.a > 0.0)
    {
        const float2 cell = FILL_CELL * bg.a / ((float)RINGS + 0.5) * texel;
        float4 fa = fg; float3 ba = bg.rgb; float ws = 1.0;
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
            ba += f_imag.SampleLevel(g_smp, suv, 0.0).rgb * w;
            ws += w;
        }
        fg = fa / ws;
        bg.rgb = lerp(bg.rgb, ba / ws, saturate((tileR - 2.0) / 4.0));
    }
#if BEHIND
    f_out[px] = fg;                                 // the composite puts the far layer behind it
    return;
#endif
    // on the object itself (and the texels next to it) the sharp scene must not show: put the filled-in colour behind
    const float z = saturate(tileR - 0.5) * (1.0 - fg.a);
    f_out[px] = float4(fg.rgb + bg.rgb * z, fg.a + z);
    return;
#endif
    float3 col = f_real.SampleLevel(g_smp, uv, 0.0).rgb;
    float known = 0.0;                                  // how much light went into this pixel, 0 = nothing out of focus here (PART 4)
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
        // small disc over one lattice cell, smooth falloff. Weighted by each neighbour's gather weight, so the two passes
        // together equal one highlight-weighted disc, and neighbours with nothing out of focus (weight 0) add nothing.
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
    f_out[px] = float4(col, known);
}

[numthreads(16, 16, 1)]
void main_fill(uint3 tid : SV_DispatchThreadID)
{
    LookFromTexels(f_imag);
    RUN(Fill(tid.xy))
}

// ---------------------------------------------------------------- prep (replaces the game's downsample + CoC pass)
// The game's own pass builds each half-res texel from a 4x4 full-res footprint of colour but only ONE depth
// sample. At a silhouette, a texel then holds the sharp subject's colour labelled with the background's blur
// size, and the blur smears that colour outward as a ghost copy of the edge (worst on bright, rim-lit edges).
// Here every full-res sample gets its own CoC: the far layer only takes out-of-focus (far) samples, the near
// layer only near ones, each as the plain 2x2 mean of its own samples (the game's 5-tap tent reaches one full-res
// pixel past the depth footprint, so background texels touching a rim-lit edge would still carry its colour).
#ifndef PREP_SPLIT
#define PREP_SPLIT 1            // 0 = exact copy of the game's pass (for A/B)
#endif
#ifndef PREP_TENT
#define PREP_TENT 0             // 1 = game's 4x4 colour tent where all 4 samples agree (reaches 1 px past the depth footprint -> rim colour leaks, speckled halo); 0 = 2x2 mean of the layer's own samples
#endif
#ifndef PREP_ERODE
#define PREP_ERODE (EDGE_FIX && !LENS_COC)      // 1 = far-layer alpha (tap weight) drops to 0 when any depth texel within +-2 (4x4 block) is not far; on with Clean edges
#endif

cbuffer SPC : register(b12, space0) { float4 g12[157]; };   // engine SharedPixelConsts; rows 25/26 = depth -> view z
SamplerState         p_pt     : register(s0, space0);
SamplerState         p_lin    : register(s1, space0);
Texture2D<float>     p_depth  : register(t0, space0);
Texture2D<float4>    p_colour : register(t1, space0);
RWTexture2D<float4>  p_near   : register(u0, space0);
RWTexture2D<float4>  p_far    : register(u1, space0);
RWTexture2D<float2>  p_coc    : register(u2, space0);

#define OWN_LENS (g_c2.w < 0.0)
#define ZONE     g_c2.z
// blur amount in front of (x) and behind (y) the focus zone for view distance z, before the CoC -> texel scale g_c2.y
float2 NearFar(float z)
{
    float2 nf;
    // Normal case: a real lens (blur grows with 1 - F / z) with a zone of width ZONE around the focus kept sharp. The plugin
    // wrote the values (set_lens in DofConstants.h): c1.y = focus, c1.z = c2.x = blur at infinity, c2.z = zone.
    [branch] if (OWN_LENS)
    {
        const float c = 1.0 - g_c1.y / max(z, 0.02);
        nf = float2(-c - ZONE, (c - ZONE) / (1.0 - ZONE)) * g_c1.z;
    }
    else
    {
    // Fallback when the plugin could not write them.
    // The game's focus constants for focus distance F and f-number N: near limit c1.y = 0.8 F, far limit c1.w = 1.2 F,
    // far slope c1.z = 1 / N per metre, near slope c1.x = max(1 / (0.8 F), 1 / N). FOCUS_SHARP replaces the 0.2.
    const float F = 0.5 * (g_c1.y + g_c1.w);   // middle of the sharp zone (autofocus moves both limits a little)
    const float n0 = F * (1.0 - FOCUS_SHARP), f0 = F * (1.0 + FOCUS_SHARP);
    // A slope per metre leaves close-ups almost flat: below 2 m ease into a real lens, where blur grows with
    // (z - F) / z. The factor 5 matches the game's own far blur at 2.7 m, f/4.
    const float lens = (z - f0) * 5.0 * g_c1.z / max(z, 0.02);
    const float farC = lerp(lens, (z - f0) * g_c1.z, saturate(F - 1.0));
    nf = float2((n0 - z) * g_c1.x, farC);
    }
    // Nothing far away gets a larger disc than infinity, but something close in front of the focus does (nearer than half the
    // focus distance): only the largest allowed radius stops it. In photos the camera moves over the whole lens, so a smaller
    // blur per frame would leave gaps between the lens points.
    return clamp(nf, 0.0, float2(OWN_LENS ? max(g_c2.x, MaxRadius / max(Strength * g_c2.y, 1e-3)) : g_c2.x, g_c2.x));
}
float4 NearC4(float4 z) { return float4(NearFar(z.x).x, NearFar(z.y).x, NearFar(z.z).x, NearFar(z.w).x) * g_c2.y; }
float4 FarC4(float4 z)  { return float4(NearFar(z.x).y, NearFar(z.y).y, NearFar(z.z).y, NearFar(z.w).y) * g_c2.y; }

float4 ViewZ(float4 d)
{
    return 1.0 / max((d * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7);
}

// Frames of a moving-camera photo: every frame is seen from another point of the lens, so everything off the focus distance
// moves: by SHIFT * (1 - F / z). That blurs the sharp zone too. So the zone is moved back in every frame, and what lies
// outside keeps exactly the movement that its blur size asks for.
#ifndef PART
#define PART 0                  // composite: 1 = blurred background, 2 = sharp picture, 3 = foreground, 4 = their shares; 0 = the finished picture
#endif
#ifndef KEEP_ZONE
#define KEEP_ZONE LENS_COC
#endif
#define SHIFT float2(g_c1.x, g_c1.w)
// how far (in units of SHIFT) a surface at depth z sits from where it belongs
float ZoneMove(float z)
{
    const float c = 1.0 - g_c1.y / max(z, 0.02);
    return c > ZONE ? c - (c - ZONE) / (1.0 - ZONE) : c < -ZONE ? -ZONE : c;
}
#ifndef ZONE_RIM
#define ZONE_RIM 0              // 1 = for pictures whose edges are already smoothed. The frames of a photo have hard edges
#endif
// nearest surface within one pixel: the soft rim of a hair strand has the background's depth but belongs to the strand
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
// where to read the picture for output position uv: walk along SHIFT and take the nearest surface that lands on uv
float2 ZoneUv(Texture2D<float> depth, float2 uv)
{
#if KEEP_ZONE
    float2 sz; depth.GetDimensions(sz.x, sz.y);
    const float len = length(SHIFT * sz);                 // pixels
    float2 o = uv;
    [branch] if (OWN_LENS && len * ZONE >= 0.1)
    {
    const int   n = clamp((int)ceil(len * ZONE * 2.0), 1, 40);
    const float dt = ZONE / n, tol = max(0.75, len * dt * 0.75);
    float bestZ = 1e9, best = 0.0, farC = -1e9, farOff = 1e9, far = 0.0;
    [loop] for (int i = -n; i <= n; ++i)
    {
        const float t = i * dt, z = NearZ(depth, uv + SHIFT * t, 1.0 / sz), m = ZoneMove(z);
        // the farthest surface on the way, read where it is really visible, as close as possible to where it belongs
        const float c = 1.0 - g_c1.y / max(z, 0.02), off = abs(m - t);
        if (c > farC + 0.05 || (c > farC - 0.05 && off < farOff)) { farC = max(farC, c); farOff = off; far = t; }
        [branch] if (abs(m - t) * len <= tol && z < bestZ)
        {
            // the same surface must really be there
            const float z2 = NearZ(depth, uv + SHIFT * m, 1.0 / sz);
            if (abs(g_c1.y / max(z2, 0.02) - g_c1.y / max(z, 0.02)) * len < 1.0) { bestZ = z; best = m; }
        }
    }
    o = uv + SHIFT * (bestZ < 1e8 ? best : far);          // nothing lands here: it was hidden behind an edge, use the background
    }
    return o;
#else
    return uv;
#endif
}
// Catmull-Rom, limited to the 4 nearest pixels: moving a picture by a part of a pixel must not soften it
// Next to an edge (another surface among those 4) the nearest pixel is taken as it is, or the sharp background would leak in.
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

#ifdef ZONE_TEST              // tests/zone.sh: only the moved-back picture
[numthreads(8, 8, 1)]
void main_zone(uint3 tid : SV_DispatchThreadID)
{
    float2 sz; p_colour.GetDimensions(sz.x, sz.y);
    p_far[tid.xy] = float4(SampleCrisp(p_colour, p_depth, ZoneUv(p_depth, (float2(tid.xy) + 0.5) / sz)), 1.0);
}
#endif

[numthreads(16, 16, 1)]
void main_prep(uint3 tid : SV_DispatchThreadID)
{
    LookFromPlugin();
    const float2 st = g_c0.xy / g_c3.xy;                  // full-res uv footprint of one half-res texel
    float2 p = float2(tid.xy);
#if KEEP_ZONE
    {
        // whole pixels only, so the 2x2 reads below stay aligned
        const float2 u0 = (p + 0.5) * st;
        float2 csz; p_colour.GetDimensions(csz.x, csz.y);
        p += round((ZoneUv(p_depth, u0) - u0) * csz) / csz / st;
    }
#endif
    const float2 uv = (p + 0.5) * st;

    // the game's colour filter: centre + 4 corners, each bilinear (a 2x2 box) -> smooth 4x4 tent
    const float3 tent = 0.2 * (p_colour.SampleLevel(p_lin, uv, 0).rgb
                            + p_colour.SampleLevel(p_lin, (p + 1.0) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, float2(p.x, p.y + 1.0) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, float2(p.x + 1.0, p.y) * st, 0).rgb
                            + p_colour.SampleLevel(p_lin, p * st, 0).rgb);

    const float4 z     = ViewZ(p_depth.GatherRed(p_pt, uv));
    const float4 nearC = NearC4(z);
    const float4 farC  = FarC4(z);

#if PREP_SPLIT
    // the 4 colour texels in the same order as the depth Gather
    const float4 r = p_colour.GatherRed(p_pt, uv), g = p_colour.GatherGreen(p_pt, uv), b = p_colour.GatherBlue(p_pt, uv);
    float4 wf = saturate(farC / EDGE_SOFT);
#if FAR_OWN
    {
        // a texel on the edge of a slightly blurred object takes that object only, never a mix with the background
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
        if (sf < 3.999 || !PREP_TENT) farCol = float3(dot(wf, r), dot(wf, g), dot(wf, b)) / sf;   // mixed texel: far samples only
#if PREP_ERODE
        {
            // one DEPTH texel: in live view depth is the render-res buffer (e.g. 1280x720, jittered per frame) while
            // colour is the upscaled 4K image, so the depth edge can sit ~1 depth texel off the colour edge
            float2 dsz; p_depth.GetDimensions(dsz.x, dsz.y);
            const float2 o = 1.0 / dsz;
            float4 m = wf;
            float  nearest = farA;                          // smallest blur within one depth texel
            [unroll] for (int k = 0; k < 4; ++k)
            {
                const float2 d = float2((k & 1) ? 1.0 : -1.0, (k & 2) ? 1.0 : -1.0);
                const float4 zk = ViewZ(p_depth.GatherRed(p_pt, uv + d * o));
                const float4 ck = FarC4(zk);
                m = min(m, saturate(ck / EDGE_SOFT));
                nearest = min(nearest, min(min(ck.x, ck.y), min(ck.z, ck.w)));
            }
            const float own = farA;
            farA *= min(min(m.x, m.y), min(m.z, m.w));
#if FAR_OWN
            // the same next to a much less blurred object: this texel may carry the object's colour
            {
                const float e = saturate((own - nearest) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, nearest / max(own, 1e-4)));
                float2 csz; p_colour.GetDimensions(csz.x, csz.y);
                // photo frames have full-resolution depth: there the texel simply counts as part of the object, if that is
                // visibly blurred itself
                const float p = dsz.x > csz.x * 0.9 ? smoothstep(1.0, 3.0, nearest * Strength) : 0.0;
                farA = lerp(farA * (1.0 - e), lerp(own, nearest, e), p);
            }
#endif
        }
#endif
    }
    if (sn > 1e-4)
    {
        nearA = max(max(nearC.x, nearC.y), max(nearC.z, nearC.w));
        if (sn < 3.999 || !PREP_TENT) nearCol = float3(dot(wn, r), dot(wn, g), dot(wn, b)) / sn;
    }
    float nearMax = max(max(nearC.x, nearC.y), max(nearC.z, nearC.w));
#if SPREAD
    // plain 2x2 mean where nothing is near (the tent would pick up the object's colour across its edge), and widen the
    // near zone by +-2 depth texels: in live view the depth edge is jittered against the colour edge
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
    if (IsLookTexel(tid.xy)) p_far[tid.xy] = p_near[tid.xy] = float4(LookTexel(tid.x), -1.0);     // for the next passes; alpha -1 = never used as a colour
}

// ---------------------------------------------------------------- composite (replaces the game's full-res DoF composite, VS 0a36 + PS 91c3)
// The game blends   out = lerp(scene, far, pow(farC, 1/16)),  then  lerp(out, near, pow(nearC, 1/16)),
// with farC/nearC computed per output pixel from the depth buffer. pow(c, 1/16) is nearly a step, so the depth
// buffer alone decides, pixel by pixel, what stays sharp. In live view the depth buffer is the render-res one
// (e.g. 1280x720 under FSR Ultra Performance, jittered every frame) while the colour is the upscaled 4K image:
// the in-focus mask is then made of 3x3 blocks that crawl every frame, so thin, dithered edges (hair) show sharp
// background dots around them and lose strand pixels to the blurred layer.
// Fix (COMPOSITE_FIX): when depth is coarser than the colour, upsample the MASK (not the depth) with a joint
// bilateral filter guided by the full-res colour: each nearby depth texel votes with its mask value, weighted by
// distance and by how close the colour at that texel is to this pixel's colour. Where depth and colour have the
// same size (high-res Space captures) the game's exact formula is used.
#ifndef COMPOSITE_FIX
#define COMPOSITE_FIX EDGE_FIX
#endif
#ifndef JBU_SIGMA
#define JBU_SIGMA 0.35          // colour distance (log2 units per channel) at which a texel's vote falls to ~60%
#endif
#ifndef JBU_RADIUS
#define JBU_RADIUS 2.0          // spatial reach in depth texels
#endif

#ifndef EDGE_WIDE
#define EDGE_WIDE 1.0            // 0 = off
#endif

#ifndef NO_LEAK
#define NO_LEAK SOLID_DISC      // 1 = clearly blurred pixels take the blurred layer fully; the game's pow(c, 1/16) stays a few percent
                                // below 1 there, which lets sharp sparks and lines show through the discs
#endif
#ifndef LEAK_FULL
#define LEAK_FULL 0.25          // share of the maximum blur at which the blend is complete
#endif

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
    // the game's fullscreen triangle (posuv tables of VS 0a36)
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

float ViewZ1(float d) { return 1.0 / max((d * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7); }

// x = far blend, y = near blend, exactly as the game computes them for one depth value
float2 CompMask(float z, float wide = 0.0)
{
    const float2 nf = NearFar(z);
    const float nearC = nf.x, farC = nf.y;
    float2 m = float2(pow(abs(farC), 0.0625), pow(abs(nearC), 0.0625));
#if NO_LEAK
    m = max(m, pow(saturate(float2(farC, nearC) / max(g_c2.x * LEAK_FULL, 1e-6)), 0.0625));
#endif
#if FAR_OWN
    // the blurred layer has half the resolution: below about one of its texels of blur the full picture is the better one
    m.x = smoothstep(lerp(0.4, 2.0, wide), lerp(1.5, 6.0, wide), farC * g_c2.y * Strength);
#endif
    return m;
}

float3 Guide(float3 c) { return log2(1.0 + max(c, 0.0) * 4.0); }

float4 main_composite(CompVSOut i) : SV_Target
{
    LookFromPlugin();
    const float2 uv = i.uv;
#if KEEP_ZONE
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
#if COMPOSITE_FIX
    float2 dsz, ssz;
    c_depth.GetDimensions(dsz.x, dsz.y);
    c_scene.GetDimensions(ssz.x, ssz.y);
    [branch]
    if (dsz.x < ssz.x * 0.9)
    {
        const float2 p = uv * dsz - 0.5;
        const float2 b = floor(p);
        const float2 f = p - b;
        const float3 gc = Guide(scene);
        const int2 hi = int2(dsz) - 1;
        float2 acc = 0.0;
        float  ws = 0.0, wsSpatial = 0.0;
        float2 accSpatial = 0.0;
        // A slightly blurred object in front of a much more blurred background: the blurred layer cuts its edge along the
        // coarse depth (stairs), so near that edge the full picture is used up to a larger blur.
        float4 za[4]; float farMax = 0.0;
        [unroll] for (int k = 0; k < 4; ++k)
        {
            za[k] = ViewZ(c_depth.GatherRed(p_pt, (b + float2((k & 1) ? 2.0 : 0.0, (k & 2) ? 2.0 : 0.0)) / dsz));
            const float4 fc = FarC4(za[k]); farMax = max(farMax, max(max(fc.x, fc.y), max(fc.z, fc.w)));
        }
        [unroll] for (int y = -1; y <= 2; ++y)
        [unroll] for (int x = -1; x <= 2; ++x)
        {
            const int2  t  = clamp(int2(b) + int2(x, y), 0, hi);
            const float zt = ViewZ1(c_depth.Load(int3(t, 0)));
            const float2 mt = CompMask(zt, EDGE_WIDE * smoothstep(2.0, 4.0, farMax / max(NearFar(zt).y * g_c2.y, 1e-4)));
            const float2 d  = abs(float2(x, y) - f);
            const float  sp = saturate(1.0 - d.x / JBU_RADIUS) * saturate(1.0 - d.y / JBU_RADIUS);
            const float3 g  = Guide(c_scene.SampleLevel(p_lin, (float2(t) + 0.5) / dsz, 0.0).rgb);
            const float3 dg = g - gc;
            const float  w  = sp * exp(-dot(dg, dg) / (2.0 * JBU_SIGMA * JBU_SIGMA));
            acc += w * mt; ws += w;
            accSpatial += sp * mt; wsSpatial += sp;
        }
        m = ws > 1e-4 ? acc / ws : accSpatial / max(wsSpatial, 1e-6);
    }
#endif
#if PART
    // a small blur cannot spread the light of a one-frame spark: up to there the blurred layer is averaged like the sharp picture
    float big = smoothstep(SMALL_BLUR, 2.5 * SMALL_BLUR, NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).y * g_c2.y * Strength);
#endif
#if SPREAD && BEHIND
    // on a blurred foreground object the sharp picture must not show through its soft edge: there the far layer holds what is behind it
    {
        float n = NearFar(ViewZ1(c_depth.SampleLevel(p_pt, suv, 0.0).x)).x;
#if COMPOSITE_FIX
        if (dsz.x < ssz.x * 0.9)                            // live view: the coarse depth edge can sit a texel off the colour edge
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
    // a photo frame's layers one by one, for the average in real light (src/Light.h)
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
#if SPREAD
    o = o * (1.0 - saturate(nearL.a)) + nearL.rgb;      // the layer brings its own coverage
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
