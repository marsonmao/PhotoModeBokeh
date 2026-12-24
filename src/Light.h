// Averages the frames of a photo as light, inside the blur's last pass, before the game limits the picture to white.
//
// Rules (tests/foreground.cpp checks them):
//  - Blurred light, in front of and behind the focus, is averaged as real light: the same disc as in the live view, no guess.
//  - Sharp things and the edges in front of blurred light are averaged as they look on screen (bright values count less), so a
//    single odd frame can change a pixel by 1/22 of white at most, and edges are smooth.
//  - Behind a sharp edge (hair) the blurred light is known in every frame, not only in those that see it through a gap.
//  - Light that only one lens point saw, here and close by, is a spark of the game's ray tracing: it counts up to twice the next
//    brightest frame. (Without this, one frame's spark makes a disc of its own, as its light is averaged at full brightness.)
//  - What is the same in all frames stays exactly as it is.
#pragma once

// One pixel, as the shader below does it (used by the tests).
struct LightSum
{
	// a blurred layer: all frames but the brightest, the brightest, and how bright the next one is
	struct Layer
	{
		float rest[3] = {}, restW = 0, most[3] = {}, mostW = 0, next = 0;
		void add(const float *c, float k)
		{
			const float t = top(c) * k, old = top(most);
			if (t > old) { for (int i = 0; i < 3; ++i) rest[i] += most[i], most[i] = c[i] * k; restW += mostW; mostW = k; next = old; }
			else { for (int i = 0; i < 3; ++i) rest[i] += c[i] * k; restW += k; next = fmaxf(next, t); }
		}
		bool get(float *c, float around) const
		{
			const float f = fmaxf(fminf(2 * fmaxf(next, around) / fmaxf(top(most), 1e-9f), 1), 1e-4f), w = restW + f * mostW;
			for (int i = 0; i < 3; ++i) c[i] = w > 0 ? (rest[i] + f * most[i]) / w : 0; return w > 0;
		}
	} back, front;
	float sharp[3] = {}, openW = 0, open = 0, share = 0, all = 0, frontA = 0;
	static inline float gain = 0, from = 1; static constexpr float cap = 4;      // the live view's highlight boost, for the foreground; the background brings its own (LIGHT in the shader)
	static float top(const float *c) { return fmaxf(c[0], fmaxf(c[1], fmaxf(c[2], 0))); }
	// layers of one frame: blurred background, sharp picture, foreground (already times its share), shares (background, foreground, how much the background light counts); w = what the frame counts
	void add(const float *b, const float *s, const float *f, const float *m, float w)
	{
		const float o = 1 - m[1], q = o * (1 - m[0]) / (1 + top(s)), i = 1 / fmaxf(m[1], 1e-3f);
		const float h = 1 + gain * fmaxf(fminf((0.2126f * f[0] + 0.7152f * f[1] + 0.0722f * f[2]) * i, cap) - from, 0), c1[3] = { f[0] * i, f[1] * i, f[2] * i };
		back.add(b, w * o * m[2]); front.add(c1, w * h * m[1]); for (int c = 0; c < 3; ++c) sharp[c] += s[c] * q;
		frontA += m[1] * w; openW += w * o; open += o; share += o * m[0]; all += w;
	}
	// aroundB/F: the brightest `next` of the pixels around, see light_near
	void get(float *o, float aroundB = 1e30f, float aroundF = 1e30f) const
	{
		float x[3] = {}, b[3]; const float n = 1 / fmaxf(open, 1e-4f);
		if (back.get(b, aroundB)) { const float k = share * n / (1 + top(b)); for (int c = 0; c < 3; ++c) x[c] = b[c] * k; }
		for (int c = 0; c < 3; ++c) x[c] += sharp[c] * n;
		const float k = openW / all / fmaxf(1 - top(x), 1e-4f); front.get(b, aroundF);
		for (int c = 0; c < 3; ++c) o[c] = x[c] * k + b[c] * frontA / all;
	}
};
constexpr float kReach = 0.2f;     // how far a pixel looks around, as a part of the blur radius at infinity: the rim of a disc that only one lens point reaches is narrower
static void light_near(const LightSum *l, int W, int H, int x, int y, float reach, float *o)
{
	o[0] = l[y * W + x].back.next; o[1] = l[y * W + x].front.next;
	for (int i = 0; i < 16; ++i)
	{
		const float a = i * 0.7853982f + (i > 7 ? 0.4f : 0), r = i > 7 ? reach * 0.5f : reach; const int u = x + (int)floorf(cosf(a) * r + 0.5f), v = y + (int)floorf(sinf(a) * r + 0.5f);
		const LightSum &q = l[(v < 0 ? 0 : v >= H ? H - 1 : v) * W + (u < 0 ? 0 : u >= W ? W - 1 : u)]; o[0] = fmaxf(o[0], q.back.next); o[1] = fmaxf(o[1], q.front.next);
	}
}

