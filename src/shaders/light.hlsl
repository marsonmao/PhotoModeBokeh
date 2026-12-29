cbuffer C : register(b0)
{
	uint W, H, Pitch, Fmt, Mode, First, GridAt;
	float Reach;
};
RWByteAddressBuffer pic : register(u0);
RWByteAddressBuffer sum : register(u1);
ByteAddressBuffer grid : register(t0);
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
float Weight(uint2 p)
{
	const float2 g = (float2(p) + 0.5) / float2(W, H) * float2(64, 36);
	const uint2 i = (uint2)g;
	const float2 f = g - i;
	const uint a = GridAt + (i.y * 65 + i.x) * 4;
	const float2 u = asfloat(grid.Load2(a)), v = asfloat(grid.Load2(a + 65 * 4));
	return lerp(lerp(u.x, u.y, f.x), lerp(v.x, v.y, f.x), f.y);
}
float Add(uint at, uint at2, float3 c, float k, float next, bool front)
{
	const float4 v = float4(c * k, k) / 25, old = Un(sum.Load2(at2));
	const float t = Top(v.rgb), o = Top(old.rgb);
	const bool most = t > o;
	const float4 more = most ? old : v;
	if (most) sum.Store2(at2, Half2(v));
	if (front)
	{
		const float4 s = Un(sum.Load2(at));
		sum.Store2(at, Half2(float4(s.rgb + more.rgb, s.w)));
		const float2 w = Un(uint2(sum.Load(at + 16), 0)).xy;
		sum.Store(at + 16, Half2(float4(w.x + more.w, w.y, 0, 0)).x);
	}
	else
		sum.Store2(at, Half2(Un(sum.Load2(at)) + more));
	return most ? o : max(next, t);
}
float Part(float4 most, float next) { return Reach > 0 ? clamp(2 * next / max(Top(most.rgb), 1e-9), 1e-4, 1) : 1; }
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const uint2 p = id.xy;
	if (p.x >= W || p.y >= H) return;
	const uint a = (p.y * W + p.x) * 56;
	const float n = 1.0 / 25;
	if (Mode == 0)
	{
		const float3 v = Get(p);
		const uint3 q = (uint3)(saturate(float3(v.xy, sqrt(v.z / 64))) * float3(2047, 2047, 1023) + 0.5);
		sum.Store(a + 28, q.x | q.y << 11 | q.z << 22);
		if (First)
		{
			sum.Store4(a, 0);
			sum.Store3(a + 16, 0);
			sum.Store4(a + 32, 0);
			sum.Store2(a + 48, 0);
		}
		return;
	}
	const uint s = sum.Load(a + 28);
	float3 m = float3(s & 2047, s >> 11 & 2047, s >> 22) / float3(2047, 2047, 1023);
	m.z *= m.z * 64;
	const float o = 1 - m.y;
	const float2 next = Un(uint2(sum.Load(a + 52), 0)).xy;
	if (Mode == 1)
	{
		sum.Store(a + 52, Half2(float4(Add(a, a + 36, Get(p), Weight(p) * o * m.z, next.x, false), next.y, 0, 0)).x);
		return;
	}
	if (Mode == 2)
	{
		const float w = Weight(p);
		const float3 c = Get(p);
		sum.Store2(a + 8, Half2(Un(sum.Load2(a + 8)) + float4(c * (o * (1 - m.x) / (1 + Top(c))), w * o) * n));
		return;
	}
	if (Mode == 3)
	{
		const float w = Weight(p);
		const float3 c = Get(p) / max(m.y, 1e-3);
		sum.Store(a + 52, Half2(float4(next.x, Add(a + 16, a + 44, c, w * m.y, next.y, true), 0, 0)).x);
		const uint3 v = sum.Load3(a + 16);
		const uint b = sum.Load(a + 32);
		sum.Store(a + 20, Half2(float4(f16tof32(v.y), f16tof32(v.y >> 16) + o * n, 0, 0)).x);
		sum.Store(a + 32, Half2(float4(f16tof32(b), f16tof32(b >> 16) + m.y * w * n, 0, 0)).x);
		sum.Store(a + 24, Half2(float4(f16tof32(v.z) + o * m.x * n, f16tof32(v.z >> 16) + w * n, 0, 0)).x);
		return;
	}
	float4 back = Un(sum.Load2(a)), front = Un(sum.Load2(a + 16));
	const float4 sharp = Un(sum.Load2(a + 8)), last = Un(uint2(sum.Load(a + 24), 0)), mostB = Un(sum.Load2(a + 36)),
				 mostF = Un(sum.Load2(a + 44));
	float2 fw = Un(uint2(sum.Load(a + 32), 0)).xy;
	float2 around = next;
	if (Reach > 0 && (Top(mostB.rgb) > 2 * next.x || Top(mostF.rgb) > 2 * next.y))
		for (uint j = 0; j < 16; ++j)
		{
			const float t = j * 0.7853982 + (j > 7 ? 0.4 : 0), r = j > 7 ? Reach * 0.5 : Reach;
			const uint2 q = clamp(int2(p) + int2(floor(float2(cos(t), sin(t)) * r + 0.5)), 0, int2(W, H) - 1);
			around = max(around, Un(uint2(sum.Load((q.y * W + q.x) * 56 + 52), 0)).xy);
		}
	back += mostB * Part(mostB, around.x);
	{
		const float f = Part(mostF, around.y);
		front.rgb += mostF.rgb * f;
		fw.x += mostF.w * f;
	}
	const float i = 1 / max(front.w, 1e-5);
	float3 x = 0;
	if (back.w > 1e-9)
	{
		const float3 b = back.rgb / back.w;
		x = b * (last.x * i / (1 + Top(b)));
	}
	x += sharp.rgb * i;
	x = x * (sharp.w / max(last.y, 1e-5) / max(1 - Top(x), 1e-4)) +
		(fw.x > 1e-9 ? front.rgb * (fw.y / (max(last.y, 1e-5) * fw.x)) : 0);
	x = min(x, 60000);
	if (Fmt == 10)
		pic.Store2(p.y * Pitch + p.x * 8, Half2(float4(x, 1)));
	else
	{
		const uint3 h = f32tof16(x * (1 + 1.0 / float3(128, 128, 64)));
		pic.Store(p.y * Pitch + p.x * 4, (h.x >> 4) | (h.y >> 4) << 11 | (h.z >> 5) << 22);
	}
}
