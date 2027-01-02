#pragma once

#include "../lens/Lens.h"
#include "../game/Targets.h"

static MvSettings photo_settings(MvSettings s)
{
	s.photo = true;
	return s;
}

using PFN_Compile = HRESULT(WINAPI *)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR,
	UINT, UINT, ID3DBlob **, ID3DBlob **);
static PFN_Compile g_compile = nullptr;

static bool photo_cells(const MvSettings &s) { return s.photo && cells_on(s); }
static bool light_on(const MvSettings &s) { return s.hdr && photo_cells(s) && !g_lightBroken.load(); }
static std::string shader_key(const MvSettings &s)
{
	char b[64];
	snprintf(b, sizeof b, "%d %d%d%d", s.quality, (int)photo_cells(s), (int)light_on(s), (int)s.photo);
	return b;
}

constexpr int kSharePart = 5;
static std::mutex g_codeMx;
static std::map<std::string, ID3DBlob *> g_code;
static void clear_code_locked()
{
	for (auto &c : g_code) c.second->Release();
	g_code.clear();
}
static void forget_code()
{
	std::lock_guard<std::mutex> lk(g_codeMx);
	clear_code_locked();
}
static void run_jobs(const std::vector<std::function<void()>> &jobs)
{
	std::atomic<size_t> next{ 0 };
	std::vector<std::thread> th;
	const size_t n = jobs.size() < 6 ? jobs.size() : 6;
	for (size_t i = 0; i < n; ++i)
		th.emplace_back([&] {
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
			for (size_t k; (k = next++) < jobs.size();) jobs[k]();
		});
	for (auto &t : th) t.join();
}
static ID3DBlob *compile_variant(const std::string &src, const MvSettings &st, int field, Kind kind, std::string &err,
	bool vertex = false, int part = 0, bool past = false, const char *own = nullptr)
{
	auto num = [](int v) { return std::to_string(v); };
	const std::string pa = num(part == kSharePart ? 0 : part), f = num(field),
					  sc = num(kind == GATHER || kind == FILL ? st.quality : 128);
	const D3D_SHADER_MACRO macros[] = { { "HISTORY", past ? "1" : "0" }, { "PART", pa.c_str() },
		{ "SHARE", part == kSharePart ? "1" : "0" }, { "POINTS", lens_points(st) == kLens ? "22" : "25" },
		{ "CELLS", photo_cells(st) ? "1" : "0" }, { "LENS_COC", st.photo ? "1" : "0" }, { "FIELD", f.c_str() },
		{ "SEE", own ? "1" : "0" }, { "SAMPLE_COUNT", sc.c_str() }, { nullptr, nullptr } };
	const char *entry = own ? own
		: kind == GATHER    ? "main_gather"
		: kind == FILL      ? "main_fill"
		: kind == PREP      ? "main_prep"
		: vertex            ? "main_composite_vs"
							: "main_composite";
	std::string key = entry;
	for (const auto *m = macros; m->Name; ++m)
	{
		key += m->Definition;
		key += ' ';
	}
	{
		std::lock_guard<std::mutex> lk(g_codeMx);
		auto it = g_code.find(key);
		if (it != g_code.end())
		{
			it->second->AddRef();
			return it->second;
		}
	}
	ID3DBlob *code = nullptr, *errs = nullptr;
	const HRESULT hr = g_compile(src.data(), src.size(), "PhotoBokeh.hlsl", macros, nullptr, entry,
		kind == COMPOSITE ? (vertex ? "vs_5_1" : "ps_5_1") : "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errs);
	if (errs)
	{
		err.assign((const char *)errs->GetBufferPointer(), errs->GetBufferSize());
		errs->Release();
	}
	if (FAILED(hr))
	{
		if (code) code->Release();
		return nullptr;
	}
	std::lock_guard<std::mutex> lk(g_codeMx);
	if (g_code.size() > 200) clear_code_locked();
	if (g_code.emplace(key, code).second) code->AddRef();
	return code;
}
