// Keeps the picture's brightness independent of the blur.
//
// The game sets its exposure from the average (of the logarithm) of the picture after depth of field. A strong blur spreads the
// lights over the dark parts, which raises that average: everything, V too, became up to half as bright. So the game measures the
// sharp picture instead, and no blur setting changes the exposure:
//  1. Before the blur is put into the picture, the sharp scene is drawn into a small picture of our own (kMeterW x kMeterH).
//  2. The game's first exposure pass (a 256 x 256 map of brightness) runs with the same code, but reads that small picture.
//     It keeps all of the game's own inputs, so its descriptors and resources are not touched: our pipeline has the game's root
//     signature plus one buffer.
// When anything is missing or unexpected, the game's own pass runs as always.
#pragma once

constexpr UINT kMeterW = 960, kMeterH = 540, kMeterPitch = kMeterW * 8;        // pitch: a multiple of 256
static const char *kMeterHash = "5e8aceca7cd4";
static const char *kMeterShader = R"(
#define W 960
#define H 540
#ifdef DRAW
Texture2D<float4> scene : register(t2);
float4 vs(uint id : SV_VertexID) : SV_Position { const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) }; return float4(p[id % 3], 0.5, 1); }
float4 ps(float4 pos : SV_Position) : SV_Target                 // the viewport stays the game's: only its corner lies on our small picture
{
	uint2 s; scene.GetDimensions(s.x, s.y); const int2 m = int2(s) - 1, p = int2(pos.xy / float2(W, H) * s);
	float3 c = 0; for (int k = -1; k <= 1; ++k) c += scene.Load(int3(clamp(p + int2(2, 1) * k, 0, m), 0)).rgb;      // the 3 places the game reads
	return float4(min(c / 3, 65000), 1);
}
#else
cbuffer COM : register(b6) { float2 Scale, Offset; float Warp, Gain; };
SamplerState smp : register(s0);
Texture2D<float> factor : register(t1); Texture2D<float> mask : register(t2);
struct Exposure { float a, b, c, d, e, f, g; }; StructuredBuffer<Exposure> expo : register(t3);
RWTexture2D<float> o : register(u0);
ByteAddressBuffer sharp : register(t0, space77);
[numthreads(64, 1, 1)] void cs(uint3 g : SV_GroupID, uint i : SV_GroupIndex)
{
	const uint2 id = g.xy * 8 + uint2(i >> 1 & 7, (i & 1) | (i >> 3 & 6)); const float2 p = (id * Scale + Offset) * 2 - 1;
	const float k = exp2(log2(sqrt(dot(p, p))) * Warp); const float2 uv = saturate((p * k + p) * 0.25 / sqrt(exp2(Warp * 0.5)) + 0.5);
	if (mask.SampleLevel(smp, uv, 0) >= 0.9) { o[id] = 0; return; }
	const uint2 q = min(uint2(uv * float2(W, H)), uint2(W, H) - 1), v = sharp.Load2(q.y * W * 8 + q.x * 8);
	const float3 c = float3(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y));
	o[id] = max(0, Gain * factor.SampleLevel(smp, uv, 0) * dot(c, float3(0.2126, 0.7152, 0.0722))) * expo[0].d;
}
#endif
)";

struct Meter
{
	std::atomic<ID3D12PipelineState *> orig{ nullptr }, twin{ nullptr }; ID3D12RootSignature *rootSig = nullptr, *ours = nullptr; UINT nodeMask = 0, extra = 0;
	std::atomic<ID3D12PipelineState *> draw[kNumTargets]{}; ID3D12PipelineState *drawFor[kNumTargets] = {};
	ID3D12Resource *pic = nullptr; std::atomic<ID3D12Resource *> buf{ nullptr }; ID3D12DescriptorHeap *heap = nullptr; D3D12_CPU_DESCRIPTOR_HANDLE rtv = {};
	std::atomic<unsigned> age{ 1000 };                                              // exposure passes since the last sharp picture
	std::atomic<bool> on{ true }, broken{ false }, said{ false };
	uint32_t gen = 1, built = 0;
};
static Meter g_meter;
static bool meter_wanted() { return g_meter.twin.load(std::memory_order_relaxed) && g_meter.on.load(std::memory_order_relaxed) && active(); }

