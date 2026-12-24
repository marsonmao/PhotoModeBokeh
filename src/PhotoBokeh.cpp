// Photo Mode Bokeh: RED4ext plugin that replaces CP77's photo-mode depth-of-field blur with a round/polygon
// bokeh gather. No ReShade: it hooks D3D12 directly.
//
// How it works
// - Hooks ID3D12Device::CreateComputePipelineState / ID3D12Device2::CreatePipelineState and the pipeline-library
//   loads, and spots the 4 vanilla DoF blur passes by their shader container hash (DXBC bytes 4..19).
// - For each, it builds a "twin" pipeline with the SAME root signature and our shader (PhotoBokeh.hlsl,
//   compiled at runtime with the system d3dcompiler_47.dll, cs_5_1, defines from the settings).
// - Hooks ID3D12GraphicsCommandList::SetPipelineState and swaps the vanilla pipeline for its twin.
// - Settings come from the CET mod's settings.json (polled); every change recompiles and swaps twins live.
// - Space photos: moves the camera over the lens between the 25 frames of a photo (MultiView.h), with a second set
//   of twins that only fills the gaps between the 25 lens points.
// The game's own capture (Space) renders through the same passes, so shots include the bokeh.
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

// ------------------------------------------------------------------------------------------------ RED4ext ABI
struct R4SemVer { uint8_t major; uint16_t minor; uint32_t patch; uint32_t prType; uint32_t prNumber; };
struct R4FileVer { uint16_t major, minor, build, revision; };
struct R4PluginInfo { R4SemVer sdk; const wchar_t *name; const wchar_t *author; R4SemVer version; R4FileVer runtime; };

static const wchar_t *kName = L"Photo Mode Bokeh";
#define PB_VERSION_MAJOR 1
#define PB_VERSION_MINOR 2
#define PB_VERSION_PATCH 7

// ------------------------------------------------------------------------------------------------ logging
static std::wstring g_dir;          // ...\red4ext\plugins\PhotoBokeh\  (trailing slash)
static std::wstring g_cetDir;       // ...\bin\x64\plugins\cyber_engine_tweaks\mods\PhotoBokeh\  (trailing slash)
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

