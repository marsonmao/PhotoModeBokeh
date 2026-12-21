// Reads the game's own DoF constants (focus distance, blur size) when the first DoF pass is recorded.
// They reach the pass either as root constants or as a root constant buffer in an upload heap; both are covered.
#pragma once

struct RangeTag;
struct UploadRange { D3D12_GPU_VIRTUAL_ADDRESS va; UINT64 size; const uint8_t *cpu; RangeTag *tag; };
static std::mutex g_upMx;
static std::map<D3D12_GPU_VIRTUAL_ADDRESS, UploadRange> g_uploads;            // live upload buffers
static const GUID kRangeTag = { 0x6a1c5a0e, 0x51f2, 0x4a57, { 0x9d, 0x0c, 0x3e, 0x77, 0x21, 0x4b, 0x8e, 0x11 } };

// attached to each upload buffer; the runtime releases it when the buffer dies, which removes the entry
struct RangeTag final : IUnknown
{
	std::atomic<ULONG> refs{ 1 }; D3D12_GPU_VIRTUAL_ADDRESS va = 0;
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **pp) override { *pp = nullptr; return E_NOINTERFACE; }
	ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG n = --refs;
		if (!n)
		{
			{ std::lock_guard<std::mutex> lk(g_upMx); auto it = g_uploads.find(va); if (it != g_uploads.end() && it->second.tag == this) g_uploads.erase(it); }
			delete this;
		}
		return n;
	}
};

static void track_upload(ID3D12Resource *res)
{
	const D3D12_RESOURCE_DESC d = res->GetDesc();
	if (d.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || d.Width < 256) return;
	void *cpu = nullptr; D3D12_RANGE none = { 0, 0 };
	if (FAILED(res->Map(0, &none, &cpu)) || !cpu) return;                      // stays mapped, like the game's own
	auto *tag = new RangeTag; tag->va = res->GetGPUVirtualAddress();
	{ std::lock_guard<std::mutex> lk(g_upMx); g_uploads[tag->va] = { tag->va, d.Width, (const uint8_t *)cpu, tag }; }
	res->SetPrivateDataInterface(kRangeTag, tag);
	tag->Release();
}

using PFN_Committed = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device *, const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **);
using PFN_Placed = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device *, ID3D12Heap *, UINT64, const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **);
using PFN_RootCbv = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using PFN_RootConsts = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, const void *, UINT);
static PFN_Committed o_Committed = nullptr; static PFN_Placed o_Placed = nullptr; static PFN_RootCbv o_RootCbv = nullptr; static PFN_RootConsts o_RootConsts = nullptr;

static HRESULT STDMETHODCALLTYPE h_Committed(ID3D12Device *dev, const D3D12_HEAP_PROPERTIES *h, D3D12_HEAP_FLAGS f, const D3D12_RESOURCE_DESC *d, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE *c, REFIID riid, void **pp)
{
	const HRESULT hr = o_Committed(dev, h, f, d, st, c, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp && h && h->Type == D3D12_HEAP_TYPE_UPLOAD)
	{
		ID3D12Resource *r = nullptr;
		if (SUCCEEDED(static_cast<IUnknown *>(*pp)->QueryInterface(__uuidof(ID3D12Resource), (void **)&r)) && r) { track_upload(r); r->Release(); }
	}
	return hr;
}
static HRESULT STDMETHODCALLTYPE h_Placed(ID3D12Device *dev, ID3D12Heap *heap, UINT64 off, const D3D12_RESOURCE_DESC *d, D3D12_RESOURCE_STATES st, const D3D12_CLEAR_VALUE *c, REFIID riid, void **pp)
{
	const HRESULT hr = o_Placed(dev, heap, off, d, st, c, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp && heap && d && d->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER && heap->GetDesc().Properties.Type == D3D12_HEAP_TYPE_UPLOAD)
	{
		ID3D12Resource *r = nullptr;
		if (SUCCEEDED(static_cast<IUnknown *>(*pp)->QueryInterface(__uuidof(ID3D12Resource), (void **)&r)) && r) { track_upload(r); r->Release(); }
	}
	return hr;
}

