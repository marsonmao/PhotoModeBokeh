#if SEE
RWByteAddressBuffer g_see : register(u5, space77);
#define SEE_FRESH 0
#define SEE_USED 4
#define SEE_FULL 56
#define SEE_LEVELS 4
#define SEE_TILE 16
#define SEE_TAPS 96
#define SEE_CLOSE 4.0
#if LENS_COC
#define SEE_SAMPLER p_lin
#else
#define SEE_SAMPLER p_pt
#endif
static uint2 s_small, s_full, s_tiles;
static uint s_pitch4, s_pitch1, s_atPicture, s_atLayer, s_atDistance, s_atLevels, s_atTiles, s_atSpread, s_atFull,
	s_room;
void SeeHeader()
{
	const uint4 a = g_see.Load4(8), b = g_see.Load4(24), c = g_see.Load4(40);
	s_small = a.xy;
	s_pitch4 = a.z;
	s_pitch1 = a.w;
	s_atPicture = b.x;
	s_atLayer = b.y;
	s_atDistance = b.z;
	s_atLevels = b.w;
	s_atTiles = c.x;
	s_atSpread = c.y;
	s_atFull = c.z;
	s_room = c.w;
	s_tiles = (s_small + SEE_TILE - 1) / SEE_TILE;
	p_colour.GetDimensions(s_full.x, s_full.y);
}
bool SeeUsed() { return g_see.Load(SEE_USED) != 0; }

float4 Unpack4(uint2 v) { return float4(f16tof32(v), f16tof32(v >> 16)).xzyw; }
uint2 Pack4(float4 v)
{
	v = clamp(v, -65000.0, 65000.0);
	return f32tof16(v.xz) | f32tof16(v.yw) << 16;
}
uint2 InSmall(int2 p) { return uint2(clamp(p, 0, int2(s_small) - 1)); }
float4 SmallPicture(uint2 p) { return Unpack4(g_see.Load2(s_atPicture + p.y * s_pitch4 + p.x * 8)); }
float4 SmallLayer(uint2 p) { return Unpack4(g_see.Load2(s_atLayer + p.y * s_pitch4 + p.x * 8)); }
float SmallDistance(uint2 p) { return asfloat(g_see.Load(s_atDistance + p.y * s_pitch1 + p.x * 4)); }

struct Glow
{
	float4 light;
	float distance, hidden;
};
uint2 LevelSize(uint level) { return (s_small + (1u << level) - 1) >> level; }
uint LevelAt(uint level, uint2 p)
{
	uint at = s_atLevels;
	for (uint i = 0; i < level; ++i)
	{
		const uint2 n = LevelSize(i);
		at += n.x * n.y * 16;
	}
	return at + (p.y * LevelSize(level).x + p.x) * 16;
}
Glow GlowAt(uint level, int2 p)
{
	const uint4 v = g_see.Load4(LevelAt(level, uint2(clamp(p, 0, int2(LevelSize(level)) - 1))));
	Glow g;
	g.light = Unpack4(v.xy);
	g.distance = asfloat(v.z);
	g.hidden = asfloat(v.w);
	return g;
}
void PutGlow(uint level, uint2 p, Glow g)
{
	g_see.Store4(LevelAt(level, p), uint4(Pack4(g.light), asuint(g.distance), asuint(g.hidden)));
}

float2 HalfSize()
{
	float2 n;
	p_near.GetDimensions(n.x, n.y);
	return n;
}
float SmallPerHalf() { return s_small.x * TEXEL.x / USED_PART.x; }
float BlurOf(float distance)
{
	const float2 nf = NearFar(ViewZ1(distance)) * COC_TEXELS * Strength;
	return min(max(nf.x, nf.y), MaxRadius);
}
float Softness(float blur) { return smoothstep(0.5, 1.5, blur * SmallPerHalf()); }
float2 ZoneShift(float distance)
{
#if LENS_COC
	return OWN_LENS ? SHIFT * ZoneMove(ViewZ1(distance)) : 0.0;
#else
	return 0.0;
#endif
}

