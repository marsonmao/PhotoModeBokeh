#pragma once

#include "Look.h"

constexpr float kUnitsPerMetre = 131072;
template <class T> struct Axes
{
	T right[3], up[3], ahead[3];
};
template <class T> static Axes<T> camera_axes(const float q[4])
{
	const T x = q[0], y = q[1], z = q[2], w = q[3];
	return { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
		{ 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) },
		{ 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) } };
}

constexpr float kNearWider = 0.04f, kNearFrom = 0.2f, kNearTo = 0.8f, kNearMove = 0.15f;
static float near_move(float over)
{
	const float x = fminf(fmaxf((over - kNearFrom) / (kNearTo - kNearFrom), 0), 1),
				m = 1 - (1 - kNearMove) * x * x * (3 - 2 * x);
	return over > 1 ? fminf(m, kNearWider / (over - 1)) : m;
}
static void photo_move(MvSettings &s, float over)
{
	float *p = s.look[1];
	if (s.move == 1)
	{
		s.whole[0] = s.gap;
		s.whole[1] = p[LOOK_STRENGTH];
		s.whole[2] = p[LOOK_MAX_RADIUS];
		s.whole[3] = p[LOOK_HELD];
	}
	const float g = s.whole[0], m = g > 0.05f ? near_move(over) : 1;
	const float own = m < 1 ? 1 - (1 - g) * m : g;
	s.move = m;
	s.gap = own;
	p[LOOK_STRENGTH] = m < 1 ? s.whole[1] * own / g : s.whole[1];
	p[LOOK_MAX_RADIUS] = m < 1 ? s.whole[2] * own : s.whole[2];
	p[LOOK_HELD] = 1 - m;
	if (g > 0) p[LOOK_GAP] = own;
}

