#include "platform/native_crash.h"
#include "platform/native_crash_words.h"
#include "platform/native_log.h"

#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include "platform/native_win32.h"
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__GLIBC__)
#include <execinfo.h>
#endif
#endif

#ifndef CTR_NATIVE_VERSION
#define CTR_NATIVE_VERSION "0.0.0-dev"
#endif
#ifndef CTR_NATIVE_BUILD_ID
#define CTR_NATIVE_BUILD_ID "unknown"
#endif

// Crash reports: see include/platform/native_crash.h. Everything here runs after something went wrong, so it takes
// no heap (static buffers, the OS's own calls), reads the game's state from its static storage only, and writes each
// part on its own: one that fails leaves the rest.

#define NATIVE_CRASH_KEEP       30 // reports kept (crash-*.txt), the oldest removed
#define NATIVE_CRASH_KEEP_DUMPS 5  // minidumps kept (crash-*.dmp): each is ~25 MB
#define NATIVE_CRASH_FRAMES     32
#define NATIVE_CRASH_LOG_TAIL   (24u * 1024u)

global_variable char s_crashConfig[512];
global_variable char s_crashLast[600];
global_variable char s_crashText[96 * 1024];
global_variable u32 s_crashLen;
global_variable char s_crashSummary[320]; // what happened, in words (s_crashWords.what)
global_variable struct NativeCrashWords s_crashWords;
global_variable char s_crashWhen[32];
global_variable char s_crashStamp[32];
global_variable time_t s_crashStarted;

internal void NativeCrash_Put(const char *fmt, ...) CTR_PRINTF_FORMAT(1, 2);
internal void NativeCrash_Put(const char *fmt, ...)
{
	if (s_crashLen >= sizeof(s_crashText) - 1)
	{
		return;
	}
	va_list args;
	va_start(args, fmt);
	int n = vsnprintf(s_crashText + s_crashLen, sizeof(s_crashText) - s_crashLen, fmt, args);
	va_end(args);
	if (n > 0)
	{
		s_crashLen += (u32)n;
		if (s_crashLen > sizeof(s_crashText) - 1)
		{
			s_crashLen = sizeof(s_crashText) - 1;
		}
	}
}

void NativeCrash_SetConfigPath(const char *configPath)
{
	snprintf(s_crashConfig, sizeof(s_crashConfig), "%s", (configPath != NULL) ? configPath : "");
}

const char *NativeCrash_LastReport(void)
{
	return s_crashLast;
}

// crashes\ beside the settings file (the launcher's data folder), else in the current folder (the game's base).
internal void NativeCrash_Dir(char *out, size_t cap)
{
	size_t cut = 0;
	for (size_t i = 0; s_crashConfig[i] != '\0'; i++)
	{
		if ((s_crashConfig[i] == '/') || (s_crashConfig[i] == '\\'))
		{
			cut = i + 1;
		}
	}
	snprintf(out, cap, "%.*scrashes", (int)cut, s_crashConfig);
}

internal void NativeCrash_Clock(void)
{
	time_t now = time(NULL);
	struct tm local;
#if defined(_WIN32)
	localtime_s(&local, &now);
#else
	local = *localtime(&now); // the crash stops every other thread's use of it
#endif
	strftime(s_crashWhen, sizeof(s_crashWhen), "%Y-%m-%d %H:%M:%S", &local);
	strftime(s_crashStamp, sizeof(s_crashStamp), "%Y-%m-%d_%H-%M-%S", &local);
}

// The game as it stood: read from its static storage (sdata_static), never through a pointer the crash could have
// broken.
internal void NativeCrash_GameState(void)
{
	const struct GameTracker *gGT = &sdata_static.gameTracker;
	const char *name = NativeCrashWords_Level(gGT->levelID);
	NativeCrash_Put("level: %d (%.*s%s%s), previous %d\n", gGT->levelID, (int)sizeof(gGT->levelName), gGT->levelName, (name != NULL) ? ", " : "",
	                (name != NULL) ? name : "", gGT->prevLEV);
	NativeCrash_Put("mode: %08x %08x, players %d, loading stage %d%s\n", (unsigned)gGT->gameMode1, (unsigned)gGT->gameMode2,
	                gGT->numPlyrCurrGame, sdata_static.Loading.stage, sdata_static.load_inProgress ? ", a file loading" : "");
	NativeCrash_Put("frame: %d, playing for %ld s\n", gGT->timer, (long)(time(NULL) - s_crashStarted));
}

