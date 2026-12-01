#ifndef PLATFORM_NATIVE_PRECISE_H
#define PLATFORM_NATIVE_PRECISE_H

#include <macros.h>

// No vertex wobble, no texture warping (platform/native_gte_core.c). The PS1's GTE rounds every point it puts on
// the screen to a whole pixel, so the 3D shakes as it moves, and its GPU lays textures flat on the screen, so they
// bend across a polygon seen at an angle. While g_nativeGtePrecise is set, the GTE keeps each point's position
// before the rounding and its depth for the frame, under the rounded position the game writes into its polygons.

// 1 = keep the points (the frame's end sets it from the launcher's two settings).
extern int g_nativeGtePrecise;

// The point the GTE put at (sx, sy) this frame: its screen position before rounding and its depth (the view's z).
// 0 when none went there. Several there: the newest.
int NativeGte_PreciseLookup(s16 sx, s16 sy, float *x, float *y, float *z);

// A polygon's corners (count up to 4) at their rounded positions: bit i set when corner i was found, with its
// position before rounding and its depth. A pixel several points share gives the one the GTE made nearest to the
// polygon's other corners.
int NativeGte_PreciseCorners(int count, const s16 *sx, const s16 *sy, float *x, float *y, float *z);

// Points not kept this session because a frame made more than the table holds.
u32 NativeGte_PreciseOverflow(void);

// After the frame's polygons are drawn: the next frame starts with none kept.
void NativeGte_PreciseFrameEnd(void);

#endif
