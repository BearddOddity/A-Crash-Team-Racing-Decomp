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

	if (s_failures == 0)
	{
		printf("native_precise: ok\n");
	}
	return s_failures != 0;
}
