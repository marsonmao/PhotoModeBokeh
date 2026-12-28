#pragma once

constexpr double kHeadRadius = 0.11, kPartRadius[kBodyParts] = { 0.13, 0.12, 0.03, 0.03, 0.04, 0.04, 0.07, 0.07, 0.05, 0.05 };

enum FocusOn { kGameFocus, kEye, kHeadBack, kBodyPart };
static float photo_focus(const MvSettings &s, const DofInfo &d, const int pos[3], const float q[4], float fovDeg, float aspect, FocusOn &on)
{
	on = kGameFocus;
	if (!s.eyeFocus || !s.autoFocus) return d.focus;
	const double x = q[0], y = q[1], z = q[2], w = q[3];
	const double axis[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) }, { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) },
	                            { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) } };
	const double t = tan(fovDeg * 0.5 * 0.01745329252);
	struct P { double a, b, c; };
	auto see = [&](const double *p) { double o[3] = {}; for (int i = 0; i < 3; ++i) for (int k = 0; k < 3; ++k) o[i] += (p[k] - pos[k] / 131072.0) * axis[i][k]; return P{ o[0], o[1], o[2] }; };
	auto seen = [&](const P &p) { return p.c > 0.05 && fabs(p.b) < p.c * t && fabs(p.a) < p.c * t * aspect; };
	auto middle = [&](const P &p) { const double u = p.a / (p.c * t), v = p.b / (p.c * t); return u * u + v * v; };
	auto length = [](const P &p) { return sqrt(p.a * p.a + p.b * p.b + p.c * p.c); };

	const Body *who = nullptr; double off = 0.25 + 0.05 * d.focus, mid = 1e9;
	for (int i = 0; i < s.bodyNum; ++i)
	{
		const Body &b = s.bodies[i]; const P h = see(b.head);
		if (!d.lost) { const double e = fabs(length(h) - d.focus); if (e < off) off = e, who = &b; continue; }
		for (int k = -1; k < kBodyParts; ++k) { const P p = k < 0 ? h : see(b.part[k]); if (seen(p) && middle(p) < mid) mid = middle(p), who = &b; }
	}
	if (!who) return d.focus;

	const P head = see(who->head), ahead = see(who->ahead), e0 = see(who->eye[0]), e1 = see(who->eye[1]); const bool s0 = seen(e0), s1 = seen(e1);
	if (s0 || s1 || seen(head))
	{
		const double away = ((ahead.a - head.a) * head.a + (ahead.b - head.b) * head.b + (ahead.c - head.c) * head.c) / (length(head) + 1e-9);
		const double k = away < 0 ? 0 : away > 0.5 ? 1 : away * 2, skin = head.c - kHeadRadius;
		const double eye = s0 && s1 ? (e0.c < e1.c ? e0.c : e1.c) : s0 ? e0.c : s1 ? e1.c : skin, f = eye + (skin - eye) * k;
		on = k > 0.5 || !(s0 || s1) ? kHeadBack : kEye; return (float)(f > 0.05 ? f : 0.05);
	}
	double sum = 0, all = 0;
	for (int i = 0; i < kBodyParts; ++i)
	{
		const P p = see(who->part[i]); const double c = p.c - kPartRadius[i]; if (!seen(p) || c < 0.05) continue;
		const double r = 1 / (middle(p) + 0.01); sum += r * r * c; all += r * r;
	}
	if (all <= 0) return d.focus;
	on = kBodyPart; return (float)(sum / all);
}
