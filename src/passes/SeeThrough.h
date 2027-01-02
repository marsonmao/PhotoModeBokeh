#pragma once

#include "History.h"
#include "SeeThroughDraws.h"

static const char kSeeOverShader[] = {
#embed "../shaders/picture.hlsl"
	,
#embed "../shaders/see_over.hlsl"
	, 0
};

enum SeePart { kBehindPart = 1, kSharpPart, kFrontPart, kWholePart };
struct SeeStep
{
	const char *entry;
	enum { ONE, SMALL, HALF, QUARTER, EIGHTH, TILES, FULL, LAYERS } over;
};
static const SeeStep kSeeSteps[] = { { "main_see_start", SeeStep::ONE }, { "main_see_light", SeeStep::SMALL },
	{ "main_see_half", SeeStep::HALF }, { "main_see_quarter", SeeStep::QUARTER },
	{ "main_see_eighth", SeeStep::EIGHTH }, { "main_see_tile", SeeStep::TILES }, { "main_see_reach", SeeStep::TILES },
	{ "main_see_spread", SeeStep::SMALL }, { "main_see_apart", SeeStep::FULL },
	{ "main_see_layers", SeeStep::LAYERS } };
constexpr int kSeeStepCount = sizeof kSeeSteps / sizeof *kSeeSteps;

struct SeeShaders
{
	Past::Pass step[kSeeStepCount];
	std::atomic<ID3D12PipelineState *> whole[kNumTargets]{};
	ID3D12PipelineState *wholeFor[kNumTargets] = {};
	std::atomic<bool> ready{ false };
	std::string key;
};
static SeeShaders g_seeShaders[2];
static PictureShader g_seeOver;
struct SeePicture
{
	ID3D12Resource *buffer = nullptr;
	UINT64 size = 0;
};
static SeePicture g_seePicture;
static std::atomic<UINT64> g_seePictureWanted{ 0 };
struct SeeApart
{
	OnList list;
	SeeCanvasRef canvas;
	bool done = false;
};
static thread_local SeeApart tl_seeApart;

static bool see_wanted() { return active() && !g_see.broken && lately(g_see.noticed, 1000); }
static bool see_around() { return lately(g_see.noticed, 10000); }

static bool see_steps(ID3D12GraphicsCommandList *cl, const SeeCanvas &c, ID3D12PipelineState *orig,
	ID3D12PipelineState *back, UINT x, UINT y)
{
	SeeShaders &s = g_seeShaders[photo_shaders_in_use()];
	if (!s.ready.load(std::memory_order_acquire) || s.step[0].orig.load() != orig || (UINT64)x * y * 1024 > c.head.room)
		return false;
	const RootArgs *a = args_of(cl, false);
	if (check_args(a) || a->rs != s.step[0].game) return false;
	const auto groups = [](UINT pixels) { return (pixels + 7) / 8; };
	const UINT w = c.width, h = c.height, tw = (w + 15) / 16, th = (h + 15) / 16;
	change_states(cl, { { c.data, COMMON, ACCESS }, { nullptr, ACCESS, ACCESS } });
	for (int i = 0; i < kSeeStepCount; ++i)
	{
		UINT gx = 1, gy = 1;
		switch (kSeeSteps[i].over)
		{
		case SeeStep::ONE:
			break;
		case SeeStep::SMALL:
			gx = groups(w), gy = groups(h);
			break;
		case SeeStep::HALF:
			gx = groups((w + 1) / 2), gy = groups((h + 1) / 2);
			break;
		case SeeStep::QUARTER:
			gx = groups((w + 3) / 4), gy = groups((h + 3) / 4);
			break;
		case SeeStep::EIGHTH:
			gx = groups((w + 7) / 8), gy = groups((h + 7) / 8);
			break;
		case SeeStep::TILES:
			gx = groups(tw), gy = groups(th);
			break;
		case SeeStep::FULL:
			gx = x * 4, gy = y * 4;
			break;
		case SeeStep::LAYERS:
			gx = x * 2, gy = y * 2;
			break;
		}
		past_run(cl, s.step[i], back, c.data, gx, gy, 1);
	}
	change_states(cl, { { nullptr, ACCESS, ACCESS }, { c.data, ACCESS, COMMON } });
	return true;
}
static void see_apart(
	ID3D12GraphicsCommandList *cl, ID3D12PipelineState *orig, ID3D12PipelineState *back, UINT x, UINT y, UINT z)
{
	g_see.blurred = g_gameClock.now();
	tl_seeApart = {};
	if (!see_wanted() || z != 1 || !back) return;
	tl_seeApart.list = cl;
	const bool photo = photo_shaders_in_use();
	const int frame = photo ? photo_frame() : 0;
	if (frame > 0 && !g_see.photoHasIt) return;
	const SeeCanvasRef c = lately(g_see.caught[photo]) && lately(g_see.taken) ? see_canvas(photo) : nullptr;
	const bool done = c && see_steps(cl, *c, orig, back, x, y);
	if (photo && frame <= 0) g_see.photoHasIt = done;
	if (!done) return;
	tl_seeApart.canvas = c;
	tl_seeApart.done = true;
	if (!g_see.told.exchange(true)) logf("see-through: things you look through are blurred by their own distance");
}

