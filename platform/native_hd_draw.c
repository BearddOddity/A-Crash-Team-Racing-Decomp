// HD skins drawn in the game's frame (native_hd_draw.h). Built with native_gpu.c (main.c's one unit): it adds its
// triangles to the GPU's own vertex buffer and draw splits, so clipping, render scale, offscreen targets and the
// frame's later effects treat them like any other polygon.

#include "platform/native_hd_draw.h"
#include "platform/native_hd_skins.h"

#include <math.h>

extern s32 g_nativeGteWideX; // native_gte_core.c, built after this file

#define NATIVE_HD_DRAW_RECORDS 512 // a ring: the OT that names a draw is walked within the next two frames
#define NATIVE_HD_DRAW_TEXTURES 256

typedef struct
{
	const struct NativeHdSkin *skin;
	int frame;
	float m[3][3]; // view = m * model units + t
	float t[3];
	float h, ofx, ofy, wide;
} NativeHdDrawRecord;

typedef struct
{
	const struct NativeHdSkin *skin;
	int image;
	TextureID texture;
} NativeHdTextureSlot;

global_variable NativeHdDrawRecord s_hdRecords[NATIVE_HD_DRAW_RECORDS];
global_variable u32 s_hdNextRecord;
global_variable NativeHdTextureSlot s_hdTextures[NATIVE_HD_DRAW_TEXTURES];
global_variable int s_hdTextureCount;

// Per draw: each vertex on the screen, and each triangle's depth for the sort.
global_variable float s_hdScreen[NATIVE_HD_VERTICES_MAX * 3];
global_variable float s_hdTriDepth[NATIVE_HD_INDICES_MAX / 3];
global_variable u32 s_hdTriOrder[NATIVE_HD_INDICES_MAX / 3];
global_variable u16 s_hdTriDraw[NATIVE_HD_INDICES_MAX / 3];

uint32_t NativeHdDraw_Queue(const struct NativeHdSkin *skin, int frame, const int16_t rt[9], const int32_t tr[3], const int16_t scale[3], int h,
                            int32_t ofx, int32_t ofy, int32_t *centerZ)
{
	const u32 index = s_hdNextRecord % NATIVE_HD_DRAW_RECORDS;
	NativeHdDrawRecord *r = &s_hdRecords[index];

	if ((skin == NULL) || (skin->vertexCount == 0) || (h <= 0) || (scale[0] == 0) || (scale[1] == 0) || (scale[2] == 0) || (frame < 0) ||
	    (frame >= skin->frameCount))
	{
		return 0;
	}
	// The GTE sees an original vertex as (model units * 16384 / scale) on each axis and turns it with rt / 4096.
	for (int i = 0; i < 3; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			r->m[i][j] = (float)rt[i * 3 + j] * 4.0f / (float)scale[j];
		}
		r->t[i] = (float)tr[i];
	}
	r->skin = skin;
	r->frame = frame;
	r->h = (float)h;
	r->ofx = (float)ofx / 65536.0f;
	r->ofy = (float)ofy / 65536.0f;
	r->wide = (float)g_nativeGteWideX / 65536.0f;
	{
		float z = r->t[2];
		for (int j = 0; j < 3; j++)
		{
			z += r->m[2][j] * (skin->boundsMin[j] + skin->boundsMax[j]) * 0.5f;
		}
		*centerZ = (z <= 0.0f) ? 0 : (z >= 65535.0f) ? 0xffff : (int32_t)(z + 0.5f);
	}
	s_hdNextRecord++;
	return (NATIVE_HD_DRAW_CODE << 24) | index;
}

