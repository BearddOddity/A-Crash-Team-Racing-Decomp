#include "platform/native_extras.h"

#include "platform/native_config.h"
#include "platform/native_log.h"
#include "platform/native_precise.h"
#include "platform/native_renderer.h"
#include "platform/native_track_vis.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// The game's own flag for each NATIVE_CHEAT_*, as its main-menu cheat codes set it (game/230/MM_CheatCodes.c).
static const u32 s_nativeCheatFlags[NATIVE_CHEAT_COUNT] = {
	CHEAT_WUMPA, CHEAT_MASK, CHEAT_TURBO, CHEAT_BOMBS, CHEAT_INVISIBLE, CHEAT_ENGINE,
	CHEAT_ICY, CHEAT_TURBOPAD, CHEAT_TURBOCOUNT, CHEAT_ONELAP, CHEAT_SUPERHARD, CHEAT_ADV,
};

// The cheats the game itself turns off for Adventure and Time Trial (game/230/MM_MenuFlow.c): kept off there.
#define NATIVE_EXTRAS_ITEM_CHEATS (CHEAT_WUMPA | CHEAT_TURBO | CHEAT_MASK | CHEAT_ENGINE | CHEAT_BOMBS)

static void NativeExtras_RaceLogLater(const struct GameTracker *gGT);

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

	NativeExtras_RaceLogLater(gGT);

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

// The cheats as the log names them, in the order of the launcher's Cheats tab.
static const struct
{
	u32 flag;
	const char *name;
} s_nativeCheatNames[] = {
	{CHEAT_WUMPA, "99 wumpa"},        {CHEAT_MASK, "infinite masks"},     {CHEAT_TURBO, "infinite turbos"},
	{CHEAT_BOMBS, "infinite bombs"},  {CHEAT_INVISIBLE, "invisibility"},  {CHEAT_ENGINE, "super engine"},
	{CHEAT_ICY, "icy tracks"},        {CHEAT_TURBOPAD, "super turbo pads"}, {CHEAT_TURBOCOUNT, "turbo counter"},
	{CHEAT_ONELAP, "one lap"},        {CHEAT_SUPERHARD, "super hard"},    {CHEAT_ADV, "hard adventure"},
};

static int s_raceLogStage; // 0: no race logged; 1, 2: the race's 5 s and 30 s lines still to come

// Each player kart's cheat state: what the cheats gave it (wumpa, item and count, invisibility, super engine).
static void NativeExtras_LogPlayers(const struct GameTracker *gGT, const char *when)
{
	for (int i = 0; i < gGT->numPlyrCurrGame && i < 4; i++)
	{
		const struct Driver *d = gGT->drivers[i];
		if (d != NULL)
		{
			Platform_Log("[CTR Extras]   %s, player %d: wumpa %d, item %d x%d, invisible %d ms, super engine %d ms, lap %d of %d\n", when, i + 1,
			             (int)d->numWumpas, (int)d->heldItemID, (int)d->numHeldItems, d->invisibleTimer, (int)d->superEngineTimer,
			             (int)d->lapIndex + 1, (int)gGT->numLaps);
		}
	}
}

// The race log's later lines: the players again 5 s and 30 s into the race, once the cheats had their go.
static void NativeExtras_RaceLogLater(const struct GameTracker *gGT)
{
	if ((s_raceLogStage == 0) || ((gGT->gameMode2 & CHEAT_ALL) == 0))
	{
		return;
	}
	if ((gGT->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | LOADING)) != 0)
	{
		// Left the race (or loading the next): its karts may be gone, so its later lines are dropped.
		s_raceLogStage = 0;
		return;
	}
	if ((s_raceLogStage == 1) && (gGT->elapsedEventTime >= 5000))
	{
		NativeExtras_LogPlayers(gGT, "5 s in");
		s_raceLogStage = 2;
	}
	else if ((s_raceLogStage == 2) && (gGT->elapsedEventTime >= 30000))
	{
		NativeExtras_LogPlayers(gGT, "30 s in");
		s_raceLogStage = 0;
	}
}

