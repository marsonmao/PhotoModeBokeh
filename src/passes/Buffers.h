#pragma once

#include "../base/Common.h"

static ID3D12Resource *light_buffer(ID3D12Device *dev, UINT64 size, bool upload)
{
	D3D12_HEAP_PROPERTIES hp = {};
	hp.Type = upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC d = {};
	d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	d.Width = size;
	d.Height = d.DepthOrArraySize = d.MipLevels = 1;
	d.SampleDesc.Count = 1;
	d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (!upload) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	ID3D12Resource *r = nullptr;
	dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d,
		upload ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, nullptr, __uuidof(ID3D12Resource),
		(void **)&r);
	return r;
}
static std::mutex g_oldMx;
static std::vector<std::pair<ID3D12Resource *, ULONGLONG>> g_old;
static void retire(ID3D12Resource *&r)
{
	if (r)
	{
		std::lock_guard<std::mutex> lk(g_oldMx);
		g_old.push_back({ r, GetTickCount64() });
		r = nullptr;
	}
}
static void free_retired()
{
	std::lock_guard<std::mutex> lk(g_oldMx);
	while (!g_old.empty() && GetTickCount64() - g_old.front().second > 2000)
	{
		g_old.front().first->Release();
		g_old.erase(g_old.begin());
	}
}
