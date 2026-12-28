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
    const float3 raw = any(suv != uv) ? SampleCrisp(c_scene, c_depth, suv) : c_scene.Sample(p_pt, uv).rgb;
#else
    const float2 suv = uv;
    const float3 raw = c_scene.Sample(p_pt, uv).rgb;
#endif
    const float3 scene = Lit(raw);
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
        else if (!packed) { const Hair h = HairMask(c_depth, c_scene, uv, dsz, raw, false, -1e6, true); m = h.m; step = h.step; }
#else
        m = HairMask(c_depth, c_scene, uv, dsz, raw, false, -1e6, true).m;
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
    return float4(m.x * big, fg.a, max(farA.a, UNSEEN * saturate(4.0 - 4.0 * Move)), 1.0);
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
