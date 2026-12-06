/*
 * Derived from REDRIVER2/PsyCross MIT source:
 * externals/PsyCross/src/render/PsyX_render.cpp
 * See THIRD_PARTY_NOTICES.md for copyright and license details.
 */

#include <macros.h>
#include "platform/native_renderer_types.h"
#include <SDL3/SDL.h>

#include "platform/native_gpu.h"
#include "platform/native_glad.h"
#include "platform/native_log.h"
#include "platform/native_perf.h"
#include "platform/native_config.h"
#include "platform/native_renderer.h"

#include <assert.h>
#include <string.h>

#ifdef _WIN32
#include "platform/native_win32.h"

__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;

#endif // def WIN32

#define VRAM_FORMAT          GL_RG
// NOTE(penta3): VRAM holds packed 16-bit PSX pixels as two bytes (R=low,
// G=high), uploaded as GL_RG + GL_UNSIGNED_BYTE. RG8 is the faithful storage:
// 2 bytes/texel = real PS1's 1MB VRAM, vs RG32F's 8 bytes/texel (4MB). With
// NEAREST sampling RG8 returns byte/255 exactly, identical to what the shader
// got from RG32F, so CLUT/texture-page reconstruction is unchanged.
#define VRAM_INTERNAL_FORMAT GL_RG8

extern SDL_Window *g_window;

#define NATIVE_RENDERER_LOG(fmt, ...)   Platform_Log("[CTR Renderer] " fmt, __VA_ARGS__)
#define NATIVE_RENDERER_ERROR(fmt, ...) Platform_LogError("[CTR Renderer] [%s] - " fmt, __func__, __VA_ARGS__)

#define MAX_NUM_VERTEX_BUFFERS          (2)
#define PSX_SCREEN_ASPECT               (240.0f / 320.0f) // PSX screen is mapped always to this aspect

#if defined(CTR_INTERNAL)
#ifndef GL_TIME_ELAPSED
#define GL_TIME_ELAPSED 0x88BF
#endif
#define NATIVE_GPU_TIMER_QUERY_COUNT 8

struct NativeGpuTimerQuery
{
	GLuint id;
	u32 frameIndex;
	b32 pending;
};

global_variable struct NativeGpuTimerQuery s_gpuTimerQueries[NATIVE_GPU_TIMER_QUERY_COUNT];
global_variable u32 s_gpuTimerFrameIndex;
global_variable s32 s_gpuTimerNextQuery;
global_variable b32 s_gpuTimerSupported;
global_variable b32 s_gpuTimerActive;
#endif

global_variable BlendMode s_previousBlendMode = BM_NONE;
global_variable int s_previousDepthMode = 0;
global_variable int s_previousStencilMode = 0;
global_variable int s_previousScissorState = 0;
global_variable int s_previousOffscreenState = 0;
global_variable RECT16 s_previousOffscreen = {0, 0, 0, 0};

global_variable ShaderID s_previousShader = (ShaderID)-1;

global_variable TextureID s_rgLutTexture = (TextureID)-1;
// NOTE(penta3): Single persistent VRAM texture, matching real PS1's single
// 1MB VRAM. PS1 page-flips two windows *inside* one VRAM; it never keeps two
// full copies. The old double buffer existed only to orphan the texture on the
// per-frame full re-upload, which no longer happens (we upload dirty rects).
#define NATIVE_VRAM_DIRTY_RECT_CAP 128
#define NATIVE_VRAM_TILE_SIZE      8
#define NATIVE_VRAM_TILE_COLS      (VRAM_WIDTH / NATIVE_VRAM_TILE_SIZE)
#define NATIVE_VRAM_TILE_ROWS      (VRAM_HEIGHT / NATIVE_VRAM_TILE_SIZE)
#define NATIVE_VRAM_TILE_COUNT     (NATIVE_VRAM_TILE_COLS * NATIVE_VRAM_TILE_ROWS)
#define NATIVE_VRAM_TILE_WORDS     (NATIVE_VRAM_TILE_COUNT / 32)

// NOTE(aalhendi): Native splits PS1 VRAM between a CPU mirror and one packed
// GPU texture. CPU writes are uploaded before GPU reads; GPU-newer tiles are
// resolved into the CPU mirror only when game code reads those VRAM regions.
struct NativeVramState
{
	TextureID texture;
	u16 cpuPixels[VRAM_WIDTH * VRAM_HEIGHT];
	RECT16 cpuDirtyRects[NATIVE_VRAM_DIRTY_RECT_CAP];
	u32 gpuNewerTiles[NATIVE_VRAM_TILE_WORDS];
	s32 cpuDirtyRectCount;
};

global_variable struct NativeVramState s_vram;

struct NativeRenderTarget
{
	TextureID texture;
	GLuint framebuffer;
	GLuint stencilBuffer;
	s32 width;
	s32 height;
};

global_variable struct NativeRenderTarget s_mainRenderTarget;
// Internal resolution: the main target is the PS1 display size times g_nativeConfig.renderScale (1 = the
// PlayStation's own). s_boundScaleX/Y are the scale of the framebuffer drawn to now: scissor and clear boxes
// are given in PS1 display pixels and are multiplied by it. s_presentMainTarget: the frame being presented is the
// main target at that scale, not its PS1-sized VRAM copy.
// With render_scale = native (0) the main target is the size the frame is shown at instead, so the scale is a
// fraction and differs across and down: s_boundScaleX and s_boundScaleY.
global_variable float s_boundScaleX = 1.0f;
global_variable float s_boundScaleY = 1.0f;
global_variable int s_presentMainTarget = 0;
global_variable struct NativeRenderTarget s_offscreenRenderTarget;

// HUD overlay ([graphics] hud_overlay, off by default). The HUD (what the GPU walk reaches through the HUD's own
// list, the UI OT) is drawn a second time into s_hudOverlayTarget, the size of the picture on the screen, and laid
// over the 3D when the frame is shown: the 3D keeps its render scale, the HUD is sharp at any. The main target
// still gets the HUD as before, so the VRAM copy the game reads back (screen copies, loading screens) is the
// PS1's; what is shown is s_hudWorldTarget, the main target as it was just before the frame's first HUD draw.
global_variable struct NativeRenderTarget s_hudOverlayTarget;
global_variable struct NativeRenderTarget s_hudWorldTarget;
global_variable int s_hudOverlayFrame; // 1 once this frame's HUD has started: s_hudWorldTarget + overlay are shown

// Slits of sky (NativeRenderer_FillSlits). While on, the main target has a second colour attachment, the slit mask:
// for each pixel the mark of what drew it last (native_gpu.c's NativeGpu_MarkSlits: 1 sky, 2..254 a track piece,
// 255 anything else, 0 nothing marked). s_slitMaskFramebuffer: the framebuffer it is attached to, 0 none.
global_variable GLuint s_slitMaskTexture;
global_variable s32 s_slitMaskWidth;
global_variable s32 s_slitMaskHeight;
global_variable GLuint s_slitMaskFramebuffer;
global_variable struct NativeRenderTarget s_slitFilledTarget;
global_variable GLuint s_slitFillShader;
global_variable GLint s_slitFillTexelLoc = -1;
global_variable GLint s_slitFillReachLoc = -1;
global_variable GLint s_slitFillReachBlackLoc = -1;
global_variable GLint s_slitFillReachGroundLoc = -1;
// The picture being presented: the main target (s_hudWorldTarget with the HUD overlay), slits filled.
global_variable const struct NativeRenderTarget *s_shownTarget;
// The frame dump's look at the last slit fill (NativeRenderer_DumpSlits): the picture it was given, whether it
// filled it, and the PS1 display size it covered.
global_variable const struct NativeRenderTarget *s_slitDumpSource;
global_variable int s_slitDumpFilled;
global_variable int s_slitDumpPsxW;
global_variable int s_slitDumpPsxH;
global_variable GLuint s_hudCompositeShader;
global_variable GLint s_hudCompositeGammaLoc = -1;

global_variable TextureID s_whiteTexture = (TextureID)-1;
global_variable TextureID s_lastBoundTexture = (TextureID)-1;

TextureID NativeRenderer_GetVRAMTexture(void)
{
	return s_vram.texture;
}

TextureID NativeRenderer_GetWhiteTexture(void)
{
	return s_whiteTexture;
}

// An HD skin's own texture (native_hd_draw.c): full size, repeating, mipmapped. The white texture when it can't be
// made.
TextureID NativeRenderer_CreateHdTexture(const unsigned char *rgba, int width, int height)
{
	TextureID texture = 0;
	if ((rgba == NULL) || (width <= 0) || (height <= 0))
	{
		return s_whiteTexture;
	}
	glGenTextures(1, &texture);
	if (texture == 0)
	{
		return s_whiteTexture;
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	glGenerateMipmap(GL_TEXTURE_2D);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glBindTexture(GL_TEXTURE_2D, (s_lastBoundTexture == (TextureID)-1) ? 0 : s_lastBoundTexture);
	return texture;
}

int g_windowWidth = 0;
int g_windowHeight = 0;

global_variable int s_presentAspectW = 4;
global_variable int s_presentAspectH = 3;
global_variable SDL_Rect s_presentViewport = {0, 0, 0, 0};

int g_dbg_wireframeMode = 0;
int g_dbg_texturelessMode = 0;

int g_cfg_bilinearFiltering = 0;

// NOTE(aalhendi): Pack native RGBA render targets into the persistent RG8 VRAM
// texture on the GPU instead of a GPU-to-CPU-to-GPU round trip.
global_variable GLuint s_packShader = 0;
global_variable GLint s_packFlipYLoc = -1;
global_variable GLuint s_presentVramShader = 0;
global_variable GLint s_presentVramSourceRectLoc = -1;
global_variable GLuint s_vramQuadVAO = 0;
global_variable GLuint s_vramQuadVBO = 0;

internal int NativeRenderer_InitialiseGLContext(char *windowName, int fullscreen);
internal int NativeRenderer_InitialiseGLExt(void);
internal void NativeRenderer_DestroyTexture(TextureID texture);
internal void NativeRenderer_SetScissorState(int enable);
internal void NativeRenderer_EnableDepth(int enable);
internal void NativeRenderer_SetViewPort(int x, int y, int width, int height);
internal void NativeRenderer_SetPresentationAspect(int width, int height);
internal void NativeRenderer_UpdatePresentationViewport(void);
internal void NativeRenderer_ClearPresentationBars(void);
internal void NativeRenderer_SetWireframe(int enable);
internal void NativeRenderer_InitRenderTarget(struct NativeRenderTarget *target);
internal void NativeRenderer_DestroyRenderTarget(struct NativeRenderTarget *target);
internal void NativeRenderer_EnsureRenderTarget(struct NativeRenderTarget *target, int width, int height);
internal void NativeRenderer_BindMainRenderTarget(void);
internal void NativeRenderer_DrawVRAMRegion(int x, int y, int width, int height);
internal void NativeRenderer_LoadRenderTargetFromVRAM(struct NativeRenderTarget *target, int x, int y);
internal void NativeRenderer_AttachSlitMask(void);
internal void NativeRenderer_ClearSlitMask(void);
internal void NativeRenderer_DestroyPostFx(void);
#if defined(CTR_INTERNAL)
internal void NativeRenderer_ResolveGpuMeasurements(b32 waitForResults);
#endif

global_variable GLuint s_glVertexArray[2];
global_variable GLuint s_glVertexBuffer[2];
global_variable int s_curVertexBuffer = 0;
global_variable int s_boundVertexBuffer = -1;

global_variable GLuint s_glVramFramebuffer;
// 1 once OpenGL's functions are loaded (gladLoadGL): before that every gl* pointer is NULL, so a window or a driver
// that failed (no OpenGL 3.3) must not reach a gl* call on its way out (NativeRenderer_Shutdown).
global_variable int s_glLoaded;


internal int NativeRenderer_InitialiseGLContext(char *windowName, int fullscreen)
{
	SDL_WindowFlags windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;

	if (g_nativeConfig.hidden)
	{
		windowFlags |= SDL_WINDOW_HIDDEN;
	}
	else if (fullscreen)
	{
		windowFlags |= SDL_WINDOW_FULLSCREEN;
	}

	g_window = SDL_CreateWindow(windowName, g_windowWidth, g_windowHeight, windowFlags);

	if (g_window == NULL)
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to initialise SDL window!");
		return 0;
	}

	int major_version = 3;
	int minor_version = 3;
	int profile = SDL_GL_CONTEXT_PROFILE_CORE;

	// find best OpenGL version
	do
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major_version);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor_version);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, profile);

		if (SDL_GL_CreateContext(g_window))
		{
			break;
		}

		minor_version--;

	} while (minor_version >= 0);

	if (minor_version == -1)
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to initialise - OpenGL 3.x is not supported. Please update video drivers.");
		return 0;
	}

	return 1;
}

internal int NativeRenderer_InitialiseGLExt(void)
{
	GLenum err = gladLoadGL();

	if (err == 0)
	{
		return 0;
	}
	s_glLoaded = 1;

	const char *rend = (const char *)glGetString(GL_RENDERER);
	const char *vendor = (const char *)glGetString(GL_VENDOR);
	NATIVE_RENDERER_LOG("*Video adapter: %s by %s\n", rend, vendor);

	const char *versionStr = (const char *)glGetString(GL_VERSION);
	NATIVE_RENDERER_LOG("*OpenGL version: %s\n", versionStr);

	const char *glslVersionStr = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
	NATIVE_RENDERER_LOG("*GLSL version: %s\n", glslVersionStr);

	return 1;
}

int NativeRenderer_InitialiseRender(char *windowName, int width, int height, int fullscreen)
{
	g_windowWidth = width;
	g_windowHeight = height;
	NativeRenderer_SetPresentationAspect(width, height);

	// Due to debugging in fullscreen
	SDL_SetHint(SDL_HINT_WINDOW_ALLOW_TOPMOST, "0");
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 1);

	if (!NativeRenderer_InitialiseGLContext(windowName, fullscreen))
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to Initialise GL Context!");
		return 0;
	}

	if (!NativeRenderer_InitialiseGLExt())
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to Intialise GL extensions");
		return 0;
	}

	return 1;
}

void NativeRenderer_Shutdown(void)
{
	// The window or OpenGL 3.3 failed (Platform_Init's way out, exit 22 NO-WINDOW): nothing was made, and the gl*
	// pointers are NULL. Calling them crashed the game there instead of saying NO-WINDOW.
	if (!s_glLoaded)
	{
		return;
	}
	s_glLoaded = 0;
	glDeleteVertexArrays(2, s_glVertexArray);
	glDeleteBuffers(2, s_glVertexBuffer);

	NativeRenderer_DestroyRenderTarget(&s_mainRenderTarget);
	NativeRenderer_DestroyRenderTarget(&s_offscreenRenderTarget);
	if (s_slitFilledTarget.framebuffer != 0)
	{
		NativeRenderer_DestroyRenderTarget(&s_slitFilledTarget);
		glDeleteProgram(s_slitFillShader);
	}
	glDeleteTextures(1, &s_slitMaskTexture);
	if (s_hudOverlayTarget.framebuffer != 0)
	{
		NativeRenderer_DestroyRenderTarget(&s_hudOverlayTarget);
		NativeRenderer_DestroyRenderTarget(&s_hudWorldTarget);
	}
	glDeleteFramebuffers(1, &s_glVramFramebuffer);

	NativeRenderer_DestroyTexture(s_vram.texture);

	NativeRenderer_DestroyTexture(s_whiteTexture);
	NativeRenderer_DestroyTexture(s_rgLutTexture);
	glDeleteProgram(s_packShader);
	NativeRenderer_DestroyPostFx();
	glDeleteProgram(s_presentVramShader);
	glDeleteVertexArrays(1, &s_vramQuadVAO);
	glDeleteBuffers(1, &s_vramQuadVBO);
}

#if defined(CTR_INTERNAL)
internal void NativeRenderer_ResolveGpuMeasurements(b32 waitForResults)
{
	for (s32 i = 0; i < NATIVE_GPU_TIMER_QUERY_COUNT; i++)
	{
		struct NativeGpuTimerQuery *query = &s_gpuTimerQueries[i];
		if (!query->pending)
		{
			continue;
		}

		GLint available = 0;
		if (!waitForResults)
		{
			glGetQueryObjectiv(query->id, GL_QUERY_RESULT_AVAILABLE, &available);
			if (!available)
			{
				continue;
			}
		}

		GLuint elapsedNanoseconds;
		glGetQueryObjectuiv(query->id, GL_QUERY_RESULT, &elapsedNanoseconds);
		NativePerf_RecordGpuFrame(query->frameIndex, (f64)elapsedNanoseconds / 1000000.0);
		query->pending = false;
	}
}
#endif

void NativeRenderer_UpdateSwapIntervalState(int swapInterval)
{
	// VSync on = plain swap interval 1: every frame waits for the monitor's refresh,
	// so no tear line ever shows. Adaptive (-1) tore on any late frame.
	static int s_swapInterval = -2;
	const int want = (swapInterval != 0) ? 1 : 0;

	if (want == s_swapInterval)
	{
		return;
	}
	s_swapInterval = want;
	SDL_GL_SetSwapInterval(want);
}

void NativeRenderer_BeginScene(void)
{
#if defined(CTR_INTERNAL)
	NativeRenderer_ResolveGpuMeasurements(false);
	const u32 gpuFrameIndex = s_gpuTimerFrameIndex++;
	if (s_gpuTimerSupported && NativePerf_IsEnabled())
	{
		struct NativeGpuTimerQuery *query = &s_gpuTimerQueries[s_gpuTimerNextQuery];
		if (!query->pending)
		{
			query->frameIndex = gpuFrameIndex;
			query->pending = true;
			glBeginQuery(GL_TIME_ELAPSED, query->id);
			s_gpuTimerActive = true;
			s_gpuTimerNextQuery = (s_gpuTimerNextQuery + 1) % NATIVE_GPU_TIMER_QUERY_COUNT;
		}
	}
#endif

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_RENDERER_BEGIN_SCENE);
	s_lastBoundTexture = 0;

	NativeRenderer_UpdatePresentationViewport();
	NativeRenderer_ClearPresentationBars();
	NativeRenderer_BindMainRenderTarget();

	NativeRenderer_UpdateVRAM();
	if (!activeDrawEnv.isbg)
	{
		NativeRenderer_LoadRenderTargetFromVRAM(&s_mainRenderTarget, activeDispEnv.disp.x, activeDispEnv.disp.y);
	}
	else
	{
		glClear(GL_STENCIL_BUFFER_BIT);
	}
	if (s_slitMaskFramebuffer != 0)
	{
		glDisable(GL_SCISSOR_TEST);
		NativeRenderer_ClearSlitMask();
		if (s_previousScissorState)
		{
			glEnable(GL_SCISSOR_TEST);
		}
	}
	NativeRenderer_SetViewPort(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height);

	s_hudOverlayFrame = 0;
	if (NativeRenderer_HudOverlayOn())
	{
		if (s_hudOverlayTarget.framebuffer == 0)
		{
			NativeRenderer_InitRenderTarget(&s_hudOverlayTarget);
			NativeRenderer_InitRenderTarget(&s_hudWorldTarget);
		}
		NativeRenderer_EnsureRenderTarget(&s_hudOverlayTarget, s_presentViewport.w, s_presentViewport.h);
		glBindFramebuffer(GL_FRAMEBUFFER, s_hudOverlayTarget.framebuffer);
		NativeRenderer_SetScissorState(0);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	}

	if (g_dbg_wireframeMode)
	{
		NativeRenderer_SetWireframe(1);

		glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	NativePerf_EndScope(NATIVE_PERF_BUCKET_RENDERER_BEGIN_SCENE);
}

void NativeRenderer_EndGpuFrame(void)
{
#if defined(CTR_INTERNAL)
	if (s_gpuTimerActive)
	{
		glEndQuery(GL_TIME_ELAPSED);
		s_gpuTimerActive = false;
	}
#endif
}

void NativeRenderer_FinishGpuMeasurements(void)
{
#if defined(CTR_INTERNAL)
	NativeRenderer_EndGpuFrame();
	if (!s_gpuTimerSupported)
	{
		return;
	}

	NativeRenderer_ResolveGpuMeasurements(true);
	for (s32 i = 0; i < NATIVE_GPU_TIMER_QUERY_COUNT; i++)
	{
		glDeleteQueries(1, &s_gpuTimerQueries[i].id);
	}
	SDL_memset(s_gpuTimerQueries, 0, sizeof(s_gpuTimerQueries));
	s_gpuTimerSupported = false;
#endif
}

