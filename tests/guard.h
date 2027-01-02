#pragma once
#include <algorithm>
#include <cstdarg>
#include <set>
#include <span>
namespace guard
{
constexpr UINT64 kTail = 65536;
constexpr UINT kCopyTo = D3D12_RESOURCE_STATE_COPY_DEST, kCopyFrom = D3D12_RESOURCE_STATE_COPY_SOURCE,
			   kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr UINT kAnyRead =
	D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | kCopyFrom;
constexpr UINT kRootNeeds[3] = { D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
	D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, kWrite };
struct Resource
{
	std::string name;
	D3D12_RESOURCE_DESC desc;
	bool buffer, padded, dirty;
	D3D12_GPU_VIRTUAL_ADDRESS va;
	std::vector<UINT> state;
};
struct Root
{
	int kind;
	D3D12_GPU_VIRTUAL_ADDRESS va;
};
static std::map<ID3D12Resource *, Resource> g_known;
static std::set<std::string> g_wrong;
static std::map<UINT, Root> g_roots;
static struct
{
	ID3D12Device *device;
	ID3D12CommandQueue *queue;
	ID3D12CommandAllocator *memory;
	ID3D12GraphicsCommandList *list;
} g_own = {};
static bool g_on = false;
static int g_calls = 0;

static void wrong(const char *format, ...)
{
	char s[300];
	va_list a;
	va_start(a, format);
	vsnprintf(s, sizeof s, format, a);
	va_end(a);
	if (g_wrong.insert(s).second) puts(s), fflush(stdout);
}

static Resource *known(ID3D12Resource *p, const char *call)
{
	auto i = g_known.find(p);
	if (i != g_known.end()) return &i->second;
	wrong("%s: unknown resource", call);
	return nullptr;
}

static void expect(ID3D12Resource *p, UINT sub, UINT need, const char *call)
{
	Resource *r = known(p, call);
	if (!r) return;
	if (sub >= r->state.size()) return wrong("%s: %s has no part %u", call, r->name.c_str(), sub);
	UINT &is = r->state[sub];
	if (!is && (r->buffer || !(need & ~(kAnyRead | kCopyTo)))) is = need;
	if ((is & need) != need) wrong("%s: %s part %u is in state 0x%x, needs 0x%x", call, r->name.c_str(), sub, is, need);
}

static void barrier(ID3D12GraphicsCommandList *, UINT n, const D3D12_RESOURCE_BARRIER *list)
{
	for (const auto &b : std::span(list, n))
	{
		if (b.Type == D3D12_RESOURCE_BARRIER_TYPE_UAV)
		{
			for (auto &[p, r] : g_known)
				if (!b.UAV.pResource || b.UAV.pResource == p) r.dirty = false;
			continue;
		}
		const auto &t = b.Transition;
		Resource *r = known(t.pResource, "barrier");
		if (!r) continue;
		if (t.StateBefore == t.StateAfter) wrong("barrier: %s changes nothing", r->name.c_str());
		r->dirty = false;
		for (UINT s = 0; s < r->state.size(); ++s)
			if (t.Subresource == s || t.Subresource == D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES)
			{
				UINT &is = r->state[s];
				if (is != (UINT)t.StateBefore && (is || !r->buffer))
					wrong(
						"barrier: %s part %u is in state 0x%x, not 0x%x", r->name.c_str(), s, is, (UINT)t.StateBefore);
				is = t.StateAfter;
			}
	}
}

static void layout(const D3D12_TEXTURE_COPY_LOCATION &buffer, const D3D12_TEXTURE_COPY_LOCATION &texture)
{
	Resource *b = known(buffer.pResource, "copy"), *t = known(texture.pResource, "copy");
	if (!b || !t) return;
	const auto &at = buffer.PlacedFootprint;
	const auto &f = at.Footprint;
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT want;
	UINT rows;
	UINT64 row;
	g_own.device->GetCopyableFootprints(&t->desc, texture.SubresourceIndex, 1, 0, &want, &rows, &row, nullptr);
	const std::pair<bool, const char *> checks[] = { { f.RowPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT,
														 "row pitch not aligned" },
		{ at.Offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, "offset not aligned" },
		{ row > f.RowPitch, "rows overlap" },
		{ at.Offset + (UINT64)f.RowPitch * (f.Height - 1) + row > b->desc.Width, "past the end of the buffer" },
		{ f.Width != want.Footprint.Width || f.Height != want.Footprint.Height || f.Format != want.Footprint.Format,
			"size or format differs" } };
	for (auto &[bad, what] : checks)
		if (bad) wrong("copy: %s and %s part %u: %s", b->name.c_str(), t->name.c_str(), texture.SubresourceIndex, what);
}

static void copy_texture(ID3D12GraphicsCommandList *, const D3D12_TEXTURE_COPY_LOCATION *to, UINT, UINT, UINT,
	const D3D12_TEXTURE_COPY_LOCATION *from, const D3D12_BOX *)
{
	auto placed = [](auto *l) { return l->Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; };
	expect(to->pResource, placed(to) ? 0 : to->SubresourceIndex, kCopyTo, "copy");
	expect(from->pResource, placed(from) ? 0 : from->SubresourceIndex, kCopyFrom, "copy");
	if (placed(to))
		layout(*to, *from);
	else if (placed(from))
		layout(*from, *to);
}

static void copy_buffer(
	ID3D12GraphicsCommandList *, ID3D12Resource *to, UINT64 toAt, ID3D12Resource *from, UINT64 fromAt, UINT64 size)
{
	expect(to, 0, kCopyTo, "copy");
	expect(from, 0, kCopyFrom, "copy");
	for (auto &[p, end] : { std::pair(to, toAt + size), std::pair(from, fromAt + size) })
		if (Resource *r = known(p, "copy"); r && end > r->desc.Width)
			wrong("copy: past the end of %s", r->name.c_str());
}

static void signature(ID3D12GraphicsCommandList *, ID3D12RootSignature *) { g_roots.clear(); }
template <int Kind> static void root_buffer(ID3D12GraphicsCommandList *, UINT i, D3D12_GPU_VIRTUAL_ADDRESS va)
{
	g_roots[i] = { Kind, va };
}

static void dispatch(ID3D12GraphicsCommandList *, UINT x, UINT y, UINT z)
{
	if (!x || !y || !z) wrong("dispatch: empty");
	for (auto &[slot, root] : g_roots)
	{
		const auto va = root.va;
		auto i = std::find_if(g_known.begin(), g_known.end(),
			[&](auto &k) { return k.second.buffer && va - k.second.va < k.second.desc.Width; });
		if (i == g_known.end())
		{
			wrong("dispatch: root buffer %u points nowhere", slot);
			continue;
		}
		expect(i->first, 0, kRootNeeds[root.kind], "dispatch");
		if (kRootNeeds[root.kind] != kWrite) continue;
		if (i->second.dirty)
			wrong("dispatch: no barrier since the last one that could write to %s", i->second.name.c_str());
		i->second.dirty = true;
	}
}

static void draw(ID3D12GraphicsCommandList *cl, UINT, UINT, UINT, UINT)
{
	if (tl_rt.list.holds(cl) && tl_rt.to.res)
		expect(tl_rt.to.res, tl_rt.to.mip, D3D12_RESOURCE_STATE_RENDER_TARGET, "draw");
}

static void execute(ID3D12CommandQueue *, UINT, ID3D12CommandList *const *)
{
	for (auto &[p, r] : g_known)
	{
		r.dirty = false;
		if (r.padded) r.state[0] = D3D12_RESOURCE_STATE_COMMON;
	}
}

static HRESULT(STDMETHODCALLTYPE *o_Create)(ID3D12Device *, const D3D12_HEAP_PROPERTIES *, D3D12_HEAP_FLAGS,
	const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE *, REFIID, void **);
static HRESULT STDMETHODCALLTYPE create(ID3D12Device *d, const D3D12_HEAP_PROPERTIES *heap, D3D12_HEAP_FLAGS flags,
	const D3D12_RESOURCE_DESC *desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear, REFIID id, void **out)
{
	const bool buffer = desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER,
			   padded = g_on && buffer && heap->Type == D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC larger = *desc;
	if (padded) larger.Width += kTail;
	const HRESULT hr = o_Create(d, heap, flags, &larger, state, clear, id, out);
	if (!g_on || FAILED(hr)) return hr;
	auto *p = (ID3D12Resource *)*out;
	if (buffer) p->AddRef();
	char name[80];
	snprintf(name, sizeof name, "%s %llu x %u, format %d", buffer ? "buffer" : "texture",
		(unsigned long long)desc->Width, desc->Height, (int)desc->Format);
	g_known[p] = { name, *desc, buffer, padded, false, buffer ? p->GetGPUVirtualAddress() : 0,
		std::vector<UINT>(buffer ? 1 : desc->MipLevels * desc->DepthOrArraySize, state) };
	return hr;
}

template <auto Check> struct Watch;
template <class... A, void (*Check)(A...)> struct Watch<Check>
{
	static inline void(STDMETHODCALLTYPE *real)(A...) = nullptr;
	static void STDMETHODCALLTYPE call(A... a)
	{
		if (g_on) ++g_calls, Check(a...);
		real(a...);
	}
	static bool on(void *target, const char *name) { return hook(target, (void *)call, (void **)&real, name); }
	static void over(decltype(real) &original)
	{
		real = original;
		original = call;
	}
};

static void install(ID3D12Device *d)
{
	g_own.device = d;
	D3D12_COMMAND_QUEUE_DESC q = {};
	d->CreateCommandQueue(&q, __uuidof(ID3D12CommandQueue), (void **)&g_own.queue);
	d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&g_own.memory);
	d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_own.memory, nullptr, __uuidof(ID3D12GraphicsCommandList),
		(void **)&g_own.list);
	g_on = hook(vfunc(d, 27), (void *)create, (void **)&o_Create, "CreateCommittedResource") &&
		Watch<execute>::on(vfunc(g_own.queue, 10), "ExecuteCommandLists") &&
		Watch<copy_buffer>::on(vfunc(g_own.list, 15), "CopyBufferRegion") &&
		Watch<copy_texture>::on(vfunc(g_own.list, 16), "CopyTextureRegion") &&
		Watch<barrier>::on(vfunc(g_own.list, 26), "ResourceBarrier");
	Watch<signature>::over(o_RootSig);
	Watch<root_buffer<0>>::over(o_RootBuf[0]);
	Watch<root_buffer<1>>::over(o_RootBuf[1]);
	Watch<root_buffer<2>>::over(o_RootBuf[2]);
	Watch<dispatch>::over(o_Dispatch);
	Watch<draw>::over(o_Draw);
}

