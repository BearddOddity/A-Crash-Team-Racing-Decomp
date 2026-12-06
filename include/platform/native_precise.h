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

// Why the last NativeGte_PreciseCorners didn't find every corner (the frame dump counts them for
// tools/debug/crack_check.py): none of them has a point (a 2D polygon), a corner on a crowded pixel, an anchor with too
// many points to try, or some corners found and others not.
enum NativePreciseMiss
{
	NATIVE_PRECISE_MISS_NONE,
	NATIVE_PRECISE_MISS_NOTHING,
	NATIVE_PRECISE_MISS_CROWDED,
	NATIVE_PRECISE_MISS_ANCHOR,
	NATIVE_PRECISE_MISS_PARTIAL,
	NATIVE_PRECISE_MISS_COUNT
};
int NativeGte_PreciseLastMiss(void);

// Points not kept this session because a frame made more than the table holds.
u32 NativeGte_PreciseOverflow(void);

// After the frame's polygons are drawn: the next frame starts with none kept.
void NativeGte_PreciseFrameEnd(void);

// Closing the track's cracks at more pixels than the PS1's (platform/native_gpu.c): a polygon's outline pushed out
// by d (PS1 pixels) along each edge's outward normal, each corner where its two pushed edges meet, but no further
// out than a right angle's corner goes (d times the square root of 2): further, a hill's peak, a crate's corner or a
// claw against the sky grew a spike that flickered as the camera moved (beard 2026-12-02, and 2026-12-05 in Roo's
// Tubes, where 2 d still showed). A sliver under 4 d across, the road at the horizon, goes out to 2.5 d, its sharp
// ends pointing along the road under its neighbours, or a thin line of the verge showed between them (4 d before:
// a claw's edge seen side on is such a sliver, and its needles were the longest). Grown that way the polygon covers
// all of itself and d beyond every edge, so two polygons sharing an edge overlap however it slants. Corners come in order around the outline: a quad as
// MakeVertexQuad lays it out (the PS1's 0, 1, 3, 2), not in the PS1's own order. Two corners on one spot (a quad
// drawn as a triangle) move together. With no area to speak of (a sliver on one line) each corner moves d along
// x and y away from the middle.
#define NATIVE_PRECISE_CORNER_CAP 1.4143f // a right angle's corner (sqrt 2), and no further
#define NATIVE_PRECISE_SLIVER_CAP 2.5f
static inline void NativePrecise_Grow(float *x, float *y, int count, float d)
{
	float ox[4], oy[4], mx[4], my[4];
	int map[4], n = 0;
	float area = 0.0f;

	for (int i = 0; i < count; i++)
	{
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
		float longest = 0.0f, cap;
		for (int j = 0; j < n; j++)
		{
			const int k = (j + 1) % n;
			const float ex = ox[k] - ox[j], ey = oy[k] - oy[j];
			longest = fmaxf(longest, (ex * ex) + (ey * ey));
		}
		// Twice the area over the longest edge: about how far across the polygon is (a triangle's height).
		cap = (fabsf(area) < 4.0f * d * sqrtf(longest)) ? NATIVE_PRECISE_SLIVER_CAP * d : NATIVE_PRECISE_CORNER_CAP * d;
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
				const float length = (c * cap > d) ? d / c : cap;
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

// After NativePrecise_Grow: the texture coordinates (u, v) and depth (w; 0 = flat on the screen) each moved
// corner has on the polygon's own mapping, so its texture stays where it was instead of stretching out to the new
// outline and jogging where two pieces meet. ox, oy: the corners before growing; x, y: after. A corner reads the
// mapping (1/w and u/w, v/w run straight across the screen) off the triangle it makes with its two neighbours on
// the outline, which holds both edges it sits on. 0, with nothing changed, when a moved corner has no such
// triangle or its depth would turn round.
static inline int NativePrecise_GrowTexture(const float *ox, const float *oy, const float *x, const float *y, float *u, float *v, float *w,
                                            int count)
{
	float nu[4], nv[4], nw[4];

	for (int i = 0; i < count; i++)
	{
		const float dx = x[i] - ox[i], dy = y[i] - oy[i];
		int j = (i + count - 1) % count, k = (i + 1) % count;
		float det = ((ox[j] - ox[i]) * (oy[k] - oy[i])) - ((oy[j] - oy[i]) * (ox[k] - ox[i]));

		nu[i] = u[i];
		nv[i] = v[i];
		nw[i] = w[i];
		if ((dx == 0.0f) && (dy == 0.0f))
		{
			continue;
		}
		// Two of its corners on one spot (a quad drawn as a triangle): the widest triangle it makes instead.
		for (int a = 0; (a < count) && (fabsf(det) < 0.02f); a++)
		{
			for (int b = a + 1; b < count; b++)
			{
				const float t = ((ox[a] - ox[i]) * (oy[b] - oy[i])) - ((oy[a] - oy[i]) * (ox[b] - ox[i]));
				if ((a != i) && (b != i) && (fabsf(t) > fabsf(det)))
				{
					j = a;
					k = b;
					det = t;
				}
			}
		}
		if (fabsf(det) < 0.02f)
		{
			return 0;
		}
		{
			const float e1x = ox[j] - ox[i], e1y = oy[j] - oy[i], e2x = ox[k] - ox[i], e2y = oy[k] - oy[i];
			const float qi = (w[i] > 0.0f) ? 1.0f / w[i] : 1.0f, qj = (w[j] > 0.0f) ? 1.0f / w[j] : 1.0f, qk = (w[k] > 0.0f) ? 1.0f / w[k] : 1.0f;
			const float fi[3] = {qi, u[i] * qi, v[i] * qi}, fj[3] = {qj, u[j] * qj, v[j] * qj}, fk[3] = {qk, u[k] * qk, v[k] * qk};
			float f[3];
			for (int c = 0; c < 3; c++)
			{
				const float d1 = fj[c] - fi[c], d2 = fk[c] - fi[c];
				f[c] = fi[c] + ((((d1 * e2y) - (d2 * e1y)) * dx) + (((e1x * d2) - (e2x * d1)) * dy)) / det;
			}
			if (!(f[0] > 0.25f * qi))
			{
				return 0;
			}
			nu[i] = f[1] / f[0];
			nv[i] = f[2] / f[0];
			nw[i] = (w[i] > 0.0f) ? 1.0f / f[0] : w[i];
		}
	}
	for (int i = 0; i < count; i++)
	{
		u[i] = nu[i];
		v[i] = nv[i];
		w[i] = nw[i];
	}
	return 1;
}

// Two corners of a quad on one pixel (a near piece's points cut at the near plane, both pushed to the screen's
// limit SX 1023 by the GTE) can take each other's point, which nothing on that pixel tells apart: the quad is
// drawn crossed over, a bow tie, with a wedge of background beside it (beard 2026-12-02, N. Sanity Beach's near
// road at fov 100 + true widescreen). Swapped back when that uncrosses it. Corners in outline order (as
// NativePrecise_Grow); z (depth) goes with its point.
static inline int NativePrecise_SegmentsCross(const float *x, const float *y, int a, int b, int c, int d)
{
	const float abc = (x[b] - x[a]) * (y[c] - y[a]) - (y[b] - y[a]) * (x[c] - x[a]);
	const float abd = (x[b] - x[a]) * (y[d] - y[a]) - (y[b] - y[a]) * (x[d] - x[a]);
	const float cda = (x[d] - x[c]) * (y[a] - y[c]) - (y[d] - y[c]) * (x[a] - x[c]);
	const float cdb = (x[d] - x[c]) * (y[b] - y[c]) - (y[d] - y[c]) * (x[b] - x[c]);
	return (abc * abd < 0.0f) && (cda * cdb < 0.0f);
}

static inline int NativePrecise_Crossed(const float *x, const float *y)
{
	return NativePrecise_SegmentsCross(x, y, 0, 1, 2, 3) || NativePrecise_SegmentsCross(x, y, 1, 2, 3, 0);
}

static inline void NativePrecise_Uncross(float *x, float *y, float *z, const s16 *sx, const s16 *sy)
{
	for (int i = 0; i < 4; i++)
	{
		for (int j = i + 1; j < 4; j++)
		{
			float t;
			if ((sx[i] != sx[j]) || (sy[i] != sy[j]) || !NativePrecise_Crossed(x, y))
			{
				continue;
			}
			t = x[i], x[i] = x[j], x[j] = t;
			t = y[i], y[i] = y[j], y[j] = t;
			t = z[i], z[i] = z[j], z[j] = t;
			if (NativePrecise_Crossed(x, y))
			{
				t = x[i], x[i] = x[j], x[j] = t;
				t = y[i], y[i] = y[j], y[j] = t;
				t = z[i], z[i] = z[j], z[j] = t;
			}
		}
	}
}

#endif
