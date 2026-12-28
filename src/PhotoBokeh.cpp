#include "base/Version.h"
#include "plugin/Worker.h"

struct R4SemVer
{
	uint8_t major;
	uint16_t minor;
	uint32_t patch;
	uint32_t prType;
	uint32_t prNumber;
};
struct R4FileVer
{
	uint16_t major, minor, build, revision;
};
struct R4PluginInfo
{
	R4SemVer sdk;
	const wchar_t *name;
	const wchar_t *author;
	R4SemVer version;
	R4FileVer runtime;
};

extern "C" __declspec(dllexport) void Query(R4PluginInfo *info)
{
	info->sdk = { 0, 5, 0, 0, 0 };
	info->name = kName;
	info->author = L"Photo Mode Bokeh contributors";
	info->version = { PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH, 0, 0 };
	info->runtime = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF };
}

extern "C" __declspec(dllexport) uint32_t Supports() { return 0; }

extern "C" __declspec(dllexport) bool Main(HMODULE self, uint8_t reason, const void *)
{
	if (reason == 0)
	{
		wchar_t path[MAX_PATH];
		GetModuleFileNameW(self, path, MAX_PATH);
		g_dir = path;
		g_dir = g_dir.substr(0, g_dir.find_last_of(L"\\/") + 1);
		std::wstring root = g_dir;
		for (int i = 0; i < 3 && !root.empty(); ++i)
		{
			root.pop_back();
			root = root.substr(0, root.find_last_of(L"\\/") + 1);
		}
		g_cetDir = root + L"bin\\x64\\plugins\\cyber_engine_tweaks\\mods\\PhotoBokeh\\";
		g_log = _wfopen((g_dir + L"PhotoBokeh.log").c_str(), L"w");
		logf("Photo Mode Bokeh %d.%d.%d loading; CET folder %ls", PB_VERSION_MAJOR, PB_VERSION_MINOR, PB_VERSION_PATCH,
			g_cetDir.c_str());

		HMODULE dc = LoadLibraryW(L"d3dcompiler_47.dll");
		g_compile = dc ? reinterpret_cast<PFN_Compile>(GetProcAddress(dc, "D3DCompile")) : nullptr;
		if (!g_compile) logf("d3dcompiler_47.dll not available: bokeh disabled");

		if (MH_Initialize() != MH_OK)
		{
			logf("MinHook init failed");
			return true;
		}
		install_multiview();
		if (g_mvReady) install_d3d12_hooks();
		write_status("waiting");
		g_worker = std::thread(worker);
		if (g_mvReady) cover::start();
	}
	else if (reason == 1)
	{
		g_stop = true;
		SetEvent(g_wake);
		if (g_worker.joinable()) g_worker.join();
		cover::stop();
		write_status("stopped");
		MH_DisableHook(MH_ALL_HOOKS);
		MH_Uninitialize();
		logf("unloaded");
		if (g_log) fclose(g_log);
	}
	return true;
}
