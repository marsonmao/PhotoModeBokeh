#pragma once

#include "../base/Version.h"
#include "../game/Wrapped.h"
#include "../photo/Photo.h"

struct Retired
{
	IUnknown *pso;
	std::chrono::steady_clock::time_point at;
};
static std::deque<Retired> g_retired;

static void write_status(const std::string &state, const std::string &err = "")
{
	if (g_cetDir.empty()) return;
	std::string e;
	for (char c : err.substr(0, 300))
	{
		if (c == '"' || c == '\\') e += '\\';
		if (c == '\n' || c == '\r') c = ' ';
		e += c;
	}
	char text[1024], old[1024];
	const std::wstring path = g_cetDir + L"status.json";
	const size_t n = snprintf(text, sizeof text, "{\"version\":\"%d.%d.%d\",\"state\":\"%s\",\"error\":\"%s\"}\n",
		PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, state.c_str(), e.c_str());
	if (FILE *f = _wfopen(path.c_str(), L"rb"))
	{
		const size_t had = fread(old, 1, sizeof old, f);
		fclose(f);
		if (had == n && !memcmp(old, text, n)) return;
	}
	if (FILE *f = _wfopen(path.c_str(), L"wb"))
	{
		fwrite(text, 1, n, f);
		fclose(f);
	}
}

static int g_shaders = 0;
static const char *state_text(const Settings &s)
{
	if (g_blocked) return "blocked";
	if (g_incompatible) return "unsupported";
	if (!g_enabled) return "off";
	if (!g_gate) return "closed";
	if (!g_mvReady) return "unsupported";
	if (g_shaders < kNumShaders) return "waiting";
	if (!g_complete || (s.movingCamera && !g_photoSet)) return "building";
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		if (GetTickCount64() - g_live.dofAt > 1000 && !g_photo.holds_settings()) return "no_dof";
	}
	return "ready";
}
