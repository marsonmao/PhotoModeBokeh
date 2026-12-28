#pragma once

#include "Lens.h"

static double srgb_to_lin(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double lin_to_srgb(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1.0 / 2.4) - 0.055; }
static float g_accLut[3][256];
static struct
{
	bool on;
	int W, H;
	CatGrid sum;
} g_cat = {};

struct Brightest
{
	int16_t *v[3];
	size_t px;
	int W, H;
	float w[32][3];
	std::vector<CatGrid> cat;
};
static Brightest g_top = {};
static void top_free()
{
	if (g_top.v[0]) VirtualFree(g_top.v[0], 0, MEM_RELEASE);
	g_top = {};
}
static void top_alloc(size_t px)
{
	if (g_top.px != px)
	{
		top_free();
		g_top.v[0] = (int16_t *)VirtualAlloc(nullptr, px * 24, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		if (!g_top.v[0]) return;
		g_top.px = px;
	}
	g_top.v[1] = g_top.v[0] + px * 4;
	g_top.v[2] = g_top.v[1] + px * 4;
	g_top.cat.clear();
	std::fill(g_top.v[0], g_top.v[0] + px * 12, (int16_t)-32768);
}
template <class F> static void in_threads(size_t n, F f)
{
	std::thread th[4];
	for (size_t i = 0; i < 4; ++i) th[i] = std::thread(f, n * i / 4, n * (i + 1) / 4);
	for (auto &x : th) x.join();
}
static void open5(const uint8_t *src, uint8_t *out, uint8_t *tmp, int W, int H, int y0, int y1)
{
	const size_t P = (size_t)W * 4;
	uint8_t *b = tmp;
	auto rows5 = [&](const uint8_t *const *r, uint8_t *__restrict o, bool small) {
		const uint8_t *__restrict p = r[0], *__restrict q = r[1], *__restrict m = r[2], *__restrict t = r[3],
								  *__restrict u = r[4];
		if (small)
			for (size_t i = 0; i < P; ++i)
			{
				uint8_t v = p[i] < q[i] ? p[i] : q[i];
				v = v < m[i] ? v : m[i];
				v = v < t[i] ? v : t[i];
				o[i] = v < u[i] ? v : u[i];
			}
		else
			for (size_t i = 0; i < P; ++i)
			{
				uint8_t v = p[i] > q[i] ? p[i] : q[i];
				v = v > m[i] ? v : m[i];
				v = v > t[i] ? v : t[i];
				o[i] = v > u[i] ? v : u[i];
			}
	};
	auto line5 = [&](const uint8_t *__restrict r, uint8_t *__restrict o, bool small) {
		auto at = [&](size_t i, int d) {
			const long long x = (long long)(i / 4) + d;
			return r[(x < 0 ? 0 : x >= W ? W - 1 : x) * 4 + i % 4];
		};
		auto edge = [&](size_t from, size_t to) {
			for (size_t i = from; i < to; ++i)
			{
				uint8_t v = at(i, 0);
				for (int d = -2; d <= 2; ++d)
				{
					const uint8_t n = at(i, d);
					if (small ? n < v : n > v) v = n;
				}
				o[i] = v;
			}
		};
		edge(0, 8);
		edge(P - 8, P);
		if (small)
			for (size_t i = 8; i < P - 8; ++i)
			{
				uint8_t v = r[i - 8] < r[i - 4] ? r[i - 8] : r[i - 4];
				v = v < r[i] ? v : r[i];
				v = v < r[i + 4] ? v : r[i + 4];
				o[i] = v < r[i + 8] ? v : r[i + 8];
			}
		else
			for (size_t i = 8; i < P - 8; ++i)
			{
				uint8_t v = r[i - 8] > r[i - 4] ? r[i - 8] : r[i - 4];
				v = v > r[i] ? v : r[i];
				v = v > r[i + 4] ? v : r[i + 4];
				o[i] = v > r[i + 8] ? v : r[i + 8];
			}
	};
	uint8_t *line = tmp + P * 36;
	const uint8_t *r[5];
	auto clampy = [&](int y) { return y < 0 ? 0 : y >= H ? H - 1 : y; };
	for (int y = y0 - 2; y < y1 + 2; ++y)
	{
		for (int d = 0; d < 5; ++d) r[d] = src + clampy(y + d - 2) * P;
		rows5(r, line, true);
		line5(line, b + (y - y0 + 2) * P, true);
	}
	for (int y = y0; y < y1; ++y)
	{
		for (int d = 0; d < 5; ++d) r[d] = b + (y - y0 + d) * P;
		rows5(r, line, false);
		line5(line, out + (y - y0) * P, false);
	}
}
static void top_add(const uint8_t *src, int frame, int W, int H)
{
	static uint8_t narrow[256][256];
	if (!narrow[255][0])
	{
		double lin[256];
		for (int i = 0; i < 256; ++i) lin[i] = srgb_to_lin(i / 255.0);
		for (int v = 0; v < 256; ++v)
			for (int o = 0; o < 256; ++o)
			{
				const double all = lin[v] * 2 / 3, x = all > 0.02 ? (lin[v] - fmax(lin[v] / 3, lin[o])) / all : 0;
				narrow[v][o] = (uint8_t)lround(7 * (x < 0 ? 0 : x));
			}
	}
	constexpr int B = 32;
	const size_t P = (size_t)W * 4;
	in_threads((H + B - 1) / B, [&](size_t from, size_t to) {
		std::vector<uint8_t> tmp(P * 37), open(P * B), deg(P);
		for (int y0 = (int)from * B; y0 < (int)to * B && y0 < H; y0 += B)
		{
			const int y1 = y0 + B < H ? y0 + B : H;
			open5(src, open.data(), tmp.data(), W, H, y0, y1);
			for (int y = y0; y < y1; ++y)
			{
				const size_t at0 = y * P;
				int16_t *__restrict a = g_top.v[0] + at0, *__restrict b = g_top.v[1] + at0,
									*__restrict e = g_top.v[2] + at0;
				const uint8_t *__restrict s = src + at0, *__restrict o = open.data() + (y - y0) * P;
				uint8_t *__restrict g = deg.data();
				for (size_t i = 0; i < P; ++i) g[i] = s[i] > 100 && s[i] != o[i] ? narrow[s[i]][o[i]] : 0;
				const int f = frame * 8 - 32768;
				for (size_t i = 0; i < P; ++i)
				{
					const int16_t k = (int16_t)(s[i] * 256 + g[i] + f), x = a[i], z = b[i], q = e[i],
								  hi = x > k ? x : k, lo = x > k ? k : x, hi2 = z > lo ? z : lo, lo2 = z > lo ? lo : z;
					a[i] = hi;
					b[i] = hi2;
					e[i] = q > lo2 ? q : lo2;
				}
			}
		}
	});
}
static size_t top_limit(float *dst)
{
	const int W = g_top.W, H = g_top.H;
	float lin[256];
	for (int i = 0; i < 256; ++i) lin[i] = (float)srgb_to_lin(i / 255.0);
	std::atomic<size_t> total{ 0 };
	in_threads(g_top.px, [&](size_t from, size_t to) {
		size_t num = 0;
		for (size_t p = from; p < to; ++p)
		{
			bool any = false;
			for (int ch = 0; ch < 3; ++ch)
			{
				const size_t i = p * 4 + ch;
				const int k[2] = { g_top.v[0][i] + 32768, g_top.v[1][i] + 32768 };
				if (!((k[0] | k[1]) & 7)) continue;
				const float third = lin[(g_top.v[2][i] + 32768) >> 8];
				for (int r = 0; r < 2; ++r)
				{
					const int v = k[r] >> 8, n = k[r] >> 3 & 31;
					const float low = r ? lin[v] / 3 : 0, wide = lin[v] - lin[v] * 2 / 3 * (k[r] & 7) / 7,
								plain = wide > low ? wide : low, extra = lin[v] - (plain > third ? plain : third);
					if (extra <= 0.02f) continue;
					float w = g_top.w[n][ch];
					if (!g_top.cat.empty())
					{
						const CatGrid &g = g_top.cat[n];
						const float gx = (p % W + 0.5f) / W * kGx, gy = (p / W + 0.5f) / H * kGy;
						const int x = (int)gx, y = (int)gy;
						const float fx = gx - x, fy = gy - y;
						w = (g.w[y][x][ch] * (1 - fx) + g.w[y][x + 1][ch] * fx) * (1 - fy) +
							(g.w[y + 1][x][ch] * (1 - fx) + g.w[y + 1][x + 1][ch] * fx) * fy;
					}
					dst[i] -= extra * w;
					any = true;
				}
			}
			num += any;
		}
		total += num;
	});
	return total;
}
static void acc_add(float *dst, const uint8_t *src, size_t px, const float lut[3][256])
{
	for (size_t i = 0; i < px; ++i, dst += 4, src += 4)
	{
		dst[0] += lut[0][src[0]];
		dst[1] += lut[1][src[1]];
		dst[2] += lut[2][src[2]];
		dst[3] += src[3] * (1.0f / 255.0f);
	}
}
static void acc_add_cat(float *dst, const uint8_t *src, int W, int H, const float lut[3][256], const CatGrid &g)
{
	auto run = [&](int y0, int y1) {
		for (int y = y0; y < y1; ++y)
			cat_row(g, W, H, y, [&](int x, int n, const float *a, const float *k) {
				float *d = dst + ((size_t)y * W + x) * 4;
				const uint8_t *s = src + ((size_t)y * W + x) * 4;
				for (int i = 0; i < n; ++i, d += 4, s += 4)
				{
					d[0] += lut[0][s[0]] * (a[0] + k[0] * i);
					d[1] += lut[1][s[1]] * (a[1] + k[1] * i);
					d[2] += lut[2][s[2]] * (a[2] + k[2] * i);
					d[3] += s[3] * (1.0f / 255.0f);
				}
			});
	};
	std::thread th[4];
	for (int i = 0; i < 4; ++i) th[i] = std::thread(run, H * i / 4, H * (i + 1) / 4);
	for (auto &x : th) x.join();
}
static void acc_even(float *dst, int W, int H, uint32_t count, const CatGrid &sum)
{
	auto run = [&](int y0, int y1) {
		for (int y = y0; y < y1; ++y)
			cat_row(sum, W, H, y, [&](int x, int n, const float *a, const float *k) {
				float *d = dst + ((size_t)y * W + x) * 4;
				for (int i = 0; i < n; ++i, d += 4)
					for (int c = 0; c < 3; ++c) d[c] *= count / fmaxf(a[c] + k[c] * i, 1e-3f);
			});
	};
	std::thread th[4];
	for (int i = 0; i < 4; ++i) th[i] = std::thread(run, H * i / 4, H * (i + 1) / 4);
	for (auto &x : th) x.join();
}
static void acc_finish(float *dst, size_t px, uint32_t count)
{
	constexpr int N = 1 << 14;
	std::vector<float> t(N + 2);
	for (int i = 0; i < N + 2; ++i)
	{
		const double u = (double)i / N;
		t[i] = (float)(lin_to_srgb(u * u) * count);
	}
	const float s = 1.0f / count;
	auto run = [&](size_t a, size_t b) {
		for (float *p = dst + a * 4, *e = dst + b * 4; p < e; p += 4)
			for (int k = 0; k < 3; ++k)
			{
				float u = p[k] * s;
				u = u <= 0 ? 0 : u >= 1 ? N : sqrtf(u) * N;
				const int i = (int)u;
				p[k] = t[i] + (t[i + 1] - t[i]) * (u - i);
			}
	};
	std::thread th[4];
	for (int i = 0; i < 4; ++i) th[i] = std::thread(run, px * i / 4, px * (i + 1) / 4);
	for (auto &x : th) x.join();
}

static struct
{
	int num;
	std::vector<uint8_t> lo, hi;
} g_show = {};
static void show_add(float *d, const uint8_t *s, size_t n, bool finished)
{
	if (finished && g_show.num)
		in_threads(n, [&](size_t a, size_t b) {
			uint8_t *__restrict lo = g_show.lo.data(), *__restrict hi = g_show.hi.data();
			float *__restrict o = d;
			const uint8_t *__restrict q = s;
			for (size_t i = a; i < b; ++i)
			{
				o[i] += q[i];
				lo[i] = lo[i] < q[i] ? lo[i] : q[i];
				hi[i] = hi[i] > q[i] ? hi[i] : q[i];
			}
		});
	else
	{
		in_threads(n, [&](size_t a, size_t b) {
			float *__restrict o = d;
			const uint8_t *__restrict q = s;
			for (size_t i = a; i < b; ++i) o[i] = q[i];
		});
		if (finished)
		{
			g_show.lo.assign(s, s + n);
			g_show.hi.assign(s, s + n);
		}
	}
	g_show.num += finished;
}
static void show_finish(float *d, size_t n, uint32_t count)
{
	const int N = g_show.num;
	const float k = count / 255.0f / (N > 2 ? N - 2 : N > 0 ? N : 1);
	in_threads(n, [&](size_t a, size_t b) {
		float *__restrict o = d;
		const uint8_t *lo = g_show.lo.data(), *hi = g_show.hi.data();
		for (size_t i = a; i < b; ++i) o[i] = (N > 2 ? o[i] - lo[i] - hi[i] : o[i]) * k;
	});
	g_show = {};
}
