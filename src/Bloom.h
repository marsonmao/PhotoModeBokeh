#pragma once

static const char *kBloomHash = "e06807a9ae99";
static const char *kBloomShader = R"(
cbuffer C : register(b0) { uint W, H, Pitch, Fmt, Mode; float Fresh, Reach, Cap, From, Keep; };
RWByteAddressBuffer pic : register(u0);
RWByteAddressBuffer work : register(u1);
ByteAddressBuffer sharp : register(t0);
#define LW 960
#define LH 540
#define GW 64
#define GH 36
#define CELL 15
#define COL (LW * LH * 8)
#define KEEP (LW * LH * 16)
#define SUMS (LW * LH * 20)
#define PART (SUMS + GW * GH * 24)
#define FULL (PART + GW * GH * 12)
float3 Get(uint2 p)
{
	if (Fmt == 10) { const uint2 v = pic.Load2(p.y * Pitch + p.x * 8); return clamp(float3(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y)), 0, 60000); }
	const uint v = pic.Load(p.y * Pitch + p.x * 4);
	return min(float3(f16tof32((v & 0x7ff) << 4), f16tof32((v >> 11 & 0x7ff) << 4), f16tof32((v >> 22) << 5)), 60000);
}
float3 Low(float3 v) { return v * min(1, Cap / max(max(v.x, max(v.y, v.z)), 1e-6)); }
float3 Un(uint2 v) { return float3(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y)); }
float3 Seen(uint at, int2 p)
{
	const float s = From / LW, need = max(2.3 - s * s / 12, 0), side = min(need / max(s * s - need, 0.5 * need + 1e-3), 2) * 0.5; float3 c = 0;
	for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) { const int2 q = clamp(p + int2(x, y), 0, int2(LW, LH) - 1); c += Un(work.Load2(at + (q.y * LW + q.x) * 8)) * (x ? side : 1) * (y ? side : 1); }
	return Low(c / ((1 + 2 * side) * (1 + 2 * side)));
}
uint2 Half(float3 v) { v = clamp(v, 0, 65000); return uint2(f32tof16(v.x) | f32tof16(v.y) << 16, f32tof16(v.z)); }
float3 Kept(uint2 p) { const uint v = work.Load(KEEP + (p.y * LW + p.x) * 4); return float3(v & 2047, v >> 11 & 2047, v >> 22) / float3(2047, 2047, 1023); }
float3 Part(int2 c) { c = clamp(c, 0, int2(GW, GH) - 1); return asfloat(work.Load3(PART + (c.y * GW + c.x) * 12)); }
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID)
{
	const uint2 p = id.xy;
	if (Mode == 0)
	{
		if (p.x >= LW || p.y >= LH) return;
		const uint a = (p.y * LW + p.x) * 8; const float3 s = max(Un(sharp.Load2(a)), 0);
		if (Fresh >= 1) work.Store2(a, Half(s)); else if (Fresh > 0) work.Store2(a, Half(lerp(Un(work.Load2(a)), s, Fresh)));
		float3 c = 0; for (int k = 0; k < 16; ++k) c += Get(min(uint2((float2(p) + (float2(k & 3, k >> 2) + 0.5) / 4) / float2(LW, LH) * float2(W, H)), uint2(W, H) - 1));
		work.Store2(COL + a, Half(c / 16)); if (all(p == 0)) work.Store(FULL, 1);
	}
	else if (Mode == 1)
	{
		if (p.x >= GW || p.y >= GH) return; float3 more = 0, less = 0;
		for (uint y = 0; y < CELL; ++y) for (uint x = 0; x < CELL; ++x)
		{
			const int2 q = p * CELL + uint2(x, y); const float3 d = Seen(COL, q) - Seen(0, q);
			more += max(d, 0); less += max(-d, 0);
		}
		const uint a = SUMS + (p.y * GW + p.x) * 24; work.Store3(a, asuint(more)); work.Store3(a + 12, asuint(less));
	}
	else if (Mode == 2)
	{
		if (p.x >= GW || p.y >= GH) return; float3 more = 0, less = 0; const int r = (int)ceil(2 * Reach);
		for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x)
		{
			const int2 c = int2(p) + int2(x, y); if (any(c < 0) || any(c >= int2(GW, GH))) continue;
			const float w = exp(-0.5 * (x * x + y * y) / (Reach * Reach)); const uint a = SUMS + (c.y * GW + c.x) * 24;
			more += w * asfloat(work.Load3(a)); less += w * asfloat(work.Load3(a + 12));
		}
		work.Store3(PART + (p.y * GW + p.x) * 12, asuint(saturate((less + 1e-6) / (more + 1e-6))));
	}
	else if (Mode == 3)
	{
		if (p.x >= LW || p.y >= LH) return;
		const float3 c = Seen(COL, p), more = max(c - Seen(0, p), 0);
		const float2 g = (float2(p) + 0.5) / CELL - 0.5, f = frac(g); const int2 i = int2(floor(g));
		const float3 part = lerp(lerp(Part(i), Part(i + int2(1, 0)), f.x), lerp(Part(i + int2(0, 1)), Part(i + 1), f.x), f.y);
		const uint3 q = (uint3)(saturate((c - (1 - part) * more) / max(c, 1e-6)) * float3(2047, 2047, 1023) + 0.5);
		work.Store(KEEP + (p.y * LW + p.x) * 4, any(c > 0) ? q.x | q.y << 11 | q.z << 22 : 0xffffffff);
	}
	else
	{
		if (p.x >= W || p.y >= H || work.Load(FULL) != 1) return;
		const float2 at = (float2(p) + 0.5) / float2(W, H) * float2(LW, LH) - 0.5 + 1.0 / 256, f = frac(at) * (frac(at) > 1.0 / 64); const int2 g = int2(floor(at)), m = int2(LW, LH) - 1;
		float3 k = lerp(lerp(Kept(clamp(g, 0, m)), Kept(clamp(g + int2(1, 0), 0, m)), f.x), lerp(Kept(clamp(g + int2(0, 1), 0, m)), Kept(clamp(g + 1, 0, m)), f.x), f.y);
		if (all(k >= 1)) return;
		k = lerp(k, 1, Keep);
		if (Fmt == 10) { const uint b = p.y * Pitch + p.x * 8, w = pic.Load(b + 4) & 0xffff0000; const uint2 v = Half(Get(p) * k); pic.Store2(b, uint2(v.x, v.y | w)); }
		else { const uint3 h = f32tof16(Get(p) * k * (1 + 1.0 / float3(128, 128, 64))); pic.Store(p.y * Pitch + p.x * 4, (h.x >> 4) | (h.y >> 4) << 11 | (h.z >> 5) << 22); }
	}
}
)";

