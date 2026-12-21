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
#include "platform/native_renderer.h"
#include "platform/native_render_scale.h"
#include "platform/native_screen_filter.h"
#include "platform/native_config.h"
#include "platform/native_window_geometry.h"
#include "platform/native_vsync.h"
#include "platform/native_dualshock_overlay.h"
#include <namespace_Gamepad.h>

extern b32 NativeGhostInput_GetReplayOverlayState(u32 *buttonsHeld, u8 *stickLX, u8 *stickLY, u8 *stickRX, u8 *stickRY);
internal void NativeRenderer_DestroyGhostReplayOverlay(void);

#include <assert.h>
#include <string.h>
#include "../ap/ap_sanity_colour.h"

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

#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP 0x864F // core since OpenGL 3.2
#endif

// The level depth test's margin, as a share of the view distance (see
// NativeDepthMode). 2% keeps the Turbo Track pads whole; 0% hid 1.5% of a
// demo frame's pixels. The N. Sanity Beach dock is fixed at 0, 2% and 5% alike.
#define NATIVE_DEPTH_TOLERANCE 0.02f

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
global_variable GLuint s_overlayProgram, s_overlayTexture;
global_variable int s_overlayWidth, s_overlayHeight;
global_variable u32 s_overlayRevision;
#ifdef CTR_AP
global_variable unsigned s_drawSplits, s_uniformWrites;
#define COUNT_PSX_UNIFORM() (++s_uniformWrites)
#else
#define COUNT_PSX_UNIFORM() ((void)0)
#endif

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
	GLuint depthStencilBuffer;
	s32 width;
	s32 height;
};

global_variable struct NativeRenderTarget s_mainRenderTarget;
global_variable struct NativeRenderTarget s_offscreenRenderTarget;
// Screen filters (include/platform/native_screen_filter.h). The filter pass
// samples colours, so a frame presented from VRAM is first decoded into
// s_screenFilterSource. s_presentCapture stands in for the window when a dev
// run captures the presented image (NativeRenderer_EnablePresentCapture).
global_variable struct NativeRenderTarget s_screenFilterSource;
global_variable struct NativeRenderTarget s_screenFilterResult; // FXAA's source-sized output
global_variable struct NativeRenderTarget s_presentCapture;
global_variable int s_presentCaptureEnabled;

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

int g_windowWidth = 0;
int g_windowHeight = 0;

global_variable int s_presentAspectW = 4;
global_variable int s_presentAspectH = 3;
global_variable SDL_Rect s_presentViewport = {0, 0, 0, 0};

int g_dbg_wireframeMode = 0;

int g_cfg_bilinearFiltering = 0;

// NOTE(aalhendi): Pack native RGBA render targets into the persistent RG8 VRAM
// texture on the GPU instead of a GPU-to-CPU-to-GPU round trip.
global_variable GLuint s_packShader = 0;
global_variable GLint s_packFlipYLoc = -1;
global_variable GLuint s_presentVramShader = 0;
global_variable ShaderID s_streamingPresentShader;
global_variable GLint s_presentVramSourceRectLoc = -1;
global_variable GLuint s_vramQuadVAO = 0;
global_variable GLuint s_vramQuadVBO = 0;

internal int NativeRenderer_InitialiseGLContext(char *windowName, int fullscreen);
internal int NativeRenderer_InitialiseGLExt(void);
internal void NativeRenderer_DestroyTexture(TextureID texture);
internal void NativeRenderer_SetScissorState(int enable);
internal void NativeRenderer_SetViewPort(int x, int y, int width, int height);
internal void NativeRenderer_SetPresentationAspect(int width, int height);
internal void NativeRenderer_UpdatePresentationViewport(void);
internal void NativeRenderer_ClearPresentationBars(void);
internal void NativeRenderer_SetWireframe(int enable);
internal void NativeRenderer_InitRenderTarget(struct NativeRenderTarget *target);
internal void NativeRenderer_DestroyRenderTarget(struct NativeRenderTarget *target);
internal void NativeRenderer_EnsureRenderTarget(struct NativeRenderTarget *target, int width, int height);
internal void NativeRenderer_BindMainRenderTarget(void);
internal void NativeRenderer_PrepareMainRenderTarget(void);
internal void NativeRenderer_MainTargetLogicalDims(int *width, int *height);
internal int NativeRenderer_ActiveScaleMode(void);
internal void NativeRenderer_DrawVRAMRegion(int x, int y, int width, int height);
internal void NativeRenderer_DestroyScreenFilters(void);
internal void NativeRenderer_LoadRenderTargetFromVRAM(struct NativeRenderTarget *target, int x, int y, int sourceWidth, int sourceHeight);
#if defined(CTR_INTERNAL)
internal void NativeRenderer_ResolveGpuMeasurements(b32 waitForResults);
#endif

global_variable GLuint s_glVertexArray[2];
global_variable GLuint s_glVertexBuffer[2];
global_variable int s_curVertexBuffer = 0;
global_variable int s_boundVertexBuffer = -1;

global_variable GLuint s_glVramFramebuffer;

// Set once the GL context and glad extension loader have both succeeded, so the
// GL entry points the shutdown path calls are valid. Guards teardown after a
// failed init, where those entry points are still null and calling them crashes.
global_variable int s_glInitialised = 0;

#ifndef _WIN32
#include "icon/native_icon_pixels.h"

// Windows takes the exe's icon resource (platform/icon/ctr.rc); elsewhere the
// window has to be given it.
static void NativeRenderer_SetWindowIcon(SDL_Window *window)
{
	SDL_Surface *surface = SDL_CreateSurface(NATIVE_ICON_SIZE, NATIVE_ICON_SIZE, SDL_PIXELFORMAT_RGBA32);

	if (surface == NULL)
		return;

	for (int y = 0; y < NATIVE_ICON_SIZE; y++)
	{
		unsigned char *row = (unsigned char *)surface->pixels + y * surface->pitch;
		for (int x = 0; x < NATIVE_ICON_SIZE; x++)
			memcpy(row + x * 4, kNativeIconPalette[kNativeIconPixels[y * NATIVE_ICON_SIZE + x]], 4);
	}

	SDL_SetWindowIcon(window, surface);
	SDL_DestroySurface(surface);
}
#endif


// Snapshot the currently connected displays' desktop bounds, for the saved-
// position validity check in NativeWindowGeometry_PlanStartupPure. Returns the
// number of rects written (0 on query failure -- the planner then treats every
// saved position as "no live display", the same as a disconnected monitor).
static int NativeRenderer_QueryDisplayRects(NativeWindowRect *out, int cap)
{
	int sdlCount = 0;
	SDL_DisplayID *ids = SDL_GetDisplays(&sdlCount);
	int n = 0;

	if (ids == NULL)
	{
		return 0;
	}

	for (int i = 0; i < sdlCount && n < cap; i++)
	{
		SDL_Rect bounds;
		if (SDL_GetDisplayBounds(ids[i], &bounds))
		{
			out[n].x = bounds.x;
			out[n].y = bounds.y;
			out[n].w = bounds.w;
			out[n].h = bounds.h;
			n++;
		}
	}

	SDL_free(ids);
	return n;
}

