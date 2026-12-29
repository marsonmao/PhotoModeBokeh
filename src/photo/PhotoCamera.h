#pragma once

#include "../game/Games.h"
#include "../lens/Focus.h"
#include "ShaderWait.h"

struct GameView
{
	uint8_t *at;
	int *pos() const { return reinterpret_cast<int *>(at + g_game->camera); }
	float *turn() const { return reinterpret_cast<float *>(at + g_game->turn()); }
	float *shift() const { return reinterpret_cast<float *>(at + g_game->shift()); }
	float *jitter() const { return reinterpret_cast<float *>(at + g_game->jitter); }
	float fov() const { return *reinterpret_cast<const float *>(at + g_game->fov()); }
	float aspect() const { return *reinterpret_cast<const float *>(at + g_game->aspect()); }

	bool valid() const
	{
		const float *q = turn(), norm = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
		return usable_view(fov(), aspect()) && fabsf(norm - 1) < 0.01f && fabsf(shift()[0]) < 1 &&
			fabsf(shift()[1]) < 1;
	}
};

struct ViewState
{
	uint8_t *view;
	int org[3], last[3];
	float orgShift[2], lastShift[2], orgJit[2], lastJit[2];
};
static ViewState g_views[8];
static ViewState *find_view(const uint8_t *at)
{
	for (auto &v : g_views)
		if (v.view == at) return &v;
	return nullptr;
}

static int photo_sample(const GameView &view)
{
	const float a = (-view.jitter()[0] - g_game->firstStep) * 5, b = (view.jitter()[1] - g_game->firstStep) * 5;
	const int i = (int)lroundf(a), j = (int)lroundf(b);
	const bool on_grid = fabsf(a - i) < 0.02f && fabsf(b - j) < 0.02f;
	if (!on_grid || i < 0 || i > 4 || j < 0 || j > 4) return -1;
	const int sample = i + 5 * j, still = g_game->still_step(), last = g_photo.lastSample;
	const bool warm_up = sample == still && last != still - 1 && last != still;
	return warm_up ? 0 : sample;
}
static bool starts_photo(int sample, ULONGLONG now)
{
	return now - g_photo.updateAt > kPhotoGap || (sample == 0 && g_photo.lastSample > 0);
}

static void store_live_camera(const GameView &view)
{
	Camera &cam = g_live.cam;
	memcpy(cam.pos, view.pos(), sizeof cam.pos);
	memcpy(cam.q, view.turn(), sizeof cam.q);
	cam.fov = view.fov();
	cam.aspect = view.aspect();
	cam.at = GetTickCount64();
}

static ULONGLONG wait_for_shaders(int sample)
{
	if (sample < 0 || g_photo.frameAt) return 0;
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		if (!starts_photo(sample, GetTickCount64())) return 0;
	}
	return photo_wait();
}
static void skip_wait(ULONGLONG waited, ULONGLONG now)
{
	auto later = [&](ULONGLONG at) { return !at ? 0 : now - at > waited ? at + waited : now; };
	g_live.dofAt = later(g_live.dofAt);
	g_live.nearAt = later(g_live.nearAt);
}

static void remember_view(ViewState &state, const GameView &view)
{
	state.view = view.at;
	memcpy(state.org, view.pos(), sizeof state.org);
	memcpy(state.orgShift, view.shift(), sizeof state.orgShift);
	memcpy(state.orgJit, view.jitter(), sizeof state.orgJit);
}
static void restore_view(const ViewState &state, const GameView &view)
{
	auto undo = [](auto *now, const auto &last, const auto &org) {
		if (!memcmp(now, last, sizeof last)) memcpy(now, org, sizeof org);
	};
	undo(view.pos(), state.last, state.org);
	undo(view.shift(), state.lastShift, state.orgShift);
	undo(view.jitter(), state.lastJit, state.orgJit);
}

static void drop_photo()
{
	g_photo.on = false;
	g_photo.frameAt = 0;
	photo_step(0);
}
static void start_photo(bool again, ULONGLONG now)
{
	Photo &p = g_photo;
	const bool known = g_live.dofAt && (again || now - g_live.dofAt < 3000);
	p.on = g_mv.movingCamera && active() && g_photoSet.load(std::memory_order_acquire) && known;
	p.lit = g_mv.hdr && g_mv.light && cells_on(g_mv) && g_lightReady.load(std::memory_order_acquire);
	p.lightFailed = false;
	p.lightFrames = 0;
	p.updates = 0;
	p.focus = 0;
	p.frames = {};
	if (!again) p.nearOver = now - g_live.nearAt < 3000 ? g_live.nearOver.load() : 0;
	if (!p.on) drop_photo();
	if (g_mv.movingCamera)
		logf("moving camera: photo starts%s, %s (mod active %d, photo shaders %d, focus known %d)",
			again ? " again (second pass)" : "", p.on ? "on" : "off", active(), g_photoSet.load(), known);
}
static void end_photo()
{
	if (g_photo.on)
		logf("moving camera: photo done, %d frame updates, focus set in %d passes; passes (ms) before each frame:%s, "
			 "after %d",
			g_photo.updates, g_photo.focusPasses.exchange(0), g_photo.frames.log, g_photo.frames.passes);
	drop_photo();
	g_photo.seenAt = 0;
	g_photo.updateAt = 0;
	g_photo.lastSample = 0;
	g_photo.focus = 0;
	for (auto &v : g_views) v.view = nullptr;
}
static void leave_view(ViewState *state, ULONGLONG now)
{
	if (state)
	{
		state->view = nullptr;
		for (auto &v : g_views)
			if (v.view) return;
	}
	else if (now - g_photo.updateAt < 3000)
		return;
	end_photo();
}

