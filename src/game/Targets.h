#pragma once

#include "Games.h"

static std::atomic<bool> g_photoSet{ false }, g_photoWhole{ false };
enum Kind { GATHER = 0, FILL = 1, PREP = 2, COMPOSITE = 3 };
constexpr int kNumTargets = 9;
constexpr int kNumShaders = 6;
struct Target
{
	Shader shader;
	int field;
	Kind kind;
	const char *label;
	const char *hash() const { return g_game->shader[shader]; }
};
static const Target kTargets[kNumTargets] = {
	{ FAR_BLUR, 1, GATHER, "far blur (h)" },
	{ NEAR_BLUR, 0, GATHER, "near blur (h)" },
	{ FAR_COMBINE, 1, FILL, "far combine (v)" },
	{ NEAR_COMBINE, 0, FILL, "near combine (v)" },
	{ FIRST_PASS, 0, PREP, "downsample + CoC" },
	{ LAST_PASS, 0, COMPOSITE, "composite A" },
	{ LAST_PASS, 0, COMPOSITE, "composite B" },
	{ LAST_PASS, 0, COMPOSITE, "composite C" },
	{ LAST_PASS, 0, COMPOSITE, "composite D" },
};

struct Slot
{
	std::atomic<ID3D12PipelineState *> orig{ nullptr };
	std::atomic<ID3D12PipelineState *> twin[2]{};
	ID3D12RootSignature *rootSig = nullptr;
	UINT nodeMask = 0;
	bool graphics = false;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g = {};
	std::vector<D3D12_INPUT_ELEMENT_DESC> il;
	std::vector<std::string> ilNames;
	std::atomic<ID3D12PipelineState *> part[4]{};
	std::string builtKey[2];
};
static Slot g_slots[kNumTargets];
static std::mutex g_slotMx;
struct PrepPass
{
	ID3D12PipelineState *orig = nullptr;
	ID3D12RootSignature *game = nullptr;
	UINT node = 0;
};
static PrepPass prep_pass()
{
	std::lock_guard<std::mutex> lk(g_slotMx);
	for (int t = 0; t < kNumTargets; ++t)
		if (kTargets[t].kind == PREP) return { g_slots[t].orig, g_slots[t].rootSig, g_slots[t].nodeMask };
	return {};
}
static std::atomic<ID3D12Device *> g_device{ nullptr };
static std::atomic<bool> g_enabled{ true };
static std::atomic<bool> g_gate{ true };
static std::atomic<bool> g_complete{ false };
static std::atomic<bool> g_incompatible{ false };
static std::atomic<bool> g_mvReady{ false };
static bool active()
{
	return g_mvReady.load(std::memory_order_relaxed) && g_enabled.load(std::memory_order_relaxed) &&
		g_gate.load(std::memory_order_relaxed) && g_complete.load(std::memory_order_acquire);
}
static int g_shaders = 0;
static std::atomic<uint32_t> g_rebuildGen{ 1 };
