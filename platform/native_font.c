// In-game font (include/platform/native_font.h): the player's TrueType / OpenType file as a signed distance field
// atlas the game's text is drawn from.

#include "platform/native_font.h"

#include "platform/native_config.h"
#include "platform/native_log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// Where a letter sits in its cell, in atlas pixels from the cell's top-left: capitals NATIVE_FONT_CAP_PX tall on
// a baseline NATIVE_FONT_BASELINE_PX down, so a cell drawn over the PS1 letter's box fills it as the PS1's do.
#define NATIVE_FONT_CAP_PX      46.0f
#define NATIVE_FONT_BASELINE_PX 51.0f
#define NATIVE_FONT_MAX_INK_PX  54.0f // the widest a letter's ink may be; wider ones are drawn smaller
#define NATIVE_FONT_PAD_PX      6     // the distance field reaches this far outside the ink

static unsigned char *s_nativeFontAtlas;
static unsigned char s_nativeFontHas[256];
static unsigned int s_nativeFontTexture;

void NativeFont_CellUV(int c, int *u, int *v)
{
	c &= 0xff;
	*u = (c % NATIVE_FONT_CELLS) * NATIVE_FONT_UV_CELL;
	*v = (c / NATIVE_FONT_CELLS) * NATIVE_FONT_UV_CELL;
}

int NativeFont_HasGlyph(int c)
{
	return (s_nativeFontAtlas != NULL) && (c >= 0) && (c < 256) && s_nativeFontHas[c];
}

const unsigned char *NativeFont_Atlas(void)
{
	return s_nativeFontAtlas;
}

void NativeFont_Shutdown(void)
{
	free(s_nativeFontAtlas);
	s_nativeFontAtlas = NULL;
	memset(s_nativeFontHas, 0, sizeof(s_nativeFontHas));
	// The texture goes with the renderer's GL context.
	s_nativeFontTexture = 0;
}

unsigned int NativeFont_Texture(void)
{
	if ((s_nativeFontTexture == 0) && (s_nativeFontAtlas != NULL))
	{
		s_nativeFontTexture = NativeRenderer_CreateFontTexture(s_nativeFontAtlas, NATIVE_FONT_ATLAS_PX, NATIVE_FONT_ATLAS_PX);
		if (s_nativeFontTexture == 0)
		{
			// No texture, no vector letters: the PS1's are drawn.
			NativeFont_Shutdown();
		}
	}
	return s_nativeFontTexture;
}

// The cell's own pixels: the texture coordinates of cell (col, row) reach the atlas at (uv + 0.5) * PX_PER_UV.
static void NativeFont_CellOrigin(int c, int *x, int *y)
{
	int u;
	int v;
	NativeFont_CellUV(c, &u, &v);
	*x = u * NATIVE_FONT_PX_PER_UV + NATIVE_FONT_PX_PER_UV / 2;
	*y = v * NATIVE_FONT_PX_PER_UV + NATIVE_FONT_PX_PER_UV / 2;
}

