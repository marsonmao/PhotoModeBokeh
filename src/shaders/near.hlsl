cbuffer COM : register(b6, space0)
{
	float4 c0, c1, c2;
	float2 c3;
	float4 look[4];
};
cbuffer SPC : register(b12, space0) { float4 g12[157]; };
Texture2D<float> depth : register(t0, space0);
RWByteAddressBuffer sum : register(u5, space77);
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint2 d;
	depth.GetDimensions(d.x, d.y);
	const float2 uv = (float2(id.xy) * 4 + 2) * c0.xy / c3;
	uint was;
	if (any(uv >= 1) || look[3].w != 1 || c2.w >= 0) return;
	const float at = max((depth.Load(int3(uv * d, 0)) * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7);
	const float over = (c1.y * at - 1 - c2.z) * c1.z * c2.y * look[0].x / max(look[0].y, 1);
	sum.InterlockedAdd(uint(clamp(over * 8, 0, 63)) * 4, 1, was);
}
