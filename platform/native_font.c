// HD text (include/platform/native_font.h): the disc's own letters rebuilt smooth at NATIVE_FONT_K times their size,
// a guide font's curves taken where they match.

#include "platform/native_font.h"

#include "platform/native_config.h"
#include "platform/native_log.h"

#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define NATIVE_FONT_MKDIR(p) _mkdir(p)
#else
#define NATIVE_FONT_MKDIR(p) mkdir((p), 0755)
#endif

// stb_truetype (public domain / MIT, externals/stb), built here alone with its own warnings left as its author keeps them.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wcast-qual"
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wdouble-promotion"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../externals/stb/stb_truetype.h"
#undef STB_TRUETYPE_IMPLEMENTATION

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

// ---------------------------------------------------------------------------------------------------------------
// The guide font

static int s_nativeFontEnabled;
static unsigned char *s_nativeFontGuideBytes;
static stbtt_fontinfo s_nativeFontGuide;
static int s_nativeFontHasGuide;
static int s_nativeFontUseTraced; // font = crash-a-like: the built-in traced letters, picked by the player
// The last letter rebuilt from its own shape as an SVG: its vector outlines and its texels' colours.
// s_nativeFontLastGuided: it was drawn from a guide font instead.
static char s_nativeFontSvg[1 << 18];
static int s_nativeFontLastGuided;
#ifndef NATIVE_FONT_RIM
#define NATIVE_FONT_RIM 0.08f // the guide font's black rim, at most this share of the font's height (its icons')
#endif
#ifndef NATIVE_FONT_WIDEST
#define NATIVE_FONT_WIDEST 1.6f // how much wider than the guide font draws a letter it may be stretched
#endif
static float s_nativeFontKept = 1.0f; // the share of the fill's width the guide's glyph took (narrower to keep its shape)

int NativeFont_Enabled(void)
{
	return s_nativeFontEnabled;
}

int NativeFont_HasGuide(void)
{
	return s_nativeFontHasGuide;
}

static void NativeFont_DropGuide(void)
{
	free(s_nativeFontGuideBytes);
	s_nativeFontGuideBytes = NULL;
	s_nativeFontHasGuide = 0;
}

int NativeFont_LoadGuide(const unsigned char *ttf, size_t size, char *error, size_t errorBytes)
{
	int offset;

	NativeFont_DropGuide();
	if ((ttf == NULL) || (size < 12))
	{
		snprintf(error, errorBytes, "%s", "not a font file");
		return 0;
	}
	s_nativeFontGuideBytes = (unsigned char *)malloc(size);
	if (s_nativeFontGuideBytes == NULL)
	{
		snprintf(error, errorBytes, "%s", "out of memory");
		return 0;
	}
	memcpy(s_nativeFontGuideBytes, ttf, size);
	offset = stbtt_GetFontOffsetForIndex(s_nativeFontGuideBytes, 0);
	if ((offset < 0) || ((size_t)offset >= size) || !stbtt_InitFont(&s_nativeFontGuide, s_nativeFontGuideBytes, offset))
	{
		NativeFont_DropGuide();
		snprintf(error, errorBytes, "%s", "not a TrueType or OpenType font");
		return 0;
	}
	s_nativeFontHasGuide = 1;
	return 1;
}

// ---------------------------------------------------------------------------------------------------------------
// Rebuilding one icon

#define NATIVE_FONT_MAX_CLASSES 256 // every colour of an 8-bit icon keeps its own layer (cls is a byte)

static float NativeFont_Luma(const unsigned char *rgba)
{
	return 0.299f * (float)rgba[0] + 0.587f * (float)rgba[1] + 0.114f * (float)rgba[2];
}

// Each texel's layer: 0 transparent, 1.. one per colour (the PS1 icons have a palette of 16 or 256).
static int NativeFont_Classes(const unsigned char *src, int w, int h, unsigned char *cls, unsigned char colours[][4])
{
	int count = 1;
	memset(colours[0], 0, 4);
	for (int i = 0; i < w * h; i++)
	{
		const unsigned char *t = &src[i * 4];
		int k;
		if (t[3] == 0)
		{
			cls[i] = 0;
			continue;
		}
		for (k = 1; k < count; k++)
		{
			if ((colours[k][0] == t[0]) && (colours[k][1] == t[1]) && (colours[k][2] == t[2]))
			{
				break;
			}
		}
		if ((k == count) && (count < NATIVE_FONT_MAX_CLASSES))
		{
			memcpy(colours[count], t, 3);
			colours[count][3] = 255;
			count++;
		}
		else if (k == count)
		{
			// More colours than layers (not a palette icon): the nearest layer.
			int best = 1;
			int bestDistance = 1 << 30;
			for (k = 1; k < count; k++)
			{
				int dr = colours[k][0] - t[0], dg = colours[k][1] - t[1], db = colours[k][2] - t[2];
				int d = dr * dr + dg * dg + db * db;
				if (d < bestDistance)
				{
					bestDistance = d;
					best = k;
				}
			}
			k = best;
		}
		cls[i] = (unsigned char)k;
	}
	return count;
}

// ---------------------------------------------------------------------------------------------------------------
// A texel map as vector outlines: each edge between an on and an off texel, linked into loops (the on side on the
// left), their stair-steps cut into straight slopes, real corners kept sharp, then pulled onto Crash-a-Like's curves
// (the font traced from these letters) as far as they stay 1:1: every texel keeps the side the disc has it at the
// PS1's size; a cut or pull that would move one is undone.

#define NATIVE_FONT_VEC_MAX 8192 // points of one texel map's outlines

struct NativeFontVec
{
	float x[NATIVE_FONT_VEC_MAX], y[NATIVE_FONT_VEC_MAX]; // texels, from the map's top left
	int loopEnd[NATIVE_FONT_VEC_MAX / 4];                 // one past each loop's last point
	int loops, points;
};

// The loops of the on texels' edges, as their corners (the grid points where the edge turns). 0 when too many.
static int NativeFont_Loops(const unsigned char *m, int pw, int ph, struct NativeFontVec *v)
{
	// the unused edges leaving each grid point, bit d for direction d: 0 right, 1 down, 2 left, 3 up
	static const int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};
	const int gw = pw + 1, gh = ph + 1;
	unsigned char *out = (unsigned char *)calloc((size_t)gw * (size_t)gh, 1);
	if (out == NULL)
	{
		return 0;
	}
#define NATIVE_FONT_ON(x, y) (((x) >= 0) && ((y) >= 0) && ((x) < pw) && ((y) < ph) && m[(y) * pw + (x)])
	for (int y = 0; y < ph; y++)
	{
		for (int x = 0; x < pw; x++)
		{
			if (!m[y * pw + x])
			{
				continue;
			}
			if (!NATIVE_FONT_ON(x, y - 1))
			{
				out[y * gw + x + 1] |= 1 << 2; // top, going left
			}
			if (!NATIVE_FONT_ON(x, y + 1))
			{
				out[(y + 1) * gw + x] |= 1 << 0; // bottom, going right
			}
			if (!NATIVE_FONT_ON(x - 1, y))
			{
				out[y * gw + x] |= 1 << 1; // left, going down
			}
			if (!NATIVE_FONT_ON(x + 1, y))
			{
				out[(y + 1) * gw + x + 1] |= 1 << 3; // right, going up
			}
		}
	}
#undef NATIVE_FONT_ON
	v->loops = v->points = 0;
	// Each loop starts at its top left point, always a corner.
	for (int start = 0; start < gw * gh; start++)
	{
		while (out[start] != 0)
		{
			int px = start % gw, py = start / gw, d = 0;
			const int first = v->points;
			while (!(out[start] & (1 << d)))
			{
				d++;
			}
			v->x[v->points] = (float)px;
			v->y[v->points] = (float)py;
			v->points++;
			for (;;)
			{
				const int prev = d;
				int at;
				out[py * gw + px] &= (unsigned char)~(1 << d);
				px += dx[d];
				py += dy[d];
				at = out[py * gw + px];
				if ((px == start % gw) && (py == start / gw))
				{
					break;
				}
				// straight on, else the one way it goes; at a saddle, left (texels touching at a corner stay apart)
				d = (at & (1 << ((prev + 3) & 3))) ? ((prev + 3) & 3) : ((at & (1 << prev)) ? prev : ((prev + 1) & 3));
				if (!(at & (1 << d)))
				{
					break; // not a closed loop: cannot happen with whole texels
				}
				if (d != prev)
				{
					if (v->points >= NATIVE_FONT_VEC_MAX)
					{
						free(out);
						return 0;
					}
					v->x[v->points] = (float)px;
					v->y[v->points] = (float)py;
					v->points++;
				}
			}
			if ((v->points - first < 4) || (v->loops >= NATIVE_FONT_VEC_MAX / 4))
			{
				free(out);
				return 0;
			}
			v->loopEnd[v->loops++] = v->points;
		}
	}
	free(out);
	return 1;
}

// Even-odd for one loop of n points.
static int NativeFont_InsideLoop(const float *lx, const float *ly, int n, float x, float y)
{
	int inside = 0;
	for (int i = 0, j = n - 1; i < n; j = i++)
	{
		if (((ly[i] > y) != (ly[j] > y)) && (x < lx[j] + (lx[i] - lx[j]) * (y - ly[j]) / (ly[i] - ly[j])))
		{
			inside = !inside;
		}
	}
	return inside;
}

#define NATIVE_FONT_STRAIGHT 0.3f // texels a stair's cut point may sit off the straight line it is put onto

// The share of a corner's texel inside the triangle cut there, legs a and b texels along its two edges.
static float NativeFont_CutArea(float a, float b)
{
	float area = 0.0f;
	for (int i = 0; i < 32; i++)
	{
		const float x = ((float)i + 0.5f) / 32.0f;
		const float y = x < a ? b * (1.0f - x / a) : 0.0f;
		area += (y > 1.0f ? 1.0f : y) / 32.0f;
	}
	return area;
}

