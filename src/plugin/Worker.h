#pragma once

#include "../hooks/GameCode.h"
#include "../hooks/Install.h"
#include "../passes/Build.h"
#include "Status.h"

class WatchedFile
{
  public:
	explicit WatchedFile(std::wstring path) : path(std::move(path)) {}

	bool changed()
	{
		now = file_stamp(path);
		return now && now != seen;
	}
	bool young() const { return now && file_young(seen); }
	void accept() { seen = now; }
	uint64_t stamp() const { return seen; }

	const std::wstring path;

  private:
	uint64_t now = 0, seen = 0;
};

class Worker
{
  public:
	void run()
	{
		g_settingsPath = settings.path;
		g_workerOn = true;
		while (!g_stop) WaitForSingleObject(g_wake, step());
		g_workerOn = false;
	}

  private:
	WatchedFile settings{ g_cetDir + L"settings.json" };
	WatchedFile shader{ g_dir + L"PhotoBokeh.hlsl" };
	std::string text, lastText, source;
	int unread = 0, sourceNumber = 0;
	bool sourceChanged = false;

	MvSettings chosen, live;
	bool liveBuilt = false, photoBuilt = false, failed = false;
	uint32_t builtGen = 0;
	std::string photoKey, error;
	ULONGLONG liveBuiltAt = 0;

	enum Read { kSame, kChanged, kBusy };

	DWORD step()
	{
		if (g_photo.holds_settings() && !g_photoWait) return 100;
		const Read read = read_settings();
		if (read == kBusy) return 10;
		const bool changed = read_shader() || read == kChanged;
		publish(changed);
		ID3D12Device *dev = g_compile ? g_device.load() : nullptr;
		if (dev) build(dev);
		write_status(failed ? "error" : state_text(chosen), g_blocked ? g_blocked.load() : error);
		if (dev && g_complete) build_helpers(dev);
		g_noteArgs = meter_wanted() || past_wanted() || g_nearPass.ready || stars_wanted(chosen) || see_wanted();
		if (failed) g_canPhoto = false;
		light_idle();
		stars_idle();
		see_idle();
		free_retired();
		return g_photoWait ? 1 : g_gate ? 15 : 100;
	}

	Read read_settings()
	{
		if (!settings.changed() && !settings.young()) return kSame;
		if (read_settings_file(settings.path, text))
			chosen = lens_settings(parse_settings(text));
		else if (++unread < 100)
			return kBusy;
		else
			logf("settings.json is not readable: the settings stay as they were");
		unread = 0;
		settings.accept();
		g_enabled = chosen.enabled;
		g_gate = chosen.photoMode;
		g_logFrameTime = chosen.logFrameTime;
		g_meter.on = chosen.meter;
		const bool same = text == lastText;
		lastText = text;
		return same ? kSame : kChanged;
	}

	bool read_shader()
	{
		if (!shader.changed()) return false;
		shader.accept();
		read_text_file(shader.path, source);
		liveBuilt = false;
		sourceChanged = true;
		++sourceNumber;
		forget_code();
		return true;
	}

	std::string photo_key() const { return shader_key(photo_settings(chosen)); }
	bool live_outdated() const { return !liveBuilt || chosen.quality != live.quality; }
	bool photo_outdated() const { return !photoBuilt || photoKey != photo_key(); }

	void publish(bool changed)
	{
		g_canPhoto = g_mvReady && chosen.movingCamera && g_enabled && g_gate && !g_incompatible &&
			g_shaders == kNumShaders && !(failed && !changed);
		if (changed)
		{
			if (live_outdated() || photoKey != photo_key()) photo_unset();
			std::lock_guard<std::mutex> lk(g_mvMx);
			g_mv = chosen;
		}
		g_readStamp = settings.stamp();
	}

	void build(ID3D12Device *dev)
	{
		const uint32_t gen = g_rebuildGen.load();
		const bool calm = g_photoWait || GetTickCount64() - liveBuiltAt > 400;
		if (g_gameDraws && !source.empty() && (gen != builtGen || live_outdated()))
		{
			photo_unset();
			g_past.on = photoBuilt = false;
			liveBuiltAt = GetTickCount64();
			if (g_gate) write_status("building");
			build_set(dev, chosen);
			live = chosen;
			liveBuilt = true;
			builtGen = gen;
		}
		else if (liveBuilt && g_complete && g_mvReady && chosen.movingCamera && !g_photo.running() && calm &&
			photo_outdated())
		{
			photo_unset();
			if (g_gate) build_see_through(dev, photo_settings(chosen));
			build_set(dev, photo_settings(chosen));
			photoKey = photo_key();
			photoBuilt = gen == g_rebuildGen.load();
		}
	}

	void build_set(ID3D12Device *dev, const MvSettings &set)
	{
		ShaderBuild job(dev, set, source, sourceChanged);
		failed = !job.run();
		error = job.error;
		if (!failed && (set.photo || !g_mvReady || !set.movingCamera)) sourceChanged = false;
	}

	void build_helpers(ID3D12Device *dev)
	{
		const bool wanted = g_mvReady && g_gate;
		meter_build(dev, g_compile);
		if (liveBuilt && !failed && (g_photoSet || !g_mvReady || !chosen.movingCamera))
			past_build(dev, chosen.hair && wanted, shader_key(live) + std::to_string(sourceNumber),
				[&](int field, Kind kind, std::string &why) {
					return compile_variant(source, live, field, kind, why, false, 0, true);
				});
		near_build(dev, wanted && chosen.movingCamera, g_compile);
		if (stars_wanted(chosen) && !g_stars.broken) stars_build(dev, g_compile);
		if (!wanted || failed) return;
		build_see_through(dev, live);
		if (g_photoSet) build_see_through(dev, photo_settings(chosen));
	}

	void build_see_through(ID3D12Device *dev, const MvSettings &set)
	{
		see_build(dev, set, shader_key(set) + std::to_string(sourceNumber),
			[&](Kind kind, bool vertex, int part, const char *entry) {
				std::string why;
				ID3DBlob *code = compile_variant(source, set, 0, kind, why, vertex, part, false, entry);
				if (!code) logf("see-through: %s", why.c_str());
				return code;
			});
	}
};

static std::thread g_worker;
static void worker() { Worker().run(); }