static void see_over(ID3D12GraphicsCommandList *cl, const Picture &to, ID3D12Resource *pic, SeePart part)
{
	if (!tl_seeApart.done || !tl_seeApart.list.holds(cl)) return;
	const SeeCanvas &c = *tl_seeApart.canvas;
	const uint32_t constants[] = { to.width, to.height, to.pitch, (uint32_t)to.format, c.width, c.height,
		c.head.atTiles, c.head.atSpread, c.head.atFull, (uint32_t)part };
	change_states(cl, { { c.data, COMMON, ACCESS } });
	o_SetPSO(cl, g_seeOver.cs.load());
	o_RootSig(cl, g_seeOver.rs);
	o_Consts(cl, 0, sizeof constants / 4, constants, 0);
	o_RootBuf[2](cl, 1, pic->GetGPUVirtualAddress());
	o_RootBuf[2](cl, 2, c.data->GetGPUVirtualAddress());
	o_Dispatch(cl, (to.width + 7) / 8, (to.height + 7) / 8, 1);
	change_states(cl, { { pic, ACCESS, ACCESS }, { c.data, ACCESS, COMMON } });
}

static void see_taken(ID3D12GraphicsCommandList *cl, const Picture &to)
{
	if (!see_wanted() || !tl_seeApart.list.holds(cl) || to.format != DXGI_FORMAT_R16G16B16A16_FLOAT) return;
	g_see.full = pack_size(to.width, to.height);
	if (g_seeOver.cs.load()) g_see.taken = g_gameClock.now();
}
static bool see_whole(
	ID3D12GraphicsCommandList *cl, int target, ID3D12PipelineState *twin, DXGI_FORMAT format, const DrawCall &draw)
{
	if (!see_wanted() || !tl_seeApart.list.holds(cl) || format != DXGI_FORMAT_R16G16B16A16_FLOAT) return false;
	SeeShaders &s = g_seeShaders[photo_shaders_in_use()];
	ID3D12PipelineState *whole = s.whole[target].load(std::memory_order_acquire);
	const RootArgs *args = args_of(cl, false);
	Picture to;
	if (find_picture(cl, format, to) || check_args(args)) return false;
	g_seePictureWanted = to.bytes();
	SeePicture pic;
	{
		std::lock_guard<std::mutex> lk(g_see.mx);
		pic = g_seePicture;
	}
	if (!whole || s.wholeFor[target] != g_slots[target].orig.load() || !g_seeOver.cs.load() || pic.size != to.bytes())
	{
		g_see.full = pack_size(to.width, to.height);
		return false;
	}
	see_taken(cl, to);
	if (!tl_seeApart.done) return false;
	o_SetPSO(cl, whole);
	o_Draw(cl, draw.vertices, draw.instances, draw.firstVertex, draw.firstInstance);
	change_states(cl, { { to.texture, TARGET, COPY_FROM }, { pic.buffer, COMMON, COPY_TO } });
	copy_picture(cl, to, pic.buffer, false);
	change_states(cl, { { to.texture, COPY_FROM, COPY_TO }, { pic.buffer, COPY_TO, ACCESS } });
	see_over(cl, to, pic.buffer, kWholePart);
	change_states(cl, { { pic.buffer, ACCESS, COPY_FROM } });
	copy_picture(cl, to, pic.buffer, true);
	change_states(cl, { { to.texture, COPY_TO, TARGET }, { pic.buffer, COPY_FROM, COMMON } });
	give_back(cl, *args, twin);
	return true;
}