void NativeRenderer_EndScene(void)
{
	if (s_previousOffscreenState)
	{
		NativeRenderer_SetOffscreenState(&s_previousOffscreen, 0);
	}

	if (g_dbg_wireframeMode)
	{
		NativeRenderer_SetWireframe(0);
	}

	glBindVertexArray(0);
}

//----------------------------------------------------------------------------------------

global_variable u8 rgLUT[LUT_WIDTH * LUT_HEIGHT * sizeof(u32)];

internal int NativeRenderer_IntAbs(int value)
{
	return value < 0 ? -value : value;
}

internal int NativeRenderer_GCD(int a, int b)
{
	a = NativeRenderer_IntAbs(a);
	b = NativeRenderer_IntAbs(b);

	while (b != 0)
	{
		int t = a % b;
		a = b;
		b = t;
	}

	return a;
}

internal void NativeRenderer_SetPresentationAspect(int width, int height)
{
	const int divisor = NativeRenderer_GCD(width, height);

	if ((width <= 0) || (height <= 0) || (divisor <= 0))
	{
		return;
	}

	s_presentAspectW = width / divisor;
	s_presentAspectH = height / divisor;
}

void NativeRenderer_GetPresentAspect(int *width, int *height)
{
	*width = s_presentAspectW;
	*height = s_presentAspectH;
}

void NativeRenderer_SetAspect(int width, int height)
{
	NativeRenderer_SetPresentationAspect(width, height);
	NativeRenderer_UpdatePresentationViewport();
}

internal void NativeRenderer_UpdatePresentationViewport(void)
{
	if ((g_windowWidth <= 0) || (g_windowHeight <= 0) || (s_presentAspectW <= 0) || (s_presentAspectH <= 0))
	{
		s_presentViewport.x = 0;
		s_presentViewport.y = 0;
		s_presentViewport.w = g_windowWidth;
		s_presentViewport.h = g_windowHeight;
		return;
	}

	int viewportW = g_windowWidth;
	int viewportH = (viewportW * s_presentAspectH) / s_presentAspectW;

	if (viewportH > g_windowHeight)
	{
		viewportH = g_windowHeight;
		viewportW = (viewportH * s_presentAspectW) / s_presentAspectH;
	}

	if (g_nativeConfig.integerScale)
	{
		// Whole PSX lines per frame line: every scanline the same height. Rule (beard 2026-12-01): resolution
		// buys clarity, never scale. So whole lines only where they fill the window exactly (1080 on 216 lines);
		// anywhere else the picture fills the window without them, never zoomed or cut (the race's 216 lines at
		// 1440 once took 7x and cut the timer's top and the map's side). Tube TV draws its own TV around the
		// picture: the whole scale that fits inside.
		const int lines = (activeDispEnv.disp.h > 0) ? activeDispEnv.disp.h : 240;
		const int scale = viewportH / lines;

		if ((scale >= 1) && ((g_nativeConfig.crt == NATIVE_CRT_TRUE) || (scale * lines == viewportH)))
		{
			viewportH = scale * lines;
			viewportW = (viewportH * s_presentAspectW) / s_presentAspectH;
		}
	}

	if (viewportW < 1)
	{
		viewportW = 1;
	}
	if (viewportH < 1)
	{
		viewportH = 1;
	}

	s_presentViewport.w = viewportW;
	s_presentViewport.h = viewportH;
	s_presentViewport.x = (g_windowWidth - viewportW) / 2;
	s_presentViewport.y = (g_windowHeight - viewportH) / 2;
}

internal void NativeRenderer_InitRenderTarget(struct NativeRenderTarget *target)
{
	target->texture = (TextureID)-1;
	glGenTextures(1, &target->texture);
	glBindTexture(GL_TEXTURE_2D, target->texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);

	glGenRenderbuffers(1, &target->stencilBuffer);
	glBindRenderbuffer(GL_RENDERBUFFER, target->stencilBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, 1, 1);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	glGenFramebuffers(1, &target->framebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, target->stencilBuffer);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		NATIVE_RENDERER_ERROR("%s\n", "failed to create RGBA/stencil render target");
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

internal void NativeRenderer_DestroyRenderTarget(struct NativeRenderTarget *target)
{
	if (target->framebuffer == s_slitMaskFramebuffer)
	{
		s_slitMaskFramebuffer = 0;
	}
	glDeleteFramebuffers(1, &target->framebuffer);
	glDeleteRenderbuffers(1, &target->stencilBuffer);
	NativeRenderer_DestroyTexture(target->texture);
	SDL_memset(target, 0, sizeof(*target));
	target->texture = (TextureID)-1;
}

internal void NativeRenderer_EnsureRenderTarget(struct NativeRenderTarget *target, int width, int height)
{
	if (width < 1)
	{
		width = 1;
	}
	if (height < 1)
	{
		height = 1;
	}

	if ((target->width == width) && (target->height == height))
	{
		return;
	}

	glBindTexture(GL_TEXTURE_2D, target->texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);

	glBindRenderbuffer(GL_RENDERBUFFER, target->stencilBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, width, height);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	target->width = width;
	target->height = height;
	s_lastBoundTexture = (TextureID)-1;
}

int NativeRenderer_FillSlitsOn(void)
{
	return g_nativeConfig.fillSlits && NativeRenderer_UsesMainTarget();
}

// The slit mask on the main target (bound) while slits are filled, its size; off: taken off again.
internal void NativeRenderer_AttachSlitMask(void)
{
	const GLenum buffers[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};

	if (!NativeRenderer_FillSlitsOn())
	{
		if (s_slitMaskFramebuffer != 0)
		{
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
			glDrawBuffers(1, buffers);
			s_slitMaskFramebuffer = 0;
		}
		return;
	}
	if (s_slitMaskTexture == 0)
	{
		glGenTextures(1, &s_slitMaskTexture);
		glBindTexture(GL_TEXTURE_2D, s_slitMaskTexture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		s_lastBoundTexture = (TextureID)-1;
	}
	if ((s_slitMaskWidth != s_mainRenderTarget.width) || (s_slitMaskHeight != s_mainRenderTarget.height))
	{
		glBindTexture(GL_TEXTURE_2D, s_slitMaskTexture);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, s_mainRenderTarget.width, s_mainRenderTarget.height, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
		glBindTexture(GL_TEXTURE_2D, 0);
		s_lastBoundTexture = (TextureID)-1;
		s_slitMaskWidth = s_mainRenderTarget.width;
		s_slitMaskHeight = s_mainRenderTarget.height;
		s_slitMaskFramebuffer = 0;
	}
	if (s_slitMaskFramebuffer != s_mainRenderTarget.framebuffer)
	{
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, s_slitMaskTexture, 0);
		glDrawBuffers(2, buffers);
		s_slitMaskFramebuffer = s_mainRenderTarget.framebuffer;
	}
}

// A clear of the main target's colour clears the slit mask too (to its clear colour's red): back to nothing marked.
internal void NativeRenderer_ClearSlitMask(void)
{
	const GLfloat nothing[4] = {0.0f, 0.0f, 0.0f, 0.0f};

	if (s_slitMaskFramebuffer != 0)
	{
		glClearBufferfv(GL_COLOR, 1, nothing);
	}
}

internal void NativeRenderer_BindMainRenderTarget(void)
{
	int width = activeDispEnv.disp.w;
	int height = activeDispEnv.disp.h;
	if ((width <= 0) || (height <= 0))
	{
		width = activeDrawEnv.clip.w;
		height = activeDrawEnv.clip.h;
	}

	int targetW = width * NativeRenderer_GetRenderScale();
	int targetH = height * NativeRenderer_GetRenderScale();
	if ((g_nativeConfig.renderScale == 0) || NativeRenderer_HdAtScreenSize())
	{
		// Native: as many pixels as the frame covers on the screen, never fewer than the PS1's (or the render
		// scale's, when it gives more).
		targetW = (s_presentViewport.w > targetW) ? s_presentViewport.w : targetW;
		targetH = (s_presentViewport.h > targetH) ? s_presentViewport.h : targetH;
	}
	NativeRenderer_EnsureRenderTarget(&s_mainRenderTarget, targetW, targetH);
	glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	NativeRenderer_AttachSlitMask();
	s_boundScaleX = (float)s_mainRenderTarget.width / (float)width;
	s_boundScaleY = (float)s_mainRenderTarget.height / (float)height;
}

int NativeRenderer_GetRenderScale(void)
{
	return g_nativeConfig.renderScale > 1 ? g_nativeConfig.renderScale : 1;
}

// HD text and HD assets are drawn at the screen's own size whatever the render scale: drawn into a smaller frame
// and blown up to the window, they would be pixelated again, the more the bigger the screen.
int NativeRenderer_HdAtScreenSize(void)
{
	return (g_nativeConfig.hdText || g_nativeConfig.hdAssets) && !NativeRenderer_HudOverlayOn();
}

int NativeRenderer_UsesMainTarget(void)
{
	return (g_nativeConfig.renderScale > 1) || (g_nativeConfig.renderScale == 0) || NativeRenderer_HdAtScreenSize();
}

int NativeRenderer_HudOverlayOn(void)
{
	// ponytail: with the CRT look on, the HUD stays in the frame so the CRT covers it as a TV would.
	return g_nativeConfig.hudOverlay && (g_nativeConfig.crt == NATIVE_CRT_OFF);
}

// Before the frame's first HUD draw: what the main target holds now is the 3D alone, kept to be shown.
void NativeRenderer_HudOverlayStartFrame(void)
{
	const int w = s_mainRenderTarget.width;
	const int h = s_mainRenderTarget.height;

	if (s_hudOverlayFrame || (s_hudWorldTarget.framebuffer == 0))
	{
		return;
	}
	s_hudOverlayFrame = 1;
	NativeRenderer_EnsureRenderTarget(&s_hudWorldTarget, w, h);
	// a blit is clipped by the scissor box
	glDisable(GL_SCISSOR_TEST);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_hudWorldTarget.framebuffer);
	glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	if (s_previousScissorState)
	{
		glEnable(GL_SCISSOR_TEST);
	}
}

int NativeRenderer_BeginHudOverlayDraw(BlendMode blendMode, const RECT16 *clip, const DISPENV *displayEnv)
{
	// ponytail: a subtracting draw can't be laid over the 3D later (it darkens what is under it); it is drawn into
	// the frame only, as before. CTR's HUD draws none that matter.
	if (!s_hudOverlayFrame || (blendMode == BM_SUBTRACT))
	{
		return 0;
	}
	const int displayW = (displayEnv->disp.w > 0) ? displayEnv->disp.w : 1;
	const int displayH = (displayEnv->disp.h > 0) ? displayEnv->disp.h : 1;

	glBindFramebuffer(GL_FRAMEBUFFER, s_hudOverlayTarget.framebuffer);
	NativeRenderer_SetViewPort(0, 0, s_hudOverlayTarget.width, s_hudOverlayTarget.height);
	s_boundScaleX = (float)s_hudOverlayTarget.width / (float)displayW;
	s_boundScaleY = (float)s_hudOverlayTarget.height / (float)displayH;
	NativeRenderer_SetupClipMode(clip, displayEnv, 1);
	// The shader's alpha is the PS1 mask bit; here it is coverage: 1 wherever the HUD draws.
	NativeRenderer_SetPSXDrawMaskSet(1);
	return 1;
}

// The overlay holds the HUD premultiplied (laid over the 3D as colour + 3D * (1 - alpha)), so each PS1 blend
// keeps its look: half and half covers half, adding covers nothing and adds its colour.
global_variable int s_fontBound;      // the bound texture is HD text's atlas
global_variable int s_fontEdges = -1; // its smooth edges blended (1) or not (0); -1 unknown: set again on the next blend

void NativeRenderer_SetHudOverlayBlendMode(BlendMode blendMode)
{
	NativeRenderer_SetBlendMode(blendMode);
	switch (blendMode)
	{
	case BM_AVERAGE:
		glBlendFuncSeparate(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA, GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
		break;
	case BM_ADD:
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
		break;
	case BM_ADD_QUATER_SOURCE:
		glBlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE, GL_ZERO, GL_ONE);
		break;
	case BM_NONE: // blending off: colour and alpha (1) written as they are; HD text's edges blended into both
		if (s_fontEdges == 1)
		{
			glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		}
		break;
	case BM_SUBTRACT: // never drawn into the overlay
		break;
	}
}

void NativeRenderer_EndHudOverlayDraw(int psxDrawMaskSet)
{
	// the next draw sets its blend in full
	s_fontEdges = -1;
	NativeRenderer_SetBlendMode(BM_NONE);
	NativeRenderer_BindMainRenderTarget();
	NativeRenderer_SetViewPort(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height);
	NativeRenderer_SetPSXDrawMaskSet(psxDrawMaskSet);
}

internal void NativeRenderer_DrawVRAMRegion(int x, int y, int width, int height)
{
	glUseProgram(s_presentVramShader);
	glUniform4f(s_presentVramSourceRectLoc, (float)x, (float)y, (float)width, (float)height);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s_vram.texture);
	glBindVertexArray(s_vramQuadVAO);
	NativeRenderer_DrawTriangles(0, 2);
}

internal void NativeRenderer_LoadRenderTargetFromVRAM(struct NativeRenderTarget *target, int x, int y)
{
	const ShaderID previousShader = s_previousShader;
	const TextureID previousTexture = s_lastBoundTexture;
	const BlendMode previousBlendMode = s_previousBlendMode;
	const int previousScissorState = s_previousScissorState;

	NativeRenderer_UpdateVRAM();
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	if (target == &s_mainRenderTarget)
	{
		const int dispW = (activeDispEnv.disp.w > 0) ? activeDispEnv.disp.w : activeDrawEnv.clip.w;
		const int dispH = (activeDispEnv.disp.h > 0) ? activeDispEnv.disp.h : activeDrawEnv.clip.h;
		s_boundScaleX = (dispW > 0) ? (float)target->width / (float)dispW : 1.0f;
		s_boundScaleY = (dispH > 0) ? (float)target->height / (float)dispH : 1.0f;
	}
	else
	{
		s_boundScaleX = 1.0f;
		s_boundScaleY = 1.0f;
	}
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glViewport(0, 0, target->width, target->height);
	NativeRenderer_DrawVRAMRegion(x, y, target->width, target->height);
	glClear(GL_STENCIL_BUFFER_BIT);
	glEnable(GL_STENCIL_TEST);

	if (s_boundVertexBuffer >= 0)
	{
		glBindVertexArray(s_glVertexArray[s_boundVertexBuffer]);
	}
	else
	{
		glBindVertexArray(0);
	}
	glUseProgram(previousShader == (ShaderID)-1 ? 0 : previousShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, previousTexture == (TextureID)-1 ? 0 : previousTexture);
	s_previousShader = previousShader;
	s_lastBoundTexture = previousTexture;
	s_previousBlendMode = BM_NONE;
	s_fontEdges = -1;
	s_previousScissorState = 0;
	NativeRenderer_SetBlendMode(previousBlendMode);
	NativeRenderer_SetScissorState(previousScissorState);
}

internal void NativeRenderer_ClearHostRect(int x, int y, int width, int height)
{
	if ((width <= 0) || (height <= 0))
	{
		return;
	}

	glScissor(x, y, width, height);
	glClear(GL_COLOR_BUFFER_BIT);
}

internal void NativeRenderer_ClearPresentationBars(void)
{
	GLint previousScissorBox[4];
	GLfloat previousClearColor[4];
	const GLboolean previousScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
	const int viewportRight = s_presentViewport.x + s_presentViewport.w;
	const int viewportTop = s_presentViewport.y + s_presentViewport.h;

	if ((g_windowWidth <= 0) || (g_windowHeight <= 0))
	{
		return;
	}

	if ((s_presentViewport.x == 0) && (s_presentViewport.y == 0) && (s_presentViewport.w == g_windowWidth) && (s_presentViewport.h == g_windowHeight))
	{
		return;
	}

	glGetIntegerv(GL_SCISSOR_BOX, previousScissorBox);
	glGetFloatv(GL_COLOR_CLEAR_VALUE, previousClearColor);

	glEnable(GL_SCISSOR_TEST);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

	NativeRenderer_ClearHostRect(0, 0, s_presentViewport.x, g_windowHeight);
	NativeRenderer_ClearHostRect(viewportRight, 0, g_windowWidth - viewportRight, g_windowHeight);
	NativeRenderer_ClearHostRect(s_presentViewport.x, 0, s_presentViewport.w, s_presentViewport.y);
	NativeRenderer_ClearHostRect(s_presentViewport.x, viewportTop, s_presentViewport.w, g_windowHeight - viewportTop);

	if (previousScissorEnabled)
	{
		glEnable(GL_SCISSOR_TEST);
		glScissor(previousScissorBox[0], previousScissorBox[1], previousScissorBox[2], previousScissorBox[3]);
	}
	else
	{
		glDisable(GL_SCISSOR_TEST);
	}

	glClearColor(previousClearColor[0], previousClearColor[1], previousClearColor[2], previousClearColor[3]);
	s_previousScissorState = previousScissorEnabled ? 1 : 0;
}

void NativeRenderer_ResetDevice(void)
{
	NativeRenderer_UpdatePresentationViewport();
	NativeRenderer_UpdateSwapIntervalState(g_nativeConfig.vsync);
}

typedef struct
{
	// shader itself
	ShaderID shader;

	GLint projectionLoc;
	GLint bilinearFilterLoc;
	GLint texelSizeLoc;
	GLint texLoc;
	GLint lutLoc;
	GLint psxSemiTransPassLoc;
	GLint psxDrawMaskSetLoc;
	GLint psxTextureOutputStpLoc;
} GTEShader;

internal int NativeRenderer_Shader_CheckShaderStatus(GLuint shader);
internal int NativeRenderer_Shader_CheckProgramStatus(GLuint program);
internal ShaderID NativeRenderer_Shader_Compile(const char *source, bool isPsxShader);
internal void NativeRenderer_GenerateCommonTextures(void);
internal void NativeRenderer_CompilePSXShader(GTEShader *sh, const char *source);
internal void NativeRenderer_InitialisePSXShaders(void);
internal void NativeRenderer_InitRG8LUT(void);
internal void NativeRenderer_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar);
internal void NativeRenderer_SetShader(const ShaderID shader);
internal void NativeRenderer_SyncGpuVRAMToCPU(int x, int y, int w, int h);
internal void NativeRenderer_ResolveVRAMRead(int x, int y, int w, int h);
internal void NativeRenderer_GpuPackTextureToVRAM(TextureID sourceTexture, int x, int y, int w, int h, b32 flipY);

global_variable GTEShader s_gteShader4;
global_variable GTEShader s_gteShader8;
global_variable GTEShader s_gteShader16;
global_variable GTEShader s_gteShader32Rgba;
global_variable GTEShader s_gteShaderHd;
global_variable GLint s_fontSdfLoc = -1;
global_variable TextureID s_fontTexture = 0;

GLint u_projectionLoc;
GLint u_bilinearFilterLoc;
GLint u_texelSizeLoc;
GLint u_psxSemiTransPassLoc;
GLint u_psxDrawMaskSetLoc;
GLint u_psxTextureOutputStpLoc;

#define GPU_SAMPLE_TEXTURE_4BIT_FUNC                                             \
	"	// returns 16 bit colour\n"                                                \
	"	vec2 samplePSX(vec2 tc) {\n"                                               \
	"		tc = ownTexel(tc);\n"                                                    \
	"		vec2 uv = (tc * vec2(0.25, 1.0) + v_page_clut.xy) * c_VRAMTexel;\n"       \
	"		vec2 comp = VRAM(uv);\n"                                                  \
	"		int index = int(fract(tc.x / 4.0 + 0.0001) * 4.0);\n"                     \
	"		float v = _idx2(comp, index / 2) * (255.0 / 16.0);\n"                     \
	"		float f = floor(v + 0.001);\n"                                            \
	"		vec2 c = vec2((v - f) * 16.0, f);\n"                                      \
	"		vec2 clut_pos = v_page_clut.zw;\n"                                        \
	"		clut_pos.x += mix(c[0], c[1], mod(float(index), 2.0)) * c_VRAMTexel.x;\n" \
	"		return VRAM(clut_pos);\n"                                                 \
	"	}\n"

