#pragma once

#include "../lens/Focus.h"
#include "DofConstants.h"
#include "Meter.h"

struct Past
{
	struct Pass
	{
		std::atomic<ID3D12PipelineState *> twin{ nullptr };
		std::atomic<ID3D12PipelineState *> orig{ nullptr };
		ID3D12RootSignature *ours = nullptr, *game = nullptr;
		UINT extra = 0;
	} prep, fill;
	std::atomic<ID3D12Resource *> buf{ nullptr };
	std::atomic<UINT64> size{ 0 }, need{ 0 };
	std::atomic<ULONGLONG> used{ 0 };
	std::atomic<bool> on{ false }, broken{ false };
	std::string key;
	bool saidNo = false, saidOn = false, saidStill = false;
	std::atomic<unsigned> grid{ 0 }, asked{ 0 };
	std::atomic<bool> again{ true }, ran{ false };
};
static Past g_past;
static thread_local ID3D12Resource *tl_past = nullptr;
static bool past_wanted()
{
	return g_past.on.load(std::memory_order_relaxed) && !g_past.broken.load(std::memory_order_relaxed) && active();
}

struct PastSeen
{
	int pos[3];
	float q[4], fov, aspect, look[LOOK_CHOSEN], lens[3];
	UINT x, y;
};
static int past_still(const MvSettings &s, bool camera, const int *pos, const float *q, float fov, float aspect,
	const float *lens, UINT x, UINT y, ULONGLONG now)
{
	static PastSeen was = {};
	static ULONGLONG at = 0;
	static int calm = 0;
	PastSeen is = {};
	memcpy(is.pos, pos, 12);
	memcpy(is.q, q, 16);
	is.fov = fov;
	is.aspect = aspect;
	memcpy(is.look, s.look[0], sizeof is.look);
	memcpy(is.lens, lens, 12);
	is.x = x;
	is.y = y;
	bool same = camera && now - at < 1000 && x == was.x && y == was.y && !memcmp(is.look, was.look, sizeof is.look) &&
		fabsf(is.fov - was.fov) < 1e-3f && fabsf(is.aspect - was.aspect) < 1e-4f;
	for (int i = 0; i < 3; ++i)
		same =
			same && abs(is.pos[i] - was.pos[i]) < 3 && fabsf(is.lens[i] - was.lens[i]) <= 0.005f * fabsf(was.lens[i]);
	for (int i = 0; i < 4; ++i) same = same && fabsf(is.q[i] - was.q[i]) < 1e-5f;
	at = now;
	if (!same)
	{
		was = is;
		calm = 0;
		return 0;
	}
	return calm < 100 ? ++calm : calm;
}

static void past_frame()
{
	Past &p = g_past;
	if (!past_wanted() || g_photo.running())
	{
		p.again = true;
		return;
	}
	if (p.asked.load(std::memory_order_relaxed)) return;
	const unsigned grid = p.grid.load();
	const UINT x = grid >> 16, y = grid & 0xffff;
	const ULONGLONG now = GetTickCount64();
	const UINT64 room = (UINT64)x * 32 * y * 32;
	if (!x || !y || room > 64ull << 20) return;
	p.used = now;
	p.need = room * 4 + 16;
	MvSettings s;
	auto cam = g_live.cam;
	float lens[3];
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		s = g_mv;
		cam = g_live.cam;
		const DofInfo d = g_live.dof;
		FocusOn on;
		const bool seen = now - cam.at < 500 && cam.fov > 0.5f && cam.fov < 170 && cam.aspect > 0.2f && cam.aspect < 8;
		lens[0] = seen ? photo_focus(s, d, cam.pos, cam.q, cam.fov, cam.aspect, on) : d.focus;
		lens[1] = lens_coc(s, d);
		lens[2] = sharp_zone(s, d);
		if (!seen) cam.at = 0;
	}
	const int calm =
		past_still(s, cam.at != 0 && !p.again.exchange(false), cam.pos, cam.q, cam.fov, cam.aspect, lens, x, y, now);
	const bool fits = p.buf.load(std::memory_order_acquire) && p.size.load() >= p.need.load();
	const bool still = p.ran && fits && calm > 3;
	g_pastStill = still ? 1.0f : 0.0f;
	g_pastRoom = fits ? (float)room : 0.0f;
	if (still && calm > 10 && !p.saidStill)
	{
		p.saidStill = true;
		logf("hair: the picture is still, frames are averaged");
	}
	if (fits) p.asked = grid;
}

static bool past_run(ID3D12GraphicsCommandList *cl, Past::Pass &w, ID3D12PipelineState *back, ID3D12Resource *buf,
	UINT x, UINT y, UINT z)
{
	ID3D12PipelineState *twin = w.twin.load(std::memory_order_acquire);
	if (!twin || !back || !buf) return false;
	RootArgs *a = args_of(cl, false);
	if (!a || !a->fresh || !a->rs || a->rs != w.game) return false;
	for (auto &e : a->a)
		if (e.kind == 9) return false;
	o_SetPSO(cl, twin);
	o_RootSig(cl, w.ours);
	put_args(cl, *a);
	o_RootBuf[2](cl, w.extra, buf->GetGPUVirtualAddress());
	o_Dispatch(cl, x, y, z);
	D3D12_RESOURCE_BARRIER b = {};
	b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	b.UAV.pResource = buf;
	cl->ResourceBarrier(1, &b);
	o_SetPSO(cl, back);
	o_RootSig(cl, a->rs);
	put_args(cl, *a);
	return true;
}

