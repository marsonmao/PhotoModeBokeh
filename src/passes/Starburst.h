#pragma once

#include "Light.h"

static const char kStarShader[] = {
#embed "../shaders/picture.hlsl"
	,
#embed "../shaders/starburst.hlsl"
	, 0
};
static const char kStarInputs[] = "uint SmallW, SmallH, Scale, Mode, Steep; float Slope, Amount;";

struct StarGpu
{
	PictureShader shader;
	ID3D12Resource *pic = nullptr, *lamps = nullptr, *rays = nullptr, *sum = nullptr, *blocks = nullptr;
	UINT64 size = 0;
	ULONGLONG used = 0;
	bool broken = false;
};
static StarGpu g_stars;
static std::mutex g_starMx;

struct StarLine
{
	uint32_t steep;
	float slope;
};
static std::vector<StarLine> star_lines(const Settings &s)
{
	std::vector<StarLine> lines;
	const double turn = 6.283185307179586 / s.blades, first = s.bladeRotation * 0.017453292519943 + turn / 2;
	for (int i = 0; i < (s.blades % 2 ? s.blades : s.blades / 2); ++i)
	{
		const double x = cos(first + i * turn) / (1 - 0.5 * s.anamorphic), y = sin(first + i * turn);
		const bool steep = fabs(y) > fabs(x);
		lines.push_back({ steep, (float)(steep ? x / y : y / x) });
	}
	return lines;
}
constexpr float kStarLight = 4.6e-6f;
static float star_amount(const Settings &s, const DofInfo &dof, UINT smallHeight, size_t lines)
{
	return s.starburst * kStarLight / dof.farSlope * smallHeight / (2 * lines);
}
static bool stars_wanted(const Settings &s) { return s.starburst > 0 && s.blades >= 5; }

static bool stars_build(ID3D12Device *dev, PFN_Compile compile)
{
	const auto UAV = D3D12_ROOT_PARAMETER_TYPE_UAV;
	const bool ok = build_picture_shader(dev, compile,
		{ "starburst", kStarShader, kStarInputs, 11,
			{ root_buffer(UAV, 0), root_buffer(UAV, 1), root_buffer(UAV, 2), root_buffer(UAV, 3),
				root_buffer(UAV, 4) } },
		g_stars.shader);
	g_stars.broken = !ok;
	return ok;
}
static void stars_drop()
{
	for (ID3D12Resource **buffer : { &g_stars.pic, &g_stars.lamps, &g_stars.rays, &g_stars.sum, &g_stars.blocks })
		retire(std::exchange(*buffer, nullptr), 2000);
	g_stars.size = 0;
}
static void stars_idle()
{
	std::lock_guard<std::mutex> lk(g_starMx);
	if (g_stars.size && GetTickCount64() - g_stars.used > 10000) stars_drop();
}

class StarPass
{
  public:
	StarPass(ID3D12GraphicsCommandList *cl, const Picture &to) : cl(cl), to(to)
	{
		const uint32_t scale = std::max(1u, (to.height + 360) / 720);
		c = { to.width, to.height, to.pitch, (uint32_t)to.format, to.width / scale, to.height / scale, scale };
	}

	const char *make_buffers()
	{
		StarGpu &g = g_stars;
		const UINT64 pixel = 8, small = pixel * c.smallW * c.smallH, longest = std::max(c.smallW, c.smallH);
		const UINT64 size = to.bytes() + small;
		if (g.size == size) return nullptr;
		stars_drop();
		ID3D12Device *dev = g_device.load();
		g.pic = light_buffer(dev, to.bytes(), false);
		g.lamps = light_buffer(dev, small, false);
		g.rays = light_buffer(dev, pixel * longest * line_count(), false);
		g.sum = light_buffer(dev, small, false);
		g.blocks = light_buffer(dev, kBlockBytes * blocks(longest) * line_count(), false);
		if (!g.pic || !g.lamps || !g.rays || !g.sum || !g.blocks) return "no memory";
		g.size = size;
		logf("starburst: %u x %u, stars at 1/%u", to.width, to.height, c.scale);
		return nullptr;
	}

