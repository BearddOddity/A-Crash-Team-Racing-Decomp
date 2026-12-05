/*
 * Derived from REDRIVER2/PsyCross MIT source:
 * externals/PsyCross/src/gte/PsyX_GTE.cpp
 * See THIRD_PARTY_NOTICES.md for copyright and license details.
 */

#include <macros.h>
#include <psx/gtereg.h>
#include <psx/libgte.h>
#include "platform/native_precise.h"

#include <math.h>
#include <string.h>

GTERegisters gteRegs;

#define GTE_SF(op)    ((op >> 19) & 1)
#define GTE_MX(op)    ((op >> 17) & 3)
#define GTE_V(op)     ((op >> 15) & 3)
#define GTE_CV(op)    ((op >> 13) & 3)
#define GTE_LM(op)    ((op >> 10) & 1)
#define GTE_FUNCT(op) (op & 63)

#define gteop(code)   (code & 0x1ffffff)

#define VX(n)         (n < 3 ? gteRegs.CP2D.p[n << 1].sw.l : C2_IR1)
#define VY(n)         (n < 3 ? gteRegs.CP2D.p[n << 1].sw.h : C2_IR2)
#define VZ(n)         (n < 3 ? gteRegs.CP2D.p[(n << 1) + 1].sw.l : C2_IR3)
#define MX11(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3)].sw.l : -C2_R << 4)
#define MX12(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3)].sw.h : C2_R << 4)
#define MX13(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 1].sw.l : C2_IR0)
#define MX21(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 1].sw.h : C2_R13)
#define MX22(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 2].sw.l : C2_R13)
#define MX23(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 2].sw.h : C2_R13)
#define MX31(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 3].sw.l : C2_R22)
#define MX32(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 3].sw.h : C2_R22)
#define MX33(n)       (n < 3 ? gteRegs.CP2C.p[(n << 3) + 4].sw.l : C2_R22)
#define CV1(n)        (n < 3 ? gteRegs.CP2C.p[(n << 3) + 5].sd : 0)
#define CV2(n)        (n < 3 ? gteRegs.CP2C.p[(n << 3) + 6].sd : 0)
#define CV3(n)        (n < 3 ? gteRegs.CP2C.p[(n << 3) + 7].sd : 0)

global_variable int m_sf;
// True widescreen: how much RTPS/RTPT draw the 3D narrower (16.16, 1.0 = the PS1's). The 4:3 picture is then
// stretched to the wider window, so the 3D keeps its shape and the view takes in more to the sides.
s32 g_nativeGteWideX = 0x10000;
global_variable s64 m_mac0;
global_variable s64 m_mac3;

u32 gte_leadingzerocount(u32 lzcs)
{
	u32 lzcr = ((s32)lzcs < 0) ? ~lzcs : lzcs;
	local_persist const char debruijn32[32] = {0, 31, 9, 30, 3, 8,  13, 29, 2,  5,  7,  21, 12, 24, 28, 19,
	                                           1, 10, 4, 14, 6, 22, 25, 20, 11, 15, 23, 26, 16, 27, 17, 18};

	if (!lzcr)
	{
		return 32;
	}

	lzcr |= lzcr >> 1;
	lzcr |= lzcr >> 2;
	lzcr |= lzcr >> 4;
	lzcr |= lzcr >> 8;
	lzcr |= lzcr >> 16;
	lzcr++;

	return debruijn32[lzcr * 0x076be629 >> 27];
}

int LIM(int value, int max, int min, unsigned int flag)
{
	if (value > max)
	{
		C2_FLAG |= flag;
		return max;
	}
	else if (value < min)
	{
		C2_FLAG |= flag;
		return min;
	}

	return value;
}

internal inline s64 gte_shift(s64 a, int sf)
{
	if (sf > 0)
	{
		return a >> 12;
	}
	else if (sf < 0)
	{
		return a * 4096;
	}

	return a;
}

internal int BOUNDS(/*int44*/ s64 value, u32 max_flag, u32 min_flag)
{
	if (value /*.positive_overflow()*/ > (s64)0x7ffffffffff)
	{
		C2_FLAG |= max_flag;
	}

	if (value /*.negative_overflow()*/ < (s64)-0x8000000000)
	{
		C2_FLAG |= min_flag;
	}

	return (int)(gte_shift(value /*.value()*/, m_sf));
}