// The crash in a player's words (native_crash_words.c), and the summary crashes.txt and the launcher show.
internal void NativeCrash_Words(enum NativeCrashKind kind, const char *place)
{
	const struct GameTracker *gGT = &sdata_static.gameTracker;
	struct NativeCrashWhen when;
	when.levelID = gGT->levelID;
	when.loading = (sdata_static.Loading.stage != LOAD_IDLE) || ((gGT->gameMode1 & LOADING) != 0);
	when.smoothPass = g_nativeSmoothPass;
	NativeCrashWords_Make(&s_crashWords, kind, place, &when);
	snprintf(s_crashSummary, sizeof(s_crashSummary), "%s", s_crashWords.what);
}

internal void NativeCrash_FileTail(const char *title, const char *path, u32 maxBytes)
{
	char buf[8192];
	if ((path == NULL) || (path[0] == '\0'))
	{
		return;
	}
	FILE *f = fopen(path, "rb");
	if (f == NULL)
	{
		return;
	}
	size_t n = fread(buf, 1, (maxBytes < sizeof(buf) - 1) ? maxBytes : sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';
	NativeCrash_Put("\n---- %s (%s) ----\n%s\n", title, path, buf);
}

internal void NativeCrash_Tail(void)
{
	static char tail[NATIVE_CRASH_LOG_TAIL + 1];
	u32 n = Platform_LogTail(tail, sizeof(tail));
	NativeCrash_Put("\n---- the log's last lines ----\n%.*s\n", (int)n, tail);
}

// ------------------------------------------------------------------------------------------------- files

#if defined(_WIN32)

internal b32 NativeCrash_WriteFile(const char *path, const char *bytes, u32 size, b32 append)
{
	HANDLE h = CreateFileA(path, append ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, NULL, append ? OPEN_ALWAYS : CREATE_ALWAYS,
	                       FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
	{
		return 0;
	}
	DWORD wrote = 0;
	BOOL ok = WriteFile(h, bytes, size, &wrote, NULL);
	CloseHandle(h);
	return ok && (wrote == size);
}

internal void NativeCrash_MakeDir(const char *dir)
{
	CreateDirectoryA(dir, NULL);
}

// The oldest of `pattern` past `keep` removed: names hold the date, so they sort by age.
internal void NativeCrash_Prune(const char *dir, const char *pattern, u32 keep)
{
	static char names[256][48];
	char path[700];
	u32 count = 0;
	WIN32_FIND_DATAA found;
	snprintf(path, sizeof(path), "%s\\%s", dir, pattern);
	HANDLE h = FindFirstFileA(path, &found);
	if (h == INVALID_HANDLE_VALUE)
	{
		return;
	}
	do
	{
		if ((count < 256) && (strlen(found.cFileName) < sizeof(names[0])))
		{
			strcpy(names[count++], found.cFileName);
		}
	} while (FindNextFileA(h, &found));
	FindClose(h);
	while (count > keep)
	{
		u32 oldest = 0;
		for (u32 i = 1; i < count; i++)
		{
			if (strcmp(names[i], names[oldest]) < 0)
			{
				oldest = i;
			}
		}
		snprintf(path, sizeof(path), "%s\\%s", dir, names[oldest]);
		DeleteFileA(path);
		strcpy(names[oldest], names[--count]);
	}
}

#else

internal b32 NativeCrash_WriteFile(const char *path, const char *bytes, u32 size, b32 append)
{
	int fd = open(path, O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC), 0644);
	if (fd < 0)
	{
		return 0;
	}
	ssize_t wrote = write(fd, bytes, size);
	close(fd);
	return wrote == (ssize_t)size;
}

internal void NativeCrash_MakeDir(const char *dir)
{
	mkdir(dir, 0755);
}

internal void NativeCrash_Prune(const char *dir, const char *pattern, u32 keep)
{
	static char names[256][48];
	char path[700];
	u32 count = 0;
	const char *suffix = strrchr(pattern, '.');
	DIR *d = opendir(dir);
	if ((d == NULL) || (suffix == NULL))
	{
		if (d != NULL)
		{
			closedir(d);
		}
		return;
	}
	struct dirent *e;
	while ((e = readdir(d)) != NULL)
	{
		size_t len = strlen(e->d_name);
		if ((count < 256) && (len < sizeof(names[0])) && (strncmp(e->d_name, "crash-", 6) == 0) && (len > strlen(suffix)) &&
		    (strcmp(e->d_name + len - strlen(suffix), suffix) == 0))
		{
			strcpy(names[count++], e->d_name);
		}
	}
	closedir(d);
	while (count > keep)
	{
		u32 oldest = 0;
		for (u32 i = 1; i < count; i++)
		{
			if (strcmp(names[i], names[oldest]) < 0)
			{
				oldest = i;
			}
		}
		snprintf(path, sizeof(path), "%s/%s", dir, names[oldest]);
		unlink(path);
		strcpy(names[oldest], names[--count]);
	}
}

#endif

// The report's head, its body (s_crashText), the line in crashes.txt, and the oldest reports pruned.
internal void NativeCrash_Save(void)
{
	char dir[600];
	char index[1024];
	NativeCrash_Dir(dir, sizeof(dir));
	NativeCrash_MakeDir(dir);
	snprintf(s_crashLast, sizeof(s_crashLast), "%s/crash-%s.txt", dir, s_crashStamp);
	if (!NativeCrash_WriteFile(s_crashLast, s_crashText, s_crashLen, 0))
	{
		s_crashLast[0] = '\0';
		return;
	}
	// when, version, what happened, the report, then (since 2026-12-05) the error code and what to try: a launcher that
	// reads only the first four still reads this line.
	int n = snprintf(index, sizeof(index), "%s\t%s (%s)\t%s\tcrash-%s.txt\t%s\t%s\n", s_crashWhen, CTR_NATIVE_VERSION, CTR_NATIVE_BUILD_ID,
	                 s_crashSummary, s_crashStamp, s_crashWords.code, s_crashWords.fix);
	if (n > 0)
	{
		char indexPath[700];
		snprintf(indexPath, sizeof(indexPath), "%s/crashes.txt", dir);
		NativeCrash_WriteFile(indexPath, index, ((u32)n < sizeof(index)) ? (u32)n : (u32)sizeof(index) - 1, 1);
	}
	NativeCrash_Prune(dir, "crash-*.txt", NATIVE_CRASH_KEEP);
	NativeCrash_Prune(dir, "crash-*.dmp", NATIVE_CRASH_KEEP_DUMPS);
	Platform_LogError("[CTR Native] CRASH %s: %s\n[CTR Native] CRASH: what to try: %s\n[CTR Native] CRASH: report saved as %s\n", s_crashWords.code,
	                  s_crashSummary, s_crashWords.fix, s_crashLast);
	Platform_LogFlush();
}

internal void NativeCrash_Head(const char *what, const char *where)
{
	s_crashLen = 0;
	NativeCrash_Put("CTR Native crash report\n");
	NativeCrash_Put("error code: %s\n", s_crashWords.code);
	NativeCrash_Put("what happened: %s\n", s_crashWords.what);
	NativeCrash_Put("what to try: %s Send this report along if it keeps happening.\n\n", s_crashWords.fix);
	NativeCrash_Put("when: %s\n", s_crashWhen);
	NativeCrash_Put("version: %s (%s)\n", CTR_NATIVE_VERSION, CTR_NATIVE_BUILD_ID);
	NativeCrash_Put("what: %s\n", what);
	NativeCrash_Put("where: %s\n", where);
	NativeCrash_GameState();
}

// ------------------------------------------------------------------------------------------------- Windows

#if defined(_WIN32)

// Names from the exe's own COFF symbol table (MinGW builds keep it): every function, static ones too. Read from the
// file at crash time into memory of its own.
global_variable u8 *s_crashExe;
global_variable u32 s_crashExeSize;

internal void NativeCrash_LoadExe(void)
{
	wchar_t path[MAX_PATH];
	if ((s_crashExe != NULL) || (GetModuleFileNameW(NULL, path, MAX_PATH) == 0))
	{
		return;
	}
	HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
	{
		return;
	}
	DWORD size = GetFileSize(h, NULL);
	u8 *bytes = (size != INVALID_FILE_SIZE) ? (u8 *)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : NULL;
	DWORD got = 0;
	if ((bytes != NULL) && ReadFile(h, bytes, size, &got, NULL) && (got == size))
	{
		s_crashExe = bytes;
		s_crashExeSize = size;
	}
	CloseHandle(h);
}

internal u32 NativeCrash_U32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

// The function holding `rva` (an offset into the exe), its name in `name`; 0 with none.
internal b32 NativeCrash_ExeName(u32 rva, char *name, size_t cap, u32 *offset)
{
	NativeCrash_LoadExe();
	if ((s_crashExe == NULL) || (s_crashExeSize < 0x40))
	{
		return 0;
	}
	const u32 pe = NativeCrash_U32(s_crashExe + 0x3c);
	if ((pe + 24 > s_crashExeSize) || (NativeCrash_U32(s_crashExe + pe) != 0x00004550))
	{
		return 0;
	}
	const u8 *fh = s_crashExe + pe + 4;
	const u32 numSections = fh[2] | (fh[3] << 8);
	const u32 symbols = NativeCrash_U32(fh + 8);
	const u32 numSymbols = NativeCrash_U32(fh + 12);
	const u32 optSize = fh[16] | (fh[17] << 8);
	const u8 *sections = fh + 20 + optSize;
	if ((symbols == 0) || (numSymbols == 0) || ((u64)symbols + (u64)numSymbols * 18u + 4u > s_crashExeSize) ||
	    ((u32)(sections - s_crashExe) + numSections * 40u > s_crashExeSize))
	{
		return 0;
	}
	const u8 *strings = s_crashExe + symbols + numSymbols * 18u;
	u32 best = 0xffffffffu;
	u32 bestRva = 0;
	for (u32 i = 0; i < numSymbols; i++)
	{
		const u8 *s = s_crashExe + symbols + i * 18u;
		const s16 section = (s16)(s[12] | (s[13] << 8));
		const u16 type = (u16)(s[14] | (s[15] << 8));
		const u8 storage = s[16];
		if ((section > 0) && ((u32)section <= numSections) && (((type >> 4) & 3) == 2) && ((storage == 2) || (storage == 3)))
		{
			const u32 at = NativeCrash_U32(sections + (u32)(section - 1) * 40u + 12) + NativeCrash_U32(s + 8);
			if ((at <= rva) && ((best == 0xffffffffu) || (at > bestRva)))
			{
				best = i;
				bestRva = at;
			}
		}
		i += s[17];
	}
	if (best == 0xffffffffu)
	{
		return 0;
	}
	const u8 *s = s_crashExe + symbols + best * 18u;
	char raw[256];
	if (NativeCrash_U32(s) == 0)
	{
		const u32 at = NativeCrash_U32(s + 4);
		const u32 strSize = NativeCrash_U32(strings);
		if ((at >= strSize) || ((u32)(strings - s_crashExe) + at >= s_crashExeSize))
		{
			return 0;
		}
		snprintf(raw, sizeof(raw), "%s", (const char *)strings + at);
	}
	else
	{
		snprintf(raw, sizeof(raw), "%.8s", (const char *)s);
	}
	// i386 C names carry a leading underscore and stdcall ones @N.
	const char *from = (raw[0] == '_') ? raw + 1 : raw;
	char *at = strchr(raw, '@');
	if ((at != NULL) && (at > from))
	{
		*at = '\0';
	}
	snprintf(name, cap, "%s", from);
	*offset = rva - bestRva;
	return 1;
}

internal b32 NativeCrash_Readable(const void *p, size_t size)
{
	MEMORY_BASIC_INFORMATION info;
	if ((p == NULL) || (VirtualQuery(p, &info, sizeof(info)) == 0) || (info.State != MEM_COMMIT))
	{
		return 0;
	}
	if ((info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0)
	{
		return 0;
	}
	return (const u8 *)p + size <= (const u8 *)info.BaseAddress + info.RegionSize;
}

// "Function+0x1c (exe+0x477b4)", or "module.dll+0x1234" outside the exe.
internal void NativeCrash_Describe(uintptr_t addr, char *out, size_t cap)
{
	HMODULE module = NULL;
	char path[MAX_PATH];
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &module) ||
	    (module == NULL))
	{
		snprintf(out, cap, "0x%08lx (no module)", (unsigned long)addr);
		return;
	}
	const uintptr_t base = (uintptr_t)module;
	if (module == GetModuleHandleA(NULL))
	{
		char name[256];
		u32 offset = 0;
		if (NativeCrash_ExeName((u32)(addr - base), name, sizeof(name), &offset))
		{
			snprintf(out, cap, "%s+0x%lx (exe+0x%lx)", name, (unsigned long)offset, (unsigned long)(addr - base));
		}
		else
		{
			snprintf(out, cap, "exe+0x%lx", (unsigned long)(addr - base));
		}
		return;
	}
	DWORD len = GetModuleFileNameA(module, path, sizeof(path));
	const char *file = path;
	for (DWORD i = 0; i < len; i++)
	{
		if ((path[i] == '\\') || (path[i] == '/'))
		{
			file = path + i + 1;
		}
	}
	snprintf(out, cap, "%s+0x%lx", (len > 0) ? file : "?", (unsigned long)(addr - base));
}