[numthreads(1, 1, 1)]
void main_see_start()
{
	LookFromPlugin();
	SeeHeader();
	uint2 depth;
	p_depth.GetDimensions(depth.x, depth.y);
	const bool used = g_see.Load(SEE_FRESH) == 1 && all(depth == s_small) && all(s_full >= s_small) &&
		s_full.x * s_full.y <= s_room && OWN_LENS && LOOK_VALID && !FocusView;
	g_see.Store2(0, uint2(0, used ? 1 : 0));
	g_see.Store2(SEE_FULL, s_full);
}

[numthreads(8, 8, 1)]
void main_see_light(uint3 id : SV_DispatchThreadID)
{
	LookFromPlugin();
	SeeHeader();
	if (!SeeUsed() || any(id.xy >= s_small)) return;
	const float own = SmallDistance(id.xy), solid = p_depth.Load(int3(id.xy, 0));
	Glow g;
	g.light = SmallLayer(id.xy);
	g.hidden = own > 0.0 && solid > own ? 1.0 : 0.0;
	g.distance = own;
	g.light *= own > 0.0 ? Softness(BlurOf(own)) : 0.0;
	PutGlow(0, id.xy, g);
}

void Shrink(uint level, uint2 p)
{
	if (!SeeUsed() || any(p >= LevelSize(level))) return;
	Glow sum;
	sum.light = 0.0;
	sum.distance = sum.hidden = 0.0;
	float n = 0.0;
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		const Glow g = GlowAt(level - 1, p * 2 + uint2(i & 1, i >> 1));
		sum.light += g.light * 0.25;
		sum.hidden += g.hidden * 0.25;
		sum.distance += g.distance;
		n += g.distance > 0.0;
	}
	sum.distance /= max(n, 1.0);
	PutGlow(level, p, sum);
}
[numthreads(8, 8, 1)]
void main_see_half(uint3 id : SV_DispatchThreadID)
{
	SeeHeader();
	Shrink(1, id.xy);
}
[numthreads(8, 8, 1)]
void main_see_quarter(uint3 id : SV_DispatchThreadID)
{
	SeeHeader();
	Shrink(2, id.xy);
}
[numthreads(8, 8, 1)]
void main_see_eighth(uint3 id : SV_DispatchThreadID)
{
	SeeHeader();
	Shrink(3, id.xy);
}

uint TileAt(uint2 tile) { return s_atTiles + (tile.y * s_tiles.x + tile.x) * 8; }
uint TileRawAt(uint2 tile) { return TileAt(tile) + s_tiles.x * s_tiles.y * 8; }
float2 TileOf(float2 uv) { return asfloat(g_see.Load2(TileAt(min(uint2(uv * s_small / SEE_TILE), s_tiles - 1)))); }

[numthreads(8, 8, 1)]
void main_see_tile(uint3 id : SV_DispatchThreadID)
{
	LookFromPlugin();
	SeeHeader();
	if (any(id.xy >= s_tiles)) return;
	float blur = 0.0, covered = 0.0;
	[loop]
	for (uint i = 0; i < SEE_TILE * SEE_TILE && SeeUsed(); ++i)
	{
		const uint2 p = id.xy * SEE_TILE + uint2(i % SEE_TILE, i / SEE_TILE);
		if (any(p >= s_small) || SmallLayer(p).a <= 0.0) continue;
		covered = 1.0;
		const float own = SmallDistance(p), r = BlurOf(own) * SmallPerHalf() + length(ZoneShift(own) * s_small);
		if (GlowAt(0, p).light.a > 0.0) blur = max(blur, r);
	}
	g_see.Store2(TileRawAt(id.xy), asuint(float2(covered, blur)));
}
[numthreads(8, 8, 1)]
void main_see_reach(uint3 id : SV_DispatchThreadID)
{
	SeeHeader();
	if (any(id.xy >= s_tiles)) return;
	float2 most = 0.0;
	[loop]
	for (int y = -5; y <= 5; ++y)
		[loop]
		for (int x = -5; x <= 5; ++x)
		{
			const int2 t = int2(id.xy) + int2(x, y);
			if (any(t < 0) || any(t >= int2(s_tiles))) continue;
			const float2 v = asfloat(g_see.Load2(TileRawAt(t)));
			if (max(abs(x), abs(y)) < 2) most.x = max(most.x, v.x);
			if ((max(max(abs(x), abs(y)), 1) - 1) * SEE_TILE <= v.y + 1.0) most.y = max(most.y, v.y);
		}
	g_see.Store2(TileAt(id.xy), asuint(most));
}