// ---------------------------------------------------------------- the same on the graphics card
// The composite pass is drawn once per layer. Each time its render target is copied to a buffer and a compute shader adds it to the sums;
// the average so far goes back into the render target, so the game finishes the averaged light like any other frame. Only root
// buffers are used: the game's descriptor heaps stay in place, and its compute root arguments are put back afterwards.
static const char *kLightShader = R"(
cbuffer C : register(b0) { uint W, H, Pitch, Fmt, Mode, First, GridAt; float Gain, From, Reach; };
RWByteAddressBuffer pic : register(u0);
RWByteAddressBuffer sum : register(u1);
ByteAddressBuffer grid : register(t0);
float3 Get(uint2 p)
{
	if (Fmt == 10) { const uint2 v = pic.Load2(p.y * Pitch + p.x * 8); return clamp(float3(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y)), 0, 60000); }
	const uint v = pic.Load(p.y * Pitch + p.x * 4);
	return float3(f16tof32((v & 0x7ff) << 4), f16tof32((v >> 11 & 0x7ff) << 4), f16tof32((v >> 22) << 5));
}
uint2 Half2(float4 v) { v = min(v * (1 + 1.0 / 4096), 65000); return uint2(f32tof16(v.x) | f32tof16(v.y) << 16, f32tof16(v.z) | f32tof16(v.w) << 16); }
float4 Un(uint2 v) { return float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16)); }
float Top(float3 c) { return max(c.r, max(c.g, c.b)); }
float Weight(uint2 p)
{
	const float2 g = (float2(p) + 0.5) / float2(W, H) * float2(64, 36); const uint2 i = (uint2)g; const float2 f = g - i; const uint a = GridAt + (i.y * 65 + i.x) * 4;
	const float2 u = asfloat(grid.Load2(a)), v = asfloat(grid.Load2(a + 65 * 4)); return lerp(lerp(u.x, u.y, f.x), lerp(v.x, v.y, f.x), f.y);
}
// a frame's light goes to the sum at `at`, except for the brightest one, which stays apart at `at2`; returns the next brightest
float Add(uint at, uint at2, float3 c, float k, float next, bool front)
{
	const float4 v = float4(c * k, k) / 25, old = Un(sum.Load2(at2)); const float t = Top(v.rgb), o = Top(old.rgb); const bool most = t > o;
	const float4 more = most ? old : v; if (most) sum.Store2(at2, Half2(v));
	if (front) { const float4 s = Un(sum.Load2(at)); sum.Store2(at, Half2(float4(s.rgb + more.rgb, s.w))); const float2 w = Un(uint2(sum.Load(at + 16), 0)).xy; sum.Store(at + 16, Half2(float4(w.x + more.w, w.y, 0, 0)).x); }
	else sum.Store2(at, Half2(Un(sum.Load2(at)) + more));
	return most ? o : max(next, t);
}
float Part(float4 most, float next) { return Reach > 0 ? clamp(2 * next / max(Top(most.rgb), 1e-9), 1e-4, 1) : 1; }
[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
	const uint2 p = id.xy; if (p.x >= W || p.y >= H) return;
	const uint a = (p.y * W + p.x) * 56; const float n = 1.0 / 25;
	if (Mode == 0)                                          // shares of this frame: background, foreground, how much its background light counts
	{
		const float3 v = Get(p); const uint3 q = (uint3)(saturate(float3(v.xy, sqrt(v.z / 64))) * float3(2047, 2047, 1023) + 0.5); sum.Store(a + 28, q.x | q.y << 11 | q.z << 22);
		if (First) { sum.Store4(a, 0); sum.Store3(a + 16, 0); sum.Store4(a + 32, 0); sum.Store2(a + 48, 0); } return;
	}
	const uint s = sum.Load(a + 28); float3 m = float3(s & 2047, s >> 11 & 2047, s >> 22) / float3(2047, 2047, 1023); m.z *= m.z * 64; const float o = 1 - m.y;
	const float2 next = Un(uint2(sum.Load(a + 52), 0)).xy;
	if (Mode == 1) { sum.Store(a + 52, Half2(float4(Add(a, a + 36, Get(p), Weight(p) * o * m.z, next.x, false), next.y, 0, 0)).x); return; }
	if (Mode == 2) { const float w = Weight(p); const float3 c = Get(p); sum.Store2(a + 8, Half2(Un(sum.Load2(a + 8)) + float4(c * (o * (1 - m.x) / (1 + Top(c))), w * o) * n)); return; }
	if (Mode == 3)
	{
		const float w = Weight(p); const float3 c = Get(p) / max(m.y, 1e-3); const float h = 1 + Gain * max(min(dot(c, float3(0.2126, 0.7152, 0.0722)), 4) - From, 0);
		sum.Store(a + 52, Half2(float4(next.x, Add(a + 16, a + 44, c, w * h * m.y, next.y, true), 0, 0)).x);
		const uint3 v = sum.Load3(a + 16); const uint b = sum.Load(a + 32); sum.Store(a + 20, Half2(float4(f16tof32(v.y), f16tof32(v.y >> 16) + o * n, 0, 0)).x);
		sum.Store(a + 32, Half2(float4(f16tof32(b), f16tof32(b >> 16) + m.y * w * n, 0, 0)).x); sum.Store(a + 24, Half2(float4(f16tof32(v.z) + o * m.x * n, f16tof32(v.z >> 16) + w * n, 0, 0)).x); return;
	}
	float4 back = Un(sum.Load2(a)), front = Un(sum.Load2(a + 16)); const float4 sharp = Un(sum.Load2(a + 8)), last = Un(uint2(sum.Load(a + 24), 0)), mostB = Un(sum.Load2(a + 36)), mostF = Un(sum.Load2(a + 44)); float2 fw = Un(uint2(sum.Load(a + 32), 0)).xy;
	float2 around = next;
	if (Reach > 0 && (Top(mostB.rgb) > 2 * next.x || Top(mostF.rgb) > 2 * next.y))
		for (uint j = 0; j < 16; ++j)
		{
			const float t = j * 0.7853982 + (j > 7 ? 0.4 : 0), r = j > 7 ? Reach * 0.5 : Reach; const uint2 q = clamp(int2(p) + int2(floor(float2(cos(t), sin(t)) * r + 0.5)), 0, int2(W, H) - 1);
			around = max(around, Un(uint2(sum.Load((q.y * W + q.x) * 56 + 52), 0)).xy);
		}
	back += mostB * Part(mostB, around.x); { const float f = Part(mostF, around.y); front.rgb += mostF.rgb * f; fw.x += mostF.w * f; }
	const float i = 1 / max(front.w, 1e-5); float3 x = 0;
	if (back.w > 1e-9) { const float3 b = back.rgb / back.w; x = b * (last.x * i / (1 + Top(b))); }
	x += sharp.rgb * i;
	x = x * (sharp.w / max(last.y, 1e-5) / max(1 - Top(x), 1e-4)) + (fw.x > 1e-9 ? front.rgb * (fw.y / (max(last.y, 1e-5) * fw.x)) : 0);
	x = min(x, 60000);
	if (Fmt == 10) pic.Store2(p.y * Pitch + p.x * 8, Half2(float4(x, 1)));
	else { const uint3 h = f32tof16(x * (1 + 1.0 / float3(128, 128, 64))); pic.Store(p.y * Pitch + p.x * 4, (h.x >> 4) | (h.y >> 4) << 11 | (h.z >> 5) << 22); }
}
)";

