#include "platform/native_crash_words.h"

#include <stdio.h>
#include <string.h>


// The level IDs this file needs (include/namespace_Level.h's, which needs the game's other headers; the unity build
// checks they still agree, below).
#define NATIVE_CRASH_LEVEL_INTRO_FIRST 30 // INTRO_RACE_TODAY
#define NATIVE_CRASH_LEVEL_MAIN_MENU   39 // MAIN_MENU_LEVEL
#define NATIVE_CRASH_LEVEL_GARAGE      40 // ADVENTURE_GARAGE
#define NATIVE_CRASH_LEVEL_CREDITS_END 63 // CREDITS_MEGUMI
#define NATIVE_CRASH_LEVEL_SCRAPBOOK   64 // SCRAPBOOK

#ifdef CTR_NATIVE_NAMESPACE_LEVEL_H
_Static_assert((INTRO_RACE_TODAY == NATIVE_CRASH_LEVEL_INTRO_FIRST) && (MAIN_MENU_LEVEL == NATIVE_CRASH_LEVEL_MAIN_MENU) &&
                   (ADVENTURE_GARAGE == NATIVE_CRASH_LEVEL_GARAGE) && (CREDITS_MEGUMI == NATIVE_CRASH_LEVEL_CREDITS_END) &&
                   (SCRAPBOOK == NATIVE_CRASH_LEVEL_SCRAPBOOK) && (CRASH_COVE == 3) && (TURBO_TRACK == 17) && (CITADEL_CITY == 29),
               "crash words: the level IDs moved");
#endif

// See include/platform/native_crash_words.h. The settings named here are the CTR Launcher's own words for them
// (launcher/src/menu.ts), so a player finds them where the advice says.

// What crashed, from the name of the function the crash was in, or the DLL's: the first row whose start fits wins.
struct NativeCrashArea
{
	const char *prefix; // a function name's start; "dll:" then a DLL file name's start, in lower case
	const char *code;   // the error code's first part
	const char *what;   // who did it, to start a sentence
	const char *fix;    // what to try
};

#define NATIVE_CRASH_FIX_DRIVER "Update your graphics driver, then play again. If it keeps happening, try Graphics > UPSCALING and ANTI-ALIASING off."
#define NATIVE_CRASH_FIX_DISC   "Choose your disc again with CHOOSE DISC (the whole .cue and .bin, or the .iso), then play again."
#define NATIVE_CRASH_FIX_GAME                                                                                                                  \
	"If it happens again at the same spot, put the settings you changed back one at a time (Display > FRAME RATE, FIELD OF VIEW and WIDESCREEN, " \
	"Graphics > PS1 WOBBLE EFFECT, your mods) to find the one, and send this report along."

static const struct NativeCrashArea s_crashAreas[] = {
    {"NativeSmooth_", "60FPS", "The 60 FPS smoother", "Set Display > FRAME RATE back to 30, then play again."},
    {"NativeGte_Precise", "WOBBLE", "The steady 3D (PS1 WOBBLE EFFECT off)", "Turn Graphics > PS1 WOBBLE EFFECT on, then play again."},
    {"NativePrecise_", "WOBBLE", "The steady 3D (PS1 WOBBLE EFFECT off)", "Turn Graphics > PS1 WOBBLE EFFECT on, then play again."},
    {"NativeFont_", "HDTEXT", "HD text", "Turn Graphics > HD TEXT off, then play again."},
    {"NativeMods_", "MODS", "A mod", "Turn your mods off under Mods, then back on one at a time to find the one."},
    {"NativeSkins_", "SKINS", "A racer's skin", "Put the racers' ORIGINAL look back under Mods, then play again."},
    {"NativeHdSkin", "SKINS", "A racer's HD skin", "Put the racers' ORIGINAL look back under Mods, then play again."},
    {"NativeHd_", "SKINS", "A racer's HD skin", "Put the racers' ORIGINAL look back under Mods, then play again."},
    {"NativeHud_", "HUD", "The widescreen HUD", "Turn Display > WIDESCREEN off, then play again."},
    {"NativeExtras_", "EXTRAS", "The Extras (cheats, field of view, camera)", "Put the Extras and Cheats you changed back, then play again."},
    {"NativeAudio_", "AUDIO", "The sound", "Check your speakers or headset are plugged in and on, then play again."},
    {"NativeLibSpu_", "AUDIO", "The sound", "Check your speakers or headset are plugged in and on, then play again."},
    {"NativeInput_", "INPUT", "The controls", "Unplug the pads you aren't using, then play again."},
    {"NativeCD_", "DISC", "Reading your disc", NATIVE_CRASH_FIX_DISC},
    {"NativeDiscImage_", "DISC", "Reading your disc", NATIVE_CRASH_FIX_DISC},
    {"NativeAssets_", "DISC", "Reading the game's files", NATIVE_CRASH_FIX_DISC},
    {"NativeSTR_", "MOVIE", "A movie (the game's videos)", "Turn Extras > SKIP INTRO on to pass the intro's movies, and choose your disc again."},
    {"NativeMemcard", "SAVE", "The memory card (your saves)", "Check the game's folder can be written to and its drive has free space."},
    {"NativeConfig_", "SETTINGS", "Reading the settings", "Put the settings you changed last back, then play again."},
    {"NativeRenderer_", "RENDER", "The renderer", NATIVE_CRASH_FIX_DRIVER},
    {"NativeGpu", "RENDER", "The renderer", NATIVE_CRASH_FIX_DRIVER},
    {"NativeHdDraw_", "RENDER", "The renderer", NATIVE_CRASH_FIX_DRIVER},
    {"NativeLayers_", "RENDER", "The renderer", NATIVE_CRASH_FIX_DRIVER},
    {"NativePrimMem_", "RENDER", "The renderer's memory", NATIVE_CRASH_FIX_DRIVER},
    {"NativeClipMem_", "RENDER", "The renderer's memory", NATIVE_CRASH_FIX_DRIVER},
    {"NativeCheckpoint", "STATE", "A save state", "Don't load that save state again; start the race over."},
    {"NativeSaveState_", "STATE", "A save state", "Don't load that save state again; start the race over."},
    {"Platform_", "PC", "The PC side (window, timing, input)", NATIVE_CRASH_FIX_GAME},
    // Graphics drivers: AMD, NVIDIA, Intel, and Windows' own OpenGL.
    {"dll:ati", "DRIVER", "Your AMD graphics driver", NATIVE_CRASH_FIX_DRIVER},
    {"dll:amd", "DRIVER", "Your AMD graphics driver", NATIVE_CRASH_FIX_DRIVER},
    {"dll:nvogl", "DRIVER", "Your NVIDIA graphics driver", NATIVE_CRASH_FIX_DRIVER},
    {"dll:nvd3d", "DRIVER", "Your NVIDIA graphics driver", NATIVE_CRASH_FIX_DRIVER},
    {"dll:ig", "DRIVER", "Your Intel graphics driver", NATIVE_CRASH_FIX_DRIVER},
    {"dll:opengl32", "DRIVER", "OpenGL (your graphics driver)", NATIVE_CRASH_FIX_DRIVER},
    {"dll:sdl", "SDL", "SDL (the window, sound and pads)", NATIVE_CRASH_FIX_GAME},
    {"dll:", "WINDOWS", "A part of Windows", NATIVE_CRASH_FIX_GAME},
};

