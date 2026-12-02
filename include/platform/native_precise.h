#ifndef PLATFORM_NATIVE_PRECISE_H
#define PLATFORM_NATIVE_PRECISE_H

#include <macros.h>

#include <math.h>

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

// Closing the track's cracks at more pixels than the PS1's (platform/native_gpu.c): a polygon's outline pushed out
// by d (PS1 pixels) along each edge's outward normal, each corner where its two pushed edges meet (no further out
// than 4 d at a sharp corner). Grown that way the polygon covers all of itself and d beyond every edge, so two
// polygons sharing an edge overlap however it slants. A quad's corners are 0, 1, 3, 2 around (the GPU's two
// triangles 0 1 2 and 1 2 3); two corners on one spot (a quad drawn as a triangle) move together. With no area
// to speak of (a sliver on one line) each corner moves d along x and y away from the middle.
static inline void NativePrecise_Grow(float *x, float *y, int count, float d)
{
	static const int quadOrder[4] = {0, 1, 3, 2};
	float ox[4], oy[4], mx[4], my[4];
	int map[4], n = 0;
	float area = 0.0f;

	for (int k = 0; k < count; k++)
	{
		const int i = (count == 4) ? quadOrder[k] : k;
		int same = -1;
		for (int j = 0; j < n; j++)
		{
			if ((fabsf(ox[j] - x[i]) < 0.001f) && (fabsf(oy[j] - y[i]) < 0.001f))
			{
				same = j;
			}
		}
		if (same >= 0)
		{
			map[i] = same;
			continue;
		}
		ox[n] = x[i];
		oy[n] = y[i];
		map[i] = n++;
	}
	for (int j = 0; j < n; j++)
	{
		const int k = (j + 1) % n;
		area += (ox[j] * oy[k]) - (ox[k] * oy[j]);
	}
	if ((n < 3) || (fabsf(area) < 0.02f))
	{
		float cx = 0.0f, cy = 0.0f;
		for (int i = 0; i < count; i++)
		{
			cx += x[i];
			cy += y[i];
		}
		cx /= (float)count;
		cy /= (float)count;
		for (int i = 0; i < count; i++)
		{
			const float dx = x[i] - cx, dy = y[i] - cy;
			x[i] += (dx > 0.001f) ? d : (dx < -0.001f) ? -d : 0.0f;
			y[i] += (dy > 0.001f) ? d : (dy < -0.001f) ? -d : 0.0f;
		}
		return;
	}
	{
		const float side = (area > 0.0f) ? 1.0f : -1.0f;
		for (int j = 0; j < n; j++)
		{
			const int prev = (j + n - 1) % n, next = (j + 1) % n;
			float ax = ox[j] - ox[prev], ay = oy[j] - oy[prev], bx = ox[next] - ox[j], by = oy[next] - oy[j];
			const float al = sqrtf((ax * ax) + (ay * ay)), bl = sqrtf((bx * bx) + (by * by));
			// Outward normals of the edge in (prev -> j) and the edge out (j -> next).
			const float n1x = side * ay / al, n1y = -side * ax / al, n2x = side * by / bl, n2y = -side * bx / bl;
			float sx = n1x + n2x, sy = n1y + n2y;
			const float sl = sqrtf((sx * sx) + (sy * sy));
			if (sl < 0.0001f)
			{
				mx[j] = n1x * d;
				my[j] = n1y * d;
				continue;
			}
			sx /= sl;
			sy /= sl;
			{
				const float c = (sx * n1x) + (sy * n1y); // cos of half the turn: the meeting point is d / c out
				const float length = (c > 0.25f) ? d / c : 4.0f * d;
				mx[j] = sx * length;
				my[j] = sy * length;
			}
		}
	}
	for (int i = 0; i < count; i++)
	{
		x[i] = ox[map[i]] + mx[map[i]];
		y[i] = oy[map[i]] + my[map[i]];
	}
}

#endif
