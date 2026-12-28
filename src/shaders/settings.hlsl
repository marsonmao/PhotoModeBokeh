#ifndef FIELD
#define FIELD 1
#endif
#ifndef SAMPLE_COUNT
#define SAMPLE_COUNT 128
#endif
#ifndef RADIUS_SCALE
#define RADIUS_SCALE 4.0
#endif
#ifndef MAX_RADIUS
#define MAX_RADIUS 80.0
#endif
#ifndef HIGHLIGHTS
#define HIGHLIGHTS 1.0
#endif
#ifndef BLADES
#define BLADES 0
#endif
#ifndef BLADE_ROT
#define BLADE_ROT 0.0
#endif
#ifndef EDGE_SOFT
#define EDGE_SOFT 0.5
#endif

#ifndef LENS_COC
#define LENS_COC 0
#endif
#ifndef SMALL_BLUR
#define SMALL_BLUR 1.25
#endif
#ifndef FILL_CELL
#define FILL_CELL 1.25
#endif
#define FILL_RINGS 4
#ifndef BEHIND_NEAR
#define BEHIND_NEAR 16.0
#endif
#ifndef BEHIND_CALM
#define BEHIND_CALM 8.0
#define BEHIND_FEW 0.3
#define BEHIND_RINGS 8
#endif
#define BEHIND_UNIT 16.0
#if !LENS_COC
#define HAIR 1
#else
#define HAIR 0
#endif
#define FRONT_FROM 1.3
#if HISTORY
#define MASK_LOOP [loop]
#else
#define MASK_LOOP [unroll]
#endif

#ifndef CAT_EYE
#define CAT_EYE 0.0
#endif
#ifndef ANAMORPHIC
#define ANAMORPHIC 0.0
#endif
#ifndef DISC_EDGE
#define DISC_EDGE 0.0
#endif
#ifndef FRINGE
#define FRINGE 0.0
#endif
#ifndef POINTS
#define POINTS 25
#endif
#ifndef CELLS
#define CELLS 0
#endif
#ifndef GAP
#define GAP 0.5
#endif
#ifndef UNSEEN
#define UNSEEN 0.25
#endif
#ifndef MOVE
#define MOVE 1.0
#endif
#ifndef LOOK_EDGE
#define LOOK_EDGE 0.0
#endif
#ifndef FOCUS_SHARP
#define FOCUS_SHARP 0.2
#endif
#ifndef FOCUS_VIEW
#define FOCUS_VIEW 0
#endif

#if SAMPLE_COUNT >= 128
#define RINGS 6
#elif SAMPLE_COUNT >= 96
#define RINGS 5
#else
#define RINGS 4
#endif
#define RING_TAPS (1 + 3 * RINGS * (RINGS + 1))

#define GOLDEN_ANGLE 2.39996323
#define TWO_PI 6.28318531
#define PI 3.14159265

cbuffer COM : register(b6, space0)
{
	float4 g_c0;
	float4 g_c1;
	float4 g_c2;
	float2 g_c3;
	float4 g_look[4];
};
#define TEXEL g_c0.xy
#define HALF_TEXEL g_c0.zw
#define MAX_COC g_c2.x
#define COC_TEXELS g_c2.y
#define USED_PART g_c3.xy
#define GAME_NEAR_SLOPE g_c1.x
#define GAME_NEAR_LIMIT g_c1.y
#define GAME_FAR_SLOPE g_c1.z
#define GAME_FAR_LIMIT g_c1.w
#define OWN_LENS (g_c2.w < 0.0)
#define SHIFT float2(g_c1.x, g_c1.w)
#define LENS_FOCUS g_c1.y
#define LENS_BLUR g_c1.z
#define ZONE g_c2.z
#define LENS_FRAME max(-g_c2.w - 1.0, 0.0)
#define LOOK_FOCUS_VIEW (g_look[3].x > 0.5)
#define PHOTO_HELD g_look[3].y
#define HAIR_STILL (g_look[3].y > 0.0)
#define HAIR_ROOM g_look[3].z
#define LOOK_VALID (g_look[3].w == 1.0)

