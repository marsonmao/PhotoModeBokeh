#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <cmath>
#include <cstddef>
#include "MinHook.h"

struct R4SemVer { uint8_t major; uint16_t minor; uint32_t patch; uint32_t prType; uint32_t prNumber; };
struct R4FileVer { uint16_t major, minor, build, revision; };
struct R4PluginInfo { R4SemVer sdk; const wchar_t *name; const wchar_t *author; R4SemVer version; R4FileVer runtime; };

static const wchar_t *kName = L"Photo Mode Bokeh";
#define PB_VERSION_MAJOR 1
#define PB_VERSION_MINOR 3
#define PB_VERSION_PATCH 3

static std::wstring g_dir;
static std::wstring g_cetDir;
static FILE *g_log = nullptr;
static std::mutex g_logMx;
static auto g_t0 = std::chrono::steady_clock::now();

static void logf(const char *fmt, ...)
{
	std::lock_guard<std::mutex> lk(g_logMx);
	if (!g_log) return;
	va_list ap; va_start(ap, fmt);
	fprintf(g_log, "[%9.3f] ", std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count());
	vfprintf(g_log, fmt, ap); fputc('\n', g_log); fflush(g_log);
	va_end(ap);
}

static std::atomic<bool> g_photoSet{ false }, g_photoWhole{ false };
enum Kind { GATHER = 0, FILL = 1, PREP = 2, COMPOSITE = 3 };
constexpr int kNumTargets = 9;
constexpr int kNumShaders = 6;
struct Target { const char *hashPrefix; int field; Kind kind; const char *label; };
static Target kTargets[kNumTargets] = {
	{ "fa7e56eb5182", 1, GATHER, "far blur (h)" },
	{ "186bf9fef815", 0, GATHER, "near blur (h)" },
	{ "abe57525e34b", 1, FILL,   "far combine (v)" },
	{ "7243773b51b6", 0, FILL,   "near combine (v)" },
	{ "0fe0b2d65057", 0, PREP,   "downsample + CoC" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite A" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite B" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite C" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite D" },
};

struct Slot
{
	std::atomic<ID3D12PipelineState *> orig{ nullptr };
	std::atomic<ID3D12PipelineState *> twin[2]{};
	ID3D12RootSignature *rootSig = nullptr;
	UINT nodeMask = 0;
	bool graphics = false;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
	std::vector<D3D12_INPUT_ELEMENT_DESC> il;
	std::vector<std::string> ilNames;
	std::atomic<ID3D12PipelineState *> part[4]{};
	std::string builtKey[2];
};
static Slot g_slots[kNumTargets];
static std::mutex g_slotMx;
static std::atomic<ID3D12Device *> g_device{ nullptr };
static std::atomic<bool> g_enabled{ true };
static std::atomic<bool> g_gate{ true };
static std::atomic<bool> g_complete{ false };
static std::atomic<bool> g_incompatible{ false };
static std::atomic<bool> g_mvReady{ false };
static bool active() { return g_mvReady.load(std::memory_order_relaxed) && g_enabled.load(std::memory_order_relaxed) && g_gate.load(std::memory_order_relaxed) && g_complete.load(std::memory_order_acquire); }
static std::atomic<uint32_t> g_rebuildGen{ 1 };

#include "Wrapped.h"
#include "Cover.h"
#include "MultiView.h"
#include "DofConstants.h"

static int match_target(const void *code, size_t size)
{
	if (!code || size < 20 || memcmp(code, "DXBC", 4) != 0) return -1;
	static const char *hx = "0123456789abcdef";
	char h[13];
	const uint8_t *p = static_cast<const uint8_t *>(code) + 4;
	for (int i = 0; i < 6; ++i) { h[2 * i] = hx[p[i] >> 4]; h[2 * i + 1] = hx[p[i] & 15]; }
	h[12] = 0;
	for (int t = 0; t < kNumTargets; ++t) if (memcmp(h, kTargets[t].hashPrefix, 12) == 0) return t;
	return -1;
}

static void register_pipeline(int t, ID3D12Device *dev, ID3D12PipelineState *pso, ID3D12RootSignature *rs, UINT nodeMask, const char *via)
{
	if (!pso || !rs || !take_device(dev)) return;
	std::lock_guard<std::mutex> lk(g_slotMx);
	Slot &s = g_slots[t];
	pso->AddRef(); rs->AddRef();
	ID3D12PipelineState *oldOrig = s.orig.exchange(pso);
	s.builtKey[0].clear(); s.builtKey[1].clear(); g_complete = false; g_photoSet = false; g_photoWhole = false;
	if (s.rootSig) s.rootSig->Release();
	s.rootSig = rs; s.nodeMask = nodeMask;
	if (oldOrig) oldOrig->Release();
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p", kTargets[t].label, kTargets[t].hashPrefix, via, (void *)pso);
}

static void register_graphics(int t, ID3D12Device *dev, ID3D12PipelineState *pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d, const char *via)
{
	if (!pso || !d.pRootSignature || !take_device(dev)) return;
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		int pick = -1;
		for (int u = 0; u < kNumTargets; ++u)
		{
			if (strcmp(kTargets[u].hashPrefix, kTargets[t].hashPrefix) != 0) continue;
			const Slot &q = g_slots[u];
			if (q.orig.load() && q.g.RTVFormats[0] == d.RTVFormats[0]) { pick = u; break; }
			if (!q.orig.load() && pick < 0) pick = u;
		}
		if (pick < 0) { g_incompatible = true; g_complete = false; g_rebuildGen++; logf("%s: no free slot for RT format %d", kTargets[t].label, (int)d.RTVFormats[0]); return; }
		t = pick;
	}
	if (d.StreamOutput.NumEntries || d.DS.BytecodeLength || d.HS.BytecodeLength || d.GS.BytecodeLength)
	{ g_incompatible = true; g_complete = false; g_rebuildGen++; logf("%s via %s: unexpected stages (SO/DS/HS/GS), not replaced", kTargets[t].label, via); return; }
	std::lock_guard<std::mutex> lk(g_slotMx);
	Slot &s = g_slots[t];
	pso->AddRef(); d.pRootSignature->AddRef();
	ID3D12PipelineState *oldOrig = s.orig.exchange(pso);
	s.builtKey[0].clear(); s.builtKey[1].clear(); g_complete = false; g_photoSet = false; g_photoWhole = false;
	if (s.rootSig) s.rootSig->Release();
	s.rootSig = d.pRootSignature; s.nodeMask = d.NodeMask;
	s.graphics = true;
	s.g = d;
	s.g.VS = {}; s.g.PS = {}; s.g.CachedPSO = {}; s.g.StreamOutput = {};
	s.il.assign(d.InputLayout.pInputElementDescs, d.InputLayout.pInputElementDescs + d.InputLayout.NumElements);
	s.ilNames.clear();
	for (auto &e : s.il) s.ilNames.emplace_back(e.SemanticName ? e.SemanticName : "");
	for (size_t i = 0; i < s.il.size(); ++i) s.il[i].SemanticName = s.ilNames[i].c_str();
	s.g.InputLayout = { s.il.empty() ? nullptr : s.il.data(), (UINT)s.il.size() };
	if (oldOrig) oldOrig->Release();
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p, RT0 format %d, %u RTs, input elements %u", kTargets[t].label, kTargets[t].hashPrefix, via,
		(void *)pso, (int)d.RTVFormats[0], d.NumRenderTargets, d.InputLayout.NumElements);
}

