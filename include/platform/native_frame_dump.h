#ifndef NATIVE_FRAME_DUMP_H
#define NATIVE_FRAME_DUMP_H

#include <macros.h>

// Frame dump (platform/native_frame_dump.c): one frame's picture as the window shows it and every GPU packet the game
// sent for it, to find a visual bug exactly. F12 dumps the next frame; --frame-dump-at N,M,... dumps those frames
// (counted from 0 as presented); --frame-dump-dir DIR (default debug/frames). Files: frame-NNNNNN.png and .txt, and
// while slits are filled frame-NNNNNN-mask.png, -scene.png, -filled.png and .json, and every polygon as drawn in
// frame-NNNNNN-drawn.txt (tools/debug/crack_check.py reads them).
#if defined(CTR_INTERNAL)
int NativeFrameDump_ConfigureFromArgs(int argc, char **argv);
void NativeFrameDump_Request(void);
void NativeFrameDump_Packet(const u32 *tag);
void NativeFrameDump_EndFrame(void);
// 1 while this frame is being dumped.
int NativeFrameDump_Armed(void);
// --all-pieces: every track piece the view reaches is drawn, the level's visibility bits ignored, to tell a piece
// the level hides from a gap between drawn pieces (tools/debug/crack_check.py, compared with a run without it).
int NativeFrameDump_AllPieces(void);
// A track piece the level's draw loops reach (226_00_DrawLevelOvr1P.c), to frame-NNNNNN-pieces.txt: its index and
// block ID, its visibility bit, whether the hidden-piece rule fills it, whether it is drawn, and how many of its
// edges have a neighbour shown, a neighbour hidden, or no neighbour. A drawn piece's prims start at cursor (prim
// memory); each polygon in frame-NNNNNN-drawn.txt names the piece its packet lies in (-1 none).
void NativeFrameDump_Piece(const void *cursor, int piece, int blockID, int bit, int fill, int drawn, int shownSides, int hiddenSides,
                           int lonelySides);
// A polygon as drawn (native_gpu.c), to frame-NNNNNN-drawn.txt: the packet it came from, its corners as the game
// gave them (rx, ry) and as placed (x, y: precise and grown), in PS1 pixels from the display's corner, and flags
// (1 grown, 2 opaque, 4 track or sky, 8 precise, NativePreciseMiss << 4, 128 sky).
void NativeFrameDump_Polygon(int count, const float *rx, const float *ry, const float *x, const float *y, unsigned flags);
// native_renderer.c: the presented picture (the window's viewport, before the swap), top row first, RGBA.
int NativeRenderer_ReadPresented(u8 **rgba, int *w, int *h);
// native_renderer.c: the slit mask and the picture before and after filling slits, as <base>-mask.png,
// -scene.png, -filled.png and <base>.json (with `counts`, more JSON members, appended). 1 when written.
int NativeRenderer_DumpSlits(const char *base, const char *counts);
// native_gpu.c: opaque track and sky polygons that could grow since the last call (tried, grown, then how each
// lookup of their corners went, NativePreciseMiss's order), counted again from 0.
int NativeGpu_TakeGrowStats(u32 *out, int count);
#else
static inline int NativeFrameDump_ConfigureFromArgs(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return 0;
}
static inline void NativeFrameDump_Request(void)
{
}
static inline void NativeFrameDump_Packet(const u32 *tag)
{
	(void)tag;
}
static inline void NativeFrameDump_EndFrame(void)
{
}
static inline int NativeFrameDump_Armed(void)
{
	return 0;
}
static inline int NativeFrameDump_AllPieces(void)
{
	return 0;
}
static inline void NativeFrameDump_Piece(const void *cursor, int piece, int blockID, int bit, int fill, int drawn, int shownSides,
                                         int hiddenSides, int lonelySides)
{
}
#endif

#endif
