#include "../src/PhotoBokeh.cpp"
#include <array>
static int fails = 0;
#define CHECK(c, ...)                                                                                                  \
	do                                                                                                                 \
	{                                                                                                                  \
		const bool ok_ = (c);                                                                                          \
		printf("%s  ", ok_ ? "ok  " : "FAIL");                                                                         \
		printf(__VA_ARGS__);                                                                                           \
		puts("");                                                                                                      \
		fails += !ok_;                                                                                                 \
	} while (0)
using clk = std::chrono::steady_clock;
static double ms(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

static bool fake_finish(Acc *a, void *, void *, void *)
{
	for (uint32_t i = 0; i < a->num; ++i)
	{
		auto &e = a->entries[i];
		float *p = e.img->data;
		for (size_t n = (size_t)e.img->rows * e.img->pitch / 4; n--; ++p) *p *= 1.0f / e.count;
	}
	return true;
}
static bool fake_add(Acc *a, void *s)
{
	auto &e = a->entries[a->num - 1];
	const uint8_t *b = *(const uint8_t **)((uint8_t *)s + 8);
	for (size_t n = (size_t)e.img->rows * e.img->pitch / 4, i = 0; i < n; ++i) e.img->data[i] += b[i] / 255.0f;
	++e.count;
	return true;
}

extern "C" int stub_check(void *view);
extern "C" __attribute__((used)) int stub_rbx = 0;
extern "C" void back_here();
asm(R"(
	.text
	.globl stub_check
	.globl back_here
stub_check:
	pushq %rdi
	pushq %rbx
	subq $0x28, %rsp
	movq %rcx, %rdi
	movq %rcx, 0x20(%rsp)
	movq $0x11, %rax
	movq $0x22, %rbx
	movq $0x33, %rdx
	movq $0x44, %r8
	movq $0x55, %r9
	movq $0x66, %r10
	movq $0x77, %r11
	movq %rax, %xmm0
	movq %r11, %xmm5
	cmpl $0, stub_rbx(%rip)
	jne 3f
	stc
	jmp pb_view_stub_rdi
3:	xchgq %rdi, %rbx
	stc
	jmp pb_view_stub_rbx
back_here:
	jnc 1f
	cmpl $0, stub_rbx(%rip)
	je 4f
	xchgq %rdi, %rbx
4:	cmpq 0x20(%rsp), %rdi
	jne 1f
	cmpq $0x11, %rax
	jne 1f
	cmpq $0x22, %rbx
	jne 1f
	cmpq $0x33, %rdx
	jne 1f
	cmpq $0x44, %r8
	jne 1f
	cmpq $0x55, %r9
	jne 1f
	cmpq $0x66, %r10
	jne 1f
	cmpq $0x77, %r11
	jne 1f
	movq %xmm0, %rax
	cmpq $0x11, %rax
	jne 1f
	movq %xmm5, %rax
	cmpq $0x77, %rax
	jne 1f
	movl $1, %eax
	jmp 2f
1:	xorl %eax, %eax
2:	addq $0x28, %rsp
	popq %rbx
	popq %rdi
	retq
)");

static uint8_t *load_code(const char *exe, HMODULE &game, size_t &size)
{
	game = LoadLibraryExA(exe, nullptr, DONT_RESOLVE_DLL_REFERENCES);
	if (!game) return nullptr;
	auto *base = reinterpret_cast<uint8_t *>(game);
	const auto *nt =
		reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto *text = IMAGE_FIRST_SECTION(nt);
	size = text->Misc.VirtualSize;
	return base + text->VirtualAddress;
}

static int g_added = 0;
static PFN_AccAdd o_countAdd = nullptr;
static bool count_add(Acc *a, void *src)
{
	++g_added;
	return o_countAdd(a, src);
}

static void changed_code(const uint8_t *text, size_t size, const MvSites &s)
{
	FILE *log = g_log;
	g_log = nullptr;
	std::vector<uint8_t> copy(text, text + size);
	const size_t view = s.view - text, camera = find_unique(text, size, g_game->cameraUse) - text,
				 shift = find_unique(text, size, g_game->lensShift) - text;
	int refused = 0, mixed = 0, others = 0;
	MvSites z = {};
	for (size_t at : { view, camera, shift, (size_t)(s.add - text), (size_t)(s.fin - text) })
	{
		copy[at + 2] ^= 1;
		refused += !find_game(copy.data(), size, z);
		copy[at + 2] ^= 1;
	}
	for (const Game &other : kGames)
	{
		const std::pair<size_t, const Code &> places[] = { { view, other.viewUpdate }, { camera, other.cameraUse },
			{ shift, other.lensShift } };
		for (const auto &[at, code] : places)
		{
			if (&other == g_game) continue;
			const std::vector<uint8_t> was(&copy[at], &copy[at] + code.size());
			memcpy(&copy[at], code.data(), code.size());
			++others;
			mixed += !find_game(copy.data(), size, z);
			memcpy(&copy[at], was.data(), was.size());
		}
	}
	g_log = log;
	CHECK(refused == 5, "each of the 5 places changed: refused (%d of 5)", refused);
	CHECK(mixed == others && others, "one place from another version: refused (%d of %d)", mixed, others);
}

static float g_steps[25][2];
static const float *step_at(int n)
{
	static const float rest[2] = {};
	return n < 0 ? rest : g_steps[n];
}
static void aim(float *jitter, int n)
{
	jitter[0] = -step_at(n)[0];
	jitter[1] = step_at(n)[1];
}
static void game_steps(uint8_t *text, size_t size)
{
	static const Code kCentred = { 0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x6b, 0x18, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41,
		0x57, 0x48, 0x83, 0xec, 0x70, 0x48, 0x8b, 0x41, 8, 0x45, 0x33, 0xe4, 0x45, 0x8b, 0x38 };
	static const Code kFromZero = { 0x45, 0x8b, 9, 0x48, 0x83, 0xc1, 8, 0x45, 0x8b, 0, 0xe9 };
	const uint8_t *at = find_unique(text, size, kCentred);
	if (!at) at = find_unique(text, size, kFromZero);
	CHECK(at, "the game's own list of photo steps found");
	if (!at) return;
	struct
	{
		uint16_t across = 5;
		uint32_t tiles[5] = { 1, 1, 1, 1, 1 };
		float size = 1, overlap = 0;
	} grid;
	static_assert(offsetof(decltype(grid), size) == 0x18);
	struct
	{
		void *pad;
		const void *grid;
	} call = { nullptr, &grid };
	struct
	{
		void *steps;
		uint32_t cap, num;
	} list = { g_steps, 25, 0 };
	uint32_t row = 0, column = 0;
	reinterpret_cast<void (*)(void *, void *, uint32_t *, uint32_t *)>(const_cast<uint8_t *>(at))(
		&call, &list, &row, &column);
	bool same = list.num == 25;
	for (int n = 0; n < 25; ++n)
		for (int c = 0; c < 2; ++c)
			same &= fabsf(g_steps[n][c] - g_game->firstStep - 0.2f * (c ? n / 5 : n % 5)) < 1e-5f;
	CHECK(same, "game %s: its %u photo steps go from %.1f to %.1f, as the mod expects", g_game->name, list.num,
		g_steps[0][0], g_steps[24][1]);
}

static void known_game(const char *exe)
{
	HMODULE module = nullptr;
	size_t size = 0;
	uint8_t *text = load_code(exe, module, size);
	CHECK(text, "game file loaded without running it: %s", exe);
	if (!text) return;
	MvSites s = {};
	const auto t = clk::now();
	const Game *found = find_game(text, size, s);
	const uint8_t *base = (const uint8_t *)module;
	CHECK(found == g_game, "game %s recognised in %.0f ms: view +%llx add +%llx finish +%llx", g_game->name, ms(t),
		(unsigned long long)(s.view - base), (unsigned long long)(s.add - base), (unsigned long long)(s.fin - base));
	if (found != g_game) return;
	changed_code(text, size, s);
	game_steps(text, size);

	uint8_t head[8];
	memcpy(head, s.view, 8);
	const bool placed = place_photo_hooks(*g_game, s) && !memcmp(pb_view_tramp, head, 8);
	CHECK(placed, "all three hooks go in, the camera code we replace runs unchanged afterwards");
	MH_RemoveHook(s.add);
	const bool counted =
		MH_CreateHook(s.add, (void *)count_add, (void **)&o_countAdd) == MH_OK && MH_EnableHook(s.add) == MH_OK;

	alignas(16) float sum[64 * 4] = {};
	uint8_t px[64 * 4];
	for (int i = 0; i < 256; ++i) px[i] = (uint8_t)(i * 7);
	AccImage img = {};
	img.data = sum;
	img.rows = 64;
	img.pitch = 16;
	AccEntry entry = {};
	entry.img = &img;
	Acc acc = {};
	acc.entries = &entry;
	acc.cap = acc.num = 1;
	struct
	{
		void *a;
		const uint8_t *p;
	} src = { nullptr, px };
	bool ran = counted;
	for (int i = 0; i < 3; ++i) ran &= reinterpret_cast<PFN_AccAdd>(s.add)(&acc, &src);
	float worst = 0;
	for (int i = 0; i < 256; ++i) worst = fmaxf(worst, fabsf(sum[i] - 3 * px[i] / 255.0f));
	CHECK(ran && g_added == 3 && entry.count == 3 && worst < 1e-4f,
		"the game's own frame adder runs through our hook, photo data as expected (3 frames, error %.1e)", worst);
	for (uint8_t *at : { s.view, s.add, s.fin })
	{
		MH_DisableHook(at);
		MH_RemoveHook(at);
	}
	o_AccAdd = nullptr;
	o_AccFinish = nullptr;
}

static void known_shaders()
{
	auto kind = [](const char *hash) {
		uint8_t code[20] = { 'D', 'X', 'B', 'C' };
		for (int i = 0; i < 6; ++i)
		{
			unsigned v = 0;
			sscanf(hash + 2 * i, "%2x", &v);
			code[4 + i] = (uint8_t)v;
		}
		const int t = match_target(code, sizeof code);
		return t < 0 ? -1 : (int)kTargets[t].kind;
	};
	const Kind want[] = { GATHER, GATHER, FILL, FILL, PREP, COMPOSITE };
	bool own = true, other = true;
	for (int i = 0; i < EXPOSURE; ++i) own &= kind(g_game->shader[i]) == want[i];
	for (const Game &game : kGames)
		if (&game != g_game) other &= kind(game.shader[FIRST_PASS]) < 0 && kind(game.shader[LAST_PASS]) < 0;
	CHECK(own && other, "game %s: only its own shaders are taken", g_game->name);
}

int main(int argc, char **argv)
{
	g_mv.hdr = false;
	g_mvReady = true;
	g_log = stdout;
	for (const Game &game : kGames)
		if (!strcmp(game.name, argv[1])) g_game = &game;
	stub_rbx = g_game->viewRegister == RBX;
	MH_Initialize();
	for (int n = 0; n < 25; ++n)
		for (int c = 0; c < 2; ++c) g_steps[n][c] = g_game->firstStep + 0.2f * (c ? n / 5 : n % 5);
	if (argc > 3) known_game(argv[3]);
	known_shaders();
	{
		std::vector<uint8_t> v(0x4000);
		auto F = [&](int o) { return (float *)&v[o]; };
		int *pos = (int *)&v[g_game->camera];
		const int home[3] = { -181434000, 166776000, 16353000 };
		memcpy(pos, home, 12);
		const float q[4] = { 0.02f, -0.03f, 0.9f, sqrtf(1 - 0.0004f - 0.0009f - 0.81f) };
		memcpy(&v[g_game->turn()], q, 16);
		*F(g_game->fov()) = 15;
		*F(g_game->aspect()) = 16 / 9.f;
		F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
		g_enabled = g_gate = g_complete = g_photoSet = true;
		g_mv.movingCamera = true;
		g_mv.strength = 4.09f;
		g_mv.maxRadius = 80;
		g_live.dof = { 2.714f, 0.6857f, 8.64f, 2.0f / 1080, 0.25f };
		g_live.dofAt = GetTickCount64();
		pb_view_tramp = (void *)back_here;
		CHECK(stub_check(v.data()) == 1 && !memcmp(pos, home, 12), "normal frame: untouched, registers kept");
		const float R = lens_radius(g_mv, g_live.dof, 15);
		printf("      lens radius %.4f m (hand-tuned in the game test: 0.0335)\n", R);
		CHECK(fabsf(R - 0.0292f) < 0.001f, "lens radius");
		{
			float jump = 0, wide = 0;
			bool falls = true;
			for (float o = 0; o < 8; o += 0.01f)
			{
				const float m = near_move(o), n = near_move(o + 0.01f);
				jump = fmaxf(jump, m - n);
				falls &= n <= m + 1e-6f;
				if (o > 1) wide = fmaxf(wide, m * (o - 1));
			}
			CHECK(near_move(0.2f) == 1 && falls && jump < 0.03f && wide < 0.041f,
				"near things slow the camera down without a jump: at most %.3f a step, photo at most %.0f %% wider than live",
				jump, wide * 100);
		}
		double worst = 0, farPx = 0, sx = 0, sy = 0;
		bool regs = true;
		for (int i = 0; i < 33; ++i)
		{
			const int n = i < 8 ? 0 : i - 8;
			aim(F(g_game->jitter), i - 8);
			regs &= stub_check(v.data()) == 1;
			if (i == 20)
			{
				memcpy(pos, home, 12);
				F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
			}
			if (i == 20) regs &= stub_check(v.data()) == 1;
			const float x = q[0], y = q[1], z = q[2], w = q[3];
			const double r[3] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
						 u[3] = { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) };
			double a = 0, b = 0;
			for (int k = 0; k < 3; ++k)
			{
				const double d = (pos[k] - home[k]) / 131072.0;
				a += d * r[k];
				b += d * u[k];
			}
			const double t = tan(7.5 * 0.01745329252), D = 2.714;
			const double ex = (-a / (D * t) / (16 / 9.) + F(g_game->shift())[0]) * 1920,
						 ey = (-b / (D * t) + F(g_game->shift())[1]) * 1080;
			worst = fmax(worst, hypot(ex, ey));
			farPx = fmax(farPx, hypot(F(g_game->shift())[0] * 1920, F(g_game->shift())[1] * 1080));
			const LensPoint p = lens_point(g_mv, n);
			worst = fmax(worst, 1e3 * hypot(a - p.x * R, b - p.y * R));
			if (i >= 8) sx += a, sy += b;
		}
		CHECK(regs, "registers kept in 33 photo frames");
		CHECK(worst < 0.1, "focus point stays put: max %.3f px; far background moves up to %.1f px", worst, farPx);
		CHECK(hypot(sx, sy) / 25 < 0.02 * R * 5, "lens points centred: mean %.5f m", hypot(sx, sy) / 25);
		F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
		CHECK(stub_check(v.data()) == 1 && !memcmp(pos, home, 12) && F(g_game->shift())[0] == 0 &&
				F(g_game->shift())[1] == 0 && !g_photo.running(),
			"after the photo: camera exactly restored");
		g_mv.movingCamera = false;
		aim(F(g_game->jitter), -1);
		g_live.cam = {};
		stub_check(v.data());
		CHECK(!memcmp(pos, home, 12) && !g_photo.running() && g_live.cam.at && !memcmp(g_live.cam.pos, home, 12),
			"switched off: photo frames untouched, camera known for the focus");
		aim(F(g_game->jitter), 24);
		stub_check(v.data());
		g_mv.movingCamera = true;
		aim(F(g_game->jitter), -1);
		g_live.dofAt = GetTickCount64();
		stub_check(v.data());
		CHECK(g_photo.running() && memcmp(pos, home, 12), "on again right after a photo without it");
		F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
		stub_check(v.data());
		CHECK(!memcmp(pos, home, 12), "camera restored again");
		F(g_game->shift())[0] = 5;
		aim(F(g_game->jitter), -1);
		g_photo.updateAt = 0;
		stub_check(v.data());
		CHECK(!g_photo.running() && !memcmp(pos, home, 12) && F(g_game->shift())[0] == 5,
			"a lens shift that can't be one: the camera is left alone");
		F(g_game->shift())[0] = 0;
		F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
		stub_check(v.data());
		for (const bool during : { false, true })
		{
			const uint64_t stamp = g_readStamp;
			const MvSettings keep = g_mv;
			g_mv.gap = 0.5f;
			g_readStamp = file_stamp(g_settingsPath);
			g_workerOn = g_canPhoto = true;
			g_photoSet = false;
			g_live.nearOver = 0.81f;
			g_live.nearAt = g_live.dofAt = GetTickCount64();
			g_photo.updateAt = 0;
			std::thread slow([&] {
				Sleep(3300);
				if (during)
				{
					std::lock_guard<std::mutex> lk(g_mvMx);
					g_live.nearAt = g_live.dofAt = GetTickCount64();
				}
				g_photoSet = true;
			});
			aim(F(g_game->jitter), -1);
			stub_check(v.data());
			slow.join();
			CHECK(g_photo.running() && g_mv.move < 0.2f,
				"something near is remembered when a photo waits 3.3 s for its shaders%s: camera moves %.0f %%",
				during ? ", measured again meanwhile" : "", g_mv.move * 100);
			F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
			stub_check(v.data());
			g_workerOn = g_canPhoto = false;
			g_readStamp = stamp;
			g_live.nearAt = 0;
			g_live.nearOver = 0;
			g_mv = keep;
		}
	}
	{
		Settings set;
		const bool ready = g_mvReady, gate = g_gate, on = g_enabled;
		const int had = g_shaders;
		auto now = [&](bool g, bool code, int found) {
			g_gate = g;
			g_mvReady = code;
			g_shaders = found;
			return std::string(state_text(set));
		};
		g_enabled = true;
		CHECK(now(true, false, 4) == "unsupported" && now(true, false, kNumShaders) == "unsupported" && !active() &&
				now(true, true, 0) == "waiting" && now(false, true, 0) == "closed" && now(false, false, 0) == "closed",
			"unknown game version: the panel says so inside Photo Mode");
		CHECK(now(true, true, 4) == "unsupported" && now(false, true, 4) == "closed",
			"known code with shaders of another version: the panel says so inside Photo Mode");
		g_mvReady = ready;
		g_gate = gate;
		g_enabled = on;
		g_shaders = had;
		wchar_t dir[MAX_PATH];
		GetTempPathW(MAX_PATH, dir);
		const std::wstring keep = g_cetDir;
		g_cetDir = dir + std::wstring(L"pb_status_") + std::to_wstring(GetCurrentProcessId()) + L"_";
		const std::wstring file = g_cetDir + L"status.json";
		auto put = [&](const char *t) {
			FILE *f = _wfopen(file.c_str(), L"wb");
			fputs(t, f);
			fclose(f);
		};
		auto has = [&](const char *t) {
			char b[1024] = {};
			FILE *f = _wfopen(file.c_str(), L"rb");
			fread(b, 1, sizeof b - 1, f);
			fclose(f);
			return strstr(b, t) != nullptr;
		};
		write_status("ready");
		const bool first = has("\"ready\"");
		put("{\"state\":\"asked\"}");
		write_status("ready");
		const bool again = has("\"ready\"");
		write_status("error", "a \"b\"\nc");
		CHECK(
			first && again && has("a \\\"b\\\" c"), "status: the panel's question is answered even if nothing changed");
		DeleteFileW(file.c_str());
		g_cetDir = keep;
	}
	{
		std::vector<uint8_t> v(0x4000);
		auto F = [&](int o) { return (float *)&v[o]; };
		int *pos = (int *)&v[g_game->camera];
		const int home[3] = { 1000, 2000, 3000 };
		const float q[4] = { 0, 0, 0, 1 };
		struct
		{
			const char *what;
			int warm;
			bool writes, runs;
		} cases[] = { { "8 warm-up frames", 8, true, true },
			{ "game leaves its values alone in the warm-up", 8, false, true }, { "3 warm-up frames", 3, true, true },
			{ "it cannot run", 8, true, false } };
		const MvSettings keep = g_mv;
		g_mv.hdr = true;
		g_mv.gap = 0.5f;
		g_lightReady = true;
		const float low = g_steps[0][0] - 1e-6f, high = g_steps[24][0] + 1e-6f, middle = (low + high) / 2;
		for (auto &t : cases)
		{
			memcpy(pos, home, 12);
			memcpy(&v[g_game->turn()], q, 16);
			*F(g_game->fov()) = 15;
			*F(g_game->aspect()) = 16 / 9.f;
			F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
			F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
			stub_check(v.data());
			g_live.dofAt = GetTickCount64();
			int all = 0, bad = 0, shows = 0;
			float jx = 0, jy = 0;
			const float R = lens_radius(g_mv, g_live.dof, 15);
			for (int i = 0; i < t.warm + 25; ++i)
			{
				const int n = i < t.warm ? 0 : i - t.warm;
				const float *was = step_at(i - 1 - t.warm), *want = step_at(i - t.warm);
				if (t.writes || !i || memcmp(was, want, sizeof *g_steps)) aim(F(g_game->jitter), i - t.warm);
				bad += stub_check(v.data()) != 1;
				const int m = g_photo.frames.idx[(g_photo.frames.num - 1) & 63];
				const float x = F(g_game->jitter)[0], y = F(g_game->jitter)[1];
				const float a = (pos[0] - home[0]) / 131072.f / R, b = (pos[2] - home[2]) / 131072.f / R;
				const LensPoint p = m < kFrames ? lens_point(g_mv, m) : LensPoint{};
				bad += hypotf(a - p.x, b - p.y) > 0.002f;
				if (!t.runs)
				{
					if (n > 0) bad += m != n || photo_sample(GameView{ v.data() }) != n;
					continue;
				}
				bad += m != (n < kLens ? n : kShow) || -x < low || -x > high || y < low || y > high;
				if (n == 0)
					g_photo.lightFrames = 1, jx = x, jy = y, all = 1;
				else if (n < kLens)
				{
					++all;
					jx += x;
					jy += y;
					g_photo.lightFrames = n + 1;
				}
				else
					++shows;
			}
			const bool ok = !bad &&
				(!t.runs ||
					(all == kLens && shows == 3 && fabsf(jx / kLens + middle) < 0.001f &&
						fabsf(jy / kLens - middle) < 0.001f));
			F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
			stub_check(v.data());
			CHECK(ok && !memcmp(pos, home, 12) && F(g_game->jitter)[0] == 1 && !g_photo.running(),
				"real light, %s: %d lens points, %d frames show the average, mean sub-pixel offset %.2f %.2f (%d wrong)",
				t.what, all, shows, jx / kLens, jy / kLens, bad);
		}
		struct
		{
			const char *what;
			int took;
			bool still;
		} twice[] = { { "quick rehearsal", 500, true }, { "slow rehearsal", 20000, true },
			{ "mod switched off in between", 20000, false } };
		for (auto &t : twice)
		{
			auto sample = [&](int n) {
				aim(F(g_game->jitter), n);
				stub_check(v.data());
				return hypotf((pos[0] - home[0]) / 131072.f, (pos[2] - home[2]) / 131072.f);
			};
			g_mv.movingCamera = true;
			memcpy(pos, home, 12);
			F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
			F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
			stub_check(v.data());
			g_live.nearOver = 0.81f;
			g_live.nearAt = g_live.dofAt = GetTickCount64();
			for (int i = 0; i < 33; ++i) sample(i - 8);
			const bool gaveUp = !g_photo.lit;
			const float slowed = g_mv.move;
			{
				g_live.nearAt -= t.took;
				g_live.dofAt -= t.took;
				g_photo.updateAt -= 100;
			}
			g_mv.movingCamera = t.still;
			g_photo.lightFrames = 0;
			int moved = 0;
			for (int n = 0; n < 25; ++n)
			{
				moved += sample(n) > 0.001f;
				g_photo.lightFrames = n + 1;
			}
			if (t.still)
				CHECK(slowed < 0.2f && g_mv.move == slowed,
					"photo rendered twice, %s: something near slows the camera down in both, %.0f and %.0f %%", t.what,
					slowed * 100, g_mv.move * 100);
			g_live.nearAt = 0;
			const bool twin = photo_shaders_in_use(), lit = g_photo.lit;
			F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
			stub_check(v.data());
			CHECK(gaveUp && (t.still ? moved > 15 && twin && lit : !moved && !twin) && !memcmp(pos, home, 12) &&
					!g_photo.running(),
				"photo rendered twice (ray reconstruction), %s: %d lens points moved, photo look %d, light %d", t.what,
				moved, twin, lit);
		}
		{
			unsigned seed = 1;
			auto rnd = [&](int n) {
				seed = seed * 1664525u + 1013904223u;
				return (int)((seed >> 8) % (unsigned)n);
			};
			auto later = [&](ULONGLONG t) {
				g_live.dofAt -= t;
				g_photo.updateAt -= t;
				g_live.cam.at -= t;
				g_photo.seenAt = g_photo.seenAt - t;
				if (g_photo.frameAt) g_photo.frameAt = g_photo.frameAt - t;
			};
			int photos = 0, halfAlone = 0, dropped = 0, notBack = 0, broken = 0, gameBlur = 0;
			FILE *log = g_log;
			g_log = nullptr;
			for (; photos < 4000; ++photos)
			{
				g_mv.movingCamera = g_enabled = g_complete = g_photoSet = true;
				g_lightReady = rnd(4) != 0;
				memcpy(pos, home, 12);
				*F(g_game->fov()) = 15;
				F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
				for (int i = 0, k = 1 + rnd(3); i < k; ++i)
				{
					F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
					stub_check(v.data());
					g_live.dofAt = GetTickCount64();
				}
				later(rnd(2500));
				const int warm = rnd(11), rounds = 1 + rnd(3), trouble = rnd(3) ? 0 : 1 + rnd(5),
						  when = rnd(rounds * 25);
				int at = 0;
				bool upset = false;
				for (int r = 0; r < rounds; ++r)
				{
					const int gap = rnd(3) ? rnd(200) : rnd(2000);
					for (int i = r ? 0 : -warm; i < 25; ++i)
					{
						if (i >= 0 && at++ == when && trouble)
						{
							upset = true;
							if (trouble == 1) g_mv.movingCamera = false;
							if (trouble == 2) g_enabled = false;
							if (trouble == 3) g_photoSet = false;
							if (trouble == 4) *F(g_game->fov()) = 999;
							if (trouble == 5) g_complete = g_photoSet = false;
						}
						memcpy(pos, home, 12);
						F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
						aim(F(g_game->jitter), i);
						broken += stub_check(v.data()) != 1;
						if (r == rounds - 1) g_photo.lightFrames = std::max(i, 0) + 1;
						const bool moving = g_photo.on && g_photo.frames.num > 0;
						halfAlone += photo_shaders_in_use() && !moving;
						gameBlur += g_photo.on && !active();
						dropped += !upset && !(moving && photo_shaders_in_use());
						if (!g_photo.on && active()) g_live.dofAt = GetTickCount64();
						later(gap);
					}
				}
				*F(g_game->fov()) = 15;
				memcpy(pos, home, 12);
				F(g_game->shift())[0] = F(g_game->shift())[1] = 0;
				for (int i = 0; i < 2; ++i)
				{
					F(g_game->jitter)[0] = F(g_game->jitter)[1] = 1;
					stub_check(v.data());
				}
				{
					const bool cam = memcmp(pos, home, 12) != 0, look = photo_shaders_in_use(),
							   run = g_enabled && g_photo.running();
					if ((cam || look || run) && notBack++ < 5)
						printf("      photo %d: trouble %d at %d of %d, camera %d, look %d, running %d\n", photos,
							trouble, when, rounds * 25, cam, look, run);
				}
			}
			g_log = log;
			g_enabled = g_complete = g_photoSet = true;
			CHECK(!halfAlone && !dropped && !notBack && !broken && !gameBlur,
				"%d random photos (rounds, pauses, trouble in the middle): %d frames with half the blur and no moving camera, %d frames without the lens for no reason, %d not restored, %d registers lost, %d frames with the moving camera on the game's own blur",
				photos, halfAlone, dropped, notBack, broken, gameBlur);
		}
		g_mv = keep;
		g_lightReady = false;
		g_photo.lightFrames = 0;
		g_photo.lit = false;
	}
	{
		const auto keepReset = o_Reset;
		const auto keepRs = o_RootSig;
		const auto keepTable = o_Table;
		const auto keepConsts = o_Consts;
		o_Reset = [](ID3D12GraphicsCommandList *, ID3D12CommandAllocator *, ID3D12PipelineState *) -> HRESULT {
			return S_OK;
		};
		o_RootSig = [](ID3D12GraphicsCommandList *, ID3D12RootSignature *) {};
		o_Table = [](ID3D12GraphicsCommandList *, UINT, D3D12_GPU_DESCRIPTOR_HANDLE) {};
		o_Consts = [](ID3D12GraphicsCommandList *, UINT, UINT, const void *, UINT) {};
		g_noteArgs = true;
		std::atomic<int> unknown{ 0 }, wrong{ 0 }, lists{ 0 };
		auto record = [&](size_t id, uint32_t v) {
			auto *cl = (ID3D12GraphicsCommandList *)(0x20000000000 + id * 0x4c0);
			auto *rs = (ID3D12RootSignature *)(0x1000 + (size_t)v * 16);
			const uint32_t c[2] = { v, v + 1 };
			h_Reset(cl, nullptr, nullptr);
			h_RootSig(cl, rs);
			h_Table(cl, 1, { v * 32ull });
			h_Consts(cl, 2, 2, c, 1);
			SwitchToThread();
			++lists;
			const RootArgs *a = args_of(cl, false);
			if (!a || !a->fresh)
			{
				++unknown;
				return;
			}
			wrong += a->rs != rs || a->a[1].kind != 1 || a->a[1].v != v * 32ull || a->a[2].num != 3 ||
				a->a[2].c[1] != v || a->a[2].c[2] != v + 1 || a->a[0].kind || a->a[3].kind;
		};
		constexpr int kMinutes = 40;
		for (int s = 0; s < kMinutes * 60; ++s)
		{
			std::vector<std::thread> t;
			for (int w = 0; w < 4; ++w)
				t.emplace_back([&, w] {
					for (int i = 0; i < 40; ++i) record((size_t)w * 1000 + i, s * 100 + i);
					for (int i = 0; i < 2; ++i) record(10000 + ((size_t)s * 8 + w * 2 + i), s * 100 + 50 + i);
				});
			for (auto &x : t) x.join();
#ifndef NO_AGE
			for (auto &l : g_argLists)
				if (l.at) l.at -= 1000;
#endif
		}
		CHECK(!unknown && !wrong,
			"%d minutes in Photo Mode, %d command lists recorded, %d of them new: %d not known, %d with another list's arguments",
			kMinutes, lists.load(), kMinutes * 60 * 8, unknown.load(), wrong.load());
		auto *open = (ID3D12GraphicsCommandList *)0x30000000000;
		const uint32_t c = 1;
		h_Consts(open, 0, 1, &c, 0);
		const RootArgs *half = args_of(open, false);
		CHECK(!half || !half->fresh, "a command list first seen half-way is not trusted");
		o_Reset = keepReset;
		o_RootSig = keepRs;
		o_Table = keepTable;
		o_Consts = keepConsts;
		g_noteArgs = false;
	}
	{
		const MvSettings keep = g_mv;
		const bool run = g_photo.on;
		g_mv.hdr = true;
		g_mv.gap = 0.5f;
		g_photo.on = true;
		g_photo.frames.num = 0;
		g_photo.frames.idx[g_photo.frames.num++] = 0;
		int left[4];
		auto photo = [&] {
			g_photo.lightFailed = false;
			light_draw(
				(ID3D12GraphicsCommandList *)0x40000000000, nullptr, nullptr, DXGI_FORMAT_R16G16B16A16_FLOAT, {});
			return (int)!g_lightBroken;
		};
		g_lightBroken = false;
		for (int &l : left) l = photo();
		CHECK(left[0] && left[1] && !left[2] && !left[3],
			"one photo without the light average does not switch it off for the next one, three in a row do (still on: %d %d %d %d)",
			left[0], left[1], left[2], left[3]);
		g_lightBroken = g_photo.lightFailed = false;
		g_mv = keep;
		g_photo.on = run;
		g_photo.frames.num = 0;
#ifndef NO_AGE
		g_lightFails = 0;
#endif
	}
	{
		int other = 0;
		bool slower = true, back = true;
		float last = 2;
		for (float gap : { 0.f, 0.35f, 0.5f, 0.8f, 1.f })
			for (int blades : { 0, 6 })
			{
				MvSettings a;
				a.gap = gap;
				a.blades = blades;
				a.hdr = true;
				for (int i = 0; i < LOOK_SIZE; ++i) a.look[1][i] = 0.37f * (i + 1);
				a.look[1][LOOK_GAP] = gap;
				a.look[1][LOOK_HELD] = 0;
				MvSettings b = a;
				for (float over : { 0.f, 0.1f, 0.2f })
				{
					photo_move(b, over);
					other += b.gap != a.gap || b.move != 1 || memcmp(b.look[1], a.look[1], sizeof a.look[1]);
					for (int n = 0; n < kLens; ++n)
					{
						const LensPoint x = lens_point(a, n), y = lens_point(b, n);
						other += memcmp(&x, &y, sizeof x) != 0;
					}
				}
				photo_move(b, 3);
				photo_move(b, 0);
				back &= b.gap == a.gap && b.move == 1 && !memcmp(b.look[1], a.look[1], sizeof a.look[1]);
			}
		for (float over = 0; over < 6; over += 0.05f)
		{
			const float m = near_move(over);
			slower &= m <= last && m > 0;
			last = m;
		}
		CHECK(!other && back && slower,
			"a photo with nothing blurred near the camera is made exactly as before: %d values differ, back to it after a near object %d, no jump the other way %d",
			other, back, slower);
	}
	{
		const float q[4] = { 0, 0, 0, 1 };
		const int pos[3] = {};
		MvSettings s;
		DofInfo d = { 2.714f, 0.6857f, 8.64f, 2.0f / 1080, 0.25f };
		FocusOn on;
		float fov = 60;
		auto stand = [&](int i, double x, double y, double z, double turn) {
			Body &b = s.bodies[i];
			const double a = turn * 0.01745329252, fx = -sin(a), fy = -cos(a);
			if (i >= s.bodyNum) s.bodyNum = i + 1;
			auto put = [&](double *p, double ahead, double side, double up) {
				p[0] = x + fx * ahead + fy * side;
				p[1] = y + fy * ahead - fx * side;
				p[2] = z + up;
			};
			put(b.eye[0], 0.1, -0.033, 0.049);
			put(b.eye[1], 0.1, 0.033, 0.049);
			put(b.head, 0, 0, 0);
			put(b.ahead, 1, 0, 0);
			const double part[kBodyParts][3] = { { 0, 0, -.28 }, { 0, 0, -.63 }, { .1, .22, -.66 }, { .1, -.22, -.66 },
				{ 0, .2, -.42 }, { 0, -.2, -.42 }, { 0, .06, -1.12 }, { 0, -.06, -1.12 }, { 0, .1, -1.61 },
				{ 0, -.1, -1.61 } };
			for (int k = 0; k < kBodyParts; ++k) put(b.part[k], part[k][0], part[k][1], part[k][2]);
			if (!i) d.focus = (float)sqrt(x * x + y * y + z * z);
		};
		auto go = [&] { return photo_focus(s, d, pos, q, fov, 16 / 9.f, on); };
		auto is = [&](double want, FocusOn what, const char *name) {
			const float f = go();
			CHECK(fabs(f - want) < 0.02 && on == what, "%s: %.3f m (game %.3f m)", name, f, d.focus);
		};
		CHECK(go() == 2.714f && on == kGameFocus, "nobody there: the game's focus");
		stand(0, 0, 2.7, 0, 0);
		is(2.6, kEye, "face in the middle");
		stand(0, 0, 0.22, 0, 0);
		is(0.12, kEye, "close-up at 12 cm");
		stand(0, 1.27, 3.3, 0.7, 0);
		is(3.2, kEye, "V left of the middle");
		stand(0, 2.6, 2.8, 0, 0);
		is(2.7, kEye, "face near the edge of the picture");
		stand(0, 0, 2.7, 0, 90);
		is(2.667, kEye, "profile");
		stand(0, 0, 2.7, 0, 180);
		is(2.59, kHeadBack, "looks away");
		stand(0, 1.27, 3.3, 0.7, 150);
		is(3.19, kHeadBack, "looks away, off the middle");
		stand(0, 0, 1.0, 0.95, 0);
		is(0.92, kBodyPart, "head above the picture (chest 0.87, arms 0.96)");
		stand(0, 0, 1.0, 1.61, 0);
		is(0.93, kBodyPart, "only legs and feet");
		{
			double most = 0, last = 0;
			for (int k = 0; k <= 1800; ++k)
			{
				stand(0, 0, 2.7, 0, k * 0.1);
				const double f = go();
				if (k && fabs(f - last) > most) most = fabs(f - last);
				last = f;
			}
			CHECK(most < 0.002, "turning around: no jump (largest step %.4f m in 0.1 degree)", most);
		}
		{
			double most = 0, last = 0;
			for (int k = 0; k <= 600; ++k)
			{
				stand(0, 0, 1.0, 0.7 + k * 0.002, 0);
				const double f = go();
				if (on == kBodyPart)
				{
					if (last && fabs(f - last) > most) most = fabs(f - last);
					last = f;
				}
			}
			CHECK(most < 0.03, "moving down the body: no jump (largest step %.4f m in 2 mm)", most);
		}
		stand(0, 0, -2.7, 0, 0);
		CHECK(go() == d.focus && on == kGameFocus, "V behind the camera: the game's focus");
		stand(0, 0, 2.7, 0, 0);
		stand(1, 0.4, 2.2, 0, 0);
		is(2.6, kEye, "another character in front: stays on the one the game picked");
		d.focus = 2.236f;
		is(2.1, kEye, "and on the other when the game picks that one");
		d.focus = 6;
		CHECK(go() == 6 && on == kGameFocus, "the game focuses on something else: left alone");
		d.lost = true;
		is(2.6, kEye, "target lost: the character nearest to the middle");
		s.bodyNum = 1;
		stand(0, 0, 1.0, 1.61, 0);
		d.focus = 6;
		is(0.93, kBodyPart, "target lost, legs in the picture");
		stand(0, 0, -2.7, 0, 0);
		d.focus = 6;
		CHECK(go() == 6 && on == kGameFocus, "target lost, nobody in the picture: the game's focus");
		d.lost = false;
		s.bodyNum = 0;
		stand(0, 0, 2.7, 0, 0);
		d.focus = 2.7f;
		s.eyeFocus = false;
		CHECK(go() == 2.7f, "switched off");
		s.eyeFocus = true;
		s.autoFocus = false;
		CHECK(go() == 2.7f, "manual focus: kept");
	}
	{
		const int W = 3840, H = 2160;
		std::vector<uint8_t> src((size_t)W * H * 4);
		std::vector<float> acc((size_t)W * H * 4);
		AccImage im = {};
		im.data = acc.data();
		im.rows = H;
		im.pitch = W * 16 > 65535 ? 0 : W * 16;
		AccEntry e = { &im, 0, 0, 0 };
		Acc A = {};
		A.entries = &e;
		A.num = 1;
		A.cap = 1;
		if (!im.pitch)
		{
			im.rows = W * H / 4;
			im.pitch = 64;
		}
		uint8_t holder[16];
		*(uint8_t **)(holder + 8) = src.data();
		o_AccAdd = fake_add;
		o_AccFinish = fake_finish;
		for (int test = 0; test < 2; ++test)
		{
			std::fill(acc.begin(), acc.end(), 0.f);
			e.count = 0;
			g_photo.on = true;
			g_mv.fringe = g_mv.discEdge = (float)test;
			double tAdd = 0;
			for (int n = 0; n < 25; ++n)
			{
				for (size_t i = 0; i < 4096; ++i)
					for (int c = 0; c < 4; ++c) src[i * 4 + c] = i < 256 ? (uint8_t)i : (n == 3 ? 255 : 40);
				const auto t = clk::now();
				h_AccAdd(&A, holder);
				tAdd += ms(t);
			}
			const auto t = clk::now();
			h_AccFinish(&A, nullptr, nullptr, nullptr);
			const double tFin = ms(t);
			double err = 0;
			for (int i = 0; i < 256; ++i)
				for (int c = 0; c < 4; ++c) err = fmax(err, fabs(acc[i * 4 + c] * 255 - i));
			CHECK(err < 0.1,
				"test %d: sharp areas unchanged (max error %.3f of 255), light in 1 of 25 views -> %.0f %.0f %.0f (game's own averaging: 49)",
				test, err, acc[300 * 4] * 255, acc[300 * 4 + 1] * 255, acc[300 * 4 + 2] * 255);
			printf("      4K cost: add %.1f ms per frame, finish %.0f ms\n", tAdd / 25, tFin);
		}
		std::fill(acc.begin(), acc.end(), 0.f);
		e.count = 0;
		g_photo.on = false;
		for (int n = 0; n < 25; ++n) h_AccAdd(&A, holder);
		h_AccFinish(&A, nullptr, nullptr, nullptr);
		CHECK(fabs(acc[1200] * 255 - 40) < 0.01, "feature not running: the game's own averaging is used");
		for (int real = 0; real < 2; ++real)
		{
			MvSettings t;
			t.gap = 0.5f;
			t.hdr = real;
			const int N = lens_points(t);
			double mid[2] = {}, rim[2] = {};
			for (int y = -50; y <= 50; ++y)
				for (int x = -50; x <= 50; ++x)
				{
					const float X = x / 50.f, Y = y / 50.f, r = hypotf(X, Y);
					if (r > 0.97f || (r > 0.25f && r < 0.75f)) continue;
					double sum = 0, v = 0;
					for (int n = 0; n < N; ++n)
					{
						const LensPoint p = lens_point(t, n);
						const double w = fmax(0, 1 - (pow(X - p.qx, 2) + pow(Y - p.qy, 2)) * 4);
						sum += w;
						v += w * (0.6 + 0.8 * n / (N - 1));
					}
					double *o = r < 0.5f ? mid : rim;
					o[0] += v / sum;
					o[1] += 1;
				}
			const double q = mid[0] / mid[1] / (rim[0] / rim[1]);
			CHECK(q > 0.9 && q < 1.1,
				"a light that gets brighter during the photo, %d points: centre of its disc at %.2f of the rim (centre-out order: 0.61)",
				N, q);
		}
		{
			std::fill(acc.begin(), acc.end(), 0.f);
			e.count = 0;
			g_photo.on = true;
			g_mv.fringe = 1;
			g_mv.discEdge = 0;
			g_mv.catEye = 1;
			g_photo.aspect = 16 / 9.f;
			const int R = 60, at[2][2] = { { 1920, 1080 }, { 3600, 200 } };
			bool dir = true;
			double tAdd = 0;
			for (int n = 0; n < 25; ++n)
			{
				for (size_t i = 0; i < (size_t)W * H * 4; ++i) src[i] = 100;
				const LensPoint p = lens_point(g_mv, n);
				dir &= fabsf(p.qx - p.x) < 1e-5f && fabsf(p.qy + p.y) < 1e-5f;
				for (auto &l : at)
					for (int y = -4; y <= 4; ++y)
						for (int x = -4; x <= 4; ++x)
							memset(
								&src[(((size_t)(l[1] + lroundf(-p.y * R) + y)) * W + l[0] + lroundf(p.x * R) + x) * 4],
								255, 4);
				const auto s0 = clk::now();
				h_AccAdd(&A, holder);
				tAdd += ms(s0);
			}
			const auto s1 = clk::now();
			h_AccFinish(&A, nullptr, nullptr, nullptr);
			const double tFin = ms(s1);
			double flat = 0;
			for (int y = 0; y < H; ++y)
				for (int x = 0; x < W; ++x)
				{
					bool lamp = false;
					for (auto &l : at) lamp |= hypot(x - l[0], y - l[1]) < R + 12;
					if (!lamp)
						for (int c = 0; c < 3; ++c)
							flat = fmax(flat, fabs(acc[((size_t)y * W + x) * 4 + c] * 255 - 100));
				}
			CHECK(g_cat.on && flat < 0.2 && dir,
				"cat-eye: even areas keep their colour everywhere (max error %.3f of 255), direction right", flat);
			int in[2] = {}, wrong = 0;
			for (int k = 0; k < 2; ++k)
				for (int n = 0; n < 25; ++n)
				{
					const LensPoint p = lens_point(g_mv, n);
					const int x = at[k][0] + lroundf(p.x * R), y = at[k][1] + lroundf(-p.y * R);
					const bool lit = acc[((size_t)y * W + x) * 4 + 1] * 255 > 106;
					in[k] += lit;
					const double sx = ((x + .5) / W - .5) * 1.743 * 1.1, sy = ((y + .5) / H - .5) * .981 * 1.1,
								 d = hypot(p.qx - sx, p.qy - sy);
					wrong += (d < 0.75 && !lit) || (d > 1.25 && lit);
				}
			CHECK(in[0] >= 24 && in[1] > 6 && in[1] < 20 && !wrong,
				"cat-eye: %d of 25 points in the middle, %d near the corner, shape as in the live view", in[0], in[1]);
			printf("      4K cost: add %.1f ms per frame, finish %.0f ms\n", tAdd / 25, tFin);
			g_mv.catEye = 0;
			g_mv.fringe = 0;
			g_photo.on = false;
		}
	}
	{
		const int W = 3840, H = 2160;
		std::vector<uint8_t> src((size_t)W * H * 4);
		std::vector<float> acc((size_t)W * H * 4);
		AccImage im = {};
		im.data = acc.data();
		im.rows = W * H / 4;
		im.pitch = 64;
		AccEntry e = { &im, 0, 0, 0 };
		Acc A = {};
		A.entries = &e;
		A.num = A.cap = 1;
		uint8_t holder[16];
		*(uint8_t **)(holder + 8) = src.data();
		o_AccAdd = fake_add;
		o_AccFinish = fake_finish;
		g_mv = {};
		g_mv.hdr = true;
		g_mv.gap = 0.5f;
		g_photo.on = g_photo.lit = true;
		{
			g_photo.lightFrames = kLens;
			e.count = 0;
			double tAdd = 0;
			for (int n = 0; n < 25; ++n)
			{
				for (size_t i = 0; i < 4096 * 4; ++i)
					src[i] = (uint8_t)(n < kLens ? 7 : i >= 8192 && n == 23 ? 255 : i / 4 % 200 + (n & 1));
				const auto t = clk::now();
				h_AccAdd(&A, holder);
				tAdd += ms(t);
			}
			h_AccFinish(&A, nullptr, nullptr, nullptr);
			double err = 0;
			for (int i = 0; i < 4096; ++i) err = fmax(err, fabs(acc[i * 4] * 255 - i % 200));
			CHECK(err < 1.01,
				"3 frames show the average, one of them with a spark: off by %.2f of 255; %.1f ms per frame", err,
				tAdd / 25);
		}
		static const char *const verdicts[] = { "photo result: ok, average brightness 0.392",
			"photo result: PROBLEM, picture not right", "photo result: PROBLEM, not made by the mod" };
		for (int fault = 0; fault < 3; ++fault)
		{
			std::fill(src.begin(), src.end(), (uint8_t)(fault == 1 ? 0 : 100));
			g_photo.lightFrames = kLens;
			e.count = 0;
			for (int n = 0; n < 25; ++n) h_AccAdd(&A, holder);
			if (fault == 2) ++e.count;
			FILE *was = g_log;
			g_log = tmpfile();
			h_AccFinish(&A, nullptr, nullptr, nullptr);
			char text[2000] = "";
			rewind(g_log);
			text[fread(text, 1, sizeof text - 1, g_log)] = 0;
			fclose(g_log);
			g_log = was;
			CHECK(strstr(text, verdicts[fault]), "the log judges the photo: %s", verdicts[fault]);
		}
		g_mv = {};
		g_mv.hdr = false;
		g_photo.on = g_photo.lit = false;
		g_photo.lightFrames = 0;
	}
	{
		const int W = 3840, H = 2160;
		std::vector<uint8_t> src((size_t)W * H * 4);
		std::vector<float> acc((size_t)W * H * 4), was;
		AccImage im = {};
		im.data = acc.data();
		im.rows = W * H / 4;
		im.pitch = 64;
		AccEntry e = { &im, 0, 0, 0 };
		Acc A = {};
		A.entries = &e;
		A.num = A.cap = 1;
		uint8_t holder[16];
		*(uint8_t **)(holder + 8) = src.data();
		o_AccAdd = fake_add;
		o_AccFinish = fake_finish;
		g_photo.aspect = 16 / 9.f;
		struct
		{
			int x, y;
			float R, B;
		} lamp[] = { { 400, 1000, 80, 1 }, { 800, 1000, 80, 4 }, { 1200, 1000, 80, 40 }, { 1600, 1000, 12, 40 },
			{ 1900, 1000, 5, 40 }, { 2000, 1000, 2.5f, 40 }, { 3300, 300, 80, 4 } };
		for (float cat : { 0.f, 1.f })
		{
			for (int calm = 0; calm < 2; ++calm)
			{
				g_mv = {};
				g_mv.hdr = false;
				g_mv.gap = 0.5f;
				g_mv.catEye = cat;
				g_mv.calm = calm;
				g_photo.on = true;
				std::fill(acc.begin(), acc.end(), 0.f);
				e.count = 0;
				double tAdd = 0;
				for (int n = 0; n < 25; ++n)
				{
					memset(src.data(), 60, src.size());
					const LensPoint p = lens_point(g_mv, n);
					for (auto &l : lamp)
						for (int y = -100; y <= 100; ++y)
							for (int x = -100; x <= 100; ++x)
							{
								const float r = hypotf(x - p.qx * l.R, y - p.qy * l.R) / (l.R * 0.5f);
								if (r >= 1) continue;
								const double v = lin_to_srgb(fmin(1.0, srgb_to_lin(60 / 255.0) + l.B * (1 - r * r)));
								memset(&src[((size_t)(l.y + y) * W + l.x + x) * 4], (int)lround(v * 255), 3);
							}
					for (int i = 0; i < 500; ++i)
					{
						if (i % 25 == n) memset(&src[((size_t)1800 * W + 100 + i * 7) * 4], 255, 3);
						if (i % 25 == n || (i + 9) % 25 == n)
							memset(&src[((size_t)1900 * W + 100 + i * 7) * 4], 255, 3);
					}
					const auto t = clk::now();
					h_AccAdd(&A, holder);
					tAdd += ms(t);
				}
				const auto t = clk::now();
				h_AccFinish(&A, nullptr, nullptr, nullptr);
				const double tFin = ms(t);
				double sp[2] = {};
				for (int k = 0; k < 2; ++k)
					for (int i = 0; i < 500; ++i)
						sp[k] = fmax(sp[k], acc[((size_t)(1800 + 100 * k) * W + 100 + i * 7) * 4] * 255);
				printf(
					"      sparks %s: on a base of 60, one frame %.0f, two frames %.0f; 4K cost: add %.1f ms per frame, finish %.0f ms\n",
					calm ? "calmed" : "kept", sp[0], sp[1], tAdd / 25, tFin);
				if (!calm)
				{
					was = acc;
					continue;
				}
				CHECK(sp[0] < 85 && sp[1] < 170, "cat-eye %.0f: sparks calmed", cat);
				for (auto &l : lamp)
				{
					double s0 = 0, s1 = 0, d = 0;
					int a0 = 0, a1 = 0;
					for (int y = -100; y <= 100; ++y)
						for (int x = -100; x <= 100; ++x)
						{
							const size_t i = ((size_t)(l.y + y) * W + l.x + x) * 4;
							const double u = was[i] * 255 - 60, v = acc[i] * 255 - 60;
							s0 += u;
							s1 += v;
							if (hypot(x, y) < l.R * 1.2) d = fmax(d, u - v);
							a0 += u > 40;
							a1 += v > 40;
						}
					const double centre =
						fabs(was[((size_t)l.y * W + l.x) * 4] - acc[((size_t)l.y * W + l.x) * 4]) * 255;
					const double dr = sqrt(a0 / 3.14159) - sqrt(a1 / 3.14159);
					CHECK(l.R < 8 ? dr < 1 && centre < 1 : s1 > 0.93 * s0 && dr < 0.5,
						"cat-eye %.0f, lamp %.0fx, disc radius %.0f px: brightness kept %.1f %%, radius -%.1f px, largest change %.0f of 255",
						cat, l.B, l.R, 100 * s1 / s0, dr, d);
				}
			}
		}
		g_mv = {};
		g_photo.on = false;
		CHECK(!g_top.px, "memory given back");
	}
	{
		g_mvReady = true;
		g_photo.on = false;
		const bool ok = install_d3d12_hooks();
		CHECK(ok, "D3D12 hooks");
		ID3D12Device *dev = nullptr;
		auto create = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice");
		create(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev);
		D3D12_HEAP_PROPERTIES hp = {};
		hp.Type = D3D12_HEAP_TYPE_UPLOAD;
		D3D12_RESOURCE_DESC d = {};
		d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		d.Width = 65536;
		d.Height = d.DepthOrArraySize = d.MipLevels = 1;
		d.SampleDesc.Count = 1;
		d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource *up = nullptr;
		dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			__uuidof(ID3D12Resource), (void **)&up);
		D3D12_HEAP_DESC hd = {};
		hd.SizeInBytes = 65536;
		hd.Properties = hp;
		hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
		ID3D12Heap *hh = nullptr;
		dev->CreateHeap(&hd, __uuidof(ID3D12Heap), (void **)&hh);
		ID3D12Resource *up2 = nullptr;
		dev->CreatePlacedResource(
			hh, 0, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), (void **)&up2);
		void *m0 = nullptr;
		up->Map(0, nullptr, &m0);
		void *m = nullptr;
		up2->Map(0, nullptr, &m);
		up2->Map(0, nullptr, &m);
		CHECK(up && up2 && g_uploads.size() == 2, "mapped buffers tracked: %zu", g_uploads.size());
		const float c[14] = { 1 / 1920.f, 1 / 1088.f, 0, 0, .33963f, 2.94437f, .25f, 4.26919f, .66428f, 8.64f, 0, 0, 1,
			1080 / 1088.f };
		memcpy((uint8_t *)m + 512, c, sizeof c);
		D3D12_DESCRIPTOR_HEAP_DESC dh = {};
		dh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		dh.NumDescriptors = 4;
		ID3D12DescriptorHeap *dhp = nullptr;
		dev->CreateDescriptorHeap(&dh, __uuidof(ID3D12DescriptorHeap), (void **)&dhp);
		D3D12_CONSTANT_BUFFER_VIEW_DESC cv = { up2->GetGPUVirtualAddress() + 512, 256 },
										other = { up->GetGPUVirtualAddress(), 256 };
		const auto hnd = dhp->GetCPUDescriptorHandleForHeapStart();
		g_live.dof = {};
		dev->CreateConstantBufferView(&cv, hnd);
		for (int i = 0; i < 5; ++i) dev->CreateConstantBufferView(&other, hnd);
		read_dof_constants();
		CHECK(fabsf(g_live.dof.focus - 3.6068f) < 0.001f && fabsf(g_live.dof.ndcPerTexel - 2 / 1080.f) < 1e-6f,
			"constants from the pass's buffer view: focus %.3f", g_live.dof.focus);
		auto pass = [&] {
			memcpy((uint8_t *)m + 512, c, sizeof c);
			dev->CreateConstantBufferView(&cv, hnd);
			read_dof_constants();
			std::array<float, 14> r;
			memcpy(r.data(), (uint8_t *)m + 512, sizeof r);
			return r;
		};
		g_photo.on = true;
		g_photo.focus = 3.0f;
		g_photo.coc = 0.9f;
		g_photo.zone = 0.1f;
		g_photo.frames.num = 2;
		g_photo.frames.uv[1][0] = 0.01f;
		g_photo.frames.uv[1][1] = -0.02f;
		auto r = pass();
		read_dof_constants();
		auto r2 = r;
		memcpy(r2.data(), (uint8_t *)m + 512, sizeof r2);
		CHECK(r[4] == 0.01f && r[5] == 3.0f && r[6] == 0.9f && r[7] == -0.02f && r[8] == 0.9f && r[9] == c[9] &&
				r[10] == 0.1f && r[11] == -2 && !memcmp(r.data(), c, 16) && r2 == r &&
				fabsf(g_live.dof.focus - 3.6068f) < 0.001f,
			"photo: lens values written once, live focus kept");
		{
			const bool had = g_complete;
			g_complete = false;
			const auto own = pass();
			g_complete = had;
			CHECK(!memcmp(own.data(), c, sizeof c),
				"photo: a blur pass created again during a photo keeps the game's values");
		}
		g_photo.on = false;
		g_photo.focus = 0;
		g_mv = {};
		g_mv.bodyNum = 1;
		{
			Body &b = g_mv.bodies[0];
			b.head[1] = 3.55;
			b.ahead[1] = 2.55;
			b.eye[0][1] = b.eye[1][1] = 3.2;
		}
		g_live.cam = { { 0, 0, 0 }, { 0, 0, 0, 1 }, 55, 16 / 9.f, GetTickCount64() };
		g_enabled = g_gate = g_complete = true;
		r = pass();
		CHECK(fabsf(r[5] - 3.2f) < 1e-5f && r[4] == 0 && r[7] == 0 && fabsf(r[10] - 0.1f) < 1e-5f && r[11] == -1 &&
				r[6] == lens_coc(g_mv, g_live.dof),
			"live view: focus on the eye, zone %.3f at aperture 4, blur %.3f", r[10], r[6]);
		{
			const float l[14] = { 0.000520833f, 0.000925926f, 0, 0, .511939f, 1.95336f, .251447f, 1.95336f, .685679f,
				8.64f, 2, 0, 1, 1 };
			DofInfo o;
			CHECK(parse_dof(l, o) && o.lost && fabsf(o.focus - 1.95336f) < 1e-4f,
				"autofocus lost: constants accepted, focus %.3f", o.focus);
			CHECK(parse_dof(c, o) && !o.lost, "normal constants are not \"lost\"");
			memcpy((uint8_t *)m + 512, l, sizeof l);
			dev->CreateConstantBufferView(&cv, hnd);
			read_dof_constants();
			float q[14];
			memcpy(q, (uint8_t *)m + 512, sizeof q);
			CHECK(q[11] == -1 && q[6] > 0, "and our lens is written: focus %.3f", q[5]);
		}
		{
			const float ones[14] = { 1 / 480.f, 1 / 270.f, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },
						flare[14] = { 1 / 960.f, 1 / 576.f, 1 / 1920.f, 1 / 1152.f, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },
						two[14] = { 1 / 960.f, 1 / 576.f, 1 / 1920.f, 1 / 1152.f, .5f, 2, .4f, 3, .7f, 3, 0, 0, 1, 1 },
						odd[14] = { 1 / 480.f, 1 / 270.f, 0, 0, .5f, 2, .4f, 3, .7f, 3, 0, 0, 1, 1 };
			D3D12_CONSTANT_BUFFER_VIEW_DESC cw = { up2->GetGPUVirtualAddress() + 1024, 256 };
			auto both = [&](const float *x, bool real, bool last) {
				memcpy((uint8_t *)m + 512, c, sizeof c);
				memcpy((uint8_t *)m + 1024, x, sizeof ones);
				if (real && last) dev->CreateConstantBufferView(&cv, hnd);
				dev->CreateConstantBufferView(&cw, hnd);
				if (real && !last) dev->CreateConstantBufferView(&cv, hnd);
				if (!real)
					for (int i = 0; i < 15; ++i) dev->CreateConstantBufferView(&cw, hnd);
				read_dof_constants();
				return !memcmp((uint8_t *)m + 1024, x, sizeof ones);
			};
			bool alone = true, right = true;
			for (const float *x : { ones, flare, two, odd })
				for (bool last : { false, true })
				{
					g_live.dof = {};
					alone &= both(x, true, last);
					right &= fabsf(g_live.dof.focus - 3.6068f) < 0.001f && ((float *)((uint8_t *)m + 512))[11] == -1;
				}
			CHECK(alone, "constants of another pass stay as they are");
			CHECK(right, "and the blur's own are still found, before or after them");
			g_live.dof.focus = 7;
			CHECK(both(ones, false, false) && g_live.dof.focus == 7, "only those of another pass: nothing changes");
			r = pass();
			CHECK(r[11] == -1, "and the next frame is right again");
			Sleep(3100);
			CHECK(both(two, false, false) && both(flare, false, false) && g_live.dof.focus != 1,
				"the lens flare's constants are never taken, whatever came before");
		}
		g_complete = false;
		r = pass();
		CHECK(!memcmp(r.data(), c, sizeof c), "without our shaders the game's values stay");
		DofInfo z = { 3, .69f, 8.64f, 2 / 1080.f, 1.0f };
		std::string t;
		for (float N : { 1.f, 2.f, 4.f, 8.f, 16.f, 32.f, 64.f, 99.f })
		{
			z.farSlope = 1 / N;
			char q[40];
			snprintf(q, sizeof q, "  %g: %.0f%%", N, sharp_zone(g_mv, z) * 100);
			t += q;
		}
		z.farSlope = 1;
		CHECK(sharp_zone(g_mv, z) == 0, "sharp zone per aperture:%s", t.c_str());
		g_mv.autoFocus = false;
		FocusOn on;
		const int o0[3] = {};
		const float q0[4] = { 0, 0, 0, 1 };
		CHECK(photo_focus(g_mv, z, o0, q0, 55, 1.7f, on) == 3, "manual focus stays where it is");
		dhp->Release();
		up->Unmap(0, nullptr);
		CHECK(g_uploads.size() == 1, "unmapped buffer forgotten");
		up2->Release();
		hh->Release();
		up->Release();
		CHECK(g_uploads.empty(), "freed buffers forgotten");
		MH_DisableHook(MH_ALL_HOOKS);
	}
	{
		FILE *f = fopen(argv[2], "rb");
		std::string src;
		char b[8192];
		size_t n;
		while ((n = fread(b, 1, sizeof b, f)) > 0) src.append(b, n);
		fclose(f);
		g_compile = (PFN_Compile)GetProcAddress(LoadLibraryW(L"d3dcompiler_47.dll"), "D3DCompile");
		Settings st;
		st.strength = 4.09f;
		st.quality = 128;
		st.maxRadius = 80;
		for (int v = 0; v < 3; ++v)
		{
			if (v == 2) st.gapFill = 0;
			MvSettings s = lens_settings(st);
			s.photo = v;
			const auto t = clk::now();
			bool ok = true;
			std::string e;
			for (int k = 0; k < 6; ++k)
			{
				ID3DBlob *c = compile_variant(src, s, kTargets[k].field, kTargets[k].kind, e);
				ok &= c != nullptr;
				if (c) c->Release();
			}
			CHECK(ok, "%s shaders compile in %.0f ms (strength %.2f, sharp depth %.0f) %s", v ? "photo" : "live", ms(t),
				s.strength, s.sharpDepth, e.c_str());
		}
	}
	printf(fails ? "\n%d FAILED\n" : "\nALL PASS\n", fails);
	fflush(stdout);
	return fails;
}