#define GPU_SAMPLE_TEXTURE_8BIT_FUNC                                      \
	"	// returns 16 bit colour\n"                                         \
	"	vec2 samplePSX(vec2 tc) {\n"                                        \
	"		tc = ownTexel(tc);\n"                                             \
	"		vec2 uv = (tc * vec2(0.5, 1.0) + v_page_clut.xy) * c_VRAMTexel;\n" \
	"		vec2 comp = VRAM(uv);\n"                                           \
	"		vec2 clut_pos = v_page_clut.zw;\n"                                 \
	"		int index = int(mod(tc.x, 2.0));\n"                                \
	"		clut_pos.x += _idx2(comp, index) * 255.0 * c_VRAMTexel.x;\n"       \
	"		return VRAM(clut_pos);\n"                                          \
	"	}\n"

#define GPU_SAMPLE_TEXTURE_16BIT_FUNC                    \
	"	vec2 samplePSX(vec2 tc) {\n"                       \
	"		tc = ownTexel(tc);\n"                            \
	"		vec2 uv = (tc + v_page_clut.xy) * c_VRAMTexel;\n" \
	"		return VRAM(uv);\n"                               \
	"	}\n"

// A grown polygon (platform/native_gpu.c) reads only its own texels: the strip it covers past its edges shows its
// edge texels, not the texture next to it in VRAM (also bilinear's neighbours at the edge). Held to the middle of
// the last texel, not its far side: a 4- or 8-bit texel's VRAM word and place in it come from tc / 4 (or / 2) plus
// a small fudge, so tc just short of max + 1 already landed in the next word, on the next texture's first texel
// (the dark line along each road piece's far edge with texture_filter on, beard 2026-12-02).
#define GPU_FETCH_VRAM_FUNC                                        \
	"	const vec2 c_VRAMTexel = vec2(1.0 / 1024.0, 1.0 / 512.0);\n" \
	"	uniform sampler2D s_texture;\n"                              \
	"	vec2 VRAM(vec2 uv) { return texture2D(s_texture, uv).rg; }\n" \
	"	vec2 ownTexel(vec2 tc) { return clamp(tc, v_uvLimits.xy, v_uvLimits.zw + 0.5); }\n"

#define GPU_STP_PASS_FUNC                                                                     \
	"	float texelVisible(vec2 rg) { return float(rg.x + rg.y > 0.0); }\n"                     \
	"	float stpWeight(vec2 rg) { return step(0.5, rg.y); }\n"                                 \
	"	bool discardForSemiTransPass(float visible, float stpVisible, float nonStpVisible) {\n" \
	"		if(visible < 0.5) { return true; }\n"                                                  \
	"		if(psxSemiTransPass == 1 && nonStpVisible < 0.5) { return true; }\n"                   \
	"		if(psxSemiTransPass == 2 && stpVisible < 0.5) { return true; }\n"                      \
	"		return false;\n"                                                                       \
	"	}\n"

#define GPU_DITHERING                                             \
	"	const mat4 c_dither = mat4(\n"                              \
	"		-4.0,  +0.0,  -3.0,  +1.0,\n"                              \
	"		+2.0,  -2.0,  +3.0,  -1.0,\n"                              \
	"		-3.0,  +1.0,  -4.0,  +0.0,\n"                              \
	"		+3.0,  -1.0,  +2.0,  -2.0) / 255.0;\n"                     \
	"	uniform int ditherMode;\n"                                 \
	"	vec4 dither(vec4 color) {\n"                                \
	"		if(ditherMode == 0) { return color; }\n"                  \
	"		vec2 dp = (ditherMode == 2) ? gl_FragCoord.xy : v_ditherCoord;\n" \
	"		ivec2 dc = ivec2(mod(floor(dp), 4.0));\n"                \
	"		color.xyz += vec3(c_dither[dc.x][dc.y] * v_texcoord.w);\n" \
	"		return color;\n"                                           \
	"	}\n"

// Bilinear (texture_filter) on a cut-out (a wheel, a leaf, a fence: its transparent texels): the colour is the drawn
// texels' only, so the edge isn't darkened by the transparent black beside it. The outline itself stays the PS1's
// texel steps: the HD edge smoothing that rounded them into curves is gone (beard 2026-12-05, "get rid of smoothing
// ... it looks terrible").

#define GPU_ARRAY_FUNC "	float _idx2(vec2 array, int idx) { return array[idx]; }\n"

#define GPU_FRAGMENT_SAMPLE_SHADER(bit)                                                                                                               \
	GPU_FETCH_VRAM_FUNC                                                                                                                               \
	GPU_ARRAY_FUNC                                                                                                                                    \
	GPU_SAMPLE_TEXTURE_##bit##BIT_FUNC                                                                                                                \
	    "	uniform sampler2D s_rgLut;\n"                                                                                                               \
	    "	uniform int bilinearFilter;\n"                                                                                                              \
	    "	uniform int psxSemiTransPass;\n"                                                                                                            \
	    "	uniform int psxDrawMaskSet;\n"                                                                                                              \
	    "	uniform int psxTextureOutputStp;\n"                                                                                                         \
	    "	float sampledStp = 0.0;\n"                                                                                                                  \
	    "	const vec2 c_LUTTexel = vec2(1.0 / 256.0, 1.0 / 256.0);\n"                                                                                  \
	    "	vec4 lut(vec2 rg) { return texture2D(s_rgLut, rg - c_LUTTexel * 0.0001); }\n" GPU_STP_PASS_FUNC "	vec4 bilinearTextureSample(vec2 P) {\n" \
	    "		vec2 frac = fract(P);\n" \
	    "		vec2 pixel = floor(P);\n" \
	    "		vec2 C11 = samplePSX(pixel);\n" \
	    "		vec2 C21 = samplePSX(pixel + vec2(1.0, 0.0));\n" \
	    "		vec2 C12 = samplePSX(pixel + vec2(0.0, 1.0));\n" \
	    "		vec2 C22 = samplePSX(pixel + vec2(1.0, 1.0));\n" \
	    "		vec4 b = vec4((1.0 - frac.x) * (1.0 - frac.y), frac.x * (1.0 - frac.y), (1.0 - frac.x) * frac.y, frac.x * frac.y);\n" \
	    "		vec4 v = vec4(texelVisible(C11), texelVisible(C21), texelVisible(C12), texelVisible(C22));\n" \
	    "		vec4 s = v * vec4(stpWeight(C11), stpWeight(C21), stpWeight(C12), stpWeight(C22));\n" \
	    "		vec4 n = v - s;\n" \
	    "		vec4 k = v;\n" \
	    "		sampledStp = dot(b, s);\n" \
	    "		if(discardForSemiTransPass(dot(b, v), sampledStp, dot(b, n))) { discard; }\n" \
	    "		if(dot(b, k) <= 0.0) { k = v; }\n" \
	    "		vec4 t = (lut(C11) * (b.x * k.x) + lut(C21) * (b.y * k.y) + lut(C12) * (b.z * k.z) + lut(C22) * (b.w * k.w)) / max(dot(b, k), 0.0001);\n" \
	    "		t.w = 1.0 - t.w;\n" \
	    "		return t;\n" \
	    "	}\n" \
	    "	vec4 nearestTextureSample(vec2 P) {\n"                                                                                                      \
	    "		vec2 rg = samplePSX(P);\n"                                                                                                                 \
	    "		float visible = texelVisible(rg);\n"                                                                                                       \
	    "		sampledStp = visible * stpWeight(rg);\n"                                                                                                   \
	    "		if(discardForSemiTransPass(visible, sampledStp, visible - sampledStp)) { discard; }\n"                                                     \
	    "		vec4 t = lut(rg);\n"                                                                                                                       \
	    "		t.w = 1.0 - t.w;\n"                                                                                                                        \
	    "		return t;\n"                                                                                                                               \
	    "	}\n"                                                                                                                                        \
	    "	// The slit mask's mark: a track piece's pixel a texel from a see-through one (leaves, a hedge, a fence) is no\n" \
	    "	// solid edge (255): the sky between two leaves is not a slit.\n" \
	    "	float slitMark() {\n" \
	    "		if ((v_mark < 2.0) || (v_mark > 254.0)) { return v_mark; }\n" \
	    "		vec2 c = floor(v_texcoord.xy);\n" \
	    "		float solid = texelVisible(samplePSX(c + vec2(-1.0, 0.0))) * texelVisible(samplePSX(c + vec2(1.0, 0.0))) *\n" \
	    "		              texelVisible(samplePSX(c + vec2(0.0, -1.0))) * texelVisible(samplePSX(c + vec2(0.0, 1.0)));\n" \
	    "		return (solid > 0.5) ? v_mark : 255.0;\n" \
	    "	}\n" \
	    "	void main() {\n"                                                                                                                            \
	    "		fragMask = vec4(slitMark() / 255.0);\n"                                                                                                  \
	    "		vec4 color = (bilinearFilter > 0) ? bilinearTextureSample(v_texcoord.xy) : nearestTextureSample(v_texcoord.xy);\n"                         \
	    "		fragColor = dither(color * v_color);\n"                                                                                                    \
	    "		fragColor.a = (psxDrawMaskSet != 0 || (psxTextureOutputStp != 0 && sampledStp >= 0.5)) ? 1.0 : 0.0;\n"                                     \
	    "	}\n"

// v_texcoord and v_color follow the polygon in perspective when its corners carry their depth (no texture warping,
// native_precise.h); the rest stay flat on the screen as the PS1 draws them.
global_variable const char *gpu_shader_common = "	varying vec4 v_texcoord;\n"
                                                "	varying vec4 v_color;\n"
                                                "	noperspective varying vec4 v_page_clut;\n"
                                                "	noperspective varying vec2 v_ditherCoord;\n"
                                                "	noperspective varying float v_z;\n"
                                                "	flat varying vec4 v_uvLimits;\n"
                                                "	flat varying float v_threeD;\n"
                                                "	flat varying float v_mark; // what drew it, for the slit mask (NativeGpu_MarkSlits)\n";

const char *gte_shader_4 = GPU_FRAGMENT_SAMPLE_SHADER(4);
const char *gte_shader_8 = GPU_FRAGMENT_SAMPLE_SHADER(8);
const char *gte_shader_16 = GPU_FRAGMENT_SAMPLE_SHADER(16);
// hdText: HD text's atlas (platform/native_font.c): the rebuilt letters' colours, alpha 0.5 at their edge, tinted by
// the packet's colours as the PS1's letters are. 2 (drawn opaque): the edge smooth, as a font's, at any screen size:
// alpha = how much of this screen pixel the letter covers, blended (NativeRenderer_SetBlendMode). 1 (drawn
// semi-transparent): cut at the edge, as the PS1 cuts its transparent texels.
const char *gte_shader_32_rgba = "	uniform sampler2D s_texture;\n"
                                 "	uniform int psxDrawMaskSet;\n"
                                 "	uniform int hdText;\n"
                                 "	uniform vec2 texelSize;\n"
                                 "	void main() {\n"
                                 "		fragMask = vec4(v_mark / 255.0);\n"
                                 "		vec2 tc = v_texcoord.xy * texelSize + texelSize * 0.5;\n"
                                 "		vec4 color = texture2D(s_texture, tc);\n"
                                 "		if (hdText == 2) {\n"
                                 "			float cover = clamp((color.a - 0.5) / max(fwidth(color.a), 0.001) + 0.5, 0.0, 1.0);\n"
                                 "			if (cover <= 0.0) { discard; }\n"
                                 "			fragColor = dither(vec4(color.rgb, 1.0) * v_color);\n"
                                 "			fragColor.a = cover;\n"
                                 "			return;\n"
                                 "		}\n"
                                 "		if (hdText != 0) {\n"
                                 "			if (color.a < 0.5) { discard; }\n"
                                 "			color.a = 1.0;\n"
                                 "		}\n"
                                 "		fragColor = dither(color * v_color);\n"
                                 "		fragColor.a = float(psxDrawMaskSet);\n"
                                 "	}\n";

// An HD skin's triangles (native_hd_draw.c): u in x and page, v in y and clut, each an 8.24 fixed-point number in
// two 16-bit halves; the corner on the screen and its depth in a_precise, so its texture and color follow it in
// perspective; a_extra.x -1 for an opaque material, else the alpha cutoff * 127 below which a texel is not drawn.
const char *gte_shader_hd = "#ifdef VERTEX\n"
                            "	attribute vec4 a_position;\n"
                            "	attribute vec4 a_texcoord;\n"
                            "	attribute vec4 a_color;\n"
                            "	attribute vec4 a_extra;\n"
                            "	attribute vec3 a_precise;\n"
                            "	uniform mat4 Projection;\n"
                            "	varying vec2 v_uv;\n"
                            "	varying vec4 v_color;\n"
                            "	flat varying float v_cutoff;\n"
                            "	float hdHalf(float lo) { return (lo < 0.0) ? lo + 65536.0 : lo; }\n"
                            "	void main() {\n"
                            "		v_uv = vec2(a_position.x / 256.0 + hdHalf(a_position.z) / 16777216.0,\n"
                            "		            a_position.y / 256.0 + hdHalf(a_position.w) / 16777216.0);\n"
                            "		v_color = a_color;\n"
                            "		v_color.xyz *= a_texcoord.z;\n"
                            "		v_cutoff = a_extra.x / 127.0;\n"
                            "		gl_Position = Projection * vec4(a_precise.xy, 0.0, 1.0);\n"
                            "		gl_Position *= a_precise.z;\n"
                            "	}\n"
                            "#else\n"
                            "	uniform sampler2D s_texture;\n"
                            "	uniform int psxDrawMaskSet;\n"
                            "	varying vec2 v_uv;\n"
                            "	varying vec4 v_color;\n"
                            "	flat varying float v_cutoff;\n"
                            "	void main() {\n"
                            "		vec4 color = texture2D(s_texture, v_uv) * v_color;\n"
                            "		if (v_cutoff >= 0.0 && color.a < v_cutoff) { discard; }\n"
                            "		fragColor = vec4(color.rgb, float(psxDrawMaskSet));\n"
                            "		fragMask = vec4(1.0);\n"
                            "	}\n"
                            "#endif\n";

// a_precise (native_precise.h): z 0 = the corner as the PS1 rounded it; below 0 = xy before rounding; above 0 = xy
// before rounding at depth z, so the polygon's texture is laid on in perspective (gl_Position scaled by its depth:
// the same point on the screen, interpolated as the 3D it came from).
#define GTE_PERSPECTIVE_CORRECTION                                                                  \
	"		vec2 screenXY = (a_precise.z != 0.0) ? a_precise.xy : a_position.xy;\n"                      \
	"		gl_Position = Projection * vec4(screenXY, 0.0, 1.0);\n"
#define GTE_PERSPECTIVE_DEPTH "		if (a_precise.z > 0.0) { gl_Position *= a_precise.z; }\n"

#define GTE_VERTEX_SHADER                                                                                          \
	"	attribute vec4 a_position;\n"                                                                                \
	"	attribute vec4 a_texcoord; // uv, color multiplier, dither\n"                                                \
	"	attribute vec4 a_color;\n"                                                                                   \
	"	attribute vec4 a_extra; // texcoord.xy ofs, uvClamp, slit mark\n"                                                \
	"	attribute vec3 a_precise; // xy before the GTE rounded them, depth\n"                                       \
	"	attribute vec2 a_uvshift; // a grown corner's texcoord move\n"                                              \
	"	attribute vec4 a_uvlimits; // a grown polygon's own texels, min.xy max.xy\n"                                \
	"	uniform mat4 Projection;\n"                                                                                  \
	"	const vec2 c_UVFudge = vec2(0.00025, 0.00025);\n"                                                            \
	"	void main() {\n"                                                                                             \
	"		v_ditherCoord = a_position.xy;\n"                                                                           \
	"		v_texcoord = a_texcoord;\n"                                                                                 \
	"		v_texcoord.xy += a_extra.xy * 0.5 + a_uvshift;\n"                                                           \
	"		v_uvLimits = (a_extra.z != 0.0) ? a_uvlimits : vec4(-1.0e4, -1.0e4, 1.0e4, 1.0e4);\n"                      \
	"		v_threeD = (a_precise.z != 0.0) ? 1.0 : 0.0;\n"                                                            \
	"		v_mark = (a_extra.w < 0.0) ? a_extra.w + 256.0 : a_extra.w;\n"                                             \
	"		v_color = a_color;\n"                                                                                       \
	"		v_color.xyz *= a_texcoord.z;\n"                                                                             \
	"		v_page_clut.x = fract(a_position.z / 16.0) * 1024.0;\n"                                                     \
	"		v_page_clut.y = floor(a_position.z / 16.0) * 256.0;\n"                                                      \
	"		v_page_clut.z = fract(a_position.w / 64.0);\n"                                                              \
	"		v_page_clut.w = floor(a_position.w / 64.0) / 512.0;\n"                                                      \
	"		v_page_clut.xy += c_UVFudge;\n"                                                                             \
	"		v_page_clut.zw += c_UVFudge;\n" GTE_PERSPECTIVE_CORRECTION "		v_z = (gl_Position.z - 40.0) * 0.005;\n" GTE_PERSPECTIVE_DEPTH \
	"	}\n"

internal int NativeRenderer_Shader_CheckShaderStatus(GLuint shader)
{
	char info[1024];
	GLint result;

	glGetShaderiv(shader, GL_COMPILE_STATUS, &result);

	if (result == GL_TRUE)
	{
		return 1;
	}

	glGetShaderInfoLog(shader, sizeof(info), NULL, info);
	if (info[0] && strlen(info) > 8)
	{
		NATIVE_RENDERER_ERROR("%s\n", info);
		assert(0);
	}

	return 0;
}

internal int NativeRenderer_Shader_CheckProgramStatus(GLuint program)
{
	char info[1024];
	GLint result;

	glGetProgramiv(program, GL_LINK_STATUS, &result);

	if (result == GL_TRUE)
	{
		return 1;
	}

	glGetProgramInfoLog(program, sizeof(info), NULL, info);
	if (info[0] && strlen(info) > 8)
	{
		NATIVE_RENDERER_ERROR("%s\n", info);
		assert(0);
	}

	return 0;
}

internal ShaderID NativeRenderer_Shader_Compile(const char *source, bool isPsxShader)
{
	const char *GLSL_HEADER_VERT = "	#version 140\n"
	                               "	precision lowp  int;\n"
	                               "	precision highp float;\n"
	                               "	#define varying   out\n"
	                               "	#define attribute in\n"
	                               "	#define texture2D texture\n";

	const char *GLSL_HEADER_FRAG = "	#version 140\n"
	                               "	precision lowp  int;\n"
	                               "	precision highp float;\n"
	                               "	#define varying     in\n"
	                               "	#define texture2D   texture\n"
	                               "	out vec4 fragColor;\n"
	                               "	out vec4 fragMask; // the slit mask (NativeRenderer_FillSlits), where one is attached\n";

	char extra_vs_defines[1024];
	char extra_fs_defines[1024];
	extra_vs_defines[0] = 0;
	extra_fs_defines[0] = 0;

	strcat(extra_vs_defines, "#define VERTEX\n");
	strcat(extra_fs_defines, "#define FRAGMENT\n");
	if (g_cfg_bilinearFiltering)
	{
		strcat(extra_fs_defines, "#define BILINEAR_FILTER\n");
	}

	const char *vs_list_psx[] = {GLSL_HEADER_VERT, extra_vs_defines, gpu_shader_common, GTE_VERTEX_SHADER};
	const char *fs_list_psx[] = {GLSL_HEADER_FRAG, extra_fs_defines, gpu_shader_common, GPU_DITHERING, source};
	const char *vs_list_src[] = {
	    GLSL_HEADER_VERT,
	    extra_vs_defines,
	    source,
	};
	const char *fs_list_src[] = {GLSL_HEADER_FRAG, extra_fs_defines, source};

	const char **vs_list = isPsxShader ? vs_list_psx : vs_list_src;
	const char **fs_list = isPsxShader ? fs_list_psx : fs_list_src;
	const int vs_list_cnt = isPsxShader ? 4 : 3;
	const int fs_list_cnt = isPsxShader ? 5 : 3;

	GLuint program = glCreateProgram();

	{
		GLuint vertexShader = glCreateShader(GL_VERTEX_SHADER);
		glShaderSource(vertexShader, vs_list_cnt, vs_list, NULL);
		glCompileShader(vertexShader);

		if (NativeRenderer_Shader_CheckShaderStatus(vertexShader) == 0)
		{
			NATIVE_RENDERER_ERROR("%s\n", "Failed to compile Vertex Shader!");
		}

		glAttachShader(program, vertexShader);
		glDeleteShader(vertexShader);
	}

	{
		GLuint fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
		glShaderSource(fragmentShader, fs_list_cnt, fs_list, NULL);
		glCompileShader(fragmentShader);

		if (NativeRenderer_Shader_CheckShaderStatus(fragmentShader) == 0)
		{
			NATIVE_RENDERER_ERROR("%s\n", "Failed to compile Fragment Shader!");
		}

		glAttachShader(program, fragmentShader);
		glDeleteShader(fragmentShader);
	}

	glBindAttribLocation(program, a_position, "a_position");
	glBindAttribLocation(program, a_texcoord, "a_texcoord");
	glBindAttribLocation(program, a_color, "a_color");
	glBindAttribLocation(program, a_extra, "a_extra");
	glBindAttribLocation(program, a_precise, "a_precise");
	glBindAttribLocation(program, a_uvshift, "a_uvshift");
	glBindAttribLocation(program, a_uvlimits, "a_uvlimits");
	glBindFragDataLocation(program, 0, "fragColor");
	glBindFragDataLocation(program, 1, "fragMask");

	glLinkProgram(program);
	if (NativeRenderer_Shader_CheckProgramStatus(program) == 0)
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to link Shader!");
	}

	GLint textureSampler = 0;
	GLint lutSampler = 1;
	glUseProgram(program);
	glUniform1iv(glGetUniformLocation(program, "s_texture"), 1, &textureSampler);
	glUniform1iv(glGetUniformLocation(program, "s_rgLut"), 1, &lutSampler);
	glUseProgram(0);

	return program;
}

