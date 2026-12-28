#pragma once

#include "../base/Log.h"
#include "../lens/Averaging.h"
#include "Cover.h"
#include "Photo.h"

struct AccImage
{
	float *data;
	uint64_t pad;
	uint32_t rows;
	uint32_t pad2[3];
	uint16_t pitch;
};
struct AccEntry
{
	AccImage *img;
	uint64_t pad;
	uint32_t pad2;
	uint32_t count;
};
struct Acc
{
	uint8_t pad[0x28];
	AccEntry *entries;
	uint32_t cap, num;
};
static_assert(offsetof(AccImage, rows) == 0x10 && offsetof(AccImage, pitch) == 0x20 && sizeof(AccEntry) == 0x18 &&
	offsetof(AccEntry, count) == 0x14 && offsetof(Acc, num) == 0x34);

struct Average
{
	MvSettings set;
	float *data = nullptr;
	uint32_t count = 0;
	bool light = false;

	bool owns(const AccEntry &e) const { return data && data == e.img->data && count == e.count; }
	void stop()
	{
		data = nullptr;
		count = 0;
	}
};
static Average g_average;

using PFN_AccAdd = bool (*)(Acc *, void *);
using PFN_AccFinish = bool (*)(Acc *, void *, void *, void *);
static PFN_AccAdd o_AccAdd = nullptr;
static PFN_AccFinish o_AccFinish = nullptr;

static size_t image_bytes(const AccEntry &e) { return (size_t)e.img->rows * e.img->pitch; }
static size_t image_pixels(const AccEntry &e) { return image_bytes(e) / 16; }
static size_t image_floats(const AccEntry &e) { return image_bytes(e) / 4; }

static void start_average(const AccEntry &e)
{
	Average &avg = g_average;
	avg.stop();
	g_cat = {};
	g_show = {};
	std::lock_guard<std::mutex> lk(g_mvMx);
	avg.light = g_photo.lit && g_photo.lightFrames.load() > 0;
	if (!g_photo.on || !g_mv.light) return;

	avg.set = g_mv;
	avg.data = e.img->data;
	logf(
		"moving camera: averaging light, image %p, %u rows x %u bytes", (void *)e.img->data, e.img->rows, e.img->pitch);

	const size_t pixels = image_pixels(e);
	const int width = (int)lround(sqrt((double)pixels * g_photo.aspect));
	const int height = width > 0 ? (int)(pixels / width) : 0;
	const bool fits = width >= kGx && height >= kGy && (size_t)width * height == pixels;
	if (avg.set.catEye > 0)
	{
		g_cat.on = fits;
		g_cat.W = width;
		g_cat.H = height;
		logf("moving camera: cat-eye %.2f, picture %d x %d%s", avg.set.catEye, width, height,
			fits ? "" : " does not fit, weaker cat-eye");
	}
	if (!avg.set.calm || !fits || !cells_on(avg.set) || avg.light)
	{
		top_free();
		return;
	}
	top_alloc(pixels);
	g_top.W = width;
	g_top.H = height;
}

static void add_lens_frame(const AccEntry &e, const uint8_t *picture)
{
	const int frame = (int)e.count;
	const MvSettings &set = g_average.set;
	float weight[3] = { 1, 1, 1 };
	if (frame < kFrames) lens_weights(set, frame, weight);
	for (int c = 0; c < 3; ++c)
		for (int i = 0; i < 256; ++i) g_accLut[c][i] = (float)(srgb_to_lin(i / 255.0) * (g_cat.on ? 1 : weight[c]));

	static CatGrid grid;
	if (g_cat.on)
	{
		cat_grid(set, frame, weight, grid);
		for (int i = 0; i < (kGy + 1) * (kGx + 1) * 3; ++i) (&g_cat.sum.w[0][0][0])[i] += (&grid.w[0][0][0])[i];
		acc_add_cat(e.img->data, picture, g_cat.W, g_cat.H, g_accLut, grid);
	}
	else
		acc_add(e.img->data, picture, image_pixels(e), g_accLut);

	if (!g_top.px || frame >= 32) return;
	top_add(picture, frame, g_top.W, g_top.H);
	memcpy(g_top.w[frame], weight, sizeof weight);
	if (g_cat.on) g_top.cat.push_back(grid);
}

static float brightness(const AccEntry &e)
{
	const size_t pixels = image_pixels(e);
	double sum = 0;
	size_t seen = 0;
	for (size_t i = 0; i < pixels; i += 1009, ++seen)
		sum += e.img->data[i * 4] + e.img->data[i * 4 + 1] + e.img->data[i * 4 + 2];
	return seen ? (float)(sum / seen / 3 / e.count) : 0;
}
static void log_result(bool made, float mean)
{
	const char *verdict = !made         ? "PROBLEM, not made by the mod"
		: mean > 0.001f && mean < 1.01f ? "ok"
										: "PROBLEM, picture not right";
	logf("photo result: %s, average brightness %.3f", verdict, mean);
}

static void finish_light_photo(const AccEntry &e)
{
	const int frames = g_photo.lightFrames.load();
	const bool complete = frames == kLens && g_show.num && !g_photo.lightFailed;
	logf("light: photo made from the average of %d frames, shown in %d%s", frames, g_show.num,
		complete ? "" : " - NOT complete");
	show_finish(e.img->data, image_floats(e), e.count);
}
static void finish_lens_photo(const AccEntry &e)
{
	const ULONGLONG start = GetTickCount64();
	if (g_top.px && e.count >= 8 && e.count <= 32)
		logf("moving camera: sparks calmed in %zu pixels", top_limit(e.img->data));
	if (g_cat.on) acc_even(e.img->data, g_cat.W, g_cat.H, e.count, g_cat.sum);
	acc_finish(e.img->data, image_pixels(e), e.count);
	logf("moving camera: %u frames averaged, converted back in %llu ms", e.count, GetTickCount64() - start);
}

static bool h_AccAdd(Acc *acc, void *src)
{
	if (!acc->num) return o_AccAdd(acc, src);
	AccEntry &e = acc->entries[acc->num - 1];
	if (!e.count) start_average(e);
	if (!g_average.owns(e)) return o_AccAdd(acc, src);

	const uint8_t *picture = *reinterpret_cast<const uint8_t **>(static_cast<uint8_t *>(src) + 8);
	if (g_average.light)
		show_add(e.img->data, picture, image_floats(e), (int)e.count >= kLens);
	else
		add_lens_frame(e, picture);
	g_average.count = ++e.count;
	photo_step((int)e.count + 1);
	return true;
}

static bool h_AccFinish(Acc *acc, void *a, void *b, void *c)
{
	const bool ours = g_average.data;
	bool made = false;
	float mean = 0;
	for (uint32_t i = 0; i < acc->num; ++i)
	{
		const AccEntry &e = acc->entries[i];
		if (!e.count || !g_average.owns(e)) continue;
		if (g_average.light)
			finish_light_photo(e);
		else
			finish_lens_photo(e);
		made = true;
		mean = brightness(e);
	}
	if (ours) log_result(made, mean);
	g_average.stop();
	top_free();
	return o_AccFinish(acc, a, b, c);
}