uint SpreadAt(uint2 p) { return s_atSpread + (p.y * s_small.x + p.x) * 8; }
[numthreads(8, 8, 1)]
void main_see_spread(uint3 id : SV_DispatchThreadID)
{
	LookFromPlugin();
#if CELLS
	CellFrame();
#endif
	SeeHeader();
	if (!SeeUsed() || any(id.xy >= s_small)) return;
	const float2 uv = (id.xy + 0.5) / s_small;
	const float reach = TileOf(uv).y;
	float4 sum = 0.0;
	[branch]
	if (reach > 0.0)
	{
		const float most = max(reach, 1.0) + 1.0, solid = ViewZ1(p_depth.Load(int3(id.xy, 0)));
		const bool close = most <= SEE_CLOSE;
		const int side = 2 * (int)ceil(most) + 1, taps = close ? side * side : SEE_TAPS;
		const float area = close ? 1.0 : PI * most * most / SEE_TAPS, apart = sqrt(area);
		const uint level = close ? 0 : min((uint)(log2(apart) + 0.5), SEE_LEVELS - 1);
		float mean = 0.0, hidden = 0.0;
		[loop]
		for (int i = 0; i < taps; ++i)
		{
			float2 o;
			if (close)
				o = float2(i % side, i / side) - side / 2;
			else
			{
				float s, c;
				sincos(i * GOLDEN_ANGLE, s, c);
				o = float2(c, s) * (sqrt((i + 0.5) / SEE_TAPS) * most);
			}
			mean += DiscProfile(o / most, uv, most) / taps;
			const Glow g = GlowAt(level, int2(floor((id.xy + 0.5 + o) / (1u << level))));
			if (g.distance <= 0.0) continue;
			const float r = max(BlurOf(g.distance) * SmallPerHalf(), 0.75);
			const float2 v = (o - ZoneShift(g.distance) * s_small) / Squash;
			const float shape = ShapeAt(v), l = length(v) / shape;
			const float w = saturate((r - l) / apart + 0.5) * area / (PI * (r * r + apart * apart / 12.0)) *
				(Shaped() ? DiscProfile(v / (shape * r), uv, r) : 1.0);
			hidden += g.hidden * w;
			if (ViewZ1(g.distance) <= solid * 1.02) sum += g.light * w;
		}
		if (Shaped()) sum /= max(mean, 0.05);
		sum *= 1.0 / max(1.0 - hidden, 0.25);
		sum /= max(sum.a, 1.0);
	}
	g_see.Store2(SpreadAt(id.xy), Pack4(sum));
}

