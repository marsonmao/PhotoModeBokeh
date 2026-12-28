#pragma once

static float g_photoOver = 0; static std::atomic<float> g_nearOver{ 0 }; static std::atomic<ULONGLONG> g_nearAt{ 0 };
static DofInfo g_dofInfo = {};
static ULONGLONG g_dofAt = 0;
extern std::atomic<int> g_focusSet;
static float g_photoCoc = 0;
static float g_photoZone = 0;
static struct { float uv[64][2]; int idx[64], num, passes; ULONGLONG at; char log[700]; } g_frames = {};
static struct { int pos[3]; float q[4], fov, aspect; ULONGLONG at; } g_liveCam = {};
static float g_photoAspect = 0;
static float g_photoFocus = 0;

constexpr ULONGLONG kPhotoGap = 60000;
static std::atomic<ULONGLONG> g_photoAt{ 0 };
static bool photo_running() { const ULONGLONG t = g_photoAt.load(std::memory_order_relaxed); return t && GetTickCount64() - t < kPhotoGap; }

static std::atomic<ULONGLONG> g_photoSeen{ 0 };
static bool photo_frozen() { return photo_running() || GetTickCount64() - g_photoSeen.load(std::memory_order_relaxed) < 1500; }

static HANDLE g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
static std::atomic<bool> g_photoWait{ false }, g_canPhoto{ false }, g_workerOn{ false };
static std::atomic<uint64_t> g_readStamp{ 0 };
static std::wstring g_settingsPath;
static uint64_t file_stamp(const std::wstring &p) { WIN32_FILE_ATTRIBUTE_DATA a; return GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) ? (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime : 0; }
static bool file_young(uint64_t stamp) { FILETIME f; GetSystemTimeAsFileTime(&f); const uint64_t now = (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; return stamp <= now && now - stamp < 400000; }
static std::atomic<ULONGLONG> g_photoGrant{ 0 };
static bool photo_held() { return photo_running() || GetTickCount64() - g_photoGrant.load() < 2000; }
static void photo_unset() { std::lock_guard<std::mutex> lk(g_slotMx); if (!photo_held()) g_photoSet = false; }
static bool photo_set_before()
{
	std::lock_guard<std::mutex> lk(g_slotMx);
	if (!g_canPhoto || g_photoSet || !g_photoWhole) return false;
	g_photoGrant = GetTickCount64(); return g_photoSet = true;
}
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
	const bool before = photo_set_before(); g_photoWait = false;
	if (t > 60) logf("photo: waited %d ms for its shaders%s", (int)t, before ? ", not ready, the set before is used" : g_canPhoto && !g_photoSet ? ", still not ready" : "");
	return t;
}

static std::atomic<bool> g_lightReady{ false };
static std::atomic<bool> g_lightFail{ false };
static std::atomic<int> g_lightFails{ 0 };
static std::atomic<int> g_lightFrames{ 0 };
