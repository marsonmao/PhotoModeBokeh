#pragma once

#include "Wrapped.h"

static int match_target(const void *code, size_t size)
{
	const Shader shader = shader_of(code, size);
	for (int t = 0; t < kNumTargets; ++t)
		if (kTargets[t].shader == shader) return t;
	return -1;
}

static void register_pipeline(
	int t, ID3D12Device *dev, ID3D12PipelineState *pso, ID3D12RootSignature *rs, UINT nodeMask, const char *via)
{
	if (!pso || !rs || !take_device(dev)) return;
	std::lock_guard<std::mutex> lk(g_slotMx);
	Slot &s = g_slots[t];
	pso->AddRef();
	rs->AddRef();
	ID3D12PipelineState *oldOrig = s.orig.exchange(pso);
	s.builtKey[0].clear();
	s.builtKey[1].clear();
	g_complete = false;
	g_photoSet = false;
	g_photoWhole = false;
	if (s.rootSig) s.rootSig->Release();
	s.rootSig = rs;
	s.nodeMask = nodeMask;
	if (oldOrig) oldOrig->Release();
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p", kTargets[t].label, kTargets[t].hash(), via, (void *)pso);
}

static void register_graphics(
	int t, ID3D12Device *dev, ID3D12PipelineState *pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC &d, const char *via)
{
	if (!pso || !d.pRootSignature || !take_device(dev)) return;
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		int pick = -1;
		for (int u = 0; u < kNumTargets; ++u)
		{
			if (kTargets[u].shader != kTargets[t].shader) continue;
			const Slot &q = g_slots[u];
			if (q.orig.load() && q.g.RTVFormats[0] == d.RTVFormats[0])
			{
				pick = u;
				break;
			}
			if (!q.orig.load() && pick < 0) pick = u;
		}
		if (pick < 0)
		{
			g_incompatible = true;
			g_complete = false;
			g_rebuildGen++;
			logf("%s: no free slot for RT format %d", kTargets[t].label, (int)d.RTVFormats[0]);
			return;
		}
		t = pick;
	}
	if (d.StreamOutput.NumEntries || d.DS.BytecodeLength || d.HS.BytecodeLength || d.GS.BytecodeLength)
	{
		g_incompatible = true;
		g_complete = false;
		g_rebuildGen++;
		logf("%s via %s: unexpected stages (SO/DS/HS/GS), not replaced", kTargets[t].label, via);
		return;
	}
	std::lock_guard<std::mutex> lk(g_slotMx);
	Slot &s = g_slots[t];
	pso->AddRef();
	d.pRootSignature->AddRef();
	ID3D12PipelineState *oldOrig = s.orig.exchange(pso);
	s.builtKey[0].clear();
	s.builtKey[1].clear();
	g_complete = false;
	g_photoSet = false;
	g_photoWhole = false;
	if (s.rootSig) s.rootSig->Release();
	s.rootSig = d.pRootSignature;
	s.nodeMask = d.NodeMask;
	s.graphics = true;
	s.g = d;
	s.g.VS = {};
	s.g.PS = {};
	s.g.CachedPSO = {};
	s.g.StreamOutput = {};
	s.il.assign(d.InputLayout.pInputElementDescs, d.InputLayout.pInputElementDescs + d.InputLayout.NumElements);
	s.ilNames.clear();
	for (auto &e : s.il) s.ilNames.emplace_back(e.SemanticName ? e.SemanticName : "");
	for (size_t i = 0; i < s.il.size(); ++i) s.il[i].SemanticName = s.ilNames[i].c_str();
	s.g.InputLayout = { s.il.empty() ? nullptr : s.il.data(), (UINT)s.il.size() };
	if (oldOrig) oldOrig->Release();
	g_rebuildGen++;
	logf("found %s (%s) via %s: pipeline %p, RT0 format %d, %u RTs, input elements %u", kTargets[t].label,
		kTargets[t].hash(), via, (void *)pso, (int)d.RTVFormats[0], d.NumRenderTargets, d.InputLayout.NumElements);
}
