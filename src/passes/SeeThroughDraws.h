#pragma once

#include "../lens/Lens.h"
#include "../photo/Photo.h"
#include "Picture.h"
#include <memory>

enum SeeProof { kUnknown, kUnseen, kExact, kDiffers };
struct SeePipeline
{
	uint64_t shape = 0;
	bool distanceOnly = false;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
	std::shared_ptr<std::vector<uint8_t>> code[5];
	std::vector<D3D12_INPUT_ELEMENT_DESC> inputs;
	std::vector<std::string> names;
	std::atomic<ID3D12PipelineState *> layer{ nullptr }, distance{ nullptr };
	std::atomic<bool> wanted{ false }, broken{ false };
	std::atomic<int> proof{ kUnknown };
};
constexpr uint32_t kSeePipes = 1 << 16, kSeeProbes = 64;
struct SeeEntry
{
	std::atomic<ID3D12PipelineState *> pso;
	std::atomic<SeePipeline *> pipeline;
};
static SeeEntry g_seePipes[kSeePipes];
static std::mutex g_seePipeMx;
static std::vector<SeePipeline *> g_seeAll;
static std::map<std::vector<uint8_t>, std::weak_ptr<std::vector<uint8_t>>> g_seeCode;

static uint32_t see_slot(ID3D12PipelineState *pso, uint32_t k)
{
	return (((uint32_t)((size_t)pso >> 4) * 2654435761u >> 16) + k) % kSeePipes;
}
static SeePipeline *see_pipeline_of(ID3D12PipelineState *pso)
{
	for (uint32_t k = 0; pso && k < kSeeProbes; ++k)
	{
		const SeeEntry &e = g_seePipes[see_slot(pso, k)];
		ID3D12PipelineState *is = e.pso.load(std::memory_order_acquire);
		if (is == pso) return e.pipeline.load(std::memory_order_acquire);
		if (!is) return nullptr;
	}
	return nullptr;
}
static void put_see_pipeline_locked(ID3D12PipelineState *pso, SeePipeline *pipeline)
{
	for (uint32_t k = 0; k < kSeeProbes; ++k)
	{
		SeeEntry &e = g_seePipes[see_slot(pso, k)];
		ID3D12PipelineState *is = e.pso.load(std::memory_order_relaxed);
		if (is != pso && (is || !pipeline)) continue;
		e.pipeline.store(pipeline, std::memory_order_release);
		e.pso.store(pso, std::memory_order_release);
		return;
	}
}

static uint64_t shape_of(const D3D12_SHADER_BYTECODE &vertex)
{
	uint64_t id = 0;
	if (vertex.BytecodeLength >= 20) memcpy(&id, (const uint8_t *)vertex.pShaderBytecode + 4, sizeof id);
	return id;
}
static bool farther_is_smaller(const D3D12_DEPTH_STENCIL_DESC &d)
{
	return d.DepthEnable &&
		(d.DepthFunc == D3D12_COMPARISON_FUNC_GREATER || d.DepthFunc == D3D12_COMPARISON_FUNC_GREATER_EQUAL);
}
static bool draws_only_distance(const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d)
{
	return !d.NumRenderTargets && d.DSVFormat != DXGI_FORMAT_UNKNOWN && farther_is_smaller(d.DepthStencilState) &&
		d.DepthStencilState.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ALL;
}
static bool lays_light_over(const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d)
{
	const D3D12_RENDER_TARGET_BLEND_DESC &b = d.BlendState.RenderTarget[0];
	return d.NumRenderTargets && d.RTVFormats[0] == DXGI_FORMAT_R16G16B16A16_FLOAT && d.SampleDesc.Count == 1 &&
		!d.BlendState.AlphaToCoverageEnable && !d.StreamOutput.NumEntries && b.BlendEnable && !b.LogicOpEnable &&
		b.SrcBlend == D3D12_BLEND_ONE && b.DestBlend == D3D12_BLEND_INV_SRC_ALPHA && b.BlendOp == D3D12_BLEND_OP_ADD &&
		(b.RenderTargetWriteMask & 7) == 7 && d.DSVFormat != DXGI_FORMAT_UNKNOWN &&
		farther_is_smaller(d.DepthStencilState) && d.DepthStencilState.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ZERO;
}