internal TextureID NativeHdDraw_Texture(const struct NativeHdSkin *skin, int image)
{
	const struct NativeHdImage *img;
	if ((image < 0) || (image >= skin->imageCount))
	{
		return NativeRenderer_GetWhiteTexture();
	}
	for (int i = 0; i < s_hdTextureCount; i++)
	{
		if ((s_hdTextures[i].skin == skin) && (s_hdTextures[i].image == image))
		{
			return s_hdTextures[i].texture;
		}
	}
	if (s_hdTextureCount >= NATIVE_HD_DRAW_TEXTURES)
	{
		return NativeRenderer_GetWhiteTexture();
	}
	img = &skin->images[image];
	s_hdTextures[s_hdTextureCount].skin = skin;
	s_hdTextures[s_hdTextureCount].image = image;
	s_hdTextures[s_hdTextureCount].texture = NativeRenderer_CreateHdTexture(img->rgba, img->width, img->height);
	return s_hdTextures[s_hdTextureCount++].texture;
}

// A draw split of HD triangles with one texture, as AddSplit makes one for the PS1's.
internal void NativeHdDraw_Split(TextureID texture)
{
	GPUDrawSplit *cur = &s_gpu.splits[s_gpu.splitIndex];
	GPUDrawSplit *split;

	if ((s_gpu.splitIndex > 0) && (cur->texFormat == TF_HD_RGBA) && (cur->textureId == texture) && (cur->drawPrimMode == s_gpu.drawPrimMode) &&
	    (cur->psxDrawMaskSet == s_gpu.psxDrawMaskSet) && (memcmp(&cur->drawenv.clip, &activeDrawEnv.clip, sizeof(cur->drawenv.clip)) == 0) &&
	    (cur->drawenv.dfe == activeDrawEnv.dfe) && (cur->hudOverlay == s_gpu.hudOverlay))
	{
		return;
	}
	cur->numVerts = s_gpu.vertexIndex - cur->startVertex;
	if (s_gpu.splitIndex + 1 >= MAX_DRAW_SPLITS)
	{
		NATIVE_GPU_ERROR("%s\n", "MAX_DRAW_SPLITS reached by an HD skin");
		return;
	}
	split = &s_gpu.splits[++s_gpu.splitIndex];
	memset(split, 0, sizeof(*split));
	split->blendMode = BM_NONE;
	split->texFormat = TF_HD_RGBA;
	split->textureId = texture;
	split->drawPrimMode = s_gpu.drawPrimMode;
	split->psxDrawMaskSet = s_gpu.psxDrawMaskSet;
	split->hudOverlay = s_gpu.hudOverlay;
	split->drawenv = activeDrawEnv;
	split->dispenv = activeDispEnv;
	split->debugText = "HD skin";
	split->startVertex = s_gpu.vertexIndex;
	split->numVerts = 0;
}

// u, v as two 16-bit halves of an 8.24 fixed-point number (the HD shader puts them back together).
internal void NativeHdDraw_PackUV(float value, s16 *hi, s16 *lo)
{
	s32 fixed;
	if (value < -127.0f)
	{
		value = -127.0f;
	}
	if (value > 127.0f)
	{
		value = 127.0f;
	}
	fixed = (s32)floorf(value * 16777216.0f + 0.5f);
	*hi = (s16)(fixed >> 16);
	*lo = (s16)(u16)(fixed & 0xffff);
}

internal int NativeHdDraw_CompareDepth(const void *a, const void *b)
{
	const float da = s_hdTriDepth[*(const u32 *)a];
	const float db = s_hdTriDepth[*(const u32 *)b];
	return (da < db) - (da > db); // the farthest first
}

internal u8 NativeHdDraw_Byte(float value)
{
	value = value * 255.0f + 0.5f;
	return (u8)((value <= 0.0f) ? 0.0f : (value >= 255.0f) ? 255.0f : value);
}