// One loop's corners (n of them) cut at its stairs into straight slopes, added to v. 0 when v is full. A cut takes
// (or fills) at most `cut` of its corner's own texel.
static int NativeFont_Smooth(const float *px, const float *py, int n, float cut, int straight, float round, struct NativeFontVec *v)
{
	static float ax[NATIVE_FONT_VEC_MAX], ay[NATIVE_FONT_VEC_MAX];
	static unsigned char sharp[NATIVE_FONT_VEC_MAX], keep[NATIVE_FONT_VEC_MAX];
	static int stack[NATIVE_FONT_VEC_MAX][2];
	static int turn[NATIVE_FONT_VEC_MAX];
	static float len[NATIVE_FONT_VEC_MAX];
	int m = 0;
	for (int i = 0; i < n; i++)
	{
		const int p = (i + n - 1) % n, q = (i + 1) % n;
		const float cross = (px[i] - px[p]) * (py[q] - py[i]) - (py[i] - py[p]) * (px[q] - px[i]);
		turn[i] = cross < 0.0f ? 1 : -1; // 1 convex (towards the on side), -1 concave
		len[i] = fabsf(px[q] - px[i]) + fabsf(py[q] - py[i]);
	}
	// A corner is a stair's step when the edge zig-zags through it: both corners next to it turn the other way, and
	// on at least one side the corner after that turns back again, along an edge of at most 2 texels (longer
	// treads are near-straight sides with a jog, like an R's stem, and stay square). It is cut
	// halfway along each zig-zag edge (half a texel into a straight side), so the edge runs through the middle of
	// every step. A real corner (an L, a plus sign's crook, a block's corner, a single jog) stays sharp.
	for (int i = 0; (i < n) && (m + 2 <= NATIVE_FONT_VEC_MAX); i++)
	{
		const int p = (i + n - 1) % n, q = (i + 1) % n, pp = (i + n - 2) % n, qq = (i + 2) % n;
		const int zigF = (turn[q] == -turn[i]) && (turn[qq] == turn[i]) && (len[i] <= 2.0f);
		const int zigB = (turn[p] == -turn[i]) && (turn[pp] == turn[i]) && (len[p] <= 2.0f);
		// only a pixel stair: one of the corner's two edges a single texel (wider steps, like an F's arms, are the
		// letter's own shape and stay square)
		const int pixelStep = fminf(len[p], len[i]) <= 1.0f;
		if (pixelStep && (zigF || zigB) && (turn[p] == -turn[i]) && (turn[q] == -turn[i]))
		{
			float back = zigB ? 0.5f * len[p] : 0.5f;
			float fwd = zigF ? 0.5f * len[i] : 0.5f;
			// a coarse stair (two texels a step) would lose half its corner texel and flip it: its slope is kept
			// shallower, so the stair is still smoothed, only less
			while (NativeFont_CutArea(back, fwd) > cut)
			{
				back *= 0.9f;
				fwd *= 0.9f;
			}
			ax[m] = px[i] - (px[i] - px[p]) / len[p] * back;
			ay[m] = py[i] - (py[i] - py[p]) / len[p] * back;
			sharp[m++] = 0;
			ax[m] = px[i] + (px[q] - px[i]) / len[i] * fwd;
			ay[m] = py[i] + (py[q] - py[i]) / len[i] * fwd;
			sharp[m++] = 0;
		}
		else
		{
			ax[m] = px[i];
			ay[m] = py[i];
			sharp[m++] = 1;
		}
	}
	// two cut points on one spot (the middle of an edge two steps share) are one
	{
		int k = 0;
		for (int i = 0; i < m; i++)
		{
			if ((k > 0) && (fabsf(ax[k - 1] - ax[i]) < 1e-4f) && (fabsf(ay[k - 1] - ay[i]) < 1e-4f))
			{
				sharp[k - 1] |= sharp[i];
				continue;
			}
			ax[k] = ax[i];
			ay[k] = ay[i];
			sharp[k++] = sharp[i];
		}
		if ((k > 1) && (fabsf(ax[k - 1] - ax[0]) < 1e-4f) && (fabsf(ay[k - 1] - ay[0]) < 1e-4f))
		{
			sharp[0] |= sharp[k - 1];
			k--;
		}
		m = k;
	}
	// A stair of uneven steps (1, 2, 1 texels) makes its cut points wobble about the line the stair draws: between
	// two sharp corners, the cut points within NATIVE_FONT_STRAIGHT of one straight line are dropped onto it
	// (Douglas-Peucker), so the slope runs straight. Sharp corners stay where they are.
	if (straight && (m > 3))
	{
		int first = -1, top = 0;
		for (int i = 0; i < m; i++)
		{
			keep[i] = sharp[i];
			first = (first < 0) && sharp[i] ? i : first;
		}
		if (first < 0)
		{
			// no sharp corner (an O): the first point and the one farthest from it anchor the loop
			float best = -1.0f;
			first = 0;
			for (int i = 1; i < m; i++)
			{
				const float d = (ax[i] - ax[0]) * (ax[i] - ax[0]) + (ay[i] - ay[0]) * (ay[i] - ay[0]);
				if (d > best)
				{
					best = d;
					keep[i] = 0;
					top = i;
				}
			}
			keep[0] = keep[top] = 1;
			top = 0;
		}
		// each span between kept points, as indices from irst round the loop
		for (int a = 0; a < m;)
		{
			int b = a + 1;
			while ((b < m) && !keep[(first + b) % m])
			{
				b++;
			}
			if (b - a > 1)
			{
				stack[top][0] = a;
				stack[top++][1] = b;
			}
			while (top > 0)
			{
				const int s0 = stack[--top][0], s1 = stack[top][1];
				const int i0 = (first + s0) % m, i1 = (first + s1) % m;
				const float dx = ax[i1] - ax[i0], dy = ay[i1] - ay[i0];
				const float l = sqrtf(dx * dx + dy * dy);
				float worst = -1.0f;
				int at = -1;
				for (int c = s0 + 1; c < s1; c++)
				{
					const int ic = (first + c) % m;
					const float d = l > 1e-6f ? fabsf((ax[ic] - ax[i0]) * dy - (ay[ic] - ay[i0]) * dx) / l
					                          : sqrtf((ax[ic] - ax[i0]) * (ax[ic] - ax[i0]) + (ay[ic] - ay[i0]) * (ay[ic] - ay[i0]));
					if (d > worst)
					{
						worst = d;
						at = c;
					}
				}
				if ((at >= 0) && (worst > NATIVE_FONT_STRAIGHT))
				{
					keep[(first + at) % m] = 1;
					if (at - s0 > 1)
					{
						stack[top][0] = s0;
						stack[top++][1] = at;
					}
					if (s1 - at > 1)
					{
						stack[top][0] = at;
						stack[top++][1] = s1;
					}
				}
			}
			a = b;
		}
		{
			int k = 0;
			for (int i = 0; i < m; i++)
			{
				if (keep[i])
				{
					ax[k] = ax[i];
					ay[k++] = ay[i];
				}
			}
			m = k;
		}
	}
	// Every bend, sharp corners too, softened by a small round (a quadratic curve reaching ound\ texels along
	// each side, at most half of it): the letter keeps its shape and straight sides, with the soft, slightly
	// rounded corners of Crash-a-Like's lettering instead of points.
	if (round > 0.0f)
	{
		const int segs = 4;
		if (v->points + m * (segs + 1) > NATIVE_FONT_VEC_MAX)
		{
			return 0;
		}
		for (int i = 0; i < m; i++)
		{
			const int p = (i + m - 1) % m, q = (i + 1) % m;
			const float lp = sqrtf((ax[i] - ax[p]) * (ax[i] - ax[p]) + (ay[i] - ay[p]) * (ay[i] - ay[p]));
			const float lq = sqrtf((ax[q] - ax[i]) * (ax[q] - ax[i]) + (ay[q] - ay[i]) * (ay[q] - ay[i]));
			const float r = fminf(round, 0.5f * fminf(lp, lq));
			const float x0 = ax[i] + (ax[p] - ax[i]) / fmaxf(lp, 1e-6f) * r, y0 = ay[i] + (ay[p] - ay[i]) / fmaxf(lp, 1e-6f) * r;
			const float x2 = ax[i] + (ax[q] - ax[i]) / fmaxf(lq, 1e-6f) * r, y2 = ay[i] + (ay[q] - ay[i]) / fmaxf(lq, 1e-6f) * r;
			for (int k = 0; k <= segs; k++)
			{
				const float t = (float)k / (float)segs, u = 1.0f - t;
				v->x[v->points] = u * u * x0 + 2.0f * u * t * ax[i] + t * t * x2;
				v->y[v->points++] = u * u * y0 + 2.0f * u * t * ay[i] + t * t * y2;
			}
		}
		v->loopEnd[v->loops++] = v->points;
		return v->loops <= NATIVE_FONT_VEC_MAX / 4;
	}
	if ((v->points + m > NATIVE_FONT_VEC_MAX) || (v->loops >= NATIVE_FONT_VEC_MAX / 4))
	{
		return 0;
	}
	memcpy(v->x + v->points, ax, sizeof(float) * (size_t)m);
	memcpy(v->y + v->points, ay, sizeof(float) * (size_t)m);
	v->points += m;
	v->loopEnd[v->loops++] = v->points;
	return 1;
}

// The texels round the disc's loop (rx, ry, n points) the loop v holds from point `from` on leaves off the disc's side:
// each must stay mostly on it, not only its centre, with a margin: 8x8 samples (one a pixel), at least 40 of 64 for
// an on texel, at most 24 for an off one, so drawn at K pixels a texel the letter still covers exactly the disc's
// texels. Their corners go to (bx, by), at most max of them; returns how many.
static int NativeFont_Misses(const float *rx, const float *ry, int n, const struct NativeFontVec *v, int from, int margin, int *bx, int *by, int max)
{
	static float xs[NATIVE_FONT_VEC_MAX];
	static unsigned char in[(NATIVE_FONT_MAX_ICON + 8) * (NATIVE_FONT_MAX_ICON + 8)];
	const float *lx = v->x + from, *ly = v->y + from;
	const int ln = v->points - from;
	float minX = rx[0], maxX = rx[0], minY = ry[0], maxY = ry[0];
	int x0, y0, tw, th, misses = 0;
	for (int i = 1; i < n; i++)
	{
		minX = fminf(minX, rx[i]);
		maxX = fmaxf(maxX, rx[i]);
		minY = fminf(minY, ry[i]);
		maxY = fmaxf(maxY, ry[i]);
	}
	x0 = (int)minX - 2;
	y0 = (int)minY - 2;
	tw = (int)maxX + 2 - x0;
	th = (int)maxY + 2 - y0;
	if ((tw <= 0) || (th <= 0) || (tw * th > (int)sizeof(in)))
	{
		return 0;
	}
	memset(in, 0, (size_t)(tw * th));
	// the loop's samples a row at a time: its crossings of the row, sorted, then each sample inside by their parity
	for (int r = 0; r < th * 8; r++)
	{
		const float y = (float)y0 + 0.0625f + 0.125f * (float)r;
		int c = 0;
		for (int i = 0, j = ln - 1; i < ln; j = i++)
		{
			if ((ly[i] > y) != (ly[j] > y))
			{
				const float x = lx[j] + (lx[i] - lx[j]) * (y - ly[j]) / (ly[i] - ly[j]);
				int k = c++;
				while ((k > 0) && (xs[k - 1] > x))
				{
					xs[k] = xs[k - 1];
					k--;
				}
				xs[k] = x;
			}
		}
		for (int q = 0, k = 0; q < tw * 8; q++)
		{
			const float x = (float)x0 + 0.0625f + 0.125f * (float)q;
			while ((k < c) && (xs[k] <= x))
			{
				k++;
			}
			in[(r / 8) * tw + q / 8] += (unsigned char)(k & 1);
		}
	}
	for (int y = 0; y < th; y++)
	{
		for (int x = 0; (x < tw) && (misses < max); x++)
		{
			const int on = NativeFont_InsideLoop(rx, ry, n, (float)(x0 + x) + 0.5f, (float)(y0 + y) + 0.5f);
			if (on ? (in[y * tw + x] < 32 + margin) : (in[y * tw + x] > 32 - margin))
			{
				bx[misses] = x0 + x;
				by[misses++] = y0 + y;
			}
		}
	}
	return misses;
}

static int NativeFont_OneToOne(const float *rx, const float *ry, int n, const struct NativeFontVec *v, int from)
{
	int x, y;
	return NativeFont_Misses(rx, ry, n, v, from, 8, &x, &y, 1) == 0;
}

