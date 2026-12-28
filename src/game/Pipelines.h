#pragma once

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