using PFN_CreateGraphics = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device *, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_LoadGraphics = HRESULT(STDMETHODCALLTYPE *)(ID3D12PipelineLibrary *, LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID, void **);
static PFN_CreateGraphics o_CreateGraphics = nullptr;
static PFN_LoadGraphics o_LoadGraphics = nullptr;
using PFN_CreateCompute = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device *, const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_CreateStream = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device2 *, const D3D12_PIPELINE_STATE_STREAM_DESC *, REFIID, void **);
using PFN_LoadCompute = HRESULT(STDMETHODCALLTYPE *)(ID3D12PipelineLibrary *, LPCWSTR, const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_LoadStream = HRESULT(STDMETHODCALLTYPE *)(ID3D12PipelineLibrary1 *, LPCWSTR, const D3D12_PIPELINE_STATE_STREAM_DESC *, REFIID, void **);
using PFN_SetPSO = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, ID3D12PipelineState *);

static PFN_CreateCompute o_CreateCompute = nullptr;
static PFN_CreateStream o_CreateStream = nullptr;
static PFN_LoadCompute o_LoadCompute = nullptr;
static PFN_LoadStream o_LoadStream = nullptr;
static PFN_SetPSO o_SetPSO = nullptr;
using PFN_Dispatch = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT);
static PFN_Dispatch o_Dispatch = nullptr;
static thread_local int tl_target = -1;
static std::atomic<unsigned> g_lastGrid[kNumTargets];

static ID3D12PipelineState *as_pso(REFIID riid, void *p)
{
	(void)riid; return static_cast<ID3D12PipelineState *>(p);
}