internal const char *NativeCrash_ExceptionName(DWORD code)
{
	switch (code)
	{
	case EXCEPTION_ACCESS_VIOLATION: return "access violation";
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
	case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned data";
	case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float divide by zero";
	case EXCEPTION_FLT_INVALID_OPERATION: return "invalid float operation";
	case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
	case EXCEPTION_IN_PAGE_ERROR: return "page could not be read";
	case EXCEPTION_INT_DIVIDE_BY_ZERO: return "divide by zero";
	case EXCEPTION_INT_OVERFLOW: return "integer overflow";
	case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
	case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
	case 0xC0000409: return "stack buffer overrun or fast fail";
	case 0xE0000CA1: return "abort";
	case 0xE0000CA2: return "invalid argument to the C runtime";
	default: return "exception";
	}
}

// A return address: the bytes before it are a call (E8 rel32, FF /2 through a register or memory).
internal b32 NativeCrash_AfterCall(uintptr_t at)
{
	const u8 *p = (const u8 *)at;
	if (!NativeCrash_Readable(p - 7, 7))
	{
		return 0;
	}
	return (p[-5] == 0xE8) || ((p[-2] == 0xFF) && ((p[-1] & 0x38) == 0x10)) || ((p[-3] == 0xFF) && ((p[-2] & 0x38) == 0x10)) ||
	       ((p[-6] == 0xFF) && ((p[-5] & 0x38) == 0x10)) || ((p[-7] == 0xFF) && ((p[-6] & 0x38) == 0x10));
}

