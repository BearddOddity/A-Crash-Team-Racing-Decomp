#ifndef PLATFORM_NATIVE_HD_DRAW_H
#define PLATFORM_NATIVE_HD_DRAW_H

// Drawing an HD skin (native_hd_skins.h) in the game's frame. The game's renderer, where it would draw a racer's
// triangles, queues one draw here with what the GTE holds for that instance and links one small packet into its
// ordering table at the instance's depth: NATIVE_HD_DRAW_CODE in the packet's first word, the draw's number in
// its low 24 bits. When the GPU walks the table and meets it (native_gpu.c), the HD mesh is projected the way the
// GTE projects the original's vertices and drawn there, its triangles sorted back to front among themselves, with
// its own full-size textures. Only the PC port: the PS1 has no such packet (0xB3 is Psy-X's range).

#include <stdint.h>

struct NativeHdSkin;

#define NATIVE_HD_DRAW_CODE 0xB3u
#define NATIVE_HD_DRAW_PACKET_WORDS 2 // after the tag: the code word and a spare zero

// rt, tr: the instance's GTE rotation (4.12) and translation. scale: its model header's scale, which the original's
// vertices are divided by. h, ofx, ofy: the GTE's H and its 16.16 OFX/OFY. centerZ: where the mesh's bounds' center
// is in depth, as the GTE's SZ would hold it (0 to 0xffff), for its place in the ordering table. Returns the
// packet's code word, or 0 when nothing can be queued (no skin, a matrix the GPU can't use).
uint32_t NativeHdDraw_Queue(const struct NativeHdSkin *skin, int frame, const int16_t rt[9], const int32_t tr[3], const int16_t scale[3], int h,
                            int32_t ofx, int32_t ofy, int32_t *centerZ);

#endif