static void meter_see(const D3D12_SHADER_BYTECODE &cs, ID3D12PipelineState *pso, ID3D12RootSignature *rs, UINT nodeMask);
static void bloom_see(const D3D12_SHADER_BYTECODE &ps, ID3D12PipelineState *pso);
static HRESULT STDMETHODCALLTYPE h_CreateCompute(ID3D12Device *dev, const D3D12_COMPUTE_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateCompute(dev, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		meter_see(d->CS, as_pso(riid, *pp), d->pRootSignature, d->NodeMask);
		const int t = match_target(d->CS.pShaderBytecode, d->CS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE) register_pipeline(t, dev, as_pso(riid, *pp), d->pRootSignature, d->NodeMask, "CreateComputePipelineState");
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_CreateGraphics(ID3D12Device *dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateGraphics(dev, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		bloom_see(d->PS, as_pso(riid, *pp));
		const int t = match_target(d->PS.pShaderBytecode, d->PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE) register_graphics(t, dev, as_pso(riid, *pp), *d, "CreateGraphicsPipelineState");
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadGraphics(ID3D12PipelineLibrary *lib, LPCWSTR name, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadGraphics(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		bloom_see(d->PS, as_pso(riid, *pp));
		const int t = match_target(d->PS.pShaderBytecode, d->PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE)
		{
			ID3D12Device *dev = nullptr;
			if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
			{
				register_graphics(t, dev, as_pso(riid, *pp), *d, "LoadGraphicsPipeline");
				dev->Release();
			}
		}
	}
	return hr;
}

static void default_graphics_desc(D3D12_GRAPHICS_PIPELINE_STATE_DESC &g)
{
	g = {};
	g.SampleMask = UINT_MAX;
	g.SampleDesc = { 1, 0 };
	g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	g.RasterizerState = { D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_BACK, FALSE, D3D12_DEFAULT_DEPTH_BIAS, D3D12_DEFAULT_DEPTH_BIAS_CLAMP,
		D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS, TRUE, FALSE, FALSE, 0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF };
	for (auto &rt : g.BlendState.RenderTarget)
		rt = { FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
			D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL };
	const D3D12_DEPTH_STENCILOP_DESC op = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
	g.DepthStencilState = { TRUE, D3D12_DEPTH_WRITE_MASK_ALL, D3D12_COMPARISON_FUNC_LESS, FALSE, D3D12_DEFAULT_STENCIL_READ_MASK,
		D3D12_DEFAULT_STENCIL_WRITE_MASK, op, op };
}

static bool parse_stream(const D3D12_PIPELINE_STATE_STREAM_DESC *d, ID3D12RootSignature **rs, D3D12_SHADER_BYTECODE *cs, UINT *nodeMask,
	D3D12_GRAPHICS_PIPELINE_STATE_DESC *g = nullptr)
{
	if (g) default_graphics_desc(*g);
	struct SA { size_t size, align; };
#define PB_SA(T) SA{ sizeof(T), alignof(T) }
	auto payload = [](D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t) -> SA {
		switch (t)
		{
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: return PB_SA(ID3D12RootSignature *);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS: return PB_SA(D3D12_SHADER_BYTECODE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: return PB_SA(D3D12_STREAM_OUTPUT_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: return PB_SA(D3D12_BLEND_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: return PB_SA(UINT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: return PB_SA(D3D12_RASTERIZER_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: return PB_SA(D3D12_DEPTH_STENCIL_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: return PB_SA(D3D12_INPUT_LAYOUT_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: return PB_SA(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: return PB_SA(D3D12_PRIMITIVE_TOPOLOGY_TYPE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: return PB_SA(D3D12_RT_FORMAT_ARRAY);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: return PB_SA(DXGI_FORMAT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: return PB_SA(DXGI_SAMPLE_DESC);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: return PB_SA(UINT);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: return PB_SA(D3D12_CACHED_PIPELINE_STATE);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: return PB_SA(D3D12_PIPELINE_STATE_FLAGS);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: return PB_SA(D3D12_DEPTH_STENCIL_DESC1);
		case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: return PB_SA(D3D12_VIEW_INSTANCING_DESC);
		default: return SA{ 0, 0 };
		}
	};
#undef PB_SA
	const uint8_t *p = static_cast<const uint8_t *>(d->pPipelineStateSubobjectStream), *end = p + d->SizeInBytes;
	while (p < end)
	{
		const auto type = *reinterpret_cast<const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE *>(p);
		const SA sa = payload(type);
		if (!sa.size) { static bool once = false; if (!once) { once = true; logf("pipeline stream: unknown subobject type %d (skipped)", (int)type); } return false; }
		size_t off = sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE);
		off = (off + sa.align - 1) & ~(sa.align - 1);
		const uint8_t *data = p + off;
		if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE) *rs = *reinterpret_cast<ID3D12RootSignature *const *>(data);
		else if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS) *cs = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data);
		else if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK) *nodeMask = *reinterpret_cast<const UINT *>(data);
		if (g)
		{
			switch (type)
			{
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: g->pRootSignature = *reinterpret_cast<ID3D12RootSignature *const *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: g->VS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: g->PS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS: g->DS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS: g->HS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: g->GS = *reinterpret_cast<const D3D12_SHADER_BYTECODE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: g->StreamOutput = *reinterpret_cast<const D3D12_STREAM_OUTPUT_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: g->BlendState = *reinterpret_cast<const D3D12_BLEND_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: g->SampleMask = *reinterpret_cast<const UINT *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: g->RasterizerState = *reinterpret_cast<const D3D12_RASTERIZER_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: g->DepthStencilState = *reinterpret_cast<const D3D12_DEPTH_STENCIL_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1:
			{
				const auto &d1 = *reinterpret_cast<const D3D12_DEPTH_STENCIL_DESC1 *>(data);
				g->DepthStencilState = { d1.DepthEnable, d1.DepthWriteMask, d1.DepthFunc, d1.StencilEnable, d1.StencilReadMask, d1.StencilWriteMask, d1.FrontFace, d1.BackFace };
				break;
			}
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: g->InputLayout = *reinterpret_cast<const D3D12_INPUT_LAYOUT_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: g->IBStripCutValue = *reinterpret_cast<const D3D12_INDEX_BUFFER_STRIP_CUT_VALUE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: g->PrimitiveTopologyType = *reinterpret_cast<const D3D12_PRIMITIVE_TOPOLOGY_TYPE *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS:
			{
				const auto &f = *reinterpret_cast<const D3D12_RT_FORMAT_ARRAY *>(data);
				g->NumRenderTargets = f.NumRenderTargets; for (int i = 0; i < 8; ++i) g->RTVFormats[i] = f.RTFormats[i];
				break;
			}
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: g->DSVFormat = *reinterpret_cast<const DXGI_FORMAT *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: g->SampleDesc = *reinterpret_cast<const DXGI_SAMPLE_DESC *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: g->NodeMask = *reinterpret_cast<const UINT *>(data); break;
			case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: g->Flags = *reinterpret_cast<const D3D12_PIPELINE_STATE_FLAGS *>(data); break;
			default: break;
			}
		}
		size_t total = off + sa.size;
		total = (total + sizeof(void *) - 1) & ~(sizeof(void *) - 1);
		p += total;
	}
	return true;
}

static void check_stream(ID3D12Device *dev, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void *pso, const char *via)
{
	ID3D12RootSignature *rs = nullptr; D3D12_SHADER_BYTECODE cs = {}; UINT nm = 0;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g;
	if (!d || !parse_stream(d, &rs, &cs, &nm, &g)) return;
	if (cs.BytecodeLength)
	{
		meter_see(cs, as_pso(riid, pso), rs, nm);
		const int t = match_target(cs.pShaderBytecode, cs.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE) register_pipeline(t, dev, as_pso(riid, pso), rs, nm, via);
	}
	else if (g.PS.BytecodeLength)
	{
		bloom_see(g.PS, as_pso(riid, pso));
		const int t = match_target(g.PS.pShaderBytecode, g.PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE) register_graphics(t, dev, as_pso(riid, pso), g, via);
	}
}

static HRESULT STDMETHODCALLTYPE h_CreateStream(ID3D12Device2 *dev, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateStream(dev, d, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp) check_stream(dev, d, riid, *pp, "CreatePipelineState");
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadCompute(ID3D12PipelineLibrary *lib, LPCWSTR name, const D3D12_COMPUTE_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadCompute(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		meter_see(d->CS, as_pso(riid, *pp), d->pRootSignature, d->NodeMask);
		const int t = match_target(d->CS.pShaderBytecode, d->CS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE)
		{
			ID3D12Device *dev = nullptr;
			if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
			{
				register_pipeline(t, dev, as_pso(riid, *pp), d->pRootSignature, d->NodeMask, "LoadComputePipeline");
				dev->Release();
			}
		}
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadStream(ID3D12PipelineLibrary1 *lib, LPCWSTR name, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadStream(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp)
	{
		ID3D12Device *dev = nullptr;
		if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
		{
			check_stream(dev, d, riid, *pp, "LoadPipeline");
			dev->Release();
		}
	}
	return hr;
}

#include "Light.h"
#include "Meter.h"
#include "Bloom.h"
#include "History.h"
#include "Near.h"
static thread_local int tl_meter = -1;
static thread_local ID3D12PipelineState *tl_meterPso = nullptr;
static thread_local bool tl_expo = false, tl_bloom = false;
static thread_local int tl_light = -1;
static thread_local ID3D12PipelineState *tl_lightPso = nullptr;
static thread_local ID3D12PipelineState *tl_orig = nullptr, *tl_twin = nullptr;

static void STDMETHODCALLTYPE h_Draw(ID3D12GraphicsCommandList *cl, UINT vc, UINT ic, UINT sv, UINT si)
{
	if (tl_meter >= 0 && meter_wanted()) meter_draw(cl, tl_meter, tl_meterPso, vc, ic, sv, si, bloom_wanted());
	if (tl_light >= 0)
	{
		const Slot &s = g_slots[tl_light]; ID3D12PipelineState *p[4]; bool all = true; for (int i = 0; i < 4; ++i) all &= (p[i] = s.part[i].load(std::memory_order_acquire)) != nullptr;
		if (all && light_draw(cl, p, tl_lightPso, s.g.RTVFormats[0], o_SetPSO, vc, ic, sv, si)) { bloom_take(cl, tl_lightPso); return; }
	}
	o_Draw(cl, vc, ic, sv, si);
	if (tl_meter >= 0) bloom_take(cl, tl_meterPso);
	else if (tl_bloom) bloom_put(cl, tl_orig);
}

static std::atomic<bool> g_gameDraws{ false };
static void STDMETHODCALLTYPE h_SetPSO(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso)
{
	if (!g_gameDraws.load(std::memory_order_relaxed) && !g_gameDraws.exchange(true)) logf("the game draws: its shaders are ready, building ours");
	tl_target = -1; tl_light = -1; tl_meter = -1; tl_orig = pso; tl_twin = nullptr; tl_expo = pso && pso == g_meter.orig.load(std::memory_order_relaxed); tl_bloom = bloom_is(pso);
	if (pso)
		for (int t = 0; t < kNumTargets; ++t)
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso) { tl_target = t; break; }
	if (tl_target >= 0 && kTargets[tl_target].kind == PREP) past_frame();
	if (tl_target >= 0) read_dof_constants();
	if (pso && active())
	{
		for (int t = 0; t < kNumTargets; ++t)
		{
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso)
			{
				ID3D12PipelineState *tw = g_slots[t].twin[photo_twin()].load(std::memory_order_acquire);
				if (tw && kTargets[t].kind == COMPOSITE && tw == g_slots[t].twin[1].load(std::memory_order_relaxed) && g_light.cs.load(std::memory_order_acquire)) { tl_light = t; tl_lightPso = tw; }
				if (tw && kTargets[t].kind == COMPOSITE) { tl_meter = t; tl_meterPso = tw; }
				if (tw) pso = tl_twin = tw;
				break;
			}
		}
	}
	o_SetPSO(cl, pso);
}

static std::atomic<bool> g_logFrameTime{false};
static void frame_time_tick()
{
	static std::atomic<unsigned> n{0};
	static std::atomic<long long> t0{0};
	LARGE_INTEGER now, f; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&f);
	const unsigned k = n.fetch_add(1) + 1;
	if (k == 1) t0.store(now.QuadPart);
	else if (k == 101) { logf("frame time: %.3f ms (100 frames)", 1000.0 * (double)(now.QuadPart - t0.load()) / (double)f.QuadPart / 100.0); n.store(0); }
}

static void STDMETHODCALLTYPE h_Dispatch(ID3D12GraphicsCommandList *cl, UINT x, UINT y, UINT z)
{
	if (tl_expo && meter_dispatch(cl, x, y, z)) return;
	const int t = tl_target;
	if (t >= 0)
	{
		read_dof_constants();
		if (kTargets[t].kind == PREP && g_logFrameTime.load(std::memory_order_relaxed)) frame_time_tick();
		const unsigned key = (x << 16) | (y & 0xffff);
		if (g_lastGrid[t].exchange(key, std::memory_order_relaxed) != key)
			logf("dispatch %s: %ux%u groups (= %ux%u px at 16x16)%s", kTargets[t].label, x, y, x * 16, y * 16,
				active() ? "" : " [vanilla]");
		if (kTargets[t].kind == PREP && z == 1) near_prep(cl, tl_orig, tl_twin, x, y);
		if (kTargets[t].kind == PREP && past_prep(cl, tl_orig, tl_twin, x, y, z)) return;
		if (kTargets[t].kind == FILL && kTargets[t].field && past_fill(cl, tl_orig, tl_twin, x, y, z)) return;
	}
	o_Dispatch(cl, x, y, z);
}

static void *vfunc(void *obj, int index) { return (*reinterpret_cast<void ***>(obj))[index]; }

static bool hook(void *target, void *detour, void **orig, const char *what)
{
	if (!target) { logf("hook %s: no target", what); return false; }
	MH_STATUS s = MH_CreateHook(target, detour, orig);
	if (s == MH_OK) s = MH_EnableHook(target);
	logf("hook %s at %p: %s", what, target, MH_StatusToString(s));
	return s == MH_OK;
}

static bool place_hooks()
{
	HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
	auto create = d3d12 ? reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(d3d12, "D3D12CreateDevice")) : nullptr;
	if (!create) { logf("d3d12.dll / D3D12CreateDevice not found"); return false; }
	ID3D12Device *dev = nullptr;
	HRESULT hr = create(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev);
	if (FAILED(hr) || !dev) { logf("temp device failed: %08lx", (unsigned long)hr); return false; }
	{ ID3D12Device *low = lowest(dev); dev->Release(); if (!low) { logf("no end to the wrapped devices"); return false; } dev = low; }
	memcpy(g_deviceFns, table_of(dev), sizeof g_deviceFns);

	bool ok = hook(vfunc(dev, 11), (void *)h_CreateCompute, (void **)&o_CreateCompute, "ID3D12Device::CreateComputePipelineState");
	hook(vfunc(dev, 16), (void *)h_CreateSig, (void **)&o_CreateSig, "CreateRootSignature");
	hook(vfunc(dev, 10), (void *)h_CreateGraphics, (void **)&o_CreateGraphics, "ID3D12Device::CreateGraphicsPipelineState");

	ID3D12Device2 *dev2 = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device2), (void **)&dev2)) && dev2)
	{
		hook(vfunc(dev2, 47), (void *)h_CreateStream, (void **)&o_CreateStream, "ID3D12Device2::CreatePipelineState");
		dev2->Release();
	}

	ID3D12PipelineLibrary *lib = nullptr;
	ID3D12Device1 *dev1 = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device1), (void **)&dev1)) && dev1)
	{
		if (FAILED(dev1->CreatePipelineLibrary(nullptr, 0, __uuidof(ID3D12PipelineLibrary), (void **)&lib))) lib = nullptr;
		dev1->Release();
	}
	if (lib)
	{
		hook(vfunc(lib, 10), (void *)h_LoadCompute, (void **)&o_LoadCompute, "ID3D12PipelineLibrary::LoadComputePipeline");
		hook(vfunc(lib, 9), (void *)h_LoadGraphics, (void **)&o_LoadGraphics, "ID3D12PipelineLibrary::LoadGraphicsPipeline");
		ID3D12PipelineLibrary1 *lib1 = nullptr;
		if (SUCCEEDED(lib->QueryInterface(__uuidof(ID3D12PipelineLibrary1), (void **)&lib1)) && lib1)
		{
			hook(vfunc(lib1, 13), (void *)h_LoadStream, (void **)&o_LoadStream, "ID3D12PipelineLibrary1::LoadPipeline");
			lib1->Release();
		}
		lib->Release();
	}

	ID3D12CommandAllocator *alloc = nullptr; ID3D12GraphicsCommandList *cl = nullptr;
	if (SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&alloc)) &&
		SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl)))
	{
		if (ID3D12Device *d = device_of(cl)) { if (d != dev) { logf("command lists belong to another device"); ok = false; } d->Release(); }
		ok &= hook(vfunc(cl, 25), (void *)h_SetPSO, (void **)&o_SetPSO, "ID3D12GraphicsCommandList::SetPipelineState");
		ok &= hook(vfunc(cl, 14), (void *)h_Dispatch, (void **)&o_Dispatch, "ID3D12GraphicsCommandList::Dispatch");
		if (g_mvReady)
		{
			install_constant_hooks(dev);
			ok &= hook(vfunc(cl, 12), (void *)h_Draw, (void **)&o_Draw, "ID3D12GraphicsCommandList::DrawInstanced");
			hook(vfunc(cl, 10), (void *)h_Reset, (void **)&o_Reset, "Reset"); ok &= hook(vfunc(cl, 46), (void *)h_SetRts, (void **)&o_SetRts, "OMSetRenderTargets");
			ok &= hook(vfunc(cl, 29), (void *)h_RootSig, (void **)&o_RootSig, "SetComputeRootSignature"); ok &= hook(vfunc(cl, 31), (void *)h_Table, (void **)&o_Table, "SetComputeRootDescriptorTable");
			ok &= hook(vfunc(cl, 33), (void *)h_Const, (void **)&o_Const, "SetComputeRoot32BitConstant"); ok &= hook(vfunc(cl, 35), (void *)h_Consts, (void **)&o_Consts, "SetComputeRoot32BitConstants");
			ok &= hook(vfunc(cl, 37), (void *)h_RootBuf<0>, (void **)&o_RootBuf[0], "SetComputeRootConstantBufferView"); ok &= hook(vfunc(cl, 39), (void *)h_RootBuf<1>, (void **)&o_RootBuf[1], "SetComputeRootShaderResourceView"); ok &= hook(vfunc(cl, 41), (void *)h_RootBuf<2>, (void **)&o_RootBuf[2], "SetComputeRootUnorderedAccessView");
			hook(vfunc(dev, 20), (void *)h_CreateRtv, (void **)&o_CreateRtv, "CreateRenderTargetView"); hook(vfunc(dev, 23), (void *)h_Copy, (void **)&o_Copy, "CopyDescriptors"); hook(vfunc(dev, 24), (void *)h_CopySimple, (void **)&o_CopySimple, "CopyDescriptorsSimple");
			ID3D12GraphicsCommandList4 *c4 = nullptr; if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), (void **)&c4)) && c4) { hook(vfunc(c4, 68), (void *)h_BeginPass, (void **)&o_BeginPass, "BeginRenderPass"); c4->Release(); }
		}
		cl->Close();
		ID3D12CommandAllocator *calloc = nullptr; ID3D12GraphicsCommandList *ccl = nullptr;
		if (SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, __uuidof(ID3D12CommandAllocator), (void **)&calloc)) &&
			SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, calloc, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&ccl)))
		{
			if (vfunc(ccl, 25) != vfunc(cl, 25)) logf("WARNING: compute command list uses a different SetPipelineState (%p)", vfunc(ccl, 25));
			ccl->Close(); ccl->Release();
		}
		if (calloc) calloc->Release();
	}
	else ok = false;
	if (cl) cl->Release();
	if (alloc) alloc->Release();
	dev->Release();
	return ok;
}
static bool install_d3d12_hooks()
{
	if (place_hooks()) return true;
	MH_DisableHook(MH_ALL_HOOKS); g_mvReady = false; stay_out("the graphics functions of the game can't be reached");
	return false;
}

