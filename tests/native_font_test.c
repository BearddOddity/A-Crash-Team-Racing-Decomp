// HD text (platform/native_font.c): the disc's letters rebuilt smooth, a guide font's curves taken only where they
// match, the atlas kept as the game's VRAM changes, and the launcher's PNGs. No disc here: the letters are drawn
// by this test. The guide part needs a TrueType font on this PC (CTR_TEST_FONT, else a common system font) and is
// skipped, said, without one.

#include "platform/native_config.h"
#include "platform/native_font.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failures;
static int s_textures;
static int s_uploads;
static unsigned short s_vram[512][1024];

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

unsigned int NativeRenderer_CreateFontTexture(int width, int height)
{
	EXPECT(width == NATIVE_FONT_ATLAS_PX && height == NATIVE_FONT_ATLAS_PX);
	s_textures++;
	return 77;
}

void NativeRenderer_UpdateFontTexture(unsigned int texture, int x, int y, int width, int height, const unsigned char *rgba)
{
	EXPECT(texture == 77);
	EXPECT(x >= 0 && y >= 0 && x + width <= NATIVE_FONT_ATLAS_PX && y + height <= NATIVE_FONT_ATLAS_PX);
	(void)rgba;
	s_uploads++;
}

void NativeRenderer_ReadVRAM(unsigned short *dst, int x, int y, int w, int h)
{
	for (int j = 0; j < h; j++)
	{
		memcpy(&dst[j * w], &s_vram[y + j][x], sizeof(unsigned short) * (size_t)w);
	}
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

static unsigned char *ReadAll(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	unsigned char *bytes;
	long n;
	if (f == NULL)
	{
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	bytes = (unsigned char *)malloc((size_t)n);
	*size = fread(bytes, 1, (size_t)n, f);
	fclose(f);
	return bytes;
}

// A letter as the PS1's are drawn: '#' white face, 'o' black outline, '.' transparent.
static void Letter(const char *const *rows, int w, int h, unsigned char *rgba)
{
	for (int y = 0; y < h; y++)
	{
		for (int x = 0; x < w; x++)
		{
			unsigned char *t = &rgba[(y * w + x) * 4];
			char c = rows[y][x];
			t[0] = t[1] = t[2] = (unsigned char)(c == '#' ? 248 : 0);
			t[3] = (unsigned char)(c == '.' ? 0 : 255);
		}
	}
}

// The rebuilt pixel at (x, y) in texels of the letter (the margin added).
static const unsigned char *At(const unsigned char *rebuilt, int w, float x, float y)
{
	int px = (int)((x + NATIVE_FONT_MARGIN) * NATIVE_FONT_K);
	int py = (int)((y + NATIVE_FONT_MARGIN) * NATIVE_FONT_K);
	return &rebuilt[((size_t)py * (size_t)NATIVE_FONT_REBUILT_W(w) + (size_t)px) * 4];
}

static unsigned char s_rebuilt[NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * NATIVE_FONT_REBUILT_W(NATIVE_FONT_MAX_ICON) * 4];

int main(int argc, char **argv)
{
	static const char *const ell[] = {
	    "ooo.....",
	    "o#o.....",
	    "o#o.....",
	    "o#o.....",
	    "o#oooooo",
	    "o######o",
	    "oooooooo",
	};
	static const char *const steps[] = {
	    "##......",
	    "###.....",
	    "####....",
	    "#####...",
	    "######..",
	    "#######.",
	};
	unsigned char letter[NATIVE_FONT_MAX_ICON * NATIVE_FONT_MAX_ICON * 4];
	const char *font;
	int u, v;
	char error[128];
	(void)argc;
	(void)argv;

	// Off by default: nothing rebuilt, every letter the PS1's.
	NativeConfig_SetDefaults(&g_nativeConfig);
	EXPECT(g_nativeConfig.hdText == 0 && g_nativeConfig.font[0] == '\0');
	EXPECT(strcmp(g_nativeConfig.fontsDir, "fonts") == 0);
	EXPECT(NativeFont_Init() == 0);
	EXPECT(!NativeFont_Enabled());
	EXPECT(NativeFont_Icon(0, 0, 0, 0, 8, 8, 'A', &u, &v) == 0);
	EXPECT(s_textures == 0);

	// The launcher's keys.
	EXPECT(NativeConfig_ParseText(&g_nativeConfig, "[graphics]\nhd_text = 1\nfont = Crash-a-like.ttf\nfonts_dir = D:/CTR/fonts\n"));
	EXPECT(g_nativeConfig.hdText == 1);
	EXPECT(strcmp(g_nativeConfig.font, "Crash-a-like.ttf") == 0);
	EXPECT(strcmp(g_nativeConfig.fontsDir, "D:/CTR/fonts") == 0);

	// A guide that isn't there or isn't a font: HD text goes on with each letter's own shape.
	snprintf(g_nativeConfig.fontsDir, sizeof(g_nativeConfig.fontsDir), "%s", "no-such-folder");
	EXPECT(NativeFont_Init() == 1);
	EXPECT(NativeFont_Enabled() && !NativeFont_HasGuide());
	EXPECT(NativeFont_LoadGuide((const unsigned char *)"not a font at all", 17, error, sizeof(error)) == 0);
	EXPECT(!NativeFont_HasGuide());
	// HD assets are switched on apart from HD text.
	EXPECT(g_nativeConfig.hdAssets == 0);
	EXPECT(NativeFont_Icon(0, 0, 0, 0, 8, 8, NATIVE_FONT_ASSET, &u, &v) == 0);
	EXPECT(NativeConfig_ParseText(&g_nativeConfig, "[graphics]\nhd_assets = 1\n") && g_nativeConfig.hdAssets == 1);
	g_nativeConfig.hdAssets = 0;

	// Its own shape: the same colours where the texels are, smooth between them.
	Letter(ell, 8, 7, letter);
	EXPECT(NativeFont_Rebuild(letter, 8, 7, -1, s_rebuilt) == 1);
	EXPECT(At(s_rebuilt, 8, 1.5f, 2.5f)[3] >= 128 && At(s_rebuilt, 8, 1.5f, 2.5f)[0] == 248); // the face, white
	EXPECT(At(s_rebuilt, 8, 0.5f, 2.5f)[3] >= 128 && At(s_rebuilt, 8, 0.5f, 2.5f)[0] == 0);   // the outline, black
	EXPECT(At(s_rebuilt, 8, 6.0f, 1.5f)[3] < 128);                                             // outside, cut
	EXPECT(At(s_rebuilt, 8, -0.8f, 3.5f)[3] < 128);                                            // the margin, cut
	// A 1-texel stroke stays.
	EXPECT(At(s_rebuilt, 8, 1.5f, 1.5f)[3] >= 128);

	// Stair-steps become a slope: along the staircase's diagonal the edge sits between the corners, not on them.
	Letter(steps, 8, 6, letter);
	EXPECT(NativeFont_Rebuild(letter, 8, 6, -1, s_rebuilt) == 1);
	EXPECT(At(s_rebuilt, 8, 2.5f, 0.6f)[3] < 128);  // the step's outer corner is rounded off
	EXPECT(At(s_rebuilt, 8, 2.05f, 0.95f)[3] >= 128); // and its inner corner filled
	EXPECT(At(s_rebuilt, 8, 0.5f, 5.5f)[3] >= 128);
	EXPECT(At(s_rebuilt, 8, 7.5f, 0.5f)[3] < 128);

	// The game's side: an icon read from VRAM (4-bit, through its palette), rebuilt once, again when it changes.
	{
		const unsigned int tpage = 5 | (0 << 7); // page x 320, y 0, 4-bit
		const unsigned int clut = (0x20) | (480u << 6); // palette at (512, 480)
		s_vram[480][512 + 1] = 0x7fff; // white
		s_vram[480][512 + 2] = 0x8000; // black (bit 15 set: opaque)
		Letter(ell, 8, 7, letter);
		for (int y = 0; y < 7; y++)
		{
			for (int x = 0; x < 8; x++)
			{
				int index = letter[(y * 8 + x) * 4 + 3] == 0 ? 0 : (letter[(y * 8 + x) * 4] != 0 ? 1 : 2);
				int texU = 16 + x;
				s_vram[40 + y][320 + texU / 4] |= (unsigned short)(index << ((texU & 3) * 4));
			}
		}
		EXPECT(NativeFont_Icon(tpage, clut, 16, 40, 8, 7, 'L', &u, &v) == 1);
		EXPECT(s_textures == 1 && s_uploads == 1);
		EXPECT(u >= NATIVE_FONT_MARGIN + 0 && v >= NATIVE_FONT_MARGIN + 0 && u + 8 < NATIVE_FONT_UV_SIZE && v + 7 < NATIVE_FONT_UV_SIZE);
		{
			int u2, v2;
			EXPECT(NativeFont_Icon(tpage, clut, 16, 40, 8, 7, 'L', &u2, &v2) == 1);
			EXPECT(u2 == u && v2 == v && s_uploads == 1); // as it was: nothing to do
			s_vram[40][320 + 4] ^= 0x1;                   // the game puts other texels there
			EXPECT(NativeFont_Icon(tpage, clut, 16, 40, 8, 7, 'L', &u2, &v2) == 1);
			EXPECT(u2 == u && v2 == v && s_uploads == 2); // rebuilt in place
			EXPECT(NativeFont_Icon(tpage, clut, 24, 40, 8, 7, 'M', &u2, &v2) == 1);
			EXPECT(u2 > u && s_uploads == 3); // another icon, its own place
		}
		EXPECT(NativeFont_Icon(tpage, clut, 0, 0, NATIVE_FONT_MAX_ICON + 1, 4, -1, &u, &v) == 0); // too big: the PS1's
	}

	// The launcher's copy: a PNG.
	{
		char path[256];
		FILE *f;
		unsigned char head[24];
		snprintf(path, sizeof(path), "%s/native_font_test.png", argc > 1 ? argv[1] : ".");
		EXPECT(NativeFont_Rebuild(letter, 8, 7, -1, s_rebuilt) == 1);
		EXPECT(NativeFont_WritePng(path, s_rebuilt, NATIVE_FONT_REBUILT_W(8), NATIVE_FONT_REBUILT_W(7)) == 1);
		f = fopen(path, "rb");
		EXPECT(f != NULL);
		if (f != NULL)
		{
			EXPECT(fread(head, 1, sizeof(head), f) == sizeof(head));
			EXPECT(memcmp(head + 1, "PNG", 3) == 0 && memcmp(head + 12, "IHDR", 4) == 0);
			EXPECT(head[19] == NATIVE_FONT_REBUILT_W(8) && head[23] == NATIVE_FONT_REBUILT_W(7));
			fclose(f);
		}
	}

	// The built-in traced guide (Crash-a-Like): a letter takes its curves, its hole open, in the letter's colours.
	{
		static const char *const oh[] = {
		    "..............", "....oooooo....", "...o######o...", "..o###oo###o..", "..o##o..o##o..", ".o##o....o##o.",
		    ".o##o....o##o.", ".o##o....o##o.", ".o##o....o##o.", ".o##o....o##o.", "..o##o..o##o..", "..o###oo###o..",
		    "...o######o...", "....oooooo....", "..............",
		};
		Letter(oh, 14, 15, letter);
		// font = disc: the disc's own shape.
		snprintf(g_nativeConfig.font, sizeof(g_nativeConfig.font), "%s", "Disc");
		EXPECT(NativeFont_Init() == 1);
		EXPECT(NativeFont_Rebuild(letter, 14, 15, 'O', s_rebuilt) == 1);
		// No font picked: Crash-a-Like, the default look.
		g_nativeConfig.font[0] = '\0';
		EXPECT(NativeFont_Init() == 1);
		EXPECT(NativeFont_Rebuild(letter, 14, 15, 'O', s_rebuilt) == 2);
		// Picked: font = crash-a-like.
		snprintf(g_nativeConfig.font, sizeof(g_nativeConfig.font), "%s", "Crash-A-Like");
		EXPECT(NativeFont_Init() == 1);
		EXPECT(NativeFont_Rebuild(letter, 14, 15, 'O', s_rebuilt) == 2);
		EXPECT(At(s_rebuilt, 14, 7.0f, 7.5f)[3] < 128);                                              // its hole
		EXPECT(At(s_rebuilt, 14, 7.0f, 2.5f)[3] >= 128 && At(s_rebuilt, 14, 7.0f, 2.5f)[0] == 248); // its face (narrower than the disc box: the font's own shape)
		EXPECT(At(s_rebuilt, 14, 0.2f, 7.5f)[3] < 128);                                              // outside
		if (getenv("CTR_FONT_DUMP") != NULL)
		{
			static const char *const word = "ADVENTURE0123456789";
			char path[512];
			for (const char *c = word; *c != 0; c++)
			{
				NativeFont_Rebuild(letter, 14, 15, *c, s_rebuilt);
				snprintf(path, sizeof(path), "%s/traced-%c.png", getenv("CTR_FONT_DUMP"), *c);
				NativeFont_WritePng(path, s_rebuilt, NATIVE_FONT_REBUILT_W(14), NATIVE_FONT_REBUILT_W(15));
			}
		}
	}

	// The guide: every letter it has takes its curves; anything else keeps its own shape.
	font = FindFont();
	if (font == NULL)
	{
		printf("native_font_test: no TrueType font on this PC (set CTR_TEST_FONT), the guide not checked\n");
	}
	else
	{
		size_t size = 0;
		unsigned char *bytes = ReadAll(font, &size);
		EXPECT(bytes != NULL && NativeFont_LoadGuide(bytes, size, error, sizeof(error)) == 1);
		free(bytes);
		EXPECT(NativeFont_HasGuide());
		{
			// An 'O' as a PS1 font draws one: a face two texels thick in a one-texel outline.
			static const char *const oh[] = {
			    "..............", "....oooooo....", "...o######o...", "..o###oo###o..", "..o##o..o##o..", ".o##o....o##o.",
			    ".o##o....o##o.", ".o##o....o##o.", ".o##o....o##o.", ".o##o....o##o.", "..o##o..o##o..", "..o###oo###o..",
			    "...o######o...", "....oooooo....", "..............",
			};
			Letter(oh, 14, 15, letter);
			EXPECT(NativeFont_Rebuild(letter, 14, 15, 'O', s_rebuilt) == 2);
			EXPECT(At(s_rebuilt, 14, 7.0f, 7.5f)[3] < 128);   // its hole stays open
			EXPECT(At(s_rebuilt, 14, 2.5f, 7.5f)[3] >= 128);  // its side
			EXPECT(NativeFont_Rebuild(letter, 14, 15, 'I', s_rebuilt) == 2); // every letter the guide has takes its curves
			EXPECT(NativeFont_Rebuild(letter, 14, 15, -1, s_rebuilt) == 1);  // a button symbol keeps its own
			if (getenv("CTR_FONT_DUMP") != NULL)
			{
				char path[512];
				snprintf(path, sizeof(path), "%s/O-guided.png", getenv("CTR_FONT_DUMP"));
				NativeFont_Rebuild(letter, 14, 15, 'O', s_rebuilt);
				NativeFont_WritePng(path, s_rebuilt, NATIVE_FONT_REBUILT_W(14), NATIVE_FONT_REBUILT_W(15));
				snprintf(path, sizeof(path), "%s/O-own.png", getenv("CTR_FONT_DUMP"));
				NativeFont_Rebuild(letter, 14, 15, -1, s_rebuilt);
				NativeFont_WritePng(path, s_rebuilt, NATIVE_FONT_REBUILT_W(14), NATIVE_FONT_REBUILT_W(15));
			}
		}
	}

	NativeFont_Shutdown();
	EXPECT(!NativeFont_Enabled());

	if (s_failures != 0)
	{
		fprintf(stderr, "native_font_test: %d failed\n", s_failures);
		return 1;
	}
	printf("native_font_test: ok\n");
	return 0;
}
