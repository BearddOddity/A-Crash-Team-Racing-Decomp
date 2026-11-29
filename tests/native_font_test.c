// In-game font (platform/native_font.c): the atlas a font file gives, and every way a font can't be used leaving the
// PlayStation's letters. No font ships with the game, so the atlas is checked with one this PC has
// (CTR_TEST_FONT, else a common system font); without one that part is skipped and said.

#include "platform/native_config.h"
#include "platform/native_font.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;
static int s_textures;

#define EXPECT(cond)                                                          \
	do                                                                        \
	{                                                                         \
		if (!(cond))                                                          \
		{                                                                     \
			fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #cond); \
			s_failures++;                                                     \
		}                                                                     \
	} while (0)

void Platform_Log(const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vprintf(fmt, args);
	va_end(args);
}

unsigned int NativeRenderer_CreateFontTexture(const unsigned char *sdf, int width, int height)
{
	(void)sdf;
	EXPECT(width == NATIVE_FONT_ATLAS_PX && height == NATIVE_FONT_ATLAS_PX);
	s_textures++;
	return 77;
}

static const char *FindFont(void)
{
	static const char *const candidates[] = {
	    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
	    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
	    "/usr/share/fonts/TTF/DejaVuSans.ttf",
	    "/System/Library/Fonts/Supplemental/Arial.ttf",
	    "C:/Windows/Fonts/arialbd.ttf",
	    "C:/Windows/Fonts/arial.ttf",
	};
	const char *env = getenv("CTR_TEST_FONT");
	if ((env != NULL) && (env[0] != '\0'))
	{
		return env;
	}
	for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++)
	{
		FILE *f = fopen(candidates[i], "rb");
		if (f != NULL)
		{
			fclose(f);
			return candidates[i];
		}
	}
	return NULL;
}

// The highest SDF value in cell c: above the edge where the letter has ink.
static int CellPeak(int c)
{
	const unsigned char *atlas = NativeFont_Atlas();
	int u, v, peak = 0;
	NativeFont_CellUV(c, &u, &v);
	for (int y = v * NATIVE_FONT_PX_PER_UV; y < (v + NATIVE_FONT_UV_CELL) * NATIVE_FONT_PX_PER_UV && y < NATIVE_FONT_ATLAS_PX; y++)
	{
		for (int x = u * NATIVE_FONT_PX_PER_UV; x < (u + NATIVE_FONT_UV_CELL) * NATIVE_FONT_PX_PER_UV && x < NATIVE_FONT_ATLAS_PX; x++)
		{
			int a = atlas[y * NATIVE_FONT_ATLAS_PX + x];
			peak = a > peak ? a : peak;
		}
	}
	return peak;
}

int main(void)
{
	char error[128];
	static const unsigned char garbage[64] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
	const char *font;
	int u, v;

	// The cells: 16 a row, 15 texture units each, all inside the 8-bit coordinates the GPU packets carry.
	NativeFont_CellUV('A', &u, &v);
	EXPECT(u == ('A' % 16) * 15 && v == ('A' / 16) * 15);
	NativeFont_CellUV(0xff, &u, &v);
	EXPECT(u + NATIVE_FONT_UV_CELL <= 255 && v + NATIVE_FONT_UV_CELL <= 255);

	// Off by default: no font set, none read, every letter the PS1's.
	NativeConfig_SetDefaults(&g_nativeConfig);
	EXPECT(g_nativeConfig.font[0] == '\0');
	EXPECT(strcmp(g_nativeConfig.fontsDir, "fonts") == 0);
	EXPECT(NativeFont_Init() == 0);
	EXPECT(!NativeFont_HasGlyph('A'));
	EXPECT(NativeFont_Texture() == 0);

	// The launcher's keys.
	EXPECT(NativeConfig_ParseText(&g_nativeConfig, "[graphics]\nfont = Crash-a-like.ttf\nfonts_dir = D:/CTR/fonts\n"));
	EXPECT(strcmp(g_nativeConfig.font, "Crash-a-like.ttf") == 0);
	EXPECT(strcmp(g_nativeConfig.fontsDir, "D:/CTR/fonts") == 0);

	// A font that isn't there, or isn't a font: the PS1's letters.
	snprintf(g_nativeConfig.fontsDir, sizeof(g_nativeConfig.fontsDir), "%s", "no-such-folder");
	EXPECT(NativeFont_Init() == 0);
	EXPECT(!NativeFont_HasGlyph('A'));
	EXPECT(NativeFont_Build(garbage, sizeof(garbage), error, sizeof(error)) == 0);
	EXPECT(error[0] != '\0');
	EXPECT(NativeFont_Build(NULL, 0, error, sizeof(error)) == 0);
	EXPECT(NativeFont_Atlas() == NULL);

	font = FindFont();
	if (font == NULL)
	{
		printf("native_font_test: no TrueType font on this PC (set CTR_TEST_FONT), atlas not checked\n");
	}
	else
	{
		snprintf(g_nativeConfig.font, sizeof(g_nativeConfig.font), "%s", font);
		EXPECT(NativeFont_Init() == 1);
		EXPECT(NativeFont_Atlas() != NULL);
		// Letters, digits and signs drawn from it; a space, control bytes and bytes past ASCII stay the PS1's.
		EXPECT(NativeFont_HasGlyph('A') && NativeFont_HasGlyph('Z') && NativeFont_HasGlyph('0') && NativeFont_HasGlyph('!'));
		EXPECT(!NativeFont_HasGlyph(' ') && !NativeFont_HasGlyph(1) && !NativeFont_HasGlyph(2) && !NativeFont_HasGlyph(0x80));
		// Ink in the letters' cells, none in a cell no letter takes.
		EXPECT(CellPeak('A') > NATIVE_FONT_EDGE);
		EXPECT(CellPeak('W') > NATIVE_FONT_EDGE);
		EXPECT(CellPeak(0x90) == 0);
		// The texture is made once, when first asked for.
		EXPECT(s_textures == 0);
		EXPECT(NativeFont_Texture() == 77 && NativeFont_Texture() == 77);
		EXPECT(s_textures == 1);
		if (getenv("CTR_FONT_ATLAS_PGM") != NULL)
		{
			FILE *out = fopen(getenv("CTR_FONT_ATLAS_PGM"), "wb");
			if (out != NULL)
			{
				fprintf(out, "P5 %d %d 255\n", NATIVE_FONT_ATLAS_PX, NATIVE_FONT_ATLAS_PX);
				fwrite(NativeFont_Atlas(), 1, (size_t)NATIVE_FONT_ATLAS_PX * NATIVE_FONT_ATLAS_PX, out);
				fclose(out);
			}
		}
		NativeFont_Shutdown();
		EXPECT(!NativeFont_HasGlyph('A'));
	}

	if (s_failures != 0)
	{
		fprintf(stderr, "native_font_test: %d failed\n", s_failures);
		return 1;
	}
	printf("native_font_test: ok\n");
	return 0;
}
