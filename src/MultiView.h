// Moving camera for the Space photo. The game renders 25 frames per photo and averages them; here every frame
// gets its own point on the lens, so the average is a real lens blur (hair, edges, reflections, glass included).
// Our own blur then only has to fill the gaps between the 25 points.
//
// Three places in the game's code are used, each found by a unique byte pattern. If one is missing or not unique,
// nothing here is hooked and photos stay as they are without this feature.
//  1. view update: moves the frame's camera sideways and shifts the lens so the focus distance stays put
//  2. frame adder: averages light instead of display values, otherwise bright discs come out too dim
//  3. finish: converts the average back
#pragma once

struct DofInfo { float focus, coc, scale, ndcPerTexel, farSlope; bool lost = false; };   // from the game's own DoF constants; lost: its autofocus has no target
constexpr int kFrames = 25;
// Averaging as real light (Light.h) replaces the averaging below. Then the first 22 of the 25 frames look through a lens point each, and
// the last 3 show the finished average; only those go into the photo. That also averages what the game draws after the blur (sparks,
// film grain). Lens points must not start in the 8 warm-up frames before the 25: the game's lights are still settling there.
constexpr int kLens = 22, kShow = kFrames;           // kShow = frame number that stands for "show the finished average"
static std::atomic<bool> g_lightBroken{ false };     // it failed once: later photos are averaged here
// A character in Photo Mode, world positions in metres, written by the CET part. `ahead` is 1 m in front of the head.
constexpr int kBodies = 8, kBodyParts = 10;
constexpr double kHeadRadius = 0.11, kPartRadius[kBodyParts] = { 0.13, 0.12, 0.03, 0.03, 0.04, 0.04, 0.07, 0.07, 0.05, 0.05 };    // from the bone to the skin
struct Body { double eye[2][3], head[3], ahead[3], part[kBodyParts][3]; };      // parts: chest, hips, hands, lower arms, legs, feet

struct MvSettings
{
	bool on = false;
	float strength = 3, maxRadius = 64, gain = 1, bladeRot = 0, anamorphic = 0, discEdge = 0, fringe = 0, catEye = 0;
	int blades = 0;
	float gap = 0;             // the frames' own blur as a part of the disc; > 0 = every frame fills its own share of the disc
	float scale = 1.0f;        // hidden: camera move as a part of the lens radius. 1 with gap_fill 0.5: discs as wide as in the live view (within 2 %)
	float white = -1.0f;       // hidden: how bright a clipped white counts (-1 = from the highlight boost)
	int total = 1, index = 0;  // hidden: photo `index` of a set of `total` that together cover total x 25 lens points (reference shots)
	bool light = true;         // hidden: 0 = the game's own averaging
	float sharpDepth = 20;     // percent of the focus distance that stays sharp at aperture 16; see sharp_zone
	bool hdr = true;           // hidden: 0 = average the finished pictures instead of real light inside the blur's last pass (Light.h)
	float boost = 1, boostFrom = 1;  // highlight boost of a photo's frames
	bool calm = true;          // hidden: 0 = keep sparks that only one or two frames saw
	bool dump = false;         // hidden: write the photo's frames to disk (825 MB in 4K), for offline tests
	int lag = 0;               // hidden: how many frames the drawing runs behind the camera update
	bool eyeFocus = true;      // our own autofocus: eyes, head, body
	bool autoFocus = true;     // Photo Mode's own autofocus switch, written by the CET part
	int bodyNum = 0; Body bodies[kBodies] = {};
	float look[2][16] = {};    // what the shader gets, live view and photo (g_look there); see set_look
};
static std::mutex g_mvMx;                          // guards g_mv, g_dofInfo and the view table
static MvSettings g_mv;
static DofInfo g_dofInfo = {};
static ULONGLONG g_dofAt = 0;
extern std::atomic<int> g_focusSet;
static float g_photoCoc = 0;                       // its blur at infinity, in the unit of the game's constants
static float g_photoZone = 0;                      // its sharp zone, as a part of the focus distance
static struct { float uv[64][2]; int idx[64], num, passes; ULONGLONG at; char log[700]; } g_frames = {};   // picture shift (uv) of the photo's frames, in order
static struct { int pos[3]; float q[4], fov, aspect; ULONGLONG at; } g_liveCam = {};  // camera of the last normal frame
static float g_photoAspect = 0;                    // picture width / height of the running photo
static float g_photoFocus = 0;                     // focus distance of the running photo, 0 = no photo
static std::atomic<bool> g_mvReady{ false };       // hooks in place

constexpr ULONGLONG kPhotoGap = 60000;             // the game can stall for 8 s between the warm-up and the 25 frames
static std::atomic<ULONGLONG> g_photoAt{ 0 };      // time of the last moved photo frame, 0 = none
static bool photo_running() { const ULONGLONG t = g_photoAt.load(std::memory_order_relaxed); return t && GetTickCount64() - t < kPhotoGap; }

// A photo keeps the settings it started with: the worker leaves everything as it is while one is taken.
static std::atomic<ULONGLONG> g_photoSeen{ 0 };    // time of the last photo frame of any kind
static bool photo_frozen() { return photo_running() || GetTickCount64() - g_photoSeen.load(std::memory_order_relaxed) < 1500; }