// ------------------------------------------------------------------------------------------------ targets
static std::atomic<bool> g_photoSet{ false };      // the photo twins are built for the current settings
enum Kind { GATHER = 0, FILL = 1, PREP = 2, COMPOSITE = 3 };
constexpr int kNumTargets = 9;
constexpr int kNumShaders = 6;    // distinct game shaders; ALL must be found and rebuilt, or nothing is replaced
struct Target { const char *hashPrefix; int field; Kind kind; const char *label; };
static const Target kTargets[kNumTargets] = {
	{ "fa7e56eb5182", 1, GATHER, "far blur (h)" },
	{ "186bf9fef815", 0, GATHER, "near blur (h)" },
	{ "abe57525e34b", 1, FILL,   "far combine (v)" },
	{ "7243773b51b6", 0, FILL,   "near combine (v)" },
	{ "0fe0b2d65057", 0, PREP,   "downsample + CoC" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite A" },   // graphics pipeline, matched by its pixel shader; the game builds
	{ "91c33fe72e0c", 0, COMPOSITE, "composite B" },   // it for two render-target formats, one slot each (+ 2 spare)
	{ "91c33fe72e0c", 0, COMPOSITE, "composite C" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite D" },
};

struct Slot
{
	std::atomic<ID3D12PipelineState *> orig{ nullptr };   // AddRef'd, so its address can't be reused
	std::atomic<ID3D12PipelineState *> twin[2]{};          // [0] live view, [1] frames of a moving-camera photo
	ID3D12RootSignature *rootSig = nullptr;              // AddRef'd
	UINT nodeMask = 0;
	// graphics pipelines (composite): a deep copy of the creation desc, so the twin can be built with our VS/PS
	bool graphics = false;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
	std::vector<D3D12_INPUT_ELEMENT_DESC> il;
	std::vector<std::string> ilNames;
	std::atomic<ID3D12PipelineState *> part[4]{};          // composite of a photo frame, one layer each (Light.h)
	std::string builtKey[2];                             // shader settings each twin was built with ("" = none)
};
static Slot g_slots[kNumTargets];
static std::mutex g_slotMx;
static std::atomic<ID3D12Device *> g_device{ nullptr };
static std::atomic<bool> g_enabled{ true };        // user switch
static std::atomic<bool> g_gate{ true };           // false while the CET part reports that Photo Mode is closed
static std::atomic<bool> g_complete{ false };      // every pass has an up-to-date twin (the passes depend on each other)
static std::atomic<bool> g_incompatible{ false };  // a pipeline we can't replace was seen: stay vanilla
static bool active() { return g_enabled.load(std::memory_order_relaxed) && g_gate.load(std::memory_order_relaxed) && g_complete.load(std::memory_order_acquire); }
static std::atomic<uint32_t> g_rebuildGen{ 1 };          // bump to ask the worker to rebuild twins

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
	if (!pso || !rs) return;
	std::lock_guard<std::mutex> lk(g_slotMx);
	Slot &s = g_slots[t];
	pso->AddRef(); rs->AddRef();
	ID3D12PipelineState *oldOrig = s.orig.exchange(pso);
	s.builtKey[0].clear(); s.builtKey[1].clear(); g_complete = false; g_photoSet = false;
	if (s.rootSig) s.rootSig->Release();
	s.rootSig = rs; s.nodeMask = nodeMask;
	if (oldOrig) oldOrig->Release();
	if (!g_device.load()) { dev->AddRef(); g_device = dev; }
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p", kTargets[t].label, kTargets[t].hashPrefix, via, (void *)pso);
}

static void register_graphics(int t, ID3D12Device *dev, ID3D12PipelineState *pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d, const char *via)
{
	if (!pso || !d.pRootSignature) return;
	{
		// same shader, different render-target format -> its own slot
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
	s.builtKey[0].clear(); s.builtKey[1].clear(); g_complete = false; g_photoSet = false;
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
	if (!g_device.load()) { dev->AddRef(); g_device = dev; }
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p, RT0 format %d, %u RTs, input elements %u", kTargets[t].label, kTargets[t].hashPrefix, via,
		(void *)pso, (int)d.RTVFormats[0], d.NumRenderTargets, d.InputLayout.NumElements);
}

// ------------------------------------------------------------------------------------------------ hooks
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
// diagnostics: which DoF pass (if any) the calling thread's command list just bound, and the last logged grid per pass
static thread_local int tl_target = -1;
static std::atomic<unsigned> g_lastGrid[kNumTargets];

static ID3D12PipelineState *as_pso(REFIID riid, void *p)
{
	// the returned pointer is of interface riid; ID3D12PipelineState is the only interface a PSO exposes besides bases
	(void)riid; return static_cast<ID3D12PipelineState *>(p);
}

static void meter_see(const D3D12_SHADER_BYTECODE &cs, ID3D12PipelineState *pso, ID3D12RootSignature *rs, UINT nodeMask);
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

// D3D12 defaults for subobjects a stream leaves out (same as CD3DX12_*_DESC(D3D12_DEFAULT))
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

// Walk a pipeline state stream; returns false on an unknown subobject type. If g is given, the graphics desc is filled too.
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
		// stream subobject = alignas(void*) struct { TYPE type; Inner inner; }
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
static thread_local int tl_meter = -1;              // slot of the composite that is bound with the blur on, -1 = none
static thread_local ID3D12PipelineState *tl_meterPso = nullptr;
static thread_local bool tl_expo = false;           // the game's exposure pass is bound
static thread_local int tl_light = -1;              // slot of the photo composite that is bound, -1 = none
static thread_local ID3D12PipelineState *tl_lightPso = nullptr;

static void STDMETHODCALLTYPE h_Draw(ID3D12GraphicsCommandList *cl, UINT vc, UINT ic, UINT sv, UINT si)
{
	if (tl_meter >= 0 && meter_wanted()) meter_draw(cl, tl_meter, tl_meterPso, vc, ic, sv, si);
	if (tl_light >= 0)
	{
		const Slot &s = g_slots[tl_light]; ID3D12PipelineState *p[4]; bool all = true; for (int i = 0; i < 4; ++i) all &= (p[i] = s.part[i].load(std::memory_order_acquire)) != nullptr;
		if (all && light_draw(cl, p, tl_lightPso, s.g.RTVFormats[0], o_SetPSO, vc, ic, sv, si)) return;
	}
	o_Draw(cl, vc, ic, sv, si);
}

static void STDMETHODCALLTYPE h_SetPSO(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso)
{
	tl_target = -1; tl_light = -1; tl_meter = -1; tl_expo = pso && pso == g_meter.orig.load(std::memory_order_relaxed);
	if (pso)
		for (int t = 0; t < kNumTargets; ++t)
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso) { tl_target = t; break; }
	if (tl_target >= 0) read_dof_constants();                                   // every pass gets our lens values
	if (pso && active())
	{
		for (int t = 0; t < kNumTargets; ++t)
		{
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso)
			{
				ID3D12PipelineState *tw = g_slots[t].twin[photo_running() && g_photoSet.load(std::memory_order_acquire) ? 1 : 0].load(std::memory_order_acquire);
				if (tw && kTargets[t].kind == COMPOSITE && tw == g_slots[t].twin[1].load(std::memory_order_relaxed) && g_light.cs.load(std::memory_order_acquire)) { tl_light = t; tl_lightPso = tw; }
				if (tw && kTargets[t].kind == COMPOSITE) { tl_meter = t; tl_meterPso = tw; }
				if (tw) pso = tw;
				break;
			}
		}
	}
	o_SetPSO(cl, pso);
}

