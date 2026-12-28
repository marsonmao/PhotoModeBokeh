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
    const float  top = max(MAX_COC, MaxRadius / max(Strength * COC_TEXELS, 1e-3));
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