static std::shared_ptr<std::vector<uint8_t>> keep_code_locked(const D3D12_SHADER_BYTECODE &c)
{
	const auto *from = (const uint8_t *)c.pShaderBytecode;
	auto made = std::make_shared<std::vector<uint8_t>>(from, from + c.BytecodeLength);
	const size_t head = std::min<size_t>(c.BytecodeLength, 32);
	std::weak_ptr<std::vector<uint8_t>> &known = g_seeCode[{ from, from + head }];
	if (auto was = known.lock(); was && *was == *made) return was;
	known = made;
	return made;
}
static void copy_see_desc_locked(SeePipeline &p, const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d)
{
	p.desc = d;
	p.desc.CachedPSO = {};
	p.desc.pRootSignature->AddRef();
	D3D12_SHADER_BYTECODE *stages[5] = { &p.desc.VS, &p.desc.PS, &p.desc.DS, &p.desc.HS, &p.desc.GS };
	for (int i = 0; i < 5; ++i)
	{
		if (!stages[i]->BytecodeLength) continue;
		p.code[i] = keep_code_locked(*stages[i]);
		*stages[i] = { p.code[i]->data(), p.code[i]->size() };
	}
	p.inputs.assign(d.InputLayout.pInputElementDescs, d.InputLayout.pInputElementDescs + d.InputLayout.NumElements);
	for (auto &e : p.inputs) p.names.emplace_back(e.SemanticName ? e.SemanticName : "");
	for (size_t i = 0; i < p.inputs.size(); ++i) p.inputs[i].SemanticName = p.names[i].c_str();
	p.desc.InputLayout = { p.inputs.data(), (UINT)p.inputs.size() };
}
static void see_pipeline(const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d, ID3D12PipelineState *pso)
{
	const bool distance = draws_only_distance(d), light = lays_light_over(d);
	const uint64_t shape = shape_of(d.VS);
	std::lock_guard<std::mutex> lk(g_seePipeMx);
	if (!shape || !d.pRootSignature || (!distance && !light)) return put_see_pipeline_locked(pso, nullptr);
	auto *p = new SeePipeline;
	p->shape = shape;
	p->distanceOnly = distance;
	if (light) copy_see_desc_locked(*p, d);
	put_see_pipeline_locked(pso, p);
	if (light) g_seeAll.push_back(p);
}

struct IndexedDraw
{
	UINT indices, instances, firstIndex;
	INT firstVertex;
	UINT firstInstance;
};
using PFN_DrawIndexed = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT, INT, UINT);
static PFN_DrawIndexed o_DrawIndexed = nullptr;
static void repeat(ID3D12GraphicsCommandList *cl, const IndexedDraw &d)
{
	o_DrawIndexed(cl, d.indices, d.instances, d.firstIndex, d.firstVertex, d.firstInstance);
}

struct OwnDistance
{
	std::atomic<uint64_t> key;
	std::atomic<ULONGLONG> at;
	std::atomic<ID3D12Resource *> depth;
};
constexpr uint32_t kOwnDistances = 1024;
constexpr ULONGLONG kOwnLately = 500;
static OwnDistance g_ownDistances[kOwnDistances];
static uint64_t own_key(const SeePipeline &p, UINT indices) { return (p.shape ^ indices) * 0x9e3779b97f4a7c15ull | 1; }
static OwnDistance &own_distance(uint64_t key) { return g_ownDistances[key >> 54]; }
static void note_distance(const SeePipeline &p, UINT indices)
{
	ID3D12Resource *depth = depth_now();
	if (!depth) return;
	const uint64_t key = own_key(p, indices);
	OwnDistance &e = own_distance(key);
	e.depth.store(depth, std::memory_order_relaxed);
	e.at.store(GetTickCount64(), std::memory_order_relaxed);
	e.key.store(key, std::memory_order_release);
}
static OwnDistance *own_distance_lately(const SeePipeline &p, UINT indices)
{
	const uint64_t key = own_key(p, indices);
	OwnDistance &e = own_distance(key);
	return e.key.load(std::memory_order_acquire) == key && GetTickCount64() - e.at <= kOwnLately ? &e : nullptr;
}

