#pragma once

#include "../base/Common.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <variant>

constexpr int kBodies = 8, kBodyParts = 10;
struct Body
{
	double eye[2][3], head[3], ahead[3], part[kBodyParts][3];
};

struct Settings
{
	bool enabled = true;
	float strength = 1.5f;
	float maxRadius = 80;
	float highlights = 1;
	float bloom = 1;
	float starburst = 0;
	int blades = 0;
	float bladeRotation = 0;
	int quality = 128;
	float catEye = 0;
	float anamorphic = 0;
	float discEdge = 0;
	float fringe = 0;
	float sharpDepth = 20;
	bool movingCamera = true;
	bool eyeFocus = true;

	bool photoMode = true;
	bool focusView = false;
	bool autoFocus = true;
	int bodyNum = 0;
	Body bodies[kBodies] = {};

	float gapFill = 0.5f;
	float gapEdge = -1;
	bool gapCells = true;
	bool light = true;
	bool hdr = true;
	bool calm = true;
	int lag = 0;
	bool meter = true;
	bool hair = true;
	bool logFrameTime = false;
};

struct Setting
{
	const char *key;
	std::variant<bool Settings::*, int Settings::*, float Settings::*> value;
	float lo = 0, hi = 1;
};
constexpr Setting kSettings[] = {
	{ "enabled", &Settings::enabled },
	{ "strength", &Settings::strength, 0.25f, 6 },
	{ "max_radius", &Settings::maxRadius, 8, 96 },
	{ "highlights", &Settings::highlights, 0, 8 },
	{ "bloom", &Settings::bloom, 0, 8 },
	{ "starburst", &Settings::starburst, 0, 8 },
	{ "blades", &Settings::blades, 0, 9 },
	{ "blade_rotation", &Settings::bladeRotation, 0, 360 },
	{ "quality", &Settings::quality, 16, 128 },
	{ "cat_eye", &Settings::catEye, 0, 1 },
	{ "anamorphic", &Settings::anamorphic, 0, 1 },
	{ "disc_edge", &Settings::discEdge, -1, 1 },
	{ "fringe", &Settings::fringe, 0, 1 },
	{ "sharp_depth", &Settings::sharpDepth, 0, 90 },
	{ "moving_camera", &Settings::movingCamera },
	{ "eye_focus", &Settings::eyeFocus },

	{ "photo_mode", &Settings::photoMode },
	{ "focus_view", &Settings::focusView },
	{ "autofocus", &Settings::autoFocus },

	{ "gap_fill", &Settings::gapFill, 0, 1 },
	{ "gap_edge", &Settings::gapEdge, -1, 1 },
	{ "gap_cells", &Settings::gapCells },
	{ "mv_light", &Settings::light },
	{ "mv_light_gpu", &Settings::hdr },
	{ "mv_calm", &Settings::calm },
	{ "mv_lag", &Settings::lag, 0, 8 },
	{ "meter", &Settings::meter },
	{ "hair", &Settings::hair },
	{ "log_frame_time", &Settings::logFrameTime },
};

static const char *json_value(const std::string &json, const char *key)
{
	const std::string name = std::string("\"") + key + "\"";
	size_t at = json.find(name);
	if (at == std::string::npos) return nullptr;
	at = json.find(':', at + name.size());
	if (at == std::string::npos) return nullptr;
	at = json.find_first_not_of(" \t\r\n", at + 1);
	return at == std::string::npos ? nullptr : json.c_str() + at;
}

static bool json_number(const std::string &json, const char *key, double &out)
{
	const char *text = json_value(json, key);
	if (!text) return false;
	if (!strncmp(text, "true", 4))
	{
		out = 1;
		return true;
	}
	if (!strncmp(text, "false", 5))
	{
		out = 0;
		return true;
	}
	char *end = nullptr;
	out = strtod(text, &end);
	return end != text;
}

static void read_bodies(const std::string &json, Settings &s)
{
	const char *text = json_value(json, "bodies");
	if (!text || *text != '[') return;
	constexpr int kEach = sizeof(Body) / sizeof(double), kMost = kBodies * kEach;
	double numbers[kMost];
	int count = 0;
	for (++text; count < kMost; ++count)
	{
		char *end = nullptr;
		numbers[count] = strtod(text, &end);
		if (end == text) break;
		text = end + strspn(end, ", ");
	}
	s.bodyNum = count / kEach;
	memcpy(s.bodies, numbers, sizeof(Body) * s.bodyNum);
}

static Settings parse_settings(const std::string &json)
{
	Settings s;
	for (const Setting &one : kSettings)
	{
		double number;
		if (!json_number(json, one.key, number)) continue;
		std::visit(
			[&](auto member) {
				using T = std::decay_t<decltype(s.*member)>;
				if constexpr (std::is_same_v<T, bool>)
					s.*member = number != 0;
				else
					s.*member = std::clamp((T)number, (T)one.lo, (T)one.hi);
			},
			one.value);
	}
	if (s.blades < 5) s.blades = 0;
	read_bodies(json, s);
	return s;
}

static bool read_text_file(const std::wstring &path, std::string &text)
{
	FILE *file = _wfopen(path.c_str(), L"rb");
	if (!file) return false;
	text.clear();
	char part[8192];
	while (const size_t n = fread(part, 1, sizeof part, file)) text.append(part, n);
	fclose(file);
	return true;
}
static bool read_settings_file(const std::wstring &path, std::string &json)
{
	if (!read_text_file(path, json)) return false;
	const size_t last = json.find_last_not_of(" \t\r\n");
	return last != std::string::npos && json[last] == '}';
}