internal b32 NativeCrash_InExeText(uintptr_t at)
{
	const uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
	const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
	const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
	const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
	for (u32 i = 0; i < nt->FileHeader.NumberOfSections; i++)
	{
		if ((sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) && (at >= base + sec[i].VirtualAddress) &&
		    (at < base + sec[i].VirtualAddress + sec[i].Misc.VirtualSize))
		{
			return 1;
		}
	}
	return 0;
}

typedef struct
{
	DWORD ThreadId;
	EXCEPTION_POINTERS *ExceptionPointers;
	BOOL ClientPointers;
} NativeCrashDumpInfo;

typedef BOOL(WINAPI *NativeCrashMiniDumpWriteDump)(HANDLE, DWORD, HANDLE, DWORD, const NativeCrashDumpInfo *, const void *, const void *);

// A minidump beside the report: the threads, the stacks, the game's data sections (its PS1 memory) for a debugger.
internal void NativeCrash_Dump(EXCEPTION_POINTERS *info, DWORD threadId)
{
	char dir[600];
	char path[700];
	HMODULE dbghelp = LoadLibraryA("dbghelp.dll");
	NativeCrashMiniDumpWriteDump write = dbghelp ? (NativeCrashMiniDumpWriteDump)(void *)GetProcAddress(dbghelp, "MiniDumpWriteDump") : NULL;
	if (write == NULL)
	{
		return;
	}
	NativeCrash_Dir(dir, sizeof(dir));
	snprintf(path, sizeof(path), "%s/crash-%s.dmp", dir, s_crashStamp);
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
	{
		return;
	}
	NativeCrashDumpInfo dumpInfo = {threadId, info, FALSE};
	// MiniDumpWithDataSegs | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo
	const DWORD kind = 0x1 | 0x40 | 0x1000;
	const BOOL ok = write(GetCurrentProcess(), GetCurrentProcessId(), file, kind, &dumpInfo, NULL, NULL);
	CloseHandle(file);
	if (ok)
	{
		NativeCrash_Put("minidump: crash-%s.dmp\n", s_crashStamp);
	}
	else
	{
		DeleteFileA(path);
	}
}