struct Settings
{
	bool enabled = true;
	float strength = 3.0f;
	float maxRadius = 64.0f;
	float highlightGain = 1.0f;
	float highlightThreshold = 1.0f;
	int blades = 0;
	float bladeRotation = 0.0f;
	int quality = 96;
	bool smooth = true;
	bool cleanEdges = true;
	int debugView = 0;
	int edgeFix = -1;
	int prepSplit = -1;
	float catEye = 0.0f;
	float anamorphic = 0.0f;
	float discEdge = 0.0f;
	float fringe = 0.0f;
	float sharpDepth = 20.0f;
	bool focusView = false;
	int photoMode = -1;
	bool movingCamera = true;
	float gapFill = 0.5f;
	bool gapCells = true;
	float gapGain = -1.0f;
	bool cells = false;
	float gapEdge = -1.0f;
	MvSettings mv;
	bool lensCoc = false;
	bool meter = true, hair = true; float glow = 0;
	bool logFrameTime = false;
};

static bool json_num(const std::string &s, const char *key, double &out)
{
	const std::string k = std::string("\"") + key + "\"";
	size_t p = s.find(k); if (p == std::string::npos) return false;
	p = s.find(':', p + k.size()); if (p == std::string::npos) return false;
	++p; while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
	if (s.compare(p, 4, "true") == 0) { out = 1; return true; }
	if (s.compare(p, 5, "false") == 0) { out = 0; return true; }
	char *e = nullptr; out = strtod(s.c_str() + p, &e);
	return e != s.c_str() + p;
}