struct LightGpu
{
	std::atomic<ID3D12PipelineState *> cs{ nullptr }; ID3D12RootSignature *rs = nullptr;
	ID3D12Resource *pic = nullptr, *sum = nullptr, *grid = nullptr; uint8_t *gridCpu = nullptr; UINT64 picSize = 0, sumSize = 0;

	int last = -1; std::atomic<ULONGLONG> used{ 0 };
};
static LightGpu g_light;
static std::mutex g_lightMx;
using PFN_Draw = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT, UINT);
static PFN_Draw o_Draw = nullptr;

// ---- which picture a command list draws into
static std::mutex g_rtvMx; static std::map<SIZE_T, ID3D12Resource *> g_rtvs;
static void (STDMETHODCALLTYPE *o_CreateRtv)(ID3D12Device *, ID3D12Resource *, const D3D12_RENDER_TARGET_VIEW_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE) = nullptr;
static void STDMETHODCALLTYPE h_CreateRtv(ID3D12Device *d, ID3D12Resource *r, const D3D12_RENDER_TARGET_VIEW_DESC *v, D3D12_CPU_DESCRIPTOR_HANDLE h)
{
	{ std::lock_guard<std::mutex> lk(g_rtvMx); g_rtvs[h.ptr] = r; }
	o_CreateRtv(d, r, v, h);
}
static void copy_rtvs(ID3D12Device *dev, SIZE_T to, SIZE_T from, UINT n)
{
	static const UINT step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); std::lock_guard<std::mutex> lk(g_rtvMx);
	for (UINT i = 0; i < n; ++i) { auto it = g_rtvs.find(from + (SIZE_T)i * step); if (it != g_rtvs.end()) g_rtvs[to + (SIZE_T)i * step] = it->second; }
}
static void (STDMETHODCALLTYPE *o_CopySimple)(ID3D12Device *, UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE) = nullptr;
static void STDMETHODCALLTYPE h_CopySimple(ID3D12Device *d, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE to, D3D12_CPU_DESCRIPTOR_HANDLE from, D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	if (t == D3D12_DESCRIPTOR_HEAP_TYPE_RTV) copy_rtvs(d, to.ptr, from.ptr, n);
	o_CopySimple(d, n, to, from, t);
}
static void (STDMETHODCALLTYPE *o_Copy)(ID3D12Device *, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, D3D12_DESCRIPTOR_HEAP_TYPE) = nullptr;
static void STDMETHODCALLTYPE h_Copy(ID3D12Device *d, UINT nd, const D3D12_CPU_DESCRIPTOR_HANDLE *to, const UINT *cd, UINT ns, const D3D12_CPU_DESCRIPTOR_HANDLE *from, const UINT *cs, D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	if (t == D3D12_DESCRIPTOR_HEAP_TYPE_RTV && to && from)
	{
		const UINT step = d->GetDescriptorHandleIncrementSize(t); UINT i = 0, k = 0, j = 0, l = 0;
		while (i < nd && j < ns)
		{
			if (k >= (cd ? cd[i] : 1)) { ++i; k = 0; continue; } if (l >= (cs ? cs[j] : 1)) { ++j; l = 0; continue; }
			copy_rtvs(d, to[i].ptr + (SIZE_T)k++ * step, from[j].ptr + (SIZE_T)l++ * step, 1);
		}
	}
	o_Copy(d, nd, to, cd, ns, from, cs, t);
}
static thread_local struct { ID3D12GraphicsCommandList *cl; SIZE_T rtv; bool pass, one, hasDs; UINT n; D3D12_CPU_DESCRIPTOR_HANDLE all[8], ds; } tl_rt = {};
static void (STDMETHODCALLTYPE *o_SetRts)(ID3D12GraphicsCommandList *, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE *) = nullptr;
static void STDMETHODCALLTYPE h_SetRts(ID3D12GraphicsCommandList *cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE *h, BOOL one, const D3D12_CPU_DESCRIPTOR_HANDLE *ds)
{
	tl_rt = { cl, n && h ? h[0].ptr : 0, false, one != FALSE, ds != nullptr, n < 8 ? n : 8 }; if (ds) tl_rt.ds = *ds;
	if (h) for (UINT i = 0; i < tl_rt.n; ++i) tl_rt.all[i] = h[one ? 0 : i];
	o_SetRts(cl, n, h, one, ds);
}
static void (STDMETHODCALLTYPE *o_BeginPass)(ID3D12GraphicsCommandList4 *, UINT, const D3D12_RENDER_PASS_RENDER_TARGET_DESC *, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC *, D3D12_RENDER_PASS_FLAGS) = nullptr;
static void STDMETHODCALLTYPE h_BeginPass(ID3D12GraphicsCommandList4 *cl, UINT n, const D3D12_RENDER_PASS_RENDER_TARGET_DESC *r, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC *ds, D3D12_RENDER_PASS_FLAGS f)
{
	tl_rt = { cl, n && r ? r[0].cpuDescriptor.ptr : 0, true }; o_BeginPass(cl, n, r, ds, f);
}