internal u32 gte_divide(u16 numerator, u16 denominator)
{
	if (numerator < (denominator * 2))
	{
		local_persist const u8 table[] = {
		    0xff, 0xfd, 0xfb, 0xf9, 0xf7, 0xf5, 0xf3, 0xf1, 0xef, 0xee, 0xec, 0xea, 0xe8, 0xe6, 0xe4, 0xe3, 0xe1, 0xdf, 0xdd, 0xdc, 0xda, 0xd8, 0xd6, 0xd5,
		    0xd3, 0xd1, 0xd0, 0xce, 0xcd, 0xcb, 0xc9, 0xc8, 0xc6, 0xc5, 0xc3, 0xc1, 0xc0, 0xbe, 0xbd, 0xbb, 0xba, 0xb8, 0xb7, 0xb5, 0xb4, 0xb2, 0xb1, 0xb0,
		    0xae, 0xad, 0xab, 0xaa, 0xa9, 0xa7, 0xa6, 0xa4, 0xa3, 0xa2, 0xa0, 0x9f, 0x9e, 0x9c, 0x9b, 0x9a, 0x99, 0x97, 0x96, 0x95, 0x94, 0x92, 0x91, 0x90,
		    0x8f, 0x8d, 0x8c, 0x8b, 0x8a, 0x89, 0x87, 0x86, 0x85, 0x84, 0x83, 0x82, 0x81, 0x7f, 0x7e, 0x7d, 0x7c, 0x7b, 0x7a, 0x79, 0x78, 0x77, 0x75, 0x74,
		    0x73, 0x72, 0x71, 0x70, 0x6f, 0x6e, 0x6d, 0x6c, 0x6b, 0x6a, 0x69, 0x68, 0x67, 0x66, 0x65, 0x64, 0x63, 0x62, 0x61, 0x60, 0x5f, 0x5e, 0x5d, 0x5d,
		    0x5c, 0x5b, 0x5a, 0x59, 0x58, 0x57, 0x56, 0x55, 0x54, 0x53, 0x53, 0x52, 0x51, 0x50, 0x4f, 0x4e, 0x4d, 0x4d, 0x4c, 0x4b, 0x4a, 0x49, 0x48, 0x48,
		    0x47, 0x46, 0x45, 0x44, 0x43, 0x43, 0x42, 0x41, 0x40, 0x3f, 0x3f, 0x3e, 0x3d, 0x3c, 0x3c, 0x3b, 0x3a, 0x39, 0x39, 0x38, 0x37, 0x36, 0x36, 0x35,
		    0x34, 0x33, 0x33, 0x32, 0x31, 0x31, 0x30, 0x2f, 0x2e, 0x2e, 0x2d, 0x2c, 0x2c, 0x2b, 0x2a, 0x2a, 0x29, 0x28, 0x28, 0x27, 0x26, 0x26, 0x25, 0x24,
		    0x24, 0x23, 0x22, 0x22, 0x21, 0x20, 0x20, 0x1f, 0x1e, 0x1e, 0x1d, 0x1d, 0x1c, 0x1b, 0x1b, 0x1a, 0x19, 0x19, 0x18, 0x18, 0x17, 0x16, 0x16, 0x15,
		    0x15, 0x14, 0x14, 0x13, 0x12, 0x12, 0x11, 0x11, 0x10, 0x0f, 0x0f, 0x0e, 0x0e, 0x0d, 0x0d, 0x0c, 0x0c, 0x0b, 0x0a, 0x0a, 0x09, 0x09, 0x08, 0x08,
		    0x07, 0x07, 0x06, 0x06, 0x05, 0x05, 0x04, 0x04, 0x03, 0x03, 0x02, 0x02, 0x01, 0x01, 0x00, 0x00, 0x00};

		int shift = gte_leadingzerocount(denominator) - 16;

		int r1 = (denominator << shift) & 0x7fff;
		int r2 = table[((r1 + 0x40) >> 7)] + 0x101;
		int r3 = ((0x80 - (r2 * (r1 + 0x8000))) >> 8) & 0x1ffff;
		u32 reciprocal = ((r2 * r3) + 0x80) >> 8;

		return (u32)((((u64)reciprocal * (numerator << shift)) + 0x8000) >> 16);
	}

	return 0xffffffff;
}

/* Setting bits 12 & 19-22 in FLAG does not set bit 31 */

internal int A1(/*int44*/ s64 a)
{
	return BOUNDS(a, (1u << 31) | (1 << 30), (1u << 31) | (1 << 27));
}
internal int A2(/*int44*/ s64 a)
{
	return BOUNDS(a, (1u << 31) | (1 << 29), (1u << 31) | (1 << 26));
}
internal int A3(/*int44*/ s64 a)
{
	m_mac3 = a;
	return BOUNDS(a, (1u << 31) | (1 << 28), (1u << 31) | (1 << 25));
}
internal int Lm_B1(int a, int lm)
{
	return LIM(a, 0x7fff, -0x8000 * !lm, (1u << 31) | (1 << 24));
}
internal int Lm_B2(int a, int lm)
{
	return LIM(a, 0x7fff, -0x8000 * !lm, (1u << 31) | (1 << 23));
}
internal int Lm_B3(int a, int lm)
{
	return LIM(a, 0x7fff, -0x8000 * !lm, (1 << 22));
}

internal int Lm_B3_sf(s64 value, int sf, int lm)
{
	int value_sf = (int)(gte_shift(value, sf));
	int value_12 = (int)(gte_shift(value, 1));
	int max = 0x7fff;
	int min = 0;
	if (lm == 0)
	{
		min = -0x8000;
	}

	if (value_12 < -0x8000 || value_12 > 0x7fff)
	{
		C2_FLAG |= (1 << 22);
	}

	if (value_sf > max)
	{
		return max;
	}
	else if (value_sf < min)
	{
		return min;
	}

	return value_sf;
}

internal int Lm_C1(int a)
{
	return LIM(a, 0x00ff, 0x0000, (1 << 21));
}
internal int Lm_C2(int a)
{
	return LIM(a, 0x00ff, 0x0000, (1 << 20));
}
internal int Lm_C3(int a)
{
	return LIM(a, 0x00ff, 0x0000, (1 << 19));
}
internal int Lm_D(s64 a, int sf)
{
	return LIM((int)(gte_shift(a, sf)), 0xffff, 0x0000, (1u << 31) | (1 << 18));
}

internal u32 Lm_E(u32 result)
{
	if (result == 0xffffffff)
	{
		C2_FLAG |= (1u << 31) | (1 << 17);
		return 0x1ffff;
	}

	if (result > 0x1ffff)
	{
		return 0x1ffff;
	}

	return result;
}

internal s64 F(s64 a)
{
	m_mac0 = a;

	if (a > 0x7fffffffLL)
	{
		C2_FLAG |= (1u << 31) | (1 << 16);
	}

	if (a < -0x80000000LL)
	{
		C2_FLAG |= (1u << 31) | (1 << 15);
	}

	return a;
}

internal int Lm_G1(s64 a)
{
	if (a > 0x3ff)
	{
		C2_FLAG |= (1u << 31) | (1 << 14);
		return 0x3ff;
	}
	if (a < -0x400)
	{
		C2_FLAG |= (1u << 31) | (1 << 14);
		return -0x400;
	}

	return (int)(a);
}

internal int Lm_G2(s64 a)
{
	if (a > 0x3ff)
	{
		C2_FLAG |= (1u << 31) | (1 << 13);
		return 0x3ff;
	}

	if (a < -0x400)
	{
		C2_FLAG |= (1u << 31) | (1 << 13);
		return -0x400;
	}

	return (int)(a);
}