// ---- the game's root signatures, as they were made
static std::mutex g_sigMx; static std::map<ID3D12RootSignature *, std::vector<uint8_t>> g_sigs;
static HRESULT (STDMETHODCALLTYPE *o_CreateSig)(ID3D12Device *, UINT, const void *, SIZE_T, REFIID, void **) = nullptr;
static HRESULT STDMETHODCALLTYPE h_CreateSig(ID3D12Device *d, UINT node, const void *blob, SIZE_T n, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateSig(d, node, blob, n, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp && blob && n < 65536) { std::lock_guard<std::mutex> lk(g_sigMx); g_sigs[(ID3D12RootSignature *)*pp].assign((const uint8_t *)blob, (const uint8_t *)blob + n); }
	return hr;
}

// a compute pipeline of the game was made: is it the exposure pass?
static void meter_see(const D3D12_SHADER_BYTECODE &cs, ID3D12PipelineState *pso, ID3D12RootSignature *rs, UINT nodeMask)
{
	const uint8_t *p = (const uint8_t *)cs.pShaderBytecode; if (!p || cs.BytecodeLength < 20 || !pso || !rs) return;
	char h[13]; for (int i = 0; i < 6; ++i) snprintf(h + 2 * i, 3, "%02x", p[4 + i]);
	if (memcmp(p, "DXBC", 4) || memcmp(h, kMeterHash, 12)) return;
	std::lock_guard<std::mutex> lk(g_slotMx);
	pso->AddRef(); rs->AddRef(); g_meter.orig = pso; g_meter.rootSig = rs; g_meter.nodeMask = nodeMask; g_meter.twin = nullptr; g_meter.gen++;     // the few old ones are kept: a list may still use them
	logf("found the exposure pass: pipeline %p", (void *)pso);
}

// the game's root signature plus one buffer (t0, space77)
static ID3D12RootSignature *meter_signature(ID3D12Device *dev, ID3D12RootSignature *game, UINT node, UINT &extra)
{
	std::vector<uint8_t> blob; { std::lock_guard<std::mutex> lk(g_sigMx); auto it = g_sigs.find(game); if (it != g_sigs.end()) blob = it->second; }
	const HMODULE dll = GetModuleHandleW(L"d3d12.dll");
	auto read = (PFN_D3D12_CREATE_VERSIONED_ROOT_SIGNATURE_DESERIALIZER)GetProcAddress(dll, "D3D12CreateVersionedRootSignatureDeserializer");
	auto write = (PFN_D3D12_SERIALIZE_VERSIONED_ROOT_SIGNATURE)GetProcAddress(dll, "D3D12SerializeVersionedRootSignature");
	if (blob.empty() || !read || !write) { logf("exposure: root signature unknown"); return nullptr; }
	ID3D12VersionedRootSignatureDeserializer *de = nullptr; const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *was = nullptr; ID3D12RootSignature *rs = nullptr; ID3DBlob *out = nullptr;
	HRESULT hr = read(blob.data(), blob.size(), __uuidof(ID3D12VersionedRootSignatureDeserializer), (void **)&de);
	if (SUCCEEDED(hr)) hr = de->GetRootSignatureDescAtVersion(D3D_ROOT_SIGNATURE_VERSION_1_1, &was);
	if (SUCCEEDED(hr))
	{
		D3D12_VERSIONED_ROOT_SIGNATURE_DESC d = *was; std::vector<D3D12_ROOT_PARAMETER1> p(d.Desc_1_1.pParameters, d.Desc_1_1.pParameters + d.Desc_1_1.NumParameters);
		D3D12_ROOT_PARAMETER1 x = {}; x.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV; x.Descriptor.RegisterSpace = 77; x.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
		extra = (UINT)p.size(); p.push_back(x); d.Desc_1_1.NumParameters = (UINT)p.size(); d.Desc_1_1.pParameters = p.data();
		hr = extra < 24 ? write(&d, &out, nullptr) : E_FAIL;
		if (SUCCEEDED(hr)) hr = dev->CreateRootSignature(node, out->GetBufferPointer(), out->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&rs);
	}
	if (FAILED(hr)) { logf("exposure: root signature failed: %08lx", (unsigned long)hr); rs = nullptr; }
	if (out) out->Release(); if (de) de->Release(); return rs;
}