internal int NativeRenderer_InitialiseGLContext(char *windowName, int fullscreen)
{
	SDL_WindowFlags windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;

	if (fullscreen)
	{
		windowFlags |= SDL_WINDOW_FULLSCREEN;
	}
	if (NativeDev_Hidden())
	{
		windowFlags = (windowFlags & ~SDL_WINDOW_FULLSCREEN) | SDL_WINDOW_HIDDEN;
	}

	// Apply remembered window geometry (issue: remember position/size between
	// sessions -- streaming setups want the same window every launch). With
	// nothing saved (a fresh config.ini, or one from before this feature) the
	// plan keeps g_windowWidth/g_windowHeight untouched and usePosition is 0,
	// so behaviour is byte-for-byte what it was: SDL picks the window's default
	// placement. A saved position whose display has since been disconnected
	// (or a host, like gamescope, that never reports one) falls back the same
	// way, keeping a valid saved size.
	NativeWindowRect displays[16];
	int displayCount = NativeRenderer_QueryDisplayRects(displays, (int)(sizeof(displays) / sizeof(displays[0])));
	NativeWindowGeometryPlan plan = NativeWindowGeometry_PlanStartupPure(
		g_config.windowX, g_config.windowY, g_config.windowWidth, g_config.windowHeight,
		g_windowWidth, g_windowHeight, displays, displayCount);

	g_windowWidth = plan.w;
	g_windowHeight = plan.h;

	g_window = SDL_CreateWindow(windowName, g_windowWidth, g_windowHeight, windowFlags);

	if (g_window == NULL)
	{
		NATIVE_RENDERER_ERROR("%s\n", "Failed to initialise SDL window!");
		return 0;
	}

#ifndef _WIN32
	NativeRenderer_SetWindowIcon(g_window);
#endif

	if (plan.usePosition)
	{
		// Best effort: some window managers (gamescope on the Steam Deck, some
		// tiling setups) ignore this silently. SDL_SetWindowPosition returning
		// false there is expected, not an error worth logging every launch.
		SDL_SetWindowPosition(g_window, plan.x, plan.y);
	}

	if (g_config.windowMaximized && !fullscreen)
	{
		SDL_MaximizeWindow(g_window);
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
#ifdef __APPLE__
		// macOS creates a 3.2+ core context only when it is forward-compatible.
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif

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

// Update the remembered window geometry (g_config.windowX/Y/Width/Height/
// Maximized) from the window's live SDL state, following
// NativeWindowGeometry_CaptureDecisionPure: a plain windowed rect is stored
// and the maximized flag cleared; a maximized window leaves the stored rect
// alone (it is still the windowed rect underneath) and only updates the
// maximized flag; fullscreen or minimized touches neither, so a fullscreen or
// minimized clean exit never overwrites the last good windowed geometry.
// Called at every point that already calls NativeConfig_Save for a windowed-
// related reason (Platform_HandleFullscreenToggle, the options menu, the
// connection fields) and right before a clean exit, so a plain resize or move
// -- with the menu never reopened afterwards -- still gets captured on quit.
void NativeRenderer_CaptureWindowGeometry(void)
{
	SDL_WindowFlags flags;
	int isFullscreen, isMaximized, isMinimized;
	int decision;

	if (g_window == NULL)
	{
		return;
	}

	flags = SDL_GetWindowFlags(g_window);
	isFullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
	isMaximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
	isMinimized = (flags & SDL_WINDOW_MINIMIZED) != 0;

	decision = NativeWindowGeometry_CaptureDecisionPure(isFullscreen, isMaximized, isMinimized);

	if (decision == NATIVE_WINDOW_GEOMETRY_CAPTURE_MAXIMIZED_ONLY)
	{
		g_config.windowMaximized = true;
		return;
	}

	if (decision != NATIVE_WINDOW_GEOMETRY_CAPTURE_RECT)
	{
		return; // fullscreen or minimized: leave the remembered geometry alone
	}

	int x, y, w, h;
	SDL_GetWindowPosition(g_window, &x, &y);
	SDL_GetWindowSize(g_window, &w, &h);

	// A host that ignores geometry queries (gamescope, some tiling window
	// managers) can report a bogus size here; guard with the same bounds the
	// startup planner applies rather than persisting garbage.
	if (NativeWindowGeometry_SizeValidPure(w, h))
	{
		g_config.windowX = x;
		g_config.windowY = y;
		g_config.windowWidth = w;
		g_config.windowHeight = h;
	}
	g_config.windowMaximized = false;
}

// GL adapter strings, cached at init so the AP frame watchdog can name the GPU
// and driver in ctr-ap.log without touching GL itself.
global_variable char s_adapterRenderer[160];
global_variable char s_adapterVendor[96];
global_variable char s_adapterVersion[160];

internal void NativeRenderer_CacheAdapterString(char *dst, size_t cap, const char *src)
{
	snprintf(dst, cap, "%s", src != NULL ? src : "?");
}

void NativeRenderer_GetAdapterInfo(const char **renderer, const char **vendor, const char **version)
{
	if (renderer != NULL)
		*renderer = s_adapterRenderer[0] ? s_adapterRenderer : "?";
	if (vendor != NULL)
		*vendor = s_adapterVendor[0] ? s_adapterVendor : "?";
	if (version != NULL)
		*version = s_adapterVersion[0] ? s_adapterVersion : "?";
}

internal int NativeRenderer_InitialiseGLExt(void)
{
	GLenum err = gladLoadGL();

	if (err == 0)
	{
		return 0;
	}

	const char *rend = (const char *)glGetString(GL_RENDERER);
	const char *vendor = (const char *)glGetString(GL_VENDOR);
	NATIVE_RENDERER_LOG("*Video adapter: %s by %s\n", rend, vendor);

	const char *versionStr = (const char *)glGetString(GL_VERSION);
	NATIVE_RENDERER_LOG("*OpenGL version: %s\n", versionStr);

	NativeRenderer_CacheAdapterString(s_adapterRenderer, sizeof s_adapterRenderer, rend);
	NativeRenderer_CacheAdapterString(s_adapterVendor, sizeof s_adapterVendor, vendor);
	NativeRenderer_CacheAdapterString(s_adapterVersion, sizeof s_adapterVersion, versionStr);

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

	s_glInitialised = 1;
	return 1;
}

void NativeRenderer_Shutdown(void)
{
	if (!s_glInitialised)
	{
		return;
	}
	s_glInitialised = 0;

	glDeleteVertexArrays(2, s_glVertexArray);
	glDeleteBuffers(2, s_glVertexBuffer);

	NativeRenderer_DestroyRenderTarget(&s_mainRenderTarget);
	NativeRenderer_DestroyRenderTarget(&s_offscreenRenderTarget);
	NativeRenderer_DestroyRenderTarget(&s_screenFilterSource);
	NativeRenderer_DestroyRenderTarget(&s_screenFilterResult);
	NativeRenderer_DestroyRenderTarget(&s_presentCapture);
	NativeRenderer_DestroyScreenFilters();
	glDeleteFramebuffers(1, &s_glVramFramebuffer);

	NativeRenderer_DestroyTexture(s_vram.texture);

	NativeRenderer_DestroyTexture(s_whiteTexture);
	NativeRenderer_DestroyTexture(s_rgLutTexture);
	NativeRenderer_DestroyGhostReplayOverlay();
	glDeleteProgram(s_packShader);
	glDeleteProgram(s_presentVramShader);
	glDeleteProgram(s_streamingPresentShader);
	s_streamingPresentShader = 0;
	if (s_overlayProgram) glDeleteProgram(s_overlayProgram);
	if (s_overlayTexture) glDeleteTextures(1, &s_overlayTexture);
	s_overlayProgram = s_overlayTexture = 0;
	s_overlayWidth = s_overlayHeight = 0;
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

// Apply immediately on a setting change, reset or focus return. Periodically
// reassert the resolved interval in case a driver or overlay overrides it.
static int s_vsyncResolvedOption = -1;
static int s_vsyncResolvedInterval = 0;
static bool s_vsyncNeedsResolve = true;
static unsigned s_vsyncRefresh;

void NativeRenderer_InvalidateSwapInterval(void)
{
	s_vsyncNeedsResolve = true;
}

void NativeRenderer_UpdateSwapIntervalState(int vsyncOption)
{
	if (s_vsyncNeedsResolve || vsyncOption != s_vsyncResolvedOption)
	{
		int interval = NativeVsync_RequestedIntervalPure(vsyncOption);
		bool applied = SDL_GL_SetSwapInterval(interval);
		if (!applied && interval == -1)
		{
			interval = NativeVsync_FallbackIntervalPure(interval);
			applied = SDL_GL_SetSwapInterval(interval);
		}

		s_vsyncResolvedOption = vsyncOption;
		s_vsyncResolvedInterval = interval;
		s_vsyncNeedsResolve = false;
		s_vsyncRefresh = applied ? 30 : 1;
		return;
	}

	if (--s_vsyncRefresh == 0)
		s_vsyncRefresh = SDL_GL_SetSwapInterval(s_vsyncResolvedInterval) ? 30 : 1;
}

void NativeRenderer_BeginScene(void)
{
#if defined(CTR_INTERNAL)
	NativeRenderer_ResolveGpuMeasurements(false);
	const u32 gpuFrameIndex = s_gpuTimerFrameIndex++;
#ifdef CTR_AP
	AP_PerfGpuIndex(gpuFrameIndex);
#endif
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
	NativeRenderer_PrepareMainRenderTarget();

	NativeRenderer_UpdateVRAM();
	if (!activeDrawEnv.isbg)
	{
		// The VRAM seed samples the PSX-sized display rect regardless of the
		// (possibly scaled) main target raster; see native_render_scale.h.
		int logicalW;
		int logicalH;
		NativeRenderer_MainTargetLogicalDims(&logicalW, &logicalH);
		NativeRenderer_LoadRenderTargetFromVRAM(&s_mainRenderTarget, activeDispEnv.disp.x, activeDispEnv.disp.y,
		                                        logicalW, logicalH);
	}
	else
	{
		NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
		glClear(GL_STENCIL_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}
	NativeRenderer_SetViewPort(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height);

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
#ifdef CTR_AP
	AP_PerfDrawStats(s_drawSplits, s_uniformWrites);
	s_drawSplits = s_uniformWrites = 0;
#endif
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

internal void NativeRenderer_UpdatePresentationViewport(void)
{
	int effAspectW = s_presentAspectW;
	int effAspectH = s_presentAspectH;

	// Read the live window size rather than trusting the last resize event. The
	// boot splash (SCEA, copyright) presents before the event loop ever runs, so
	// a window that starts maximized still had its restored size here and the
	// splash was drawn small in the bottom-left corner.
	if (g_window != NULL)
	{
		int liveW = 0;
		int liveH = 0;
		if (SDL_GetWindowSize(g_window, &liveW, &liveH) && (liveW > 0) && (liveH > 0))
		{
			g_windowWidth = liveW;
			g_windowHeight = liveH;
		}
	}

	// Aspect-ratio override (ported from thecodingbob/ctr-native, branch
	// widescreen-option): for a non-4:3 selection the presentation viewport is
	// letterboxed to that ratio instead of the window's own aspect. 4:3 keeps
	// the window-derived defaults, so vanilla behaviour is unchanged.
	if (Widescreen_GetAspectRatio(&effAspectW, &effAspectH) == 0)
	{
		effAspectW = s_presentAspectW;
		effAspectH = s_presentAspectH;
	}

	if ((g_windowWidth <= 0) || (g_windowHeight <= 0) || (effAspectW <= 0) || (effAspectH <= 0))
	{
		s_presentViewport.x = 0;
		s_presentViewport.y = 0;
		s_presentViewport.w = g_windowWidth;
		s_presentViewport.h = g_windowHeight;
		return;
	}

	Widescreen_LetterboxViewport(g_windowWidth, g_windowHeight, effAspectW, effAspectH,
	                             &s_presentViewport.w, &s_presentViewport.h);

	s_presentViewport.x = (g_windowWidth - s_presentViewport.w) / 2;
	s_presentViewport.y = (g_windowHeight - s_presentViewport.h) / 2;
}

internal void NativeRenderer_InitRenderTarget(struct NativeRenderTarget *target)
{
	target->texture = (TextureID)-1;
	glGenTextures(1, &target->texture);
	glBindTexture(GL_TEXTURE_2D, target->texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	// A frame never tiles: a linear read at its edge (the screen filters)
	// must not blend in the opposite edge.
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glBindTexture(GL_TEXTURE_2D, 0);

	glGenRenderbuffers(1, &target->depthStencilBuffer);
	glBindRenderbuffer(GL_RENDERBUFFER, target->depthStencilBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 1, 1);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	glGenFramebuffers(1, &target->framebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, target->depthStencilBuffer);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
	{
		NATIVE_RENDERER_ERROR("%s\n", "failed to create RGBA/depth-stencil render target");
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

internal void NativeRenderer_DestroyRenderTarget(struct NativeRenderTarget *target)
{
	glDeleteFramebuffers(1, &target->framebuffer);
	glDeleteRenderbuffers(1, &target->depthStencilBuffer);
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

	glBindRenderbuffer(GL_RENDERBUFFER, target->depthStencilBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);

	target->width = width;
	target->height = height;
	s_lastBoundTexture = (TextureID)-1;
}

internal void NativeRenderer_MainTargetLogicalDims(int *width, int *height)
{
	*width = activeDispEnv.disp.w;
	*height = activeDispEnv.disp.h;
	if ((*width <= 0) || (*height <= 0))
	{
		*width = activeDrawEnv.clip.w;
		*height = activeDrawEnv.clip.h;
	}
}

// The player's render-scale mode, snapped onto the supported ladder. Reading
// g_config directly keeps menu edits live: the next PrepareMainRenderTarget
// resizes the target and the next EndScene picks the matching present path.
internal int NativeRenderer_ActiveScaleMode(void)
{
	return NativeRenderScale_ClampMode(g_config.renderScale);
}

int NativeRenderer_UsesDirectPresent(void)
{
	return NativeRenderScale_ModeUsesDirectPresent(NativeRenderer_ActiveScaleMode());
}

// Size (or resize) the main target for the current frame, then bind it. Sizing
// happens ONLY here, once per frame at BeginScene: EnsureRenderTarget respecifies
// the texture with undefined contents, so a mid-frame resize would hand the
// direct present a wiped frame. Mid-frame callers use the bind-only function
// below. (Independent-review finding on the proof commit; also what makes a
// menu edit or window resize apply cleanly on the next frame boundary.)
internal void NativeRenderer_PrepareMainRenderTarget(void)
{
	int width;
	int height;
	const int mode = NativeRenderer_ActiveScaleMode();
	NativeRenderer_MainTargetLogicalDims(&width, &height);

	NativeRenderer_EnsureRenderTarget(&s_mainRenderTarget,
	                                  NativeRenderScale_TargetDimForMode(width, mode, s_presentViewport.w),
	                                  NativeRenderScale_TargetDimForMode(height, mode, s_presentViewport.h));
	glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
}

internal void NativeRenderer_BindMainRenderTarget(void)
{
	glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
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

internal void NativeRenderer_LoadRenderTargetFromVRAM(struct NativeRenderTarget *target, int x, int y, int sourceWidth, int sourceHeight)
{
	const ShaderID previousShader = s_previousShader;
	const TextureID previousTexture = s_lastBoundTexture;
	const BlendMode previousBlendMode = s_previousBlendMode;
	const int previousScissorState = s_previousScissorState;

	NativeRenderer_UpdateVRAM();
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glViewport(0, 0, target->width, target->height);
	// Source and destination dimensions are deliberately distinct: the VRAM
	// source rect is PSX-sized while the destination viewport is the target's
	// raster, which may be scaled for the main target. Clamp like
	// EnsureRenderTarget does so a degenerate display env keeps the shipped
	// 1x1 seed instead of a zero-sized source rect.
	if (sourceWidth < 1)
	{
		sourceWidth = 1;
	}
	if (sourceHeight < 1)
	{
		sourceHeight = 1;
	}
	NativeRenderer_DrawVRAMRegion(x, y, sourceWidth, sourceHeight);
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
	glClear(GL_STENCIL_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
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

internal void NativeRenderer_ResetPSXUniforms(void);
void NativeRenderer_ResetDevice(void)
{
	NativeRenderer_ResetPSXUniforms();
	// OpenGL presentation uses drawable pixels. The saved windowed rectangle
	// is in SDL window coordinates and can still be the normal size when
	// startup restores a maximized window.
	int width, height;
	if (SDL_GetWindowSizeInPixels(g_window, &width, &height) && width > 0 && height > 0)
	{
		g_windowWidth = width;
		g_windowHeight = height;
	}
	NativeRenderer_UpdatePresentationViewport();
	// A fullscreen toggle or resize can recreate the swap chain on some drivers.
	// Resolve g_config.vsync again on the next Platform_BeginScene instead of
	// trusting the cached Adaptive decision.
	s_vsyncNeedsResolve = true;
}

typedef struct { int value, valid; } NativeUniformInt;
typedef struct
{
	NativeUniformInt bilinear, dither, semiPass, mask, stp;
	int textureW, textureH, projectionW, projectionH;
	int textureValid, projectionValid;
} NativeUniformCache;

typedef struct
{
	NativeUniformCache cache;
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
	GLint disableDitherLoc;
	GLint depthPullLoc;
} GTEShader;

internal int NativeRenderer_Shader_CheckShaderStatus(GLuint shader);
internal int NativeRenderer_Shader_CheckProgramStatus(GLuint program);
internal ShaderID NativeRenderer_Shader_Compile(const char *source, bool isPsxShader);
internal void NativeRenderer_GenerateCommonTextures(void);
TextureID NativeRenderer_CreateRGBATexture(int width, int height, u8 *data);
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

// Uniform storage belongs to a linked program. Binding another program (pack,
// overlay or another texture format) leaves the first program's values intact.
global_variable GTEShader *s_activePSXShader;

internal void NativeRenderer_ResetPSXUniforms(void)
{
	s_gteShader4.cache = s_gteShader8.cache = s_gteShader16.cache =
	    s_gteShader32Rgba.cache = (NativeUniformCache){0};
	s_previousShader = (ShaderID)-1;
}

internal void NativeRenderer_SetInt(GLint location, NativeUniformInt *cached, int value)
{
	if (location >= 0 && (!cached->valid || cached->value != value))
	{
		glUniform1i(location, value);
		COUNT_PSX_UNIFORM();
		cached->value = value;
		cached->valid = 1;
	}
}

// Each sampler floors the texel coordinate once and derives both the VRAM word
// (fetched at its centre) and the index inside it from that one value. Deriving
// them separately let a coordinate just below a word boundary read the right
// word with the wrong index, which drew single-texel columns of the wrong colour
// through non-integer-scaled sprites (the widescreen name-entry font).
#define GPU_SAMPLE_TEXTURE_4BIT_FUNC                                             \
	"	// returns 16 bit colour\n"                                                \
	"	vec2 samplePSX(vec2 tc) {\n"                                               \
	"		vec2 t = floor(tc);\n"                                                    \
	"		float word = floor(t.x / 4.0);\n"                                         \
	"		vec2 uv = (vec2(word, t.y) + 0.5 + v_page_clut.xy) * c_VRAMTexel;\n"      \
	"		vec2 comp = VRAM(uv);\n"                                                  \
	"		int index = int(t.x - word * 4.0);\n"                                     \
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
	"		vec2 t = floor(tc);\n"                                             \
	"		float word = floor(t.x / 2.0);\n"                                  \
	"		vec2 uv = (vec2(word, t.y) + 0.5 + v_page_clut.xy) * c_VRAMTexel;\n" \
	"		vec2 comp = VRAM(uv);\n"                                           \
	"		vec2 clut_pos = v_page_clut.zw;\n"                                 \
	"		int index = int(t.x - word * 2.0);\n"                              \
	"		clut_pos.x += _idx2(comp, index) * 255.0 * c_VRAMTexel.x;\n"       \
	"		return VRAM(clut_pos);\n"                                          \
	"	}\n"

#define GPU_SAMPLE_TEXTURE_16BIT_FUNC                    \
	"	vec2 samplePSX(vec2 tc) {\n"                       \
	"		vec2 uv = (floor(tc) + 0.5 + v_page_clut.xy) * c_VRAMTexel;\n" \
	"		return VRAM(uv);\n"                               \
	"	}\n"

#define GPU_FETCH_VRAM_FUNC                                        \
	"	const vec2 c_VRAMTexel = vec2(1.0 / 1024.0, 1.0 / 512.0);\n" \
	"	uniform sampler2D s_texture;\n"                              \
	"	vec2 VRAM(vec2 uv) { return texture2D(s_texture, uv).rg; }\n"

#define GPU_STP_PASS_FUNC                                                                                       \
	"	float texelVisible(vec2 rg) { return float(rg.x + rg.y > 0.0); }\n"                                      \
	"	float stpWeight(vec2 rg) { return step(0.5, rg.y); }\n"                                                  \
	"	bool discardForSemiTransPass(float visible, float stpVisible, float nonStpVisible) {\n"                  \
	"		if(visible < 0.5) { return true; }\n"                                                                  \
	"		if(psxSemiTransPass == 1 && nonStpVisible < 0.5) { return true; }\n"                                  \
	"		if(psxSemiTransPass == 2 && stpVisible < 0.5) { return true; }\n"                                     \
	"		return false;\n"                                                                                       \
	"	}\n"

#define GPU_DITHERING                                             \
	"	uniform int disableDither;\n"                                \
	"	const mat4 c_dither = mat4(\n"                              \
	"		-4.0,  +0.0,  -3.0,  +1.0,\n"                              \
	"		+2.0,  -2.0,  +3.0,  -1.0,\n"                              \
	"		-3.0,  +1.0,  -4.0,  +0.0,\n"                              \
	"		+3.0,  -1.0,  +2.0,  -2.0) / 255.0;\n"                     \
	"	vec4 dither(vec4 color) {\n"                                \
	"		if (disableDither != 0) return color;\n"                   \
	"		ivec2 dc = ivec2(mod(floor(v_ditherCoord), 4.0));\n"       \
	"		color.xyz += vec3(c_dither[dc.x][dc.y] * v_texcoord.w);\n" \
	"		return color;\n"                                           \
	"	}\n"

#define GPU_ARRAY_FUNC "	float _idx2(vec2 array, int idx) { return array[idx]; }\n"

#define GPU_FRAGMENT_SAMPLE_SHADER(bit)                                                                                                               \
	AP_SANITY_RECOLOUR_GLSL \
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
	    "		vec2 frac = fract(P);\n"                                                                                                                   \
	    "		vec2 pixel = floor(P);\n"                                                                                                                  \
	    "		vec2 C11 = samplePSX(pixel);\n"                                                                                                            \
	    "		vec2 C21 = samplePSX(pixel + vec2(1.0, 0.0));\n"                                                                                           \
	    "		vec2 C12 = samplePSX(pixel + vec2(0.0, 1.0));\n"                                                                                           \
	    "		vec2 C22 = samplePSX(pixel + vec2(1.0, 1.0));\n"                                                                                           \
	    "		float v11 = texelVisible(C11);\n"                                                                                                          \
	    "		float v21 = texelVisible(C21);\n"                                                                                                          \
	    "		float v12 = texelVisible(C12);\n"                                                                                                          \
	    "		float v22 = texelVisible(C22);\n"                                                                                                          \
	    "		float s11 = v11 * stpWeight(C11);\n"                                                                                                       \
	    "		float s21 = v21 * stpWeight(C21);\n"                                                                                                       \
	    "		float s12 = v12 * stpWeight(C12);\n"                                                                                                       \
	    "		float s22 = v22 * stpWeight(C22);\n"                                                                                                       \
	    "		float n11 = v11 - s11;\n"                                                                                                                   \
	    "		float n21 = v21 - s21;\n"                                                                                                                   \
	    "		float n12 = v12 - s12;\n"                                                                                                                   \
	    "		float n22 = v22 - s22;\n"                                                                                                                   \
	    "		float ax1 = mix(v11, v21, frac.x);\n"                                                                                                      \
	    "		float ax2 = mix(v12, v22, frac.x);\n"                                                                                                      \
	    "		float axm = mix(ax1, ax2, frac.y);\n"                                                                                                      \
	    "		float sx1 = mix(s11, s21, frac.x);\n"                                                                                                      \
	    "		float sx2 = mix(s12, s22, frac.x);\n"                                                                                                      \
	    "		float stp = mix(sx1, sx2, frac.y);\n"                                                                                                      \
	    "		float nx1 = mix(n11, n21, frac.x);\n"                                                                                                      \
	    "		float nx2 = mix(n12, n22, frac.x);\n"                                                                                                      \
	    "		float nonStp = mix(nx1, nx2, frac.y);\n"                                                                                                   \
	    "		vec2 rg = mix(mix(C11, C21, frac.x), mix(C12, C22, frac.x), frac.y);\n"                                                                    \
	    "		sampledStp = stp;\n"                                                                                                                       \
	    "		if(discardForSemiTransPass(axm, stp, nonStp)) { discard; }\n"                                                                              \
	    "		vec4 x1 = mix(lut(C11), lut(C21), frac.x);\n"                                                                                              \
	    "		vec4 x2 = mix(lut(C12), lut(C22), frac.x);\n"                                                                                              \
	    "		vec4 t = mix(x1, x2, frac.y);\n"                                                                                                           \
	    "		t.w = 1.0 - t.w;\n"                                                                                                                        \
	    "		return t;\n"                                                                                                                               \
	    "	}\n"                                                                                                                                        \
	    "	vec4 nearestTextureSample(vec2 P) {\n"                                                                                                      \
	    "		vec2 rg = samplePSX(P);\n"                                                                                                                 \
	    "		float visible = texelVisible(rg);\n"                                                                                                       \
	    "		sampledStp = visible * stpWeight(rg);\n"                                                                                                   \
	    "		if(discardForSemiTransPass(visible, sampledStp, visible - sampledStp)) { discard; }\n"                                                     \
	    "		vec4 t = lut(rg);\n"                                                                                                                       \
	    "		t.w = 1.0 - t.w;\n"                                                                                                                        \
	    "		return t;\n"                                                                                                                               \
	    "	}\n"                                                                                                                                        \
	    "	vec3 superPadCyan(vec3 c) {\n"                                                                                                             \
	    "		float l = max(c.r, max(c.g, c.b));\n"                                                                                                    \
	    "		return vec3(l * 0.3, min(1.0, l * 1.25), min(1.0, l * 1.25 + 0.065));\n"                                                                \
	    "	}\n"                                                                                                                                        \
	    "	void main() {\n"                                                                                                                            \
	    "		vec2 tc = v_texcoord.xy;\n"                                                                                                                \
	    "		if (v_uvLimits.z + v_uvLimits.w > 0.0) tc = clamp(tc, v_uvLimits.xy, v_uvLimits.zw);\n"                                                    \
	    "		vec4 color = (bilinearFilter > 0) ? bilinearTextureSample(tc) : nearestTextureSample(tc);\n"                                               \
	    "		if (v_superPadCyan > 0.5) color.rgb = superPadCyan(color.rgb);\n"                                                                          \
	    "		color *= v_color; color.rgb = sanityRecolour(color.rgb, v_sanityTag);\n"                                                                  \
	    "		fragColor = dither(color);\n"                                                                                                              \
	    "		fragColor.a = (psxDrawMaskSet != 0 || (psxTextureOutputStp != 0 && sampledStp >= 0.5)) ? 1.0 : 0.0;\n"                                     \
	    "	}\n"

// PGXP: colour and dither coordinates stay screen-linear (affine, as on the
// PS1) while v_texcoord is interpolated perspective-correct whenever the vertex
// carries a depth in a_position.z. Vertices without a recovered depth have
// a_position.z == 0, which keeps w at 1 and the result identical to the
// affine path, so the PGXP mode can change at runtime without recompiling.
// v_page_clut and v_uvLimits are constant per polygon, so they are flat:
// perspective-correct interpolation of a constant drifts by float error once
// PGXP gives the vertices very different depths.
global_variable const char *gpu_shader_common = "	varying vec4 v_texcoord;\n"
                                                "	noperspective varying vec4 v_color;\n"
                                                "	flat varying vec4 v_page_clut;\n"
                                                "	flat varying vec4 v_uvLimits;\n"
                                                "	flat varying float v_superPadCyan;\n"
                                                "	flat varying float v_sanityTag;\n"
                                                "	noperspective varying vec2 v_ditherCoord;\n"
                                                "	varying float v_z;\n";

const char *gte_shader_4 = GPU_FRAGMENT_SAMPLE_SHADER(4);
const char *gte_shader_8 = GPU_FRAGMENT_SAMPLE_SHADER(8);
const char *gte_shader_16 = GPU_FRAGMENT_SAMPLE_SHADER(16);
const char *gte_shader_32_rgba = AP_SANITY_RECOLOUR_GLSL
                                 "	uniform sampler2D s_texture;\n"
                                 "	uniform int psxDrawMaskSet;\n"
                                 "	uniform vec2 texelSize;\n"
                                 "	void main() {\n"
                                 "		vec2 tc = v_texcoord.xy * texelSize + texelSize * 0.5;\n"
                                 "		vec4 color = texture2D(s_texture, tc);\n"
                                 "\t\tcolor *= v_color; color.rgb = sanityRecolour(color.rgb, v_sanityTag);\n"
                                 "\t\tfragColor = dither(color);\n"
                                 "		fragColor.a = float(psxDrawMaskSet);\n"
                                 "	}\n";

#define GTE_PERSPECTIVE_CORRECTION "	gl_Position = Projection * vec4(a_position.xy, 0.0, 1.0);\n"
// PGXP perspective-correct texturing: scaling the whole clip-space position by
// the view depth leaves the screen position unchanged but makes the hardware
// interpolate v_texcoord perspective-correct.
//
// The same depth feeds the level depth test (NativeRenderer_SetDepthMode):
// window depth 1 - N/w, which is linear in screen space so it interpolates
// correctly, with N = 16 view units (nearer points clamp to 0, GL_DEPTH_CLAMP).
// 24 bits then resolve under a unit up to w = 16000. depthPull > 0 is the
// tested pass (the level's water), which scales w by (1 - depthPull) so a later
// polygon wins near ties; depthPull < 0 is the rest of the level, which writes
// the true depth. A vertex without a depth keeps ordering table order: it
// writes the far plane in the writing pass and is never hidden (near plane) in
// the tested one.
#define GTE_PGXP_DEPTH                                                                         \
	"		gl_Position *= (a_position.z > 0.0) ? a_position.z : 1.0;\n"                          \
	"		gl_Position.z = (a_position.z > 0.0) ? (a_position.z - 32.0 / (1.0 - max(depthPull, 0.0))) : ((depthPull < 0.0) ? gl_Position.w : -gl_Position.w);\n"

#define GTE_VERTEX_SHADER                                                                                          \
	"	attribute vec3 a_position; // x, y, PGXP depth (0 when unknown)\n"                                          \
	"	attribute vec2 a_page_clut;\n"                                                                               \
	"	attribute vec4 a_texcoord; // uv, color multiplier, dither\n"                                                \
	"	attribute vec4 a_color;\n"                                                                                   \
	"	attribute vec4 a_extra; // texcoord.xy ofs, sanity tag, unused\n"                                                     \
	"	attribute vec4 a_uv_limits; // polygon min u, min v, max u, max v\n"                                         \
	"	uniform mat4 Projection;\n"                                                                                  \
	"	uniform float depthPull;\n"                                                                                  \
	"	const vec2 c_UVFudge = vec2(0.00025, 0.00025);\n"                                                            \
	"	void main() {\n"                                                                                             \
	"		v_uvLimits = a_uv_limits;\n"                                                                                \
	"		v_ditherCoord = a_position.xy;\n"                                                                           \
	"		v_texcoord = a_texcoord;\n"                                                                                 \
	"		v_sanityTag = a_extra.z;\n"                                                                                \
	"		v_texcoord.xy += a_extra.xy * 0.5;\n"                                                                       \
	"		v_color = a_color;\n"                                                                                       \
	"		v_color.xyz *= a_texcoord.z;\n"                                                                             \
	"		v_page_clut.x = fract(a_page_clut.x / 16.0) * 1024.0;\n"                                                    \
	"		v_page_clut.y = floor(a_page_clut.x / 16.0) * 256.0;\n"                                                     \
	"		float clutWord = a_page_clut.y < 0.0 ? a_page_clut.y + 32768.0 : a_page_clut.y;\n"                         \
	"		v_superPadCyan = a_page_clut.y < 0.0 ? 1.0 : 0.0;\n"                                                        \
	"		v_page_clut.z = fract(clutWord / 64.0);\n"                                                                  \
	"		v_page_clut.w = floor(clutWord / 64.0) / 512.0;\n"                                                          \
	"		v_page_clut.xy += c_UVFudge;\n"                                                                             \
	"		v_page_clut.zw += c_UVFudge;\n" GTE_PERSPECTIVE_CORRECTION "		v_z = (gl_Position.z - 40.0) * 0.005;\n" \
	GTE_PGXP_DEPTH                                                                                                 \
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
	                               "	out vec4 fragColor;\n";

	char extra_vs_defines[1024];
	char extra_fs_defines[1024];
	extra_vs_defines[0] = 0;
	extra_fs_defines[0] = 0;

	strcat(extra_vs_defines, "#define VERTEX\n");
	strcat(extra_fs_defines, "#define FRAGMENT\n");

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
	if (isPsxShader)
	{
		glBindAttribLocation(program, a_page_clut, "a_page_clut");
		glBindAttribLocation(program, a_uv_limits, "a_uv_limits");
	}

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

// A second VRAM: same size and format as the PS1 one, so the paletted
// shaders sample it unchanged. Primitives tagged NATIVE_TPAGE_RACER_BANK read
// it instead of VRAM (platform/native_gpu.c). Starts all zero (transparent).
TextureID NativeRenderer_CreateVramBank(void)
{
	TextureID bank;
	glGenTextures(1, &bank);
	glBindTexture(GL_TEXTURE_2D, bank);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	u8 *zero = (u8 *)calloc((size_t)VRAM_WIDTH * VRAM_HEIGHT, 2);
	glTexImage2D(GL_TEXTURE_2D, 0, VRAM_INTERNAL_FORMAT, VRAM_WIDTH, VRAM_HEIGHT, 0, VRAM_FORMAT, GL_UNSIGNED_BYTE, zero);
	free(zero);
	glBindTexture(GL_TEXTURE_2D, 0);
	s_lastBoundTexture = (TextureID)-1;
	return bank;
}

// Write w x h PS1 15-bit words at (x, y) of a bank.
void NativeRenderer_UploadVramBank(TextureID bank, int x, int y, int w, int h, const u16 *pixels)
{
	glBindTexture(GL_TEXTURE_2D, bank);
	// Rows are w words, not padded to GL's default 4-byte alignment.
	glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
	glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, VRAM_FORMAT, GL_UNSIGNED_BYTE, pixels);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glBindTexture(GL_TEXTURE_2D, 0);
	s_lastBoundTexture = (TextureID)-1;
}

TextureID NativeRenderer_CreateRGBATexture(int width, int height, u8 *data)
{
	TextureID newTexture = 0;
	glGenTextures(1, &newTexture);

	glBindTexture(GL_TEXTURE_2D, newTexture);
	// Known limitation: the filter is baked at creation time, so an RGBA
	// texture created before a Texture Filtering toggle keeps its old
	// min/mag filter (the GTE shaders' bilinear uniform is live regardless;
	// only the AP box atlas uses this path today). Independent-review
	// finding, accepted as cosmetic.
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, g_cfg_bilinearFiltering ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, g_cfg_bilinearFiltering ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);

	glBindTexture(GL_TEXTURE_2D, 0);

	return newTexture;
}

TextureID NativeRenderer_CreateRGBATextureChecked(int width, int height, u8 *data)
{
	// Drain earlier OpenGL errors, with a bound for a failing context.
	int staleErrors = 0;
	while (glGetError() != GL_NO_ERROR)
		if (++staleErrors == 8)
			return 0;
	TextureID texture = NativeRenderer_CreateRGBATexture(width, height, data);
	if (glGetError() == GL_NO_ERROR)
		return texture;
	if (texture)
		glDeleteTextures(1, &texture);
	return 0;
}

internal void NativeRenderer_CompilePSXShader(GTEShader *sh, const char *source)
{
	sh->shader = NativeRenderer_Shader_Compile(source, true);
	sh->cache = (NativeUniformCache){0};
	s_previousShader = (ShaderID)-1;

	sh->bilinearFilterLoc = glGetUniformLocation(sh->shader, "bilinearFilter");
	sh->projectionLoc = glGetUniformLocation(sh->shader, "Projection");
	sh->texelSizeLoc = glGetUniformLocation(sh->shader, "texelSize");
	sh->texLoc = glGetUniformLocation(sh->shader, "s_texture");
	sh->lutLoc = glGetUniformLocation(sh->shader, "s_rgLut");
	sh->psxSemiTransPassLoc = glGetUniformLocation(sh->shader, "psxSemiTransPass");
	sh->psxDrawMaskSetLoc = glGetUniformLocation(sh->shader, "psxDrawMaskSet");
	sh->psxTextureOutputStpLoc = glGetUniformLocation(sh->shader, "psxTextureOutputStp");
	sh->disableDitherLoc = glGetUniformLocation(sh->shader, "disableDither");
	sh->depthPullLoc = glGetUniformLocation(sh->shader, "depthPull");
}

internal void NativeRenderer_InitialisePSXShaders(void)
{
	NativeRenderer_CompilePSXShader(&s_gteShader4, gte_shader_4);
	NativeRenderer_CompilePSXShader(&s_gteShader8, gte_shader_8);
	NativeRenderer_CompilePSXShader(&s_gteShader16, gte_shader_16);
	NativeRenderer_CompilePSXShader(&s_gteShader32Rgba, gte_shader_32_rgba);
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

	// The depth written for PGXP vertices (GTE_PGXP_DEPTH) runs past the near
	// plane for points closer than 16 view units; clamp it instead of letting
	// GL clip away geometry the PS1 draws.
	glEnable(GL_DEPTH_CLAMP);
	glEnable(GL_STENCIL_TEST);
	glBlendColor(0.5f, 0.5f, 0.5f, 0.25f);

	// Main and offscreen draws share one explicit render-target contract. The
	// main target stays at CTR's logical display size; host scaling is deferred
	// to presentation.
	NativeRenderer_InitRenderTarget(&s_mainRenderTarget);
	NativeRenderer_InitRenderTarget(&s_offscreenRenderTarget);
	NativeRenderer_InitRenderTarget(&s_screenFilterSource);
	NativeRenderer_InitRenderTarget(&s_screenFilterResult);
	NativeRenderer_InitRenderTarget(&s_presentCapture);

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
		int i;

		glGenBuffers(MAX_NUM_VERTEX_BUFFERS, s_glVertexBuffer);
		glGenVertexArrays(MAX_NUM_VERTEX_BUFFERS, s_glVertexArray);

		for (i = 0; i < MAX_NUM_VERTEX_BUFFERS; i++)
		{
			glBindVertexArray(s_glVertexArray[i]);

			glBindBuffer(GL_ARRAY_BUFFER, s_glVertexBuffer[i]);
			glBufferData(GL_ARRAY_BUFFER, sizeof(GrVertex) * MAX_VERTEX_BUFFER_SIZE, NULL, GL_DYNAMIC_DRAW);

			glEnableVertexAttribArray(a_position);
			glEnableVertexAttribArray(a_texcoord);
			glEnableVertexAttribArray(a_color);
			glEnableVertexAttribArray(a_extra);
			glEnableVertexAttribArray(a_page_clut);
			glEnableVertexAttribArray(a_uv_limits);

			glVertexAttribPointer(a_position, 3, GL_FLOAT, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->x);
			glVertexAttribPointer(a_uv_limits, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->uMin);
			glVertexAttribPointer(a_page_clut, 2, GL_SHORT, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->page);
			glVertexAttribPointer(a_texcoord, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->u);
			glVertexAttribPointer(a_color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GrVertex), &((GrVertex *)NULL)->r);
			glVertexAttribPointer(a_extra, 4, GL_BYTE, GL_FALSE, sizeof(GrVertex), &((GrVertex *)NULL)->tcx);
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

	glUniformMatrix4fv(s_activePSXShader->projectionLoc, 1, GL_FALSE, ortho);
	COUNT_PSX_UNIFORM();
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

	int box[4];
	NativeRenderScale_ClipBox(rect->x, rect->y, rect->w, rect->h,
	                          displayEnv->disp.x, displayEnv->disp.y, displayEnv->disp.w, displayEnv->disp.h,
	                          s_mainRenderTarget.width, s_mainRenderTarget.height, box);
	glScissor(box[0], box[1], box[2], box[3]);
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
	GTEShader *sh;
	switch (texFormat)
	{
	case TF_4_BIT: sh = &s_gteShader4; break;
	case TF_8_BIT: sh = &s_gteShader8; break;
	case TF_16_BIT: sh = &s_gteShader16; break;
	case TF_32_BIT_RGBA: sh = &s_gteShader32Rgba; break;
	default: return;
	}
#ifdef CTR_AP
	++s_drawSplits;
#endif
	s_activePSXShader = sh;
	NativeRenderer_SetShader(sh->shader);
	NativeRenderer_SetInt(sh->bilinearFilterLoc, &sh->cache.bilinear, g_cfg_bilinearFiltering);
	NativeRenderer_SetInt(sh->disableDitherLoc, &sh->cache.dither, Widescreen_DitherUniform(g_config.dithering));
	NativeRenderer_SetPSXTextureSemiTransPass(0);

	if (g_dbg_texturelessMode) texture = s_whiteTexture;
	if (s_lastBoundTexture != texture)
	{
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, texture);
		s_lastBoundTexture = texture;
	}
}

void NativeRenderer_SetOverrideTextureSize(int width, int height)
{
	GTEShader *sh = s_activePSXShader;
	NativeUniformCache *c = &sh->cache;
	if (sh->texelSizeLoc < 0 || (c->textureValid && c->textureW == width && c->textureH == height))
		return;

	float vec[] = {1.0f / (float)width, 1.0f / (float)height};
	glUniform2fv(sh->texelSizeLoc, 1, vec);
	COUNT_PSX_UNIFORM();
	c->textureW = width;
	c->textureH = height;
	c->textureValid = 1;
}

void NativeRenderer_SetPSXTextureSemiTransPass(int pass)
{
	NativeRenderer_SetInt(s_activePSXShader->psxSemiTransPassLoc, &s_activePSXShader->cache.semiPass, pass);
}

void NativeRenderer_SetPSXTextureOutputSTP(int enabled)
{
	NativeRenderer_SetInt(s_activePSXShader->psxTextureOutputStpLoc, &s_activePSXShader->cache.stp, enabled);
}

void NativeRenderer_SetPSXDrawMaskSet(int maskSet)
{
	NativeRenderer_SetInt(s_activePSXShader->psxDrawMaskSetLoc, &s_activePSXShader->cache.mask, maskSet);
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

// VRAM rows contain 128 eight-pixel tiles. Group adjacent bits by word,
// preserving unrelated dirt on both sides of a partial row.
internal u32 NativeRenderer_TileMask(int first, int last, int word)
{
	const u32 lo = word == (first >> 5) ? ~0u << (first & 31) : ~0u;
	const u32 hi = word == (last >> 5) ? ~0u >> (31 - (last & 31)) : ~0u;
	return lo & hi;
}

internal int NativeRenderer_GpuNewer(int tileX0, int tileY0, int tileX1, int tileY1)
{
	for (int y = tileY0; y <= tileY1; ++y)
	{
		const u32 *row = s_vram.gpuNewerTiles + y * (NATIVE_VRAM_TILE_COLS / 32);
		for (int word = tileX0 >> 5; word <= (tileX1 >> 5); ++word)
			if (row[word] & NativeRenderer_TileMask(tileX0, tileX1, word))
				return 1;
	}
	return 0;
}

int NativeRenderer_PaletteHasNoSTP(TexFormat format, int clut)
{
	// A pending target switch can write VRAM inside SetOffscreenState. In
	// that case draw normally. Never infer palette state from track data,
	// or synchronize a GPU-authored tile just for this optimization.
	if (s_previousOffscreenState || g_dbg_texturelessMode || s_vram.cpuDirtyRectCount ||
	    clut < 0 || clut >= VRAM_HEIGHT * 64 || (format != TF_4_BIT && format != TF_8_BIT))
		return 0;

	const int x = (clut & 63) * 16;
	const int y = clut >> 6;
	const int entries = format == TF_4_BIT ? 16 : 256;
	const int tileY = y / NATIVE_VRAM_TILE_SIZE;
	if (x + entries > VRAM_WIDTH ||
	    NativeRenderer_GpuNewer(x / NATIVE_VRAM_TILE_SIZE, tileY, (x + entries - 1) / NATIVE_VRAM_TILE_SIZE, tileY))
		return 0;

	// NEAREST samples the CLUT for each tap, even in the shader's bilinear
	// path. If every entry has bit 15 clear, every tap has zero STP weight.
	const u16 *palette = s_vram.cpuPixels + y * VRAM_WIDTH + x;
	u16 bits = 0;
	for (int i = 0; i < entries; ++i)
		bits |= palette[i];
	return !(bits & 0x8000);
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
		u32 *row = s_vram.gpuNewerTiles + tileY * (NATIVE_VRAM_TILE_COLS / 32);
		for (int word = tileX0 >> 5; word <= (tileX1 >> 5); ++word)
			row[word] |= NativeRenderer_TileMask(tileX0, tileX1, word);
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

// Display-space (game) coordinates to window coordinates. The presentation
// viewport is the letterboxed rectangle the whole display area is stretched onto
// (see NativeRenderer_UpdatePresentationViewport), so the mapping is a plain
// linear scale plus the viewport origin. Same arithmetic as the scissor
// conversion in NativeRenderer_Clear below, minus the VRAM-absolute step: the
// input here is already relative to the display origin, which is the space the
// menu draws its primitives in. Window coordinates are top-left origin (the
// viewport is centred, so its top margin equals s_presentViewport.y), unlike the
// bottom-left origin GL wants for glScissor.
int NativeRenderer_DisplayRectToWindow(int x, int y, int w, int h, int *outX, int *outY, int *outW, int *outH)
{
	int displayW = activeDispEnv.disp.w;
	int displayH = activeDispEnv.disp.h;

	if ((displayW <= 0) || (displayH <= 0))
	{
		displayW = activeDrawEnv.clip.w;
		displayH = activeDrawEnv.clip.h;
	}

	if ((displayW <= 0) || (displayH <= 0) || (s_presentViewport.w <= 0) || (s_presentViewport.h <= 0))
	{
		return 0;
	}

	if (w < 0)
	{
		w = 0;
	}
	if (h < 0)
	{
		h = 0;
	}

	int left = x;
	int top = y;
	int right = x + w;
	int bottom = y + h;

	if (left < 0)
	{
		left = 0;
	}
	if (top < 0)
	{
		top = 0;
	}
	if (right > displayW)
	{
		right = displayW;
	}
	if (bottom > displayH)
	{
		bottom = displayH;
	}

	if ((right <= left) || (bottom <= top))
	{
		return 0;
	}

	int windowWidth, windowHeight;
	if (!SDL_GetWindowSize(g_window, &windowWidth, &windowHeight) || windowWidth <= 0 || windowHeight <= 0)
	{
		return 0;
	}

	// Convert each axis separately and divide once at the end, so an edge
	// that lands on an exact window coordinate stays there when rounded.
	const double width = (double)displayW * g_windowWidth;
	const double height = (double)displayH * g_windowHeight;
	const double originX = (double)s_presentViewport.x * displayW;
	const double originY = (double)s_presentViewport.y * displayH;
	const int windowLeft = (int)SDL_floor((originX + (double)left * s_presentViewport.w) * windowWidth / width);
	const int windowTop = (int)SDL_floor((originY + (double)top * s_presentViewport.h) * windowHeight / height);
	const int windowRight = (int)SDL_ceil((originX + (double)right * s_presentViewport.w) * windowWidth / width);
	const int windowBottom = (int)SDL_ceil((originY + (double)bottom * s_presentViewport.h) * windowHeight / height);

	if (outX != NULL)
	{
		*outX = windowLeft;
	}
	if (outY != NULL)
	{
		*outY = windowTop;
	}
	if (outW != NULL)
	{
		*outW = windowRight - windowLeft;
	}
	if (outH != NULL)
	{
		*outH = windowBottom - windowTop;
	}

	return 1;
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
	// Clears of the display region land on the main target, whose raster may be
	// scaled; magnify the logical scissor box per axis to match. When an
	// offscreen target is bound the space stays PSX-sized, exactly as shipped
	// (target dim = logical dim makes the helper the identity), and the helper's
	// zero-guard keeps out-of-scene clears at shipped coordinates before the
	// main target has ever been sized.
	const int clearTargetW = s_previousOffscreenState ? displayW : s_mainRenderTarget.width;
	const int clearTargetH = s_previousOffscreenState ? displayH : s_mainRenderTarget.height;
	const int scissorX = NativeRenderScale_ScaleAxisCoord((float)relX, displayW, clearTargetW);
	const int scissorY = NativeRenderScale_ScaleAxisCoord((float)(displayH - relBottom), displayH, clearTargetH);
	const int scissorW = NativeRenderScale_ScaleAxisCoord((float)(overlapRight - overlapX), displayW, clearTargetW);
	const int scissorH = NativeRenderScale_ScaleAxisCoord((float)(overlapBottom - overlapY), displayH, clearTargetH);

	if ((scissorW <= 0) || (scissorH <= 0))
	{
		return;
	}

	GLint previousScissorBox[4];
	const GLboolean previousScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
	glGetIntegerv(GL_SCISSOR_BOX, previousScissorBox);

	glEnable(GL_SCISSOR_TEST);
	glScissor(scissorX, scissorY, scissorW, scissorH);
	glClearColor(NativeRenderer_PSXColorComponentFloat(r), NativeRenderer_PSXColorComponentFloat(g), NativeRenderer_PSXColorComponentFloat(b), 0.0f);
	glClear(GL_COLOR_BUFFER_BIT);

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
	if (!NativeRenderer_GpuNewer(tileX0, tileY0, tileX1, tileY1))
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
		u32 *row = s_vram.gpuNewerTiles + tileY * (NATIVE_VRAM_TILE_COLS / 32);
		for (int word = tileX0 >> 5; word <= (tileX1 >> 5); ++word)
			row[word] &= ~NativeRenderer_TileMask(tileX0, tileX1, word);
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
		// Offscreen feedback targets stay semantically PSX-sized: no scale, and
		// source rect equals the target raster.
		NativeRenderer_EnsureRenderTarget(&s_offscreenRenderTarget, offscreenRect->w, offscreenRect->h);
		s_previousOffscreen = *offscreenRect;
		NativeRenderer_LoadRenderTargetFromVRAM(&s_offscreenRenderTarget, offscreenRect->x, offscreenRect->y, offscreenRect->w, offscreenRect->h);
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
	NativeUniformCache *c = &s_activePSXShader->cache;
	const int w = offscreen ? drawRect->w : (displayEnv->disp.w > 0 ? displayEnv->disp.w : 1);
	const int h = offscreen ? drawRect->h : (displayEnv->disp.h > 0 ? displayEnv->disp.h : 1);
	if (c->projectionValid && c->projectionW == w && c->projectionH == h)
		return;
	NativeRenderer_Ortho2D(0, w, h, 0, -1.0f, 1.0f);
	c->projectionW = w;
	c->projectionH = h;
	c->projectionValid = 1;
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

	// Skip repeated small palette uploads only if the destination mirror is
	// authoritative. Keep any pending writes queued and retain MoveImage's
	// overlap and readback behavior.
	if (stride == w && h == 1 && w > 0 && w <= 256 && dst_x >= 0 && dst_x <= VRAM_WIDTH - w &&
	    dst_y >= 0 && dst_y < VRAM_HEIGHT &&
	    !NativeRenderer_GpuNewer(dst_x / NATIVE_VRAM_TILE_SIZE, dst_y / NATIVE_VRAM_TILE_SIZE,
	                             (dst_x + w - 1) / NATIVE_VRAM_TILE_SIZE, dst_y / NATIVE_VRAM_TILE_SIZE) &&
	    SDL_memcmp(dst, src, (size_t)w * sizeof(u16)) == 0)
		return;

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

// Screen-filter pass: one full-viewport quad sampling the finished frame with
// linear filtering. sourceSize is the frame texture in texels, logicalSize the
// PSX display raster (its height is the scanline count) and outputSize the
// presentation viewport in window pixels. The frame texture holds the game's
// top row at v = 1, in both the main target and the decoded VRAM frame. Colour
// work in Scanlines and CRT happens in linear light (squared, a gamma-2
// approximation) so a dark gap between two bright lines darkens the way a
// tube's does. The output alpha is 1: the frame's alpha is the PSX STP bit.
// SCREEN_FILTER picks how the frame is shown and COLOUR_FILTER how each colour
// read from it changes (Colour, applied in Fetch so every filter shows the
// changed picture).
global_variable const char *ctr_screen_filter_shader =
	"#ifdef VERTEX\n"
	"attribute vec2 a_position;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	v_uv = a_position * 0.5 + 0.5;\n"
	"	gl_Position = vec4(a_position, 0.0, 1.0);\n"
	"}\n"
	"#endif\n"
	"#ifdef FRAGMENT\n"
	"varying vec2 v_uv;\n"
	"uniform sampler2D s_texture;\n"
	"uniform vec2 sourceSize;\n"
	"uniform vec2 logicalSize;\n"
	"uniform vec2 outputSize;\n"
	// Protanopia and Deuteranopia: what those players see of a colour
	// (Machado, Oliveira and Fernandes 2009, full severity, in linear light),
	// and the part they miss added back into green and blue (Fidaner's
	// daltonize), so red and green differ in lightness and blue too.
	"vec3 Daltonize(vec3 colour, vec3 r, vec3 g, vec3 b) {\n"
	"	vec3 lin = colour * colour;\n"
	"	vec3 lost = lin - vec3(dot(r, lin), dot(g, lin), dot(b, lin));\n"
	"	lin += vec3(0.0, 0.7 * lost.r + lost.g, 0.7 * lost.r + lost.b);\n"
	"	return sqrt(clamp(lin, 0.0, 1.0));\n"
	"}\n"
	"vec3 Colour(vec3 c, vec2 uv) {\n"
	"#if COLOUR_FILTER == 1\n"
	"	return vec3(dot(c, vec3(0.2126, 0.7152, 0.0722)));\n"
	"#elif COLOUR_FILTER == 2\n"
	"	return min(vec3(dot(c, vec3(0.393, 0.769, 0.189)), dot(c, vec3(0.349, 0.686, 0.168)), dot(c, vec3(0.272, 0.534, 0.131))), 1.0);\n"
	"#elif COLOUR_FILTER == 3\n"
	"	return 1.0 - c;\n"
	"#elif COLOUR_FILTER == 4\n"
	"	return c * mix(1.0, 0.35, smoothstep(0.3, 0.75, length(uv - 0.5)));\n"
	"#elif COLOUR_FILTER == 5\n"
	"	return Daltonize(c, vec3(0.152286, 1.052583, -0.204868), vec3(0.114503, 0.786281, 0.099216), vec3(-0.003882, -0.048116, 1.051998));\n"
	"#elif COLOUR_FILTER == 6\n"
	"	return Daltonize(c, vec3(0.367322, 0.860646, -0.227968), vec3(0.280085, 0.672501, 0.047413), vec3(-0.011820, 0.042940, 0.968881));\n"
	"#else\n"
	"	return c;\n"
	"#endif\n"
	"}\n"
	"vec3 Fetch(vec2 uv) { return Colour(texture2D(s_texture, uv).rgb, uv); }\n"
	// Whole source texels with a linear seam about one window pixel wide.
	// grid is the pixel grid to keep crisp: the source texels, or the PSX
	// raster for Scanlines.
	"vec2 SharpCoord(vec2 uv, vec2 grid) {\n"
	"	vec2 texel = uv * grid;\n"
	"	vec2 scale = max(floor(outputSize / grid), vec2(1.0));\n"
	"	vec2 base = floor(texel);\n"
	"	vec2 d = texel - base - 0.5;\n"
	"	vec2 region = 0.5 - 0.5 / scale;\n"
	"	vec2 f = (d - clamp(d, -region, region)) * scale + 0.5;\n"
	"	return (base + f) / grid;\n"
	"}\n"
	"vec3 SharpBilinear(vec2 uv) { return Fetch(SharpCoord(uv, sourceSize)); }\n"
	// A colour on PSX line v at horizontal position u, on the PSX raster
	// whatever the render scale: crisp pixels for Scanlines, or for CRT a
	// soft beam blending each pixel into the next.
	"vec3 FetchRaster(float u, float v) {\n"
	"#if SCREEN_FILTER == 4\n"
	"	return Fetch(vec2(SharpCoord(vec2(u, v), logicalSize).x, v));\n"
	"#else\n"
	"	float x = u * logicalSize.x - 0.5;\n"
	"	float b = floor(x);\n"
	"	return mix(Fetch(vec2((b + 0.5) / logicalSize.x, v)), Fetch(vec2((b + 1.5) / logicalSize.x, v)), x - b);\n"
	"#endif\n"
	"}\n"
	// FXAA in its compact form: the luma of the four diagonal neighbours gives
	// the edge direction; blend along it, up to 8 texels, and fall back to
	// the narrower blend where the wide one leaves the local luma range.
	"vec3 Fxaa(vec2 uv) {\n"
	"	const vec3 lumaWeights = vec3(0.299, 0.587, 0.114);\n"
	"	vec2 px = 1.0 / sourceSize;\n"
	"	vec3 centre = Fetch(uv);\n"
	"	float lumaNW = dot(Fetch(uv + vec2(-px.x, px.y)), lumaWeights);\n"
	"	float lumaNE = dot(Fetch(uv + vec2(px.x, px.y)), lumaWeights);\n"
	"	float lumaSW = dot(Fetch(uv + vec2(-px.x, -px.y)), lumaWeights);\n"
	"	float lumaSE = dot(Fetch(uv + vec2(px.x, -px.y)), lumaWeights);\n"
	"	float lumaM = dot(centre, lumaWeights);\n"
	"	float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));\n"
	"	float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));\n"
	// Along the edge: perpendicular to the luma gradient (v grows upwards).
	"	vec2 dir = vec2((lumaSW + lumaSE) - (lumaNW + lumaNE), (lumaNE + lumaSE) - (lumaNW + lumaSW));\n"
	"	float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 / 8.0), 1.0 / 128.0);\n"
	"	float rcpMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);\n"
	"	dir = clamp(dir * rcpMin, -8.0, 8.0) * px;\n"
	"	vec3 narrow = 0.5 * (Fetch(uv + dir * (1.0 / 3.0 - 0.5)) + Fetch(uv + dir * (2.0 / 3.0 - 0.5)));\n"
	"	vec3 wide = 0.5 * narrow + 0.25 * (Fetch(uv - dir * 0.5) + Fetch(uv + dir * 0.5));\n"
	"	float lumaWide = dot(wide, lumaWeights);\n"
	"	return (lumaWide < lumaMin || lumaWide > lumaMax) ? narrow : wide;\n"
	"}\n"
	// One PSX line as a beam with a Gaussian profile. Brighter beams are
	// wider, as on a tube; dividing by the profile's area keeps every colour's
	// average brightness, so only the line structure changes.
	"vec3 Beam(vec3 colour, float dist) {\n"
	"	vec3 width = mix(vec3(0.28), vec3(0.42), colour);\n"
	"	vec3 d = dist / width;\n"
	"	return colour * exp(-0.5 * d * d) / (width * 2.5066283);\n"
	"}\n"
	// Linear-light scanlines: each window pixel sums the two nearest lines.
	// Where a line is under about 2.5 window pixels tall the gaps would alias
	// into uneven bands, so the pattern fades out there.
	"vec3 ScanlinesLinear(vec2 uv) {\n"
	"	float row = uv.y * logicalSize.y - 0.5;\n"
	"	float base = floor(row);\n"
	"	float f = row - base;\n"
	"	vec3 lower = FetchRaster(uv.x, (base + 0.5) / logicalSize.y);\n"
	"	vec3 upper = FetchRaster(uv.x, (base + 1.5) / logicalSize.y);\n"
	"	lower *= lower;\n"
	"	upper *= upper;\n"
	"	vec3 beams = Beam(lower, f) + Beam(upper, 1.0 - f);\n"
	"	float strength = clamp(outputSize.y / logicalSize.y - 1.5, 0.0, 1.0);\n"
	"	return mix(mix(lower, upper, f), beams, strength);\n"
	"}\n"
	// CRT: a slightly curved screen (black outside it), the scanlines, and an
	// aperture grille that favours red, green and blue in turn on each window
	// pixel column. The grille averages 1, so brightness is kept.
	"vec3 Crt(vec2 uv) {\n"
	"	vec2 c = uv * 2.0 - 1.0;\n"
	"	c *= 1.0 + vec2(0.03, 0.04) * c.yx * c.yx;\n"
	"	vec2 screen = c * 0.5 + 0.5;\n"
	"	if (screen.x < 0.0 || screen.x > 1.0 || screen.y < 0.0 || screen.y > 1.0) return vec3(0.0);\n"
	"	vec3 colour = ScanlinesLinear(screen);\n"
	"	float strength = clamp(outputSize.y / logicalSize.y - 1.5, 0.0, 1.0);\n"
	"	vec3 grille = vec3(0.8);\n"
	"	grille[int(mod(gl_FragCoord.x, 3.0))] = 1.4;\n"
	"	colour *= mix(vec3(1.0), grille, strength);\n"
	"	return sqrt(colour);\n"
	"}\n"
	// LCD: each PSX pixel a cell of red, green and blue stripes with darker
	// rows between cells, in linear light. Each pattern averages 1, so
	// brightness is kept below white, and fades out where a cell is under
	// about 3 window pixels wide (stripes) or 2.5 tall (rows).
	"vec3 Lcd(vec2 uv) {\n"
	"	vec3 colour = Fetch(SharpCoord(uv, logicalSize));\n"
	"	vec2 cell = fract(uv * logicalSize);\n"
	"	vec3 stripes = 1.0 - abs(fract(cell.x - vec3(1.0, 3.0, 5.0) / 6.0 + 0.5) * 2.0 - 1.0);\n"
	"	float rows = 1.0 - abs(cell.y * 2.0 - 1.0);\n"
	"	vec2 strength = clamp(outputSize / logicalSize - vec2(2.5, 1.5), 0.0, 1.0);\n"
	"	vec3 x = 1.0 + 0.6 * strength.x * (stripes * 2.0 - 1.0);\n"
	"	float y = 1.0 + 0.3 * strength.y * (rows * 2.0 - 1.0);\n"
	"	return sqrt(colour * colour * x * y);\n"
	"}\n"
	"void main() {\n"
	"#if SCREEN_FILTER == 0\n"
	"	fragColor = vec4(Fetch(v_uv), 1.0);\n"
	"#elif SCREEN_FILTER == 1\n"
	"	fragColor = vec4(Fetch((floor(v_uv * sourceSize) + 0.5) / sourceSize), 1.0);\n"
	"#elif SCREEN_FILTER == 2\n"
	"	fragColor = vec4(SharpBilinear(v_uv), 1.0);\n"
	"#elif SCREEN_FILTER == 3\n"
	"	fragColor = vec4(Fxaa(v_uv), 1.0);\n"
	"#elif SCREEN_FILTER == 4\n"
	"	fragColor = vec4(sqrt(ScanlinesLinear(v_uv)), 1.0);\n"
	"#elif SCREEN_FILTER == 5\n"
	"	fragColor = vec4(Crt(v_uv), 1.0);\n"
	"#else\n"
	"	fragColor = vec4(Lcd(v_uv), 1.0);\n"
	"#endif\n"
	"}\n"
	"#endif\n";

struct NativeScreenFilterProgram
{
	ShaderID program;
	GLint sourceSizeLoc;
	GLint logicalSizeLoc;
	GLint outputSizeLoc;
	int failed;
};

global_variable struct NativeScreenFilterProgram s_screenFilters[NATIVE_SCREEN_FILTER_COUNT][NATIVE_COLOUR_FILTER_COUNT];

// Compiled on first use, so a player who never picks a filter pays nothing.
// A program that fails to compile or link is remembered, and that filter
// falls back to the plain present.
internal struct NativeScreenFilterProgram *NativeRenderer_ScreenFilterProgram(int filter, int colour)
{
	struct NativeScreenFilterProgram *entry = &s_screenFilters[filter][colour];
	if (entry->program != 0 || entry->failed)
	{
		return entry->program != 0 ? entry : NULL;
	}

	const size_t sourceLength = strlen(ctr_screen_filter_shader) + 64;
	char *source = (char *)SDL_malloc(sourceLength);
	if (source == NULL)
	{
		entry->failed = 1;
		return NULL;
	}
	SDL_snprintf(source, sourceLength, "#define SCREEN_FILTER %d\n#define COLOUR_FILTER %d\n%s", filter, colour, ctr_screen_filter_shader);
	const ShaderID program = NativeRenderer_Shader_Compile(source, false);
	SDL_free(source);

	GLint linked = GL_FALSE;
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	if (linked != GL_TRUE)
	{
		NATIVE_RENDERER_ERROR("screen filter %d, colour filter %d unavailable, using the plain present\n", filter, colour);
		glDeleteProgram(program);
		entry->failed = 1;
		return NULL;
	}
	entry->program = program;
	entry->sourceSizeLoc = glGetUniformLocation(program, "sourceSize");
	entry->logicalSizeLoc = glGetUniformLocation(program, "logicalSize");
	entry->outputSizeLoc = glGetUniformLocation(program, "outputSize");
	return entry;
}

internal void NativeRenderer_DestroyScreenFilters(void)
{
	for (int i = 0; i < NATIVE_SCREEN_FILTER_COUNT; i++)
	{
		for (int j = 0; j < NATIVE_COLOUR_FILTER_COUNT; j++)
		{
			if (s_screenFilters[i][j].program != 0)
			{
				glDeleteProgram(s_screenFilters[i][j].program);
			}
		}
	}
	SDL_memset(s_screenFilters, 0, sizeof(s_screenFilters));
}

// The program the frame's last pass draws with when the player's filters
// need the shader pass and it is usable, else NULL (the plain present). Smooth
// shows a frame straight from VRAM unscaled by the GPU's own pixels, so with a
// colour filter it takes Sharp's pass there and only the colours change.
internal struct NativeScreenFilterProgram *NativeRenderer_ActiveShaderFilter(int fromVram)
{
	int filter = NativeScreenFilter_Clamp(g_config.screenFilter);
	const int colour = NativeColourFilter_Clamp(g_config.colourFilter);
	if (!NativeScreenFilter_UsesShader(filter, colour))
	{
		return NULL;
	}
	if (fromVram && (filter == NATIVE_SCREEN_FILTER_SMOOTH))
	{
		filter = NATIVE_SCREEN_FILTER_SHARP;
	}
	if (filter == NATIVE_SCREEN_FILTER_FXAA)
	{
		// FXAA's first pass works on the frame's own colours; the colour
		// filter rides on the Sharp Bilinear pass that scales the result.
		if (NativeRenderer_ScreenFilterProgram(filter, NATIVE_COLOUR_FILTER_OFF) == NULL)
		{
			return NULL;
		}
		filter = NATIVE_SCREEN_FILTER_SHARP_BILINEAR;
	}
	return NativeRenderer_ScreenFilterProgram(filter, colour);
}

// Where presents draw: the window, or in a dev capture run the same-sized
// stand-in that NativeRenderer_ReadPresented reads back.
internal GLuint NativeRenderer_PresentFramebuffer(void)
{
	if (!s_presentCaptureEnabled)
	{
		return 0;
	}
	NativeRenderer_EnsureRenderTarget(&s_presentCapture, g_windowWidth, g_windowHeight);
	return s_presentCapture.framebuffer;
}

// Ghost Replay DualShock input viewer overlay (ported from High Octane).
global_variable GLuint s_ghostReplayShader;
global_variable TextureID s_ghostReplayControllerTexture;
global_variable TextureID s_ghostReplayHighlightTexture;
global_variable int s_ghostReplayControllerWidth;
global_variable int s_ghostReplayControllerHeight;
global_variable b32 s_ghostReplayOverlayLoadAttempted;

internal void NativeRenderer_DestroyGhostReplayOverlay(void)
{
	if (s_ghostReplayControllerTexture != 0)
	{
		NativeRenderer_DestroyTexture(s_ghostReplayControllerTexture);
		s_ghostReplayControllerTexture = 0;
	}
	if (s_ghostReplayHighlightTexture != 0)
	{
		NativeRenderer_DestroyTexture(s_ghostReplayHighlightTexture);
		s_ghostReplayHighlightTexture = 0;
	}
	if (s_ghostReplayShader != 0)
	{
		glDeleteProgram(s_ghostReplayShader);
		s_ghostReplayShader = 0;
	}
	s_ghostReplayControllerWidth = 0;
	s_ghostReplayControllerHeight = 0;
	s_ghostReplayOverlayLoadAttempted = false;
}

internal TextureID NativeRenderer_CreateGhostReplayTexture(int width, int height, const u8 *rgba)
{
	GLuint tex = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	s_lastBoundTexture = (TextureID)-1;
	return (TextureID)tex;
}

internal b32 NativeRenderer_LoadGhostReplayOverlay(void)
{
	static const char *source =
		"#ifdef VERTEX\n"
		"attribute vec2 a_position; varying vec2 v_uv;\n"
		"void main(){ v_uv=vec2(a_position.x*.5+.5,.5-a_position.y*.5); gl_Position=vec4(a_position,0.,1.); }\n"
		"#endif\n#ifdef FRAGMENT\n"
		"varying vec2 v_uv; uniform sampler2D s_texture;\n"
		"void main(){ fragColor=texture2D(s_texture,v_uv); }\n#endif\n";

	if (s_ghostReplayOverlayLoadAttempted)
	{
		return (s_ghostReplayShader != 0) && (s_ghostReplayControllerTexture != 0) && (s_ghostReplayHighlightTexture != 0);
	}
	s_ghostReplayOverlayLoadAttempted = true;

	s_ghostReplayShader = NativeRenderer_Shader_Compile(source, false);
	if (s_ghostReplayShader == 0)
	{
		return false;
	}

	int imageWidth = 0;
	int imageHeight = 0;
	u8 *pixels = NativeDualshockOverlay_DecodeRGBA(&imageWidth, &imageHeight);
	if (pixels == NULL)
	{
		return false;
	}
	s_ghostReplayControllerWidth = imageWidth;
	s_ghostReplayControllerHeight = imageHeight;
	s_ghostReplayControllerTexture = NativeRenderer_CreateGhostReplayTexture(imageWidth, imageHeight, pixels);
	NativeDualshockOverlay_Free(pixels);

	u8 highlight[32 * 32 * 4];
	for (int y = 0; y < 32; y++)
	{
		for (int x = 0; x < 32; x++)
		{
			float dx = ((float)x + 0.5f - 16.0f) / 16.0f;
			float dy = ((float)y + 0.5f - 16.0f) / 16.0f;
			float distSq = dx * dx + dy * dy;
			u8 alpha = 0;
			if (distSq <= 1.0f)
			{
				float factor = 1.0f - distSq;
				alpha = (u8)(220.0f * (0.45f + 0.55f * factor));
			}
			int idx = (y * 32 + x) * 4;
			highlight[idx + 0] = 255;
			highlight[idx + 1] = 200;
			highlight[idx + 2] = 40;
			highlight[idx + 3] = alpha;
		}
	}
	s_ghostReplayHighlightTexture = NativeRenderer_CreateGhostReplayTexture(32, 32, highlight);

	return (s_ghostReplayControllerTexture != 0) && (s_ghostReplayHighlightTexture != 0);
}

internal void NativeRenderer_DrawGhostReplayQuad(TextureID texture, int x, int y, int w, int h)
{
	if ((w <= 0) || (h <= 0))
	{
		return;
	}
	NativeRenderer_SetViewPort(x, y, w, h);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glDrawArrays(GL_TRIANGLES, 0, 6);
}

internal void NativeRenderer_DrawGhostReplayHighlight(int overlayX, int overlayY, int overlayW, int overlayH,
                                                      int refCenterX, int refCenterY, int refW, int refH)
{
	// Reference coordinates are in 1672x941 top-origin image space.
	const int kRefW = 1672;
	const int kRefH = 941;
	int drawW = (refW * overlayW) / kRefW;
	int drawH = (refH * overlayH) / kRefH;
	if (drawW < 4) drawW = 4;
	if (drawH < 4) drawH = 4;
	int centerX = overlayX + (refCenterX * overlayW) / kRefW;
	int centerY = overlayY + overlayH - (refCenterY * overlayH) / kRefH;
	NativeRenderer_DrawGhostReplayQuad(s_ghostReplayHighlightTexture, centerX - (drawW / 2), centerY - (drawH / 2), drawW, drawH);
}

internal void NativeRenderer_DrawGhostReplayOverlay(void)
{
	u32 buttonsHeld = 0;
	u8 stickLX = 0x80;
	u8 stickLY = 0x80;
	u8 stickRX = 0x80;
	u8 stickRY = 0x80;

	if (!s_glInitialised || (s_presentViewport.w <= 0) || (s_presentViewport.h <= 0))
	{
		return;
	}
	if (!NativeGhostInput_GetReplayOverlayState(&buttonsHeld, &stickLX, &stickLY, &stickRX, &stickRY))
	{
		return;
	}
	if (!NativeRenderer_LoadGhostReplayOverlay())
	{
		return;
	}

	int overlayW = (s_presentViewport.w * 22) / 100;
	if (overlayW < 120) overlayW = 120;
	if (overlayW > s_presentViewport.w - 24) overlayW = s_presentViewport.w - 24;
	int overlayH = (overlayW * s_ghostReplayControllerHeight) / s_ghostReplayControllerWidth;
	if ((overlayW <= 0) || (overlayH <= 0))
	{
		return;
	}
	int overlayX = s_presentViewport.x + 12;
	int overlayY = s_presentViewport.y + 12;

	glBindFramebuffer(GL_FRAMEBUFFER, NativeRenderer_PresentFramebuffer());
	NativeRenderer_SetScissorState(0);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);
	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glUseProgram(s_ghostReplayShader);
	glUniform1i(glGetUniformLocation(s_ghostReplayShader, "s_texture"), 0);
	glBindVertexArray(s_vramQuadVAO);

	NativeRenderer_DrawGhostReplayQuad(s_ghostReplayControllerTexture, overlayX, overlayY, overlayW, overlayH);

	if ((buttonsHeld & BTN_UP) != 0)       NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 418, 312, 104, 104);
	if ((buttonsHeld & BTN_DOWN) != 0)     NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 418, 461, 104, 104);
	if ((buttonsHeld & BTN_LEFT) != 0)     NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 342, 387, 104, 104);
	if ((buttonsHeld & BTN_RIGHT) != 0)    NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 494, 387, 104, 104);
	if ((buttonsHeld & BTN_TRIANGLE) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 1253, 277, 112, 112);
	if ((buttonsHeld & BTN_CIRCLE) != 0)   NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 1369, 387, 112, 112);
	if ((buttonsHeld & BTN_CROSS) != 0)    NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 1253, 500, 112, 112);
	if ((buttonsHeld & BTN_SQUARE) != 0)   NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 1138, 387, 112, 112);

	if ((buttonsHeld & (BTN_L1 | BTN_L2)) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 418, 70, 170, 64);
	if ((buttonsHeld & (BTN_R1 | BTN_R2)) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 1248, 70, 170, 64);

	if ((buttonsHeld & BTN_SELECT) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 742, 407, 86, 54);
	if ((buttonsHeld & BTN_START) != 0)  NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, 929, 408, 88, 58);

	const int stickTravel = 45;
	const int leftStickX = 623 + (((int)stickLX - 128) * stickTravel) / 127;
	const int leftStickY = 613 + (((int)stickLY - 128) * stickTravel) / 127;
	const int rightStickX = 1047 + (((int)stickRX - 128) * stickTravel) / 127;
	const int rightStickY = 613 + (((int)stickRY - 128) * stickTravel) / 127;
	NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, leftStickX, leftStickY, 58, 58);
	NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, rightStickX, rightStickY, 58, 58);
	if ((buttonsHeld & BTN_L3) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, leftStickX, leftStickY, 116, 116);
	if ((buttonsHeld & BTN_R3) != 0) NativeRenderer_DrawGhostReplayHighlight(overlayX, overlayY, overlayW, overlayH, rightStickX, rightStickY, 116, 116);

	glBindVertexArray(0);
	glDisable(GL_BLEND);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
	s_previousBlendMode = (BlendMode)-1;
	s_previousDepthMode = -1;
	s_previousStencilMode = -1;
	s_previousScissorState = -1;
	s_boundVertexBuffer = -1;
	glEnable(GL_STENCIL_TEST);
}

