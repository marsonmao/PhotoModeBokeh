#pragma once

#include "../photo/PhotoAverage.h"
#include "../photo/PhotoCamera.h"

static uint8_t *find_unique(const uint8_t *text, size_t size, const Code &code)
{
	const uint8_t *hit = nullptr, *end = text + size - code.size();
	for (const uint8_t *p = text; p < end && (p = (const uint8_t *)memchr(p, code[0], end - p)); ++p)
	{
		if (memcmp(p, code.data(), code.size())) continue;
		if (hit) return nullptr;
		hit = p;
	}
	return const_cast<uint8_t *>(hit);
}

struct MvSites
{
	uint8_t *view, *add, *fin;
};
static bool find_sites(const uint8_t *text, size_t size, const Game &game, MvSites &s)
{
	s = { find_unique(text, size, game.viewUpdate), find_unique(text, size, game.frameAdder),
		find_unique(text, size, game.finish) };
	const uint8_t *camera = find_unique(text, size, game.cameraUse), *shift = find_unique(text, size, game.lensShift);
	const bool known = s.view && s.add && s.fin && shift && camera && camera - s.view == game.cameraUseAt;
	if (!known)
		logf("moving camera: not game %s (view update %d, frame adder %d, finish %d, camera %d, lens shift %d)",
			game.name, !!s.view, !!s.add, !!s.fin, !!camera, !!shift);
	return known;
}
static const Game *find_game(const uint8_t *text, size_t size, MvSites &s)
{
	for (const Game &game : kGames)
		if (find_sites(text, size, game, s)) return &game;
	return nullptr;
}

static bool place_photo_hooks(const Game &game, const MvSites &s)
{
	void *stub = (void *)(game.viewRegister == RBX ? pb_view_stub_rbx : pb_view_stub_rdi);
	if (MH_CreateHook(s.view, stub, &pb_view_tramp) == MH_OK &&
		MH_CreateHook(s.add, (void *)h_AccAdd, (void **)&o_AccAdd) == MH_OK &&
		MH_CreateHook(s.fin, (void *)h_AccFinish, (void **)&o_AccFinish) == MH_OK && MH_EnableHook(s.add) == MH_OK &&
		MH_EnableHook(s.fin) == MH_OK && MH_EnableHook(s.view) == MH_OK)
		return true;
	for (uint8_t *at : { s.view, s.add, s.fin })
	{
		MH_DisableHook(at);
		MH_RemoveHook(at);
	}
	return false;
}

static void install_multiview()
{
	uint8_t *base = reinterpret_cast<uint8_t *>(GetModuleHandleW(nullptr));
	const auto *nt =
		reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto *sec = IMAGE_FIRST_SECTION(nt);
	MvSites s = {};
	const Game *found = nullptr;
	for (int i = 0; i < nt->FileHeader.NumberOfSections && !found; ++i)
		if (!memcmp(sec[i].Name, ".text", 6))
			found = find_game(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, s);
	if (!found)
	{
		logf("not made for this game version: code not found, nothing is changed");
		return;
	}
	g_game = found;
	if (!place_photo_hooks(*found, s))
	{
		logf("moving camera: hooks failed, not available");
		return;
	}
	g_mvReady = true;
	logf("moving camera: ready, game %s (view +%llx, adder +%llx, finish +%llx)", found->name,
		(unsigned long long)(s.view - base), (unsigned long long)(s.add - base), (unsigned long long)(s.fin - base));
}