// A photo taken right after a change of the settings waits for its shaders, with the cover on the screen.
static HANDLE g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
static std::atomic<bool> g_photoWait{ false }, g_canPhoto{ false }, g_workerOn{ false };   // canPhoto: nothing but building stands between now and a moving-camera photo
static std::atomic<uint64_t> g_readStamp{ 0 };     // file time of the settings the worker works with
static std::wstring g_settingsPath;
static uint64_t file_stamp(const std::wstring &p) { WIN32_FILE_ATTRIBUTE_DATA a; return GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) ? (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime : 0; }
// File times move in steps of up to 16 ms: two changes within one step look like one. So a file this young may still change unnoticed.
static bool file_young(uint64_t stamp) { FILETIME f; GetSystemTimeAsFileTime(&f); const uint64_t now = (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; return stamp <= now && now - stamp < 400000; }
static ULONGLONG photo_wait()
{
	if (!g_workerOn) return 0;
	const ULONGLONG t0 = GetTickCount64(); const uint64_t now = file_stamp(g_settingsPath); ULONGLONG t = 0;
	auto ready = [&] { return g_readStamp == now && !file_young(now) && (!g_canPhoto || g_photoSet); }; if (ready()) return 0;
	g_photoWait = true;
	while ((t = GetTickCount64() - t0) < 6000)
	{
		SetEvent(g_wake); Sleep(3);
		if (ready()) break;
		if (t > 40 && g_canPhoto) photo_step(1);
	}
	g_photoWait = false; if (t > 60) logf("photo: waited %d ms for its shaders%s", (int)t, g_canPhoto && !g_photoSet ? ", still not ready" : "");
	return t;
}

static std::atomic<bool> g_lightReady{ false };      // its pipelines are built
static std::atomic<bool> g_lightFail{ false };       // it could not run in this photo
static std::atomic<int> g_lightFrames{ 0 };          // frames of the running photo in that average so far

static int lens_points(const MvSettings &s) { return s.hdr && !g_lightBroken.load(std::memory_order_relaxed) ? kLens : kFrames; }
// ---------------------------------------------------------------- lens points
struct LensPoint { float x, y, l, qx, qy; };       // offset on the lens (x right, y up, radius 1), radius before shaping; q = where this
                                                   // point's light lands in a background disc, before shaping (y down, as in the shader)
// The points lie on a spiral, but are not taken from the centre outwards: many lights in the game get brighter during the first frames
// after a camera move, which would give their discs a dark centre. This order spreads the frames evenly over the disc.
static int lens_order(int n, int points) { return points == kLens ? (n * 3 + 5) % kLens : (n * 7 + 6) % kFrames; }   // the same as LENS_ORDER in the shader
static LensPoint lens_point(const MvSettings &s, int n)
{
	const int N = lens_points(s) * s.total, j = s.total > 1 ? n * s.total + s.index : lens_order(n, N);
	const double l = sqrt((j + 0.5) / N), a = j * 2.399963229728653;
	double shape = 1.0;
	if (s.blades >= 3)
	{
		const double seg = 6.283185307179586 / s.blades; double b = a - s.bladeRot * 3.141592653589793 / 180.0;
		b -= seg * floor(b / seg);
		shape = cos(3.141592653589793 / s.blades) / cos(b - seg * 0.5);
	}
	// same orientation as the live blur: it reads at +offset, so its discs are the mirrored shape (screen y points down)
	return { (float)(-cos(a) * l * shape * (1.0 - 0.5 * s.anamorphic)), (float)(sin(a) * l * shape), (float)l, (float)(-cos(a) * l), (float)(-sin(a) * l) };
}
// sub-pixel offset of frame m in the photo averaged as real light: 22 evenly spread places (7 m, 3 m mod 22), centred like the game's 5 x 5
static float lens_jitter(int m, int step) { return m < kLens ? (m * step % kLens + 0.5f) / kLens - 0.1f : 0.4f; }
static double smooth01(double a, double b, double x) { x = (x - a) / (b - a); x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
static double lens_profile(const MvSettings &s, double l)
{
	return s.discEdge < 0 ? 1 + s.discEdge * l * l : 1 + 3.0 * s.discEdge * smooth01(0.6, 0.9, l);
}
// Every frame fills its own share of the disc: CellProfile in the shader, same formulas. Its share as sample points (place in the
// disc before the shape, value); their sum is what the frame counts in the average.
struct CellSample { float x, y, v; };
static bool cells_on(const MvSettings &s) { return s.gap > 0.05f && s.scale == 1.0f && s.total == 1; }
static float shape_at(const MvSettings &s, float x, float y)                 // polygon radius in the direction of a place in the disc
{
	if (s.blades < 3) return 1;
	const float seg = 6.2831853f / s.blades; float b = atan2f(-y, -x) - s.bladeRot * 0.01745329252f; b -= seg * floorf(b / seg);
	return cosf(3.14159265f / s.blades) / cosf(b - seg * 0.5f);
}
static int cell_samples(const MvSettings &s, int n, CellSample *o)            // up to 169
{
	auto at = [&](int m, float &x, float &y) { const LensPoint p = lens_point(s, m); const float k = shape_at(s, p.qx, p.qy); x = p.qx * k; y = p.qy * k; };
	const int N = lens_points(s); float px[kFrames], py[kFrames]; for (int m = 0; m < N; ++m) at(m, px[m], py[m]);
	int num = 0;
	for (int ring = 0; ring <= 7; ++ring) for (int i = 0; i < (ring ? 6 * ring : 1); ++i)
	{
		const float r = ring / 7.5f, a = ring ? 6.2831853f * (i + (ring & 1 ? 0.5f : 0.0f)) / (6 * ring) : 0, qx = r * cosf(a), qy = r * sinf(a);
		const float k = s.gap * shape_at(s, qx, qy), x = px[n] + qx * k, y = py[n] + qy * k, f = shape_at(s, x, y), ex = x / f, ey = y / f, l = hypotf(ex, ey);
		if (l > 1) continue;
		float sum = 0;
		for (int m = 0; m < N; ++m) { const float vx = x - px[m], vy = y - py[m], h = s.gap * shape_at(s, vx, vy), t = 1 - (vx * vx + vy * vy) / (h * h); if (t > 0) sum += t; }
		o[num++] = { ex, ey, (float)((1 - r * r) / fmaxf(sum, 1e-3f) * lens_profile(s, l)) };
	}
	return num;
}
// weight of frame n per colour channel; each channel's weights average exactly 1, so sharp areas keep their colour
static void lens_weights(const MvSettings &s, int n, float w[3])
{
	const int N = lens_points(s);
	if (cells_on(s))
	{
		double sum = 0, own = 0; CellSample c[169];
		for (int i = 0; i < N; ++i) { double m = 0; for (int k = cell_samples(s, i, c); k--;) m += c[k].v; sum += m; if (i == n) own = m; }
		w[0] = w[1] = w[2] = (float)(own * N / sum); return;               // the colour fringe is in the shader
	}
	const double sign[3] = { 1, 0, -1 };
	for (int c = 0; c < 3; ++c)
	{
		double sum = 0, own = 1;
		for (int i = 0; i < N; ++i)
		{
			const double l = lens_point(s, i).l, v = lens_profile(s, l) * (1 + s.fringe * 1.4 * (l - 0.667) * sign[c]);
			sum += v; if (i == n) own = v;
		}
		w[c] = (float)(own * N / sum);
	}
}
// Cat-eye: towards the corners of the picture a part of the lens is hidden (DiscProfile in the shader), so frames taken from
// there count less in that part of the picture. A grid of weights per colour channel; between its points they are linear.
constexpr int kGx = 64, kGy = 36;
struct CatGrid { float w[kGy + 1][kGx + 1][3]; };
static void cat_grid(const MvSettings &s, int n, const float w[3], CatGrid &g)
{
	const LensPoint p = lens_point(s, n); const bool cells = cells_on(s); CellSample cs[169]; const int num = cells ? cell_samples(s, n, cs) : 0;
	for (int j = 0; j <= kGy; ++j) for (int i = 0; i <= kGx; ++i)
	{
		const float sx = ((float)i / kGx - 0.5f) * 1.743f * 1.1f * s.catEye, sy = ((float)j / kGy - 0.5f) * 0.981f * 1.1f * s.catEye;
		float m = (1.0f - hypotf(p.qx - sx, p.qy - sy)) * 2.5f + 0.5f; m = m < 0 ? 0 : m > 1 ? 1 : m;   // soft: 25 points must not switch on and off
		if (cells)
		{
			float t = 0; for (int k = 0; k < num; ++k) { const float d = (1 - hypotf(cs[k].x - sx, cs[k].y - sy)) * 10 + 0.5f; t += cs[k].v * (d < 0 ? 0 : d > 1 ? 1 : d); }
			g.w[j][i][0] = g.w[j][i][1] = g.w[j][i][2] = t / 20; continue;
		}
		for (int c = 0; c < 3; ++c) g.w[j][i][c] = m * w[c];
	}
}
// calls f(first pixel, count, value at the first pixel [3], step per pixel [3]) for every grid cell of picture row y
template <class F> static void cat_row(const CatGrid &g, int W, int H, int y, F f)
{
	const float v = (y + 0.5f) / H * kGy; const int j = (int)v < kGy ? (int)v : kGy - 1; const float fy = v - j, k = (float)kGx / W;
	for (int i = 0, x = 0; i < kGx; ++i)
	{
		const int e = i == kGx - 1 ? W : (int)((int64_t)(i + 1) * W / kGx);
		float a[3], d[3];
		for (int c = 0; c < 3; ++c)
		{
			const float l = g.w[j][i][c] * (1 - fy) + g.w[j + 1][i][c] * fy, r = g.w[j][i + 1][c] * (1 - fy) + g.w[j + 1][i + 1][c] * fy;
			d[c] = (r - l) * k; a[c] = l + ((x + 0.5f) * k - i) * (r - l);
		}
		f(x, e - x, a, d); x = e;
	}
}
// Lens radius in metres. The live blur grows with depth and then stops at a maximum; a lens keeps growing up to
// infinity. The two are matched at the depth where the live blur reaches its maximum (but not nearer than twice the
// focus distance, or far discs would get more than twice as big). See NearFar in the shader for the live curve.
static float lens_texels(const MvSettings &s, const DofInfo &d)              // blur radius at infinity, half-resolution pixels
{
	const float F = d.focus, t = F - 1.0f, mix = t < 0 ? 0 : t > 1 ? 1 : t;
	auto at = [&](float depth) { const float part = 1.0f - F / depth; return d.coc / (part > 0.5f ? part : 0.5f); };
	const float wide = at(1.2f * F + d.coc / d.farSlope);
	const float lens = 5.0f * d.farSlope, close = lens > d.coc ? at(1.2f * F / (1.0f - d.coc / lens)) : lens;
	float r = (close + (wide - close) * mix) * d.scale * s.strength, cap = s.maxRadius;
	return r > cap ? cap : r;
}
static float lens_radius(const MvSettings &s, const DofInfo &d, float fovDeg) { return lens_texels(s, d) * d.ndcPerTexel * d.focus * tanf(fovDeg * 0.5f * 0.01745329252f) * s.scale; }
// the same blur in the unit of the game's constants
static float lens_coc(const MvSettings &s, const DofInfo &d) { return lens_texels(s, d) / (d.scale * s.strength); }
// Part of the focus distance that stays fully sharp on each side. Aperture 1 = a pure lens (next to nothing), then every
// doubling of the aperture value adds the same amount; the Sharp depth setting is the value at aperture 16.
static float sharp_zone(const MvSettings &s, const DofInfo &d)
{
	const float N = d.farSlope < 1.0f ? 1.0f / d.farSlope : 1.0f, z = s.sharpDepth * 0.01f * log2f(N) * 0.25f;
	return z > 0.6f ? 0.6f : z;
}

// The game's autofocus takes the straight-line distance to the head bone, but blur goes by depth: the further the head is
// from the middle of the picture, the further behind it the game focuses. So the distance only tells whose head it is, and the
// focus is the depth of what the picture shows of that character: the nearest eye, the back of a head that looks away, or,
// with the head outside the picture, the body around the middle. When the game has lost its target, the character nearest to
// the middle of the picture is taken. Manual focus stays where the user put it.
enum FocusOn { kGameFocus, kEye, kHeadBack, kBodyPart };
static float photo_focus(const MvSettings &s, const DofInfo &d, const int pos[3], const float q[4], float fovDeg, float aspect, FocusOn &on)
{
	on = kGameFocus;
	if (!s.eyeFocus || !s.autoFocus) return d.focus;
	const double x = q[0], y = q[1], z = q[2], w = q[3];
	const double axis[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) }, { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) },
	                            { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) } };                                            // right, up, forward
	const double t = tan(fovDeg * 0.5 * 0.01745329252);
	struct P { double a, b, c; };                                               // right, up, depth from the camera
	auto see = [&](const double *p) { double o[3] = {}; for (int i = 0; i < 3; ++i) for (int k = 0; k < 3; ++k) o[i] += (p[k] - pos[k] / 131072.0) * axis[i][k]; return P{ o[0], o[1], o[2] }; };
	auto seen = [&](const P &p) { return p.c > 0.05 && fabs(p.b) < p.c * t && fabs(p.a) < p.c * t * aspect; };
	auto middle = [&](const P &p) { const double u = p.a / (p.c * t), v = p.b / (p.c * t); return u * u + v * v; };      // 0 = middle of the picture, 1 = its top
	auto length = [](const P &p) { return sqrt(p.a * p.a + p.b * p.b + p.c * p.c); };

	const Body *who = nullptr; double off = 0.25 + 0.05 * d.focus, mid = 1e9;
	for (int i = 0; i < s.bodyNum; ++i)
	{
		const Body &b = s.bodies[i]; const P h = see(b.head);
		if (!d.lost) { const double e = fabs(length(h) - d.focus); if (e < off) off = e, who = &b; continue; }
		for (int k = -1; k < kBodyParts; ++k) { const P p = k < 0 ? h : see(b.part[k]); if (seen(p) && middle(p) < mid) mid = middle(p), who = &b; }
	}
	if (!who) return d.focus;

	const P head = see(who->head), ahead = see(who->ahead), e0 = see(who->eye[0]), e1 = see(who->eye[1]); const bool s0 = seen(e0), s1 = seen(e1);
	if (s0 || s1 || seen(head))
	{
		const double away = ((ahead.a - head.a) * head.a + (ahead.b - head.b) * head.b + (ahead.c - head.c) * head.c) / (length(head) + 1e-9);          // -1 looks at us, 0 profile, 1 looks away
		const double k = away < 0 ? 0 : away > 0.5 ? 1 : away * 2, skin = head.c - kHeadRadius;                                                        // no eye to be seen from about 30 degrees past the profile
		const double eye = s0 && s1 ? (e0.c < e1.c ? e0.c : e1.c) : s0 ? e0.c : s1 ? e1.c : skin, f = eye + (skin - eye) * k;
		on = k > 0.5 || !(s0 || s1) ? kHeadBack : kEye; return (float)(f > 0.05 ? f : 0.05);
	}
	double sum = 0, all = 0;                                                     // blended, so the focus glides while the picture moves
	for (int i = 0; i < kBodyParts; ++i)
	{
		const P p = see(who->part[i]); const double c = p.c - kPartRadius[i]; if (!seen(p) || c < 0.05) continue;
		const double r = 1 / (middle(p) + 0.01); sum += r * r * c; all += r * r;
	}
	if (all <= 0) return d.focus;
	on = kBodyPart; return (float)(sum / all);
}