template <typename T> static T clampv(T v, T lo, T hi) { return v < lo ? lo : v > hi ? hi : v; }

static void set_look(Settings &st)
{
	const float deg = 3.14159265f / 180.0f;
	const float live[LOOK_SIZE] = { st.strength, st.maxRadius, st.highlightGain, st.highlightThreshold, (float)st.blades, st.bladeRotation * deg, st.anamorphic, st.catEye,
		st.discEdge, st.fringe, 0, st.gapFill, st.focusView ? 1.0f : 0.0f, 0, 0, 1  };
	memcpy(st.mv.look[0], live, sizeof live); memcpy(st.mv.look[1], live, sizeof live);
	float *p = st.mv.look[1]; p[LOOK_STRENGTH] *= st.gapFill; p[LOOK_GAIN] = st.mv.boost; p[LOOK_DISC_EDGE] = st.gapEdge; p[LOOK_EDGE] = st.discEdge; p[LOOK_FOCUS_VIEW] = 0;
}

static bool load_settings(const std::wstring &path, Settings &out, std::string &s)
{
	Settings st;
	FILE *f = _wfopen(path.c_str(), L"rb");
	if (!f) return false;
	char buf[4096]; size_t n; s.clear();
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
	fclose(f);
	const size_t end = s.find_last_not_of(" \t\r\n");
	if (end == std::string::npos || s[end] != '}') return false;
	double v;
	if (json_num(s, "enabled", v)) st.enabled = v != 0;
	if (json_num(s, "strength", v)) st.strength = clampv((float)v, 0.25f, 6.0f);
	if (json_num(s, "max_radius", v)) st.maxRadius = clampv((float)v, 8.0f, 96.0f);
	if (json_num(s, "highlight_gain", v)) st.highlightGain = clampv((float)v, 0.0f, 16.0f);
	if (json_num(s, "highlight_threshold", v)) st.highlightThreshold = clampv((float)v, 0.0f, 16.0f);
	if (json_num(s, "blades", v)) { int b = (int)v; st.blades = (b < 5) ? 0 : clampv(b, 5, 9); }
	if (json_num(s, "blade_rotation", v)) st.bladeRotation = (float)v;
	if (json_num(s, "quality", v)) st.quality = clampv((int)v, 16, 128);
	if (json_num(s, "smooth", v)) st.smooth = v != 0;
	if (json_num(s, "clean_edges", v)) st.cleanEdges = v != 0;
	if (json_num(s, "debug_view", v)) st.debugView = clampv((int)v, 0, 3);
	if (json_num(s, "edge_fix", v)) st.edgeFix = clampv((int)v, -1, 1);
	if (json_num(s, "cat_eye", v)) st.catEye = clampv((float)v, 0.0f, 1.0f);
	if (json_num(s, "anamorphic", v)) st.anamorphic = clampv((float)v, 0.0f, 1.0f);
	if (json_num(s, "disc_edge", v)) st.discEdge = clampv((float)v, -1.0f, 1.0f);
	if (json_num(s, "fringe", v)) st.fringe = clampv((float)v, 0.0f, 1.0f);
	if (json_num(s, "sharp_depth", v)) st.sharpDepth = clampv((float)v, 0.0f, 90.0f);
	if (json_num(s, "focus_view", v)) st.focusView = v != 0;
	if (json_num(s, "photo_mode", v)) st.photoMode = v != 0;
	if (json_num(s, "log_frame_time", v)) st.logFrameTime = v != 0;
	if (json_num(s, "prep_split", v)) st.prepSplit = clampv((int)v, -1, 1);
	if (json_num(s, "moving_camera", v)) st.movingCamera = v != 0;
	if (json_num(s, "gap_fill", v)) st.gapFill = clampv((float)v, 0.0f, 1.0f);
	if (json_num(s, "mv_lag", v)) st.mv.lag = clampv((int)v, 0, 8);
	if (json_num(s, "gap_gain", v)) st.gapGain = clampv((float)v, -1.0f, 16.0f);
	if (json_num(s, "gap_cells", v)) st.gapCells = v != 0;
	if (json_num(s, "gap_edge", v)) st.gapEdge = clampv((float)v, -1.0f, 1.0f);
	if (json_num(s, "meter", v)) st.meter = v != 0;
	if (json_num(s, "glow", v)) st.glow = clampv((float)v, 0.0f, 1.0f);
	if (json_num(s, "hair", v)) st.hair = v != 0;
	if (json_num(s, "mv_light", v)) st.mv.light = v != 0;
	if (json_num(s, "mv_light_gpu", v)) st.mv.hdr = v != 0;
	if (json_num(s, "mv_calm", v)) st.mv.calm = v != 0;
	if (json_num(s, "eye_focus", v)) st.mv.eyeFocus = v != 0;
	if (json_num(s, "autofocus", v)) st.mv.autoFocus = v != 0;
	if (size_t p = s.find("\"bodies\""); p != std::string::npos && (p = s.find('[', p)) != std::string::npos)
	{
		constexpr int kEach = sizeof(Body) / sizeof(double), kMost = kBodies * kEach; double e[kMost]; int n = 0; const char *c = s.c_str() + p + 1; char *end;
		while (n < kMost) { e[n] = strtod(c, &end); if (end == c) break; ++n; for (c = end; *c == ',' || *c == ' '; ++c) {} }
		st.mv.bodyNum = n / kEach; memcpy(st.mv.bodies, e, sizeof(Body) * st.mv.bodyNum);
	}
	st.mv.sharpDepth = st.sharpDepth;
	st.mv.on = st.movingCamera; st.mv.strength = st.strength; st.mv.maxRadius = st.maxRadius; st.mv.gain = st.highlightGain; st.mv.boost = st.gapGain >= 0 ? st.gapGain : st.highlightGain; st.mv.boostFrom = st.highlightThreshold;
	st.mv.blades = st.blades; st.mv.bladeRot = st.bladeRotation; st.mv.anamorphic = st.anamorphic; st.mv.discEdge = st.discEdge; st.mv.fringe = st.fringe; st.mv.catEye = st.catEye; st.mv.gap = st.gapCells ? st.gapFill : 0;
	set_look(st);
	out = st;
	return true;
}