struct Bloom
{
	std::atomic<ID3D12PipelineState *> game[8]{}; std::atomic<ID3D12PipelineState *> cs{ nullptr }; ID3D12RootSignature *rs = nullptr; ID3D12Resource *pic = nullptr, *work = nullptr; UINT64 picSize = 0;
	std::atomic<UINT> W{ 0 }, H{ 0 }; UINT top = 0; float reach = 0, cap = 0, from = 0; std::string steps; int seen = 0; std::atomic<ULONGLONG> used{ 0 }; std::atomic<float> keep{ 0 }; std::atomic<bool> on{ true }, broken{ false }, said{ false }, saidNo{ false };
};
static Bloom g_bloom;
static std::mutex g_bloomMx;
constexpr UINT64 kBloomWork = (UINT64)kMeterW * kMeterH * 20 + 64 * 36 * 36 + 16;

static void bloom_see(const D3D12_SHADER_BYTECODE &ps, ID3D12PipelineState *pso)
{
	const uint8_t *p = (const uint8_t *)ps.pShaderBytecode; if (!p || ps.BytecodeLength < 20 || !pso || memcmp(p, "DXBC", 4)) return;
	char h[13]; for (int i = 0; i < 6; ++i) snprintf(h + 2 * i, 3, "%02x", p[4 + i]);
	if (memcmp(h, kBloomHash, 12)) return;
	std::lock_guard<std::mutex> lk(g_bloomMx);
	for (auto &g : g_bloom.game) { if (g.load() == pso) return; if (!g.load()) { pso->AddRef(); g = pso; logf("found the glow pass: pipeline %p", (void *)pso); return; } }
}
static bool bloom_is(ID3D12PipelineState *pso) { if (pso) for (auto &g : g_bloom.game) { ID3D12PipelineState *q = g.load(std::memory_order_relaxed); if (q == pso) return true; if (!q) break; } return false; }
static bool bloom_wanted() { return g_bloom.cs.load(std::memory_order_acquire) && g_bloom.on.load(std::memory_order_relaxed) && g_bloom.keep.load(std::memory_order_relaxed) < 1 && !g_bloom.broken.load(std::memory_order_relaxed) && meter_wanted(); }