// ---------------------------------------------------------------- 1. view update
struct ViewState { uint8_t *view; int org[3], last[3]; float orgShift[2], lastShift[2], orgJit[2], lastJit[2]; };
static ViewState g_views[8];                       // views we moved (view == nullptr: free)
static bool g_run = false;                         // decided once per photo
static bool g_lit = false;                         // this photo is averaged as real light
static ULONGLONG g_runAt = 0;
static int g_runFrames = 0, g_lastSample = 0;
constexpr int kOffPos = 0x2c50, kOffQuat = 0x2c60, kOffFov = 0x2c70, kOffAspect = 0x2c78, kOffShift = 0x2c80, kOffJitter = 0x25c8;

// sample index 0..24 from the frame's sub-pixel offset (5 x 5 grid, 0.2 px steps), -1 = not a photo frame ((1,1) = none)
static int photo_sample(float jx, float jy)
{
	const float a = -jx * 5.0f, b = jy * 5.0f;
	const int i = (int)lroundf(a), j = (int)lroundf(b);
	if (!(fabsf(a - i) < 0.02f && fabsf(b - j) < 0.02f) || i < 0 || i > 4 || j < 0 || j > 4) return -1;
	return i + 5 * j;
}

static void store_live_cam(const uint8_t *v)
{
	memcpy(g_liveCam.pos, v + kOffPos, 12); memcpy(g_liveCam.q, v + kOffQuat, 16); memcpy(&g_liveCam.fov, v + kOffFov, 4); memcpy(&g_liveCam.aspect, v + kOffAspect, 4);
	g_liveCam.at = GetTickCount64();
}