// ---- the game's compute root arguments, noted while a photo is taken or the exposure pass is ours (Meter.h)
static std::atomic<bool> g_noteArgs{ false };
static bool noting() { return g_noteArgs.load(std::memory_order_relaxed) || photo_running(); }
struct RootArgs { std::atomic<ID3D12GraphicsCommandList *> cl; bool fresh; ID3D12RootSignature *rs; struct Arg { uint8_t kind, num; UINT64 v; uint32_t c[16]; } a[24]; };   // kind: 1 table, 2 constants, 3 CBV, 4 SRV, 5 UAV, 9 too long
static RootArgs g_args[1024];               // by command list; a list is only ever recorded by one thread at a time
static RootArgs *args_of(ID3D12GraphicsCommandList *cl, bool make)
{
	for (size_t i = ((size_t)cl >> 4) * 2654435761u >> 7, k = 0; k < 64; ++i, ++k)
	{
		RootArgs &e = g_args[i & 1023]; ID3D12GraphicsCommandList *c = e.cl.load(std::memory_order_acquire); if (c == cl) return &e;
		if (!c) { if (!make) return nullptr; if (e.cl.compare_exchange_strong(c, cl)) return &e; if (c == cl) return &e; }
	}
	static RootArgs none; none.fresh = false; return make ? &none : nullptr;
}
static void clear_args(RootArgs &e) { for (auto &a : e.a) a.kind = a.num = 0; e.rs = nullptr; }
static void note_arg(ID3D12GraphicsCommandList *cl, UINT i, uint8_t kind, UINT64 v) { if (!noting() || i >= 24) return; auto &a = args_of(cl, true)->a[i]; a.kind = kind; a.v = v; }
static void note_consts(ID3D12GraphicsCommandList *cl, UINT i, UINT n, const void *p, UINT at) { if (!noting() || i >= 24) return; auto &a = args_of(cl, true)->a[i]; if (a.kind != 2) { a.kind = 2; a.num = 0; } for (UINT k = 0; k < n && at + k < 16; ++k) a.c[at + k] = ((const uint32_t *)p)[k]; if (at + n > a.num) a.num = (uint8_t)(at + n < 16 ? at + n : 16); if (at + n > 16) a.kind = 9; }
static void (STDMETHODCALLTYPE *o_RootSig)(ID3D12GraphicsCommandList *, ID3D12RootSignature *) = nullptr;
static void STDMETHODCALLTYPE h_RootSig(ID3D12GraphicsCommandList *cl, ID3D12RootSignature *r)
{
	if (noting()) { RootArgs *a = args_of(cl, true); if (a->rs != r) clear_args(*a); a->rs = r; }
	o_RootSig(cl, r);
}
static void (STDMETHODCALLTYPE *o_Table)(ID3D12GraphicsCommandList *, UINT, D3D12_GPU_DESCRIPTOR_HANDLE) = nullptr;
static void STDMETHODCALLTYPE h_Table(ID3D12GraphicsCommandList *cl, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) { note_arg(cl, i, 1, h.ptr); o_Table(cl, i, h); }
static void (STDMETHODCALLTYPE *o_Const)(ID3D12GraphicsCommandList *, UINT, UINT, UINT) = nullptr;
static void STDMETHODCALLTYPE h_Const(ID3D12GraphicsCommandList *cl, UINT i, UINT v, UINT at) { note_consts(cl, i, 1, &v, at); o_Const(cl, i, v, at); }
static void (STDMETHODCALLTYPE *o_Consts)(ID3D12GraphicsCommandList *, UINT, UINT, const void *, UINT) = nullptr;
static void STDMETHODCALLTYPE h_Consts(ID3D12GraphicsCommandList *cl, UINT i, UINT n, const void *p, UINT at) { note_consts(cl, i, n, p, at); o_Consts(cl, i, n, p, at); }
using PFN_RootBuf = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
static PFN_RootBuf o_RootBuf[3] = {};
template <int K> static void STDMETHODCALLTYPE h_RootBuf(ID3D12GraphicsCommandList *cl, UINT i, D3D12_GPU_VIRTUAL_ADDRESS v) { note_arg(cl, i, 3 + K, v); o_RootBuf[K](cl, i, v); }
static HRESULT (STDMETHODCALLTYPE *o_Reset)(ID3D12GraphicsCommandList *, ID3D12CommandAllocator *, ID3D12PipelineState *) = nullptr;
static HRESULT STDMETHODCALLTYPE h_Reset(ID3D12GraphicsCommandList *cl, ID3D12CommandAllocator *a, ID3D12PipelineState *p)
{
	const bool on = noting(); if (RootArgs *e = args_of(cl, on)) { clear_args(*e); e->fresh = on; }
	return o_Reset(cl, a, p);
}

