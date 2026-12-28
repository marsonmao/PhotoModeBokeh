#include "../src/PhotoBokeh.cpp"
#include "gpu.h"
static const int W = 640, H = 360;
static const float F = 1.9f, ZONE = 0.1f, STRENGTH = 4, RL = 38, FAR_Z = 40, NEAR_Z = 1.55f, BACK_Z = 2.6f,
				   CLOSE_Z = 0.475f;
enum Scene { PERSON, RAIL, HAIR, HAIR_BACK, WORN };
struct Seen
{
	float c[3], z;
};
static float moved(float z) { return 1 - F / z; }
static float moved_lens(float z)
{
	const float c = moved(z);
	return c > ZONE ? (c - ZONE) / (1 - ZONE) : c < -ZONE ? c + ZONE : 0;
}
static uint32_t random_at(int x, int y, int n)
{
	uint32_t h = x * 374761393u + y * 668265263u + n * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	h *= 2654435761u;
	return h ^ (h >> 15);
}
static Seen look_at(Scene kind, float (*move)(float), float x, float y, float sx, float sy, int px, int py, int n)
{
	Seen s = { { 0.03f, 0.03f, 0.035f }, FAR_Z };
	auto set = [&](float r, float g, float b, float z) { s = { { r, g, b }, z }; };
	const float u = x - sx * move(FAR_Z), v = y - sy * move(FAR_Z),
				z = kind == HAIR_BACK ? BACK_Z
		: kind == WORN                ? CLOSE_Z
									  : NEAR_Z,
				p = x - sx * move(z), q = y - sy * move(z);
	if (kind == PERSON)
	{
		if (hypotf(u - 90, v - 90) < 4) set(30, 24, 15, FAR_Z);
		if (fabsf(u - 100) < 60 && fabsf(v - 260) < 60) set(0.9f, 4, 3.6f, FAR_Z);
		if (p > 260 && p < 620 && q > 20 && q < 340)
		{
			set(0.05f, 0.04f, 0.035f, z);
			if (hypotf(p - 440, q - 180) < 4) set(30, 24, 15, z);
		}
	}
	else if (kind == WORN && p > 170)
	{
		set(0.05f, 0.04f, 0.035f, z);
		for (int k = 0; k < 4; ++k)
			if (hypotf(p - 255 - k * 17.3f, q - 130 - k * 26.7f) < 1.8f) set(100, 80, 50, z);
	}
	else if (kind == RAIL)
	{
		if (v > 40 && v < 320 && u > 30 && u < 610) set(0.9f, 4, 3.6f, FAR_Z);
		if (fabsf(q - 180 - 0.12f * (p - 320)) < 11) set(0.05f, 0.04f, 0.035f, z);
	}
	else if (p > 30 && p < 610 && q > 30 && q < 330)
	{
		const float k = (p + 0.25f * q) / 9;
		if (fabsf(k - floorf(k) - 0.5f) >= 0.09f) return s;
		set(0.12f, 0.085f, 0.05f, z);
		if (random_at(px, py, n) % 1000 >= 20) return s;
		const float l = fminf(1000.f / (random_at(px, py, n + 1000) % 1000 + 1), 60),
					h = random_at(px, py, n + 2000) % 1000 / 1000.f;
		s.c[0] += l;
		s.c[1] += l * (0.3f + 0.6f * h);
		s.c[2] += l * 0.8f * h * h;
	}
	return s;
}
static void raise(float *c, float s)
{
	const float t = LightSum::top(c);
	if (t > 1)
		for (int i = 0; i < 3; ++i) c[i] *= (1 + (t - 1) * s) / t;
}
static double shown(double v)
{
	v = v > 0 ? v : 0;
	return 255 * pow(v / (1 + v), 1 / 2.2);
}
template <class T> static void rows(T f)
{
	std::vector<std::thread> th;
	for (int t = 0; t < 6; ++t)
		th.emplace_back([&, t] {
			for (int y = t; y < H; y += 6) f(y);
		});
	for (auto &t : th) t.join();
}
static std::vector<float> calculated(Scene kind, float highlights)
{
	const int N = 600;
	std::vector<float> o(W * H * 3);
	rows([&](int y) {
		for (int x = 0; x < W; ++x)
			for (int j = 0; j < N; ++j)
			{
				const float l = sqrtf((j + 0.5f) / N) * RL, a = j * 2.3999632f;
				Seen s = look_at(kind, moved_lens, x + 0.5f, y + 0.5f, cosf(a) * l, sinf(a) * l, x, y, j);
				raise(s.c, highlights);
				for (int c = 0; c < 3; ++c) o[(y * W + x) * 3 + c] += s.c[c] / N;
			}
	});
	return o;
}
struct Lens
{
	Gpu g;
	std::string text;
	ID3D11ComputeShader *prep[2], *tile[2], *gather[2][2], *fill[2][2], *part[4], *whole;
	bool open(const char *path)
	{
		if (!g.open(true) || (text = Gpu::source(path)).empty()) return false;
		for (int photo = 0; photo < 2; ++photo)
		{
			auto make = [&](const char *entry, int field, int pt) {
				return g.shader(text, entry,
					{ { "FIELD", field ? "1" : "0" }, { "CELLS", photo ? "1" : "0" }, { "LENS_COC", photo ? "1" : "0" },
						{ "POINTS", "22" }, { "PART", std::to_string(pt) } });
			};
			prep[photo] = make("main_prep", 0, 0);
			tile[photo] = make("main_tile", 0, 0);
			for (int f = 0; f < 2; ++f)
				gather[photo][f] = make("main_gather", f, 0), fill[photo][f] = make("main_fill", f, 0);
			if (photo)
				for (int i = 0; i < 4; ++i) part[i] = make("main_comp", 0, i + 1);
			else
				whole = make("main_comp", 0, 0);
		}
		return true;
	}
	std::vector<float> picture(Scene kind, bool photo, float highlights)
	{
		using T = Gpu::Tex;
		MvSettings m;
		m.hdr = true;
		m.gap = 0.5f;
		float *l = m.look[photo];
		const int hw = W / 2, hh = H / 2, ds = !photo ? 3 : kind == RAIL ? 2 : 1;
		const DXGI_FORMAT F4 = DXGI_FORMAT_R16G16B16A16_FLOAT, F2 = DXGI_FORMAT_R16G16_FLOAT,
						  FF = DXGI_FORMAT_R32G32B32A32_FLOAT;
		static T col = g.tex(W, H, FF),
				 depths[3] = { g.tex(W, H, DXGI_FORMAT_R32_FLOAT), g.tex(W / 2, H / 2, DXGI_FORMAT_R32_FLOAT),
					 g.tex(W / 3, H / 3, DXGI_FORMAT_R32_FLOAT) },
				 pn = g.tex(hw, hh, F4), pf = g.tex(hw, hh, F4), pc = g.tex(hw, hh, F2), tc = g.tex(hw, hh, F2),
				 g0 = g.tex(hw, hh, F4), g1 = g.tex(hw, hh, F4), fl = g.tex(hw, hh, F4), nl = g.tex(hw, hh, F4),
				 out = g.tex(W, H, FF);
		const T dep = depths[ds - 1];
		std::vector<float> cam(157 * 4), c(W * H * 4), z(W * H), o(W * H * 3), raw[4];
		cam[100] = cam[104] = 1;
		g.constants(12, cam.data(), 157 * 16);
		std::vector<LightSum> sum(W * H);
		l[LOOK_STRENGTH] = photo ? STRENGTH * m.gap : STRENGTH;
		l[LOOK_MAX_RADIUS] = 80;
		if (text.find("HIGHLIGHTS") == std::string::npos)
			l[2] = (highlights - 1) * 8 / 1.5f, l[3] = 0.2f;
		else
			l[LOOK_HIGHLIGHTS] = highlights;
		l[LOOK_DISC_EDGE] = photo ? -1.f : 0;
		l[LOOK_GAP] = m.gap;
		l[LOOK_VALID] = 1;
		if (photo && kind == WORN) photo_move(m, -moved_lens(CLOSE_Z) * RL / 2 / 80);
		for (int i = 0; i < (photo ? kLens : 1); ++i)
		{
			const LensPoint p = lens_point(m, i);
			const float sx = photo ? p.x * RL : 0, sy = photo ? -p.y * RL : 0, jx = photo ? lens_jitter(i, 7) : 0,
						jy = photo ? lens_jitter(i, 3) : 0;
			rows([&](int y) {
				for (int x = 0; x < W; ++x)
				{
					const Seen s = look_at(kind, moved, x + 0.5f + jx, y + 0.5f + jy, sx, sy, x, y, i);
					memcpy(&c[(y * W + x) * 4], s.c, 12);
					if (y % ds == ds / 2 && x % ds == ds / 2 && x / ds < W / ds)
						z[y / ds * (W / ds) + x / ds] = 1 / s.z;
				}
			});
			g.x->UpdateSubresource(col.t, 0, nullptr, c.data(), W * 16, 0);
			g.x->UpdateSubresource(dep.t, 0, nullptr, z.data(), W / ds * 4, 0);
			const float coc = RL / 2 / (8.64f * STRENGTH);
			float k[32] = { 1.f / hw, 1.f / hh, 0, 0, sx / W, F, coc, sy / H, coc, 8.64f, ZONE, photo ? -2.f - i : -1.f,
				1, 1, 1, 1 };
			memcpy(k + kLookAt, l, 64);
			g.constants(6, k, 128);
			g.pass(prep[photo], { dep, col }, { pn, pf, pc }, hw, hh);
			g.pass(tile[photo], { pc, pc }, { T{}, T{}, tc }, hw, hh);
			for (int f : { 1, 0 })
				g.pass(gather[photo][f], { f ? pf : pn, tc }, { g0, g1 }, hw, hh),
					g.pass(fill[photo][f], { g0, g1, tc }, { f ? fl : nl }, hw, hh);
			for (int j = 0; j < (photo ? 4 : 1); ++j)
				g.pass(photo ? part[j] : whole, { nl, fl, col, dep }, { out }, W, H), g.read(out, raw[j]);
			float w[3];
			lens_weights(m, i, w);
			if (photo)
				for (int q = 0; q < W * H; ++q)
					sum[q].add(&raw[0][q * 4], &raw[1][q * 4], &raw[2][q * 4], &raw[3][q * 4], w[1]);
		}
		for (int q = 0; q < W * H; ++q)
			if (!photo)
				memcpy(&o[q * 3], &raw[0][q * 4], 12);
			else
			{
				float n[2];
				light_near(sum.data(), W, H, q % W, q / W, kReach * RL, n);
				sum[q].get(&o[q * 3], n[0], n[1]);
			}
		return o;
	}
};
static double light(const std::vector<float> &v, int x, int y, int r, float base)
{
	double s = 0;
	for (int j = y - r; j <= y + r; ++j)
		for (int i = x - r; i <= x + r; ++i) s += v[(j * W + i) * 3 + 1] - base;
	return s;
}
static double spots(const std::vector<float> &v)
{
	const int R = 20;
	std::vector<double> s(W * H), sum((W + 1) * (H + 1));
	int n = 0, all = 0;
	for (int q = 0; q < W * H; ++q) s[q] = shown(LightSum::top(&v[q * 3]));
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			sum[(y + 1) * (W + 1) + x + 1] =
				s[y * W + x] + sum[y * (W + 1) + x + 1] + sum[(y + 1) * (W + 1) + x] - sum[y * (W + 1) + x];
	for (int y = 70; y < H - 70; ++y)
		for (int x = 70; x < W - 70; ++x, ++all)
		{
			auto at = [&](int j, int i) { return sum[j * (W + 1) + i]; };
			n += s[y * W + x] > 20 +
					(at(y + R + 1, x + R + 1) - at(y - R, x + R + 1) - at(y + R + 1, x - R) + at(y - R, x - R)) /
						((2 * R + 1) * (2 * R + 1));
		}
	return 100. * n / all;
}
static double speck(const std::vector<float> &v)
{
	double most = 0;
	for (int y = 110; y < 230; ++y)
		for (int x = 235; x < 330; ++x)
		{
			double m = 0;
			int n = 0;
			for (int j = -4; j <= 4; ++j)
				for (int i = -4; i <= 4; ++i)
					if (i * i + j * j > 9) m += v[((y + j) * W + x + i) * 3], ++n;
			most = fmax(most, shown(v[(y * W + x) * 3]) - shown(m / n));
		}
	return most;
}
static double off_line(const std::vector<float> &v)
{
	double worst = 0;
	for (int side : { -1, 1 })
	{
		std::vector<double> e;
		for (int x = 160; x < 480; ++x)
		{
			const int mid = (int)lroundf(180 + 0.12f * (x - 320));
			auto at = [&](int k) { return shown(v[((mid + side * k) * W + x) * 3 + 1]); };
			const double half = (at(0) + at(30)) / 2;
			int k = 0;
			while (k < 30 && at(k) < half) ++k;
			e.push_back(mid + side * (k - (at(k) - half) / fmax(at(k) - at(k - 1), 1e-6)));
		}
		const double n = (double)e.size();
		double mx = (n - 1) / 2, my = 0, xy = 0, xx = 0, s = 0;
		for (double q : e) my += q / n;
		for (size_t i = 0; i < e.size(); ++i) xy += (i - mx) * (e[i] - my), xx += (i - mx) * (i - mx);
		for (size_t i = 0; i < e.size(); ++i) s += pow(e[i] - my - xy / xx * (i - mx), 2) / n;
		worst = fmax(worst, sqrt(s));
	}
	return worst;
}
int main(int, char **a)
{
	Lens lens;
	if (!lens.open(a[1])) return 2;
	int bad = 0;
	auto check = [&](bool ok, const char *f, auto... v) {
		bad += !ok;
		printf(ok ? "ok    " : "FAIL  ");
		printf(f, v...);
		puts("");
		fflush(stdout);
	};
	for (const float s : { 1.f, 2.5f, 8.f })
	{
		const auto want = calculated(PERSON, s);
		std::vector<float> got[2];
		auto part = [&](const std::vector<float> &a, const std::vector<float> &b, int x, int y, int r, float base) {
			return light(a, x, y, r, base) / light(b, x, y, r, base);
		};
		for (int photo = 0; photo < 2; ++photo)
		{
			const auto &v = got[photo] = lens.picture(PERSON, photo, s);
			const double lamp = part(v, want, 90, 90, 60, 0.03f), sign = part(v, want, 100, 260, 30, 0.03f),
						 worn = part(v, want, 440, 180, 60, 0.04f);
			check(fabs(lamp - 1) < 0.15 && fabs(sign - 1) < 0.05 && fabs(worn - 1) < 0.1,
				"%s, highlights %g: light of a small lamp %.2f, a big sign %.2f, a small lamp on a blurred person in front %.2f of a calculated lens",
				photo ? "photo" : "live", s, lamp, sign, worn);
		}
		const double same = part(got[1], got[0], 90, 90, 60, 0.03f);
		check(fabs(same - 1) < 0.1, "highlights %g: the small lamp in the photo has %.2f of the live view's light", s,
			same);
	}
	const double line = off_line(lens.picture(RAIL, true, 8));
	check(line < 0.25,
		"photo, highlights 8: a blurred railing in front of a bright sign is off a straight line by %.2f px (calculated lens %.2f)",
		line, off_line(calculated(RAIL, 8)));
	for (const float s : { 1.f, 2.5f })
		for (Scene k : { HAIR, HAIR_BACK })
		{
			const double got = spots(lens.picture(k, true, s)), want = spots(calculated(k, s));
			check(got <= want + 1,
				"photo, highlights %g: glints on hair %s the focus, %.1f %% bright spots (calculated lens %.1f %%)", s,
				k == HAIR ? "in front of" : "behind", got, want);
		}
	for (const float s : { 1.f, 2.5f, 8.f })
	{
		const double most = speck(lens.picture(WORN, true, s));
		check(most < 2,
			"photo, highlights %g: tiny lamps on a strongly blurred person leave no sharp specks, %.1f of 255", s,
			most);
	}
	puts(bad ? "FAILED" : "ALL PASS");
	return bad;
}
