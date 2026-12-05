// Frame dump: see include/platform/native_frame_dump.h. tools/frame_dump.py reads the packets; tools/visual_check.py
// compares the same replay frame at two settings.
#include "platform/native_frame_dump.h"

#if defined(CTR_INTERNAL)

#define NATIVE_FRAME_DUMP_MAX_AT 256

global_variable u32 s_frameDumpAt[NATIVE_FRAME_DUMP_MAX_AT];
global_variable int s_frameDumpAtCount;
global_variable char s_frameDumpDir[NATIVE_PERF_PATH_MAX] = "debug/frames";
global_variable u32 s_frameDumpFrame;    // frames presented so far
global_variable int s_frameDumpRequested; // F12
global_variable int s_frameDumpArmed;     // this frame is dumped
global_variable FILE *s_frameDumpPackets;
global_variable u32 s_frameDumpPacketCount;
global_variable FILE *s_frameDumpDrawn;
global_variable int s_frameDumpAllPieces; // --all-pieces

internal int NativeFrameDump_Wanted(u32 frame)
{
	if (s_frameDumpRequested)
	{
		return 1;
	}
	for (int i = 0; i < s_frameDumpAtCount; i++)
	{
		if (s_frameDumpAt[i] == frame)
		{
			return 1;
		}
	}
	return 0;
}

int NativeFrameDump_ConfigureFromArgs(int argc, char **argv)
{
	const char *dir = NativePerf_ArgValue(argc, argv, "--frame-dump-dir");
	const char *at = NativePerf_ArgValue(argc, argv, "--frame-dump-at");
	if (dir != NULL)
	{
		snprintf(s_frameDumpDir, sizeof(s_frameDumpDir), "%s", dir);
	}
	while ((at != NULL) && (*at != '\0') && (s_frameDumpAtCount < NATIVE_FRAME_DUMP_MAX_AT))
	{
		char *end;
		unsigned long n = strtoul(at, &end, 10);
		if (end == at)
		{
			Platform_Log("[CTR Frame Dump] --frame-dump-at wants frame numbers like 300,600: %s\n", at);
			return 1;
		}
		s_frameDumpAt[s_frameDumpAtCount++] = (u32)n;
		at = (*end == ',') ? end + 1 : end;
	}
	s_frameDumpAllPieces = NativePerf_ArgPresent(argc, argv, "--all-pieces");
	if (s_frameDumpAllPieces)
	{
		Platform_Log("[CTR Frame Dump] --all-pieces: the level's visibility bits are ignored\n");
	}
	s_frameDumpArmed = NativeFrameDump_Wanted(0);
	return 0;
}

int NativeFrameDump_AllPieces(void)
{
	return s_frameDumpAllPieces;
}

void NativeFrameDump_Request(void)
{
	s_frameDumpRequested = 1;
}

int NativeFrameDump_Armed(void)
{
	return s_frameDumpArmed;
}

void NativeFrameDump_Polygon(int count, const float *rx, const float *ry, const float *x, const float *y, unsigned flags)
{
	if (!s_frameDumpArmed)
	{
		return;
	}
	if (s_frameDumpDrawn == NULL)
	{
		char path[NATIVE_PERF_PATH_MAX + 32];
		if (!NativePerf_CreateDirs(s_frameDumpDir))
		{
			return;
		}
		snprintf(path, sizeof(path), "%s/frame-%06u-drawn.txt", s_frameDumpDir, s_frameDumpFrame);
		s_frameDumpDrawn = fopen(path, "w");
		if (s_frameDumpDrawn == NULL)
		{
			return;
		}
		fprintf(s_frameDumpDrawn, "# frame %u: packet count flags(1 grown 2 opaque 4 track/sky 8 precise, miss<<4, 128 sky) then x y per corner as "
		                          "given, then x y per corner as drawn (PS1 pixels from the display's corner)\n",
		        s_frameDumpFrame);
	}
	fprintf(s_frameDumpDrawn, "%u %d %u", (s_frameDumpPacketCount > 0) ? s_frameDumpPacketCount - 1 : 0, count, flags);
	for (int i = 0; i < count; i++)
	{
		fprintf(s_frameDumpDrawn, " %g %g", rx[i], ry[i]);
	}
	for (int i = 0; i < count; i++)
	{
		fprintf(s_frameDumpDrawn, " %.3f %.3f", x[i], y[i]);
	}
	fputc('\n', s_frameDumpDrawn);
}

