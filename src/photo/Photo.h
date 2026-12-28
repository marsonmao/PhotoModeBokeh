#pragma once

#include "../lens/Look.h"
#include "../game/Targets.h"

struct Camera
{
	int pos[3];
	float q[4], fov, aspect;
	ULONGLONG at;
};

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
};
struct Photo
{
	std::atomic<bool> on{ false };
	std::atomic<ULONGLONG> frameAt{ 0 };
	std::atomic<ULONGLONG> seenAt{ 0 };
	std::atomic<ULONGLONG> shadersGivenAt{ 0 };
	ULONGLONG updateAt = 0;
	int updates = 0;
	int lastSample = 0;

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
static bool photo_shaders_in_use()
{
	return g_photo.on && g_photo.running() && g_photoSet.load(std::memory_order_acquire);
}

static std::atomic<bool> g_lightReady{ false };
static std::atomic<int> g_lightFails{ 0 };
