#pragma once
#include <tlhelp32.h>
static void need_free_card()
{
	const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	PROCESSENTRY32W p = { sizeof p };
	for (BOOL more = Process32FirstW(all, &p); more; more = Process32NextW(all, &p))
		if (!_wcsicmp(p.szExeFile, L"Cyberpunk2077.exe"))
			puts("FAIL  the game is open: close it before a test on the graphics card"), exit(1);
	CloseHandle(all);
}
