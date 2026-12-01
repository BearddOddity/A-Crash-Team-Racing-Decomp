#include "platform/native_extras.h"

#include "platform/native_config.h"
#include "platform/native_precise.h"
#include "platform/native_renderer.h"

#include <math.h>
#include <stdlib.h>

// The game's own flag for each NATIVE_CHEAT_*, as its main-menu cheat codes set it (game/230/MM_CheatCodes.c).
static const u32 s_nativeCheatFlags[NATIVE_CHEAT_COUNT] = {
	CHEAT_WUMPA, CHEAT_MASK, CHEAT_TURBO, CHEAT_BOMBS, CHEAT_INVISIBLE, CHEAT_ENGINE,
	CHEAT_ICY, CHEAT_TURBOPAD, CHEAT_TURBOCOUNT, CHEAT_ONELAP, CHEAT_SUPERHARD, CHEAT_ADV,
};

// The cheats the game itself turns off for Adventure and Time Trial (game/230/MM_MenuFlow.c): kept off there.
#define NATIVE_EXTRAS_ITEM_CHEATS (CHEAT_WUMPA | CHEAT_TURBO | CHEAT_MASK | CHEAT_ENGINE | CHEAT_BOMBS)

int NativeExtras_SkipIntro(void)
{
	return g_nativeConfig.skipIntro != 0;
}

void NativeExtras_Frame(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	u32 flags = 0;

	if (gGT == NULL)
	{
		return;
	}

	if (g_nativeConfig.unlockAll)
	{
		// What the game's unlock codes give: the hidden characters, Turbo Track, the locked battle arenas and the
		// scrapbook. They are saved with the profile, as the codes' are.
		GAME_PROGRESS.unlocks[0] |= UNLOCK_CHARACTERS | GAME_UNLOCK_TRACKS_MASK;
		UNLOCK_ADV_BIT(GAME_PROGRESS.unlocks, GAME_UNLOCK_BIT_SCRAPBOOK);
	}

	if (g_nativeConfig.cheats == 0)
	{
		return;
	}
	for (int i = 0; i < NATIVE_CHEAT_COUNT; i++)
	{
		if (g_nativeConfig.cheats & (1 << i))
		{
			flags |= s_nativeCheatFlags[i];
		}
	}
	if ((gGT->gameMode1 & (ADVENTURE_MODE | TIME_TRIAL)) != 0)
	{
		flags &= ~(u32)NATIVE_EXTRAS_ITEM_CHEATS;
	}
	gGT->gameMode2 |= flags;
}

// The main menu's rows (game/230/D230.c) with QUIT below them: the game's own pause-menu word, so every language
// reads it. Up from QUIT is the last row above it, down from that row is QUIT; nothing else changes.
static struct MenuRow s_mainMenuQuitBasic[] = {
	{0x4C, 0, 1, 0, 0}, {0x4D, 0, 2, 1, 1}, {0x4E, 1, 3, 2, 2}, {0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4}, {0x51, 4, 6, 5, 5}, {LNG_QUIT, 5, 6, 6, 6}, {RECTMENU_STRING_NONE},
};
static struct MenuRow s_mainMenuQuitScrapbook[] = {
	{0x4C, 0, 1, 0, 0}, {0x4D, 0, 2, 1, 1}, {0x4E, 1, 3, 2, 2}, {0x4F, 2, 4, 3, 3},
	{0x50, 3, 5, 4, 4}, {0x51, 4, 6, 5, 5}, {0x234, 5, 7, 6, 6}, {LNG_QUIT, 6, 7, 7, 7}, {RECTMENU_STRING_NONE},
};

struct MenuRow *NativeExtras_MainMenuRows(struct MenuRow *rows, int scrapbook)
{
	if (g_nativeConfig.quitInMenu == 0)
	{
		return rows;
	}
	return scrapbook ? s_mainMenuQuitScrapbook : s_mainMenuQuitBasic;
}

void NativeExtras_DemoNow(void)
{
	static int s_demoStarted;

	if ((g_nativeConfig.demo == 0) || s_demoStarted)
	{
		return;
	}
	s_demoStarted = 1;
	GAME_TRACKER->boolSeenOxideIntro = 1;
	GAME_TRACKER->demoCountdownTimer = 1;
}

void NativeExtras_Quit(void)
{
	// The same way out as closing the window (platform/native_platform.c): the atexit shutdown saves and closes.
	exit(0);
}

int NativeExtras_DistanceToScreen(int h)
{
	const int fov = g_nativeConfig.fov;

	if ((fov == NATIVE_CONFIG_FOV_DEFAULT) || (h <= 0))
	{
		return h;
	}
	// The PS1's view is 90 degrees wide: half its width over H is tan(45) = 1. H scales by 1 / tan(fov / 2).
	const double half = (double)fov * 0.5 * 3.14159265358979323846 / 180.0;
	const int scaled = (int)((double)h / tan(half) + 0.5);
	return scaled < 1 ? 1 : scaled;
}

int NativeExtras_CameraDistance(int distance)
{
	if (g_nativeConfig.cameraDistance == 100)
	{
		return distance;
	}
	return (distance * g_nativeConfig.cameraDistance) / 100;
}

extern s32 g_nativeGteWideX;

