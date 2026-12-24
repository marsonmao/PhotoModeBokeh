// A blurred dark object in front of bright lights: all passes of the real shader (prep, gather, fill, composite) on the CPU for the
// 25 photo frames, averaged like the plugin does: the edge must be a clean line. foreground.exe shader.hlsl out.f32 [NAME=VALUE ...] [@live] [@front=metres] [@back=metres] [@ref]
// @look hands the look settings over like the plugin does instead of compiling them in.
// @ref adds the same picture through 800 lens points to the file: averaged frame by frame, then as light.
#include "../src/PhotoBokeh.cpp"
#include <d3d11.h>
static const int W = 960, H = 640; static const float RL = 57, ZONEW = 0.166f, F = 1.898f; static float ZN = 1.45f, ZF = 40;   // full-res pixels, metres; the 12/22 gun photo
static float cz(float z) { return 1 - F / z; }
static bool inside(float x, float y) { const float u = (x - 480) * 0.985f + (y - 380) * -0.174f, v = (x - 480) * 0.174f + (y - 380) * 0.985f; return (fabsf(u) < 260 && fabsf(v) < 90) || hypotf(x - 330, y - 480) < 70; }
static float g_lamp = 0, g_near = 0;                        // lamps behind and in front of the focus
static void back(float x, float y, float *c)
{
	auto set = [&](float r, float g, float b) { c[0] = r; c[1] = g; c[2] = b; }; set(0.03f, 0.03f, 0.035f);
	if (y > 60 && y < 600) { if (x > 300 && x < 400) set(3.f, 2.6f, 0.9f); else if (x > 420 && x < 470) set(0.9f, 0.3f, 2.2f); else if (x > 500 && x < 860) set(1.2f, 3.2f, 3.6f); }
	if (hypotf(x - 640, y - 200) < 5) set(30, 30, 30);
	if (g_lamp > 0 && hypotf(x - 130, y - 200) < 8) set(g_lamp, g_lamp * 0.8f, g_lamp * 0.5f);
}
// hair in focus in front of the lights: strands 1.5 to 4 pixels wide, drawn as dots at their edges (other dots in every frame), and a thin neon strip
static bool g_hair = false; static int g_frame = 0;
static uint32_t dot(int x, int y, int n) { uint32_t h = x * 374761393u + y * 668265263u + n * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return (h ^ (h >> 16)) & 1023; }
static float strand(float x, float y) { float c = 0; for (int i = 0; i < 40; ++i) { const float d = fabsf(x - (200 + i * 14.3f + 6 * sinf(i * 7.1f) + 9 * sinf(y * 0.013f + i))), r = 0.75f + 0.6f * (i % 3); c = fmaxf(c, r + 0.8f - d); } return c < 0 ? 0 : c > 1 ? 1 : c; }
static bool neon(float x, float y) { return x > 100.2f && x < 102.8f && y > 100 && y < 300; }
static bool hair(float x, float y, int px, int py, float *q) { if (neon(x, y)) { q[0] = q[1] = q[2] = 20; return true; } if (strand(x, y) * 1024 <= dot(px, py, g_frame)) return false; q[0] = q[1] = q[2] = 0.01f; return true; }
static void front(float x, float y, float *c) { const float t = 0.02f + 0.02f * (fmodf(x + 4000, 90) < 45); c[0] = t * 1.3f; c[1] = t; c[2] = t * 0.9f; if (g_near > 0 && hypotf(x - 560, y - 380) < 8) { c[0] = g_near; c[1] = g_near * 0.8f; c[2] = g_near * 0.5f; } }
int main(int argc, char **a)
{
	FILE *f = fopen(a[1], "rb"); std::string s; char b[8192]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f);
	for (size_t p; (p = s.find(", space0")) != std::string::npos;) s.erase(p, 8);
	for (const char *q : { "p_pt, uv)", "p_lin, uv * g_c3.xy)" }) for (size_t p; (p = s.find(std::string(".Sample(") + q)) != std::string::npos;) s.replace(p, 8 + strlen(q), ".SampleLevel(" + std::string(q, strlen(q) - 1) + ", 0)");
	const std::string comp_src = s + "\n[numthreads(16,16,1)] void main_comp(uint3 t : SV_DispatchThreadID) { CompVSOut i = (CompVSOut)0; float2 sz; c_scene.GetDimensions(sz.x, sz.y); i.uv = (float2(t.xy) + 0.5) / sz; p_near[t.xy] = main_composite(i); }\n"
		"[numthreads(16,16,1)] void main_tile(uint3 t : SV_DispatchThreadID) { float2 m = 0; for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) m = max(m, g_tileCoc.Load(int3(max(int2(t.xy) + int2(x, y), 0), 0))); p_coc[t.xy] = m; }\n";
	auto comp = (PFN_Compile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
	auto mk = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"), "D3D11CreateDevice"); ID3D11Device *d = nullptr; ID3D11DeviceContext *x = nullptr;
	if (FAILED(mk(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &x))) return 2;
	bool light = false; for (int i = 3; i < argc; ++i) if (!strcmp(a[i], "@light")) light = true;
	MvSettings m; m.gap = 0.5f; const float strength = 4, maxR = 79; float gain = 8; bool live = false; for (int i = 3; i < argc; ++i) { if (!strncmp(a[i], "@back=", 6)) ZF = (float)atof(a[i] + 6); if (!strncmp(a[i], "@front=", 7)) ZN = (float)atof(a[i] + 7); if (!strcmp(a[i], "@live")) live = true; if (!strcmp(a[i], "@hair")) g_hair = true; } const float gap = live ? 1.f : m.gap; m.hdr = light; const int frames = live ? 1 : lens_points(m), ds = live ? 3 : 1; for (int i = 3; i < argc; ++i) if (!strncmp(a[i], "HL_GAIN=", 8)) gain = (float)atof(a[i] + 8);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@lamp=%f", &g_lamp);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@near=%f", &g_near); for (int i = 3; i < argc; ++i) ;
	bool fly = false; for (int i = 3; i < argc; ++i) if (!strcmp(a[i], "@fly")) fly = true;
	LightSum::gain = gain; LightSum::from = 0.2f;
	bool by_value = false; float look_v[16] = {}; for (int i = 3; i < argc; ++i) if (!strcmp(a[i], "@look")) by_value = true;
	int part = 0; auto shader = [&](const char *entry, int field) {
		std::vector<std::pair<std::string, std::string>> v = { { "FIELD", field ? "1" : "0" }, { "SAMPLE_COUNT", "128" }, { "RADIUS_SCALE", std::to_string(strength * gap) }, { "MAX_RADIUS", std::to_string(maxR) }, { "HL_GAIN", std::to_string(gain) }, { "HL_THRESHOLD", "0.2" }, { "DISC_EDGE", live ? "0" : "(-1.0)" }, { "CELLS", live ? "0" : "1" }, { "GAP", "0.5" }, { "LENS_COC", live ? "0" : "1" }, { "FILL", "1" }, { "EDGE_FIX", "1" }, { "PREP_SPLIT", "1" }, { "PART", std::to_string(part) }, { "LIGHT", light ? "1" : "0" }, { "POINTS", light ? "22" : "25" } };
		for (int i = 3; i < argc; ++i) { if (a[i][0] == '@') continue; std::string q = a[i]; const size_t e = q.find('='); if (q.compare(0, e, "HL_GAIN")) v.push_back({ q.substr(0, e), q.substr(e + 1) }); }
		if (by_value)
		{
			static const char *names[] = { "RADIUS_SCALE", "MAX_RADIUS", "HL_GAIN", "HL_THRESHOLD", "BLADES", "BLADE_ROT", "ANAMORPHIC", "CAT_EYE", "DISC_EDGE", "FRINGE", "LOOK_EDGE", "GAP", "FOCUS_VIEW" };      // the order of g_look
			for (int i = 0; i < 13; ++i) for (size_t q = 0; q < v.size();) if (v[q].first == names[i]) { look_v[i] = (float)atof(v[q].second.c_str() + (v[q].second[0] == '(')); v.erase(v.begin() + q); } else ++q;
			look_v[15] = 1;
		}
		std::vector<D3D_SHADER_MACRO> mc; for (auto &p : v) mc.push_back({ p.first.c_str(), p.second.c_str() }); mc.push_back({ nullptr, nullptr });
		ID3DBlob *code = nullptr, *e = nullptr; ID3D11ComputeShader *r = nullptr; if (FAILED(comp(comp_src.data(), comp_src.size(), "t", mc.data(), nullptr, entry, "cs_5_0", 1 << 15, 0, &code, &e))) { puts((char *)e->GetBufferPointer()); exit(1); }
		d->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &r); code->Release(); return r; };
	D3D11_SAMPLER_DESC sd = {}; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = 99; ID3D11SamplerState *pt, *li; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; d->CreateSamplerState(&sd, &pt); sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; d->CreateSamplerState(&sd, &li);
	x->CSSetSamplers(0, 1, &pt); x->CSSetSamplers(1, 1, &li); x->CSSetSamplers(11, 1, &li);
	auto cb = [&](UINT slot, const void *p, UINT size) { D3D11_BUFFER_DESC bd = { size, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER }; D3D11_SUBRESOURCE_DATA sr = { p, 0, 0 }; ID3D11Buffer *q; d->CreateBuffer(&bd, &sr, &q); x->CSSetConstantBuffers(slot, 1, &q); q->Release(); };
	std::vector<float> g(157 * 4); g[100] = 1; g[104] = 1; cb(12, g.data(), 157 * 16);          // depth texture = 1 / metres
	struct T { ID3D11Texture2D *t; ID3D11ShaderResourceView *s; ID3D11UnorderedAccessView *u; };
	auto tex = [&](int w, int h, DXGI_FORMAT fm) { D3D11_TEXTURE2D_DESC t = {}; t.Width = w; t.Height = h; t.MipLevels = t.ArraySize = 1; t.Format = fm; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS; T r; d->CreateTexture2D(&t, nullptr, &r.t); d->CreateShaderResourceView(r.t, nullptr, &r.s); d->CreateUnorderedAccessView(r.t, nullptr, &r.u); return r; };
	const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT; const int hw = W / 2, hh = H / 2;
	T col = tex(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT), dep = tex(W / ds, H / ds, DXGI_FORMAT_R32_FLOAT), pn = tex(hw, hh, F4), pf = tex(hw, hh, F4), pc = tex(hw, hh, F2), tc = tex(hw, hh, F2), g0 = tex(hw, hh, F4), g1 = tex(hw, hh, F4), fl = tex(hw, hh, F4), nl = tex(hw, hh, F4), out = tex(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
	D3D11_TEXTURE2D_DESC td; out.t->GetDesc(&td); td.BindFlags = 0; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Texture2D *rd; d->CreateTexture2D(&td, nullptr, &rd);
	auto pass = [&](ID3D11ComputeShader *c, std::vector<T> in, std::vector<T> o, int w, int h) { ID3D11ShaderResourceView *sv[8] = {}, *ns[8] = {}; ID3D11UnorderedAccessView *uv[4] = {}, *nu[4] = {}; for (size_t i = 0; i < in.size(); ++i) sv[i] = in[i].s; for (size_t i = 0; i < o.size(); ++i) uv[i] = o[i].u; x->CSSetShader(c, nullptr, 0); x->CSSetUnorderedAccessViews(0, 4, uv, nullptr); x->CSSetShaderResources(0, 8, sv); x->Dispatch((w + 15) / 16, (h + 15) / 16, 1); x->CSSetUnorderedAccessViews(0, 4, nu, nullptr); x->CSSetShaderResources(0, 8, ns); };
	ID3D11ComputeShader *pt4[4] = {}, *cp = shader("main_prep", 0), *ct = shader("main_tile", 0), *gf = shader("main_gather", 1), *gn = shader("main_gather", 0), *ff = shader("main_fill", 1), *fn = shader("main_fill", 0), *cc = shader("main_comp", 0); if (!live) for (int i = 0; i < 4; ++i) { part = i + 1; pt4[i] = shader("main_comp", 0); }
	std::vector<LightSum> ls(live ? 0 : W * H); std::vector<float> lp[4];
	LightCurve lc; lc.set(1 + 1.75 * gain); std::vector<double> sum(W * H * 3), ref(W * H * 3), lin(W * H * 3); std::vector<float> cv(W * H * 4), dv(W * H);
	auto disp = [&](float v) { return floor(lin_to_srgb(v < 0 ? 0 : v > 1 ? 1 : v) * 255 + 0.5) / 255; };
	const float coc = RL / 2 / (8.64f * strength);
	for (int i = 0; i < frames; ++i)
	{
		g_frame = i; const LensPoint p = lens_point(m, i); const float sx = live ? 0 : p.x * RL, sy = live ? 0 : -p.y * RL, jx = light ? lens_jitter(i, 7) : (i % 5) * 0.2f, jy = light ? lens_jitter(i, 3) : (i / 5) * 0.2f;
		for (int y = 0; y < H; ++y) for (int xx = 0; xx < W; ++xx)
		{
			const float X = xx + jx, Y = y + jy, nx = X - sx * cz(ZN), ny = Y - sy * cz(ZN); bool in = !g_hair && inside(nx, ny); float *q = &cv[(y * W + xx) * 4]; if (g_hair) in = hair(X, Y, xx, y, q); else if (in) front(nx, ny, q); if (in) {} else back(X - sx * cz(ZF), Y - sy * cz(ZF), q); q[3] = 1; if (!live) dv[y * W + xx] = 1 / (in ? g_hair ? F : ZN : ZF); if (g_hair && xx == 60 + i * 2 && y == 50) q[0] = q[1] = q[2] = 100, dv[y * W + xx] = 1 / F;
		}
		if (fly && (live || i == 7)) for (int y = 0; y < 2; ++y) for (int q = 0; q < 2; ++q) for (int c = 0; c < 3; ++c) cv[((y + 90) * W + 200 + q) * 4 + c] = 100;
		if (live) for (int y = 0; y < H / ds; ++y) for (int xx = 0; xx < W / ds; ++xx) dv[y * (W / ds) + xx] = 1 / (inside(xx * ds + 1 + 0.9f, y * ds + 1 - 0.8f) ? ZN : ZF);   // coarse, jittered depth
		x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0); x->UpdateSubresource(dep.t, 0, nullptr, dv.data(), W / ds * 4, 0);
		float k[32] = { 1.f / hw, 1.f / hh, 0, 0, sx / W, F, coc, sy / H, coc, 8.64f, ZONEW, live ? -1.f : -2.f - i, 1, 1, 1, 1 }; memcpy(k + kLookAt, look_v, 64); cb(6, k, 128);
		pass(cp, { dep, col }, { pn, pf, pc }, hw, hh); pass(ct, { pc, pc }, { T{}, T{}, tc }, hw, hh);
		pass(gf, { pf, tc }, { g0, g1 }, hw, hh); pass(ff, { g0, g1, tc }, { fl }, hw, hh);
		pass(gn, { pn, tc }, { g0, g1 }, hw, hh); pass(fn, { g0, g1, tc }, { nl }, hw, hh);
		pass(cc, { nl, fl, col, dep }, { out }, W, H);
		x->CopyResource(rd, out.t); D3D11_MAPPED_SUBRESOURCE mp; x->Map(rd, 0, D3D11_MAP_READ, 0, &mp); float w[3]; lens_weights(m, i, w);
		for (int y = 0; y < H; ++y) { const float *q = (float *)((char *)mp.pData + y * mp.RowPitch); for (int xx = 0; xx < W; ++xx) for (int c = 0; c < 3; ++c) sum[(y * W + xx) * 3 + c] += lc.fwd(disp(q[xx * 4 + c])) * (live ? 1 : w[c]) / frames; }
		x->Unmap(rd, 0);
		if (live) continue;
		for (int k2 = 0; k2 < 4; ++k2) { pass(pt4[k2], { nl, fl, col, dep }, { out }, W, H); x->CopyResource(rd, out.t); x->Map(rd, 0, D3D11_MAP_READ, 0, &mp); lp[k2].resize(W * H * 4); for (int y = 0; y < H; ++y) memcpy(&lp[k2][y * W * 4], (char *)mp.pData + y * mp.RowPitch, W * 16); x->Unmap(rd, 0); }
		for (int q = 0; q < W * H; ++q) ls[q].add(&lp[0][q * 4], &lp[1][q * 4], &lp[2][q * 4], &lp[3][q * 4], w[1]);
	}
	auto look = [&](int q, float *o) { float n[2]; light_near(ls.data(), W, H, q % W, q / W, kReach * RL, n); ls[q].get(o, n[0], n[1]); };
	int N = 0; for (int i = 3; i < argc; ++i) if (!strcmp(a[i], "@ref")) N = 800; std::vector<std::thread> th; const int from = g_hair ? 100 : 0; for (int t = 0; t < 6; ++t) th.emplace_back([&, t] { double hs = 0; for (int y = from + t; y < H - from; y += 6) for (int xx = 0; xx < W; ++xx) for (int j = 0; j < N; ++j)
	{
		const double l = sqrt((j + 0.5) / N), an = j * 2.399963229728653; const float sx = (float)(cos(an) * l * RL), sy = (float)(sin(an) * l * RL), cn = cz(ZN) + ZONEW, cb0 = cz(ZF), cf = cb0 > ZONEW ? (cb0 - ZONEW) / (1 - ZONEW) : 0; float q[3]; if (!j) hs = 0;
		if (!g_hair && inside(xx - sx * cn, y - sy * cn)) front(xx - sx * cn, y - sy * cn, q); else back(xx - sx * cf, y - sy * cf, q);
		const double hw = 1 + gain * fmax(fmin(0.2126 * q[0] + 0.7152 * q[1] + 0.0722 * q[2], 4) - 0.2, 0); hs += hw;      // the live view's highlight boost
		for (int c = 0; c < 3; ++c) ref[(y * W + xx) * 3 + c] += lc.fwd(q[c] > 1 ? 1 : lin_to_srgb(q[c])) / N, lin[(y * W + xx) * 3 + c] += q[c] * hw;
		if (j == N - 1) for (int c = 0; c < 3; ++c) lin[(y * W + xx) * 3 + c] /= hs;
	} }); for (auto &t : th) t.join();
	// the new average against the reference (sharp things over it by how much they cover, as seen on screen)
	if (N)
	{
		const std::vector<double> pure = lin; struct { const char *n; double o, l, k, ow, lw; } reg[] = { { "all" }, { "open light" }, { "behind hair" }, { "neon strip" } };
		std::vector<float> img(W * H * 9);
		for (int y = 100; y < H - 100; ++y) for (int xx = 60; xx < W - 60; ++xx)
		{
			const int q = y * W + xx; float cov = 0, nn = 0, o[3], t[3]; if (g_hair) { const float X = xx - 0.1f, Y = y - 0.1f; nn = fmaxf(0, fminf(X + 1, 102.8f) - fmaxf(X, 100.2f)) * fmaxf(0, fminf(Y + 1, 300) - fmaxf(Y, 100)); for (int i = 0; i < 25; ++i) cov += strand(X + (i % 5 + 0.5f) / 5, Y + (i / 5 + 0.5f) / 5) / 25; } // the true share of the pixel, not one frame grid
			float r[3]; for (int c = 0; c < 3; ++c) r[c] = (float)pure[q * 3 + c]; const float tm = 1 / (1 + LightSum::top(r)); for (int c = 0; c < 3; ++c) t[c] = (1 - cov - nn) * r[c] * tm + cov * 0.01f / 1.01f + nn * 20 / 21.f; const float ti = 1 / (1 - LightSum::top(t));
			look(q, o); double eo = 0, el = 0; for (int c = 0; c < 3; ++c) { const double want = 255 * disp(t[c] * ti), old = 255 * lc.inv(sum[q * 3 + c]), now = 255 * disp(o[c]); eo = fmax(eo, fabs(old - want)); el = fmax(el, fabs(now - want)); img[q * 3 + c] = (float)want / 255; img[(W * H + q) * 3 + c] = (float)old / 255; img[(2 * W * H + q) * 3 + c] = (float)now / 255; }
			const int k = nn > 0 ? 3 : cov > 0.02f ? 2 : 1; for (int j : { 0, k }) { reg[j].o += eo * eo; reg[j].l += el * el; reg[j].k++; reg[j].ow = fmax(reg[j].ow, eo); reg[j].lw = fmax(reg[j].lw, el); }
		}
		for (auto &r : reg) if (r.k) printf("      %-12s off by (of 255): stretched display values %5.1f, worst %3.0f | real light %5.1f, worst %3.0f\n", r.n, sqrt(r.o / r.k), r.ow, sqrt(r.l / r.k), r.lw);
		if (g_hair) { double so = 0, sl = 0; float o[3]; for (int i = 0; i < 25; ++i) { const int q = 50 * W + 60 + i * 2; look(q, o); so = fmax(so, 255 * lc.inv(sum[q * 3])); sl = fmax(sl, 255 * disp(o[0])); } printf("      spark of one frame on %.0f: stretched %3.0f | real light %3.0f\n", 255 * lin_to_srgb(0.03), so, sl); const bool fine = sl < 80 && sqrt(reg[2].l / reg[2].k) < 22 && reg[3].lw < 15; /* corner pixel of the strip: 7 % covered, one or two of 22 frames; the 5 x 5 grid of the game is off by 89 there */ puts(fine ? "ok    light behind hair, neon in focus, sparks" : "FAIL  light behind hair, neon in focus, sparks"); if (!fine) return 1; }
		f = fopen((std::string(a[2]) + ".cmp").c_str(), "wb"); fwrite(img.data(), 4, img.size(), f); fclose(f);
		if (g_hair) return 0;
	}
	{ std::vector<float> o(W * H * 3); for (int q = 0; q < W * H; ++q) if (live) for (int c = 0; c < 3; ++c) o[q * 3 + c] = (float)lc.inv(sum[q * 3 + c]); else { look(q, &o[q * 3]); for (int c = 0; c < 3; ++c) o[q * 3 + c] = (float)disp(o[q * 3 + c]); } f = fopen((std::string(a[2]) + ".light").c_str(), "wb"); fwrite(o.data(), 4, o.size(), f); fclose(f); }
	f = fopen(a[2], "wb"); for (auto &v : lin) v = lc.fwd(lin_to_srgb(v > 1 ? 1 : v));
	for (auto *v : { &sum, &ref, &lin }) { std::vector<float> o(v->size()); for (size_t i = 0; i < o.size(); ++i) o[i] = (float)lc.inv((*v)[i]); fwrite(o.data(), 4, o.size(), f); } fclose(f);
	// where does the upper edge of the object sit in every column? distance from a straight line
	auto val = [&](int q) { if (!light) return lc.inv(sum[q * 3 + 1]); float o[3]; look(q, o); return disp(o[1]); };
	std::vector<double> ys; for (int xx = 520; xx < 700; ++xx) for (int y = 180; y < 440; ++y) { const double p0 = val((y - 1) * W + xx), p1 = val(y * W + xx); if (p1 < 0.55) { ys.push_back(y - 1 + (p0 - 0.55) / (p0 - p1 + 1e-9)); break; } }
	double mx = 0, my = 0, xy = 0, xx2 = 0, e2 = 0; const double cnt = (double)ys.size(); for (size_t i = 0; i < ys.size(); ++i) mx += i / cnt, my += ys[i] / cnt; for (size_t i = 0; i < ys.size(); ++i) xy += (i - mx) * (ys[i] - my), xx2 += (i - mx) * (i - mx); for (size_t i = 0; i < ys.size(); ++i) e2 += pow(ys[i] - my - xy / xx2 * (i - mx), 2) / cnt;
	const double lim = live ? 1.5 : 0.25; const bool ok = cnt == 180 && sqrt(e2) < lim; printf("%s  edge of a blurred object in front of lights (%s): off a straight line by %.2f px, limit %.2f\n", ok ? "ok  " : "FAIL", live ? "live view" : light ? "photo, real light" : "photo", sqrt(e2), lim); return !ok;
}