// makes what is missing (worker thread); cheap when there is nothing to do
template <class C> static void meter_build(ID3D12Device *dev, C compile)
{
	Meter &m = g_meter; if (!m.on || m.broken || !m.orig.load()) return;
	auto code = [&](const char *entry, const char *target, bool draw) {
		const D3D_SHADER_MACRO defs[] = { { draw ? "DRAW" : "MAP", "1" }, { nullptr, nullptr } }; ID3DBlob *c = nullptr, *e = nullptr;
		if (FAILED(compile(kMeterShader, strlen(kMeterShader), "meter", defs, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &c, &e))) { logf("exposure: shader failed: %s", e ? (const char *)e->GetBufferPointer() : "?"); c = nullptr; }
		if (e) e->Release(); return c; };
	auto fail = [&](const char *why) { logf("exposure: %s, the game measures the blurred picture", why); m.broken = true; };
	if (!m.buf.load())
	{
		D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = kMeterW; d.Height = kMeterH; d.DepthOrArraySize = d.MipLevels = 1;
		d.SampleDesc.Count = 1; d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; const D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
		if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, __uuidof(ID3D12Resource), (void **)&m.pic)) || FAILED(dev->CreateDescriptorHeap(&h, __uuidof(ID3D12DescriptorHeap), (void **)&m.heap))) return fail("no memory");
		m.rtv = m.heap->GetCPUDescriptorHandleForHeapStart(); (o_CreateRtv ? o_CreateRtv(dev, m.pic, nullptr, m.rtv) : dev->CreateRenderTargetView(m.pic, nullptr, m.rtv));
		ID3D12Resource *b = light_buffer(dev, (UINT64)kMeterPitch * kMeterH, false); if (!b) return fail("no memory"); m.buf = b;
	}
	ID3DBlob *vs = nullptr, *ps = nullptr;
	for (int t = 0; t < kNumTargets; ++t)
	{
		if (kTargets[t].kind != COMPOSITE) continue;
		D3D12_GRAPHICS_PIPELINE_STATE_DESC d; ID3D12PipelineState *o, *q = nullptr;
		{ std::lock_guard<std::mutex> lk(g_slotMx); o = g_slots[t].orig.load(); if (!o || m.drawFor[t] == o) continue; d = g_slots[t].g; d.pRootSignature = g_slots[t].rootSig; }
		if (!vs) vs = code("vs", "vs_5_1", true);
		if (!ps) ps = code("ps", "ps_5_1", true);
		if (!vs || !ps) return fail("no shader");
		d.VS = { vs->GetBufferPointer(), vs->GetBufferSize() }; d.PS = { ps->GetBufferPointer(), ps->GetBufferSize() }; d.InputLayout = {}; d.DepthStencilState = {}; d.DSVFormat = DXGI_FORMAT_UNKNOWN;
		d.NumRenderTargets = 1; for (auto &f : d.RTVFormats) f = DXGI_FORMAT_UNKNOWN;
		d.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT; d.BlendState = {}; d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		const HRESULT hr = o_CreateGraphics ? o_CreateGraphics(dev, &d, __uuidof(ID3D12PipelineState), (void **)&q) : dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&q);
		if (FAILED(hr)) return fail("drawing the sharp picture not possible");
		m.drawFor[t] = o; m.draw[t] = q;
	}
	if (vs) vs->Release();
	if (ps) ps->Release();
	if (m.built != m.gen)
	{
		ID3D12RootSignature *rs; UINT node; uint32_t gen; { std::lock_guard<std::mutex> lk(g_slotMx); rs = m.rootSig; node = m.nodeMask; gen = m.gen; }
		ID3D12RootSignature *sig = meter_signature(dev, rs, node, m.extra); if (!sig) return fail("signature");
		ID3DBlob *cs = code("cs", "cs_5_1", false); if (!cs) return fail("no shader");
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = sig; d.CS = { cs->GetBufferPointer(), cs->GetBufferSize() }; d.NodeMask = node; ID3D12PipelineState *q = nullptr;
		const HRESULT hr = (o_CreateCompute ? o_CreateCompute(dev, &d, __uuidof(ID3D12PipelineState), (void **)&q) : dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&q)); cs->Release();
		if (FAILED(hr)) return fail("pipeline");
		std::lock_guard<std::mutex> lk(g_slotMx); m.built = gen; if (gen == m.gen) { m.ours = sig; m.twin.store(q, std::memory_order_release); logf("exposure: measured from the sharp picture"); }
	}
}