template <class C> static void bloom_build(ID3D12Device *dev, C compile)
{
	Bloom &b = g_bloom; if (!b.on || b.broken || b.cs.load()) return;
	if (!b.game[0].load()) { static std::atomic<bool> told{ false }; if (g_dofAt && !told.exchange(true)) logf("glow: the game's glow pass was not found, light discs glow more than in the game"); return; }
	auto fail = [&](const char *why) { logf("glow: %s, light discs glow more than in the game", why); b.broken = true; };
	ID3DBlob *code = nullptr, *err = nullptr, *sig = nullptr; ID3D12PipelineState *cs = nullptr;
	if (FAILED(compile(kBloomShader, strlen(kBloomShader), "bloom", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err))) { logf("glow: %s", err ? (const char *)err->GetBufferPointer() : "?"); return fail("no shader"); }
	D3D12_ROOT_PARAMETER p[4] = {}; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 10;
	p[1].ParameterType = p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; p[2].Descriptor.ShaderRegister = 1; p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	const D3D12_ROOT_SIGNATURE_DESC rd = { 4, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	auto ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
	HRESULT hr = ser ? ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr) : E_FAIL;
	if (SUCCEEDED(hr)) hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&b.rs);
	if (SUCCEEDED(hr)) { D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = b.rs; d.CS = { code->GetBufferPointer(), code->GetBufferSize() }; hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&cs); }
	if (sig) sig->Release();
	code->Release();
	if (FAILED(hr)) return fail("setup failed");
	b.cs.store(cs, std::memory_order_release); logf("glow: ready");
}

static void bloom_idle()
{
	std::lock_guard<std::mutex> lk(g_bloomMx); Bloom &b = g_bloom; const ULONGLONG u = b.used.load(); if (!u || GetTickCount64() - u < 10000) return;
	for (ID3D12Resource **r : { &b.pic, &b.work }) { if (*r) (*r)->Release(); *r = nullptr; }
	b.picSize = 0; b.used = 0; b.W = b.H = b.top = 0;
}

