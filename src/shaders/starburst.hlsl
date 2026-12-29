RWByteAddressBuffer lamps : register(u1);
RWByteAddressBuffer rays : register(u2);
RWByteAddressBuffer sum : register(u3);
RWByteAddressBuffer blocks : register(u4);
static const uint kTrails = 5, kBlock = 64;
static const float kFade[kTrails] = { 0.62056281, 0.15945272, 0.042011483, 0.010881871, 0.0023050477 },
				   kPart[kTrails] = { 0.15516835, 0.02473839, 0.0021678986, 0.00016057857, 0.0000099935621 };
static const float kRoom = 64;
uint Along() { return Steep ? SmallH : SmallW; }
uint Across() { return Steep ? SmallW : SmallH; }
float FirstLine() { return -ceil(max(Slope, 0) * Along()); }
uint LineCount() { return Across() + (uint)ceil(abs(Slope) * Along()) + 1; }
uint At(uint along, uint across) { return (Steep ? along * SmallW + across : across * SmallW + along) * 8; }
float3 Lamp(uint along, int across)
{
	const int inside = clamp(across, 0, (int)Across() - 1);
	return across == inside ? Un(lamps.Load2(At(along, inside))).rgb : 0;
}
float3 LampOnLine(uint row, uint along)
{
	const float at = FirstLine() + row + Slope * along;
	const int first = floor(at);
	if (first < -1 || first >= (int)Across()) return 0;
	return lerp(Lamp(along, first), Lamp(along, first + 1), at - first);
}
float3 Ray(uint row, uint along) { return Un(rays.Load2((row * Along() + along) * 8)).rgb; }
struct Trails
{
	float3 light[kTrails];
	float3 Sum()
	{
		float3 all = 0;
		for (uint i = 0; i < kTrails; ++i) all += light[i];
		return all;
	}
	void Take(float3 lamp, float each)
	{
		for (uint i = 0; i < kTrails; ++i)
			light[i] = (light[i] + lamp * (kPart[i] * kRoom * each)) * exp(-kFade[i] * each);
	}
	void Cross(Trails block, float each)
	{
		for (uint i = 0; i < kTrails; ++i) light[i] = light[i] * exp(-kFade[i] * each * kBlock) + block.light[i];
	}
};
float Each() { return sqrt(1 + Slope * Slope); }
uint BlockCount() { return (Along() + kBlock - 1) / kBlock; }
uint BlockAt(uint row, uint block, bool back) { return ((row * BlockCount() + block) * 2 + back) * kTrails * 12; }
Trails Saved(uint row, uint block, bool back)
{
	Trails t;
	for (uint i = 0; i < kTrails; ++i) t.light[i] = asfloat(blocks.Load3(BlockAt(row, block, back) + i * 12));
	return t;
}
void Save(uint row, uint block, bool back, Trails t)
{
	for (uint i = 0; i < kTrails; ++i) blocks.Store3(BlockAt(row, block, back) + i * 12, asuint(t.light[i]));
}
void SweepBlock(uint row, uint block, bool draw)
{
	if (row >= LineCount() || block >= BlockCount()) return;
	const uint first = block * kBlock, last = min(first + kBlock, Along());
	uint i;
	Trails t = (Trails)0;
	if (draw) t = Saved(row, block, false);
	for (i = first; i < last; ++i)
	{
		if (draw) rays.Store2((row * Along() + i) * 8, Half2(float4(t.Sum(), 0)));
		t.Take(LampOnLine(row, i), Each());
	}
	if (!draw) Save(row, block, false, t);
	t = (Trails)0;
	if (draw) t = Saved(row, block, true);
	for (i = last; i-- > first;)
	{
		if (draw) rays.Store2((row * Along() + i) * 8, Half2(float4(Ray(row, i) + t.Sum(), 0)));
		t.Take(LampOnLine(row, i), Each());
	}
	if (!draw) Save(row, block, true, t);
}
void JoinBlocks(uint row, bool back)
{
	if (row >= LineCount()) return;
	Trails arriving = (Trails)0;
	for (uint i = 0; i < BlockCount(); ++i)
	{
		const uint block = back ? BlockCount() - 1 - i : i;
		const Trails own = Saved(row, block, back);
		Save(row, block, back, arriving);
		arriving.Cross(own, Each());
	}
}
void Shrink(uint2 p)
{
	if (p.x >= SmallW || p.y >= SmallH) return;
	float3 light = 0;
	for (uint i = 0; i < Scale * Scale; ++i)
	{
		const float3 c = Get(min(p * Scale + uint2(i % Scale, i / Scale), uint2(W, H) - 1));
		light += c * max(0, 1 - 1 / max(Top(c), 1e-6));
	}
	const uint a = (p.y * SmallW + p.x) * 8;
	lamps.Store2(a, Half2(float4(light / (Scale * Scale), 0)));
	sum.Store2(a, 0);
}
void Gather(uint2 p)
{
	if (p.x >= SmallW || p.y >= SmallH) return;
	const uint along = Steep ? p.y : p.x, across = Steep ? p.x : p.y, a = (p.y * SmallW + p.x) * 8;
	const float at = across - Slope * along - FirstLine();
	const uint first = (uint)at;
	const float3 ray = lerp(Ray(first, along), Ray(min(first + 1, LineCount() - 1), along), at - first);
	sum.Store2(a, Half2(Un(sum.Load2(a)) + float4(ray, 0)));
}
float3 Star(int2 p)
{
	return Un(sum.Load2((clamp(p.y, 0, (int)SmallH - 1) * SmallW + clamp(p.x, 0, (int)SmallW - 1)) * 8)).rgb;
}
void Show(uint2 p)
{
	if (p.x >= W || p.y >= H) return;
	const float2 at = (p + 0.5) / Scale - 0.5, f = frac(at);
	const int2 q = floor(at);
	const float3 star =
		lerp(lerp(Star(q), Star(q + int2(1, 0)), f.x), lerp(Star(q + int2(0, 1)), Star(q + 1), f.x), f.y);
	Put(p, min(Get(p) + star * float3(1.11, 1, 0.85) * (Amount / kRoom), 60000));
}
[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint i : SV_GroupIndex)
{
	const uint2 p = group.xy * 8 + uint2(i & 7, i >> 3);
	const uint row = group.x * 64 + i;
	if (Mode == 0)
		Shrink(p);
	else if (Mode == 1)
		SweepBlock(row, group.y, false);
	else if (Mode == 2)
		JoinBlocks(row, group.y);
	else if (Mode == 3)
		SweepBlock(row, group.y, true);
	else if (Mode == 4)
		Gather(p);
	else
		Show(p);
}