internal int Lm_H(s64 value, int sf)
{
	s64 value_sf = gte_shift(value, sf);
	int value_12 = (int)(gte_shift(value, 1));
	int max = 0x1000;
	int min = 0x0000;

	if (value_sf < min || value_sf > max)
	{
		C2_FLAG |= (1 << 12);
	}

	if (value_12 > max)
	{
		return max;
	}

	if (value_12 < min)
	{
		return min;
	}

	return value_12;
}

// No vertex wobble, no texture warping (opt-in: ctr_native.ini's precise_vertices and perspective_textures).
// While g_nativeGtePrecise is set, each point RTPS/RTPT puts on the screen is kept for the frame as it was before
// the GTE rounded it to a whole pixel, with its depth, under the rounded position the game then writes into its
// polygons. The GPU looks each polygon's corners up (NativeGte_PreciseCorners); a corner the game made in 2D isn't
// found and stays as the PS1 draws it.
//
// Many points can round to one pixel (a far kart is a few pixels wide; the track bunches up at the horizon). They
// are all kept, in the order the GTE made them, each pixel's chained newest first. A polygon's corners are made
// together (one RTPT, or one track block's points), so a corner shared by several points takes the one made
// nearest to the polygon's other corners.
int g_nativeGtePrecise;

#define NATIVE_GTE_PRECISE_POINTS (1u << 17) // the busiest frame measured makes about 60k
#define NATIVE_GTE_PRECISE_HEADS (1u << 16)
// Candidates further apart than this in the GTE's order belong to another object: the corner keeps the PS1's.
#define NATIVE_GTE_PRECISE_NEAR 2048u
// A crowded spot: hundreds of points on one pixel (a far model drawn a few pixels wide, points clamped to the
// screen's edge). Every lookup there walked the whole chain, and each of the anchor's points walked the other
// corners' chains again: Oxide's planet shot in the attract intro took 600 ms a frame (beard 2026-12-05). A
// polygon with a corner on a chain longer than CHAIN_MAX, or whose anchor has more than ANCHOR_MAX points, keeps
// the PS1's corners: at that size a pixel's worth of wobble can't be seen.
#define NATIVE_GTE_PRECISE_CHAIN_MAX 256u
#define NATIVE_GTE_PRECISE_ANCHOR_MAX 32u
#define NATIVE_GTE_PRECISE_CROWDED ~0u

typedef struct
{
	u32 key;  // the rounded position: SX | SY << 16
	u32 next; // the previous point on this pixel's chain, + 1 (0: end)
	float x, y, z;
} NativeGtePrecisePoint;

static NativeGtePrecisePoint s_nativeGtePrecise[NATIVE_GTE_PRECISE_POINTS];
static u32 s_nativeGtePreciseCount; // points kept this frame; a point's index is its place in the GTE's order
static u32 s_nativeGtePreciseOverflow;
static u32 s_nativeGtePreciseHead[NATIVE_GTE_PRECISE_HEADS];      // newest point on a pixel's chain, + 1
static u32 s_nativeGtePreciseHeadFrame[NATIVE_GTE_PRECISE_HEADS]; // the frame the head belongs to
static u32 s_nativeGtePreciseHeadLength[NATIVE_GTE_PRECISE_HEADS]; // points on the head's chain (any pixel)
static u32 s_nativeGtePreciseFrame = 1;

internal u32 NativeGte_PreciseSlot(u32 key)
{
	return (key * 0x9E3779B1u) >> 16;
}

internal u32 NativeGte_PreciseFirst(u32 key)
{
	const u32 slot = NativeGte_PreciseSlot(key);
	return (s_nativeGtePreciseHeadFrame[slot] == s_nativeGtePreciseFrame) ? s_nativeGtePreciseHead[slot] : 0;
}

internal u32 NativeGte_PreciseChainLength(u32 key)
{
	const u32 slot = NativeGte_PreciseSlot(key);
	return (s_nativeGtePreciseHeadFrame[slot] == s_nativeGtePreciseFrame) ? s_nativeGtePreciseHeadLength[slot] : 0;
}

// viewX/Y/Z: the point in view space as the GTE's 44-bit sums hold it (4096 = one unit), or finer still from
// NativeGte_PreciseView than the whole units the game handed the GTE.
internal void NativeGte_PreciseKeep(s64 viewX, s64 viewY, s64 viewZ)
{
	const float h = (float)(u16)C2_H;
	const float z = (float)viewZ / 4096.0f;
	float x, y;
	u32 key, slot;

	// Too near to divide (the GTE's own result saturates there) or behind the eye.
	if ((z <= 0.0f) || ((u32)C2_SZ3 * 2 <= (u32)(u16)C2_H))
	{
		return;
	}
	x = (float)C2_OFX / 65536.0f + ((float)viewX / 4096.0f) * h / z * ((float)g_nativeGteWideX / 65536.0f);
	y = (float)C2_OFY / 65536.0f + ((float)viewY / 4096.0f) * h / z;
	// Is this the point the GTE just put on SX2, SY2? Its own whole-unit IR and SZ3 give that spot before rounding.
	// The 3D's own spot (x, y) can sit several pixels from it towards the screen's edges (IR and SZ3 cut to whole
	// units, widescreen), and is kept there: checked against x, y instead, a road corner at the screen's side was
	// dropped and its polygon drawn the PS1 way, not grown, with a crack beside it (Coco Park and Slide Coliseum's
	// near road, beard 2026-12-02). A point the GTE clamped to the screen's limits (a near track piece's corner far
	// off the side) is kept where the 3D puts it too. Too far out for a float to place well: not kept.
	{
		const int clamped = (C2_SX2 == -0x400) || (C2_SX2 == 0x3ff) || (C2_SY2 == -0x400) || (C2_SY2 == 0x3ff);
		const float gx = (float)C2_OFX / 65536.0f + (float)C2_IR1 * h / (float)C2_SZ3 * ((float)g_nativeGteWideX / 65536.0f);
		const float gy = (float)C2_OFY / 65536.0f + (float)C2_IR2 * h / (float)C2_SZ3;
		if ((fabsf(x) > 16384.0f) || (fabsf(y) > 16384.0f))
		{
			return;
		}
		if (!clamped && ((gx < (float)C2_SX2 - 1.0f) || (gx > (float)C2_SX2 + 2.0f) || (gy < (float)C2_SY2 - 1.0f) || (gy > (float)C2_SY2 + 2.0f)))
		{
			return;
		}
	}
	if (s_nativeGtePreciseCount >= NATIVE_GTE_PRECISE_POINTS)
	{
		s_nativeGtePreciseOverflow++;
		return;
	}

	key = (u32)C2_SXY2;
	slot = NativeGte_PreciseSlot(key);
	NativeGtePrecisePoint *p = &s_nativeGtePrecise[s_nativeGtePreciseCount];
	p->key = key;
	p->next = NativeGte_PreciseFirst(key);
	p->x = x;
	p->y = y;
	p->z = z;
	s_nativeGtePreciseHeadLength[slot] = NativeGte_PreciseChainLength(key) + 1;
	s_nativeGtePreciseHead[slot] = ++s_nativeGtePreciseCount;
	s_nativeGtePreciseHeadFrame[slot] = s_nativeGtePreciseFrame;
}