// Clean font lines, the way a font is traced from a bitmap: one loop of the disc's texel edges (n corners) walked a
// grid point at a time, its straight runs found (every point within half a texel of one line, never all four
// directions), the fewest such lines that go round it, each line's ends moved (within half a texel) to where it meets
// the next, then every bend either kept a corner (it sticks out far: a block's corner) or turned into a smooth curve
// (stairs, small rounds); alphaMax sets how far a bend may stick out and still curve (0: all corners). Added to v.
// 0 when too many points.
#define NATIVE_FONT_TRACE_DIRS 96
#ifndef NATIVE_FONT_TRACE_MARGIN
#define NATIVE_FONT_TRACE_MARGIN 4 // of 64 samples: a traced loop keeps each texel clearly on the disc's side, not at a half
#endif
#ifndef NATIVE_FONT_CURVES
#define NATIVE_FONT_CURVES 1.0f // how far a bend may stick out (texels, scaled) and still be drawn as a curve
#endif
static int NativeFont_Trace(const float *px, const float *py, int n, float alphaMax, struct NativeFontVec *v)
{
	static int gx[NATIVE_FONT_VEC_MAX], gy[NATIVE_FONT_VEC_MAX], far[NATIVE_FONT_VEC_MAX];
	static int segs[NATIVE_FONT_VEC_MAX + 1], back[NATIVE_FONT_VEC_MAX + 1], corner[NATIVE_FONT_VEC_MAX];
	static float pen[NATIVE_FONT_VEC_MAX + 1], vx[NATIVE_FONT_VEC_MAX], vy[NATIVE_FONT_VEC_MAX];
	static float nx[NATIVE_FONT_TRACE_DIRS], ny[NATIVE_FONT_TRACE_DIRS], lo[NATIVE_FONT_TRACE_DIRS], hi[NATIVE_FONT_TRACE_DIRS];
	static int best[NATIVE_FONT_VEC_MAX];
	int len = 0, verts = 0, bestSegs = 1 << 30;
	float bestPen = 0.0f;
	// the grid points round the loop, a texel apart
	for (int i = 0; i < n; i++)
	{
		const int j = (i + 1) % n, x0 = (int)px[i], y0 = (int)py[i], x1 = (int)px[j], y1 = (int)py[j];
		const int steps = abs(x1 - x0) + abs(y1 - y0);
		for (int k = 0; k < steps; k++)
		{
			if (len >= NATIVE_FONT_VEC_MAX / 2)
			{
				return 0;
			}
			gx[len] = x0 + (x1 > x0 ? k : (x1 < x0 ? -k : 0));
			gy[len++] = y0 + (y1 > y0 ? k : (y1 < y0 ? -k : 0));
		}
	}
	if (len < 4)
	{
		return 0;
	}
	for (int d = 0; d < NATIVE_FONT_TRACE_DIRS; d++)
	{
		const float a = 3.14159265f * (float)d / (float)NATIVE_FONT_TRACE_DIRS;
		nx[d] = cosf(a);
		ny[d] = sinf(a);
	}
	// far[i]: how many steps on from point i the path stays straight
	for (int i = 0; i < len; i++)
	{
		int dirs = 0, t;
		for (int d = 0; d < NATIVE_FONT_TRACE_DIRS; d++)
		{
			lo[d] = hi[d] = nx[d] * (float)gx[i] + ny[d] * (float)gy[i];
		}
		for (t = 1; t < len; t++)
		{
			const int k = (i + t) % len, p = (i + t - 1) % len;
			int fits = 0;
			dirs |= gx[k] > gx[p] ? 1 : (gx[k] < gx[p] ? 2 : (gy[k] > gy[p] ? 4 : 8));
			if (dirs == 15)
			{
				break;
			}
			for (int d = 0; d < NATIVE_FONT_TRACE_DIRS; d++)
			{
				const float s = nx[d] * (float)gx[k] + ny[d] * (float)gy[k];
				lo[d] = fminf(lo[d], s);
				hi[d] = fmaxf(hi[d], s);
				// within half a texel of a line, measured square-wise (any point of the texel-wide square round it)
				fits |= hi[d] - lo[d] <= fabsf(nx[d]) + fabsf(ny[d]) + 1e-4f;
			}
			if (!fits)
			{
				break;
			}
		}
		far[i] = t - 1;
	}
	// The fewest lines round the loop (then the ones that hug it closest): a line may join points a and b when the
	// path from the point before a to the point after b is straight. Tried from each corner of the loop.
	for (int s = 0; s < len; s++)
	{
		const int ps = (s + len - 1) % len, ns = (s + 1) % len;
		if (((gx[ps] == gx[s]) == (gx[ns] == gx[s])) && (s != 0))
		{
			continue; // not a corner
		}
		for (int i = 0; i <= len; i++)
		{
			segs[i] = 1 << 30;
		}
		segs[0] = 0;
		pen[0] = 0.0f;
		for (int a = 0; a < len; a++)
		{
			const int ia = (s + a) % len;
			const int reach = far[(ia + len - 1) % len] - 2;
			if (segs[a] >= bestSegs)
			{
				continue;
			}
			for (int b = a + 1; (b <= len) && ((b - a <= reach) || (b == a + 1)) && (b - a <= len - 3); b++)
			{
				const int ib = (s + b) % len;
				const float dx = (float)(gx[ib] - gx[ia]), dy = (float)(gy[ib] - gy[ia]), l = sqrtf(dx * dx + dy * dy);
				float e = 0.0f;
				for (int k = a + 1; k < b; k++)
				{
					const int ik = (s + k) % len;
					const float c = ((float)(gx[ik] - gx[ia]) * dy - (float)(gy[ik] - gy[ia]) * dx) / l;
					e += c * c;
				}
				if ((segs[a] + 1 < segs[b]) || ((segs[a] + 1 == segs[b]) && (pen[a] + e < pen[b])))
				{
					segs[b] = segs[a] + 1;
					pen[b] = pen[a] + e;
					back[b] = a;
				}
			}
		}
		if ((segs[len] < bestSegs) || ((segs[len] == bestSegs) && (pen[len] < bestPen)))
		{
			bestSegs = segs[len];
			bestPen = pen[len];
			verts = 0;
			for (int b = len; b > 0; b = back[b])
			{
				best[verts++] = (s + back[b]) % len;
			}
		}
	}
	if ((verts < 3) || (verts > NATIVE_FONT_VEC_MAX / 16))
	{
		return 0;
	}
	for (int j = 0; j < verts / 2; j++)
	{
		const int t = best[j];
		best[j] = best[verts - 1 - j];
		best[verts - 1 - j] = t;
	}
	// each vertex where the lines fitted to its two sides' points meet, kept
	// within half a texel of its grid point (closest to both lines where they miss it)
	for (int j = 0; j < verts; j++)
	{
		const int at = best[j];
		float q[3] = {1e-3f, 0.0f, 1e-3f}, r[2] = {1e-3f * (float)gx[at], 1e-3f * (float)gy[at]};
		for (int side = 0; side < 2; side++)
		{
			const int from = side ? at : best[(j + verts - 1) % verts], to = side ? best[(j + 1) % verts] : at;
			const int cnt = (to - from + len) % len + 1;
			float mx = 0.0f, my = 0.0f, sxx = 0.0f, sxy = 0.0f, syy = 0.0f, ax, ay, l, c;
			for (int k = 0; k < cnt; k++)
			{
				mx += (float)gx[(from + k) % len];
				my += (float)gy[(from + k) % len];
			}
			mx /= (float)cnt;
			my /= (float)cnt;
			for (int k = 0; k < cnt; k++)
			{
				const float x = (float)gx[(from + k) % len] - mx, y = (float)gy[(from + k) % len] - my;
				sxx += x * x;
				sxy += x * y;
				syy += y * y;
			}
			// the line's direction: the points' main axis; its normal (ax, ay), offset c
			{
				const float th = 0.5f * atan2f(2.0f * sxy, sxx - syy);
				ax = -sinf(th);
				ay = cosf(th);
				l = sqrtf(ax * ax + ay * ay);
				ax /= l;
				ay /= l;
				c = ax * mx + ay * my;
			}
			q[0] += ax * ax;
			q[1] += ax * ay;
			q[2] += ay * ay;
			r[0] += ax * c;
			r[1] += ay * c;
		}
		{
			// minimise x'Qx - 2r'x over the square: inside, else along its four sides
			const float x0 = (float)gx[at] - 0.5f, x1 = (float)gx[at] + 0.5f, y0 = (float)gy[at] - 0.5f, y1 = (float)gy[at] + 0.5f;
			const float det = q[0] * q[2] - q[1] * q[1];
			float bx = (q[2] * r[0] - q[1] * r[1]) / det, by = (q[0] * r[1] - q[1] * r[0]) / det;
			if ((bx < x0) || (bx > x1) || (by < y0) || (by > y1))
			{
				float bestE = 1e30f;
				for (int e = 0; e < 4; e++)
				{
					float x, y;
					if (e < 2)
					{
						x = e ? x1 : x0;
						y = fminf(y1, fmaxf(y0, (r[1] - q[1] * x) / q[2]));
					}
					else
					{
						y = (e & 1) ? y1 : y0;
						x = fminf(x1, fmaxf(x0, (r[0] - q[1] * y) / q[0]));
					}
					{
						const float en = q[0] * x * x + 2.0f * q[1] * x * y + q[2] * y * y - 2.0f * (r[0] * x + r[1] * y);
						if (en < bestE)
						{
							bestE = en;
							bx = x;
							by = y;
						}
					}
				}
			}
			vx[j] = bx;
			vy[j] = by;
		}
	}
	// each bend: a corner when it sticks out far from the line between its neighbours, else a curve from the middle of
	// one side to the middle of the next
	{
		const int pieces = 8;
		if ((v->points + verts * pieces > NATIVE_FONT_VEC_MAX) || (v->loops >= NATIVE_FONT_VEC_MAX / 4))
		{
			return 0;
		}
		for (int j = 0; j < verts; j++)
		{
			const int a = (j + verts - 1) % verts, c = (j + 1) % verts;
			const float dx = vx[c] - vx[a], dy = vy[c] - vy[a];
			const float norm1 = fabsf(dx) + fabsf(dy);
			const float dd = norm1 > 1e-6f ? fabsf((vx[j] - vx[a]) * dy - (vy[j] - vy[a]) * dx) / norm1 : 0.0f;
			float alpha = (dd > 1.0f ? 1.0f - 1.0f / dd : 0.0f) / 0.75f;
			const float m0x = 0.5f * (vx[a] + vx[j]), m0y = 0.5f * (vy[a] + vy[j]);
			corner[j] = alpha >= alphaMax;
			if (corner[j])
			{
				v->x[v->points] = m0x;
				v->y[v->points++] = m0y;
				v->x[v->points] = vx[j];
				v->y[v->points++] = vy[j];
			}
			else
			{
				const float m1x = 0.5f * (vx[c] + vx[j]), m1y = 0.5f * (vy[c] + vy[j]);
				float c0x, c0y, c1x, c1y;
				alpha = fminf(1.0f, fmaxf(0.55f, alpha));
				c0x = vx[a] + (0.5f + 0.5f * alpha) * (vx[j] - vx[a]);
				c0y = vy[a] + (0.5f + 0.5f * alpha) * (vy[j] - vy[a]);
				c1x = vx[c] + (0.5f + 0.5f * alpha) * (vx[j] - vx[c]);
				c1y = vy[c] + (0.5f + 0.5f * alpha) * (vy[j] - vy[c]);
				for (int k = 0; k < pieces; k++)
				{
					const float t = (float)k / (float)pieces, u = 1.0f - t;
					v->x[v->points] = u * u * u * m0x + 3.0f * u * u * t * c0x + 3.0f * u * t * t * c1x + t * t * t * m1x;
					v->y[v->points++] = u * u * u * m0y + 3.0f * u * u * t * c0y + 3.0f * u * t * t * c1y + t * t * t * m1y;
				}
			}
		}
		v->loopEnd[v->loops++] = v->points;
	}
	return 1;
}

// The texel map's outlines: each loop traced into clean font lines (NativeFont_Trace) when that keeps every texel on
// the disc's side by font_check's measure (most of it), the boldest curves first; else its stairs only cut into
// slopes, 1:1 (tries of the cuts below); else the disc's square loop. 0 when too many points.
static int NativeFont_Vectorize(const unsigned char *m, int pw, int ph, int tries, struct NativeFontVec *v)
{
	int missX, missY;
	static struct NativeFontVec raw;
	if (!NativeFont_Loops(m, pw, ph, &raw))
	{
		return 0;
	}
	v->loops = v->points = 0;
	for (int l = 0, s = 0; l < raw.loops; s = raw.loopEnd[l++])
	{
		const int n = raw.loopEnd[l] - s;
		const int points = v->points, loops = v->loops;
		int ok = 0;
		static const float alphas[] = {NATIVE_FONT_CURVES, 0.6f, 0.3f, 0.0f};
		for (int c = 0; (c < (int)(sizeof(alphas) / sizeof(alphas[0]))) && !ok; c++)
		{
			v->points = points;
			v->loops = loops;
			ok = NativeFont_Trace(raw.x + s, raw.y + s, n, alphas[c], v) &&
			     (NativeFont_Misses(raw.x + s, raw.y + s, n, v, points, NATIVE_FONT_TRACE_MARGIN, &missX, &missY, 1) == 0);
		}
		// the deepest cut that keeps the loop 1:1 (tries of cuts[]); less where a 1-texel gap or stroke is cut from both sides
		// (cut, straighten, round), softest first
		static const float cuts[][3] = {{0.3f, 1.0f, 0.6f}, {0.3f, 1.0f, 0.4f},  {0.3f, 1.0f, 0.25f}, {0.3f, 1.0f, 0.0f}, {0.3f, 0.0f, 0.25f},
		                                {0.3f, 0.0f, 0.0f}, {0.15f, 1.0f, 0.0f}, {0.15f, 0.0f, 0.0f}, {0.08f, 0.0f, 0.0f}};
		for (int c = 0; (c < tries) && !ok; c++)
		{
			v->points = points;
			v->loops = loops;
			ok = NativeFont_Smooth(raw.x + s, raw.y + s, n, cuts[c][0], (int)cuts[c][1], cuts[c][2], v) &&
			     NativeFont_OneToOne(raw.x + s, raw.y + s, n, v, points);
		}
		if (!ok)
		{
			v->points = points;
			v->loops = loops;
			if ((v->points + n > NATIVE_FONT_VEC_MAX) || (v->loops >= NATIVE_FONT_VEC_MAX / 4))
			{
				return 0;
			}
			memcpy(v->x + v->points, raw.x + s, sizeof(float) * (size_t)n);
			memcpy(v->y + v->points, raw.y + s, sizeof(float) * (size_t)n);
			v->points += n;
			v->loopEnd[v->loops++] = v->points;
		}
	}
	return 1;
}