// Every packet ParsePrimitive is given, in the order the GPU draws them: its code, length and words after the tag.
void NativeFrameDump_Packet(const u32 *tag)
{
	const P_TAG *p = (const P_TAG *)tag;
	const u32 *words = (const u32 *)&p->pad0;

	if (!s_frameDumpArmed)
	{
		return;
	}
	if (s_frameDumpPackets == NULL)
	{
		char path[NATIVE_PERF_PATH_MAX + 32];
		if (!NativePerf_CreateDirs(s_frameDumpDir))
		{
			Platform_Log("[CTR Frame Dump] can't make %s\n", s_frameDumpDir);
			s_frameDumpArmed = 0;
			return;
		}
		snprintf(path, sizeof(path), "%s/frame-%06u.txt", s_frameDumpDir, s_frameDumpFrame);
		s_frameDumpPackets = fopen(path, "w");
		if (s_frameDumpPackets == NULL)
		{
			s_frameDumpArmed = 0;
			return;
		}
		fprintf(s_frameDumpPackets, "# frame %u render_scale %d: index code len words (hex, as the PS1 GPU reads them)\n", s_frameDumpFrame,
		        g_nativeConfig.renderScale);
		s_frameDumpPacketCount = 0;
	}
	fprintf(s_frameDumpPackets, "%u %02x %u", s_frameDumpPacketCount++, p->code, (unsigned)p->len);
	for (u32 i = 0; i < p->len; i++)
	{
		fprintf(s_frameDumpPackets, " %08x", words[i]);
	}
	fputc('\n', s_frameDumpPackets);
}

// After the frame is presented, before the swap.
void NativeFrameDump_EndFrame(void)
{
	u32 grow[2 + NATIVE_PRECISE_MISS_COUNT] = {0};

	NativeGpu_TakeGrowStats(grow, (int)len(grow));
	if (s_frameDumpArmed)
	{
		char path[NATIVE_PERF_PATH_MAX + 32];
		u8 *rgba = NULL;
		int w = 0, h = 0;
		if (NativePerf_CreateDirs(s_frameDumpDir) && NativeRenderer_ReadPresented(&rgba, &w, &h))
		{
			snprintf(path, sizeof(path), "%s/frame-%06u.png", s_frameDumpDir, s_frameDumpFrame);
			if (NativeFont_WritePng(path, rgba, w, h))
			{
				Platform_Log("[CTR Frame Dump] %s (%dx%d, %u packets)\n", path, w, h, s_frameDumpPacketCount);
			}
		}
		free(rgba);
		// The slit mask and the picture before and after filling, with how the track's polygons fared.
		{
			char counts[256];
			snprintf(path, sizeof(path), "%s/frame-%06u", s_frameDumpDir, s_frameDumpFrame);
			snprintf(counts, sizeof(counts),
			         ", \"grow\": {\"tried\": %u, \"grown\": %u, \"found\": %u, \"nothing\": %u, \"crowded\": %u, \"anchor\": %u, "
			         "\"partial\": %u}, \"precise_overflow\": %u",
			         grow[0], grow[1], grow[2 + NATIVE_PRECISE_MISS_NONE], grow[2 + NATIVE_PRECISE_MISS_NOTHING], grow[2 + NATIVE_PRECISE_MISS_CROWDED],
			         grow[2 + NATIVE_PRECISE_MISS_ANCHOR], grow[2 + NATIVE_PRECISE_MISS_PARTIAL], NativeGte_PreciseOverflow());
			NativeRenderer_DumpSlits(path, counts);
		}
		if (s_frameDumpPackets != NULL)
		{
			fclose(s_frameDumpPackets);
			s_frameDumpPackets = NULL;
		}
		if (s_frameDumpDrawn != NULL)
		{
			fclose(s_frameDumpDrawn);
			s_frameDumpDrawn = NULL;
		}
		s_frameDumpRequested = 0;
	}
	s_frameDumpFrame++;
	s_frameDumpArmed = NativeFrameDump_Wanted(s_frameDumpFrame);
}

#endif
