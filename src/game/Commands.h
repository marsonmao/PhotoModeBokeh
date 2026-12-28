#pragma once

#include "../base/Common.h"

using PFN_SetPSO = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, ID3D12PipelineState *);
static PFN_SetPSO o_SetPSO = nullptr;
using PFN_Dispatch = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT);
static PFN_Dispatch o_Dispatch = nullptr;
using PFN_Draw = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT, UINT);
static PFN_Draw o_Draw = nullptr;

struct DrawCall
{
	UINT vertices, instances, firstVertex, firstInstance;
};
