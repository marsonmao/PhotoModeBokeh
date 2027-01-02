#pragma once

#include "../base/Common.h"

static ID3D12Resource *make_buffer(ID3D12Device *dev, UINT64 size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state)
{
	D3D12_HEAP_PROPERTIES hp = {};
	hp.Type = heap;
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	d.Width = size;
	d.Height = d.DepthOrArraySize = d.MipLevels = 1;
	d.SampleDesc.Count = 1;
	d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (heap == D3D12_HEAP_TYPE_DEFAULT) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	ID3D12Resource *r = nullptr;
	dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, __uuidof(ID3D12Resource), (void **)&r);
	return r;
}
static ID3D12Resource *light_buffer(ID3D12Device *dev, UINT64 size, bool upload)
{
	return upload ? make_buffer(dev, size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ)
				  : make_buffer(dev, size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
}
static ID3D12Resource *read_back_buffer(ID3D12Device *dev, UINT64 size)
{
	return make_buffer(dev, size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
}

struct Retired
{
	IUnknown *object;
	ULONGLONG due;
};
static std::mutex g_retiredMx;
static std::vector<Retired> g_retired;
static void retire(IUnknown *object, ULONGLONG keep = 5000)
{
	if (!object) return;
	std::lock_guard<std::mutex> lk(g_retiredMx);
	g_retired.push_back({ object, GetTickCount64() + keep });
}
static void free_retired()
{
	std::lock_guard<std::mutex> lk(g_retiredMx);
	const ULONGLONG now = GetTickCount64();
	std::erase_if(g_retired, [&](const Retired &r) {
		if (now < r.due) return false;
		r.object->Release();
		return true;
	});
}