static float Strength = RADIUS_SCALE, MaxRadius = MAX_RADIUS, Highlights = HIGHLIGHTS;
static int Blades = BLADES;
static float BladeRot = BLADE_ROT, Anamorphic = ANAMORPHIC, CatEye = CAT_EYE;
static float DiscEdge = DISC_EDGE, Fringe = FRINGE, LookEdge = LOOK_EDGE, Gap = GAP;
static float Move = MOVE;
#if LENS_COC
bool LikeLive() { return Move < 1.0; }
#else
bool LikeLive() { return true; }
#endif
static bool FocusView = FOCUS_VIEW != 0;
static float Frame = 0.0;
static float2 Squash = 1.0;
static float Shares = 0.0;
void LookFromPlugin()
{
	if (LOOK_VALID)
	{
		Strength = g_look[0].x;
		MaxRadius = g_look[0].y;
		Highlights = g_look[0].w;
		Blades = (int)g_look[1].x;
		BladeRot = g_look[1].y;
		Anamorphic = g_look[1].z;
		CatEye = g_look[1].w;
		DiscEdge = g_look[2].x;
		Fringe = g_look[2].y;
		LookEdge = g_look[2].z;
		Gap = g_look[2].w;
		FocusView = LOOK_FOCUS_VIEW;
#if LENS_COC
		Move = 1.0 - PHOTO_HELD;
#endif
	}
	Frame = LENS_FRAME;
	Squash = float2(1.0 - 0.5 * Anamorphic, 1.0);
}
bool Shaped()
{
	return Blades >= 3 || Anamorphic != 0.0 || CatEye != 0.0 || DiscEdge != 0.0 || Fringe != 0.0 || LookEdge != 0.0;
}
#define RUN(pass)                                                                                                      \
	[branch] if (Shaped()) pass;                                                                                       \
	else                                                                                                               \
	{                                                                                                                  \
		Blades = 0;                                                                                                    \
		Anamorphic = CatEye = DiscEdge = Fringe = LookEdge = 0.0;                                                      \
		Squash = 1.0;                                                                                                  \
		pass;                                                                                                          \
	}
#define LOOK_TEXELS 6
#define LOOK_UNIT 1024.0
float3 LookTexel(uint i)
{
	const float3 v = i == 0 ? float3(Frame, Strength, MaxRadius)
		: i == 1            ? float3(0.0, 0.0, Blades)
		: i == 2            ? float3(BladeRot, Anamorphic, CatEye)
		: i == 3            ? float3(DiscEdge, Fringe, LookEdge)
		: i == 4            ? float3(Gap, Shares, 1.0)
							: float3(Move, 0.0, 0.0);
	return v / LOOK_UNIT;
}
bool IsLookTexel(uint2 px) { return px.y == 0 && px.x < LOOK_TEXELS; }
void LookFromTexels(Texture2D<float4> t)
{
	const float3 e = t.Load(int3(4, 0, 0)).rgb * LOOK_UNIT;
	Frame = t.Load(int3(0, 0, 0)).r * LOOK_UNIT;
	if (abs(e.z - 1.0) < 0.01)
	{
		const float3 a = t.Load(int3(0, 0, 0)).rgb * LOOK_UNIT, b = t.Load(int3(1, 0, 0)).rgb * LOOK_UNIT,
					 c = t.Load(int3(2, 0, 0)).rgb * LOOK_UNIT, d = t.Load(int3(3, 0, 0)).rgb * LOOK_UNIT;
		Strength = a.y;
		MaxRadius = a.z;
		Blades = (int)(b.z + 0.5);
		BladeRot = c.x;
		Anamorphic = c.y;
		CatEye = c.z;
		DiscEdge = d.x;
		Fringe = d.y;
		LookEdge = d.z;
		Gap = e.x;
		Shares = e.y;
		Move = t.Load(int3(5, 0, 0)).r * LOOK_UNIT;
	}
	Squash = float2(1.0 - 0.5 * Anamorphic, 1.0);
}
