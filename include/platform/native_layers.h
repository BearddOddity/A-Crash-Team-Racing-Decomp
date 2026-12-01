#ifndef PLATFORM_NATIVE_LAYERS_H
#define PLATFORM_NATIVE_LAYERS_H

// Render layers: every polygon of a frame belongs to one layer (the HUD, the track, the sky, the models: karts and
// objects, the effects: weather, particles), so each can be seen, hidden or tinted on its own (for mods and to
// find what drew what). Off by default: with no layer hidden and no view picked the frame is drawn as the disc does.
//
// How a polygon's layer is known, without changing the game: the game makes its polygons one after the other in the
// frame's polygon memory, a phase at a time (MainFrame_RenderFrame). NATIVE_LAYER_MARK(layer) at the top of a phase
// notes where its polygons start. Anything the walk reaches through the HUD's own list (the UI OT) is the HUD.

enum NativeLayer
{
	NATIVE_LAYER_EFFECTS, // weather, particles, stars, confetti, fades, and what game logic drew before the frame
	NATIVE_LAYER_HUD,
	NATIVE_LAYER_TRACK,
	NATIVE_LAYER_SKY,
	NATIVE_LAYER_MODELS, // karts, characters and objects (RenderBucket), tires, shadows
	NATIVE_LAYER_COUNT
};

#ifdef CTR_NATIVE
#define NATIVE_LAYER_MARK(layer) NativeLayers_Mark(layer)
#else
#define NATIVE_LAYER_MARK(layer) ((void)0)
#endif

// Game side: at the frame's start, and at each phase.
void NativeLayers_FrameStart(void);
void NativeLayers_Mark(int layer);

// GPU side. NativeLayers_Active: 0 while every layer is drawn as is (the GPU then skips the rest).
int NativeLayers_Active(void);
// The layer of the packet at `packet`, `inUi` = 1 once the walk is in the HUD's list.
int NativeLayers_Of(const void *packet, int inUi);
// The packet's corners, vertices[0..count): hidden (made zero size) or tinted as the current view says.
#ifdef CTR_NATIVE
#include "platform/native_renderer_types.h"
void NativeLayers_Apply(int layer, GrVertex *vertices, int count);
#endif

// Debug key (F6): normal -> tint each layer -> each layer alone -> no HUD -> normal.
void NativeLayers_CycleView(void);
// "hud,sky" -> the bits of those layers. Unknown names are skipped.
unsigned NativeLayers_ParseList(const char *list);
const char *NativeLayers_Name(int layer);

#endif