struct BloomRun
{
	ID3D12GraphicsCommandList *cl; RootArgs *args; ID3D12Resource *rt; UINT mip, W, H, pitch; DXGI_FORMAT fmt;
	void turn(std::initializer_list<std::tuple<ID3D12Resource *, UINT, D3D12_RESOURCE_STATES, D3D12_RESOURCE_STATES>> l)
	{
		D3D12_RESOURCE_BARRIER b[3] = {}; UINT k = 0;
		for (auto &[r, sub, x, y] : l) { if (x == y) { b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; b[k].UAV.pResource = r; } else b[k].Transition = { r, sub, x, y }; ++k; }
		cl->ResourceBarrier(k, b);
	}
	D3D12_TEXTURE_COPY_LOCATION tex() const { D3D12_TEXTURE_COPY_LOCATION t = {}; t.pResource = rt; t.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; t.SubresourceIndex = mip; return t; }
	D3D12_TEXTURE_COPY_LOCATION buf() const { D3D12_TEXTURE_COPY_LOCATION t = {}; t.pResource = g_bloom.pic; t.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; t.PlacedFootprint.Footprint = { fmt, W, H, 1, pitch }; return t; }
	void bind(float fresh)
	{
		const float keep = g_bloom.keep; uint32_t c[10] = { W, H, pitch, (uint32_t)fmt, 0 }; memcpy(c + 5, &fresh, 4); memcpy(c + 6, &g_bloom.reach, 4); memcpy(c + 7, &g_bloom.cap, 4); memcpy(c + 8, &g_bloom.from, 4); memcpy(c + 9, &keep, 4);
		o_SetPSO(cl, g_bloom.cs.load()); o_RootSig(cl, g_bloom.rs); o_Consts(cl, 0, 10, c, 0);
		o_RootBuf[2](cl, 1, g_bloom.pic->GetGPUVirtualAddress()); o_RootBuf[2](cl, 2, g_bloom.work->GetGPUVirtualAddress()); o_RootBuf[1](cl, 3, g_meter.boxBuf.load()->GetGPUVirtualAddress());
	}
	void back(ID3D12PipelineState *pso) { o_SetPSO(cl, pso); if (args->rs) { o_RootSig(cl, args->rs); put_args(cl, *args); } }
};
static const char *bloom_target(ID3D12GraphicsCommandList *cl, BloomRun &r)
{
	if (tl_rt.cl != cl || !tl_rt.rtv) return "no render target seen";
	if (tl_rt.pass) return "inside a render pass";
	Rtv v = {}; { std::lock_guard<std::mutex> lk(g_rtvMx); auto it = g_rtvs.find(tl_rt.rtv); if (it != g_rtvs.end()) v = it->second; }
	if (!v.res) return "render target unknown";
	const D3D12_RESOURCE_DESC d = v.res->GetDesc(); if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1 || d.DepthOrArraySize != 1 || v.mip >= d.MipLevels) return "unexpected render target";
	r = { cl, args_of(cl, false), v.res, v.mip, (UINT)(d.Width >> v.mip), (UINT)(d.Height >> v.mip), 0, v.format != DXGI_FORMAT_UNKNOWN ? v.format : d.Format };
	if (r.fmt != DXGI_FORMAT_R16G16B16A16_FLOAT && r.fmt != DXGI_FORMAT_R11G11B10_FLOAT) return "other colour format";
	r.pitch = (r.W * (r.fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4) + 255) & ~255u;
	if (!r.args || !r.args->fresh) return "root arguments not known";
	for (auto &a : r.args->a) if (a.kind == 9) return "too many root constants";
	return nullptr;
}
static void bloom_no(const char *what, const char *why) { if (!g_bloom.saidNo.exchange(true)) logf("glow: %s: %s", what, why); }

static void bloom_take(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *whole)
{
	Bloom &b = g_bloom; if (!bloom_wanted() || g_meter.age.load() != 0 || !g_meter.boxed) return;
	std::lock_guard<std::mutex> lk(g_bloomMx); BloomRun r = {}; if (const char *why = bloom_target(cl, r)) return bloom_no("picture not read", why);
	int n = -1; float texels, gain; { std::lock_guard<std::mutex> l2(g_mvMx); if (g_run && g_frames.num) { const int i = g_frames.num - 1 - g_mv.lag; n = g_frames.idx[(i < 0 ? 0 : i) & 63]; } texels = g_dofInfo.focus > 0 ? lens_texels(g_mv, g_dofInfo) : 0; gain = fmaxf(g_mv.gain, g_mv.boost); }
	if (gain <= 0 || r.W < kMeterW || r.H < kMeterH) { b.used = 0; return; }
	const UINT64 size = (UINT64)r.pitch * r.H; bool first = !b.work;
	if (b.picSize != size || !b.work)
	{
		if (b.pic) { if (GetTickCount64() - b.used < 1000) return; b.pic->Release(); b.pic = nullptr; }
		b.pic = light_buffer(g_device.load(), size, false); if (!b.work) b.work = light_buffer(g_device.load(), kBloomWork, false); b.picSize = size;
		if (!b.pic || !b.work) { b.broken = true; return bloom_no("picture not read", "no memory"); }
	}
	b.used = GetTickCount64(); if (b.W != r.W || b.H != r.H) b.top = 0; b.W = r.W; b.H = r.H; b.reach = fminf(fmaxf(texels * 2 / r.W * 64 * 0.8f, 2), 6);
	const auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE, DST = D3D12_RESOURCE_STATE_COPY_DEST, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, COM = D3D12_RESOURCE_STATE_COMMON;
	const D3D12_TEXTURE_COPY_LOCATION tex = r.tex(), buf = r.buf();
	r.turn({ { r.rt, r.mip, RT, SRC }, { b.pic, 0, COM, DST }, { b.work, 0, COM, UA } }); cl->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr);
	r.turn({ { r.rt, r.mip, SRC, RT }, { b.pic, 0, DST, UA } });
	r.bind(first || n <= 0 ? 1.0f : n < kLens ? 1.0f / (n + 1) : 0.0f);
	o_Dispatch(cl, kMeterW / 8, (kMeterH + 7) / 8, 1);
	r.turn({ { b.pic, 0, UA, COM }, { b.work, 0, UA, COM } });
	r.back(whole);
}

