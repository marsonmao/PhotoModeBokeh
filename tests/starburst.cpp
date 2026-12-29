#include "../src/PhotoBokeh.cpp"
#include "card.h"
#include "guard.h"
#include <dxgi1_4.h>
static const char *kHlsl = R"(
float4 vs(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0.5, 1); }
float4 ps(float4 q : SV_Position) : SV_Target { discard; return 0; }
RWByteAddressBuffer o : register(u0); cbuffer D : register(b0) { uint3 v; };
[numthreads(1, 1, 1)] void cs() { uint old; o.InterlockedAdd(0, v.x * 10000 + v.y * 100 + v.z, old); }
)";
static void must(HRESULT hr, const char *what)
{
	if (SUCCEEDED(hr)) return;
	printf("FAIL  %s: %08lx\n", what, (unsigned long)hr);
	exit(1);
}
static float half_value(uint32_t h)
{
	const int e = h >> 10 & 31, m = h & 1023;
	return e ? ldexpf(1024.f + m, e - 25) : ldexpf((float)m, -24);
}
static uint16_t half_of(float v)
{
	if (v < 6.2e-5f) return (uint16_t)lroundf(v * 16777216);
	int e;
	const float m = frexpf(v, &e);
	return (uint16_t)(((e + 14) << 10) + lroundf((m * 2 - 1) * 1024));
}
struct Image
{
	int w, h;
	std::vector<float> rgb;
	Image(int w, int h, float base) : w(w), h(h), rgb((size_t)w * h * 3, base) {}
	float *at(int x, int y) { return &rgb[((size_t)y * w + x) * 3]; }
	void lamp(int x, int y, int size, float light)
	{
		for (int v = 0; v < size; ++v)
			for (int u = 0; u < size; ++u)
				for (int c = 0; c < 3; ++c) at(x + u, y + v)[c] = light;
	}
};
class Game12
{
  public:
	ID3D12Device *d = nullptr;
	double ms = 0;
	int draws = 1;
	Game12(bool software, bool guarded)
	{
		HMODULE dd = GetModuleHandleA("d3d12.dll");
		IDXGIFactory4 *f = nullptr;
		((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(LoadLibraryA("dxgi.dll"), "CreateDXGIFactory1"))(
			__uuidof(IDXGIFactory4), (void **)&f);
		IDXGIAdapter *ad = nullptr;
		if (!software) need_free_card();
		if (software) f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
		must(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(
				 ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d),
			"device");
		auto signature = [&](std::vector<D3D12_ROOT_PARAMETER> p) {
			D3D12_ROOT_SIGNATURE_DESC r = { (UINT)p.size(), p.data(), 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
			ID3DBlob *b = nullptr;
			((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(
				&r, D3D_ROOT_SIGNATURE_VERSION_1, &b, nullptr);
			ID3D12RootSignature *s = nullptr;
			d->CreateRootSignature(
				0, b->GetBufferPointer(), b->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&s);
			return s;
		};
		D3D12_ROOT_PARAMETER c = {};
		c.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
		c.Constants = { 0, 0, 3 };
		drawn = signature({});
		counted = signature({ c, root_buffer(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) });
		D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {};
		cd.pRootSignature = counted;
		ID3DBlob *b = code("cs", "cs_5_0");
		cd.CS = { b->GetBufferPointer(), b->GetBufferSize() };
		must(d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&count), "compute");
		D3D12_COMMAND_QUEUE_DESC qd = {};
		d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&queue);
		d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&memory);
		d->CreateCommandList(
			0, D3D12_COMMAND_LIST_TYPE_DIRECT, memory, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl);
		cl->Close();
		d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fence);
		D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
		d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&heap);
		g_device = d;
		if (guarded) guard::install(d);
		counter = light_buffer(d, 256, false);
	}
	Image show(const Image &in, DXGI_FORMAT format)
	{
		const bool wide = format == DXGI_FORMAT_R16G16B16A16_FLOAT;
		const UINT pitch = (in.w * (wide ? 8 : 4) + 255) & ~255u;
		ID3D12PipelineState *pso = pipeline(format);
		Slot &slot = g_slots[5];
		slot.orig = pso;
		slot.twin[0] = pso;
		slot.g.RTVFormats[0] = format;
		g_complete = true;
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC td = {};
		td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
		td.Width = in.w;
		td.Height = in.h;
		td.DepthOrArraySize = td.MipLevels = 1;
		td.Format = format;
		td.SampleDesc.Count = 1;
		td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		ID3D12Resource *rt = nullptr;
		must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
				 __uuidof(ID3D12Resource), (void **)&rt),
			"texture");
		ID3D12Resource *up = host((UINT64)pitch * in.h, true), *back = host((UINT64)pitch * in.h, false);
		uint8_t *p;
		up->Map(0, nullptr, (void **)&p);
		for (int y = 0; y < in.h; ++y)
			for (int x = 0; x < in.w; ++x)
			{
				uint16_t h[4] = { 0, 0, 0, 0x3c00 };
				for (int c = 0; c < 3; ++c) h[c] = half_of(in.rgb[((size_t)y * in.w + x) * 3 + c]);
				if (wide)
					memcpy(p + (size_t)y * pitch + x * 8, h, 8);
				else
					((uint32_t *)(p + (size_t)y * pitch))[x] = h[0] >> 4 | h[1] >> 4 << 11 | h[2] >> 5 << 22;
			}
		up->Unmap(0, nullptr);
		cl->Reset(memory, nullptr);
		D3D12_TEXTURE_COPY_LOCATION tl = {}, bl = {};
		tl.pResource = rt;
		tl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
		bl.pResource = up;
		bl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		bl.PlacedFootprint.Footprint = { format, (UINT)in.w, (UINT)in.h, 1, pitch };
		cl->CopyTextureRegion(&tl, 0, 0, 0, &bl, nullptr);
		change_states(cl, { { rt, COPY_TO, TARGET } });
		run();
		const D3D12_CPU_DESCRIPTOR_HANDLE view = heap->GetCPUDescriptorHandleForHeapStart();
		d->CreateRenderTargetView(rt, nullptr, view);
		const uint32_t v[3] = { 1, 2, 3 };
		cl->SetComputeRootSignature(counted);
		cl->SetComputeRoot32BitConstants(0, 3, v, 0);
		cl->SetComputeRootUnorderedAccessView(1, counter->GetGPUVirtualAddress());
		cl->OMSetRenderTargets(1, &view, FALSE, nullptr);
		const D3D12_VIEWPORT vp = { 0, 0, (float)in.w, (float)in.h, 0, 1 };
		const D3D12_RECT sc = { 0, 0, in.w, in.h };
		cl->RSSetViewports(1, &vp);
		cl->RSSetScissorRects(1, &sc);
		cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		cl->SetGraphicsRootSignature(drawn);
		cl->SetPipelineState(pso);
		for (int i = 0; i < draws; ++i) cl->DrawInstanced(3, 1, 0, 0);
		cl->SetPipelineState(count);
		cl->Dispatch(1, 1, 1);
		++shown;
		const auto from = std::chrono::steady_clock::now();
		run();
		ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
		change_states(cl, { { rt, TARGET, COPY_FROM } });
		bl.pResource = back;
		cl->CopyTextureRegion(&bl, 0, 0, 0, &tl, nullptr);
		run();
		Image o(in.w, in.h, 0);
		back->Map(0, nullptr, (void **)&p);
		for (int y = 0; y < in.h; ++y)
			for (int x = 0; x < in.w; ++x)
			{
				float *to = o.at(x, y);
				if (wide)
					for (int c = 0; c < 3; ++c) to[c] = half_value(((uint16_t *)(p + (size_t)y * pitch))[x * 4 + c]);
				else
				{
					const uint32_t q = ((uint32_t *)(p + (size_t)y * pitch))[x];
					to[0] = half_value((q & 2047) << 4);
					to[1] = half_value((q >> 11 & 2047) << 4);
					to[2] = half_value((q >> 22) << 5);
				}
			}
		back->Unmap(0, nullptr);
		for (IUnknown *u : std::initializer_list<IUnknown *>{ up, back }) u->Release();
		kept.push_back(rt);
		return o;
	}
	bool arguments_back()
	{
		ID3D12Resource *back = host(256, false);
		change_states(cl, { { counter, COMMON, COPY_FROM } });
		cl->CopyBufferRegion(back, 0, counter, 0, 4);
		run();
		uint32_t *n;
		back->Map(0, nullptr, (void **)&n);
		return *n == shown * 10203u;
	}

  private:
	ID3D12RootSignature *drawn = nullptr, *counted = nullptr;
	ID3D12PipelineState *count = nullptr;
	ID3D12CommandQueue *queue = nullptr;
	ID3D12CommandAllocator *memory = nullptr;
	ID3D12GraphicsCommandList *cl = nullptr;
	ID3D12Fence *fence = nullptr;
	ID3D12DescriptorHeap *heap = nullptr;
	ID3D12Resource *counter = nullptr;
	std::vector<ID3D12Resource *> kept;
	UINT64 done = 0;
	uint32_t shown = 0;

	ID3DBlob *code(const char *entry, const char *target)
	{
		ID3DBlob *b = nullptr, *e = nullptr;
		if (FAILED(g_compile(kHlsl, strlen(kHlsl), "t", nullptr, nullptr, entry, target, 0, 0, &b, &e)))
			puts((char *)e->GetBufferPointer()), exit(1);
		return b;
	}
	ID3D12PipelineState *pipeline(DXGI_FORMAT format)
	{
		D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
		g.pRootSignature = drawn;
		ID3DBlob *v = code("vs", "vs_5_0"), *p = code("ps", "ps_5_0");
		g.VS = { v->GetBufferPointer(), v->GetBufferSize() };
		g.PS = { p->GetBufferPointer(), p->GetBufferSize() };
		g.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
		g.SampleMask = ~0u;
		g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		g.NumRenderTargets = 1;
		g.RTVFormats[0] = format;
		g.SampleDesc.Count = 1;
		ID3D12PipelineState *s = nullptr;
		must(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&s), "pipeline");
		return s;
	}
	ID3D12Resource *host(UINT64 size, bool up)
	{
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC b = {};
		b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		b.Width = size;
		b.Height = b.DepthOrArraySize = b.MipLevels = 1;
		b.SampleDesc.Count = 1;
		b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource *r = nullptr;
		must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b,
				 up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
				 __uuidof(ID3D12Resource), (void **)&r),
			"buffer");
		return r;
	}
	void run()
	{
		cl->Close();
		ID3D12CommandList *l = cl;
		queue->ExecuteCommandLists(1, &l);
		queue->Signal(fence, ++done);
		while (fence->GetCompletedValue() < done) Sleep(0);
		memory->Reset();
		cl->Reset(memory, nullptr);
	}
};