internal void NativeHdDraw_Run(u32 code)
{
	const NativeHdDrawRecord *r = &s_hdRecords[(code & 0xffffff) % NATIVE_HD_DRAW_RECORDS];
	const struct NativeHdSkin *skin = r->skin;
	const float *pos;
	const float nearZ = r->h * 0.5f;
	float ofsX, ofsY;
	u32 tris = 0;

	if (skin == NULL)
	{
		return;
	}
	pos = skin->positions + (size_t)r->frame * skin->vertexCount * 3;
	DrawEnvOffset(&ofsX, &ofsY);

	// Every vertex to the screen, as the GTE projects the original's (native_gte_core.c's RTPS, before rounding).
	for (u32 v = 0; v < skin->vertexCount; v++)
	{
		const float *p = pos + v * 3;
		float view[3];
		for (int i = 0; i < 3; i++)
		{
			view[i] = r->m[i][0] * p[0] + r->m[i][1] * p[1] + r->m[i][2] * p[2] + r->t[i];
		}
		s_hdScreen[v * 3 + 2] = view[2];
		if (view[2] > nearZ)
		{
			s_hdScreen[v * 3 + 0] = r->ofx + view[0] * r->h / view[2] * r->wide + ofsX;
			s_hdScreen[v * 3 + 1] = r->ofy + view[1] * r->h / view[2] + ofsY;
		}
	}

	// Triangles in front of the near plane, sorted back to front: the mesh is drawn in the PS1's painter's order.
	for (int d = 0; d < skin->drawCount; d++)
	{
		const struct NativeHdDraw *draw = &skin->draws[d];
		for (u32 t = 0; t < draw->indexCount / 3; t++)
		{
			const u32 *idx = skin->indices + draw->firstIndex + t * 3;
			const float z0 = s_hdScreen[idx[0] * 3 + 2], z1 = s_hdScreen[idx[1] * 3 + 2], z2 = s_hdScreen[idx[2] * 3 + 2];
			const u32 tri = (draw->firstIndex / 3) + t;
			if ((z0 <= nearZ) || (z1 <= nearZ) || (z2 <= nearZ))
			{
				continue;
			}
			s_hdTriDepth[tri] = z0 + z1 + z2;
			s_hdTriDraw[tri] = (u16)d;
			s_hdTriOrder[tris++] = tri;
		}
	}
	qsort(s_hdTriOrder, tris, sizeof(s_hdTriOrder[0]), NativeHdDraw_CompareDepth);

	for (u32 n = 0; n < tris; n++)
	{
		const u32 tri = s_hdTriOrder[n];
		const struct NativeHdDraw *draw = &skin->draws[s_hdTriDraw[tri]];
		const s8 mode = (draw->alphaMode == NATIVE_HD_ALPHA_OPAQUE) ? (s8)-1 : (s8)(draw->alphaCutoff * 127.0f);
		GrVertex *out;

		if (s_gpu.vertexIndex + 3 > (int)MAX_VERTEX_BUFFER_SIZE)
		{
			// A full buffer is drawn first, in order (DrawAllSplits keeps the splits' order).
			s_gpu.splits[s_gpu.splitIndex].numVerts = s_gpu.vertexIndex - s_gpu.splits[s_gpu.splitIndex].startVertex;
			DrawAllSplits();
		}
		NativeHdDraw_Split(NativeHdDraw_Texture(skin, draw->image));
		out = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		for (int k = 0; k < 3; k++)
		{
			const u32 v = skin->indices[tri * 3 + k];
			const float *c = skin->colors + v * 4;
			memset(&out[k], 0, sizeof(out[k]));
			NativeHdDraw_PackUV(skin->uvs[v * 2 + 0], &out[k].x, &out[k].page);
			NativeHdDraw_PackUV(skin->uvs[v * 2 + 1], &out[k].y, &out[k].clut);
			out[k].bright = 1;
			out[k].r = NativeHdDraw_Byte(c[0] * draw->color[0]);
			out[k].g = NativeHdDraw_Byte(c[1] * draw->color[1]);
			out[k].b = NativeHdDraw_Byte(c[2] * draw->color[2]);
			out[k].a = NativeHdDraw_Byte(c[3] * draw->color[3]);
			out[k].tcx = mode;
			out[k].fx = s_hdScreen[v * 3 + 0];
			out[k].fy = s_hdScreen[v * 3 + 1];
			out[k].fw = s_hdScreen[v * 3 + 2];
		}
		s_gpu.vertexIndex += 3;
	}
	// The OT walk closes this split (its numVerts); the next PS1 polygon starts one of its own (another format).
}
