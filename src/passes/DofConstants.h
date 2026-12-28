#pragma once

#include "../lens/Focus.h"
#include "../game/Hook.h"
#include "../photo/Photo.h"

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

static bool parse_dof(const float *c, DofInfo &o)
{
	if (!(c[0] > 0 && c[0] < 0.02f && c[1] > 0 && c[1] < 0.02f)) return false;
	if (!(c[4] > 0 && c[5] > 0 && c[6] > 0 && c[7] > 0)) return false;
	const float ratio = c[7] / c[5], slope = fmaxf(1.0f / c[5], c[6]);
	if (!(ratio > 0.999f && ratio < 2.2f) || fabsf(c[4] / slope - 1.0f) > 0.02f) return false;
	if (!(c[8] > 0 && c[8] < 50 && c[9] > 0 && c[9] < 5000 && c[13] > 0.2f && c[13] < 1.001f)) return false;
	o = { 0.5f * (c[5] + c[7]), c[8], c[9], 2.0f * c[1] / c[13], c[6], ratio < 1.1f };
	return true;
}

static bool own_scale(const float *c) { return fabsf(c[9] * c[1] / c[13] / 0.008f - 1) < 0.02f; }
static bool all_ones(const float *c)
{
	for (int i = 4; i < 10; ++i)
		if (c[i] != 1) return false;
	return true;
}

static void set_lens(float *c, float F, float coc, float zone, float shiftX, float shiftY, int frame = -1)
{
	c[4] = shiftX;
	c[5] = F;
	c[6] = coc;
	c[7] = shiftY;
	c[8] = coc;
	c[10] = zone;
	c[11] = -2.0f - frame;
}

constexpr int kLookAt = 16;
static std::atomic<float> g_pastStill{ 0 }, g_pastRoom{ 0 };
static void read_dof_constants()
{
	if (!g_mvReady) return;
	const bool live = active() && g_complete.load(std::memory_order_acquire);
	float want, coc, zone, sh[2] = {};
	int frame = -1;
	MvSettings s;
	auto cam = g_live.cam;
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		want = g_photo.on && live ? g_photo.focus : 0;
		coc = g_photo.coc;
		zone = g_photo.zone;
		s = g_mv;
		cam = g_live.cam;
		if (want > 0 && g_photo.frames.num)
		{
			const int i = g_photo.frames.num - 1 - s.lag;
			memcpy(sh, g_photo.frames.uv[(i < 0 ? 0 : i) & 63], 8);
			frame = g_photo.frames.idx[(i < 0 ? 0 : i) & 63];
			if (frame >= kFrames) frame = kFrames - 1;
			++g_photo.frames.passes;
		}
	}
	DofInfo d, found;
	bool ok = false, odd = false;
	float strange[14];
	int known = 0;
	const unsigned have = tl_cbvNum < kRing ? tl_cbvNum : kRing;
	static std::atomic<ULONGLONG> sureAt{ 0 };
	static std::atomic<int> foreign{ 0 };
	auto block = [&](unsigned i, float *c) {
		const D3D12_GPU_VIRTUAL_ADDRESS va = tl_cbv[(tl_cbvNum - 1 - i) % kRing];
		std::lock_guard<std::mutex> lk(g_upMx);
		auto it = g_uploads.upper_bound(va);
		if (it == g_uploads.begin()) return false;
		--it;
		const UINT64 off = va - it->first;
		if (off + 256 > it->second.size) return false;
		memcpy(c, it->second.cpu + off, 14 * sizeof(float));
		return true;
	};
	for (unsigned i = 0; i < have; ++i)
	{
		float c[14];
		if (block(i, c) && own_scale(c) && parse_dof(c, d))
		{
			sureAt = GetTickCount64();
			break;
		}
	}
	const bool sure = sureAt && GetTickCount64() - sureAt < 3000;
	for (unsigned i = 0; i < have; ++i)
	{
		const D3D12_GPU_VIRTUAL_ADDRESS va = tl_cbv[(tl_cbvNum - 1 - i) % kRing];
		float c[14];
		{
			std::lock_guard<std::mutex> lk(g_upMx);
			auto it = g_uploads.upper_bound(va);
			if (it == g_uploads.begin()) continue;
			--it;
			const UINT64 off = va - it->first;
			if (off + 256 > it->second.size) continue;
			memcpy(c, it->second.cpu + off, sizeof c);
			++known;
			if (!parse_dof(c, d))
			{
				if (!odd && c[0] > 0 && c[0] < 0.02f && c[1] > 0 && c[1] < 0.02f && c[2] == 0 && c[3] == 0 &&
					c[8] > 0 && c[8] < 50 && c[9] > 0 && c[9] < 5000 && c[11] > -1)
					odd = true, memcpy(strange, c, sizeof c);
				continue;
			}
			if (all_ones(c) || (!own_scale(c) && (sure || c[2] != 0 || c[3] != 0)))
			{
				if (foreign.fetch_add(1) < 5)
					logf("constants of another pass left alone: %g %g | %g %g %g %g | %g %g %g %g | %g %g", c[0], c[1],
						c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12], c[13]);
				continue;
			}
			if (!ok)
			{
				ok = true;
				found = d;
			}
			if (want <= 0 && !live) break;
			if (want > 0)
				set_lens(c, want, coc, zone, sh[0], sh[1], frame);
			else
			{
				FocusOn on;
				const bool seen = GetTickCount64() - cam.at < 500 && cam.fov > 0.5f && cam.fov < 170 &&
					cam.aspect > 0.2f && cam.aspect < 8;
				set_lens(c, seen ? photo_focus(s, d, cam.pos, cam.q, cam.fov, cam.aspect, on) : d.focus, lens_coc(s, d),
					sharp_zone(s, d), 0, 0);
			}
			uint8_t *to = const_cast<uint8_t *>(it->second.cpu) + off;
			memcpy(to + 16, c + 4, 32);
			float look[LOOK_SIZE];
			memcpy(look, s.look[photo_shaders_in_use()], sizeof look);
			if (want <= 0) look[LOOK_HELD] = g_pastStill, look[LOOK_ROOM] = g_pastRoom;
			memcpy(to + kLookAt * 4, look, sizeof look);
			g_photo.focusPasses.fetch_add(want > 0, std::memory_order_relaxed);
		}
	}
	if (want > 0) return;
	static std::atomic<int> logged{ 0 };
	if (!ok)
	{
		static std::atomic<ULONGLONG> told{ 0 };
		static std::atomic<int> times{ 0 };
		if (odd && GetTickCount64() - told > 1000 && times.fetch_add(1) < 5)
		{
			told = GetTickCount64();
			const float *c = strange;
			logf("DoF constants not understood: %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g", c[0], c[1], c[2],
				c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[12], c[13]);
		}
		if (known && live) return;
		static std::atomic<int> misses{ 0 };
		if (misses.fetch_add(1) < 3)
		{
			std::lock_guard<std::mutex> lk(g_upMx);
			logf("DoF constants not readable (%u recent buffers, %d of them in known memory, %zu mapped buffers)", have,
				known, g_uploads.size());
		}
		return;
	}
	d = found;
	if (logged.fetch_add(1) == 0)
		logf("DoF constants: focus %.3f m, max %.3f x %.2f, far slope %.3f", d.focus, d.coc, d.scale, d.farSlope);
	std::lock_guard<std::mutex> lk(g_mvMx);
	g_live.dof = d;
	g_live.dofAt = GetTickCount64();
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
