#ifndef NATIVE_RENDERER_H
#define NATIVE_RENDERER_H

#include <platform/native_renderer_types.h>

int NativeRenderer_InitialiseRender(char *windowName, int width, int height, int fullscreen);
// The aspect the PSX frame is shown at (the window's own by default); bars fill the rest.
void NativeRenderer_SetAspect(int width, int height);
int NativeRenderer_InitialisePSX(void);
void NativeRenderer_Shutdown(void);
void NativeRenderer_ResetDevice(void);
void NativeRenderer_BeginScene(void);
void NativeRenderer_EndScene(void);
void NativeRenderer_EndGpuFrame(void);
void NativeRenderer_FinishGpuMeasurements(void);
void NativeRenderer_UpdateSwapIntervalState(int swapInterval);
void NativeRenderer_SwapWindow(void);
void NativeRenderer_StoreFrameBuffer(int x, int y, int w, int h);
void NativeRenderer_PresentVRAMDisplay(void);
void NativeRenderer_PresentVRAMRect(int x, int y, int w, int h);
int NativeRenderer_GetRenderScale(void);
// 1 when the 3D is drawn to a target bigger than the PS1's own (render_scale 2-8, or native).
int NativeRenderer_UsesMainTarget(void);
// Thin slits of sky between track pieces filled in the picture shown (fill_slits, only above the PS1's resolution).
int NativeRenderer_FillSlitsOn(void);
// 1 while HD text or HD assets is on: the frame is then drawn at least at the screen's size (render scale native).
// Not with the HUD overlay: the HUD is then drawn at the screen's size on its own and the 3D keeps its scale.
int NativeRenderer_HdAtScreenSize(void);
// HUD overlay ([graphics] hud_overlay): 1 while on. The GPU draws each HUD split (one it reached through the UI OT)
// a second time into the overlay: NativeRenderer_HudOverlayStartFrame before the frame's first one is drawn,
// then NativeRenderer_BeginHudOverlayDraw (0: not drawn there), NativeRenderer_SetHudOverlayBlendMode for its
// blend, NativeRenderer_EndHudOverlayDraw.
int NativeRenderer_HudOverlayOn(void);
void NativeRenderer_HudOverlayStartFrame(void);
int NativeRenderer_BeginHudOverlayDraw(BlendMode blendMode, const RECT16 *clip, const DISPENV *displayEnv);
void NativeRenderer_SetHudOverlayBlendMode(BlendMode blendMode);
void NativeRenderer_EndHudOverlayDraw(int psxDrawMaskSet);
void NativeRenderer_PresentMainTarget(void);
void NativeRenderer_SaveVRAM(const char *outputFileName, int x, int y, int width, int height, int readFromFramebuffer);
void NativeRenderer_Clear(int x, int y, int w, int h, u8 r, u8 g, u8 b);
void NativeRenderer_ClearVRAM(int x, int y, int w, int h, u8 r, u8 g, u8 b);
void NativeRenderer_CopyVRAM(u16 *src, int x, int y, int w, int h, int dstX, int dstY);
void NativeRenderer_ReadVRAM(u16 *dst, int x, int y, int dstW, int dstH);
void NativeRenderer_UpdateVRAM(void);
int NativeRenderer_GetVRAMStateSize(void);
int NativeRenderer_CaptureVRAMState(void *dst, int dstSize);
int NativeRenderer_RestoreVRAMState(const void *src, int srcSize);
TextureID NativeRenderer_GetVRAMTexture(void);
TextureID NativeRenderer_GetWhiteTexture(void);
TextureID NativeRenderer_CreateHdTexture(const unsigned char *rgba, int width, int height);
void NativeRenderer_SetBlendMode(BlendMode blendMode);
void NativeRenderer_SetStencilMode(int drawPrim);
void NativeRenderer_SetOffscreenState(const RECT16 *offscreenRect, int enable);
void NativeRenderer_SetProjection(const RECT16 *drawRect, const DISPENV *displayEnv, int offscreen);
void NativeRenderer_SetupClipMode(const RECT16 *clipRect, const DISPENV *displayEnv, int enable);
void NativeRenderer_SetTexture(TextureID texture, TexFormat texFormat);
void NativeRenderer_SetOverrideTextureSize(int width, int height);
void NativeRenderer_SetPSXTextureSemiTransPass(int pass);
void NativeRenderer_SetPSXTextureOutputSTP(int enabled);
void NativeRenderer_SetPSXDrawMaskSet(int maskSet);
void NativeRenderer_UpdateVertexBuffer(const GrVertex *vertices, int count);
void NativeRenderer_DrawTriangles(int startVertex, int triangles);
void NativeRenderer_PushDebugLabel(const char *label);
void NativeRenderer_PopDebugLabel(void);

// The shape the PSX frame is shown in (the window's at start, or 4:3 when widescreen is off).
void NativeRenderer_GetPresentAspect(int *width, int *height);

#endif