static int g_bad = 0;
static void check(bool ok, const char *format, ...)
{
	va_list a;
	va_start(a, format);
	printf(ok ? "ok    " : "FAIL  ");
	vprintf(format, a);
	puts("");
	va_end(a);
	g_bad |= !ok;
}
static void set_star(float slider, int blades, float turn, float aperture)
{
	g_mv.starburst = slider;
	g_mv.blades = blades;
	g_mv.bladeRotation = turn;
	g_live.dof = { 2, 1, 1, 0.001f, 1 / aperture };
}
static float light_at(Image &a, Image &b, float x, float y, float dx, float dy, float reach = 8)
{
	float sum = 0;
	for (float k = -reach; k <= reach; k += 0.25f)
	{
		const int u = (int)floorf(x - dy * k), v = (int)floorf(y + dx * k);
		sum += (a.at(u, v)[1] - b.at(u, v)[1]) * 0.25f;
	}
	return sum;
}
static int full_memory(Game12 &g)
{
	for (DXGI_FORMAT format : { DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT })
		for (auto [w, h] : { std::pair{ 1280, 64 }, { 64, 1024 }, { 2560, 128 } })
			for (float turn : { 0.f, 20.f, 45.f })
			{
				Image lamp(w, h, 0.05f);
				lamp.lamp(w / 2, h / 2, 4, 400);
				set_star(8, 5, turn, 16);
				g.show(lamp, format);
				must(g.d->GetDeviceRemovedReason(), "graphics card");
			}
	puts("ok    pictures that fill their memory to the last byte");
	return 0;
}
static int picture_of(Game12 &g, char **a)
{
	FILE *f = fopen(a[1], "rb");
	uint32_t hd[4];
	if (!f || fread(hd, 4, 4, f) != 4) return 1;
	Image in(hd[0], hd[1], 0);
	std::vector<uint16_t> row(hd[0] * 4);
	fseek(f, 4096, SEEK_SET);
	for (int y = 0; y < in.h; ++y)
	{
		if (!fread(row.data(), 8, in.w, f)) return 1;
		for (int x = 0; x < in.w; ++x)
			for (int c = 0; c < 3; ++c) in.at(x, y)[c] = half_value(row[x * 4 + c]);
	}
	fclose(f);
	set_star(atof(a[3]), atoi(a[4]), atof(a[5]), atof(a[6]));
	Image o = g.show(in, DXGI_FORMAT_R16G16B16A16_FLOAT);
	double ms[2];
	for (int k = 0; k < 2; ++k) g.draws = k ? 41 : 1, g.show(in, DXGI_FORMAT_R16G16B16A16_FLOAT), ms[k] = g.ms;
	printf("%d x %d: %.2f ms a frame\n", in.w, in.h, (ms[1] - ms[0]) / 40);
	f = fopen(a[2], "wb");
	fwrite(o.rgb.data(), 4, o.rgb.size(), f);
	fclose(f);
	return 0;
}
int main(int argc, char **argv)
{
	g_log = stdout;
	g_mvReady = true;
	MH_Initialize();
	FILE *l = std::exchange(g_log, nullptr);
	const bool hooked = install_d3d12_hooks();
	g_log = l;
	if (!hooked) return puts("FAIL  hooks"), 1;
	g_compile = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	g_noteArgs = true;
	const bool full = argc == 2;
	Game12 g(argc < 7, !full);
	if (!stars_build(g.d, g_compile)) return 1;
	g_mv = MvSettings();
	if (argc >= 7) return picture_of(g, argv);
	if (full) return full_memory(g);

	const int W = 900, H = 720, X = 450, Y = 360;
	for (DXGI_FORMAT format : { DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT })
	{
		Image dark(W, H, 0.05f), lamp = dark;
		lamp.lamp(X - 2, Y - 2, 4, 400);
		set_star(0, 6, 0, 16);
		const int before = guard::g_calls;
		Image none = g.show(lamp, format);
		check(guard::g_calls - before < 20, "slider at 0: nothing runs");
		set_star(2, 0, 0, 16);
		check(g.show(lamp, format).rgb == none.rgb, "round aperture: the same picture");
		set_star(2, 6, 0, 16);
		Image black = g.show(dark, format), still = (set_star(0, 6, 0, 16), g.show(dark, format));
		check(black.rgb == still.rgb, "nothing brighter than white: the same picture");
		for (int blades : { 5, 6, 7, 8, 9 })
			for (float turn : { 0.f, 20.f })
			{
				set_star(8, blades, turn, 16);
				Image star = g.show(lamp, format);
				const int rays = blades % 2 ? 2 * blades : blades;
				float worst = 1, between = 0;
				for (int i = 0; i < rays; ++i)
				{
					const float step = 6.2831853f / rays, edge = 6.2831853f / blades / 2 + turn * 0.0174532925f,
								t = edge + i * step;
					for (float r : { 30.f, 80.f, 200.f })
					{
						const float want = 8 * 7.36e-5f * H / rays * 16 * 399 / ((r + 2) * (r + 2)),
									got = light_at(star, none, X + r * cosf(t), Y + r * sinf(t), cosf(t), sinf(t));
						worst = std::max(worst, std::max(got / want, want / fmaxf(got, 1e-9f)));
					}
					const float u = t + step / 2;
					between = fmaxf(
						between, star.at(X + (int)(200 * cosf(u)), Y + (int)(200 * sinf(u)))[1] - none.at(5, 5)[1]);
				}
				check(worst < (format == DXGI_FORMAT_R11G11B10_FLOAT ? 1.4f : 1.1f) && between < 0.002f,
					"%d blades turned by %g: %d rays, light off by %.0f %% at worst, %.4f between them", blades, turn,
					rays, 100 * (worst - 1), between);
			}
		set_star(4, 6, 0, 16);
		Image a = g.show(lamp, format);
		set_star(4, 6, 0, 2);
		Image b = g.show(lamp, format);
		const float n = light_at(a, none, X + 0.5f, Y + 60, 0, 1), m = light_at(b, none, X + 0.5f, Y + 60, 0, 1);
		check(fabsf(n / m - 8) < 0.8f || format == DXGI_FORMAT_R11G11B10_FLOAT, "aperture 16 against 2: %.1f times",
			n / m);
	}
	for (float r : { 0.1f, 0.3f })
	{
		float light[2];
		for (int k = 0; k < 2; ++k)
		{
			const int h = k ? 2160 : 720, w = h * 16 / 9;
			Image dark(w, h, 0.05f), lamp = dark;
			lamp.lamp(w / 2 - h / 180, h / 2 - h / 180, h / 90, 100);
			set_star(4, 6, 0, 16);
			Image star = g.show(lamp, DXGI_FORMAT_R16G16B16A16_FLOAT);
			light[k] = light_at(star, dark, w / 2, h * (0.5f + r), 0, 1, h / 60.f) / h;
		}
		check(fabsf(light[0] / light[1] - 1) < 0.1f, "ray at %.0f %% of the height: 720 lines %.3f of 2160 lines",
			100 * r, light[0] / light[1]);
	}
	check(g.arguments_back(), "the game's compute arguments are back after each pass");
	g_bad |= !guard::report();
	puts(g_bad ? "FAILED" : "ALL PASS");
	return g_bad;
}
