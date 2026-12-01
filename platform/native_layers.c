#include "platform/native_layers.h"

#include "platform/native_config.h"

// Where each phase's polygons start, one frame's worth per draw buffer (as NativeHud keeps its ranges).
#define NATIVE_LAYERS_MAX_MARKS 64

struct NativeLayerMark
{
	uintptr_t at;
	int layer;
};

static struct NativeLayerMark s_nativeLayerMarks[2][NATIVE_LAYERS_MAX_MARKS];
static int s_nativeLayerMarkCount[2];
static uintptr_t s_nativeLayerBase[2];
static uintptr_t s_nativeLayerEnd[2];
static int s_nativeLayerBuffer;

// 0 normal, 1 tint, 2.. one layer alone (s_nativeLayerSolo order), last: everything but the HUD.
static int s_nativeLayerView;
static unsigned s_nativeLayerHidden; // NativeLayers_HiddenMask, worked out once a frame
static const int s_nativeLayerSolo[] = {NATIVE_LAYER_HUD, NATIVE_LAYER_TRACK, NATIVE_LAYER_MODELS, NATIVE_LAYER_SKY, NATIVE_LAYER_EFFECTS};
#define NATIVE_LAYER_VIEW_COUNT (2 + (int)(sizeof(s_nativeLayerSolo) / sizeof(s_nativeLayerSolo[0])) + 1)

static const char *const s_nativeLayerNames[NATIVE_LAYER_COUNT] = {"effects", "hud", "track", "sky", "models"};
// Tint view: multiplies each corner's colour (128 = as is for textured polygons).
static const u8 s_nativeLayerTint[NATIVE_LAYER_COUNT][3] = {
    {255, 128, 255}, // effects: pink
    {255, 255, 64},  // hud: yellow
    {96, 255, 96},   // track: green
    {96, 160, 255},  // sky: blue
    {255, 96, 64},   // models: red
};

static unsigned NativeLayers_HiddenMask(void);

static struct PrimMem *NativeLayers_PrimMem(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	return ((gGT != NULL) && (gGT->backBuffer != NULL)) ? &gGT->backBuffer->primMem : NULL;
}

void NativeLayers_FrameStart(void)
{
	struct PrimMem *primMem = NativeLayers_PrimMem();
	const uintptr_t base = (primMem != NULL) ? (uintptr_t)primMem->start : 0;

	s_nativeLayerBuffer = (s_nativeLayerBase[0] == base) ? 0 : (s_nativeLayerBase[1] == base) ? 1 : (s_nativeLayerBase[0] == 0) ? 0 : 1;
	s_nativeLayerBase[s_nativeLayerBuffer] = base;
	s_nativeLayerEnd[s_nativeLayerBuffer] = (primMem != NULL) ? (uintptr_t)primMem->end : 0;
	s_nativeLayerMarkCount[s_nativeLayerBuffer] = 0;
	s_nativeLayerHidden = NativeLayers_HiddenMask();
}

void NativeLayers_Mark(int layer)
{
	struct PrimMem *primMem = NativeLayers_PrimMem();
	const int buffer = s_nativeLayerBuffer;
	int count = s_nativeLayerMarkCount[buffer];

	if ((primMem == NULL) || ((uintptr_t)primMem->start != s_nativeLayerBase[buffer]))
	{
		return;
	}

	const uintptr_t at = (uintptr_t)primMem->cursor;
	// No polygons since the last mark: it is replaced.
	if ((count > 0) && (s_nativeLayerMarks[buffer][count - 1].at == at))
	{
		s_nativeLayerMarks[buffer][count - 1].layer = layer;
		return;
	}
	if (count >= NATIVE_LAYERS_MAX_MARKS)
	{
		return;
	}
	s_nativeLayerMarks[buffer][count].at = at;
	s_nativeLayerMarks[buffer][count].layer = layer;
	s_nativeLayerMarkCount[buffer] = count + 1;
}

static unsigned NativeLayers_HiddenMask(void)
{
	unsigned mask = NativeLayers_ParseList(g_nativeConfig.hideLayers);
	const int solo = s_nativeLayerView - 2;

	if ((solo >= 0) && (solo < (int)(sizeof(s_nativeLayerSolo) / sizeof(s_nativeLayerSolo[0]))))
	{
		mask = ~(1u << s_nativeLayerSolo[solo]);
	}
	else if (s_nativeLayerView == NATIVE_LAYER_VIEW_COUNT - 1)
	{
		mask |= 1u << NATIVE_LAYER_HUD;
	}
	return mask & ((1u << NATIVE_LAYER_COUNT) - 1);
}

