#include "see_through_game.h"

static int g_bad = 0;
static void check(bool ok, const char *format, ...)
{
	char s[300];
	va_list a;
	va_start(a, format);
	vsnprintf(s, sizeof s, format, a);
	va_end(a);
	printf("%s  %s\n", ok ? "ok  " : "FAIL", s);
	fflush(stdout);
	g_bad += !ok;
}

struct LensBlock
{
	float c[32] = {};
	LensBlock(const MvSettings &m, int frame, float sx, float sy)
	{
		const float coc = REACH / 2 / (8.64f * STRENGTH);
		const float k[16] = { 2.f / W, 2.f / H, 0, 0, sx / W, F, coc, sy / H, coc, 8.64f, ZONE,
			frame < 0 ? -1.f : -2.f - frame, 1, 1, 1, 1 };
		memcpy(c, k, sizeof k);
		memcpy(c + kLookAt, m.look[m.photo], 64);
	}
};
static MvSettings settings(bool photo, float nearest)
{
	MvSettings m;
	m.photo = photo;
	m.hdr = true;
	m.gap = photo ? 0.5f : 0;
	float *l = m.look[photo];
	l[LOOK_STRENGTH] = STRENGTH * (photo ? m.gap : 1);
	l[LOOK_MAX_RADIUS] = MAX_RADIUS;
	l[LOOK_DISC_EDGE] = photo ? -1.f : 0;
	l[LOOK_VALID] = 1;
	l[LOOK_HIGHLIGHTS] = 1;
	if (photo) photo_move(m, std::max(0.f, -blurred(nearest) * REACH / 2 / MAX_RADIUS));
	return m;
}

static float shown(float v) { return powf(std::clamp(v / (1 + v) * 1.4f, 0.f, 1.f), 1 / 2.2f) * 255; }
static float apart(const Image &a, const Image &b, int q)
{
	float worst = 0;
	for (int c = 0; c < 3; ++c) worst = fmaxf(worst, fabsf(shown(a[q * 4 + c]) - shown(b[q * 4 + c])));
	return worst;
}
struct Error
{
	double was = 0, is = 0, beside = 0;
};
struct Pictures
{
	Image today, without, now;
};
static Error compare(const Pictures &p, const Image &want, const Image &bare)
{
	Error e;
	double n = 0;
	for (int y = 20; y < H - 20; ++y)
		for (int x = 60; x < W - 60; ++x)
		{
			const int q = y * W + x;
			if (apart(p.without, bare, q) > 10) continue;
			const bool thing = apart(want, bare, q) >= 3;
			e.beside += !thing && apart(p.now, p.without, q) > 20;
			e.was += thing && apart(p.today, want, q) > 20;
			e.is += thing && apart(p.now, want, q) > 20;
			n += thing;
		}
	e.was *= 100 / n;
	e.is *= 100 / n;
	e.beside *= 100 / n;
	return e;
}
static void save(const std::string &name, const Image &i)
{
	const char *dir = getenv("PICTURES");
	if (!dir) return;
	if (FILE *f = fopen((std::string(dir) + "/" + name + ".f32").c_str(), "wb"))
		fwrite(i.data(), 4, i.size(), f), fclose(f);
}

static Image today(SeeGame &g, const View &v, const LensBlock &k)
{
	const bool was = g_see.broken.exchange(true);
	Image i = g.frame(v, k.c);
	g_see.broken = was;
	return i;
}
static bool warm_up(SeeGame &g, const View &v, const LensBlock &k)
{
	for (int n = 0; n < 60; ++n)
	{
		g.frame(v, k.c, false);
		g_testClock += 60;
		if (g.layered()) return true;
	}
	return false;
}