extern "C" __attribute__((used)) void pb_view_hit(uint8_t *v)
{
	float *jit = reinterpret_cast<float *>(v + kOffJitter);
	int n = photo_sample(jit[0], jit[1]);
	const bool idle = n < 0 && !g_photoAt.load(std::memory_order_relaxed);    // normal frame, nothing to undo
	ULONGLONG waited = 0;
	if (n >= 0 && !g_photoAt.load(std::memory_order_relaxed))
	{
		bool first; { std::lock_guard<std::mutex> lk(g_mvMx); first = GetTickCount64() - g_runAt > kPhotoGap || (n == 0 && g_lastSample > 0); }
		if (first) waited = photo_wait();
	}
	if (n >= 0) g_photoSeen = GetTickCount64();
	if (idle && !active()) return;
	std::lock_guard<std::mutex> lk(g_mvMx);
	if (g_dofAt) g_dofAt += waited;
	int *pos = reinterpret_cast<int *>(v + kOffPos);
	if (idle) { store_live_cam(v); return; }
	float *shift = reinterpret_cast<float *>(v + kOffShift);
	ViewState *s = nullptr, *spare = nullptr;
	for (auto &e : g_views) { if (e.view == v) s = &e; else if (!e.view && !spare) spare = &e; }
	// undo our last change unless the game has already written fresh values
	if (s)
	{
		if (!memcmp(pos, s->last, 12)) memcpy(pos, s->org, 12);
		if (!memcmp(shift, s->lastShift, 8)) memcpy(shift, s->orgShift, 8);
		if (!memcmp(jit, s->lastJit, 8)) { memcpy(jit, s->orgJit, 8); n = photo_sample(jit[0], jit[1]); }
	}
	const ULONGLONG now = GetTickCount64();
	if (n < 0)
	{
		// the photo is over when its views render normally again, or when any view does and no photo frame came for a while
		if (s) s->view = nullptr;
		else if (now - g_runAt < 3000) return;
		bool any = false; if (s) for (auto &e : g_views) any |= e.view != nullptr;
		if (!any)
		{
			g_photoAt = 0; g_photoSeen = 0; photo_step(0);
			if (g_run) logf("moving camera: photo done, %d frame updates, focus set in %d passes; passes (ms) before each frame:%s, after %d", g_runFrames, g_focusSet.exchange(0), g_frames.log, g_frames.passes);
			for (auto &e : g_views) e.view = nullptr;
			g_run = false; g_runAt = 0; g_photoFocus = 0;
		}
		return;
	}
	const bool newPhoto = n == 0 && g_lastSample > 0;                          // samples count up from 0
	g_lastSample = n;
	if (now - g_runAt > kPhotoGap || newPhoto)                                                 // first frame of a photo
	{
		g_runFrames = 0; g_lightFrames = 0; g_lightFail = false;
		g_lit = g_mv.hdr && g_mv.light && cells_on(g_mv) && g_lightReady.load(std::memory_order_acquire);
		g_photoFocus = 0; g_frames.num = g_frames.passes = 0; g_frames.at = 0; g_frames.log[0] = 0;
		const bool fresh = g_dofAt && now - g_dofAt < 3000;
		g_run = g_mv.on && active() && g_photoSet.load(std::memory_order_acquire) && fresh;
		if (!g_run) photo_step(0);
		if (g_mv.on) logf("moving camera: photo starts, %s (mod active %d, photo shaders %d, focus known %d)", g_run ? "on" : "off", (int)active(), (int)g_photoSet.load(), (int)fresh);
	}
	g_runAt = now;
	if (!g_run) { if (active()) store_live_cam(v); return; }                    // photo without camera movement: focuses like the live view
	if (!s) { if (!spare) return; s = spare; s->view = v; }
	const float *q = reinterpret_cast<const float *>(v + kOffQuat);
	const float fov = *reinterpret_cast<const float *>(v + kOffFov), aspect = *reinterpret_cast<const float *>(v + kOffAspect);
	memcpy(s->org, pos, 12); memcpy(s->orgShift, shift, 8); memcpy(s->orgJit, jit, 8);
	const float norm = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
	if (!(fov > 0.5f && fov < 170.0f && aspect > 0.2f && aspect < 8.0f && fabsf(norm - 1.0f) < 0.01f)) { s->view = nullptr; g_run = false; logf("moving camera: unexpected camera data, skipped"); return; }
	int m = n;                                                                 // lens point
	if (g_lit && (g_lightFail || (g_runFrames >= 6 && !g_lightFrames))) { g_lit = false; logf("light: not running, photo averaged the old way"); }
	if (g_lit)
	{
		// 22 evenly spread sub-pixel offsets around the middle of the game's 25; read by the game right after this
		if (m >= kLens) m = kShow;
		jit[0] = -lens_jitter(m, 7); jit[1] = lens_jitter(m, 3);
	}
	memcpy(s->lastJit, jit, 8);
	const LensPoint p = m < kFrames ? lens_point(g_mv, m) : LensPoint{};
	if (!g_photoFocus)
	{
		g_photoAspect = aspect;
		FocusOn on; g_photoFocus = photo_focus(g_mv, g_dofInfo, s->org, q, fov, aspect, on);
		g_photoCoc = lens_coc(g_mv, g_dofInfo); g_photoZone = sharp_zone(g_mv, g_dofInfo);
		logf("moving camera: focus %.3f m%s (game %.3f m, %d characters known), sharp zone %.1f %%, aperture %.1f", g_photoFocus, on == kEye ? " on an eye" : on == kHeadBack ? " on the head" : on == kBodyPart ? " on the body" : "", g_dofInfo.focus, g_mv.bodyNum, g_photoZone * 100, 1 / g_dofInfo.farSlope);
	}
	// same disc size as with the game's focus distance
	const float F = g_photoFocus, R = lens_radius(g_mv, g_dofInfo, fov) * F / g_dofInfo.focus, a = p.x * R, b = p.y * R;
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float right[3] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) };
	const float up[3] = { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) };
	for (int i = 0; i < 3; ++i) pos[i] = s->org[i] + (int)lroundf((right[i] * a + up[i] * b) * 131072.0f);
	const float k = 1.0f / (tanf(fov * 0.5f * 0.01745329252f) * F);
	shift[0] = s->orgShift[0] + a * k / aspect; shift[1] = s->orgShift[1] + b * k;
	{
		// far away the picture moved by this much (uv); the shader moves the sharp zone back by its part of it
		auto &f = g_frames; f.idx[f.num & 63] = m; float *t = f.uv[f.num++ & 63]; t[0] = 0.5f * a * k / aspect; t[1] = -0.5f * b * k;
		const size_t l = strlen(f.log); if (l < sizeof f.log - 12) snprintf(f.log + l, sizeof f.log - l, " %d(%d)", f.passes, f.at ? (int)(now - f.at) : 0);
		f.passes = 0; f.at = now;
	}
	memcpy(s->last, pos, 12); memcpy(s->lastShift, shift, 8);
	if (!g_runFrames) photo_step(1);
	if (!g_runFrames++) logf("moving camera: lens radius %.4f m, FOV %.1f, view %p", R, fov, v);
	g_photoAt = now;
}