internal enum NativeCrashKind NativeCrash_Kind(const EXCEPTION_RECORD *rec)
{
	switch (rec->ExceptionCode)
	{
	case EXCEPTION_ACCESS_VIOLATION:
		if (rec->NumberParameters >= 1)
		{
			return (rec->ExceptionInformation[0] == 0) ? NATIVE_CRASH_KIND_READ
			       : (rec->ExceptionInformation[0] == 8) ? NATIVE_CRASH_KIND_RUN
			                                              : NATIVE_CRASH_KIND_WRITE;
		}
		return NATIVE_CRASH_KIND_MEMORY;
	case EXCEPTION_IN_PAGE_ERROR: return NATIVE_CRASH_KIND_DISK;
	case EXCEPTION_STACK_OVERFLOW: return NATIVE_CRASH_KIND_STACK;
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
	case EXCEPTION_FLT_DIVIDE_BY_ZERO: return NATIVE_CRASH_KIND_DIV0;
	case 0xC0000409:
	case 0xE0000CA1: return NATIVE_CRASH_KIND_ABORT;
	case 0xE0000CA2: return NATIVE_CRASH_KIND_CRT;
	case EXCEPTION_ILLEGAL_INSTRUCTION:
	case EXCEPTION_PRIV_INSTRUCTION: return NATIVE_CRASH_KIND_CPU;
	default: return NATIVE_CRASH_KIND_OTHER;
	}
}

