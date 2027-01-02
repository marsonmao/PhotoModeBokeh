#pragma once
#include <windows.h>
static ULONGLONG g_testClock = 1000000;
static ULONGLONG test_clock() { return g_testClock; }
#define GetTickCount64 test_clock
#include "../src/PhotoBokeh.cpp"
#include "card.h"
#include "guard.h"
#include "see_through_scenes.h"
#include <dxgi1_4.h>

static const char *kDrawn = R"(
cbuffer K : register(b0) { float Z; uint Width; uint Once; };
StructuredBuffer<float4> layer : register(t0);
float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, Z, 1); }
float4 vs2(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, Z * 1.0, 1 + 0 * Width); }
float4 at(float4 p) { const float4 l = layer[(uint)p.y * Width + (uint)p.x]; if (!any(l)) discard; return l; }
void ps_distance(float4 p : SV_Position) { at(p); }
struct O { float4 a : SV_Target0, b : SV_Target1, c : SV_Target2; };
O three(float4 v) { O o; o.a = v; o.b = o.c = 0; return o; }
O ps_front(float4 p : SV_Position) { const float4 l = at(p); return three(float4(l.rgb / 2, 1 - sqrt(1 - l.a))); }
O ps_back(float4 p : SV_Position) { const float4 l = at(p); return three(float4(l.rgb / 2 / sqrt(1 - l.a), 1 - sqrt(1 - l.a))); }
RWByteAddressBuffer times : register(u1);
O ps_odd(float4 p : SV_Position) { const float4 l = at(p); uint n; times.InterlockedAdd(0, 1, n); return three(float4(l.rgb * (n % 97) / 50.0, l.a)); }
O ps_drops(float4 p : SV_Position) { return three(0); }
float4 ps_rain(float4 p : SV_Position) : SV_Target { return float4(0.5, 0.5, 0.5, 0.5); }
)";
static const char *kTile =
	"\n[numthreads(16,16,1)] void main_tile(uint3 t : SV_DispatchThreadID) { float2 m = 0; for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) m = max(m, g_tileCoc.Load(int3(max(int2(t.xy) + int2(x, y), 0), 0))); p_coc[t.xy] = m; }\n";

static void must(HRESULT hr, const char *what)
{
	if (SUCCEEDED(hr)) return;
	printf("FAIL  %s: %08lx\n", what, (unsigned long)hr);
	exit(1);
}
static std::string text_of(const char *path)
{
	std::string s;
	FILE *f = fopen(path, "rb");
	char b[8192];
	for (size_t n; f && (n = fread(b, 1, sizeof b, f)) > 0;) s.append(b, n);
	if (f) fclose(f);
	return s;
}
static uint16_t to_half(float v)
{
	if (v < 0) return 0x8000 | to_half(-v);
	if (v < 6.2e-5f) return (uint16_t)lroundf(v * 16777216);
	int e;
	const float m = frexpf(v, &e);
	return (uint16_t)(((e + 14) << 10) + lroundf((m * 2 - 1) * 1024));
}

enum Trouble {
	kNone,
	kRain,
	kRainNearby,
	kSameDepth,
	kUnknownDepth,
	kNoDistance,
	kOtherCount,
	kUnknownTarget,
	kOwnStart,
	kTurns,
	kLostTarget,
	kOddDraw,
	kFilter,
	kNoClothing,
	kLateRain,
	kCloak,
	kTroubles
};

constexpr UINT kEars = 813, kWings = 7188, kRainDrops = 65535;
struct OtherMod
{
	static inline UINT indices = 0;
	static inline int nth = 0, seen = 0, came = 0;
	static inline bool busy = false;
	static inline ID3D12PipelineState *rain = nullptr, *bound = nullptr;
	static inline D3D12_CPU_DESCRIPTOR_HANDLE own = {}, targets[8] = {}, depth = {};
	static inline UINT count = 0;
	static inline bool hasDepth = false;
	static inline PFN_DrawIndexed draw = nullptr;
	static inline decltype(o_SetPSO) pipeline = nullptr;
	static inline decltype(o_SetRts) target = nullptr;