extern "C" { __attribute__((used)) void *pb_view_tramp = nullptr; void pb_view_stub(); }
// lands in the middle of a game function: keeps every register and the flags
asm(R"(
	.text
	.globl pb_view_stub
pb_view_stub:
	pushfq
	pushq %rax
	pushq %rcx
	pushq %rdx
	pushq %r8
	pushq %r9
	pushq %r10
	pushq %r11
	pushq %rbx
	movq %rsp, %rbx
	subq $0x80, %rsp
	andq $-16, %rsp
	movups %xmm0, 0x20(%rsp)
	movups %xmm1, 0x30(%rsp)
	movups %xmm2, 0x40(%rsp)
	movups %xmm3, 0x50(%rsp)
	movups %xmm4, 0x60(%rsp)
	movups %xmm5, 0x70(%rsp)
	cld
	movq %rdi, %rcx
	callq pb_view_hit
	movups 0x20(%rsp), %xmm0
	movups 0x30(%rsp), %xmm1
	movups 0x40(%rsp), %xmm2
	movups 0x50(%rsp), %xmm3
	movups 0x60(%rsp), %xmm4
	movups 0x70(%rsp), %xmm5
	movq %rbx, %rsp
	popq %rbx
	popq %r11
	popq %r10
	popq %r9
	popq %r8
	popq %rdx
	popq %rcx
	popq %rax
	popfq
	jmpq *pb_view_tramp(%rip)
)");

// ---------------------------------------------------------------- 2. + 3. averaging light
struct AccImage { float *data; uint64_t pad; uint32_t rows; uint32_t pad2[3]; uint16_t pitch; };   // bytes = rows * pitch
struct AccEntry { AccImage *img; uint64_t pad; uint32_t pad2; uint32_t count; };
struct Acc { uint8_t pad[0x28]; AccEntry *entries; uint32_t cap, num; };
static_assert(offsetof(AccImage, rows) == 0x10 && offsetof(AccImage, pitch) == 0x20 && sizeof(AccEntry) == 0x18 && offsetof(AccEntry, count) == 0x14 && offsetof(Acc, num) == 0x34);

// display value -> light, with a stretch near white: a clipped white pixel counts as `white` times brighter than 1
static double srgb_to_lin(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double lin_to_srgb(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1.0 / 2.4) - 0.055; }
struct LightCurve
{
	double white = 1, k = 0;
	void set(double w) { white = w < 1 ? 1 : w; k = 1 - 1 / white; }
	double fwd(double v) const { const double l = srgb_to_lin(v); return l / (1 - k * l); }
	double inv(double h) const { return lin_to_srgb(h / (1 + k * h)); }
};
static LightCurve g_curve;
static float g_accLut[3][256];
static struct { bool on; int W, H; CatGrid sum; } g_cat = {};                 // cat-eye of the photo being summed
static MvSettings g_accSet;                                                    // settings at the start of the sum
static struct { float *data; uint32_t count; } g_accTrack = {};                // the image being summed as light

