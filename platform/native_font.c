// HD text (include/platform/native_font.h): the disc's own letters rebuilt smooth at NATIVE_FONT_K times their size,
// a guide font's curves taken where they match.

#include "platform/native_font.h"

#include "platform/native_config.h"
#include "platform/native_log.h"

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

#define NATIVE_FONT_MAX_CLASSES 32
#define NATIVE_FONT_SIGMA       0.55f // texels: the Gaussian that weighs the texels around a pixel
#define NATIVE_FONT_REACH       2     // texels each way it reaches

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

// Every layer's weight at the point (x, y) in texels (texel i's centre at i + 0.5); weights[] gets count of them.
static void NativeFont_Weigh(const unsigned char *cls, int w, int h, int count, float x, float y, float *weights)
{
	int ix = (int)floorf(x);
	int iy = (int)floorf(y);
	const float k = -1.0f / (2.0f * NATIVE_FONT_SIGMA * NATIVE_FONT_SIGMA);

	for (int c = 0; c < count; c++)
	{
		weights[c] = 0.0f;
	}
	for (int ty = iy - NATIVE_FONT_REACH; ty <= iy + NATIVE_FONT_REACH; ty++)
	{
		float dy = y - ((float)ty + 0.5f);
		for (int tx = ix - NATIVE_FONT_REACH; tx <= ix + NATIVE_FONT_REACH; tx++)
		{
			float dx = x - ((float)tx + 0.5f);
			float weight = expf((dx * dx + dy * dy) * k);
			int c = 0;
			if ((tx >= 0) && (ty >= 0) && (tx < w) && (ty < h))
			{
				c = cls[ty * w + tx];
			}
			weights[c] += weight;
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

int NativeFont_Rebuild(const unsigned char *src, int w, int h, int guideChar, unsigned char *dst)
{
	unsigned char cls[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON];
	unsigned char colours[NATIVE_FONT_MAX_CLASSES][4];
	unsigned char isFill[NATIVE_FONT_MAX_CLASSES];
	float weights[NATIVE_FONT_MAX_CLASSES];
	const int outW = NATIVE_FONT_REBUILT_W(w);
	const int outH = NATIVE_FONT_REBUILT_W(h);
	const float step = 1.0f / (float)NATIVE_FONT_K;
	int count;
	int outlineCount = 0;
	float maxLuma = 0.0f;
	unsigned char *guide = NULL;
	float *distance = NULL;
	float thickness = 0.0f;
	int guided = 0;

	if ((w <= 0) || (h <= 0) || (w > NATIVE_FONT_MAX_ICON) || (h > NATIVE_FONT_MAX_ICON))
	{
		return 0;
	}
	count = NativeFont_Classes(src, w, h, cls, colours);

	// The fill: the bright layers (a letter's face); the rest of the opaque ones are its outline and shading.
	for (int c = 1; c < count; c++)
	{
		float l = NativeFont_Luma(colours[c]);
		maxLuma = l > maxLuma ? l : maxLuma;
	}
	for (int c = 0; c < count; c++)
	{
		isFill[c] = (c > 0) && (NativeFont_Luma(colours[c]) >= maxLuma * 0.5f) && (maxLuma > 0.0f);
	}

	// The guide, only where its glyph lines up with the disc letter's fill.
	if ((guideChar >= NATIVE_FONT_FIRST) && (guideChar <= NATIVE_FONT_LAST) && s_nativeFontHasGuide)
	{
		int minX = w, minY = h, maxX = -1, maxY = -1;
		int fillArea = 0, outlineArea = 0, boundary = 0;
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
		guide = (unsigned char *)malloc((size_t)outW * (size_t)outH);
		if ((fillArea > 0) && (guide != NULL) &&
		    NativeFont_GuideCoverage(guideChar, (float)minX, (float)minY, (float)(maxX + 1), (float)(maxY + 1), outW, outH, guide))
		{
			// The guide's shape as a signed distance (pixels, below 0 inside), its stroke made as heavy as the disc
			// letter's (the same area as its fill), then how well it lines up: the texels whose centres it covers,
			// against the fill.
			unsigned char *on = (unsigned char *)malloc((size_t)outW * (size_t)outH);
			float *inside = (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH);
			float *sorted = (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH);
			distance = (float *)malloc(sizeof(float) * (size_t)outW * (size_t)outH);
			if ((on != NULL) && (inside != NULL) && (sorted != NULL) && (distance != NULL))
			{
				const int n = outW * outH;
				const int want = fillArea * NATIVE_FONT_K * NATIVE_FONT_K;
				const float k = (float)NATIVE_FONT_K;
				float weight;
				int both = 0, either = 0;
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
				weight = sorted[want < n ? want : n - 1];
				weight = weight < -1.5f * k ? -1.5f * k : (weight > 1.5f * k ? 1.5f * k : weight);
				for (int i = 0; i < n; i++)
				{
					distance[i] -= weight;
				}
				for (int y = 0; y < h; y++)
				{
					for (int x = 0; x < w; x++)
					{
						int cy = (y + NATIVE_FONT_MARGIN) * NATIVE_FONT_K + NATIVE_FONT_K / 2;
						int cx = (x + NATIVE_FONT_MARGIN) * NATIVE_FONT_K + NATIVE_FONT_K / 2;
						int inGuide = distance[cy * outW + cx] < 0.0f;
						int inFill = isFill[cls[y * w + x]];
						both += inGuide && inFill;
						either += inGuide || inFill;
					}
				}
				if ((either > 0) && ((float)both / (float)either >= NATIVE_FONT_GUIDE_MIN))
				{
					// An outline around the whole fill: its area over the fill's perimeter, kept to what the PS1's
					// letters could use.
					thickness = (boundary > 0) ? (float)outlineArea / (float)boundary : 0.0f;
					thickness = thickness < 0.0f ? 0.0f : (thickness > 3.0f ? 3.0f : thickness);
					guided = 1;
				}
			}
			free(on);
			free(inside);
			free(sorted);
			if (!guided)
			{
				free(distance);
				distance = NULL;
			}
		}
	}

	for (int c = 1; c < count; c++)
	{
		outlineCount += !isFill[c];
	}

	for (int py = 0; py < outH; py++)
	{
		float y = ((float)py + 0.5f) * step - (float)NATIVE_FONT_MARGIN;
		for (int px = 0; px < outW; px++)
		{
			float x = ((float)px + 0.5f) * step - (float)NATIVE_FONT_MARGIN;
			unsigned char *out = &dst[((size_t)py * (size_t)outW + (size_t)px) * 4];
			float total = 0.0f, opaque = 0.0f;
			int best = 0, bestFill = 0, bestOutline = 0;

			NativeFont_Weigh(cls, w, h, count, x, y, weights);
			for (int c = 0; c < count; c++)
			{
				total += weights[c];
				if (c == 0)
				{
					continue;
				}
				opaque += weights[c];
				if ((best == 0) || (weights[c] > weights[best]))
				{
					best = c;
				}
				if (isFill[c] && ((bestFill == 0) || (weights[c] > weights[bestFill])))
				{
					bestFill = c;
				}
				if (!isFill[c] && ((bestOutline == 0) || (weights[c] > weights[bestOutline])))
				{
					bestOutline = c;
				}
			}

			if (!guided)
			{
				// The letter's own shape: the heaviest colour, as opaque as its neighbourhood is.
				memcpy(out, colours[best], 3);
				out[3] = NativeFont_Byte(total > 0.0f ? opaque / total : 0.0f);
				continue;
			}

			{
				// The guide's shape: its fill in the letter's fill colour, its outline the letter's outline as thick,
				// edges ramped over one texel so the filtered atlas cuts them smoothly.
				float d = distance[py * outW + px];
				float k = (float)NATIVE_FONT_K;
				float faceShare = 0.5f - d / 2.0f; // 1 a pixel inside, 0 a pixel outside
				const unsigned char *face = colours[bestFill != 0 ? bestFill : best];
				const unsigned char *rim = colours[bestOutline != 0 ? bestOutline : (bestFill != 0 ? bestFill : best)];
				float edge = (outlineCount > 0) ? thickness * k : 0.0f;
				faceShare = faceShare < 0.0f ? 0.0f : (faceShare > 1.0f ? 1.0f : faceShare);
				for (int i = 0; i < 3; i++)
				{
					out[i] = (unsigned char)((float)face[i] * faceShare + (float)rim[i] * (1.0f - faceShare) + 0.5f);
				}
				out[3] = NativeFont_Byte(0.5f + (edge - d) / (2.0f * k));
			}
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
	if (!g_nativeConfig.hdText)
	{
		return 0;
	}
	s_nativeFontEnabled = 1;
	Platform_Log("%s\n", "[CTR Native] HD text: the game's letters rebuilt smooth");
	if (g_nativeConfig.font[0] != '\0')
	{
		NativeFont_ReadGuide();
	}
	return 1;
}