	static void STDMETHODCALLTYPE on_pipeline(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *p)
	{
		if (!busy) bound = p;
		pipeline(cl, p);
	}
	static void STDMETHODCALLTYPE on_target(ID3D12GraphicsCommandList *cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE *h,
		BOOL one, const D3D12_CPU_DESCRIPTOR_HANDLE *z)
	{
		if (!busy)
		{
			count = n;
			for (UINT i = 0; i < n; ++i) targets[i] = h[i];
			hasDepth = z;
			if (z) depth = *z;
		}
		target(cl, n, h, one, z);
	}
	static void STDMETHODCALLTYPE on_draw(ID3D12GraphicsCommandList *cl, UINT n, UINT i, UINT a, INT b, UINT c)
	{
		draw(cl, n, i, a, b, c);
		if (busy || n != indices || ++seen != nth) return;
		busy = true;
		++came;
		cl->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
		cl->OMSetRenderTargets(1, &own, FALSE, nullptr);
		cl->SetPipelineState(rain);
		cl->DrawInstanced(3, 1, 0, 0);
		cl->OMSetRenderTargets(count, count ? targets : nullptr, FALSE, hasDepth ? &depth : nullptr);
		cl->SetPipelineState(bound);
		busy = false;
	}
	static void install()
	{
		draw = std::exchange(o_DrawIndexed, on_draw);
		pipeline = std::exchange(o_SetPSO, on_pipeline);
		target = std::exchange(o_SetRts, on_target);
	}
	static void plan(UINT inside, int at) { indices = inside, nth = at, seen = 0; }
};

class SeeGame
{
  public:
	ID3D12Device *d = nullptr;
	double ms = 0;
	bool still = false;
	Trouble trouble = kNone;

	SeeGame(const char *shader, bool card, bool guarded, int w, int h, int scale)
		: W_(w), H_(h), w_(w / scale), h_(h / scale)
	{
		g_mvReady = true;
		g_compile = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
		source = text_of(shader);
		MH_Initialize();
		if (!install_d3d12_hooks()) puts("FAIL  hooks"), exit(1);
		open_device(card);
		if (guarded) guard::install(d);
		g_device = d;
		g_log = stdout;
		make_signatures();
		make_pictures();
		make_clothing_pipelines();
		OtherMod::install();
		OtherMod::rain = rain;
		OtherMod::own = target(1);
	}

	void set_lens(const MvSettings &s)
	{
		set = s;
		g_mv = s;
		if (!prep[s.photo]) make_blur_pipelines();
		g_photoSet = prep[1];
		g_complete = true;
	}

	Image frame(const View &v, const float *constants, bool read = true)
	{
		g_testClock += 16;
		++frames;
		show(v, constants);
		g_noteArgs = true;
		OtherMod::plan(trouble == kRainNearby ? kRainDrops : kEars,
			trouble == kRain           ? 2
				: trouble == kLateRain ? 6
									   : trouble == kRainNearby);
		lists[0]->EndQuery(clock, D3D12_QUERY_TYPE_TIMESTAMP, 0);
		draw_distance();
		draw_picture();
		blur();
		lists[2]->EndQuery(clock, D3D12_QUERY_TYPE_TIMESTAMP, 1);
		lists[2]->ResolveQueryData(clock, D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, times, 0);
		if (read) copy_out();
		run();
		UINT64 *t, perSecond;
		times->Map(0, nullptr, (void **)&t);
		queue->GetTimestampFrequency(&perSecond);
		ms = (t[1] - t[0]) * 1e3 / perSecond;
		see_build(d, set, shader_key(set), [&](Kind kind, bool vertex, int part, const char *entry) {
			std::string why;
			ID3DBlob *code = compile_variant(source, set, 0, kind, why, vertex, part, false, entry);
			if (!code) puts(why.c_str());
			return code;
		});
		return read ? read_out() : Image();
	}
	bool layered() const { return applied; }
	ID3D12GraphicsCommandList *ready_to_draw(bool onlyDistance)
	{
		const D3D12_CPU_DESCRIPTOR_HANDLE c = target(3), z = depth(1);
		lists[0]->OMSetRenderTargets(!onlyDistance, onlyDistance ? nullptr : &c, FALSE, &z);
		lists[0]->SetPipelineState(onlyDistance ? distance : drops);
		return lists[0];
	}