// How much of each pixel the outlines cover, scale pixels a texel: 4 rows a pixel, exact across.
static void NativeFont_Cover(const struct NativeFontVec *v, int scale, int outW, int outH, float *cov)
{
	static float xs[NATIVE_FONT_VEC_MAX];
	memset(cov, 0, sizeof(float) * (size_t)outW * (size_t)outH);
	for (int sy = 0; sy < outH * 4; sy++)
	{
		const float y = ((float)sy + 0.5f) / (4.0f * (float)scale);
		int n = 0;
		for (int l = 0, s = 0; l < v->loops; s = v->loopEnd[l++])
		{
			for (int i = s, j = v->loopEnd[l] - 1; i < v->loopEnd[l]; j = i++)
			{
				if ((v->y[i] > y) != (v->y[j] > y))
				{
					float x = (v->x[j] + (v->x[i] - v->x[j]) * (y - v->y[j]) / (v->y[i] - v->y[j])) * (float)scale;
					int k = n++;
					while ((k > 0) && (xs[k - 1] > x))
					{
						xs[k] = xs[k - 1];
						k--;
					}
					xs[k] = x;
				}
			}
		}
		for (int k = 0; k + 1 < n; k += 2)
		{
			const float x0 = xs[k] < 0.0f ? 0.0f : xs[k], x1 = xs[k + 1] > (float)outW ? (float)outW : xs[k + 1];
			for (int px = (int)x0; ((float)px < x1) && (px < outW); px++)
			{
				const float lo = (float)px > x0 ? (float)px : x0, hi = (float)(px + 1) < x1 ? (float)(px + 1) : x1;
				cov[(sy / 4) * outW + px] += 0.25f * (hi - lo);
			}
		}
	}
}

static void NativeFont_Cat(char *buf, size_t size, const char *format, ...)
{
	const size_t at = strlen(buf);
	va_list args;
	if (at + 1 >= size)
	{
		return;
	}
	va_start(args, format);
	vsnprintf(buf + at, size - at, format, args);
	va_end(args);
}

// The outlines as SVG path data (texels), appended to buf.
static void NativeFont_SvgPath(const struct NativeFontVec *v, char *buf, size_t size)
{
	size_t at = strlen(buf);
	for (int l = 0, s = 0; l < v->loops; s = v->loopEnd[l++])
	{
		for (int i = s; (i < v->loopEnd[l]) && (at + 40 < size); i++)
		{
			at += (size_t)snprintf(buf + at, size - at, "%c%.3f %.3f", i == s ? 'M' : 'L', v->x[i], v->y[i]);
		}
		if (at + 2 < size)
		{
			buf[at++] = 'Z';
			buf[at] = '\0';
		}
	}
}

// Felzenszwalb and Huttenlocher's squared distance transform of one row or column (f: 0 on, a big number off).
static void NativeFont_Edt1(const double *f, int n, double *d, int *v, double *z)
{
	int k = 0;
	v[0] = 0;
	z[0] = -1e30;
	z[1] = 1e30;
	for (int q = 1; q < n; q++)
	{
		double s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (double)(2 * q - 2 * v[k]);
		while (s <= z[k])
		{
			k--;
			s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (double)(2 * q - 2 * v[k]);
		}
		k++;
		v[k] = q;
		z[k] = s;
		z[k + 1] = 1e30;
	}
	k = 0;
	for (int q = 0; q < n; q++)
	{
		while (z[k + 1] < (double)q)
		{
			k++;
		}
		d[q] = (double)(q - v[k]) * (q - v[k]) + f[v[k]];
	}
}

// out[i] = the distance in pixels from pixel i to the nearest pixel where on[i] is set.
static void NativeFont_Edt(const unsigned char *on, int w, int h, float *out)
{
	int n = w > h ? w : h;
	if ((w <= 0) || (h <= 0))
	{
		return;
	}
	double *f = (double *)malloc(sizeof(double) * (size_t)n);
	double *d = (double *)malloc(sizeof(double) * (size_t)n);
	double *z = (double *)malloc(sizeof(double) * (size_t)(n + 1));
	double *grid = (double *)malloc(sizeof(double) * (size_t)w * (size_t)h);
	int *v = (int *)malloc(sizeof(int) * (size_t)n);

	if ((f == NULL) || (d == NULL) || (z == NULL) || (v == NULL) || (grid == NULL))
	{
		for (int i = 0; i < w * h; i++)
		{
			out[i] = on[i] ? 0.0f : 1e6f;
		}
	}
	else
	{
		for (int i = 0; i < w * h; i++)
		{
			grid[i] = on[i] ? 0.0 : 1e20;
		}
		for (int x = 0; x < w; x++)
		{
			for (int y = 0; y < h; y++)
			{
				f[y] = grid[y * w + x];
			}
			NativeFont_Edt1(f, h, d, v, z);
			for (int y = 0; y < h; y++)
			{
				grid[y * w + x] = d[y];
			}
		}
		for (int y = 0; y < h; y++)
		{
			NativeFont_Edt1(&grid[y * w], w, d, v, z);
			for (int x = 0; x < w; x++)
			{
				out[y * w + x] = (float)sqrt(d[x]);
			}
		}
	}
	free(f);
	free(d);
	free(z);
	free(v);
	free(grid);
}

static int NativeFont_CompareFloat(const void *a, const void *b)
{
	float x = *(const float *)a;
	float y = *(const float *)b;
	return (x > y) - (x < y);
}

static unsigned char NativeFont_Byte(float value)
{
	if (value <= 0.0f)
	{
		return 0;
	}
	if (value >= 1.0f)
	{
		return 255;
	}
	return (unsigned char)(value * 255.0f + 0.5f);
}

// The guide's glyph for c, its ink fitted over the fill (fx0, fy0)-(fx1, fy1) in texels, as coverage (0..255) of the
// rebuilt pixels. 0 when the guide has no such glyph.
static int NativeFont_GuideCoverage(int c, float fx0, float fy0, float fx1, float fy1, int outW, int outH, unsigned char *coverage)
{
	int glyph, x0, y0, x1, y1, bw, bh, bx, by;
	float sx, sy;
	unsigned char *bitmap;

	glyph = stbtt_FindGlyphIndex(&s_nativeFontGuide, c);
	if ((glyph == 0) || stbtt_IsGlyphEmpty(&s_nativeFontGuide, glyph) || !stbtt_GetGlyphBox(&s_nativeFontGuide, glyph, &x0, &y0, &x1, &y1) ||
	    (x1 <= x0) || (y1 <= y0))
	{
		return 0;
	}
	sx = (fx1 - fx0) * (float)NATIVE_FONT_K / (float)(x1 - x0);
	sy = (fy1 - fy0) * (float)NATIVE_FONT_K / (float)(y1 - y0);
	// a wide, short disc box (the small font) stretches it at most NATIVE_FONT_WIDEST times as wide as the font draws
	// it, centred: wide like the disc's, not flattened
	s_nativeFontKept = sx > sy * NATIVE_FONT_WIDEST ? sy * NATIVE_FONT_WIDEST / sx : 1.0f;
	if (sx > sy * NATIVE_FONT_WIDEST)
	{
		sx = sy * NATIVE_FONT_WIDEST;
		fx0 += 0.5f * ((fx1 - fx0) - sx * (float)(x1 - x0) / (float)NATIVE_FONT_K);
	}
	bitmap = stbtt_GetGlyphBitmapSubpixel(&s_nativeFontGuide, sx, sy, 0.0f, 0.0f, glyph, &bw, &bh, &bx, &by);
	if (bitmap == NULL)
	{
		return 0;
	}
	memset(coverage, 0, (size_t)outW * (size_t)outH);
	{
		// The ink's top-left (x0 * sx, -y1 * sy from the origin) goes to the fill's, the rebuilt pixels starting
		// NATIVE_FONT_MARGIN texels before the icon.
		int left = (int)floorf(((fx0 + NATIVE_FONT_MARGIN) * (float)NATIVE_FONT_K) - (float)x0 * sx + 0.5f) + bx;
		int top = (int)floorf(((fy0 + NATIVE_FONT_MARGIN) * (float)NATIVE_FONT_K) + (float)y1 * sy + 0.5f) + by;
		for (int y = 0; y < bh; y++)
		{
			int oy = top + y;
			if ((oy < 0) || (oy >= outH))
			{
				continue;
			}
			for (int x = 0; x < bw; x++)
			{
				int ox = left + x;
				if ((ox >= 0) && (ox < outW))
				{
					coverage[oy * outW + ox] = bitmap[y * bw + x];
				}
			}
		}
	}
	stbtt_FreeBitmap(bitmap, NULL);
	return 1;
}

// The built-in guide: Crash-a-Like's letters traced into quadratic contours (tools/fonts/trace_guide.py).
struct NativeFontTraced
{
	short x0, y0, x1, y1;
	unsigned short firstPoint, firstContour, contours;
};
#include "native_font_traced.inc"

#define NATIVE_FONT_LINE_MAX 2048
static float s_nativeFontLine[NATIVE_FONT_LINE_MAX][2];
static unsigned short s_nativeFontLineEnd[64];