static ID3D12Resource *see_texture(ID3D12Device *dev, UINT w, UINT h, bool depth)
{
	D3D12_HEAP_PROPERTIES hp = {};
	hp.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	d.Width = w;
	d.Height = h;
	d.DepthOrArraySize = d.MipLevels = 1;
	d.Format = depth ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
	d.SampleDesc.Count = 1;
	d.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	D3D12_CLEAR_VALUE none = {};
	none.Format = d.Format;
	ID3D12Resource *r = nullptr;
	dev->CreateCommittedResource(
		&hp, D3D12_HEAP_FLAG_NONE, &d, depth ? DEPTH_WRITE : TARGET, &none, __uuidof(ID3D12Resource), (void **)&r);
	return r;
}
static ID3D12DescriptorHeap *see_views(ID3D12Device *dev, D3D12_DESCRIPTOR_HEAP_TYPE type)
{
	const D3D12_DESCRIPTOR_HEAP_DESC d = { type, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	ID3D12DescriptorHeap *heap = nullptr;
	dev->CreateDescriptorHeap(&d, __uuidof(ID3D12DescriptorHeap), (void **)&heap);
	return heap;
}
static SeeCanvasRef make_see_canvas(ID3D12Device *dev, UINT w, UINT h, UINT64 room)
{
	auto c = std::make_shared<SeeCanvas>();
	c->width = w;
	c->height = h;
	c->head = see_head(w, h, room);
	c->layer = see_texture(dev, w, h, false);
	c->distance = see_texture(dev, w, h, true);
	c->data = light_buffer(dev, c->data_size(), false);
	c->start = light_buffer(dev, 256, true);
	c->back = read_back_buffer(dev, 512 + kProofParts * c->proof_part());
	c->targets = see_views(dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	c->depths = see_views(dev, D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	void *start = nullptr;
	if (!c->layer || !c->distance || !c->data || !c->start || !c->back || !c->targets || !c->depths ||
		FAILED(c->start->Map(0, nullptr, &start)))
		return nullptr;
	memcpy(start, &c->head, sizeof c->head);
	dev->CreateRenderTargetView(c->layer, nullptr, c->target());
	dev->CreateDepthStencilView(c->distance, nullptr, c->depth());
	return c;
}

static float from_half(uint16_t h)
{
	const int e = h >> 10 & 31, m = h & 1023;
	const float v = e ? ldexpf(1024.f + m, e - 25) : ldexpf((float)m, -24);
	return h & 0x8000 ? -v : v;
}
struct SeeDifference
{
	UINT64 seen = 0, off = 0;
	float worst = 0;
	bool exact() const { return off * 1000 <= seen; }
};
static SeeDifference compare_proof(const SeeCanvas &c, const uint8_t *back)
{
	SeeDifference r;
	for (UINT y = 0; y < c.height; ++y)
		for (UINT x = 0; x < c.width; ++x)
		{
			const uint16_t *at[kProofParts];
			for (int part = 0; part < kProofParts; ++part)
				at[part] = (const uint16_t *)(back + 512 + part * c.proof_part() + (UINT64)y * c.head.pitch4 + x * 8);
			const float was = 1 - from_half(at[kLayerBefore][3]), is = 1 - from_half(at[kLayerAfter][3]);
			if (!memcmp(at[kLayerBefore], at[kLayerAfter], 8) || was < 0.05f) continue;
			++r.seen;
			float off = 0;
			for (int i = 0; i < 3; ++i)
			{
				const float after = from_half(at[kPictureAfter][i]),
							want = (from_half(at[kPictureBefore][i]) - from_half(at[kLayerBefore][i])) * is / was +
					from_half(at[kLayerAfter][i]);
				off = fmaxf(off, fabsf(after - want) / (fmaxf(fabsf(after), fabsf(want)) + 0.02f));
			}
			if (!(off <= 0.02f)) ++r.off;
			r.worst = fmaxf(r.worst, off);
		}
	return r;
}
static void judge_proof(SeeCanvas &c)
{
	SeePipeline *p = c.asked;
	if (!p || lately(c.askedAt, 300)) return;
	uint8_t *back = nullptr;
	if (FAILED(c.back->Map(0, nullptr, (void **)&back))) return;
	uint32_t &marker = *(uint32_t *)back;
	const bool came = std::exchange(marker, 0) == 1;
	const SeeDifference d = came ? compare_proof(c, back) : SeeDifference();
	c.back->Unmap(0, nullptr);
	if (came) p->proof = !d.seen ? kUnseen : d.exact() ? kExact : kDiffers;
	if (d.seen)
		logf("see-through: drawn twice: %s (%llu pixels, %llu differ, at most %.2f %%)",
			d.exact() ? "the same" : "differs, such things stay as in the game's blur", d.seen, d.off, d.worst * 100);
	if (!d.exact()) g_see.broken = true;
	c.asked = nullptr;
}

static bool loads_typed(ID3D12Device *dev)
{
	D3D12_FEATURE_DATA_D3D12_OPTIONS o = {};
	D3D12_FEATURE_DATA_FORMAT_SUPPORT f = { DXGI_FORMAT_R16G16B16A16_FLOAT };
	return SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o)) &&
		o.TypedUAVLoadAdditionalFormats &&
		SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &f, sizeof f)) &&
		(f.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD);
}
static const char *build_see_steps(
	ID3D12Device *dev, SeeShaders &s, const std::function<ID3DBlob *(Kind, bool, int, const char *)> &compile)
{
	const auto [orig, game, node] = prep_pass();
	if (!orig || !game) return nullptr;
	s.ready = false;
	Past::Pass &first = s.step[0];
	if (!first.ours || first.game != game) first.ours = meter_signature(dev, game, node, first.extra, true);
	if (!first.ours) return "signature";
	for (int i = 0; i < kSeeStepCount; ++i)
	{
		ID3DBlob *code = compile(PREP, false, 0, kSeeSteps[i].entry);
		if (!code) return "no shader";
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		d.pRootSignature = first.ours;
		d.CS = { code->GetBufferPointer(), code->GetBufferSize() };
		d.NodeMask = node;
		ID3D12PipelineState *pso = nullptr;
		const HRESULT hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&pso);
		code->Release();
		if (FAILED(hr)) return "pipeline";
		Past::Pass &p = s.step[i];
		p.ours = first.ours;
		p.extra = first.extra;
		p.game = game;
		p.orig = orig;
		retire(p.twin.exchange(pso));
	}
	for (int t = 0; t < kNumTargets; ++t)
	{
		if (kTargets[t].kind != COMPOSITE) continue;
		D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
		ID3D12PipelineState *was;
		{
			std::lock_guard<std::mutex> lk(g_slotMx);
			was = g_slots[t].orig;
			d = g_slots[t].g;
			d.pRootSignature = g_slots[t].rootSig;
		}
		if (!was || d.RTVFormats[0] != DXGI_FORMAT_R16G16B16A16_FLOAT) continue;
		ID3DBlob *vertex = compile(COMPOSITE, true, 0, nullptr),
				 *pixel = compile(COMPOSITE, false, kSharePart, nullptr);
		ID3D12PipelineState *pso = nullptr;
		HRESULT hr = E_FAIL;
		if (vertex && pixel)
		{
			d.VS = { vertex->GetBufferPointer(), vertex->GetBufferSize() };
			d.PS = { pixel->GetBufferPointer(), pixel->GetBufferSize() };
			hr = dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&pso);
		}
		if (vertex) vertex->Release();
		if (pixel) pixel->Release();
		if (FAILED(hr)) return "last pass";
		s.wholeFor[t] = was;
		retire(s.whole[t].exchange(pso));
	}
	s.ready.store(true, std::memory_order_release);
	return nullptr;
}
static void see_idle()
{
	if (see_around()) return;
	std::lock_guard<std::mutex> lk(g_see.mx);
	for (SeeCanvasRef &c : g_see.canvas) c = nullptr;
	retire(std::exchange(g_seePicture.buffer, nullptr));
	g_seePicture.size = 0;
}
template <class C> static void see_build(ID3D12Device *dev, const MvSettings &set, const std::string &key, C compile)
{
	if (g_see.broken || !see_around()) return;
	const auto fail = [](const char *why) {
		logf("see-through: %s, such things stay as in the game's blur", why);
		g_see.broken = true;
	};
	if (!loads_typed(dev)) return fail("the graphics card can't change the layers");
	SeeShaders &s = g_seeShaders[set.photo];
	if (s.key != key || s.step[0].orig.load() != prep_pass().orig)
	{
		if (const char *why = build_see_steps(dev, s, compile)) return fail(why);
		s.key = key;
	}
	const auto UAV = D3D12_ROOT_PARAMETER_TYPE_UAV;
	if (!build_picture_shader(dev, g_compile,
			{ "see-through", kSeeOverShader, "uint SmallW, SmallH, AtTiles, AtSpread, AtFull, Part;", 10,
				{ root_buffer(UAV, 0), root_buffer(UAV, 1) } },
			g_seeOver))
		return fail("no shader");
	build_see_pipelines(dev);
	const uint64_t own = g_see.wanted[set.photo], size = own ? own : g_see.wanted[!set.photo].load(), full = g_see.full;
	const UINT w = (UINT)(size >> 32), h = (UINT)size;
	const UINT64 room = (((full >> 32) + 63) & ~31ull) * (((uint32_t)full + 63) & ~31ull), picture = g_seePictureWanted;
	const auto fits = [&](const SeeCanvasRef &c) {
		return c && c->width == w && c->height == h && c->head.room == room;
	};
	SeeCanvasRef c = see_canvas(set.photo);
	if (size && full && !fits(c) && (!c || !lately(g_see.caught[set.photo], 1000)))
	{
		c = see_canvas(!set.photo);
		if (!fits(c)) c = make_see_canvas(dev, w, h, room);
		if (!c) return fail("no memory");
		std::lock_guard<std::mutex> lk(g_see.mx);
		g_see.canvas[set.photo] = c;
	}
	if (c) judge_proof(*c);
	if (picture && g_seePicture.size != picture)
	{
		ID3D12Resource *buffer = light_buffer(dev, picture, false);
		if (!buffer) return fail("no memory");
		std::lock_guard<std::mutex> lk(g_see.mx);
		retire(std::exchange(g_seePicture.buffer, buffer));
		g_seePicture.size = picture;
	}
}