  private:
	std::string source;
	MvSettings set;
	int W_, H_, w_, h_, frames = 0;
	float holo = 1;
	bool applied = false;
	ID3D12CommandQueue *queue = nullptr;
	ID3D12CommandAllocator *memory[3] = {}, *spare = nullptr;
	ID3D12GraphicsCommandList *lists[3] = {}, *other = nullptr;
	ID3D12Fence *fence = nullptr;
	ID3D12QueryHeap *clock = nullptr;
	ID3D12Resource *times = nullptr;
	UINT64 done = 0;
	ID3D12RootSignature *clothes = nullptr, *game = nullptr;
	ID3D12PipelineState *distance = nullptr, *front = nullptr, *back = nullptr, *odd = nullptr, *rain = nullptr,
						*filter = nullptr, *cloak = nullptr, *drops = nullptr, *tile = nullptr, *gather[2][2] = {},
						*fill[2][2] = {}, *prep[2] = {}, *composite[2] = {};
	ID3D12Resource *small_ = nullptr, *extra = nullptr, *solid = nullptr, *own = nullptr, *full = nullptr,
				   *out = nullptr, *nearP = nullptr, *farP = nullptr, *coc = nullptr, *tiles = nullptr, *real = nullptr,
				   *imag = nullptr, *farB = nullptr, *nearB = nullptr, *up = nullptr, *kept = nullptr, *down = nullptr,
				   *layer = nullptr, *cb = nullptr, *camera = nullptr, *indices = nullptr, *counter = nullptr;
	ID3D12DescriptorHeap *rtv = nullptr, *dsv = nullptr, *views = nullptr;
	static constexpr auto SRV =
		D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	static constexpr auto F4 = DXGI_FORMAT_R16G16B16A16_FLOAT;
	UINT64 smallAt, solidAt, fullAt, layerAt;
	const View *shown_ = nullptr;
	UINT fullPitch, smallPitch, solidPitch;

	void open_device(bool card);
	void make_signatures();
	void make_pictures();
	void make_clothing_pipelines();
	void make_blur_pipelines();
	void upload(const View &v, const float *constants);
	void show(const View &v, const float *constants);
	void draw_distance();
	void draw_picture();
	void blur();
	void copy_out();
	void run();
	Image read_out();

	static D3D12_CPU_DESCRIPTOR_HANDLE cpu(
		ID3D12DescriptorHeap *h, UINT i, D3D12_DESCRIPTOR_HEAP_TYPE t, ID3D12Device *d)
	{
		return { h->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T)i * d->GetDescriptorHandleIncrementSize(t) };
	}
	D3D12_CPU_DESCRIPTOR_HANDLE target(UINT i) const { return cpu(rtv, i, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, d); }
	D3D12_CPU_DESCRIPTOR_HANDLE depth(UINT i) const { return cpu(dsv, i, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, d); }
	D3D12_CPU_DESCRIPTOR_HANDLE view(UINT i) const { return cpu(views, i, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, d); }
	ID3DBlob *code(const std::string &s, const char *entry, const char *profile)
	{
		ID3DBlob *b = nullptr, *e = nullptr;
		if (FAILED(g_compile(s.data(), s.size(), "t", nullptr, nullptr, entry, profile, 0, 0, &b, &e)))
			puts((char *)e->GetBufferPointer()), exit(1);
		return b;
	}
	ID3D12Resource *texture(int w, int h, DXGI_FORMAT f, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state)
	{
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC t = {};
		t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		t.Width = w;
		t.Height = h;
		t.DepthOrArraySize = t.MipLevels = 1;
		t.Format = f;
		t.SampleDesc.Count = 1;
		t.Flags = flags;
		ID3D12Resource *r = nullptr;
		must(d->CreateCommittedResource(
				 &hp, D3D12_HEAP_FLAG_NONE, &t, state, nullptr, __uuidof(ID3D12Resource), (void **)&r),
			"texture");
		return r;
	}
	static void turn(ID3D12GraphicsCommandList *cl, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b)
	{
		D3D12_RESOURCE_BARRIER t = {};
		t.Transition = { r, 0, a, b };
		cl->ResourceBarrier(1, &t);
	}
	static void copy(ID3D12GraphicsCommandList *cl, ID3D12Resource *tex, ID3D12Resource *buf, UINT64 at, UINT pitch,
		DXGI_FORMAT f, bool out_)
	{
		D3D12_TEXTURE_COPY_LOCATION t = {}, b = {};
		const D3D12_RESOURCE_DESC q = tex->GetDesc();
		t.pResource = tex;
		t.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		b.pResource = buf;
		b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		b.PlacedFootprint = { at, { f, (UINT)q.Width, q.Height, 1, pitch } };
		cl->CopyTextureRegion(out_ ? &b : &t, 0, 0, 0, out_ ? &t : &b, nullptr);
	}
	void area(ID3D12GraphicsCommandList *cl, int w, int h)
	{
		const D3D12_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0, 1 };
		const D3D12_RECT sc = { 0, 0, w, h };
		cl->RSSetViewports(1, &vp);
		cl->RSSetScissorRects(1, &sc);
		cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}
	void dress(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso, float z);
	void piece(ID3D12GraphicsCommandList *cl, UINT n) { cl->DrawIndexedInstanced(n, 1, 0, 0, 0); }
};