// The traced letter c fitted over the fill (fx0, fy0)-(fx1, fy1) in texels (y down), each contour flattened into a
// closed polyline: s_nativeFontLine, contour k ending at s_nativeFontLineEnd[k]. Returns the contours, 0 when there
// is no such letter.
static int NativeFont_TracedLine(int c, float fx0, float fy0, float fx1, float fy1)
{
	enum { STEPS = 8, MAX_LINE = NATIVE_FONT_LINE_MAX };
	float(*line)[2] = s_nativeFontLine;
	unsigned short *lineEnd = s_nativeFontLineEnd;
	const struct NativeFontTraced *t;
	int points = 0, contours = 0, p;
	float sx, sy;

	if ((c < NATIVE_FONT_FIRST) || (c > NATIVE_FONT_LAST))
	{
		return 0;
	}
	// The disc's '<' is a left arrow (Crash-a-Like's points right: mirrored) and its '>' a flat bar (Crash-a-Like's
	// is an arrow: the disc's own shape instead).
	if (c == '>')
	{
		return 0;
	}
	t = &s_nativeFontTraced[c - NATIVE_FONT_FIRST];
	if ((t->contours == 0) || (t->x1 <= t->x0) || (t->y1 <= t->y0))
	{
		return 0;
	}
	// Font units to texels of the icon.
	sx = (fx1 - fx0) / (float)(t->x1 - t->x0);
	sy = (fy1 - fy0) / (float)(t->y1 - t->y0);
	// a wide, short disc box (the small font) stretches it at most NATIVE_FONT_WIDEST times as wide as the font draws
	// it, centred: wide like the disc's, not flattened
	s_nativeFontKept = sx > sy * NATIVE_FONT_WIDEST ? sy * NATIVE_FONT_WIDEST / sx : 1.0f;
	if (sx > sy * NATIVE_FONT_WIDEST)
	{
		sx = sy * NATIVE_FONT_WIDEST;
		fx0 += 0.5f * ((fx1 - fx0) - sx * (float)(t->x1 - t->x0));
	}

	// Every contour flattened into a closed polyline in texels (quadratic curves, off-curve points' midpoints implied).
	p = t->firstPoint;
	for (int k = 0; (k < t->contours) && (contours < 64); k++)
	{
		int n = s_nativeFontTracedContours[t->firstContour + k];
		const short(*pt)[2] = &s_nativeFontTracedPoints[p];
		int start = 0;
		float lx, ly;
		p += n;
		// Start on an on-curve point (or the midpoint of the first two off-curve ones).
		while ((start < n) && !(pt[start][0] & 1))
		{
			start++;
		}
		if (start == n)
		{
			lx = ((float)(pt[0][0] >> 1) + (float)(pt[1 % n][0] >> 1)) * 0.5f;
			ly = ((float)pt[0][1] + (float)pt[1 % n][1]) * 0.5f;
		}
		else
		{
			lx = (float)(pt[start][0] >> 1);
			ly = (float)pt[start][1];
		}
		{
			const float startX = lx, startY = ly;
			float cx = 0.0f, cy = 0.0f;
			int haveControl = 0;
			for (int i = 1; i <= n; i++)
			{
				const short *q = pt[(start + i) % n];
				float qx = (float)(q[0] >> 1), qy = (float)q[1];
				float ex, ey;
				if (!(q[0] & 1))
				{
					if (!haveControl)
					{
						cx = qx;
						cy = qy;
						haveControl = 1;
						continue;
					}
					ex = (cx + qx) * 0.5f;
					ey = (cy + qy) * 0.5f;
				}
				else
				{
					ex = qx;
					ey = qy;
				}
				if (haveControl)
				{
					for (int s2 = 1; s2 <= STEPS && points < MAX_LINE; s2++)
					{
						float u = (float)s2 / STEPS, v = 1.0f - u;
						line[points][0] = v * v * lx + 2.0f * v * u * cx + u * u * ex;
						line[points][1] = v * v * ly + 2.0f * v * u * cy + u * u * ey;
						points++;
					}
				}
				else if (points < MAX_LINE)
				{
					line[points][0] = ex;
					line[points][1] = ey;
					points++;
				}
				lx = ex;
				ly = ey;
				haveControl = 0;
				if (!(q[0] & 1))
				{
					cx = qx;
					cy = qy;
					haveControl = 1;
				}
			}
			if (haveControl && (points < MAX_LINE))
			{
				// The last off-curve point closes back to the start (a contour of off-curve points only).
				float ex = startX, ey = startY;
				for (int s2 = 1; s2 <= STEPS && points < MAX_LINE; s2++)
				{
					float u = (float)s2 / STEPS, v = 1.0f - u;
					line[points][0] = v * v * lx + 2.0f * v * u * cx + u * u * ex;
					line[points][1] = v * v * ly + 2.0f * v * u * cy + u * u * ey;
					points++;
				}
			}
		}
		lineEnd[contours++] = (unsigned short)points;
	}
	// To texels: x from the box's left, y down from its top.
	for (int i = 0; i < points; i++)
	{
		line[i][0] = fx0 + ((c == '<') ? ((float)t->x1 - line[i][0]) : (line[i][0] - (float)t->x0)) * sx;
		line[i][1] = fy0 + ((float)t->y1 - line[i][1]) * sy;
	}
	return contours;
}

// The traced letter c's ink fitted over the fill (fx0, fy0)-(fx1, fy1) in texels, as coverage (0 or 255) of the
// rebuilt pixels. 0 when there is no such letter.
static int NativeFont_TracedCoverage(int c, float fx0, float fy0, float fx1, float fy1, int outW, int outH, unsigned char *coverage)
{
	const float(*line)[2] = s_nativeFontLine;
	const unsigned short *lineEnd = s_nativeFontLineEnd;
	const int contours = NativeFont_TracedLine(c, fx0, fy0, fx1, fy1);
	if (contours == 0)
	{
		return 0;
	}
	// a row at a time: the polylines' crossings of it, sorted, then each pixel's winding (nonzero rule, a ray to +x) as
	// the crossings right of it
	for (int y = 0; y < outH; y++)
	{
		static float xs[NATIVE_FONT_LINE_MAX];
		static signed char dir[NATIVE_FONT_LINE_MAX];
		const float py = ((float)y + 0.5f) / (float)NATIVE_FONT_K - (float)NATIVE_FONT_MARGIN;
		int n = 0, wind = 0;
		for (int k = 0, from = 0; k < contours; from = lineEnd[k++])
		{
			for (int i = from; i < lineEnd[k]; i++)
			{
				const int j = (i + 1 < lineEnd[k]) ? i + 1 : from;
				const float ay = line[i][1], by = line[j][1];
				if ((ay <= py) != (by <= py))
				{
					const float x = line[i][0] + (py - ay) * (line[j][0] - line[i][0]) / (by - ay);
					int at = n++;
					while ((at > 0) && (xs[at - 1] > x))
					{
						xs[at] = xs[at - 1];
						dir[at] = dir[at - 1];
						at--;
					}
					xs[at] = x;
					dir[at] = by > ay ? 1 : -1;
					wind += dir[at];
				}
			}
		}
		for (int x = 0, k = 0; x < outW; x++)
		{
			const float px = ((float)x + 0.5f) / (float)NATIVE_FONT_K - (float)NATIVE_FONT_MARGIN;
			while ((k < n) && (xs[k] <= px))
			{
				wind -= dir[k++];
			}
			coverage[y * outW + x] = wind != 0 ? 255 : 0;
		}
	}
	return 1;
}

// A guide's shape (coverage, 0 or 255 a rebuilt pixel) as a signed distance (pixels, below 0 inside), its stroke
// made as heavy as the disc letter's fill (fillArea texels): *weight the shift that did it (pixels). 0 when out of
// memory.
static int NativeFont_Field(const unsigned char *guide, int outW, int outH, int fillArea, float *distance, float *weight)
{
	const int n = outW * outH;
	unsigned char *on = (unsigned char *)calloc((size_t)n, 1);
	float *inside = (float *)malloc(sizeof(float) * (size_t)n);
	float *sorted = (float *)malloc(sizeof(float) * (size_t)n);
	if ((on == NULL) || (inside == NULL) || (sorted == NULL))
	{
		free(on);
		free(inside);
		free(sorted);
		return 0;
	}
	{
		const int want = fillArea * NATIVE_FONT_K * NATIVE_FONT_K;
		const float k = (float)NATIVE_FONT_K;
		for (int i = 0; i < n; i++)
		{
			on[i] = guide[i] >= 128;
		}
		NativeFont_Edt(on, outW, outH, distance);
		for (int i = 0; i < n; i++)
		{
			on[i] = !on[i];
		}
		NativeFont_Edt(on, outW, outH, inside);
		for (int i = 0; i < n; i++)
		{
			distance[i] = (inside[i] > 0.0f) ? 0.5f - inside[i] : distance[i] - 0.5f;
			sorted[i] = distance[i];
		}
		qsort(sorted, (size_t)n, sizeof(float), NativeFont_CompareFloat);
		*weight = sorted[want < n ? want : n - 1];
		*weight = *weight < -1.5f * k ? -1.5f * k : (*weight > 1.5f * k ? 1.5f * k : *weight);
		for (int i = 0; i < n; i++)
		{
			distance[i] -= *weight;
		}
	}
	free(on);
	free(inside);
	free(sorted);
	return 1;
}

// The colour at texel point (tx, ty) blended from the texels of one layer round it (bilinear), else from the nearest
// of that layer within two texels, else `fallback`: a checker kept, its squares soft.
static void NativeFont_Blend(const unsigned char *cls, const unsigned char *lay, int w, int h, const unsigned char (*colours)[4], int layer, float tx,
                             float ty, const unsigned char *fallback, unsigned char *out)
{
	const int x0 = (int)floorf(tx), y0 = (int)floorf(ty);
	float sum[3] = {0.0f, 0.0f, 0.0f}, weight = 0.0f;
	for (int dy = 0; dy < 2; dy++)
	{
		for (int dx = 0; dx < 2; dx++)
		{
			const int sx = x0 + dx, sy = y0 + dy;
			const float wgt = (dx ? tx - (float)x0 : 1.0f - (tx - (float)x0)) * (dy ? ty - (float)y0 : 1.0f - (ty - (float)y0));
			if ((sx < 0) || (sy < 0) || (sx >= w) || (sy >= h) || (cls[sy * w + sx] == 0) || (lay[sy * w + sx] != layer) || (wgt <= 0.0f))
			{
				continue;
			}
			for (int k = 0; k < 3; k++)
			{
				sum[k] += wgt * (float)colours[cls[sy * w + sx]][k];
			}
			weight += wgt;
		}
	}
	if (weight <= 0.0f)
	{
		// none of its layer in the 2x2 (a corner the smoothed edge grew): the nearest ones in the 4x4 round it
		for (int sy = y0 - 1; sy <= y0 + 2; sy++)
		{
			for (int sx = x0 - 1; sx <= x0 + 2; sx++)
			{
				const float ddx = (float)sx - tx, ddy = (float)sy - ty;
				const float wgt = 1.0f / (0.01f + (ddx * ddx + ddy * ddy) * (ddx * ddx + ddy * ddy));
				if ((sx < 0) || (sy < 0) || (sx >= w) || (sy >= h) || (cls[sy * w + sx] == 0) || (lay[sy * w + sx] != layer))
				{
					continue;
				}
				for (int k = 0; k < 3; k++)
				{
					sum[k] += wgt * (float)colours[cls[sy * w + sx]][k];
				}
				weight += wgt;
			}
		}
	}
	for (int k = 0; k < 3; k++)
	{
		out[k] = (weight > 0.0f) ? (unsigned char)(sum[k] / weight + 0.5f) : fallback[k];
	}
}

