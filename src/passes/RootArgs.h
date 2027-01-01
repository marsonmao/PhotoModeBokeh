#pragma once

#include "../base/Log.h"
#include "../game/Commands.h"
#include "../photo/Photo.h"

static std::atomic<bool> g_noteArgs{ false };
static bool noting() { return g_noteArgs.load(std::memory_order_relaxed) || g_photo.running(); }
struct RootArgs
{
	bool fresh;
	ID3D12RootSignature *rs;
	struct Arg
	{
		uint8_t kind, num;
		UINT64 v;
		uint32_t c[16];
	} a[24];
};
constexpr size_t kArgLists = 1024, kArgProbes = 64;
constexpr ULONGLONG kArgOld = 10000;
struct ArgList
{
	std::atomic<ID3D12GraphicsCommandList *> cl;
	std::atomic<ULONGLONG> at;
};
static ArgList g_argLists[kArgLists];
static RootArgs g_args[kArgLists];
static std::mutex g_argMx;
static RootArgs *args_of(ID3D12GraphicsCommandList *cl, bool make)
{
	const size_t first = ((size_t)cl >> 4) * 2654435761u >> 7;
	const ULONGLONG now = GetTickCount64();
	auto find = [&]() -> RootArgs * {
		for (size_t k = 0; k < kArgProbes; ++k)
		{
			const size_t i = (first + k) % kArgLists;
			ID3D12GraphicsCommandList *c = g_argLists[i].cl.load(std::memory_order_acquire);
			if (c == cl)
			{
				g_argLists[i].at.store(now, std::memory_order_relaxed);
				return &g_args[i];
			}
			if (!c) return nullptr;
		}
		return nullptr;
	};
	if (!make) return find();
	std::lock_guard<std::mutex> lk(g_argMx);
	if (RootArgs *e = find()) return e;
	size_t to = kArgLists;
	ULONGLONG oldest = now - kArgOld;
	for (size_t k = 0; k < kArgProbes; ++k)
	{
		const size_t i = (first + k) % kArgLists;
		if (!g_argLists[i].cl.load(std::memory_order_relaxed))
		{
			to = i;
			break;
		}
		const ULONGLONG at = g_argLists[i].at.load(std::memory_order_relaxed);
		if (at < oldest)
		{
			oldest = at;
			to = i;
		}
	}
	if (to == kArgLists)
	{
		static std::atomic<bool> said{ false };
		if (!said.exchange(true)) logf("root arguments: too many command lists at once");
		return nullptr;
	}
	g_args[to].fresh = false;
	g_argLists[to].at.store(now, std::memory_order_relaxed);
	g_argLists[to].cl.store(cl, std::memory_order_release);
	return &g_args[to];
}
static RootArgs *args_note(ID3D12GraphicsCommandList *cl)
{
	RootArgs *e = noting() ? args_of(cl, false) : nullptr;
	return e && e->fresh ? e : nullptr;
}
static void clear_args(RootArgs &e)
{
	for (auto &a : e.a) a.kind = a.num = 0;
	e.rs = nullptr;
}
static void note_arg(ID3D12GraphicsCommandList *cl, UINT i, uint8_t kind, UINT64 v)
{
	if (i >= 24) return;
	if (RootArgs *e = args_note(cl)) e->a[i].kind = kind, e->a[i].v = v;
}
static void note_consts(ID3D12GraphicsCommandList *cl, UINT i, UINT n, const void *p, UINT at)
{
	RootArgs *e = i < 24 ? args_note(cl) : nullptr;
	if (!e) return;
	auto &a = e->a[i];
	if (a.kind != 2)
	{
		a.kind = 2;
		a.num = 0;
	}
	for (UINT k = 0; k < n && at + k < 16; ++k) a.c[at + k] = ((const uint32_t *)p)[k];
	if (at + n > a.num) a.num = (uint8_t)(at + n < 16 ? at + n : 16);
	if (at + n > 16) a.kind = 9;
}
static void(STDMETHODCALLTYPE *o_RootSig)(ID3D12GraphicsCommandList *, ID3D12RootSignature *) = nullptr;
static void STDMETHODCALLTYPE h_RootSig(ID3D12GraphicsCommandList *cl, ID3D12RootSignature *r)
{
	if (RootArgs *a = args_note(cl))
	{
		if (a->rs != r) clear_args(*a);
		a->rs = r;
	}
	o_RootSig(cl, r);
}
static void(STDMETHODCALLTYPE *o_Table)(ID3D12GraphicsCommandList *, UINT, D3D12_GPU_DESCRIPTOR_HANDLE) = nullptr;
static void STDMETHODCALLTYPE h_Table(ID3D12GraphicsCommandList *cl, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h)
{
	note_arg(cl, i, 1, h.ptr);
	o_Table(cl, i, h);
}
static void(STDMETHODCALLTYPE *o_Const)(ID3D12GraphicsCommandList *, UINT, UINT, UINT) = nullptr;
static void STDMETHODCALLTYPE h_Const(ID3D12GraphicsCommandList *cl, UINT i, UINT v, UINT at)
{
	note_consts(cl, i, 1, &v, at);
	o_Const(cl, i, v, at);
}
static void(STDMETHODCALLTYPE *o_Consts)(ID3D12GraphicsCommandList *, UINT, UINT, const void *, UINT) = nullptr;
static void STDMETHODCALLTYPE h_Consts(ID3D12GraphicsCommandList *cl, UINT i, UINT n, const void *p, UINT at)
{
	note_consts(cl, i, n, p, at);
	o_Consts(cl, i, n, p, at);
}
using PFN_RootBuf = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList *, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
static PFN_RootBuf o_RootBuf[3] = {};
template <int K>
static void STDMETHODCALLTYPE h_RootBuf(ID3D12GraphicsCommandList *cl, UINT i, D3D12_GPU_VIRTUAL_ADDRESS v)
{
	note_arg(cl, i, 3 + K, v);
	o_RootBuf[K](cl, i, v);
}
static HRESULT(STDMETHODCALLTYPE *o_Reset)(
	ID3D12GraphicsCommandList *, ID3D12CommandAllocator *, ID3D12PipelineState *) = nullptr;
static HRESULT STDMETHODCALLTYPE h_Reset(
	ID3D12GraphicsCommandList *cl, ID3D12CommandAllocator *a, ID3D12PipelineState *p)
{
	const bool on = noting();
	if (RootArgs *e = args_of(cl, on))
	{
		clear_args(*e);
		e->fresh = on;
	}
	++list_starts(cl);
	return o_Reset(cl, a, p);
}

static void put_args(ID3D12GraphicsCommandList *cl, const RootArgs &r)
{
	for (UINT i = 0; i < 24; ++i)
	{
		const auto &a = r.a[i];
		if (a.kind == 1)
			o_Table(cl, i, { a.v });
		else if (a.kind == 2)
			o_Consts(cl, i, a.num, a.c, 0);
		else if (a.kind >= 3 && a.kind <= 5)
			o_RootBuf[a.kind - 3](cl, i, a.v);
	}
}