inline void SeeGame::open_device(bool card)
{
	HMODULE dd = GetModuleHandleA("d3d12.dll");
	IDXGIFactory4 *f = nullptr;
	((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(LoadLibraryA("dxgi.dll"), "CreateDXGIFactory1"))(
		__uuidof(IDXGIFactory4), (void **)&f);
	IDXGIAdapter *ad = nullptr;
	ID3D12Debug *dbg = nullptr;
	if (card)
		need_free_card(), f->EnumAdapters(0, &ad);
	else
	{
		f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
		auto get = (PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(dd, "D3D12GetDebugInterface");
		if (SUCCEEDED(get(__uuidof(ID3D12Debug), (void **)&dbg)) && dbg) dbg->EnableDebugLayer();
	}
	must(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(
			 ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d),
		"device");
	D3D12_COMMAND_QUEUE_DESC qd = {};
	d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&queue);
	d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fence);
	const D3D12_QUERY_HEAP_DESC ticks = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0 };
	d->CreateQueryHeap(&ticks, __uuidof(ID3D12QueryHeap), (void **)&clock);
	times = read_back_buffer(d, 16);
	const auto DIRECT = D3D12_COMMAND_LIST_TYPE_DIRECT;
	for (int i = 0; i < 4; ++i)
	{
		ID3D12CommandAllocator *&a = i < 3 ? memory[i] : spare;
		ID3D12GraphicsCommandList *&l = i < 3 ? lists[i] : other;
		d->CreateCommandAllocator(DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&a);
		d->CreateCommandList(0, DIRECT, a, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&l);
	}
}

