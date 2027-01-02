#pragma once

#include "../base/Log.h"
#include "../lens/Focus.h"
#include "SeeThrough.h"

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
#embed "../shaders/picture.hlsl"
	,
#embed "../shaders/light.hlsl"
	, 0
};

struct LightGpu
{
	PictureShader shader;
	ID3D12Resource *pic = nullptr, *sum = nullptr, *grid = nullptr;
	uint8_t *gridCpu = nullptr;
	UINT64 picSize = 0, sumSize = 0;

	int last = -1;
	std::atomic<ULONGLONG> used{ 0 };
	bool filled = false;
};
static LightGpu g_light;
static std::mutex g_lightMx;

static bool light_build(ID3D12Device *dev, PFN_Compile compile)
{
	const bool ok = build_picture_shader(dev, compile,
		{ "light", kLightShader, "uint Mode, First, GridAt; float Reach;", 8,
			{ root_buffer(D3D12_ROOT_PARAMETER_TYPE_UAV, 0), root_buffer(D3D12_ROOT_PARAMETER_TYPE_UAV, 1),
				root_buffer(D3D12_ROOT_PARAMETER_TYPE_SRV, 0) } },
		g_light.shader);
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

struct LightFrame
{
	int index = -1;
	MvSettings set;
	DofInfo dof;
};
static LightFrame light_frame()
{
	std::lock_guard<std::mutex> lk(g_mvMx);
	LightFrame f{ -1, g_mv, g_live.dof };
	f.index = photo_frame_locked();
	return f;
}

static UINT64 sum_bytes(const Picture &p) { return (UINT64)p.width * p.height * 56; }
static const char *make_light_buffers(const Picture &to, int index)
{
	LightGpu &gpu = g_light;
	if (gpu.picSize == to.bytes() && gpu.sumSize == sum_bytes(to) && gpu.grid) return nullptr;
	if (index > 0) return "picture size changed";
	light_drop();
	ID3D12Device *dev = g_device.load();
	gpu.pic = light_buffer(dev, to.bytes(), false);
	gpu.sum = light_buffer(dev, sum_bytes(to), false);
	gpu.grid = light_buffer(dev, kGridBytes * kFrames, true);
	gpu.sumSize = sum_bytes(to);
	gpu.filled = false;
	if (!gpu.pic || !gpu.sum || !gpu.grid || FAILED(gpu.grid->Map(0, nullptr, (void **)&gpu.gridCpu)))
		return "no memory";
	gpu.picSize = to.bytes();
	return nullptr;
}

enum LightMode { kAddSharpness, kAddBehind, kAddSharp, kAddFront, kShowSum };
constexpr SeePart kSeePartOf[] = { kBehindPart, kBehindPart, kSharpPart, kFrontPart };
class LightPass
{
  public:
	LightPass(ID3D12GraphicsCommandList *cl, const Picture &to, const LightFrame &frame) : cl(cl), to(to)
	{
		const bool shown = frame.index == kShow;
		const float texels = lens_texels(frame.set, frame.dof) * frame.dof.ndcPerTexel;
		const float reach = frame.set.calm && shown ? kReach * 0.5f * to.height * texels : 0;
		const uint32_t grid = (frame.index < kFrames ? frame.index : 0) * kGridBytes;
		const uint32_t c[8] = { to.width, to.height, to.pitch, (uint32_t)to.format, 0, frame.index == 0, grid,
			std::bit_cast<uint32_t>(reach) };
		memcpy(constants, c, sizeof c);
		change_states(cl, { { pic, COMMON, COPY_TO }, { sum, COMMON, ACCESS } });
	}

	void add(LightMode mode)
	{
		change_states(cl, { { to.texture, TARGET, COPY_FROM } });
		copy_picture(cl, to, pic, false);
		change_states(cl, { { to.texture, COPY_FROM, TARGET }, { pic, COPY_TO, ACCESS }, { sum, ACCESS, ACCESS } });
		if (mode != kAddSharpness) see_over(cl, to, pic, kSeePartOf[mode]);
		run(mode);
		change_states(cl, { { pic, ACCESS, COPY_TO } });
	}

	void show()
	{
		change_states(cl, { { pic, COPY_TO, ACCESS }, { sum, ACCESS, ACCESS } });
		run(kShowSum);
		change_states(cl, { { pic, ACCESS, COPY_FROM }, { to.texture, TARGET, COPY_TO } });
		copy_picture(cl, to, pic, true);
		change_states(cl, { { to.texture, COPY_TO, TARGET }, { pic, COPY_FROM, COMMON }, { sum, ACCESS, COMMON } });
	}

  private:
	ID3D12GraphicsCommandList *cl;
	const Picture &to;
	ID3D12Resource *pic = g_light.pic, *sum = g_light.sum;
	uint32_t constants[8];

	void run(LightMode mode)
	{
		constants[4] = mode;
		o_SetPSO(cl, g_light.shader.cs.load());
		o_RootSig(cl, g_light.shader.rs);
		o_Consts(cl, 0, 8, constants, 0);
		o_RootBuf[2](cl, 1, pic->GetGPUVirtualAddress());
		o_RootBuf[2](cl, 2, sum->GetGPUVirtualAddress());
		o_RootBuf[1](cl, 3, g_light.grid->GetGPUVirtualAddress());
		o_Dispatch(cl, (to.width + 15) / 16, (to.height + 15) / 16, 1);
	}
};

static bool give_up_light(int index, const char *why)
{
	logf("light: frame %d: %s, photo averaged the old way", index, why);
	g_photo.lightFailed = true;
	g_photo.lightFrames = 0;
	if (++g_lightFails >= 3) g_lightBroken = true;
	return false;
}
static void start_light(const LightFrame &frame, const Picture &to)
{
	light_grids(frame.set, g_light.gridCpu);
	if (GetTickCount64() - g_light.used.load() > 2000)
		logf("light: averaging real light, %u x %u, format %d, memory %llu MB", to.width, to.height, (int)to.format,
			(to.bytes() + sum_bytes(to)) >> 20);
}
static void note_light(int index)
{
	if (index != g_photo.lightFrames.exchange(index + 1) && index)
		logf("light: frame %d came after %d", index, g_light.last);
	if (index + 1 == kLens) g_lightFails = 0;
	g_light.last = index;
}

static bool light_draw(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *const part[4], ID3D12PipelineState *whole,
	DXGI_FORMAT format, const DrawCall &draw)
{
	static constexpr int kPartOf[4] = { 3, 0, 1, 2 };
	std::lock_guard<std::mutex> lk(g_lightMx);
	const LightFrame frame = light_frame();
	const int n = frame.index;
	if (n < 0 || g_photo.lightFailed) return false;
	if (n == 0)
	{
		g_photo.lightFrames = 0;
		g_light.last = -1;
	}
	else if (!g_photo.lightFrames)
		return false;

	Picture to;
	const RootArgs *args = args_of(cl, false);
	const char *problem = find_picture(cl, format, to);
	if (!problem) problem = check_args(args);
	if (!problem) problem = make_light_buffers(to, n);
	if (problem) return give_up_light(n, problem);
	if (n == 0) start_light(frame, to);
	g_light.used = GetTickCount64();
	see_taken(cl, to);

	const bool known = n > 0 && (n == g_light.last || n == kShow);
	LightPass pass(cl, to, frame);
	for (int k = 0; k < 4 && !known; ++k)
	{
		o_SetPSO(cl, part[kPartOf[k]]);
		o_Draw(cl, draw.vertices, draw.instances, draw.firstVertex, draw.firstInstance);
		pass.add((LightMode)k);
	}
	pass.show();
	give_back(cl, *args, whole);
	if (!known) note_light(n);
	return true;
}