static const char *s_crashLevels[] = {
    /*  0 */ "Dingo Canyon", "Dragon Mines", "Blizzard Bluff", "Crash Cove", "Tiger Temple",
    /*  5 */ "Papu's Pyramid", "Roo's Tubes", "Hot Air Skyway", "Sewer Speedway", "Mystery Caves",
    /* 10 */ "Cortex Castle", "N. Gin Labs", "Polar Pass", "Oxide Station", "Coco Park",
    /* 15 */ "Tiny Arena", "Slide Coliseum", "Turbo Track", "Nitro Court", "Rampage Ruins",
    /* 20 */ "Parking Lot", "Skull Rock", "The North Bowl", "Rocky Road", "Lab Basement",
    /* 25 */ "Gem Stone Valley", "N. Sanity Beach", "The Lost Ruins", "Glacier Park", "Citadel City",
    /* 30 */ "the intro", "the intro", "the intro", "the intro", "the intro",
    /* 35 */ "the intro", "the intro", "the intro", "the intro", "the main menu",
    /* 40 */ "the adventure character select", "the Naughty Dog crate intro", "Oxide's ending", "Oxide's true ending", "the credits",
    /* 45 */ "the credits", "the credits", "the credits", "the credits", "the credits",
    /* 50 */ "the credits", "the credits", "the credits", "the credits", "the credits",
    /* 55 */ "the credits", "the credits", "the credits", "the credits", "the credits",
    /* 60 */ "the credits", "the credits", "the credits", "the credits", "the scrapbook",
};

const char *NativeCrashWords_Level(int levelID)
{
	if ((levelID < 0) || ((size_t)levelID >= sizeof(s_crashLevels) / sizeof(s_crashLevels[0])))
	{
		return NULL;
	}
	return s_crashLevels[levelID];
}

static const char *NativeCrashWords_Kind(enum NativeCrashKind kind, const char **code)
{
	switch (kind)
	{
	case NATIVE_CRASH_KIND_READ: *code = "READ"; return "read memory that wasn't there";
	case NATIVE_CRASH_KIND_WRITE: *code = "WRITE"; return "wrote to memory it may not touch";
	case NATIVE_CRASH_KIND_RUN: *code = "RUN"; return "jumped to code that wasn't there";
	case NATIVE_CRASH_KIND_MEMORY: *code = "MEMORY"; return "used memory that wasn't there";
	case NATIVE_CRASH_KIND_STACK: *code = "STACK"; return "ran out of stack (calls that never ended)";
	case NATIVE_CRASH_KIND_DIV0: *code = "DIV0"; return "divided by zero";
	case NATIVE_CRASH_KIND_ABORT: *code = "ABORT"; return "stopped itself when it found something wrong";
	case NATIVE_CRASH_KIND_CRT: *code = "CRT"; return "gave the C runtime a value it refused";
	case NATIVE_CRASH_KIND_CPU: *code = "CPU"; return "met an instruction your processor doesn't run";
	case NATIVE_CRASH_KIND_DISK: *code = "DISK"; return "could not read part of a file from the drive";
	case NATIVE_CRASH_KIND_OTHER:
	default: *code = "ERROR"; return "stopped with an error";
	}
}

