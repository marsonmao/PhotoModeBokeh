// Dark screen with a text while a Space photo moves the camera (the game shows all 25 camera positions, which looks like a shaking
// camera). The game's own UI and CET stand still during a photo, so this is a plain Windows window of its own thread: on top of the
// game, click-through, never active. It is not part of the game's picture, so it cannot end up in a photo.
// Colour, darkness and fade-in match the game's "photo saved" screen (system_notification_screenshot_saved), measured in game.
#pragma once

static std::atomic<int> g_photoStep{ 0 };                                      // 0 = no photo, 1 = started, n + 1 = n frames averaged
static HANDLE g_coverWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
static std::atomic<bool> g_coverStop{ false };
static void photo_step(int n) { if (g_photoStep.exchange(n) != n && n <= 1) SetEvent(g_coverWake); }

namespace cover
{
constexpr float kOpacity = 0.5f, kFade = 0.49f;                                // its fader is 0.7, but the game blends in linear light; on the screen that is 0.46 to 0.51. Fade in seconds
constexpr BYTE kBack[3] = { 7, 8, 10 }, kText[3] = { 94, 246, 255 };          // r, g, b
static const wchar_t *kWords = L"Shaking...hold up";

static HWND game_window()
{
	const HWND h = GetForegroundWindow(); DWORD pid = 0;                        // nothing to cover when the game is not in front
	return h && GetWindowThreadProcessId(h, &pid) && pid == GetCurrentProcessId() ? h : nullptr;
}
static HWND open_window(const RECT &r)
{
	static const wchar_t *cls = L"PhotoModeBokehCover"; const HINSTANCE inst = GetModuleHandleW(nullptr);
	WNDCLASSEXW wc = { sizeof wc }; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = inst; wc.lpszClassName = cls; RegisterClassExW(&wc);
	const int w = r.right - r.left, h = r.bottom - r.top;
	const HWND win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, cls, L"", WS_POPUP, r.left, r.top, w, h, nullptr, nullptr, inst, nullptr);
	if (!win) return nullptr;
	BITMAPINFO bi = {}; bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
	const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen); uint32_t *px = nullptr;
	const HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void **)&px, nullptr, 0); bool ok = false;
	if (dc && bmp && px)
	{
		// the text as white on black gives its coverage per pixel
		const HGDIOBJ old = SelectObject(dc, bmp);
		const HFONT font = CreateFontW(-(h * 40 / 1080), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Bahnschrift");
		const HGDIOBJ oldFont = SelectObject(dc, font); SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT);
		RECT t = { 0, 0, w, h }; DrawTextW(dc, kWords, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); GdiFlush();
		uint32_t table[256];                                                    // coverage -> premultiplied colour
		for (int c = 0; c < 256; ++c)
		{
			const float k = c / 255.0f, al = kOpacity * (1 - k) + k; BYTE o[3];
			for (int i = 0; i < 3; ++i) o[i] = (BYTE)lroundf(kBack[i] * kOpacity * (1 - k) + kText[i] * k);
			table[c] = (uint32_t)lroundf(al * 255) << 24 | o[0] << 16 | o[1] << 8 | o[2];
		}
		for (size_t i = 0, n = (size_t)w * h; i < n; ++i) px[i] = table[px[i] & 255];
		SIZE size = { w, h }; POINT from = { 0, 0 }, to = { r.left, r.top }; BLENDFUNCTION b = { AC_SRC_OVER, 0, 0, AC_SRC_ALPHA };
		ok = UpdateLayeredWindow(win, screen, &to, &size, dc, &from, 0, &b, ULW_ALPHA);
		SelectObject(dc, oldFont); DeleteObject(font); SelectObject(dc, old);
	}
	if (bmp) DeleteObject(bmp);
	if (dc) DeleteDC(dc);
	ReleaseDC(nullptr, screen);
	if (!ok) { DestroyWindow(win); return nullptr; }
	ShowWindow(win, SW_SHOWNOACTIVATE);
	return win;
}
// one photo: fades in, waits, fades out
static void show(ULONGLONG maxStill = 15000)
{
	const HWND game = game_window(); RECT r;
	if (!game || !GetClientRect(game, &r) || r.right < 64 || r.bottom < 64) return;
	MapWindowPoints(game, nullptr, (POINT *)&r, 2);
	const HWND win = open_window(r); if (!win) return;
	float shown = 0; int step = g_photoStep; ULONGLONG at = GetTickCount64(), last = at; BYTE alpha = 0;
	while (!g_coverStop)
	{
		MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
		const ULONGLONG now = GetTickCount64(); const float dt = (now - last) / 1000.0f; last = now;
		if (g_photoStep != step) { step = g_photoStep; at = now; }
		const bool on = step > 0 && now - at < maxStill && GetForegroundWindow() == game;     // without a new frame for long: never stay stuck
		shown += (on ? dt : -dt) / kFade; if (shown > 1) shown = 1;
		if (shown <= 0 && !on) break;
		const BYTE a = (BYTE)lroundf(255 * (shown < 0 ? 0 : shown));
		if (a != alpha) { alpha = a; BLENDFUNCTION b = { AC_SRC_OVER, 0, a, AC_SRC_ALPHA }; UpdateLayeredWindow(win, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &b, ULW_ALPHA); }
		Sleep(10);
	}
	DestroyWindow(win);
}
static void thread()
{
	while (!g_coverStop) { WaitForSingleObject(g_coverWake, INFINITE); if (!g_coverStop && g_photoStep > 0) show(); }
}
static std::thread g_thread;
static void start() { g_thread = std::thread(thread); }
static void stop() { g_coverStop = true; SetEvent(g_coverWake); if (g_thread.joinable()) g_thread.join(); }
}
