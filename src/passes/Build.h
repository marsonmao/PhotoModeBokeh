#pragma once

#include "../base/Log.h"
#include "../game/Targets.h"
#include "../photo/ShaderWait.h"
#include "Buffers.h"
#include "Light.h"
#include "Shaders.h"

class ShaderBuild
{
  public:
	ShaderBuild(ID3D12Device *dev, const MvSettings &set, const std::string &source, bool sourceChanged)
		: dev(dev), set(set), source(source), sourceChanged(sourceChanged), photo(set.photo),
		  light(set.photo && light_on(set) && light_build(dev, g_compile))
	{}

	bool run()
	{
		const auto start = std::chrono::steady_clock::now();
		compile_code();
		if (!failed)
		{
			create_twins();
			put_in_place();
		}
		count_ready();
		release_code();
		const auto took = std::chrono::steady_clock::now() - start;
		if (failed)
			logf("build failed: %s", error.c_str());
		else
			logf("%s: built %d twins in %.0f ms (quality %d) complete %d", photo ? "photo" : "live", placed,
				std::chrono::duration<double, std::milli>(took).count(), set.quality, (int)ready().load());
		if (failed && error.empty()) error = "pipeline";
		return !failed;
	}

	std::string error;

  private:
	struct Code
	{
		ID3DBlob *main = nullptr, *vertex = nullptr, *part[4] = {};
	};
	struct Twin
	{
		ID3D12PipelineState *orig = nullptr;
		int code = 0;
		ID3D12PipelineState *made = nullptr, *part[4] = {};
		HRESULT result = S_OK;
	};

	ID3D12Device *dev;
	const MvSettings &set;
	const std::string &source;
	const bool sourceChanged;
	const int photo;
	const bool light;
	const std::string key = shader_key(set);
	Code codes[kNumTargets];
	Twin twins[kNumTargets];
	std::mutex errorMx;
	bool failed = false;
	int placed = 0;

	std::atomic<bool> &ready() const { return photo ? g_photoSet : g_complete; }

