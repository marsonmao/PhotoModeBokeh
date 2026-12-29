#include "../src/PhotoBokeh.cpp"
#include "guard.h"
#include <dxgi1_4.h>
static int W = 333, H = 77;
static const char *kHlsl = R"(
cbuffer C : register(b0) { uint n; };
float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0.5, 1); }
float P(uint a, uint b, uint c) { return ((a * 7 + b * 13 + c * 29) % 64) / 64.0; }
float4 ps(float4 q : SV_Position) : SV_Target
{
	const uint x = q.x, y = q.y; const bool still = y < 8;
	const uint t = still ? 0 : n;
#if PART == 1
	return float4(P(x, y, t) * (x % 50 == 9 && n == 5 && !still ? 4000 : 40), P(x, y + 5, t), P(x + 9, y, t) * 0.1, 1);
#elif PART == 2
	return float4(P(x + 1, y, t) * 3, P(x, y + 2, t) * 90 * (x % 50 == 7 && n == 3), P(x + 3, y, t), 1);
#elif PART == 3
	return float4(P(x, y, t + 1), P(x + 4, y, t), 0.25, 1) * (y > 60 ? P(x, 0, t) : 0);
#elif PART == 4
	return float4(still || x < 40 ? 0 : x > 290 ? 1 : P(x, y + 1, t) > 0.5, y > 60 ? P(x, 0, t) : 0, P(x + 2, y, t) * (x % 3 ? 1 : 30), 1);
#else
	return float4(1, 0, 1, 1);
#endif
}
RWByteAddressBuffer o : register(u0); cbuffer D : register(b1) { uint3 v; };
[numthreads(1, 1, 1)] void cs() { uint old; o.InterlockedAdd(0, v.x * 10000 + v.y * 100 + v.z, old); }
)";
static float P(uint32_t a, uint32_t b, uint32_t c) { return ((a * 7 + b * 13 + c * 29) % 64) / 64.0f; }
static ID3D12Resource *g_sameGrid = nullptr;
static int g_reused = 0;
using PFN_Committed = HRESULT(STDMETHODCALLTYPE *)(ID3D12Device *, const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
	const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **);