// Show a captured present in the window too.
internal void NativeRenderer_ResolvePresentCapture(void)
{
	NativeRenderer_DrawGhostReplayOverlay();
	if (!s_presentCaptureEnabled)
	{
		return;
	}
	const int x0 = s_presentViewport.x;
	const int y0 = s_presentViewport.y;
	const int x1 = s_presentViewport.x + s_presentViewport.w;
	const int y1 = s_presentViewport.y + s_presentViewport.h;
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_presentCapture.framebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
	glBlitFramebuffer(x0, y0, x1, y1, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// One filter pass: sample a frame texture through a filter program into a
// viewport of a framebuffer. The texture is sampled linearly for the pass
// only: render targets keep nearest filtering because the VRAM pack relies
// on it.
internal void NativeRenderer_ScreenFilterPass(const struct NativeScreenFilterProgram *entry, TextureID texture, GLuint framebuffer,
                                              int x, int y, int width, int height, int sourceW, int sourceH, int logicalW, int logicalH)
{
	glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	NativeRenderer_SetViewPort(x, y, width, height);
	glUseProgram(entry->program);
	glUniform2f(entry->sourceSizeLoc, (float)sourceW, (float)sourceH);
	glUniform2f(entry->logicalSizeLoc, (float)logicalW, (float)logicalH);
	glUniform2f(entry->outputSizeLoc, (float)width, (float)height);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glBindVertexArray(s_vramQuadVAO);
	NativeRenderer_DrawTriangles(0, 2);
	glBindVertexArray(0);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

// Draw a finished frame texture through the player's filters onto the
// presentation viewport, ending with the program ActiveShaderFilter chose.
// FXAA smooths the rendered raster's own stair-steps, so it runs at the source
// size and Sharp Bilinear then scales the result: run per window pixel while
// upscaling, FXAA would trace halos around every edge, and a linear upscale
// would blur the whole frame at Original.
internal void NativeRenderer_DrawScreenFilter(const struct NativeScreenFilterProgram *entry, TextureID texture, int sourceW, int sourceH,
                                              int logicalW, int logicalH)
{
	NativeRenderer_SetScissorState(0);
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
	NativeRenderer_SetBlendMode(BM_NONE);
	glDisable(GL_STENCIL_TEST);

	const GLuint present = NativeRenderer_PresentFramebuffer();
	if (NativeScreenFilter_Clamp(g_config.screenFilter) == NATIVE_SCREEN_FILTER_FXAA)
	{
		NativeRenderer_EnsureRenderTarget(&s_screenFilterResult, sourceW, sourceH);
		NativeRenderer_ScreenFilterPass(&s_screenFilters[NATIVE_SCREEN_FILTER_FXAA][NATIVE_COLOUR_FILTER_OFF], texture,
		                                s_screenFilterResult.framebuffer, 0, 0, sourceW, sourceH, sourceW, sourceH, logicalW, logicalH);
		texture = s_screenFilterResult.texture;
	}
	NativeRenderer_ScreenFilterPass(entry, texture, present, s_presentViewport.x, s_presentViewport.y,
	                                s_presentViewport.w, s_presentViewport.h, sourceW, sourceH, logicalW, logicalH);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	glEnable(GL_STENCIL_TEST);
	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
}

void NativeRenderer_PresentVRAMRect(int displayX, int displayY, int displayW, int displayH)
{
	if (displayW <= 0 || displayH <= 0)
	{
		return;
	}

	NativeRenderer_UpdateVRAM();

	const struct NativeScreenFilterProgram *filter = NativeRenderer_ActiveShaderFilter(1);
	if (filter != NULL)
	{
		// VRAM holds packed 15-bit pixels and the filter samples colours, so
		// decode the shown rectangle at its PSX size first.
		NativeRenderer_EnsureRenderTarget(&s_screenFilterSource, displayW, displayH);
		glBindFramebuffer(GL_FRAMEBUFFER, s_screenFilterSource.framebuffer);
		NativeRenderer_SetViewPort(0, 0, displayW, displayH);
		NativeRenderer_SetScissorState(0);
		NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
		NativeRenderer_SetBlendMode(BM_NONE);
		glDisable(GL_STENCIL_TEST);
		NativeRenderer_DrawVRAMRegion(displayX, displayY, displayW, displayH);
		NativeRenderer_DrawScreenFilter(filter, s_screenFilterSource.texture, displayW, displayH, displayW, displayH);
		NativeRenderer_ResolvePresentCapture();
		return;
	}

	NativeRenderer_SetViewPort(s_presentViewport.x, s_presentViewport.y, s_presentViewport.w, s_presentViewport.h);
	glBindFramebuffer(GL_FRAMEBUFFER, NativeRenderer_PresentFramebuffer());

	NativeRenderer_SetScissorState(0);
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
	NativeRenderer_SetBlendMode(BM_NONE);

	NativeRenderer_DrawVRAMRegion(displayX, displayY, displayW, displayH);
	glBindVertexArray(0);

	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
	NativeRenderer_ResolvePresentCapture();
}

void NativeRenderer_EnablePresentCapture(int enable)
{
	s_presentCaptureEnabled = enable;
}

// The presented image (the presentation viewport after the screen filter) as
// bottom-up RGBA, like NativeRenderer_ReadMainTarget. Needs
// NativeRenderer_EnablePresentCapture(1) before the present.
unsigned char *NativeRenderer_ReadPresented(int *width, int *height)
{
	if (!s_presentCaptureEnabled || (s_presentCapture.width <= 0) || (s_presentViewport.w <= 0) || (s_presentViewport.h <= 0))
		return NULL;
	unsigned char *pixels = (unsigned char *)malloc((size_t)s_presentViewport.w * (size_t)s_presentViewport.h * 4);
	if (pixels == NULL)
		return NULL;
	GLint previousReadFramebuffer;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_presentCapture.framebuffer);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glReadPixels(s_presentViewport.x, s_presentViewport.y, s_presentViewport.w, s_presentViewport.h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previousReadFramebuffer);
	*width = s_presentViewport.w;
	*height = s_presentViewport.h;
	return pixels;
}

unsigned char *NativeRenderer_ReadMainTarget(int *width, int *height)
{
	if (s_mainRenderTarget.width <= 0 || s_mainRenderTarget.height <= 0)
		return NULL;
	unsigned char *pixels = (unsigned char *)malloc((size_t)s_mainRenderTarget.width * (size_t)s_mainRenderTarget.height * 4);
	if (pixels == NULL)
		return NULL;
	GLint previousReadFramebuffer;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glReadPixels(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previousReadFramebuffer);
	*width = s_mainRenderTarget.width;
	*height = s_mainRenderTarget.height;
	return pixels;
}

void NativeRenderer_PresentMainRenderTarget(void)
{
	if ((s_mainRenderTarget.width <= 0) || (s_mainRenderTarget.height <= 0) || (s_presentViewport.w <= 0) || (s_presentViewport.h <= 0))
	{
		// No usable frame yet; fall back to the shipped VRAM presentation so a
		// frame is never silently dropped.
		NativeRenderer_PresentVRAMDisplay();
		return;
	}

	const struct NativeScreenFilterProgram *filter = NativeRenderer_ActiveShaderFilter(0);
	if (filter != NULL)
	{
		int logicalW;
		int logicalH;
		NativeRenderer_MainTargetLogicalDims(&logicalW, &logicalH);
		NativeRenderer_DrawScreenFilter(filter, s_mainRenderTarget.texture, s_mainRenderTarget.width, s_mainRenderTarget.height,
		                                logicalW, logicalH);
		NativeRenderer_ResolvePresentCapture();
		return;
	}

	// Both the main target and the default framebuffer are bottom-left-origin
	// GL surfaces holding the frame in the same orientation (the projection put
	// the game's top row at NDC +1 in the target), so the blit needs no flip.
	// The filter maps the scaled raster onto the letterboxed viewport: smooth
	// (linear) by default, sharp (nearest) for the Sharp screen filter. The
	// presentation bars were already cleared in BeginScene. Scissor must be
	// off or it would clip the blit.
	NativeRenderer_SetScissorState(0);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, NativeRenderer_PresentFramebuffer());
	glBlitFramebuffer(0, 0, s_mainRenderTarget.width, s_mainRenderTarget.height,
	                  s_presentViewport.x, s_presentViewport.y,
	                  s_presentViewport.x + s_presentViewport.w, s_presentViewport.y + s_presentViewport.h,
	                  GL_COLOR_BUFFER_BIT,
	                  NativeScreenFilter_Clamp(g_config.screenFilter) == NATIVE_SCREEN_FILTER_SHARP ? GL_NEAREST : GL_LINEAR);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	NativeRenderer_ResolvePresentCapture();
}

void NativeRenderer_PresentVRAMDisplay(void)
{
	// NOTE(aalhendi): ctr-native local divergence. Retail presents this boot
	// splash path by displaying VRAM directly after DR_MOVE packets; the native
	// OpenGL backend otherwise swaps the current framebuffer and never shows
	// those VRAM-only copies.
	NativeRenderer_PresentVRAMRect(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
}

void NativeRenderer_SwapWindow(void)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_SWAP_WINDOW);
	SDL_GL_SwapWindow(g_window);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_SWAP_WINDOW);
}