// The point on (sx, sy) made nearest to `near` (a place in the GTE's order); with near ~0u, the newest. A point
// in `taken` (places + 1, `takenCount` of them: another corner of the same polygon has it) is passed over.
// Its place + 1, or 0: none, or (several there) none within NATIVE_GTE_PRECISE_NEAR of near. A chain longer than
// NATIVE_GTE_PRECISE_CHAIN_MAX is not walked: 0, with *candidates NATIVE_GTE_PRECISE_CROWDED.
internal u32 NativeGte_PreciseNearest(s16 sx, s16 sy, u32 near, const u32 *taken, int takenCount, u32 *candidates)
{
	const u32 key = (u32)(u16)sx | ((u32)(u16)sy << 16);
	u32 best = 0, bestDistance = ~0u, bestTaken = 0, bestTakenDistance = ~0u, count = 0;

	if (NativeGte_PreciseChainLength(key) > NATIVE_GTE_PRECISE_CHAIN_MAX)
	{
		*candidates = NATIVE_GTE_PRECISE_CROWDED;
		return 0;
	}

	for (u32 i = NativeGte_PreciseFirst(key); i != 0; i = s_nativeGtePrecise[i - 1].next)
	{
		if (s_nativeGtePrecise[i - 1].key != key)
		{
			continue;
		}
		const u32 seq = i - 1;
		const u32 distance = (near == ~0u) ? (s_nativeGtePreciseCount - seq) : (seq > near) ? (seq - near) : (near - seq);
		int isTaken = 0;
		for (int k = 0; k < takenCount; k++)
		{
			isTaken |= (taken[k] == i);
		}
		count++;
		if (isTaken)
		{
			// Only when no other point is there: two corners on one 3D point (a quad drawn as a triangle).
			if (distance < bestTakenDistance)
			{
				bestTakenDistance = distance;
				bestTaken = i;
			}
		}
		else if (distance < bestDistance)
		{
			bestDistance = distance;
			best = i;
		}
	}
	if (best == 0)
	{
		best = bestTaken;
		bestDistance = bestTakenDistance;
	}
	*candidates = count;
	if ((count > 1) && (near != ~0u) && (bestDistance > NATIVE_GTE_PRECISE_NEAR))
	{
		return 0;
	}
	return best;
}

static int s_nativeGtePreciseMiss;

int NativeGte_PreciseLastMiss(void)
{
	return s_nativeGtePreciseMiss;
}

int NativeGte_PreciseCorners(int count, const s16 *sx, const s16 *sy, float *x, float *y, float *z)
{
	u32 candidates[4], pick[4] = {0, 0, 0, 0}, bestSpread = ~0u;
	int found = 0, anchorCorner = -1;

	s_nativeGtePreciseMiss = NATIVE_PRECISE_MISS_NOTHING;
	if (s_nativeGtePreciseCount == 0)
	{
		return 0;
	}
	// The anchor: the corner with the fewest points on its pixel (most often just one).
	for (int i = 0; i < count; i++)
	{
		NativeGte_PreciseNearest(sx[i], sy[i], ~0u, NULL, 0, &candidates[i]);
		if (candidates[i] == NATIVE_GTE_PRECISE_CROWDED)
		{
			s_nativeGtePreciseMiss = NATIVE_PRECISE_MISS_CROWDED;
			return 0;
		}
		if ((candidates[i] != 0) && ((anchorCorner < 0) || (candidates[i] < candidates[anchorCorner])))
		{
			anchorCorner = i;
		}
	}
	if (anchorCorner < 0)
	{
		return 0;
	}
	if (candidates[anchorCorner] > NATIVE_GTE_PRECISE_ANCHOR_MAX)
	{
		s_nativeGtePreciseMiss = NATIVE_PRECISE_MISS_ANCHOR;
		return 0;
	}
	// Each of the anchor's points in turn: the other corners take their point made nearest to it, and the
	// set made closest together wins (one polygon's corners are made together).
	{
		const u32 key = (u32)(u16)sx[anchorCorner] | ((u32)(u16)sy[anchorCorner] << 16);
		for (u32 a = NativeGte_PreciseFirst(key); a != 0; a = s_nativeGtePrecise[a - 1].next)
		{
			u32 set[4] = {0, 0, 0, 0}, taken[4], spread = 0, n;
			int takenCount = 1;
			if (s_nativeGtePrecise[a - 1].key != key)
			{
				continue;
			}
			// Corners on one pixel (a polygon a pixel thin) take different points: each the one made nearest
			// to where its place in the polygon puts it (RTPT makes corners 0, 1, 2 one after another).
			set[anchorCorner] = a;
			taken[0] = a;
			for (int i = 0; i < count; i++)
			{
				if (i == anchorCorner)
				{
					continue;
				}
				const s64 expected = (s64)(a - 1) + (i - anchorCorner);
				set[i] = (candidates[i] == 0) ? 0 : NativeGte_PreciseNearest(sx[i], sy[i], (expected < 0) ? 0u : (u32)expected, taken, takenCount, &n);
				if (set[i] != 0)
				{
					taken[takenCount++] = set[i];
				}
				if (set[i] != 0)
				{
					spread += (set[i] > a) ? (set[i] - a) : (a - set[i]);
				}
				else if (candidates[i] != 0)
				{
					spread += NATIVE_GTE_PRECISE_NEAR; // its points are all another object's
				}
			}
			// A corner made far from the anchor (a lone point another object left on this pixel) is not this
			// polygon's.
			for (int i = 0; i < count; i++)
			{
				if ((set[i] != 0) && (((set[i] > a) ? (set[i] - a) : (a - set[i])) > NATIVE_GTE_PRECISE_NEAR))
				{
					set[i] = 0;
				}
			}
			if (spread < bestSpread)
			{
				bestSpread = spread;
				memcpy(pick, set, sizeof(set));
			}
		}
	}
	for (int i = 0; i < count; i++)
	{
		if (pick[i] == 0)
		{
			continue;
		}
		x[i] = s_nativeGtePrecise[pick[i] - 1].x;
		y[i] = s_nativeGtePrecise[pick[i] - 1].y;
		z[i] = s_nativeGtePrecise[pick[i] - 1].z;
		found |= 1 << i;
	}
	s_nativeGtePreciseMiss = (found == (1 << count) - 1) ? NATIVE_PRECISE_MISS_NONE : NATIVE_PRECISE_MISS_PARTIAL;
	return found;
}