//--------------------------------------------------------------------------------------------

internal void NativeRenderer_GenerateCommonTextures(void)
{
	u32 whitePixelData = 0xFFFFFFFF;

	glGenTextures(1, &s_whiteTexture);
	{
		glBindTexture(GL_TEXTURE_2D, s_whiteTexture);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &whitePixelData);

		glBindTexture(GL_TEXTURE_2D, 0);
	}

	glGenTextures(1, &s_rgLutTexture);
	{
		// Texture unit 1 is reserved for the immutable PSX color lookup table.
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, s_rgLutTexture);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, LUT_WIDTH, LUT_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, &rgLUT);

		glActiveTexture(GL_TEXTURE0);
	}
}

internal void NativeRenderer_CompilePSXShader(GTEShader *sh, const char *source)
{
	sh->shader = NativeRenderer_Shader_Compile(source, true);

	sh->bilinearFilterLoc = glGetUniformLocation(sh->shader, "bilinearFilter");
	sh->projectionLoc = glGetUniformLocation(sh->shader, "Projection");
	sh->texelSizeLoc = glGetUniformLocation(sh->shader, "texelSize");
	sh->texLoc = glGetUniformLocation(sh->shader, "s_texture");
	sh->lutLoc = glGetUniformLocation(sh->shader, "s_rgLut");
	sh->psxSemiTransPassLoc = glGetUniformLocation(sh->shader, "psxSemiTransPass");
	sh->psxDrawMaskSetLoc = glGetUniformLocation(sh->shader, "psxDrawMaskSet");
	sh->psxTextureOutputStpLoc = glGetUniformLocation(sh->shader, "psxTextureOutputStp");

	// Graphics' dithering, fixed for the run: 0 off, 1 the PS1's 4x4 pattern on its own pixels, 2 the same pattern
	// on the screen's pixels (finer at high resolutions).
	const GLint ditherModeLoc = glGetUniformLocation(sh->shader, "ditherMode");
	if (ditherModeLoc >= 0)
	{
		GLint previous = 0;
		glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
		glUseProgram(sh->shader);
		glUniform1i(ditherModeLoc, g_nativeConfig.dither);
		glUseProgram((GLuint)previous);
	}
}

internal void NativeRenderer_InitialisePSXShaders(void)
{
	NativeRenderer_CompilePSXShader(&s_gteShader4, gte_shader_4);
	NativeRenderer_CompilePSXShader(&s_gteShader8, gte_shader_8);
	NativeRenderer_CompilePSXShader(&s_gteShader16, gte_shader_16);
	NativeRenderer_CompilePSXShader(&s_gteShader32Rgba, gte_shader_32_rgba);
	{
		GTEShader *sh = &s_gteShaderHd;
		memset(sh, 0, sizeof(*sh));
		sh->shader = NativeRenderer_Shader_Compile(gte_shader_hd, false);
		sh->projectionLoc = glGetUniformLocation(sh->shader, "Projection");
		sh->psxDrawMaskSetLoc = glGetUniformLocation(sh->shader, "psxDrawMaskSet");
		sh->bilinearFilterLoc = -1;
		sh->texelSizeLoc = -1;
		sh->psxSemiTransPassLoc = -1;
		sh->psxTextureOutputStpLoc = -1;
	}
	s_fontSdfLoc = glGetUniformLocation(s_gteShader32Rgba.shader, "hdText");
}

// HD text's atlas (include/platform/native_font.h): empty until letters are rebuilt into it, filtered so their
// edges (alpha 0.5) fall between its pixels. 0 when GL could not make it.
unsigned int NativeRenderer_CreateFontTexture(int width, int height)
{
	TextureID texture = 0;
	u8 *empty = (u8 *)calloc((size_t)width * (size_t)height, 4u);

	if (empty == NULL)
	{
		return 0;
	}
	glGenTextures(1, &texture);
	if (texture != 0)
	{
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, empty);
		// The next split binds its own texture again.
		glBindTexture(GL_TEXTURE_2D, s_lastBoundTexture == (TextureID)-1 ? 0 : s_lastBoundTexture);
	}
	free(empty);
	s_fontTexture = texture;
	return texture;
}

void NativeRenderer_UpdateFontTexture(unsigned int texture, int x, int y, int width, int height, const unsigned char *rgba)
{
	GLint previousRowLength;
	GLint previousAlignment;

	if (texture == 0)
	{
		return;
	}
	// Letters already queued this frame are drawn first, with the atlas as it was.
	if (NativeGpu_HasPendingSplits())
	{
		DrawAllSplits();
	}
	glGetIntegerv(GL_UNPACK_ROW_LENGTH, &previousRowLength);
	glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	glBindTexture(GL_TEXTURE_2D, s_lastBoundTexture == (TextureID)-1 ? 0 : s_lastBoundTexture);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, previousRowLength);
	glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);
}

// NOTE(aalhendi): GPU VRAM pack. Samples an RGBA render texture and writes PS1
// 5:5:5:1 pixels into RG8 VRAM, low byte in R and high byte in G. NEAREST
// sampling and integer channel shifts preserve the packed PS1 pixel value.
global_variable const char *ctr_pack_shader = "#ifdef VERTEX\n"
                                              "attribute vec2 a_position;\n"
                                              "varying vec2 v_uv;\n"
                                              "uniform int flipY;\n"
                                              "void main() {\n"
                                              "	v_uv = a_position * 0.5 + 0.5;\n"
                                              "	if (flipY != 0) { v_uv.y = 1.0 - v_uv.y; }\n"
                                              "	gl_Position = vec4(a_position, 0.0, 1.0);\n"
                                              "}\n"
                                              "#endif\n"
                                              "#ifdef FRAGMENT\n"
                                              "varying vec2 v_uv;\n"
                                              "uniform sampler2D s_src;\n"
                                              "void main() {\n"
                                              "	ivec4 c = ivec4(texture2D(s_src, v_uv) * 255.0 + 0.5);\n"
                                              "	int px16 = (c.r >> 3) | ((c.g >> 3) << 5) | ((c.b >> 3) << 10) | ((c.a >> 7) << 15);\n"
                                              "	fragColor = vec4(float(px16 & 0xFF) / 255.0, float((px16 >> 8) & 0xFF) / 255.0, 0.0, 0.0);\n"
                                              "}\n"
                                              "#endif\n";

// NOTE(aalhendi): Expand packed VRAM without losing bit 15. Internal render
// targets carry that PS1 STP/mask bit in alpha so packing them is lossless.
global_variable const char *ctr_present_vram_shader = "#ifdef VERTEX\n"
                                                      "attribute vec2 a_position;\n"
                                                      "varying vec2 v_uv;\n"
                                                      "uniform vec4 sourceRect;\n"
                                                      "void main() {\n"
                                                      "\tvec2 screenUV = a_position * 0.5 + 0.5;\n"
                                                      "\tvec2 sourcePixel = sourceRect.xy + vec2(screenUV.x, 1.0 - screenUV.y) * sourceRect.zw;\n"
                                                      "\tv_uv = sourcePixel / vec2(1024.0, 512.0);\n"
                                                      "\tgl_Position = vec4(a_position, 0.0, 1.0);\n"
                                                      "}\n"
                                                      "#endif\n"
                                                      "#ifdef FRAGMENT\n"
                                                      "varying vec2 v_uv;\n"
                                                      "uniform sampler2D s_texture;\n"
                                                      "void main() {\n"
                                                      "\tivec2 packedBytes = ivec2(texture2D(s_texture, v_uv).rg * 255.0 + 0.5);\n"
                                                      "\tint pixel = packedBytes.r | (packedBytes.g << 8);\n"
                                                      "\tivec3 color5 = ivec3(pixel & 31, (pixel >> 5) & 31, (pixel >> 10) & 31);\n"
                                                      "\tivec3 color8 = (color5 << 3) | (color5 >> 2);\n"
                                                      "\tfloat stp = float((pixel >> 15) & 1);\n"
                                                      "\tfragColor = vec4(vec3(color8) / 255.0, stp);\n"
                                                      "\tfragMask = vec4(0.0);\n"
                                                      "}\n"
                                                      "#endif\n";

internal void NativeRenderer_InitVRAMPipelines(void)
{
	local_persist const float quad[12] = {-1.f, -1.f, -1.f, 1.f, 1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f, -1.f};

	s_packShader = NativeRenderer_Shader_Compile(ctr_pack_shader, false);
	glUseProgram(s_packShader);
	const GLint packSrcLoc = glGetUniformLocation(s_packShader, "s_src");
	s_packFlipYLoc = glGetUniformLocation(s_packShader, "flipY");
	glUniform1i(packSrcLoc, 0);
	glUseProgram(0);

	s_presentVramShader = NativeRenderer_Shader_Compile(ctr_present_vram_shader, false);
	s_presentVramSourceRectLoc = glGetUniformLocation(s_presentVramShader, "sourceRect");

	glGenVertexArrays(1, &s_vramQuadVAO);
	glGenBuffers(1, &s_vramQuadVBO);
	glBindVertexArray(s_vramQuadVAO);
	glBindBuffer(GL_ARRAY_BUFFER, s_vramQuadVBO);
	glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
	glEnableVertexAttribArray(a_position);
	glVertexAttribPointer(a_position, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void *)0);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

internal void NativeRenderer_InitRG8LUT(void)
{
	for (u16 y = 0; y < LUT_HEIGHT; y++)
	{
		u8 *row = rgLUT + y * (LUT_WIDTH * 4);
		for (u16 x = 0; x < LUT_WIDTH; x++)
		{
			const u16 c = (y << 8) | x;
			u8 *pixel = row + x * 4;
			pixel[0] = (u8)((c & 31) << 3);
			pixel[1] = (u8)(((c >> 5) & 31) << 3);
			pixel[2] = (u8)(((c >> 10) & 31) << 3);
			pixel[3] = (u8)(((c >> 15) & 1) << 7);
		}
	}
}

int NativeRenderer_InitialisePSX(void)
{
	SDL_memset(s_vram.cpuPixels, 0, sizeof(s_vram.cpuPixels));
	s_vram.cpuDirtyRects[0].x = 0;
	s_vram.cpuDirtyRects[0].y = 0;
	s_vram.cpuDirtyRects[0].w = VRAM_WIDTH;
	s_vram.cpuDirtyRects[0].h = VRAM_HEIGHT;
	s_vram.cpuDirtyRectCount = 1;
	SDL_memset(s_vram.gpuNewerTiles, 0, sizeof(s_vram.gpuNewerTiles));
	NativeRenderer_InitRG8LUT();
	NativeRenderer_GenerateCommonTextures();
	NativeRenderer_InitialisePSXShaders();
	NativeRenderer_InitVRAMPipelines();

#if defined(CTR_INTERNAL)
	GLint glMajor = 0;
	GLint glMinor = 0;
	glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
	glGetIntegerv(GL_MINOR_VERSION, &glMinor);
	s_gpuTimerSupported = (glMajor > 3) || ((glMajor == 3) && (glMinor >= 3)) || SDL_GL_ExtensionSupported("GL_ARB_timer_query");
	if (s_gpuTimerSupported)
	{
		GLuint queryIds[NATIVE_GPU_TIMER_QUERY_COUNT];
		glGenQueries(NATIVE_GPU_TIMER_QUERY_COUNT, queryIds);
		for (s32 i = 0; i < NATIVE_GPU_TIMER_QUERY_COUNT; i++)
		{
			s_gpuTimerQueries[i].id = queryIds[i];
		}
	}
#endif

	glDepthFunc(GL_LEQUAL);
	glEnable(GL_STENCIL_TEST);
	glBlendColor(0.5f, 0.5f, 0.5f, 0.25f);

	// Main and offscreen draws share one explicit render-target contract. The
	// main target stays at CTR's logical display size; host scaling is deferred
	// to presentation.
	NativeRenderer_InitRenderTarget(&s_mainRenderTarget);
	NativeRenderer_InitRenderTarget(&s_offscreenRenderTarget);

	// gen VRAM texture (single, persistent - mirrors PS1's single 1MB VRAM)
	{
		glGenTextures(1, &s_vram.texture);

		glBindTexture(GL_TEXTURE_2D, s_vram.texture);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

		// set storage size
		glTexImage2D(GL_TEXTURE_2D, 0, VRAM_INTERNAL_FORMAT, VRAM_WIDTH, VRAM_HEIGHT, 0, VRAM_FORMAT, GL_UNSIGNED_BYTE, NULL);

		glBindTexture(GL_TEXTURE_2D, 0);

		// VRAM framebuffer for offscreen blitting to VRAM
		glGenFramebuffers(1, &s_glVramFramebuffer);
		{
			glBindFramebuffer(GL_FRAMEBUFFER, s_glVramFramebuffer);

			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_vram.texture, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);

			glBindFramebuffer(GL_FRAMEBUFFER, 0);
		}
	}

	// gen vertex buffer and index buffer
	{
		glGenBuffers(MAX_NUM_VERTEX_BUFFERS, s_glVertexBuffer);
		glGenVertexArrays(MAX_NUM_VERTEX_BUFFERS, s_glVertexArray);

		for (int i = 0; i < MAX_NUM_VERTEX_BUFFERS; i++)
		{
			glBindVertexArray(s_glVertexArray[i]);

			glBindBuffer(GL_ARRAY_BUFFER, s_glVertexBuffer[i]);
			glBufferData(GL_ARRAY_BUFFER, sizeof(GrVertex) * MAX_VERTEX_BUFFER_SIZE, NULL, GL_DYNAMIC_DRAW);

			glEnableVertexAttribArray(a_position);
			glEnableVertexAttribArray(a_texcoord);
			glEnableVertexAttribArray(a_color);
			glEnableVertexAttribArray(a_extra);
			glEnableVertexAttribArray(a_precise);
			glEnableVertexAttribArray(a_uvshift);
			glEnableVertexAttribArray(a_uvlimits);

			glVertexAttribPointer(a_position, 4, GL_SHORT, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->x);
			glVertexAttribPointer(a_texcoord, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->u);
			glVertexAttribPointer(a_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GrVertex), &((GrVertex *)NULL)->r);
			glVertexAttribPointer(a_extra, 4, GL_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->tcx);
			glVertexAttribPointer(a_precise, 3, GL_FLOAT, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->fx);
			glVertexAttribPointer(a_uvshift, 2, GL_FLOAT, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->du);
			glVertexAttribPointer(a_uvlimits, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->uvMin);
		}

		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
	}

	NativeRenderer_ResetDevice();

	return 1;
}

internal void NativeRenderer_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar)
{
	float a = 2.0f / (right - left);
	float b = 2.0f / (top - bottom);
	float c = 2.0f / (znear - zfar);

	float x = (left + right) / (left - right);
	float y = (bottom + top) / (bottom - top);

	// -1..1
	float z = (znear + zfar) / (znear - zfar);

	float ortho[16] = {a, 0, 0, 0, 0, b, 0, 0, 0, 0, c, 0, x, y, z, 1};

	glUniformMatrix4fv(u_projectionLoc, 1, GL_FALSE, ortho);
}

void NativeRenderer_SetupClipMode(const RECT16 *rect, const DISPENV *displayEnv, int enable)
{
	if ((displayEnv->disp.w <= 0) || (displayEnv->disp.h <= 0))
	{
		NativeRenderer_SetScissorState(0);
		return;
	}

	if ((rect->w <= 0) || (rect->h <= 0))
	{
		// NOTE(aalhendi): Retail draw-area commands define inclusive corners.
		// Collapsed areas clip all pixels; GL scissor rejects negative sizes.
		NativeRenderer_SetScissorState(enable != 0);
		if (enable)
		{
			glScissor(0, 0, 0, 0);
		}
		return;
	}

	// [A] isinterlaced dirty hack for widescreen
	const bool scissorOn = enable && (displayEnv->isinter || (rect->x - displayEnv->disp.x > 0 || rect->y - displayEnv->disp.y > 0 ||
	                                                          rect->w < displayEnv->disp.w || rect->h < displayEnv->disp.h));

	NativeRenderer_SetScissorState(scissorOn);

	if (!scissorOn)
	{
		return;
	}

	const float emuScreenAspect = 1.0f;

	const float psxScreenWInv = 1.0f / (float)displayEnv->disp.w;
	const float psxScreenHInv = 1.0f / (float)displayEnv->disp.h;

	// first map to 0..1
	float clipRectX = (float)(rect->x - displayEnv->disp.x) * psxScreenWInv;
	float clipRectY = (float)(rect->y - displayEnv->disp.y) * psxScreenHInv;
	float clipRectW = (float)(rect->w) * psxScreenWInv;
	float clipRectH = (float)(rect->h) * psxScreenHInv;

	// then map to screen
	{
		clipRectX -= 0.5f;

		clipRectX *= emuScreenAspect;
		clipRectW *= emuScreenAspect;

		clipRectX += 0.5f;
	}

	// Normal game draws target the PSX-sized main framebuffer. Host-window
	// coordinates are introduced only by the final presentation pass.
	const float viewportX = 0.0f;
	const float viewportY = 0.0f;
	const float viewportW = (float)displayEnv->disp.w;
	const float viewportH = (float)displayEnv->disp.h;
	const float flipOffset = viewportY + viewportH - clipRectH * viewportH;
	const float crx = viewportX + clipRectX * viewportW;
	const float cry = clipRectY * viewportH;
	const float crw = clipRectW * viewportW;
	const float crh = clipRectH * viewportH;

	glScissor((GLint)(crx * s_boundScaleX + 0.5f), (GLint)((flipOffset - cry) * s_boundScaleY + 0.5f), (GLsizei)(crw * s_boundScaleX + 0.5f),
	          (GLsizei)(crh * s_boundScaleY + 0.5f));
}

internal void NativeRenderer_SetShader(const ShaderID shader)
{
	if (s_previousShader != shader)
	{
		glUseProgram(shader);

		s_previousShader = shader;
	}
}


