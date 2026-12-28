#pragma once

#include "../base/Log.h"
#include "../lens/Focus.h"
#include "../photo/Photo.h"
#include "../game/Commands.h"
#include "Buffers.h"
#include "RenderTargets.h"
#include "RootArgs.h"

struct LightSum
{
	struct Layer
	{
		float rest[3] = {}, restW = 0, most[3] = {}, mostW = 0, next = 0;
		void add(const float *c, float k)
		{
			const float t = top(c) * k, old = top(most);
			if (t > old)
			{
				for (int i = 0; i < 3; ++i) rest[i] += most[i], most[i] = c[i] * k;
				restW += mostW;
				mostW = k;
				next = old;
			}
			else
			{
				for (int i = 0; i < 3; ++i) rest[i] += c[i] * k;
				restW += k;
				next = fmaxf(next, t);
			}
		}
		bool get(float *c, float around) const
		{
			const float f = fmaxf(fminf(2 * fmaxf(next, around) / fmaxf(top(most), 1e-9f), 1), 1e-4f),
						w = restW + f * mostW;
			for (int i = 0; i < 3; ++i) c[i] = w > 0 ? (rest[i] + f * most[i]) / w : 0;
			return w > 0;
		}
	} back, front;
	float sharp[3] = {}, openW = 0, open = 0, share = 0, all = 0, frontA = 0;
	static float top(const float *c) { return fmaxf(c[0], fmaxf(c[1], fmaxf(c[2], 0))); }
	void add(const float *b, const float *s, const float *f, const float *m, float w)
	{
		const float o = 1 - m[1], q = o * (1 - m[0]) / (1 + top(s)), i = 1 / fmaxf(m[1], 1e-3f),
					c1[3] = { f[0] * i, f[1] * i, f[2] * i };
		back.add(b, w * o * m[2]);
		front.add(c1, w * m[1]);
		for (int c = 0; c < 3; ++c) sharp[c] += s[c] * q;
		frontA += m[1] * w;
		openW += w * o;
		open += o;
		share += o * m[0];
		all += w;
	}
	void get(float *o, float aroundB = 1e30f, float aroundF = 1e30f) const
	{
		float x[3] = {}, b[3];
		const float n = 1 / fmaxf(open, 1e-4f);
		if (back.get(b, aroundB))
		{
			const float k = share * n / (1 + top(b));
			for (int c = 0; c < 3; ++c) x[c] = b[c] * k;
		}
		for (int c = 0; c < 3; ++c) x[c] += sharp[c] * n;
		const float k = openW / all / fmaxf(1 - top(x), 1e-4f);
		front.get(b, aroundF);
		for (int c = 0; c < 3; ++c) o[c] = x[c] * k + b[c] * frontA / all;
	}
};
constexpr float kReach = 0.2f;
static void light_near(const LightSum *l, int W, int H, int x, int y, float reach, float *o)
{
	o[0] = l[y * W + x].back.next;
	o[1] = l[y * W + x].front.next;
	for (int i = 0; i < 16; ++i)
	{
		const float a = i * 0.7853982f + (i > 7 ? 0.4f : 0), r = i > 7 ? reach * 0.5f : reach;
		const int u = x + (int)floorf(cosf(a) * r + 0.5f), v = y + (int)floorf(sinf(a) * r + 0.5f);
		const LightSum &q = l[(v < 0 ? 0 : v >= H ? H - 1 : v) * W + (u < 0 ? 0 : u >= W ? W - 1 : u)];
		o[0] = fmaxf(o[0], q.back.next);
		o[1] = fmaxf(o[1], q.front.next);
	}
}

static const char kLightShader[] = {
#embed "../shaders/light.hlsl"
	, 0
};

struct LightGpu
{
	std::atomic<ID3D12PipelineState *> cs{ nullptr };
	ID3D12RootSignature *rs = nullptr;
	ID3D12Resource *pic = nullptr, *sum = nullptr, *grid = nullptr;
	uint8_t *gridCpu = nullptr;
	UINT64 picSize = 0, sumSize = 0;

	int last = -1;
	std::atomic<ULONGLONG> used{ 0 };
	bool filled = false;
};
static LightGpu g_light;
static std::mutex g_lightMx;