static bool same_shader_settings(const Settings &a, const Settings &b)
{
	return a.quality == b.quality && a.smooth == b.smooth && a.cleanEdges == b.cleanEdges && a.debugView == b.debugView && a.edgeFix == b.edgeFix && a.prepSplit == b.prepSplit;
}
static bool hair_memory(const Settings &s) { return s.smooth && s.debugView == 0 && (s.edgeFix >= 0 ? s.edgeFix : s.cleanEdges); }

static Settings photo_settings(Settings s) { s.cells = cells_on(s.mv); s.lensCoc = true; return s; }

using PFN_Compile = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static PFN_Compile g_compile = nullptr;

static bool light_on(const Settings &s) { return s.mv.hdr && s.lensCoc && cells_on(s.mv) && !g_lightBroken.load(); }
static std::string shader_key(const Settings &s)
{
	char b[64]; snprintf(b, sizeof b, "%d %d%d%d %d%d %d %d %d", s.quality, (int)s.cells, (int)light_on(s), (int)s.lensCoc, (int)s.smooth, (int)s.cleanEdges, s.edgeFix, s.prepSplit, s.debugView);
	return b;
}

static std::mutex g_codeMx; static std::map<std::string, ID3DBlob *> g_code;
static void run_jobs(const std::vector<std::function<void()>> &jobs)
{
	std::atomic<size_t> next{ 0 }; std::vector<std::thread> th; const size_t n = jobs.size() < 6 ? jobs.size() : 6;
	for (size_t i = 0; i < n; ++i) th.emplace_back([&] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); for (size_t k; (k = next++) < jobs.size();) jobs[k](); });
	for (auto &t : th) t.join();
}
static ID3DBlob *compile_variant(const std::string &src, const Settings &st, int field, Kind kind, std::string &err, bool vertex = false, int part = 0, bool past = false)
{
	auto num = [](int v) { return std::to_string(v); };
	const std::string pa = num(part), f = num(field), sc = num(kind == GATHER || kind == FILL ? st.quality : 128), fi = num(st.smooth && st.debugView != 3), ef = num(st.edgeFix >= 0 ? st.edgeFix : st.cleanEdges), ps = num(st.prepSplit >= 0 ? st.prepSplit : st.cleanEdges), dv = num(st.debugView);
	const D3D_SHADER_MACRO macros[] = {
		{ "HISTORY", past ? "1" : "0" },
		{ "PART", pa.c_str() }, { "LIGHT", light_on(st) ? "1" : "0" }, { "POINTS", lens_points(st.mv) == kLens ? "22" : "25" }, { "CELLS", st.cells ? "1" : "0" }, { "LENS_COC", st.lensCoc ? "1" : "0" },
		{ "FIELD", f.c_str() }, { "SAMPLE_COUNT", sc.c_str() }, { "FILL", fi.c_str() }, { "EDGE_FIX", ef.c_str() }, { "PREP_SPLIT", ps.c_str() }, { "DEBUG_VIEW", dv.c_str() }, { nullptr, nullptr } };
	std::string key = std::string(kind == GATHER ? "g" : kind == FILL ? "f" : kind == PREP ? "p" : vertex ? "v" : "c"); for (const auto *m = macros; m->Name; ++m) { key += m->Definition; key += ' '; }
	{ std::lock_guard<std::mutex> lk(g_codeMx); auto it = g_code.find(key); if (it != g_code.end()) { it->second->AddRef(); return it->second; } }
	ID3DBlob *code = nullptr, *errs = nullptr;
	const HRESULT hr = g_compile(src.data(), src.size(), "PhotoBokeh.hlsl", macros, nullptr,
		kind == GATHER ? "main_gather" : kind == FILL ? "main_fill" : kind == PREP ? "main_prep" : vertex ? "main_composite_vs" : "main_composite",
		kind == COMPOSITE ? (vertex ? "vs_5_1" : "ps_5_1") : "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errs);
	if (errs) { err.assign((const char *)errs->GetBufferPointer(), errs->GetBufferSize()); errs->Release(); }
	if (FAILED(hr)) { if (code) code->Release(); return nullptr; }
	std::lock_guard<std::mutex> lk(g_codeMx); if (g_code.size() > 200) { for (auto &c : g_code) c.second->Release(); g_code.clear(); }
	if (g_code.emplace(key, code).second) code->AddRef();
	return code;
}

struct Retired { IUnknown *pso; std::chrono::steady_clock::time_point at; };
static std::deque<Retired> g_retired;

static void write_status(const std::string &state, const std::string &err = "")
{
	if (g_cetDir.empty()) return;
	std::string e;
	for (char c : err.substr(0, 300)) { if (c == '"' || c == '\\') e += '\\'; if (c == '\n' || c == '\r') c = ' '; e += c; }
	char text[1024], old[1024]; const std::wstring path = g_cetDir + L"status.json";
	const size_t n = snprintf(text, sizeof text, "{\"version\":\"%d.%d.%d\",\"state\":\"%s\",\"error\":\"%s\"}\n", PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, state.c_str(), e.c_str());
	if (FILE *f = _wfopen(path.c_str(), L"rb")) { const size_t had = fread(old, 1, sizeof old, f); fclose(f); if (had == n && !memcmp(old, text, n)) return; }
	if (FILE *f = _wfopen(path.c_str(), L"wb")) { fwrite(text, 1, n, f); fclose(f); }
}

static int g_shaders = 0;
static const char *state_text(const Settings &s)
{
	if (g_blocked) return "blocked";
	if (g_incompatible) return "unsupported";
	if (!g_enabled) return "off";
	if (!g_gate) return "closed";
	if (!g_mvReady) return "unsupported";
	if (g_shaders < kNumShaders) return s.photoMode > 0 ? "unsupported" : "waiting";
	if (!g_complete || (s.movingCamera && !g_photoSet)) return "building";
	{ std::lock_guard<std::mutex> lk(g_mvMx); if (GetTickCount64() - g_dofAt > 1000 && !photo_frozen()) return "no_dof"; }
	return "ready";
}
static std::atomic<bool> g_stop{ false };
static std::thread g_worker;

static void worker()
{
	const std::wstring settingsPath = g_cetDir + L"settings.json"; g_settingsPath = settingsPath;
	const std::wstring shaderPath = g_dir + L"PhotoBokeh.hlsl";
	FILETIME lastSettings = {}, lastShader = {};
	Settings cur; bool haveBuilt = false; Settings built;
	uint32_t builtGen = 0, pastGen = 0; int unread = 0;
	std::string src, text, lastText; bool srcChanged = false;

	bool photoBuilt = false, failed = false; std::string photoKey, buildErr;
	g_workerOn = true;
	auto lastLiveBuild = std::chrono::steady_clock::now();
	auto photo_key = [](const Settings &c) { const Settings p = photo_settings(c); return shader_key(p); };

	auto build = [&](ID3D12Device *dev, const Settings &cur, int v)
	{
	const auto t0 = std::chrono::steady_clock::now();
	std::string err; int found = 0; bool fail = false;
	ID3DBlob *blobs[kNumTargets] = {}, *vsBlobs[kNumTargets] = {};
	std::string keys[kNumTargets]; ID3DBlob *parts[4] = {}; const bool light = v && light_on(cur) && light_build(dev, g_compile);
	ID3D12PipelineState *origs[kNumTargets] = {};
	ID3D12PipelineState *made[kNumTargets] = {}, *madePart[kNumTargets][4] = {}; HRESULT hrs[kNumTargets] = {};
	std::vector<std::function<void()>> jobs; std::mutex errMx; std::map<std::string, int> first;
	auto compile = [&](ID3DBlob **to, int t, bool vertex, int part) { jobs.push_back([&, to, t, vertex, part] { std::string e; *to = compile_variant(src, cur, kTargets[t].field, kTargets[t].kind, e, vertex, part); if (!*to) { std::lock_guard<std::mutex> lk(errMx); err = e; fail = true; } }); };
	for (int t = 0; t < kNumTargets; ++t)
	{
		origs[t] = g_slots[t].orig.load();
		if (!origs[t]) continue;
		keys[t] = shader_key(cur);
		{ std::lock_guard<std::mutex> lk(g_slotMx); if (!srcChanged && g_slots[t].twin[v].load() && g_slots[t].builtKey[v] == keys[t]) { origs[t] = nullptr; continue; } }
		if (!first.emplace(kTargets[t].hashPrefix, t).second) continue;
		compile(&blobs[t], t, false, 0);
		if (kTargets[t].kind == COMPOSITE) { compile(&vsBlobs[t], t, true, 0); if (light) for (int i = 0; i < 4; ++i) compile(&parts[i], t, false, i + 1); }
	}
	run_jobs(jobs); jobs.clear();
	if (!fail)
	{
		for (int t = 0; t < kNumTargets; ++t)
		{
			if (!origs[t]) continue;
			const int c = first[kTargets[t].hashPrefix];
			if (kTargets[t].kind == COMPOSITE)
			{
				auto graphics = [&, t, c](ID3DBlob *ps, ID3D12PipelineState **to) {
					D3D12_GRAPHICS_PIPELINE_STATE_DESC d; { std::lock_guard<std::mutex> lk(g_slotMx); d = g_slots[t].g; d.pRootSignature = g_slots[t].rootSig; }
					d.VS = { vsBlobs[c]->GetBufferPointer(), vsBlobs[c]->GetBufferSize() }; d.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
					return dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)to); };
				jobs.push_back([&, graphics, t, c] { hrs[t] = graphics(blobs[c], &made[t]); });
				if (light) for (int i = 0; i < 4; ++i) jobs.push_back([&, graphics, t, i] { const HRESULT h = graphics(parts[i], &madePart[t][i]); if (FAILED(h)) { madePart[t][i] = nullptr; logf("light: pipeline %d failed: %08lx", i, (unsigned long)h); } });
			}
			else jobs.push_back([&, t] {
				D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; { std::lock_guard<std::mutex> lk(g_slotMx); d.pRootSignature = g_slots[t].rootSig; d.NodeMask = g_slots[t].nodeMask; }
				d.CS = { blobs[t]->GetBufferPointer(), blobs[t]->GetBufferSize() }; hrs[t] = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&made[t]); });
		}
		run_jobs(jobs);
		std::unique_lock<std::mutex> lk(g_slotMx); while (photo_held() && !g_stop) { lk.unlock(); Sleep(20); lk.lock(); }
		if (v) g_photoWhole = false; const auto now = std::chrono::steady_clock::now();
		auto put = [&](std::atomic<ID3D12PipelineState *> &at, ID3D12PipelineState *p) { if (ID3D12PipelineState *old = at.exchange(p, std::memory_order_acq_rel)) g_retired.push_back({ old, now }); };
		for (int t = 0; t < kNumTargets; ++t)
		{
			Slot &s = g_slots[t];
			if (!origs[t]) continue;
			if (s.orig.load() != origs[t]) { if (made[t]) made[t]->Release(); for (auto *p : madePart[t]) if (p) p->Release(); continue; }
			if (v && s.graphics) for (int i = 0; i < 4; ++i) put(s.part[i], madePart[t][i]);
			if (FAILED(hrs[t]) || !made[t]) { logf("twin for %s failed: %08lx", kTargets[t].label, (unsigned long)hrs[t]); fail = true; continue; }
			put(s.twin[v], made[t]); s.builtKey[v] = keys[t]; ++found;
		}
	}
	int shaders = 0;
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		bool all = !fail && !g_incompatible.load();
		for (int t = 0; t < kNumTargets; ++t)
		{
			const Slot &s = g_slots[t];
			if (s.orig.load() && (!s.twin[v].load() || s.builtKey[v].empty())) all = false;
			bool first = s.orig.load() != nullptr;
			for (int u = 0; u < t; ++u) if (first && g_slots[u].orig.load() && !strcmp(kTargets[u].hashPrefix, kTargets[t].hashPrefix)) first = false;
			if (first) ++shaders;
		}
		if (v) { bool parts4 = light; for (int t = 0; t < kNumTargets; ++t) if (kTargets[t].kind == COMPOSITE && g_slots[t].orig.load()) for (auto &p : g_slots[t].part) parts4 &= p.load() != nullptr; g_lightReady = parts4 && all; if (light && all && !parts4) g_lightBroken = true; }
		(v ? g_photoSet : g_complete) = all && shaders == kNumShaders; if (v) g_photoWhole = g_photoSet.load();
	}
	g_shaders = shaders;
	if (!fail && (v || !g_mvReady || !cur.movingCamera)) srcChanged = false;
	for (auto *b : blobs) if (b) b->Release();
	for (auto *b : vsBlobs) if (b) b->Release();
	for (auto *b : parts) if (b) b->Release();
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	failed = fail;
	buildErr = fail ? err.empty() ? "pipeline" : err : "";
	if (fail) logf("build failed: %s", err.c_str());
	else
		logf("%s: built %d twins in %.0f ms (quality %d, smooth %d, clean edges %d, edge_fix %d, prep_split %d, debug %d) complete %d", v ? "photo" : "live", found, ms,
			cur.quality, (int)cur.smooth, (int)cur.cleanEdges, cur.edgeFix, cur.prepSplit, cur.debugView, (int)(v ? g_photoSet : g_complete).load());
	};

	while (!g_stop.load())
	{
		if (photo_frozen() && !g_photoWait) { WaitForSingleObject(g_wake, 100); continue; }
		bool changed = false;
		WIN32_FILE_ATTRIBUTE_DATA fa;
		if (GetFileAttributesExW(settingsPath.c_str(), GetFileExInfoStandard, &fa) && (CompareFileTime(&fa.ftLastWriteTime, &lastSettings) != 0 || file_young(g_readStamp)))
		{
			if (!load_settings(settingsPath, cur, text) && ++unread < 100) { WaitForSingleObject(g_wake, 10); continue; }
			if (unread >= 100) logf("settings.json is not readable: the settings stay as they were");
			unread = 0; lastSettings = fa.ftLastWriteTime;
			g_enabled = cur.enabled;
			g_gate = cur.photoMode != 0;
			g_logFrameTime = cur.logFrameTime; g_meter.on = cur.meter; g_bloom.keep = cur.glow;
			changed = text != lastText; lastText = text;
		}
		if (GetFileAttributesExW(shaderPath.c_str(), GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &lastShader) != 0)
		{
			lastShader = fa.ftLastWriteTime;
			FILE *f = _wfopen(shaderPath.c_str(), L"rb");
			if (f) { src.clear(); char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) src.append(b, n); fclose(f); }
			haveBuilt = false; ++pastGen;
			srcChanged = true;
			changed = true;
			std::lock_guard<std::mutex> lk(g_codeMx); for (auto &c : g_code) c.second->Release();
			g_code.clear();
		}

		g_canPhoto = g_mvReady && cur.movingCamera && g_enabled && g_gate && !g_incompatible && g_shaders == kNumShaders && !(failed && !changed);
		if (changed && (!haveBuilt || !same_shader_settings(cur, built) || photoKey != photo_key(cur))) photo_unset();
		g_readStamp = (uint64_t)lastSettings.dwHighDateTime << 32 | lastSettings.dwLowDateTime;
		const uint32_t gen = g_rebuildGen.load();
		ID3D12Device *dev = g_device.load();
		if (changed)
		{
			std::lock_guard<std::mutex> lk(g_mvMx);
			g_mv = cur.mv;
		}
		if (dev && g_gameDraws && !src.empty() && g_compile && (gen != builtGen || !haveBuilt || !same_shader_settings(cur, built)))
		{
			photo_unset(); g_past.on = photoBuilt = false; lastLiveBuild = std::chrono::steady_clock::now();
			if (g_gate) write_status("building");
			build(dev, cur, 0);
			built = cur; haveBuilt = true; builtGen = gen;
		}
		else if (dev && haveBuilt && g_complete && g_mvReady && cur.movingCamera && !photo_running() && (!photoBuilt || photoKey != photo_key(cur)) &&
			(g_photoWait || std::chrono::steady_clock::now() - lastLiveBuild > std::chrono::milliseconds(400)))
		{
			photo_unset();
			build(dev, photo_settings(cur), 1);
			photoBuilt = true; photoKey = photo_key(cur);
			if (gen != g_rebuildGen.load()) photoBuilt = false;
		}
		write_status(failed ? "error" : state_text(cur), g_blocked ? g_blocked.load() : buildErr);

		const auto now = std::chrono::steady_clock::now();
		light_idle(); bloom_idle();
		if (dev && g_compile && g_complete) { meter_build(dev, g_compile); bloom_build(dev, g_compile); }
		if (dev && g_compile && g_complete && haveBuilt && !failed && (g_photoSet || !g_mvReady || !cur.movingCamera))
			past_build(dev, cur.hair && g_mvReady && g_gate && hair_memory(built), shader_key(built) + std::to_string(pastGen),
				[&](int field, Kind kind, std::string &e) { return compile_variant(src, built, field, kind, e, false, 0, true); }, [&](IUnknown *o) { if (o) g_retired.push_back({ o, now }); });
		if (dev && g_compile && g_complete) near_build(dev, g_mvReady && g_gate && cur.movingCamera, g_compile);
		g_noteArgs = meter_wanted() || past_wanted() || g_nearPass.ready;
		if (failed) g_canPhoto = false;
		while (!g_retired.empty() && now - g_retired.front().at > std::chrono::seconds(5))
		{
			g_retired.front().pso->Release();
			g_retired.pop_front();
		}
		WaitForSingleObject(g_wake, g_photoWait ? 1 : g_gate ? 15 : 100);
	}
	g_workerOn = false;
}