inline void SeeGame::make_signatures()
{
	auto make = [&](const D3D12_ROOT_SIGNATURE_DESC &r) {
		ID3DBlob *b = nullptr;
		must(((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(GetModuleHandleA("d3d12.dll"),
				 "D3D12SerializeRootSignature"))(&r, D3D_ROOT_SIGNATURE_VERSION_1, &b, nullptr),
			"signature");
		ID3D12RootSignature *s = nullptr;
		must(d->CreateRootSignature(
				 0, b->GetBufferPointer(), b->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&s),
			"signature");
		return s;
	};
	D3D12_ROOT_PARAMETER c[3] = {};
	c[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	c[0].Constants.Num32BitValues = 3;
	c[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	c[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	c[2].Descriptor.ShaderRegister = 1;
	clothes = make({ 3, c, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT });
	const D3D12_DESCRIPTOR_RANGE r[3] = { { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 6, 0, 0 },
		{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 1 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 3, 0, 0, 5 } };
	D3D12_ROOT_PARAMETER p[2] = {};
	p[0].DescriptorTable = { 3, r };
	p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	p[1].Descriptor.ShaderRegister = 12;
	D3D12_STATIC_SAMPLER_DESC ss[3] = {};
	for (int i = 0; i < 3; ++i)
	{
		ss[i].Filter = i ? D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_POINT;
		ss[i].AddressU = ss[i].AddressV = ss[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		ss[i].MaxLOD = 100;
		ss[i].ShaderRegister = i == 2 ? 11 : i;
	}
	game = make({ 2, p, 3, ss, D3D12_ROOT_SIGNATURE_FLAG_NONE });
}

inline void SeeGame::make_pictures()
{
	const auto RT = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, DS = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,
			   UA = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	small_ = texture(w_, h_, F4, RT, TARGET);
	extra = texture(w_, h_, F4, RT, TARGET);
	solid = texture(w_, h_, DXGI_FORMAT_R32_TYPELESS, DS, SRV);
	own = texture(w_, h_, DXGI_FORMAT_R32_TYPELESS, DS, DEPTH_WRITE);
	full = texture(W_, H_, F4, D3D12_RESOURCE_FLAG_NONE, SRV);
	out = texture(W_, H_, F4, RT, TARGET);
	for (ID3D12Resource **t : { &nearP, &farP, &real, &imag, &farB, &nearB })
		*t = texture(W_ / 2, H_ / 2, F4, UA, ACCESS);
	coc = texture(W_ / 2, H_ / 2, DXGI_FORMAT_R16G16_FLOAT, UA, ACCESS);
	tiles = texture(W_ / 2, H_ / 2, DXGI_FORMAT_R16G16_FLOAT, UA, ACCESS);
	const auto heap = [&](D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, bool seen) {
		const D3D12_DESCRIPTOR_HEAP_DESC q = { t, n,
			seen ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
		ID3D12DescriptorHeap *r = nullptr;
		d->CreateDescriptorHeap(&q, __uuidof(ID3D12DescriptorHeap), (void **)&r);
		return r;
	};
	rtv = heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4, false);
	dsv = heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 3, false);
	views = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, true);
	d->CreateRenderTargetView(small_, nullptr, target(0));
	d->CreateRenderTargetView(extra, nullptr, target(1));
	d->CreateRenderTargetView(extra, nullptr, target(2));
	d->CreateRenderTargetView(out, nullptr, target(3));
	D3D12_DEPTH_STENCIL_VIEW_DESC z = {};
	z.Format = DXGI_FORMAT_D32_FLOAT;
	z.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	d->CreateDepthStencilView(solid, &z, depth(0));
	d->CreateDepthStencilView(own, &z, depth(1));
	o_CreateDsv(d, own, &z, depth(2));
	fullPitch = (W_ * 8 + 255) & ~255;
	smallPitch = (w_ * 8 + 255) & ~255;
	solidPitch = (w_ * 4 + 255) & ~255;
	fullAt = 0;
	smallAt = ((UINT64)fullPitch * H_ + 511) & ~511ull;
	solidAt = (smallAt + (UINT64)smallPitch * h_ + 511) & ~511ull;
	layerAt = (solidAt + (UINT64)solidPitch * h_ + 511) & ~511ull;
	up = light_buffer(d, layerAt + (UINT64)w_ * h_ * 16, true);
	kept = light_buffer(d, layerAt, false);
	down = read_back_buffer(d, (UINT64)fullPitch * H_);
	layer = light_buffer(d, (UINT64)w_ * h_ * 16, false);
	cb = light_buffer(d, 512, true);
	camera = light_buffer(d, 2560, true);
	indices = light_buffer(d, 4 * 65536, true);
	counter = light_buffer(d, 256, false);
	float *m;
	camera->Map(0, nullptr, (void **)&m);
	memset(m, 0, 2560);
	m[100] = m[104] = 1;
	uint32_t *n;
	indices->Map(0, nullptr, (void **)&n);
	memset(n, 0, 4 * 65536);
	n[1] = 1;
	n[2] = 2;
}

inline void SeeGame::make_clothing_pipelines()
{
	const std::string s = kDrawn;
	auto make = [&](const char *ps, int targets, bool writes, D3D12_BLEND to, const char *vs = "vs") {
		ID3DBlob *v = code(s, vs, "vs_5_1"), *p = code(s, ps, "ps_5_1");
		D3D12_GRAPHICS_PIPELINE_STATE_DESC g;
		default_graphics_desc(g);
		g.pRootSignature = clothes;
		g.VS = { v->GetBufferPointer(), v->GetBufferSize() };
		g.PS = { p->GetBufferPointer(), p->GetBufferSize() };
		g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		g.NumRenderTargets = targets;
		for (int i = 0; i < targets; ++i) g.RTVFormats[i] = F4;
		g.DSVFormat = DXGI_FORMAT_D32_FLOAT;
		g.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
		g.DepthStencilState.DepthWriteMask = writes ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
		if (targets)
		{
			auto &b = g.BlendState.RenderTarget[0];
			b.BlendEnable = TRUE;
			b.SrcBlendAlpha = b.SrcBlend = D3D12_BLEND_ONE;
			b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
			b.DestBlend = to;
		}
		ID3D12PipelineState *r = nullptr;
		must(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&r), ps);
		return r;
	};
	const auto OVER = D3D12_BLEND_INV_SRC_ALPHA;
	distance = make("ps_distance", 0, true, OVER);
	front = make("ps_front", 3, false, OVER);
	back = make("ps_back", 3, false, OVER);
	odd = make("ps_odd", 3, false, OVER);
	rain = make("ps_rain", 1, false, OVER, "vs2");
	drops = make("ps_drops", 3, false, OVER, "vs2");
	cloak = make("ps_front", 3, true, OVER);
	filter = make("ps_front", 3, false, D3D12_BLEND_SRC_COLOR);
}

inline void SeeGame::make_blur_pipelines()
{
	const int photo = set.photo;
	std::string why;
	auto made = [&](Kind kind, int field, int part, bool vertex = false) {
		ID3DBlob *c = compile_variant(source, set, field, kind, why, vertex, part);
		if (!c) puts(why.c_str()), exit(1);
		return c;
	};
	auto compute = [&](ID3DBlob *c) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC q = {};
		q.pRootSignature = game;
		q.CS = { c->GetBufferPointer(), c->GetBufferSize() };
		ID3D12PipelineState *r = nullptr;
		must(d->CreateComputePipelineState(&q, __uuidof(ID3D12PipelineState), (void **)&r), "blur pipeline");
		return r;
	};
	if (!tile) tile = compute(code(source + kTile, "main_tile", "cs_5_1"));
	for (int f = 0; f < 2; ++f)
	{
		gather[photo][f] = compute(made(GATHER, f, 0));
		fill[photo][f] = compute(made(FILL, f, 0));
	}
	ID3DBlob *first = made(PREP, 0, 0), *v = made(COMPOSITE, 0, 0, true);
	prep[photo] = compute(first);
	Slot &p = g_slots[4], &c = g_slots[5];
	if (!p.orig) p.orig = compute(first);
	p.rootSig = game;
	p.twin[photo] = prep[photo];
	default_graphics_desc(c.g);
	c.g.pRootSignature = c.rootSig = game;
	c.g.VS = { v->GetBufferPointer(), v->GetBufferSize() };
	c.g.NumRenderTargets = 1;
	c.g.RTVFormats[0] = F4;
	c.g.DepthStencilState = {};
	c.g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	auto pixel = [&](int part) {
		ID3DBlob *q = made(COMPOSITE, 0, part);
		c.g.PS = { q->GetBufferPointer(), q->GetBufferSize() };
		ID3D12PipelineState *r = nullptr;
		must(d->CreateGraphicsPipelineState(&c.g, __uuidof(ID3D12PipelineState), (void **)&r), "composite");
		return r;
	};
	if (!c.orig) c.orig = pixel(0);
	c.twin[photo] = composite[photo] = pixel(0);
	if (photo)
		for (int i = 0; i < 4; ++i) c.part[i] = pixel(i + 1);
	c.graphics = true;
}

inline void SeeGame::show(const View &v, const float *constants)
{
	if (!still || shown_ != &v) upload(v, constants);
	shown_ = &v;
}
inline void SeeGame::upload(const View &v, const float *constants)
{
	uint8_t *m;
	up->Map(0, nullptr, (void **)&m);
	auto four = [&](UINT64 at, UINT pitch, const Image &i, int w, int h) {
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w * 4; ++x)
				((uint16_t *)(m + at + (UINT64)y * pitch))[x] = to_half(i[(size_t)y * w * 4 + x]);
	};
	four(fullAt, fullPitch, v.full, W_, H_);
	four(smallAt, smallPitch, v.small, w_, h_);
	for (int y = 0; y < h_; ++y) memcpy(m + solidAt + (UINT64)y * solidPitch, &v.solid[(size_t)y * w_], w_ * 4);
	memcpy(m + layerAt, v.layer.data(), (size_t)w_ * h_ * 16);
	ID3D12GraphicsCommandList *cl = lists[0];
	for (ID3D12Resource *b : { kept, layer }) turn(cl, b, COMMON, COPY_TO);
	cl->CopyBufferRegion(kept, 0, up, 0, layerAt);
	cl->CopyBufferRegion(layer, 0, up, layerAt, (UINT64)w_ * h_ * 16);
	for (ID3D12Resource *b : { kept, layer }) turn(cl, b, COPY_TO, COMMON);
	float *c;
	cb->Map(0, nullptr, (void **)&c);
	memcpy(c, constants, 128);
	holo = v.holo;
}

