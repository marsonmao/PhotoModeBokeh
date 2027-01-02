#pragma once

#include "../game/Pipelines.h"
#include "../game/PipelineStream.h"
#include "../passes/Bloom.h"
#include "../passes/Meter.h"
#include "../passes/SeeThroughDraws.h"

using PFN_CreateGraphics = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12Device *, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_LoadGraphics = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12PipelineLibrary *, LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID, void **);
static PFN_CreateGraphics o_CreateGraphics = nullptr;
static PFN_LoadGraphics o_LoadGraphics = nullptr;
using PFN_CreateCompute = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12Device *, const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_CreateStream = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12Device2 *, const D3D12_PIPELINE_STATE_STREAM_DESC *, REFIID, void **);
using PFN_LoadCompute = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12PipelineLibrary *, LPCWSTR, const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID, void **);
using PFN_LoadStream = HRESULT(STDMETHODCALLTYPE *)(
	ID3D12PipelineLibrary1 *, LPCWSTR, const D3D12_PIPELINE_STATE_STREAM_DESC *, REFIID, void **);

static PFN_CreateCompute o_CreateCompute = nullptr;
static PFN_CreateStream o_CreateStream = nullptr;
static PFN_LoadCompute o_LoadCompute = nullptr;
static PFN_LoadStream o_LoadStream = nullptr;

static ID3D12PipelineState *as_pso(REFIID riid, void *p)
{
	(void)riid;
	return static_cast<ID3D12PipelineState *>(p);
}

static HRESULT STDMETHODCALLTYPE h_CreateCompute(
	ID3D12Device *dev, const D3D12_COMPUTE_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateCompute(dev, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		meter_see(d->CS, as_pso(riid, *pp), d->pRootSignature, d->NodeMask);
		const int t = match_target(d->CS.pShaderBytecode, d->CS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE)
			register_pipeline(t, dev, as_pso(riid, *pp), d->pRootSignature, d->NodeMask, "CreateComputePipelineState");
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_CreateGraphics(
	ID3D12Device *dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateGraphics(dev, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		see_pipeline(*d, as_pso(riid, *pp));
		bloom_see(d->PS, as_pso(riid, *pp));
		const int t = match_target(d->PS.pShaderBytecode, d->PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE)
			register_graphics(t, dev, as_pso(riid, *pp), *d, "CreateGraphicsPipelineState");
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadGraphics(
	ID3D12PipelineLibrary *lib, LPCWSTR name, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadGraphics(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		see_pipeline(*d, as_pso(riid, *pp));
		bloom_see(d->PS, as_pso(riid, *pp));
		const int t = match_target(d->PS.pShaderBytecode, d->PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE)
		{
			ID3D12Device *dev = nullptr;
			if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
			{
				register_graphics(t, dev, as_pso(riid, *pp), *d, "LoadGraphicsPipeline");
				dev->Release();
			}
		}
	}
	return hr;
}

static void check_stream(
	ID3D12Device *dev, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void *pso, const char *via)
{
	ID3D12RootSignature *rs = nullptr;
	D3D12_SHADER_BYTECODE cs = {};
	UINT nm = 0;
	D3D12_GRAPHICS_PIPELINE_STATE_DESC g;
	if (!d || !parse_stream(d, &rs, &cs, &nm, &g)) return;
	if (cs.BytecodeLength)
	{
		meter_see(cs, as_pso(riid, pso), rs, nm);
		const int t = match_target(cs.pShaderBytecode, cs.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE) register_pipeline(t, dev, as_pso(riid, pso), rs, nm, via);
	}
	else
	{
		see_pipeline(g, as_pso(riid, pso));
		bloom_see(g.PS, as_pso(riid, pso));
		const int t = match_target(g.PS.pShaderBytecode, g.PS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind == COMPOSITE) register_graphics(t, dev, as_pso(riid, pso), g, via);
	}
}

static HRESULT STDMETHODCALLTYPE h_CreateStream(
	ID3D12Device2 *dev, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateStream(dev, d, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp) check_stream(dev, d, riid, *pp, "CreatePipelineState");
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadCompute(
	ID3D12PipelineLibrary *lib, LPCWSTR name, const D3D12_COMPUTE_PIPELINE_STATE_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadCompute(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && d && pp && *pp)
	{
		meter_see(d->CS, as_pso(riid, *pp), d->pRootSignature, d->NodeMask);
		const int t = match_target(d->CS.pShaderBytecode, d->CS.BytecodeLength);
		if (t >= 0 && kTargets[t].kind != COMPOSITE)
		{
			ID3D12Device *dev = nullptr;
			if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
			{
				register_pipeline(t, dev, as_pso(riid, *pp), d->pRootSignature, d->NodeMask, "LoadComputePipeline");
				dev->Release();
			}
		}
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE h_LoadStream(
	ID3D12PipelineLibrary1 *lib, LPCWSTR name, const D3D12_PIPELINE_STATE_STREAM_DESC *d, REFIID riid, void **pp)
{
	const HRESULT hr = o_LoadStream(lib, name, d, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp)
	{
		ID3D12Device *dev = nullptr;
		if (SUCCEEDED(lib->GetDevice(__uuidof(ID3D12Device), (void **)&dev)) && dev)
		{
			check_stream(dev, d, riid, *pp, "LoadPipeline");
			dev->Release();
		}
	}
	return hr;
}