int NativeFont_Build(const unsigned char *ttf, size_t size, char *error, size_t errorBytes)
{
	stbtt_fontinfo info;
	int offset;
	int x0, y0, x1, y1;
	float capUnits;
	float scale;
	unsigned char *atlas;
	int count = 0;

	NativeFont_Shutdown();
	if ((ttf == NULL) || (size < 12))
	{
		snprintf(error, errorBytes, "%s", "not a font file");
		return 0;
	}
	offset = stbtt_GetFontOffsetForIndex(ttf, 0);
	if ((offset < 0) || ((size_t)offset >= size) || !stbtt_InitFont(&info, ttf, offset))
	{
		snprintf(error, errorBytes, "%s", "not a TrueType or OpenType font");
		return 0;
	}

	// Capitals as tall as the PS1's: the font's own cap height, from 'H' (else its ascent).
	if (stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1) && (y1 > y0))
	{
		capUnits = (float)(y1 - y0);
	}
	else
	{
		int ascent, descent, lineGap;
		stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
		capUnits = (float)(ascent > 0 ? ascent : 1);
	}
	scale = NATIVE_FONT_CAP_PX / capUnits;

	atlas = (unsigned char *)calloc((size_t)NATIVE_FONT_ATLAS_PX * NATIVE_FONT_ATLAS_PX, 1);
	if (atlas == NULL)
	{
		snprintf(error, errorBytes, "%s", "out of memory");
		return 0;
	}

	for (int c = NATIVE_FONT_FIRST; c <= NATIVE_FONT_LAST; c++)
	{
		int glyph = stbtt_FindGlyphIndex(&info, c);
		float s = scale;
		int w, h, xoff, yoff;
		int cellX, cellY;
		float inkWidth;
		unsigned char *sdf;

		if ((glyph == 0) || stbtt_IsGlyphEmpty(&info, glyph) || !stbtt_GetGlyphBox(&info, glyph, &x0, &y0, &x1, &y1))
		{
			continue; // the PS1's letter stays
		}
		inkWidth = (float)(x1 - x0) * s;
		if (inkWidth > NATIVE_FONT_MAX_INK_PX)
		{
			s *= NATIVE_FONT_MAX_INK_PX / inkWidth;
		}
		sdf = stbtt_GetGlyphSDF(&info, s, glyph, NATIVE_FONT_PAD_PX, NATIVE_FONT_EDGE, (float)NATIVE_FONT_EDGE / (float)NATIVE_FONT_PAD_PX, &w, &h, &xoff,
		                        &yoff);
		if (sdf == NULL)
		{
			continue;
		}

		// Centred in its cell (the PS1's letters all take one width), on the shared baseline.
		NativeFont_CellOrigin(c, &cellX, &cellY);
		{
			float inkCentre = (float)(x0 + x1) * 0.5f * s;
			int originX = (int)floorf((float)NATIVE_FONT_CELL_PX * 0.5f - inkCentre + 0.5f);
			int originY = (int)NATIVE_FONT_BASELINE_PX;
			for (int y = 0; y < h; y++)
			{
				int ay = originY + yoff + y;
				if ((ay < 0) || (ay >= NATIVE_FONT_CELL_PX) || (cellY + ay >= NATIVE_FONT_ATLAS_PX))
				{
					continue;
				}
				for (int x = 0; x < w; x++)
				{
					int ax = originX + xoff + x;
					unsigned char *dst;
					if ((ax < 0) || (ax >= NATIVE_FONT_CELL_PX) || (cellX + ax >= NATIVE_FONT_ATLAS_PX))
					{
						continue;
					}
					dst = &atlas[(size_t)(cellY + ay) * NATIVE_FONT_ATLAS_PX + (size_t)(cellX + ax)];
					if (sdf[y * w + x] > *dst)
					{
						*dst = sdf[y * w + x];
					}
				}
			}
		}
		stbtt_FreeSDF(sdf, NULL);
		s_nativeFontHas[c] = 1;
		count++;
	}

	if (count == 0)
	{
		free(atlas);
		memset(s_nativeFontHas, 0, sizeof(s_nativeFontHas));
		snprintf(error, errorBytes, "%s", "it has none of the game's letters");
		return 0;
	}
	s_nativeFontAtlas = atlas;
	return 1;
}

static int NativeFont_IsPath(const char *name)
{
	return (strchr(name, '/') != NULL) || (strchr(name, '\\') != NULL) || (strchr(name, ':') != NULL);
}

int NativeFont_Init(void)
{
	char path[1100];
	char error[128];
	FILE *file;
	long size;
	unsigned char *bytes;
	int ok;

	NativeFont_Shutdown();
	if (g_nativeConfig.font[0] == '\0')
	{
		return 0;
	}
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
		Platform_Log("[CTR Native] Font: %s not found, the PlayStation's letters are drawn\n", path);
		return 0;
	}
	size = -1;
	if (fseek(file, 0, SEEK_END) == 0)
	{
		size = ftell(file);
	}
	if ((size <= 0) || ((unsigned long)size > NATIVE_FONT_MAX_BYTES) || (fseek(file, 0, SEEK_SET) != 0))
	{
		fclose(file);
		Platform_Log("[CTR Native] Font: %s can't be read, the PlayStation's letters are drawn\n", path);
		return 0;
	}
	bytes = (unsigned char *)malloc((size_t)size);
	if ((bytes == NULL) || (fread(bytes, 1, (size_t)size, file) != (size_t)size))
	{
		free(bytes);
		fclose(file);
		Platform_Log("[CTR Native] Font: %s can't be read, the PlayStation's letters are drawn\n", path);
		return 0;
	}
	fclose(file);

	ok = NativeFont_Build(bytes, (size_t)size, error, sizeof(error));
	free(bytes);
	if (!ok)
	{
		Platform_Log("[CTR Native] Font: %s: %s, the PlayStation's letters are drawn\n", path, error);
		return 0;
	}
	{
		int count = 0;
		for (int c = 0; c < 256; c++)
		{
			count += s_nativeFontHas[c];
		}
		Platform_Log("[CTR Native] Font: %s (%d of the game's %d letters and signs)\n", path, count, NATIVE_FONT_LAST - NATIVE_FONT_FIRST + 1);
	}
	return 1;
}