internal void NativeCrash_Report(EXCEPTION_POINTERS *info, DWORD threadId)
{
	const EXCEPTION_RECORD *rec = info->ExceptionRecord;
	const CONTEXT *ctx = info->ContextRecord;
	char what[200];
	char where[400];
	char fn[300];

	NativeCrash_Clock();
	NativeCrash_Describe((uintptr_t)rec->ExceptionAddress, where, sizeof(where));
	if ((rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || rec->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) && (rec->NumberParameters >= 2))
	{
		const ULONG_PTR kind = rec->ExceptionInformation[0];
		snprintf(what, sizeof(what), "%s %s 0x%08lx (0x%08lx)", NativeCrash_ExceptionName(rec->ExceptionCode),
		         (kind == 0) ? "reading" : (kind == 8) ? "running" : "writing", (unsigned long)rec->ExceptionInformation[1],
		         (unsigned long)rec->ExceptionCode);
	}
	else
	{
		snprintf(what, sizeof(what), "%s (0x%08lx)", NativeCrash_ExceptionName(rec->ExceptionCode), (unsigned long)rec->ExceptionCode);
	}
	snprintf(fn, sizeof(fn), "%s", where);
	char *cut = strchr(fn, '+');
	if (cut != NULL)
	{
		*cut = '\0';
	}
	// fn: the function's name, "exe" (no name for that spot), a DLL's file name, or "0x... (no module)": nowhere.
	NativeCrash_Words(NativeCrash_Kind(rec), (strstr(fn, "(no module)") != NULL) ? NULL : fn);

	NativeCrash_Head(what, where);
#if defined(_M_IX86) || defined(__i386__)
	NativeCrash_Put("\nregisters: eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx\n           ebp %08lx esp %08lx eip %08lx flags %08lx\n",
	                (unsigned long)ctx->Eax, (unsigned long)ctx->Ebx, (unsigned long)ctx->Ecx, (unsigned long)ctx->Edx, (unsigned long)ctx->Esi,
	                (unsigned long)ctx->Edi, (unsigned long)ctx->Ebp, (unsigned long)ctx->Esp, (unsigned long)ctx->Eip, (unsigned long)ctx->EFlags);

	// The calls that led here: the frame-pointer chain where the code keeps one, then the return addresses found
	// on the stack (optimised code often keeps none), each a call's own.
	NativeCrash_Put("\ncalls (newest first):\n  %s\n", where);
	{
		uintptr_t frame = ctx->Ebp;
		for (u32 i = 0; i < NATIVE_CRASH_FRAMES; i++)
		{
			if (!NativeCrash_Readable((const void *)frame, 8))
			{
				break;
			}
			const uintptr_t next = ((const uintptr_t *)frame)[0];
			const uintptr_t ret = ((const uintptr_t *)frame)[1];
			if (!NativeCrash_InExeText(ret) || !NativeCrash_AfterCall(ret))
			{
				break;
			}
			NativeCrash_Describe(ret, where, sizeof(where));
			NativeCrash_Put("  %s\n", where);
			if (next <= frame)
			{
				break;
			}
			frame = next;
		}
	}
	NativeCrash_Put("\nreturn addresses on the stack:\n");
	{
		const uintptr_t *sp = (const uintptr_t *)ctx->Esp;
		u32 shown = 0;
		for (u32 i = 0; (i < 2048) && (shown < NATIVE_CRASH_FRAMES); i++)
		{
			if (!NativeCrash_Readable(sp + i, sizeof(*sp)))
			{
				break;
			}
			const uintptr_t v = sp[i];
			if (NativeCrash_InExeText(v) && NativeCrash_AfterCall(v))
			{
				NativeCrash_Describe(v, where, sizeof(where));
				NativeCrash_Put("  [esp+0x%03x] %s\n", i * 4, where);
				shown++;
			}
		}
	}
#endif
	NativeCrash_Dump(info, threadId);
	NativeCrash_FileTail("settings", s_crashConfig, 8000);
	NativeCrash_Tail();
	NativeCrash_Save();
}

