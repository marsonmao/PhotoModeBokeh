#include "../src/PhotoBokeh.cpp"
#include "gpu.h"
static const int W = 960, H = 640;
static const float RL = 57, ZONEW = 0.166f, F = 1.898f;
static float ZN = 1.45f, ZF = 40;
static float cz(float z) { return 1 - F / z; }
static bool inside(float x, float y)
{
	const float u = (x - 480) * 0.985f + (y - 380) * -0.174f, v = (x - 480) * 0.174f + (y - 380) * 0.985f;
	return (fabsf(u) < 260 && fabsf(v) < 90) || hypotf(x - 330, y - 480) < 70;
}
static float g_lamp = 0, g_near = 0, g_size = 8, g_wall = 0;
static bool g_dark = false, g_neon = false;
static void back(float x, float y, float *c)
{
	auto set = [&](float r, float g, float b) {
		c[0] = r;
		c[1] = g;
		c[2] = b;
	};
	set(0.03f, 0.03f, 0.035f);
	if (g_neon && fmodf(x, 30) < 16 && fmodf(y, 45) < 20)
	{
		const int k = (int)(x / 30) * 7 + (int)(y / 45) * 13;
		if (k % 3 == 0)
			set(6, 1, 4);
		else if (k % 3 == 1)
			set(1, 5, 6);
		else
			set(4, 3, 0.6f);
	}
	if (g_dark) return;
	if (y > 60 && y < 600)
	{
		if (x > 300 && x < 400)
			set(3.f, 2.6f, 0.9f);
		else if (x > 420 && x < 470)
			set(0.9f, 0.3f, 2.2f);
		else if (x > 500 && x < 860)
			set(1.2f, 3.2f, 3.6f);
	}
	if (hypotf(x - 640, y - 200) < 5) set(30, 30, 30);
	if (g_lamp > 0 && hypotf(x - 130, y - 200) < 8) set(g_lamp, g_lamp * 0.8f, g_lamp * 0.5f);
}
static bool g_hair = false;
static int g_frame = 0;
static uint32_t dot(int x, int y, int n)
{
	uint32_t h = x * 374761393u + y * 668265263u + n * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return (h ^ (h >> 16)) & 1023;
}
static float strand(float x, float y)
{
	float c = 0;
	for (int i = 0; i < 40; ++i)
	{
		const float d = fabsf(x - (200 + i * 14.3f + 6 * sinf(i * 7.1f) + 9 * sinf(y * 0.013f + i))),
					r = 0.75f + 0.6f * (i % 3);
		c = fmaxf(c, r + 0.8f - d);
	}
	return c < 0 ? 0 : c > 1 ? 1 : c;
}
static bool neon(float x, float y) { return x > 100.2f && x < 102.8f && y > 100 && y < 300.5f; }
static bool hair(float x, float y, int px, int py, float *q)
{
	if (neon(x, y))
	{
		q[0] = q[1] = q[2] = 20;
		return true;
	}
	if (strand(x, y) * 1024 <= dot(px, py, g_frame)) return false;
	q[0] = q[1] = q[2] = 0.01f;
	return true;
}
static void front(float x, float y, float *c)
{
	const float t = 0.02f + 0.02f * (fmodf(x + 4000, 90) < 45);
	c[0] = t * 1.3f;
	c[1] = t;
	c[2] = t * 0.9f;
	if (g_near > 0 && hypotf(x - 560, y - 380) < g_size)
	{
		c[0] = g_near;
		c[1] = g_near * 0.8f;
		c[2] = g_near * 0.5f;
	}
}
static void raise(float *q, float s)
{
	const float t = LightSum::top(q);
	if (t > 1)
		for (int c = 0; c < 3; ++c) q[c] *= (1 + (t - 1) * s) / t;
}
int main(int argc, char **a)
{
	const std::string s = Gpu::source(a[1]);
	Gpu gpu;
	if (!gpu.open(true)) return 2;
	ID3D11DeviceContext *x = gpu.x;
	FILE *f = nullptr;
	bool light = false;
	for (int i = 3; i < argc; ++i)
		if (!strcmp(a[i], "@light")) light = true;
	MvSettings m;
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@move=%f", &m.move);
	m.gap = 1 - 0.5f * m.move;
	const float strength = 4, maxR = 79;
	float highlights = 2.5f;
	bool live = false;
	for (int i = 3; i < argc; ++i)
	{
		if (!strncmp(a[i], "@back=", 6)) ZF = (float)atof(a[i] + 6);
		if (!strncmp(a[i], "@front=", 7)) ZN = (float)atof(a[i] + 7);
		if (!strcmp(a[i], "@live")) live = true;
		if (!strcmp(a[i], "@hair")) g_hair = true;
		if (!strcmp(a[i], "@dark")) g_dark = true;
		if (!strcmp(a[i], "@neon")) g_dark = g_neon = true;
	}
	const float gap = live ? 1.f : m.gap;
	m.hdr = light;
	const int frames = live ? 1 : lens_points(m), ds = live ? 3 : 1;
	for (int i = 3; i < argc; ++i)
		if (!strncmp(a[i], "HIGHLIGHTS=", 11)) highlights = (float)atof(a[i] + 11);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@lamp=%f", &g_lamp);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@near=%f", &g_near);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@size=%f", &g_size);
	for (int i = 3; i < argc; ++i) sscanf(a[i], "@wall=%f", &g_wall);
	bool fly = false;
	for (int i = 3; i < argc; ++i)
		if (!strcmp(a[i], "@fly")) fly = true;
	bool by_value = false;
	float look_v[16] = {};
	for (int i = 3; i < argc; ++i)
		if (!strcmp(a[i], "@look")) by_value = true;
	int part = 0;
	auto shader = [&](const char *entry, int field) {
		std::vector<std::pair<std::string, std::string>> v = { { "FIELD", field ? "1" : "0" },
			{ "SAMPLE_COUNT", "128" }, { "RADIUS_SCALE", std::to_string(strength * gap) },
			{ "MAX_RADIUS", std::to_string(live || m.move == 1 ? maxR : maxR * m.gap) },
			{ "HIGHLIGHTS", std::to_string(highlights) }, { "DISC_EDGE", live ? "0" : "(-1.0)" },
			{ "CELLS", live ? "0" : "1" }, { "GAP", std::to_string(m.gap) },
			{ "MOVE", std::to_string(live ? 1.f : m.move) }, { "LENS_COC", live ? "0" : "1" },
			{ "PART", std::to_string(part) }, { "POINTS", light ? "22" : "25" } };
		for (int i = 3; i < argc; ++i)
		{
			if (a[i][0] == '@') continue;
			std::string q = a[i];
			const size_t e = q.find('=');
			if (q.compare(0, e, "HIGHLIGHTS")) v.push_back({ q.substr(0, e), q.substr(e + 1) });
		}
		if (by_value)
		{
			static const char *names[] = { "RADIUS_SCALE", "MAX_RADIUS", "", "HIGHLIGHTS", "BLADES", "BLADE_ROT",
				"ANAMORPHIC", "CAT_EYE", "DISC_EDGE", "FRINGE", "LOOK_EDGE", "GAP", "FOCUS_VIEW" };
			for (int i = 0; i < 13; ++i)
				for (size_t q = 0; q < v.size();)
					if (v[q].first == names[i])
					{
						look_v[i] = (float)atof(v[q].second.c_str() + (v[q].second[0] == '('));
						v.erase(v.begin() + q);
					}
					else
						++q;
			look_v[13] = live ? 0 : 1 - m.move;
			look_v[15] = 1;
		}
		return gpu.shader(s, entry, v);
	};
	std::vector<float> g(157 * 4);
	g[100] = 1;
	g[104] = 1;
	gpu.constants(12, g.data(), 157 * 16);
	using T = Gpu::Tex;
	auto tex = [&](int w, int h, DXGI_FORMAT fm) { return gpu.tex(w, h, fm); };
	auto pass = [&](ID3D11ComputeShader *c, std::vector<T> in, std::vector<T> o, int w, int h) {
		gpu.pass(c, in, o, w, h);
	};
	const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT;
	const int hw = W / 2, hh = H / 2;
	T col = tex(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT), dep = tex(W / ds, H / ds, DXGI_FORMAT_R32_FLOAT),
	  pn = tex(hw, hh, F4), pf = tex(hw, hh, F4), pc = tex(hw, hh, F2), tc = tex(hw, hh, F2), g0 = tex(hw, hh, F4),
	  g1 = tex(hw, hh, F4), fl = tex(hw, hh, F4), nl = tex(hw, hh, F4), out = tex(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
	std::vector<float> raw;
	ID3D11ComputeShader *pt4[4] = {}, *cp = shader("main_prep", 0), *ct = shader("main_tile", 0),
						*gf = shader("main_gather", 1), *gn = shader("main_gather", 0), *ff = shader("main_fill", 1),
						*fn = shader("main_fill", 0), *cc = shader("main_comp", 0);
	if (!live)
		for (int i = 0; i < 4; ++i)
		{
			part = i + 1;
			pt4[i] = shader("main_comp", 0);
		}
	std::vector<LightSum> ls(live ? 0 : W * H);
	std::vector<float> lp[4];
	std::vector<double> sum(W * H * 3), ref(W * H * 3), lin(W * H * 3);
	std::vector<float> cv(W * H * 4), dv(W * H);
	auto disp = [&](float v) { return floor(lin_to_srgb(v < 0 ? 0 : v > 1 ? 1 : v) * 255 + 0.5) / 255; };
	const float coc = RL / 2 / (8.64f * strength);
	for (int i = 0; i < frames; ++i)
	{
		g_frame = i;
		auto wall = [](float y) { return g_wall > 0 && y > 335; };
		const LensPoint p = lens_point(m, i);
		const float sx = live ? 0 : p.x * RL, sy = live ? 0 : -p.y * RL,
					jx = light ? lens_jitter(i, 7) : (i % 5) * 0.2f, jy = light ? lens_jitter(i, 3) : (i / 5) * 0.2f;
		for (int y = 0; y < H; ++y)
			for (int xx = 0; xx < W; ++xx)
			{
				const float X = xx + jx, Y = y + jy, nx = X - sx * cz(ZN), ny = Y - sy * cz(ZN);
				const bool low = wall(Y - sy * cz(g_wall));
				bool in = !g_hair && inside(nx, ny);
				float *q = &cv[(y * W + xx) * 4];
				if (g_hair)
					in = hair(X, Y, xx, y, q);
				else if (in)
					front(nx, ny, q);
				if (in)
				{}
				else if (low)
					q[0] = q[1] = q[2] = 0.02f;
				else
					back(X - sx * cz(ZF), Y - sy * cz(ZF), q);
				q[3] = 1;
				if (!live) dv[y * W + xx] = 1 / (in ? g_hair ? F : ZN : low ? g_wall : ZF);
				if (g_hair && xx == 60 + i * 2 && y == 50) q[0] = q[1] = q[2] = 100, dv[y * W + xx] = 1 / F;
			}
		if (fly && (live || i == 7))
			for (int y = 0; y < 2; ++y)
				for (int q = 0; q < 2; ++q)
					for (int c = 0; c < 3; ++c) cv[((y + 90) * W + 200 + q) * 4 + c] = 100;
		if (live)
			for (int y = 0; y < H / ds; ++y)
				for (int xx = 0; xx < W / ds; ++xx)
					dv[y * (W / ds) + xx] = 1 /
						(inside(xx * ds + 1 + 0.9f, y * ds + 1 - 0.8f) ? ZN
								: wall(y * ds + 1)                     ? g_wall
																	   : ZF);
		x->UpdateSubresource(col.t, 0, nullptr, cv.data(), W * 16, 0);
		x->UpdateSubresource(dep.t, 0, nullptr, dv.data(), W / ds * 4, 0);
		float k[32] = { 1.f / hw, 1.f / hh, 0, 0, sx / W, F, coc, sy / H, coc, 8.64f, ZONEW, live ? -1.f : -2.f - i, 1,
			1, 1, 1 };
		memcpy(k + kLookAt, look_v, 64);
		gpu.constants(6, k, 128);
		pass(cp, { dep, col }, { pn, pf, pc }, hw, hh);
		pass(ct, { pc, pc }, { T{}, T{}, tc }, hw, hh);
		pass(gf, { pf, tc }, { g0, g1 }, hw, hh);
		pass(ff, { g0, g1, tc }, { fl }, hw, hh);
		pass(gn, { pn, tc }, { g0, g1 }, hw, hh);
		pass(fn, { g0, g1, tc }, { nl }, hw, hh);
		pass(cc, { nl, fl, col, dep }, { out }, W, H);
		gpu.read(out, raw);
		float w[3];
		lens_weights(m, i, w);
		for (int y = 0; y < H; ++y)
		{
			const float *q = &raw[y * W * 4];
			for (int xx = 0; xx < W; ++xx)
				for (int c = 0; c < 3; ++c)
					sum[(y * W + xx) * 3 + c] += srgb_to_lin(disp(q[xx * 4 + c])) * (live ? 1 : w[c]) / frames;
		}
		if (live) continue;
		for (int k2 = 0; k2 < 4; ++k2)
		{
			pass(pt4[k2], { nl, fl, col, dep }, { out }, W, H);
			gpu.read(out, lp[k2]);
		}
		for (int q = 0; q < W * H; ++q) ls[q].add(&lp[0][q * 4], &lp[1][q * 4], &lp[2][q * 4], &lp[3][q * 4], w[1]);
	}
	auto look = [&](int q, float *o) {
		float n[2];
		light_near(ls.data(), W, H, q % W, q / W, kReach * RL, n);
		ls[q].get(o, n[0], n[1]);
	};
	int N = 0;
	for (int i = 3; i < argc; ++i)
		if (!strcmp(a[i], "@ref")) N = 800;
	std::vector<std::thread> th;
	const int from = g_hair ? 100 : 0;
	for (int t = 0; t < 6; ++t)
		th.emplace_back([&, t] {
			for (int y = from + t; y < H - from; y += 6)
				for (int xx = 0; xx < W; ++xx)
					for (int j = 0; j < N; ++j)
					{
						const double l = sqrt((j + 0.5) / N), an = j * 2.399963229728653;
						const float sx = (float)(cos(an) * l * RL), sy = (float)(sin(an) * l * RL), cn = cz(ZN) + ZONEW,
									cb0 = cz(ZF), cf = cb0 > ZONEW ? (cb0 - ZONEW) / (1 - ZONEW) : 0;
						float q[3];
						if (!g_hair && inside(xx - sx * cn, y - sy * cn))
							front(xx - sx * cn, y - sy * cn, q);
						else
							back(xx - sx * cf, y - sy * cf, q);
						raise(q, highlights);
						for (int c = 0; c < 3; ++c)
							ref[(y * W + xx) * 3 + c] += fmin(q[c], 1) / N, lin[(y * W + xx) * 3 + c] += q[c] / N;
					}
		});
	for (auto &t : th) t.join();
	if (N)
	{
		const std::vector<double> pure = lin;
		struct
		{
			const char *n;
			double o, l, k, ow, lw;
		} reg[] = { { "all" }, { "open light" }, { "behind hair" }, { "neon strip" } };
		std::vector<float> img(W * H * 9);
		for (int y = 100; y < H - 100; ++y)
			for (int xx = 60; xx < W - 60; ++xx)
			{
				const int q = y * W + xx;
				float cov = 0, nn = 0, o[3], t[3];
				if (g_hair)
				{
					const float X = xx - 0.1f, Y = y - 0.1f;
					nn = fmaxf(0, fminf(X + 1, 102.8f) - fmaxf(X, 100.2f)) *
						fmaxf(0, fminf(Y + 1, 300.5f) - fmaxf(Y, 100));
					for (int i = 0; i < 25; ++i) cov += strand(X + (i % 5 + 0.5f) / 5, Y + (i / 5 + 0.5f) / 5) / 25;
				}
				float r[3], neon[3] = { 20, 20, 20 };
				raise(neon, highlights);
				for (int c = 0; c < 3; ++c) r[c] = (float)pure[q * 3 + c];
				const float tm = 1 / (1 + LightSum::top(r));
				for (int c = 0; c < 3; ++c)
					t[c] = (1 - cov - nn) * r[c] * tm + cov * 0.01f / 1.01f + nn * neon[0] / (1 + neon[0]);
				const float ti = 1 / (1 - LightSum::top(t));
				look(q, o);
				double eo = 0, el = 0;
				for (int c = 0; c < 3; ++c)
				{
					const double want = 255 * disp(t[c] * ti), old = 255 * lin_to_srgb(sum[q * 3 + c]),
								 now = 255 * disp(o[c]);
					eo = fmax(eo, fabs(old - want));
					el = fmax(el, fabs(now - want));
					img[q * 3 + c] = (float)want / 255;
					img[(W * H + q) * 3 + c] = (float)old / 255;
					img[(2 * W * H + q) * 3 + c] = (float)now / 255;
				}
				const int k = nn > 0 ? 3 : cov > 0.02f ? 2 : 1;
				for (int j : { 0, k })
				{
					reg[j].o += eo * eo;
					reg[j].l += el * el;
					reg[j].k++;
					reg[j].ow = fmax(reg[j].ow, eo);
					reg[j].lw = fmax(reg[j].lw, el);
				}
			}
		for (auto &r : reg)
			if (r.k)
				printf(
					"      %-12s off by (of 255): stretched display values %5.1f, worst %3.0f | real light %5.1f, worst %3.0f\n",
					r.n, sqrt(r.o / r.k), r.ow, sqrt(r.l / r.k), r.lw);
		if (g_hair)
		{
			double so = 0, sl = 0;
			float o[3];
			for (int i = 0; i < 25; ++i)
			{
				const int q = 50 * W + 60 + i * 2;
				look(q, o);
				so = fmax(so, 255 * lin_to_srgb(sum[q * 3]));
				sl = fmax(sl, 255 * disp(o[0]));
			}
			printf("      spark of one frame on %.0f: stretched %3.0f | real light %3.0f\n", 255 * lin_to_srgb(0.03),
				so, sl);
			const bool fine = sl < 80 && sqrt(reg[2].l / reg[2].k) < 22 && reg[3].lw < 15;
			puts(fine ? "ok    light behind hair, neon in focus, sparks"
					  : "FAIL  light behind hair, neon in focus, sparks");
			if (!fine) return 1;
		}
		f = fopen((std::string(a[2]) + ".cmp").c_str(), "wb");
		fwrite(img.data(), 4, img.size(), f);
		fclose(f);
		if (g_hair) return 0;
	}
	{
		std::vector<float> o(W * H * 3);
		for (int q = 0; q < W * H; ++q)
			if (live)
				for (int c = 0; c < 3; ++c) o[q * 3 + c] = (float)lin_to_srgb(sum[q * 3 + c]);
			else
			{
				look(q, &o[q * 3]);
				for (int c = 0; c < 3; ++c) o[q * 3 + c] = (float)disp(o[q * 3 + c]);
			}
		f = fopen((std::string(a[2]) + ".light").c_str(), "wb");
		fwrite(o.data(), 4, o.size(), f);
		fclose(f);
	}
	f = fopen(a[2], "wb");
	for (auto &v : lin) v = fmin(v, 1);
	for (auto *v : { &sum, &ref, &lin })
	{
		std::vector<float> o(v->size());
		for (size_t i = 0; i < o.size(); ++i) o[i] = (float)lin_to_srgb((*v)[i]);
		fwrite(o.data(), 4, o.size(), f);
	}
	fclose(f);
	auto val = [&](int q) {
		if (!light) return lin_to_srgb(sum[q * 3 + 1]);
		float o[3];
		look(q, o);
		return disp(o[1]);
	};
	std::vector<double> ys;
	for (int xx = 520; xx < 700; ++xx)
		for (int y = 180; y < 440; ++y)
		{
			const double p0 = val((y - 1) * W + xx), p1 = val(y * W + xx);
			if (p1 < 0.55)
			{
				ys.push_back(y - 1 + (p0 - 0.55) / (p0 - p1 + 1e-9));
				break;
			}
		}
	double mx = 0, my = 0, xy = 0, xx2 = 0, e2 = 0;
	const double cnt = (double)ys.size();
	for (size_t i = 0; i < ys.size(); ++i) mx += i / cnt, my += ys[i] / cnt;
	for (size_t i = 0; i < ys.size(); ++i) xy += (i - mx) * (ys[i] - my), xx2 += (i - mx) * (i - mx);
	for (size_t i = 0; i < ys.size(); ++i) e2 += pow(ys[i] - my - xy / xx2 * (i - mx), 2) / cnt;
	const double lim = live ? 1.5 : 0.25;
	const bool ok = cnt == 180 && sqrt(e2) < lim;
	printf("%s  edge of a blurred object in front of lights (%s): off a straight line by %.2f px, limit %.2f\n",
		ok ? "ok  " : "FAIL",
		live        ? "live view"
			: light ? "photo, real light"
					: "photo",
		sqrt(e2), lim);
	return !ok;
}
