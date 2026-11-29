#ifndef NATIVE_FONT_H
#define NATIVE_FONT_H

// Vector font (Graphics > In-game font, off by default): the game's text drawn from a TrueType or OpenType font
// the player puts in the data folder's fonts\ folder, sharp at any resolution, in place of the PlayStation's
// bitmap letters. Only how text looks changes: every letter keeps the PS1's place, width and colours, and the
// button symbols, accents and kana stay the disc's own. No font ships with the game (bring your own, as the disc).
//
// The letters are rendered once, at start, into a signed distance field atlas (stb_truetype): 16 x 16 cells, one
// per byte, the PS1 font's ASCII range 0x21..0x7e in use. The GPU packets that draw them carry 8-bit texture
// coordinates, so a cell is NATIVE_FONT_UV_CELL of them and the whole atlas NATIVE_FONT_UV_SIZE
// (platform/native_gpu.c's DR_PSYX_TEX override texture, sampled at (uv + 0.5) / NATIVE_FONT_UV_SIZE).
//
// Kept free of SDL and game headers so tests can build it alone.

#include <stddef.h>

#define NATIVE_FONT_CELLS     16
#define NATIVE_FONT_UV_CELL   15
#define NATIVE_FONT_UV_SIZE   (NATIVE_FONT_CELLS * NATIVE_FONT_UV_CELL) // 240
#define NATIVE_FONT_PX_PER_UV 4
#define NATIVE_FONT_CELL_PX   (NATIVE_FONT_UV_CELL * NATIVE_FONT_PX_PER_UV) // 60
#define NATIVE_FONT_ATLAS_PX  (NATIVE_FONT_UV_SIZE * NATIVE_FONT_PX_PER_UV) // 960
#define NATIVE_FONT_FIRST     0x21
#define NATIVE_FONT_LAST      0x7e
#define NATIVE_FONT_MAX_BYTES (32u << 20) // a font file bigger than this is not read

// The SDF's values (0..255): 128 is the letter's edge; the outline reaches NATIVE_FONT_OUTLINE outside it.
#define NATIVE_FONT_EDGE    128
#define NATIVE_FONT_OUTLINE 64

// Reads g_nativeConfig's font (a file in fonts_dir, or a path) and builds the atlas. 1 when the font is in use;
// 0 when none is set or it can't be read (the PS1 letters stay, said in the log).
int NativeFont_Init(void);
// Builds the atlas from a font file's bytes (kept by the caller while this runs). 1 on success.
int NativeFont_Build(const unsigned char *ttf, size_t size, char *error, size_t errorBytes);
void NativeFont_Shutdown(void);

// 1 when byte c (a letter, digit or sign of the PS1 font) is drawn from the vector font.
int NativeFont_HasGlyph(int c);
// The atlas's top-left texture coordinate for byte c (NATIVE_FONT_UV_CELL square).
void NativeFont_CellUV(int c, int *u, int *v);
// The atlas (NATIVE_FONT_ATLAS_PX square, one SDF byte a pixel), NULL with no font.
const unsigned char *NativeFont_Atlas(void);
// The renderer's texture of the atlas, made the first time it is asked for; 0 with no font.
unsigned int NativeFont_Texture(void);

// The renderer's side (platform/native_renderer.c): an RGBA texture, white with the SDF as alpha, drawn by the
// 32-bit shader as letters with a black outline.
unsigned int NativeRenderer_CreateFontTexture(const unsigned char *sdf, int width, int height);

#endif