inline void SeeGame::dress(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso, float z)
{
	const uint32_t c[3] = { std::bit_cast<uint32_t>(z), (uint32_t)w_, 0 };
	const D3D12_INDEX_BUFFER_VIEW ib = { indices->GetGPUVirtualAddress(), 4 * 65536, DXGI_FORMAT_R32_UINT };
	area(cl, w_, h_);
	cl->IASetIndexBuffer(&ib);
	cl->SetGraphicsRootSignature(clothes);
	cl->SetGraphicsRoot32BitConstants(0, 3, c, 0);
	cl->SetGraphicsRootShaderResourceView(1, layer->GetGPUVirtualAddress());
	cl->SetGraphicsRootUnorderedAccessView(2, counter->GetGPUVirtualAddress());
	if (pso) cl->SetPipelineState(pso);
}

inline void SeeGame::draw_distance()
{
	ID3D12GraphicsCommandList *cl = lists[0];
	if (trouble == kNoClothing || trouble == kNoDistance) return;
	if (trouble == kSameDepth) turn(cl, solid, SRV, DEPTH_WRITE);
	const D3D12_CPU_DESCRIPTOR_HANDLE z = depth(trouble == kSameDepth ? 0 : trouble == kUnknownDepth ? 2 : 1);
	cl->ClearDepthStencilView(z, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);
	cl->OMSetRenderTargets(0, nullptr, FALSE, &z);
	dress(cl, distance, 1 / holo);
	piece(cl, kWings);
	piece(cl, trouble == kOtherCount ? kEars + 3 : kEars);
	if (trouble == kSameDepth) turn(cl, solid, DEPTH_WRITE, SRV);
}

