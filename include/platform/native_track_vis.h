#ifndef PLATFORM_NATIVE_TRACK_VIS_H
#define PLATFORM_NATIVE_TRACK_VIS_H

#include <common.h>

#include <stdlib.h>
#include <string.h>

// Track pieces the level's visibility data hides between pieces it shows (beard 2026-12-02: a crack up Tiny Arena's
// banked wall, two ramp pieces switched off while the pieces on both sides of them were drawn; the PS1 shows the
// same crack). Each piece (QuadBlock) has one visibility bit per camera spot (visFaceList, by blockID). A hidden
// piece with shown pieces across two or more of its edges is a hole in a surface that is on the screen, so it is
// drawn too (platform/native_extras.c, only at more pixels than the PS1's).

typedef struct
{
	const struct QuadBlock *blocks;
	const struct LevVertex *vertices;
	int count;
	u32 check;
	// side[4 * i + e]: the piece across piece i's edge e (corners 0-1, 1-3, 3-2, 2-0 of the grid 0 4 1 / 5 6 7 /
	// 2 8 3), -1 for none. Pieces meet where their corners' positions match.
	s32 *side;
} NativeTrackVis;

typedef struct
{
	s16 key[6];
	s32 slot; // 4 * piece + edge
} NativeTrackVisEdge;

static inline int NativeTrackVis_EdgeOrder(const void *a, const void *b)
{
	const NativeTrackVisEdge *x = (const NativeTrackVisEdge *)a, *y = (const NativeTrackVisEdge *)b;
	for (int i = 0; i < 6; i++)
	{
		if (x->key[i] != y->key[i])
		{
			return (x->key[i] < y->key[i]) ? -1 : 1;
		}
	}
	return (x->slot > y->slot) - (x->slot < y->slot);
}

// The piece's visibility bit as the draw loops read it (Ovr226_800a0f0c / 800a0f34).
static inline int NativeTrackVis_BitShown(const int *visFaceList, u16 blockID)
{
	return (s32)((u32)visFaceList[(blockID >> 5) & 0x7f] << (blockID & 0x1f)) < 0;
}

// Tells this level's pieces apart from the last level's at the same address.
static inline u32 NativeTrackVis_Check(const struct QuadBlock *blocks, const struct LevVertex *vertices, int count)
{
	// ponytail: the first and last pieces' corners only; a new level matching them all at the same address still
	// gets the old edges (a hash of every piece if that ever shows).
	u32 h = (u32)count;
	for (int c = 0; c < 4; c++)
	{
		const struct LevVertex *a = &vertices[blocks[0].index[c]], *b = &vertices[blocks[count - 1].index[c]];
		h = (h * 31u) ^ (u16)a->pos.x ^ ((u32)(u16)a->pos.y << 8) ^ ((u32)(u16)a->pos.z << 16);
		h = (h * 31u) ^ (u16)b->pos.x ^ ((u32)(u16)b->pos.y << 8) ^ ((u32)(u16)b->pos.z << 16);
	}
	return h;
}

// Finds which piece is across each edge, once per level. 0 when it can't (no memory).
static inline int NativeTrackVis_For(NativeTrackVis *vis, const struct QuadBlock *blocks, const struct LevVertex *vertices, int count)
{
	static const u8 corner[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
	NativeTrackVisEdge *edges;
	u32 check;
	int n = 0;

	if ((blocks == NULL) || (vertices == NULL) || (count <= 0))
	{
		return 0;
	}
	check = NativeTrackVis_Check(blocks, vertices, count);
	if ((vis->side != NULL) && (vis->blocks == blocks) && (vis->vertices == vertices) && (vis->count == count) && (vis->check == check))
	{
		return 1;
	}
	free(vis->side);
	vis->side = (s32 *)malloc(sizeof(s32) * 4 * (size_t)count);
	edges = (NativeTrackVisEdge *)malloc(sizeof(NativeTrackVisEdge) * 4 * (size_t)count);
	if ((vis->side == NULL) || (edges == NULL))
	{
		free(vis->side);
		free(edges);
		vis->side = NULL;
		return 0;
	}
	for (int i = 0; i < count; i++)
	{
		for (int e = 0; e < 4; e++)
		{
			const SVec3 *a = &vertices[blocks[i].index[corner[e][0]]].pos, *b = &vertices[blocks[i].index[corner[e][1]]].pos;
			const s16 pa[3] = {a->x, a->y, a->z}, pb[3] = {b->x, b->y, b->z};
			int order = 0;

			vis->side[(4 * i) + e] = -1;
			for (int k = 0; (k < 3) && (order == 0); k++)
			{
				order = (pa[k] > pb[k]) - (pa[k] < pb[k]);
			}
			if (order == 0)
			{
				continue; // both corners on one spot (a piece drawn as a triangle): no edge
			}
			for (int k = 0; k < 3; k++)
			{
				edges[n].key[k] = (order < 0) ? pa[k] : pb[k];
				edges[n].key[k + 3] = (order < 0) ? pb[k] : pa[k];
			}
			edges[n++].slot = (4 * i) + e;
		}
	}
	qsort(edges, (size_t)n, sizeof(*edges), NativeTrackVis_EdgeOrder);
	for (int run = 0; run < n;)
	{
		int end = run + 1;
		while ((end < n) && (memcmp(edges[run].key, edges[end].key, sizeof(edges[run].key)) == 0))
		{
			end++;
		}
		// Each edge in the run takes the next one round from another piece.
		for (int j = run; j < end; j++)
		{
			for (int s = 1; s < end - run; s++)
			{
				const NativeTrackVisEdge *other = &edges[run + ((j - run + s) % (end - run))];
				if ((other->slot / 4) != (edges[j].slot / 4))
				{
					vis->side[edges[j].slot] = other->slot / 4;
					break;
				}
			}
		}
		run = end;
	}
	free(edges);
	vis->blocks = blocks;
	vis->vertices = vertices;
	vis->count = count;
	vis->check = check;
	return 1;
}

// 1 when piece i, hidden by its own bit, has shown pieces across two or more of its edges.
static inline int NativeTrackVis_Fills(const NativeTrackVis *vis, int i, const int *visFaceList)
{
	int shown = 0;

	if ((vis->side == NULL) || (i < 0) || (i >= vis->count))
	{
		return 0;
	}
	for (int e = 0; e < 4; e++)
	{
		const s32 other = vis->side[(4 * i) + e];
		shown += (other >= 0) && NativeTrackVis_BitShown(visFaceList, (u16)vis->blocks[other].blockID);
	}
	return shown >= 2;
}

#endif