int NativeFont_Rebuild(const unsigned char *src, int w, int h, int guideChar, unsigned char *dst)
{
	unsigned char cls[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON];
	unsigned char colours[NATIVE_FONT_MAX_CLASSES][4];
	unsigned char isFill[NATIVE_FONT_MAX_CLASSES];
	int faceClass = 0, rimClass = 0;
	const int outW = NATIVE_FONT_REBUILT_W(w);
	const int outH = NATIVE_FONT_REBUILT_W(h);
	int count;
	int outlineCount = 0;
	float maxLuma = 0.0f;
	unsigned char *guide = NULL;
	float *distance = NULL;
	float thickness = 0.0f, weight = 0.0f;
	int guided = 0;
	int minX = w, minY = h, maxX = -1, maxY = -1, fillArea = 0;

	if ((w <= 0) || (h <= 0) || (w > NATIVE_FONT_MAX_ICON) || (h > NATIVE_FONT_MAX_ICON))
	{
		return 0;
	}
	count = NativeFont_Classes(src, w, h, cls, colours);

	// The fill: the bright layers (a letter's face, the dark end of its gradient too); the rest of the opaque ones are
	// its outline.
	for (int c = 1; c < count; c++)
	{
		float l = NativeFont_Luma(colours[c]);
		maxLuma = l > maxLuma ? l : maxLuma;
	}
	for (int c = 0; c < count; c++)
	{
		isFill[c] = (c > 0) && (NativeFont_Luma(colours[c]) >= maxLuma * 0.35f) && (maxLuma > 0.0f);
	}

	// The disc letter's fill box, area and outline thickness, for a guide font fitted over it.
	if ((guideChar >= NATIVE_FONT_FIRST) && (guideChar <= NATIVE_FONT_LAST))
	{
		int boundary = 0, outlineArea = 0;
		for (int y = 0; y < h; y++)
		{
			for (int x = 0; x < w; x++)
			{
				int c = cls[y * w + x];
				if (isFill[c])
				{
					fillArea++;
					minX = x < minX ? x : minX;
					minY = y < minY ? y : minY;
					maxX = x > maxX ? x : maxX;
					maxY = y > maxY ? y : maxY;
					// the fill's edges, for the outline's thickness
					boundary += (x == 0) || !isFill[cls[y * w + x - 1]];
					boundary += (x == w - 1) || !isFill[cls[y * w + x + 1]];
					boundary += (y == 0) || !isFill[cls[(y - 1) * w + x]];
					boundary += (y == h - 1) || !isFill[cls[(y + 1) * w + x]];
				}
				else if (c != 0)
				{
					outlineArea++;
				}
			}
		}
		// An outline around the whole fill: its area over the fill's perimeter, kept to what the PS1's letters could use.
		thickness = (boundary > 0) ? (float)outlineArea / (float)boundary : 0.0f;
		thickness = thickness < 0.0f ? 0.0f : (thickness > 3.0f ? 3.0f : thickness);
		// at most NATIVE_FONT_RIM of the font's height (the icon's, so a '-' or '.' gets its letters' rim): the disc's
		// one-texel rim round a small font's five-texel letter is as fat as its strokes
		thickness = fminf(thickness, NATIVE_FONT_RIM * (float)h);
		guide = (fillArea > 0) ? (unsigned char *)malloc((size_t)outW * (size_t)outH) : NULL;
		distance = (guide != NULL) ? (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH) : NULL;
	}
	// The player's own guide font where it has the letter, else the built-in traced one if they picked it: every letter
	// takes its curves (the player picked it to replace the disc's).
	if ((distance != NULL) &&
	    ((s_nativeFontHasGuide && NativeFont_GuideCoverage(guideChar, (float)minX, (float)minY, (float)(maxX + 1), (float)(maxY + 1), outW, outH, guide)) ||
	     (s_nativeFontUseTraced && NativeFont_TracedCoverage(guideChar, (float)minX, (float)minY, (float)(maxX + 1), (float)(maxY + 1), outW, outH, guide))))
	{
		// as heavy as the disc's fill, for the width the glyph kept
		guided = NativeFont_Field(guide, outW, outH, (int)((float)fillArea * s_nativeFontKept + 0.5f), distance, &weight);
	}
	if (!guided)
	{
		free(distance);
		distance = NULL;
	}

	{
		// The face and rim colours: the commonest fill and outline layers (the game tints them with its gradient).
		int area[NATIVE_FONT_MAX_CLASSES] = {0};
		for (int i = 0; i < w * h; i++)
		{
			area[cls[i]]++;
		}
		for (int c = 1; c < count; c++)
		{
			outlineCount += !isFill[c];
			if (isFill[c] && ((faceClass == 0) || (area[c] > area[faceClass])))
			{
				faceClass = c;
			}
			if (!isFill[c] && ((rimClass == 0) || (area[c] > area[rimClass])))
			{
				rimClass = c;
			}
		}
		faceClass = faceClass != 0 ? faceClass : rimClass;
		rimClass = rimClass != 0 ? rimClass : faceClass;
	}

	s_nativeFontLastGuided = guided;
	// Each texel's layer: 0 none, 1 outline (the near-black texels), 2 face (the disc's mid-dark shading inside a
	// letter too).
	unsigned char lay[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON];
	for (int i = 0; i < w * h; i++)
	{
		const int c = cls[i];
		lay[i] = (c == 0) ? 0 : (((guideChar == NATIVE_FONT_ASSET) || isFill[c] || (NativeFont_Luma(colours[c]) >= maxLuma * 0.15f)) ? 2 : 1);
	}
	if (!guided)
	{
		// The letter's own shape: its layers (and the margin) as vector outlines, drawn at K pixels a texel.
		const int pw = w + 2 * NATIVE_FONT_MARGIN, ph = h + 2 * NATIVE_FONT_MARGIN;
		unsigned char *a = (unsigned char *)calloc((size_t)outW * (size_t)outH, 1);
		unsigned char *b = (unsigned char *)calloc((size_t)outW * (size_t)outH, 1);
		float *soft = (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH);
		if ((a == NULL) || (b == NULL) || (soft == NULL))
		{
			free(a);
			free(b);
			free(soft);
			free(guide);
			return 0;
		}
		// The shape is scaled as three layers (none, outline, fill), not every colour: Scale2x of a gradient's
		// bands makes mud. The outline is the near-black texels; the disc's mid-dark shading texels inside a letter
		// are face in shape. A letter's colours are then the disc's own texels, each a sharp square (its checker
		// texture kept, as the PS1 shows it): only the shape's edge is smoothed. The HUD's art (portraits) has no
		// outline layer: only its silhouette is scaled, its picture filtered whole.
		const int texels = (guideChar != NATIVE_FONT_ASSET);
		// A letter of a few flat colours (a face, its shading, an outline: the game tints it with its gradient) is
		// drawn clean as a font is: the rim in one colour, the face's checker kept but soft (blended from texel centre
		// to texel centre, no squares). Pictures with many colours (the big HUD digits' art) keep their texels.
		int flat = 0;
		if (texels && (outlineCount > 0))
		{
			int faceColours = 0;
			for (int c = 1; c < count; c++)
			{
				int used = 0;
				for (int i = 0; (i < w * h) && !used; i++)
				{
					used = (cls[i] == c) && (lay[i] == 2);
				}
				faceColours += used;
			}
			flat = faceColours <= 3;
		}
		for (int y = 0; y < h; y++)
		{
			for (int x = 0; x < w; x++)
			{
				a[(y + NATIVE_FONT_MARGIN) * pw + NATIVE_FONT_MARGIN + x] = lay[y * w + x];
			}
		}
		// The silhouette and the face (where it meets the outline) as vector outlines apart (NativeFont_Vectorize),
		// drawn here at K pixels a texel: soft = how much of each pixel the silhouette covers, 0.5 on its edge, so the
		// shader's cut at 0.5 of the filtered atlas follows the outline between pixels. A face pixel only inside it.
		{
			static struct NativeFontVec silhouette, faceVec;
			unsigned char *face = (unsigned char *)malloc((size_t)pw * (size_t)ph);
			float *faceCover = (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH);
			if ((face == NULL) || (faceCover == NULL))
			{
				free(face);
				free(faceCover);
				free(a);
				free(b);
				free(soft);
				free(guide);
				return 0;
			}
			for (int i = 0; i < pw * ph; i++)
			{
				face[i] = a[i] == 2;
				a[i] = a[i] != 0;
			}
			const int fits = NativeFont_Vectorize(a, pw, ph, 9, &silhouette) && NativeFont_Vectorize(face, pw, ph, 9, &faceVec);
			if (!fits)
			{
				// too many corners for the outlines: the disc's texels square
				NativeFont_Loops(a, pw, ph, &silhouette);
				NativeFont_Loops(face, pw, ph, &faceVec);
			}
			NativeFont_Cover(&silhouette, NATIVE_FONT_K, outW, outH, soft);
			NativeFont_Cover(&faceVec, NATIVE_FONT_K, outW, outH, faceCover);
			for (int i = 0; i < outW * outH; i++)
			{
				soft[i] = soft[i] > 1.0f ? 1.0f : soft[i];
				b[i] = (soft[i] >= 0.5f) ? ((faceCover[i] >= 0.5f) ? 2 : 1) : 0;
			}
			// The same outlines as an SVG (NativeFont_ExportLetter writes it): the silhouette in the rim's colour, the
			// disc's face texels inside the face's outline, each its own square.
			{
				char *svg = s_nativeFontSvg;
				const size_t size = sizeof(s_nativeFontSvg);
				svg[0] = '\0';
				NativeFont_Cat(svg, size, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" width=\"%d\" height=\"%d\">\n",
				               pw, ph, pw * NATIVE_FONT_K, ph * NATIVE_FONT_K);
				NativeFont_Cat(svg, size, "<path fill=\"#%02x%02x%02x\" fill-rule=\"evenodd\" d=\"", colours[rimClass][0], colours[rimClass][1],
				               colours[rimClass][2]);
				NativeFont_SvgPath(&silhouette, svg, size);
				NativeFont_Cat(svg, size, "\"/>\n<clipPath id=\"face\"><path clip-rule=\"evenodd\" d=\"");
				NativeFont_SvgPath(&faceVec, svg, size);
				NativeFont_Cat(svg, size, "\"/></clipPath>\n<g clip-path=\"url(#face)\" shape-rendering=\"crispEdges\">\n");
				NativeFont_Cat(svg, size, "<rect width=\"%d\" height=\"%d\" fill=\"#%02x%02x%02x\"/>\n", pw, ph, colours[faceClass][0],
				               colours[faceClass][1], colours[faceClass][2]);
				for (int y = 0; y < h; y++)
				{
					for (int x = 0; x < w; x++)
					{
						const unsigned char *c = colours[cls[y * w + x]];
						if (!flat && (lay[y * w + x] == 2))
						{
							NativeFont_Cat(svg, size, "<rect x=\"%d\" y=\"%d\" width=\"1\" height=\"1\" fill=\"#%02x%02x%02x\"/>\n",
							               x + NATIVE_FONT_MARGIN, y + NATIVE_FONT_MARGIN, c[0], c[1], c[2]);
						}
					}
				}
				NativeFont_Cat(svg, size, "</g>\n</svg>\n");
			}
			free(face);
			free(faceCover);
		}
		for (int py = 0; py < outH; py++)
		{
			for (int px = 0; px < outW; px++)
			{
				const int i = py * outW + px;
				// A transparent pixel takes the rim's colour, so the filtered edge darkens into the outline, not grey.
				const int layer = b[i] != 0 ? b[i] : 1;
				unsigned char *out = &dst[(size_t)i * 4];
				// The texels round this pixel's centre, bilinear, only those of its own layer.
				const float tx = ((float)px + 0.5f) / (float)NATIVE_FONT_K - 0.5f - (float)NATIVE_FONT_MARGIN;
				const float ty = ((float)py + 0.5f) / (float)NATIVE_FONT_K - 0.5f - (float)NATIVE_FONT_MARGIN;
				const int x0 = (int)floorf(tx), y0 = (int)floorf(ty);
				if (texels && !(flat && (layer == 2)))
				{
					// the nearest texel of this pixel's layer: the one under it, else the closest round it
					float best = 1e9f;
					int bestClass = layer == 2 ? faceClass : rimClass;
					for (int sy = y0 - 1; sy <= y0 + 2; sy++)
					{
						for (int sx = x0 - 1; sx <= x0 + 2; sx++)
						{
							const float ddx = (float)sx - tx, ddy = (float)sy - ty;
							const float d = ddx * ddx + ddy * ddy;
							if ((sx < 0) || (sy < 0) || (sx >= w) || (sy >= h) || (lay[sy * w + sx] != layer) || (d >= best))
							{
								continue;
							}
							best = d;
							bestClass = cls[sy * w + sx];
						}
					}
					memcpy(out, colours[flat ? rimClass : bestClass], 3);
					out[3] = NativeFont_Byte(b[i] != 0 ? (soft[i] > 0.5f ? soft[i] : 0.5f) : (soft[i] < 0.49f ? soft[i] : 0.49f));
					continue;
				}
				NativeFont_Blend(cls, lay, w, h, (const unsigned char(*)[4])colours, layer, tx, ty, colours[layer == 2 ? faceClass : rimClass], out);
				out[3] = NativeFont_Byte(b[i] != 0 ? (soft[i] > 0.5f ? soft[i] : 0.5f) : (soft[i] < 0.49f ? soft[i] : 0.49f));
			}
		}
		free(a);
		free(b);
		free(soft);
		free(guide);
		return 1;
	}

	// The face's checker: the disc letter's two commonest face colours, a texel a square in the disc's own phase, drawn
	// regular under the guide's shape (the disc's own texels there would be blotches: its shape is not the guide's).
	int shadeClass = faceClass, parity = 0;
	const unsigned char *shade = colours[faceClass];
	{
		int area[NATIVE_FONT_MAX_CLASSES] = {0}, odd = 0;
		for (int i = 0; i < w * h; i++)
		{
			area[cls[i]] += lay[i] == 2;
		}
		for (int c = 1; c < count; c++)
		{
			shadeClass = (c != faceClass) && (area[c] > 0) && ((shadeClass == faceClass) || (area[c] > area[shadeClass])) ? c : shadeClass;
		}
		for (int i = 0; i < w * h; i++)
		{
			odd += (cls[i] == shadeClass) ? ((((i % w) + (i / w)) & 1) ? 1 : -1) : 0;
		}
		parity = odd > 0;
		// a letter too thin for the checker (a small E, T, +) takes the shade the font's other letters have with the
		// same face colour, so it is as bright as they are
		{
			static unsigned char known[16][2][3];
			static int knownCount;
			int at = -1;
			for (int j = 0; j < knownCount; j++)
			{
				at = memcmp(known[j][0], colours[faceClass], 3) == 0 ? j : at;
			}
			if ((shadeClass != faceClass) && (at < 0) && (knownCount < 16))
			{
				memcpy(known[knownCount][0], colours[faceClass], 3);
				memcpy(known[knownCount++][1], colours[shadeClass], 3);
			}
			shade = (shadeClass == faceClass) && (at >= 0) ? known[at][1] : colours[shadeClass];
		}
	}
	for (int py = 0; py < outH; py++)
	{
		for (int px = 0; px < outW; px++)
		{
			// The guide's shape: its fill in the letter's face colours (that checker, soft), its outline the letter's
			// rim as thick, edges ramped over one texel so the filtered atlas cuts them smoothly.
			unsigned char *out = &dst[((size_t)py * (size_t)outW + (size_t)px) * 4];
			float d = distance[py * outW + px];
			float k = (float)NATIVE_FONT_K;
			float faceShare = 0.5f - d / 2.0f; // 1 a pixel inside, 0 a pixel outside
			unsigned char face[3];
			const unsigned char *rim = colours[rimClass];
			float edge = (outlineCount > 0) ? thickness * k : 0.0f;
			{
				// bilinear between texel centres: soft squares
				const float tx = ((float)px + 0.5f) / k - 0.5f - (float)NATIVE_FONT_MARGIN, ty = ((float)py + 0.5f) / k - 0.5f - (float)NATIVE_FONT_MARGIN;
				const int x0 = (int)floorf(tx), y0 = (int)floorf(ty);
				const float fx = tx - (float)x0, fy = ty - (float)y0;
				const float corner = (fx * fy + (1.0f - fx) * (1.0f - fy)); // the share of the texels in x0 + y0's phase
				const float share = ((x0 + y0) & 1) == parity ? corner : 1.0f - corner;
				for (int i = 0; i < 3; i++)
				{
					face[i] = (unsigned char)((float)colours[faceClass][i] + ((float)shade[i] - (float)colours[faceClass][i]) * share + 0.5f);
				}
			}
			faceShare = faceShare < 0.0f ? 0.0f : (faceShare > 1.0f ? 1.0f : faceShare);
			for (int i = 0; i < 3; i++)
			{
				out[i] = (unsigned char)((float)face[i] * faceShare + (float)rim[i] * (1.0f - faceShare) + 0.5f);
			}
			out[3] = NativeFont_Byte(0.5f + (edge - d) / (2.0f * k));
		}
	}
	free(guide);
	free(distance);
	return guided ? 2 : 1;
}

