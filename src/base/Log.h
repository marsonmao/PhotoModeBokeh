#pragma once

#include "Common.h"

static std::wstring g_dir;
static std::wstring g_cetDir;
static FILE *g_log = nullptr;
static std::mutex g_logMx;
static auto g_t0 = std::chrono::steady_clock::now();

static void logf(const char *fmt, ...)
{
	std::lock_guard<std::mutex> lk(g_logMx);
	if (!g_log) return;
	va_list ap;
	va_start(ap, fmt);
	fprintf(g_log, "[%9.3f] ", std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count());
	vfprintf(g_log, fmt, ap);
	fputc('\n', g_log);
	fflush(g_log);
	va_end(ap);
}