struct SeeHead
{
	uint32_t fresh, used, width, height, pitch4, pitch1, atPicture, atLayer, atDistance, atLevels, atTiles, atSpread,
		atFull, room, fullWidth, fullHeight;
};
static SeeHead see_head(UINT w, UINT h, UINT64 room)
{
	auto place = [at = (UINT64)512](UINT64 size) mutable {
		const UINT64 is = at;
		at = (at + size + 511) & ~511ull;
		return (uint32_t)is;
	};
	SeeHead s = { 1, 0, w, h, (w * 8 + 255) & ~255u, (w * 4 + 255) & ~255u };
	UINT64 levels = 0;
	for (int i = 0; i < 4; ++i) levels += (UINT64)((w + (1 << i) - 1) >> i) * ((h + (1 << i) - 1) >> i) * 16;
	s.atPicture = place((UINT64)s.pitch4 * h);
	s.atLayer = place((UINT64)s.pitch4 * h);
	s.atDistance = place((UINT64)s.pitch1 * h);
	s.atLevels = place(levels);
	s.atTiles = place((UINT64)((w + 15) / 16) * ((h + 15) / 16) * 16);
	s.atSpread = place((UINT64)w * h * 8);
	s.atFull = place(room * 16);
	s.room = (uint32_t)room;
	return s;
}

struct SeeCanvas
{
	UINT width = 0, height = 0;
	SeeHead head = {};
	ID3D12Resource *layer = nullptr, *distance = nullptr, *data = nullptr, *start = nullptr, *back = nullptr;
	ID3D12DescriptorHeap *targets = nullptr, *depths = nullptr;
	std::atomic<SeePipeline *> asked{ nullptr };
	std::atomic<ULONGLONG> askedAt{ 0 };

	~SeeCanvas()
	{
		for (IUnknown *u : std::initializer_list<IUnknown *>{ layer, distance, data, start, back, targets, depths })
			retire(u);
	}
	UINT64 data_size() const { return head.atFull + (UINT64)head.room * 16; }
	UINT64 proof_part() const { return ((UINT64)head.pitch4 * height + 511) & ~511ull; }
	D3D12_CPU_DESCRIPTOR_HANDLE target() const { return targets->GetCPUDescriptorHandleForHeapStart(); }
	D3D12_CPU_DESCRIPTOR_HANDLE depth() const { return depths->GetCPUDescriptorHandleForHeapStart(); }
};
using SeeCanvasRef = std::shared_ptr<SeeCanvas>;
struct SeeState
{
	std::mutex mx;
	SeeCanvasRef canvas[2];
	std::atomic<ULONGLONG> noticed{ 0 }, caught[2]{}, blurred{ 0 }, taken{ 0 };
	std::atomic<uint64_t> wanted[2]{}, full{ 0 };
	std::atomic<bool> broken{ false }, told{ false }, photoHasIt{ false };
};
static SeeState g_see;
static SeeCanvasRef see_canvas(bool photo)
{
	std::lock_guard<std::mutex> lk(g_see.mx);
	return g_see.canvas[photo];
}
static bool lately(const std::atomic<ULONGLONG> &at, ULONGLONG most = 250) { return GetTickCount64() - at <= most; }
static uint64_t pack_size(UINT w, UINT h) { return (uint64_t)w << 32 | h; }
static bool fills_the_picture(UINT w, UINT h)
{
	const uint64_t full = g_see.full.load(std::memory_order_relaxed);
	const float across = (float)(full >> 32) / w, down = (float)(uint32_t)full / h;
	return full && across > 0.99f && fabsf(across / down - 1) < 0.02f;
}

struct SeeSet
{
	OnList list;
	ID3D12Resource *picture = nullptr;
	SeeCanvasRef canvas;
	bool open = false, lost = false;
};
static thread_local SeeSet tl_seeSet;
static thread_local OnList tl_seeLost;
static void lose_see_set(ID3D12GraphicsCommandList *cl)
{
	if (tl_seeSet.list.holds(cl))
		tl_seeSet.open = tl_seeSet.lost = true;
	else
		tl_seeLost = cl;
}
static thread_local uint32_t tl_seeCalls = 0;