void NativeRenderer_PresentOverlayRGBA(const unsigned char *pixels, int width, int height, u32 revision)
{
	static const char *source =
		"#ifdef VERTEX\n"
		"attribute vec2 a_position; varying vec2 v_uv;\n"
		"void main(){ v_uv=vec2(a_position.x*.5+.5,.5-a_position.y*.5); gl_Position=vec4(a_position,0.,1.); }\n"
		"#endif\n#ifdef FRAGMENT\n"
		"varying vec2 v_uv; uniform sampler2D s_texture;\n"
		"void main(){ fragColor=texture2D(s_texture,v_uv); }\n#endif\n";
	if (!pixels || width <= 0 || height <= 0 || !s_glInitialised || s_presentViewport.w <= 0) return;
	if (!s_overlayProgram) s_overlayProgram = NativeRenderer_Shader_Compile(source, false);
	if (!s_overlayProgram) return;
	if (!s_overlayTexture) glGenTextures(1, &s_overlayTexture);
	if (!s_overlayTexture) return;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	NativeRenderer_SetViewPort(s_presentViewport.x,s_presentViewport.y,s_presentViewport.w,s_presentViewport.h);
	NativeRenderer_SetScissorState(0);
	glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST);
	glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
	glUseProgram(s_overlayProgram); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,s_overlayTexture);
	glPixelStorei(GL_UNPACK_ROW_LENGTH,0); glPixelStorei(GL_UNPACK_ALIGNMENT,4);
	if (s_overlayWidth != width || s_overlayHeight != height) {
		glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
		s_overlayWidth = width; s_overlayHeight = height;
	} else if (s_overlayRevision != revision) {
		glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
	}
	s_overlayRevision = revision;
	glBindVertexArray(s_vramQuadVAO); glDrawArrays(GL_TRIANGLES,0,6); glBindVertexArray(0);
	glDisable(GL_BLEND);
	// Invalidate every cached state touched by the overlay before the next
	// game scene, including stencil (used by warpball and heat feedback).
	s_previousShader=(ShaderID)-1; s_lastBoundTexture=(TextureID)-1;
	s_previousBlendMode=(BlendMode)-1; s_previousDepthMode=-1; s_previousStencilMode=-1;
	s_previousScissorState=-1; s_boundVertexBuffer=-1;
	glEnable(GL_STENCIL_TEST);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
}