int NativeGte_PreciseLookup(s16 sx, s16 sy, float *x, float *y, float *z)
{
	return NativeGte_PreciseCorners(1, &sx, &sy, x, y, z);
}

u32 NativeGte_PreciseOverflow(void)
{
	return s_nativeGtePreciseOverflow;
}

// Near track pieces (DrawLevelOvr's clip records) go to view space through MVMVA (LLV0BK: the view matrix loaded
// as the light matrix), are stored in whole units, then put on the screen by RTPS with no rotation and no
// translation. The whole units cost up to a unit: near the eye over a pixel, so those pieces still wobbled and
// stood apart from the same corner drawn by its far neighbour. While points are kept, each MVMVA (sf 1) result is
// remembered under its whole-unit value with the 44-bit sums it came from; such an RTPS of that same value keeps
// the sums instead. Newest wins a slot.
#define NATIVE_GTE_VIEW_SLOTS 4096u

typedef struct
{
	s16 ir[3];
	u32 frame;
	s64 sum[3];
} NativeGteViewPoint;

static NativeGteViewPoint s_nativeGteView[NATIVE_GTE_VIEW_SLOTS];

internal u32 NativeGte_ViewSlot(s16 a, s16 b, s16 c)
{
	return (((u32)(u16)a * 0x9E3779B1u) ^ ((u32)(u16)b * 0x85EBCA77u) ^ ((u32)(u16)c * 0xC2B2AE3Du)) >> 20;
}

internal void NativeGte_ViewRemember(s64 sumX, s64 sumY, s64 sumZ)
{
	NativeGteViewPoint *p = &s_nativeGteView[NativeGte_ViewSlot((s16)C2_IR1, (s16)C2_IR2, (s16)C2_IR3)];
	p->ir[0] = (s16)C2_IR1;
	p->ir[1] = (s16)C2_IR2;
	p->ir[2] = (s16)C2_IR3;
	p->frame = s_nativeGtePreciseFrame;
	p->sum[0] = sumX;
	p->sum[1] = sumY;
	p->sum[2] = sumZ;
}

// RTPS/RTPT of corner idx with no rotation and no translation, of a value an MVMVA made this frame: its sums.
internal int NativeGte_PreciseView(int idx, s64 *viewX, s64 *viewY, s64 *viewZ)
{
	const s16 vx = (s16)VX(idx), vy = (s16)VY(idx), vz = (s16)VZ(idx);
	if ((C2_R11 != 4096) || (C2_R22 != 4096) || (C2_R33 != 4096) || (C2_R12 != 0) || (C2_R13 != 0) || (C2_R21 != 0) || (C2_R23 != 0) ||
	    (C2_R31 != 0) || (C2_R32 != 0) || (C2_TRX != 0) || (C2_TRY != 0) || (C2_TRZ != 0))
	{
		return 0;
	}
	const NativeGteViewPoint *p = &s_nativeGteView[NativeGte_ViewSlot(vx, vy, vz)];
	if ((p->frame != s_nativeGtePreciseFrame) || (p->ir[0] != vx) || (p->ir[1] != vy) || (p->ir[2] != vz))
	{
		return 0;
	}
	*viewX = p->sum[0];
	*viewY = p->sum[1];
	*viewZ = p->sum[2];
	return 1;
}

void NativeGte_PreciseFrameEnd(void)
{
	s_nativeGtePreciseCount = 0;
	if (++s_nativeGtePreciseFrame == 0)
	{
		memset(s_nativeGtePreciseHeadFrame, 0, sizeof(s_nativeGtePreciseHeadFrame));
		memset(s_nativeGteView, 0, sizeof(s_nativeGteView));
		s_nativeGtePreciseFrame = 1;
	}
}