static Image one_view(SeeGame &g, const Scene &s, int i, bool read)
{
	const LensPoint p = lens_point(g_mv, i);
	const float sx = p.x * REACH, sy = -p.y * REACH;
	const View v = view_of(s, 3, sx, sy, lens_jitter(i, 7), lens_jitter(i, 3), 1);
	g_photo.frameAt = GetTickCount64();
	g_photo.frames.idx[g_photo.frames.num++ & 63] = i;
	return g.frame(v, LensBlock(g_mv, i, sx, sy).c, read);
}
static void photo_over()
{
	g_photo.on = false;
	g_photo.frameAt = 0;
	g_photo.frames.num = 0;
}
static Image one_photo(SeeGame &g, const Scene &s, bool off)
{
	g_see.broken = off;
	g_photo.on = true;
	Image o;
	for (int k = -8; k < kLens; ++k) o = one_view(g, s, std::max(k, 0), k == kLens - 1);
	photo_over();
	g_see.broken = false;
	return o;
}
static void judge_scene(const char *kind, const Scene &s, bool on, const Pictures &p, const Image &want)
{
	g_bare = true;
	const Image bare = reference(s, 600);
	g_bare = false;
	const Error e = compare(p, want, bare);
	const std::string name = std::string(s.name) + "_" + kind;
	save(std::string(s.name) + "_ref", want);
	save(name + "_0", p.today);
	save(name + "_1", p.now);
	check(on && e.is <= 2 && e.is <= e.was + 0.1 && e.beside <= 1,
		"%s %s: %.2f %% of the see-through thing off (today %.2f %%), beside it %.2f %%", kind, s.name, e.is, e.was,
		e.beside);
}
static void scenes(SeeGame &g, bool photo)
{
	for (const Scene &s : kScenes)
	{
		F = s.focus;
		g.set_lens(settings(false, s.body));
		const LensBlock k(g_mv, -1, 0, 0);
		const View v = view_of(s, 3, 0, 0, 0, 0, 16);
		const Image want = reference(s, 600);
		Pictures p;
		if (!photo)
		{
			save(std::string(s.name) + "_picture", v.full);
			p.today = today(g, v, k);
			g_bare = true;
			p.without = today(g, view_of(s, 3, 0, 0, 0, 0, 16), k);
			g_bare = false;
		}
		const bool on = warm_up(g, v, k);
		if (!photo)
			p.now = g.frame(v, k.c);
		else
		{
			g.set_lens(settings(true, s.body));
			p.today = one_photo(g, s, true);
			g_bare = true;
			p.without = one_photo(g, s, true);
			g_bare = false;
			g.frame(v, k.c, false);
			p.now = one_photo(g, s, false);
		}
		judge_scene(
			photo ? "photo" : "live", s, on && g.layered() && (!photo || g_photo.lightFrames == kLens), p, want);
	}
}

struct Restless
{
	double faint = 0, clear = 0;

	void add(const Image &a, const Image &b)
	{
		double n[2] = {};
		for (int q = 0; q < W * H; ++q)
		{
			const float by = apart(a, b, q);
			n[0] += by > 12;
			n[1] += by > 30;
		}
		faint = std::max(faint, n[0] * 100 / (W * H));
		clear = std::max(clear, n[1] * 100 / (W * H));
	}
};
static void flicker(SeeGame &g)
{
	for (const Scene &s : { kScenes[0], kScenes[2] })
	{
		F = s.focus;
		const LensBlock k(g_mv, -1, 0, 0);
		Restless is[2];
		for (int on = 0; on < 2; ++on)
		{
			Image last;
			for (int n = 2; n < 8; ++n)
			{
				const View v = view_of(s, 3, 0, 0, 0, 0, n);
				if (on && n == 2) warm_up(g, v, k);
				Image now = on ? g.frame(v, k.c) : today(g, v, k);
				if (n > 2) is[on].add(last, now);
				last = std::move(now);
			}
		}
		check(is[1].clear <= is[0].clear + 0.1 && is[1].faint <= is[0].faint + 1.5,
			"from frame to frame %s: %.2f %% of the picture changes clearly (today %.2f %%), %.2f %% faintly (today %.2f %%)",
			s.name, is[1].clear, is[0].clear, is[1].faint, is[0].faint);
	}
}

