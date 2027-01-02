#pragma once

#include "../passes/Bloom.h"
#include "../passes/Light.h"
#include "../passes/Meter.h"
#include "../passes/Near.h"
#include "../passes/Starburst.h"

struct BoundPass
{
	OnList list;
	int target = -1;
	ID3D12PipelineState *orig = nullptr, *twin = nullptr;
	bool exposure = false, bloom = false, light = false;

	bool is(Kind kind) const { return target >= 0 && kTargets[target].kind == kind; }
};
static thread_local BoundPass tl_bound;

static int target_of(ID3D12PipelineState *pso)
{
	for (int t = 0; pso && t < kNumTargets; ++t)
		if (g_slots[t].orig.load(std::memory_order_relaxed) == pso) return t;
	return -1;
}
static const BoundPass &bound_on(ID3D12GraphicsCommandList *cl)
{
	static const BoundPass none;
	return tl_bound.list.holds(cl) ? tl_bound : none;
}
static BoundPass bound_pass(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso)
{
	BoundPass b;
	b.list = cl;
	b.orig = pso;
	b.target = target_of(pso);
	b.exposure = pso && pso == g_meter.orig.load(std::memory_order_relaxed);
	b.bloom = pso && bloom_pass(pso);
	return b;
}
static void choose_twin(BoundPass &b)
{
	if (b.target < 0 || !active()) return;
	const Slot &slot = g_slots[b.target];
	b.twin = slot.twin[photo_shaders_in_use()].load(std::memory_order_acquire);
	b.light = b.twin && b.is(COMPOSITE) && b.twin == slot.twin[1].load(std::memory_order_relaxed) &&
		g_light.shader.cs.load(std::memory_order_acquire);
}

static std::atomic<bool> g_gameDraws{ false };
static void STDMETHODCALLTYPE h_SetPSO(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *pso)
{
	if (!g_gameDraws.load(std::memory_order_relaxed) && !g_gameDraws.exchange(true))
		logf("the game draws: its shaders are ready, building ours");
	BoundPass &b = tl_bound = bound_pass(cl, pso);
	if (b.is(PREP)) past_frame();
	if (b.target >= 0) read_dof_constants();
	choose_twin(b);
	o_SetPSO(cl, b.twin ? b.twin : pso);
}

static bool draw_light(ID3D12GraphicsCommandList *cl, const BoundPass &b, const DrawCall &draw)
{
	const Slot &slot = g_slots[b.target];
	ID3D12PipelineState *part[4];
	for (int i = 0; i < 4; ++i)
		if (!(part[i] = slot.part[i].load(std::memory_order_acquire))) return false;
	return light_draw(cl, part, b.twin, slot.g.RTVFormats[0], draw);
}
static void STDMETHODCALLTYPE h_Draw(ID3D12GraphicsCommandList *cl, UINT vc, UINT ic, UINT sv, UINT si)
{
	const BoundPass &b = bound_on(cl);
	if (b.bloom) bloom_draw();
	if (b.twin && b.is(COMPOSITE) && meter_wanted()) meter_draw(cl, b.target, b.twin, vc, ic, sv, si);
	if (!b.light || !draw_light(cl, b, { vc, ic, sv, si })) o_Draw(cl, vc, ic, sv, si);
	if (b.twin && b.is(COMPOSITE)) stars_draw(cl, b.twin, g_slots[b.target].g.RTVFormats[0]);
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

static void log_new_size(int target, UINT x, UINT y)
{
	static std::atomic<unsigned> last[kNumTargets];
	const unsigned key = (x << 16) | (y & 0xffff);
	if (last[target].exchange(key, std::memory_order_relaxed) == key) return;
	logf("dispatch %s: %ux%u groups (= %ux%u px at 16x16)%s", kTargets[target].label, x, y, x * 16, y * 16,
		active() ? "" : " [vanilla]");
}
static void STDMETHODCALLTYPE h_Dispatch(ID3D12GraphicsCommandList *cl, UINT x, UINT y, UINT z)
{
	const BoundPass &b = bound_on(cl);
	if (b.exposure && meter_dispatch(cl, x, y, z)) return;
	if (b.target >= 0)
	{
		read_dof_constants();
		log_new_size(b.target, x, y);
	}
	if (b.is(PREP))
	{
		if (g_logFrameTime.load(std::memory_order_relaxed)) frame_time_tick();
		if (z == 1) near_prep(cl, b.orig, b.twin, x, y);
		if (past_prep(cl, b.orig, b.twin, x, y, z)) return;
	}
	if (b.is(FILL) && kTargets[b.target].field && past_fill(cl, b.orig, b.twin, x, y, z)) return;
	o_Dispatch(cl, x, y, z);
}
