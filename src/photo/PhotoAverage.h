#pragma once

struct AccImage { float *data; uint64_t pad; uint32_t rows; uint32_t pad2[3]; uint16_t pitch; };
struct AccEntry { AccImage *img; uint64_t pad; uint32_t pad2; uint32_t count; };
struct Acc { uint8_t pad[0x28]; AccEntry *entries; uint32_t cap, num; };
static_assert(offsetof(AccImage, rows) == 0x10 && offsetof(AccImage, pitch) == 0x20 && sizeof(AccEntry) == 0x18 && offsetof(AccEntry, count) == 0x14 && offsetof(Acc, num) == 0x34);
static MvSettings g_accSet;
static struct { float *data; uint32_t count; } g_accTrack = {};
static bool g_accLight = false;

using PFN_AccAdd = bool (*)(Acc *, void *);
using PFN_AccFinish = bool (*)(Acc *, void *, void *, void *);
static PFN_AccAdd o_AccAdd = nullptr;
static PFN_AccFinish o_AccFinish = nullptr;

static bool h_AccAdd(Acc *acc, void *src)
{
	if (!acc->num) return o_AccAdd(acc, src);
	AccEntry &e = acc->entries[acc->num - 1];
	if (e.count == 0)
	{
		g_accTrack = {}; g_cat = {}; g_show = {};
		std::lock_guard<std::mutex> lk(g_mvMx); g_accLight = g_lit && g_lightFrames.load() > 0;
		if (g_run && g_mv.light)
		{
			g_accSet = g_mv; g_accTrack = { e.img->data, 0 };
			logf("moving camera: averaging light, image %p, %u rows x %u bytes", (void *)e.img->data, e.img->rows, e.img->pitch);
			const size_t px = (size_t)e.img->rows * e.img->pitch / 16; const int W = (int)lround(sqrt((double)px * g_photoAspect)), H = W > 0 ? (int)(px / W) : 0;
			const bool fits = W >= kGx && H >= kGy && (size_t)W * H == px;
			if (g_accSet.catEye > 0)
			{
				g_cat.on = fits; g_cat.W = W; g_cat.H = H;
				logf("moving camera: cat-eye %.2f, picture %d x %d%s", g_accSet.catEye, W, H, g_cat.on ? "" : " does not fit, weaker cat-eye");
			}
			if (g_accSet.calm && fits && cells_on(g_accSet) && !g_accLight) { top_alloc(px); g_top.W = W; g_top.H = H; } else top_free();
		}
	}
	if (!g_accTrack.data || g_accTrack.data != e.img->data || g_accTrack.count != e.count) return o_AccAdd(acc, src);
	if (g_accLight)
	{
		const uint8_t *s = *reinterpret_cast<const uint8_t **>(static_cast<uint8_t *>(src) + 8); const size_t n = (size_t)e.img->rows * e.img->pitch / 4;
		show_add(e.img->data, s, n, (int)e.count >= kLens);
		++e.count; g_accTrack.count = e.count; photo_step((int)e.count + 1); return true;
	}
	float w[3] = { 1, 1, 1 };
	if (e.count < kFrames) lens_weights(g_accSet, (int)e.count, w);
	for (int c = 0; c < 3; ++c) for (int i = 0; i < 256; ++i) g_accLut[c][i] = (float)(srgb_to_lin(i / 255.0) * (g_cat.on ? 1 : w[c]));
	const uint8_t *pic = *reinterpret_cast<const uint8_t **>(static_cast<uint8_t *>(src) + 8);
	static CatGrid g;
	if (g_cat.on)
	{
		cat_grid(g_accSet, (int)e.count, w, g);
		for (int i = 0; i < (kGy + 1) * (kGx + 1) * 3; ++i) (&g_cat.sum.w[0][0][0])[i] += (&g.w[0][0][0])[i];
		acc_add_cat(e.img->data, pic, g_cat.W, g_cat.H, g_accLut, g);
	}
	else acc_add(e.img->data, pic, (size_t)e.img->rows * e.img->pitch / 16, g_accLut);
	if (g_top.px && e.count < 32) { top_add(pic, (int)e.count, g_top.W, g_top.H); memcpy(g_top.w[e.count], w, sizeof w); if (g_cat.on) g_top.cat.push_back(g); }
	++e.count; g_accTrack.count = e.count; photo_step((int)e.count + 1);
	return true;
}

static bool h_AccFinish(Acc *acc, void *a, void *b, void *c)
{
	if (g_accTrack.data)
		for (uint32_t i = 0; i < acc->num; ++i)
		{
			AccEntry &e = acc->entries[i];
			if (e.img->data != g_accTrack.data || !e.count || e.count != g_accTrack.count) continue;
			if (g_accLight)
			{
				logf("light: photo made from the average of %d frames, shown in %d%s", g_lightFrames.load(), g_show.num, g_lightFrames.load() == kLens && g_show.num && !g_lightFail ? "" : " - NOT complete");
				show_finish(e.img->data, (size_t)e.img->rows * e.img->pitch / 4, e.count); continue;
			}
			const ULONGLONG t = GetTickCount64();
			if (g_top.px && e.count >= 8 && e.count <= 32) { const size_t n = top_limit(e.img->data); logf("moving camera: sparks calmed in %zu pixels", n); }
			if (g_cat.on) acc_even(e.img->data, g_cat.W, g_cat.H, e.count, g_cat.sum);
			acc_finish(e.img->data, (size_t)e.img->rows * e.img->pitch / 16, e.count);
			logf("moving camera: %u frames averaged, converted back in %llu ms", e.count, GetTickCount64() - t);
		}
	g_accTrack = {}; top_free();
	return o_AccFinish(acc, a, b, c);
}
