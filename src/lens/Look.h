#pragma once

#include "Settings.h"

struct DofInfo
{
	float focus, coc, scale, ndcPerTexel, farSlope;
	bool lost = false;
};
constexpr int kFrames = 25;
constexpr int kLens = 22, kShow = kFrames;
static std::atomic<bool> g_lightBroken{ false };

enum {
	LOOK_STRENGTH,
	LOOK_MAX_RADIUS,
	LOOK_FREE,
	LOOK_HIGHLIGHTS,
	LOOK_BLADES,
	LOOK_BLADE_ROT,
	LOOK_ANAMORPHIC,
	LOOK_CAT_EYE,
	LOOK_DISC_EDGE,
	LOOK_FRINGE,
	LOOK_EDGE,
	LOOK_GAP,
	LOOK_FOCUS_VIEW,
	LOOK_HELD,
	LOOK_ROOM,
	LOOK_VALID,
	LOOK_SIZE,
	LOOK_CHOSEN = LOOK_HELD
};
struct MvSettings : Settings
{
	bool photo = false;
	float gap = 0, move = 1, whole[4] = {};
	float look[2][LOOK_SIZE] = {};
};
static MvSettings lens_settings(const Settings &chosen)
{
	MvSettings s{ chosen };
	s.gap = s.gapCells ? s.gapFill : 0;
	float *live = s.look[0], *photo = s.look[1];
	live[LOOK_STRENGTH] = s.strength;
	live[LOOK_MAX_RADIUS] = s.maxRadius;
	live[LOOK_HIGHLIGHTS] = s.highlights;
	live[LOOK_BLADES] = (float)s.blades;
	live[LOOK_BLADE_ROT] = s.bladeRotation * (3.14159265f / 180.0f);
	live[LOOK_ANAMORPHIC] = s.anamorphic;
	live[LOOK_CAT_EYE] = s.catEye;
	live[LOOK_DISC_EDGE] = s.discEdge;
	live[LOOK_FRINGE] = s.fringe;
	live[LOOK_GAP] = s.gapFill;
	live[LOOK_FOCUS_VIEW] = s.focusView;
	live[LOOK_VALID] = 1;
	memcpy(photo, live, sizeof s.look[0]);
	photo[LOOK_STRENGTH] *= s.gapFill;
	photo[LOOK_DISC_EDGE] = s.gapEdge;
	photo[LOOK_EDGE] = s.discEdge;
	photo[LOOK_FOCUS_VIEW] = 0;
	return s;
}
static std::mutex g_mvMx;
static MvSettings g_mv;