static PFN_Committed o_Committed = nullptr;
static HRESULT STDMETHODCALLTYPE same_address(ID3D12Device *d, const D3D12_HEAP_PROPERTIES *h, D3D12_HEAP_FLAGS f,
	const D3D12_RESOURCE_DESC *r, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE *c, REFIID id, void **out)
{
	if (!g_sameGrid || r->Width != kGridBytes * kFrames) return o_Committed(d, h, f, r, s, c, id, out);
	void *p;
	g_sameGrid->Map(0, nullptr, &p);
	memset(p, 0, kGridBytes * kFrames);
	g_sameGrid->Unmap(0, nullptr);
	g_sameGrid->AddRef();
	*out = g_sameGrid;
	++g_reused;
	return S_OK;
}
int main(int argc, char **)
{
	const bool full = argc > 1;
	if (full) W = 1280, H = 64;
	g_log = stdout;
	g_mvReady = true;
	MH_Initialize();
	{
		FILE *l = g_log;
		g_log = nullptr;
		const bool ok = install_d3d12_hooks();
		g_log = l;
		if (!ok)
		{
			puts("hooks failed");
			return 1;
		}
	}
	HMODULE dd = GetModuleHandleA("d3d12.dll"), dx = LoadLibraryA("dxgi.dll");
	auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	ID3D12Debug *dbg = nullptr;
	if (SUCCEEDED(((PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(dd, "D3D12GetDebugInterface"))(
			__uuidof(ID3D12Debug), (void **)&dbg)) &&
		dbg)
		dbg->EnableDebugLayer();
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
	ID3D12InfoQueue *iq = nullptr;
	d->QueryInterface(__uuidof(ID3D12InfoQueue), (void **)&iq);
	auto blob = [&](const char *entry, const char *prof, int part) {
		char p[4];
		snprintf(p, 4, "%d", part);
		const D3D_SHADER_MACRO m[] = { { "PART", p }, { nullptr, nullptr } };
		ID3DBlob *c = nullptr, *e = nullptr;
		if (FAILED(comp(kHlsl, strlen(kHlsl), "t", m, nullptr, entry, prof, 0, 0, &c, &e)))
		{
			puts((char *)e->GetBufferPointer());
			exit(1);
		}
		return c;
	};
	auto sig = [&](std::vector<D3D12_ROOT_PARAMETER> p) {
		D3D12_ROOT_SIGNATURE_DESC r = { (UINT)p.size(), p.data(), 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
		ID3DBlob *b = nullptr;
		((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(
			&r, D3D_ROOT_SIGNATURE_VERSION_1, &b, nullptr);
		ID3D12RootSignature *s = nullptr;
		d->CreateRootSignature(
			0, b->GetBufferPointer(), b->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&s);
		return s;
	};
	D3D12_ROOT_PARAMETER c0 = {}, c1 = {}, u0 = {};
	c0.ParameterType = c1.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	c0.Constants = { 0, 0, 1 };
	c1.Constants = { 1, 0, 3 };
	u0.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	ID3D12RootSignature *gs = sig({ c0 }), *csig = sig({ c1, u0 });
	D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {};
	cd.pRootSignature = csig;
	ID3DBlob *cb = blob("cs", "cs_5_0", 0);
	cd.CS = { cb->GetBufferPointer(), cb->GetBufferSize() };
	ID3D12PipelineState *cs = nullptr;
	d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&cs);
	ID3D12CommandQueue *q = nullptr;
	D3D12_COMMAND_QUEUE_DESC qd = {};
	d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q);
	ID3D12CommandAllocator *al = nullptr;
	d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al);
	ID3D12GraphicsCommandList *cl = nullptr;
	d->CreateCommandList(
		0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl);
	cl->Close();
	ID3D12Fence *fe = nullptr;
	d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe);
	UINT64 fv = 0;
	auto run = [&] {
		cl->Close();
		ID3D12CommandList *l = cl;
		q->ExecuteCommandLists(1, &l);
		q->Signal(fe, ++fv);
		while (fe->GetCompletedValue() < fv) Sleep(0);
		if (d->GetDeviceRemovedReason() != S_OK) puts("FAIL  the graphics card stopped"), exit(1);
		al->Reset();
		cl->Reset(al, nullptr);
	};
	g_device = d;
	if (!full) guard::install(d);
	if (!light_build(d, comp)) return 1;
	int bad = 0;
	ID3D12Resource *cnt = light_buffer(d, 256, false);
	g_photo.frameAt = GetTickCount64();
	cl->Reset(al, nullptr);
	D3D12_HEAP_PROPERTIES rb = {};
	rb.Type = D3D12_HEAP_TYPE_READBACK;
	D3D12_RESOURCE_DESC bd = cnt->GetDesc();
	bd.Flags = D3D12_RESOURCE_FLAG_NONE;
	bd.Width = ((UINT64)W * 8 + 255 & ~255ull) * H;
	ID3D12Resource *back = nullptr;
	d->CreateCommittedResource(&rb, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
		__uuidof(ID3D12Resource), (void **)&back);
	uint32_t expect = 0;
	{
		void **vt = *(void ***)d;
		DWORD old;
		VirtualProtect(vt + 27, 8, PAGE_READWRITE, &old);
		o_Committed = (PFN_Committed)vt[27];
		vt[27] = (void *)same_address;
		VirtualProtect(vt + 27, 8, old, &old);
	}
	for (DXGI_FORMAT fmt : { DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT })
		for (float cat : { 0.f, 0.f, 0.f, 1.f, 1.f })
		{
			auto pso = [&](int part) {
				D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
				g.pRootSignature = gs;
				ID3DBlob *v = blob("vs", "vs_5_0", 0), *p = blob("ps", "ps_5_0", part);
				g.VS = { v->GetBufferPointer(), v->GetBufferSize() };
				g.PS = { p->GetBufferPointer(), p->GetBufferSize() };
				g.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
				g.SampleMask = ~0u;
				g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
				g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
				g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
				g.NumRenderTargets = 1;
				g.RTVFormats[0] = fmt;
				g.SampleDesc.Count = 1;
				ID3D12PipelineState *s = nullptr;
				if (FAILED(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&s)))
				{
					puts("pipeline");
					exit(1);
				}
				return s;
			};
			Slot &s = g_slots[5];
			ID3D12PipelineState *orig = pso(0);
			s.orig = orig;
			s.twin[0] = pso(0);
			s.twin[1] = pso(0);
			for (int i = 0; i < 4; ++i) s.part[i] = pso(i + 1);
			s.g.RTVFormats[0] = fmt;
			g_complete = true;
			g_photoSet = true;
			D3D12_HEAP_PROPERTIES hp = {};
			hp.Type = D3D12_HEAP_TYPE_DEFAULT;
			D3D12_RESOURCE_DESC td = {};
			td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
			td.Width = W;
			td.Height = H;
			td.DepthOrArraySize = td.MipLevels = 1;
			td.Format = fmt;
			td.SampleDesc.Count = 1;
			td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
			ID3D12Resource *rt = nullptr;
			d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
				__uuidof(ID3D12Resource), (void **)&rt);
			ID3D12DescriptorHeap *rh = nullptr;
			D3D12_DESCRIPTOR_HEAP_DESC hd = {};
			hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
			hd.NumDescriptors = 2;
			d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&rh);
			D3D12_CPU_DESCRIPTOR_HANDLE h0;
			h0 = rh->GetCPUDescriptorHandleForHeapStart();
			D3D12_CPU_DESCRIPTOR_HANDLE h1 = { h0.ptr +
				d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV) };
			d->CreateRenderTargetView(rt, nullptr, h0);
			d->CopyDescriptorsSimple(1, h1, h0, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
			g_mv = MvSettings();
			g_mv.gap = 0.5f;
			g_mv.catEye = cat;
			g_mv.hdr = true;
			g_live.dof = { 2, 10, 1, 0.055f, 0.25f };
			g_mv.strength = 1;
			g_photo.on = true;
			g_lightFails = 2;
			std::vector<LightSum> ls(W * H);
			std::vector<float> scene(W * H * 3);
			for (int k = -3; k < kLens + 3; ++k)
			{
				const int n = k < 0 ? 0 : k < kLens ? k : kShow;
				g_photo.frameAt = GetTickCount64();
				g_photo.frames.idx[g_photo.frames.num++ & 63] = n;
				cl->SetComputeRootSignature(csig);
				const uint32_t v[3] = { 1, 2, 0 };
				cl->SetComputeRoot32BitConstants(0, 3, v, 0);
				cl->SetComputeRoot32BitConstant(0, 3, 2);
				cl->SetComputeRootUnorderedAccessView(1, cnt->GetGPUVirtualAddress());
				cl->OMSetRenderTargets(1, &h1, FALSE, nullptr);
				const D3D12_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 };
				const D3D12_RECT sc = { 0, 0, W, H };
				cl->RSSetViewports(1, &vp);
				cl->RSSetScissorRects(1, &sc);
				cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
				cl->SetGraphicsRootSignature(gs);
				cl->SetGraphicsRoot32BitConstant(0, n < kFrames ? n : 9, 0);
				cl->SetPipelineState(orig);
				cl->DrawInstanced(3, 1, 0, 0);
				cl->SetPipelineState(cs);
				cl->Dispatch(1, 1, 1);
				expect += 10203;
				run();
				if (k < 0 || k >= kLens) continue;
				float w[3];
				lens_weights(g_mv, n, w);
				static CatGrid cg;
				if (cat > 0) cat_grid(g_mv, n, w, cg);
				auto q11 = [&](float c, int c3) {
					if (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT || c <= 0) return c;
					const int bits = c3 == 2 ? 5 : 6;
					int e;
					const float m = frexpf(c, &e);
					return ldexpf(floorf(ldexpf(m, bits + 1)), e - bits - 1);
				};
				for (int y = 0; y < H; ++y)
					for (int x = 0; x < W; ++x)
					{
						const uint32_t t = y < 8 ? 0 : n;
						float b[3] = { P(x, y, t) * (x % 50 == 9 && n == 5 && y >= 8 ? 4000 : 40), P(x, y + 5, t),
							P(x + 9, y, t) * 0.1f },
							  a[3] = { P(x + 1, y, t) * 3, x % 50 == 7 && n == 3 ? P(x, y + 2, t) * 90 : 0,
								  P(x + 3, y, t) };
						const float fa = y > 60 ? P(x, 0, t) : 0;
						float fr[3] = { P(x, y, t + 1) * fa, P(x + 4, y, t) * fa, 0.25f * fa },
							  m[3] = { y < 8 || x < 40 ? 0.f
									  : x > 290        ? 1.f
													   : P(x, y + 1, t) > 0.5f,
								  fa, P(x + 2, y, t) * (x % 3 ? 1 : 30) };
						for (int c = 0; c < 3; ++c)
							b[c] = q11(b[c], c), a[c] = q11(a[c], c), fr[c] = q11(fr[c], c), m[c] = q11(m[c], c);
						float ww = w[0];
						if (cat > 0)
						{
							const float gx = (x + .5f) / W * kGx, gy = (y + .5f) / H * kGy;
							const int i = (int)gx, j = (int)gy;
							const float u = gx - i, v2 = gy - j;
							ww = (cg.w[j][i][0] * (1 - u) + cg.w[j][i + 1][0] * u) * (1 - v2) +
								(cg.w[j + 1][i][0] * (1 - u) + cg.w[j + 1][i + 1][0] * u) * v2;
						}
						ls[y * W + x].add(b, a, fr, m, ww);
						for (int c = 0; c < 3; ++c) scene[(y * W + x) * 3 + c] = a[c];
					}
			}
			const UINT pitch = (W * (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4) + 255) & ~255u;
			D3D12_RESOURCE_BARRIER br = {};
			br.Transition = { rt, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE };
			cl->ResourceBarrier(1, &br);
			D3D12_TEXTURE_COPY_LOCATION tl = {}, bl = {};
			tl.pResource = rt;
			tl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			bl.pResource = back;
			bl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			bl.PlacedFootprint.Footprint = { fmt, (UINT)W, (UINT)H, 1, pitch };
			cl->CopyTextureRegion(&bl, 0, 0, 0, &tl, nullptr);
			run();
			uint8_t *p;
			back->Map(0, nullptr, (void **)&p);
			auto hf = [](uint32_t h) {
				const int e = h >> 10 & 31, m = h & 1023;
				return e ? ldexpf(1024.f + m, e - 25) : ldexpf((float)m, -24);
			};
			const float reach = kReach * 0.5f * H * lens_texels(g_mv, g_live.dof) * g_live.dof.ndcPerTexel;
			double worst = 0, still = 0, sq = 0;
			int wx = 0, wy = 0;
			for (int y = 0; y < H; ++y)
				for (int x = 0; x < W; ++x)
				{
					float g[3], r[3];
					if (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT)
					{
						const uint16_t *h = (uint16_t *)(p + y * pitch) + x * 4;
						for (int c = 0; c < 3; ++c) g[c] = hf(h[c]);
					}
					else
					{
						const uint32_t v = ((uint32_t *)(p + y * pitch))[x];
						g[0] = hf((v & 2047) << 4);
						g[1] = hf((v >> 11 & 2047) << 4);
						g[2] = hf(v >> 22 << 5);
					}
					float nb[2];
					light_near(ls.data(), W, H, x, y, reach, nb);
					ls[y * W + x].get(r, nb[0], nb[1]);
					for (int c = 0; c < 3; ++c)
					{
						const double e = 255 * fabs(lin_to_srgb(g[c] / (1 + g[c])) - lin_to_srgb(r[c] / (1 + r[c])));
						sq += e * e;
						if (e > worst) worst = e, wx = x, wy = y;
						if (y < 8 && x % 50 != 7)
						{
							const float s2 = scene[(y * W + x) * 3 + c];
							still =
								fmax(still, 255 * fabs(lin_to_srgb(g[c] / (1 + g[c])) - lin_to_srgb(s2 / (1 + s2))));
						}
					}
				}
			back->Unmap(0, nullptr);
			const double lim = fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 0.5 : 2.5;
			const bool ok = worst < lim && still < lim && g_photo.lightFrames == kLens && !g_lightFails;
			bad += !ok;
			printf(
				"%s  format %d, cat-eye %.0f: %d frames, graphics card and CPU looking %.1f px around: differ by %.2f on average, %.2f at worst at %d,%d (of 255), still pixels moved by %.2f\n",
				ok ? "ok  " : "FAIL", (int)fmt, cat, g_photo.lightFrames.load(), reach, sqrt(sq / (W * H * 3)), worst,
				wx, wy, still);
			g_photo.frames.num = 0;
			if (!g_sameGrid)
			{
				g_sameGrid = g_light.grid;
				g_sameGrid->AddRef();
			}
			g_photo.frameAt = 0;
			g_light.used = GetTickCount64() - 20000;
			light_idle();
			const bool freed = !g_light.grid && !g_light.gridCpu;
			bad += !freed;
			if (!freed) puts("FAIL  the light average keeps its memory 10 s after a photo");
		}
	printf("%s  after a pause the new memory was at the old address, empty: %d times of 9\n",
		g_reused == 9 ? "ok  " : "FAIL", g_reused);
	bad += g_reused != 9;
	D3D12_RESOURCE_BARRIER br = {};
	br.Transition = { cnt, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE };
	cl->ResourceBarrier(1, &br);
	cl->CopyBufferRegion(back, 0, cnt, 0, 4);
	run();
	uint32_t *u;
	back->Map(0, nullptr, (void **)&u);
	const uint32_t got = *u;
	printf("%s  the game's compute arguments after our pass: %u, expected %u\n", got == expect ? "ok  " : "FAIL", got,
		expect);
	bad += got != expect;
	if (iq)
	{
		int err = 0;
		for (UINT64 i = 0; i < iq->GetNumStoredMessages(); ++i)
		{
			SIZE_T n = 0;
			iq->GetMessage(i, nullptr, &n);
			std::vector<char> m(n);
			auto *x = (D3D12_MESSAGE *)m.data();
			iq->GetMessage(i, x, &n);
			if (x->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && err++ < 5) printf("      %s\n", x->pDescription);
		}
		printf("%s  Direct3D's own checks: %d errors\n", err ? "FAIL" : "ok  ", err);
		bad += err != 0;
	}
	else
		puts("      (Direct3D's own checks are not installed here)");
	{
		const int N = 64 * 36;
		std::vector<uint8_t> pic(N * 4);
		std::vector<float> acc(N * 4);
		AccImage im = {};
		im.data = acc.data();
		im.rows = N / 4;
		im.pitch = 64;
		AccEntry e = { &im, 0, 0, 0 };
		Acc A = {};
		A.entries = &e;
		A.num = A.cap = 1;
		uint8_t h[16];
		*(uint8_t **)(h + 8) = pic.data();
		g_photo.lit = true;
		o_AccFinish = [](Acc *, void *, void *, void *) { return true; };
		g_photo.aspect = 16 / 9.f;
		for (int n = 0; n < 25; ++n)
		{
			for (size_t i = 0; i < pic.size(); ++i)
				pic[i] = (uint8_t)(n < kLens ? i * 7 + n * 31 : i % 200 + (n == 23 ? 50 : n == 22 ? 1 : 0));
			h_AccAdd(&A, h);
		}
		h_AccFinish(&A, 0, 0, 0);
		double w = 0;
		for (size_t i = 0; i < pic.size(); ++i) w = fmax(w, fabs(acc[i] / 25 * 255 - i % 200 - 1));
		const bool ok = w < 0.01;
		printf("%s  the photo is the middle value of the last three pictures: off by %.3f\n", ok ? "ok  " : "FAIL", w);
		bad += !ok;
	}
	if (!full) bad += !guard::report();
	puts(bad ? "FAILED" : "ALL PASS");
	fflush(stdout);
	TerminateProcess(GetCurrentProcess(), bad != 0);
}