// "while loading Crash Cove", "on Crash Cove", "during the credits", or "" when the level is not known.
static void NativeCrashWords_When(char *out, size_t cap, const struct NativeCrashWhen *when)
{
	const char *level = (when != NULL) ? NativeCrashWords_Level(when->levelID) : NULL;
	const char *how = "on";

	if (level == NULL)
	{
		snprintf(out, cap, "%s", ((when != NULL) && when->loading) ? ", while a level was loading" : "");
		return;
	}
	if (when->loading)
	{
		how = "while loading";
	}
	else if ((when->levelID >= NATIVE_CRASH_LEVEL_INTRO_FIRST) && (when->levelID <= NATIVE_CRASH_LEVEL_CREDITS_END) &&
	         (when->levelID != NATIVE_CRASH_LEVEL_MAIN_MENU) && (when->levelID != NATIVE_CRASH_LEVEL_GARAGE))
	{
		how = "during";
	}
	else if ((when->levelID == NATIVE_CRASH_LEVEL_GARAGE) || (when->levelID == NATIVE_CRASH_LEVEL_SCRAPBOOK))
	{
		how = "in";
	}
	snprintf(out, cap, ", %s %s", how, level);
}

static int NativeCrashWords_Starts(const char *s, const char *prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

static const struct NativeCrashArea *NativeCrashWords_Area(const char *place, char *dll, size_t dllCap)
{
	const size_t count = sizeof(s_crashAreas) / sizeof(s_crashAreas[0]);
	const size_t len = (place != NULL) ? strlen(place) : 0;
	int isDll = (len > 4) && ((strcmp(place + len - 4, ".dll") == 0) || (strcmp(place + len - 4, ".DLL") == 0));

	dll[0] = '\0';
	if (isDll)
	{
		size_t i = 0;

		for (; (i + 1 < dllCap) && (place[i] != '\0'); i++)
		{
			dll[i] = (char)(((place[i] >= 'A') && (place[i] <= 'Z')) ? place[i] - 'A' + 'a' : place[i]);
		}
		dll[i] = '\0';
	}
	for (size_t i = 0; (place != NULL) && (i < count); i++)
	{
		const char *prefix = s_crashAreas[i].prefix;

		if (NativeCrashWords_Starts(prefix, "dll:") ? (isDll && NativeCrashWords_Starts(dll, prefix + 4)) : (!isDll && NativeCrashWords_Starts(place, prefix)))
		{
			return &s_crashAreas[i];
		}
	}
	return NULL;
}

void NativeCrashWords_Make(struct NativeCrashWords *out, enum NativeCrashKind kind, const char *place, const struct NativeCrashWhen *when)
{
	static const struct NativeCrashArea game = {"", "GAME", "The game's own code", NATIVE_CRASH_FIX_GAME};
	static const struct NativeCrashArea nowhere = {"", "GAME", "The game", NATIVE_CRASH_FIX_GAME};
	char dll[64];
	char whenText[96];
	char who[160];
	const char *kindCode = "";
	const char *did = NativeCrashWords_Kind(kind, &kindCode);
	const struct NativeCrashArea *area = NativeCrashWords_Area(place, dll, sizeof(dll));
	const int named = (place != NULL) && (strcmp(place, "exe") != 0) && (dll[0] == '\0');

	if (area == NULL)
	{
		area = (place != NULL) ? &game : &nowhere;
	}
	// Drawing a 60 FPS in-between picture: the smoother's doing, whichever of the game's functions it was in (only a
	// part of the PC side named on its own, a mod's or a driver's, says more).
	if ((when != NULL) && when->smoothPass && ((area == &game) || (area == &nowhere) || (strcmp(area->code, "RENDER") == 0)))
	{
		area = &s_crashAreas[0];
		if (named)
		{
			snprintf(who, sizeof(who), "The 60 FPS smoother, drawing an in-between picture in %s,", place);
		}
		else
		{
			snprintf(who, sizeof(who), "The 60 FPS smoother, drawing an in-between picture,");
		}
	}
	else if (dll[0] != '\0')
	{
		snprintf(who, sizeof(who), "%s (%s)", area->what, dll);
	}
	else if (named && (area == &game))
	{
		snprintf(who, sizeof(who), "%s (%s)", area->what, place);
	}
	else
	{
		snprintf(who, sizeof(who), "%s", area->what);
	}

	NativeCrashWords_When(whenText, sizeof(whenText), when);
	snprintf(out->code, sizeof(out->code), "%s-%s", area->code, kindCode);
	snprintf(out->what, sizeof(out->what), "%s %s%s.", who, did, whenText);
	snprintf(out->fix, sizeof(out->fix), "%s", area->fix);
}
