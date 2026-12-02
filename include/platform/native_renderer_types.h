/*
 * Derived from REDRIVER2/PsyCross MIT source:
 * externals/PsyCross/include/PsyX/PsyX_render.h
 * See THIRD_PARTY_NOTICES.md for copyright and license details.
 */

#ifndef NATIVE_RENDERER_TYPES_H
#define NATIVE_RENDERER_TYPES_H

#include <macros.h>
#include <psx/libgte.h>
#include <psx/libgpu.h>

#define LUT_WIDTH              (256)
#define LUT_HEIGHT             (256)

#define VRAM_WIDTH             (1024)
#define VRAM_HEIGHT            (512)

#define TPAGE_WIDTH            (256)
#define TPAGE_HEIGHT           (256)

#define MAX_VERTEX_BUFFER_SIZE (1u << 16)

typedef struct
{
	s16 x, y, page, clut;

	u8 u, v, bright, dither;
	u8 r, g, b, a;

	// uvClamp 1: the polygon's texture is read only from its own texels, uvMin..uvMax (a grown polygon, below).
	// hud 1: a HUD polygon (the track map, icons, letters): its cut-out edges keep the PS1's texel steps, never the
	// HD curve (GPU_SMOOTH_EDGE_FUNC) that rounds a wheel's outline.
	s8 tcx, tcy, uvClamp, hud;

	// No vertex wobble / no texture warping (native_precise.h): the corner's screen position before the GTE
	// rounded it and its depth. fw 0: x and y are used; below 0: fx and fy, drawn flat; above 0: fx and fy,
	// with the texture laid on in perspective at depth fw.
	float fx, fy, fw;

	// A grown corner (NativeGpu_Grow): how far its texture coordinates moved with it, so the texture stays put.
	float du, dv;
	u8 uvMin[2], uvMax[2];
} GrVertex;

CTR_STATIC_ASSERT(sizeof(GrVertex) == 44);

typedef enum
{
	a_position,
	a_texcoord,
	a_color,
	a_extra,
	a_precise,
	a_uvshift,
	a_uvlimits,
} ShaderAttrib;

typedef enum
{
	BM_NONE,
	BM_AVERAGE,
	BM_ADD,
	BM_SUBTRACT,
	BM_ADD_QUATER_SOURCE
} BlendMode;

typedef enum
{
	TF_4_BIT,
	TF_8_BIT,
	TF_16_BIT,

	TF_32_BIT_RGBA,

	TF_HD_RGBA // an HD skin's own texture (native_hd_draw.c): uv 0-1, the screen position and depth in a_precise
} TexFormat;

typedef u32 TextureID;
typedef u32 ShaderID;

#endif
