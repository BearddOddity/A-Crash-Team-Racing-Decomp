// No vertex wobble / no texture warping: the GTE keeps each point it puts on the screen before rounding it.
#include <macros.h>
#include <psx/gtereg.h>

#include "platform/native_precise.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int s_failures;

#define EXPECT(cond)                                                            \
	do                                                                          \
	{                                                                           \
		if (!(cond))                                                            \
		{                                                                       \
			fprintf(stderr, "%s:%d: expected %s\n", __FILE__, __LINE__, #cond); \
			s_failures++;                                                       \
		}                                                                       \
	} while (0)

#define RTPS 0x0180001

// A camera looking down z: no rotation, the point 1000 units ahead, H 256, the screen's centre at (160, 120).
static void Camera(int z)
{
	memset(&gteRegs, 0, sizeof(gteRegs));
	C2_R11 = C2_R22 = C2_R33 = 4096;
	C2_TRZ = z;
	C2_H = 256;
	C2_OFX = 160 << 16;
	C2_OFY = 120 << 16;
}

static void Point(int x, int y, int z)
{
	C2_VX0 = (s16)x;
	C2_VY0 = (s16)y;
	C2_VZ0 = (s16)z;
	GTE_operator(RTPS);
}

// Inside or on the triangle (a, b, c), either winding.
static int Inside(const float *x, const float *y, int a, int b, int c, float px, float py)
{
	const float d1 = (px - x[b]) * (y[a] - y[b]) - (x[a] - x[b]) * (py - y[b]);
	const float d2 = (px - x[c]) * (y[b] - y[c]) - (x[b] - x[c]) * (py - y[c]);
	const float d3 = (px - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (py - y[a]);
	return !(((d1 < 0) || (d2 < 0) || (d3 < 0)) && ((d1 > 0) || (d2 > 0) || (d3 > 0)));
}

int main(void)
{
	float x, y, z;

	// Off: nothing is kept.
	g_nativeGtePrecise = 0;
	Camera(1000);
	Point(100, 50, 0);
	EXPECT(C2_SX2 == 185 && C2_SY2 == 132); // 160 + 100 * 256 / 1000 = 185.6, 120 + 50 * 256 / 1000 = 132.8
	EXPECT(!NativeGte_PreciseLookup(185, 132, &x, &y, &z));

	// On: the rounded pixel finds the point as the 3D put it.
	g_nativeGtePrecise = 1;
	Point(100, 50, 0);
	EXPECT(NativeGte_PreciseLookup(185, 132, &x, &y, &z));
	EXPECT(fabsf(x - 185.6f) < 0.01f && fabsf(y - 132.8f) < 0.01f && fabsf(z - 1000.0f) < 0.01f);
	EXPECT(!NativeGte_PreciseLookup(186, 132, &x, &y, &z));

	// The same point again (each polygon transforms its own corners) still agrees.
	Point(100, 50, 0);
	EXPECT(NativeGte_PreciseLookup(185, 132, &x, &y, &z));

	// The frame's end forgets them.
	NativeGte_PreciseFrameEnd();
	EXPECT(!NativeGte_PreciseLookup(185, 132, &x, &y, &z));

	// Two points on one pixel at other depths: both are kept, and each polygon gets the one made with its other
	// corners. Polygon A: corners made at depth 1000; polygon B: corners made at depth 2000.
	{
		s16 sxA[2], syA[2], sxB[2], syB[2];
		float px[2], py[2], pz[2];
		Point(0, 50, 0); // 160, 132.8 at 1000
		sxA[1] = C2_SX2;
		syA[1] = C2_SY2;
		Point(100, 50, 0); // 185.6, 132.8 at 1000: on the shared pixel
		sxA[0] = C2_SX2;
		syA[0] = C2_SY2;
		Camera(2000);
		Point(200, 100, 0); // 185.6, 132.8 at 2000: the same pixel
		sxB[0] = C2_SX2;
		syB[0] = C2_SY2;
		Point(0, 0, 0); // 160, 120 at 2000
		sxB[1] = C2_SX2;
		syB[1] = C2_SY2;
		EXPECT(sxA[0] == sxB[0] && syA[0] == syB[0]);
		EXPECT(NativeGte_PreciseLookup(185, 132, &x, &y, &z)); // alone: the newest
		EXPECT(fabsf(z - 2000.0f) < 0.01f);
		EXPECT(NativeGte_PreciseCorners(2, sxA, syA, px, py, pz) == 3);
		EXPECT(fabsf(pz[0] - 1000.0f) < 0.01f && fabsf(px[0] - 185.6f) < 0.01f);
		EXPECT(NativeGte_PreciseCorners(2, sxB, syB, px, py, pz) == 3);
		EXPECT(fabsf(pz[0] - 2000.0f) < 0.01f && fabsf(px[0] - 185.6f) < 0.01f);
	}
	NativeGte_PreciseFrameEnd();

	// A polygon one row deep rounds to no area (the PS1 drops it); NCLIP then takes its side from the points
	// as the 3D put them.
	Camera(1000);
	C2_VX0 = 0;
	C2_VY0 = 0;
	C2_VZ0 = 0; // 160, 120
	C2_VX1 = 100;
	C2_VY1 = 1;
	C2_VZ1 = 0; // 185.6, 120.256
	C2_VX2 = 0;
	C2_VY2 = 2;
	C2_VZ2 = 0; // 160, 120.512
	GTE_operator(0x0280030); // RTPT
	EXPECT(C2_SY0 == 120 && C2_SY1 == 120 && C2_SY2 == 120);
	GTE_operator(0x1400006); // NCLIP
	EXPECT(C2_MAC0 != 0);
	g_nativeGtePrecise = 0;
	GTE_operator(0x1400006);
	EXPECT(C2_MAC0 == 0);
	g_nativeGtePrecise = 1;
	NativeGte_PreciseFrameEnd();

	// A thin polygon its rounding turned over: rounded it faces the other way (the game drops it as facing
	// away), so NCLIP takes its side from the points as the 3D put them. A polygon rounding can't turn over
	// keeps the PS1's value.
	Camera(1000);
	C2_VX0 = 0;
	C2_VY0 = 0;
	C2_VZ0 = 0; // 160, 120
	C2_VX1 = 100;
	C2_VY1 = 2;
	C2_VZ1 = 0; // 185.6, 120.512
	C2_VX2 = 273;
	C2_VY2 = 5;
	C2_VZ2 = 0; // 229.888, 121.28: under the line from the first to the second, rounded above it
	GTE_operator(0x0280030); // RTPT
	EXPECT(C2_SX1 == 185 && C2_SY1 == 120 && C2_SX2 == 229 && C2_SY2 == 121);
	GTE_operator(0x1400006); // NCLIP
	EXPECT(C2_MAC0 < 0);
	g_nativeGtePrecise = 0;
	GTE_operator(0x1400006);
	EXPECT(C2_MAC0 == 25);
	g_nativeGtePrecise = 1;
	C2_VX2 = 0;
	C2_VY2 = 100;
	C2_VZ2 = 0; // 160, 145.6
	GTE_operator(0x0280030); // RTPT
	GTE_operator(0x1400006); // NCLIP: 25 * 25 - 0 * 0 = 625
	EXPECT(C2_MAC0 == 625);
	NativeGte_PreciseFrameEnd();

	// A 2D polygon (made without the GTE) with one corner on a kept point's pixel: not all of its corners are
	// found, so the GPU leaves it as the PS1 draws it.
	Camera(1000);
	Point(100, 50, 0); // 185.6, 132.8
	{
		const s16 sx[4] = {185, 200, 185, 200}, sy[4] = {132, 132, 140, 140};
		float px[4], py[4], pz[4];
		EXPECT(NativeGte_PreciseCorners(4, sx, sy, px, py, pz) == 1);
	}
	NativeGte_PreciseFrameEnd();

	// A quad drawn as a triangle: two of its corners are one 3D point. Both find it, so the quad is all found.
	Camera(1000);
	Point(100, 50, 0); // 185.6, 132.8
	Point(0, 50, 0);   // 160, 132.8
	Point(0, 0, 0);    // 160, 120
	{
		const s16 sx[4] = {185, 160, 160, 160}, sy[4] = {132, 132, 120, 120};
		float px[4], py[4], pz[4];
		EXPECT(NativeGte_PreciseCorners(4, sx, sy, px, py, pz) == 15);
		EXPECT(px[2] == px[3] && py[2] == py[3]);
	}
	NativeGte_PreciseFrameEnd();

	// Two corners of one polygon on one pixel, each its own point (RTPT's order): they keep apart, in order.
	Camera(1000);
	Point(0, 0, 0); // 160, 120
	Point(100, 1, 0); // 185.6, 120.256
	Point(0, 2, 0); // 160, 120.512
	{
		const s16 sx[3] = {160, 185, 160}, sy[3] = {120, 120, 120};
		float px[3], py[3], pz[3];
		EXPECT(NativeGte_PreciseCorners(3, sx, sy, px, py, pz) == 7);
		EXPECT(fabsf(py[0] - 120.0f) < 0.01f && fabsf(py[2] - 120.512f) < 0.01f);
	}
	NativeGte_PreciseFrameEnd();

	// A lone point made long before the polygon's other corner belongs to another object: the two are not one
	// polygon's, so not both are found (and the GPU draws it as the PS1 does).
	Camera(1000);
	Point(100, 50, 0); // 185.6, 132.8: another object's
	for (int i = 0; i < 3000; i++)
	{
		Point(-300 - (i % 50), -300, 0); // off on the left, other pixels
	}
	Point(0, 50, 0); // 160, 132.8: the polygon's
	{
		const s16 sx[2] = {185, 160}, sy[2] = {132, 132};
		float px[2], py[2], pz[2];
		EXPECT(NativeGte_PreciseCorners(2, sx, sy, px, py, pz) != 3);
	}
	NativeGte_PreciseFrameEnd();

	// A point the GTE clamps (far off the screen) or one too near to divide is not kept.
	Camera(1000);
	Point(30000, 0, -990); // 10 units ahead: H / z overflows
	EXPECT(!NativeGte_PreciseLookup(C2_SX2, C2_SY2, &x, &y, &z));

	// Negative screen positions are found too.
	Camera(1000);
	C2_OFX = 0;
	C2_OFY = 0;
	Point(-100, -50, 0); // -25.6, -12.8
	EXPECT(NativeGte_PreciseLookup(C2_SX2, C2_SY2, &x, &y, &z));
	EXPECT(fabsf(x + 25.6f) < 0.01f && fabsf(y + 12.8f) < 0.01f);

	// A near track piece: MVMVA (LLV0BK) puts it in view space, the game keeps whole units, RTPS with no rotation
	// or translation puts it on the screen. The kept point is where the MVMVA's sums put it, not the whole units.
	NativeGte_PreciseFrameEnd();
	Camera(0);
	C2_R11 = C2_R22 = C2_R33 = 4096;
	C2_L11 = 4096 + 2048; // x * 1.5
	C2_L22 = 4096;
	C2_L33 = 4096;
	C2_RBK = 0;
	C2_GBK = 0;
	C2_BBK = 1000;
	C2_VX0 = 101; // 151.5 in view space: 151 in whole units
	C2_VY0 = 50;
	C2_VZ0 = 0;
	GTE_operator(0x04A2012); // LLV0BK
	EXPECT(C2_IR1 == 151 && C2_IR2 == 50 && C2_IR3 == 1000);
	C2_VX0 = (s16)C2_IR1;
	C2_VY0 = (s16)C2_IR2;
	C2_VZ0 = (s16)C2_IR3;
	GTE_operator(RTPS); // 160 + 151 * 0.256 = 198.656 rounded 198; exact 160 + 151.5 * 0.256 = 198.784
	EXPECT(C2_SX2 == 198);
	EXPECT(NativeGte_PreciseLookup(198, 132, &x, &y, &z));
	EXPECT(fabsf(x - 198.784f) < 0.01f && fabsf(y - 132.8f) < 0.01f);
	NativeGte_PreciseFrameEnd();

	// A corner the GTE clamped to the screen's edge (a near piece's corner far off the side) is kept where the 3D
	// puts it.
	Camera(300);
	Point(2000, 0, 0); // 160 + 2000 * 256 / 300 = 1866.7: clamped to 1023
	EXPECT(C2_SX2 == 1023);
	EXPECT(NativeGte_PreciseLookup(1023, 120, &x, &y, &z));
	EXPECT(fabsf(x - 1866.67f) < 0.5f);
	NativeGte_PreciseFrameEnd();

	// Towards the screen's side the 3D's own spot sits pixels from the GTE's (whole-unit SZ3 223 for 223.95): still
	// kept, there (a road corner beside the kart; dropped, its polygon was drawn the PS1 way with a crack beside it).
	Camera(222);
	C2_H = 215;
	C2_OFX = 256 << 16;
	C2_R31 = -16; // depth 222 + 500 * 16 / 4096 = 223.95
	Point(-500, 0, 0);
	{
		const float want = 256.0f - 500.0f * 215.0f / (222.0f + 500.0f * 16.0f / 4096.0f);
		EXPECT(want - (float)C2_SX2 > 2.0f); // outside the old window
		EXPECT(NativeGte_PreciseLookup(C2_SX2, C2_SY2, &x, &y, &z));
		EXPECT(fabsf(x - want) < 0.01f);
	}
	NativeGte_PreciseFrameEnd();

	// Growing: a square grows d past each side. A quad's corners come around its outline, as MakeVertexQuad lays
	// them out (the PS1's 0, 1, 3, 2).
	{
		float gx[4] = {0, 10, 10, 0}, gy[4] = {0, 0, 10, 10};
		NativePrecise_Grow(gx, gy, 4, 0.5f);
		EXPECT(fabsf(gx[0] + 0.5f) < 0.001f && fabsf(gy[0] + 0.5f) < 0.001f);
		EXPECT(fabsf(gx[2] - 10.5f) < 0.001f && fabsf(gy[2] - 10.5f) < 0.001f);
	}
	// A road piece seen in perspective (narrow far edge): every corner moves out, none in. Laid out the PS1's way
	// round, its top corners went 1.4 in and opened a gap along the top edge.
	{
		const float qx[4] = {0, 10, 12, -2}, qy[4] = {0, 0, 10, 10};
		float gx[4] = {0, 10, 12, -2}, gy[4] = {0, 0, 10, 10};
		NativePrecise_Grow(gx, gy, 4, 0.5f);
		for (int i = 0; i < 4; i++)
		{
			EXPECT(Inside(gx, gy, 0, 1, 2, qx[i], qy[i]) || Inside(gx, gy, 0, 2, 3, qx[i], qy[i]));
			EXPECT(!Inside(qx, qy, 0, 1, 2, gx[i], gy[i]) && !Inside(qx, qy, 0, 2, 3, gx[i], gy[i]));
		}
		EXPECT(gy[0] < 0.0f && gy[1] < 0.0f);
	}
	// Two triangles sharing a slanted edge both cover a strip past it, so they overlap all along it: 0.2 past it
	// all along, though a's corner at (10, 3) is sharp (37 degrees) and goes out only as far as a right angle's.
	{
		float ax[3] = {0, 10, 2}, ay[3] = {0, 3, -8};  // below the edge (0,0)-(10,3)
		float bx[3] = {10, 0, 3}, by[3] = {3, 0, 9};   // above it
		NativePrecise_Grow(ax, ay, 3, 0.5f);
		NativePrecise_Grow(bx, by, 3, 0.5f);
		for (int k = 0; k <= 10; k++)
		{
			const float t = (float)k / 10.0f, ex = 10.0f * t, ey = 3.0f * t;
			const float past = 0.2f;
			const float nx = -3.0f / 10.44f * past, ny = 10.0f / 10.44f * past; // toward the upper side
			EXPECT(Inside(ax, ay, 0, 1, 2, ex + nx, ey + ny));
			EXPECT(Inside(bx, by, 0, 1, 2, ex - nx, ey - ny));
		}
	}
	// Grown along x and y on their own (the old way), these two left their shared corner (0, 0) uncovered.
	{
		float ax[3] = {0, 5, -9}, ay[3] = {0, -3, -17};
		float bx[3] = {5, 0, 7.5f}, by[3] = {-3, 0, -0.25f};
		NativePrecise_Grow(ax, ay, 3, 0.5f);
		NativePrecise_Grow(bx, by, 3, 0.5f);
		for (int k = 0; k <= 10; k++)
		{
			const float ex = 0.5f * (float)k, ey = -0.3f * (float)k;
			EXPECT(Inside(ax, ay, 0, 1, 2, ex, ey) && Inside(bx, by, 0, 1, 2, ex, ey));
		}
	}
	// A sharp corner (20 degrees, a hill's peak or a claw against the sky) moves no further than a right angle's
	// corner does (d times the square root of 2), not out to a spike.
	{
		float gx[3] = {0, 100, 100}, gy[3] = {0, -18.2f, 18.2f};
		NativePrecise_Grow(gx, gy, 3, 0.5f);
		EXPECT(gx[0] < -0.69f && sqrtf((gx[0] * gx[0]) + (gy[0] * gy[0])) <= 0.5f * 1.4143f + 0.001f);
	}
	// A 70 degree corner the same: its meeting point (0.87 out) is past the right angle's.
	{
		float gx[3] = {0, 100, 100}, gy[3] = {0, -70.0f, 70.0f};
		NativePrecise_Grow(gx, gy, 3, 0.5f);
		EXPECT(sqrtf((gx[0] * gx[0]) + (gy[0] * gy[0])) <= 0.5f * 1.4143f + 0.001f);
	}
	// A sliver (1 across, the road at the horizon) goes out to 2.5 d at its sharp ends, no further.
	{
		float gx[3] = {0, 40, 40}, gy[3] = {0, -0.5f, 0.5f};
		NativePrecise_Grow(gx, gy, 3, 0.5f);
		EXPECT(gx[0] < -1.2f && gx[0] > -1.25f - 0.001f);
	}
	// A quad drawn as a triangle (two corners on one spot): those two move together.
	{
		float gx[4] = {0, 10, 0, 0}, gy[4] = {0, 0, 10, 10};
		NativePrecise_Grow(gx, gy, 4, 0.5f);
		EXPECT(gx[2] == gx[3] && gy[2] == gy[3]);
		EXPECT(gx[1] > 10.0f && gy[2] > 10.0f);
		EXPECT(gx[0] < 0.0f && gy[0] < 0.0f);
	}
	// A grown road piece keeps its texture where it was: each moved corner gets the texture coordinates and depth of
	// the spot it moved to on the same 3D floor (x = -40 + u * 80/31, y = 50, z = 200 + v * 300/31, seen at 256).
	{
		const float cu[4] = {0, 31, 31, 0}, cv[4] = {0, 0, 31, 31};
		float ox[4], oy[4], gx[4], gy[4], u[4], v[4], w[4];
		for (int i = 0; i < 4; i++)
		{
			const float fx = -40.0f + cu[i] * 80.0f / 31.0f, fz = 200.0f + cv[i] * 300.0f / 31.0f;
			ox[i] = gx[i] = 160.0f + 256.0f * fx / fz;
			oy[i] = gy[i] = 120.0f + 256.0f * 50.0f / fz;
			u[i] = cu[i];
			v[i] = cv[i];
			w[i] = fz;
		}
		NativePrecise_Grow(gx, gy, 4, 0.5f);
		EXPECT(NativePrecise_GrowTexture(ox, oy, gx, gy, u, v, w, 4));
		for (int i = 0; i < 4; i++)
		{
			const float fx = -40.0f + u[i] * 80.0f / 31.0f, fz = 200.0f + v[i] * 300.0f / 31.0f;
			EXPECT(fabsf(160.0f + 256.0f * fx / fz - gx[i]) < 0.01f && fabsf(120.0f + 256.0f * 50.0f / fz - gy[i]) < 0.01f);
			EXPECT(fabsf(w[i] - fz) < 0.05f);
			EXPECT((u[i] < 0.0f || u[i] > 31.0f) && (v[i] < 0.0f || v[i] > 31.0f)); // past its texels: the shader clamps
		}
	}
	// Flat on the screen (depth 0): the texture runs on straight across the screen; a quad drawn as a triangle too.
	{
		float ox[4] = {0, 20, 0, 0}, oy[4] = {0, 0, 10, 10}, gx[4] = {0, 20, 0, 0}, gy[4] = {0, 0, 10, 10};
		float u[4] = {0, 40, 0, 0}, v[4] = {0, 0, 30, 30}, w[4] = {0, 0, 0, 0};
		NativePrecise_Grow(gx, gy, 4, 0.5f);
		EXPECT(NativePrecise_GrowTexture(ox, oy, gx, gy, u, v, w, 4));
		for (int i = 0; i < 4; i++)
		{
			EXPECT(fabsf(u[i] - 2.0f * gx[i]) < 0.001f && fabsf(v[i] - 3.0f * gy[i]) < 0.001f && w[i] == 0.0f);
		}
	}

	// A near road quad (N. Sanity Beach, beard 2026-12-02): its two near-plane corners both on SX 1023, SY 326,
	// their points the wrong way round. Uncrossed; a quad already right, or with no shared pixel, is left alone.
	{
		const s16 sx[4] = {459, 683, 1023, 1023}, sy[4] = {192, 222, 326, 326};
		float x[4] = {459.0f, 683.0f, 1050.38f, 1119.48f}, y[4] = {192.0f, 222.0f, 326.48f, 326.88f}, z[4] = {153.7f, 109.2f, 108.01f, 108.02f};
		EXPECT(NativePrecise_Crossed(x, y));
		NativePrecise_Uncross(x, y, z, sx, sy);
		EXPECT(!NativePrecise_Crossed(x, y));
		EXPECT(x[2] > 1119.0f && x[3] < 1051.0f && z[2] > 108.015f && z[3] < 108.015f);
		NativePrecise_Uncross(x, y, z, sx, sy);
		EXPECT(x[2] > 1119.0f && x[3] < 1051.0f);
	}
	{
		const s16 sx[4] = {0, 10, 10, 0}, sy[4] = {0, 0, 10, 10};
		float x[4] = {0, 10, 0, 10}, y[4] = {0, 0, 10, 10}, z[4] = {1, 2, 3, 4};
		NativePrecise_Uncross(x, y, z, sx, sy);
		EXPECT(x[2] < 1.0f && x[3] > 9.0f); // crossed, but no two corners share a pixel: not ours to change
	}

	// A crowded pixel (Oxide's planet shot, beard 2026-12-05): with hundreds of points there a lookup keeps the PS1's
	// corner instead of walking them all for every polygon; a few points are still found.
	{
		g_nativeGtePrecise = 1;
		Camera(1000);
		NativeGte_PreciseFrameEnd();
		for (int i = 0; i < 10; i++)
		{
			Point(100, 50, 0);
		}
		EXPECT(NativeGte_PreciseLookup(185, 132, &x, &y, &z));
		for (int i = 0; i < 30; i++)
		{
			Point(100, 50, 0);
		}
		EXPECT(!NativeGte_PreciseLookup(185, 132, &x, &y, &z)); // 40 points: more than an anchor may hold
		for (int i = 0; i < 300; i++)
		{
			Point(100, 50, 0);
		}
		EXPECT(!NativeGte_PreciseLookup(185, 132, &x, &y, &z)); // a chain too long to walk
		EXPECT(NativeGte_PreciseLookup(185 + 0, 132 + 0, &x, &y, &z) == 0);
		Point(-100, -50, 0); // another pixel is unaffected
		EXPECT(NativeGte_PreciseLookup(134, 107, &x, &y, &z));
		NativeGte_PreciseFrameEnd();
	}

	if (s_failures == 0)
	{
		printf("native_precise: ok\n");
	}
	return s_failures != 0;
}