static bool light_build2(ID3D12Device *dev,
	HRESULT(WINAPI *compile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT,
		UINT, ID3DBlob **, ID3DBlob **))
{
	if (g_light.cs.load()) return true;
	ID3DBlob *code = nullptr, *err = nullptr, *sig = nullptr;
	ID3D12PipelineState *cs = nullptr;
	HRESULT hr = compile(kLightShader, sizeof kLightShader - 1, "light", nullptr, nullptr, "main", "cs_5_0",
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
	if (FAILED(hr))
	{
		logf("light: shader failed: %s", err ? (const char *)err->GetBufferPointer() : "?");
		return false;
	}
	D3D12_ROOT_PARAMETER p[4] = {};
	p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	p[0].Constants.Num32BitValues = 8;
	p[1].ParameterType = p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
	p[2].Descriptor.ShaderRegister = 1;
	p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
	D3D12_ROOT_SIGNATURE_DESC rd = { 4, p, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	auto ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(
		GetModuleHandleW(L"d3d12.dll"), "D3D12SerializeRootSignature");
	hr = ser ? ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr) : E_FAIL;
	if (SUCCEEDED(hr))
		hr = dev->CreateRootSignature(
			0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&g_light.rs);
	if (SUCCEEDED(hr))
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC d = {};
		d.pRootSignature = g_light.rs;
		d.CS = { code->GetBufferPointer(), code->GetBufferSize() };
		hr = dev->CreateComputePipelineState(&d, __uuidof(ID3D12PipelineState), (void **)&cs);
	}
	if (sig) sig->Release();
	if (code) code->Release();
	if (FAILED(hr))
	{
		logf("light: setup failed: %08lx", (unsigned long)hr);
		return false;
	}
	g_light.cs = cs;
	return true;
}
template <class F> static bool light_build(ID3D12Device *dev, F compile)
{
	const bool ok = light_build2(dev, compile);
	if (!ok) g_lightBroken = true;
	return ok;
}
static void light_drop()
{
	for (ID3D12Resource **buffer : { &g_light.pic, &g_light.sum, &g_light.grid })
		retire(std::exchange(*buffer, nullptr), 2000);
	g_light.picSize = g_light.sumSize = 0;
	g_light.gridCpu = nullptr;
}
static void light_idle()
{
	std::lock_guard<std::mutex> lk(g_lightMx);
	const ULONGLONG u = g_light.used.load();
	if (!u || g_photo.running() || GetTickCount64() - u < 10000) return;
	light_drop();
	g_light.used = 0;
}

constexpr int kGridBytes = 65 * 37 * 4;
static void light_grids(const MvSettings &s, uint8_t *to)
{
	static CatGrid g;
	static float is[8];
	const float now[8] = { s.gap, (float)s.blades, s.bladeRotation, s.anamorphic, s.discEdge, s.fringe, s.catEye, 1 };
	if (g_light.filled && !memcmp(is, now, sizeof is)) return;
	g_light.filled = true;
	memcpy(is, now, sizeof is);
	for (int n = 0; n < lens_points(s); ++n)
	{
		float w[3];
		lens_weights(s, n, w);
		if (s.catEye > 0) cat_grid(s, n, w, g);
		float *o = (float *)(to + n * kGridBytes);
		for (int j = 0; j <= kGy; ++j)
			for (int i = 0; i <= kGx; ++i) *o++ = s.catEye > 0 ? g.w[j][i][0] : w[0];
	}
}