static int light_frame(int sample, const GameView &view)
{
	Photo &p = g_photo;
	if (p.lit && (p.lightFailed || (p.updates >= 6 && !p.lightFrames)))
	{
		p.lit = false;
		logf("light: not running, photo averaged the old way");
	}
	if (!p.lit) return sample;
	const int frame = sample < kLens ? sample : kShow;
	view.jitter()[0] = -g_game->firstStep - lens_jitter(frame, 7);
	view.jitter()[1] = g_game->firstStep + lens_jitter(frame, 3);
	return frame;
}

static void aim_photo(const GameView &view)
{
	static const char *const kOn[] = { "", " on an eye", " on the head", " on the body" };
	Photo &p = g_photo;
	photo_move(g_mv, p.nearOver);
	if (g_mv.move < 1)
		logf(
			"moving camera: something near blurs %.2f of the limit, camera moves %.0f %%", p.nearOver, g_mv.move * 100);
	FocusOn on;
	p.focus = photo_focus(g_mv, g_live.dof, view.pos(), view.turn(), view.fov(), view.aspect(), on);
	p.aspect = view.aspect();
	p.coc = lens_coc(g_mv, g_live.dof);
	p.zone = sharp_zone(g_mv, g_live.dof);
	logf("moving camera: focus %.3f m%s (game %.3f m, %d characters known), sharp zone %.1f %%, aperture %.1f", p.focus,
		kOn[on], g_live.dof.focus, g_mv.bodyNum, p.zone * 100, 1 / g_live.dof.farSlope);
}

static void note_frame(int frame, float u, float v, ULONGLONG now)
{
	FrameLog &f = g_photo.frames;
	const int slot = f.num++ & 63;
	f.idx[slot] = frame;
	f.uv[slot][0] = u;
	f.uv[slot][1] = v;
	const size_t used = strlen(f.log);
	if (used < sizeof f.log - 12)
		snprintf(f.log + used, sizeof f.log - used, " %d(%d)", f.passes, f.at ? (int)(now - f.at) : 0);
	f.passes = 0;
	f.at = now;
}

static void move_camera(ViewState &state, const GameView &view, int frame, ULONGLONG now)
{
	const LensPoint point = frame < kFrames ? lens_point(g_mv, frame) : LensPoint{};
	const float focus = g_photo.focus, radius = lens_radius(g_mv, g_live.dof, view.fov()) * focus / g_live.dof.focus;
	const float a = point.x * radius, b = point.y * radius;
	const Axes<float> axes = camera_axes<float>(view.turn());
	for (int i = 0; i < 3; ++i)
		view.pos()[i] = state.org[i] + (int)lroundf((axes.right[i] * a + axes.up[i] * b) * kUnitsPerMetre);
	const float k = 1 / (tanf(view.fov() * 0.5f * 0.01745329252f) * focus);
	view.shift()[0] = state.orgShift[0] + a * k / view.aspect();
	view.shift()[1] = state.orgShift[1] + b * k;
	memcpy(state.last, view.pos(), sizeof state.last);
	memcpy(state.lastShift, view.shift(), sizeof state.lastShift);
	note_frame(frame, 0.5f * a * k / view.aspect(), -0.5f * b * k, now);
	if (!g_photo.updates++)
	{
		photo_step(1);
		logf("moving camera: lens radius %.4f m, FOV %.1f, view %p", radius, view.fov(), view.at);
	}
	g_photo.frameAt = now;
}

extern "C" __attribute__((used)) void pb_view_hit(uint8_t *at)
{
	const GameView view{ at };
	int sample = photo_sample(view);
	const bool idle = sample < 0 && !g_photo.frameAt.load(std::memory_order_relaxed);
	const ULONGLONG waited = wait_for_shaders(sample);
	if (sample >= 0) g_photo.seenAt = GetTickCount64();
	if (idle && !active()) return;

	std::lock_guard<std::mutex> lk(g_mvMx);
	const ULONGLONG now = GetTickCount64();
	if (waited) skip_wait(waited, now);
	if (idle)
	{
		store_live_camera(view);
		return;
	}

	ViewState *state = find_view(at);
	if (state)
	{
		restore_view(*state, view);
		sample = photo_sample(view);
	}
	if (sample < 0)
	{
		leave_view(state, now);
		return;
	}

	if (starts_photo(sample, now)) start_photo(g_photo.on && sample == 0 && g_photo.lastSample > 0, now);
	g_photo.lastSample = sample;
	g_photo.updateAt = now;
	if (!g_photo.on)
	{
		if (active()) store_live_camera(view);
		return;
	}

	if (!state) state = find_view(nullptr);
	if (!state) return;
	remember_view(*state, view);
	const bool lost = !active();
	if (lost || !view.valid())
	{
		state->view = nullptr;
		drop_photo();
		logf("moving camera: stopped, %s", lost ? "the game made a blur pass again" : "unexpected camera data");
		return;
	}

	const int frame = light_frame(sample, view);
	memcpy(state->lastJit, view.jitter(), sizeof state->lastJit);
	if (!g_photo.focus) aim_photo(view);
	move_camera(*state, view, frame, now);
}

extern "C"
{
	__attribute__((used)) void *pb_view_tramp = nullptr;
	void pb_view_stub_rdi();
	void pb_view_stub_rbx();
}
asm(R"(
	.text
	.macro view_stub name, view
	.globl \name
\name:
	pushfq
	pushq %rax
	pushq %rcx
	pushq %rdx
	pushq %r8
	pushq %r9
	pushq %r10
	pushq %r11
	pushq %rbx
	movq \view, %rcx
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
	.endm
	view_stub pb_view_stub_rdi, %rdi
	view_stub pb_view_stub_rbx, %rbx
)");