// logs each DoF pass's dispatch grid whenever it changes (live view vs high-res capture vs vanilla)
// hidden setting "log_frame_time": mean frame time over blocks of 100 DoF frames (one downsample dispatch per frame)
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

// Creates a throwaway device once to find the runtime's vtable functions (they're shared by every device).
static bool install_d3d12_hooks()
{
	HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
	auto create = d3d12 ? reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(d3d12, "D3D12CreateDevice")) : nullptr;
	if (!create) { logf("d3d12.dll / D3D12CreateDevice not found"); return false; }
	ID3D12Device *dev = nullptr;
	HRESULT hr = create(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev);
	if (FAILED(hr) || !dev) { logf("temp device failed: %08lx", (unsigned long)hr); return false; }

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
		ok &= hook(vfunc(cl, 25), (void *)h_SetPSO, (void **)&o_SetPSO, "ID3D12GraphicsCommandList::SetPipelineState");
		hook(vfunc(cl, 14), (void *)h_Dispatch, (void **)&o_Dispatch, "ID3D12GraphicsCommandList::Dispatch");
		if (g_mvReady)
		{
			install_constant_hooks(dev);
			hook(vfunc(cl, 12), (void *)h_Draw, (void **)&o_Draw, "ID3D12GraphicsCommandList::DrawInstanced");
			hook(vfunc(cl, 10), (void *)h_Reset, (void **)&o_Reset, "Reset"); hook(vfunc(cl, 46), (void *)h_SetRts, (void **)&o_SetRts, "OMSetRenderTargets");
			hook(vfunc(cl, 29), (void *)h_RootSig, (void **)&o_RootSig, "SetComputeRootSignature"); hook(vfunc(cl, 31), (void *)h_Table, (void **)&o_Table, "SetComputeRootDescriptorTable");
			hook(vfunc(cl, 33), (void *)h_Const, (void **)&o_Const, "SetComputeRoot32BitConstant"); hook(vfunc(cl, 35), (void *)h_Consts, (void **)&o_Consts, "SetComputeRoot32BitConstants");
			hook(vfunc(cl, 37), (void *)h_RootBuf<0>, (void **)&o_RootBuf[0], "SetComputeRootConstantBufferView"); hook(vfunc(cl, 39), (void *)h_RootBuf<1>, (void **)&o_RootBuf[1], "SetComputeRootShaderResourceView"); hook(vfunc(cl, 41), (void *)h_RootBuf<2>, (void **)&o_RootBuf[2], "SetComputeRootUnorderedAccessView");
			hook(vfunc(dev, 20), (void *)h_CreateRtv, (void **)&o_CreateRtv, "CreateRenderTargetView"); hook(vfunc(dev, 23), (void *)h_Copy, (void **)&o_Copy, "CopyDescriptors"); hook(vfunc(dev, 24), (void *)h_CopySimple, (void **)&o_CopySimple, "CopyDescriptorsSimple");
			ID3D12GraphicsCommandList4 *c4 = nullptr; if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), (void **)&c4)) && c4) { hook(vfunc(c4, 68), (void *)h_BeginPass, (void **)&o_BeginPass, "BeginRenderPass"); c4->Release(); }
		}
		cl->Close();
		// compute queues use the same command-list class; check and log just in case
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

