#pragma once

#include "DofConstants.h"

struct Binding
{
	uint32_t type, space, low, high;
	bool operator==(const Binding &) const = default;
};
constexpr Binding kToneMap[] = { { 2, 0, 0, 0 }, { 2, 0, 6, 6 }, { 2, 0, 12, 12 }, { 3, 0, 0, 0 }, { 3, 0, 1, 1 },
	{ 3, 0, 4, 6 }, { 3, 0, 51, 51 } };

static std::vector<Binding> shader_bindings(const D3D12_SHADER_BYTECODE &s)
{
	const uint8_t *p = (const uint8_t *)s.pShaderBytecode;
	const size_t size = p ? s.BytecodeLength : 0;
	std::vector<Binding> out;
	auto word = [&](size_t at) {
		uint32_t v = 0;
		if (at + 4 <= size) memcpy(&v, p + at, 4);
		return v;
	};
	if (size < 32 || memcmp(p, "DXBC", 4)) return out;
	const uint32_t parts = word(28);
	for (uint32_t i = 0; i < parts && 36 + 4ull * i <= size; ++i)
	{
		const size_t part = word(32 + 4ull * i);
		if (part + 12 > size || memcmp(p + part, "PSV0", 4)) continue;
		size_t at = part + 12 + word(part + 8);
		const uint32_t count = word(at), each = word(at + 4);
		at += 8;
		for (uint32_t k = 0; k < count && each >= sizeof(Binding) && at + sizeof(Binding) <= size; ++k, at += each)
		{
			Binding b;
			memcpy(&b, p + at, sizeof b);
			out.push_back(b);
		}
	}
	return out;
}
static bool is_tone_map(const D3D12_SHADER_BYTECODE &s)
{
	const std::vector<Binding> have = shader_bindings(s);
	if (have.size() < std::size(kToneMap)) return false;
	for (const Binding &want : kToneMap)
		if (std::find(have.begin(), have.end(), want) == have.end()) return false;
	return true;
}

static std::atomic<ID3D12PipelineState *> g_toneMaps[64];
static void bloom_see(const D3D12_SHADER_BYTECODE &ps, ID3D12PipelineState *pso)
{
	if (!pso || !is_tone_map(ps)) return;
	for (auto &t : g_toneMaps)
	{
		ID3D12PipelineState *there = nullptr;
		if (t.compare_exchange_strong(there, pso))
		{
			pso->AddRef();
			return;
		}
		if (there == pso) return;
	}
}
static bool bloom_pass(ID3D12PipelineState *pso)
{
	for (auto &t : g_toneMaps)
	{
		ID3D12PipelineState *p = t.load(std::memory_order_relaxed);
		if (!p) return false;
		if (p == pso) return true;
	}
	return false;
}

static void bloom_draw()
{
	float strength;
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		strength = g_mv.bloom;
	}
	if (strength == 1 || !active() || !tl_cbvNum) return;
	static std::atomic<bool> told{ false }, missed{ false };
	const D3D12_GPU_VIRTUAL_ADDRESS va = tl_cbv[(tl_cbvNum - 1) % kRing];
	std::lock_guard<std::mutex> lk(g_upMx);
	auto it = g_uploads.upper_bound(va);
	float c[4] = {};
	float *to = nullptr;
	if (it != g_uploads.begin() && (--it, va - it->first + 256 <= it->second.size))
	{
		to = (float *)(it->second.cpu + (va - it->first));
		memcpy(c, to, sizeof c);
	}
	const bool fits =
		to && c[0] >= 0 && c[0] < 4 && c[1] >= 0 && c[1] < 4 && c[2] >= 0 && c[2] < 4 && c[3] > 0.05f && c[3] < 20;
	if (!fits)
	{
		if (!missed.exchange(true)) logf("bloom: the game's values not found (%g %g %g %g)", c[0], c[1], c[2], c[3]);
		return;
	}
	if (!told.exchange(true)) logf("bloom: x%g on the game's %g %g %g, picture %g", strength, c[0], c[1], c[2], c[3]);
	for (int i = 0; i < 3; ++i) c[i] *= strength;
	memcpy(to, c, 12);
}