// binds them again
static void put_args(ID3D12GraphicsCommandList *cl, const RootArgs &r)
{
	for (UINT i = 0; i < 24; ++i)
	{
		const auto &a = r.a[i];
		if (a.kind == 1) o_Table(cl, i, { a.v }); else if (a.kind == 2) o_Consts(cl, i, a.num, a.c, 0); else if (a.kind >= 3 && a.kind <= 5) o_RootBuf[a.kind - 3](cl, i, a.v);
	}
}

// ---- building it (worker thread)
static bool light_build2(ID3D12Device *dev, HRESULT(WINAPI *compile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **))
{
	if (g_light.cs.load()) return true;
	ID3DBlob *code = nullptr, *err = nullptr, *sig = nullptr; ID3D12PipelineState *cs = nullptr;
	HRESULT hr = compile(kLightShader, strlen(kLightShader), "light", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
	if (FAILED(hr)) { logf("light: shader failed: %s", err ? (const char *)err->GetBufferPointer() : "?"); return false; }
	D3D12_ROOT_PARAMETER p[4] = {}; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 10;
	p[1].ParameterType = p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[2].Descriptor.ShaderRegister = 1; p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	D3D12_ROOT_SIGNATURE_DESC rd = { 4, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	auto ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
	hr = ser ? ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr) : E_FAIL;
	if (SUCCEEDED(hr)) hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&g_light.rs);
	if (SUCCEEDED(hr)) { D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = g_light.rs; d.CS = { code->GetBufferPointer(), code->GetBufferSize() }; hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&cs); }
	if (sig) sig->Release(); if (code) code->Release();
	if (FAILED(hr)) { logf("light: setup failed: %08lx", (unsigned long)hr); return false; }
	g_light.cs = cs; return true;
}
template <class F> static bool light_build(ID3D12Device *dev, F compile) { const bool ok = light_build2(dev, compile); if (!ok) g_lightBroken = true; return ok; }
static ID3D12Resource *light_buffer(ID3D12Device *dev, UINT64 size, bool upload)
{
	D3D12_HEAP_PROPERTIES hp = {}; hp.Type = upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; if (!upload) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	ID3D12Resource *r = nullptr; dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, upload ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, nullptr, __uuidof(ID3D12Resource), (void **)&r); return r;
}
// frees the memory (about 510 MB for a 4K photo) some seconds after a photo; worker thread
static void light_idle()
{
	std::lock_guard<std::mutex> lk(g_lightMx); const ULONGLONG u = g_light.used.load(); if (!u || photo_running() || GetTickCount64() - u < 10000) return;
	for (ID3D12Resource **r : { &g_light.pic, &g_light.sum, &g_light.grid }) { if (*r) (*r)->Release(); *r = nullptr; }
	g_light.picSize = g_light.sumSize = 0; g_light.gridCpu = nullptr; g_light.used = 0;
}

