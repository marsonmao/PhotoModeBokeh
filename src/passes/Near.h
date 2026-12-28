#pragma once

#include "History.h"

static const char *kNearShader = R"(
cbuffer COM : register(b6, space0) { float4 c0, c1, c2; float2 c3; float4 look[4]; };
cbuffer SPC : register(b12, space0) { float4 g12[157]; };
Texture2D<float> depth : register(t0, space0);
RWByteAddressBuffer sum : register(u5, space77);
[numthreads(16, 16, 1)] void main(uint3 id : SV_DispatchThreadID)
{
	uint2 d; depth.GetDimensions(d.x, d.y); const float2 uv = (float2(id.xy) * 4 + 2) * c0.xy / c3; uint was;
	if (any(uv >= 1) || look[3].w != 1 || c2.w >= 0) return;
	const float at = max((depth.Load(int3(uv * d, 0)) * g12[26].x + g12[26].y) * g12[25].x + g12[25].y, 1e-7);
	const float over = (c1.y * at - 1 - c2.z) * c1.z * c2.y * look[0].x / max(look[0].y, 1);
	sum.InterlockedAdd(uint(clamp(over * 8, 0, 63)) * 4, 1, was);
}
)";

constexpr UINT kNearSlots = 64, kNearSize = kNearSlots * 4;
constexpr float kNearShare = 0.003f;
struct Near
{
	Past::Pass pass; ID3D12Resource *sum = nullptr, *back[4] = {}; uint32_t *p[4] = {}, last[kNearSlots] = {}; unsigned n = 0; std::atomic<bool> ready{ false }, broken{ false };
};
static Near g_nearPass;

static float near_over(const uint32_t *is, const uint32_t *was)
{
	uint32_t all = 0, top = 0; for (UINT i = 0; i < kNearSlots; ++i) all += is[i] - was[i];
	if (!all) return 0;
	for (UINT i = kNearSlots; i-- > 1;) if ((top += is[i] - was[i]) > all * kNearShare) return (i + 0.5f) / 8;
	return 0;
}

static void near_prep(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *orig, ID3D12PipelineState *back, UINT x, UINT y)
{
	Near &n = g_nearPass; if (!n.ready.load(std::memory_order_acquire) || g_photo.running() || !active() || n.pass.orig.load() != orig) return;
	const auto COM = D3D12_RESOURCE_STATE_COMMON, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE;
	auto turn = [&](D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER q = {}; q.Transition = { n.sum, 0, a, b }; cl->ResourceBarrier(1, &q); };
	RootArgs *a = args_of(cl, false); if (!a || !a->fresh || !a->rs || a->rs != n.pass.game) return;
	turn(COM, UA); const bool ran = past_run(cl, n.pass, back, n.sum, (x + 3) / 4, (y + 3) / 4, 1); turn(UA, SRC);
	const unsigned i = n.n % 4;
	if (ran)
	{
		if (n.n >= 4) { const float over = n.n > 4 ? near_over(n.p[i], n.last) : 0; memcpy(n.last, n.p[i], kNearSize); g_live.nearOver = over; g_live.nearAt = GetTickCount64(); }
		cl->CopyBufferRegion(n.back[i], 0, n.sum, 0, kNearSize); ++n.n;
	}
	turn(SRC, COM);
}

template <class C> static void near_build(ID3D12Device *dev, bool want, C compile)
{
	Near &n = g_nearPass; if (!want || n.broken) { n.ready = false; return; }
	ID3D12PipelineState *orig = nullptr; ID3D12RootSignature *game = nullptr; UINT node = 0;
	{ std::lock_guard<std::mutex> lk(g_slotMx); for (int t = 0; t < kNumTargets; ++t) if (kTargets[t].kind == PREP) { orig = g_slots[t].orig; game = g_slots[t].rootSig; node = g_slots[t].nodeMask; } }
	if (!orig || !game) return;
	if (n.ready && n.pass.orig.load() == orig && n.pass.game == game) return;
	auto fail = [&](const char *why) { logf("near: %s, photos of very near things blur more than the live view", why); n.broken = true; n.ready = false; };
	n.ready = false;
	if (!n.sum)
	{
		n.sum = light_buffer(dev, kNearSize, false); bool ok = n.sum != nullptr;
		D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_READBACK; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = kNearSize; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		for (int i = 0; ok && i < 4; ++i) ok = SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&n.back[i])) && SUCCEEDED(n.back[i]->Map(0, nullptr, (void **)&n.p[i]));
		if (!ok) return fail("no memory");
	}
	if (n.pass.game != game || !n.pass.twin.load())
	{
		ID3D12RootSignature *sig = meter_signature(dev, game, node, n.pass.extra, true); if (!sig) return fail("signature");
		ID3DBlob *cs = nullptr, *e = nullptr; ID3D12PipelineState *q = nullptr;
		if (FAILED(compile(kNearShader, strlen(kNearShader), "near", nullptr, nullptr, "main", "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &cs, &e))) { logf("near: %s", e ? (const char *)e->GetBufferPointer() : "?"); return fail("no shader"); }
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = sig; d.CS = { cs->GetBufferPointer(), cs->GetBufferSize() }; d.NodeMask = node; const HRESULT hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&q); cs->Release();
		if (FAILED(hr)) return fail("pipeline");
		n.pass.ours = sig; n.pass.game = game; n.pass.twin = q;
	}
	n.pass.orig = orig; n.ready.store(true, std::memory_order_release); logf("near: ready");
}
