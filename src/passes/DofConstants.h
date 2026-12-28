#pragma once

#include "../game/Uploads.h"
#include "../photo/Photo.h"

static bool parse_dof(const float *c, DofInfo &o)
{
	if (!(c[0] > 0 && c[0] < 0.02f && c[1] > 0 && c[1] < 0.02f)) return false;
	if (!(c[4] > 0 && c[5] > 0 && c[6] > 0 && c[7] > 0)) return false;
	const float ratio = c[7] / c[5], slope = fmaxf(1.0f / c[5], c[6]);
	if (!(ratio > 0.999f && ratio < 2.2f) || fabsf(c[4] / slope - 1.0f) > 0.02f) return false;
	if (!(c[8] > 0 && c[8] < 50 && c[9] > 0 && c[9] < 5000 && c[13] > 0.2f && c[13] < 1.001f)) return false;
	o = { 0.5f * (c[5] + c[7]), c[8], c[9], 2.0f * c[1] / c[13], c[6], ratio < 1.1f };
	return true;
}

static bool own_scale(const float *c) { return fabsf(c[9] * c[1] / c[13] / 0.008f - 1) < 0.02f; }
static bool all_ones(const float *c)
{
	for (int i = 4; i < 10; ++i)
		if (c[i] != 1) return false;
	return true;
}

static void set_lens(float *c, float F, float coc, float zone, float shiftX, float shiftY, int frame = -1)
{
	c[4] = shiftX;
	c[5] = F;
	c[6] = coc;
	c[7] = shiftY;
	c[8] = coc;
	c[10] = zone;
	c[11] = -2.0f - frame;
}

constexpr int kDofFloats = 14, kLookAt = 16;
static std::atomic<float> g_pastStill{ 0 }, g_pastRoom{ 0 };

struct LensFrame
{
	bool live = false, photo = false;
	float focus = 0, coc = 0, zone = 0, shift[2] = {};
	int index = -1;
	MvSettings set;
	Camera cam;
};
static LensFrame lens_frame()
{
	LensFrame f;
	f.live = active();
	std::lock_guard<std::mutex> lk(g_mvMx);
	f.set = g_mv;
	f.cam = g_live.cam;
	f.photo = f.live && g_photo.on && g_photo.focus > 0;
	if (!f.photo) return f;
	f.focus = g_photo.focus;
	f.coc = g_photo.coc;
	f.zone = g_photo.zone;
	FrameLog &frames = g_photo.frames;
	if (!frames.num) return f;
	const int slot = frames.drawn(f.set.lag);
	memcpy(f.shift, frames.uv[slot], sizeof f.shift);
	f.index = std::min(frames.idx[slot], kFrames - 1);
	++frames.passes;
	return f;
}

static void write_lens_values(float *block, const float *read, const DofInfo &dof, const LensFrame &f)
{
	float c[kDofFloats], look[LOOK_SIZE];
	memcpy(c, read, sizeof c);
	memcpy(look, f.set.look[photo_shaders_in_use()], sizeof look);
	if (f.photo)
		set_lens(c, f.focus, f.coc, f.zone, f.shift[0], f.shift[1], f.index);
	else
	{
		set_lens(c, live_focus(f.set, dof, f.cam), lens_coc(f.set, dof), sharp_zone(f.set, dof), 0, 0);
		look[LOOK_HELD] = g_pastStill;
		look[LOOK_ROOM] = g_pastRoom;
	}
	memcpy(block + 4, c + 4, 8 * sizeof(float));
	memcpy(block + kLookAt, look, sizeof look);
}

static bool like_dof(const float *c)
{
	return c[0] > 0 && c[0] < 0.02f && c[1] > 0 && c[1] < 0.02f && c[2] == 0 && c[3] == 0 && c[8] > 0 && c[8] < 50 &&
		c[9] > 0 && c[9] < 5000 && c[11] > -1;
}
static void log_constants(const char *what, const float *c)
{
	logf("%s: %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g", what, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7],
		c[8], c[9], c[10], c[11], c[12], c[13]);
}

static bool saw_own_scale()
{
	static std::atomic<ULONGLONG> at{ 0 };
	for (unsigned i = 0; i < recent_buffers(); ++i)
	{
		std::lock_guard<std::mutex> lk(g_upMx);
		const float *block = mapped_constants_locked(i);
		DofInfo dof;
		if (!block || !own_scale(block) || !parse_dof(block, dof)) continue;
		at = GetTickCount64();
		break;
	}
	return at && GetTickCount64() - at < 3000;
}
static bool of_another_pass(const float *c, bool sure)
{
	return all_ones(c) || (!own_scale(c) && (sure || c[2] != 0 || c[3] != 0));
}

struct DofFound
{
	int readable = 0;
	bool ok = false, odd = false;
	DofInfo dof;
	float strange[kDofFloats];
};
static DofFound write_lens(const LensFrame &f)
{
	static std::atomic<int> foreign{ 0 };
	DofFound found;
	const bool sure = saw_own_scale();
	for (unsigned i = 0; i < recent_buffers(); ++i)
	{
		std::lock_guard<std::mutex> lk(g_upMx);
		float *block = mapped_constants_locked(i);
		if (!block) continue;
		++found.readable;
		float c[kDofFloats];
		memcpy(c, block, sizeof c);
		DofInfo dof;
		if (!parse_dof(c, dof))
		{
			if (!found.odd && like_dof(c)) memcpy(found.strange, c, sizeof c);
			found.odd |= like_dof(c);
			continue;
		}
		if (of_another_pass(c, sure))
		{
			if (foreign.fetch_add(1) < 5) log_constants("constants of another pass left alone", c);
			continue;
		}
		if (!found.ok) found.dof = dof;
		found.ok = true;
		if (!f.live) break;
		write_lens_values(block, c, dof, f);
		if (f.photo) g_photo.focusPasses.fetch_add(1, std::memory_order_relaxed);
	}
	return found;
}

static void log_missing(const DofFound &found, bool live)
{
	static std::atomic<ULONGLONG> told{ 0 };
	static std::atomic<int> times{ 0 }, misses{ 0 };
	if (found.odd && GetTickCount64() - told > 1000 && times.fetch_add(1) < 5)
	{
		told = GetTickCount64();
		log_constants("DoF constants not understood", found.strange);
	}
	if ((found.readable && live) || misses.fetch_add(1) >= 3) return;
	std::lock_guard<std::mutex> lk(g_upMx);
	logf("DoF constants not readable (%u recent buffers, %d of them in known memory, %zu mapped buffers)",
		recent_buffers(), found.readable, g_uploads.size());
}

static void read_dof_constants()
{
	if (!g_mvReady) return;
	const LensFrame frame = lens_frame();
	const DofFound found = write_lens(frame);
	if (frame.photo) return;
	if (!found.ok)
	{
		log_missing(found, frame.live);
		return;
	}
	static std::atomic<bool> logged{ false };
	const DofInfo &d = found.dof;
	if (!logged.exchange(true))
		logf("DoF constants: focus %.3f m, max %.3f x %.2f, far slope %.3f", d.focus, d.coc, d.scale, d.farSlope);
	std::lock_guard<std::mutex> lk(g_mvMx);
	g_live.dof = d;
	g_live.dofAt = GetTickCount64();
}