void NativeRenderer_SetTexture(TextureID texture, TexFormat texFormat)
{
	s_fontBound = 0;
	switch (texFormat)
	{
	case TF_4_BIT:
		NativeRenderer_SetShader(s_gteShader4.shader);
		u_bilinearFilterLoc = s_gteShader4.bilinearFilterLoc;
		u_projectionLoc = s_gteShader4.projectionLoc;
		u_texelSizeLoc = -1;
		u_psxSemiTransPassLoc = s_gteShader4.psxSemiTransPassLoc;
		u_psxDrawMaskSetLoc = s_gteShader4.psxDrawMaskSetLoc;
		u_psxTextureOutputStpLoc = s_gteShader4.psxTextureOutputStpLoc;
		break;
	case TF_8_BIT:
		NativeRenderer_SetShader(s_gteShader8.shader);
		u_bilinearFilterLoc = s_gteShader8.bilinearFilterLoc;
		u_projectionLoc = s_gteShader8.projectionLoc;
		u_texelSizeLoc = -1;
		u_psxSemiTransPassLoc = s_gteShader8.psxSemiTransPassLoc;
		u_psxDrawMaskSetLoc = s_gteShader8.psxDrawMaskSetLoc;
		u_psxTextureOutputStpLoc = s_gteShader8.psxTextureOutputStpLoc;
		break;
	case TF_16_BIT:
		NativeRenderer_SetShader(s_gteShader16.shader);
		u_bilinearFilterLoc = s_gteShader16.bilinearFilterLoc;
		u_projectionLoc = s_gteShader16.projectionLoc;
		u_texelSizeLoc = -1;
		u_psxSemiTransPassLoc = s_gteShader16.psxSemiTransPassLoc;
		u_psxDrawMaskSetLoc = s_gteShader16.psxDrawMaskSetLoc;
		u_psxTextureOutputStpLoc = s_gteShader16.psxTextureOutputStpLoc;
		break;
	case TF_32_BIT_RGBA:
		NativeRenderer_SetShader(s_gteShader32Rgba.shader);
		u_bilinearFilterLoc = s_gteShader32Rgba.bilinearFilterLoc;
		u_projectionLoc = s_gteShader32Rgba.projectionLoc;
		u_texelSizeLoc = s_gteShader32Rgba.texelSizeLoc;
		u_psxSemiTransPassLoc = s_gteShader32Rgba.psxSemiTransPassLoc;
		u_psxDrawMaskSetLoc = s_gteShader32Rgba.psxDrawMaskSetLoc;
		u_psxTextureOutputStpLoc = s_gteShader32Rgba.psxTextureOutputStpLoc;
		s_fontBound = (s_fontTexture != 0) && (texture == s_fontTexture);
		s_fontEdges = -1;
		if (s_fontSdfLoc >= 0)
		{
			glUniform1i(s_fontSdfLoc, s_fontBound);
		}
		break;
	case TF_HD_RGBA:
		NativeRenderer_SetShader(s_gteShaderHd.shader);
		u_bilinearFilterLoc = -1;
		u_projectionLoc = s_gteShaderHd.projectionLoc;
		u_texelSizeLoc = -1;
		u_psxSemiTransPassLoc = -1;
		u_psxDrawMaskSetLoc = s_gteShaderHd.psxDrawMaskSetLoc;
		u_psxTextureOutputStpLoc = -1;
		break;
	}

	if (g_dbg_texturelessMode)
	{
		texture = s_whiteTexture;
	}

	// NOTE(penta3): s_texture (unit 0) and s_rgLut (unit 1) sampler bindings are baked
	// into each program at compile time (NativeRenderer_Shader_Compile) and uniform
	// values persist per-program, so re-setting them on every split was redundant GL
	// churn. bilinearFilter stays here because it toggles at runtime (debug key).
	if (u_bilinearFilterLoc >= 0)
	{
		glUniform1i(u_bilinearFilterLoc, g_cfg_bilinearFiltering ? 1 : 0);
	}
	NativeRenderer_SetPSXTextureSemiTransPass(0);

	if (s_lastBoundTexture == texture)
	{
		return;
	}

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);

	s_lastBoundTexture = texture;
}

void NativeRenderer_SetOverrideTextureSize(int width, int height)
{
	if (u_texelSizeLoc == -1)
	{
		return;
	}

	float vec[] = {1.0f / (float)width, 1.0f / (float)height};
	glUniform2fv(u_texelSizeLoc, 1, vec);
}

void NativeRenderer_SetPSXTextureSemiTransPass(int pass)
{
	if (u_psxSemiTransPassLoc >= 0)
	{
		glUniform1i(u_psxSemiTransPassLoc, pass);
	}
}

void NativeRenderer_SetPSXTextureOutputSTP(int enabled)
{
	if (u_psxTextureOutputStpLoc >= 0)
	{
		glUniform1i(u_psxTextureOutputStpLoc, enabled);
	}
}

void NativeRenderer_SetPSXDrawMaskSet(int maskSet)
{
	if (u_psxDrawMaskSetLoc >= 0)
	{
		glUniform1i(u_psxDrawMaskSetLoc, maskSet);
	}
}

internal void NativeRenderer_DestroyTexture(TextureID texture)
{
	if (texture == (TextureID)-1)
	{
		return;
	}

	glDeleteTextures(1, &texture);
}

internal u16 NativeRenderer_PackRGB24ToPSX15(u8 r, u8 g, u8 b)
{
	return (u16)(((r >> 3) & 0x1f) | (((g >> 3) & 0x1f) << 5) | (((b >> 3) & 0x1f) << 10));
}

internal float NativeRenderer_PSXColorComponentFloat(u8 value)
{
	const u8 psx8 = (u8)((value >> 3) << 3);
	return (float)psx8 / 255.0f;
}

internal int NativeRenderer_ClipVRAMRect(RECT16 *out, int x, int y, int w, int h)
{
	if ((w <= 0) || (h <= 0))
	{
		return 0;
	}

	if (x < 0)
	{
		w += x;
		x = 0;
	}
	if (y < 0)
	{
		h += y;
		y = 0;
	}
	if (x + w > VRAM_WIDTH)
	{
		w = VRAM_WIDTH - x;
	}
	if (y + h > VRAM_HEIGHT)
	{
		h = VRAM_HEIGHT - y;
	}
	if ((w <= 0) || (h <= 0))
	{
		return 0;
	}

	out->x = (s16)x;
	out->y = (s16)y;
	out->w = (s16)w;
	out->h = (s16)h;
	return 1;
}

internal int NativeRenderer_DirtyRectContains(const RECT16 *outer, const RECT16 *inner)
{
	const int outerRight = outer->x + outer->w;
	const int outerBottom = outer->y + outer->h;
	const int innerRight = inner->x + inner->w;
	const int innerBottom = inner->y + inner->h;

	return (outer->x <= inner->x) && (outer->y <= inner->y) && (outerRight >= innerRight) && (outerBottom >= innerBottom);
}

internal int NativeRenderer_TryMergeDirtyRect(RECT16 *dst, const RECT16 *src)
{
	const int dstRight = dst->x + dst->w;
	const int dstBottom = dst->y + dst->h;
	const int srcRight = src->x + src->w;
	const int srcBottom = src->y + src->h;

	if ((dst->y == src->y) && (dst->h == src->h) && (src->x <= dstRight) && (dst->x <= srcRight))
	{
		const int x0 = (src->x < dst->x) ? src->x : dst->x;
		const int x1 = (srcRight > dstRight) ? srcRight : dstRight;
		dst->x = (s16)x0;
		dst->w = (s16)(x1 - x0);
		return 1;
	}

	if ((dst->x == src->x) && (dst->w == src->w) && (src->y <= dstBottom) && (dst->y <= srcBottom))
	{
		const int y0 = (src->y < dst->y) ? src->y : dst->y;
		const int y1 = (srcBottom > dstBottom) ? srcBottom : dstBottom;
		dst->y = (s16)y0;
		dst->h = (s16)(y1 - y0);
		return 1;
	}

	return 0;
}

internal void NativeRenderer_AppendCpuDirtyRect(const RECT16 *rect)
{
	for (s32 i = 0; i < s_vram.cpuDirtyRectCount; i++)
	{
		if (NativeRenderer_DirtyRectContains(&s_vram.cpuDirtyRects[i], rect))
		{
			return;
		}

		if (NativeRenderer_DirtyRectContains(rect, &s_vram.cpuDirtyRects[i]))
		{
			s_vram.cpuDirtyRects[i] = *rect;
			return;
		}

		if (NativeRenderer_TryMergeDirtyRect(&s_vram.cpuDirtyRects[i], rect))
		{
			return;
		}
	}

	if (s_vram.cpuDirtyRectCount >= NATIVE_VRAM_DIRTY_RECT_CAP)
	{
		NativeRenderer_UpdateVRAM();
	}

	if (s_vram.cpuDirtyRectCount < NATIVE_VRAM_DIRTY_RECT_CAP)
	{
		s_vram.cpuDirtyRects[s_vram.cpuDirtyRectCount] = *rect;
		s_vram.cpuDirtyRectCount++;
	}
}

internal void NativeRenderer_MarkVRAMDirty(int x, int y, int w, int h)
{
	RECT16 rect;

	if (!NativeRenderer_ClipVRAMRect(&rect, x, y, w, h))
	{
		return;
	}

	NativeRenderer_AppendCpuDirtyRect(&rect);
}

internal void NativeRenderer_MarkGpuVRAMNewer(int x, int y, int w, int h)
{
	RECT16 rect;

	if (!NativeRenderer_ClipVRAMRect(&rect, x, y, w, h))
	{
		return;
	}

	const int tileX0 = rect.x / NATIVE_VRAM_TILE_SIZE;
	const int tileY0 = rect.y / NATIVE_VRAM_TILE_SIZE;
	const int tileX1 = (rect.x + rect.w - 1) / NATIVE_VRAM_TILE_SIZE;
	const int tileY1 = (rect.y + rect.h - 1) / NATIVE_VRAM_TILE_SIZE;

	for (int tileY = tileY0; tileY <= tileY1; tileY++)
	{
		for (int tileX = tileX0; tileX <= tileX1; tileX++)
		{
			const int tileIndex = tileY * NATIVE_VRAM_TILE_COLS + tileX;
			s_vram.gpuNewerTiles[tileIndex >> 5] |= 1u << (tileIndex & 31);
		}
	}
}

void NativeRenderer_ClearVRAM(int x, int y, int w, int h, u8 r, u8 g, u8 b)
{
	u16 *dst = s_vram.cpuPixels + x + y * VRAM_WIDTH;
	const u16 color = NativeRenderer_PackRGB24ToPSX15(r, g, b);

	if (x + w > VRAM_WIDTH)
	{
		w = VRAM_WIDTH - x;
	}

	if (y + h > VRAM_HEIGHT)
	{
		h = VRAM_HEIGHT - y;
	}

	// clear VRAM region with given color
	for (int i = 0; i < h; i++)
	{
		u16 *tmp = dst;

		for (int j = 0; j < w; j++)
		{
			*tmp++ = color;
		}

		dst += VRAM_WIDTH;
	}

	NativeRenderer_MarkVRAMDirty(x, y, w, h);
}

void NativeRenderer_Clear(int x, int y, int w, int h, u8 r, u8 g, u8 b)
{
	if ((w <= 0) || (h <= 0))
	{
		return;
	}

	int displayX = activeDispEnv.disp.x;
	int displayY = activeDispEnv.disp.y;
	int displayW = activeDispEnv.disp.w;
	int displayH = activeDispEnv.disp.h;

	if ((displayW <= 0) || (displayH <= 0))
	{
		displayX = activeDrawEnv.clip.x;
		displayY = activeDrawEnv.clip.y;
		displayW = activeDrawEnv.clip.w;
		displayH = activeDrawEnv.clip.h;
	}

	if ((displayW <= 0) || (displayH <= 0))
	{
		return;
	}

	const int clearRight = x + w;
	const int clearBottom = y + h;
	const int displayRight = displayX + displayW;
	const int displayBottom = displayY + displayH;

	const int overlapX = x > displayX ? x : displayX;
	const int overlapY = y > displayY ? y : displayY;
	const int overlapRight = clearRight < displayRight ? clearRight : displayRight;
	const int overlapBottom = clearBottom < displayBottom ? clearBottom : displayBottom;

	if ((overlapRight <= overlapX) || (overlapBottom <= overlapY))
	{
		return;
	}

	const int relX = overlapX - displayX;
	const int relBottom = overlapBottom - displayY;
	const int scissorX = relX;
	const int scissorY = displayH - relBottom;
	const int scissorW = overlapRight - overlapX;
	const int scissorH = overlapBottom - overlapY;

	if ((scissorW <= 0) || (scissorH <= 0))
	{
		return;
	}

	GLint previousScissorBox[4];
	const GLboolean previousScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
	glGetIntegerv(GL_SCISSOR_BOX, previousScissorBox);

	glEnable(GL_SCISSOR_TEST);
	glScissor((GLint)(scissorX * s_boundScaleX + 0.5f), (GLint)(scissorY * s_boundScaleY + 0.5f), (GLsizei)(scissorW * s_boundScaleX + 0.5f),
	          (GLsizei)(scissorH * s_boundScaleY + 0.5f));
	glClearColor(NativeRenderer_PSXColorComponentFloat(r), NativeRenderer_PSXColorComponentFloat(g), NativeRenderer_PSXColorComponentFloat(b), 0.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	NativeRenderer_ClearSlitMask();

	if (previousScissorEnabled)
	{
		glEnable(GL_SCISSOR_TEST);
		glScissor(previousScissorBox[0], previousScissorBox[1], previousScissorBox[2], previousScissorBox[3]);
	}
	else
	{
		glDisable(GL_SCISSOR_TEST);
	}

	s_previousScissorState = previousScissorEnabled ? 1 : 0;
}

void NativeRenderer_SaveVRAM(const char *outputFileName, int x, int y, int width, int height, int bReadFromFrameBuffer)
{
#define FLIP_Y (VRAM_HEIGHT - i - 1)

	(void)x;
	(void)y;
	(void)bReadFromFrameBuffer;

	NativeRenderer_SyncGpuVRAMToCPU(0, 0, VRAM_WIDTH, VRAM_HEIGHT);

	FILE *fp = fopen(outputFileName, "wb");
	if (fp == NULL)
	{
		return;
	}

	u8 TGAheader[12] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0};
	u8 header[6];
	header[0] = (width % 256);
	header[1] = (width / 256);
	header[2] = (height % 256);
	header[3] = (height / 256);
	header[4] = 16;
	header[5] = 0;

	fwrite(TGAheader, sizeof(u8), 12, fp);
	fwrite(header, sizeof(u8), 6, fp);

	for (int i = 0; i < VRAM_HEIGHT; i++)
	{
		fwrite(s_vram.cpuPixels + VRAM_WIDTH * FLIP_Y, sizeof(u16), VRAM_WIDTH, fp);
	}

	fclose(fp);

#undef FLIP_Y
}

internal void NativeRenderer_SyncGpuVRAMToCPU(int x, int y, int w, int h)
{
	RECT16 readRect;

	if (!NativeRenderer_ClipVRAMRect(&readRect, x, y, w, h))
	{
		return;
	}

	const int tileX0 = readRect.x / NATIVE_VRAM_TILE_SIZE;
	const int tileY0 = readRect.y / NATIVE_VRAM_TILE_SIZE;
	const int tileX1 = (readRect.x + readRect.w - 1) / NATIVE_VRAM_TILE_SIZE;
	const int tileY1 = (readRect.y + readRect.h - 1) / NATIVE_VRAM_TILE_SIZE;
	b32 needsReadback = false;

	for (int tileY = tileY0; tileY <= tileY1 && !needsReadback; tileY++)
	{
		for (int tileX = tileX0; tileX <= tileX1; tileX++)
		{
			const int tileIndex = tileY * NATIVE_VRAM_TILE_COLS + tileX;
			if ((s_vram.gpuNewerTiles[tileIndex >> 5] & (1u << (tileIndex & 31))) != 0)
			{
				needsReadback = true;
				break;
			}
		}
	}

	if (!needsReadback)
	{
		return;
	}

	readRect.x = (s16)(tileX0 * NATIVE_VRAM_TILE_SIZE);
	readRect.y = (s16)(tileY0 * NATIVE_VRAM_TILE_SIZE);
	readRect.w = (s16)((tileX1 - tileX0 + 1) * NATIVE_VRAM_TILE_SIZE);
	readRect.h = (s16)((tileY1 - tileY0 + 1) * NATIVE_VRAM_TILE_SIZE);

	// CPU writes must reach the persistent texture before a GPU-authored region
	// is read back, preserving PS1 VRAM command order in the split host mirror.
	NativeRenderer_UpdateVRAM();

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_FRAMEBUFFER_READBACK);
	GLint previousReadFramebuffer;
	GLint previousPackRowLength;
	GLint previousPackAlignment;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
	glGetIntegerv(GL_PACK_ROW_LENGTH, &previousPackRowLength);
	glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);

	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_glVramFramebuffer);
	glPixelStorei(GL_PACK_ROW_LENGTH, VRAM_WIDTH);
	glPixelStorei(GL_PACK_ALIGNMENT, sizeof(u16));
	glReadPixels(readRect.x, readRect.y, readRect.w, readRect.h, VRAM_FORMAT, GL_UNSIGNED_BYTE,
	             s_vram.cpuPixels + (size_t)readRect.y * VRAM_WIDTH + readRect.x);

	for (int tileY = tileY0; tileY <= tileY1; tileY++)
	{
		for (int tileX = tileX0; tileX <= tileX1; tileX++)
		{
			const int tileIndex = tileY * NATIVE_VRAM_TILE_COLS + tileX;
			s_vram.gpuNewerTiles[tileIndex >> 5] &= ~(1u << (tileIndex & 31));
		}
	}

	glPixelStorei(GL_PACK_ROW_LENGTH, previousPackRowLength);
	glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previousReadFramebuffer);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_FRAMEBUFFER_READBACK);
}

internal void NativeRenderer_ResolveVRAMRead(int x, int y, int w, int h)
{
	NativeRenderer_SyncGpuVRAMToCPU(x, y, w, h);
}

internal int NativeRenderer_RectEquals(const RECT16 *a, const RECT16 *b)
{
	return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

internal void NativeRenderer_FlushOffscreenToVRAM(void)
{
	if (s_previousOffscreen.w <= 0 || s_previousOffscreen.h <= 0)
	{
		return;
	}

	// NOTE(aalhendi): Native offscreen draws produce RGBA pixels. Pack them into
	// the persistent 5:5:5:1 VRAM texture instead of reading them through the CPU.
	NativeRenderer_GpuPackTextureToVRAM(s_offscreenRenderTarget.texture, s_previousOffscreen.x, s_previousOffscreen.y, s_previousOffscreen.w,
	                                    s_previousOffscreen.h, true);
}

internal void NativeRenderer_SetScissorState(int enable)
{
	if (s_previousScissorState == enable)
	{
		return;
	}

	if (s_previousScissorState)
	{
		glDisable(GL_SCISSOR_TEST);
	}
	else
	{
		glEnable(GL_SCISSOR_TEST);
	}
	s_previousScissorState = enable;
}

void NativeRenderer_SetOffscreenState(const RECT16 *offscreenRect, int enable)
{
	const int sameOffscreenRect = NativeRenderer_RectEquals(&s_previousOffscreen, offscreenRect);
	if (!enable && !s_previousOffscreenState)
	{
		return;
	}

	if (enable && s_previousOffscreenState && sameOffscreenRect)
	{
		return;
	}

	if (enable)
	{
		if (s_previousOffscreenState)
		{
			NativeRenderer_FlushOffscreenToVRAM();
		}

		s_previousOffscreenState = 1;
		NativeRenderer_EnsureRenderTarget(&s_offscreenRenderTarget, offscreenRect->w, offscreenRect->h);
		s_previousOffscreen = *offscreenRect;
		NativeRenderer_LoadRenderTargetFromVRAM(&s_offscreenRenderTarget, offscreenRect->x, offscreenRect->y);
	}
	else
	{
		s_previousOffscreenState = 0;

		NativeRenderer_FlushOffscreenToVRAM();
		NativeRenderer_BindMainRenderTarget();
		NativeRenderer_SetViewPort(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height);
	}
}

void NativeRenderer_SetProjection(const RECT16 *drawRect, const DISPENV *displayEnv, int offscreen)
{
	if (offscreen)
	{
		NativeRenderer_Ortho2D(0, drawRect->w, drawRect->h, 0, -1.0f, 1.0f);
		return;
	}

	const int displayW = displayEnv->disp.w > 0 ? displayEnv->disp.w : 1;
	const int displayH = displayEnv->disp.h > 0 ? displayEnv->disp.h : 1;
	NativeRenderer_Ortho2D(0, displayW, displayH, 0, -1.0f, 1.0f);
}

// NOTE(aalhendi): Pack an RGBA render texture straight into the RG8 VRAM texture
// on the GPU, no CPU round trip. Restore or invalidate the render-state caches
// disturbed by this native bridge before the submit run continues.
internal void NativeRenderer_GpuPackTextureToVRAM(TextureID sourceTexture, int x, int y, int w, int h, b32 flipY)
{
	const ShaderID previousShader = s_previousShader;
	const TextureID previousTexture = s_lastBoundTexture;
	const BlendMode previousBlendMode = s_previousBlendMode;
	const int previousScissorState = s_previousScissorState;

	NativeRenderer_UpdateVRAM();

	glBindFramebuffer(GL_FRAMEBUFFER, s_glVramFramebuffer);

	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glViewport(x, y, w, h);

	glUseProgram(s_packShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, sourceTexture);
	glUniform1i(s_packFlipYLoc, flipY);

	glBindVertexArray(s_vramQuadVAO);
	NativeRenderer_DrawTriangles(0, 2);
	if (s_boundVertexBuffer >= 0)
	{
		glBindVertexArray(s_glVertexArray[s_boundVertexBuffer]);
	}
	else
	{
		glBindVertexArray(0);
	}

	if (s_previousOffscreenState)
	{
		glBindFramebuffer(GL_FRAMEBUFFER, s_offscreenRenderTarget.framebuffer);
		s_boundScaleX = 1.0f;
		s_boundScaleY = 1.0f;
		glViewport(0, 0, s_offscreenRenderTarget.width, s_offscreenRenderTarget.height);
	}
	else
	{
		NativeRenderer_BindMainRenderTarget();
		glViewport(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height);
	}

	glUseProgram(previousShader == (ShaderID)-1 ? 0 : previousShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, previousTexture == (TextureID)-1 ? 0 : previousTexture);
	s_previousShader = previousShader;
	s_lastBoundTexture = previousTexture;
	s_previousBlendMode = BM_NONE;
	s_fontEdges = -1;
	s_previousScissorState = 0;
	NativeRenderer_SetBlendMode(previousBlendMode);
	NativeRenderer_SetScissorState(previousScissorState);
	NativeRenderer_MarkGpuVRAMNewer(x, y, w, h);
}

// NOTE(aalhendi): PS1 draws into VRAM and can texture from that same VRAM. Native
// mirrors that by flushing pending CPU VRAM writes, then packing the presented
// framebuffer into the persistent RG8 VRAM texture. CPU-side VRAM reads pull from
// that packed texture lazily, avoiding the old per-frame GPU->CPU->GPU round trip.
void NativeRenderer_StoreFrameBuffer(int x, int y, int w, int h)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_FRAMEBUFFER_STORE);

	NativeRenderer_GpuPackTextureToVRAM(s_mainRenderTarget.texture, x, y, w, h, true);

	NativePerf_EndScope(NATIVE_PERF_BUCKET_FRAMEBUFFER_STORE);
}

