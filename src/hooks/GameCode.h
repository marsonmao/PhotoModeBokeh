#pragma once

#include "../photo/PhotoAverage.h"
#include "../photo/PhotoCamera.h"

static uint8_t *find_unique(const uint8_t *b, size_t n, const std::vector<uint8_t> &pat, const char *what)
{
	const uint8_t *hit = nullptr;
	int count = 0;
	for (const uint8_t *p = b, *e = b + n - pat.size(); p < e && (p = (const uint8_t *)memchr(p, pat[0], e - p)); ++p)
		if (!memcmp(p, pat.data(), pat.size()))
		{
			hit = p;
			if (++count > 1) break;
		}
	logf("moving camera: %s %s", what, count == 1 ? "found" : count ? "not unique" : "not found");
	return count == 1 ? const_cast<uint8_t *>(hit) : nullptr;
}

struct MvSites
{
	uint8_t *view, *add, *fin;
};
static bool find_sites(const uint8_t *text, size_t size, MvSites &o)
{
	o.view = find_unique(text, size,
		{ 0xf3, 0x0f, 0x10, 0x8f, 0xc8, 0x25, 0, 0, 0x41, 0x0f, 0x2e, 0xca, 0x74, 0x3b, 0xf3, 0x0f, 0x10, 0x87, 0xcc,
			0x25, 0, 0 },
		"view update");
	o.add = find_unique(text, size,
		{ 0x83, 0x79, 0x34, 0, 0x75, 3, 0x32, 0xc0, 0xc3, 0x8b, 0x41, 0x34, 0x4c, 0x8b, 0x49, 0x28, 0xff, 0xc8, 0x4c,
			0x8b, 0x5a, 8, 0x4c, 0x8d, 4, 0x40 },
		"frame adder");
	o.fin = find_unique(text, size,
		{ 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 8, 0x48, 0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x55, 0x41, 0x54, 0x41,
			0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xa8, 0x58, 0xfe, 0xff, 0xff, 0x48, 0x81, 0xec, 0x80, 2, 0, 0,
			0x48, 0x8b, 0xd9, 0x4d, 0x8b, 0xe1 },
		"finish");
	const uint8_t *cam = find_unique(text, size, { 0x48, 0x8d, 0xb7, 0x50, 0x2c, 0, 0 }, "camera");
	return o.view && o.add && o.fin && cam && cam < o.view && o.view - cam < 0x400;
}

static void install_multiview()
{
	uint8_t *base = reinterpret_cast<uint8_t *>(GetModuleHandleW(nullptr));
	const auto *nt =
		reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	const auto *sec = IMAGE_FIRST_SECTION(nt);
	MvSites s = {};
	bool found = false;
	for (int i = 0; i < nt->FileHeader.NumberOfSections && !found; ++i)
		if (!memcmp(sec[i].Name, ".text", 6))
			found = find_sites(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, s);
	if (!found)
	{
		logf("not made for this game version: code not found, nothing is changed");
		return;
	}
	if (MH_CreateHook(s.view, (void *)pb_view_stub, &pb_view_tramp) != MH_OK ||
		MH_CreateHook(s.add, (void *)h_AccAdd, (void **)&o_AccAdd) != MH_OK ||
		MH_CreateHook(s.fin, (void *)h_AccFinish, (void **)&o_AccFinish) != MH_OK || MH_EnableHook(s.add) != MH_OK ||
		MH_EnableHook(s.fin) != MH_OK || MH_EnableHook(s.view) != MH_OK)
	{
		for (void *p : { (void *)s.view, (void *)s.add, (void *)s.fin })
		{
			MH_DisableHook(p);
			MH_RemoveHook(p);
		}
		logf("moving camera: hooks failed, not available");
		return;
	}
	g_mvReady = true;
	logf("moving camera: ready (view +%llx, adder +%llx, finish +%llx)", (unsigned long long)(s.view - base),
		(unsigned long long)(s.add - base), (unsigned long long)(s.fin - base));
}
