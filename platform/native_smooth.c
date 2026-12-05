#include "platform/native_smooth.h"

#include <common.h>

#include <stdlib.h>
#include <string.h>

// 60 fps without speeding the game up ([video] frame_rate = 60, off by default; beard 2026-12-05: "pump up the FPS
// without speeding the races or racers up or the game race clock").
//
// The game runs as the PlayStation's does: one frame of game logic every two VBlanks (30 a second), each frame's time
// read from the same root counter, so races, racers and the race clock keep their speed. Nothing here changes that.
// Between two of those frames one more picture is drawn and shown at the VBlank in between:
//
//   1. after the game's frame N is worked out, every byte the game can change is copied aside (the same regions a
//      checkpoint holds: the executable's data, the overlays, the MEMPACK arena with its draw buffers, the scratchpad);
//   2. each instance (karts, their wheels, weapons, crates, the HUD's 3D pieces), each racer's position (its shadow)
//      and each camera are put halfway between where frame N-1 drew them and where frame N has them;
//   3. the game's own MainFrame_RenderFrame draws that, making no sound (g_nativeSmoothPass: platform/native_libspu.c,
//      native_audio.c) and skipping the memory card;
//   4. every byte from step 1 is put back, so frame N goes on exactly as it would have: the picture changed nothing;
//   5. the VBlank in between comes (the game's VBlank callback runs on the real state, as it always does), and the
//      picture is shown; then frame N is drawn and shown at its own VBlank, as before.
//
// Frame N is shown when it always was, so there is no added delay. Not drawn in between (the frame is shown once, as
// at 30): the main menu, other menus and the pause screen, loading, cutscenes and videos, a frame already late, fast
// forward, and recordings and replays (native_config.c sets 30 for --record and --replay). Particles (sparks, smoke)
// still move 30 times a second.

int g_nativeSmoothPass = 0;

// An instance or camera that moved more than this in one frame was put somewhere (a respawn, a camera cut): drawn
// where it is now, not halfway.
#define NATIVE_SMOOTH_JUMP       0x400
// The same for a turn (4096 = all the way round): more than 1/8 of one in a frame is a cut, not a turn.
#define NATIVE_SMOOTH_TURN       0x200
// A rotation matrix entry (0x1000 = 1.0) that changed more than this: a turn of over ~30 degrees, not blended.
#define NATIVE_SMOOTH_MATRIX     0x800
#define NATIVE_SMOOTH_CAMERAS    4
#define NATIVE_SMOOTH_DRIVERS    8
#define NATIVE_SMOOTH_REGION_CAP 16

struct NativeSmoothInst
{
	const struct Instance *inst; // NULL: no instance in this slot last frame
	const struct Model *model;
	MATRIX matrix;
};

struct NativeSmoothRegion
{
	void *ptr;
	int size;
};

static struct NativeSmoothInst *s_smoothInst;
static int s_smoothInstCap;
static void *s_smoothPool;   // the instance pool the slots were kept for
static SVec3 s_smoothCamPos[NATIVE_SMOOTH_CAMERAS];
static SVec3 s_smoothCamRot[NATIVE_SMOOTH_CAMERAS];
static const struct Driver *s_smoothDriver[NATIVE_SMOOTH_DRIVERS];
static Vec3 s_smoothDriverPos[NATIVE_SMOOTH_DRIVERS];
static int s_smoothValid;    // the last frame was kept and nothing since breaks the link (a load, a pause)
static int s_smoothLevel;

static u8 *s_smoothSave;
static int s_smoothSaveCap;