constexpr auto DEPTH_WRITE = D3D12_RESOURCE_STATE_DEPTH_WRITE;
static void copy_texture(ID3D12GraphicsCommandList *cl, ID3D12Resource *texture, DXGI_FORMAT format, const SeeCanvas &c,
	ID3D12Resource *to, UINT64 at)
{
	D3D12_TEXTURE_COPY_LOCATION t = {}, b = {};
	t.pResource = texture;
	t.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	b.pResource = to;
	b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	const bool wide = format == DXGI_FORMAT_R16G16B16A16_FLOAT;
	b.PlacedFootprint = { at, { format, c.width, c.height, 1, wide ? c.head.pitch4 : c.head.pitch1 } };
	cl->CopyTextureRegion(&b, 0, 0, 0, &t, nullptr);
}
static void close_see_set(ID3D12GraphicsCommandList *cl)
{
	SeeSet &s = tl_seeSet;
	if (!s.canvas || !s.open || !s.list.holds(cl)) return;
	s.open = false;
	const SeeCanvas &c = *s.canvas;
	if (s.lost)
	{
		change_states(cl, { { c.data, COMMON, COPY_TO } });
		cl->CopyBufferRegion(c.data, offsetof(SeeHead, fresh), c.start, offsetof(SeeHead, used), sizeof c.head.fresh);
		change_states(cl, { { c.data, COPY_TO, COMMON } });
		return;
	}
	change_states(cl,
		{ { s.picture, TARGET, COPY_FROM }, { c.layer, TARGET, COPY_FROM }, { c.distance, DEPTH_WRITE, COPY_FROM },
			{ c.data, COMMON, COPY_TO } });
	copy_texture(cl, s.picture, DXGI_FORMAT_R16G16B16A16_FLOAT, c, c.data, c.head.atPicture);
	copy_texture(cl, c.layer, DXGI_FORMAT_R16G16B16A16_FLOAT, c, c.data, c.head.atLayer);
	copy_texture(cl, c.distance, DXGI_FORMAT_D32_FLOAT, c, c.data, c.head.atDistance);
	cl->CopyBufferRegion(c.data, 0, c.start, 0, sizeof(SeeHead));
	change_states(cl,
		{ { s.picture, COPY_FROM, TARGET }, { c.layer, COPY_FROM, TARGET }, { c.distance, COPY_FROM, DEPTH_WRITE },
			{ c.data, COPY_TO, COMMON } });
	g_see.caught[photo_shaders_in_use()] = GetTickCount64();
}
static void open_see_set(ID3D12GraphicsCommandList *cl, ID3D12Resource *picture, const SeeCanvasRef &canvas)
{
	if (tl_seeSet.canvas && tl_seeSet.list.holds(cl) && tl_seeSet.picture == picture && tl_seeSet.canvas == canvas)
	{
		tl_seeSet.open = true;
		return;
	}
	static const float none[4] = {};
	cl->ClearRenderTargetView(canvas->target(), none, 0, nullptr);
	cl->ClearDepthStencilView(canvas->depth(), D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);
	tl_seeSet = { cl, picture, canvas, true, tl_seeSet.open || tl_seeLost.holds(cl) };
}

static SeeCanvasRef canvas_for(ID3D12GraphicsCommandList *cl, SeePipeline &p, UINT indices, ID3D12Resource *&picture)
{
	if (!active() || g_see.broken || !lately(g_see.blurred, 1000)) return nullptr;
	const OwnDistance *own = own_distance_lately(p, indices);
	if (!own) return nullptr;
	g_see.noticed = GetTickCount64();
	const bool known = !tl_rt.pass && tl_rt.list.holds(cl);
	ID3D12Resource *depth = known ? depth_now() : nullptr;
	const Rtv to = known ? target_now() : Rtv{};
	if (!to.res || !depth)
	{
		lose_see_set(cl);
		return nullptr;
	}
	if (to.mip || depth == own->depth.load(std::memory_order_relaxed)) return nullptr;
	const D3D12_RESOURCE_DESC d = to.res->GetDesc();
	if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.DepthOrArraySize != 1 || d.MipLevels != 1 ||
		d.SampleDesc.Count != 1 || !fills_the_picture((UINT)d.Width, d.Height))
		return nullptr;
	const bool photo = photo_shaders_in_use();
	g_see.wanted[photo] = pack_size((UINT)d.Width, d.Height);
	SeeCanvasRef c = see_canvas(photo);
	p.wanted = true;
	if (!p.layer.load(std::memory_order_acquire) || !p.distance.load(std::memory_order_acquire) || !c ||
		c->width != d.Width || c->height != d.Height)
	{
		lose_see_set(cl);
		return nullptr;
	}
	picture = to.res;
	return c;
}

