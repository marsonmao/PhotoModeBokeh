#include <windows.h>
static ULONGLONG g_testClock = 1000000;
static ULONGLONG test_clock() { return g_testClock; }
#define GetTickCount64 test_clock
#include "../src/PhotoBokeh.cpp"
#include "card.h"
#include "guard.h"
#include <dxgi1_4.h>
#include <algorithm>
static void must(HRESULT hr, const char *what)
{
	if (FAILED(hr))
	{
		printf("%s: %08lx\n", what, (unsigned long)hr);
		exit(1);
	}
}
int main(int argc, char **argv)
{
	const bool card = argc > 2, gpu = card && atoi(argv[2]) > 0;
	g_log = nullptr;
	g_mvReady = true;
	MH_Initialize();
	if (!install_d3d12_hooks())
	{
		puts("hooks failed");
		return 1;
	}
	g_log = stdout;
	std::string src;
	{
		FILE *f = fopen(argv[1], "rb");
		char b[8192];
		size_t n;
		while ((n = fread(b, 1, sizeof b, f)) > 0) src.append(b, n);
		fclose(f);
	}
	HMODULE dd = GetModuleHandleA("d3d12.dll"), dx = LoadLibraryA("dxgi.dll");
	g_compile = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	ID3D12Debug *dbg = nullptr;
	if (!gpu)
	{
		if (SUCCEEDED(((PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(dd, "D3D12GetDebugInterface"))(
				__uuidof(ID3D12Debug), (void **)&dbg)) &&
			dbg)
			dbg->EnableDebugLayer();
		else
			puts("(no debug layer)");
	}
	IDXGIFactory4 *f = nullptr;
	((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(dx, "CreateDXGIFactory1"))(
		__uuidof(IDXGIFactory4), (void **)&f);
	IDXGIAdapter *ad = nullptr;
	if (card)
		need_free_card(), f->EnumAdapters(0, &ad);
	else
		f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
	ID3D12Device *d = nullptr;
	must(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(
			 ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d),
		"device");
	g_device = d;
	guard::install(d);
	ID3D12InfoQueue *iq = nullptr;
	d->QueryInterface(__uuidof(ID3D12InfoQueue), (void **)&iq);
	D3D12_DESCRIPTOR_RANGE r[3] = { { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 6, 0, 0 },
		{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 1 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 3, 0, 0, 4 } };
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
	auto signature = [&](bool known) {
		ss[2].MaxLOD = known ? 100.f : 90.f;
		D3D12_ROOT_SIGNATURE_DESC rd = { 2, p, 3, ss, D3D12_ROOT_SIGNATURE_FLAG_NONE };
		ID3DBlob *sb = nullptr;
		must(((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(
				 &rd, D3D_ROOT_SIGNATURE_VERSION_1, &sb, nullptr),
			"sig");
		ID3D12RootSignature *s = nullptr;
		must((known ? d->CreateRootSignature(
						  0, sb->GetBufferPointer(), sb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&s)
					: o_CreateSig(d, 0, sb->GetBufferPointer(), sb->GetBufferSize(), __uuidof(ID3D12RootSignature),
						  (void **)&s)),
			"signature");
		return s;
	};
	ID3D12RootSignature *sig = signature(true);
	const MvSettings st = lens_settings({});
	g_mv = st;
	std::string err;
	auto pipeline = [&](int field, Kind kind, ID3D12RootSignature *rs) {
		ID3DBlob *c = compile_variant(src, st, field, kind, err);
		if (!c)
		{
			puts(err.c_str());
			exit(1);
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {};
		cd.pRootSignature = rs;
		cd.CS = { c->GetBufferPointer(), c->GetBufferSize() };
		ID3D12PipelineState *q = nullptr;
		must(d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&q), "pipeline");
		return q;
	};
	ID3D12PipelineState *orig[2] = { pipeline(0, PREP, sig), pipeline(1, FILL, sig) };
	const int slot[2] = { 4, 2 };
	for (int i = 0; i < 2; ++i)
	{
		Slot &s = g_slots[slot[i]];
		s.twin[0] = pipeline(i, i ? FILL : PREP, sig);
		s.orig = orig[i];
		s.rootSig = sig;
	}
	g_complete = true;
	const auto UAV = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
			   SRC = D3D12_RESOURCE_STATE_COPY_SOURCE, DST = D3D12_RESOURCE_STATE_COPY_DEST;
	const auto F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F1 = DXGI_FORMAT_R32_FLOAT;
	auto host = [&](UINT64 n, bool up) {
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC t = {};
		t.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		t.Width = n;
		t.Height = t.DepthOrArraySize = t.MipLevels = 1;
		t.SampleDesc.Count = 1;
		t.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource *x = nullptr;
		must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, up ? D3D12_RESOURCE_STATE_GENERIC_READ : DST,
				 nullptr, __uuidof(ID3D12Resource), (void **)&x),
			"host");
		return x;
	};
	auto texture = [&](int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_STATES at) {
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC t = {};
		t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		t.Width = w;
		t.Height = h;
		t.DepthOrArraySize = t.MipLevels = 1;
		t.Format = fmt;
		t.SampleDesc.Count = 1;
		t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
		ID3D12Resource *x = nullptr;
		must(d->CreateCommittedResource(
				 &hp, D3D12_HEAP_FLAG_NONE, &t, at, nullptr, __uuidof(ID3D12Resource), (void **)&x),
			"texture");
		return x;
	};
	ID3D12CommandQueue *q = nullptr;
	D3D12_COMMAND_QUEUE_DESC qd = {};
	d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q);
	ID3D12CommandAllocator *al = nullptr;
	d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al);
	ID3D12GraphicsCommandList *cl = nullptr;
	d->CreateCommandList(
		0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl);
	ID3D12Fence *fe = nullptr;
	d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe);
	UINT64 fv = 0;
	auto run = [&] {
		must(cl->Close(), "list");
		ID3D12CommandList *l = cl;
		q->ExecuteCommandLists(1, &l);
		q->Signal(fe, ++fv);
		while (fe->GetCompletedValue() < fv) Sleep(0);
		al->Reset();
		cl->Reset(al, nullptr);
	};
	auto turn = [&](ID3D12Resource *x, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
		D3D12_RESOURCE_BARRIER t = {};
		t.Transition = { x, 0, a, b };
		cl->ResourceBarrier(1, &t);
	};
	const UINT step = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	ID3D12Resource *cb = host(256, true), *g12 = host(2560, true);
	{
		float *m;
		g12->Map(0, nullptr, (void **)&m);
		memset(m, 0, 2560);
		m[100] = 1;
		m[104] = 1;
	}
	ID3D12QueryHeap *qh = nullptr;
	D3D12_QUERY_HEAP_DESC qhd = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 4, 0 };
	d->CreateQueryHeap(&qhd, __uuidof(ID3D12QueryHeap), (void **)&qh);
	ID3D12Resource *times = host(32, false);
	UINT64 freq = 1;
	q->GetTimestampFrequency(&freq);
	double ms[2] = {};
	struct Set
	{
		int w, h, dw, dh;
		ID3D12Resource *col, *dep, *up, *half[5], *back;
		ID3D12DescriptorHeap *heap;
	};
	auto make = [&](int w, int h, int ds) {
		Set s = { w, h, w / ds, h / ds };
		s.col = texture(w, h, F4, DST);
		s.dep = texture(s.dw, s.dh, F1, DST);
		for (int i = 0; i < 5; ++i) s.half[i] = texture(w / 2, h / 2, i == 2 ? DXGI_FORMAT_R16G16_FLOAT : F4, UAV);
		const UINT cp = (w * 8 + 255) & ~255, dp = (s.dw * 4 + 255) & ~255, bp = (w * 4 + 255) & ~255;
		s.up = host((UINT64)cp * h + (UINT64)dp * s.dh + 512, true);
		s.back = host((UINT64)bp * (h / 2), false);
		D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 14,
			D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
		d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&s.heap);
		uint8_t *m;
		s.up->Map(0, nullptr, (void **)&m);
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				uint16_t *c = (uint16_t *)(m + y * cp + x * 8);
				c[0] = c[1] = c[2] = 0x3400;
				c[3] = 0x3c00;
			}
		D3D12_TEXTURE_COPY_LOCATION a = {}, b = {};
		a.pResource = s.col;
		a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		b.pResource = s.up;
		b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		b.PlacedFootprint.Footprint = { F4, (UINT)w, (UINT)h, 1, cp };
		cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr);
		turn(s.col, DST, SRV);
		turn(s.dep, DST, SRV);
		run();
		return s;
	};
	int count = 0;
	ULONGLONG shift = 0;
	(void)shift;
	auto frame = [&](Set &s, std::vector<float> *mask, bool fresh = true) {
		past_build(d, true, "k", [&](int field, Kind kind, std::string &e) {
			return compile_variant(src, st, field, kind, e, false, 0, true);
		});
		g_noteArgs = past_wanted();
		if (fresh) run();
		g_testClock += 16;
		g_live.cam.at = GetTickCount64();
		++count;
		{
			float c[14] = { 2.f / s.w, 2.f / s.h, 0, 0, 1 / 1.9f, 1.9f, 0.4f, 1.9f * 1.05f, 1.6f, 8.64f, 0, 0, 1, 1 };
			c[4] = fmaxf(1 / c[5], c[6]);
			float *m;
			cb->Map(0, nullptr, (void **)&m);
			memset(m, 0, 256);
			memcpy(m, c, sizeof c);
		}
		const D3D12_CPU_DESCRIPTOR_HANDLE c0 = s.heap->GetCPUDescriptorHandleForHeapStart();
		auto at = [&](int i) { return D3D12_CPU_DESCRIPTOR_HANDLE{ c0.ptr + i * step }; };
		const D3D12_CONSTANT_BUFFER_VIEW_DESC cv = { cb->GetGPUVirtualAddress(), 256 };
		for (int k = 0; k < 2; ++k)
		{
			d->CreateConstantBufferView(&cv, at(k * 7));
			for (int i = 0; i < 3; ++i)
			{
				ID3D12Resource *in = k ? s.half[i == 2 ? 2 : i] : i == 0 ? s.dep : s.col;
				d->CreateShaderResourceView(in, nullptr, at(k * 7 + 1 + i));
				d->CreateUnorderedAccessView(k ? s.half[3 + (i > 0)] : s.half[i], nullptr, nullptr, at(k * 7 + 4 + i));
			}
		}
		const UINT cp = (s.w * 8 + 255) & ~255, dp = (s.dw * 4 + 255) & ~255, bp = (s.w * 4 + 255) & ~255;
		const UINT64 from = ((UINT64)cp * s.h + 511) & ~511ull;
		uint8_t *m;
		s.up->Map(0, nullptr, (void **)&m);
		for (int y = 0; y < s.dh; ++y)
			for (int x = 0; x < s.dw; ++x)
			{
				uint32_t h = x * 374761393u + y * 668265263u + count * 2246822519u;
				h = (h ^ (h >> 13)) * 1274126177u;
				((float *)(m + from + (size_t)y * dp))[x] =
					1 / (x < s.dw / 4 || (x < s.dw * 3 / 4 && ((h >> 16) & 1)) ? 1.9f : 40.f);
			}
		turn(s.dep, SRV, DST);
		D3D12_TEXTURE_COPY_LOCATION a = {}, b = {};
		a.pResource = s.dep;
		a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		b.pResource = s.up;
		b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		b.PlacedFootprint = { from, { F1, (UINT)s.dw, (UINT)s.dh, 1, dp } };
		cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr);
		turn(s.dep, DST, SRV);
		const UINT gx = (s.w / 2 + 15) / 16, gy = (s.h / 2 + 15) / 16;
		cl->SetDescriptorHeaps(1, &s.heap);
		for (int k = 0; k < 2; ++k)
		{
			if (k)
				for (int i = 0; i < 3; ++i) turn(s.half[i], UAV, SRV);
			cl->SetPipelineState(orig[k]);
			if (!k) cl->SetComputeRootSignature(g_slots[4].rootSig);
			cl->SetComputeRootDescriptorTable(0, { s.heap->GetGPUDescriptorHandleForHeapStart().ptr + k * 7 * step });
			if (!k) cl->SetComputeRootConstantBufferView(1, g12->GetGPUVirtualAddress());
			cl->EndQuery(qh, D3D12_QUERY_TYPE_TIMESTAMP, k * 2);
			cl->Dispatch(gx, gy, 1);
			cl->EndQuery(qh, D3D12_QUERY_TYPE_TIMESTAMP, k * 2 + 1);
		}
		for (int i = 0; i < 3; ++i) turn(s.half[i], SRV, UAV);
		turn(s.half[3], UAV, SRC);
		a.pResource = s.back;
		a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		a.PlacedFootprint = { 0, { F4, (UINT)s.w / 2, (UINT)s.h / 2, 1, bp } };
		b = {};
		b.pResource = s.half[3];
		b.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		if (mask) cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr);
		turn(s.half[3], SRC, UAV);
		cl->ResolveQueryData(qh, D3D12_QUERY_TYPE_TIMESTAMP, 0, 4, times, 0);
		run();
		{
			UINT64 *t;
			times->Map(0, nullptr, (void **)&t);
			for (int k = 0; k < 2; ++k) ms[k] = 1000.0 * (t[k * 2 + 1] - t[k * 2]) / freq;
			times->Unmap(0, nullptr);
		}
		if (!mask) return;
		mask->assign(s.w * s.h, -1);
		s.back->Map(0, nullptr, (void **)&m);
		for (int y = 0; y < s.h; ++y)
			for (int x = 0; x < s.w; ++x)
			{
				const uint16_t v = ((uint16_t *)(m + (y / 2) * bp + (x / 2) * 8))[3];
				if (!(v & 0x8000) || v == 0xbc00) continue;
				int c = (v & 0x7fff) - 1024;
				c -= (v & 0x7fff) > 15360;
				const int k = (x & 1) + 2 * (y & 1);
				for (int i = 0; i < k; ++i) c /= 13;
				c %= 13;
				(*mask)[y * s.w + x] = c ? (c - 1) / 11.f : -2;
			}
		s.back->Unmap(0, nullptr);
	};
	struct Look
	{
		double packed, edge, mean, noise;
	};
	auto look = [&](const Set &s, const std::vector<float> &m) {
		Look l = {};
		double n = 0, sum = 0, sq = 0, all = 0;
		for (int y = 8; y < s.h - 8; ++y)
			for (int x = s.w / 4 + 16; x < s.w * 3 / 4 - 16; ++x)
			{
				const float v = m[y * s.w + x];
				++all;
				l.packed += v != -1;
				if (v >= 0)
				{
					++n;
					sum += v;
					sq += v * v;
				}
			}
		l.packed /= all;
		l.edge = n / all;
		if (n)
		{
			l.mean = sum / n;
			l.noise = sqrt(fmax(0, sq / n - l.mean * l.mean));
		}
		return l;
	};
	auto say = [&](const char *n, const Look &l) {
		printf(
			"%s: packed %.0f %%, edges %.0f %%, mask %.2f +- %.3f\n", n, 100 * l.packed, 100 * l.edge, l.mean, l.noise);
		return l;
	};
	g_live.cam.fov = 50;
	g_live.cam.aspect = 1.78f;
	g_live.cam.q[3] = 1;
	if (gpu)
	{
		const int ds = atoi(argv[2]);
		Set s = make(3840, 2160, ds);
		g_log = nullptr;
		double sum[2][2] = {};
		for (int pass = 0; pass < 6; ++pass)
		{
			g_past.broken = pass & 1;
			std::vector<double> t[2];
			for (int i = 0; i < 90; ++i)
			{
				frame(s, nullptr);
				if (i >= 25)
					for (int k = 0; k < 2; ++k) t[k].push_back(ms[k]);
			}
			g_past.broken = false;
			for (int k = 0; k < 2; ++k)
			{
				std::sort(t[k].begin(), t[k].end());
				sum[pass & 1][k] += t[k][t[k].size() / 2] / 3;
			}
		}
		printf(
			"4K, depth 1/%d: prep %.3f ms with history, %.3f without; far fill %.3f with, %.3f without; more: %.3f ms\n",
			ds, sum[0][0], sum[1][0], sum[0][1], sum[1][1], sum[0][0] + sum[0][1] - sum[1][0] - sum[1][1]);
		fflush(stdout);
		TerminateProcess(GetCurrentProcess(), 0);
	}
	int bad = 0;
	auto test = [&](bool ok, const char *name) {
		printf("%s %s\n", ok ? "ok  " : "FAIL", name);
		bad += !ok;
	};
	Set s = make(384, 256, 2);
	std::vector<float> m;
	for (int i = 0; i < 2; ++i)
	{
		frame(s, &m);
		test(look(s, m).packed == 0, "before the buffer is there: every frame alone");
	}
	auto again = [&](Set &s, double noise, const char *name) {
		int alone = 0;
		for (; alone < 8; ++alone)
		{
			frame(s, &m);
			if (look(s, m).packed > 0) break;
		}
		const Look l = say(name, look(s, m));
		test(alone < 8 && l.packed == 1 && l.noise > 0.8 * noise, name);
	};
	auto settle = [&](Set &s, double noise, const char *name) {
		for (int i = 0; i < 45; ++i) frame(s, &m);
		const Look l = say(name, look(s, m));
		test(l.packed == 1 && l.noise < 0.45 * noise, name);
	};
	again(s, 0.1, "the mask reaches the far layer");
	const Look one = look(s, m);
	test(one.edge > 0.9, "every edge is stored");
	settle(s, one.noise, "a still picture settles");
	g_live.cam.pos[0] += 4000;
	again(s, one.noise, "a camera move starts again");
	{
		double least = 1e9;
		bool all = true;
		for (int i = 0; i < 12; ++i)
		{
			g_live.cam.pos[0] += 40;
			frame(s, &m);
			const Look l = look(s, m);
			all = all && l.packed == 1;
			least = fmin(least, l.noise);
		}
		test(all && least > 0.8 * one.noise, "every frame stands alone while the camera moves");
		frame(s, &m);
		frame(s, &m);
		test(look(s, m).noise > 0.8 * one.noise, "nor does the first still frame count");
	}
	settle(s, one.noise, "it settles again");
	g_mv.look[0][LOOK_STRENGTH] *= 1.1f;
	again(s, one.noise, "a slider starts again");
	settle(s, one.noise, "it settles with the new look");
	g_photo.frameAt = GetTickCount64();
	frame(s, &m);
	test(look(s, m).packed == 0, "never in a photo");
	g_photo.frameAt = 0;
	again(s, one.noise, "after a photo it starts again");
	settle(s, one.noise, "it settles after a photo");
	g_enabled = false;
	frame(s, &m);
	g_enabled = true;
	again(s, one.noise, "switched off and on it starts again");
	Set big = make(640, 384, 2);
	again(big, one.noise, "a larger picture gets a larger buffer");
	settle(big, one.noise, "which settles");
	again(s, one.noise, "a smaller picture starts again");
	Set crisp = make(384, 256, 1);
	{
		double most = 0;
		for (int i = 0; i < 8; ++i)
		{
			frame(crisp, &m);
			most = fmax(most, look(crisp, m).packed);
		}
		test(most == 0, "without an upscaler nothing is stored");
	}
	{
		Set s = make(384, 256, 2);
		frame(s, &m);
		const Look l = say("back", look(s, m));
		test(l.packed == 1 && l.noise > 0.8 * one.noise, "back with an upscaler it starts again");
	}
	{
		ID3D12RootSignature *odd = signature(false);
		ID3D12PipelineState *o0 = pipeline(0, PREP, odd);
		auto *was = g_slots[4].orig.load();
		g_slots[4].orig = o0;
		ID3D12PipelineState *keep = orig[0];
		orig[0] = o0;
		g_slots[4].rootSig = odd;
		g_slots[4].twin[0] = pipeline(0, PREP, odd);
		frame(s, &m);
		frame(s, &m);
		test(g_past.broken && look(s, m).packed == 0, "an unknown root signature: every frame alone");
		orig[0] = keep;
		g_slots[4].orig = was;
	}
	if (iq)
	{
		int e = 0;
		for (UINT64 i = 0; i < iq->GetNumStoredMessages(); ++i)
		{
			SIZE_T n = 0;
			iq->GetMessage(i, nullptr, &n);
			std::vector<char> b(n);
			auto *g = (D3D12_MESSAGE *)b.data();
			iq->GetMessage(i, g, &n);
			if (g->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && e++ < 8) puts(g->pDescription);
		}
		test(!e, "no Direct3D errors");
	}
	bad += !guard::report();
	puts(bad ? "FAILED" : "ALL PASS");
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), bad ? 1 : 0);
}
