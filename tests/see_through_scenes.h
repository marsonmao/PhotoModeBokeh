#pragma once
#include "../src/lens/Lens.h"
constexpr int W = 960, H = 640;
static const float ZONE = 0.1f, STRENGTH = 4, MAX_RADIUS = 80, REACH = 46.4f;
static float F = 2;
struct C3
{
	float r, g, b;
};
static C3 operator*(C3 a, float k) { return { a.r * k, a.g * k, a.b * k }; }
static C3 operator+(C3 a, C3 b) { return { a.r + b.r, a.g + b.g, a.b + b.b }; }
struct Layer4
{
	C3 c;
	C3 t;
	bool on;
};
struct Scene
{
	const char *name;
	float focus, body, holo, back;
};
static const Scene kScenes[] = { { "1_in_focus", 2, 2, 1.97f, 40 }, { "2_blurred_back_sharp", 12, 2.05f, 2, 12 },
	{ "3_in_front_of_V", 3, 3, 1.6f, 40 }, { "5_behind_V", 2, 2, 6, 40 } };
static float moved(float z) { return 1 - F / z; }
static float blurred(float z)
{
	const float c = moved(z);
	return c > ZONE ? (c - ZONE) / (1 - ZONE) : c < -ZONE ? c + ZONE : 0;
}
static float wave(float x) { return 0.5f + 0.5f * sinf(x); }
static bool figure(float x, float y)
{
	const float u = fabsf(x - 400);
	return hypotf(u / 80, (y - 190) / 100) < 1 || (u < 40 && y > 220 && y < 420) ||
		(y > 330 && hypotf(u / 230, (y - 520) / 190) < 1 && !(y > 500 && fabsf(u - 155) < 18));
}
static C3 skin(float x, float y)
{
	const float s = (fmodf(x + 1000, 14) < 2 || fmodf(y + 1000, 22) < 2) ? 0.10f : 0.22f;
	return y < 300 ? C3{ s * 1.5f, s * 1.1f, s * 0.9f } : C3{ s * 0.5f, s * 0.6f, s };
}
static C3 room(float x, float y)
{
	C3 c = C3{ 0.05f, 0.06f, 0.09f } + C3{ 0.05f, 0.03f, 0.02f } * wave(y * 0.02f);
	if (fmodf(x + 2000, 60) < 4 || fmodf(y + 2000, 48) < 4) c = { 0.16f, 0.13f, 0.11f };
	const float gx = floorf((x + 2000) / 75), gy = floorf((y + 2000) / 90),
				px = (gx + 0.3f + 0.4f * wave(gx * 7 + gy * 3)) * 75 - 2000,
				py = (gy + 0.3f + 0.4f * wave(gx * 5 + gy * 11)) * 90 - 2000;
	if (hypotf(x - px, y - py) < 5)
	{
		const int k = (int)(gx * 3 + gy * 5) % 3;
		c = k == 0 ? C3{ 9, 3.5f, 1.2f } : k == 1 ? C3{ 1.5f, 4, 9 } : C3{ 8, 1.5f, 5 };
	}
	return c;
}
static Layer4 clothing(float x, float y)
{
	Layer4 none = { {}, { 1, 1, 1 }, false };
	float edge = 1e9f;
	auto ear = [&](float cx, float lean) {
		const float v = (150 - y) / 110, half = 46 * (1 - v), mid = cx + lean * v;
		if (v < 0 || v > 1) return -1.f;
		return half - fabsf(x - mid);
	};
	for (float e :
		{ ear(345, -28), ear(455, 28),
			(x > 560 && x < 850 && y > 150 && y < 470) ? fminf(fminf(x - 560, 850 - x), fminf(y - 150, 470 - y)) : -1.f,
			(y > 380 && y < 560 && fabsf(x - 400) < 120) ? 120 - fabsf(x - 400) : -1.f })
		if (e > 0) edge = fminf(edge, e);
	if (edge > 1e8f) return none;
	const float rim = expf(-edge / 4), line = fmodf(y + 1000, 9) < 3 ? 1.f : 0.45f,
				a = fminf(0.28f + 0.35f * line * 0.6f + 0.35f * rim, 0.95f), e = 0.22f * line + 0.9f * rim;
	return { { 0.12f * e, 0.95f * e, 0.55f * e }, { 1 - a, 1 - a, 1 - a }, true };
}
template <class T> static void rows(T f)
{
	std::vector<std::thread> th;
	for (int t = 0; t < 2; ++t)
		th.emplace_back([&, t] {
			for (int y = t; y < H; y += 2) f(y);
		});
	for (auto &t : th) t.join();
}
struct Cell
{
	C3 body, room, c;
	float t[3];
	bool isBody, on;
};
static constexpr int FINE = 3, EDGE = 64, TW = (W + 2 * EDGE) * FINE, TH = (H + 2 * EDGE) * FINE;
static std::vector<Cell> g_cells;
static void prepare()
{
	g_cells.resize((size_t)TW * TH);
	std::vector<std::thread> th;
	for (int t = 0; t < 2; ++t)
		th.emplace_back([&, t] {
			for (int y = t; y < TH; y += 2)
				for (int x = 0; x < TW; ++x)
				{
					const float u = (x + 0.5f) / FINE - EDGE, v = (y + 0.5f) / FINE - EDGE;
					Cell &c = g_cells[(size_t)y * TW + x];
					c.isBody = figure(u, v);
					c.body = skin(u, v);
					c.room = room(u, v);
					const Layer4 l = clothing(u, v);
					c.c = l.c;
					c.t[0] = l.t.r;
					c.t[1] = l.t.g;
					c.t[2] = l.t.b;
					c.on = l.on;
				}
		});
	for (auto &t : th) t.join();
}
static const Cell &cell(float u, float v)
{
	const int x = std::clamp((int)((u + EDGE) * FINE), 0, TW - 1), y = std::clamp((int)((v + EDGE) * FINE), 0, TH - 1);
	return g_cells[(size_t)y * TW + x];
}
static bool g_bare = false;
struct Seen
{
	C3 all, opaque;
	Layer4 l, whole;
	float zb, zh;
};
static Seen look(const Scene &s, float (*move)(float), float x, float y, float sx, float sy)
{
	auto at = [&](float z, float &u, float &v) {
		u = x - sx * move(z);
		v = y - sy * move(z);
	};
	float u, v;
	Seen o;
	at(s.body, u, v);
	const Cell &b = cell(u, v);
	if (b.isBody)
		o.opaque = b.body, o.zb = s.body;
	else
	{
		at(s.back, u, v);
		o.opaque = cell(u, v).room;
		o.zb = s.back;
	}
	at(s.holo, u, v);
	const Cell &h = cell(u, v);
	o.whole = o.l = g_bare ? Layer4{ {}, { 1, 1, 1 }, false } : Layer4{ h.c, { h.t[0], h.t[1], h.t[2] }, h.on };
	if (o.l.on && s.holo > o.zb) o.l = { {}, { 1, 1, 1 }, false };
	o.zh = o.l.on ? s.holo : 0;
	o.all = { o.l.c.r + o.opaque.r * o.l.t.r, o.l.c.g + o.opaque.g * o.l.t.g, o.l.c.b + o.opaque.b * o.l.t.b };
	return o;
}
using Image = std::vector<float>;
static void put(Image &i, int q, C3 c, float a = 1)
{
	i[q * 4] = c.r;
	i[q * 4 + 1] = c.g;
	i[q * 4 + 2] = c.b;
	i[q * 4 + 3] = a;
}
static Image reference(const Scene &s, int N)
{
	Image o(W * H * 4);
	rows([&](int y) {
		for (int x = 0; x < W; ++x)
		{
			C3 c = {};
			for (int j = 0; j < N; ++j)
			{
				const float l = sqrtf((j + 0.5f) / N) * REACH, a = j * 2.3999632f, jx = fmodf(j * 0.754877f, 1),
							jy = fmodf(j * 0.569840f, 1);
				c = c + look(s, blurred, x + jx, y + jy, cosf(a) * l, sinf(a) * l).all;
			}
			put(o, y * W + x, c * (1.f / N));
		}
	});
	return o;
}
struct View
{
	int w, h;
	float holo = 1;
	Image full, small, layer, solid;
};
static float halton(int i, int base)
{
	float r = 0, b = 1.f / base;
	for (; i; i /= base, b /= base) r += (i % base) * b;
	return r;
}
static View view_of(const Scene &s, int scale, float sx, float sy, float jx, float jy, int settle)
{
	View n;
	n.w = W / scale;
	n.h = H / scale;
	n.holo = s.holo;
	const int w = n.w, h = n.h;
	n.full.resize(W * H * 4);
	n.small.resize(w * h * 4);
	n.layer.resize(w * h * 4);
	n.solid.resize(w * h);
	rows([&](int y) {
		for (int x = 0; x < W; ++x)
		{
			C3 c = {};
			const int k = settle > 1 ? 4 : 1;
			for (int j = 0; j < k * k; ++j)
				c = c +
					look(s, moved, x + (k > 1 ? (j % k + 0.5f) / k : 0.5f + jx),
						y + (k > 1 ? (j / k + 0.5f) / k : 0.5f + jy), sx, sy)
						.all;
			put(n.full, y * W + x, c * (1.f / (k * k)));
		}
	});
	const float hx = settle > 1 ? halton(settle, 2) : 0.5f + jx / scale,
				hy = settle > 1 ? halton(settle, 3) : 0.5f + jy / scale;
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			const Seen e = look(s, moved, (x + hx) * scale, (y + hy) * scale, sx, sy);
			const int q = y * w + x;
			put(n.small, q, e.opaque);
			put(n.layer, q, e.whole.c, 1 - e.whole.t.g);
			n.solid[q] = 1 / e.zb;
		}
	return n;
}