static int differ(const Image &a, const Image &b)
{
	int n = 0;
	for (size_t i = 0; i < a.size(); i += 4) n += memcmp(&a[i], &b[i], 12) != 0;
	return n;
}
static void troubles(SeeGame &g)
{
	static const struct
	{
		Trouble what;
		bool layered;
		const char *name;
	} cases[] = { { kNoClothing, false, "nothing to look through" }, { kFilter, false, "a coloured filter" },
		{ kCloak, false, "a cloak" }, { kSameDepth, false, "its distance is in the blur's picture" },
		{ kNoDistance, false, "no distance" }, { kOtherCount, false, "another thing's distance" },
		{ kUnknownDepth, false, "unknown distance picture" }, { kUnknownTarget, false, "unknown colour picture" },
		{ kRain, false, "another mod draws inside it" }, { kLateRain, false, "another mod draws inside our draw" },
		{ kLostTarget, false, "the targets are lost between two lists" },
		{ kRainNearby, true, "another mod draws inside the rain" }, { kTurns, false, "two lists in turns" },
		{ kOwnStart, false, "a list that starts with its own pipeline" },
		{ kOddDraw, false, "another result each time it is drawn" } };
	const Scene &s = kScenes[0];
	F = s.focus;
	const LensBlock k(g_mv, -1, 0, 0);
	const View v = view_of(s, 3, 0, 0, 0, 0, 16);
	const Image before = today(g, v, k);
	warm_up(g, v, k);
	const Image after = g.frame(v, k.c);
	check(differ(before, after) > 1000, "the layer is there: %d pixels differ from today", differ(before, after));
	MvSettings aid = g_mv;
	aid.look[0][LOOK_FOCUS_VIEW] = 1;
	const LensBlock focus(aid, -1, 0, 0);
	const int helped = differ(today(g, v, focus), g.frame(v, focus.c));
	check(!helped, "the focus view: %d pixels differ from today's picture", helped);
	for (const auto &c : cases)
	{
		g.trouble = c.what;
		OtherMod::came = 0;
		int wrong = 0;
		for (int n = 0; n < 8; ++n) g.frame(v, k.c, false), g_testClock += 60;
		const Image want = c.layered ? after : today(g, v, k);
		for (int n = 0; n < 4; ++n) wrong = std::max(wrong, differ(g.frame(v, k.c), want));
		const bool rain = c.what == kRain || c.what == kLateRain || c.what == kRainNearby;
		check(!wrong && g_see.broken == (c.what == kOddDraw) && (OtherMod::came > 0) == rain,
			"%s: %d pixels differ from %s", c.name, wrong, c.layered ? "the layer's picture" : "today's picture");
	}
}

static void wait_for_photo()
{
	g_workerOn = g_canPhoto = true;
	g_photoSet = false;
	std::thread slow([] {
		Sleep(20);
		g_testClock += 3300;
		g_photoSet = true;
	});
	photo_wait();
	slow.join();
	photo_step(0);
	g_workerOn = g_canPhoto = false;
}
static void late_photo(SeeGame &g)
{
	const Scene &s = kScenes[0];
	F = s.focus;
	bool has[2] = {};
	for (bool &first : has)
	{
		const bool again = &first != has;
		g.set_lens(settings(false, s.body));
		warm_up(g, view_of(s, 3, 0, 0, 0, 0, 16), LensBlock(g_mv, -1, 0, 0));
		if (again) wait_for_photo();
		g.set_lens(settings(true, s.body));
		g_photo.on = true;
		for (int n = 0; n < (again ? 1 : 8); ++n) one_view(g, s, 0, false);
		first = g.layered();
		photo_over();
	}
	g.set_lens(settings(false, s.body));
	check(has[0] && has[1], "a photo that waited 3.3 s for its shaders has the layer from its first view on");
}