void NativeRenderer_CopyVRAM(u16 *src, int x, int y, int w, int h, int dst_x, int dst_y)
{
	int stride = w;

	if (!src)
	{
		// NOTE(aalhendi): MoveImage reads exactly its PS1 VRAM source rectangle. Resolve only that
		// GPU-authored region into the CPU mirror before copying it.
		NativeRenderer_ResolveVRAMRead(x, y, w, h);
		src = s_vram.cpuPixels;
		stride = VRAM_WIDTH;
	}

	src += x + y * stride;

	u16 *dst = s_vram.cpuPixels + dst_x + dst_y * VRAM_WIDTH;

	for (int i = 0; i < h; i++)
	{
		SDL_memcpy(dst, src, w * sizeof(u16));
		dst += VRAM_WIDTH;
		src += stride;
	}

	NativeRenderer_MarkVRAMDirty(dst_x, dst_y, w, h);
}

void NativeRenderer_ReadVRAM(u16 *dst, int x, int y, int dst_w, int dst_h)
{
	NativeRenderer_ResolveVRAMRead(x, y, dst_w, dst_h);

	u16 *src = s_vram.cpuPixels + x + VRAM_WIDTH * y;

	for (int i = 0; i < dst_h; i++)
	{
		SDL_memcpy(dst, src, dst_w * sizeof(u16));
		dst += dst_w;
		src += VRAM_WIDTH;
	}
}

int NativeRenderer_GetVRAMStateSize(void)
{
	return (int)sizeof(s_vram.cpuPixels);
}

int NativeRenderer_CaptureVRAMState(void *dst, int dstSize)
{
	if ((dst == NULL) || (dstSize < (int)sizeof(s_vram.cpuPixels)))
	{
		return 0;
	}

	// NOTE(aalhendi): Save-states own the CPU-side PSX VRAM mirror, not GL
	// textures. Pull pending GPU-authored VRAM into the mirror first.
	NativeRenderer_SyncGpuVRAMToCPU(0, 0, VRAM_WIDTH, VRAM_HEIGHT);
	SDL_memcpy(dst, s_vram.cpuPixels, sizeof(s_vram.cpuPixels));
	return 1;
}

int NativeRenderer_RestoreVRAMState(const void *src, int srcSize)
{
	local_persist const RECT16 zeroRect = {0, 0, 0, 0};

	if ((src == NULL) || (srcSize < (int)sizeof(s_vram.cpuPixels)))
	{
		return 0;
	}

	SDL_memcpy(s_vram.cpuPixels, src, sizeof(s_vram.cpuPixels));
	// NOTE(aalhendi): Restored VRAM is authoritative PSX state. Host GL caches
	// are rebuildable, so mark all of VRAM dirty and drop stale bindings.
	s_vram.cpuDirtyRectCount = 0;
	SDL_memset(s_vram.gpuNewerTiles, 0, sizeof(s_vram.gpuNewerTiles));
	NativeRenderer_MarkVRAMDirty(0, 0, VRAM_WIDTH, VRAM_HEIGHT);
	s_mainRenderTarget.width = 0;
	s_mainRenderTarget.height = 0;
	s_offscreenRenderTarget.width = 0;
	s_offscreenRenderTarget.height = 0;
	s_previousOffscreen = zeroRect;
	s_previousOffscreenState = 0;
	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
	return 1;
}

void NativeRenderer_UpdateVRAM(void)
{
	if (s_vram.cpuDirtyRectCount == 0)
	{
		return;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_RENDERER_UPDATE_VRAM);

	const s32 rectCount = s_vram.cpuDirtyRectCount;
	s_vram.cpuDirtyRectCount = 0;

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, s_vram.texture);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, VRAM_WIDTH);
	for (s32 i = 0; i < rectCount; i++)
	{
		const RECT16 r = s_vram.cpuDirtyRects[i];
		glTexSubImage2D(GL_TEXTURE_2D, 0, r.x, r.y, r.w, r.h, VRAM_FORMAT, GL_UNSIGNED_BYTE, s_vram.cpuPixels + (size_t)r.y * VRAM_WIDTH + r.x);
	}
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	s_lastBoundTexture = (TextureID)-1;

	NativePerf_EndScope(NATIVE_PERF_BUCKET_RENDERER_UPDATE_VRAM);
}

//----------------------------------------------------------------------------------------
// Presentation effects (the launcher's Graphics settings): the PSX frame is decoded
// from VRAM at its own size, optionally anti-aliased (FXAA), upscaled to the window
// (nearest, bilinear, or AMD FidelityFX Super Resolution 1: EASU then RCAS), then
// given an optional CRT look and a brightness curve. With every setting at its
// default the frame goes straight from VRAM to the window as before.

struct NativePostTarget
{
	GLuint texture;
	GLuint framebuffer;
	int width;
	int height;
};

global_variable struct NativePostTarget s_postSource;
global_variable struct NativePostTarget s_postAntialiased;
global_variable struct NativePostTarget s_postUpscaled;
global_variable int s_postFxState; // 0 not built yet, 1 ready, -1 failed (fall back to the plain path)

global_variable GLuint s_postFxaaShader;
global_variable GLint s_postFxaaTexelLoc = -1;
global_variable GLuint s_postEasuShader;
global_variable GLint s_postEasuInSizeLoc = -1;
global_variable GLint s_postEasuOutSizeLoc = -1;
global_variable GLuint s_postFinalShader;
global_variable GLint s_postFinalInSizeLoc = -1;
global_variable GLint s_postFinalSrcSizeLoc = -1;
global_variable GLint s_postFinalRcasLoc = -1;
global_variable GLint s_postFinalCrtLoc = -1;
global_variable GLint s_postFinalGammaLoc = -1;

#define NATIVE_POST_VERTEX                              \
	"#ifdef VERTEX\n"                                   \
	"attribute vec2 a_position;\n"                      \
	"varying vec2 v_uv;\n"                              \
	"void main() {\n"                                   \
	"\tv_uv = a_position * 0.5 + 0.5;\n"                \
	"\tgl_Position = vec4(a_position, 0.0, 1.0);\n"     \
	"}\n"                                               \
	"#endif\n"

// FXAA (Timothy Lottes' algorithm, the compact public-domain form).
global_variable const char *ctr_post_fxaa_shader = NATIVE_POST_VERTEX
	"#ifdef FRAGMENT\n"
	"varying vec2 v_uv;\n"
	"uniform sampler2D s_texture;\n"
	"uniform vec2 texel;\n"
	"float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
	"void main() {\n"
	"\tvec3 rgbNW = texture2D(s_texture, v_uv + vec2(-1.0, -1.0) * texel).rgb;\n"
	"\tvec3 rgbNE = texture2D(s_texture, v_uv + vec2(1.0, -1.0) * texel).rgb;\n"
	"\tvec3 rgbSW = texture2D(s_texture, v_uv + vec2(-1.0, 1.0) * texel).rgb;\n"
	"\tvec3 rgbSE = texture2D(s_texture, v_uv + vec2(1.0, 1.0) * texel).rgb;\n"
	"\tvec3 rgbM = texture2D(s_texture, v_uv).rgb;\n"
	"\tfloat lumaNW = luma(rgbNW), lumaNE = luma(rgbNE), lumaSW = luma(rgbSW), lumaSE = luma(rgbSE), lumaM = luma(rgbM);\n"
	"\tfloat lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));\n"
	"\tfloat lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));\n"
	"\tvec2 dir = vec2(-((lumaNW + lumaNE) - (lumaSW + lumaSE)), (lumaNW + lumaSW) - (lumaNE + lumaSE));\n"
	"\tfloat dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * (1.0 / 8.0)), 1.0 / 128.0);\n"
	"\tfloat rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);\n"
	"\tdir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * texel;\n"
	"\tvec3 rgbA = 0.5 * (texture2D(s_texture, v_uv + dir * (1.0 / 3.0 - 0.5)).rgb +\n"
	"\t                   texture2D(s_texture, v_uv + dir * (2.0 / 3.0 - 0.5)).rgb);\n"
	"\tvec3 rgbB = rgbA * 0.5 + 0.25 * (texture2D(s_texture, v_uv + dir * -0.5).rgb +\n"
	"\t                                 texture2D(s_texture, v_uv + dir * 0.5).rgb);\n"
	"\tfloat lumaB = luma(rgbB);\n"
	"\tfragColor = vec4(((lumaB < lumaMin) || (lumaB > lumaMax)) ? rgbA : rgbB, 1.0);\n"
	"}\n"
	"#endif\n";

// FSR 1 EASU (Edge Adaptive Spatial Upsampling), after AMD's ffx_fsr1.h (MIT):
// a 12-tap Lanczos-2 shaped along the local edge direction, clamped to the
// four nearest texels. Taps are fetched one by one (no textureGather in GLSL 1.40).
global_variable const char *ctr_post_easu_shader = NATIVE_POST_VERTEX
	"#ifdef FRAGMENT\n"
	"uniform sampler2D s_texture;\n"
	"uniform vec2 inSize;\n"
	"uniform vec2 outSize;\n"
	"vec3 tap(ivec2 p) { return texelFetch(s_texture, clamp(p, ivec2(0), ivec2(inSize) - 1), 0).rgb; }\n"
	"float lumaOf(vec3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }\n"
	"float rcpLo(float x) { return 1.0 / max(x, 1.0e-8); }\n"
	"void easuSet(inout vec2 dir, inout float len, float w, float lA, float lB, float lC, float lD, float lE) {\n"
	"\t// 0 A 0 / B C D / 0 E 0\n"
	"\tfloat dc = lD - lC, cb = lC - lB;\n"
	"\tfloat lenX = rcpLo(max(abs(dc), abs(cb)));\n"
	"\tfloat dirX = lD - lB;\n"
	"\tdir.x += dirX * w;\n"
	"\tlenX = clamp(abs(dirX) * lenX, 0.0, 1.0);\n"
	"\tlen += lenX * lenX * w;\n"
	"\tfloat ec = lE - lC, ca = lC - lA;\n"
	"\tfloat lenY = rcpLo(max(abs(ec), abs(ca)));\n"
	"\tfloat dirY = lE - lA;\n"
	"\tdir.y += dirY * w;\n"
	"\tlenY = clamp(abs(dirY) * lenY, 0.0, 1.0);\n"
	"\tlen += lenY * lenY * w;\n"
	"}\n"
	"void easuTap(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c) {\n"
	"\tvec2 v = vec2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x) * len;\n"
	"\tfloat d2 = min(v.x * v.x + v.y * v.y, clp);\n"
	"\tfloat wB = 2.0 / 5.0 * d2 - 1.0;\n"
	"\tfloat wA = lob * d2 - 1.0;\n"
	"\twB *= wB;\n"
	"\twA *= wA;\n"
	"\twB = 25.0 / 16.0 * wB - (25.0 / 16.0 - 1.0);\n"
	"\tfloat w = wB * wA;\n"
	"\taC += c * w;\n"
	"\taW += w;\n"
	"}\n"
	"void main() {\n"
	"\tvec2 pp = (floor(gl_FragCoord.xy) + 0.5) * (inSize / outSize) - 0.5;\n"
	"\tvec2 fp = floor(pp);\n"
	"\tpp -= fp;\n"
	"\tivec2 f0 = ivec2(fp);\n"
	"\t//    b c\n"
	"\t//  e f g h\n"
	"\t//  i j k l\n"
	"\t//    n o\n"
	"\tvec3 b = tap(f0 + ivec2(0, -1)), c = tap(f0 + ivec2(1, -1));\n"
	"\tvec3 e = tap(f0 + ivec2(-1, 0)), f = tap(f0), g = tap(f0 + ivec2(1, 0)), h = tap(f0 + ivec2(2, 0));\n"
	"\tvec3 i = tap(f0 + ivec2(-1, 1)), j = tap(f0 + ivec2(0, 1)), k = tap(f0 + ivec2(1, 1)), l = tap(f0 + ivec2(2, 1));\n"
	"\tvec3 n = tap(f0 + ivec2(0, 2)), o = tap(f0 + ivec2(1, 2));\n"
	"\tfloat bL = lumaOf(b), cL = lumaOf(c), eL = lumaOf(e), fL = lumaOf(f), gL = lumaOf(g), hL = lumaOf(h);\n"
	"\tfloat iL = lumaOf(i), jL = lumaOf(j), kL = lumaOf(k), lL = lumaOf(l), nL = lumaOf(n), oL = lumaOf(o);\n"
	"\tvec2 dir = vec2(0.0);\n"
	"\tfloat len = 0.0;\n"
	"\teasuSet(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);\n"
	"\teasuSet(dir, len, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);\n"
	"\teasuSet(dir, len, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);\n"
	"\teasuSet(dir, len, pp.x * pp.y, gL, jL, kL, lL, oL);\n"
	"\tvec2 dir2 = dir * dir;\n"
	"\tfloat dirR = dir2.x + dir2.y;\n"
	"\tbool zro = dirR < (1.0 / 32768.0);\n"
	"\tdirR = zro ? 1.0 : inversesqrt(dirR);\n"
	"\tdir.x = zro ? 1.0 : dir.x;\n"
	"\tdir *= vec2(dirR);\n"
	"\tlen = len * 0.5;\n"
	"\tlen *= len;\n"
	"\tfloat stretch = (dir.x * dir.x + dir.y * dir.y) * rcpLo(max(abs(dir.x), abs(dir.y)));\n"
	"\tvec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);\n"
	"\tfloat lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;\n"
	"\tfloat clp = 1.0 / lob;\n"
	"\tvec3 min4 = min(min(f, g), min(j, k));\n"
	"\tvec3 max4 = max(max(f, g), max(j, k));\n"
	"\tvec3 aC = vec3(0.0);\n"
	"\tfloat aW = 0.0;\n"
	"\teasuTap(aC, aW, vec2(0.0, -1.0) - pp, dir, len2, lob, clp, b);\n"
	"\teasuTap(aC, aW, vec2(1.0, -1.0) - pp, dir, len2, lob, clp, c);\n"
	"\teasuTap(aC, aW, vec2(-1.0, 1.0) - pp, dir, len2, lob, clp, i);\n"
	"\teasuTap(aC, aW, vec2(0.0, 1.0) - pp, dir, len2, lob, clp, j);\n"
	"\teasuTap(aC, aW, vec2(0.0, 0.0) - pp, dir, len2, lob, clp, f);\n"
	"\teasuTap(aC, aW, vec2(-1.0, 0.0) - pp, dir, len2, lob, clp, e);\n"
	"\teasuTap(aC, aW, vec2(1.0, 1.0) - pp, dir, len2, lob, clp, k);\n"
	"\teasuTap(aC, aW, vec2(2.0, 1.0) - pp, dir, len2, lob, clp, l);\n"
	"\teasuTap(aC, aW, vec2(2.0, 0.0) - pp, dir, len2, lob, clp, h);\n"
	"\teasuTap(aC, aW, vec2(1.0, 0.0) - pp, dir, len2, lob, clp, g);\n"
	"\teasuTap(aC, aW, vec2(1.0, 2.0) - pp, dir, len2, lob, clp, o);\n"
	"\teasuTap(aC, aW, vec2(0.0, 2.0) - pp, dir, len2, lob, clp, n);\n"
	"\tfragColor = vec4(min(max4, max(min4, aC / max(aW, 1.0e-8))), 1.0);\n"
	"}\n"
	"#endif\n";

