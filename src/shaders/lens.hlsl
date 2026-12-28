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

