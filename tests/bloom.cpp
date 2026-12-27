#include "../src/PhotoBokeh.cpp"
#include "guard.h"
#include <dxgi1_4.h>
static int W = 1920, H = 1080, BW = 960, BH = 540, K = 1;
static const char *kHlsl = R"(
SamplerState smp : register(s0);
#ifdef PICTURE
Texture2D<float4> scene : register(t2); Texture2D<float4> soft : register(t1); cbuffer Step : register(b7) { float4 Size, Limit; };
float4 vs(uint id : SV_VertexID) : SV_Position { const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) }; return float4(p[id % 3], 0.5, 1); }
float4 ps(float4 q : SV_Position) : SV_Target
{
	if (PICTURE == 2)
	{
		float3 c = 0; for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) c += soft.SampleLevel(smp, q.xy * Size.zw + Size.xy * (x && y ? 1.7 : 1.75) * float2(x, y), 0).rgb;
		c /= 9; const float most = max(c.x, max(c.y, c.z)); return float4(c * min(1, Limit.z / max(most, 1e-7)), 1);
	}
	return PICTURE ? soft.Load(int3(q.xy, 0)) : scene.Load(int3(q.xy, 0));
}
#else
cbuffer COM : register(b6) { float Add; }; Texture2D<float4> pic : register(t0); RWTexture2D<float> o : register(u0);
[numthreads(1, 1, 1)] void cs(uint3 g : SV_DispatchThreadID) { o[g.xy] = o[g.xy] * 2 + Add + pic.Load(int3(g.xy, 0)).r; }
#endif
)";
static void must(HRESULT hr, const char *what) { if (FAILED(hr)) { printf("%s: %08lx\n", what, (unsigned long)hr); exit(1); } }
int main(int argc, char **argv)
{
	const bool game4k = argc > 1 && !strcmp(argv[1], "game"), small = argc > 1; if (game4k) W = 3840, H = 2160, BH = 576, K = 2; const DXGI_FORMAT FB = small ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT; const UINT bpp = small ? 4 : 8;
	g_log = stdout; g_mvReady = true; MH_Initialize(); { FILE *l = g_log; g_log = nullptr; const bool ok = install_d3d12_hooks(); g_log = l; if (!ok) { puts("hooks failed"); return 1; } }
	HMODULE dd = GetModuleHandleA("d3d12.dll"), dx = LoadLibraryA("dxgi.dll"); auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	ID3D12Debug *dbg = nullptr; if (SUCCEEDED(((PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(dd, "D3D12GetDebugInterface"))(__uuidof(ID3D12Debug), (void **)&dbg)) && dbg) dbg->EnableDebugLayer(); else puts("(no debug layer)");
	IDXGIFactory4 *f = nullptr; ((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(dx, "CreateDXGIFactory1"))(__uuidof(IDXGIFactory4), (void **)&f); IDXGIAdapter *ad = nullptr; f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
	ID3D12Device *d = nullptr; must(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d), "device"); g_device = d; guard::install(d);
	ID3D12InfoQueue *iq = nullptr; d->QueryInterface(__uuidof(ID3D12InfoQueue), (void **)&iq);
	auto code = [&](const char *entry, const char *prof, const char *pic) { const D3D_SHADER_MACRO m[] = { { pic ? "PICTURE" : "X", pic ? pic : "1" }, { nullptr, nullptr } }; ID3DBlob *c = nullptr, *e = nullptr; if (FAILED(comp(kHlsl, strlen(kHlsl), "t", m, nullptr, entry, prof, 0, 0, &c, &e))) { puts((char *)e->GetBufferPointer()); exit(1); } return std::vector<uint8_t>((uint8_t *)c->GetBufferPointer(), (uint8_t *)c->GetBufferPointer() + c->GetBufferSize()); };
	static char hash[2][13]; auto name = [&](const std::vector<uint8_t> &c, int k) { for (int i = 0; i < 6; ++i) snprintf(hash[k] + 2 * i, 3, "%02x", c[4 + i]); return hash[k]; };
	D3D12_DESCRIPTOR_RANGE r[3] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 7, 0, 0 } }; D3D12_ROOT_PARAMETER p[4] = {}; p[3].DescriptorTable = { 1, &r[2] };
	for (int i = 0; i < 2; ++i) p[i].DescriptorTable = { 1, &r[i] };
	p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[2].Constants = { 6, 0, 1 };
	D3D12_STATIC_SAMPLER_DESC ss = {}; ss.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; ss.MaxLOD = 100;
	D3D12_ROOT_SIGNATURE_DESC rd = { 4, p, 1, &ss, D3D12_ROOT_SIGNATURE_FLAG_NONE }; ID3DBlob *sb = nullptr; must(((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sb, nullptr), "sig"); ID3D12RootSignature *sig = nullptr; must(d->CreateRootSignature(0, sb->GetBufferPointer(), sb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&sig), "sig");
	auto cs = code("cs", "cs_5_1", nullptr); kMeterHash = name(cs, 0); kBloomHash = name(code("ps", "ps_5_1", "2"), 1);
	D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {}; cd.pRootSignature = sig; cd.CS = { cs.data(), cs.size() }; ID3D12PipelineState *expo = nullptr; must(d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&expo), "compute pipeline");
	auto pso = [&](const char *pic, DXGI_FORMAT fmt) { D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {}; g.pRootSignature = sig; auto v = code("vs", "vs_5_1", pic), q = code("ps", "ps_5_1", pic); g.VS = { v.data(), v.size() }; g.PS = { q.data(), q.size() }; g.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; g.SampleMask = ~0u; g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; g.NumRenderTargets = 1; g.RTVFormats[0] = fmt; g.SampleDesc.Count = 1; ID3D12PipelineState *s = nullptr; must(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&s), "pipeline"); g.VS = g.PS = {}; if (*pic != '2') g_slots[5].g = g; return s; };
	Slot &s = g_slots[5]; ID3D12PipelineState *orig = pso("0", DXGI_FORMAT_R16G16B16A16_FLOAT), *glow = pso("2", FB); s.twin[0] = pso("1", DXGI_FORMAT_R16G16B16A16_FLOAT); s.orig = orig; s.rootSig = sig; g_complete = true;
	auto texture = [&](int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES st, int mips) { D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = w; t.Height = h; t.DepthOrArraySize = 1; t.MipLevels = mips; t.Format = fmt; t.SampleDesc.Count = 1; t.Flags = fl; ID3D12Resource *x = nullptr; must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, st, nullptr, __uuidof(ID3D12Resource), (void **)&x), "texture"); return x; };
	auto host = [&](UINT64 n, bool up) { D3D12_HEAP_PROPERTIES hp = {}; hp.Type = up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; t.Width = n; t.Height = t.DepthOrArraySize = t.MipLevels = 1; t.SampleDesc.Count = 1; t.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; ID3D12Resource *x = nullptr; must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&x), "buffer"); return x; };
	const auto SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE; const auto F4 = DXGI_FORMAT_R32G32B32A32_FLOAT, FC = DXGI_FORMAT_R16G16B16A16_FLOAT;
	ID3D12CommandQueue *q = nullptr; D3D12_COMMAND_QUEUE_DESC qd = {}; d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q); ID3D12CommandAllocator *al = nullptr; d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al);
	ID3D12GraphicsCommandList *cl = nullptr; d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl); ID3D12Fence *fe = nullptr; d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe); UINT64 fv = 0;
	auto run = [&] { must(cl->Close(), "list"); ID3D12CommandList *l = cl; q->ExecuteCommandLists(1, &l); q->Signal(fe, ++fv); while (fe->GetCompletedValue() < fv) Sleep(0); al->Reset(); cl->Reset(al, nullptr); };
	auto turn = [&](ID3D12Resource *x, UINT sub, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER t = {}; t.Transition = { x, sub, a, b }; cl->ResourceBarrier(1, &t); };
	auto fill = [&](const std::vector<float> &v) { ID3D12Resource *t = texture(W, H, F4, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, 1); const UINT pitch = W * 16; ID3D12Resource *u = host((UINT64)pitch * H, true); uint8_t *m; u->Map(0, nullptr, (void **)&m); memcpy(m, v.data(), (size_t)pitch * H); u->Unmap(0, nullptr);
		D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; b.pResource = u; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint.Footprint = { F4, (UINT)W, (UINT)H, 1, pitch }; cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); turn(t, 0, D3D12_RESOURCE_STATE_COPY_DEST, SRV); return t; };

	const int R = 44 * K, L = game4k ? 3 : 6; const float power = game4k ? 16 : 1; auto person = [](int x, int y) { return abs(x / K - 900) < 170 && y / K > 250; };
	std::vector<float> sharp(W * H * 4), soft; for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { float *c = &sharp[(y * W + x) * 4]; const float v = person(x, y) ? ((x / 3 + y / 5) % 4 ? 0.012f : 0.05f) : 0.03f; c[0] = v * 1.2f; c[1] = v; c[2] = v * 0.9f; c[3] = 1; }
	soft = sharp; const float lamp[3][3] = { { 30, 6, 24 }, { 5, 26, 28 }, { 24, 18, 5 } };
	for (int k = 0; k < 60; ++k)
	{
		const int cx = (60 + (k * 773) % 1800) * K, cy = (60 + (k * 419) % 960) * K; if (person(cx, cy) || person(cx - 6, cy) || person(cx + 6, cy)) continue; const float *l = lamp[k % 3];
		for (int y = -R; y <= R; ++y) for (int x = -R; x <= R; ++x)
		{
			const int u = cx + x, v = cy + y; if (u < 0 || v < 0 || u >= W || v >= H) continue; float *a = &sharp[(v * W + u) * 4], *b = &soft[(v * W + u) * 4];
			if (abs(x) < L && abs(y) < L) for (int c = 0; c < 3; ++c) a[c] = l[c] * power;
			if (x * x + y * y <= R * R && !person(u, v)) for (int c = 0; c < 3; ++c) b[c] = fmaxf(b[c], l[c] * 0.4f);
		}
	}
	std::vector<float> spark = sharp; for (int y = 140 * K; y < 160 * K; ++y) for (int x = 880 * K; x < 920 * K; ++x) for (int c = 0; c < 3; ++c) spark[(y * W + x) * 4 + c] = 4000;
	ID3D12Resource *tSharp = fill(sharp), *tSoft = fill(soft), *tSpark = fill(spark), *rt = texture(W, H, FC, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, RT, 1), *bl = texture(BW * 2, BH * 2, FB, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, RT, 3), *map = texture(16, 16, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, 1);
	const UINT bp = (BW * bpp + 255) & ~255u; ID3D12Resource *backB = host((UINT64)bp * BH, false), *backC = host((UINT64)W * 8 * H, false), *backM = host(256 * 16, false); run();
	ID3D12DescriptorHeap *hs = nullptr, *hr = nullptr; D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 24, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 }; d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&hs); hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 }; d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&hr);
	const UINT step = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV), rstep = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); const D3D12_CPU_DESCRIPTOR_HANDLE c0 = hs->GetCPUDescriptorHandleForHeapStart(), r0 = hr->GetCPUDescriptorHandleForHeapStart(); const D3D12_GPU_DESCRIPTOR_HANDLE g0 = hs->GetGPUDescriptorHandleForHeapStart();
	auto at = [&](int i) { return D3D12_CPU_DESCRIPTOR_HANDLE{ c0.ptr + i * step }; }; auto gat = [&](int i) { return D3D12_GPU_DESCRIPTOR_HANDLE{ g0.ptr + i * step }; }; auto rtv = [&](int i) { return D3D12_CPU_DESCRIPTOR_HANDLE{ r0.ptr + i * rstep }; };
	d->CreateRenderTargetView(rt, nullptr, rtv(0)); D3D12_RENDER_TARGET_VIEW_DESC rv = {}; rv.Format = FB; rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D; rv.Texture2D.MipSlice = 1; d->CreateRenderTargetView(bl, &rv, rtv(1)); rv.Texture2D.MipSlice = 2; d->CreateRenderTargetView(bl, &rv, rtv(2));
	for (int k = 0; k < 4; ++k) for (int i = 0; i < 4; ++i) d->CreateShaderResourceView(k < 2 ? (i == 1 ? tSoft : k ? tSpark : tSharp) : k == 2 ? rt : tSharp, nullptr, at(k * 4 + i));
	d->CreateUnorderedAccessView(map, nullptr, nullptr, at(16));
	{ FILE *l = g_log; g_log = nullptr; meter_build(d, comp); g_log = l; } bloom_build(d, comp); if (!g_bloom.cs.load() || g_bloom.broken) { puts("not built"); return 1; }

	ID3D12Resource *up = host(512, true); float *cb = nullptr; up->Map(0, nullptr, (void **)&cb); const float limit = game4k ? 49 : small ? 1000 : 10; for (int k = 0; k < 2; ++k) { const float c[8] = { 1.f / W, 1.f / H, 1.f / (BW >> k), 1.f / (BH >> k), 0, 0, limit, 0 }; memcpy(cb + k * 64, c, sizeof c); }
	std::vector<float> got(BW * BH * 3), pic(W * H * 3); float mark = 0;
	auto un = [&](const uint8_t *m, bool small_, float *o) { auto half = [](uint32_t h) { const uint32_t e = h >> 10 & 31, x = h & 1023; return (float)(e ? ldexp(1024 + x, (int)e - 25) : ldexp(x, -24)); }; if (small_) { const uint32_t v = *(const uint32_t *)m; o[0] = half((v & 0x7ff) << 4); o[1] = half((v >> 11 & 0x7ff) << 4); o[2] = half((v >> 22) << 5); } else for (int c = 0; c < 3; ++c) o[c] = half(((const uint16_t *)m)[c]); };
	auto copy = [&](ID3D12Resource *from, UINT sub, DXGI_FORMAT fm, UINT w, UINT h, UINT pitch, ID3D12Resource *to) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = to; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint.Footprint = { fm, w, h, 1, pitch }; b.pResource = from; b.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; b.SubresourceIndex = sub; cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); };
	auto frame = [&](int from) {
		g_noteArgs = true; run(); ID3D12DescriptorHeap *hh = hs; cl->SetDescriptorHeaps(1, &hh); cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); cl->SetGraphicsRootSignature(sig);
		cl->SetPipelineState(expo); cl->SetComputeRootSignature(sig); cl->SetComputeRootDescriptorTable(0, gat(12)); cl->SetComputeRootDescriptorTable(1, gat(16)); const float add = 0.25f; cl->SetComputeRoot32BitConstants(2, 1, &add, 0);
		auto draw = [&](int target, int w, int h, int table, ID3D12PipelineState *ps) { const D3D12_CPU_DESCRIPTOR_HANDLE o = rtv(target); const D3D12_VIEWPORT vp = { 0, 0, (float)w, (float)h, 0, 1 }; const D3D12_RECT sc = { 0, 0, w, h }; cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sc); cl->OMSetRenderTargets(1, &o, FALSE, nullptr); cl->SetGraphicsRootDescriptorTable(0, gat(table)); if (target) { const D3D12_CONSTANT_BUFFER_VIEW_DESC v = { up->GetGPUVirtualAddress() + (target - 1) * 256, 256 }; d->CreateConstantBufferView(&v, at(16 + target)); cl->SetGraphicsRootDescriptorTable(3, gat(16 + target)); } cl->SetPipelineState(ps); cl->DrawInstanced(3, 1, 0, 0); };
		draw(0, W, H, from * 4, orig); turn(rt, 0, RT, SRV); draw(1, BW, BH, 8, glow); draw(2, BW / 2, BH / 2, 8, glow);
		g_meter.on = false; cl->SetPipelineState(expo); cl->Dispatch(16, 16, 1); g_meter.on = true;
		turn(rt, 0, SRV, SRC); turn(bl, 1, RT, SRC); turn(map, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, SRC); copy(rt, 0, FC, W, H, W * 8, backC); copy(bl, 1, FB, BW, BH, bp, backB); copy(map, 0, DXGI_FORMAT_R32_FLOAT, 16, 16, 256, backM);
		turn(rt, 0, SRC, RT); turn(bl, 1, SRC, RT); turn(map, 0, SRC, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); run();
		uint8_t *m; backB->Map(0, nullptr, (void **)&m); for (int y = 0; y < BH; ++y) for (int x = 0; x < BW; ++x) un(m + y * bp + x * bpp, small, &got[(y * BW + x) * 3]); backB->Unmap(0, nullptr);
		backC->Map(0, nullptr, (void **)&m); for (int q2 = 0; q2 < W * H; ++q2) un(m + q2 * 8, false, &pic[q2 * 3]); backC->Unmap(0, nullptr); backM->Map(0, nullptr, (void **)&m); mark = ((float *)m)[0]; backM->Unmap(0, nullptr); };
	struct Haze { double c[4][3]; };
	auto haze_at = [&](const std::vector<float> &v, bool lamps) { Haze h = {}; const int px[4][2] = { { lamps ? 30 : 400, lamps ? 85 : 170 }, { lamps ? 416 : 500, lamps ? 60 : 200 }, { lamps ? 803 : 450, lamps ? 300 : 320 }, { lamps ? 200 : 380, 450 } }; for (int i = 0; i < 4; ++i) for (double sg : { lamps ? 45. : 25., 60., 130. }) { double all = 0, sum[3] = {}; for (int y = 0; y < BH; y += 1) for (int x = 0; x < BW; x += 1) { const double e = exp(-((x - px[i][0]) * (x - px[i][0]) + (y * 540. / BH - px[i][1]) * (y * 540. / BH - px[i][1])) / (2 * sg * sg)); all += e; for (int c = 0; c < 3; ++c) sum[c] += e * v[(y * BW + x) * 3 + c]; } for (int c = 0; c < 3; ++c) h.c[i][c] += sum[c] / all / 3; } return h; };
	auto haze = [&](const std::vector<float> &v) { return haze_at(v, false); };
	auto span = [&](const Haze &a, const Haze &b, double &lo, double &hi) { lo = 1e9; hi = 0; for (int i = 0; i < 4; ++i) for (int c = 0; c < 3; ++c) { const double k = a.c[i][c] / b.c[i][c]; lo = fmin(lo, k); hi = fmax(hi, k); } };
	int bad = 0; auto test = [&](bool ok, const char *name_) { printf("%s %s\n", ok ? "ok  " : "FAIL", name_); bad += !ok; };
	g_mv.gain = g_mv.boost = 8; g_mv.maxRadius = 80; g_mv.strength = 4; g_dofInfo.focus = 2; g_dofInfo.coc = 1; g_dofInfo.scale = 8.64f; g_dofInfo.farSlope = 0.2f; g_dofInfo.ndcPerTexel = 2.f / BH;
	g_dofAt = 1; { auto *keep = g_bloom.game[0].exchange(nullptr); frame(0); const std::vector<float> none = got; g_bloom.on = false; frame(0); test(none == got && !g_bloom.broken, "glow pass not found: everything else works as before"); g_bloom.on = true; g_bloom.game[0] = keep; }
	frame(0); test(g_bloom.cap == limit && fabsf(g_bloom.from - W) < 1, "the glow's own brightness limit and source size are read");
	for (const float gain : { 0.f, 8.f }) { g_mv.gain = g_mv.boost = gain; g_bloom.on = true; if (gain) g_gate = false; frame(0); const std::vector<float> a = got; g_bloom.on = false; frame(0); test(a == got, gain ? "outside Photo Mode: the game's own glow" : "Highlight boost 0: the glow stays the game's"); g_gate = true; g_bloom.on = true; }
	g_enabled = false; frame(0); { const std::vector<float> a = got; g_bloom.on = false; frame(0); test(a == got, "mod off: the game's own glow"); g_bloom.on = true; } const Haze game = haze(got); const std::vector<float> first = got; const float mark0 = mark;
	g_enabled = true; g_bloom.on = false; frame(0); const Haze was = haze(got); const std::vector<float> plain = got, shown = pic; const float mark1 = mark;
	g_bloom.on = true; frame(0); const Haze now = haze(got); const std::vector<float> fixed = got; const float mark2 = mark; const bool same = shown == pic;
	double lo, hi, lo2, hi2, lo4, hi4; span(haze_at(fixed, true), haze_at(first, true), lo4, hi4); printf("light around the lamps, times the game's: %.2f to %.2f\n", lo4, hi4); test(lo4 > 0.8 && hi4 < 1.2, "lamps keep the halo they have in the game"); span(was, game, lo, hi); span(now, game, lo2, hi2); printf("light spread over the person, times the game's: without the fix %.1f to %.1f, with it %.2f to %.2f\n", lo, hi, lo2, hi2);
	test(lo > 3, "the test picture shows the defect"); test(lo2 > 0.8 && hi2 < 1.1, "glow over the person as in the game"); test(same, "the picture itself is not changed");
	{
		double was_ = 0, step[5]; const float keep[5] = { 0, 0.25f, 0.5f, 0.75f, 1 }; bool rises = true, even = true; std::vector<float> end[2];
		for (int i = 0; i < 5; ++i) { g_bloom.keep = keep[i]; frame(0); const Haze h = haze(got); step[i] = 0; for (auto &p2 : h.c) for (double c : p2) step[i] += c; rises &= !i || step[i] > was_ * 1.05; was_ = step[i]; if (i % 4 == 0) end[i / 4] = got; }
		for (int i = 0; i < 5; ++i) even &= fabs((step[i] - step[0]) / (step[4] - step[0]) - keep[i]) < 0.02;
		printf("Dreamy glow 0, 0.25, 0.5, 0.75, 1: light over the person %.1f %.1f %.1f %.1f %.1f times\n", 1., step[1] / step[0], step[2] / step[0], step[3] / step[0], step[4] / step[0]);
		test(end[0] == fixed, "Dreamy glow 0: the clean picture, to the bit"); test(end[1] == plain, "Dreamy glow 1: the same as without the correction (1.3.1), to the bit"); test(rises && even, "Dreamy glow rises evenly in between"); g_bloom.keep = 0;
	}
	double most = 0; for (int y = 135 * BH / 540; y < BH; ++y) for (int x = 380; x < 520; ++x) for (int c = 0; c < 3; ++c) { const int k = (y * BW + x) * 3 + c; most = fmax(most, fabs(fixed[k] - plain[k]) / plain[k]); } printf("sharp person, own glow changed by at most %.2f %%\n", most * 100); test(most < 0.03, "sharp things keep their own glow");
	const float add0 = mark1 - 2 * mark0; test(add0 > 0.1 && fabs(mark2 - 2 * mark1 - add0) < 1e-3, "the game's root arguments are back");
	g_run = true; g_photoAt = GetTickCount64(); g_mv.lag = 0; for (int n = 0; n < kFrames; ++n) { g_frames.num = 1; g_frames.idx[0] = n; if (n == 0 || n > 20) frame(n < kLens ? 0 : 1); }
	double lo3, hi3; span(haze(got), game, lo3, hi3); printf("photo, a spark in the last frame: %.2f to %.2f\n", lo3, hi3); test(hi3 < 1.1 && lo3 > 0.8, "a photo uses the average of its frames");
	{ const Haze clean = haze(got); g_bloom.keep = 0.5f; frame(1); const Haze half = haze(got); g_bloom.keep = 1; frame(1); const Haze full = haze(got); double a = 0, b = 0, c2 = 0; for (int i = 0; i < 4; ++i) for (int c = 0; c < 3; ++c) a += clean.c[i][c], b += half.c[i][c], c2 += full.c[i][c]; test(fabs((b - a) / (c2 - a) - 0.5) < 0.02, "a photo gets the same share as the live view"); g_bloom.keep = 0; }
	for (const int wait : { 0, 1100 })
	{
		ID3D12Resource *old = g_bloom.pic; const ULONG held = old->AddRef(); frame(1); const std::vector<float> good = got; g_bloom.picSize = 1; g_bloom.used = GetTickCount64() - wait; frame(1); old->AddRef();
		test(g_bloom.pic != old && got == good, "another picture size: the glow is right from the first frame"); test(old->Release() == held, "the old buffer lives on until the graphics card is done with it"); old->Release();
	}
	if (iq) { int e = 0; for (UINT64 i = 0; i < iq->GetNumStoredMessages(); ++i) { SIZE_T n = 0; iq->GetMessage(i, nullptr, &n); std::vector<char> b(n); auto *m = (D3D12_MESSAGE *)b.data(); iq->GetMessage(i, m, &n); if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && e++ < 8) puts(m->pDescription); } test(!e, "no Direct3D errors"); }
	bad += !guard::report(); puts(bad ? "FAILED" : "ALL PASS"); fflush(stdout); TerminateProcess(GetCurrentProcess(), bad ? 1 : 0);
}
