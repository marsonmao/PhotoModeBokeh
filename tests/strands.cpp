#include "../src/PhotoBokeh.cpp"
#include <d3d11.h>
#include <algorithm>
static const int W = 960, H = 576, S = 5; static const float RL = 57, FOCUS = 1.898f, FAR_Z = 40;
static float kHair[3] = { 0.022f, 0.016f, 0.014f }; static float g_lamp = 1; static bool g_blond = false;
static int g_scene = 0; static bool g_same = false; static int g_frame = 0; static float g_shift = 0; static bool g_unlit = false; static int g_hard = -1; static bool g_sign = false; static float g_tint = -1;
static int g_barrel = 0; static float g_wall = 0; static bool on_sign(float x, float y) { return g_barrel ? x > 520 && x < 720 && y > 200 && y < g_barrel : x > 600 && x < 740; }
static void back(float x, float y, float *c)
{
	const float t = 1 + 0.35f * sinf(x * 0.05f + 2 * sinf(y * 0.031f)) * sinf(y * 0.043f) + 0.15f * sinf(x * 0.9f) * sinf(y * 0.8f); c[0] = 0.030f * t; c[1] = 0.032f * t; c[2] = 0.040f * t; if (g_same) for (int i = 0; i < 3; ++i) c[i] = kHair[i] * 1.3f * t;
	if (g_unlit) return;
	if (g_sign) { if (on_sign(x, y)) c[0] = 12, c[1] = c[2] = 0.3f; return; }
	if (g_scene == 4) { if (x < 470 && y > 40 && y < 330) c[0] = 9, c[1] = 11, c[2] = 10; if (x < 480 && y >= 260 && y < 420) c[0] = 12, c[1] = 7, c[2] = 12; if (hypotf(x - 640, y - 230) < 140) c[0] = 2.4f, c[1] = 1.1f, c[2] = 1.8f; return; }
	const float base[3] = { c[0], c[1], c[2] };
	struct Dim { float *c; const float *b; ~Dim() { if (g_lamp != 1 && memcmp(c, b, 12)) for (int i = 0; i < 3; ++i) c[i] *= g_lamp; } } dim = { c, base };
	if (g_scene == 3) { if (x < 330 + 40 * sinf(y * 0.011f) && fabsf(fmodf(y, 190) - 95) < 80) { c[0] = 9; c[1] = 14; c[2] = 11; } if (hypotf(x - 610, y - 60) < 30) { c[0] = 14; c[1] = 9; c[2] = 12; } return; }
	if (hypotf(x - 330, y - 200) < 34) { c[0] = 14; c[1] = 9; c[2] = 12; }
	if (hypotf(x - 640, y - 380) < 12) { c[0] = 30; c[1] = 26; c[2] = 18; }
	if (fabsf(x - 700) < 40 && fabsf(y - 110) < 9) { c[0] = 6; c[1] = 1.2f; c[2] = 0.8f; }
}
static float shade(int i, float y) { return (0.6f + 0.25f * (i * 5 % 7)) * (1 + 0.4f * sinf(y * 0.04f + i)); }
static float strand(float x, float y)
{
	if (y > 520) return 0; if (hypotf(x - 130, y - 300) < 90) return 1;
	for (int i = 0; i < 46; ++i)
	{
		const float c = 225 + i * 11.3f + 9 * sinf(i * 7.1f) + 26 * sinf(y * 0.0065f + i * 1.7f) + (y - 260) * 0.10f * sinf(i * 2.3f), r = 0.5f + 0.5f * (i * 7 % 6);
		if (fabsf(x - c) < r) return shade(i, y);
	}
	return 0;
}
static float fringe(float x, float y)
{
	const float edge = 400 + 50 * sinf(y * 0.012f + 1) - 30 * cosf(y * 0.03f), top = 95 + 25 * sinf(x * 0.02f); float a = fminf((x - edge) / 70, (y - top) / 45); if (a >= 1) return hypotf((x - 520) / 6, (y - 400) / 45) < 1 ? 0.f : 1.f; if (a < -0.5f) return 0;
	const float w = 0.5f + 0.5f * sinf(x * 0.75f + 5 * sinf(y * 0.013f) + y * 0.12f); a = fmaxf(0, a) * 0.8f + 0.2f * w * (a + 0.5f); return fminf(1, a * (0.55f + 0.9f * w));
}
static float front(float x, float y, float *c)
{
	x -= g_shift; if (g_scene == 2) return 0;
	if (g_scene == 3) { const float t = 1.2f + 0.7f * sinf(x * 0.75f + 5 * sinf(y * 0.013f)); for (int i = 0; i < 3; ++i) c[i] = t * kHair[i]; return fringe(x, y); }
	if (g_scene == 4) { const float d = fminf(fminf(hypotf(x - 480, (y - 230) / 1.2f) - 66, fmaxf(fabsf(x - 480) - 30, 230 - y)), fmaxf(fabsf(x - 480) - 190, 372 + 0.0012f * (x - 480) * (x - 480) - y)); if (d > 0) return 0; const float t = y < 235 ? 1.f : 2.2f; c[0] = 0.016f * t; c[1] = 0.012f * t; c[2] = 0.012f * t; return 1; }
	if (g_scene == 0) { const float h = strand(x, y); for (int i = 0; i < 3; ++i) c[i] = h * kHair[i]; return h > 0 ? 1.f : 0.f; }
	const float u = hypotf(x - 420, (y - 190) / 1.25f) - 130, v = 330 + 0.0016f * (x - 420) * (x - 420) + 12 * sinf(x * 0.02f) - y, d = fminf(u, v); if (d > 0) return 0;
	const float t = (0.45f + 0.35f * sinf(x * 0.021f + 1) * cosf(y * 0.017f)) * (1 + 0.12f * sinf(x * 0.7f) * sinf(y * 0.6f)) + (d > -4 && x > 420 ? 0.9f : 0); c[0] = 0.34f * t; c[1] = 0.21f * t; c[2] = 0.15f * t; if (g_blond) for (int i = 0; i < 3; ++i) c[i] = kHair[i] * t / 0.45f; return 1;
}
static const float ZONE = 0.166f; static float g_own[2] = { 0, 0 }, g_disc = RL; static bool g_deep = false;
static float own_blur(float x) { const float t = fmaxf(0, fminf(1, (x - g_shift - 225) / 520)); return g_own[0] + (g_own[1] - g_own[0]) * t; }
static float front_z(float x) { const float r = own_blur(x); if (!g_deep || r == 0) return FOCUS; const float c = r > 0 ? ZONE + (1 - ZONE) * r / g_disc : r / g_disc - ZONE; return FOCUS / (1 - c); }
static float behind_z(float x, float y) { return on_sign(x, y) || (g_barrel && y < g_barrel) ? FAR_Z : g_wall > 0 ? FOCUS / (1 + g_wall / g_disc + ZONE) : g_wall < 0 ? FOCUS / (1 - ZONE + (1 - ZONE) * g_wall / g_disc) : FOCUS; }
static float depth_at(float x, float y) { float c[3]; uint32_t h = (int)x * 374761393u + (int)y * 668265263u + g_frame * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; if (front(x, y, c) * (g_scene == 4 ? 1024 : 1023) > ((h ^ (h >> 16)) & 1023)) return front_z(x); if (g_sign) return behind_z(x, y); if (g_scene != 2) return FAR_Z; const float t = fmaxf(0, fminf(1, (y - 60) / 480)); return 1 / (1 / FOCUS + (1 / (3 * FOCUS) - 1 / FOCUS) * t); }
static float halton(int i, int b) { float f = 1, r = 0; for (++i; i; i /= b) { f /= b; r += f * (i % b); } return r - 0.5f; }
static double srgb(double v) { return 255 * lin_to_srgb(v < 0 ? 0 : v > 1 ? 1 : v); }
int main(int argc, char **a)
{
	FILE *f = fopen(a[1], "rb"); std::string s; char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f);
	for (const char *q : { ", space0", ", space77" }) for (size_t p; (p = s.find(q)) != std::string::npos;) s.erase(p, strlen(q));
	for (const char *q : { "p_pt, uv)", "p_lin, uv * g_c3.xy)" }) for (size_t p; (p = s.find(std::string(".Sample(") + q)) != std::string::npos;) s.replace(p, 8 + strlen(q), ".SampleLevel(" + std::string(q, strlen(q) - 1) + ", 0)");
	s += "\n[numthreads(16,16,1)] void main_comp(uint3 t : SV_DispatchThreadID) { CompVSOut i = (CompVSOut)0; float2 sz; c_scene.GetDimensions(sz.x, sz.y); if (any(t.xy >= uint2(sz))) return; i.pos = float4(float2(t.xy) + 0.5, 0, 1); i.uv = i.pos.xy / sz; p_near[t.xy] = main_composite(i); }\n"
		"[numthreads(16,16,1)] void main_tile(uint3 t : SV_DispatchThreadID) { float2 m = 0; for (int y = -TILE; y < 2 * TILE; ++y) for (int x = -TILE; x < 2 * TILE; ++x) m = max(m, g_tileCoc.Load(int3(max(int2(t.xy) * TILE + int2(x, y), 0), 0))); p_coc[t.xy] = m; }\n";
	int ds = 3, tile = 1, frames = 9, warm = 0, still = 0, move = -1, all = 0, lights = -1; float swing = 0, calm = 1e9f, haze[2] = { 1e9f, 1e9f }; bool vanilla = false; double top[5] = { 1e9, 1e9, 1e9, 1e9, 1e9 }; float strength = 4, radius = RL, gain = 8; const char *out_name = nullptr; std::vector<std::pair<std::string, std::string>> extra;
	for (int i = 2; i < argc; ++i)
	{
		if (sscanf(a[i], "@ds=%d", &ds) + sscanf(a[i], "@tile=%d", &tile) + sscanf(a[i], "@hard=%d", &g_hard) + sscanf(a[i], "@tint=%f", &g_tint) + sscanf(a[i], "@wall=%f", &g_wall) + sscanf(a[i], "@frames=%d", &frames) + sscanf(a[i], "@warm=%d", &warm) + sscanf(a[i], "@still=%d", &still) + sscanf(a[i], "@move=%d", &move) + sscanf(a[i], "@all=%d", &all) + sscanf(a[i], "@swing=%f", &swing) + sscanf(a[i], "@lights=%d", &lights) + sscanf(a[i], "@calm=%f", &calm) + sscanf(a[i], "@haze=%f,%f", haze, haze + 1) + sscanf(a[i], "@own=%f,%f", g_own, g_own + 1) + sscanf(a[i], "@radius=%f", &radius) + sscanf(a[i], "@lamp=%f", &g_lamp) + sscanf(a[i], "@strength=%f", &strength) + sscanf(a[i], "@gain=%f", &gain) > 0) continue;
		if (!strcmp(a[i], "@vanilla")) vanilla = true; else if (!strcmp(a[i], "@same")) g_same = true; else if (!strcmp(a[i], "@light")) { g_blond = true; kHair[0] = 0.36f; kHair[1] = 0.31f; kHair[2] = 0.24f; } else if (!strcmp(a[i], "@body")) g_scene = 1; else if (!strcmp(a[i], "@ramp")) g_scene = 2; else if (!strcmp(a[i], "@fringe")) g_scene = 3; else if (!strcmp(a[i], "@head")) g_scene = 4; else if (!strcmp(a[i], "@sign")) g_scene = 4, g_sign = true; else if (sscanf(a[i], "@barrel=%d", &g_barrel) == 1) g_scene = 4, g_sign = true; else if (sscanf(a[i], "@max=%lf,%lf,%lf,%lf,%lf", top, top + 1, top + 2, top + 3, top + 4) > 0) {} else if (!strncmp(a[i], "@out=", 5)) out_name = a[i] + 5; else { std::string q = a[i]; const size_t e = q.find('='); if (e != std::string::npos && a[i][0] != '@') extra.push_back({ q.substr(0, e), q.substr(e + 1) }); }
	}
	for (int i = 2; i < argc; ++i) if (!strncmp(a[i], "@own=", 5)) { g_deep = true; if (!strchr(a[i], ',')) g_own[1] = g_own[0]; } g_disc = radius;
	auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile"); auto mk = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"), "D3D11CreateDevice");
	ID3D11Device *d = nullptr; ID3D11DeviceContext *x = nullptr; if (FAILED(mk(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &x))) return 2;
	const float maxR = 80;
	auto shader = [&](const char *entry, int field) {
		std::vector<std::pair<std::string, std::string>> v = { { "FIELD", field ? "1" : "0" }, { "RADIUS_SCALE", std::to_string(strength) }, { "MAX_RADIUS", std::to_string(maxR) }, { "HL_GAIN", std::to_string(gain) }, { "FILL", "1" }, { "EDGE_FIX", vanilla ? "0" : "1" }, { "PREP_SPLIT", vanilla ? "0" : "1" }, { "TILE", std::to_string(tile) } };
		for (auto &p : extra) v.push_back(p);
		std::vector<D3D_SHADER_MACRO> mc; for (auto &p : v) mc.push_back({ p.first.c_str(), p.second.c_str() }); mc.push_back({ nullptr, nullptr });
		ID3DBlob *code = nullptr, *e = nullptr; ID3D11ComputeShader *r = nullptr; if (FAILED(comp(s.data(), s.size(), "t", mc.data(), nullptr, entry, "cs_5_0", 1 << 15, 0, &code, &e))) { puts((char *)e->GetBufferPointer()); exit(1); }
		d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &r); code->Release(); return r; };
	D3D11_SAMPLER_DESC sd = {}; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = 99; ID3D11SamplerState *pt, *li; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; d->CreateSamplerState(&sd, &pt); sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; d->CreateSamplerState(&sd, &li);
	x->CSSetSamplers(0, 1, &pt); x->CSSetSamplers(1, 1, &li); x->CSSetSamplers(11, 1, &li);
	auto cb = [&](UINT slot, const void *p, UINT size) { D3D11_BUFFER_DESC bd = { size, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER }; D3D11_SUBRESOURCE_DATA sr = { p, 0, 0 }; ID3D11Buffer *q; d->CreateBuffer(&bd, &sr, &q); x->CSSetConstantBuffers(slot, 1, &q); q->Release(); };
	std::vector<float> g(157 * 4); g[100] = 1; g[104] = 1; cb(12, g.data(), 157 * 16);
	struct T { ID3D11Texture2D *t; ID3D11ShaderResourceView *s; ID3D11UnorderedAccessView *u; };
	auto tex = [&](int w, int h, DXGI_FORMAT fm) { D3D11_TEXTURE2D_DESC t = {}; t.Width = w; t.Height = h; t.MipLevels = t.ArraySize = 1; t.Format = fm; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS; T r; d->CreateTexture2D(&t, nullptr, &r.t); d->CreateShaderResourceView(r.t, nullptr, &r.s); d->CreateUnorderedAccessView(r.t, nullptr, &r.u); return r; };
	const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT, FF = DXGI_FORMAT_R32G32B32A32_FLOAT; const int hw = W / 2, hh = H / 2, dw = W / ds, dh = H / ds;
	T col = tex(W, H, FF), dep = tex(dw, dh, DXGI_FORMAT_R32_FLOAT), full = tex(W, H, DXGI_FORMAT_R32_FLOAT), pn = tex(hw, hh, F4), pf = tex(hw, hh, F4), pc = tex(hw, hh, F2), tc = tex(hw / tile, hh / tile, F2), g0 = tex(hw, hh, F4), g1 = tex(hw, hh, F4), fl = tex(hw, hh, F4), nl = tex(hw, hh, F4), out = tex(W, H, FF), bare = tex(W, H, FF);
	ID3D11Buffer *past; ID3D11UnorderedAccessView *pastView; { D3D11_BUFFER_DESC bd = { (UINT)(W * H * 4 + 16), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS }; d->CreateBuffer(&bd, nullptr, &past); D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.Format = DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = W * H + 4; ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW; d->CreateUnorderedAccessView(past, &ud, &pastView); }
	float keep = 0;
	D3D11_TEXTURE2D_DESC td; out.t->GetDesc(&td); td.BindFlags = 0; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Texture2D *rd; d->CreateTexture2D(&td, nullptr, &rd);
	auto pass = [&](ID3D11ComputeShader *c, std::vector<T> in, std::vector<T> o, int w, int h) { ID3D11ShaderResourceView *sv[8] = {}, *ns[8] = {}; ID3D11UnorderedAccessView *uv[6] = {}, *nu[6] = {}; for (size_t i = 0; i < in.size(); ++i) sv[i] = in[i].s; for (size_t i = 0; i < o.size(); ++i) uv[i] = o[i].u; uv[5] = pastView; x->CSSetShader(c, nullptr, 0); x->CSSetUnorderedAccessViews(0, 6, uv, nullptr); x->CSSetShaderResources(0, 8, sv); x->Dispatch((w + 15) / 16, (h + 15) / 16, 1); x->CSSetUnorderedAccessViews(0, 6, nu, nullptr); x->CSSetShaderResources(0, 8, ns); };
	ID3D11ComputeShader *cp = shader("main_prep", 0), *ct = shader("main_tile", 0), *gf = shader("main_gather", 1), *gn = shader("main_gather", 0), *ff = shader("main_fill", 1), *fn = shader("main_fill", 0), *cc = shader("main_comp", 0);
	const float coc = radius / 2 / (8.64f * strength);
	std::vector<float> cv(W * H * 4), bv(W * H * 4), dv(dw * dh), cov(W * H), hc(W * H * 3), res(W * H * 3), pure(W * H * 3), flick(W * H), last(W * H * 3);
	auto paint = [&] {
		std::vector<std::thread> th; for (int t = 0; t < 6; ++t) th.emplace_back([&, t] { for (int y = t; y < H; y += 6) for (int X = 0; X < W; ++X)
		{
			float c[3] = {}, p[3] = {}, hs[3] = {}, k = 0; for (int i = 0; i < S * S; ++i) { const float u = X + (i % S + 0.5f) / S, v = y + (i / S + 0.5f) / S; float q[3]; back(u, v, q); float o[3]; const float h = front(u, v, o); k += h; for (int j = 0; j < 3; ++j) p[j] += q[j], hs[j] += h > 0 ? h * o[j] : 0, c[j] += h > 0 ? h * o[j] + (1 - h) * q[j] : q[j]; }
			const int q = y * W + X; cov[q] = k / (S * S); for (int j = 0; j < 3; ++j) hc[q * 3 + j] = hs[j] / (S * S), cv[q * 4 + j] = c[j] / (S * S), bv[q * 4 + j] = p[j] / (S * S); cv[q * 4 + 3] = bv[q * 4 + 3] = 1;
		} }); for (auto &t : th) t.join();
		if (!g_deep) return;
		std::vector<float> f(W * H * 3), fa(W * H), prem(W * H * 4); constexpr int B = 16; const float lo = fminf(g_own[0], g_own[1]), hi = fmaxf(g_own[0], g_own[1]); const int bins = hi - lo < 0.1f ? 1 : B;
		for (int n = bins - 1; n >= 0; --n)
		{
			const float r = fabsf(lo + (hi - lo) * (n + 0.5f) / bins), rr = r + 0.5f; const int R = (int)ceilf(rr); std::vector<float> k((2 * R + 1) * (2 * R + 1)); float sum = 0;
			for (int y = -R; y <= R; ++y) for (int X = -R; X <= R; ++X) sum += k[(y + R) * (2 * R + 1) + X + R] = fmaxf(0, fminf(1, rr - hypotf(X, y)));
			std::vector<uint8_t> busy(H); for (int y = 0; y < H; ++y) for (int X = 0; X < W; ++X) { const int q = y * W + X; const int b = bins == 1 ? 0 : (int)fminf(B - 1, fmaxf(0, (own_blur(X + 0.5f) - lo) / (hi - lo) * B)); float *o = &prem[q * 4]; const float a = b == n ? cov[q] : 0; o[3] = a; if (a > 0) busy[y] = 1; const float m = a > 0 ? 1 / (1 + fmaxf(hc[q * 3], fmaxf(hc[q * 3 + 1], hc[q * 3 + 2])) / a) : 0; for (int j = 0; j < 3; ++j) o[j] = hc[q * 3 + j] * m; }
			std::vector<std::thread> tw; for (int t = 0; t < 6; ++t) tw.emplace_back([&, t] { for (int y = t; y < H; y += 6) for (int X = 0; X < W; ++X)
			{
				float o[4] = {}; for (int v = -R; v <= R; ++v) { const int yy = y + v; if (yy < 0 || yy >= H || !busy[yy]) continue; const float *kk = &k[(v + R) * (2 * R + 1) + R]; for (int u = X < R ? -X : -R; u <= (X + R < W ? R : W - 1 - X); ++u) { const float *p = &prem[(yy * W + X + u) * 4]; for (int j = 0; j < 4; ++j) o[j] += kk[u] * p[j]; } }
				const int q = y * W + X; for (int j = 0; j < 4; ++j) o[j] /= sum; for (int j = 0; j < 3; ++j) f[q * 3 + j] = f[q * 3 + j] * (1 - o[3]) + o[j]; fa[q] = 1 - (1 - fa[q]) * (1 - o[3]);
			} }); for (auto &t : tw) t.join();
		}
		hc = f; cov = fa;
	};
	auto run = [&](const T &dep, const T &c, float *to) {
		float k[32] = { 1.f / hw, 1.f / hh, 0, 0, 0, FOCUS, coc, 0, coc, 8.64f, ZONE, -1, 1, 1, 1, 1 };
		const float look[16] = { strength, maxR, gain, 0.2f, 0, 0, 0, 0, 0, 0, 0, 0.5f, 0, keep, (float)(W * H), 1 }; memcpy(k + 16, look, 64); cb(6, k, 128);
		pass(cp, { dep, c }, { pn, pf, pc }, hw, hh); pass(ct, { pc, pc }, { T{}, T{}, tc }, hw / tile, hh / tile); pass(gf, { pf, tc }, { g0, g1 }, hw, hh); pass(ff, { g0, g1, tc }, { fl }, hw, hh); pass(gn, { pn, tc }, { g0, g1 }, hw, hh); pass(fn, { g0, g1, tc }, { nl }, hw, hh);
		pass(cc, { nl, fl, c, dep }, { out }, W, H); x->CopyResource(rd, out.t); D3D11_MAPPED_SUBRESOURCE mp; x->Map(rd, 0, D3D11_MAP_READ, 0, &mp);
		for (int y = 0; y < H; ++y) for (int X = 0; X < W; ++X) for (int j = 0; j < 3; ++j) to[(y * W + X) * 3 + j] = ((float *)((char *)mp.pData + y * mp.RowPitch))[X * 4 + j]; x->Unmap(rd, 0); };
	paint(); x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); x->UpdateSubresource(bare.t, 0, nullptr, bv.data(), W * 16, 0);
	for (float &v : dv) v = 1 / FAR_Z; x->UpdateSubresource(dep.t, 0, nullptr, dv.data(), dw * 4, 0); run(dep, bare, pure.data());
	if (g_scene == 2 || g_sign) { std::vector<float> fv(W * H); for (int y = 0; y < H; ++y) for (int X = 0; X < W; ++X) fv[y * W + X] = 1 / (g_sign ? behind_z(X + 0.5f, y + 0.5f) : depth_at(X + 0.5f, y + 0.5f)); x->UpdateSubresource(full.t, 0, nullptr, fv.data(), W * 4, 0); run(full, bare, pure.data()); }
	const std::vector<float> lit_pure = pure; std::vector<float> dark_pure = pure;
	if (lights >= 0) { std::vector<float> hv = dv; for (float &v : dv) v = 1 / FAR_Z; g_unlit = true; paint(); x->UpdateSubresource(bare.t, 0, nullptr, bv.data(), W * 16, 0); x->UpdateSubresource(dep.t, 0, nullptr, dv.data(), dw * 4, 0); run(dep, bare, dark_pure.data()); pure = dark_pure; x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); }
	double fl2 = 0; int fc = 0, jump = 0; std::vector<float> grey; std::vector<uint8_t> img(W * H * 6);
	struct Reg { const char *n; double e = 0, k = 0, lost = 0, thick = 0, pale = 0, open = 0; } r[3] = { { "light behind" }, { "lamp behind" }, { "dark behind" } };
	for (int i = 0; i < frames + warm; ++i)
	{
		if (swing) { g_shift = swing * 8 * sinf(i * 0.125f); paint(); x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); }
		keep = still && i && (!all || i % all) ? 1.f : 0.f; g_frame = i; const float jx = halton(i % 72, 2), jy = halton(i % 72, 3); for (int y = 0; y < dh; ++y) for (int X = 0; X < dw; ++X) dv[y * dw + X] = 1 / depth_at((X + 0.5f + jx) * ds, (y + 0.5f + jy) * ds);
		x->UpdateSubresource(dep.t, 0, nullptr, dv.data(), dw * 4, 0); run(dep, col, res.data());
		if (i == lights - 1) { g_unlit = false; pure = lit_pure; paint(); x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); }
		if (i == move - 1) { g_shift = 23; paint(); x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); }
		if (i < warm) { last = res; continue; }
		if (i) for (int q = 0; q < W * H; ++q) if (cov[q] > 0.02f) { const double v = fabs(srgb(res[q * 3]) - srgb(last[q * 3])); fl2 += v; jump += v > 40; ++fc; }
		last = res;
		for (int y = 16; y < H - 16; ++y) for (int X = 16; X < W - 16; ++X)
		{
			const int q = y * W + X; double e = 0, w[3], h[3]; const float *pu = &pure[q * 3], tm = (1 - cov[q]) / (1 + fmaxf(pu[0], fmaxf(pu[1], pu[2]))), hm = g_deep ? 1 : 1 / (1 + fmaxf(hc[q * 3], fmaxf(hc[q * 3 + 1], hc[q * 3 + 2])) / fmaxf(cov[q], 0.01f)); float mix[3], hi = 0; for (int j = 0; j < 3; ++j) mix[j] = hc[q * 3 + j] * hm + tm * pu[j], hi = fmaxf(hi, mix[j]); for (int j = 0; j < 3; ++j) { w[j] = srgb(mix[j] / fmaxf(1 - hi, 1e-3f)); h[j] = srgb(res[q * 3 + j]); e = fmax(e, fabs(w[j] - h[j])); img[(y * W * 2 + X) * 3 + 2 - j] = (uint8_t)h[j]; img[(y * W * 2 + W + X) * 3 + 2 - j] = (uint8_t)w[j]; }
			if (y >= 60 && y < 530 && X >= 100 && X < 900 && fmax(w[0], fmax(w[1], w[2])) < 60) grey.push_back((float)(h[0] + h[1] + h[2] - w[0] - w[1] - w[2]) / 3);
			float near_hair = g_scene == 2, far_side = g_scene != 1; const int band = g_scene == 1 ? 6 : 2; for (int v = -band; v <= band; ++v) for (int u = -band; u <= band; ++u) near_hair = fmaxf(near_hair, cov[q + v * W + u]), far_side = fmaxf(far_side, 1 - cov[q + v * W + u]); if (near_hair < 0.05f || far_side < 0.05f) continue;
			const double lit = srgb(pure[q * 3]), sharp = srgb(bv[q * 4]); Reg &g = r[lit < 90 ? 2 : sharp > 150 ? 1 : 0]; g.e += e * e; g.k++; if (lit < 90) continue;
			const double hair = srgb(kHair[0]); if (cov[q] > 0.95f && (!g_blond || lit > w[0] + 40)) { g.thick++; g.lost += h[0] > (w[0] + lit) / 2; } if (cov[q] < 0.05f && (!g_blond || lit > hair + 40)) { g.open++; g.pale += h[0] < (hair + lit) / 2; }
		}
	}
	for (auto &g : r) printf("%s: off %.1f lost %.1f dark %.1f; ", g.n, sqrt(g.e / fmax(g.k, 1)), 100 * g.lost / fmax(g.thick, 1), 100 * g.pale / fmax(g.open, 1));
	int hard = 0; if (g_scene == 4)
	{
		auto lum = [&](const std::vector<float> &v, int q) { return 0.2126 * srgb(v[q * 3]) + 0.7152 * srgb(v[q * 3 + 1]) + 0.0722 * srgb(v[q * 3 + 2]); };
		double most = 0; for (int y = 60; y < 360; ++y) for (int X = 380; X < 580; ++X) if (cov[y * W + X] > 0.5f) for (int o : { 1, W })
		{
			const int q = y * W + X; const double at = fabs(lum(res, q + o) - lum(res, q - o)), by = fmax(fabs(lum(res, q - o) - lum(res, q - 3 * o)), fabs(lum(res, q + 3 * o) - lum(res, q + o)));
			if (fmax(lum(res, q - 3 * o), lum(res, q + 3 * o)) > 110) continue; most = fmax(most, at - by); hard += at - by > 5;
		}
		printf("inside the head: %d hard pixels, biggest step %.0f\n", hard, most);
	}
	if (g_sign)
	{
		double most = 0, all_of = 0; int n = 0; for (int y = g_barrel ? g_barrel + 30 : 60; y < (g_barrel ? 540 : 360); ++y) for (int X = 380; X < (g_barrel ? 700 : 590); ++X) if (cov[y * W + X] > 0.3f) { const uint8_t *p = &img[(y * W * 2 + X) * 3], *t = p + W * 3; const double v = (p[2] - p[1]) - (t[2] - t[1]); most = fmax(most, v); all_of += fmax(v, 0); ++n; }
		printf("the sign's red inside the person: most %.0f, mean %.2f\n", most, all_of / fmax(n, 1)); if (g_tint >= 0) { const bool fine = most <= g_tint; printf("%s  no colour of a sign further away, limit %.0f\n", fine ? "ok  " : "FAIL", g_tint); return !fine; }
	}
	double haze_mid = 0, haze_mean = 0; for (float v : grey) haze_mean += fabs(v) / grey.size(); if (!grey.empty()) { std::nth_element(grey.begin(), grey.begin() + grey.size() / 2, grey.end()); haze_mid = grey[grey.size() / 2]; }
	printf("flicker %.2f, jumping %.2f %%, haze %.1f %.1f\n", fc ? fl2 / fc : 0, 100. * jump / fmax(fc, 1), haze_mid, haze_mean);
	if (g_hard >= 0) { const bool fine = hard <= g_hard; printf("%s  no contour inside the head, limit %d\n", fine ? "ok  " : "FAIL", g_hard); return !fine; }
	const double got[5] = { sqrt(r[0].e / fmax(r[0].k, 1)), sqrt(r[1].e / fmax(r[1].k, 1)), sqrt(r[2].e / fmax(r[2].k, 1)), 100 * r[0].lost / fmax(r[0].thick, 1), 100 * r[0].pale / fmax(r[0].open, 1) };
	bool ok = !fc || fl2 / fc <= calm; if (!ok) printf("FAIL  flicker above %.1f\n", calm); if (haze_mid > haze[0] || haze_mean > haze[1]) { ok = false; printf("FAIL  haze above %.1f %.1f\n", haze[0], haze[1]); } for (int i = 0; i < 5; ++i) ok = ok && got[i] <= top[i]; if (top[0] < 1e8) printf("%s  limits: light %.0f, lamp %.0f, dark %.0f, strands lost %.0f %%, light dark %.0f %%\n", ok ? "ok  " : "FAIL", top[0], top[1], top[2], top[3], top[4]);
	if (out_name) { FILE *o = fopen(out_name, "wb"); fwrite(img.data(), 1, img.size(), o); fclose(o); }
	return !ok;
}
