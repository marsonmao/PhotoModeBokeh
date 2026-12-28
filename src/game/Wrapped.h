#pragma once

#include "Targets.h"
#include "../base/Log.h"

constexpr int kDeviceFns = 44;
static void *g_deviceFns[kDeviceFns] = {};
static std::atomic<const char *> g_blocked{ nullptr };

static void **table_of(void *o) { return *reinterpret_cast<void ***>(o); }
static bool same_kind(ID3D12Device *dev)
{
	int n = 0;
	for (int i = 0; i < kDeviceFns; ++i) n += table_of(dev)[i] == g_deviceFns[i];
	return n * 2 > kDeviceFns;
}

static ID3D12Device *device_of(IUnknown *child)
{
	ID3D12DeviceChild *c = nullptr;
	ID3D12Device *d = nullptr;
	if (child && SUCCEEDED(child->QueryInterface(__uuidof(ID3D12DeviceChild), (void **)&c)) && c)
	{
		if (FAILED(c->GetDevice(__uuidof(ID3D12Device), (void **)&d))) d = nullptr;
		c->Release();
	}
	return d;
}

static ID3D12Device *beneath(ID3D12Device *dev)
{
	for (int kind = 0; kind < 3; ++kind)
	{
		IUnknown *c = nullptr;
		if (kind == 0)
		{
			ID3D12Fence *f = nullptr;
			if (SUCCEEDED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&f))) c = f;
		}
		else if (kind == 1)
		{
			ID3D12CommandAllocator *a = nullptr;
			if (SUCCEEDED(dev->CreateCommandAllocator(
					D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&a)))
				c = a;
		}
		else
		{
			ID3D12Device1 *d1 = nullptr;
			ID3D12PipelineLibrary *l = nullptr;
			if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device1), (void **)&d1)) && d1)
			{
				if (SUCCEEDED(d1->CreatePipelineLibrary(nullptr, 0, __uuidof(ID3D12PipelineLibrary), (void **)&l)))
					c = l;
				d1->Release();
			}
		}
		ID3D12Device *d = device_of(c);
		if (c) c->Release();
		if (d && d != dev) return d;
		if (d) d->Release();
	}
	return nullptr;
}

static ID3D12Device *lowest(ID3D12Device *dev)
{
	dev->AddRef();
	for (int i = 0; i < 8; ++i)
	{
		ID3D12Device *d = beneath(dev);
		if (!d) return dev;
		char path[MAX_PATH] = "?";
		HMODULE m = nullptr;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				(LPCWSTR)table_of(dev), &m))
			GetModuleFileNameA(m, path, MAX_PATH);
		const char *name = strrchr(path, '\\');
		logf(
			"another program wraps the graphics device (%s), working on the device beneath it", name ? name + 1 : path);
		dev->Release();
		dev = d;
	}
	dev->Release();
	return nullptr;
}

static void stay_out(const char *why)
{
	if (!g_blocked.exchange(why)) logf("%s: the mod stays out, the game's own blur is used", why);
}

static bool take_device(ID3D12Device *dev)
{
	if (g_blocked) return false;
	static std::mutex mx;
	std::lock_guard<std::mutex> lk(mx);
	if (g_device.load()) return true;
	dev->AddRef();
	if (!same_kind(dev))
	{
		ID3D12Device *d = lowest(dev);
		dev->Release();
		dev = d;
	}
	if (!dev || !same_kind(dev))
	{
		if (dev) dev->Release();
		stay_out("another program changes the graphics device in an unknown way");
		return false;
	}
	g_device = dev;
	return true;
}