internal int GTE_RotTransPers(int idx, int lm)
{
	// NOTE(aalhendi): Signed translation lanes may be negative. Multiplication
	// preserves the exact 44-bit scale without undefined signed left shifts.
	const s64 viewX = (s64)C2_TRX * 4096 + (C2_R11 * VX(idx)) + (C2_R12 * VY(idx)) + (C2_R13 * VZ(idx));
	const s64 viewY = (s64)C2_TRY * 4096 + (C2_R21 * VX(idx)) + (C2_R22 * VY(idx)) + (C2_R23 * VZ(idx));
	const s64 viewZ = (s64)C2_TRZ * 4096 + (C2_R31 * VX(idx)) + (C2_R32 * VY(idx)) + (C2_R33 * VZ(idx));
	C2_MAC1 = A1(/*int44*/ viewX);
	C2_MAC2 = A2(/*int44*/ viewY);
	C2_MAC3 = A3(/*int44*/ viewZ);
	C2_IR1 = Lm_B1(C2_MAC1, lm);
	C2_IR2 = Lm_B2(C2_MAC2, lm);
	C2_IR3 = Lm_B3_sf(m_mac3, m_sf, lm);
	C2_SZ0 = C2_SZ1;
	C2_SZ1 = C2_SZ2;
	C2_SZ2 = C2_SZ3;
	C2_SZ3 = Lm_D(m_mac3, 1);
	int h_over_sz3 = Lm_E(gte_divide(C2_H, C2_SZ3));
	C2_SXY0 = C2_SXY1;
	C2_SXY1 = C2_SXY2;
	C2_SX2 = Lm_G1(F((s64)C2_OFX + ((((s64)C2_IR1 * h_over_sz3) * g_nativeGteWideX) >> 16)) >> 16);
	C2_SY2 = Lm_G2(F((s64)C2_OFY + ((s64)C2_IR2 * h_over_sz3)) >> 16);
	if (g_nativeGtePrecise)
	{
		s64 exactX, exactY, exactZ;
		if (NativeGte_PreciseView(idx, &exactX, &exactY, &exactZ))
		{
			NativeGte_PreciseKeep(exactX, exactY, exactZ);
		}
		else
		{
			NativeGte_PreciseKeep(viewX, viewY, viewZ);
		}
	}

	return h_over_sz3;
}

