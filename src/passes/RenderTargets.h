#pragma once

#include "../game/Commands.h"
#include "../game/Targets.h"

struct Rtv
{
	ID3D12Resource *res;
	UINT mip;
	DXGI_FORMAT format;
};
static std::mutex g_rtvMx;
static std::map<SIZE_T, Rtv> g_rtvs;
static void(STDMETHODCALLTYPE *o_CreateRtv)(
	ID3D12Device *, ID3D12Resource *, const D3D12_RENDER_TARGET_VIEW_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE) = nullptr;
static void STDMETHODCALLTYPE h_CreateRtv(
	ID3D12Device *d, ID3D12Resource *r, const D3D12_RENDER_TARGET_VIEW_DESC *v, D3D12_CPU_DESCRIPTOR_HANDLE h)
{
	{
		std::lock_guard<std::mutex> lk(g_rtvMx);
		g_rtvs[h.ptr] = { r,
			!v ? 0
				: v->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2D ? v->Texture2D.MipSlice
																	: ~0u,
			v ? v->Format : DXGI_FORMAT_UNKNOWN };
	}
	o_CreateRtv(d, r, v, h);
}
static void(STDMETHODCALLTYPE *o_CreateDsv)(
	ID3D12Device *, ID3D12Resource *, const D3D12_DEPTH_STENCIL_VIEW_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE) = nullptr;
static void STDMETHODCALLTYPE h_CreateDsv(
	ID3D12Device *d, ID3D12Resource *r, const D3D12_DEPTH_STENCIL_VIEW_DESC *v, D3D12_CPU_DESCRIPTOR_HANDLE h)
{
	{
		std::lock_guard<std::mutex> lk(g_rtvMx);
		g_rtvs[h.ptr] = { r, 0, v ? v->Format : DXGI_FORMAT_UNKNOWN };
	}
	o_CreateDsv(d, r, v, h);
}
static bool is_target_heap(D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	return t == D3D12_DESCRIPTOR_HEAP_TYPE_RTV || t == D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
}
static void copy_rtvs(ID3D12Device *dev, SIZE_T to, SIZE_T from, UINT n, D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	const UINT step = dev->GetDescriptorHandleIncrementSize(t);
	std::lock_guard<std::mutex> lk(g_rtvMx);
	for (UINT i = 0; i < n; ++i)
	{
		auto it = g_rtvs.find(from + (SIZE_T)i * step);
		if (it != g_rtvs.end())
			g_rtvs[to + (SIZE_T)i * step] = it->second;
		else
			g_rtvs.erase(to + (SIZE_T)i * step);
	}
}
static void(STDMETHODCALLTYPE *o_CopySimple)(ID3D12Device *, UINT, D3D12_CPU_DESCRIPTOR_HANDLE,
	D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE) = nullptr;
static void STDMETHODCALLTYPE h_CopySimple(ID3D12Device *d, UINT n, D3D12_CPU_DESCRIPTOR_HANDLE to,
	D3D12_CPU_DESCRIPTOR_HANDLE from, D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	if (is_target_heap(t)) copy_rtvs(d, to.ptr, from.ptr, n, t);
	o_CopySimple(d, n, to, from, t);
}
static void(STDMETHODCALLTYPE *o_Copy)(ID3D12Device *, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, UINT,
	const D3D12_CPU_DESCRIPTOR_HANDLE *, const UINT *, D3D12_DESCRIPTOR_HEAP_TYPE) = nullptr;
static void STDMETHODCALLTYPE h_Copy(ID3D12Device *d, UINT nd, const D3D12_CPU_DESCRIPTOR_HANDLE *to, const UINT *cd,
	UINT ns, const D3D12_CPU_DESCRIPTOR_HANDLE *from, const UINT *cs, D3D12_DESCRIPTOR_HEAP_TYPE t)
{
	if (is_target_heap(t) && to && from)
	{
		const UINT step = d->GetDescriptorHandleIncrementSize(t);
		UINT i = 0, k = 0, j = 0, l = 0;
		while (i < nd && j < ns)
		{
			if (k >= (cd ? cd[i] : 1))
			{
				++i;
				k = 0;
				continue;
			}
			if (l >= (cs ? cs[j] : 1))
			{
				++j;
				l = 0;
				continue;
			}
			copy_rtvs(d, to[i].ptr + (SIZE_T)k++ * step, from[j].ptr + (SIZE_T)l++ * step, 1, t);
		}
	}
	o_Copy(d, nd, to, cd, ns, from, cs, t);
}
static thread_local struct
{
	OnList list;
	SIZE_T rtv;
	bool pass, one, hasDs;
	UINT n;
	D3D12_CPU_DESCRIPTOR_HANDLE all[8], ds;
	Rtv to;
	ID3D12Resource *depth;
} tl_rt = {};
static Rtv rtv_at(SIZE_T h)
{
	std::lock_guard<std::mutex> lk(g_rtvMx);
	auto it = g_rtvs.find(h);
	return it != g_rtvs.end() ? it->second : Rtv{};
}
static Rtv target_now() { return tl_rt.to.res ? tl_rt.to : rtv_at(tl_rt.rtv); }
static ID3D12Resource *depth_now()
{
	if (!tl_rt.depth && tl_rt.hasDs) tl_rt.depth = rtv_at(tl_rt.ds.ptr).res;
	return tl_rt.depth;
}
static void(STDMETHODCALLTYPE *o_SetRts)(ID3D12GraphicsCommandList *, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE *, BOOL,
	const D3D12_CPU_DESCRIPTOR_HANDLE *) = nullptr;
static void STDMETHODCALLTYPE h_SetRts(ID3D12GraphicsCommandList *cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE *h,
	BOOL one, const D3D12_CPU_DESCRIPTOR_HANDLE *ds)
{
	tl_rt = { cl, n && h ? h[0].ptr : 0, false, one != FALSE, ds != nullptr, n < 8 ? n : 8 };
	if (ds) tl_rt.ds = *ds;
	if (h)
		for (UINT i = 0; i < tl_rt.n; ++i) tl_rt.all[i] = h[one ? 0 : i];
	if (tl_rt.rtv && g_gate) tl_rt.to = rtv_at(tl_rt.rtv);
	o_SetRts(cl, n, h, one, ds);
}
static void(STDMETHODCALLTYPE *o_BeginPass)(ID3D12GraphicsCommandList4 *, UINT,
	const D3D12_RENDER_PASS_RENDER_TARGET_DESC *, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC *,
	D3D12_RENDER_PASS_FLAGS) = nullptr;
static void STDMETHODCALLTYPE h_BeginPass(ID3D12GraphicsCommandList4 *cl, UINT n,
	const D3D12_RENDER_PASS_RENDER_TARGET_DESC *r, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC *ds,
	D3D12_RENDER_PASS_FLAGS f)
{
	tl_rt = { cl, n && r ? r[0].cpuDescriptor.ptr : 0, true };
	o_BeginPass(cl, n, r, ds, f);
}
