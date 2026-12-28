#include "../src/PhotoBokeh.cpp"
#include <dxgi1_4.h>
static const char *kGame = R"(
RWTexture2D<float> o : register(u0);
[numthreads(16, 16, 1)] void cs(uint3 id : SV_DispatchThreadID) { o[id.xy] = KIND; }
float4 vs(uint id : SV_VertexID) : SV_Position { const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) }; return float4(p[id % 3], 0.5, 1); }
float4 ps() : SV_Target { return KIND; }
)";
static const char *kMod = R"(
RWTexture2D<float> o : register(u0);
#if HISTORY
RWByteAddressBuffer past : register(u5, space77);
#define KEEP past.Store(0, 1);
#else
#define KEEP
#endif
[numthreads(16, 16, 1)] void main_gather(uint3 id : SV_DispatchThreadID) { o[id.xy] = 101 + FIELD; }
[numthreads(16, 16, 1)] void main_fill(uint3 id : SV_DispatchThreadID) { KEEP o[id.xy] = 103 + FIELD; }
[numthreads(16, 16, 1)] void main_prep(uint3 id : SV_DispatchThreadID) { KEEP o[id.xy] = 105; }
float4 main_composite_vs(uint id : SV_VertexID) : SV_Position { const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) }; return float4(p[id % 3], 0.5, 1); }
float4 main_composite() : SV_Target { return 106; }
)";
static void end(int code)
{
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), code);
}
static void must(HRESULT hr, const char *what)
{
	if (FAILED(hr))
	{
		printf("FAIL %s: %08lx\n", what, (unsigned long)hr);
		end(1);
	}
}
static LONG CALLBACK crashed(EXCEPTION_POINTERS *e)
{
	if (e->ExceptionRecord->ExceptionCode != 0xC0000005) return EXCEPTION_CONTINUE_SEARCH;
	HMODULE m = nullptr;
	char p[MAX_PATH] = "?";
	GetModuleHandleExA(6, (LPCSTR)e->ExceptionRecord->ExceptionAddress, &m);
	GetModuleFileNameA(m, p, MAX_PATH);
	printf("FAIL crash: access violation at %s+%llx\n", p,
		(unsigned long long)e->ExceptionRecord->ExceptionAddress - (unsigned long long)m);
	end(1);
	return 0;
}
static void foreign()
{
	puts(
		"FAIL a function of the wrapper was called with an object that is not the wrapper's: this is the crash on start");
	end(1);
}