int GTE_operator(int op)
{
	int v;
	int cv;
	int mx;
	int h_over_sz3 = 0;

	int lm = GTE_LM(gteop(op));
	m_sf = GTE_SF(gteop(op));

	C2_FLAG = 0;

	switch (GTE_FUNCT(gteop(op)))
	{
	case 0x00:
	case 0x01:
		h_over_sz3 = GTE_RotTransPers(0, lm);

		C2_MAC0 = (int)(F((s64)C2_DQB + ((s64)C2_DQA * h_over_sz3)));
		C2_IR0 = Lm_H(m_mac0, 1);

		return 1;

	case 0x06:
		C2_MAC0 = (int)(F((s64)(C2_SX0 * C2_SY1) + (C2_SX1 * C2_SY2) + (C2_SX2 * C2_SY0) - (C2_SX0 * C2_SY2) - (C2_SX1 * C2_SY0) - (C2_SX2 * C2_SY1)));
		C2_FLAG = 0;
		// A polygon thinner than a pixel rounds to no area at all and the game drops it (the road far ahead,
		// one row of the screen deep). Drawn where the 3D puts it, it covers part of a pixel: without it a
		// crack shows there. Its side then comes from the points as the 3D put them. So does a thin polygon's
		// whose rounding turned it over (Slide Coliseum's far road, beard 2026-12-02: specks of sky where the
		// game dropped a sliver as facing away). Only a polygon small or thin enough for rounding to change its
		// side is looked at (its area under a few pixels per pixel of outline).
		if (g_nativeGtePrecise)
		{
			const s32 mac0 = C2_MAC0;
			const s32 outline = abs((s16)C2_SX1 - (s16)C2_SX0) + abs((s16)C2_SY1 - (s16)C2_SY0) + abs((s16)C2_SX2 - (s16)C2_SX1) +
			                    abs((s16)C2_SY2 - (s16)C2_SY1) + abs((s16)C2_SX0 - (s16)C2_SX2) + abs((s16)C2_SY0 - (s16)C2_SY2);
			if (abs(mac0) <= 8 * outline)
			{
				const s16 sx[3] = {(s16)C2_SX0, (s16)C2_SX1, (s16)C2_SX2};
				const s16 sy[3] = {(s16)C2_SY0, (s16)C2_SY1, (s16)C2_SY2};
				float x[3], y[3], z[3];
				if (NativeGte_PreciseCorners(3, sx, sy, x, y, z) == 7)
				{
					const float area = (x[0] * y[1]) + (x[1] * y[2]) + (x[2] * y[0]) - (x[0] * y[2]) - (x[1] * y[0]) - (x[2] * y[1]);
					const s32 side = (area > 0.0f) ? 1 : (area < 0.0f) ? -1 : 0;
					if ((side != 0) && ((mac0 == 0) || ((mac0 > 0) != (side > 0))))
					{
						C2_MAC0 = side;
					}
				}
			}
		}
		return 1;

	case 0x0c:

		C2_MAC1 = A1((s64)(C2_R22 * C2_IR3) - (C2_R33 * C2_IR2));
		C2_MAC2 = A2((s64)(C2_R33 * C2_IR1) - (C2_R11 * C2_IR3));
		C2_MAC3 = A3((s64)(C2_R11 * C2_IR2) - (C2_R22 * C2_IR1));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		return 1;

	case 0x10:

		C2_MAC1 = A1((C2_R << 16) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - (C2_R << 16)), 0)));
		C2_MAC2 = A2((C2_G << 16) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - (C2_G << 16)), 0)));
		C2_MAC3 = A3((C2_B << 16) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - (C2_B << 16)), 0)));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x11:

		C2_MAC1 = A1((C2_IR1 << 12) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - (C2_IR1 << 12)), 0)));
		C2_MAC2 = A2((C2_IR2 << 12) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - (C2_IR2 << 12)), 0)));
		C2_MAC3 = A3((C2_IR3 << 12) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - (C2_IR3 << 12)), 0)));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x12:

		mx = GTE_MX(gteop(op));
		v = GTE_V(gteop(op));
		cv = GTE_CV(gteop(op));

		switch (cv)
		{
		case 2:
			C2_MAC1 = A1((s64)(MX12(mx) * VY(v)) + (MX13(mx) * VZ(v)));
			C2_MAC2 = A2((s64)(MX22(mx) * VY(v)) + (MX23(mx) * VZ(v)));
			C2_MAC3 = A3((s64)(MX32(mx) * VY(v)) + (MX33(mx) * VZ(v)));
			Lm_B1(A1(((s64)CV1(cv) * 4096) + (MX11(mx) * VX(v))), 0);
			Lm_B2(A2(((s64)CV2(cv) * 4096) + (MX21(mx) * VX(v))), 0);
			Lm_B3(A3(((s64)CV3(cv) * 4096) + (MX31(mx) * VX(v))), 0);
			break;

		default:
		{
			const s64 sumX = (s64)((s64)CV1(cv) * 4096) + (MX11(mx) * VX(v)) + (MX12(mx) * VY(v)) + (MX13(mx) * VZ(v));
			const s64 sumY = (s64)((s64)CV2(cv) * 4096) + (MX21(mx) * VX(v)) + (MX22(mx) * VY(v)) + (MX23(mx) * VZ(v));
			const s64 sumZ = (s64)((s64)CV3(cv) * 4096) + (MX31(mx) * VX(v)) + (MX32(mx) * VY(v)) + (MX33(mx) * VZ(v));
			C2_MAC1 = A1(/*int44*/ sumX);
			C2_MAC2 = A2(/*int44*/ sumY);
			C2_MAC3 = A3(/*int44*/ sumZ);
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			if (g_nativeGtePrecise && m_sf)
			{
				NativeGte_ViewRemember(sumX, sumY, sumZ);
			}
			return 1;
		}
		}

		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		return 1;

	case 0x13:

		C2_MAC1 = A1((s64)(C2_L11 * C2_VX0) + (C2_L12 * C2_VY0) + (C2_L13 * C2_VZ0));
		C2_MAC2 = A2((s64)(C2_L21 * C2_VX0) + (C2_L22 * C2_VY0) + (C2_L23 * C2_VZ0));
		C2_MAC3 = A3((s64)(C2_L31 * C2_VX0) + (C2_L32 * C2_VY0) + (C2_L33 * C2_VZ0));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
		C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
		C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1(((C2_R << 4) * C2_IR1) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - ((C2_R << 4) * C2_IR1)), 0)));
		C2_MAC2 = A2(((C2_G << 4) * C2_IR2) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - ((C2_G << 4) * C2_IR2)), 0)));
		C2_MAC3 = A3(((C2_B << 4) * C2_IR3) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - ((C2_B << 4) * C2_IR3)), 0)));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x14:

		C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
		C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
		C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1(((C2_R << 4) * C2_IR1) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - ((C2_R << 4) * C2_IR1)), 0)));
		C2_MAC2 = A2(((C2_G << 4) * C2_IR2) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - ((C2_G << 4) * C2_IR2)), 0)));
		C2_MAC3 = A3(((C2_B << 4) * C2_IR3) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - ((C2_B << 4) * C2_IR3)), 0)));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x16:

		for (v = 0; v < 3; v++)
		{
			C2_MAC1 = A1((s64)(C2_L11 * VX(v)) + (C2_L12 * VY(v)) + (C2_L13 * VZ(v)));
			C2_MAC2 = A2((s64)(C2_L21 * VX(v)) + (C2_L22 * VY(v)) + (C2_L23 * VZ(v)));
			C2_MAC3 = A3((s64)(C2_L31 * VX(v)) + (C2_L32 * VY(v)) + (C2_L33 * VZ(v)));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
			C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
			C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_MAC1 = A1(((C2_R << 4) * C2_IR1) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - ((C2_R << 4) * C2_IR1)), 0)));
			C2_MAC2 = A2(((C2_G << 4) * C2_IR2) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - ((C2_G << 4) * C2_IR2)), 0)));
			C2_MAC3 = A3(((C2_B << 4) * C2_IR3) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - ((C2_B << 4) * C2_IR3)), 0)));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_RGB0 = C2_RGB1;
			C2_RGB1 = C2_RGB2;
			C2_CD2 = C2_CODE;
			C2_R2 = Lm_C1(C2_MAC1 >> 4);
			C2_G2 = Lm_C2(C2_MAC2 >> 4);
			C2_B2 = Lm_C3(C2_MAC3 >> 4);
		}
		return 1;

	case 0x1b:

		C2_MAC1 = A1((s64)(C2_L11 * C2_VX0) + (C2_L12 * C2_VY0) + (C2_L13 * C2_VZ0));
		C2_MAC2 = A2((s64)(C2_L21 * C2_VX0) + (C2_L22 * C2_VY0) + (C2_L23 * C2_VZ0));
		C2_MAC3 = A3((s64)(C2_L31 * C2_VX0) + (C2_L32 * C2_VY0) + (C2_L33 * C2_VZ0));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
		C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
		C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1((C2_R << 4) * C2_IR1);
		C2_MAC2 = A2((C2_G << 4) * C2_IR2);
		C2_MAC3 = A3((C2_B << 4) * C2_IR3);
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x1c:

		C2_MAC1 = A1(/*int44*/ (s64)(((s64)C2_RBK) << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
		C2_MAC2 = A2(/*int44*/ (s64)(((s64)C2_GBK) << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
		C2_MAC3 = A3(/*int44*/ (s64)(((s64)C2_BBK) << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1((C2_R << 4) * C2_IR1);
		C2_MAC2 = A2((C2_G << 4) * C2_IR2);
		C2_MAC3 = A3((C2_B << 4) * C2_IR3);
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x1e:

		C2_MAC1 = A1((s64)(C2_L11 * C2_VX0) + (C2_L12 * C2_VY0) + (C2_L13 * C2_VZ0));
		C2_MAC2 = A2((s64)(C2_L21 * C2_VX0) + (C2_L22 * C2_VY0) + (C2_L23 * C2_VZ0));
		C2_MAC3 = A3((s64)(C2_L31 * C2_VX0) + (C2_L32 * C2_VY0) + (C2_L33 * C2_VZ0));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
		C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
		C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x20:

		for (v = 0; v < 3; v++)
		{
			C2_MAC1 = A1((s64)(C2_L11 * VX(v)) + (C2_L12 * VY(v)) + (C2_L13 * VZ(v)));
			C2_MAC2 = A2((s64)(C2_L21 * VX(v)) + (C2_L22 * VY(v)) + (C2_L23 * VZ(v)));
			C2_MAC3 = A3((s64)(C2_L31 * VX(v)) + (C2_L32 * VY(v)) + (C2_L33 * VZ(v)));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
			C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
			C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_RGB0 = C2_RGB1;
			C2_RGB1 = C2_RGB2;
			C2_CD2 = C2_CODE;
			C2_R2 = Lm_C1(C2_MAC1 >> 4);
			C2_G2 = Lm_C2(C2_MAC2 >> 4);
			C2_B2 = Lm_C3(C2_MAC3 >> 4);
		}
		return 1;

	case 0x28:

		C2_MAC1 = A1(C2_IR1 * C2_IR1);
		C2_MAC2 = A2(C2_IR2 * C2_IR2);
		C2_MAC3 = A3(C2_IR3 * C2_IR3);
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		return 1;

	case 0x29:

		C2_MAC1 = A1(((C2_R << 4) * C2_IR1) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - ((C2_R << 4) * C2_IR1)), 0)));
		C2_MAC2 = A2(((C2_G << 4) * C2_IR2) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - ((C2_G << 4) * C2_IR2)), 0)));
		C2_MAC3 = A3(((C2_B << 4) * C2_IR3) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - ((C2_B << 4) * C2_IR3)), 0)));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x2a:

		for (v = 0; v < 3; v++)
		{
			C2_MAC1 = A1((C2_R0 << 16) + (C2_IR0 * Lm_B1(A1(((s64)C2_RFC << 12) - (C2_R0 << 16)), 0)));
			C2_MAC2 = A2((C2_G0 << 16) + (C2_IR0 * Lm_B2(A2(((s64)C2_GFC << 12) - (C2_G0 << 16)), 0)));
			C2_MAC3 = A3((C2_B0 << 16) + (C2_IR0 * Lm_B3(A3(((s64)C2_BFC << 12) - (C2_B0 << 16)), 0)));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_RGB0 = C2_RGB1;
			C2_RGB1 = C2_RGB2;
			C2_CD2 = C2_CODE;
			C2_R2 = Lm_C1(C2_MAC1 >> 4);
			C2_G2 = Lm_C2(C2_MAC2 >> 4);
			C2_B2 = Lm_C3(C2_MAC3 >> 4);
		}
		return 1;

	case 0x2d:

		C2_MAC0 = (int)(F((s64)(C2_ZSF3 * C2_SZ1) + (C2_ZSF3 * C2_SZ2) + (C2_ZSF3 * C2_SZ3)));
		C2_OTZ = Lm_D(m_mac0, 1);
		return 1;

	case 0x2e:

		C2_MAC0 = (int)(F((s64)(C2_ZSF4 * C2_SZ0) + (C2_ZSF4 * C2_SZ1) + (C2_ZSF4 * C2_SZ2) + (C2_ZSF4 * C2_SZ3)));
		C2_OTZ = Lm_D(m_mac0, 1);
		return 1;

	case 0x30:

		for (v = 0; v < 3; v++)
		{
			h_over_sz3 = GTE_RotTransPers(v, lm);
		}

		C2_MAC0 = (int)(F((s64)C2_DQB + ((s64)C2_DQA * h_over_sz3)));
		C2_IR0 = Lm_H(m_mac0, 1);
		return 1;

	case 0x3d:

		C2_MAC1 = A1(C2_IR0 * C2_IR1);
		C2_MAC2 = A2(C2_IR0 * C2_IR2);
		C2_MAC3 = A3(C2_IR0 * C2_IR3);
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x3e:

		C2_MAC1 = A1(gte_shift(C2_MAC1, -m_sf) + (C2_IR0 * C2_IR1));
		C2_MAC2 = A2(gte_shift(C2_MAC2, -m_sf) + (C2_IR0 * C2_IR2));
		C2_MAC3 = A3(gte_shift(C2_MAC3, -m_sf) + (C2_IR0 * C2_IR3));
		C2_IR1 = Lm_B1(C2_MAC1, lm);
		C2_IR2 = Lm_B2(C2_MAC2, lm);
		C2_IR3 = Lm_B3(C2_MAC3, lm);
		C2_RGB0 = C2_RGB1;
		C2_RGB1 = C2_RGB2;
		C2_CD2 = C2_CODE;
		C2_R2 = Lm_C1(C2_MAC1 >> 4);
		C2_G2 = Lm_C2(C2_MAC2 >> 4);
		C2_B2 = Lm_C3(C2_MAC3 >> 4);
		return 1;

	case 0x3f:

		for (v = 0; v < 3; v++)
		{
			C2_MAC1 = A1((s64)(C2_L11 * VX(v)) + (C2_L12 * VY(v)) + (C2_L13 * VZ(v)));
			C2_MAC2 = A2((s64)(C2_L21 * VX(v)) + (C2_L22 * VY(v)) + (C2_L23 * VZ(v)));
			C2_MAC3 = A3((s64)(C2_L31 * VX(v)) + (C2_L32 * VY(v)) + (C2_L33 * VZ(v)));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_MAC1 = A1(/*int44*/ (s64)((s64)C2_RBK << 12) + (C2_LR1 * C2_IR1) + (C2_LR2 * C2_IR2) + (C2_LR3 * C2_IR3));
			C2_MAC2 = A2(/*int44*/ (s64)((s64)C2_GBK << 12) + (C2_LG1 * C2_IR1) + (C2_LG2 * C2_IR2) + (C2_LG3 * C2_IR3));
			C2_MAC3 = A3(/*int44*/ (s64)((s64)C2_BBK << 12) + (C2_LB1 * C2_IR1) + (C2_LB2 * C2_IR2) + (C2_LB3 * C2_IR3));
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_MAC1 = A1((C2_R << 4) * C2_IR1);
			C2_MAC2 = A2((C2_G << 4) * C2_IR2);
			C2_MAC3 = A3((C2_B << 4) * C2_IR3);
			C2_IR1 = Lm_B1(C2_MAC1, lm);
			C2_IR2 = Lm_B2(C2_MAC2, lm);
			C2_IR3 = Lm_B3(C2_MAC3, lm);
			C2_RGB0 = C2_RGB1;
			C2_RGB1 = C2_RGB2;
			C2_CD2 = C2_CODE;
			C2_R2 = Lm_C1(C2_MAC1 >> 4);
			C2_G2 = Lm_C2(C2_MAC2 >> 4);
			C2_B2 = Lm_C3(C2_MAC3 >> 4);
		}
		return 1;
	}

	return 0;
}
