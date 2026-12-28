#pragma once

#include "../base/Log.h"

static void *vfunc(void *obj, int index) { return (*reinterpret_cast<void ***>(obj))[index]; }

static bool hook(void *target, void *detour, void **orig, const char *what)
{
	if (!target)
	{
		logf("hook %s: no target", what);
		return false;
	}
	MH_STATUS s = MH_CreateHook(target, detour, orig);
	if (s == MH_OK) s = MH_EnableHook(target);
	logf("hook %s at %p: %s", what, target, MH_StatusToString(s));
	return s == MH_OK;
}