extern "C" __declspec(dllexport) void Query(R4PluginInfo *info)
{
	info->sdk = { 0, 5, 0, 0, 0 };
	info->name = kName;
	info->author = L"Photo Mode Bokeh contributors";
	info->version = { PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, 0, 0 };
	info->runtime = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
}

extern "C" __declspec(dllexport) uint32_t Supports() { return 0; }

extern "C" __declspec(dllexport) bool Main(HMODULE self, uint8_t reason, const void *)
{
	if (reason == 0)
	{
		wchar_t path[MAX_PATH]; GetModuleFileNameW(self, path, MAX_PATH);
		g_dir = path; g_dir = g_dir.substr(0, g_dir.find_last_of(L"\\/") + 1);
		std::wstring root = g_dir;
		for (int i = 0; i < 3 && !root.empty(); ++i) { root.pop_back(); root = root.substr(0, root.find_last_of(L"\\/") + 1); }
		g_cetDir = root + L"bin\\x64\\plugins\\cyber_engine_tweaks\\mods\\PhotoBokeh\\";
		g_log = _wfopen((g_dir + L"PhotoBokeh.log").c_str(), L"w");
		logf("Photo Mode Bokeh %d.%d.%d loading; CET folder %ls", PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, g_cetDir.c_str());

		HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
		g_compile = dc ? reinterpret_cast<PFN_Compile>(GetProcAddress(dc, "D3DCompile")) : nullptr;
		if (!g_compile) logf("d3dcompiler_47.dll not available: bokeh disabled");

		if (MH_Initialize() != MH_OK) { logf("MinHook init failed"); return true; }
		install_multiview();
		if (g_mvReady) install_d3d12_hooks();
		write_status("waiting");
		g_worker = std::thread(worker);
		if (g_mvReady) cover::start();
	}
	else if (reason == 1)
	{
		g_stop = true; SetEvent(g_wake);
		if (g_worker.joinable()) g_worker.join();
		cover::stop(); write_status("stopped");
		MH_DisableHook(MH_ALL_HOOKS);
		MH_Uninitialize();
		logf("unloaded");
		if (g_log) fclose(g_log);
	}
	return true;
}
