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

// The log's last bytes, kept for a crash report (platform/native_crash.c): a ring, oldest overwritten.
#define PLATFORM_LOG_RING_BYTES (24u * 1024u)
global_variable char s_logRing[PLATFORM_LOG_RING_BYTES];
global_variable u32 s_logRingAt;
global_variable b32 s_logRingFull;

internal void Platform_LogRing(const char *text)
{
	for (; *text != '\0'; text++)
	{
		s_logRing[s_logRingAt++] = *text;
		if (s_logRingAt == PLATFORM_LOG_RING_BYTES)
		{
			s_logRingAt = 0;
			s_logRingFull = 1;
		}
	}
}

u32 Platform_LogTail(char *out, u32 cap)
{
	u32 n = 0;
	if ((out == NULL) || (cap == 0))
	{
		return 0;
	}
	if (s_logRingFull)
	{
		for (u32 i = s_logRingAt; (i < PLATFORM_LOG_RING_BYTES) && (n + 1 < cap); i++)
		{
			out[n++] = s_logRing[i];
		}
	}
	for (u32 i = 0; (i < s_logRingAt) && (n + 1 < cap); i++)
	{
		out[n++] = s_logRing[i];
	}
	out[n] = '\0';
	return n;
}

internal void Platform_LogWrite(FILE *consoleStream, const char *text)
{
	FILE *stream = (consoleStream != NULL) ? consoleStream : stdout;

#ifdef _WIN32
	OutputDebugStringA(text);
#endif

	fputs(text, stream);
	Platform_LogRing(text);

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


void Platform_LogInit(const char *appName)
{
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
