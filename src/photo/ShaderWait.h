#pragma once

#include "../base/Log.h"
#include "Cover.h"
#include "Photo.h"

static std::atomic<bool> g_stop{ false };
static HANDLE g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
static std::atomic<bool> g_photoWait{ false }, g_canPhoto{ false }, g_workerOn{ false };
static std::atomic<uint64_t> g_readStamp{ 0 };
static std::wstring g_settingsPath;
static uint64_t file_time(const FILETIME &t) { return (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime; }
static uint64_t file_stamp(const std::wstring &p)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	return GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) ? file_time(a.ftLastWriteTime) : 0;
}
static bool file_young(uint64_t stamp)
{
	FILETIME f;
	GetSystemTimeAsFileTime(&f);
	const uint64_t now = file_time(f);
	return stamp <= now && now - stamp < 400000;
}
static void photo_unset()
{
	std::lock_guard<std::mutex> lk(g_slotMx);
	if (!g_photo.holds_shaders()) g_photoSet = false;
}
static bool photo_set_before()
{
	std::lock_guard<std::mutex> lk(g_slotMx);
	if (!g_canPhoto || g_photoSet || !g_photoWhole) return false;
	g_photo.shadersGivenAt = GetTickCount64();
	return g_photoSet = true;
}
class GameClock
{
  public:
	ULONGLONG now() const
	{
		const ULONGLONG since = stopped;
		return (since ? since : GetTickCount64()) - skipped;
	}
	void stop() { stopped = GetTickCount64(); }
	void go()
	{
		skipped += GetTickCount64() - stopped;
		stopped = 0;
	}

  private:
	std::atomic<ULONGLONG> stopped{ 0 }, skipped{ 0 };
};
static GameClock g_gameClock;
static ULONGLONG photo_wait()
{
	if (!g_workerOn) return 0;
	const ULONGLONG t0 = GetTickCount64();
	const uint64_t now = file_stamp(g_settingsPath);
	ULONGLONG t = 0;
	auto ready = [&] { return g_readStamp == now && !file_young(now) && (!g_canPhoto || g_photoSet); };
	if (ready()) return 0;
	g_photoWait = true;
	g_gameClock.stop();
	while ((t = GetTickCount64() - t0) < 6000)
	{
		SetEvent(g_wake);
		Sleep(3);
		if (ready()) break;
		if (t > 40 && g_canPhoto) photo_step(1);
	}
	const bool before = photo_set_before();
	g_gameClock.go();
	g_photoWait = false;
	if (t > 60)
		logf("photo: waited %d ms for its shaders%s", (int)t,
			before                          ? ", not ready, the set before is used"
				: g_canPhoto && !g_photoSet ? ", still not ready"
											: "");
	return t;
}