// Sparks: path tracing noise, or a lamp seen through a gap in the hair by one lens point, is white in one frame of 25. Counting as
// `white` it would stay a bright dot. Two signs tell it from a real blurred light: no third frame is as bright in that pixel, and it
// is narrower than 5 pixels in its own frame, while a frame's share of a light disc is a smooth patch. Then it counts as a third
// of plain light, about what the game's own averaging makes of it.
// For this the three brightest values of every pixel and channel are kept: value * 256 + frame * 8 + how narrow (0..7), minus 32768.
struct Brightest { int16_t *v[3]; size_t px; int W, H; float w[32][3]; std::vector<CatGrid> cat; };
static Brightest g_top = {};
static void top_free() { if (g_top.v[0]) VirtualFree(g_top.v[0], 0, MEM_RELEASE); g_top = {}; }
static void top_alloc(size_t px)
{
	if (g_top.px != px)
	{
		top_free(); g_top.v[0] = (int16_t *)VirtualAlloc(nullptr, px * 24, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!g_top.v[0]) return; g_top.px = px;
	}
	g_top.v[1] = g_top.v[0] + px * 4; g_top.v[2] = g_top.v[1] + px * 4; g_top.cat.clear();
	std::fill(g_top.v[0], g_top.v[0] + px * 12, (int16_t)-32768);
}
template <class F> static void in_threads(size_t n, F f)
{
	std::thread th[4]; for (size_t i = 0; i < 4; ++i) th[i] = std::thread(f, n * i / 4, n * (i + 1) / 4);
	for (auto &x : th) x.join();
}
// removes everything bright that is narrower than 5 pixels: smallest value of 5 x 5, then the largest of that. Rows y0..y1 of the picture
static void open5(const uint8_t *src, uint8_t *out, uint8_t *tmp, int W, int H, int y0, int y1)
{
	const size_t P = (size_t)W * 4; uint8_t *b = tmp;                    // rows from y0 - 2
	auto rows5 = [&](const uint8_t *const *r, uint8_t *__restrict o, bool small) {
		const uint8_t *__restrict p = r[0], *__restrict q = r[1], *__restrict m = r[2], *__restrict t = r[3], *__restrict u = r[4];
		if (small) for (size_t i = 0; i < P; ++i) { uint8_t v = p[i] < q[i] ? p[i] : q[i]; v = v < m[i] ? v : m[i]; v = v < t[i] ? v : t[i]; o[i] = v < u[i] ? v : u[i]; }
		else for (size_t i = 0; i < P; ++i) { uint8_t v = p[i] > q[i] ? p[i] : q[i]; v = v > m[i] ? v : m[i]; v = v > t[i] ? v : t[i]; o[i] = v > u[i] ? v : u[i]; }
	};
	auto line5 = [&](const uint8_t *__restrict r, uint8_t *__restrict o, bool small) {
		auto at = [&](size_t i, int d) { const long long x = (long long)(i / 4) + d; return r[(x < 0 ? 0 : x >= W ? W - 1 : x) * 4 + i % 4]; };
		auto edge = [&](size_t from, size_t to) { for (size_t i = from; i < to; ++i) { uint8_t v = at(i, 0); for (int d = -2; d <= 2; ++d) { const uint8_t n = at(i, d); if (small ? n < v : n > v) v = n; } o[i] = v; } };
		edge(0, 8); edge(P - 8, P);
		if (small) for (size_t i = 8; i < P - 8; ++i) { uint8_t v = r[i - 8] < r[i - 4] ? r[i - 8] : r[i - 4]; v = v < r[i] ? v : r[i]; v = v < r[i + 4] ? v : r[i + 4]; o[i] = v < r[i + 8] ? v : r[i + 8]; }
		else for (size_t i = 8; i < P - 8; ++i) { uint8_t v = r[i - 8] > r[i - 4] ? r[i - 8] : r[i - 4]; v = v > r[i] ? v : r[i]; v = v > r[i + 4] ? v : r[i + 4]; o[i] = v > r[i + 8] ? v : r[i + 8]; }
	};
	uint8_t *line = tmp + P * 36; const uint8_t *r[5];
	auto clampy = [&](int y) { return y < 0 ? 0 : y >= H ? H - 1 : y; };
	for (int y = y0 - 2; y < y1 + 2; ++y) { for (int d = 0; d < 5; ++d) r[d] = src + clampy(y + d - 2) * P; rows5(r, line, true); line5(line, b + (y - y0 + 2) * P, true); }
	for (int y = y0; y < y1; ++y) { for (int d = 0; d < 5; ++d) r[d] = b + (y - y0 + d) * P; rows5(r, line, false); line5(line, out + (y - y0) * P, false); }
}
static void top_add(const uint8_t *src, int frame, const LightCurve &c, int W, int H)
{
	// how much of a value `v` goes when only `o` of it is wide: 7 = all but a third of plain light
	static uint8_t narrow[256][256]; static double at = 0;
	if (at != c.white)
	{
		at = c.white; double lin[256], fwd[256]; for (int i = 0; i < 256; ++i) { lin[i] = srgb_to_lin(i / 255.0); fwd[i] = c.fwd(i / 255.0); }
		for (int v = 0; v < 256; ++v) for (int o = 0; o < 256; ++o) { const double all = fwd[v] - lin[v] / 3, x = all > 0.02 ? (fwd[v] - fmax(lin[v] / 3, fwd[o])) / all : 0; narrow[v][o] = (uint8_t)lround(7 * (x < 0 ? 0 : x)); }
	}
	constexpr int B = 32; const size_t P = (size_t)W * 4;
	in_threads((H + B - 1) / B, [&](size_t from, size_t to) {
		std::vector<uint8_t> tmp(P * 37), open(P * B), deg(P);
		for (int y0 = (int)from * B; y0 < (int)to * B && y0 < H; y0 += B)
		{
			const int y1 = y0 + B < H ? y0 + B : H; open5(src, open.data(), tmp.data(), W, H, y0, y1);
			for (int y = y0; y < y1; ++y)
			{
				const size_t at0 = y * P; int16_t *__restrict a = g_top.v[0] + at0, *__restrict b = g_top.v[1] + at0, *__restrict e = g_top.v[2] + at0; const uint8_t *__restrict s = src + at0, *__restrict o = open.data() + (y - y0) * P; uint8_t *__restrict g = deg.data();
				for (size_t i = 0; i < P; ++i) g[i] = s[i] > 100 && s[i] != o[i] ? narrow[s[i]][o[i]] : 0;
				const int f = frame * 8 - 32768;
				for (size_t i = 0; i < P; ++i)
				{
					const int16_t k = (int16_t)(s[i] * 256 + g[i] + f), x = a[i], z = b[i], q = e[i], hi = x > k ? x : k, lo = x > k ? k : x, hi2 = z > lo ? z : lo, lo2 = z > lo ? lo : z;
					a[i] = hi; b[i] = hi2; e[i] = q > lo2 ? q : lo2;
				}
			}
		}
	});
}
// takes the extra light of the sparks out of the sum; returns how many pixels had any
static size_t top_limit(float *dst, const LightCurve &c)
{
	const int W = g_top.W, H = g_top.H;
	float lin[256], fwd[256]; for (int i = 0; i < 256; ++i) { lin[i] = (float)srgb_to_lin(i / 255.0); fwd[i] = (float)c.fwd(i / 255.0); }
	std::atomic<size_t> total{ 0 };
	in_threads(g_top.px, [&](size_t from, size_t to) {
		size_t num = 0;
		for (size_t p = from; p < to; ++p)
		{
			bool any = false;
			for (int ch = 0; ch < 3; ++ch)
			{
				const size_t i = p * 4 + ch; const int k[2] = { g_top.v[0][i] + 32768, g_top.v[1][i] + 32768 }; if (!((k[0] | k[1]) & 7)) continue; const float third = fwd[(g_top.v[2][i] + 32768) >> 8];
				for (int r = 0; r < 2; ++r)
				{
					// seen by two frames: in between, so that sharp edges in front of a light stay smooth
					const int v = k[r] >> 8, n = k[r] >> 3 & 31; const float low = r ? fwd[v] / 3 : 0, wide = fwd[v] - (fwd[v] - lin[v] / 3) * (k[r] & 7) / 7, plain = wide > low ? wide : low, extra = fwd[v] - (plain > third ? plain : third);
					if (extra <= 0.02f) continue;
					float w = g_top.w[n][ch];
					if (!g_top.cat.empty())
					{
						const CatGrid &g = g_top.cat[n]; const float gx = (p % W + 0.5f) / W * kGx, gy = (p / W + 0.5f) / H * kGy; const int x = (int)gx, y = (int)gy; const float fx = gx - x, fy = gy - y;
						w = (g.w[y][x][ch] * (1 - fx) + g.w[y][x + 1][ch] * fx) * (1 - fy) + (g.w[y + 1][x][ch] * (1 - fx) + g.w[y + 1][x + 1][ch] * fx) * fy;
					}
					dst[i] -= extra * w; any = true;
				}
			}
			num += any;
		}
		total += num;
	});
	return total;
}
static void dump_frame(const uint8_t *src, size_t bytes, int n)
{
	wchar_t p[MAX_PATH]; GetTempPathW(MAX_PATH, p); wcscat(p, L"PhotoBokehFrames"); CreateDirectoryW(p, nullptr);
	swprintf(p + wcslen(p), 16, L"\\%02d.rgba", n);
	if (FILE *f = _wfopen(p, L"wb")) { fwrite(src, 1, bytes, f); fclose(f); }
}

