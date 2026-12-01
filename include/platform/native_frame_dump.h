#ifndef NATIVE_FRAME_DUMP_H
#define NATIVE_FRAME_DUMP_H

#include <macros.h>

// Frame dump (platform/native_frame_dump.c): one frame's picture as the window shows it and every GPU packet the game
// sent for it, to find a visual bug exactly. F12 dumps the next frame; --frame-dump-at N,M,... dumps those frames
// (counted from 0 as presented); --frame-dump-dir DIR (default debug/frames). Files: frame-NNNNNN.png and .txt.
#if defined(CTR_INTERNAL)
int NativeFrameDump_ConfigureFromArgs(int argc, char **argv);
void NativeFrameDump_Request(void);
void NativeFrameDump_Packet(const u32 *tag);
void NativeFrameDump_EndFrame(void);
// native_renderer.c: the presented picture (the window's viewport, before the swap), top row first, RGBA.
int NativeRenderer_ReadPresented(u8 **rgba, int *w, int *h);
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
#endif

#endif