static bool light_draw(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *const part[4], ID3D12PipelineState *whole,
	DXGI_FORMAT fmt, void(STDMETHODCALLTYPE *setPso)(ID3D12GraphicsCommandList *, ID3D12PipelineState *), UINT vc,
	UINT ic, UINT sv, UINT si)
{
	std::lock_guard<std::mutex> lk(g_lightMx);
	int n = -1;
	MvSettings s;
	DofInfo dof;
	{
		std::lock_guard<std::mutex> l2(g_mvMx);
		if (g_photo.on && g_photo.frames.num)
		{
			const int i = g_photo.frames.num - 1 - g_mv.lag;
			n = g_photo.frames.idx[(i < 0 ? 0 : i) & 63];
		}
		s = g_mv;
		dof = g_live.dof;
	}
	if (n < 0 || g_photo.lightFailed) return false;
	if (n == 0)
	{
		g_photo.lightFrames = 0;
		g_light.last = -1;
	}
	if (n > 0 && !g_photo.lightFrames) return false;
	auto fail = [&](const char *why) {
		logf("light: frame %d: %s, photo averaged the old way", n, why);
		g_photo.lightFailed = true;
		if (++g_lightFails >= 3) g_lightBroken = true;
		g_photo.lightFrames = 0;
		return false;
	};
	if (tl_rt.cl != cl || !tl_rt.rtv) return fail("no render target seen");
	if (tl_rt.pass) return fail("inside a render pass");
	ID3D12Resource *rt = target_now().res;
	if (!rt) return fail("render target unknown");
	if (fmt != DXGI_FORMAT_R16G16B16A16_FLOAT && fmt != DXGI_FORMAT_R11G11B10_FLOAT) return fail("other colour format");
	const D3D12_RESOURCE_DESC d = rt->GetDesc();
	if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1 || d.MipLevels != 1 ||
		d.DepthOrArraySize != 1)
		return fail("unexpected render target");
	RootArgs *args = args_of(cl, false);
	if (!args || !args->fresh) return fail("command list older than the photo");
	for (auto &a : args->a)
		if (a.kind == 9) return fail("too many root constants");
	ID3D12Device *dev = g_device.load();
	const UINT W = (UINT)d.Width, H = d.Height,
			   pitch = (W * (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4) + 255) & ~255u;
	const UINT64 ps = (UINT64)pitch * H, ss = (UINT64)W * H * 56;
	if (g_light.picSize != ps || g_light.sumSize != ss || !g_light.grid)
	{
		if (n > 0) return fail("picture size changed");
		light_drop();
		g_light.pic = light_buffer(dev, ps, false);
		g_light.sum = light_buffer(dev, ss, false);
		g_light.grid = light_buffer(dev, kGridBytes * kFrames, true);
		g_light.picSize = ps;
		g_light.sumSize = ss;
		g_light.filled = false;
		if (!g_light.pic || !g_light.sum || !g_light.grid ||
			FAILED(g_light.grid->Map(0, nullptr, (void **)&g_light.gridCpu)))
		{
			g_light.picSize = 0;
			return fail("no memory");
		}
	}
	if (n == 0) light_grids(s, g_light.gridCpu);
	if (n == 0 && g_light.used.exchange(GetTickCount64()) + 2000 < GetTickCount64())
		logf("light: averaging real light, %u x %u, format %d, memory %llu MB", W, H, (int)fmt, (ps + ss) >> 20);
	g_light.used = GetTickCount64();
	auto turn =
		[&](std::initializer_list<std::tuple<ID3D12Resource *, D3D12_RESOURCE_STATES, D3D12_RESOURCE_STATES>> l) {
			D3D12_RESOURCE_BARRIER b[3] = {};
			UINT k = 0;
			for (auto &[r, x, y] : l)
			{
				if (x == y)
				{
					b[k].Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
					b[k].UAV.pResource = r;
				}
				else
					b[k].Transition = { r, 0, x, y };
				++k;
			}
			cl->ResourceBarrier(k, b);
		};
	const auto RT = D3D12_RESOURCE_STATE_RENDER_TARGET, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE,
			   DST = D3D12_RESOURCE_STATE_COPY_DEST, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
			   COM = D3D12_RESOURCE_STATE_COMMON;
	D3D12_TEXTURE_COPY_LOCATION tex = {}, buf = {};
	tex.pResource = rt;
	tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	buf.pResource = g_light.pic;
	buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	buf.PlacedFootprint.Footprint = { fmt, W, H, 1, pitch };
	const bool again = n > 0 && (n == g_light.last || n == kShow);
	turn({ { g_light.pic, COM, DST }, { g_light.sum, COM, UA } });
	const float reach = s.calm && n == kShow ? kReach * 0.5f * H * lens_texels(s, dof) * dof.ndcPerTexel : 0;
	uint32_t c[8] = { W, H, pitch, (uint32_t)fmt, 0, n == 0, (uint32_t)((n < kFrames ? n : 0) * kGridBytes) };
	memcpy(c + 7, &reach, 4);
	auto bind = [&](uint32_t mode) {
		setPso(cl, g_light.cs.load());
		o_RootSig(cl, g_light.rs);
		o_Consts(cl, 0, 8, c, 0);
		o_Const(cl, 0, mode, 4);
		o_RootBuf[2](cl, 1, g_light.pic->GetGPUVirtualAddress());
		o_RootBuf[2](cl, 2, g_light.sum->GetGPUVirtualAddress());
		o_RootBuf[1](cl, 3, g_light.grid->GetGPUVirtualAddress());
	};
	static const int order[4] = { 3, 0, 1, 2 };
	if (!again)
		for (int k = 0; k < 4; ++k)
		{
			setPso(cl, part[order[k]]);
			o_Draw(cl, vc, ic, sv, si);
			turn({ { rt, RT, SRC } });
			cl->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr);
			turn({ { rt, SRC, RT }, { g_light.pic, DST, UA }, { g_light.sum, UA, UA } });
			bind(k);
			o_Dispatch(cl, (W + 15) / 16, (H + 15) / 16, 1);
			turn({ { g_light.pic, UA, DST } });
		}
	turn({ { g_light.pic, DST, UA }, { g_light.sum, UA, UA } });
	bind(4);
	o_Dispatch(cl, (W + 15) / 16, (H + 15) / 16, 1);
	turn({ { g_light.pic, UA, SRC }, { rt, RT, DST } });
	cl->CopyTextureRegion(&tex, 0, 0, 0, &buf, nullptr);
	turn({ { rt, DST, RT }, { g_light.pic, SRC, COM }, { g_light.sum, UA, COM } });
	setPso(cl, whole);
	if (args->rs)
	{
		o_RootSig(cl, args->rs);
		put_args(cl, *args);
	}
	if (again) return true;
	if (n != g_photo.lightFrames.exchange(n + 1) && n) logf("light: frame %d came after %d", n, g_light.last);
	if (n + 1 == kLens) g_lightFails = 0;
	g_light.last = n;
	return true;
}