// ---------------------------------------------------------------------------------------------------------------
// The atlas: every icon rebuilt so far, on shelves, NATIVE_FONT_MARGIN + 1 texels apart

#define NATIVE_FONT_SLOTS 1024

struct NativeFontSlot
{
	unsigned int tpage, clut;
	int u0, v0, w, h, guideChar;
	unsigned int hash; // of its texels: rebuilt again when the game puts other ones there
	int atlasU, atlasV;
};

static struct NativeFontSlot s_nativeFontSlots[NATIVE_FONT_SLOTS];
static int s_nativeFontSlotCount;
static int s_nativeFontShelfX = 1, s_nativeFontShelfY = 1, s_nativeFontShelfH;
static unsigned int s_nativeFontTexture;
static int s_nativeFontFull; // said once

unsigned int NativeFont_Texture(void)
{
	if ((s_nativeFontTexture == 0) && s_nativeFontEnabled)
	{
		s_nativeFontTexture = NativeRenderer_CreateFontTexture(NATIVE_FONT_ATLAS_PX, NATIVE_FONT_ATLAS_PX);
		if (s_nativeFontTexture == 0)
		{
			Platform_Log("%s\n", "[CTR Native] HD text: no texture for it, the PlayStation's letters are drawn");
			s_nativeFontEnabled = 0;
		}
	}
	return s_nativeFontTexture;
}

static unsigned short NativeFont_Vram(const unsigned short *rows, int rowW, int x, int y)
{
	return rows[y * rowW + x];
}

// The icon's texels as the PS1 draws them: 4-, 8- or 15-bit, through its palette; colour 0 transparent.
static int NativeFont_ReadIcon(unsigned int tpage, unsigned int clut, int u0, int v0, int w, int h, unsigned char *rgba)
{
	static unsigned short rows[NATIVE_FONT_MAX_ICON * 64];
	static unsigned short palette[256];
	const int mode = (int)((tpage >> 7) & 3);
	const int pageX = (int)(tpage & 0xf) * 64;
	const int pageY = (int)((tpage >> 4) & 1) * 256;
	int firstWord, lastWord, words;

	if ((u0 < 0) || (v0 < 0) || (u0 + w > 256) || (v0 + h > 256) || (mode == 3))
	{
		return 0;
	}
	firstWord = mode == 0 ? u0 / 4 : (mode == 1 ? u0 / 2 : u0);
	lastWord = mode == 0 ? (u0 + w - 1) / 4 : (mode == 1 ? (u0 + w - 1) / 2 : u0 + w - 1);
	words = lastWord - firstWord + 1;
	if ((pageX + firstWord + words > 1024) || (pageY + v0 + h > 512) || (words * h > (int)(sizeof(rows) / sizeof(rows[0]))))
	{
		return 0;
	}
	NativeRenderer_ReadVRAM(rows, pageX + firstWord, pageY + v0, words, h);
	if (mode != 2)
	{
		int entries = mode == 0 ? 16 : 256;
		int clutX = (int)(clut & 0x3f) * 16;
		int clutY = (int)((clut >> 6) & 0x1ff);
		if ((clutX + entries > 1024) || (clutY >= 512))
		{
			return 0;
		}
		NativeRenderer_ReadVRAM(palette, clutX, clutY, entries, 1);
	}
	for (int y = 0; y < h; y++)
	{
		for (int x = 0; x < w; x++)
		{
			int u = u0 + x;
			unsigned short colour;
			unsigned char *out = &rgba[(y * w + x) * 4];
			if (mode == 0)
			{
				unsigned short word = NativeFont_Vram(rows, words, u / 4 - firstWord, y);
				colour = palette[(word >> ((u & 3) * 4)) & 0xf];
			}
			else if (mode == 1)
			{
				unsigned short word = NativeFont_Vram(rows, words, u / 2 - firstWord, y);
				colour = palette[(word >> ((u & 1) * 8)) & 0xff];
			}
			else
			{
				colour = NativeFont_Vram(rows, words, u - firstWord, y);
			}
			out[0] = (unsigned char)(((colour >> 0) & 31) << 3 | ((colour >> 0) & 31) >> 2);
			out[1] = (unsigned char)(((colour >> 5) & 31) << 3 | ((colour >> 5) & 31) >> 2);
			out[2] = (unsigned char)(((colour >> 10) & 31) << 3 | ((colour >> 10) & 31) >> 2);
			out[3] = colour == 0 ? 0 : 255;
		}
	}
	return 1;
}

static unsigned int NativeFont_Hash(const unsigned char *bytes, size_t size)
{
	unsigned int hash = 2166136261u;
	for (size_t i = 0; i < size; i++)
	{
		hash = (hash ^ bytes[i]) * 16777619u;
	}
	return hash;
}

static int NativeFont_Place(int w, int h, int *u, int *v)
{
	const int gap = NATIVE_FONT_MARGIN + 1;
	if (s_nativeFontShelfX + w + gap > NATIVE_FONT_UV_SIZE)
	{
		s_nativeFontShelfX = 1;
		s_nativeFontShelfY += s_nativeFontShelfH + gap;
		s_nativeFontShelfH = 0;
	}
	if (s_nativeFontShelfY + h + gap > NATIVE_FONT_UV_SIZE)
	{
		return 0;
	}
	*u = s_nativeFontShelfX;
	*v = s_nativeFontShelfY;
	s_nativeFontShelfX += w + gap;
	s_nativeFontShelfH = h > s_nativeFontShelfH ? h : s_nativeFontShelfH;
	return 1;
}

// Rebuilds the slot's icon from these texels into the atlas.
static void NativeFont_Draw(struct NativeFontSlot *slot, const unsigned char *texels)
{
	static unsigned char rebuilt[NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * 4];
	NativeFont_Rebuild(texels, slot->w, slot->h, slot->guideChar, rebuilt);
	// Texel (0, 0) is sampled at atlas pixel u * K + K / 2 (the shader's half texel), the margin before it.
	NativeRenderer_UpdateFontTexture(s_nativeFontTexture, (slot->atlasU - NATIVE_FONT_MARGIN) * NATIVE_FONT_K + NATIVE_FONT_K / 2,
	                                 (slot->atlasV - NATIVE_FONT_MARGIN) * NATIVE_FONT_K + NATIVE_FONT_K / 2, NATIVE_FONT_REBUILT_W(slot->w),
	                                 NATIVE_FONT_REBUILT_W(slot->h), rebuilt);
}

int NativeFont_Icon(unsigned int tpage, unsigned int clut, int u0, int v0, int w, int h, int guideChar, int *atlasU, int *atlasV)
{
	static unsigned char texels[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON * 4];
	struct NativeFontSlot *slot = NULL;
	unsigned int hash;

	if (!s_nativeFontEnabled || (w <= 0) || (h <= 0) || (w > NATIVE_FONT_MAX_ICON) || (h > NATIVE_FONT_MAX_ICON))
	{
		return 0;
	}
	// HD text and HD assets are switched on apart.
	if ((guideChar == NATIVE_FONT_ASSET) ? !g_nativeConfig.hdAssets : !g_nativeConfig.hdText)
	{
		return 0;
	}
	if (NativeFont_Texture() == 0)
	{
		return 0;
	}
	if (!NativeFont_ReadIcon(tpage, clut, u0, v0, w, h, texels))
	{
		return 0;
	}
	hash = NativeFont_Hash(texels, (size_t)w * (size_t)h * 4);

	for (int i = 0; i < s_nativeFontSlotCount; i++)
	{
		struct NativeFontSlot *s = &s_nativeFontSlots[i];
		if ((s->tpage == tpage) && (s->clut == clut) && (s->u0 == u0) && (s->v0 == v0) && (s->w == w) && (s->h == h) && (s->guideChar == guideChar))
		{
			slot = s;
			break;
		}
	}
	if (slot == NULL)
	{
		int u, v;
		if ((s_nativeFontSlotCount >= NATIVE_FONT_SLOTS) || !NativeFont_Place(w, h, &u, &v))
		{
			if (!s_nativeFontFull)
			{
				Platform_Log("%s\n", "[CTR Native] HD text: its atlas is full, the rest are drawn as the PlayStation's");
				s_nativeFontFull = 1;
			}
			return 0;
		}
		slot = &s_nativeFontSlots[s_nativeFontSlotCount++];
		slot->tpage = tpage;
		slot->clut = clut;
		slot->u0 = u0;
		slot->v0 = v0;
		slot->w = w;
		slot->h = h;
		slot->guideChar = guideChar;
		slot->atlasU = u;
		slot->atlasV = v;
		slot->hash = hash;
		NativeFont_Draw(slot, texels);
	}
	else if (slot->hash != hash)
	{
		slot->hash = hash;
		NativeFont_Draw(slot, texels);
	}
	*atlasU = slot->atlasU;
	*atlasV = slot->atlasV;
	return 1;
}

// ---------------------------------------------------------------------------------------------------------------
// The launcher's letters: fonts/hd/<font>/<hex>.png and letters.ini

static unsigned int NativeFont_Crc(const unsigned char *bytes, size_t size, unsigned int crc)
{
	crc = ~crc;
	for (size_t i = 0; i < size; i++)
	{
		crc ^= bytes[i];
		for (int k = 0; k < 8; k++)
		{
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
		}
	}
	return ~crc;
}

