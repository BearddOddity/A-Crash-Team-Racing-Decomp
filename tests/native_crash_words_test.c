// The crash report's words (platform/native_crash_words.c): the error code, what happened and what to try.

#include "platform/native_crash_words.h"

#include <stdio.h>
#include <string.h>

static int s_failed;

static void Expect(const char *label, const char *got, const char *want)
{
	if (strcmp(got, want) != 0)
	{
		printf("FAIL %s:\n  got  \"%s\"\n  want \"%s\"\n", label, got, want);
		s_failed++;
	}
}

static void ExpectHas(const char *label, const char *got, const char *part)
{
	if (strstr(got, part) == NULL)
	{
		printf("FAIL %s: \"%s\" lacks \"%s\"\n", label, got, part);
		s_failed++;
	}
}

int main(void)
{
	struct NativeCrashWords w;

	// beard's crash of 2026-12-05: the 60 FPS smoother while the main menu loaded.
	{
		const struct NativeCrashWhen when = {39, 1, 0};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "NativeSmooth_Capture", &when);
		Expect("smooth code", w.code, "60FPS-READ");
		Expect("smooth what", w.what, "The 60 FPS smoother read memory that wasn't there, while loading the main menu.");
		ExpectHas("smooth fix", w.fix, "FRAME RATE back to 30");
	}

	// The game's own code, in a race.
	{
		const struct NativeCrashWhen when = {3, 0, 0};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_WRITE, "CTR_CycleTex_AllModels", &when);
		Expect("game code", w.code, "GAME-WRITE");
		Expect("game what", w.what, "The game's own code (CTR_CycleTex_AllModels) wrote to memory it may not touch, on Crash Cove.");
		ExpectHas("game fix", w.fix, "one at a time");
	}

	// The game's code, but drawing a 60 FPS in-between picture: the smoother's doing.
	{
		const struct NativeCrashWhen when = {17, 0, 1};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "MainFrame_RenderFrame", &when);
		Expect("smooth pass code", w.code, "60FPS-READ");
		Expect("smooth pass what", w.what,
		       "The 60 FPS smoother, drawing an in-between picture in MainFrame_RenderFrame, read memory that wasn't there, on Turbo Track.");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "NativeRenderer_Draw", &when);
		Expect("smooth pass renderer", w.code, "60FPS-READ");
		// A mod stays a mod's, even in the in-between picture.
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "NativeMods_Read", &when);
		Expect("smooth pass mod", w.code, "MODS-READ");
	}

	// A graphics driver, by its DLL, any case.
	{
		const struct NativeCrashWhen when = {14, 0, 0};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "atioglxx.dll", &when);
		Expect("amd code", w.code, "DRIVER-READ");
		Expect("amd what", w.what, "Your AMD graphics driver (atioglxx.dll) read memory that wasn't there, on Coco Park.");
		ExpectHas("amd fix", w.fix, "Update your graphics driver");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_READ, "NVOGLV32.DLL", &when);
		Expect("nvidia code", w.code, "DRIVER-READ");
		ExpectHas("nvidia what", w.what, "NVIDIA");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_ABORT, "ntdll.dll", &when);
		Expect("windows code", w.code, "WINDOWS-ABORT");
		Expect("windows what", w.what, "A part of Windows (ntdll.dll) stopped itself when it found something wrong, on Coco Park.");
	}

	// A spot of the game with no name (a build without symbols), and a jump to nowhere.
	{
		const struct NativeCrashWhen when = {39, 0, 0};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_STACK, "exe", &when);
		Expect("nameless code", w.code, "GAME-STACK");
		Expect("nameless what", w.what, "The game's own code ran out of stack (calls that never ended), on the main menu.");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_RUN, NULL, &when);
		Expect("nowhere code", w.code, "GAME-RUN");
		Expect("nowhere what", w.what, "The game jumped to code that wasn't there, on the main menu.");
	}

	// The words for where the game was.
	{
		const struct NativeCrashWhen credits = {50, 0, 0};
		const struct NativeCrashWhen garage = {40, 0, 0};
		const struct NativeCrashWhen unknown = {200, 1, 0};
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_DIV0, "NativeFont_Glyph", &credits);
		Expect("credits", w.what, "HD text divided by zero, during the credits.");
		Expect("hd text code", w.code, "HDTEXT-DIV0");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_DISK, "NativeCD_Read", &garage);
		Expect("garage", w.what, "Reading your disc could not read part of a file from the drive, in the adventure character select.");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_OTHER, "NativeAudio_Mix", &unknown);
		Expect("unknown level", w.what, "The sound stopped with an error, while a level was loading.");
		NativeCrashWords_Make(&w, NATIVE_CRASH_KIND_MEMORY, "Platform_BeginFrame", NULL);
		Expect("no state", w.what, "The PC side (window, timing, input) used memory that wasn't there.");
		Expect("platform code", w.code, "PC-MEMORY");
	}

	// Every level the game has, named.
	for (int id = 0; id <= 64; id++)
	{
		if (NativeCrashWords_Level(id) == NULL)
		{
			printf("FAIL level %d has no name\n", id);
			s_failed++;
		}
	}
	Expect("level 3", NativeCrashWords_Level(3), "Crash Cove");
	Expect("level 17", NativeCrashWords_Level(17), "Turbo Track");
	Expect("level 39", NativeCrashWords_Level(39), "the main menu");
	Expect("level 64", NativeCrashWords_Level(64), "the scrapbook");
	if ((NativeCrashWords_Level(65) != NULL) || (NativeCrashWords_Level(-1) != NULL))
	{
		printf("FAIL a level past the game's has a name\n");
		s_failed++;
	}

	if (s_failed != 0)
	{
		printf("%d failed\n", s_failed);
		return 1;
	}
	printf("crash words: ok\n");
	return 0;
}
