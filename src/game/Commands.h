#pragma once

#include "../base/Common.h"

using PFN_SetPSO = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, ID3D12PipelineState *);
static PFN_SetPSO o_SetPSO = nullptr;
using PFN_Dispatch = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT);
static PFN_Dispatch o_Dispatch = nullptr;
using PFN_Draw = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, UINT, UINT, UINT);
static PFN_Draw o_Draw = nullptr;

constexpr uint32_t kLists = 4096, kListProbes = 64;
static std::atomic<ID3D12GraphicsCommandList *> g_lists[kLists];
static std::atomic<uint32_t> g_listStarts[kLists];
static uint32_t list_slot(ID3D12GraphicsCommandList *cl)
{
	const uint32_t first = (uint32_t)((size_t)cl >> 4) * 2654435761u >> 20;
	for (uint32_t k = 0; k < kListProbes; ++k)
	{
		const uint32_t i = (first + k) % kLists;
		ID3D12GraphicsCommandList *owner = g_lists[i].load(std::memory_order_acquire);
		if (owner == cl || (!owner && (g_lists[i].compare_exchange_strong(owner, cl) || owner == cl))) return i;
	}
	return first;
}
static std::atomic<uint32_t> &list_starts(ID3D12GraphicsCommandList *cl) { return g_listStarts[list_slot(cl)]; }
struct OnList
{
	ID3D12GraphicsCommandList *cl = nullptr;
	uint32_t start = 0;

	OnList() = default;
	OnList(ID3D12GraphicsCommandList *cl) : cl(cl), start(list_starts(cl)) {}
	bool holds(ID3D12GraphicsCommandList *now) const { return cl == now && start == list_starts(now); }
};

static HRESULT(STDMETHODCALLTYPE *o_CreateList)(ID3D12Device *, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator *,
	ID3D12PipelineState *, REFIID, void **) = nullptr;
static HRESULT STDMETHODCALLTYPE h_CreateList(ID3D12Device *d, UINT node, D3D12_COMMAND_LIST_TYPE type,
	ID3D12CommandAllocator *a, ID3D12PipelineState *p, REFIID riid, void **pp)
{
	const HRESULT hr = o_CreateList(d, node, type, a, p, riid, pp);
	if (SUCCEEDED(hr) && pp && *pp) ++list_starts((ID3D12GraphicsCommandList *)*pp);
	return hr;
}
static void(STDMETHODCALLTYPE *o_ClearState)(ID3D12GraphicsCommandList *, ID3D12PipelineState *) = nullptr;
static void STDMETHODCALLTYPE h_ClearState(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *p)
{
	++list_starts(cl);
	o_ClearState(cl, p);
}

struct DrawCall
{
	UINT vertices, instances, firstVertex, firstInstance;
};
