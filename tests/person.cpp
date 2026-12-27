#include "../src/PhotoBokeh.cpp"
#include "gpu.h"
static const int W = 960, H = 640; static const float F = 8.1f, ZONE = 0.1f, STRENGTH = 4, MAX_RADIUS = 80, REACH = 46.4f, FAR_Z = 4000;
enum Seen { BODY, GROUND, LIGHTS };
struct Scene { const char *name; float body, ground, most[2]; Seen what = BODY; float step = 2; };
struct Hit { Seen what; float z; };
static float moved(float z) { return 1 - F / z; }
static float blurred(float z) { const float c = moved(z); return c > ZONE ? (c - ZONE) / (1 - ZONE) : c < -ZONE ? fmaxf(c + ZONE, -2 * MAX_RADIUS / REACH) : 0; }
static bool figure(float x, float y)
{
	const float u = fabsf(x - 480);
	return hypotf(u / 90, (y - 170) / 110) < 1 || (u < 45 && y > 200 && y < 420) || (y > 330 && hypotf(u / 260, (y - 520) / 190) < 1 && !(y > 500 && fabsf(u - 175) < 18));
}
static Hit look(const Scene &s, float (*move)(float), float x, float y, float sx, float sy)
{
	if (figure(x - sx * move(s.body), y - sy * move(s.body))) return { BODY, s.body };
	return s.ground > 0 && (s.ground < FAR_Z ? y - sy * move(s.ground) > 260 : x - sx * move(FAR_Z) > 480) ? Hit{ GROUND, s.ground } : Hit{ LIGHTS, FAR_Z };
}
template <class T> static void rows(T f) { std::vector<std::thread> th; for (int t = 0; t < 6; ++t) th.emplace_back([&, t] { for (int y = t; y < H; y += 6) f(y); }); for (auto &t : th) t.join(); }
static std::vector<float> calculated(const Scene &s, Seen what)
{
	const int N = 300; std::vector<float> o(W * H);
	rows([&](int y) { for (int x = 0; x < W; ++x) for (int j = 0; j < N; ++j) { const float l = sqrtf((j + 0.5f) / N) * REACH, a = j * 2.3999632f; o[y * W + x] += (look(s, blurred, x + 0.5f, y + 0.5f, cosf(a) * l, sinf(a) * l).what == what) / (float)N; } });
	return o;
}
struct Lens
{
	Gpu g; std::string text; ID3D11ComputeShader *prep[2], *tile[2], *gather[2][2], *fill[2][2], *part[2][4];
	bool open(const char *path)
	{
		if (!g.open(true) || (text = Gpu::source(path)).empty()) return false;
		for (int photo = 0; photo < 2; ++photo)
		{
			auto make = [&](const char *entry, int field, int pt) { return g.shader(text, entry, { { "FIELD", field ? "1" : "0" }, { "CELLS", photo ? "1" : "0" }, { "LENS_COC", photo ? "1" : "0" }, { "LIGHT", photo ? "1" : "0" }, { "POINTS", "22" }, { "PART", std::to_string(pt) } }); };
			prep[photo] = make("main_prep", 0, 0); tile[photo] = make("main_tile", 0, 0); for (int f = 0; f < 2; ++f) gather[photo][f] = make("main_gather", f, 0), fill[photo][f] = make("main_fill", f, 0);
			for (int i = 0; i < (photo ? 4 : 1); ++i) part[photo][i] = make("main_comp", 0, photo ? i + 1 : 0);
		}
		return true;
	}
	std::vector<float> share(const Scene &s, bool photo)
	{
		using T = Gpu::Tex; const int hw = W / 2, hh = H / 2, ds = photo ? 1 : 3; const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT, FF = DXGI_FORMAT_R32G32B32A32_FLOAT;
		static T col = g.tex(W, H, FF), depths[2] = { g.tex(W / 3, H / 3, DXGI_FORMAT_R32_FLOAT), g.tex(W, H, DXGI_FORMAT_R32_FLOAT) }, pn = g.tex(hw, hh, F4), pf = g.tex(hw, hh, F4), pc = g.tex(hw, hh, F2), tc = g.tex(hw, hh, F2), g0 = g.tex(hw, hh, F4), g1 = g.tex(hw, hh, F4), fl = g.tex(hw, hh, F4), nl = g.tex(hw, hh, F4), out = g.tex(W, H, FF);
		const T dep = depths[photo]; const float coc = REACH / 2 / (8.64f * STRENGTH); MvSettings m; m.gap = photo ? 0.5f : 0;
		float *look_ = m.look[photo]; look_[LOOK_STRENGTH] = STRENGTH * (photo ? m.gap : 1); look_[LOOK_MAX_RADIUS] = MAX_RADIUS; look_[LOOK_DISC_EDGE] = photo ? -1.f : 0; look_[LOOK_VALID] = 1; if (photo) photo_move(m, (-moved(s.body) - ZONE) * REACH / 2 / MAX_RADIUS);
		std::vector<float> cam(157 * 4), c(W * H * 4), z(W * H), o(W * H), raw[4]; cam[100] = cam[104] = 1; g.constants(12, cam.data(), 157 * 16); std::vector<LightSum> sum(photo ? W * H : 0);
		for (int i = 0; i < (photo ? kLens : 1); ++i)
		{
			const LensPoint p = photo ? lens_point(m, i) : LensPoint{}; const float sx = p.x * REACH, sy = -p.y * REACH, jx = photo ? lens_jitter(i, 7) : 0, jy = photo ? lens_jitter(i, 3) : 0;
			rows([&](int y) { for (int x = 0; x < W; ++x) { const Hit h = look(s, moved, x + 0.5f + jx, y + 0.5f + jy, sx, sy); for (int k = 0; k < 3; ++k) c[(y * W + x) * 4 + k] = k == h.what ? 0.25f : 0; if (x % ds == ds / 2 && y % ds == ds / 2 && y / ds < H / ds) z[y / ds * (W / ds) + x / ds] = 1 / h.z; } });
			g.x->UpdateSubresource(col.t, 0, nullptr, c.data(), W * 16, 0); g.x->UpdateSubresource(dep.t, 0, nullptr, z.data(), W / ds * 4, 0);
			float k[32] = { 1.f / hw, 1.f / hh, 0, 0, sx / W, F, coc, sy / H, coc, 8.64f, ZONE, photo ? -2.f - i : -1.f, 1, 1, 1, 1 }; memcpy(k + kLookAt, look_, 64); g.constants(6, k, 128);
			g.pass(prep[photo], { dep, col }, { pn, pf, pc }, hw, hh); g.pass(tile[photo], { pc, pc }, { T{}, T{}, tc }, hw, hh);
			for (int f : { 1, 0 }) g.pass(gather[photo][f], { f ? pf : pn, tc }, { g0, g1 }, hw, hh), g.pass(fill[photo][f], { g0, g1, tc }, { f ? fl : nl }, hw, hh);
			for (int j = 0; j < (photo ? 4 : 1); ++j) g.pass(part[photo][j], { nl, fl, col, dep }, { out }, W, H), g.read(out, raw[j]);
			float w[3]; lens_weights(m, i, w); if (photo) rows([&](int y) { for (int q = y * W; q < (y + 1) * W; ++q) sum[q].add(&raw[0][q * 4], &raw[1][q * 4], &raw[2][q * 4], &raw[3][q * 4], w[1]); });
		}
		for (int q = 0; q < W * H; ++q) { float v[3]; if (photo) sum[q].get(v); o[q] = (photo ? v[s.what] : raw[0][q * 4 + s.what]) * 4; }
		return o;
	}
};
int main(int, char **a)
{
	Lens lens; if (!lens.open(a[1])) return 2; int bad = 0; std::vector<float> last; const float edge = F / (1 + ZONE + 2 * MAX_RADIUS / REACH);
	for (const Scene &s : { Scene{ "in front of far lights", 2.1f, 0, { 0.03f, 0.02f } }, { "in front of slightly blurred ground", 2.1f, 6, { 0.025f, 0.015f } }, { "nearly at the blur limit, sign behind", edge * 1.08f, FAR_Z, { 0, 0.02f }, GROUND },
		{ "just below the blur limit, sign behind", edge * 1.005f, FAR_Z, { 0, 0.02f }, GROUND }, { "just above it, sign behind", edge / 1.005f, FAR_Z, { 0, 0.02f }, GROUND, 0.02f }, { "at twice the limit, sign behind", edge / 1.8f, FAR_Z, { 0, 0.02f }, GROUND }, { "at twice the limit, far lights", edge / 1.8f, 0, { 0, 0.02f } } })
	{
		const auto want = calculated(s, s.what), body = calculated(s, BODY);
		for (int photo = s.most[0] ? 0 : 1; photo < 2; ++photo)
		{
			const auto got = lens.share(s, photo); double off = 0, step = 0; int n = 0, wrong = 0;
			for (int y = 40; y < H - 40; ++y) for (int x = 0; x < W; ++x) if (const int q = y * W + x; body[q] > 0.02f) { const double e = fabs(got[q] - want[q]); off += e; ++n; wrong += e > 0.1; if (last.size()) step = fmax(step, fabs(got[q] - last[q])); }
			const bool ok = off / n < s.most[photo] && wrong < n * 0.01 && step < s.step; bad += !ok; printf("%s  %s, a strongly blurred person %s: covers what is behind as in a calculated lens, off by %.1f %% (limit %.1f), by more than 10 %% on %.1f %% of the person, at most %.1f %% from the scene before\n", ok ? "ok  " : "FAIL", photo ? "photo" : "live", s.name, off / n * 100, s.most[photo] * 100, 100. * wrong / n, step * 100); fflush(stdout); last = got;
		}
	}
	puts(bad ? "FAILED" : "ALL PASS"); return bad;
}