// ------------------------------------------------------------------------------------------------ settings
struct Settings
{
	bool enabled = true;
	float strength = 3.0f;          // radius scale vs vanilla
	float maxRadius = 64.0f;        // half-res texels
	float highlightGain = 1.0f;
	float highlightThreshold = 1.0f;
	int blades = 0;                 // 0 round, 5..9 polygon
	float bladeRotation = 0.0f;     // degrees
	int quality = 96;               // samples
	bool smooth = true;
	bool cleanEdges = true;          // in-focus pixels never leak into the blur (no ghost halo)
	int debugView = 0;               // hidden: 1 = own CoC, 2 = tile CoC, 3 = no blur
	int edgeFix = -1;                // hidden override, -1 = follow cleanEdges
	int prepSplit = -1;              // hidden override, -1 = follow cleanEdges
	float catEye = 0.0f;             // 0..1: discs squash towards the frame edges
	float anamorphic = 0.0f;         // 0..1: tall oval discs
	float discEdge = 0.0f;           // -1 soft rim .. 0 even .. 1 bright rim (soap bubble)
	float fringe = 0.0f;             // 0..1: warm rim, bluish centre on the discs
	float sharpDepth = 20.0f;        // percent of the focus distance that stays fully sharp on each side (20 = vanilla)
	bool focusView = false;          // tint what is in focus (only while the CET overlay is open)
	int photoMode = -1;              // written by the CET part: 1 open, 0 closed, -1 unknown (= always on)
	bool movingCamera = true;        // Space photos: real lens blur from 25 camera positions
	float gapFill = 0.5f;            // hidden: our own blur in those photos, as a part of the lens blur size
	bool gapCells = true;            // hidden: 0 = the frames blur without sharing the disc
	float gapGain = -1.0f;           // hidden: its highlight boost, -1 = same as live
	bool cells = false; float lookEdge = 0;   // photo set only: see CELLS in the shader
	float gapEdge = -1.0f;           // hidden: its disc edge; soft discs add up to an even one (25 hard ones look like a flower)
	MvSettings mv;                   // hidden parts only; the rest is filled from the settings above
	bool lensCoc = false;            // set for photo frames: blur follows a lens instead of the game's curve
	bool meter = true;               // hidden: 0 = the game sets the exposure from the blurred picture
	bool logFrameTime = false;       // hidden: log mean frame time (A/B cost tests)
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

// false: the file is being written right now (cannot be opened, empty or cut off) -> keep the settings we have and read again
static bool load_settings(const std::wstring &path, Settings &out)
{
	Settings st;
	FILE *f = _wfopen(path.c_str(), L"rb");
	if (!f) return false;
	std::string s; char buf[4096]; size_t n;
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
	if (json_num(s, "mv_scale", v)) st.mv.scale = clampv((float)v, 0.0f, 4.0f);
	if (json_num(s, "mv_white", v)) st.mv.white = clampv((float)v, -1.0f, 100.0f);
	if (json_num(s, "meter", v)) st.meter = v != 0;
	if (json_num(s, "mv_light", v)) st.mv.light = v != 0;
	if (json_num(s, "mv_light_gpu", v)) st.mv.hdr = v != 0;
	if (json_num(s, "mv_calm", v)) st.mv.calm = v != 0;
	if (json_num(s, "mv_dump", v)) st.mv.dump = v != 0;
	if (json_num(s, "mv_total", v)) st.mv.total = clampv((int)v, 1, 100);
	if (json_num(s, "mv_index", v)) st.mv.index = clampv((int)v, 0, st.mv.total - 1);
	if (json_num(s, "eye_focus", v)) st.mv.eyeFocus = v != 0;
	if (json_num(s, "autofocus", v)) st.mv.autoFocus = v != 0;
	if (size_t p = s.find("\"eyes\""); p != std::string::npos && (p = s.find('[', p)) != std::string::npos)
	{
		double e[48]; int n = 0; const char *c = s.c_str() + p + 1; char *end;
		while (n < 48) { e[n] = strtod(c, &end); if (end == c) break; ++n; for (c = end; *c == ',' || *c == ' '; ++c) {} }
		st.mv.eyeNum = n / 3; memcpy(st.mv.eyes, e, sizeof(double) * 3 * st.mv.eyeNum);
	}
	st.mv.sharpDepth = st.sharpDepth;
	st.mv.on = st.movingCamera; st.mv.strength = st.strength; st.mv.maxRadius = st.maxRadius; st.mv.gain = st.highlightGain; st.mv.boost = st.gapGain >= 0 ? st.gapGain : st.highlightGain; st.mv.boostFrom = st.highlightThreshold;
	st.mv.blades = st.blades; st.mv.bladeRot = st.bladeRotation; st.mv.anamorphic = st.anamorphic; st.mv.discEdge = st.discEdge; st.mv.fringe = st.fringe; st.mv.catEye = st.catEye; st.mv.gap = st.gapCells ? st.gapFill : 0;
	out = st;
	return true;
}

static bool same_shader_settings(const Settings &a, const Settings &b)
{
	return a.strength == b.strength && a.maxRadius == b.maxRadius && a.highlightGain == b.highlightGain &&
		a.highlightThreshold == b.highlightThreshold && a.blades == b.blades && a.bladeRotation == b.bladeRotation &&
		a.quality == b.quality && a.smooth == b.smooth && a.cleanEdges == b.cleanEdges && a.debugView == b.debugView && a.edgeFix == b.edgeFix && a.prepSplit == b.prepSplit &&
		a.catEye == b.catEye && a.anamorphic == b.anamorphic && a.discEdge == b.discEdge && a.fringe == b.fringe &&
		a.sharpDepth == b.sharpDepth && a.focusView == b.focusView;
}

// shader settings for the frames of a moving-camera photo: a small blur that fills the gaps between the lens points
static Settings photo_settings(Settings s)
{
	s.cells = cells_on(s.mv); s.lookEdge = s.discEdge;
	s.strength *= s.gapFill;      // the largest radius stays: something very close to the lens gets a disc of up to twice that
	s.focusView = false; s.discEdge = s.gapEdge; s.lensCoc = true;
	if (s.gapGain >= 0) s.highlightGain = s.gapGain;
	return s;
}

// ------------------------------------------------------------------------------------------------ compile + twins
using PFN_Compile = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static PFN_Compile g_compile = nullptr;

// the settings a pass depends on; its twin is only rebuilt when this changes (moving the focus must stay quick)
static bool light_on(const Settings &s) { return s.mv.hdr && s.lensCoc && cells_on(s.mv) && !g_lightBroken.load(); }
static std::string shader_key(const Settings &s, Kind kind)
{
	char b[400];
	if (kind == GATHER || kind == FILL)
		snprintf(b, sizeof b, "g%d%d %.3f %.3f %d %.4f %.4f %.4f %.4f %d %.4f %d %d %d %.3f %.3f %.3f %.3f", (int)s.cells, (int)light_on(s), s.lookEdge, s.gapFill, s.quality, s.strength, s.maxRadius, s.highlightGain, s.highlightThreshold,
			s.blades, s.bladeRotation, (int)s.smooth, (int)s.cleanEdges * 10 + s.edgeFix, s.debugView, s.catEye, s.anamorphic, s.discEdge, s.fringe);
	else
		snprintf(b, sizeof b, "p%d%d %d %.4f %.4f %d %d %d %d %.4f %d%d", (int)s.cells, (int)light_on(s), s.quality, s.strength, s.maxRadius, (int)s.smooth, (int)s.cleanEdges * 10 + s.edgeFix, s.prepSplit,
			s.debugView, s.sharpDepth, (int)s.focusView, (int)s.lensCoc);
	return b;
}

static std::mutex g_codeMx; static std::map<std::string, ID3DBlob *> g_code;     // compiled shaders by their settings
// runs the jobs on a few threads that give way to the game
static void run_jobs(const std::vector<std::function<void()>> &jobs)
{
	std::atomic<size_t> next{ 0 }; std::vector<std::thread> th; const size_t n = jobs.size() < 6 ? jobs.size() : 6;
	for (size_t i = 0; i < n; ++i) th.emplace_back([&] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); for (size_t k; (k = next++) < jobs.size();) jobs[k](); });
	for (auto &t : th) t.join();
}
static ID3DBlob *compile_variant(const std::string &src, const Settings &st, int field, Kind kind, std::string &err, bool vertex = false, int part = 0)
{
	char pa[8]; snprintf(pa, sizeof pa, "%d", part);
	char f[8], sc[16], rs[32], mr[32], hg[32], ht[32], bl[8], br[32], fi[8], ef[8], dv[8], ps[8];
	snprintf(f, sizeof f, "%d", field);
	snprintf(sc, sizeof sc, "%d", st.quality);
	snprintf(rs, sizeof rs, "%.4f", st.strength);
	snprintf(mr, sizeof mr, "%.4f", st.maxRadius);
	snprintf(hg, sizeof hg, "%.4f", st.highlightGain);
	snprintf(ht, sizeof ht, "%.4f", st.highlightThreshold);
	snprintf(bl, sizeof bl, "%d", st.blades);
	snprintf(br, sizeof br, "%.6f", st.bladeRotation * 3.14159265f / 180.0f);
	snprintf(fi, sizeof fi, "%d", (st.smooth && st.debugView != 3) ? 1 : 0);
	snprintf(ef, sizeof ef, "%d", st.edgeFix >= 0 ? st.edgeFix : (st.cleanEdges ? 1 : 0));
	snprintf(ps, sizeof ps, "%d", st.prepSplit >= 0 ? st.prepSplit : (st.cleanEdges ? 1 : 0));
	snprintf(dv, sizeof dv, "%d", st.debugView);
	char ce[32], an[32], de[32], fr[32], fs[32], gp[32], le[32];
	snprintf(gp, sizeof gp, "%.4f", st.gapFill); snprintf(le, sizeof le, "(%.4f)", st.lookEdge);
	snprintf(ce, sizeof ce, "%.4f", st.catEye); snprintf(an, sizeof an, "%.4f", st.anamorphic);
	snprintf(de, sizeof de, "(%.4f)", st.discEdge); snprintf(fr, sizeof fr, "%.4f", st.fringe);
	snprintf(fs, sizeof fs, "%.4f", st.sharpDepth / 100.0f);
	const D3D_SHADER_MACRO macros[] = {
		{ "PART", pa }, { "LIGHT", light_on(st) ? "1" : "0" }, { "POINTS", lens_points(st.mv) == kLens ? "22" : "25" }, { "CAT_EYE", ce }, { "ANAMORPHIC", an }, { "DISC_EDGE", de }, { "FRINGE", fr },
		{ "CELLS", st.cells ? "1" : "0" }, { "GAP", gp }, { "LOOK_EDGE", le }, { "FOCUS_SHARP", fs }, { "FOCUS_VIEW", st.focusView ? "1" : "0" }, { "LENS_COC", st.lensCoc ? "1" : "0" },
		{ "FIELD", f }, { "SAMPLE_COUNT", sc }, { "RADIUS_SCALE", rs }, { "MAX_RADIUS", mr }, { "HL_GAIN", hg },
		{ "HL_THRESHOLD", ht }, { "BLADES", bl }, { "BLADE_ROT", br }, { "FILL", fi }, { "EDGE_FIX", ef }, { "PREP_SPLIT", ps }, { "DEBUG_VIEW", dv }, { nullptr, nullptr } };
	// what was built before is kept: going back to a preset takes no compiling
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

struct Retired { ID3D12PipelineState *pso; std::chrono::steady_clock::time_point at; };
static std::deque<Retired> g_retired;

static void write_status(const char *state, int hooked, double ms, const std::string &err)
{
	if (g_cetDir.empty()) return;
	FILE *f = _wfopen((g_cetDir + L"status.json").c_str(), L"wb");
	if (!f) return;
	std::string e;
	for (char c : err.substr(0, 300)) { if (c == '"' || c == '\\') e += '\\'; if (c == '\n' || c == '\r') c = ' '; e += c; }
	fprintf(f, "{\"version\":\"%d.%d.%d\",\"state\":\"%s\",\"passes_found\":%d,\"compile_ms\":%.0f,\"error\":\"%s\"}\n",
		PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, state, hooked, ms, e.c_str());
	fclose(f);
}

static int g_shaders = 0;   // distinct game shaders found (worker thread only)
static const char *state_text()
{
	if (g_incompatible) return "vanilla: this game version is not supported";
	if (!g_complete) return g_shaders < kNumShaders ? "vanilla: waiting for the game's DoF shaders" : "vanilla: building";
	if (!g_enabled) return "off (vanilla)";
	return g_gate ? "active" : "ready (Photo Mode closed)";
}
static std::atomic<bool> g_stop{ false };
static std::thread g_worker;

static void worker()
{
	const std::wstring settingsPath = g_cetDir + L"settings.json"; g_settingsPath = settingsPath;
	const std::wstring shaderPath = g_dir + L"PhotoBokeh.hlsl";
	FILETIME lastSettings = {}, lastShader = {};
	Settings cur; bool haveBuilt = false; Settings built;
	uint32_t builtGen = 0; int unread = 0;
	std::string src; bool srcChanged = false;

	bool photoBuilt = false, failed = false; std::string photoKey;
	g_workerOn = true;
	auto lastLiveBuild = std::chrono::steady_clock::now();
	auto photo_key = [](const Settings &c) { const Settings p = photo_settings(c); return shader_key(p, GATHER) + shader_key(p, PREP); };

	// builds the live set (v = 0) or the photo set (v = 1); twins whose settings did not change are kept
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
		keys[t] = (v ? "photo " : "") + shader_key(cur, kTargets[t].kind);
		{ std::lock_guard<std::mutex> lk(g_slotMx); if (!srcChanged && g_slots[t].twin[v].load() && g_slots[t].builtKey[v] == keys[t]) { origs[t] = nullptr; continue; } }
		if (!first.emplace(kTargets[t].hashPrefix, t).second) continue;              // the composite has a slot per picture format, but one shader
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
					return o_CreateGraphics ? o_CreateGraphics(dev, &d, __uuidof(ID3D12PipelineState), (void **)to) : dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)to); };
				jobs.push_back([&, graphics, t, c] { hrs[t] = graphics(blobs[c], &made[t]); });
				if (light) for (int i = 0; i < 4; ++i) jobs.push_back([&, graphics, t, i] { const HRESULT h = graphics(parts[i], &madePart[t][i]); if (FAILED(h)) { madePart[t][i] = nullptr; logf("light: pipeline %d failed: %08lx", i, (unsigned long)h); } });
			}
			else jobs.push_back([&, t] {
				D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; { std::lock_guard<std::mutex> lk(g_slotMx); d.pRootSignature = g_slots[t].rootSig; d.NodeMask = g_slots[t].nodeMask; }
				d.CS = { blobs[t]->GetBufferPointer(), blobs[t]->GetBufferSize() }; hrs[t] = o_CreateCompute(dev, &d, __uuidof(ID3D12PipelineState), (void **)&made[t]); });
		}
		run_jobs(jobs);
		std::lock_guard<std::mutex> lk(g_slotMx); const auto now = std::chrono::steady_clock::now();
		auto put = [&](std::atomic<ID3D12PipelineState *> &at, ID3D12PipelineState *p) { if (ID3D12PipelineState *old = at.exchange(p, std::memory_order_acq_rel)) g_retired.push_back({ old, now }); };
		for (int t = 0; t < kNumTargets; ++t)
		{
			Slot &s = g_slots[t];
			if (!origs[t]) continue;
			if (s.orig.load() != origs[t]) { if (made[t]) made[t]->Release(); for (auto *p : madePart[t]) if (p) p->Release(); continue; }   // replaced meanwhile: next round
			if (v && s.graphics) for (int i = 0; i < 4; ++i) put(s.part[i], madePart[t][i]);
			if (FAILED(hrs[t]) || !made[t]) { logf("twin for %s failed: %08lx", kTargets[t].label, (unsigned long)hrs[t]); fail = true; continue; }
			put(s.twin[v], made[t]); s.builtKey[v] = keys[t]; ++found;
		}
	}
	// all or nothing: every distinct shader found, and every pipeline of ours up to date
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
		(v ? g_photoSet : g_complete) = all && shaders == kNumShaders;
	}
	g_shaders = shaders;
	if (!fail && (v || !g_mvReady || !cur.movingCamera)) srcChanged = false;
	for (auto *b : blobs) if (b) b->Release();
	for (auto *b : vsBlobs) if (b) b->Release();
	for (auto *b : parts) if (b) b->Release();
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
	failed = fail;
	if (fail) { logf("build failed: %s", err.c_str()); write_status("shader error", shaders, ms, err); }
	else
	{
		logf("%s: built %d twins in %.0f ms (strength %.2f, blades %d, quality %d, highlight %.2f/%.2f, clean edges %d, edge_fix %d, prep_split %d, debug %d) complete %d", v ? "photo" : "live", found, ms,
			cur.strength, cur.blades, cur.quality, cur.highlightGain, cur.highlightThreshold, (int)cur.cleanEdges, cur.edgeFix, cur.prepSplit, cur.debugView, (int)(v ? g_photoSet : g_complete).load());
		write_status(state_text(), shaders, ms, "");
	}
	};

	while (!g_stop.load())
	{
		if (photo_frozen() && !g_photoWait) { WaitForSingleObject(g_wake, 100); continue; }     // a photo keeps its settings
		bool changed = false;
		WIN32_FILE_ATTRIBUTE_DATA fa;
		if (GetFileAttributesExW(settingsPath.c_str(), GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &lastSettings) != 0)
		{
			if (!load_settings(settingsPath, cur) && ++unread < 20) { WaitForSingleObject(g_wake, 50); continue; }     // after a second: leave it, a broken file changes nothing
			if (unread >= 20) logf("settings.json is not readable: the settings stay as they were");
			unread = 0; lastSettings = fa.ftLastWriteTime;
			g_enabled = cur.enabled;
			g_gate = cur.photoMode != 0;
			g_logFrameTime = cur.logFrameTime; g_meter.on = cur.meter;
			changed = true;
		}
		if (GetFileAttributesExW(shaderPath.c_str(), GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &lastShader) != 0)
		{
			lastShader = fa.ftLastWriteTime;
			FILE *f = _wfopen(shaderPath.c_str(), L"rb");
			if (f) { src.clear(); char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) src.append(b, n); fclose(f); }
			haveBuilt = false;   // force rebuild
			srcChanged = true;
			changed = true;
			std::lock_guard<std::mutex> lk(g_codeMx); for (auto &c : g_code) c.second->Release();
			g_code.clear();
		}

		g_canPhoto = g_mvReady && cur.movingCamera && g_enabled && g_gate && !g_incompatible && g_shaders == kNumShaders && !(failed && !changed);
		if (changed && (!haveBuilt || !same_shader_settings(cur, built) || photoKey != photo_key(cur))) g_photoSet = false;
		g_readStamp = (uint64_t)lastSettings.dwHighDateTime << 32 | lastSettings.dwLowDateTime;
		const uint32_t gen = g_rebuildGen.load();
		ID3D12Device *dev = g_device.load();
		if (changed)
		{
			std::lock_guard<std::mutex> lk(g_mvMx);
			g_mv = cur.mv;
		}
		if (dev && !src.empty() && g_compile && (gen != builtGen || !haveBuilt || !same_shader_settings(cur, built)))
		{
			g_photoSet = false; photoBuilt = false; lastLiveBuild = std::chrono::steady_clock::now();
			build(dev, cur, 0);
			built = cur; haveBuilt = true; builtGen = gen;
		}
		// the photo set waits until the sliders rest, so dragging one stays as quick as before
		else if (dev && haveBuilt && g_complete && g_mvReady && cur.movingCamera && !photo_running() && (!photoBuilt || photoKey != photo_key(cur)) &&
			(g_photoWait || std::chrono::steady_clock::now() - lastLiveBuild > std::chrono::milliseconds(400)))
		{
			g_photoSet = false;
			build(dev, photo_settings(cur), 1);
			photoBuilt = true; photoKey = photo_key(cur);
			if (gen != g_rebuildGen.load()) photoBuilt = false;
		}
		else if (changed && haveBuilt)
		{
			write_status(state_text(), g_shaders, 0, "");
		}
		else if (changed && !dev) write_status("waiting for photo mode DoF", 0, 0, "");

		// release retired twins after the GPU can no longer be using them
		const auto now = std::chrono::steady_clock::now();
		light_idle();
		if (dev && g_compile && g_complete) meter_build(dev, g_compile);
		g_noteArgs = meter_wanted();
		if (failed) g_canPhoto = false;
		while (!g_retired.empty() && now - g_retired.front().at > std::chrono::seconds(5))
		{
			g_retired.front().pso->Release();
			g_retired.pop_front();
		}
		WaitForSingleObject(g_wake, g_photoWait ? 1 : 100);
	}
	g_workerOn = false;
}