static void NativeFont_Be32(unsigned char *p, unsigned int v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

static void NativeFont_Chunk(FILE *file, const char *type, const unsigned char *data, size_t size)
{
	unsigned char head[8];
	unsigned char tail[4];
	unsigned int crc;
	NativeFont_Be32(head, (unsigned int)size);
	memcpy(head + 4, type, 4);
	crc = NativeFont_Crc(head + 4, 4, 0);
	crc = NativeFont_Crc(data, size, crc);
	NativeFont_Be32(tail, crc);
	fwrite(head, 1, 8, file);
	if (size > 0)
	{
		fwrite(data, 1, size, file);
	}
	fwrite(tail, 1, 4, file);
}

// An RGBA PNG, its pixels in stored (uncompressed) deflate blocks: small letters, no zlib needed.
int NativeFont_WritePng(const char *path, const unsigned char *rgba, int w, int h)
{
	static const unsigned char signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
	size_t raw = (size_t)h * ((size_t)w * 4 + 1);
	size_t blocks = (raw + 65534) / 65535;
	size_t size = 2 + raw + blocks * 5 + 4;
	unsigned char *idat = (unsigned char *)malloc(size);
	unsigned char *line = (unsigned char *)malloc(raw);
	unsigned char ihdr[13];
	unsigned int a = 1, b = 0;
	size_t at = 0;
	FILE *file;

	if ((idat == NULL) || (line == NULL))
	{
		free(idat);
		free(line);
		return 0;
	}
	for (int y = 0; y < h; y++)
	{
		line[(size_t)y * ((size_t)w * 4 + 1)] = 0;
		memcpy(&line[(size_t)y * ((size_t)w * 4 + 1) + 1], &rgba[(size_t)y * (size_t)w * 4], (size_t)w * 4);
	}
	idat[at++] = 0x78;
	idat[at++] = 0x01;
	for (size_t done = 0; done < raw;)
	{
		size_t n = raw - done > 65535 ? 65535 : raw - done;
		idat[at++] = (unsigned char)(done + n == raw);
		idat[at++] = (unsigned char)n;
		idat[at++] = (unsigned char)(n >> 8);
		idat[at++] = (unsigned char)~n;
		idat[at++] = (unsigned char)(~n >> 8);
		memcpy(&idat[at], &line[done], n);
		at += n;
		done += n;
	}
	for (size_t i = 0; i < raw; i++)
	{
		a = (a + line[i]) % 65521u;
		b = (b + a) % 65521u;
	}
	NativeFont_Be32(&idat[at], (b << 16) | a);
	at += 4;

	NativeFont_Be32(ihdr, (unsigned int)w);
	NativeFont_Be32(ihdr + 4, (unsigned int)h);
	ihdr[8] = 8;  // bits a channel
	ihdr[9] = 6;  // RGBA
	ihdr[10] = 0;
	ihdr[11] = 0;
	ihdr[12] = 0;

	file = fopen(path, "wb");
	if (file != NULL)
	{
		fwrite(signature, 1, sizeof(signature), file);
		NativeFont_Chunk(file, "IHDR", ihdr, sizeof(ihdr));
		NativeFont_Chunk(file, "IDAT", idat, at);
		NativeFont_Chunk(file, "IEND", NULL, 0);
		fclose(file);
	}
	free(idat);
	free(line);
	return file != NULL;
}

#define NATIVE_FONT_EXPORT_FONTS 4

struct NativeFontExported
{
	unsigned int hash;
	int advance, height, w, h;
};

static struct NativeFontExported s_nativeFontExported[NATIVE_FONT_EXPORT_FONTS][256];

static void NativeFont_ExportList(int fontType, const char *dir)
{
	char path[1200];
	FILE *file;
	snprintf(path, sizeof(path), "%s/letters.ini", dir);
	file = fopen(path, "w");
	if (file == NULL)
	{
		return;
	}
	fprintf(file, "; The game's own letters rebuilt smooth (HD text), written by the game for the launcher: byte = advance, line height,\n");
	fprintf(file, "; the letter's texels across and down; <hex byte>.png is %d pixels a texel with a %d-texel margin all round.\n",
	        NATIVE_FONT_K, NATIVE_FONT_MARGIN);
	fprintf(file, "[font]\nscale = %d\nmargin = %d\n[letters]\n", NATIVE_FONT_K, NATIVE_FONT_MARGIN);
	for (int c = 0; c < 256; c++)
	{
		const struct NativeFontExported *e = &s_nativeFontExported[fontType][c];
		if (e->w > 0)
		{
			fprintf(file, "%02x = %d %d %d %d\n", c, e->advance, e->height, e->w, e->h);
		}
	}
	fclose(file);
}

void NativeFont_ExportLetter(int fontType, int c, int advance, int height, unsigned int tpage, unsigned int clut, int u0, int v0, int w, int h)
{
	static unsigned char texels[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON * 4];
	static unsigned char rebuilt[NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * 4];
	struct NativeFontExported *e;
	char dir[1100];
	char path[1200];
	unsigned int hash;

	if (!s_nativeFontEnabled || (fontType < 0) || (fontType >= NATIVE_FONT_EXPORT_FONTS) || (c < 0) || (c > 255) || (w <= 0) || (h <= 0) ||
	    (w > NATIVE_FONT_MAX_ICON) || (h > NATIVE_FONT_MAX_ICON))
	{
		return;
	}
	if (!NativeFont_ReadIcon(tpage, clut, u0, v0, w, h, texels))
	{
		return;
	}
	e = &s_nativeFontExported[fontType][c];
	hash = NativeFont_Hash(texels, (size_t)w * (size_t)h * 4) ^ (unsigned int)(s_nativeFontHasGuide * 0x9e3779b9u);
	if ((e->w == w) && (e->h == h) && (e->hash == hash) && (e->advance == advance) && (e->height == height))
	{
		return;
	}
	e->hash = hash;
	e->advance = advance;
	e->height = height;
	e->w = w;
	e->h = h;

	NativeFont_Rebuild(texels, w, h, (c >= NATIVE_FONT_FIRST && c <= NATIVE_FONT_LAST) ? c : -1, rebuilt);
	snprintf(dir, sizeof(dir), "%s", g_nativeConfig.fontsDir);
	NATIVE_FONT_MKDIR(dir);
	snprintf(dir, sizeof(dir), "%s/hd", g_nativeConfig.fontsDir);
	NATIVE_FONT_MKDIR(dir);
	snprintf(dir, sizeof(dir), "%s/hd/%d", g_nativeConfig.fontsDir, fontType);
	NATIVE_FONT_MKDIR(dir);
	snprintf(path, sizeof(path), "%s/%02x.png", dir, c);
	NativeFont_WritePng(path, rebuilt, NATIVE_FONT_REBUILT_W(w), NATIVE_FONT_REBUILT_W(h));
	// Beside it, for tools/font_check.py: the disc's own texels, the letter as a vector (SVG), and Crash-a-Like's
	// (the built-in traced font) drawn over the same texels, when it has the letter.
	snprintf(path, sizeof(path), "%s/%02x.disc.png", dir, c);
	NativeFont_WritePng(path, texels, w, h);
	if (!s_nativeFontLastGuided)
	{
		FILE *svg;
		snprintf(path, sizeof(path), "%s/%02x.svg", dir, c);
		svg = fopen(path, "w");
		if (svg != NULL)
		{
			fputs(s_nativeFontSvg, svg);
			fclose(svg);
		}
	}
	if ((c >= NATIVE_FONT_FIRST) && (c <= NATIVE_FONT_LAST))
	{
		const int hadGuide = s_nativeFontHasGuide, hadTraced = s_nativeFontUseTraced;
		s_nativeFontHasGuide = 0;
		s_nativeFontUseTraced = 1;
		NativeFont_Rebuild(texels, w, h, c, rebuilt);
		if (s_nativeFontLastGuided)
		{
			snprintf(path, sizeof(path), "%s/%02x.crash.png", dir, c);
			NativeFont_WritePng(path, rebuilt, NATIVE_FONT_REBUILT_W(w), NATIVE_FONT_REBUILT_W(h));
		}
		s_nativeFontHasGuide = hadGuide;
		s_nativeFontUseTraced = hadTraced;
	}
	NativeFont_ExportList(fontType, dir);
}

// ---------------------------------------------------------------------------------------------------------------

void NativeFont_Shutdown(void)
{
	NativeFont_DropGuide();
	s_nativeFontEnabled = 0;
	s_nativeFontSlotCount = 0;
	s_nativeFontShelfX = 1;
	s_nativeFontShelfY = 1;
	s_nativeFontShelfH = 0;
	s_nativeFontFull = 0;
	// The texture goes with the renderer's GL context.
	s_nativeFontTexture = 0;
	memset(s_nativeFontExported, 0, sizeof(s_nativeFontExported));
}

static int NativeFont_IsPath(const char *name)
{
	return (strchr(name, '/') != NULL) || (strchr(name, '\\') != NULL) || (strchr(name, ':') != NULL);
}

static int NativeFont_IsDisc(const char *name)
{
	return (tolower((unsigned char)name[0]) == 'd') && (tolower((unsigned char)name[1]) == 'i') && (tolower((unsigned char)name[2]) == 's') &&
	       (tolower((unsigned char)name[3]) == 'c') && (name[4] == '\0');
}

static int NativeFont_IsTraced(const char *name)
{
	static const char traced[] = "crash-a-like";
	for (int i = 0; i < (int)sizeof(traced); i++)
	{
		if (tolower((unsigned char)name[i]) != traced[i])
		{
			return 0;
		}
	}
	return 1;
}

static void NativeFont_ReadGuide(void)
{
	char path[1100];
	char error[128];
	FILE *file;
	long size = -1;
	unsigned char *bytes;

	if (NativeFont_IsPath(g_nativeConfig.font))
	{
		snprintf(path, sizeof(path), "%s", g_nativeConfig.font);
	}
	else
	{
		snprintf(path, sizeof(path), "%s/%s", g_nativeConfig.fontsDir, g_nativeConfig.font);
	}
	file = fopen(path, "rb");
	if (file == NULL)
	{
		Platform_Log("[CTR Native] HD text: guide font %s not found, the letters are rebuilt from their own shapes\n", path);
		return;
	}
	if (fseek(file, 0, SEEK_END) == 0)
	{
		size = ftell(file);
	}
	if ((size <= 0) || ((unsigned long)size > NATIVE_FONT_MAX_BYTES) || (fseek(file, 0, SEEK_SET) != 0))
	{
		fclose(file);
		Platform_Log("[CTR Native] HD text: guide font %s can't be read, the letters are rebuilt from their own shapes\n", path);
		return;
	}
	bytes = (unsigned char *)malloc((size_t)size);
	if ((bytes == NULL) || (fread(bytes, 1, (size_t)size, file) != (size_t)size))
	{
		free(bytes);
		fclose(file);
		Platform_Log("[CTR Native] HD text: guide font %s can't be read, the letters are rebuilt from their own shapes\n", path);
		return;
	}
	fclose(file);
	if (!NativeFont_LoadGuide(bytes, (size_t)size, error, sizeof(error)))
	{
		Platform_Log("[CTR Native] HD text: guide font %s: %s, the letters are rebuilt from their own shapes\n", path, error);
	}
	else
	{
		Platform_Log("[CTR Native] HD text: guide font %s\n", path);
	}
	free(bytes);
}

int NativeFont_Init(void)
{
	NativeFont_Shutdown();
	if (!g_nativeConfig.hdText && !g_nativeConfig.hdAssets)
	{
		return 0;
	}
	s_nativeFontEnabled = 1;
	Platform_Log("%s\n", "[CTR Native] HD text: the game's letters rebuilt smooth");
	// No font (or crash-a-like): the letters drawn as the classic Crash font, Crash-a-Like's curves traced from them
	// (Beardd's pick: HD text should look like it). font = disc: each letter rebuilt from the disc's own texels.
	s_nativeFontUseTraced = (g_nativeConfig.font[0] == '\0') || NativeFont_IsTraced(g_nativeConfig.font);
	if (s_nativeFontUseTraced)
	{
		Platform_Log("%s\n", "[CTR Native] HD text: guide font Crash-a-Like (built in)");
	}
	else if (!NativeFont_IsDisc(g_nativeConfig.font))
	{
		NativeFont_ReadGuide();
	}
	return 1;
}
