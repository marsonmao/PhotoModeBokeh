#define W 960
#define H 540
#if DRAW
Texture2D<float4> scene : register(t2);
float4 vs(uint id : SV_VertexID) : SV_Position
{
	const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) };
	return float4(p[id % 3], 0.5, 1);
}
float4 ps(float4 pos : SV_Position) : SV_Target
{
	uint2 s;
	scene.GetDimensions(s.x, s.y);
	const int2 m = int2(s) - 1, p = int2(pos.xy / float2(W, H) * s);
	float3 c = 0;
	for (int k = -1; k <= 1; ++k) c += scene.Load(int3(clamp(p + int2(2, 1) * k, 0, m), 0)).rgb;
	return float4(min(c / 3, 65000), 1);
}
#else
cbuffer COM : register(b6)
{
	float2 Scale, Offset;
	float Warp, Gain;
};
SamplerState smp : register(s0);
Texture2D<float> factor : register(t1);
#if MASK
Texture2D<float> mask : register(t2);
#endif
struct Exposure
{
	float a, b, c, d, e, f, g;
};
StructuredBuffer<Exposure> expo : register(t3);
RWTexture2D<float> o : register(u0);
ByteAddressBuffer sharp : register(t0, space77);
[numthreads(64, 1, 1)]
void cs(uint3 g : SV_GroupID, uint i : SV_GroupIndex)
{
	const uint2 id = g.xy * 8 + uint2(i >> 1 & 7, (i & 1) | (i >> 3 & 6));
	const float2 p = (id * Scale + Offset) * 2 - 1;
	const float k = exp2(log2(sqrt(dot(p, p))) * Warp);
	const float2 uv = saturate((p * k + p) * 0.25 / sqrt(exp2(Warp * 0.5)) + 0.5);
#if MASK
	if (mask.SampleLevel(smp, uv, 0) >= 0.9)
	{
		o[id] = 0;
		return;
	}
#endif
	const uint2 q = min(uint2(uv * float2(W, H)), uint2(W, H) - 1), v = sharp.Load2(q.y * W * 8 + q.x * 8);
	const float3 c = float3(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y));
	o[id] = max(0, Gain * factor.SampleLevel(smp, uv, 0) * dot(c, float3(0.2126, 0.7152, 0.0722))) * expo[0].d;
}
#endif