// The report is written on a thread of its own, made at start: a stack overflow leaves the crashed thread no room.
global_variable HANDLE s_crashWake;
global_variable HANDLE s_crashDone;
global_variable EXCEPTION_POINTERS *s_crashInfo;
global_variable DWORD s_crashThread;
global_variable volatile LONG s_crashing;

internal DWORD WINAPI NativeCrash_Writer(LPVOID unused)
{
	(void)unused;
	WaitForSingleObject(s_crashWake, INFINITE);
	NativeCrash_Report(s_crashInfo, s_crashThread);
	SetEvent(s_crashDone);
	return 0;
}

internal LONG WINAPI NativeCrash_Filter(EXCEPTION_POINTERS *info)
{
	if (InterlockedExchange(&s_crashing, 1) != 0)
	{
		// A second crash (another thread, or the writer itself): the first one's report stands.
		Sleep(60000);
		return EXCEPTION_EXECUTE_HANDLER;
	}
	s_crashInfo = info;
	s_crashThread = GetCurrentThreadId();
	if ((s_crashWake != NULL) && (s_crashDone != NULL))
	{
		SetEvent(s_crashWake);
		WaitForSingleObject(s_crashDone, 60000);
	}
	else
	{
		NativeCrash_Report(info, s_crashThread);
	}
	// The process ends with the exception's code as its exit code (the launcher shows it), without Windows' own
	// "stopped working" box: the report has it all.
	return EXCEPTION_EXECUTE_HANDLER;
}