// The last pass, into the window: FSR 1 RCAS sharpening (when upscaled with
// EASU), the CRT look, and brightness.
global_variable const char *ctr_post_final_shader = NATIVE_POST_VERTEX
	"#ifdef FRAGMENT\n"
	"varying vec2 v_uv;\n"
	"uniform sampler2D s_texture;\n"
	"uniform vec2 inSize;\n"  // the texture read here
	"uniform vec2 srcSize;\n" // the PSX frame (for scanlines)
	"uniform float rcas;\n"   // 0 off, else exp2(-sharpness stops)
	"uniform int crt;\n"      // 0 off, 1 scanlines, 2 curved, 3 tube TV (ctr_native.ini's "true")
	"uniform float gamma;\n"
	"vec3 load(ivec2 p) { return texelFetch(s_texture, clamp(p, ivec2(0), ivec2(inSize) - 1), 0).rgb; }\n"
	"vec3 sharpened(vec2 uv) {\n"
	"\t// FSR 1 RCAS (Robust Contrast Adaptive Sharpening), after AMD's ffx_fsr1.h (MIT).\n"
	"\tivec2 p = ivec2(floor(uv * inSize));\n"
	"\tvec3 b = load(p + ivec2(0, -1)), d = load(p + ivec2(-1, 0)), e = load(p);\n"
	"\tvec3 f = load(p + ivec2(1, 0)), h = load(p + ivec2(0, 1));\n"
	"\tvec3 mn4 = min(min(b, d), min(f, h));\n"
	"\tvec3 mx4 = max(max(b, d), max(f, h));\n"
	"\tvec3 hitMin = mn4 / max(4.0 * mx4, vec3(1.0e-5));\n"
	"\tvec3 hitMax = (vec3(1.0) - mx4) / min(4.0 * mn4 - 4.0, vec3(-1.0e-5));\n"
	"\tvec3 lobeRGB = max(-hitMin, hitMax);\n"
	"\tfloat lobe = max(-(0.25 - (1.0 / 16.0)), min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * rcas;\n"
	"\treturn (lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0);\n"
	"}\n"
	// Tube TV: the picture as a TV's electron beam draws it, in linear light. Each of the PSX frame's lines is
	// a beam softened across (a TV's limited bandwidth) and a Gaussian down, wider where it is brighter, so dark
	// lines show the black between them and bright ones bloom into it; an aperture grille of the screen's own
	// pixels, a little glow around the bright parts, a curved screen with rounded corners and the black around
	// it. The only effect that draws a border: the others fill the window whatever its shape.
	"vec3 crtLinear(vec2 p) { vec3 c = texture2D(s_texture, p).rgb; return c * c; }\n"
	"vec3 crtLine(float x, float line) {\n"
	"\tfloat y = (line + 0.5) / srcSize.y;\n"
	"\tfloat dx = 0.6 / srcSize.x;\n"
	"\treturn crtLinear(vec2(x - dx, y)) * 0.25 + crtLinear(vec2(x, y)) * 0.5 + crtLinear(vec2(x + dx, y)) * 0.25;\n"
	"}\n"
	"vec3 crtBeam(vec3 color, float distance) {\n"
	"\tvec3 sigma = mix(vec3(0.24), vec3(0.46), sqrt(clamp(color, 0.0, 1.0)));\n"
	"\tvec3 d = vec3(distance) / sigma;\n"
	"\treturn color * exp(-0.5 * d * d) / (sigma * 2.5066);\n"
	"}\n"
	"vec3 trueCrt(vec2 uv) {\n"
	"\tfloat pos = uv.y * srcSize.y - 0.5;\n"
	"\tfloat line = floor(pos);\n"
	"\tfloat f = pos - line;\n"
	"\tvec3 light = crtBeam(crtLine(uv.x, line), f) + crtBeam(crtLine(uv.x, line + 1.0), 1.0 - f);\n"
	"\tvec2 g = vec2(2.5 / srcSize.x, 2.5 / srcSize.y);\n"
	"\tvec3 glow = crtLinear(uv + vec2(g.x, 0.0)) + crtLinear(uv - vec2(g.x, 0.0)) + crtLinear(uv + vec2(0.0, g.y)) + crtLinear(uv - vec2(0.0, g.y));\n"
	"\tlight += glow * 0.02;\n"
	"\tint m = int(mod(gl_FragCoord.x, 3.0));\n"
	"\tvec3 mask = vec3(0.72);\n"
	"\tif (m == 0) mask.r = 1.0; else if (m == 1) mask.g = 1.0; else mask.b = 1.0;\n"
	"\tlight *= mask * 1.22;\n"
	"\treturn sqrt(clamp(light, 0.0, 1.0));\n"
	"}\n"
	"void main() {\n"
	"\tvec2 uv = v_uv;\n"
	"\tif (crt == 2) {\n"
	// Curved CRT: the same bend, scaled so the corners stay on the window's corners and the picture fills it
	// (the middle of each edge reaches a little past the window, as a TV's overscan): no black anywhere.
	"\t\tvec2 c = uv * 2.0 - 1.0;\n"
	"\t\tvec2 k = vec2(0.045, 0.065);\n"
	"\t\tuv = c * (1.0 + c.yx * c.yx * k) / (1.0 + k) * 0.5 + 0.5;\n"
	"\t}\n"
	"\tif (crt == 3) {\n"
	"\t\tvec2 c = uv * 2.0 - 1.0;\n"
	"\t\tc.x *= 1.0 + c.y * c.y * 0.045;\n"
	"\t\tc.y *= 1.0 + c.x * c.x * 0.065;\n"
	"\t\tuv = c * 0.5 + 0.5;\n"
	"\t\tif (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) { fragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
	"\t\tvec2 corner = max(abs(uv * 2.0 - 1.0) - vec2(0.94), vec2(0.0));\n"
	"\t\tfloat edge = 1.0 - smoothstep(0.045, 0.06, length(corner));\n"
	"\t\tfloat vig = 16.0 * uv.x * uv.y * (1.0 - uv.x) * (1.0 - uv.y);\n"
	"\t\tvec3 tv = trueCrt(uv) * pow(clamp(vig, 0.0, 1.0), 0.12) * edge;\n"
	"\t\tfragColor = vec4(pow(clamp(tv, 0.0, 1.0), vec3(gamma)), 1.0);\n"
	"\t\treturn;\n"
	"\t}\n"
	"\tvec3 color = (rcas > 0.0) ? sharpened(uv) : texture2D(s_texture, uv).rgb;\n"
	"\tif (crt != 0) {\n"
	"\t\tfloat line = fract(uv.y * srcSize.y) - 0.5;\n"
	"\t\tfloat strength = (crt == 2) ? 0.5 : 0.35;\n"
	"\t\tcolor *= 1.0 - strength * (4.0 * line * line);\n"
	"\t\tcolor *= 1.0 + strength * 0.45;\n"
	"\t\tif (crt == 2) {\n"
	"\t\t\tint m = int(mod(gl_FragCoord.x, 3.0));\n"
	"\t\t\tvec3 mask = vec3(0.86);\n"
	"\t\t\tif (m == 0) mask.r = 1.08; else if (m == 1) mask.g = 1.08; else mask.b = 1.08;\n"
	"\t\t\tcolor *= mask;\n"
	// dark corners, never black: the edges keep at least half their light
	"\t\t\tfloat vig = 16.0 * uv.x * uv.y * (1.0 - uv.x) * (1.0 - uv.y);\n"
	"\t\t\tcolor *= mix(0.5, 1.0, pow(clamp(vig, 0.0, 1.0), 0.25));\n"
	"\t\t}\n"
	"\t}\n"
	"\tcolor = pow(clamp(color, 0.0, 1.0), vec3(gamma));\n"
	"\tfragColor = vec4(color, 1.0);\n"
	"}\n"
	"#endif\n";

internal int NativeRenderer_PostFxWanted(void)
{
	return (g_nativeConfig.upscale != NATIVE_UPSCALE_SHARP) || (g_nativeConfig.antialias != NATIVE_AA_OFF) ||
		(g_nativeConfig.crt != NATIVE_CRT_OFF) || (g_nativeConfig.brightness != 0);
}

internal int NativeRenderer_ProgramLinked(GLuint program)
{
	GLint linked = 0;

	if (program == 0)
	{
		return 0;
	}
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	return linked != 0;
}

internal void NativeRenderer_PostTarget(struct NativePostTarget *target, int width, int height, GLint filter)
{
	if (target->framebuffer == 0)
	{
		glGenTextures(1, &target->texture);
		glGenFramebuffers(1, &target->framebuffer);
		target->width = 0;
		target->height = 0;
	}

	glBindTexture(GL_TEXTURE_2D, target->texture);
	if ((target->width != width) || (target->height != height))
	{
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
		target->width = width;
		target->height = height;
	}
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	glBindTexture(GL_TEXTURE_2D, 0);
}

internal int NativeRenderer_InitPostFx(void)
{
	if (s_postFxState != 0)
	{
		return s_postFxState > 0;
	}

	s_postFxaaShader = NativeRenderer_Shader_Compile(ctr_post_fxaa_shader, false);
	s_postEasuShader = NativeRenderer_Shader_Compile(ctr_post_easu_shader, false);
	s_postFinalShader = NativeRenderer_Shader_Compile(ctr_post_final_shader, false);
	if (!NativeRenderer_ProgramLinked(s_postFxaaShader) || !NativeRenderer_ProgramLinked(s_postEasuShader) ||
		!NativeRenderer_ProgramLinked(s_postFinalShader))
	{
		NATIVE_RENDERER_ERROR("%s\n", "graphics effects unavailable on this GPU; showing the plain picture");
		s_postFxState = -1;
		return 0;
	}

	s_postFxaaTexelLoc = glGetUniformLocation(s_postFxaaShader, "texel");
	s_postEasuInSizeLoc = glGetUniformLocation(s_postEasuShader, "inSize");
	s_postEasuOutSizeLoc = glGetUniformLocation(s_postEasuShader, "outSize");
	s_postFinalInSizeLoc = glGetUniformLocation(s_postFinalShader, "inSize");
	s_postFinalSrcSizeLoc = glGetUniformLocation(s_postFinalShader, "srcSize");
	s_postFinalRcasLoc = glGetUniformLocation(s_postFinalShader, "rcas");
	s_postFinalCrtLoc = glGetUniformLocation(s_postFinalShader, "crt");
	s_postFinalGammaLoc = glGetUniformLocation(s_postFinalShader, "gamma");
	s_postFxState = 1;
	NATIVE_RENDERER_LOG("graphics effects: upscale %d, aa %d, crt %d, brightness %d\n", g_nativeConfig.upscale,
		g_nativeConfig.antialias, g_nativeConfig.crt, g_nativeConfig.brightness);
	return 1;
}

internal void NativeRenderer_PostPass(GLuint program, GLuint input, GLuint framebuffer, int x, int y, int w, int h)
{
	glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	glViewport(x, y, w, h);
	glUseProgram(program);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, input);
	glBindVertexArray(s_vramQuadVAO);
	NativeRenderer_DrawTriangles(0, 2);
}

// Returns 0 when the plain path should draw the frame instead.
internal int NativeRenderer_PresentPostFx(int displayX, int displayY, int displayW, int displayH)
{
	local_persist const float sharpnessStops[3] = {1.0f, 0.5f, 0.1f};
	const int psxW = displayW;
	const int psxH = displayH;
	const struct NativeRenderTarget *shown = s_shownTarget;
	if (s_presentMainTarget)
	{
		displayW = shown->width;
		displayH = shown->height;
	}
	const int viewW = s_presentViewport.w;
	const int viewH = s_presentViewport.h;
	const int fsr = (g_nativeConfig.upscale == NATIVE_UPSCALE_FSR) && ((viewW > displayW) || (viewH > displayH));
	GLuint frame;
	int frameW = displayW;
	int frameH = displayH;
	GLint finalFilter;

	if (!NativeRenderer_PostFxWanted() || (viewW <= 0) || (viewH <= 0) || !NativeRenderer_InitPostFx())
	{
		return 0;
	}

	glDisable(GL_STENCIL_TEST);

	// 1. The PSX frame, decoded from VRAM at its own size, or the main target at the internal resolution.
	if (s_presentMainTarget)
	{
		frame = shown->texture;
	}
	else
	{
		NativeRenderer_PostTarget(&s_postSource, displayW, displayH, GL_LINEAR);
		glBindFramebuffer(GL_FRAMEBUFFER, s_postSource.framebuffer);
		glViewport(0, 0, displayW, displayH);
		NativeRenderer_DrawVRAMRegion(displayX, displayY, displayW, displayH);
		frame = s_postSource.texture;
	}

	// 2. Anti-aliasing at the frame's size.
	if (g_nativeConfig.antialias == NATIVE_AA_FXAA)
	{
		NativeRenderer_PostTarget(&s_postAntialiased, displayW, displayH, GL_LINEAR);
		glUseProgram(s_postFxaaShader);
		glUniform2f(s_postFxaaTexelLoc, 1.0f / (float)displayW, 1.0f / (float)displayH);
		NativeRenderer_PostPass(s_postFxaaShader, frame, s_postAntialiased.framebuffer, 0, 0, displayW, displayH);
		frame = s_postAntialiased.texture;
	}

	// 3. FSR 1 EASU up to the window's size (RCAS follows in the last pass).
	if (fsr)
	{
		NativeRenderer_PostTarget(&s_postUpscaled, viewW, viewH, GL_NEAREST);
		glUseProgram(s_postEasuShader);
		glUniform2f(s_postEasuInSizeLoc, (float)displayW, (float)displayH);
		glUniform2f(s_postEasuOutSizeLoc, (float)viewW, (float)viewH);
		NativeRenderer_PostPass(s_postEasuShader, frame, s_postUpscaled.framebuffer, 0, 0, viewW, viewH);
		frame = s_postUpscaled.texture;
		frameW = viewW;
		frameH = viewH;
	}

	// 4. Into the window.
	finalFilter = (fsr || (g_nativeConfig.upscale == NATIVE_UPSCALE_SHARP)) ? GL_NEAREST : GL_LINEAR;
	glBindTexture(GL_TEXTURE_2D, frame);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, finalFilter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, finalFilter);
	glUseProgram(s_postFinalShader);
	glUniform2f(s_postFinalInSizeLoc, (float)frameW, (float)frameH);
	glUniform2f(s_postFinalSrcSizeLoc, (float)psxW, (float)psxH);
	glUniform1f(s_postFinalRcasLoc, fsr ? SDL_powf(2.0f, -sharpnessStops[g_nativeConfig.sharpness % 3]) : 0.0f);
	glUniform1i(s_postFinalCrtLoc, g_nativeConfig.crt);
	glUniform1f(s_postFinalGammaLoc, 1.0f - 0.12f * (float)g_nativeConfig.brightness);
	NativeRenderer_PostPass(s_postFinalShader, frame, 0, s_presentViewport.x, s_presentViewport.y, viewW, viewH);

	if ((frame == s_mainRenderTarget.texture) || (frame == s_hudWorldTarget.texture))
	{
		// the VRAM pack samples it next frame and needs NEAREST to keep each packed pixel whole
		glBindTexture(GL_TEXTURE_2D, frame);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}
	s_boundScaleX = 1.0f;
		s_boundScaleY = 1.0f;
	glBindTexture(GL_TEXTURE_2D, 0);
	glEnable(GL_STENCIL_TEST);
	return 1;
}

internal void NativeRenderer_DestroyPostFx(void)
{
	struct NativePostTarget *targets[3] = {&s_postSource, &s_postAntialiased, &s_postUpscaled};

	for (int i = 0; i < 3; i++)
	{
		if (targets[i]->framebuffer != 0)
		{
			glDeleteFramebuffers(1, &targets[i]->framebuffer);
			glDeleteTextures(1, &targets[i]->texture);
		}
		SDL_memset(targets[i], 0, sizeof(*targets[i]));
	}
	if (s_postFxState > 0)
	{
		glDeleteProgram(s_postFxaaShader);
		glDeleteProgram(s_postEasuShader);
		glDeleteProgram(s_postFinalShader);
	}
	s_postFxState = 0;
}

// Slits of sky (beard 2026-12-02, "fill thin slits in HD"): a level's pieces don't always meet. N. Sanity Beach's
// canyon wall stops short of the sand below it and the sky shows between them, on the PS1 too: a pixel or two
// there, a line at more pixels. At more pixels than the PS1's a sky pixel is filled, from the pieces on its two
// sides, when it is in a slit: a run of sky at most 1.5 PS1 pixels across, between two different track pieces, that
// stays that thin all along its length and ends in track pieces at both ends (a crack, closed all round). Kept: the
// sky between leaves or through a fence (see-through texels, slitMark), a notch in an outline against the sky (it
// opens into the sky), anything next to a kart, an effect or the HUD. Only the picture shown changes; the game's VRAM
// copy keeps the PS1's.
// Whole or not at all (beard 2026-12-05, "textures getting cut off"): a gap that tapers, thin at one end and wider
// at the other (Crash Cove's pink sky between two rock arches, the sky under its waterfall walkway), is left as it
// is. Filled where thin, it stopped in a hard straight edge where it grew wider, like a texture cut off.
// Black lines (beard 2026-12-05, "fill in the black lines too"): where no sky polygon is drawn the clear colour
// shows through a crack (nothing marked, 0). Where it shows black, such a pixel is filled by the same rules as sky,
// up to 3 PS1 pixels across: Sewer Speedway's pillars and walls leave black seams 2-3 pixels wide, on the PS1 too.
// The ground colour (beard 2026-12-05, "it should match the rest of the area's green, blend it into the grass"):
// Turbo Track's clear colour is lime green, close to its grass, and a flat strip of it shows under the far fence,
// up to about 5 PS1 pixels tall. Nothing drawn in a colour other than black is filled up to 8 PS1 pixels across
// (3 in split screen) from the side that looks like it (the grass, not the purple fence), that side's texture
// mirrored across its edge, so the grass runs on up to the fence. When neither side looks like it (Coco Park's
// blue clear colour between white pieces), it is left as it is. A wider run of sky between two pieces can be the
// real sky between two far ones. Open sky and a wide stretch of black stay as they are, and so do split screen's
// dividers (4 and 6 PS1 pixels).
// ponytail: followed 96 pixels along at most: a longer thin run counts as closed.
global_variable const char *ctr_fill_slits_shader = NATIVE_POST_VERTEX
	"#ifdef FRAGMENT\n"
	"varying vec2 v_uv;\n"
	"uniform sampler2D s_texture;\n"
	"uniform sampler2D s_mask;\n"
	"uniform vec2 texel;\n"
	"uniform vec2 reach; // 1.5 PS1 pixels across and down, in this picture's pixels (16 at most): sky\n"
	"uniform vec2 reachBlack; // 3 PS1 pixels, rounded down (32 at most): nothing drawn and black, a black line\n"
	"uniform vec2 reachGround; // 8 PS1 pixels, rounded down (64 at most; 3 in split screen): the ground colour\n"
	"float markAt(vec2 uv) { return floor(texture2D(s_mask, uv).r * 255.0 + 0.5); }\n"
	"bool trackPiece(float mark) { return (mark >= 2.0) && (mark <= 254.0); }\n"
	"bool blackAt(vec2 uv) { vec3 c = texture2D(s_texture, uv).rgb; return max(c.r, max(c.g, c.b)) < 0.2; }\n"
	"// A pixel of a gap. Sky and black lines (ground false): sky (1), or nothing drawn (0) where that shows black.\n"
	"// The ground (ground true): nothing drawn where that shows any other colour, the level's own ground colour.\n"
	"bool gapAt(vec2 uv, bool ground) {\n"
	"\tfloat mark = markAt(uv);\n"
	"\tif (mark == 1.0) { return !ground; }\n"
	"\tif (mark != 0.0) { return false; }\n"
	"\treturn blackAt(uv) != ground;\n"
	"}\n"
	"// The first pixel that isn't of the gap going step by step, within limit: its mark and how many steps; none: 0, 0.\n"
	"vec2 edge(vec2 uv, vec2 step, float limit, bool ground) {\n"
	"\tfor (int i = 1; i <= 64; i++) {\n"
	"\t\tif (float(i) > limit) { break; }\n"
	"\t\tvec2 p = uv + step * float(i);\n"
	"\t\tif (!gapAt(p, ground)) { return vec2(markAt(p), float(i)); }\n"
	"\t}\n"
	"\treturn vec2(0.0);\n"
	"}\n"
	"// The gap through uv across step, when thin: track pieces both sides at most limit apart: the steps to each side.\n"
	"vec2 thinRun(vec2 uv, vec2 step, float limit, bool ground) {\n"
	"\tvec2 a = edge(uv, step, limit, ground);\n"
	"\tvec2 b = edge(uv, -step, limit, ground);\n"
	"\treturn (trackPiece(a.x) && trackPiece(b.x) && (a.y + b.y - 1.0 <= limit)) ? vec2(a.y, b.y) : vec2(0.0);\n"
	"}\n"
	"// Following the thin run along `along`: true when it ends in a track piece (or the picture's edge), false when it\n"
	"// grows wider than limit anywhere (whole or not at all) or meets anything else.\n"
	"bool closedEnd(vec2 uv, vec2 across, vec2 along, float limit, bool ground) {\n"
	"\tvec2 p = uv;\n"
	"\tfor (int i = 0; i < 96; i++) {\n"
	"\t\tp += along;\n"
	"\t\tif (any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0)))) { return true; }\n"
	"\t\tif (!gapAt(p, ground)) {\n"
	"\t\t\tif (gapAt(p + across, ground)) { p += across; }\n"
	"\t\t\telse if (gapAt(p - across, ground)) { p -= across; }\n"
	"\t\t\telse { return trackPiece(markAt(p)); }\n"
	"\t\t}\n"
	"\t\tvec2 r = thinRun(p, across, limit, ground);\n"
	"\t\tif (r.x == 0.0) { return false; }\n"
	"\t\tp += across * floor((r.x - r.y) * 0.5);\n"
	"\t}\n"
	"\treturn true;\n"
	"}\n"
	"void main() {\n"
	"\tvec4 color = texture2D(s_texture, v_uv);\n"
	"\tbool ground = gapAt(v_uv, true);\n"
	"\tif (ground || gapAt(v_uv, false)) {\n"
	"\t\tvec2 across = ground ? reachGround : ((markAt(v_uv) == 0.0) ? reachBlack : reach);\n"
	"\t\tfor (int axis = 0; axis < 2; axis++) {\n"
	"\t\t\tvec2 d = (axis == 0) ? vec2(0.0, texel.y) : vec2(texel.x, 0.0);\n"
	"\t\t\tvec2 along = (axis == 0) ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);\n"
	"\t\t\tfloat limit = (axis == 0) ? across.y : across.x;\n"
	"\t\t\tvec2 a = edge(v_uv, d, limit, ground);\n"
	"\t\t\tvec2 b = edge(v_uv, -d, limit, ground);\n"
	"\t\t\tif (!(trackPiece(a.x) && trackPiece(b.x) && (ground || (a.x != b.x)) && (a.y + b.y - 1.0 <= limit))) { continue; }\n"
	"\t\t\tvec4 ca = texture2D(s_texture, v_uv + d * a.y);\n"
	"\t\t\tvec4 cb = texture2D(s_texture, v_uv - d * b.y);\n"
	"\t\t\t// The ground: from the side that looks like it, when one does (0.5 of 3, red, green and blue apart).\n"
	"\t\t\tfloat da = dot(abs(ca.rgb - color.rgb), vec3(1.0));\n"
	"\t\t\tfloat db = dot(abs(cb.rgb - color.rgb), vec3(1.0));\n"
	"\t\t\tif (ground && (min(da, db) >= 0.5)) { continue; }\n"
	"\t\t\tif (!(closedEnd(v_uv, d, along, limit, ground) && closedEnd(v_uv, d, -along, limit, ground))) { continue; }\n"
	"\t\t\tif (ground) {\n"
	"\t\t\t\t// That side's texture mirrored across its edge, into the next piece too (the grass is many pieces;\n"
	"\t\t\t\t// its edge pixel alone streaked it); its edge pixel where the mirror meets no track piece.\n"
	"\t\t\t\tbool useA = da <= db;\n"
	"\t\t\t\tvec2 s = useA ? d : -d;\n"
	"\t\t\t\tfloat k = useA ? a.y : b.y;\n"
	"\t\t\t\tvec2 mirror = v_uv + s * (2.0 * k - 1.0);\n"
	"\t\t\t\tcolor = trackPiece(markAt(mirror)) ? texture2D(s_texture, mirror) : (useA ? ca : cb);\n"
	"\t\t\t} else {\n"
	"\t\t\t\tcolor = (ca * b.y + cb * a.y) / (a.y + b.y);\n"
	"\t\t\t}\n"
	"\t\t\tbreak;\n"
	"\t\t}\n"
	"\t}\n"
	"\tfragColor = color;\n"
	"}\n"
	"#endif\n";