void NativeRenderer_SetDepthMode(NativeDepthMode mode)
{
	// Per program, so set it for whichever program the split bound.
	if (s_activePSXShader && s_activePSXShader->depthPullLoc >= 0)
	{
		glUniform1f(s_activePSXShader->depthPullLoc, (mode == NATIVE_DEPTH_TEST) ? NATIVE_DEPTH_TOLERANCE : (mode != NATIVE_DEPTH_OFF) ? -1.0f : 0.0f);
	}

	if (s_previousDepthMode == (int)mode)
	{
		return;
	}

	if (s_previousDepthMode == NATIVE_DEPTH_ONLY)
		glEnable(GL_STENCIL_TEST);
	s_previousDepthMode = (int)mode;

	switch (mode)
	{
	case NATIVE_DEPTH_OFF:
		// The depth mask also gates glClear, which wants depth writable.
		glDisable(GL_DEPTH_TEST);
		glDepthMask(GL_TRUE);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		break;
	case NATIVE_DEPTH_WRITE:
		// Drawn in ordering table order like the PS1, so the depth left behind is
		// the surface that ends up on screen.
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_ALWAYS);
		glDepthMask(GL_TRUE);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		break;
	case NATIVE_DEPTH_TEST:
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		break;
	case NATIVE_DEPTH_TEST_WRITE:
		// A later polygon wins ties, as in ordering table order.
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_TRUE);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		break;
	case NATIVE_DEPTH_ONLY:
		glDisable(GL_STENCIL_TEST);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_TRUE);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		break;
	}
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
	if (s_previousBlendMode == blendMode)
	{
		return;
	}

	if ((blendMode != BM_NONE) && (s_previousBlendMode == BM_NONE))
	{
		glBlendColor(0.25f, 0.25f, 0.25f, 0.5f);
		glEnable(GL_BLEND);
	}

	switch (blendMode)
	{
	case BM_NONE:
		if (s_previousBlendMode != BM_NONE)
		{
			glBlendColor(1.f, 1.f, 1.f, 1.f);
			glDisable(GL_BLEND);
		}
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
	if (num_vertices > (int)MAX_VERTEX_BUFFER_SIZE)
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

TextureID NativeRenderer_CreateStreamingTexture(int width, int height)
{
	TextureID texture = 0;

	if ((width <= 0) || (height <= 0))
	{
		return 0;
	}

	glGenTextures(1, &texture);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	s_lastBoundTexture = (TextureID)-1;
	return texture;
}

void NativeRenderer_UpdateStreamingTexture(TextureID texture, int width, int height, const u8 *rgbaPixels)
{
	if ((texture == 0) || (width <= 0) || (height <= 0) || (rgbaPixels == NULL))
	{
		return;
	}

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgbaPixels);
	s_lastBoundTexture = (TextureID)-1;
}