	bool up_to_date(int target) const
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		return !sourceChanged && g_slots[target].twin[photo].load() && g_slots[target].builtKey[photo] == key;
	}

	void compile(int target, ID3DBlob *&to, bool vertex, int part)
	{
		std::string why;
		to = compile_variant(source, set, kTargets[target].field, kTargets[target].kind, why, vertex, part);
		if (to) return;
		std::lock_guard<std::mutex> lk(errorMx);
		error = why;
		failed = true;
	}

	void compile_code()
	{
		std::vector<std::function<void()>> jobs;
		std::map<std::string, int> known;
		auto add = [&](int target, ID3DBlob *&to, bool vertex, int part) {
			jobs.push_back([this, target, &to, vertex, part] { compile(target, to, vertex, part); });
		};
		for (int t = 0; t < kNumTargets; ++t)
		{
			ID3D12PipelineState *orig = g_slots[t].orig.load();
			if (!orig || up_to_date(t)) continue;
			const auto [entry, added] = known.emplace(kTargets[t].hashPrefix, t);
			twins[t].orig = orig;
			twins[t].code = entry->second;
			if (!added) continue;
			add(t, codes[t].main, false, 0);
			if (kTargets[t].kind != COMPOSITE) continue;
			add(t, codes[t].vertex, true, 0);
			if (light)
				for (int i = 0; i < 4; ++i) add(t, codes[t].part[i], false, i + 1);
		}
		run_jobs(jobs);
	}

	static D3D12_SHADER_BYTECODE bytes(ID3DBlob *code) { return { code->GetBufferPointer(), code->GetBufferSize() }; }
	HRESULT create_graphics(int target, ID3DBlob *pixel, ID3D12PipelineState *&to) const
	{
		D3D12_GRAPHICS_PIPELINE_STATE_DESC d;
		{
			std::lock_guard<std::mutex> lk(g_slotMx);
			d = g_slots[target].g;
			d.pRootSignature = g_slots[target].rootSig;
		}
		d.VS = bytes(codes[twins[target].code].vertex);
		d.PS = bytes(pixel);
		return dev->CreateGraphicsPipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&to);
	}
	HRESULT create_compute(int target, ID3DBlob *code, ID3D12PipelineState *&to) const
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		{
			std::lock_guard<std::mutex> lk(g_slotMx);
			d.pRootSignature = g_slots[target].rootSig;
			d.NodeMask = g_slots[target].nodeMask;
		}
		d.CS = bytes(code);
		return dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&to);
	}
	void create_part(int target, int part)
	{
		ID3D12PipelineState *&to = twins[target].part[part];
		const HRESULT hr = create_graphics(target, codes[twins[target].code].part[part], to);
		if (SUCCEEDED(hr)) return;
		to = nullptr;
		logf("light: pipeline %d failed: %08lx", part, (unsigned long)hr);
	}

	void create_twins()
	{
		std::vector<std::function<void()>> jobs;
		for (int t = 0; t < kNumTargets; ++t)
		{
			if (!twins[t].orig) continue;
			const bool graphics = kTargets[t].kind == COMPOSITE;
			jobs.push_back([this, t, graphics] {
				Twin &twin = twins[t];
				ID3DBlob *code = codes[twin.code].main;
				twin.result = graphics ? create_graphics(t, code, twin.made) : create_compute(t, code, twin.made);
			});
			if (graphics && light)
				for (int i = 0; i < 4; ++i) jobs.push_back([this, t, i] { create_part(t, i); });
		}
		run_jobs(jobs);
	}

	static void swap_in(std::atomic<ID3D12PipelineState *> &at, ID3D12PipelineState *made)
	{
		retire(at.exchange(made, std::memory_order_acq_rel));
	}
	void drop(Twin &twin)
	{
		if (twin.made) twin.made->Release();
		for (auto *p : twin.part)
			if (p) p->Release();
	}

	void put_in_place()
	{
		std::unique_lock<std::mutex> lk(g_slotMx);
		while (g_photo.holds_shaders() && !g_stop)
		{
			lk.unlock();
			Sleep(20);
			lk.lock();
		}
		if (photo) g_photoWhole = false;
		for (int t = 0; t < kNumTargets; ++t)
		{
			Slot &slot = g_slots[t];
			Twin &twin = twins[t];
			if (!twin.orig) continue;
			if (slot.orig.load() != twin.orig)
			{
				drop(twin);
				continue;
			}
			if (photo && slot.graphics)
				for (int i = 0; i < 4; ++i) swap_in(slot.part[i], twin.part[i]);
			if (FAILED(twin.result) || !twin.made)
			{
				logf("twin for %s failed: %08lx", kTargets[t].label, (unsigned long)twin.result);
				failed = true;
				continue;
			}
			swap_in(slot.twin[photo], twin.made);
			slot.builtKey[photo] = key;
			++placed;
		}
	}

	static bool seen_before(int target)
	{
		for (int t = 0; t < target; ++t)
			if (g_slots[t].orig.load() && !strcmp(kTargets[t].hashPrefix, kTargets[target].hashPrefix)) return true;
		return false;
	}
	static bool has_all_parts()
	{
		for (int t = 0; t < kNumTargets; ++t)
			if (kTargets[t].kind == COMPOSITE && g_slots[t].orig.load())
				for (auto &p : g_slots[t].part)
					if (!p.load()) return false;
		return true;
	}

	void count_ready()
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		int found = 0;
		bool all = !failed && !g_incompatible.load();
		for (int t = 0; t < kNumTargets; ++t)
		{
			const Slot &slot = g_slots[t];
			if (!slot.orig.load()) continue;
			if (!slot.twin[photo].load() || slot.builtKey[photo].empty()) all = false;
			if (!seen_before(t)) ++found;
		}
		if (photo)
		{
			const bool parts = light && has_all_parts();
			g_lightReady = parts && all;
			if (light && all && !parts) g_lightBroken = true;
		}
		ready() = all && found == kNumShaders;
		if (photo) g_photoWhole = g_photoSet.load();
		g_shaders = found;
	}

	void release_code()
	{
		for (Code &code : codes)
			for (ID3DBlob *b : { code.main, code.vertex, code.part[0], code.part[1], code.part[2], code.part[3] })
				if (b) b->Release();
	}
};
