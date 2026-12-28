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
    const float4 r = p_colour.GatherRed(p_pt, uv), g = p_colour.GatherGreen(p_pt, uv), b = p_colour.GatherBlue(p_pt, uv), lift = Raise(r, g, b), wn = saturate(nearC / EDGE_SOFT);
    const float  sn = dot(wn, 1.0); float3 farCol = Sum(0.25 * lift, r, g, b), nearCol = sn > 1e-4 ? Sum(wn * lift, r, g, b) / sn : farCol;
    float nearA = NearCoc(sn > 1e-4 ? max(max(nearC.x, nearC.y), max(nearC.z, nearC.w)) : 0.0), farA = 0.0; bool lit = false, on = false; Shares = 1.0;

    float4 wf = saturate(farC / EDGE_SOFT);
    const float4 f4 = wf > 0.0 ? farC : 1e6; const float least = min(min(f4.x, f4.y), min(f4.z, f4.w));
    wf *= 1.0 - smoothstep(1.0, 3.0, least * Strength) * saturate((farC - least) * Strength - 1.0) * (1.0 - smoothstep(0.35, 0.7, least / max(farC, 1e-4)));
    const float sf = dot(wf, 1.0);
    if (sf > 1e-4) farCol = Sum(wf * lift, r, g, b) / sf;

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
                const float4 up = Raise(cr, cg, cb); fore += float4(Sum(wa * up, cr, cg, cb), dot(wa, 1.0)); back += float4(Sum(wb * up, cr, cg, cb), dot(wb, 1.0));
                seen += w * float2(dot((1.0 - far_) * (at >= from), 0.25), dot(far_, 0.25));
            }
            const float4 lum = 1.0 / (1.0 + 8.0 * (r * 0.2126 + g * 0.7152 + b * 0.0722)), wa = mid * mid * lerp(lum * lum, 1.0, mid > 0.95), wb = open * open;
            fore += float4(Sum(wa * lift, r, g, b), dot(wa, 1.0)); back += float4(Sum(wb * lift, r, g, b), dot(wb, 1.0));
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
                const float3 gc = FitGuide(Sum(wf, r, g, b) / sf); float2 acc = 0.0; float high = -1e3;
                [loop] for (int i = 0; i < 16; ++i)
                {
                    const int2 at = int2(i & 3, i >> 2) - 1; const float3 c = p_colour.SampleLevel(p_lin, (b0 + float2(at) + 0.5) / dsz, 0).rgb; const float w = FitWeight(FitGuide(c), gc), f = saturate(Pick(at.x + 2, at.y + 2) / (Strength * EDGE_SOFT));
                    acc += w * float2(f, 1.0); if (f < 0.5) high = max(high, Luma(c));
                }
                const float4 settled = HAIR_STILL && HAIR_EDGE(had) > 0 && HAIR_SEEN(had) >= PAST_YOUNG ? smoothstep(0.8, 0.95, saturate(1.0 - float4(HAIR_COVER(had)) / float(SHARE_TOP))) : 0.0, keep = max(settled, max(Unlike(r * 0.2126 + g * 0.7152 + b * 0.0722, high, 4.0, 5.0), Unlike(r * 0.2126 + g * 0.7152 + b * 0.0722, high, 0.5, 1.5) * (HAIR_EDGE(had) > 0 ? smoothstep(0.5, 0.9, saturate(1.0 - float4(HAIR_COVER(had)) / float(SHARE_TOP))) : 1.0))), wk = wf * keep;
                if (dot(wk, 1.0) > 1e-3) farCol = Sum(wk * lift, r, g, b) / dot(wk, 1.0);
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
    PutLayers(tid, float2(nearMax, farMax), float4(nearCol, nearA), float4(farCol, farA));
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
            return;
        }
    }
#endif

    const float3 tent = 0.2 * (Lit(p_colour.SampleLevel(p_lin, uv, 0).rgb)
                            + Lit(p_colour.SampleLevel(p_lin, (p + 1.0) * st, 0).rgb)
                            + Lit(p_colour.SampleLevel(p_lin, float2(p.x, p.y + 1.0) * st, 0).rgb)
                            + Lit(p_colour.SampleLevel(p_lin, float2(p.x + 1.0, p.y) * st, 0).rgb)
                            + Lit(p_colour.SampleLevel(p_lin, p * st, 0).rgb));

    const float4 z     = ViewZ(p_depth.GatherRed(p_pt, uv));
    const float4 nearC = NearC4(z);
    const float4 farC  = FarC4(z);

#if PREP_SPLIT
    const float4 r = p_colour.GatherRed(p_pt, uv), g = p_colour.GatherGreen(p_pt, uv), b = p_colour.GatherBlue(p_pt, uv), lift = Raise(r, g, b);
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
        farCol = Sum(wf * lift, r, g, b) / sf;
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
                const float3 gc = FitGuide(Sum(wf, r, g, b) / sf);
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
                if (dot(wk, 1.0) > 1e-3) farCol = Sum(wk * lift, r, g, b) / dot(wk, 1.0);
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
        nearCol = Sum(wn * lift, r, g, b) / sn;
    }
    float nearMax = max(max(nearC.x, nearC.y), max(nearC.z, nearC.w));
#if SPREAD
    if (sn <= 1e-4) nearCol = Sum(0.25 * lift, r, g, b);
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
                    const Hair h = HairMask(p_depth, p_colour, uv, dsz, Sum(0.25, r, g, b), false, blurMax, true);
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
                    const float4 up = Raise(cr, cg, cb); fore += float4(Sum(wa * up, cr, cg, cb), dot(wa, 1.0)); back += float4(Sum(wb * up, cr, cg, cb), dot(wb, 1.0));
                    seen += w * float2(dot((1.0 - q) * (d9[i] >= least), 0.25), dot(q, 0.25));
                }
                const float4 lum = 1.0 / (1.0 + 8.0 * (r * 0.2126 + g * 0.7152 + b * 0.0722)), wa = mid * mid * lerp(lum * lum, 1.0, mid > 0.95 && !one), wb = open * open;
                fore += float4(Sum(wa * lift, r, g, b), dot(wa, 1.0)); back += float4(Sum(wb * lift, r, g, b), dot(wb, 1.0));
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
    PutLayers(tid.xy, float2(nearMax, max(max(farC.x, farC.y), max(farC.z, farC.w))), float4(nearCol, nearA), float4(farCol, farA));
#else
    PutLayers(tid.xy, float2(nearC.x, farC.x), float4(tent, nearC.x), float4(tent, farC.x));
#endif
}