void NativeExtras_RaceLog(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	char names[256];
	u32 used = 0;
	const s16 *ai = sdata->arcade_difficultyParams;
	const s16 *cup = sdata->cup_difficultyParams;
	const char *mode;

	if ((gGT == NULL) || ((gGT->gameMode2 & CHEAT_ALL) == 0) || ((gGT->gameMode1 & (GAME_CUTSCENE | MAIN_MENU)) != 0))
	{
		return;
	}
	names[0] = '\0';
	for (u32 i = 0; i < sizeof(s_nativeCheatNames) / sizeof(s_nativeCheatNames[0]); i++)
	{
		if (((gGT->gameMode2 & s_nativeCheatNames[i].flag) != 0) && (used < sizeof(names)))
		{
			used += (u32)snprintf(names + used, sizeof(names) - used, "%s%s", (used != 0) ? ", " : "", s_nativeCheatNames[i].name);
		}
	}
	if ((gGT->gameMode1 & ADVENTURE_BOSS) != 0)
	{
		mode = "adventure boss";
	}
	else if ((gGT->gameMode1 & ADVENTURE_CUP) != 0)
	{
		mode = "adventure cup";
	}
	else if ((gGT->gameMode1 & ADVENTURE_ARENA) != 0)
	{
		mode = "adventure hub";
	}
	else if ((gGT->gameMode1 & ADVENTURE_MODE) != 0)
	{
		mode = "adventure";
	}
	else if ((gGT->gameMode1 & TIME_TRIAL) != 0)
	{
		mode = "time trial";
	}
	else if ((gGT->gameMode1 & BATTLE_MODE) != 0)
	{
		mode = "battle";
	}
	else if ((gGT->gameMode1 & ARCADE_MODE) != 0)
	{
		mode = ((gGT->gameMode2 & CUP_ANY_KIND) != 0) ? "arcade cup" : "arcade";
	}
	else
	{
		mode = "versus";
	}
	// The AI's speed rows (BOTS_Adv_AdjustDifficulty): what super hard and hard adventure raise.
	Platform_Log("[CTR Extras] race (%s, level %d, %d laps as set at the start): cheats %s; AI speed %d %d %d %d, cup %d %d %d %d\n", mode, (int)gGT->levelID,
	             (int)gGT->numLaps, names, ai[0], ai[1], ai[2], ai[7], cup[0], cup[1], cup[2], cup[7]);
	NativeExtras_LogPlayers(gGT, "start");
	s_raceLogStage = 1;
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

static int s_demoNext; // 1: the title screen starts the next demo race at once

void NativeExtras_DemoNow(void)
{
	static int s_demoStarted;

	// Once at start, and again each time the playground left the demo race for its next one.
	if ((g_nativeConfig.demo == 0) || (s_demoStarted && !s_demoNext))
	{
		return;
	}
	s_demoStarted = 1;
	s_demoNext = 0;
	GAME_TRACKER->boolSeenOxideIntro = 1;
	GAME_TRACKER->demoCountdownTimer = 1;
}

// Demo playground (--demo only): keys that pick the demo race's track, racers and camera, so the game's AI and
// its tracks can be watched with nobody driving. Until a key is pressed (or --demo-loop) the demo is the game's
// own. Pad buttons still leave it, as on the PS1; these keys are none of the pad's.
#define NATIVE_DEMO_TRACKS        18 // DINGO_CANYON .. TURBO_TRACK: the race tracks, in the game's level order
#define NATIVE_DEMO_HUBS          5  // GEM_STONE_VALLEY .. CITADEL_CITY: the adventure hubs, after the tracks
#define NATIVE_DEMO_LEVELS        (NATIVE_DEMO_TRACKS + NATIVE_DEMO_HUBS)
#define NATIVE_DEMO_RACERS        8  // the demo's own 8 racers (the first 8 characters)
#define NATIVE_DEMO_END_FRAMES    CTR_SECONDS_TO_FRAMES(6)
#define NATIVE_DEMO_MAX_FRAMES    CTR_SECONDS_TO_FRAMES(8 * 60) // ponytail: a race that never ends moves on after 8 minutes

static int s_demoOn;      // playground on: no 60 second cut, the next track follows each race
static int s_demoTrack = -1; // 0 .. NATIVE_DEMO_LEVELS - 1: the tracks, then the hubs
static int s_demoAction;
static int s_demoFollow;  // the racer the camera follows (gGT->drivers index)
static int s_demoFrames;
static int s_demoEndFrames;

void NativeExtras_DemoAction(int action)
{
	if (g_nativeConfig.demo && (GAME_TRACKER != NULL) && GAME_TRACKER->boolDemoMode)
	{
		s_demoAction = action;
	}
}

// The next demo race: the game's own way out of a demo (back to the title, as its 60 second cut does) and the
// title's own way in (MM_Title.c picks the racers, NativeExtras_DemoTrack the track). A race track was once
// loaded straight from the running race here, which the game never does from a demo: it crashed (bad model
// pointers in the next frame's texture cycling).
static void NativeExtras_DemoLoad(int track)
{
	s_demoTrack = ((track % NATIVE_DEMO_LEVELS) + NATIVE_DEMO_LEVELS) % NATIVE_DEMO_LEVELS;
	s_demoNext = 1;
	// the demo's countdown runs out this frame (game/MAIN/MainMain.c)
	GAME_TRACKER->demoCountdownTimer = 1;
}

static int NativeExtras_DemoLevel(void)
{
	return (s_demoTrack < NATIVE_DEMO_TRACKS) ? s_demoTrack : GEM_STONE_VALLEY + (s_demoTrack - NATIVE_DEMO_TRACKS);
}

static int NativeExtras_DemoIsHub(void)
{
	return s_demoTrack >= NATIVE_DEMO_TRACKS;
}

// A hub has no racing line for the AI to drive, so the playground's kart is set down on the hub's ground spot by
// spot instead (one spot per NATIVE_DEMO_SPOT_SHIFT square of ground), turned a quarter round every
// NATIVE_DEMO_TURN_FRAMES: the camera behind it looks all round, at the walls and everything past the road
// (beard 2026-12-02, "you should be using demo mode"). TAB: the next spot. Each spot is logged for frame dumps.
#define NATIVE_DEMO_SPOT_SHIFT  13 // 8192 units
#define NATIVE_DEMO_SPOTS_MAX   256
#define NATIVE_DEMO_TURN_FRAMES CTR_SECONDS_TO_FRAMES(1)

static SVec3 s_demoSpots[NATIVE_DEMO_SPOTS_MAX];
static int s_demoSpotCount;
static int s_demoSpot;
static int s_demoSpotFrames;
static const struct mesh_info *s_demoSpotMesh;

static void NativeExtras_DemoFindSpots(const struct mesh_info *mesh, const struct Driver *d)
{
	s_demoSpotMesh = mesh;
	s_demoSpotCount = s_demoSpot = s_demoSpotFrames = 0;
	// Spot 1: where the game set the kart down (left as it is, the hub's own start).
	if (d != NULL)
	{
		s_demoSpots[s_demoSpotCount].x = (s16)(d->posCurr.x >> 8);
		s_demoSpots[s_demoSpotCount].y = (s16)(d->posCurr.y >> 8);
		s_demoSpots[s_demoSpotCount++].z = (s16)(d->posCurr.z >> 8);
	}
	for (int i = 0; (i < mesh->numQuadBlock) && (s_demoSpotCount < NATIVE_DEMO_SPOTS_MAX); i++)
	{
		const struct QuadBlock *q = &mesh->ptrQuadBlockArray[i];
		// the piece's middle point (corner grid 0 4 1 / 5 6 7 / 2 8 3) lies on its ground
		const SVec3 *p = &mesh->ptrVertexArray[q->index[6]].pos;
		int taken = 0;

		if ((q->quadFlags & (QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_KILL_PLANE)) != QUADBLOCK_FLAG_GROUND)
		{
			continue;
		}
		// ponytail: O(pieces x spots), once per hub load
		for (int j = 0; (j < s_demoSpotCount) && !taken; j++)
		{
			taken = ((s_demoSpots[j].x >> NATIVE_DEMO_SPOT_SHIFT) == (p->x >> NATIVE_DEMO_SPOT_SHIFT)) &&
			        ((s_demoSpots[j].z >> NATIVE_DEMO_SPOT_SHIFT) == (p->z >> NATIVE_DEMO_SPOT_SHIFT));
		}
		if (!taken)
		{
			s_demoSpots[s_demoSpotCount++] = *p;
		}
	}
}

// Sets the kart down on spot s_demoSpot facing quarter turn n, as the game respawns it after a fall
// (VehStuckProc_MaskGrab_Update: 0x80 above the ground, the ground found under it). Spot 1 stays as the game left it.
static void NativeExtras_DemoPlace(struct GameTracker *gGT, int turn)
{
	struct Driver *d = gGT->drivers[0];
	const SVec3 *p = &s_demoSpots[s_demoSpot];
	const struct PushBuffer *pb = &gGT->pushBuffer[0];
	const struct CameraDC *cDC = &gGT->cameraDC[0];

	if ((d == NULL) || (s_demoSpotCount == 0))
	{
		return;
	}
	if (s_demoSpot > 0)
	{
		d->posCurr.x = p->x << 8;
		d->posCurr.y = (p->y + 0x80) << 8;
		d->posCurr.z = p->z << 8;
		d->rotCurr.y = (s16)((turn & 3) * ANG_HALF_PI);
		d->lastValid = NULL;
		VehBirth_TeleportSelf(d, 0, 0x80);
		gGT->cameraDC[0].flags |= CAMERA_FLAG_DIRECTION_CHANGED;
	}
	if (turn == 0)
	{
		// ponytail: the kart, ground and camera each spot, while the hub tour is new; drop when it's proven.
		Platform_LogWarn("[CTR Native] demo hub spot %d/%d at %d %d %d: kart %d %d %d ground %s, camera %d %d %d rot %d %d %d "
		                 "follows %s over %s\n",
		                 s_demoSpot + 1, s_demoSpotCount, p->x, p->y, p->z, (int)(d->posCurr.x >> 8), (int)(d->posCurr.y >> 8),
		                 (int)(d->posCurr.z >> 8), (d->lastValid != NULL) ? "hit" : "MISSED", pb->pos.x, pb->pos.y, pb->pos.z,
		                 pb->rot.x, pb->rot.y, pb->rot.z, (cDC->driverToFollow == d) ? "kart" : "OTHER",
		                 (cDC->ptrQuadBlock != NULL) ? "ground" : "NOTHING");
	}
}

// Once a frame in a hub: the next quarter turn, the next spot, and the next level after the last spot.
static int NativeExtras_DemoTour(struct GameTracker *gGT, int nextSpot)
{
	const struct mesh_info *mesh = (gGT->level1 != NULL) ? gGT->level1->ptr_mesh_info : NULL;

	if (mesh == NULL)
	{
		return 0;
	}
	if (mesh != s_demoSpotMesh)
	{
		NativeExtras_DemoFindSpots(mesh, gGT->drivers[0]);
		NativeExtras_DemoPlace(gGT, 0);
		return 0;
	}
	s_demoSpotFrames++;
	if (nextSpot || (s_demoSpotFrames >= 4 * NATIVE_DEMO_TURN_FRAMES))
	{
		s_demoSpotFrames = 0;
		if (++s_demoSpot >= s_demoSpotCount)
		{
			s_demoSpotMesh = NULL;
			return 1;
		}
		NativeExtras_DemoPlace(gGT, 0);
	}
	else if ((s_demoSpotFrames % NATIVE_DEMO_TURN_FRAMES) == 0)
	{
		NativeExtras_DemoPlace(gGT, s_demoSpotFrames / NATIVE_DEMO_TURN_FRAMES);
	}
	return 0;
}

s16 NativeExtras_DemoTrack(s16 levelID)
{
	if (!g_nativeConfig.demo)
	{
		return levelID;
	}
	s_demoOn |= g_nativeConfig.demoLoop;
	if ((s_demoTrack < 0) && (g_nativeConfig.demoTrack >= 0) && (g_nativeConfig.demoTrack < NATIVE_DEMO_LEVELS))
	{
		s_demoTrack = g_nativeConfig.demoTrack;
	}
	if (s_demoTrack < 0)
	{
		s_demoTrack = levelID;
	}
	s_demoFrames = s_demoEndFrames = s_demoFollow = 0;
	s_demoSpotMesh = NULL;
	if (NativeExtras_DemoIsHub())
	{
		// As adventure mode enters a hub (the level load adds ADVENTURE_ARENA and one player).
		GAME_TRACKER->gameMode1 = (GAME_TRACKER->gameMode1 & ~ARCADE_MODE) | ADVENTURE_MODE;
	}
	return (s16)NativeExtras_DemoLevel();
}

void NativeExtras_DemoFrame(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	struct CameraDC *cDC = &gGT->cameraDC[0];
	int action = s_demoAction;
	char line[64];

	if (!g_nativeConfig.demo || (s_demoTrack < 0) || (gGT->levelID != NativeExtras_DemoLevel()))
	{
		return;
	}
	s_demoAction = NATIVE_DEMO_NONE;
	if (action != NATIVE_DEMO_NONE)
	{
		s_demoOn = 1;
	}

	switch (action)
	{
	case NATIVE_DEMO_NEXT_TRACK:
	case NATIVE_DEMO_PREV_TRACK:
		NativeExtras_DemoLoad(s_demoTrack + ((action == NATIVE_DEMO_NEXT_TRACK) ? 1 : -1));
		s_demoFrames = s_demoEndFrames = s_demoFollow = 0;
		return;
	case NATIVE_DEMO_NEW_RACERS:
		NativeExtras_DemoLoad(s_demoTrack); // the title picks the next line-up
		s_demoFrames = s_demoEndFrames = s_demoFollow = 0;
		return;
	case NATIVE_DEMO_NEXT_RACER:
		if (NativeExtras_DemoIsHub())
		{
			break; // the next spot, below
		}
		for (int i = 1; i <= 8; i++)
		{
			int k = (s_demoFollow + i) & 7;
			if (gGT->drivers[k] != NULL)
			{
				s_demoFollow = k;
				cDC->driverToFollow = gGT->drivers[k];
				break;
			}
		}
		break;
	case NATIVE_DEMO_CAMERA:
		if (NativeExtras_DemoIsHub())
		{
			break; // no track-side cameras in a hub
		}
		// The demo's track-side cameras (the game's end-of-race ones) or the race's own chase camera.
		if (cDC->flags & (CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED | CAMERA_FLAG_ARCADE_END_OF_RACE_ACTIVE))
		{
			cDC->flags &= ~(CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED | CAMERA_FLAG_ARCADE_END_OF_RACE_ACTIVE);
			cDC->cameraMode = 0;
		}
		else if (cDC->driverToFollow != NULL)
		{
			CAM_EndOfRace(cDC, cDC->driverToFollow);
		}
		break;
	}

	if (NativeExtras_DemoIsHub() && NativeExtras_DemoTour(gGT, action == NATIVE_DEMO_NEXT_RACER) && s_demoOn)
	{
		NativeExtras_DemoLoad(s_demoTrack + 1);
		s_demoFrames = s_demoEndFrames = s_demoFollow = 0;
		return;
	}
	if (!s_demoOn)
	{
		return;
	}

	// No 60 second cut: the race runs to its end, then the next track follows with the next line-up.
	gGT->demoCountdownTimer = CTR_SECONDS_TO_FRAMES(60);
	s_demoFrames++;
	if ((gGT->gameMode1 & END_OF_RACE) || ((gGT->drivers[0] != NULL) && (gGT->drivers[0]->actionsFlagSet & ACTION_RACE_FINISHED)))
	{
		s_demoEndFrames++;
	}
	if ((s_demoEndFrames > NATIVE_DEMO_END_FRAMES) || ((s_demoFrames > NATIVE_DEMO_MAX_FRAMES) && !NativeExtras_DemoIsHub()))
	{
		NativeExtras_DemoLoad(s_demoTrack + 1);
		s_demoFrames = s_demoEndFrames = s_demoFollow = 0;
		return;
	}

	if (NativeExtras_DemoIsHub())
	{
		snprintf(line, sizeof(line), "%s %d/%d", GAME_LANGUAGE_STRINGS[LNG_GEM_STONE_VALLEY + (s_demoTrack - NATIVE_DEMO_TRACKS)], s_demoSpot + 1,
		         s_demoSpotCount);
		DecalFont_DrawLine(line, 0x100, 0xc0, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
		DecalFont_DrawLine("PGUP PGDN LEVEL  TAB NEXT SPOT", 0x100, 0xcc, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
		return;
	}
	snprintf(line, sizeof(line), "%s", GAME_LANGUAGE_STRINGS[LNG_DINGO_CANYON + s_demoTrack]);
	DecalFont_DrawLine(line, 0x100, 0xc0, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
	DecalFont_DrawLine("PGUP PGDN TRACK  HOME RACERS  TAB FOLLOW  END CAMERA", 0x100, 0xcc, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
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

int NativeExtras_NearWindow(int extent)
{
	double scale = 65536.0 / (double)g_nativeGteWideX;

	if (g_nativeConfig.fov != NATIVE_CONFIG_FOV_DEFAULT)
	{
		scale *= tan((double)g_nativeConfig.fov * 0.5 * 3.14159265358979323846 / 180.0);
	}
	return (scale > 1.0) ? (int)((double)extent * scale + 0.5) : extent;
}

void NativeExtras_PreciseFrameEnd(void)
{
	NativeGte_PreciseFrameEnd();
	// The GTE's points are kept for the GPU also when they close the track's gaps (native_gpu.c's NativeGpu_Grow).
	g_nativeGtePrecise = g_nativeConfig.preciseVertices || g_nativeConfig.perspectiveTextures || NativeRenderer_UsesMainTarget();
}

// The level's pieces and which piece is across each edge (native_track_vis.h), made once per level.
global_variable NativeTrackVis s_nativeTrackVis;

internal const NativeTrackVis *NativeExtras_TrackVis(const struct mesh_info *mesh)
{
	if ((mesh == NULL) || !NativeTrackVis_For(&s_nativeTrackVis, mesh->ptrQuadBlockArray, mesh->ptrVertexArray, mesh->numQuadBlock))
	{
		return NULL;
	}
	return &s_nativeTrackVis;
}

int NativeExtras_TrackPieceFills(const struct mesh_info *mesh, const struct QuadBlock *block, const int *visFaceList)
{
	const NativeTrackVis *vis;

	if (NativeFrameDump_AllPieces())
	{
		return 1; // the crack check's look at hidden pieces (native_frame_dump.h)
	}
	// Only at more pixels than the PS1's: the PS1's picture keeps the level's own holes.
	if ((visFaceList == NULL) || !NativeRenderer_UsesMainTarget() || ((vis = NativeExtras_TrackVis(mesh)) == NULL))
	{
		return 0;
	}
	return NativeTrackVis_Fills(vis, (int)(block - mesh->ptrQuadBlockArray), visFaceList);
}

void NativeExtras_DumpTrackPiece(const struct mesh_info *mesh, const struct QuadBlock *block, const int *visFaceList, const void *cursor, int bit,
                                 int drawn)
{
#if defined(CTR_INTERNAL)
	const NativeTrackVis *vis;
	int i, sides[3] = {0, 0, 0}; // shown, hidden, none
	int fill = 0;

	if (!NativeFrameDump_Armed() || (mesh == NULL) || (block == NULL) || (visFaceList == NULL))
	{
		return;
	}
	i = (int)(block - mesh->ptrQuadBlockArray);
	vis = NativeExtras_TrackVis(mesh);
	if ((vis != NULL) && (vis->side != NULL) && (i >= 0) && (i < vis->count))
	{
		for (int e = 0; e < 4; e++)
		{
			const s32 other = vis->side[(4 * i) + e];
			sides[(other < 0) ? 2 : NativeTrackVis_BitShown(visFaceList, (u16)vis->blocks[other].blockID) ? 0 : 1]++;
		}
		fill = NativeTrackVis_Fills(vis, i, visFaceList);
	}
	NativeFrameDump_Piece(cursor, i, (int)(u16)block->blockID, bit, fill, drawn, sides[0], sides[1], sides[2]);
#else
	(void)mesh;
	(void)block;
	(void)visFaceList;
	(void)cursor;
	(void)bit;
	(void)drawn;
#endif
}