int NativeLayers_Active(void)
{
	return (s_nativeLayerView != 0) || (g_nativeConfig.hideLayers[0] != '\0');
}

int NativeLayers_Of(const void *packet, int inUi)
{
	const uintptr_t at = (uintptr_t)packet;

	if (inUi)
	{
		return NATIVE_LAYER_HUD;
	}
	for (int buffer = 0; buffer < 2; buffer++)
	{
		if ((at < s_nativeLayerBase[buffer]) || (at >= s_nativeLayerEnd[buffer]))
		{
			continue;
		}
		// The last mark at or before the packet; before the first one: drawn by game logic, before the frame.
		int layer = NATIVE_LAYER_EFFECTS;
		for (int i = 0; i < s_nativeLayerMarkCount[buffer]; i++)
		{
			if (s_nativeLayerMarks[buffer][i].at > at)
			{
				break;
			}
			layer = s_nativeLayerMarks[buffer][i].layer;
		}
		return layer;
	}
	return NATIVE_LAYER_EFFECTS;
}

void NativeLayers_Apply(int layer, GrVertex *vertices, int count)
{
	if ((layer < 0) || (layer >= NATIVE_LAYER_COUNT) || (count <= 0))
	{
		return;
	}
	if ((s_nativeLayerHidden >> layer) & 1)
	{
		// ponytail: zero-size triangles draw nothing and keep the vertex/split bookkeeping as it is.
		for (int i = 1; i < count; i++)
		{
			vertices[i].x = vertices[0].x;
			vertices[i].y = vertices[0].y;
			vertices[i].fx = vertices[0].fx;
			vertices[i].fy = vertices[0].fy;
			vertices[i].fw = vertices[0].fw;
		}
		return;
	}
	if (s_nativeLayerView == 1)
	{
		const u8 *tint = s_nativeLayerTint[layer];
		for (int i = 0; i < count; i++)
		{
			vertices[i].r = (u8)((vertices[i].r * tint[0]) / 255);
			vertices[i].g = (u8)((vertices[i].g * tint[1]) / 255);
			vertices[i].b = (u8)((vertices[i].b * tint[2]) / 255);
		}
	}
}

void NativeLayers_CycleView(void)
{
	s_nativeLayerView = (s_nativeLayerView + 1) % NATIVE_LAYER_VIEW_COUNT;
	s_nativeLayerHidden = NativeLayers_HiddenMask();
	if (s_nativeLayerView == 0)
	{
		Platform_LogWarn("[CTR Native] layers: normal\n");
	}
	else if (s_nativeLayerView == 1)
	{
		Platform_LogWarn("[CTR Native] layers: tinted (hud yellow, track green, sky blue, models red, effects pink)\n");
	}
	else if (s_nativeLayerView == NATIVE_LAYER_VIEW_COUNT - 1)
	{
		Platform_LogWarn("[CTR Native] layers: no hud\n");
	}
	else
	{
		Platform_LogWarn("[CTR Native] layers: %s only\n", s_nativeLayerNames[s_nativeLayerSolo[s_nativeLayerView - 2]]);
	}
}

const char *NativeLayers_Name(int layer)
{
	return ((layer >= 0) && (layer < NATIVE_LAYER_COUNT)) ? s_nativeLayerNames[layer] : "?";
}

unsigned NativeLayers_ParseList(const char *list)
{
	unsigned mask = 0;

	while ((list != NULL) && (*list != '\0'))
	{
		while ((*list == ',') || (*list == ' ') || (*list == '\t'))
		{
			list++;
		}
		const char *start = list;
		while ((*list != '\0') && (*list != ',') && (*list != ' ') && (*list != '\t'))
		{
			list++;
		}
		const size_t length = (size_t)(list - start);
		for (int layer = 0; (length > 0) && (layer < NATIVE_LAYER_COUNT); layer++)
		{
			const char *name = s_nativeLayerNames[layer];
			size_t i = 0;
			while ((i < length) && (name[i] != '\0') && (((start[i] | 0x20)) == name[i]))
			{
				i++;
			}
			if ((i == length) && (name[i] == '\0'))
			{
				mask |= 1u << layer;
			}
		}
	}
	return mask;
}
