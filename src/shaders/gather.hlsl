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
    float  bw = 0.0, cov = 0.0, mean = 0.0, behind = 0.0;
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
            const float  tapR = RadiusOf(tap.a, R);
    #if CELLS
            mean += DiscProfile(float2(c, s) * r01, uv, R);
    #endif
            const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * ShareOf(tap.a) * min(R * R / ((float)37 * tapR * tapR), 1.0)
                              * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);
            fg += tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * w; cov += w; if (IsBehind(tap.a)) behind += w;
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
            const float  tapR = RadiusOf(tap.a, R);
    #if CELLS
            mean += DiscProfile(float2(c, s) * r01, uv, R);
    #endif
            const float  w    = saturate(tapR - dist + 1.0) * OwnMask(tap.a) * ShareOf(tap.a) * min(R * R / ((float)RING_TAPS * tapR * tapR), 1.0)
                              * DiscProfile(float2(c, s) * (dist / tapR), uv, tapR);
            const float3 lit  = tap.rgb * FringeTint2(float2(c, s) * (dist / tapR)) * w;
            fg += lit; cov += w; if (IsBehind(tap.a)) behind += w;
            hidden += float4(lit, w) * (1.0 - tapR / R) * (1.0 - tapR / R);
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
    hidden *= saturate((cov - whole) / max(hidden.w, 1e-4));
    fg  = cov > 1e-6 ? (fg - hidden.rgb) / (cov - hidden.w) : centre.rgb;
    cov = saturate(cov / whole);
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
    float3 bCol = 0.0, fCol = 0.0; float bW = 0.0, fW = 0.0, fAll = 0.0, fCoc = 0.0; float4 own = float4(centre.rgb, 1.0);
    const float nearR = min(g_tileCoc.SampleLevel(g_smp, uv, 0.0).x * Strength, MaxRadius);
    [branch]
    if (nearR > 0.5 && !(centre.a > 0.0))
    {
        float2 ls; g_colorCoc.GetDimensions(ls.x, ls.y);
        uint ring = 1, slot = 0;
        float first = -1.0;
        const float reach = nearR + 3.0;
        const float wider = HAIR ? 1.2 * nearR / reach : 0.0;
        const bool  average = LENS_COC && LikeLive();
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
            const bool covered = LikeLive() ? over * Strength > 0.5 * nearR : over > 0.0;
            if (covered && !average) continue;
            const float4 tap = g_colorCoc.Load(int3(min(int2(suv * ls), int2(ls) - 1), 0));
            if (covered || (tap.a < 0.0 && !(LikeLive() && over > 0.0))) { if (average && r01 * reach <= nearR) own += float4(tap.rgb, 1.0); continue; }
            if (first < 0.0) first = r01;
            const float  w   = exp2(-BEHIND_NEAR * (r01 - first));
            if (tap.a > 0.0) { const float f = w / (1.0 + tap.a * Strength); fCol += tap.rgb * f; fCoc += tap.a * f; fW += f; fAll += w; }
            else { bCol += tap.rgb * (w / (1.0 + BEHIND_CALM * Luma(tap.rgb))); bW += w; }
        }
        if (fW > 0.0) tile = max(tile, fCoc / fW);
    }
    own.rgb /= own.a;
    if (bW > 0.0) fAll = lerp(fAll, fW, saturate(3.0 * bW / (bW + fAll)));
    const float hidden = bW + fAll;
    if (bW > 0.0) bCol *= 1.0 / max(1.0 - BEHIND_CALM * Luma(bCol) / bW, 0.02);
#endif
    [branch]
    if (!(tile > 0.0))
    {
#if SPREAD && FIELD
        if (nearR > 0.5) { g_outReal[px] = float4(bW > 0.0 ? bCol / bW : own.rgb, 0.0); PutKnown(px, LikeLive() ? ONLY_BEHIND : 0.0, LikeLive() && centre.a < 0.0 && !(bW > 0.0)); return; }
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
    float  wsum = OwnMask(centre.a), flat = wsum;
    float3 acc  = centre.rgb * wsum;
#if CELLS
    {
        const float k = DiscProfile(float2(0.0, 0.0), uv, radius);
        wsum *= k; acc *= k;
    }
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
        const float  q      = dist / max(tapR, 1.0);
        cover *= OwnMask(tap.a);
        const float  w      = cover * DiscProfile(float2(c, s) * -q, uv, tapR);
        acc  += tap.rgb * FringeTint2(float2(c, s) * -q) * w;
        wsum += w; flat += cover;
    }

#if SPREAD && FIELD
    float3 outc = wsum > 1e-3 ? acc / wsum : fW > 0.0 ? fCol / fW : own.rgb;
#else
    float3 outc = wsum > 1e-3 ? acc / wsum : centre.rgb;
#endif
#if LENS_COC
    wsum = flat;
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
    if (LikeLive() && hidden > 0.0 && wsum < BEHIND_FEW * (float)RING_TAPS) wsum = (wsum / (BEHIND_FEW * (float)RING_TAPS) - 1.0) * (float)RING_TAPS / BEHIND_UNIT;
    const bool none = LikeLive() && nearR > 0.5 && !(centre.a > 0.0) && hidden <= 0.0 && wsum <= 1e-3, lone = none && centre.a < 0.0;
    if (none) wsum = ONLY_BEHIND * (float)RING_TAPS;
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

