#include "../src/PhotoBokeh.cpp"
#include <dxgi1_4.h>
static std::atomic<int> g_slow{ 0 };
static ID3D12PipelineState *g_liveWas, *g_photoWas;
static PFN_Compile g_fast;
static HRESULT WINAPI slow_compile(LPCVOID a, SIZE_T b, LPCSTR c, const D3D_SHADER_MACRO *d, ID3DInclude *e, LPCSTR f,
	LPCSTR g, UINT h, UINT i, ID3DBlob **j, ID3DBlob **k)
{
	while (g_slow == 1 || (g_slow == 2 && g_slots[0].twin[0] != g_liveWas)) Sleep(5);
	return g_fast(a, b, c, d, e, f, g, h, i, j, k);
}
static int g_quality = 128;
static bool g_open = true;
static void write_settings(float strength, bool on = true)
{
	FILE *f = _wfopen((g_cetDir + L"settings.json").c_str(), L"wb");
	fprintf(f,
		"{\"strength\":%.3f,\"max_radius\":80,\"quality\":%d,\"highlights\":2.5,\"photo_mode\":%s,\"enabled\":%s}",
		strength, g_quality, g_open ? "true" : "false", on ? "true" : "false");
	fclose(f);
}
static std::string status()
{
	FILE *f = _wfopen((g_cetDir + L"status.json").c_str(), L"rb");
	if (!f) return "";
	char b[600];
	b[fread(b, 1, 599, f)] = 0;
	fclose(f);
	const char *p = strstr(b, "\"state\":\"");
	return p ? std::string(p + 9, strcspn(p + 9, "\"")) : "";
}
static double now_ms()
{
	LARGE_INTEGER c, q;
	QueryPerformanceCounter(&c);
	QueryPerformanceFrequency(&q);
	return 1000.0 * c.QuadPart / q.QuadPart;
}
static double ms(ULONGLONG t) { return (double)(GetTickCount64() - t); }
static bool until(bool (*f)(), int limit)
{
	const ULONGLONG t = GetTickCount64();
	while (!f() && GetTickCount64() - t < (ULONGLONG)limit) Sleep(2);
	return f();
}
static std::atomic<int> g_compiles{ 0 };
static PFN_Compile g_real;
static HRESULT WINAPI counted_compile(LPCVOID a, SIZE_T b, LPCSTR c, const D3D_SHADER_MACRO *d, ID3DInclude *e,
	LPCSTR f, LPCSTR g, UINT h, UINT i, ID3DBlob **j, ID3DBlob **k)
{
	++g_compiles;
	return g_real(a, b, c, d, e, f, g, h, i, j, k);
}
static void STDMETHODCALLTYPE no_pipeline(ID3D12GraphicsCommandList *, ID3D12PipelineState *) {}
int main(int, char **argv)
{
	g_log = stdout;
	g_mvReady = true;
	wchar_t p[MAX_PATH];
	GetFullPathNameW(L"build\\wait\\", MAX_PATH, p, nullptr);
	CreateDirectoryW(p, nullptr);
	g_cetDir = g_dir = p;
	(void)argv;
	CopyFileW(L"build\\PhotoBokeh.hlsl", (g_dir + L"PhotoBokeh.hlsl").c_str(), FALSE);
	HMODULE dd = LoadLibraryA("d3d12.dll"), dx = LoadLibraryA("dxgi.dll");
	g_compile = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	IDXGIFactory4 *f = nullptr;
	((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(dx, "CreateDXGIFactory1"))(
		__uuidof(IDXGIFactory4), (void **)&f);
	IDXGIAdapter *ad = nullptr;
	f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
	ID3D12Device *d = nullptr;
	if (FAILED(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(
			ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d)))
	{
		puts("no software renderer");
		return 1;
	}
	memcpy(g_deviceFns, table_of(d), sizeof g_deviceFns);
	D3D12_DESCRIPTOR_RANGE r[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0, 0, 0 },
		{ D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 8, 0, 0, 0 } };
	D3D12_ROOT_PARAMETER a[4] = {};
	for (int i = 0; i < 2; ++i) a[i].DescriptorTable = { 1, &r[i] };
	a[2].ParameterType = a[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	a[2].Descriptor.ShaderRegister = 6;
	a[3].Descriptor.ShaderRegister = 12;
	D3D12_STATIC_SAMPLER_DESC ss[3] = {};
	for (int i = 0; i < 3; ++i)
	{
		ss[i].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		ss[i].AddressU = ss[i].AddressV = ss[i].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		ss[i].ShaderRegister = i == 2 ? 11 : i;
	}
	D3D12_ROOT_SIGNATURE_DESC rd = { 4, a, 3, ss, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	ID3DBlob *sb = nullptr, *e = nullptr;
	((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(
		&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sb, nullptr);
	ID3D12RootSignature *sig = nullptr;
	d->CreateRootSignature(
		0, sb->GetBufferPointer(), sb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&sig);
	const char *cs = "[numthreads(1,1,1)] void main() {}";
	ID3DBlob *c = nullptr;
	g_compile(cs, strlen(cs), "x", nullptr, nullptr, "main", "cs_5_1", 0, 0, &c, &e);
	D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {};
	cd.pRootSignature = sig;
	cd.CS = { c->GetBufferPointer(), c->GetBufferSize() };
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
	default_graphics_desc(g);
	g.pRootSignature = sig;
	g.DepthStencilState = {};
	g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	g.NumRenderTargets = 1;
	for (int t = 0; t < 7; ++t)
	{
		ID3D12PipelineState *o = nullptr;
		d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&o);
		if (kTargets[t].kind != COMPOSITE)
			register_pipeline(t, d, o, sig, 0, "test");
		else
		{
			g.RTVFormats[0] = t == 5 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R11G11B10_FLOAT;
			register_graphics(t, d, o, g, "test");
		}
	}
	int bad = 0;
	auto test = [&](bool ok, const char *n) {
		printf("%s %s\n", ok ? "ok  " : "FAIL", n);
		bad += !ok;
	};
	write_settings(4);
	g_real = g_compile;
	g_compile = counted_compile;
	g_worker = std::thread(worker);
	Sleep(1000);
	test(!g_compiles && status() == "waiting", "no shader of ours is built while the game prepares its own");
	o_SetPSO = no_pipeline;
	h_SetPSO(nullptr, nullptr);
	test(until([] { return g_compiles > 0; }, 1000), "the game draws: the build starts");
	test(until([] { return g_photoSet.load() && g_canPhoto; }, 30000), "both sets built");
	auto strength = [] {
		std::lock_guard<std::mutex> lk(g_mvMx);
		return g_mv.strength;
	};
	auto shader_look = [](int photo) {
		std::lock_guard<std::mutex> lk(g_mvMx);
		return g_mv.look[photo][LOOK_STRENGTH];
	};
	auto wait_look = [&](float v) {
		const double t0 = now_ms();
		while (shader_look(0) != v && now_ms() - t0 < 3000) Sleep(0);
		return now_ms() - t0;
	};
	ID3D12PipelineState *tw0 = g_slots[0].twin[0], *tw1 = g_slots[0].twin[1];
	double worst = 0, sumT = 0;
	for (int i = 0; i < 40; ++i)
	{
		const float v = 1 + 0.125f * (i % 30);
		write_settings(v);
		const double l = wait_look(v);
		worst = l > worst ? l : worst;
		sumT += l;
		Sleep(i % 7);
	}
	test(worst < 100 && g_slots[0].twin[0] == tw0 && g_slots[0].twin[1] == tw1 && g_photoSet && g_complete,
		"a new look is with the shader at once, nothing is rebuilt");
	test(shader_look(1) == 0.5f * shader_look(0), "and photos get it too");
	printf("     change to shader: %.0f ms on average, %.0f ms at worst\n", sumT / 40, worst);
	std::vector<std::thread> storm;
	for (int i = 0; i < 2; ++i)
		storm.emplace_back([i] {
			for (int k = 0; k < 400; ++k)
			{
				static std::mutex m;
				{
					std::lock_guard<std::mutex> lk(m);
					write_settings(1 + 0.01f * k, k % 5 != 0);
				}
				Sleep(k % 3);
			}
		});
	for (auto &x : storm) x.join();
	write_settings(2.5f);
	test(wait_look(2.5f) < 100 && g_enabled && g_slots[0].twin[0] == tw0 && g_photoSet,
		"800 changes in a few seconds: the last one counts");
	Sleep(50);
	test(status() == "no_dof", "status: no blur pass runs");
	static std::atomic<bool> draw{ true };
	std::thread game([] {
		while (draw)
		{
			{
				std::lock_guard<std::mutex> lk(g_mvMx);
				g_live.dofAt = GetTickCount64();
			}
			Sleep(16);
		}
	});
	game.detach();
	test(until([] { return status() == "ready"; }, 500), "status: ready");
	write_settings(2.5f, false);
	test(until([] { return status() == "off"; }, 500), "status: off");
	g_open = false;
	write_settings(2.5f);
	test(until([] { return status() == "closed"; }, 500), "status: Photo Mode closed");
	g_open = true;
	write_settings(2.5f);
	until([] { return status() == "ready"; }, 500);
	ULONGLONG t = GetTickCount64();
	write_settings(1.5f);
	photo_wait();
	const double t0 = ms(t);
	test(strength() == 1.5f && shader_look(1) == 0.75f && t0 < 100 && g_photoStep == 0,
		"a photo right after a change has the new look and does not wait");
	g_quality = 96;
	t = GetTickCount64();
	write_settings(1.5f);
	const ULONGLONG w1 = photo_wait();
	const double t1 = ms(t);
	test(g_photoSet && g_complete && g_slots[0].twin[1] != tw1,
		"after a change of the quality it waits for its shaders");
	test(g_photoStep == 1 && w1 > 60, "the cover is up while it waits");
	photo_step(0);
	g_quality = 128;
	t = GetTickCount64();
	write_settings(4);
	photo_wait();
	const double t2 = ms(t);
	test(g_photoSet && strength() == 4, "back to the first quality");
	test(t2 < 0.5 * t1, "a quality used before takes no compiling");
	photo_step(0);
	for (int i = 0; i < 12; ++i)
	{
		g_quality = i % 3 == 0 ? 48 : i % 3 == 1 ? 96 : 128;
		write_settings(4);
		Sleep(30);
	}
	test(until([] { return status() == "building"; }, 1000), "status: building");
	test(until([] { return g_photoSet.load() && status() == "ready"; }, 20000) &&
			g_slots[0].builtKey[0].rfind("128", 0) == 0,
		"quality clicked 12 times in a row: the last one counts");
	t = GetTickCount64();
	photo_wait();
	const double t3 = ms(t);
	test(t3 < 120 && g_photoStep == 0, "nothing changed: no wait, no early cover");
	for (const char *part : { "", "{\"strength\":1.2" })
	{
		FILE *q = _wfopen(g_settingsPath.c_str(), L"wb");
		fputs(part, q);
		fclose(q);
		Sleep(300);
		test(strength() == 4 && g_photoSet && g_enabled,
			*part ? "half a settings file changes nothing" : "an empty settings file changes nothing");
	}
	HANDLE lock = CreateFileW(g_settingsPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
	Sleep(200);
	const bool kept = strength() == 4;
	CloseHandle(lock);
	write_settings(4.25f);
	photo_wait();
	test(kept && strength() == 4.25f, "a locked settings file is read when it is free");
	photo_step(0);
	{
		FILE *q = _wfopen(g_settingsPath.c_str(), L"wb");
		fclose(q);
		t = GetTickCount64();
		photo_wait();
		test(ms(t) < 2500 && strength() == 4.25f, "a file that stays broken does not hold a photo up for long");
		photo_step(0);
	}
	{
		std::lock_guard<std::mutex> lk(g_sigMx);
		g_sigs[sig].assign(
			(const uint8_t *)sb->GetBufferPointer(), (const uint8_t *)sb->GetBufferPointer() + sb->GetBufferSize());
	}
	g_past.broken = false;
	until([] { return g_past.prep.twin.load() && g_past.fill.orig.load(); }, 30000);
	g_see.noticed = g_gameClock.now();
	until([] { return g_seeShaders[1].ready.load(); }, 30000);
	const std::string seeWas = g_seeShaders[1].key;
	g_see.noticed = g_gameClock.now();
	g_quality = 96;
	write_settings(4);
	photo_wait();
	test(!seeWas.empty() && g_seeShaders[1].ready && g_seeShaders[1].key != seeWas,
		"a hologram in view: its photo shaders are ready when the photo starts");
	photo_step(0);
	g_see.noticed = 0;
	until([] { return status() == "ready" && g_past.on.load(); }, 30000);
	g_fast = g_compile;
	g_compile = slow_compile;
	for (int k = 1; k <= 2; ++k)
	{
		const char *what = k == 1 ? "live" : "photo";
		char n[120];
		ID3D12PipelineState *was = g_slots[0].twin[1];
		g_liveWas = g_slots[0].twin[0];
		g_slow = k;
		const bool hairWas = g_past.on;
		g_quality = k == 1 ? 72 : 104;
		write_settings(1.75f);
		t = GetTickCount64();
		photo_wait();
		snprintf(n, sizeof n, "%s shaders not ready in time: the photo takes the set before", what);
		test(ms(t) < 7000 && g_photoSet && g_complete && g_slots[0].twin[1] == was && shader_look(1) == 0.875f, n);
		if (k == 2) test(hairWas && !g_past.on, "the old hair passes are off until the new ones fit");
		Sleep(100);
		g_photo.seenAt = GetTickCount64();
		g_photo.frameAt = GetTickCount64();
		photo_step(0);
		g_slow = 0;
		Sleep(3500);
		snprintf(n, sizeof n, "%s shaders ready during that photo: they wait for its end", what);
		test(g_photoSet && g_slots[0].twin[1] == was &&
				g_slots[0].twin[0] == (k == 1 ? g_liveWas : g_slots[0].twin[0].load()),
			n);
		g_photo.frameAt = 0;
		g_photo.seenAt = 0;
		g_photoWas = was;
		test(until([] { return g_photoSet.load() && status() == "ready" && g_slots[0].twin[1] != g_photoWas; }, 30000),
			"and are used after it");
		until([] { return g_past.on.load(); }, 30000);
	}
	write_settings(4);
	photo_wait();
	photo_step(0);
	auto *tw = g_slots[0].twin[1].load();
	g_photo.seenAt = GetTickCount64();
	g_photo.frameAt = GetTickCount64();
	Sleep(150);
	write_settings(2, false);
	Sleep(700);
	test(
		g_enabled && strength() == 4 && g_photoSet && g_slots[0].twin[1] == tw, "a change during a photo is held back");
	g_photo.frameAt = 0;
	g_photo.seenAt = 0;
	test(until([] { return !g_enabled.load(); }, 3000), "and used after it");
	t = GetTickCount64();
	photo_wait();
	test(ms(t) < 1000 && g_photoStep == 0, "mod off: a photo does not wait for shaders");
	printf(
		"a photo waits after a new look %.0f ms, new quality %.0f ms, known quality %.0f ms, no change %.0f ms (software renderer)\n",
		t0, t1, t2, t3);
	puts(bad ? "FAILED" : "ALL PASS");
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), bad ? 1 : 0);
}