static void acc_add(float *dst, const uint8_t *src, size_t px, const float lut[3][256])
{
	for (size_t i = 0; i < px; ++i, dst += 4, src += 4)
	{
		dst[0] += lut[0][src[0]]; dst[1] += lut[1][src[1]]; dst[2] += lut[2][src[2]];
		dst[3] += src[3] * (1.0f / 255.0f);
	}
}
static void acc_add_cat(float *dst, const uint8_t *src, int W, int H, const float lut[3][256], const CatGrid &g)
{
	auto run = [&](int y0, int y1) {
		for (int y = y0; y < y1; ++y)
			cat_row(g, W, H, y, [&](int x, int n, const float *a, const float *k) {
				float *d = dst + ((size_t)y * W + x) * 4; const uint8_t *s = src + ((size_t)y * W + x) * 4;
				for (int i = 0; i < n; ++i, d += 4, s += 4)
				{
					d[0] += lut[0][s[0]] * (a[0] + k[0] * i); d[1] += lut[1][s[1]] * (a[1] + k[1] * i); d[2] += lut[2][s[2]] * (a[2] + k[2] * i);
					d[3] += s[3] * (1.0f / 255.0f);
				}
			});
	};
	std::thread th[4]; for (int i = 0; i < 4; ++i) th[i] = std::thread(run, H * i / 4, H * (i + 1) / 4);
	for (auto &x : th) x.join();
}
// every pixel back to an average weight of 1
static void acc_even(float *dst, int W, int H, uint32_t count, const CatGrid &sum)
{
	auto run = [&](int y0, int y1) {
		for (int y = y0; y < y1; ++y)
			cat_row(sum, W, H, y, [&](int x, int n, const float *a, const float *k) {
				float *d = dst + ((size_t)y * W + x) * 4;
				for (int i = 0; i < n; ++i, d += 4) for (int c = 0; c < 3; ++c) d[c] *= count / fmaxf(a[c] + k[c] * i, 1e-3f);
			});
	};
	std::thread th[4]; for (int i = 0; i < 4; ++i) th[i] = std::thread(run, H * i / 4, H * (i + 1) / 4);
	for (auto &x : th) x.join();
}
// sum of light -> sum of display values (the game divides by the count afterwards)
static void acc_finish(float *dst, size_t px, uint32_t count, const LightCurve &c)
{
	constexpr int N = 1 << 14;                                                  // table over sqrt(light / white): fine steps in the dark
	std::vector<float> t(N + 2);
	for (int i = 0; i < N + 2; ++i) { const double u = (double)i / N; t[i] = (float)(c.inv(u * u * c.white) * count); }
	const float s = (float)(1.0 / (count * c.white));
	auto run = [&](size_t a, size_t b) {
		for (float *p = dst + a * 4, *e = dst + b * 4; p < e; p += 4)
			for (int k = 0; k < 3; ++k)
			{
				float u = p[k] * s; u = u <= 0 ? 0 : u >= 1 ? N : sqrtf(u) * N;
				const int i = (int)u; p[k] = t[i] + (t[i + 1] - t[i]) * (u - i);
			}
	};
	std::thread th[4]; for (int i = 0; i < 4; ++i) th[i] = std::thread(run, px * i / 4, px * (i + 1) / 4);
	for (auto &x : th) x.join();
}

using PFN_AccAdd = bool (*)(Acc *, void *);
using PFN_AccFinish = bool (*)(Acc *, void *, void *, void *);
static PFN_AccAdd o_AccAdd = nullptr;
static PFN_AccFinish o_AccFinish = nullptr;

static bool g_accLight = false;
// The frames that show the finished average: their mean without the darkest and the brightest value of every pixel, so that a spark the
// game drew over one of them is gone.
static struct { int num; std::vector<uint8_t> lo, hi; } g_show = {};
static void show_add(float *d, const uint8_t *s, size_t n, bool finished)
{
	if (finished && g_show.num) in_threads(n, [&](size_t a, size_t b) { uint8_t *__restrict lo = g_show.lo.data(), *__restrict hi = g_show.hi.data(); float *__restrict o = d; const uint8_t *__restrict q = s; for (size_t i = a; i < b; ++i) { o[i] += q[i]; lo[i] = lo[i] < q[i] ? lo[i] : q[i]; hi[i] = hi[i] > q[i] ? hi[i] : q[i]; } });
	else
	{
		in_threads(n, [&](size_t a, size_t b) { float *__restrict o = d; const uint8_t *__restrict q = s; for (size_t i = a; i < b; ++i) o[i] = q[i]; });
		if (finished) { g_show.lo.assign(s, s + n); g_show.hi.assign(s, s + n); }
	}
	g_show.num += finished;
}
static void show_finish(float *d, size_t n, uint32_t count)                    // the game divides by the count afterwards
{
	const int N = g_show.num; const float k = count / 255.0f / (N > 2 ? N - 2 : N > 0 ? N : 1);
	in_threads(n, [&](size_t a, size_t b) { float *__restrict o = d; const uint8_t *lo = g_show.lo.data(), *hi = g_show.hi.data(); for (size_t i = a; i < b; ++i) o[i] = (N > 2 ? o[i] - lo[i] - hi[i] : o[i]) * k; });
	g_show = {};
}

static bool h_AccAdd(Acc *acc, void *src)
{
	if (!acc->num) return o_AccAdd(acc, src);
	AccEntry &e = acc->entries[acc->num - 1];
	if (e.count == 0)
	{
		g_accTrack = {}; g_cat = {}; g_show = {};
		std::lock_guard<std::mutex> lk(g_mvMx); g_accLight = g_lit && g_lightFrames.load() > 0;
		if (g_run && g_mv.light)
		{
			g_accSet = g_mv; g_accTrack = { e.img->data, 0 };
			g_curve.set(g_mv.white >= 1 ? g_mv.white : 1.0 + 1.75 * g_mv.gain);
			logf("moving camera: averaging light, white counts %.2f, image %p, %u rows x %u bytes", g_curve.white, (void *)e.img->data, e.img->rows, e.img->pitch);
			// the buffer is one long line: its shape comes from the camera
			const size_t px = (size_t)e.img->rows * e.img->pitch / 16; const int W = (int)lround(sqrt((double)px * g_photoAspect)), H = W > 0 ? (int)(px / W) : 0;
			const bool fits = W >= kGx && H >= kGy && (size_t)W * H == px;
			if (g_accSet.catEye > 0)
			{
				g_cat.on = fits; g_cat.W = W; g_cat.H = H;
				logf("moving camera: cat-eye %.2f, picture %d x %d%s", g_accSet.catEye, W, H, g_cat.on ? "" : " does not fit, weaker cat-eye");
			}
			if (g_accSet.calm && fits && cells_on(g_accSet) && !g_accLight) { top_alloc(px); g_top.W = W; g_top.H = H; } else top_free();
		}
	}
	if (!g_accTrack.data || g_accTrack.data != e.img->data || g_accTrack.count != e.count) return o_AccAdd(acc, src);
	if (g_accLight)
	{
		// every picture is the average so far: only those with the finished one count 
		const uint8_t *s = *reinterpret_cast<const uint8_t **>(static_cast<uint8_t *>(src) + 8); const size_t n = (size_t)e.img->rows * e.img->pitch / 4;
		show_add(e.img->data, s, n, (int)e.count >= kLens);
		if (g_accSet.dump && e.count < kFrames) dump_frame(s, n, (int)e.count);
		++e.count; g_accTrack.count = e.count; photo_step((int)e.count + 1); return true;
	}
	float w[3] = { 1, 1, 1 };
	if (e.count < kFrames) lens_weights(g_accSet, (int)e.count, w);
	for (int c = 0; c < 3; ++c) for (int i = 0; i < 256; ++i) g_accLut[c][i] = (float)(g_curve.fwd(i / 255.0) * (g_cat.on ? 1 : w[c]));
	const uint8_t *pic = *reinterpret_cast<const uint8_t **>(static_cast<uint8_t *>(src) + 8);
	static CatGrid g;
	if (g_cat.on)
	{
		cat_grid(g_accSet, (int)e.count, w, g);
		for (int i = 0; i < (kGy + 1) * (kGx + 1) * 3; ++i) (&g_cat.sum.w[0][0][0])[i] += (&g.w[0][0][0])[i];
		acc_add_cat(e.img->data, pic, g_cat.W, g_cat.H, g_accLut, g);
	}
	else acc_add(e.img->data, pic, (size_t)e.img->rows * e.img->pitch / 16, g_accLut);
	if (g_top.px && e.count < 32) { top_add(pic, (int)e.count, g_curve, g_top.W, g_top.H); memcpy(g_top.w[e.count], w, sizeof w); if (g_cat.on) g_top.cat.push_back(g); }
	if (g_accSet.dump && e.count < kFrames) dump_frame(pic, (size_t)e.img->rows * e.img->pitch / 4, (int)e.count);
	++e.count; g_accTrack.count = e.count; photo_step((int)e.count + 1);
	return true;
}