	void draw(const Settings &set, const DofInfo &dof)
	{
		const StarGpu &g = g_stars;
		const std::vector<StarLine> lines = star_lines(set);
		c.amount = star_amount(set, dof, c.smallH, lines.size());
		change_states(cl, { { to.texture, TARGET, COPY_FROM }, { g.pic, COMMON, COPY_TO } });
		copy_picture(cl, to, g.pic, false);
		change_states(cl, { { to.texture, COPY_FROM, COPY_TO }, { g.pic, COPY_TO, ACCESS } });
		change_states(cl,
			{ { g.lamps, COMMON, ACCESS }, { g.rays, COMMON, ACCESS }, { g.sum, COMMON, ACCESS },
				{ g.blocks, COMMON, ACCESS } });
		run(kShrink, across(c.smallW), across(c.smallH));
		for (const StarLine &line : lines)
		{
			c.line = line;
			const UINT along = blocks(line.steep ? c.smallH : c.smallW);
			run(kMeasure, line_count() / 64 + 1, along);
			run(kJoin, line_count() / 64 + 1, 2);
			run(kSweep, line_count() / 64 + 1, along);
			run(kGather, across(c.smallW), across(c.smallH));
		}
		run(kShow, across(to.width), across(to.height));
		change_states(cl,
			{ { g.lamps, ACCESS, COMMON }, { g.rays, ACCESS, COMMON }, { g.sum, ACCESS, COMMON },
				{ g.blocks, ACCESS, COMMON } });
		change_states(cl, { { g.pic, ACCESS, COPY_FROM } });
		copy_picture(cl, to, g.pic, true);
		change_states(cl, { { to.texture, COPY_TO, TARGET }, { g.pic, COPY_FROM, COMMON } });
	}

  private:
	enum Mode : uint32_t { kShrink, kMeasure, kJoin, kSweep, kGather, kShow };
	struct Constants
	{
		uint32_t width, height, pitch, format, smallW, smallH, scale;
		Mode mode;
		StarLine line;
		float amount;
	};
	ID3D12GraphicsCommandList *cl;
	const Picture &to;
	Constants c;

	static constexpr UINT kBlock = 64, kBlockBytes = 2 * 5 * 12;
	static UINT blocks(UINT64 steps) { return (UINT)((steps + kBlock - 1) / kBlock); }
	static UINT across(UINT pixels) { return (pixels + 7) / 8; }
	UINT line_count() const { return c.smallW + c.smallH + 2; }

	void run(Mode mode, UINT x, UINT y)
	{
		const StarGpu &g = g_stars;
		c.mode = mode;
		o_SetPSO(cl, g.shader.cs.load());
		o_RootSig(cl, g.shader.rs);
		o_Consts(cl, 0, sizeof c / 4, &c, 0);
		UINT i = 0;
		for (ID3D12Resource *buffer : { g.pic, g.lamps, g.rays, g.sum, g.blocks })
			o_RootBuf[2](cl, ++i, buffer->GetGPUVirtualAddress());
		o_Dispatch(cl, x, y, 1);
		change_states(cl,
			{ { g.pic, ACCESS, ACCESS }, { g.lamps, ACCESS, ACCESS }, { g.rays, ACCESS, ACCESS },
				{ g.sum, ACCESS, ACCESS }, { g.blocks, ACCESS, ACCESS } });
	}
};

static void stars_draw(ID3D12GraphicsCommandList *cl, ID3D12PipelineState *twin, DXGI_FORMAT format)
{
	MvSettings set;
	DofInfo dof;
	{
		std::lock_guard<std::mutex> lk(g_mvMx);
		set = g_mv;
		dof = g_live.dof;
	}
	std::lock_guard<std::mutex> lk(g_starMx);
	if (!stars_wanted(set) || g_stars.broken || !g_stars.shader.cs.load() || !(dof.farSlope > 0)) return;
	Picture to;
	const RootArgs *args = args_of(cl, false);
	const char *problem = find_picture(cl, format, to);
	if (!problem) problem = check_args(args);
	if (problem)
	{
		static std::atomic<bool> told{ false };
		if (!told.exchange(true)) logf("starburst: %s", problem);
		return;
	}
	StarPass pass(cl, to);
	if (const char *why = pass.make_buffers())
	{
		logf("starburst: %s", why);
		g_stars.broken = true;
		return;
	}
	g_stars.used = GetTickCount64();
	pass.draw(set, dof);
	give_back(cl, *args, twin);
}
