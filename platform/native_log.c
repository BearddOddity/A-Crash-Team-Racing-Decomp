#include "platform/native_log.h"

#include <macros.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include "platform/native_win32.h"
#endif

global_variable FILE *s_logStream = NULL;
global_variable char s_logPath[512]; // TODO(aalhendi): yeah this is an issue waiting to happen. w/e

internal void Platform_LogWrite(FILE *consoleStream, const char *text)
{
	FILE *stream = (consoleStream != NULL) ? consoleStream : stdout;

#ifdef _WIN32
	OutputDebugStringA(text);
#endif

	fputs(text, stream);

	if (s_logStream != NULL)
	{
		fputs(text, s_logStream);
		fflush(s_logStream);
	}
}

internal void Platform_LogV(FILE *consoleStream, const char *fmt, va_list args)
{
	char text[4096];
	int written = vsnprintf(text, sizeof(text), fmt, args);

	if (written < 0)
	{
		return;
	}

	text[sizeof(text) - 1] = '\0';
	Platform_LogWrite(consoleStream, text);
}

int Platform_LogSetPath(const char *path)
{
	if (s_logStream != NULL)
	{
		return 0;
	}

	if ((path == NULL) || (path[0] == '\0'))
	{
		s_logPath[0] = '\0';
		return 1;
	}

	int written = snprintf(s_logPath, sizeof(s_logPath), "%s", path);
	if ((written < 0) || ((size_t)written >= sizeof(s_logPath)))
	{
		s_logPath[0] = '\0';
		fprintf(stderr, "[CTR Native] Error: log path is too long\n");
		return 0;
	}

	return 1;
}

const char *Platform_LogGetPath(void)
{
	return s_logPath;
}

#ifdef _WIN32
// A crash writes where it happened to the log, as offsets into the exe: llvm-symbolizer --obj=ctr_native.exe
// 0x400000+offset (the exe's base) names the line. Without it a crash left the log just stopping.
internal LONG WINAPI Platform_LogCrash(EXCEPTION_POINTERS *info)
{
	const EXCEPTION_RECORD *rec = info->ExceptionRecord;
	const uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
	const uintptr_t at = (uintptr_t)rec->ExceptionAddress;
	void *frames[24];
	const USHORT count = RtlCaptureStackBackTrace(0, 24, frames, NULL);

	Platform_Log("[CTR Native] CRASH: exception 0x%08lx at exe+0x%lx (base 0x%lx)", (unsigned long)rec->ExceptionCode,
	             (unsigned long)(at - base), (unsigned long)base);
	if ((rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) && (rec->NumberParameters >= 2))
	{
		Platform_Log(", %s 0x%08lx", rec->ExceptionInformation[0] ? "writing" : "reading", (unsigned long)rec->ExceptionInformation[1]);
	}
	Platform_Log("\n[CTR Native] CRASH: calls (exe offsets):");
	for (USHORT i = 0; i < count; i++)
	{
		const uintptr_t f = (uintptr_t)frames[i];
		if ((f > base) && (f - base < 0x4000000))
		{
			Platform_Log(" 0x%lx", (unsigned long)(f - base));
		}
	}
	Platform_Log("\n");
	return EXCEPTION_CONTINUE_SEARCH;
}
#endif

void Platform_LogInit(const char *appName)
{
#ifdef _WIN32
	SetUnhandledExceptionFilter(Platform_LogCrash);
#endif

	if (s_logPath[0] == '\0')
	{
		int written = snprintf(s_logPath, sizeof(s_logPath), "%s.log", appName);

		if ((written < 0) || ((size_t)written >= sizeof(s_logPath)))
		{
			fprintf(stderr, "[CTR Native] Error: log filename is too long\n");
			s_logPath[0] = '\0';
			return;
		}
	}

	s_logStream = fopen(s_logPath, "wb");

	if (s_logStream == NULL)
	{
		fprintf(stderr, "[CTR Native] Error: cannot create log file '%s'\n", s_logPath);
	}
}

void Platform_LogShutdown(void)
{
	Platform_LogWarn("---- LOG CLOSED ----\n");

	if (s_logStream != NULL)
	{
		fclose(s_logStream);
	}

	s_logStream = NULL;
}

void Platform_LogFlush(void)
{
	if (s_logStream != NULL)
	{
		fflush(s_logStream);
	}
}

void Platform_Log(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	Platform_LogV(stdout, fmt, args);
	va_end(args);
}

void Platform_LogWarn(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	Platform_LogV(stdout, fmt, args);
	va_end(args);
}

void Platform_LogError(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	Platform_LogV(stderr, fmt, args);
	va_end(args);
}