static bool past_prep(
	ID3D12GraphicsCommandList *cl, ID3D12PipelineState *orig, ID3D12PipelineState *back, UINT x, UINT y, UINT z)
{
	Past &p = g_past;
	tl_past = nullptr;
	const unsigned grid = (x << 16) | (y & 0xffff), asked = p.asked.exchange(0);
	p.grid = grid;
	p.ran = false;
	if (asked != grid || !past_wanted() || g_photo.running() || z != 1 || p.prep.orig.load() != orig) return false;
	ID3D12Resource *buf = p.buf.load(std::memory_order_acquire);
	if (!past_run(cl, p.prep, back, buf, x, y, z))
	{
		if (p.again = true; !p.saidNo)
		{
			p.saidNo = true;
			logf("hair: root arguments not known, every frame stands alone");
		}
		return false;
	}
	tl_past = buf;
	p.ran = true;
	return true;
}

static bool past_fill(
	ID3D12GraphicsCommandList *cl, ID3D12PipelineState *orig, ID3D12PipelineState *back, UINT x, UINT y, UINT z)
{
	Past &p = g_past;
	ID3D12Resource *buf = tl_past;
	tl_past = nullptr;
	if (!buf || !past_wanted() || g_photo.running() || z != 1 || p.fill.orig.load() != orig ||
		!past_run(cl, p.fill, back, buf, x, y, z))
		return false;
	if (!p.saidOn)
	{
		p.saidOn = true;
		logf("hair: running (%u x %u groups)", x, y);
	}
	return true;
}

template <class C, class R>
static void past_build(ID3D12Device *dev, bool want, const std::string &key, C compile, R retire)
{
	Past &p = g_past;
	p.on = want && !p.broken;
	const ULONGLONG used = p.used.load();
	if (p.buf.load() && (!p.on || GetTickCount64() - used > 10000))
	{
		retire(p.buf.exchange(nullptr));
		p.size = 0;
		p.need = 0;
	}
	if (!p.on) return;
	auto fail = [&](const char *why) {
		logf("hair: %s, every frame stands alone", why);
		p.broken = true;
		p.on = false;
	};
	const UINT64 need = p.need.load();
	if (need > p.size.load() && GetTickCount64() - used < 1000)
	{
		ID3D12Resource *b = light_buffer(dev, need, false);
		if (!b) return fail("no memory");
		if (ID3D12Resource *old = p.buf.exchange(nullptr)) retire(old);
		p.size = need;
		p.buf.store(b, std::memory_order_release);
	}
	ID3D12PipelineState *orig[2] = {};
	ID3D12RootSignature *game[2] = {};
	UINT node[2] = {};
	int field[2] = { 0, 1 };
	const Kind kind[2] = { PREP, FILL };
	{
		std::lock_guard<std::mutex> lk(g_slotMx);
		for (int t = 0; t < kNumTargets; ++t)
			for (int i = 0; i < 2; ++i)
				if (kTargets[t].kind == kind[i] && kTargets[t].field == field[i])
				{
					orig[i] = g_slots[t].orig;
					game[i] = g_slots[t].rootSig;
					node[i] = g_slots[t].nodeMask;
				}
	}
	if (!orig[0] || !orig[1] || !game[0] || !game[1]) return;
	if (p.key == key && p.prep.orig.load() == orig[0] && p.fill.orig.load() == orig[1]) return;
	Past::Pass *to[2] = { &p.prep, &p.fill };
	for (int i = 0; i < 2; ++i)
	{
		Past::Pass &w = *to[i];
		ID3D12RootSignature *sig = w.ours;
		UINT extra = w.extra;
		if (!sig || w.game != game[i]) sig = meter_signature(dev, game[i], node[i], extra, true);
		if (!sig) return fail("signature");
		std::string err;
		ID3DBlob *cs = compile(field[i], kind[i], err);
		if (!cs)
		{
			logf("hair: %s", err.c_str());
			return fail("no shader");
		}
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		d.pRootSignature = sig;
		d.CS = { cs->GetBufferPointer(), cs->GetBufferSize() };
		d.NodeMask = node[i];
		ID3D12PipelineState *q = nullptr;
		const HRESULT hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&q);
		cs->Release();
		if (FAILED(hr)) return fail("pipeline");
		w.orig = nullptr;
		if (ID3D12PipelineState *old = w.twin.exchange(nullptr)) retire(old);
		w.ours = sig;
		w.extra = extra;
		w.game = game[i];
		w.twin.store(q, std::memory_order_release);
		w.orig = orig[i];
	}
	p.key = key;
	logf("hair: ready");
}