static Image larger(const Image &from, int w, int h, int toW, int toH, int parts)
{
	Image o((size_t)toW * toH * parts);
	for (int y = 0; y < toH; ++y)
		for (int x = 0; x < toW; ++x)
			memcpy(
				&o[((size_t)y * toW + x) * parts], &from[((size_t)(y * w / toW) * w + x * w / toW) * parts], parts * 4);
	return o;
}
static double median_ms(SeeGame &g, const View &v, const LensBlock &k)
{
	std::vector<double> all;
	g.still = true;
	for (int i = 0; i < 90; ++i) g.frame(v, k.c, false), all.push_back(g.ms);
	g.still = false;
	all.erase(all.begin(), all.begin() + 30);
	std::nth_element(all.begin(), all.begin() + 30, all.end());
	return all[30];
}
static void time_on_card(const char *shader, int scale)
{
	constexpr int BW = 3840, BH = 2160;
	SeeGame g(shader, true, false, BW, BH, scale);
	struct
	{
		const char *name;
		int scene;
		bool earsOnly;
		double most;
	} cases[] = { { "ears in focus", 0, true, 1 }, { "ears out of focus", 1, true, 1 },
		{ "a third of the picture in focus", 0, false, 2 }, { "a third of the picture out of focus", 3, false, 2 } };
	for (const auto &c : cases)
	{
		const Scene &s = kScenes[c.scene];
		F = s.focus;
		g.set_lens(settings(false, s.body));
		const LensBlock k(g_mv, -1, 0, 0);
		const View from = view_of(s, 3, 0, 0, 0, 0, 16);
		View v = from;
		v.w = BW / scale;
		v.h = BH / scale;
		v.full = larger(from.full, W, H, BW, BH, 4);
		v.small = larger(from.small, from.w, from.h, v.w, v.h, 4);
		v.layer = larger(from.layer, from.w, from.h, v.w, v.h, 4);
		v.solid = larger(from.solid, from.w, from.h, v.w, v.h, 1);
		for (int y = 0; y < v.h && c.earsOnly; ++y)
			for (int x = 0; x < v.w; ++x)
				if (x > v.w * 0.55f || y > v.w * 0.16f) memset(&v.layer[(y * v.w + x) * 4], 0, 16);
		g.trouble = kNoClothing;
		const double none = median_ms(g, v, k);
		g.trouble = kNone;
		const bool on = warm_up(g, v, k);
		const double with = median_ms(g, v, k);
		g_see.broken = true;
		const double off = median_ms(g, v, k);
		g_see.broken = false;
		check(on && with - off <= c.most,
			"card at %d x %d from %d x %d, %s: %.2f ms more than today's %.2f ms (limit %.1f); nothing in view: %.2f ms",
			BW, BH, v.w, v.h, c.name, with - off, off, c.most, none);
	}
}
static void STDMETHODCALLTYPE no_draw(ID3D12GraphicsCommandList *, UINT, UINT, UINT, INT, UINT) {}
static void time_per_draw(SeeGame &g)
{
	const auto was = std::exchange(o_DrawIndexed, no_draw);
	for (bool distance : { false, true })
	{
		ID3D12GraphicsCommandList *cl = g.ready_to_draw(distance);
		LARGE_INTEGER a, b, f;
		QueryPerformanceFrequency(&f);
		QueryPerformanceCounter(&a);
		for (int i = 0; i < 1000000; ++i) cl->DrawIndexedInstanced(3 + i % 999, 1, 0, 0, 0);
		QueryPerformanceCounter(&b);
		const double ns = (b.QuadPart - a.QuadPart) * 1e3 / f.QuadPart;
		check(ns < 60, "%.0f ns more for a draw of %s", ns, distance ? "a distance" : "anything else");
	}
	o_DrawIndexed = was;
}

int main(int argc, char **argv)
{
	const std::string mode = argc > 2 ? argv[2] : "live";
	setvbuf(stdout, nullptr, _IONBF, 0);
	prepare();
	if (mode == "card")
	{
		time_on_card(argv[1], argc > 3 ? atoi(argv[3]) : 3);
		return g_bad != 0;
	}
	SeeGame g(argv[1], argc > 3, true, W, H, 3);
	g.set_lens(settings(false, 2));
	if (!light_build(g.d, g_compile)) return 1;
	if (mode == "live" || mode == "photo") scenes(g, mode == "photo");
	if (mode == "live" || mode == "flicker") flicker(g);
	if (mode == "same" || mode == "late") late_photo(g);
	if (mode == "same") time_per_draw(g), troubles(g);
	g_bad += !guard::report();
	return g_bad != 0;
}