// 16.16: 4:3 over the shape the frame is shown in; 1.0 when that is no wider than 4:3 or widescreen stretches.
static s32 NativeExtras_WideScale(void)
{
	int w = 4;
	int h = 3;

	if (!g_nativeConfig.widescreen || !g_nativeConfig.trueWidescreen)
	{
		return 0x10000;
	}
	NativeRenderer_GetPresentAspect(&w, &h);
	if ((w <= 0) || (h <= 0) || (w * 3 <= h * 4))
	{
		return 0x10000;
	}
	return (s32)(((s64)4 * h << 16) / ((s64)3 * w));
}

static int NativeExtras_IsUiView(const struct PushBuffer *pb)
{
	struct GameTracker *gGT = GAME_TRACKER;

	return (pb == NULL) || ((gGT != NULL) && (pb == &gGT->pushBuffer_UI)) || (pb == &GAME_SDATA_NAME(pushBuffer_DecalMP));
}

void NativeExtras_WideForView(const struct PushBuffer *pb)
{
	g_nativeGteWideX = NativeExtras_IsUiView(pb) ? 0x10000 : NativeExtras_WideScale();
}

// The HUD's elements, one frame's worth per draw buffer (the GPU draws a buffer after the next one is begun).
#define NATIVE_HUD_MAX_RANGES 256

struct NativeHudRange
{
	uintptr_t begin;
	uintptr_t end;
	float anchorX;
};

static struct NativeHudRange s_nativeHudRanges[2][NATIVE_HUD_MAX_RANGES];
static int s_nativeHudCount[2];
static float s_nativeHudScale[2] = {1.0f, 1.0f};
static uintptr_t s_nativeHudBase[2];
static int s_nativeHudBuffer;
static int s_nativeHudDepth;
static uintptr_t s_nativeHudBegin;
static float s_nativeHudAnchor;

static struct PrimMem *NativeHud_PrimMem(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	return ((gGT != NULL) && (gGT->backBuffer != NULL)) ? &gGT->backBuffer->primMem : NULL;
}

void NativeHud_FrameStart(void)
{
	struct PrimMem *primMem = NativeHud_PrimMem();
	const uintptr_t base = (primMem != NULL) ? (uintptr_t)primMem->start : 0;
	const s32 scale = g_nativeConfig.hudWidescreen ? NativeExtras_WideScale() : 0x10000;

	// The buffer this frame draws into: the one whose prims start there, else the other one.
	s_nativeHudBuffer = (s_nativeHudBase[0] == base) ? 0 : (s_nativeHudBase[1] == base) ? 1 : (s_nativeHudBase[0] == 0) ? 0 : 1;
	s_nativeHudBase[s_nativeHudBuffer] = base;
	s_nativeHudCount[s_nativeHudBuffer] = 0;
	s_nativeHudScale[s_nativeHudBuffer] = (float)scale / 65536.0f;
	s_nativeHudDepth = 0;
}

void NativeHud_Begin(int anchorX)
{
	struct PrimMem *primMem = NativeHud_PrimMem();

	if ((s_nativeHudDepth++ != 0) || (primMem == NULL) || (s_nativeHudScale[s_nativeHudBuffer] >= 1.0f))
	{
		return;
	}
	s_nativeHudBegin = (uintptr_t)primMem->cursor;
	s_nativeHudAnchor = (float)anchorX;
}

void NativeHud_End(void)
{
	struct PrimMem *primMem = NativeHud_PrimMem();
	struct NativeHudRange *range;
	const int buffer = s_nativeHudBuffer;

	if ((s_nativeHudDepth <= 0) || (--s_nativeHudDepth != 0) || (primMem == NULL) || (s_nativeHudScale[buffer] >= 1.0f) ||
		((uintptr_t)primMem->cursor <= s_nativeHudBegin) || (s_nativeHudCount[buffer] >= NATIVE_HUD_MAX_RANGES))
	{
		return;
	}
	range = &s_nativeHudRanges[buffer][s_nativeHudCount[buffer]++];
	range->begin = s_nativeHudBegin;
	range->end = (uintptr_t)primMem->cursor;
	range->anchorX = s_nativeHudAnchor;
}

int NativeHud_Lookup(const void *packet, float *anchorX, float *scale)
{
	const uintptr_t at = (uintptr_t)packet;

	for (int buffer = 0; buffer < 2; buffer++)
	{
		for (int i = 0; i < s_nativeHudCount[buffer]; i++)
		{
			const struct NativeHudRange *range = &s_nativeHudRanges[buffer][i];
			if ((at >= range->begin) && (at < range->end))
			{
				*anchorX = range->anchorX;
				*scale = s_nativeHudScale[buffer];
				return 1;
			}
		}
	}
	return 0;
}

void NativeExtras_WideOff(void)
{
	g_nativeGteWideX = 0x10000;
}

int NativeExtras_FrustumWidth(const struct PushBuffer *pb, int width)
{
	const s32 scale = NativeExtras_IsUiView(pb) ? 0x10000 : NativeExtras_WideScale();

	return (int)(((s64)width << 16) / scale);
}

void NativeExtras_PreciseFrameEnd(void)
{
	NativeGte_PreciseFrameEnd();
	// The GTE's points are kept for the GPU also when they close the track's gaps (native_gpu.c's NativeGpu_Grow).
	g_nativeGtePrecise = g_nativeConfig.preciseVertices || g_nativeConfig.perspectiveTextures || NativeRenderer_UsesMainTarget();
}
