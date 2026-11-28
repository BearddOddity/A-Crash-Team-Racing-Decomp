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

	// Two points on one pixel at other depths: that pixel's corners stay as the PS1 draws them.
	Point(100, 50, 0);                           // 185.6, 132.8 at 1000
	Camera(2000);
	Point(200, 100, 0);                          // 185.6, 132.8 at 2000
	EXPECT(C2_SX2 == 185 && C2_SY2 == 132);
	EXPECT(!NativeGte_PreciseLookup(185, 132, &x, &y, &z));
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