internal int NativeSmooth_Regions(struct NativeSmoothRegion *out)
{
	int n = 0;

#define NATIVE_SMOOTH_REGION(p, s)                                                                                     \
	do                                                                                                                 \
	{                                                                                                                  \
		if (((p) != NULL) && ((s) > 0) && (n < NATIVE_SMOOTH_REGION_CAP))                                              \
		{                                                                                                              \
			out[n].ptr = (void *)(p);                                                                                  \
			out[n].size = (int)(s);                                                                                    \
			n++;                                                                                                       \
		}                                                                                                              \
	} while (0)

	// What a checkpoint (platform/native_checkpoint.c) holds that the game can write; its const name tables left out.
	NATIVE_SMOOTH_REGION(&rdata, sizeof(rdata));
	NATIVE_SMOOTH_REGION(&data, sizeof(data));
	NATIVE_SMOOTH_REGION(&sdata_static, sizeof(sdata_static));
	NATIVE_SMOOTH_REGION(&R230, sizeof(R230));
	NATIVE_SMOOTH_REGION(&D230, sizeof(D230));
	NATIVE_SMOOTH_REGION(&V230, sizeof(V230));
	NATIVE_SMOOTH_REGION(&R231, sizeof(R231));
	NATIVE_SMOOTH_REGION(&D231, sizeof(D231));
	NATIVE_SMOOTH_REGION(&R232, sizeof(R232));
	NATIVE_SMOOTH_REGION(&D232, sizeof(D232));
	NATIVE_SMOOTH_REGION(&D233, sizeof(D233));
	NATIVE_SMOOTH_REGION(&gGarage, sizeof(gGarage));
	NATIVE_SMOOTH_REGION(&creditsBSS, sizeof(creditsBSS));
	NATIVE_SMOOTH_REGION(Platform_GetMempackBacking(), Platform_GetMempackBackingSize());
	NATIVE_SMOOTH_REGION(CTR_SCRATCHPAD_BASE, CTR_SCRATCHPAD_SIZE);

#undef NATIVE_SMOOTH_REGION
	return n;
}

internal int NativeSmooth_Save(const struct NativeSmoothRegion *regions, int count)
{
	int total = 0;
	int at = 0;

	for (int i = 0; i < count; i++)
	{
		total += regions[i].size;
	}
	if (total > s_smoothSaveCap)
	{
		u8 *grown = (u8 *)realloc(s_smoothSave, (size_t)total);

		if (grown == NULL)
		{
			return 0;
		}
		s_smoothSave = grown;
		s_smoothSaveCap = total;
	}
	for (int i = 0; i < count; i++)
	{
		memcpy(s_smoothSave + at, regions[i].ptr, (size_t)regions[i].size);
		at += regions[i].size;
	}
	return 1;
}

internal void NativeSmooth_Restore(const struct NativeSmoothRegion *regions, int count)
{
	int at = 0;

	for (int i = 0; i < count; i++)
	{
		memcpy(regions[i].ptr, s_smoothSave + at, (size_t)regions[i].size);
		at += regions[i].size;
	}
}

internal s32 NativeSmooth_Abs(s32 v)
{
	return (v < 0) ? -v : v;
}

// Halfway from a to b, b when they are further apart than limit.
internal s32 NativeSmooth_Mid(s32 a, s32 b, s32 limit, int *jumped)
{
	if (NativeSmooth_Abs(b - a) > limit)
	{
		*jumped = 1;
		return b;
	}
	return a + ((b - a) / 2);
}

// Halfway between two angles (4096 a turn) the short way round.
internal s16 NativeSmooth_MidAngle(s16 a, s16 b, int *jumped)
{
	s32 diff = (((s32)b - (s32)a + 0x800) & 0xfff) - 0x800;

	if (NativeSmooth_Abs(diff) > NATIVE_SMOOTH_TURN)
	{
		*jumped = 1;
		return b;
	}
	return (s16)(((s32)a + diff / 2) & 0xfff);
}

internal int NativeSmooth_Slot(const struct JitPool *pool, const struct Instance *inst)
{
	const u8 *base = (const u8 *)pool->ptrPoolData;
	ptrdiff_t offset;

	if ((base == NULL) || (pool->itemSize == 0) || ((const u8 *)inst < base))
	{
		return -1;
	}
	offset = (const u8 *)inst - base;
	if ((offset % (ptrdiff_t)pool->itemSize) != 0)
	{
		return -1;
	}
	offset /= (ptrdiff_t)pool->itemSize;
	return (offset < (ptrdiff_t)pool->maxItems) ? (int)offset : -1;
}

internal int NativeSmooth_On(void)
{
	return g_nativeConfig.frameRate >= 60;
}

// Whether the game's memory holds the level's objects as they are. Not while a level loads: the instance pool's lists
// then still point into memory the load is writing over (beard 2026-12-05, "60FPS crashes on play": the walk below read
// a link of that memory, 0xf7dff7df, during the main menu's load).
internal int NativeSmooth_Settled(const struct GameTracker *gGT)
{
	return (sdata->Loading.stage == LOAD_IDLE) && ((gGT->gameMode1 & LOADING) == 0);
}

// The next instance of the pool's taken list, NULL at its end or where the list leaves the pool (a link no instance
// of this pool holds: the list is not one to follow any further). *steps counts the walk, so a list that loops ends.
internal struct Instance *NativeSmooth_Next(const struct JitPool *pool, struct Instance *inst, int *steps)
{
	struct Instance *next;