constexpr uint32_t kMagic = 0x57524150;
struct Proxy
{
	void **vt;
	IUnknown *real;
	uint64_t magic;
};
static std::map<void *, Proxy *> g_proxies;
static std::mutex g_proxyMx;
static void *g_deviceVt[96], *g_listVt[96];
static void check(void *p)
{
	if (((Proxy *)p)->magic != kMagic) foreign();
}
static Proxy *wrap(void *real, void **vt)
{
	std::lock_guard<std::mutex> lk(g_proxyMx);
	Proxy *&p = g_proxies[real];
	if (!p) p = new Proxy{ vt, (IUnknown *)real, kMagic };
	return p;
}
static HRESULT STDMETHODCALLTYPE p_Query(Proxy *p, REFIID riid, void **pp)
{
	check(p);
	const HRESULT hr = p->real->QueryInterface(riid, pp);
	if (SUCCEEDED(hr) && *pp == p->real) *pp = p;
	return hr;
}
static HRESULT STDMETHODCALLTYPE p_List(Proxy *p, UINT node, D3D12_COMMAND_LIST_TYPE type, ID3D12CommandAllocator *a,
	ID3D12PipelineState *s, REFIID riid, void **pp)
{
	check(p);
	const HRESULT hr = ((ID3D12Device *)p->real)->CreateCommandList(node, type, a, s, riid, pp);
	if (SUCCEEDED(hr)) *pp = wrap(*pp, g_listVt);
	return hr;
}
static HRESULT STDMETHODCALLTYPE p_ListDevice(Proxy *p, REFIID riid, void **pp)
{
	check(p);
	const HRESULT hr = ((ID3D12GraphicsCommandList *)p->real)->GetDevice(riid, pp);
	if (SUCCEEDED(hr) && !g_proxies.empty())
		for (auto &[r, q] : g_proxies)
			if (q == *pp || r == *pp)
			{
				*pp = q;
				break;
			}
	return hr;
}
static void tables()
{
	uint8_t *c = (uint8_t *)VirtualAlloc(nullptr, 96 * 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	const uint64_t bad = (uint64_t)&foreign;
	for (int i = 0; i < 96; ++i)
	{
		uint8_t *t = c + i * 48;
		const uint8_t code[] = { 0x81, 0x79, 0x10, 0x50, 0x41, 0x52, 0x57, 0x75, 0x0D, 0x48, 0x8B, 0x49, 0x08, 0x48,
			0x8B, 0x01, 0xFF, 0xA0 };
		memcpy(t, code, sizeof code);
		const uint32_t off = i * 8;
		memcpy(t + 18, &off, 4);
		t[22] = 0x48;
		t[23] = 0xB8;
		memcpy(t + 24, &bad, 8);
		t[32] = 0xFF;
		t[33] = 0xE0;
		g_deviceVt[i] = t;
	}
	uint8_t *l = (uint8_t *)VirtualAlloc(nullptr, 96 * 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	memcpy(l, c, 96 * 48);
	for (int i = 0; i < 96; ++i) g_listVt[i] = l + i * 48;
	g_deviceVt[0] = g_listVt[0] = (void *)p_Query;
	g_deviceVt[12] = (void *)p_List;
	g_listVt[7] = (void *)p_ListDevice;
}
static PFN_D3D12_CREATE_DEVICE o_Create = nullptr;
static bool g_wrapNew = false, g_noDevice = false, g_hide = false;
static HRESULT WINAPI h_Create(IUnknown *a, D3D_FEATURE_LEVEL l, REFIID riid, void **pp)
{
	if (g_noDevice) return E_FAIL;
	const HRESULT hr = o_Create(a, l, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp && g_wrapNew) *pp = wrap(*pp, g_deviceVt);
	return hr;
}
using PFN_Get = HRESULT(STDMETHODCALLTYPE *)(ID3D12DeviceChild *, REFIID, void **);
static std::map<void **, PFN_Get> g_gets;
static HRESULT STDMETHODCALLTYPE h_Get(ID3D12DeviceChild *c, REFIID riid, void **pp)
{
	const HRESULT hr = g_gets[table_of(c)](c, riid, pp);
	if (SUCCEEDED(hr) && g_hide)
	{
		std::lock_guard<std::mutex> lk(g_proxyMx);
		auto it = g_proxies.find(*pp);
		if (it != g_proxies.end()) *pp = it->second;
	}
	return hr;
}
static void hide(IUnknown *u)
{
	ID3D12DeviceChild *c = (ID3D12DeviceChild *)u;
	void **vt = table_of(c);
	if (g_gets.count(vt)) return;
	g_gets[vt] = (PFN_Get)vt[7];
	DWORD was;
	VirtualProtect(vt + 7, 8, PAGE_READWRITE, &was);
	vt[7] = (void *)h_Get;
	VirtualProtect(vt + 7, 8, was, &was);
}

int main(int, char **argv)
{
	const std::string mode = argv[1];
	const bool own = mode != "none", closed = mode == "closed" || mode == "odd",
			   stays = mode == "odd" || mode == "nodevice";
	SetErrorMode(SEM_NOGPFAULTERRORBOX);
	AddVectoredExceptionHandler(1, crashed);
	const std::string dir = "build/wrapped_" + mode;
	CreateDirectoryA(dir.c_str(), nullptr);
	g_dir = g_cetDir = std::wstring(dir.begin(), dir.end()) + L"/";
	{
		FILE *f = fopen((dir + "/PhotoBokeh.hlsl").c_str(), "wb");
		fputs(kMod, f);
		fclose(f);
		f = fopen((dir + "/settings.json").c_str(), "wb");
		fputs("{\"enabled\":true}\n", f);
		fclose(f);
		DeleteFileA((dir + "/status.json").c_str());
	}
	HMODULE dx = LoadLibraryA("dxgi.dll"), dd = LoadLibraryA("d3d12.dll");
	g_compile = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	MH_Initialize();
	tables();
	IDXGIFactory4 *f = nullptr;
	must(((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(dx, "CreateDXGIFactory1"))(
			 __uuidof(IDXGIFactory4), (void **)&f),
		"factory");
	IDXGIAdapter *ad = nullptr;
	must(f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad), "warp");
	auto create = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice");
	auto serialize = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature");
	auto device = [&] {
		ID3D12Device *d = nullptr;
		must(create(ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d), "device");
		return d;
	};
	auto code = [&](int kind, const char *entry, const char *prof) {
		const std::string k = std::to_string(kind);
		const D3D_SHADER_MACRO m[] = { { "KIND", k.c_str() }, { nullptr, nullptr } };
		ID3DBlob *c = nullptr, *e = nullptr;
		if (FAILED(g_compile(kGame, strlen(kGame), "game", m, nullptr, entry, prof, 0, 0, &c, &e)))
		{
			puts((char *)e->GetBufferPointer());
			end(1);
		}
		return c;
	};
	ID3DBlob *cs[6], *vs = code(0, "vs", "vs_5_1"), *ps = code(6, "ps", "ps_5_1");
	static char hash[7][13];
	static const int slot[6] = { 1, 0, 3, 2, 4, 5 };
	auto name = [&](int i, ID3DBlob *b) {
		for (int k = 0; k < 6; ++k) snprintf(hash[i] + 2 * k, 3, "%02x", ((uint8_t *)b->GetBufferPointer())[4 + k]);
		return hash[i];
	};
	for (int i = 0; i < 6; ++i)
	{
		cs[i] = code(i + 1, "cs", "cs_5_1");
		const char *h = name(i, cs[i]);
		if (i < 5)
			kTargets[slot[i]].hashPrefix = h;
		else
			kMeterHash = h;
	}
	{
		const char *h = name(6, ps);
		for (int t = 0; t < kNumTargets; ++t)
			if (kTargets[t].kind == COMPOSITE) kTargets[t].hashPrefix = h;
	}
	auto signature = [&](ID3D12Device *d) {
		D3D12_DESCRIPTOR_RANGE r[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0 },
			{ D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 } };
		D3D12_ROOT_PARAMETER p[3] = {};
		for (int i = 0; i < 2; ++i) p[i].DescriptorTable = { 1, &r[i] };
		p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		p[2].Descriptor.ShaderRegister = 6;
		D3D12_STATIC_SAMPLER_DESC ss = {};
		ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		const D3D12_ROOT_SIGNATURE_DESC rd = { 3, p, 1, &ss, D3D12_ROOT_SIGNATURE_FLAG_NONE };
		ID3DBlob *b = nullptr;
		must(serialize(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, nullptr), "serialize");
		ID3D12RootSignature *s = nullptr;
		must(d->CreateRootSignature(
				 0, b->GetBufferPointer(), b->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&s),
			"signature");
		return s;
	};
	auto compute = [&](int i, ID3D12RootSignature *s) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		d.pRootSignature = s;
		d.CS = { cs[i]->GetBufferPointer(), cs[i]->GetBufferSize() };
		return d;
	};
	auto draw = [&](ID3D12RootSignature *s) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
		g.pRootSignature = s;
		g.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
		g.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
		g.SampleMask = ~0u;
		g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		g.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
		g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		g.NumRenderTargets = 1;
		g.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
		g.SampleDesc.Count = 1;
		return g;
	};
	auto library = [&](ID3D12Device *d, const std::vector<uint8_t> &b) {
		ID3D12Device1 *d1 = nullptr;
		must(d->QueryInterface(__uuidof(ID3D12Device1), (void **)&d1), "device1");
		ID3D12PipelineLibrary *l = nullptr;
		must(d1->CreatePipelineLibrary(b.data(), b.size(), __uuidof(ID3D12PipelineLibrary), (void **)&l), "library");
		return l;
	};
	static const wchar_t *kNames[7] = { L"0", L"1", L"2", L"3", L"4", L"5", L"6" };
	std::vector<uint8_t> stored;
	{
		ID3D12Device *d = device();
		ID3D12RootSignature *s = signature(d);
		ID3D12PipelineLibrary *l = library(d, stored);
		ID3D12PipelineState *p = nullptr;
		for (int i = 0; i < 6; ++i)
		{
			auto c = compute(i, s);
			must(d->CreateComputePipelineState(&c, __uuidof(ID3D12PipelineState), (void **)&p), "game pipeline");
			must(l->StorePipeline(kNames[i], p), "store");
			p->Release();
		}
		auto g = draw(s);
		must(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&p), "game drawing");
		must(l->StorePipeline(kNames[6], p), "store");
		p->Release();
		stored.resize(l->GetSerializedSize());
		must(l->Serialize(stored.data(), stored.size()), "write");
		if (closed)
		{
			ID3D12Fence *fe = nullptr;
			ID3D12CommandAllocator *a = nullptr;
			ID3D12GraphicsCommandList *c = nullptr;
			d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe);
			d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&a);
			d->CreateCommandList(
				0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&c);
			hide(fe);
			hide(a);
			hide(l);
			hide(c);
			g_hide = true;
			c->Close();
			c->Release();
			a->Release();
			fe->Release();
		}
		l->Release();
		s->Release();
		d->Release();
	}
	if (own)
	{
		MH_CreateHook((void *)create, (void *)h_Create, (void **)&o_Create);
		MH_EnableHook((void *)create);
	}
	g_wrapNew = own && mode != "late";
	g_noDevice = mode == "nodevice";
	g_log = stdout;
	g_mvReady = true;
	const bool placed = install_d3d12_hooks();
	g_noDevice = false;
	if (own && !placed && o_Create) MH_EnableHook((void *)create);
	g_wrapNew = own;
	if (mode == "odd") g_hide = false;
	g_worker = std::thread(worker);

	ID3D12Device *d = device();
	ID3D12RootSignature *s = signature(d);
	ID3D12PipelineLibrary *l = library(d, stored);
	ID3D12PipelineState *pso[7] = {};
	for (int i = 0; i < 6; ++i)
	{
		auto c = compute(i, s);
		must(l->LoadComputePipeline(kNames[i], &c, __uuidof(ID3D12PipelineState), (void **)&pso[i]), "load");
	}
	{
		auto g = draw(s);
		must(l->LoadGraphicsPipeline(kNames[6], &g, __uuidof(ID3D12PipelineState), (void **)&pso[6]), "load drawing");
	}
	{
		ID3D12CommandAllocator *a = nullptr;
		ID3D12GraphicsCommandList *c = nullptr;
		must(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&a),
			"first allocator");
		must(d->CreateCommandList(
				 0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&c),
			"first list");
		c->SetPipelineState(pso[0]);
		must(c->Close(), "first close");
		c->Release();
		a->Release();
	}
	auto until = [&](auto done, int ms) {
		for (int i = 0; i < ms / 10 && !done(); ++i) Sleep(10);
		return done();
	};
	if (!stays)
	{
		until([] { return g_complete && g_photoSet && g_meter.twin.load() && g_past.prep.twin.load(); }, 20000);
	}
	else
		Sleep(600);
	int bad = 0;
	auto test = [&](bool ok, const char *what) {
		printf("%s %s\n", ok ? "ok  " : "FAIL", what);
		bad += !ok;
	};

	auto texture = [&](int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES st) {
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC t = {};
		t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		t.Width = w;
		t.Height = h;
		t.DepthOrArraySize = t.MipLevels = 1;
		t.Format = fmt;
		t.SampleDesc.Count = 1;
		t.Flags = fl;
		ID3D12Resource *x = nullptr;
		must(d->CreateCommittedResource(
				 &hp, D3D12_HEAP_FLAG_NONE, &t, st, nullptr, __uuidof(ID3D12Resource), (void **)&x),
			"texture");
		return x;
	};
	auto buffer = [&](UINT64 n, bool up) {
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC t = {};
		t.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		t.Width = n;
		t.Height = t.DepthOrArraySize = t.MipLevels = 1;
		t.SampleDesc.Count = 1;
		t.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource *x = nullptr;
		must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t,
				 up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
				 __uuidof(ID3D12Resource), (void **)&x),
			"buffer");
		return x;
	};
	const auto UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE,
			   RT = D3D12_RESOURCE_STATE_RENDER_TARGET;
	const auto F1 = DXGI_FORMAT_R32_FLOAT, F4 = DXGI_FORMAT_R16G16B16A16_FLOAT;
	ID3D12Resource *out[6],
		*in = texture(16, 16, F1, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST), *grey = buffer(4096, true),
		*rt = texture(1920, 1080, F4, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, RT),
		*back = buffer(256 * 16 * 6 + 15360ull * 1080, false), *cb = buffer(256, true), *ex = buffer(256, true);
	{
		float *m;
		cb->Map(0, nullptr, (void **)&m);
		const float v[6] = { 0.1f, 0.1f, 0.05f, 0.05f, 0, 1 };
		memcpy(m, v, 24);
		ex->Map(0, nullptr, (void **)&m);
		for (int i = 0; i < 7; ++i) m[i] = 1;
		grey->Map(0, nullptr, (void **)&m);
		for (int i = 0; i < 1024; ++i) m[i] = 0.5f;
	}
	ID3D12DescriptorHeap *h = nullptr, *hr = nullptr;
	D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 16,
		D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
	must(d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&h), "heap");
	hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
	must(d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&hr), "heap");
	const UINT step = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	auto at = [&](int i) {
		return D3D12_CPU_DESCRIPTOR_HANDLE{ h->GetCPUDescriptorHandleForHeapStart().ptr + i * step };
	};
	auto gat = [&](int i) {
		return D3D12_GPU_DESCRIPTOR_HANDLE{ h->GetGPUDescriptorHandleForHeapStart().ptr + i * step };
	};
	const D3D12_CPU_DESCRIPTOR_HANDLE rtv = hr->GetCPUDescriptorHandleForHeapStart();
	d->CreateRenderTargetView(rt, nullptr, rtv);
	for (int i = 0; i < 3; ++i) d->CreateShaderResourceView(in, nullptr, at(i));
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
		sv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
		sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		sv.Buffer = { 0, 1, 28, D3D12_BUFFER_SRV_FLAG_NONE };
		d->CreateShaderResourceView(ex, &sv, at(3));
	}
	for (int i = 0; i < 6; ++i)
	{
		out[i] = texture(16, 16, F1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, UA);
		d->CreateUnorderedAccessView(out[i], nullptr, nullptr, at(4 + i));
	}
	ID3D12CommandQueue *q = nullptr;
	D3D12_COMMAND_QUEUE_DESC qd = {};
	must(d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q), "queue");
	ID3D12CommandAllocator *al = nullptr;
	must(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al),
		"allocator");
	ID3D12GraphicsCommandList *cl = nullptr;
	must(d->CreateCommandList(
			 0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl),
		"list");
	must(cl->Close(), "close");
	if (own)
		test(((Proxy *)cl)->magic == kMagic && ((Proxy *)d)->magic == kMagic, "the game works with wrapped objects");
	must(cl->Reset(al, nullptr), "reset");
	{
		D3D12_TEXTURE_COPY_LOCATION x = {}, y = {};
		x.pResource = in;
		x.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		y.pResource = grey;
		y.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		y.PlacedFootprint = { 0, { F1, 16, 16, 1, 256 } };
		cl->CopyTextureRegion(&x, 0, 0, 0, &y, nullptr);
		D3D12_RESOURCE_BARRIER b = {};
		b.Transition = { in, 0, D3D12_RESOURCE_STATE_COPY_DEST,
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE };
		cl->ResourceBarrier(1, &b);
	}
	cl->SetDescriptorHeaps(1, &h);
	const D3D12_VIEWPORT vp = { 0, 0, 1920, 1080, 0, 1 };
	const D3D12_RECT sc = { 0, 0, 1920, 1080 };
	cl->RSSetViewports(1, &vp);
	cl->RSSetScissorRects(1, &sc);
	cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
	cl->SetGraphicsRootSignature(s);
	cl->SetGraphicsRootDescriptorTable(0, gat(0));
	cl->SetGraphicsRootConstantBufferView(2, cb->GetGPUVirtualAddress());
	cl->SetPipelineState(pso[6]);
	cl->DrawInstanced(3, 1, 0, 0);
	cl->SetComputeRootSignature(s);
	cl->SetComputeRootDescriptorTable(0, gat(0));
	cl->SetComputeRootConstantBufferView(2, cb->GetGPUVirtualAddress());
	for (int i = 0; i < 6; ++i)
	{
		cl->SetPipelineState(pso[i]);
		cl->SetComputeRootDescriptorTable(1, gat(4 + i));
		cl->Dispatch(1, 1, 1);
	}
	auto save = [&](ID3D12Resource *t, D3D12_RESOURCE_STATES was, DXGI_FORMAT fmt, UINT w, UINT hh, UINT pitch,
					UINT64 to) {
		D3D12_RESOURCE_BARRIER b = {};
		b.Transition = { t, 0, was, SRC };
		cl->ResourceBarrier(1, &b);
		D3D12_TEXTURE_COPY_LOCATION x = {}, y = {};
		x.pResource = back;
		x.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		x.PlacedFootprint = { to, { fmt, w, hh, 1, pitch } };
		y.pResource = t;
		y.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		cl->CopyTextureRegion(&x, 0, 0, 0, &y, nullptr);
	};
	for (int i = 0; i < 6; ++i) save(out[i], UA, F1, 16, 16, 256, 4096 * i);
	save(rt, RT, F4, 1920, 1080, 15360, 4096 * 6);
	must(cl->Close(), "close");
	ID3D12CommandList *real = own ? (ID3D12CommandList *)((Proxy *)cl)->real : cl;
	q->ExecuteCommandLists(1, &real);
	ID3D12Fence *fe = nullptr;
	must(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe), "fence");
	q->Signal(fe, 1);
	while (fe->GetCompletedValue() < 1) Sleep(1);
	uint8_t *m = nullptr;
	must(back->Map(0, nullptr, (void **)&m), "read");
	float v[7];
	for (int i = 0; i < 6; ++i) v[i] = ((float *)(m + 4096 * i))[69];
	{
		const uint16_t x = ((uint16_t *)(m + 4096 * 6))[4 * 1000];
		v[6] = ldexpf(1 + (x & 1023) / 1024.f, (x >> 10 & 31) - 15);
	}
	printf("picture: %g %g %g %g %g | %g | %g\n", v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
	Sleep(150);
	std::string status;
	if (FILE *t = fopen((dir + "/status.json").c_str(), "rb"))
	{
		char b[600];
		status.assign(b, fread(b, 1, 600, t));
		fclose(t);
	}
	printf("panel: %s", status.c_str());
	const bool vanilla = v[0] == 1 && v[1] == 2 && v[2] == 3 && v[3] == 4 && v[4] == 5 && v[5] == 6 && v[6] == 6,
			   ours = v[0] == 101 && v[1] == 102 && v[2] == 103 && v[3] == 104 && v[4] == 105 &&
		fabsf(v[5] - 0.05315f) < 0.0005f && v[6] == 106;
	if (stays)
	{
		test(vanilla, "the picture is the game's own");
		test(g_blocked && status.find("\"blocked\"") != std::string::npos, "the panel is told why");
	}
	else
	{
		test(ours, "every pass uses the mod's shader");
		test(g_complete && g_photoSet && !g_lightBroken, "live and photo shaders built");
		test(!g_meter.broken && g_meter.said, "exposure is measured from the sharp picture");
		test(!g_past.broken && g_past.prep.twin && g_past.fill.twin, "hair pass built");
		test(!g_blocked, "not blocked");
	}
	g_stop = true;
	SetEvent(g_wake);
	g_worker.join();
	test(d->GetDeviceRemovedReason() == S_OK, "device healthy");
	printf("%s: %s\n", mode.c_str(), bad ? "FAIL" : "ok");
	end(bad ? 1 : 0);
}