inline void SeeGame::draw_picture()
{
	ID3D12GraphicsCommandList *cl = lists[1];
	turn(cl, kept, COMMON, COPY_FROM);
	turn(cl, small_, TARGET, COPY_TO);
	copy(cl, small_, kept, smallAt, smallPitch, F4, false);
	turn(cl, small_, COPY_TO, TARGET);
	turn(cl, solid, SRV, COPY_TO);
	copy(cl, solid, kept, solidAt, solidPitch, DXGI_FORMAT_R32_TYPELESS, false);
	turn(cl, solid, COPY_TO, DEPTH_WRITE);
	turn(cl, full, SRV, COPY_TO);
	copy(cl, full, kept, fullAt, fullPitch, F4, false);
	turn(cl, full, COPY_TO, SRV);
	turn(cl, kept, COPY_FROM, COMMON);
	D3D12_CPU_DESCRIPTOR_HANDLE to[3] = { target(0), target(1), target(2) };
	const D3D12_CPU_DESCRIPTOR_HANDLE z = depth(0);
	if (trouble == kUnknownTarget)
	{
		std::lock_guard<std::mutex> lk(g_rtvMx);
		g_rtvs.erase(to[0].ptr);
	}
	cl->OMSetRenderTargets(3, to, FALSE, &z);
	if (trouble != kNoClothing)
	{
		ID3D12PipelineState *same = trouble == kOddDraw ? odd
			: trouble == kFilter                        ? filter
			: trouble == kCloak                         ? cloak
														: nullptr;
		dress(cl, trouble == kOwnStart ? nullptr : same ? same : back, 1 / holo);
		piece(cl, kEars);
		if (trouble == kRainNearby)
		{
			cl->SetPipelineState(drops);
			piece(cl, kRainDrops);
		}
		cl->SetPipelineState(same ? same : front);
		if (trouble == kTurns || trouble == kLostTarget)
		{
			other->SetPipelineState(distance);
			if (trouble == kLostTarget) other->OMSetRenderTargets(0, nullptr, FALSE, &z);
		}
		piece(cl, kEars);
	}
	if (trouble == kUnknownTarget)
	{
		std::lock_guard<std::mutex> lk(g_rtvMx);
		g_rtvs[to[0].ptr] = { small_, 0, DXGI_FORMAT_UNKNOWN };
	}
	turn(cl, small_, TARGET, SRV);
	turn(cl, small_, SRV, TARGET);
	turn(cl, solid, DEPTH_WRITE, SRV);
}