	if (++*steps > pool->maxItems)
	{
		return NULL;
	}
	next = (inst == NULL) ? (struct Instance *)LIST_GetFirstItem((struct LinkedList *)&pool->taken)
	                      : (struct Instance *)LIST_GetNextItem((struct Item *)inst);
	if ((next != NULL) && (NativeSmooth_Slot(pool, next) < 0))
	{
		*steps = -1;
		return NULL;
	}
	return next;
}

void NativeSmooth_Capture(struct GameTracker *gGT)
{
	struct JitPool *pool;
	struct Instance *inst;
	int steps = 0;

	s_smoothValid = 0;
	if (!NativeSmooth_On() || (gGT == NULL) || !NativeSmooth_Settled(gGT))
	{
		return;
	}

	pool = &gGT->JitPools.instance;
	if ((pool->maxItems <= 0) || (pool->ptrPoolData == NULL))
	{
		return;
	}
	if (pool->maxItems > s_smoothInstCap)
	{
		struct NativeSmoothInst *grown = (struct NativeSmoothInst *)realloc(s_smoothInst, sizeof(*grown) * (size_t)pool->maxItems);

		if (grown == NULL)
		{
			return;
		}
		s_smoothInst = grown;
		s_smoothInstCap = pool->maxItems;
	}
	memset(s_smoothInst, 0, sizeof(*s_smoothInst) * (size_t)pool->maxItems);
	s_smoothPool = pool->ptrPoolData;

	for (inst = NativeSmooth_Next(pool, NULL, &steps); inst != NULL; inst = NativeSmooth_Next(pool, inst, &steps))
	{
		const int slot = NativeSmooth_Slot(pool, inst);

		s_smoothInst[slot].inst = inst;
		s_smoothInst[slot].model = inst->model;
		s_smoothInst[slot].matrix = inst->matrix;
	}
	if (steps < 0)
	{
		// The list ran out of the pool: nothing kept, so the next frame gets no picture in between.
		return;
	}

	for (int i = 0; i < NATIVE_SMOOTH_CAMERAS; i++)
	{
		s_smoothCamPos[i] = gGT->pushBuffer[i].pos;
		s_smoothCamRot[i] = gGT->pushBuffer[i].rot;
	}

	for (int i = 0; i < NATIVE_SMOOTH_DRIVERS; i++)
	{
		s_smoothDriver[i] = gGT->drivers[i];
		if (gGT->drivers[i] != NULL)
		{
			s_smoothDriverPos[i] = gGT->drivers[i]->posCurr;
		}
	}

	s_smoothLevel = gGT->levelID;
	s_smoothValid = 1;
}