constexpr int kGridBytes = 65 * 37 * 4;
static void light_grids(const MvSettings &s, uint8_t *to)      // what each frame counts, over the picture (cat-eye)
{
	static CatGrid g; static const uint8_t *at = nullptr; static float is[8];
	const float now[8] = { s.gap, (float)s.blades, s.bladeRot, s.anamorphic, s.discEdge, s.fringe, s.catEye, 1 }; if (at == to && !memcmp(is, now, sizeof is)) return;
	at = to; memcpy(is, now, sizeof is);
	for (int n = 0; n < lens_points(s); ++n)
	{
		float w[3]; lens_weights(s, n, w); if (s.catEye > 0) cat_grid(s, n, w, g);
		float *o = (float *)(to + n * kGridBytes); for (int j = 0; j <= kGy; ++j) for (int i = 0; i <= kGx; ++i) *o++ = s.catEye > 0 ? g.w[j][i][0] : w[0];
	}
}

// Draws the composite layer by layer and adds them up. part = the pipelines for the layers, whole = the normal one (bound now). false = nothing was done
static bool light_draw(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *const part[4], ID3D12PipelineState *whole, DXGI_FORMAT fmt, void (STDMETHODCALLTYPE *setPso)(ID3D12GraphicsCommandList *, ID3D12PipelineState *), UINT vc, UINT ic, UINT sv, UINT si)
{
	std::lock_guard<std::mutex> lk(g_lightMx);
	int n = -1; MvSettings s; DofInfo dof; { std::lock_guard<std::mutex> l2(g_mvMx); if (g_run && g_frames.num) { const int i = g_frames.num - 1 - g_mv.lag; n = g_frames.idx[(i < 0 ? 0 : i) & 63]; } s = g_mv; dof = g_dofInfo; }
	if (n < 0 || g_lightFail) return false;
	if (n == 0) { g_lightFrames = 0; g_light.last = -1; }
	if (n > 0 && !g_lightFrames) return false;
	auto fail = [&](const char *why) { logf("light: frame %d: %s, photo averaged the old way", n, why); g_lightFail = true; g_lightBroken = true; g_lightFrames = 0; return false; };
	if (tl_rt.cl != cl || !tl_rt.rtv) return fail("no render target seen");
	if (tl_rt.pass) return fail("inside a render pass");
	ID3D12Resource *rt = nullptr; { std::lock_guard<std::mutex> l2(g_rtvMx); auto it = g_rtvs.find(tl_rt.rtv); if (it != g_rtvs.end()) rt = it->second; }
	if (!rt) return fail("render target unknown");
	if (fmt != DXGI_FORMAT_R16G16B16A16_FLOAT && fmt != DXGI_FORMAT_R11G11B10_FLOAT) return fail("other colour format");
	const D3D12_RESOURCE_DESC d = rt->GetDesc(); if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1 || d.MipLevels != 1 || d.DepthOrArraySize != 1) return fail("unexpected render target");
	RootArgs *args = args_of(cl, false); if (!args || !args->fresh) return fail("command list older than the photo");
	for (auto &a : args->a) if (a.kind == 9) return fail("too many root constants");
	ID3D12Device *dev = g_device.load(); const UINT W = (UINT)d.Width, H = d.Height, pitch = (W * (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4) + 255) & ~255u; const UINT64 ps = (UINT64)pitch * H, ss = (UINT64)W * H * 56;
	if (g_light.picSize != ps || g_light.sumSize != ss || !g_light.grid)
	{
		if (n > 0) return fail("picture size changed");
		for (ID3D12Resource **r : { &g_light.pic, &g_light.sum, &g_light.grid }) { if (*r) (*r)->Release(); *r = nullptr; }     // last used by a photo that is long done
		g_light.pic = light_buffer(dev, ps, false); g_light.sum = light_buffer(dev, ss, false); g_light.grid = light_buffer(dev, kGridBytes * kFrames, true); g_light.picSize = ps; g_light.sumSize = ss;
		if (!g_light.pic || !g_light.sum || !g_light.grid || FAILED(g_light.grid->Map(0, nullptr, (void **)&g_light.gridCpu))) { g_light.picSize = 0; return fail("no memory"); }
	}
	if (n == 0) light_grids(s, g_light.gridCpu);
	if (n == 0 && g_light.used.exchange(GetTickCount64()) + 2000 < GetTickCount64()) logf("light: averaging real light, %u x %u, format %d, memory %llu MB", W, H, (int)fmt, (ps + ss) >> 20);
	g_light.used = GetTickCount64();
	auto turn = [&](std::initializer_list<std::tuple<ID3D12Resource *, D3D12_RESOURCE_STATES, D3D12_RESOURCE_STATES>> l) {
		D3D12_RESOURCE_BARRIER b[3] = {}; UINT k = 0; for (auto &[r, x, y] : l) { if (x == y) { b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; b[k].UAV.pResource = r; } else b[k].Transition = { r, 0, x, y }; ++k; } cl->ResourceBarrier(k, b); };
	const auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE, DST = D3D12_RESOURCE_STATE_COPY_DEST, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, COM = D3D12_RESOURCE_STATE_COMMON;
	D3D12_TEXTURE_COPY_LOCATION tex = {}, buf = {}; tex.pResource = rt; tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; buf.pResource = g_light.pic; buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; buf.PlacedFootprint.Footprint = { fmt, W, H, 1, pitch };
	const bool again = n > 0 && (n == g_light.last || n == kShow);   // only show the average (also when the same frame comes twice)
	turn({ { g_light.pic, COM, DST }, { g_light.sum, COM, UA } });
	const float reach = s.calm && n == kShow ? kReach * 0.5f * H * lens_texels(s, dof) * dof.ndcPerTexel : 0;
	uint32_t c[10] = { W, H, pitch, (uint32_t)fmt, 0, n == 0, (uint32_t)((n < kFrames ? n : 0) * kGridBytes) }; memcpy(c + 7, &s.boost, 8); memcpy(c + 9, &reach, 4);
	auto bind = [&](uint32_t mode) {
		setPso(cl, g_light.cs.load()); o_RootSig(cl, g_light.rs); o_Consts(cl, 0, 10, c, 0); o_Const(cl, 0, mode, 4);
		o_RootBuf[2](cl, 1, g_light.pic->GetGPUVirtualAddress()); o_RootBuf[2](cl, 2, g_light.sum->GetGPUVirtualAddress()); o_RootBuf[1](cl, 3, g_light.grid->GetGPUVirtualAddress()); };
	static const int order[4] = { 3, 0, 1, 2 };                      // shares first
	if (!again)
		for (int k = 0; k < 4; ++k)
		{
			setPso(cl, part[order[k]]); o_Draw(cl, vc, ic, sv, si);
			turn({ { rt, RT, SRC } }); cl->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr);
			turn({ { rt, SRC, RT }, { g_light.pic, DST, UA }, { g_light.sum, UA, UA } });
			bind(k); o_Dispatch(cl, (W + 15) / 16, (H + 15) / 16, 1);
			turn({ { g_light.pic, UA, DST } });
		}
	turn({ { g_light.pic, DST, UA }, { g_light.sum, UA, UA } });
	bind(4); o_Dispatch(cl, (W + 15) / 16, (H + 15) / 16, 1);
	turn({ { g_light.pic, UA, SRC }, { rt, RT, DST } }); cl->CopyTextureRegion(&tex, 0, 0, 0, &buf, nullptr);
	turn({ { rt, DST, RT }, { g_light.pic, SRC, COM }, { g_light.sum, UA, COM } });
	setPso(cl, whole);
	if (args->rs) { o_RootSig(cl, args->rs); put_args(cl, *args); }
	if (again) return true;
	if (n != g_lightFrames.exchange(n + 1) && n) logf("light: frame %d came after %d", n, g_light.last);
	g_light.last = n; return true;
}
