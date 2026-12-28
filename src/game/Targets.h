#pragma once

#include "../base/Common.h"

static std::atomic<bool> g_photoSet{ false }, g_photoWhole{ false };
enum Kind { GATHER = 0, FILL = 1, PREP = 2, COMPOSITE = 3 };
constexpr int kNumTargets = 9;
constexpr int kNumShaders = 6;
struct Target
{
	const char *hashPrefix;
	int field;
	Kind kind;
	const char *label;
};
static Target kTargets[kNumTargets] = {
	{ "fa7e56eb5182", 1, GATHER, "far blur (h)" },
	{ "186bf9fef815", 0, GATHER, "near blur (h)" },
	{ "abe57525e34b", 1, FILL, "far combine (v)" },
	{ "7243773b51b6", 0, FILL, "near combine (v)" },
	{ "0fe0b2d65057", 0, PREP, "downsample + CoC" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite A" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite B" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite C" },
	{ "91c33fe72e0c", 0, COMPOSITE, "composite D" },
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