static bool h_AccFinish(Acc *acc, void *a, void *b, void *c)
{
	if (g_accTrack.data)
		for (uint32_t i = 0; i < acc->num; ++i)
		{
			AccEntry &e = acc->entries[i];
			if (e.img->data != g_accTrack.data || !e.count || e.count != g_accTrack.count) continue;
			if (g_accLight)
			{
				logf("light: photo made from the average of %d frames, shown in %d%s", g_lightFrames.load(), g_show.num, g_lightFrames.load() == kLens && g_show.num && !g_lightFail ? "" : " - NOT complete");
				show_finish(e.img->data, (size_t)e.img->rows * e.img->pitch / 4, e.count); continue;
			}
			const ULONGLONG t = GetTickCount64();
			if (g_top.px && e.count >= 8 && e.count <= 32) { const size_t n = top_limit(e.img->data, g_curve); logf("moving camera: sparks calmed in %zu pixels", n); }
			if (g_cat.on) acc_even(e.img->data, g_cat.W, g_cat.H, e.count, g_cat.sum);
			acc_finish(e.img->data, (size_t)e.img->rows * e.img->pitch / 16, e.count, g_curve);
			logf("moving camera: %u frames averaged, converted back in %llu ms", e.count, GetTickCount64() - t);
		}
	g_accTrack = {}; top_free();
	return o_AccFinish(acc, a, b, c);
}

// ---------------------------------------------------------------- finding the three places
static uint8_t *find_unique(const uint8_t *b, size_t n, const std::vector<uint8_t> &pat, const char *what)
{
	const uint8_t *hit = nullptr; int count = 0;
	for (const uint8_t *p = b, *e = b + n - pat.size(); p < e && (p = (const uint8_t *)memchr(p, pat[0], e - p)); ++p)
		if (!memcmp(p, pat.data(), pat.size())) { hit = p; if (++count > 1) break; }
	logf("moving camera: %s %s", what, count == 1 ? "found" : count ? "not unique" : "not found");
	return count == 1 ? const_cast<uint8_t *>(hit) : nullptr;
}

struct MvSites { uint8_t *view, *add, *fin; };
static bool find_sites(const uint8_t *text, size_t size, MvSites &o)
{
	// movss xmm1,[rdi+25c8]; ucomiss xmm1,xmm10; je; movss xmm0,[rdi+25cc]
	o.view = find_unique(text, size, { 0xf3, 0x0f, 0x10, 0x8f, 0xc8, 0x25, 0, 0, 0x41, 0x0f, 0x2e, 0xca, 0x74, 0x3b, 0xf3, 0x0f, 0x10, 0x87, 0xcc, 0x25, 0, 0 }, "view update");
	o.add = find_unique(text, size, { 0x83, 0x79, 0x34, 0, 0x75, 3, 0x32, 0xc0, 0xc3, 0x8b, 0x41, 0x34, 0x4c, 0x8b, 0x49, 0x28, 0xff, 0xc8, 0x4c, 0x8b, 0x5a, 8, 0x4c, 0x8d, 4, 0x40 }, "frame adder");
	o.fin = find_unique(text, size, { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 8, 0x48, 0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d,
		0xa8, 0x58, 0xfe, 0xff, 0xff, 0x48, 0x81, 0xec, 0x80, 2, 0, 0, 0x48, 0x8b, 0xd9, 0x4d, 0x8b, 0xe1 }, "finish");
	// lea rsi,[rdi+2c50] in the same function: the camera is still where we expect it
	const uint8_t *cam = find_unique(text, size, { 0x48, 0x8d, 0xb7, 0x50, 0x2c, 0, 0 }, "camera");
	return o.view && o.add && o.fin && cam && cam < o.view && o.view - cam < 0x400;
}

static void install_multiview()
{
	uint8_t *base = reinterpret_cast<uint8_t *>(GetModuleHandleW(nullptr));
	const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto *sec = IMAGE_FIRST_SECTION(nt);
	MvSites s = {}; bool found = false;
	for (int i = 0; i < nt->FileHeader.NumberOfSections && !found; ++i)
		if (!memcmp(sec[i].Name, ".text", 6)) found = find_sites(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, s);
	if (!found) { logf("moving camera: not available for this game version, photos use the normal blur"); return; }
	// all three or none
	if (MH_CreateHook(s.view, (void *)pb_view_stub, &pb_view_tramp) != MH_OK || MH_CreateHook(s.add, (void *)h_AccAdd, (void **)&o_AccAdd) != MH_OK ||
		MH_CreateHook(s.fin, (void *)h_AccFinish, (void **)&o_AccFinish) != MH_OK || MH_EnableHook(s.add) != MH_OK || MH_EnableHook(s.fin) != MH_OK || MH_EnableHook(s.view) != MH_OK)
	{
		for (void *p : { (void *)s.view, (void *)s.add, (void *)s.fin }) { MH_DisableHook(p); MH_RemoveHook(p); }
		logf("moving camera: hooks failed, not available"); return;
	}
	g_mvReady = true;
	logf("moving camera: ready (view +%llx, adder +%llx, finish +%llx)", (unsigned long long)(s.view - base), (unsigned long long)(s.add - base), (unsigned long long)(s.fin - base));
}