// ------------------------------------------------------------------------------------------------ entry points
extern "C" __declspec(dllexport) void Query(R4PluginInfo *info)
{
	info->sdk = { 0, 5, 0, 0, 0 };                                   // SDK 1.0.0 compat (0.5.0)
	info->name = kName;
	info->author = L"Photo Mode Bokeh contributors";
	info->version = { PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, 0, 0 };
	info->runtime = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };              // any version: the parts that touch the game are found by pattern or left out
}

extern "C" __declspec(dllexport) uint32_t Supports() { return 0; }  // API v1 compat 0

extern "C" __declspec(dllexport) bool Main(HMODULE self, uint8_t reason, const void *)
{
	if (reason == 0)   // load
	{
		wchar_t path[MAX_PATH]; GetModuleFileNameW(self, path, MAX_PATH);
		g_dir = path; g_dir = g_dir.substr(0, g_dir.find_last_of(L"\\/") + 1);
		// game root = ...\red4ext\plugins\PhotoBokeh\ -> up 3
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
		if (!install_d3d12_hooks()) logf("some D3D12 hooks failed; bokeh may not work");
		write_status("waiting for photo mode DoF", 0, 0, "");
		g_worker = std::thread(worker);
		cover::start();
	}
	else if (reason == 1)   // unload
	{
		g_stop = true; SetEvent(g_wake);
		if (g_worker.joinable()) g_worker.join();
		cover::stop();
		MH_DisableHook(MH_ALL_HOOKS);
		MH_Uninitialize();
		logf("unloaded");
		if (g_log) fclose(g_log);
	}
	return true;
}