float3 BehindSmall(uint2 p, float4 layer)
{
	return max(SmallPicture(p).rgb - layer.rgb, 0.0) / max(1.0 - layer.a, 0.05);
}
struct Parts
{
	float3 behind, layer;
	float cover;
};
Parts TakeApart(float2 uv)
{
	const float2 at = uv * s_small - 0.5;
	const int2 b = int2(floor(at)), near = int2(floor(at + 0.5));
	const float2 f = at - b;
	float4 layer = 0.0;
	float3 soft = 0.0, least = 1e9, most = 0.0, dark = 1e9, bright = 0.0;
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		const uint2 p = InSmall(b + int2(i & 1, i >> 1));
		const float w = ((i & 1) ? f.x : 1.0 - f.x) * ((i >> 1) ? f.y : 1.0 - f.y);
		const float4 l = SmallLayer(p);
		layer += l * w;
		soft += BehindSmall(p, l) * w;
	}
	float cover = 0.0, thin = 1.0;
	[unroll]
	for (uint k = 0; k < 9; ++k)
	{
		const uint2 p = InSmall(near + int2(k % 3, k / 3) - 1);
		const float4 l = SmallLayer(p);
		const float3 c = BehindSmall(p, l);
		least = min(least, c);
		most = max(most, c);
		dark = min(dark, l.rgb);
		bright = max(bright, l.rgb);
		cover = max(cover, l.a);
		thin = min(thin, l.a);
	}
	const float3 all_ = p_colour.SampleLevel(SEE_SAMPLER, uv, 0).rgb;
	Parts o;
	o.behind = all_;
	o.layer = 0.0;
	o.cover = 0.0;
	if (cover > 0.0)
	{
		const float through = max(1.0 - layer.a, 0.05);
		const float3 exact = clamp(max(all_ - layer.rgb, 0.0) / through, least, most), range = most - least,
					 span = bright - dark, unsure = 0.2 * (span + exact * (cover - thin)) / through;
		o.behind = lerp(soft, exact, range / (range + unsure + 1e-5));
		const float3 room = span * 0.25 + o.behind / (1.0 + o.behind * o.behind) * (cover - thin);
		o.layer = clamp(all_ - o.behind * through, max(dark - room, 0.0), bright + room);
		o.behind = max(all_ - o.layer, 0.0) / through;
		o.layer = max(all_ - o.behind * through, 0.0);
		o.cover = layer.a;
	}
	return o;
}
float DistanceNear(float2 uv)
{
	const float own = SmallDistance(InSmall(int2(uv * s_small)));
	if (own > 0.0) return own;
	for (uint level = 1; level < SEE_LEVELS; ++level)
	{
		const Glow g = GlowAt(level, int2(uv * s_small) >> level);
		if (g.distance > 0.0) return g.distance;
	}
	return 0.0;
}
uint FullAt(uint2 p) { return s_atFull + (p.y * s_full.x + p.x) * 16; }

[numthreads(8, 8, 1)]
void main_see_apart(uint3 id : SV_DispatchThreadID)
{
	LookFromPlugin();
	SeeHeader();
	const float2 uv = (id.xy + 0.5) / s_full;
	if (!SeeUsed() || any(id.xy >= s_full) || TileOf(uv).x <= 0.0) return;
	const float own = DistanceNear(uv);
	const float2 solid = ZoneUv(p_depth, uv);
	const Parts behind = TakeApart(solid);
	const float3 change = behind.behind - p_colour.SampleLevel(SEE_SAMPLER, solid, 0).rgb;
	float4 sharp = 0.0;
	[branch]
	if (own > 0.0)
	{
		Parts front = behind;
#if LENS_COC
		front = TakeApart(uv + ZoneShift(own));
#endif
		sharp = float4(front.layer, front.cover) * (1.0 - Softness(BlurOf(own)));
	}
	g_see.Store4(FullAt(id.xy), uint4(Pack4(float4(change, 0.0)), Pack4(sharp)));
}

[numthreads(8, 8, 1)]
void main_see_layers(uint3 id : SV_DispatchThreadID)
{
	LookFromPlugin();
	SeeHeader();
	const float2 uv = (id.xy + 0.5) * TEXEL / USED_PART;
	if (!SeeUsed() || any(uv >= 1.0) || IsLookTexel(id.xy) || TileOf(uv).x <= 0.0) return;
	float3 was = 0.0, change = 0.0;
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		const uint2 p = min(id.xy * 2 + uint2(i & 1, i >> 1), s_full - 1);
		was += p_colour.Load(int3(p, 0)).rgb * 0.25;
		change += Unpack4(g_see.Load2(FullAt(p))).rgb * 0.25;
	}
	change = Lit(max(was + change, 0.0)) - Lit(was);
	const float4 front = p_near[id.xy], back = p_far[id.xy];
	p_near[id.xy] = float4(max(front.rgb + change, 0.0), front.a);
	p_far[id.xy] = float4(max(back.rgb + change, 0.0), back.a);
}
#endif
