#ifndef NATIVE_CRASH_WORDS_H
#define NATIVE_CRASH_WORDS_H

// A crash in words a player can read (platform/native_crash_words.c): an error code short enough to quote, what
// happened, and what to try (beard 2026-12-05: "write better error codes"). The crash report (native_crash.c) puts
// them on top, its one line in crashes.txt carries them, and the CTR Launcher shows them when the game stops.
// Nothing here reads the game or the OS, so tests/native_crash_words_test.c runs it alone.

#include <stddef.h>

// What the processor said went wrong.
enum NativeCrashKind
{
	NATIVE_CRASH_KIND_READ,  // read memory that isn't there
	NATIVE_CRASH_KIND_WRITE, // wrote to memory it may not
	NATIVE_CRASH_KIND_RUN,   // jumped to code that isn't there
	NATIVE_CRASH_KIND_MEMORY, // used memory that isn't there (off Windows: a segmentation fault says no more)
	NATIVE_CRASH_KIND_STACK, // ran out of stack
	NATIVE_CRASH_KIND_DIV0,  // divided by zero
	NATIVE_CRASH_KIND_ABORT, // stopped itself (abort, a failed check, a fast fail)
	NATIVE_CRASH_KIND_CRT,   // a bad value to the C runtime
	NATIVE_CRASH_KIND_CPU,   // an instruction this processor doesn't run
	NATIVE_CRASH_KIND_DISK,  // a page of a file could not be read from the drive
	NATIVE_CRASH_KIND_OTHER,
};

// Where the game was.
struct NativeCrashWhen
{
	int levelID;    // gGT->levelID
	int loading;    // a level was loading
	int smoothPass; // a 60 FPS in-between picture was being drawn (native_smooth.c)
};

struct NativeCrashWords
{
	char code[40];  // "60FPS-READ": what crashed, then how
	char what[320]; // "The 60 FPS smoother read memory that wasn't there, while loading the main menu."
	char fix[320];  // "Set Display > FRAME RATE back to 30, then play again."
};

// `place`: the function the crash was in ("NativeSmooth_Capture"), "exe" for the game with no name for the spot, a
// DLL's file name ("atioglxx.dll"), or NULL when the crash was in no module at all.
void NativeCrashWords_Make(struct NativeCrashWords *out, enum NativeCrashKind kind, const char *place, const struct NativeCrashWhen *when);

// "Crash Cove", "the main menu", ... or NULL for an ID the game has no level for.
const char *NativeCrashWords_Level(int levelID);

#endif
