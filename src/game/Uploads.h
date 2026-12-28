#pragma once

#include "../base/Log.h"
#include "Hook.h"

struct RangeTag;
struct UploadRange
{
	D3D12_GPU_VIRTUAL_ADDRESS va;
	UINT64 size;
	const uint8_t *cpu;
	RangeTag *tag;
	ID3D12Resource *res;
};
static std::mutex g_upMx;
static std::map<D3D12_GPU_VIRTUAL_ADDRESS, UploadRange> g_uploads;
static const GUID kRangeTag = { 0x6a1c5a0e, 0x51f2, 0x4a57, { 0x9d, 0x0c, 0x3e, 0x77, 0x21, 0x4b, 0x8e, 0x11 } };

struct RangeTag final : IUnknown
{
	std::atomic<ULONG> refs{ 1 };
	D3D12_GPU_VIRTUAL_ADDRESS va = 0;
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **pp) override
	{
		*pp = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG n = --refs;
		if (!n)
		{
			{
				std::lock_guard<std::mutex> lk(g_upMx);
				auto it = g_uploads.find(va);
				if (it != g_uploads.end() && it->second.tag == this) g_uploads.erase(it);
			}
			delete this;
		}
		return n;
	}
};

using PFN_Map = HRESULT(STDMETHODCALLTYPE *)(ID3D12Resource *, UINT, const D3D12_RANGE *, void **);
using PFN_Unmap = void(STDMETHODCALLTYPE *)(ID3D12Resource *, UINT, const D3D12_RANGE *);
using PFN_CreateCbv = void(STDMETHODCALLTYPE *)(
	ID3D12Device *, const D3D12_CONSTANT_BUFFER_VIEW_DESC *, D3D12_CPU_DESCRIPTOR_HANDLE);
static PFN_Map o_Map = nullptr;
static PFN_Unmap o_Unmap = nullptr;
static PFN_CreateCbv o_CreateCbv = nullptr;

static HRESULT STDMETHODCALLTYPE h_Map(ID3D12Resource *res, UINT sub, const D3D12_RANGE *r, void **pp)
{
	const HRESULT hr = o_Map(res, sub, r, pp);
	if (FAILED(hr) || !pp || !*pp || sub) return hr;
	const D3D12_RESOURCE_DESC d = res->GetDesc();
	if (d.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER || d.Width < 256) return hr;
	const D3D12_GPU_VIRTUAL_ADDRESS va = res->GetGPUVirtualAddress();
	{
		std::lock_guard<std::mutex> lk(g_upMx);
		auto it = g_uploads.find(va);
		if (it != g_uploads.end() && it->second.res == res)
		{
			it->second.cpu = (const uint8_t *)*pp;
			return hr;
		}
	}
	auto *tag = new RangeTag;
	tag->va = va;
	{
		std::lock_guard<std::mutex> lk(g_upMx);
		g_uploads[va] = { va, d.Width, (const uint8_t *)*pp, tag, res };
	}
	res->SetPrivateDataInterface(kRangeTag, tag);
	tag->Release();
	return hr;
}
static void STDMETHODCALLTYPE h_Unmap(ID3D12Resource *res, UINT sub, const D3D12_RANGE *r)
{
	if (!sub)
	{
		std::lock_guard<std::mutex> lk(g_upMx);
		for (auto it = g_uploads.begin(); it != g_uploads.end(); ++it)
			if (it->second.res == res)
			{
				g_uploads.erase(it);
				break;
			}
	}
	o_Unmap(res, sub, r);
}

constexpr unsigned kRing = 16;
static thread_local unsigned tl_cbvNum = 0;
static thread_local D3D12_GPU_VIRTUAL_ADDRESS tl_cbv[kRing];
static void STDMETHODCALLTYPE h_CreateCbv(
	ID3D12Device *dev, const D3D12_CONSTANT_BUFFER_VIEW_DESC *d, D3D12_CPU_DESCRIPTOR_HANDLE h)
{
	if (d && d->SizeInBytes == 256) tl_cbv[tl_cbvNum++ % kRing] = d->BufferLocation;
	o_CreateCbv(dev, d, h);
}

constexpr UINT64 kConstantBytes = 256;
static unsigned recent_buffers() { return tl_cbvNum < kRing ? tl_cbvNum : kRing; }
static float *mapped_constants_locked(unsigned back)
{
	if (back >= recent_buffers()) return nullptr;
	const D3D12_GPU_VIRTUAL_ADDRESS va = tl_cbv[(tl_cbvNum - 1 - back) % kRing];
	auto it = g_uploads.upper_bound(va);
	if (it == g_uploads.begin()) return nullptr;
	--it;
	const UINT64 offset = va - it->first;
	if (offset + kConstantBytes > it->second.size) return nullptr;
	return reinterpret_cast<float *>(const_cast<uint8_t *>(it->second.cpu) + offset);
}

static void install_constant_hooks(ID3D12Device *dev)
{
	D3D12_HEAP_PROPERTIES hp = {};
	hp.Type = D3D12_HEAP_TYPE_UPLOAD;
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	d.Width = 256;
	d.Height = d.DepthOrArraySize = d.MipLevels = 1;
	d.SampleDesc.Count = 1;
	d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	ID3D12Resource *res = nullptr;
	if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			__uuidof(ID3D12Resource), (void **)&res)) ||
		!res)
	{
		logf("temp buffer failed: focus distance not readable");
		return;
	}
	hook(vfunc(res, 9), (void *)h_Unmap, (void **)&o_Unmap, "ID3D12Resource::Unmap");
	hook(vfunc(res, 8), (void *)h_Map, (void **)&o_Map, "ID3D12Resource::Map");
	res->Release();
	hook(vfunc(dev, 17), (void *)h_CreateCbv, (void **)&o_CreateCbv, "ID3D12Device::CreateConstantBufferView");
}
