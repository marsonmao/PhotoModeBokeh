#pragma once

#include "../hooks/GameCode.h"
#include "../hooks/Install.h"
#include "../passes/Shaders.h"
#include "Status.h"

static std::atomic<bool> g_stop{ false };
static std::thread g_worker;

static void worker()
{
	const std::wstring settingsPath = g_cetDir + L"settings.json";
	g_settingsPath = settingsPath;
	const std::wstring shaderPath = g_dir + L"PhotoBokeh.hlsl";
	FILETIME lastSettings = {}, lastShader = {};
	MvSettings cur, built;
	bool haveBuilt = false;
	uint32_t builtGen = 0, pastGen = 0;
	int unread = 0;
	std::string src, text, lastText;
	bool srcChanged = false;

	bool photoBuilt = false, failed = false;
	std::string photoKey, buildErr;
	g_workerOn = true;
	auto lastLiveBuild = std::chrono::steady_clock::now();
	auto photo_key = [](const MvSettings &c) { return shader_key(photo_settings(c)); };

	auto build = [&](ID3D12Device *dev, const MvSettings &cur) {
		const int v = cur.photo;
		const auto t0 = std::chrono::steady_clock::now();
		std::string err;
		int found = 0;
		bool fail = false;
		ID3DBlob *blobs[kNumTargets] = {}, *vsBlobs[kNumTargets] = {};
		std::string keys[kNumTargets];
		ID3DBlob *parts[4] = {};
		const bool light = v && light_on(cur) && light_build(dev, g_compile);
		ID3D12PipelineState *origs[kNumTargets] = {};
		ID3D12PipelineState *made[kNumTargets] = {}, *madePart[kNumTargets][4] = {};
		HRESULT hrs[kNumTargets] = {};
		std::vector<std::function<void()>> jobs;
		std::mutex errMx;
		std::map<std::string, int> first;
		auto compile = [&](ID3DBlob **to, int t, bool vertex, int part) {
			jobs.push_back([&, to, t, vertex, part] {
				std::string e;
				*to = compile_variant(src, cur, kTargets[t].field, kTargets[t].kind, e, vertex, part);
				if (!*to)
				{
					std::lock_guard<std::mutex> lk(errMx);
					err = e;
					fail = true;
				}
			});
		};
		for (int t = 0; t < kNumTargets; ++t)
		{
			origs[t] = g_slots[t].orig.load();
			if (!origs[t]) continue;
			keys[t] = shader_key(cur);
			{
				std::lock_guard<std::mutex> lk(g_slotMx);
				if (!srcChanged && g_slots[t].twin[v].load() && g_slots[t].builtKey[v] == keys[t])
				{
					origs[t] = nullptr;
					continue;
				}
			}
			if (!first.emplace(kTargets[t].hashPrefix, t).second) continue;
			compile(&blobs[t], t, false, 0);
			if (kTargets[t].kind == COMPOSITE)
			{
				compile(&vsBlobs[t], t, true, 0);
				if (light)
					for (int i = 0; i < 4; ++i) compile(&parts[i], t, false, i + 1);
			}
		}
		run_jobs(jobs);
		jobs.clear();
		if (!fail)
		{
			for (int t = 0; t < kNumTargets; ++t)
			{
				if (!origs[t]) continue;
				const int c = first[kTargets[t].hashPrefix];
				if (kTargets[t].kind == COMPOSITE)
				{
					auto graphics = [&, t, c](ID3DBlob *ps, ID3D12PipelineState **to) {
						D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
						{
							std::lock_guard<std::mutex> lk(g_slotMx);
							d = g_slots[t].g;
							d.pRootSignature = g_slots[t].rootSig;
						}
						d.VS = { vsBlobs[c]->GetBufferPointer(), vsBlobs[c]->GetBufferSize() };
						d.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
						return dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)to);
					};
					jobs.push_back([&, graphics, t, c] { hrs[t] = graphics(blobs[c], &made[t]); });
					if (light)
						for (int i = 0; i < 4; ++i)
							jobs.push_back([&, graphics, t, i] {
								const HRESULT h = graphics(parts[i], &madePart[t][i]);
								if (FAILED(h))
								{
									madePart[t][i] = nullptr;
									logf("light: pipeline %d failed: %08lx", i, (unsigned long)h);
								}
							});
				}
				else
					jobs.push_back([&, t] {
						D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
						{
							std::lock_guard<std::mutex> lk(g_slotMx);
							d.pRootSignature = g_slots[t].rootSig;
							d.NodeMask = g_slots[t].nodeMask;
						}
						d.CS = { blobs[t]->GetBufferPointer(), blobs[t]->GetBufferSize() };
						hrs[t] = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&made[t]);
					});
			}
			run_jobs(jobs);
			std::unique_lock<std::mutex> lk(g_slotMx);
			while (g_photo.holds_shaders() && !g_stop)
			{
				lk.unlock();
				Sleep(20);
				lk.lock();
			}
			if (v) g_photoWhole = false;
			const auto now = std::chrono::steady_clock::now();
			auto put = [&](std::atomic<ID3D12PipelineState *> &at, ID3D12PipelineState *p) {
				if (ID3D12PipelineState *old = at.exchange(p, std::memory_order_acq_rel))
					g_retired.push_back({ old, now });
			};
			for (int t = 0; t < kNumTargets; ++t)
			{
				Slot &s = g_slots[t];
				if (!origs[t]) continue;
				if (s.orig.load() != origs[t])
				{
					if (made[t]) made[t]->Release();
					for (auto *p : madePart[t])
						if (p) p->Release();
					continue;
				}
				if (v && s.graphics)
					for (int i = 0; i < 4; ++i) put(s.part[i], madePart[t][i]);
				if (FAILED(hrs[t]) || !made[t])
				{
					logf("twin for %s failed: %08lx", kTargets[t].label, (unsigned long)hrs[t]);
					fail = true;
					continue;
				}
				put(s.twin[v], made[t]);
				s.builtKey[v] = keys[t];
				++found;
			}
		}
		int shaders = 0;
		{
			std::lock_guard<std::mutex> lk(g_slotMx);
			bool all = !fail && !g_incompatible.load();
			for (int t = 0; t < kNumTargets; ++t)
			{
				const Slot &s = g_slots[t];
				if (s.orig.load() && (!s.twin[v].load() || s.builtKey[v].empty())) all = false;
				bool first = s.orig.load() != nullptr;
				for (int u = 0; u < t; ++u)
					if (first && g_slots[u].orig.load() && !strcmp(kTargets[u].hashPrefix, kTargets[t].hashPrefix))
						first = false;
				if (first) ++shaders;
			}
			if (v)
			{
				bool parts4 = light;
				for (int t = 0; t < kNumTargets; ++t)
					if (kTargets[t].kind == COMPOSITE && g_slots[t].orig.load())
						for (auto &p : g_slots[t].part) parts4 &= p.load() != nullptr;
				g_lightReady = parts4 && all;
				if (light && all && !parts4) g_lightBroken = true;
			}
			(v ? g_photoSet : g_complete) = all && shaders == kNumShaders;
			if (v) g_photoWhole = g_photoSet.load();
		}
		g_shaders = shaders;
		if (!fail && (v || !g_mvReady || !cur.movingCamera)) srcChanged = false;
		for (auto *b : blobs)
			if (b) b->Release();
		for (auto *b : vsBlobs)
			if (b) b->Release();
		for (auto *b : parts)
			if (b) b->Release();
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		failed = fail;
		buildErr = fail ? err.empty() ? "pipeline" : err : "";
		if (fail)
			logf("build failed: %s", err.c_str());
		else
			logf("%s: built %d twins in %.0f ms (quality %d) complete %d", v ? "photo" : "live", found, ms, cur.quality,
				(int)(v ? g_photoSet : g_complete).load());
	};

	while (!g_stop.load())
	{
		if (g_photo.holds_settings() && !g_photoWait)
		{
			WaitForSingleObject(g_wake, 100);
			continue;
		}
		bool changed = false;
		WIN32_FILE_ATTRIBUTE_DATA fa;
		if (GetFileAttributesExW(settingsPath.c_str(), GetFileExInfoStandard, &fa) &&
			(CompareFileTime(&fa.ftLastWriteTime, &lastSettings) != 0 || file_young(g_readStamp)))
		{
			if (read_settings_file(settingsPath, text))
				cur = lens_settings(parse_settings(text));
			else if (++unread < 100)
			{
				WaitForSingleObject(g_wake, 10);
				continue;
			}
			if (unread >= 100) logf("settings.json is not readable: the settings stay as they were");
			unread = 0;
			lastSettings = fa.ftLastWriteTime;
			g_enabled = cur.enabled;
			g_gate = cur.photoMode;
			g_logFrameTime = cur.logFrameTime;
			g_meter.on = cur.meter;
			changed = text != lastText;
			lastText = text;
		}
		if (GetFileAttributesExW(shaderPath.c_str(), GetFileExInfoStandard, &fa) &&
			CompareFileTime(&fa.ftLastWriteTime, &lastShader) != 0)
		{
			lastShader = fa.ftLastWriteTime;
			FILE *f = _wfopen(shaderPath.c_str(), L"rb");
			if (f)
			{
				src.clear();
				char b[8192];
				size_t n;
				while ((n = fread(b, 1, sizeof b, f)) > 0) src.append(b, n);
				fclose(f);
			}
			haveBuilt = false;
			++pastGen;
			srcChanged = true;
			changed = true;
			std::lock_guard<std::mutex> lk(g_codeMx);
			for (auto &c : g_code) c.second->Release();
			g_code.clear();
		}

		g_canPhoto = g_mvReady && cur.movingCamera && g_enabled && g_gate && !g_incompatible &&
			g_shaders == kNumShaders && !(failed && !changed);
		if (changed && (!haveBuilt || cur.quality != built.quality || photoKey != photo_key(cur))) photo_unset();
		g_readStamp = (uint64_t)lastSettings.dwHighDateTime << 32 | lastSettings.dwLowDateTime;
		const uint32_t gen = g_rebuildGen.load();
		ID3D12Device *dev = g_device.load();
		if (changed)
		{
			std::lock_guard<std::mutex> lk(g_mvMx);
			g_mv = cur;
		}
		if (dev && g_gameDraws && !src.empty() && g_compile &&
			(gen != builtGen || !haveBuilt || cur.quality != built.quality))
		{
			photo_unset();
			g_past.on = photoBuilt = false;
			lastLiveBuild = std::chrono::steady_clock::now();
			if (g_gate) write_status("building");
			build(dev, cur);
			built = cur;
			haveBuilt = true;
			builtGen = gen;
		}
		else if (dev && haveBuilt && g_complete && g_mvReady && cur.movingCamera && !g_photo.running() &&
			(!photoBuilt || photoKey != photo_key(cur)) &&
			(g_photoWait || std::chrono::steady_clock::now() - lastLiveBuild > std::chrono::milliseconds(400)))
		{
			photo_unset();
			build(dev, photo_settings(cur));
			photoBuilt = true;
			photoKey = photo_key(cur);
			if (gen != g_rebuildGen.load()) photoBuilt = false;
		}
		write_status(failed ? "error" : state_text(cur), g_blocked ? g_blocked.load() : buildErr);

		const auto now = std::chrono::steady_clock::now();
		light_idle();
		free_retired();
		if (dev && g_compile && g_complete) meter_build(dev, g_compile);
		if (dev && g_compile && g_complete && haveBuilt && !failed && (g_photoSet || !g_mvReady || !cur.movingCamera))
			past_build(
				dev, cur.hair && g_mvReady && g_gate, shader_key(built) + std::to_string(pastGen),
				[&](int field, Kind kind, std::string &e) {
					return compile_variant(src, built, field, kind, e, false, 0, true);
				},
				[&](IUnknown *o) {
					if (o) g_retired.push_back({ o, now });
				});
		if (dev && g_compile && g_complete) near_build(dev, g_mvReady && g_gate && cur.movingCamera, g_compile);
		g_noteArgs = meter_wanted() || past_wanted() || g_nearPass.ready;
		if (failed) g_canPhoto = false;
		while (!g_retired.empty() && now - g_retired.front().at > std::chrono::seconds(5))
		{
			g_retired.front().pso->Release();
			g_retired.pop_front();
		}
		WaitForSingleObject(g_wake, g_photoWait ? 1 : g_gate ? 15 : 100);
	}
	g_workerOn = false;
}
