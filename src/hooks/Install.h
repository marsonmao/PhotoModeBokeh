#pragma once

#include "../game/Hook.h"
#include "Created.h"
#include "Drawn.h"

static bool place_hooks()
{
	HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
	auto create =
		d3d12 ? reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(d3d12, "D3D12CreateDevice")) : nullptr;
	if (!create)
	{
		logf("d3d12.dll / D3D12CreateDevice not found");
		return false;
	}
	ID3D12Device *dev = nullptr;
	HRESULT hr = create(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev);
	if (FAILED(hr) || !dev)
	{
		logf("temp device failed: %08lx", (unsigned long)hr);
		return false;
	}
	{
		ID3D12Device *low = lowest(dev);
		dev->Release();
		if (!low)
		{
			logf("no end to the wrapped devices");
			return false;
		}
		dev = low;
	}
	memcpy(g_deviceFns, table_of(dev), sizeof g_deviceFns);

	bool ok = hook(
		vfunc(dev, 11), (void *)h_CreateCompute, (void **)&o_CreateCompute, "ID3D12Device::CreateComputePipelineState");
	hook(vfunc(dev, 16), (void *)h_CreateSig, (void **)&o_CreateSig, "CreateRootSignature");
	hook(vfunc(dev, 10), (void *)h_CreateGraphics, (void **)&o_CreateGraphics,
		"ID3D12Device::CreateGraphicsPipelineState");

	ID3D12Device2 *dev2 = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device2), (void **)&dev2)) && dev2)
	{
		hook(vfunc(dev2, 47), (void *)h_CreateStream, (void **)&o_CreateStream, "ID3D12Device2::CreatePipelineState");
		dev2->Release();
	}

	ID3D12PipelineLibrary *lib = nullptr;
	ID3D12Device1 *dev1 = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device1), (void **)&dev1)) && dev1)
	{
		if (FAILED(dev1->CreatePipelineLibrary(nullptr, 0, __uuidof(ID3D12PipelineLibrary), (void **)&lib)))
			lib = nullptr;
		dev1->Release();
	}
	if (lib)
	{
		hook(vfunc(lib, 10), (void *)h_LoadCompute, (void **)&o_LoadCompute,
			"ID3D12PipelineLibrary::LoadComputePipeline");
		hook(vfunc(lib, 9), (void *)h_LoadGraphics, (void **)&o_LoadGraphics,
			"ID3D12PipelineLibrary::LoadGraphicsPipeline");
		ID3D12PipelineLibrary1 *lib1 = nullptr;
		if (SUCCEEDED(lib->QueryInterface(__uuidof(ID3D12PipelineLibrary1), (void **)&lib1)) && lib1)
		{
			hook(vfunc(lib1, 13), (void *)h_LoadStream, (void **)&o_LoadStream, "ID3D12PipelineLibrary1::LoadPipeline");
			lib1->Release();
		}
		lib->Release();
	}

	ID3D12CommandAllocator *alloc = nullptr;
	ID3D12GraphicsCommandList *cl = nullptr;
	if (SUCCEEDED(dev->CreateCommandAllocator(
			D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&alloc)) &&
		SUCCEEDED(dev->CreateCommandList(
			0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&cl)))
	{
		if (ID3D12Device *d = device_of(cl))
		{
			if (d != dev)
			{
				logf("command lists belong to another device");
				ok = false;
			}
			d->Release();
		}
		ok &= hook(vfunc(cl, 25), (void *)h_SetPSO, (void **)&o_SetPSO, "ID3D12GraphicsCommandList::SetPipelineState");
		ok &= hook(vfunc(cl, 14), (void *)h_Dispatch, (void **)&o_Dispatch, "ID3D12GraphicsCommandList::Dispatch");
		if (g_mvReady)
		{
			install_constant_hooks(dev);
			ok &= hook(vfunc(cl, 12), (void *)h_Draw, (void **)&o_Draw, "ID3D12GraphicsCommandList::DrawInstanced");
			hook(vfunc(dev, 12), (void *)h_CreateList, (void **)&o_CreateList, "CreateCommandList");
			hook(vfunc(cl, 11), (void *)h_ClearState, (void **)&o_ClearState, "ClearState");
			hook(vfunc(cl, 10), (void *)h_Reset, (void **)&o_Reset, "Reset");
			ok &= hook(vfunc(cl, 46), (void *)h_Targets, (void **)&o_SetRts, "OMSetRenderTargets");
			ok &= hook(vfunc(cl, 13), (void *)h_DrawIndexed, (void **)&o_DrawIndexed, "DrawIndexedInstanced");
			ok &= hook(vfunc(cl, 26), (void *)h_Barrier, (void **)&o_Barrier, "ResourceBarrier");
			ok &= hook(vfunc(cl, 9), (void *)h_Close, (void **)&o_Close, "Close");
			ok &= hook(vfunc(cl, 29), (void *)h_RootSig, (void **)&o_RootSig, "SetComputeRootSignature");
			ok &= hook(vfunc(cl, 31), (void *)h_Table, (void **)&o_Table, "SetComputeRootDescriptorTable");
			ok &= hook(vfunc(cl, 33), (void *)h_Const, (void **)&o_Const, "SetComputeRoot32BitConstant");
			ok &= hook(vfunc(cl, 35), (void *)h_Consts, (void **)&o_Consts, "SetComputeRoot32BitConstants");
			ok &= hook(vfunc(cl, 37), (void *)h_RootBuf<0>, (void **)&o_RootBuf[0], "SetComputeRootConstantBufferView");
			ok &= hook(vfunc(cl, 39), (void *)h_RootBuf<1>, (void **)&o_RootBuf[1], "SetComputeRootShaderResourceView");
			ok &=
				hook(vfunc(cl, 41), (void *)h_RootBuf<2>, (void **)&o_RootBuf[2], "SetComputeRootUnorderedAccessView");
			hook(vfunc(dev, 20), (void *)h_CreateRtv, (void **)&o_CreateRtv, "CreateRenderTargetView");
			hook(vfunc(dev, 21), (void *)h_CreateDsv, (void **)&o_CreateDsv, "CreateDepthStencilView");
			hook(vfunc(dev, 23), (void *)h_Copy, (void **)&o_Copy, "CopyDescriptors");
			hook(vfunc(dev, 24), (void *)h_CopySimple, (void **)&o_CopySimple, "CopyDescriptorsSimple");
			ID3D12GraphicsCommandList4 *c4 = nullptr;
			if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), (void **)&c4)) && c4)
			{
				hook(vfunc(c4, 68), (void *)h_StartPass, (void **)&o_BeginPass, "BeginRenderPass");
				c4->Release();
			}
		}
		cl->Close();
		ID3D12CommandAllocator *calloc = nullptr;
		ID3D12GraphicsCommandList *ccl = nullptr;
		if (SUCCEEDED(dev->CreateCommandAllocator(
				D3D12_COMMAND_LIST_TYPE_COMPUTE, __uuidof(ID3D12CommandAllocator), (void **)&calloc)) &&
			SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, calloc, nullptr,
				__uuidof(ID3D12GraphicsCommandList), (void **)&ccl)))
		{
			if (vfunc(ccl, 25) != vfunc(cl, 25))
				logf("WARNING: compute command list uses a different SetPipelineState (%p)", vfunc(ccl, 25));
			ccl->Close();
			ccl->Release();
		}
		if (calloc) calloc->Release();
	}
	else
		ok = false;
	if (cl) cl->Release();
	if (alloc) alloc->Release();
	dev->Release();
	return ok;
}
static bool install_d3d12_hooks()
{
	if (place_hooks()) return true;
	MH_DisableHook(MH_ALL_HOOKS);
	g_mvReady = false;
	stay_out("the graphics functions of the game can't be reached");
	return false;
}
