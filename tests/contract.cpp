#include "../src/PhotoBokeh.cpp"
int wmain(int n, wchar_t **a)
{
	for (int i = 1; i < n; ++i)
	{
		Settings s; std::string t; if (!load_settings(a[i], s, t)) { puts("null"); continue; }
		printf("{\"enabled\":%d,\"strength\":%.9g,\"max_radius\":%.9g,\"blades\":%d,\"blade_rotation\":%.9g,\"highlight_gain\":%.9g,\"highlight_threshold\":%.9g,\"glow\":%.9g,\"quality\":%d,\"smooth\":%d,\"clean_edges\":%d,",
			s.enabled, s.strength, s.maxRadius, s.blades, s.bladeRotation, s.highlightGain, s.highlightThreshold, s.glow, s.quality, s.smooth, s.cleanEdges);
		printf("\"cat_eye\":%.9g,\"anamorphic\":%.9g,\"disc_edge\":%.9g,\"fringe\":%.9g,\"sharp_depth\":%.9g,\"moving_camera\":%d,\"photo_mode\":%d,\"focus_view\":%d,\"eye_focus\":%d,\"autofocus\":%d,\"bodies\":[",
			s.catEye, s.anamorphic, s.discEdge, s.fringe, s.sharpDepth, s.movingCamera, s.photoMode, s.focusView, s.mv.eyeFocus, s.mv.autoFocus);
		const char *c = ""; auto p3 = [&](const double *p) { for (int k = 0; k < 3; ++k) { printf("%s%.9g", c, p[k]); c = ","; } };
		for (int b = 0; b < s.mv.bodyNum; ++b) { const Body &o = s.mv.bodies[b]; p3(o.eye[0]); p3(o.eye[1]); p3(o.head); p3(o.ahead); for (auto &q : o.part) p3(q); }
		puts("]}");
	}
	fflush(stdout); TerminateProcess(GetCurrentProcess(), 0);
}