// draws the sharp scene into our picture; the composite's inputs are bound, its pipeline is `whole`
static void meter_draw(ID3D12GraphicsCommandList *cl, int t, ID3D12PipelineState *whole, UINT vc, UINT ic, UINT sv, UINT si)
{
	Meter &m = g_meter; ID3D12PipelineState *q = m.draw[t].load(std::memory_order_acquire); if (!q || m.drawFor[t] != g_slots[t].orig.load() || tl_rt.cl != cl || !tl_rt.rtv || tl_rt.pass) return;
	{
		std::lock_guard<std::mutex> lk(g_rtvMx); auto it = g_rtvs.find(tl_rt.rtv); if (it == g_rtvs.end()) return;
		const D3D12_RESOURCE_DESC d = it->second->GetDesc(); if (d.Width < kMeterW || d.Height < kMeterH) return;       // the viewport would not cover our picture
	}
	auto turn = [&](D3D12_RESOURCE_STATES pa, D3D12_RESOURCE_STATES pb, D3D12_RESOURCE_STATES ba, D3D12_RESOURCE_STATES bb) {
		D3D12_RESOURCE_BARRIER b[2] = {}; b[0].Transition = { m.pic, 0, pa, pb }; b[1].Transition = { m.buf.load(), 0, ba, bb }; cl->ResourceBarrier(2, b); };
	o_SetPSO(cl, q); o_SetRts(cl, 1, &m.rtv, FALSE, nullptr); o_Draw(cl, vc, ic, sv, si);
	o_SetRts(cl, tl_rt.n, tl_rt.all, tl_rt.one, tl_rt.hasDs ? &tl_rt.ds : nullptr); o_SetPSO(cl, whole);
	const auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE, DST = D3D12_RESOURCE_STATE_COPY_DEST, COM = D3D12_RESOURCE_STATE_COMMON;
	D3D12_TEXTURE_COPY_LOCATION tex = {}, buf = {}; tex.pResource = m.pic; tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; buf.pResource = m.buf; buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; buf.PlacedFootprint.Footprint = { DXGI_FORMAT_R16G16B16A16_FLOAT, kMeterW, kMeterH, 1, kMeterPitch };
	turn(RT, SRC, COM, DST); cl->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr); turn(SRC, RT, DST, COM);
	m.age.store(0, std::memory_order_release);
}

// runs the exposure pass on the sharp picture; false = nothing was done
static bool meter_dispatch(ID3D12GraphicsCommandList *cl, UINT x, UINT y, UINT z)
{
	Meter &m = g_meter; if (m.age.fetch_add(1) >= 4 || !meter_wanted()) return false;
	RootArgs *a = args_of(cl, false); if (!a || !a->fresh || !a->rs || a->rs != m.rootSig) return false;
	for (auto &e : a->a) if (e.kind == 9) return false;
	ID3D12PipelineState *orig = m.orig.load(), *twin = m.twin.load(std::memory_order_acquire); if (!twin) return false;
	o_SetPSO(cl, twin); o_RootSig(cl, m.ours); put_args(cl, *a); o_RootBuf[1](cl, m.extra, m.buf.load()->GetGPUVirtualAddress());
	o_Dispatch(cl, x, y, z);
	o_SetPSO(cl, orig); o_RootSig(cl, a->rs); put_args(cl, *a);
	if (!m.said.exchange(true)) logf("exposure: running (%u x %u groups)", x, y);
	return true;
}