static int lens_points(const MvSettings &s)
{
	return s.hdr && !g_lightBroken.load(std::memory_order_relaxed) ? kLens : kFrames;
}
struct LensPoint
{
	float x, y, l, qx, qy;
};
static int lens_order(int n, int points) { return points == kLens ? (n * 3 + 5) % kLens : (n * 7 + 6) % kFrames; }
static LensPoint lens_point(const MvSettings &s, int n)
{
	const int N = lens_points(s), j = lens_order(n, N);
	const double l = sqrt((j + 0.5) / N), a = j * 2.399963229728653;
	double shape = 1.0;
	if (s.blades >= 3)
	{
		const double seg = 6.283185307179586 / s.blades;
		double b = a - s.bladeRotation * 3.141592653589793 / 180.0;
		b -= seg * floor(b / seg);
		shape = cos(3.141592653589793 / s.blades) / cos(b - seg * 0.5);
	}
	const double k = l * s.move;
	return { (float)(-cos(a) * k * shape * (1.0 - 0.5 * s.anamorphic)), (float)(sin(a) * k * shape), (float)l,
		(float)(-cos(a) * k), (float)(-sin(a) * k) };
}
constexpr float kPixelStep = 0.8f;
static float lens_jitter(int m, int step)
{
	return m < kLens ? fminf(fmaxf((m * step % kLens + 0.5f) / kLens - 0.1f, 0), kPixelStep) : kPixelStep / 2;
}
static double smooth01(double a, double b, double x)
{
	x = (x - a) / (b - a);
	x = x < 0 ? 0 : x > 1 ? 1 : x;
	return x * x * (3 - 2 * x);
}
static double lens_profile(const MvSettings &s, double l)
{
	return s.discEdge < 0 ? 1 + s.discEdge * l * l : 1 + 3.0 * s.discEdge * smooth01(0.6, 0.9, l);
}
struct CellSample
{
	float x, y, v;
};
static bool cells_on(const MvSettings &s) { return s.gap > 0.05f; }
static float shape_at(const MvSettings &s, float x, float y)
{
	if (s.blades < 3) return 1;
	const float seg = 6.2831853f / s.blades;
	float b = atan2f(-y, -x) - s.bladeRotation * 0.01745329252f;
	b -= seg * floorf(b / seg);
	return cosf(3.14159265f / s.blades) / cosf(b - seg * 0.5f);
}
static int cell_samples(const MvSettings &s, int n, CellSample *o)
{
	auto at = [&](int m, float &x, float &y) {
		const LensPoint p = lens_point(s, m);
		const float k = shape_at(s, p.qx, p.qy);
		x = p.qx * k;
		y = p.qy * k;
	};
	const int N = lens_points(s);
	float px[kFrames], py[kFrames];
	for (int m = 0; m < N; ++m) at(m, px[m], py[m]);
	int num = 0;
	for (int ring = 0; ring <= 7; ++ring)
		for (int i = 0; i < (ring ? 6 * ring : 1); ++i)
		{
			const float r = ring / 7.5f, a = ring ? 6.2831853f * (i + (ring & 1 ? 0.5f : 0.0f)) / (6 * ring) : 0,
						qx = r * cosf(a), qy = r * sinf(a);
			const float k = s.gap * shape_at(s, qx, qy), x = px[n] + qx * k, y = py[n] + qy * k, f = shape_at(s, x, y),
						ex = x / f, ey = y / f, l = hypotf(ex, ey);
			if (l > 1) continue;
			float sum = 0;
			for (int m = 0; m < N; ++m)
			{
				const float vx = x - px[m], vy = y - py[m], h = s.gap * shape_at(s, vx, vy),
							t = 1 - (vx * vx + vy * vy) / (h * h);
				if (t > 0) sum += t;
			}
			o[num++] = { ex, ey, (float)((1 - r * r) / fmaxf(sum, 1e-3f) * lens_profile(s, l)) };
		}
	return num;
}
static void lens_weights(const MvSettings &s, int n, float w[3])
{
	const int N = lens_points(s);
	if (cells_on(s))
	{
		double sum = 0, own = 0;
		CellSample c[169];
		for (int i = 0; i < N; ++i)
		{
			double m = 0;
			for (int k = cell_samples(s, i, c); k--;) m += c[k].v;
			sum += m;
			if (i == n) own = m;
		}
		w[0] = w[1] = w[2] = (float)(own * N / sum);
		return;
	}
	const double sign[3] = { 1, 0, -1 };
	for (int c = 0; c < 3; ++c)
	{
		double sum = 0, own = 1;
		for (int i = 0; i < N; ++i)
		{
			const double l = lens_point(s, i).l, v = lens_profile(s, l) * (1 + s.fringe * 1.4 * (l - 0.667) * sign[c]);
			sum += v;
			if (i == n) own = v;
		}
		w[c] = (float)(own * N / sum);
	}
}
constexpr int kGx = 64, kGy = 36;
struct CatGrid
{
	float w[kGy + 1][kGx + 1][3];
};
static void cat_grid(const MvSettings &s, int n, const float w[3], CatGrid &g)
{
	const LensPoint p = lens_point(s, n);
	const bool cells = cells_on(s);
	CellSample cs[169];
	const int num = cells ? cell_samples(s, n, cs) : 0;
	for (int j = 0; j <= kGy; ++j)
		for (int i = 0; i <= kGx; ++i)
		{
			const float sx = ((float)i / kGx - 0.5f) * 1.743f * 1.1f * s.catEye,
						sy = ((float)j / kGy - 0.5f) * 0.981f * 1.1f * s.catEye;
			float m = (1.0f - hypotf(p.qx - sx, p.qy - sy)) * 2.5f + 0.5f;
			m = m < 0 ? 0 : m > 1 ? 1 : m;
			if (cells)
			{
				float t = 0;
				for (int k = 0; k < num; ++k)
				{
					const float d = (1 - hypotf(cs[k].x - sx, cs[k].y - sy)) * 10 + 0.5f;
					t += cs[k].v * (d < 0 ? 0 : d > 1 ? 1 : d);
				}
				g.w[j][i][0] = g.w[j][i][1] = g.w[j][i][2] = t / 20;
				continue;
			}
			for (int c = 0; c < 3; ++c) g.w[j][i][c] = m * w[c];
		}
}
template <class F> static void cat_row(const CatGrid &g, int W, int H, int y, F f)
{
	const float v = (y + 0.5f) / H * kGy;
	const int j = (int)v < kGy ? (int)v : kGy - 1;
	const float fy = v - j, k = (float)kGx / W;
	for (int i = 0, x = 0; i < kGx; ++i)
	{
		const int e = i == kGx - 1 ? W : (int)((int64_t)(i + 1) * W / kGx);
		float a[3], d[3];
		for (int c = 0; c < 3; ++c)
		{
			const float l = g.w[j][i][c] * (1 - fy) + g.w[j + 1][i][c] * fy,
						r = g.w[j][i + 1][c] * (1 - fy) + g.w[j + 1][i + 1][c] * fy;
			d[c] = (r - l) * k;
			a[c] = l + ((x + 0.5f) * k - i) * (r - l);
		}
		f(x, e - x, a, d);
		x = e;
	}
}
static float lens_texels(const MvSettings &s, const DofInfo &d)
{
	const float F = d.focus, t = F - 1.0f, mix = t < 0 ? 0 : t > 1 ? 1 : t;
	auto at = [&](float depth) {
		const float part = 1.0f - F / depth;
		return d.coc / (part > 0.5f ? part : 0.5f);
	};
	const float wide = at(1.2f * F + d.coc / d.farSlope);
	const float lens = 5.0f * d.farSlope, close = lens > d.coc ? at(1.2f * F / (1.0f - d.coc / lens)) : lens;
	float r = (close + (wide - close) * mix) * d.scale * s.strength, cap = s.maxRadius;
	return r > cap ? cap : r;
}
static float lens_radius(const MvSettings &s, const DofInfo &d, float fovDeg)
{
	return lens_texels(s, d) * d.ndcPerTexel * d.focus * tanf(fovDeg * 0.5f * 0.01745329252f);
}
static float lens_coc(const MvSettings &s, const DofInfo &d) { return lens_texels(s, d) / (d.scale * s.strength); }
static float sharp_zone(const MvSettings &s, const DofInfo &d)
{
	const float N = d.farSlope < 1.0f ? 1.0f / d.farSlope : 1.0f, z = s.sharpDepth * 0.01f * log2f(N) * 0.25f;
	return z > 0.6f ? 0.6f : z;
}