static void check_tails()
{
	if (FAILED(g_own.device->GetDeviceRemovedReason())) return wrong("the device was removed");
	std::vector<std::pair<ID3D12Resource *, Resource *>> all;
	for (auto &[p, r] : g_known)
		if (r.padded) all.push_back({ p, &r });
	if (all.empty()) return;
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = D3D12_HEAP_TYPE_READBACK;
	D3D12_RESOURCE_DESC desc = all[0].second->desc;
	desc.Width = all.size() * kTail;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;
	ID3D12Resource *back = nullptr;
	g_own.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
		__uuidof(ID3D12Resource), (void **)&back);
	for (size_t i = 0; i < all.size(); ++i)
		g_own.list->CopyBufferRegion(back, i * kTail, all[i].first, all[i].second->desc.Width, kTail);
	g_own.list->Close();
	ID3D12CommandList *l = g_own.list;
	g_own.queue->ExecuteCommandLists(1, &l);
	ID3D12Fence *done = nullptr;
	g_own.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&done);
	g_own.queue->Signal(done, 1);
	while (!done->GetCompletedValue()) Sleep(0);
	uint8_t *m = nullptr;
	back->Map(0, nullptr, (void **)&m);
	for (size_t i = 0; i < all.size(); ++i)
		if (const auto n = kTail - std::count(m + i * kTail, m + (i + 1) * kTail, 0))
			wrong("shader: %d bytes written past the end of %s", (int)n, all[i].second->name.c_str());
}

static bool report()
{
	if (!g_on) wrong("the checker is not running");
	g_on = false;
	check_tails();
	const bool ok = g_wrong.empty();
	printf("%s  %d Direct3D calls and the ends of the buffers\n", ok ? "ok  " : "FAIL", g_calls);
	return ok;
}
} // namespace guard