inline void SeeGame::blur()
{
	ID3D12GraphicsCommandList *cl = lists[2];
	const int photo = photo_shaders_in_use();
	const UINT step = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	const D3D12_CONSTANT_BUFFER_VIEW_DESC cv = { cb->GetGPUVirtualAddress(), 512 };
	struct Pass
	{
		ID3D12PipelineState *pso;
		std::vector<ID3D12Resource *> in, to;
	};
	const Pass passes[] = { { g_slots[4].orig, { solid, full }, { nearP, farP, coc } },
		{ tile, { coc, coc }, { nullptr, nullptr, tiles } }, { gather[photo][1], { farP, tiles }, { real, imag } },
		{ fill[photo][1], { real, imag, tiles }, { farB } }, { gather[photo][0], { nearP, tiles }, { real, imag } },
		{ fill[photo][0], { real, imag, tiles }, { nearB } }, { g_slots[5].orig, { nearB, farB, full, solid }, {} } };
	cl->SetDescriptorHeaps(1, &views);
	cl->SetComputeRootSignature(game);
	UINT at = 0;
	auto format_of = [&](ID3D12Resource *r) { return r == solid ? DXGI_FORMAT_R32_FLOAT : r->GetDesc().Format; };
	for (const Pass &p : passes)
	{
		for (ID3D12Resource *r : std::set<ID3D12Resource *>(p.in.begin(), p.in.end()))
			if (r != solid && r != full) turn(cl, r, ACCESS, SRV);
		d->CreateConstantBufferView(&cv, view(at));
		for (UINT i = 0; i < 4; ++i)
		{
			ID3D12Resource *r = p.in[std::min<size_t>(i, p.in.size() - 1)];
			D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
			sv.Format = format_of(r);
			sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
			sv.Texture2D.MipLevels = 1;
			d->CreateShaderResourceView(r, &sv, view(at + 1 + i));
		}
		for (UINT i = 0; i < 3; ++i)
		{
			D3D12_UNORDERED_ACCESS_VIEW_DESC uv = {};
			uv.Format = F4;
			uv.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
			ID3D12Resource *r = i < p.to.size() ? p.to[i] : nullptr;
			if (r) uv.Format = r->GetDesc().Format;
			d->CreateUnorderedAccessView(r, nullptr, &uv, view(at + 5 + i));
		}
		const D3D12_GPU_DESCRIPTOR_HANDLE table = { views->GetGPUDescriptorHandleForHeapStart().ptr + at * step };
		if (p.to.empty())
		{
			const D3D12_CPU_DESCRIPTOR_HANDLE t = target(3);
			cl->OMSetRenderTargets(1, &t, FALSE, nullptr);
			area(cl, W_, H_);
			cl->SetGraphicsRootSignature(game);
			cl->SetPipelineState(p.pso);
			cl->SetGraphicsRootDescriptorTable(0, table);
			cl->SetGraphicsRootConstantBufferView(1, camera->GetGPUVirtualAddress());
			cl->DrawInstanced(3, 1, 0, 0);
			applied = tl_seeApart.done;
		}
		else
		{
			cl->SetPipelineState(p.pso);
			cl->SetComputeRootDescriptorTable(0, table);
			cl->SetComputeRootConstantBufferView(1, camera->GetGPUVirtualAddress());
			cl->Dispatch((W_ / 2 + 15) / 16, (H_ / 2 + 15) / 16, 1);
			D3D12_RESOURCE_BARRIER b = {};
			b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
			cl->ResourceBarrier(1, &b);
		}
		for (ID3D12Resource *r : std::set<ID3D12Resource *>(p.in.begin(), p.in.end()))
			if (r != solid && r != full) turn(cl, r, SRV, ACCESS);
		at += 8;
	}
}

inline void SeeGame::copy_out()
{
	ID3D12GraphicsCommandList *cl = lists[2];
	turn(cl, out, TARGET, COPY_FROM);
	copy(cl, out, down, 0, fullPitch, F4, true);
	turn(cl, out, COPY_FROM, TARGET);
}
inline void SeeGame::run()
{
	ID3D12CommandList *all[4] = { lists[0], lists[1], lists[2], other };
	for (auto *l : all) must(((ID3D12GraphicsCommandList *)l)->Close(), "list");
	queue->ExecuteCommandLists(4, all);
	queue->Signal(fence, ++done);
	while (fence->GetCompletedValue() < done) Sleep(0);
	must(d->GetDeviceRemovedReason(), "device lost");
	for (int i = 0; i < 3; ++i)
	{
		memory[i]->Reset();
		lists[i]->Reset(memory[i], i == 1 && trouble == kOwnStart ? back : nullptr);
	}
	spare->Reset();
	other->Reset(spare, nullptr);
}
inline Image SeeGame::read_out()
{
	Image i((size_t)W_ * H_ * 4);
	uint8_t *m;
	down->Map(0, nullptr, (void **)&m);
	for (int y = 0; y < H_; ++y)
		for (int x = 0; x < W_ * 4; ++x)
			i[(size_t)y * W_ * 4 + x] = from_half(((uint16_t *)(m + (UINT64)y * fullPitch))[x]);
	down->Unmap(0, nullptr);
	return i;
}
