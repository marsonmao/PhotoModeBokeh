// The dark screen of a photo, on a stand-in game window: comes, covers, goes, does not take the focus, never stays stuck
#include "../src/PhotoBokeh.cpp"
static int bad = 0;
static void check(bool ok, const char *w) { printf("%s  %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; }
static HWND find() { return FindWindowW(L"PhotoModeBokehCover", nullptr); }
static void pump(int ms) { const ULONGLONG t = GetTickCount64(); while (GetTickCount64() - t < (ULONGLONG)ms) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(5); } }
int main()
{
	// front = false: another program is in front (a test run in the background): then the cover must not come at all
	WNDCLASSEXW wc = { sizeof wc }; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"pb_test_game"; wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH); RegisterClassExW(&wc);
	const HWND game = CreateWindowExW(0, wc.lpszClassName, L"cover test", WS_POPUP | WS_VISIBLE, 40, 40, 960, 540, nullptr, nullptr, wc.hInstance, nullptr); SetForegroundWindow(game); pump(200);
	const bool front = GetForegroundWindow() == game; cover::start(); photo_step(1); pump(300);
	if (!front) { check(!find(), "another program in front: no cover"); photo_step(0); }
	else
	{
		const HWND c = find(); RECT a = {}, b = {}; GetWindowRect(game, &a); if (c) GetWindowRect(c, &b);
		check(c && EqualRect(&a, &b) && IsWindowVisible(c), "cover lies exactly on the game"); check(GetForegroundWindow() == game, "the game keeps the focus");
		for (int i = 2; i < 27; ++i) { photo_step(i); pump(20); } pump(300); check(find() == c, "stays during the photo");
		if (HDC s = GetDC(nullptr)) { const COLORREF p = GetPixel(s, 60, 60); printf("      white behind the cover shows as %d %d %d (50 %% dark = 131 131 132)\n", GetRValue(p), GetGValue(p), GetBValue(p)); ReleaseDC(nullptr, s); }
		photo_step(0); pump(200); check(find() == c, "fades out"); pump(500); check(!find(), "gone after the photo");
		photo_step(1); pump(200); check(find() != nullptr, "second photo"); photo_step(0); pump(700); check(!find(), "gone again");
	}
	cover::stop(); photo_step(5); if (front) { g_coverStop = false; const ULONGLONG t = GetTickCount64(); cover::show(1000); const ULONGLONG d = GetTickCount64() - t; check(d > 1200 && d < 2200, "no new frame for long: gives the screen back"); }
	puts(bad ? "FAILED" : "ALL PASS"); return bad;
}