void NativeRenderer_DestroyStreamingTexture(TextureID texture)
{
	if (texture == 0)
	{
		return;
	}

	if (s_lastBoundTexture == texture)
	{
		s_lastBoundTexture = (TextureID)-1;
	}
	glDeleteTextures(1, &texture);
}

// CPU-decoded movie pixels have their first row at the top. Draw into the
// main target so filters and deterministic captures use the same frame.
void NativeRenderer_PresentStreamingTexture(TextureID texture, int contentHeight, int displayHeight)
{
	static const char *source =
		"#ifdef VERTEX\nattribute vec2 a_position; varying vec2 v_uv;\n"
		"void main(){ v_uv=vec2(a_position.x*.5+.5,.5-a_position.y*.5); gl_Position=vec4(a_position,0.,1.); }\n"
		"#endif\n#ifdef FRAGMENT\nvarying vec2 v_uv; uniform sampler2D s_texture;\n"
		"void main(){ fragColor=texture2D(s_texture,v_uv); }\n#endif\n";
	if (!texture || contentHeight <= 0 || displayHeight < contentHeight || s_presentViewport.w <= 0 || s_presentViewport.h <= 0) return;
	if (!s_streamingPresentShader) s_streamingPresentShader = NativeRenderer_Shader_Compile(source, false);
	if (!s_streamingPresentShader) return;
	NativeRenderer_SetScissorState(0);
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
	NativeRenderer_SetBlendMode(BM_NONE);
	const GLboolean stencil = glIsEnabled(GL_STENCIL_TEST);
	glDisable(GL_STENCIL_TEST);
	glBindFramebuffer(GL_FRAMEBUFFER, s_mainRenderTarget.framebuffer);
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	int width = s_mainRenderTarget.width, height = s_mainRenderTarget.height;
	// Scrapbook is authored for a 4:3 display, irrespective of the race FOV.
	int fitW, fitH;
	Widescreen_LetterboxViewport(s_presentViewport.w, s_presentViewport.h, 4, 3, &fitW, &fitH);
	const int w = (int)((int64_t)width * fitW / s_presentViewport.w);
	const int h = (int)((int64_t)height * fitH * contentHeight / ((int64_t)s_presentViewport.h * displayHeight));
	NativeRenderer_SetViewPort((width - w) / 2, (height - h) / 2, w, h);
	glUseProgram(s_streamingPresentShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, texture);
	glUniform1i(glGetUniformLocation(s_streamingPresentShader, "s_texture"), 0);
	glBindVertexArray(s_vramQuadVAO);
	NativeRenderer_DrawTriangles(0, 2);
	glBindVertexArray(0);
	if (stencil) glEnable(GL_STENCIL_TEST);
	s_previousShader = (ShaderID)-1;
	s_lastBoundTexture = (TextureID)-1;
	NativeRenderer_PresentMainRenderTarget();
}
