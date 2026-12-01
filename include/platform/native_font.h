#ifndef NATIVE_FONT_H
#define NATIVE_FONT_H

// HD text (Graphics > HD text, off by default): the disc's own letters rebuilt at NATIVE_FONT_K times their size,
// so they look as they do on the PlayStation, the same shapes, colours and outline, only with smooth edges
// instead of square pixels. Every letter is read from the game's VRAM as the disc loaded it.
//
// How a letter is rebuilt (NativeFont_Rebuild): each texel stays a sharp square of its own colour; only the stair-steps
// of its silhouette and of its face's edge against the outline are cut into slopes (real corners stay square), then
// both edges are pulled toward Crash-a-Like's curves (the font traced from these letters: its flares and rounder
// bends, the letters' personality) as far as every texel keeps the side the disc has it, and the shape gets a soft
// alpha edge for the filtered atlas.
// By default every letter keeps the disc's own shape: the same texels and colours, edges smoothed, nothing drawn that
// the disc hasn't. Only when the player picks a guide font (font = crash-a-like for Crash-a-Like's letters traced into
// platform/native_font_traced.inc, or their own .ttf/.otf in fonts\) does every letter (0x21..0x7e) take its curves,
// fitted to the disc letter's fill, in its face colour with an outline as thick as the disc's. The HUD's art
// (game/DecalHUD.c, NATIVE_FONT_ASSET) is rebuilt the same own-shape way, only with HD assets (hd_assets) on.
//
// Generic on purpose: any 2D icon is rebuilt the same way, without a guide.
//
// The rebuilt icons share one atlas texture. The GPU packets carry 8-bit texture coordinates, so the atlas is
// NATIVE_FONT_UV_SIZE of them across, one per source texel, NATIVE_FONT_K pixels each
// (platform/native_gpu.c's DR_PSYX_TEX override, sampled at (uv + 0.5) / NATIVE_FONT_UV_SIZE).
//
// The core is kept free of SDL and game headers so tests can build it alone.

#include <stddef.h>

#define NATIVE_FONT_K          8   // atlas pixels per source texel
#define NATIVE_FONT_UV_SIZE    256 // texture coordinates across the atlas
#define NATIVE_FONT_ATLAS_PX   (NATIVE_FONT_UV_SIZE * NATIVE_FONT_K) // 2048
#define NATIVE_FONT_MAX_ICON   60  // the biggest icon side rebuilt, in texels
#define NATIVE_FONT_MARGIN     1   // texels rebuilt around an icon (its smooth edge reaches past it)
// guideChar for the HUD's art (DecalHUD): drawn only with HD assets on, never guided.
#define NATIVE_FONT_ASSET      (-2)
#define NATIVE_FONT_FIRST      0x21
#define NATIVE_FONT_LAST       0x7e
#define NATIVE_FONT_MAX_BYTES  (32u << 20) // a guide font file bigger than this is not read

// A rebuilt icon's pixels: ((w + 2 * MARGIN) * K) x ((h + 2 * MARGIN) * K), RGBA, alpha 128 at the edge.
#define NATIVE_FONT_REBUILT_W(w) (((w) + 2 * NATIVE_FONT_MARGIN) * NATIVE_FONT_K)

// Reads g_nativeConfig: HD text on or off, and its guide font (a file in fonts_dir, or a path). 1 when HD text is
// on. A guide that can't be read is said in the log and HD text goes on without it.
int NativeFont_Init(void);
void NativeFont_Shutdown(void);
int NativeFont_Enabled(void);

// The guide font from a file's bytes (kept by the caller while this runs). 1 when it is a font.
int NativeFont_LoadGuide(const unsigned char *ttf, size_t size, char *error, size_t errorBytes);
int NativeFont_HasGuide(void);

// Rebuilds one icon: src = w x h RGBA texels (alpha 0 = transparent, as the PS1's colour 0), guideChar = the letter it
// draws (0x21..0x7e) for the guide, else -1. dst = NATIVE_FONT_REBUILT_W(w) x NATIVE_FONT_REBUILT_W(h) RGBA.
// Returns 2 when the guide's curves were taken, 1 when the letter's own were.
int NativeFont_Rebuild(const unsigned char *src, int w, int h, int guideChar, unsigned char *dst);

// The game's side: the icon at (u0, v0), w x h texels of texture page tpage with palette clut, rebuilt (once, and
// again when its texels change) into the atlas. 1 with the atlas's texture coordinates of its texel (0, 0); 0 when
// the PS1's icon is drawn (HD text off, too big, the atlas full, no texture).
int NativeFont_Icon(unsigned int tpage, unsigned int clut, int u0, int v0, int w, int h, int guideChar, int *atlasU, int *atlasV);
// The atlas texture (made at the first icon).
unsigned int NativeFont_Texture(void);

// The rebuilt letters of one of the game's fonts for the launcher: fonts\hd\<font>\<hex byte>.png, written once a
// letter is rebuilt (again when it changes). fontType 0 big, 1 small, ...
void NativeFont_ExportLetter(int fontType, int c, int advance, int height, unsigned int tpage, unsigned int clut, int u0, int v0, int w, int h);

// An RGBA PNG (stored deflate: no zlib). 1 when written.
int NativeFont_WritePng(const char *path, const unsigned char *rgba, int w, int h);

// The renderer's side (platform/native_renderer.c): an empty RGBA atlas, drawn by the 32-bit shader with its alpha
// cut at 128, and a rectangle of it written.
unsigned int NativeRenderer_CreateFontTexture(int width, int height);
void NativeRenderer_UpdateFontTexture(unsigned int texture, int x, int y, int width, int height, const unsigned char *rgba);
// The VRAM as the game last wrote it (platform/native_renderer.c).
void NativeRenderer_ReadVRAM(unsigned short *dst, int x, int y, int dst_w, int dst_h);

#endif