enum SeeProofPart { kPictureBefore, kLayerBefore, kPictureAfter, kLayerAfter, kProofParts };
static void note_proof(ID3D12GraphicsCommandList *cl, const SeeCanvas &c, ID3D12Resource *picture, SeeProofPart first)
{
	change_states(cl, { { picture, TARGET, COPY_FROM }, { c.layer, TARGET, COPY_FROM } });
	copy_texture(cl, picture, DXGI_FORMAT_R16G16B16A16_FLOAT, c, c.back, 512 + first * c.proof_part());
	copy_texture(cl, c.layer, DXGI_FORMAT_R16G16B16A16_FLOAT, c, c.back, 512 + (first + 1) * c.proof_part());
	change_states(cl, { { picture, COPY_FROM, TARGET }, { c.layer, COPY_FROM, TARGET } });
}
static void draw_apart(ID3D12GraphicsCommandList *cl, const SeePipeline &p, const SeeCanvas &c,
	ID3D12PipelineState *pso, const IndexedDraw &draw)
{
	const auto targets = tl_rt;
	const D3D12_CPU_DESCRIPTOR_HANDLE target = c.target(), depth = c.depth();
	o_SetPSO(cl, p.layer);
	o_SetRts(cl, 1, &target, FALSE, &targets.ds);
	repeat(cl, draw);
	o_SetPSO(cl, p.distance);
	o_SetRts(cl, 0, nullptr, FALSE, &depth);
	repeat(cl, draw);
	o_SetPSO(cl, pso);
	o_SetRts(cl, targets.n, targets.n ? targets.all : nullptr, targets.one, &targets.ds);
	tl_rt = targets;
}

static bool see_draw(ID3D12GraphicsCommandList *cl, SeePipeline &p, ID3D12PipelineState *pso, const IndexedDraw &draw)
{
	if (p.distanceOnly) note_distance(p, draw.indices);
	ID3D12Resource *picture = nullptr;
	const SeeCanvasRef c = p.distanceOnly ? nullptr : canvas_for(cl, p, draw.indices, picture);
	if (!c)
	{
		repeat(cl, draw);
		return false;
	}
	SeePipeline *nobody = nullptr;
	const int proof = p.proof;
	const bool proving = proof < kExact && !(proof == kUnseen && lately(c->askedAt, 2000)) &&
		c->asked.compare_exchange_strong(nobody, &p);
	if (proving) c->askedAt = GetTickCount64();
	open_see_set(cl, picture, c);
	if (proof == kUnknown) lose_see_set(cl);
	if (proving) note_proof(cl, *c, picture, kPictureBefore);
	tl_seeSet.open = true;
	const uint32_t calls = tl_seeCalls;
	repeat(cl, draw);
	const bool untouched = tl_seeCalls == calls;
	if (untouched) draw_apart(cl, p, *c, pso, draw);
	const bool alone = tl_seeCalls == calls;
	if (!alone) lose_see_set(cl);
	if (proving && alone)
	{
		note_proof(cl, *c, picture, kPictureAfter);
		cl->CopyBufferRegion(c->back, 0, c->start, 0, sizeof(SeeHead));
	}
	return untouched;
}

static ID3D12PipelineState *make_see_pipeline(ID3D12Device *dev, const SeePipeline &p, bool distance)
{
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g = p.desc;
	g.DepthStencilState.StencilWriteMask = 0;
	g.NumRenderTargets = distance ? 0 : 1;
	for (UINT i = g.NumRenderTargets; i < 8; ++i) g.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;
	D3D12_RENDER_TARGET_BLEND_DESC &b = g.BlendState.RenderTarget[0];
	if (distance)
	{
		b.BlendEnable = FALSE;
		g.DepthStencilState.StencilEnable = FALSE;
		g.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		g.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	}
	else
	{
		b.SrcBlendAlpha = D3D12_BLEND_ONE;
		b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	}
	ID3D12PipelineState *pso = nullptr;
	const HRESULT hr = dev->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&pso);
	if (SUCCEEDED(hr)) return pso;
	logf("see-through: pipeline failed: %08lx", (unsigned long)hr);
	return nullptr;
}
static void build_see_pipelines(ID3D12Device *dev)
{
	std::vector<SeePipeline *> wanted;
	{
		std::lock_guard<std::mutex> lk(g_seePipeMx);
		for (SeePipeline *p : g_seeAll)
			if (p->wanted.exchange(false) && !p->broken && !p->layer) wanted.push_back(p);
	}
	for (SeePipeline *p : wanted)
	{
		ID3D12PipelineState *layer = make_see_pipeline(dev, *p, false), *distance = make_see_pipeline(dev, *p, true);
		p->broken = !layer || !distance;
		if (p->broken) continue;
		p->distance = distance;
		p->layer = layer;
	}
}