static float bloom_limit(UINT W, UINT H, float &from)
{
	const unsigned have = tl_cbvNum < kRing ? tl_cbvNum : kRing; std::lock_guard<std::mutex> lk(g_upMx);
	for (unsigned i = 0; i < have; ++i)
	{
		const D3D12_GPU_VIRTUAL_ADDRESS va = tl_cbv[(tl_cbvNum - 1 - i) % kRing]; auto it = g_uploads.upper_bound(va); if (it == g_uploads.begin()) continue;
		--it; const UINT64 off = va - it->first; if (off + 256 > it->second.size) continue;
		float c[8]; memcpy(c, it->second.cpu + off, sizeof c);
		if (fabsf(c[2] * W - 1) < 0.02f && fabsf(c[3] * H - 1) < 0.02f && c[0] > 0 && c[0] < c[2] * 1.05f && c[6] > 0 && c[6] <= 1e30f) { from = 1 / c[0]; return c[6]; }
	}
	return 0;
}

static void bloom_put(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *game)
{
	Bloom &b = g_bloom; if (!bloom_wanted()) return;
	std::lock_guard<std::mutex> lk(g_bloomMx); const ULONGLONG u = b.used; if (!u || !b.pic || !b.work || GetTickCount64() - u > (photo_running() ? 5000 : 500)) return;
	BloomRun r = {}; const char *why = bloom_target(cl, r);
	if (why) return bloom_no("glow not corrected", why);
	if (b.seen < 16) { char s[24]; snprintf(s, sizeof s, " %ux%u", r.W, r.H); b.steps += s; if (++b.seen == 16) logf("glow: steps for %u x %u:%s", b.W.load(), b.H.load(), b.steps.c_str()); }
	if (r.W * 2 > b.W + 4 || r.H * 2 > b.H + 4 || r.W < b.top) return;
	b.top = r.W; b.from = r.W * 2.0f; const float cap = bloom_limit(r.W, r.H, b.from); b.cap = cap > 0 ? cap : 65000;
	const auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE, DST = D3D12_RESOURCE_STATE_COPY_DEST, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, COM = D3D12_RESOURCE_STATE_COMMON;
	const D3D12_TEXTURE_COPY_LOCATION tex = r.tex(), buf = r.buf();
	r.turn({ { r.rt, r.mip, RT, SRC }, { b.pic, 0, COM, DST }, { b.work, 0, COM, UA } }); cl->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr); r.turn({ { b.pic, 0, DST, UA } });
	r.bind(0); const UINT size_[3][2] = { { 8, 5 }, { 8, 5 }, { kMeterW / 8, (kMeterH + 7) / 8 } };
	for (UINT k = 0; k < 3; ++k) { o_Const(cl, 0, k + 1, 4); o_Dispatch(cl, size_[k][0], size_[k][1], 1); r.turn({ { b.work, 0, UA, UA } }); }
	o_Const(cl, 0, 4, 4); o_Dispatch(cl, (r.W + 7) / 8, (r.H + 7) / 8, 1);
	r.turn({ { r.rt, r.mip, SRC, DST }, { b.pic, 0, UA, SRC } }); cl->CopyTextureRegion(&tex, 0, 0, 0, &buf, nullptr);
	r.turn({ { r.rt, r.mip, DST, RT }, { b.pic, 0, SRC, COM }, { b.work, 0, UA, COM } });
	r.back(game); if (!b.said.exchange(true)) logf("glow: running (%u x %u, format %d, level %u, from %.0f, limit %.4g%s)", r.W, r.H, (int)r.fmt, r.mip, b.from, b.cap, cap > 0 ? "" : " not found");
}
