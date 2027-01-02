RWByteAddressBuffer see : register(u1);
#define BEHIND 1
#define SHARP 2
#define FRONT 3
#define WHOLE 4
static const uint2 kSmall = uint2(SmallW, SmallH), kTiles = (kSmall + 15) / 16;
float4 Spread(int2 p)
{
	const uint2 q = clamp(p, 0, int2(kSmall) - 1);
	return Un(see.Load2(AtSpread + (q.y * kSmall.x + q.x) * 8));
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const uint2 p = id.xy;
	if (p.x >= W || p.y >= H) return;
	const uint at = p.y * Pitch + p.x * 8;
	const float2 uv = (p + 0.5) / float2(W, H), q = uv * kSmall - 0.5, f = frac(q);
	const uint2 tile = min(uint2(uv * kSmall / 16), kTiles - 1);
	const bool used = see.Load(4) && all(see.Load2(56) == uint2(W, H));
	const float2 reach = used ? asfloat(see.Load2(AtTiles + (tile.y * kTiles.x + tile.x) * 8)) : 0;
	float4 c = Un(pic.Load2(at)), change = 0, layer = 0;
	if (reach.x > 0)
	{
		const uint4 v = see.Load4(AtFull + (p.y * W + p.x) * 16);
		change = Un(v.xy);
		layer = Un(v.zw);
	}
	if (reach.y > 0)
	{
		const int2 b = int2(floor(q));
		layer += lerp(lerp(Spread(b), Spread(b + int2(1, 0)), f.x),
			lerp(Spread(b + int2(0, 1)), Spread(b + int2(1, 1)), f.x), f.y);
	}
	if (Part == FRONT) layer.rgb *= c.w;
	if (Part == SHARP || Part == WHOLE) c.rgb += change.rgb * c.w;
	c.rgb = max(c.rgb, 0) * (1 - saturate(layer.a)) + layer.rgb;
	if (Part == WHOLE || any(reach > 0)) pic.Store2(at, Half2(float4(min(c.rgb, 60000), 1)));
}