internal void NativeCrash_Abort(int sig)
{
	(void)sig;
	RaiseException(0xE0000CA1, EXCEPTION_NONCONTINUABLE, 0, NULL);
}

internal void NativeCrash_InvalidParameter(const wchar_t *expr, const wchar_t *func, const wchar_t *file, unsigned int line, uintptr_t reserved)
{
	(void)expr;
	(void)func;
	(void)file;
	(void)line;
	(void)reserved;
	RaiseException(0xE0000CA2, EXCEPTION_NONCONTINUABLE, 0, NULL);
}

void NativeCrash_Install(int argc, char **argv)
{
	s_crashStarted = time(NULL);
	for (int i = 1; i + 1 < argc; i++)
	{
		if (strcmp(argv[i], "--config") == 0)
		{
			NativeCrash_SetConfigPath(argv[i + 1]);
		}
	}
	s_crashWake = CreateEventA(NULL, FALSE, FALSE, NULL);
	s_crashDone = CreateEventA(NULL, TRUE, FALSE, NULL);
	HANDLE writer = CreateThread(NULL, 256 * 1024, NativeCrash_Writer, NULL, 0, NULL);
	if (writer != NULL)
	{
		CloseHandle(writer);
	}
	SetUnhandledExceptionFilter(NativeCrash_Filter);
	signal(SIGABRT, NativeCrash_Abort);
	_set_invalid_parameter_handler(NativeCrash_InvalidParameter);
	// Windows Error Reporting's own dialog never comes up: the report is ours.
	SetErrorMode(SetErrorMode(0) | SEM_NOGPFAULTERRORBOX);
}

// ------------------------------------------------------------------------------------------------- Linux, macOS

#else

global_variable volatile sig_atomic_t s_crashing;

internal const char *NativeCrash_SignalName(int sig)
{
	switch (sig)
	{
	case SIGSEGV: return "segmentation fault";
	case SIGFPE: return "arithmetic error";
	case SIGILL: return "illegal instruction";
	case SIGABRT: return "abort";
	default: return "signal";
	}
}

// Plain C signals (the build is strict C17: no sigaction): enough for a report, its calls by address.
internal void NativeCrash_Signal(int sig)
{
	char what[160];
	if (s_crashing)
	{
		return;
	}
	s_crashing = 1;
	NativeCrash_Clock();
	snprintf(what, sizeof(what), "%s (signal %d)", NativeCrash_SignalName(sig), sig);
	NativeCrash_Words((sig == SIGSEGV)   ? NATIVE_CRASH_KIND_MEMORY
	                  : (sig == SIGFPE)  ? NATIVE_CRASH_KIND_DIV0
	                  : (sig == SIGILL)  ? NATIVE_CRASH_KIND_CPU
	                  : (sig == SIGABRT) ? NATIVE_CRASH_KIND_ABORT
	                                     : NATIVE_CRASH_KIND_OTHER,
	                  NULL);
	NativeCrash_Head(what, "see the calls");
#if defined(__GLIBC__)
	{
		void *frames[NATIVE_CRASH_FRAMES];
		int count = backtrace(frames, NATIVE_CRASH_FRAMES);
		NativeCrash_Put("\ncalls (newest first; addr2line -f -e ctr_native names them):\n");
		for (int i = 0; i < count; i++)
		{
			NativeCrash_Put("  %p\n", frames[i]);
		}
	}
#endif
	NativeCrash_FileTail("settings", s_crashConfig, 8000);
	NativeCrash_Tail();
	NativeCrash_Save();
	signal(sig, SIG_DFL);
	raise(sig); // the default action now, so the exit says what happened
}

void NativeCrash_Install(int argc, char **argv)
{
	s_crashStarted = time(NULL);
	for (int i = 1; i + 1 < argc; i++)
	{
		if (strcmp(argv[i], "--config") == 0)
		{
			NativeCrash_SetConfigPath(argv[i + 1]);
		}
	}
	signal(SIGSEGV, NativeCrash_Signal);
	signal(SIGFPE, NativeCrash_Signal);
	signal(SIGILL, NativeCrash_Signal);
	signal(SIGABRT, NativeCrash_Signal);
}

#endif