// The picture to show (shown: psxW x psxH PS1 pixels drawn at its own size) with its slits filled, or shown itself
// when slits aren't filled this frame.
internal const struct NativeRenderTarget *NativeRenderer_FillSlits(const struct NativeRenderTarget *shown, int psxW, int psxH)
{
	if ((s_slitMaskFramebuffer == 0) || (psxW <= 0) || (psxH <= 0) || (shown->width != s_slitMaskWidth) ||
	    (shown->height != s_slitMaskHeight))
	{
		return shown;
	}
	if (s_slitFillShader == 0)
	{
		s_slitFillShader = NativeRenderer_Shader_Compile(ctr_fill_slits_shader, false);
		if (!NativeRenderer_ProgramLinked(s_slitFillShader))
		{
			NATIVE_RENDERER_ERROR("%s\n", "filling slits unavailable on this GPU; showing them");
			g_nativeConfig.fillSlits = 0;
			return shown;
		}
		glUseProgram(s_slitFillShader);
		glUniform1i(glGetUniformLocation(s_slitFillShader, "s_mask"), 2);
		s_slitFillTexelLoc = glGetUniformLocation(s_slitFillShader, "texel");
		s_slitFillReachLoc = glGetUniformLocation(s_slitFillShader, "reach");
		s_slitFillReachBlackLoc = glGetUniformLocation(s_slitFillShader, "reachBlack");
		s_slitFillReachGroundLoc = glGetUniformLocation(s_slitFillShader, "reachGround");
	}
	if (s_slitFilledTarget.framebuffer == 0)
	{
		NativeRenderer_InitRenderTarget(&s_slitFilledTarget);
	}
	NativeRenderer_EnsureRenderTarget(&s_slitFilledTarget, shown->width, shown->height);

	// Copied as it is, alpha too: no blend. The frame's last draw is often HD text, whose smooth edges leave
	// blending on (NativeRenderer_SetBlendMode), and the picture's alpha is the PS1 mask bit, mostly 0: blended,
	// most of the copy kept the last frames' pixels (the sky, karts and rain showed old pictures).
	glDisable(GL_BLEND);
	s_previousBlendMode = BM_NONE;
	s_fontEdges = -1;
	glDisable(GL_STENCIL_TEST);
	NativeRenderer_SetScissorState(0);
	glUseProgram(s_slitFillShader);
	glUniform2f(s_slitFillTexelLoc, 1.0f / (float)shown->width, 1.0f / (float)shown->height);
	// Within edge()'s 64 steps. The black lines' and the ground's reach is rounded down, so split screen's 4 PS1
	// pixel divider stays wider than it at any scale; in split screen the ground keeps the black lines' 3.
	{
		const float groundPs1 = (sdata_static.gameTracker.numPlyrCurrGame > 1) ? 3.0f : 8.0f;
		glUniform2f(s_slitFillReachLoc, SDL_min(16.0f, SDL_ceilf(1.5f * (float)shown->width / (float)psxW)),
		            SDL_min(16.0f, SDL_ceilf(1.5f * (float)shown->height / (float)psxH)));
		glUniform2f(s_slitFillReachBlackLoc, SDL_min(32.0f, SDL_floorf(3.0f * (float)shown->width / (float)psxW)),
		            SDL_min(32.0f, SDL_floorf(3.0f * (float)shown->height / (float)psxH)));
		glUniform2f(s_slitFillReachGroundLoc, SDL_min(64.0f, SDL_floorf(groundPs1 * (float)shown->width / (float)psxW)),
		            SDL_min(64.0f, SDL_floorf(groundPs1 * (float)shown->height / (float)psxH)));
	}
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, s_slitMaskTexture);
	NativeRenderer_PostPass(s_slitFillShader, shown->texture, s_slitFilledTarget.framebuffer, 0, 0, shown->width, shown->height);
	glActiveTexture(GL_TEXTURE2);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glEnable(GL_STENCIL_TEST);
	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
	return &s_slitFilledTarget;
}

// The HUD overlay laid over the shown picture, pixel for pixel, with the same brightness.
global_variable const char *ctr_hud_composite_shader = NATIVE_POST_VERTEX
	"#ifdef FRAGMENT\n"
	"varying vec2 v_uv;\n"
	"uniform sampler2D s_texture;\n"
	"uniform float gamma;\n"
	"void main() {\n"
	"\tvec4 c = texture2D(s_texture, v_uv);\n"
	"\tvec3 straight = (c.a > 0.0) ? c.rgb / c.a : c.rgb;\n"
	"\tvec3 rgb = pow(clamp(straight, 0.0, 1.0), vec3(gamma)) * ((c.a > 0.0) ? c.a : 1.0);\n"
	"\tfragColor = vec4(rgb, c.a);\n"
	"}\n"
	"#endif\n";

internal void NativeRenderer_CompositeHudOverlay(void)
{
	if (s_hudCompositeShader == 0)
	{
		s_hudCompositeShader = NativeRenderer_Shader_Compile(ctr_hud_composite_shader, false);
		if (!NativeRenderer_ProgramLinked(s_hudCompositeShader))
		{
			NATIVE_RENDERER_ERROR("%s\n", "HUD overlay unavailable on this GPU");
			g_nativeConfig.hudOverlay = 0;
			return;
		}
		s_hudCompositeGammaLoc = glGetUniformLocation(s_hudCompositeShader, "gamma");
	}

	glDisable(GL_STENCIL_TEST);
	NativeRenderer_SetScissorState(0);
	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glUseProgram(s_hudCompositeShader);
	glUniform1f(s_hudCompositeGammaLoc, (s_postFxState > 0) ? 1.0f - 0.12f * (float)g_nativeConfig.brightness : 1.0f);
	NativeRenderer_PostPass(s_hudCompositeShader, s_hudOverlayTarget.texture, 0, s_presentViewport.x, s_presentViewport.y, s_presentViewport.w,
	                        s_presentViewport.h);
	glDisable(GL_BLEND);
	s_previousBlendMode = BM_NONE;
	s_fontEdges = -1;
	glBindTexture(GL_TEXTURE_2D, 0);
	glEnable(GL_STENCIL_TEST);
}

void NativeRenderer_PresentVRAMRect(int displayX, int displayY, int displayW, int displayH)
{
	if (displayW <= 0 || displayH <= 0)
	{
		return;
	}

	NativeRenderer_UpdateVRAM();

	NativeRenderer_SetScissorState(0);
	NativeRenderer_EnableDepth(0);
	NativeRenderer_SetBlendMode(BM_NONE);

	s_shownTarget = s_hudOverlayFrame ? &s_hudWorldTarget : &s_mainRenderTarget;
	if (s_presentMainTarget)
	{
		s_slitDumpSource = s_shownTarget;
		s_slitDumpPsxW = displayW;
		s_slitDumpPsxH = displayH;
		s_shownTarget = NativeRenderer_FillSlits(s_shownTarget, displayW, displayH);
		s_slitDumpFilled = (s_shownTarget != s_slitDumpSource);
	}
	if (!NativeRenderer_PresentPostFx(displayX, displayY, displayW, displayH))
	{
		if (s_presentMainTarget)
		{
			const struct NativeRenderTarget *shown = s_shownTarget;
			glBindFramebuffer(GL_READ_FRAMEBUFFER, shown->framebuffer);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
			glBlitFramebuffer(0, 0, shown->width, shown->height, s_presentViewport.x,
			                  s_presentViewport.y, s_presentViewport.x + s_presentViewport.w,
			                  s_presentViewport.y + s_presentViewport.h, GL_COLOR_BUFFER_BIT,
			                  g_nativeConfig.upscale == NATIVE_UPSCALE_SHARP ? GL_NEAREST : GL_LINEAR);
		}
		else
		{
			NativeRenderer_SetViewPort(s_presentViewport.x, s_presentViewport.y, s_presentViewport.w, s_presentViewport.h);
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			NativeRenderer_DrawVRAMRegion(displayX, displayY, displayW, displayH);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		s_boundScaleX = 1.0f;
		s_boundScaleY = 1.0f;
	}
	if (s_presentMainTarget && s_hudOverlayFrame)
	{
		NativeRenderer_CompositeHudOverlay();
	}
	glBindVertexArray(0);

	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
}

// The frame as drawn at the internal resolution, through the same graphics effects. With scale 1 the game
// presents from VRAM as the PlayStation does; above 1 the VRAM copy (kept for screen-copy effects) is PS1-sized,
// so the main target is shown instead.
void NativeRenderer_PresentMainTarget(void)
{
	s_presentMainTarget = 1;
	NativeRenderer_PresentVRAMRect(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
	s_presentMainTarget = 0;
}

void NativeRenderer_PresentVRAMDisplay(void)
{
	// NOTE(aalhendi): ctr-native local divergence. Retail presents this boot
	// splash path by displaying VRAM directly after DR_MOVE packets; the native
	// OpenGL backend otherwise swaps the current framebuffer and never shows
	// those VRAM-only copies.
	NativeRenderer_PresentVRAMRect(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
}

#if defined(CTR_INTERNAL)
int NativeRenderer_ReadPresented(u8 **rgba, int *w, int *h)
{
	const int vw = s_presentViewport.w, vh = s_presentViewport.h;
	u8 *pixels;
	u8 *flipped;

	if ((vw <= 0) || (vh <= 0))
	{
		return 0;
	}
	pixels = (u8 *)malloc((size_t)vw * (size_t)vh * 4);
	flipped = (u8 *)malloc((size_t)vw * (size_t)vh * 4);
	if ((pixels == NULL) || (flipped == NULL))
	{
		free(pixels);
		free(flipped);
		return 0;
	}
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(s_presentViewport.x, s_presentViewport.y, vw, vh, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	// GL's rows run bottom up
	for (int y = 0; y < vh; y++)
	{
		memcpy(&flipped[(size_t)y * (size_t)vw * 4], &pixels[(size_t)(vh - 1 - y) * (size_t)vw * 4], (size_t)vw * 4);
	}
	for (size_t i = 0; i < (size_t)vw * (size_t)vh; i++)
	{
		flipped[i * 4 + 3] = 255;
	}
	free(pixels);
	*rgba = flipped;
	*w = vw;
	*h = vh;
	return 1;
}
#endif

#if defined(CTR_INTERNAL)
// One render target's colour attachment `attachment` (0 the picture, 1 the slit mask), top row first, RGBA.
internal u8 *NativeRenderer_ReadTarget(const struct NativeRenderTarget *target, int attachment)
{
	const size_t row = (size_t)target->width * 4;
	u8 *pixels = (u8 *)malloc(row * (size_t)target->height);
	u8 *flipped = (u8 *)malloc(row * (size_t)target->height);

	if ((pixels == NULL) || (flipped == NULL))
	{
		free(pixels);
		free(flipped);
		return NULL;
	}
	glBindFramebuffer(GL_READ_FRAMEBUFFER, target->framebuffer);
	glReadBuffer(GL_COLOR_ATTACHMENT0 + attachment);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, target->width, target->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	for (int y = 0; y < target->height; y++)
	{
		memcpy(&flipped[(size_t)y * row], &pixels[(size_t)(target->height - 1 - y) * row], row);
	}
	free(pixels);
	return flipped;
}

// The frame dump's slit pictures (tools/debug/crack_check.py), when slits were filled this frame: <base>-mask.png (each
// pixel's mark, NativeGpu_MarkSlits, in red, green and blue alike), <base>-scene.png (the picture before filling)
// and <base>-filled.png (after), all at the main target's size, and <base>.json (sizes, the PS1 display size,
// counts). 1 when written.
int NativeRenderer_DumpSlits(const char *base, const char *counts)
{
	char path[NATIVE_PERF_PATH_MAX + 64];
	const struct NativeRenderTarget *source = s_slitDumpSource;
	u8 *mask, *scene, *filled = NULL;
	int w, h, ok = 1;
	FILE *json;

	if ((source == NULL) || (s_slitMaskFramebuffer == 0) || (source->width != s_slitMaskWidth) || (source->height != s_slitMaskHeight))
	{
		return 0;
	}
	w = s_slitMaskWidth;
	h = s_slitMaskHeight;
	mask = NativeRenderer_ReadTarget(&s_mainRenderTarget, 1);
	scene = NativeRenderer_ReadTarget(source, 0);
	if (s_slitDumpFilled)
	{
		filled = NativeRenderer_ReadTarget(&s_slitFilledTarget, 0);
	}
	if ((mask == NULL) || (scene == NULL) || (s_slitDumpFilled && (filled == NULL)))
	{
		ok = 0;
	}
	if (ok)
	{
		for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
		{
			mask[i * 4 + 1] = mask[i * 4 + 2] = mask[i * 4];
			mask[i * 4 + 3] = 255;
			scene[i * 4 + 3] = 255;
			if (filled != NULL)
			{
				filled[i * 4 + 3] = 255;
			}
		}
		snprintf(path, sizeof(path), "%s-mask.png", base);
		ok &= NativeFont_WritePng(path, mask, w, h);
		snprintf(path, sizeof(path), "%s-scene.png", base);
		ok &= NativeFont_WritePng(path, scene, w, h);
		if (filled != NULL)
		{
			snprintf(path, sizeof(path), "%s-filled.png", base);
			ok &= NativeFont_WritePng(path, filled, w, h);
		}
	}
	free(mask);
	free(scene);
	free(filled);
	snprintf(path, sizeof(path), "%s.json", base);
	json = ok ? fopen(path, "w") : NULL;
	if (json == NULL)
	{
		return 0;
	}
	fprintf(json, "{\"width\": %d, \"height\": %d, \"psx_width\": %d, \"psx_height\": %d, \"filled\": %d, \"render_scale\": %d, "
	              "\"level\": %d%s}\n",
	        w, h, s_slitDumpPsxW, s_slitDumpPsxH, s_slitDumpFilled, g_nativeConfig.renderScale, (int)sdata_static.gameTracker.levelID,
	        (counts != NULL) ? counts : "");
	fclose(json);
	return 1;
}
#endif

void NativeRenderer_SwapWindow(void)
{
	NativeFrameDump_EndFrame();
	s_slitDumpSource = NULL;
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_SWAP_WINDOW);
	SDL_GL_SwapWindow(g_window);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_SWAP_WINDOW);
}

internal void NativeRenderer_EnableDepth(int enable)
{
	if (s_previousDepthMode == enable)
	{
		return;
	}

	s_previousDepthMode = enable;

	glDisable(GL_DEPTH_TEST);
}

void NativeRenderer_SetStencilMode(int drawPrim)
{
	if (s_previousStencilMode == drawPrim)
	{
		return;
	}

	s_previousStencilMode = drawPrim;

	if (drawPrim)
	{
		glStencilFunc(GL_ALWAYS, 1, 0x10);
		glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
	}
	else
	{
		glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
		glStencilOp(GL_REPLACE, GL_KEEP, GL_KEEP);
	}
}

void NativeRenderer_SetBlendMode(BlendMode blendMode)
{
	// HD text drawn opaque: its letters' smooth edges blended by how much of each pixel they cover; the alpha (the
	// PS1's mask bit) kept. ponytail: a letter drawn with the mask bit set keeps the pixel's old bit, as no game text sets it.
	const int fontEdges = s_fontBound && (blendMode == BM_NONE);
	if ((s_previousBlendMode == blendMode) && (s_fontEdges == fontEdges))
	{
		return;
	}
	if (s_fontBound && (s_fontSdfLoc >= 0))
	{
		glUniform1i(s_fontSdfLoc, fontEdges ? 2 : 1);
	}
	if (fontEdges)
	{
		NativeRenderer_EnableDepth(1); // as any opaque draw
		s_previousBlendMode = BM_NONE;
		glEnable(GL_BLEND);
		glDisablei(GL_BLEND, 1); // the slit mask takes the last mark, never a blend of two
		glBlendEquation(GL_FUNC_ADD);
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
		s_fontEdges = 1;
		return;
	}
	if ((s_fontEdges != 0) && (s_previousBlendMode == BM_NONE))
	{
		glDisable(GL_BLEND);
	}
	s_fontEdges = 0;
	if (s_previousBlendMode == blendMode)
	{
		return;
	}

	if (blendMode != BM_NONE)
	{
		if (s_previousBlendMode == BM_NONE)
		{
			glBlendColor(0.25f, 0.25f, 0.25f, 0.5f);
			glEnable(GL_BLEND);
			glDisablei(GL_BLEND, 1); // the slit mask takes the last mark, never a blend of two
		}

		NativeRenderer_EnableDepth(0);
	}

	switch (blendMode)
	{
	case BM_NONE:
		if (s_previousBlendMode != BM_NONE)
		{
			glBlendColor(1.f, 1.f, 1.f, 1.f);
			glDisable(GL_BLEND);
		}

		NativeRenderer_EnableDepth(1);
		break;
	case BM_AVERAGE:
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		// NOTE(aalhendi): keep RGB blend weight constant so alpha can carry the PS1 mask bit.
		glBlendFuncSeparate(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA, GL_ONE, GL_ZERO);
		break;
	case BM_ADD:
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ZERO);
		break;
	case BM_SUBTRACT:
		glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ZERO);
		break;
	case BM_ADD_QUATER_SOURCE:
		glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
		glBlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE, GL_ONE, GL_ZERO);
		break;
	}

	s_previousBlendMode = blendMode;
}

internal void NativeRenderer_SetViewPort(int x, int y, int width, int height)
{
	glViewport(x, y, width, height);
}

internal void NativeRenderer_SetWireframe(int enable)
{
	glPolygonMode(GL_FRONT_AND_BACK, enable ? GL_LINE : GL_FILL);
}

void NativeRenderer_UpdateVertexBuffer(const GrVertex *vertices, int num_vertices)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_RENDERER_VERTEX_UPLOAD);
	if ((u32)num_vertices >= MAX_VERTEX_BUFFER_SIZE)
	{
		NATIVE_RENDERER_ERROR("%s\n", "MAX_VERTEX_BUFFER_SIZE reached, expect rendering errors");
		num_vertices = MAX_VERTEX_BUFFER_SIZE;
	}

	const int bufferIndex = s_curVertexBuffer;
	s_curVertexBuffer = (s_curVertexBuffer + 1) & 1;
	s_boundVertexBuffer = bufferIndex;
	glBindVertexArray(s_glVertexArray[bufferIndex]);
	glBindBuffer(GL_ARRAY_BUFFER, s_glVertexBuffer[bufferIndex]);
	glBufferSubData(GL_ARRAY_BUFFER, 0, num_vertices * sizeof(GrVertex), vertices);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_RENDERER_VERTEX_UPLOAD);
}

void NativeRenderer_DrawTriangles(int start_vertex, int triangles)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_RENDERER_DRAW_TRIANGLES);
	glDrawArrays(GL_TRIANGLES, start_vertex, triangles * 3);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_RENDERER_DRAW_TRIANGLES);
}

void NativeRenderer_PushDebugLabel(const char *label)
{
	if (!GLAD_GL_KHR_debug)
	{
		return;
	}
	glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0x8000, strlen(label), label);
}

void NativeRenderer_PopDebugLabel(void)
{
	if (!GLAD_GL_KHR_debug)
	{
		return;
	}
	glPopDebugGroup();
}
