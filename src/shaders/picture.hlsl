cbuffer C : register(b0)
{
	uint W, H, Pitch, Fmt;
	INPUTS
};
RWByteAddressBuffer pic : register(u0);
float3 Get(uint2 p)
{
	const bool wide = Fmt == 10;
	const uint at = p.y * Pitch + p.x * (wide ? 8 : 4), v = pic.Load(at), blue = pic.Load(wide ? at + 4 : at);
	return wide ? clamp(float3(f16tof32(v), f16tof32(v >> 16), f16tof32(blue)), 0, 60000)
				: float3(f16tof32((v & 0x7ff) << 4), f16tof32((v >> 11 & 0x7ff) << 4), f16tof32((v >> 22) << 5));
}
uint2 Half2(float4 v)
{
	v = min(v * (1 + 1.0 / 4096), 65000);
	return uint2(f32tof16(v.x) | f32tof16(v.y) << 16, f32tof16(v.z) | f32tof16(v.w) << 16);
}
float4 Un(uint2 v) { return float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16)); }
float Top(float3 c) { return max(c.r, max(c.g, c.b)); }
void Put(uint2 p, float3 x)
{
	if (Fmt == 10)
		pic.Store2(p.y * Pitch + p.x * 8, Half2(float4(x, 1)));
	else
	{
		const uint3 h = f32tof16(x * (1 + 1.0 / float3(128, 128, 64)));
		pic.Store(p.y * Pitch + p.x * 4, (h.x >> 4) | (h.y >> 4) << 11 | (h.z >> 5) << 22);
	}
}
