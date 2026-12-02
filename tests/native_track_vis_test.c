// Track pieces hidden between shown pieces (include/platform/native_track_vis.h).
#include <platform/native_track_vis.h>

#include <stdio.h>
#include <string.h>

struct sData sdata_static; // common.h names it

static int failures;

#define CHECK(condition)                                                    \
	do                                                                      \
	{                                                                       \
		if (!(condition))                                                   \
		{                                                                   \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++;                                                     \
		}                                                                   \
	} while (0)

static void Show(int *visFaceList, u16 blockID)
{
	visFaceList[blockID >> 5] |= (int)(0x80000000u >> (blockID & 31));
}

int main(void)
{
	// Three pieces in a row along x (corners 0 1 / 2 3), the third on its own copies of the corners it shares.
	struct LevVertex vertices[10];
	struct QuadBlock blocks[3];
	int visFaceList[128];
	NativeTrackVis vis = {0};

	memset(vertices, 0, sizeof(vertices));
	memset(blocks, 0, sizeof(blocks));
	for (int x = 0; x < 3; x++)
	{
		vertices[2 * x].pos = (SVec3){(s16)(100 * x), 0, 0};
		vertices[(2 * x) + 1].pos = (SVec3){(s16)(100 * x), 0, 100};
	}
	vertices[6].pos = (SVec3){200, 0, 0};
	vertices[7].pos = (SVec3){200, 0, 100};
	vertices[8].pos = (SVec3){300, 0, 0};
	vertices[9].pos = (SVec3){300, 0, 100};
	for (int i = 0; i < 2; i++)
	{
		const u16 c[4] = {(u16)(2 * i), (u16)(2 * i + 2), (u16)(2 * i + 1), (u16)(2 * i + 3)};
		memcpy(blocks[i].index, c, sizeof(c));
	}
	{
		const u16 c[4] = {6, 8, 7, 9};
		memcpy(blocks[2].index, c, sizeof(c));
	}
	for (int i = 0; i < 3; i++)
	{
		blocks[i].blockID = (s16)(40 - i); // descending in a leaf, as the levels lay them out
	}

	CHECK(NativeTrackVis_For(&vis, blocks, vertices, 3));
	CHECK(vis.side[(4 * 0) + 1] == 1); // piece 0's edge 1-3 meets piece 1
	CHECK(vis.side[(4 * 1) + 3] == 0);
	CHECK(vis.side[(4 * 1) + 1] == 2); // met on copies of the corners
	CHECK(vis.side[(4 * 2) + 3] == 1);
	CHECK(vis.side[(4 * 0) + 0] == -1);

	// The middle piece hidden, both sides shown: filled.
	memset(visFaceList, 0, sizeof(visFaceList));
	Show(visFaceList, 40);
	Show(visFaceList, 38);
	CHECK(NativeTrackVis_BitShown(visFaceList, 40) && !NativeTrackVis_BitShown(visFaceList, 39));
	CHECK(NativeTrackVis_Fills(&vis, 1, visFaceList));
	// One side only (the edge of what the camera sees): left hidden.
	memset(visFaceList, 0, sizeof(visFaceList));
	Show(visFaceList, 40);
	CHECK(!NativeTrackVis_Fills(&vis, 1, visFaceList));
	CHECK(!NativeTrackVis_Fills(&vis, 2, visFaceList));
	CHECK(!NativeTrackVis_Fills(&vis, 3, visFaceList));

	// A piece drawn as a triangle (corners 2 and 3 on one spot) has no edge there.
	blocks[2].index[3] = 7;
	CHECK(NativeTrackVis_For(&vis, blocks, vertices, 3)); // the corners changed: found again
	CHECK(vis.side[(4 * 2) + 2] == -1);
	CHECK(vis.side[(4 * 2) + 3] == 1);

	free(vis.side);
	if (failures == 0)
	{
		printf("native track vis: ok\n");
	}
	return failures != 0;
}
