#ifndef PLATFORM_NATIVE_EXTRAS_H
#define PLATFORM_NATIVE_EXTRAS_H

// Extras: the opt-in changes the launcher's Extras tab turns on (ctr_native.ini, platform/native_config.c).
// Every one is off by default, and the game then plays exactly as the disc does.

// Once a frame, at the top of the game's state loop: puts the chosen cheat codes and unlocks back in place
// (the game clears its cheats on the way into the main menu, and a profile load replaces the unlocks).
void NativeExtras_Frame(void);

// 1 when the intro (the Naughty Dog crate, the "Sony Computer Entertainment presents" voice) is skipped.
int NativeExtras_SkipIntro(void);

// The title screen's main menu rows: `rows` as the game set them, or the same rows with QUIT below them while
// [extras] quit_in_menu is on (scrapbook = 1 when the scrapbook row is unlocked). NativeExtras_Quit closes the game.
struct MenuRow;
struct MenuRow *NativeExtras_MainMenuRows(struct MenuRow *rows, int scrapbook);
void NativeExtras_Quit(void);

// --demo: on the main menu, once, the demo race's countdown runs out now and the Oxide intro counts as seen.
void NativeExtras_DemoNow(void);

// Demo playground (--demo, platform/native_extras.c). The keys' actions (platform/native_platform.c), the demo
// race's track as the title screen picks it (returns the level to load), and once a frame in the demo race.
enum
{
	NATIVE_DEMO_NONE,
	NATIVE_DEMO_NEXT_TRACK,
	NATIVE_DEMO_PREV_TRACK,
	NATIVE_DEMO_NEW_RACERS,
	NATIVE_DEMO_NEXT_RACER,
	NATIVE_DEMO_CAMERA,
};
void NativeExtras_DemoAction(int action);
short NativeExtras_DemoTrack(short levelID);
void NativeExtras_DemoFrame(void);

// The race camera's distance to the screen (the GTE's H) for the field of view picked: the PS1's 90 degrees
// gives h back. Every reader of the view's H (projection, frustum, skids, effects) then agrees on it.
int NativeExtras_DistanceToScreen(int h);

// The other way: the H the PS1 would have used for a view whose H the field of view changed. The level's detail
// distances (MainFrame_RenderFrame.c) are H times a number on the PS1, so they come from this one.
int NativeExtras_Ps1DistanceToScreen(int h);

// The race camera's distance behind the kart, scaled by the camera distance picked (100% = the PS1's).
int NativeExtras_CameraDistance(int distance);

// True widescreen. The world's 3D is drawn narrower by the 4:3 picture's stretch, the HUD's 3D (the UI views)
// as it was. Called where a view's H goes into the GTE, after the HUD and at the frame's end (ui = 1).
struct PushBuffer;
void NativeExtras_WideForView(const struct PushBuffer *pb);
void NativeExtras_WideOff(void);
// A view's width for its frustum: wider by the same stretch, so what now shows at the sides isn't culled.
int NativeExtras_FrustumWidth(const struct PushBuffer *pb, int width);
// The track's near pieces (game/226, cut at the near plane) are kept only with a corner in a box round the near
// plane's middle, sized for the PS1's view. A wider view (fov over 90, true widescreen) sees near pieces further
// out, and without a bigger box they were left out: black wedges in the screen's bottom corners (N. Sanity Beach,
// fov 100 + true widescreen, beard 2026-12-02). One side of the box (extent), scaled by how much wider the 3D view
// in use sees than the PS1's; never smaller than the PS1's.
// ponytail: more near pieces kept fill more of the level's clip buffer (Slide Coliseum's peak 29% -> 61% of it at
// fov 100 + true widescreen, none dropped); a bigger buffer if a view ever fills it.
int NativeExtras_NearWindow(int extent);

// No vertex wobble, no texture warping (native_precise.h): after the frame's DrawOTag, the GTE's kept points start
// again, kept only while the launcher's precise_vertices or perspective_textures is on.
void NativeExtras_PreciseFrameEnd(void);

// Track pieces the level's visibility data hides between pieces it shows (native_track_vis.h): 1 when the draw
// loops (game/226/226_00_DrawLevelOvr1P.c) draw this hidden piece too, a crack up Tiny Arena's banked wall closed.
struct mesh_info;
struct QuadBlock;
int NativeExtras_TrackPieceFills(const struct mesh_info *mesh, const struct QuadBlock *block, const int *visFaceList);
// The frame dump's record of a track piece the draw loops reach (native_frame_dump.h): its bit, the hidden-piece
// rule's answer, whether it is drawn and its neighbours' bits. cursor: where its prims start in prim memory.
void NativeExtras_DumpTrackPiece(const struct mesh_info *mesh, const struct QuadBlock *block, const int *visFaceList, const void *cursor, int bit,
                                 int drawn);

// The HUD laid out for the screen's shape. With true widescreen each HUD element the game draws between
// NativeHud_Begin(x) and NativeHud_End() is drawn narrower by the 4:3 picture's stretch about its own x (its
// place on the HUD), so it keeps its shape and its corner. Nested calls count as the outer one.
void NativeHud_FrameStart(void);
void NativeHud_Begin(int anchorX);
void NativeHud_End(void);
// For the GPU: 1 when the packet at `packet` belongs to such an element, with its x and the 16.16 scale.
int NativeHud_Lookup(const void *packet, float *anchorX, float *scale);


#endif
