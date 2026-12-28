#pragma once

#include "../passes/Bloom.h"
#include "../passes/Light.h"
#include "../passes/Meter.h"
#include "../passes/Near.h"

static thread_local int tl_target = -1;
static std::atomic<unsigned> g_lastGrid[kNumTargets];

static thread_local int tl_meter = -1;
static thread_local ID3D12PipelineState *tl_meterPso = nullptr;
static thread_local bool tl_expo = false, tl_bloom = false;
static thread_local int tl_light = -1;
static thread_local ID3D12PipelineState *tl_lightPso = nullptr;
static thread_local ID3D12PipelineState *tl_orig = nullptr, *tl_twin = nullptr;

static void STDMETHODCALLTYPE h_Draw(ID3D12GraphicsCommandList *cl, UINT vc, UINT ic, UINT sv, UINT si)
{
	if (tl_bloom) bloom_draw();
	if (tl_meter >= 0 && meter_wanted()) meter_draw(cl, tl_meter, tl_meterPso, vc, ic, sv, si);
	if (tl_light >= 0)
	{
		const Slot &s = g_slots[tl_light];
		ID3D12PipelineState *p[4];
		bool all = true;
		for (int i = 0; i < 4; ++i) all &= (p[i] = s.part[i].load(std::memory_order_acquire)) != nullptr;
		if (all && light_draw(cl, p, tl_lightPso, s.g.RTVFormats[0], o_SetPSO, vc, ic, sv, si)) return;
	}
	o_Draw(cl, vc, ic, sv, si);
}

static std::atomic<bool> g_gameDraws{ false };
static void STDMETHODCALLTYPE h_SetPSO(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso)
{
	if (!g_gameDraws.load(std::memory_order_relaxed) && !g_gameDraws.exchange(true))
		logf("the game draws: its shaders are ready, building ours");
	tl_target = -1;
	tl_light = -1;
	tl_meter = -1;
	tl_orig = pso;
	tl_twin = nullptr;
	tl_expo = pso && pso == g_meter.orig.load(std::memory_order_relaxed);
	tl_bloom = pso && bloom_pass(pso);
	if (pso)
		for (int t = 0; t < kNumTargets; ++t)
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso)
			{
				tl_target = t;
				break;
			}
	if (tl_target >= 0 && kTargets[tl_target].kind == PREP) past_frame();
	if (tl_target >= 0) read_dof_constants();
	if (pso && active())
	{
		for (int t = 0; t < kNumTargets; ++t)
		{
			if (g_slots[t].orig.load(std::memory_order_relaxed) == pso)
			{
				ID3D12PipelineState *tw = g_slots[t].twin[photo_shaders_in_use()].load(std::memory_order_acquire);
				if (tw && kTargets[t].kind == COMPOSITE && tw == g_slots[t].twin[1].load(std::memory_order_relaxed) &&
					g_light.cs.load(std::memory_order_acquire))
				{
					tl_light = t;
					tl_lightPso = tw;
				}
				if (tw && kTargets[t].kind == COMPOSITE)
				{
					tl_meter = t;
					tl_meterPso = tw;
				}
				if (tw) pso = tl_twin = tw;
				break;
			}
		}
	}
	o_SetPSO(cl, pso);
}

static std::atomic<bool> g_logFrameTime{ false };
static void frame_time_tick()
{
	static std::atomic<unsigned> n{ 0 };
	static std::atomic<long long> t0{ 0 };
	LARGE_INTEGER now, f;
	QueryPerformanceCounter(&now);
	QueryPerformanceFrequency(&f);
	const unsigned k = n.fetch_add(1) + 1;
	if (k == 1)
		t0.store(now.QuadPart);
	else if (k == 101)
	{
		logf("frame time: %.3f ms (100 frames)",
			1000.0 * (double)(now.QuadPart - t0.load()) / (double)f.QuadPart / 100.0);
		n.store(0);
	}
}

static void STDMETHODCALLTYPE h_Dispatch(ID3D12GraphicsCommandList *cl, UINT x, UINT y, UINT z)
{
	if (tl_expo && meter_dispatch(cl, x, y, z)) return;
	const int t = tl_target;
	if (t >= 0)
	{
		read_dof_constants();
		if (kTargets[t].kind == PREP && g_logFrameTime.load(std::memory_order_relaxed)) frame_time_tick();
		const unsigned key = (x << 16) | (y & 0xffff);
		if (g_lastGrid[t].exchange(key, std::memory_order_relaxed) != key)
			logf("dispatch %s: %ux%u groups (= %ux%u px at 16x16)%s", kTargets[t].label, x, y, x * 16, y * 16,
				active() ? "" : " [vanilla]");
		if (kTargets[t].kind == PREP && z == 1) near_prep(cl, tl_orig, tl_twin, x, y);
		if (kTargets[t].kind == PREP && past_prep(cl, tl_orig, tl_twin, x, y, z)) return;
		if (kTargets[t].kind == FILL && kTargets[t].field && past_fill(cl, tl_orig, tl_twin, x, y, z)) return;
	}
	o_Dispatch(cl, x, y, z);
}
