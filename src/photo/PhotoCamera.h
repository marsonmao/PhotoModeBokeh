#pragma once

struct ViewState { uint8_t *view; int org[3], last[3]; float orgShift[2], lastShift[2], orgJit[2], lastJit[2]; };
static ViewState g_views[8];
static std::atomic<bool> g_run{ false };
static bool g_lit = false;
static ULONGLONG g_runAt = 0;
static int g_runFrames = 0, g_lastSample = 0;
constexpr int kOffPos = 0x2c50, kOffQuat = 0x2c60, kOffFov = 0x2c70, kOffAspect = 0x2c78, kOffShift = 0x2c80, kOffJitter = 0x25c8;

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
	const bool idle = n < 0 && !g_photoAt.load(std::memory_order_relaxed);
	ULONGLONG waited = 0;
	if (n >= 0 && !g_photoAt.load(std::memory_order_relaxed))
	{
		bool first; { std::lock_guard<std::mutex> lk(g_mvMx); first = GetTickCount64() - g_runAt > kPhotoGap || (n == 0 && g_lastSample > 0); }
		if (first) waited = photo_wait();
	}
	if (n >= 0) g_photoSeen = GetTickCount64();
	if (idle && !active()) return;
	std::lock_guard<std::mutex> lk(g_mvMx);
	const ULONGLONG now = GetTickCount64(); auto later = [&](ULONGLONG at) { return at && now - at > waited ? at + waited : at ? now : 0; };
	if (waited) { g_dofAt = later(g_dofAt); g_nearAt = later(g_nearAt); }
	int *pos = reinterpret_cast<int *>(v + kOffPos);
	if (idle) { store_live_cam(v); return; }
	float *shift = reinterpret_cast<float *>(v + kOffShift);
	ViewState *s = nullptr, *spare = nullptr;
	for (auto &e : g_views) { if (e.view == v) s = &e; else if (!e.view && !spare) spare = &e; }
	if (s)
	{
		if (!memcmp(pos, s->last, 12)) memcpy(pos, s->org, 12);
		if (!memcmp(shift, s->lastShift, 8)) memcpy(shift, s->orgShift, 8);
		if (!memcmp(jit, s->lastJit, 8)) { memcpy(jit, s->orgJit, 8); n = photo_sample(jit[0], jit[1]); }
	}
	if (n < 0)
	{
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
	const bool newPhoto = n == 0 && g_lastSample > 0;
	g_lastSample = n;
	if (now - g_runAt > kPhotoGap || newPhoto)
	{
		g_runFrames = 0; g_lightFrames = 0; g_lightFail = false;
		g_lit = g_mv.hdr && g_mv.light && cells_on(g_mv) && g_lightReady.load(std::memory_order_acquire);
		g_photoFocus = 0; g_frames.num = g_frames.passes = 0; g_frames.at = 0; g_frames.log[0] = 0;
		const bool secondPass = newPhoto && g_run, fresh = g_dofAt && (secondPass || now - g_dofAt < 3000);
		g_run = g_mv.movingCamera && active() && g_photoSet.load(std::memory_order_acquire) && fresh;
		if (!secondPass) g_photoOver = now - g_nearAt < 3000 ? g_nearOver.load() : 0;
		if (!g_run) { g_photoAt = 0; photo_step(0); }
		if (g_mv.movingCamera) logf("moving camera: photo starts%s, %s (mod active %d, photo shaders %d, focus known %d)", secondPass ? " again (second pass)" : "", g_run ? "on" : "off", (int)active(), (int)g_photoSet.load(), (int)fresh);
	}
	g_runAt = now;
	if (!g_run) { if (active()) store_live_cam(v); return; }
	if (!s) { if (!spare) return; s = spare; s->view = v; }
	const float *q = reinterpret_cast<const float *>(v + kOffQuat);
	const float fov = *reinterpret_cast<const float *>(v + kOffFov), aspect = *reinterpret_cast<const float *>(v + kOffAspect);
	memcpy(s->org, pos, 12); memcpy(s->orgShift, shift, 8); memcpy(s->orgJit, jit, 8);
	const bool lost = !active(); const float norm = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
	if (lost || !(fov > 0.5f && fov < 170.0f && aspect > 0.2f && aspect < 8.0f && fabsf(norm - 1.0f) < 0.01f)) { s->view = nullptr; g_run = false; g_photoAt = 0; photo_step(0); logf("moving camera: stopped, %s", lost ? "the game made a blur pass again" : "unexpected camera data"); return; }
	int m = n;
	if (g_lit && (g_lightFail || (g_runFrames >= 6 && !g_lightFrames))) { g_lit = false; logf("light: not running, photo averaged the old way"); }
	if (g_lit)
	{
		if (m >= kLens) m = kShow;
		jit[0] = -lens_jitter(m, 7); jit[1] = lens_jitter(m, 3);
	}
	memcpy(s->lastJit, jit, 8);
	if (!g_photoFocus)
	{
		photo_move(g_mv, g_photoOver);
		if (g_mv.move < 1) logf("moving camera: something near blurs %.2f of the limit, camera moves %.0f %%", g_photoOver, g_mv.move * 100);
	}
	const LensPoint p = m < kFrames ? lens_point(g_mv, m) : LensPoint{};
	if (!g_photoFocus)
	{
		g_photoAspect = aspect;
		FocusOn on; g_photoFocus = photo_focus(g_mv, g_dofInfo, s->org, q, fov, aspect, on);
		g_photoCoc = lens_coc(g_mv, g_dofInfo); g_photoZone = sharp_zone(g_mv, g_dofInfo);
		logf("moving camera: focus %.3f m%s (game %.3f m, %d characters known), sharp zone %.1f %%, aperture %.1f", g_photoFocus, on == kEye ? " on an eye" : on == kHeadBack ? " on the head" : on == kBodyPart ? " on the body" : "", g_dofInfo.focus, g_mv.bodyNum, g_photoZone * 100, 1 / g_dofInfo.farSlope);
	}
	const float F = g_photoFocus, R = lens_radius(g_mv, g_dofInfo, fov) * F / g_dofInfo.focus, a = p.x * R, b = p.y * R;
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float right[3] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) };
	const float up[3] = { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) };
	for (int i = 0; i < 3; ++i) pos[i] = s->org[i] + (int)lroundf((right[i] * a + up[i] * b) * 131072.0f);
	const float k = 1.0f / (tanf(fov * 0.5f * 0.01745329252f) * F);
	shift[0] = s->orgShift[0] + a * k / aspect; shift[1] = s->orgShift[1] + b * k;
	{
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
