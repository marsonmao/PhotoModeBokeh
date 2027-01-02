#pragma once

#include "../lens/Focus.h"
#include "../game/Targets.h"

static bool usable_view(float fov, float aspect) { return fov > 0.5f && fov < 170 && aspect > 0.2f && aspect < 8; }
struct Camera
{
	int pos[3];
	float q[4], fov, aspect;
	ULONGLONG at;

	bool fresh() const { return GetTickCount64() - at < 500 && usable_view(fov, aspect); }
};
static float live_focus(const MvSettings &set, const DofInfo &dof, const Camera &cam)
{
	FocusOn on;
	return cam.fresh() ? photo_focus(set, dof, cam.pos, cam.q, cam.fov, cam.aspect, on) : dof.focus;
}

struct LiveView
{
	DofInfo dof = {};
	ULONGLONG dofAt = 0;
	Camera cam = {};
	std::atomic<float> nearOver{ 0 };
	std::atomic<ULONGLONG> nearAt{ 0 };
};
static LiveView g_live;

constexpr ULONGLONG kPhotoGap = 60000;
struct FrameLog
{
	float uv[64][2];
	int idx[64], num, passes;
	ULONGLONG at;
	char log[700];

	int drawn(int lag) const { return std::max(num - 1 - lag, 0) & 63; }
};
struct Photo
{
	std::atomic<bool> on{ false };
	std::atomic<ULONGLONG> frameAt{ 0 };
	std::atomic<ULONGLONG> seenAt{ 0 };
	std::atomic<ULONGLONG> shadersGivenAt{ 0 };
	ULONGLONG updateAt = 0;
	int updates = 0;
	std::atomic<int> lastSample{ 0 };

	float focus = 0;
	float coc = 0;
	float zone = 0;
	float aspect = 0;
	float nearOver = 0;
	FrameLog frames = {};
	std::atomic<int> focusPasses{ 0 };

	bool lit = false;
	std::atomic<bool> lightFailed{ false };
	std::atomic<int> lightFrames{ 0 };

	bool running() const
	{
		const ULONGLONG t = frameAt.load(std::memory_order_relaxed);
		return t && GetTickCount64() - t < kPhotoGap;
	}
	bool holds_settings() const
	{
		return running() || GetTickCount64() - seenAt.load(std::memory_order_relaxed) < 1500;
	}
	bool holds_shaders() const { return running() || GetTickCount64() - shadersGivenAt.load() < 2000; }
};
static Photo g_photo;
static int photo_frame_locked()
{
	return g_photo.on && g_photo.frames.num ? g_photo.frames.idx[g_photo.frames.drawn(g_mv.lag)] : -1;
}
static int photo_frame()
{
	std::lock_guard<std::mutex> lk(g_mvMx);
	return photo_frame_locked();
}
static bool photo_shaders_in_use()
{
	return g_photo.on && g_photo.running() && g_photoSet.load(std::memory_order_acquire);
}

static std::atomic<bool> g_lightReady{ false };
static std::atomic<int> g_lightFails{ 0 };
