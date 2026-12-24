// The exposure fix (src/Meter.h) through the plugin's own Direct3D hooks on Windows' software renderer. A picture with small lights is
// drawn by a stand-in for the composite, sharp and blurred; the exposure pass then runs like in the game.
//  - blurred picture, our pass: the same average brightness as the game's pass gives for the sharp picture
//  - the game's own pass right after: unchanged, so its root arguments are back
//  - no sharp picture lately, or the switch off: the game's pass runs
// With a path to the game's own shader (not part of this repository) as argument that one is used, else a copy written from it.
#include "../src/PhotoBokeh.cpp"
#include <dxgi1_4.h>
static const int W = 1920, H = 1080;
static const char *kHlsl = R"(
SamplerState smp : register(s0);
#ifdef PICTURE
Texture2D<float4> scene : register(t2); Texture2D<float4> soft : register(t1);
float4 vs(uint id : SV_VertexID) : SV_Position { const float2 p[3] = { float2(-1, 3), float2(3, -1), float2(-1, -1) }; return float4(p[id % 3], 0.5, 1); }
float4 ps(float4 q : SV_Position) : SV_Target { return PICTURE ? soft.Load(int3(q.xy, 0)) : scene.Load(int3(q.xy, 0)); }
#else
cbuffer COM : register(b6) { float2 Scale, Offset; float Warp, Gain; };
Texture2D<float4> pic : register(t0); Texture2D<float> factor : register(t1); Texture2D<float> mask : register(t2);
struct E { float a, b, c, d, e, f, g; }; StructuredBuffer<E> expo : register(t3); RWTexture2D<float> o : register(u0);
[numthreads(64, 1, 1)] void cs(uint3 g : SV_GroupID, uint i : SV_GroupIndex)
{
	const uint2 id = g.xy * 8 + uint2(i >> 1 & 7, (i & 1) | (i >> 3 & 6)); const float2 p = (id * Scale + Offset) * 2 - 1;
	const float2 uv = saturate((p * exp2(log2(sqrt(dot(p, p))) * Warp) + p) * 0.25 / sqrt(exp2(Warp * 0.5)) + 0.5);
	if (mask.SampleLevel(smp, uv, 0) >= 0.9) { o[id] = 0; return; }
	const float3 c = pic.SampleLevel(smp, uv, 0, int2(-2, -1)).rgb + pic.SampleLevel(smp, uv, 0).rgb + pic.SampleLevel(smp, uv, 0, int2(2, 1)).rgb;
	o[id] = max(0, Gain / 3 * factor.SampleLevel(smp, uv, 0) * dot(c, float3(0.2126, 0.7152, 0.0722))) * expo[0].d;
}
#endif
)";
static void must(HRESULT hr, const char *what) { if (FAILED(hr)) { printf("%s: %08lx\n", what, (unsigned long)hr); exit(1); } }
int main(int argc, char **argv)
{
	g_log = stdout; g_mvReady = true; MH_Initialize(); { FILE *l = g_log; g_log = nullptr; const bool ok = install_d3d12_hooks(); g_log = l; if (!ok) { puts("hooks failed"); return 1; } }
	HMODULE dd = GetModuleHandleA("d3d12.dll"), dx = LoadLibraryA("dxgi.dll"); auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	ID3D12Debug *dbg = nullptr; if (SUCCEEDED(((PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(dd, "D3D12GetDebugInterface"))(__uuidof(ID3D12Debug), (void **)&dbg)) && dbg) dbg->EnableDebugLayer(); else puts("(no debug layer)");
	IDXGIFactory4 *f = nullptr; ((HRESULT(WINAPI *)(REFIID, void **))GetProcAddress(dx, "CreateDXGIFactory1"))(__uuidof(IDXGIFactory4), (void **)&f); IDXGIAdapter *ad = nullptr; f->EnumWarpAdapter(__uuidof(IDXGIAdapter), (void **)&ad);
	ID3D12Device *d = nullptr; must(((PFN_D3D12_CREATE_DEVICE)GetProcAddress(dd, "D3D12CreateDevice"))(ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&d), "device"); g_device = d;
	ID3D12InfoQueue *iq = nullptr; d->QueryInterface(__uuidof(ID3D12InfoQueue), (void **)&iq);
	auto code = [&](const char *entry, const char *prof, const char *pic) { const D3D_SHADER_MACRO m[] = { { pic ? "PICTURE" : "X", pic ? pic : "1" }, { nullptr, nullptr } }; ID3DBlob *c = nullptr, *e = nullptr; if (FAILED(comp(kHlsl, strlen(kHlsl), "t", m, nullptr, entry, prof, 0, 0, &c, &e))) { puts((char *)e->GetBufferPointer()); exit(1); } return std::vector<uint8_t>((uint8_t *)c->GetBufferPointer(), (uint8_t *)c->GetBufferPointer() + c->GetBufferSize()); };
	// one signature like the game's: tables for t0..t3 and u0, a constant buffer, a static sampler
	D3D12_DESCRIPTOR_RANGE r[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 } }; D3D12_ROOT_PARAMETER p[4] = {};
	for (int i = 0; i < 2; ++i) p[i].DescriptorTable = { 1, &r[i] };
	p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[2].Descriptor.ShaderRegister = 6; p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[3].Constants = { 9, 0, 2 };
	D3D12_STATIC_SAMPLER_DESC ss = {}; ss.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; ss.MaxLOD = 100;
	D3D12_ROOT_SIGNATURE_DESC rd = { 4, p, 1, &ss, D3D12_ROOT_SIGNATURE_FLAG_NONE }; ID3DBlob *sb = nullptr; must(((PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(dd, "D3D12SerializeRootSignature"))(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sb, nullptr), "sig"); ID3D12RootSignature *sig = nullptr; must(d->CreateRootSignature(0, sb->GetBufferPointer(), sb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&sig), "sig");
	// the exposure pass
	std::vector<uint8_t> cs; if (argc > 1) if (FILE *q = fopen(argv[1], "rb")) { cs.resize(1 << 20); cs.resize(fread(cs.data(), 1, cs.size(), q)); fclose(q); }
	static char hash[13]; const bool real = !cs.empty(); if (!real) { cs = code("cs", "cs_5_1", nullptr); for (int i = 0; i < 6; ++i) snprintf(hash + 2 * i, 3, "%02x", cs[4 + i]); kMeterHash = hash; }
	D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {}; cd.pRootSignature = sig; cd.CS = { cs.data(), cs.size() }; ID3D12PipelineState *expo = nullptr; must(d->CreateComputePipelineState(&cd, __uuidof(ID3D12PipelineState), (void **)&expo), "exposure pipeline"); if (g_meter.orig != expo) { puts("not recognised"); return 1; }
	// stand-ins for the composite: as the game made it, and ours, which draws the blurred picture
	auto pso = [&](const char *pic) { D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {}; g.pRootSignature = sig; auto v = code("vs", "vs_5_1", pic), q = code("ps", "ps_5_1", pic); g.VS = { v.data(), v.size() }; g.PS = { q.data(), q.size() }; g.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; g.SampleMask = ~0u; g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; g.NumRenderTargets = 1; g.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT; g.SampleDesc.Count = 1; ID3D12PipelineState *s = nullptr; must(d->CreateGraphicsPipelineState(&g, __uuidof(ID3D12PipelineState), (void **)&s), "pipeline"); g.VS = g.PS = {}; g_slots[5].g = g; return s; };
	Slot &s = g_slots[5]; ID3D12PipelineState *orig = pso("0"); s.twin[0] = pso("1"); s.orig = orig; s.rootSig = sig; g_complete = true;
	auto texture = [&](int w, int h, DXGI_FORMAT fmt, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES st) { D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = w; t.Height = h; t.DepthOrArraySize = t.MipLevels = 1; t.Format = fmt; t.SampleDesc.Count = 1; t.Flags = fl; ID3D12Resource *x = nullptr; must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, st, nullptr, __uuidof(ID3D12Resource), (void **)&x), "texture"); return x; };
	auto host = [&](UINT64 n, bool up) { D3D12_HEAP_PROPERTIES hp = {}; hp.Type = up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; t.Width = n; t.Height = t.DepthOrArraySize = t.MipLevels = 1; t.SampleDesc.Count = 1; t.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; ID3D12Resource *x = nullptr; must(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&x), "buffer"); return x; };
	const auto SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; const auto F4 = DXGI_FORMAT_R32G32B32A32_FLOAT, F1 = DXGI_FORMAT_R32_FLOAT;
	ID3D12CommandQueue *q = nullptr; D3D12_COMMAND_QUEUE_DESC qd = {}; d->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&q); ID3D12CommandAllocator *al = nullptr; d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&al);
	ID3D12GraphicsCommandList *cl = nullptr; d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl); ID3D12Fence *fe = nullptr; d->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fe); UINT64 fv = 0;
	auto run = [&] { must(cl->Close(), "list"); ID3D12CommandList *l = cl; q->ExecuteCommandLists(1, &l); q->Signal(fe, ++fv); while (fe->GetCompletedValue() < fv) Sleep(0); al->Reset(); cl->Reset(al, nullptr); };
	auto turn = [&](ID3D12Resource *x, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER t = {}; t.Transition = { x, 0, a, b }; cl->ResourceBarrier(1, &t); };
	auto fill = [&](int w, int h, DXGI_FORMAT fmt, const std::vector<float> &v) { ID3D12Resource *t = texture(w, h, fmt, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST); const UINT row = (UINT)(v.size() / h * 4), pitch = (row + 255) & ~255u; ID3D12Resource *u = host((UINT64)pitch * h, true); uint8_t *m; u->Map(0, nullptr, (void **)&m); for (int y = 0; y < h; ++y) memcpy(m + (size_t)y * pitch, (const uint8_t *)v.data() + (size_t)y * row, row); u->Unmap(0, nullptr);
		D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; b.pResource = u; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint.Footprint = { fmt, (UINT)w, (UINT)h, 1, pitch }; cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); turn(t, D3D12_RESOURCE_STATE_COPY_DEST, SRV); return t; };
	// night: dark with noise, small bright lamps; blurred = box of 81 pixels
	std::vector<float> sharp(W * H * 4), soft(W * H * 4); { std::vector<double> sum((W + 1) * (H + 1) * 3);
		for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const uint32_t h = (x / 6 * 73856093u ^ y / 6 * 19349663u) * 2654435761u; const bool lamp = (h >> 8) % 211 == 0; float *c = &sharp[(y * W + x) * 4]; for (int k = 0; k < 3; ++k) c[k] = lamp ? 6.f + k : 0.01f + 0.02f * ((h >> (12 + k)) % 16) / 16; c[3] = 1; }
		for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int k = 0; k < 3; ++k) sum[((y + 1) * (W + 1) + x + 1) * 3 + k] = sharp[(y * W + x) * 4 + k] + sum[(y * (W + 1) + x + 1) * 3 + k] + sum[((y + 1) * (W + 1) + x) * 3 + k] - sum[(y * (W + 1) + x) * 3 + k];
		for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { const int x0 = x > 40 ? x - 40 : 0, y0 = y > 40 ? y - 40 : 0, x1 = x + 41 < W ? x + 41 : W, y1 = y + 41 < H ? y + 41 : H; for (int k = 0; k < 3; ++k) soft[(y * W + x) * 4 + k] = (float)((sum[(y1 * (W + 1) + x1) * 3 + k] - sum[(y0 * (W + 1) + x1) * 3 + k] - sum[(y1 * (W + 1) + x0) * 3 + k] + sum[(y0 * (W + 1) + x0) * 3 + k]) / ((x1 - x0) * (y1 - y0))); soft[(y * W + x) * 4 + 3] = 1; } }
	std::vector<float> fac(64 * 64), msk(64 * 64); for (int i = 0; i < 4096; ++i) { fac[i] = 0.5f + (i % 64) / 128.f; msk[i] = i / 64 < 6 ? 1.f : 0.f; }
	ID3D12Resource *tSharp = fill(W, H, F4, sharp), *tSoft = fill(W, H, F4, soft), *tFac = fill(64, 64, F1, fac), *tMsk = fill(64, 64, F1, msk), *rt = texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET), *map = texture(256, 256, F1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), *back = host(1024 * 256, false), *cb = host(256, true), *ex = host(256, true);
	run(); { float *m; cb->Map(0, nullptr, (void **)&m); const float v[6] = { 1 / 256.f, 1 / 256.f, 0.5f / 256, 0.5f / 256, 0.6f, 1.5f }; memcpy(m, v, 24); ex->Map(0, nullptr, (void **)&m); for (int i = 0; i < 7; ++i) m[i] = 1 + i; }
	ID3D12DescriptorHeap *hs = nullptr, *hr = nullptr; D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 16, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 }; d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&hs); hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 }; d->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&hr);
	const UINT step = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); const D3D12_CPU_DESCRIPTOR_HANDLE c0 = hs->GetCPUDescriptorHandleForHeapStart(), rtv = hr->GetCPUDescriptorHandleForHeapStart(); const D3D12_GPU_DESCRIPTOR_HANDLE g0 = hs->GetGPUDescriptorHandleForHeapStart(); auto at = [&](int i) { return D3D12_CPU_DESCRIPTOR_HANDLE{ c0.ptr + i * step }; }; auto gat = [&](int i) { return D3D12_GPU_DESCRIPTOR_HANDLE{ g0.ptr + i * step }; };
	d->CreateRenderTargetView(rt, nullptr, rtv); d->CreateShaderResourceView(rt, nullptr, at(0)); d->CreateShaderResourceView(tFac, nullptr, at(1)); d->CreateShaderResourceView(tMsk, nullptr, at(2)); D3D12_SHADER_RESOURCE_VIEW_DESC sv = {}; sv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Buffer = { 0, 1, 28, D3D12_BUFFER_SRV_FLAG_NONE }; d->CreateShaderResourceView(ex, &sv, at(3)); d->CreateUnorderedAccessView(map, nullptr, nullptr, at(4));
	d->CreateShaderResourceView(tSharp, nullptr, at(8)); d->CreateShaderResourceView(tSoft, nullptr, at(9)); d->CreateShaderResourceView(tSharp, nullptr, at(10)); d->CreateShaderResourceView(tFac, nullptr, at(11));

	meter_build(d, comp); if (!g_meter.twin.load() || g_meter.broken) { puts("not built"); return 1; }
	std::vector<float> got(65536);
	auto read = [&] { turn(map, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = back; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint.Footprint = { F1, 256, 256, 1, 1024 }; b.pResource = map; b.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; cl->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); turn(map, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); run(); float *m; back->Map(0, nullptr, (void **)&m); memcpy(got.data(), m, 262144); back->Unmap(0, nullptr); };
	auto level = [&](int &zero) { double l = 0; int n = 0; zero = 0; for (float v : got) if (v > 0) { l += log2(v); ++n; } else ++zero; return l / (n ? n : 1); };       // the game's measure: average of the logarithm
	// one frame: composite (blurred with the mod on), then the exposure pass, `times` times without binding anything again
	auto frame = [&](bool draw, int times) {
		g_noteArgs = meter_wanted(); run(); ID3D12DescriptorHeap *hh = hs; cl->SetDescriptorHeaps(1, &hh);
		if (draw)
		{
			const D3D12_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 }; const D3D12_RECT sc = { 0, 0, W, H }; cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sc); cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr); cl->SetGraphicsRootSignature(sig); cl->SetGraphicsRootDescriptorTable(0, gat(8)); cl->SetPipelineState(orig); cl->DrawInstanced(3, 1, 0, 0);
		}
		turn(rt, D3D12_RESOURCE_STATE_RENDER_TARGET, SRV); cl->SetPipelineState(expo); cl->SetComputeRootSignature(sig); cl->SetComputeRootDescriptorTable(0, gat(0)); cl->SetComputeRootDescriptorTable(1, gat(4)); cl->SetComputeRootConstantBufferView(2, cb->GetGPUVirtualAddress());
		for (int i = 0; i < times; ++i) { D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; b.UAV.pResource = map; cl->ResourceBarrier(1, &b); cl->Dispatch(32, 32, 1); }
		turn(rt, SRV, D3D12_RESOURCE_STATE_RENDER_TARGET); read(); };
	int bad = 0, z0, z1, z2, z3, z4, z5;
	auto test = [&](bool ok, const char *name) { printf("%s %s\n", ok ? "ok  " : "FAIL", name); bad += !ok; };
	g_enabled = false; frame(true, 1); const double vanilla = level(z0); std::vector<float> ref = got;                     // mod off: sharp picture, the game's pass
	g_enabled = true; g_meter.on = false; frame(true, 1); const double blurred = level(z1);                                // the defect
	g_meter.on = true; frame(true, 1); const double fixed = level(z2); double worst = 0; int same = 0; for (size_t i = 0; i < got.size(); ++i) same += fabsf(got[i] - ref[i]) <= 0.02f * ref[i];
	for (int i = 0; i < 6; ++i) frame(false, 1); const double stale = level(z3);                                            // no sharp picture for a while
	frame(true, 1); g_meter.on = false; frame(false, 1); const double off = level(z4); g_meter.on = true; frame(true, 6); const double again = level(z5);   // from the 5th on the game's pass, with the arguments it bound before ours
	printf("%s shader; average brightness in stops against the sharp picture: blurred %+.2f, ours %+.3f, no picture %+.2f, off %+.2f, back to the game's pass %+.2f; same places %.1f %%\n", real ? "the game's" : "copied", blurred - vanilla, fixed - vanilla, stale - vanilla, off - vanilla, again - vanilla, same / 655.36);
	test(blurred - vanilla > 0.5, "the test picture shows the defect"); test(fabs(fixed - vanilla) < 0.03, "ours measures the sharp picture"); test(z2 == z0 && z0 > 0, "the game's mask is kept");
	test(fabs(stale - blurred) < 1e-6 && fabs(off - blurred) < 1e-6, "without a sharp picture, or switched off: the game's pass"); test(fabs(again - blurred) < 1e-6 && z5 == z1, "the game's root arguments are back");
	if (iq) { int e = 0; for (UINT64 i = 0; i < iq->GetNumStoredMessages(); ++i) { SIZE_T n = 0; iq->GetMessage(i, nullptr, &n); std::vector<char> b(n); auto *m = (D3D12_MESSAGE *)b.data(); iq->GetMessage(i, m, &n); if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && e++ < 8) puts(m->pDescription); } test(!e, "no Direct3D errors"); }
	(void)worst; puts(bad ? "FAILED" : "ALL PASS"); fflush(stdout); TerminateProcess(GetCurrentProcess(), bad ? 1 : 0);
}