// last compute root arguments recorded on this thread
static thread_local D3D12_GPU_VIRTUAL_ADDRESS tl_cbv[16];
static thread_local float tl_consts[16];
static thread_local UINT tl_constNum = 0;
static void STDMETHODCALLTYPE h_RootCbv(ID3D12GraphicsCommandList *cl, UINT i, D3D12_GPU_VIRTUAL_ADDRESS va) { if (i < 16) tl_cbv[i] = va; o_RootCbv(cl, i, va); }
static void STDMETHODCALLTYPE h_RootConsts(ID3D12GraphicsCommandList *cl, UINT i, UINT num, const void *data, UINT off)
{
	if (data && num >= 14 && off == 0) { tl_constNum = num < 16 ? num : 16; memcpy(tl_consts, data, tl_constNum * 4); }
	o_RootConsts(cl, i, num, data, off);
}

// c[0..13] = c0 (texel uv), c1 (near slope, near limit, far slope, far limit), c2 (max, texel scale), c3 (used part of the buffer)
static bool parse_dof(const float *c, DofInfo &o)
{
	if (!(c[0] > 0 && c[0] < 0.02f && c[1] > 0 && c[1] < 0.02f)) return false;
	if (!(c[4] > 0 && c[5] > 0 && c[6] > 0 && c[7] > 0) || fabsf(c[7] / c[5] - 1.5f) > 0.005f) return false;
	if (!(c[8] > 0 && c[8] < 50 && c[9] > 0 && c[9] < 5000 && c[13] > 0.2f && c[13] < 1.001f)) return false;
	o = { c[7] / 1.2f, c[8], c[9], 2.0f * c[1] / c[13], c[6] };
	return true;
}

static void read_dof_constants()
{
	if (!g_mvReady) return;
	DofInfo d; bool ok = false; const char *how = "root constants";
	if (tl_constNum >= 14) ok = parse_dof(tl_consts, d);
	for (int i = 0; i < 16 && !ok; ++i)
	{
		if (!tl_cbv[i]) continue;
		float c[14];
		{
			std::lock_guard<std::mutex> lk(g_upMx);
			auto it = g_uploads.upper_bound(tl_cbv[i]);
			if (it == g_uploads.begin()) continue;
			--it; const UINT64 off = tl_cbv[i] - it->first;
			if (off + sizeof c > it->second.size) continue;
			memcpy(c, it->second.cpu + off, sizeof c);
		}
		ok = parse_dof(c, d); how = "root buffer";
	}
	static std::atomic<int> logged{ 0 };
	if (!ok)
	{
		static std::atomic<int> misses{ 0 };
		if (misses.fetch_add(1) < 3)
		{
			int n = 0; for (auto v : tl_cbv) n += v != 0;
			std::lock_guard<std::mutex> lk(g_upMx);
			logf("DoF constants not readable (root constants %u, root buffers %d, upload buffers known %zu)", tl_constNum, n, g_uploads.size());
		}
		return;
	}
	if (logged.fetch_add(1) == 0) logf("DoF constants via %s: focus %.3f m, max %.3f x %.2f, far slope %.3f", how, d.focus, d.coc, d.scale, d.farSlope);
	std::lock_guard<std::mutex> lk(g_mvMx);
	g_dofInfo = d; g_dofAt = GetTickCount64();
}

static bool hook(void *target, void *detour, void **orig, const char *what);
static void install_constant_hooks(ID3D12Device *dev, ID3D12GraphicsCommandList *cl)
{
	auto vt = [](void *o, int i) { return (*reinterpret_cast<void ***>(o))[i]; };
	hook(vt(dev, 27), (void *)h_Committed, (void **)&o_Committed, "ID3D12Device::CreateCommittedResource");
	hook(vt(dev, 29), (void *)h_Placed, (void **)&o_Placed, "ID3D12Device::CreatePlacedResource");
	hook(vt(cl, 35), (void *)h_RootConsts, (void **)&o_RootConsts, "ID3D12GraphicsCommandList::SetComputeRoot32BitConstants");
	hook(vt(cl, 37), (void *)h_RootCbv, (void **)&o_RootCbv, "ID3D12GraphicsCommandList::SetComputeRootConstantBufferView");
}