// Everything where it was last frame and where it is now, halfway.
internal void NativeSmooth_Blend(struct GameTracker *gGT)
{
	struct JitPool *pool = &gGT->JitPools.instance;
	struct Instance *inst;
	int steps = 0;

	for (inst = NativeSmooth_Next(pool, NULL, &steps); inst != NULL; inst = NativeSmooth_Next(pool, inst, &steps))
	{
		const int slot = NativeSmooth_Slot(pool, inst);
		const struct NativeSmoothInst *prev;
		MATRIX blended;
		int jumped = 0;

		if (slot >= s_smoothInstCap)
		{
			continue;
		}
		prev = &s_smoothInst[slot];
		// A slot freed and taken again by another object: drawn where it is.
		if ((prev->inst != inst) || (prev->model != inst->model))
		{
			continue;
		}

		blended = inst->matrix;
		for (int k = 0; k < 3; k++)
		{
			blended.t[k] = NativeSmooth_Mid(prev->matrix.t[k], inst->matrix.t[k], NATIVE_SMOOTH_JUMP, &jumped);
		}
		if (jumped)
		{
			continue;
		}
		for (int r = 0; r < 3; r++)
		{
			for (int c = 0; c < 3; c++)
			{
				blended.m[r][c] = (s16)NativeSmooth_Mid(prev->matrix.m[r][c], inst->matrix.m[r][c], NATIVE_SMOOTH_MATRIX, &jumped);
			}
		}
		if (jumped)
		{
			// A sharp turn: the rotation as it is now, the position still halfway.
			memcpy(blended.m, inst->matrix.m, sizeof(blended.m));
		}
		inst->matrix = blended;
	}

	for (int i = 0; i < NATIVE_SMOOTH_CAMERAS; i++)
	{
		struct PushBuffer *pb = &gGT->pushBuffer[i];
		SVec3 pos = pb->pos;
		SVec3 rot = pb->rot;
		int jumped = 0;

		pos.x = (s16)NativeSmooth_Mid(s_smoothCamPos[i].x, pb->pos.x, NATIVE_SMOOTH_JUMP, &jumped);
		pos.y = (s16)NativeSmooth_Mid(s_smoothCamPos[i].y, pb->pos.y, NATIVE_SMOOTH_JUMP, &jumped);
		pos.z = (s16)NativeSmooth_Mid(s_smoothCamPos[i].z, pb->pos.z, NATIVE_SMOOTH_JUMP, &jumped);
		rot.x = NativeSmooth_MidAngle(s_smoothCamRot[i].x, pb->rot.x, &jumped);
		rot.y = NativeSmooth_MidAngle(s_smoothCamRot[i].y, pb->rot.y, &jumped);
		rot.z = NativeSmooth_MidAngle(s_smoothCamRot[i].z, pb->rot.z, &jumped);
		if (!jumped)
		{
			pb->pos = pos;
			pb->rot = rot;
		}
	}

	// A racer's shadow is drawn at its position, not its instance's.
	for (int i = 0; i < NATIVE_SMOOTH_DRIVERS; i++)
	{
		struct Driver *d = gGT->drivers[i];
		Vec3 pos;
		int jumped = 0;

		if ((d == NULL) || (d != s_smoothDriver[i]))
		{
			continue;
		}
		pos.x = NativeSmooth_Mid(s_smoothDriverPos[i].x, d->posCurr.x, NATIVE_SMOOTH_JUMP << 8, &jumped);
		pos.y = NativeSmooth_Mid(s_smoothDriverPos[i].y, d->posCurr.y, NATIVE_SMOOTH_JUMP << 8, &jumped);
		pos.z = NativeSmooth_Mid(s_smoothDriverPos[i].z, d->posCurr.z, NATIVE_SMOOTH_JUMP << 8, &jumped);
		if (!jumped)
		{
			d->posCurr = pos;
		}
	}
}

// Whether this frame gets a picture in between.
internal int NativeSmooth_Fits(struct GameTracker *gGT)
{
	if (!NativeSmooth_On() || !s_smoothValid || (gGT == NULL) || (gGT->levelID != s_smoothLevel) ||
	    (gGT->JitPools.instance.ptrPoolData != s_smoothPool) || !NativeSmooth_Settled(gGT))
	{
		return 0;
	}
	if (((gGT->gameMode1 & (PAUSE_ALL | MAIN_MENU | GAME_CUTSCENE)) != 0) ||
	    (sdata->ptrActiveMenu != NULL) || (sdata->boolPlayVideoSTR != 0))
	{
		return 0;
	}
	if (Platform_IsUnthrottled() || ((gGT->renderFlags & RENDER_FLAG_CHECKERED_FLAG) != 0))
	{
		return 0;
	}
	// Two VBlanks to the game's next picture, as at 30 fps: one is ours. Fewer: the frame is late, it gets none.
	// (Not bool_DrawOTag_InProgress: here DrawOTag draws at once, and the flag stays set until the next DrawSync()
	// calls the game's draw-sync callback, which only the next frame's RenderVSYNC does. Asking for it kept every
	// in-between picture out: 60 FPS ran at 30 on beard's PC, 2026-12-05.)
	return sdata->vsyncTillFlip >= 2;
}

void NativeSmooth_Frame(struct GameTracker *gGT, struct GamepadSystem *gGamepads)
{
	struct NativeSmoothRegion regions[NATIVE_SMOOTH_REGION_CAP];
	int count;

	if (!NativeSmooth_Fits(gGT))
	{
		return;
	}

	count = NativeSmooth_Regions(regions);
	if (!NativeSmooth_Save(regions, count))
	{
		return;
	}

	NativeSmooth_Blend(gGT);

	g_nativeSmoothPass = 1;
	Platform_BeginFrame();
	MainFrame_RenderFrame(gGT, gGamepads);
	g_nativeSmoothPass = 0;

	// The game as it was: the picture is drawn, and it changed nothing.
	NativeSmooth_Restore(regions, count);

	// Shown at the VBlank between the game's two pictures.
	while (sdata->vsyncTillFlip > 1)
	{
		VSync(0);
	}
	Platform_EndFrame();
}
