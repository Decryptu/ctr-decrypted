/*
 * Derived from REDRIVER2/PsyCross MIT source:
 * externals/PsyCross/src/gpu/PsyX_GPU.cpp
 * See THIRD_PARTY_NOTICES.md for copyright and license details.
 */

#include <macros.h>
#include "platform/native_gpu.h"
#include "platform/native_sanity_recolour.h"

#include <platform.h>

#include <SDL3/SDL.h>

#include "platform/native_gpu_split_budget_logic.h"
#include "platform/native_gpu_vertex_budget_logic.h"
#include "platform/native_log.h"
#include "platform/native_perf.h"
#include "platform/native_renderer.h"
#include "platform/native_pgxp.h"
#include "platform/native_dev.h"
#include <widescreen.h>

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void Platform_PollHostEvents(void);
extern int g_cfg_bilinearFiltering;
extern int g_dbg_emulatorPaused;
extern int g_dbg_polygonSelected;

#define NATIVE_GPU_LOG(fmt, ...)   Platform_Log("[CTR GPU] " fmt, __VA_ARGS__)
#define NATIVE_GPU_ERROR(fmt, ...) Platform_LogError("[CTR GPU] [%s] - " fmt, __func__, __VA_ARGS__)

// NOTE(aalhendi): Little-endian tag `CTRG` = CTR native GPU snapshot.
#define NATIVE_GPU_STATE_MAGIC     0x47525443
#define NATIVE_GPU_STATE_VERSION   1

#define GET_TPAGE_BLEND(tpage)     ((BlendMode)(((tpage >> 5) & 3) + 1))

#define GET_TPAGE_DITHER(tpage)    ((tpage >> 9) & 0x1)

#define GET_CLUT_X(clut)           ((clut & 0x3F) << 4)
#define GET_CLUT_Y(clut)           (clut >> 6)

internal TexFormat GetTPageFormat(int tpage)
{
	const int mode = (tpage >> 7) & 0x3;

	// NOTE(aalhendi): ctr-native local divergence from upstream PsyCross. PS1
	// mode 3 is reserved; TF_32_BIT_RGBA is only for explicit native override
	// textures, not raw retail TPAGE mode bits.
	return mode == 3 ? TF_16_BIT : (TexFormat)mode;
}

internal short GetTPageBase(int tpage)
{
	const u16 page = (u16)tpage;

	// NOTE(aalhendi): ctr-native local divergence for CTR retail emitters. The
	// shader wants xPage + yPage * 16, not raw draw-mode bits.
	return (s16)((page & 0xf) | ((page & 0x10) ? 0x10 : 0));
}

internal s16 NativeGpu_SignExtend11(u32 value)
{
	value &= 0x7ff;
	return (s16)((value ^ 0x400) - 0x400);
}

DISPENV activeDispEnv;
DRAWENV activeDrawEnv;
int g_GPUDisabledState = 0;

typedef struct
{
	DRAWENV drawenv;
	DISPENV dispenv;

	BlendMode blendMode;

	TexFormat texFormat;
	TextureID textureId;

	int drawPrimMode;
	bool psxTexturedSemiTrans;
	bool psxTextureOutputSTP;
	bool psxDrawMaskSet;
	NativeDepthMode depthMode;
	bool level;                 // the level's own polygons
	bool levelBlended;          // a depth-tested level's translucent ones, drawn after its last level split
	bool levelAdditiveDeferred; // retail additive texels drawn in a later depth-tested pass
	bool levelDepthPrepass;
	bool worldInstance;
	bool splitInstance;

	int startVertex;
	int numVerts;

	const char *debugText;
} GPUDrawSplit;

#define MAX_DRAW_SPLITS 4096
// Runs of primitives per frame: two water buckets for each of up to four
// viewports, each viewport's near-plane clipped faces, or 3D instances,
// one run per instance drawn (adjacent ones merge).
#define NATIVE_GPU_MAX_LEVEL_RUNS 512

// Runs the level renderer reports in the frame whose level range was cleared
// last, per double buffer; adjacent runs merge.
typedef struct
{
	int count[2];
	const u8 *start[2][NATIVE_GPU_MAX_LEVEL_RUNS];
	const u8 *end[2][NATIVE_GPU_MAX_LEVEL_RUNS];
} NativeGpuLevelRuns;

typedef struct
{
	const char *currentSplitDebugText;
	TextureID overrideTexture;
	int overrideTextureWidth;
	int overrideTextureHeight;

	// AP sideloaded texture: opted into per-primitive via AP_TPAGE_SIDELOAD_BIT
	// rather than globally, so retail draws are untouched.
	TextureID apSideloadTexture;
	int apSideloadWidth;
	int apSideloadHeight;
	TextureID trialLetterTexture;
	int trialLetterWidth;
	int trialLetterHeight;
	TextureID timeCrateTexture;
	int timeCrateWidth;
	int timeCrateHeight;
	// The racer VRAM bank, sampled by primitives tagged NATIVE_TPAGE_RACER_BANK.
	TextureID racerBankTexture;
	TextureID relicTextures[AP_RELIC_TEXTURE_PAGES];

	int drawPrimMode;
	bool psxDrawMaskSet;
	bool framebufferFeedbackRunActive;
	// The packet being parsed lies in a level primitive run (levelPrimStart/
	// levelPrimEnd, per double buffer; see NativeGpu_SetLevelPrimRange).
	bool levelPrim;
	const u8 *levelPrimStart[2];
	const u8 *levelPrimEnd[2];
	// The level's water runs inside it (NativeGpu_AddLevelWaterRange) and its
	// near-plane clipped faces (NativeGpu_AddLevelClippedRange).
	bool levelWater;
	bool levelClipped;
	bool levelDepthTested; // NativeGpu_SetLevelDepthTested
	bool characterPreviewPrim;
	bool worldInstancePrim;
	bool splitInstancePrim;
	int levelRunDb;
	NativeGpuLevelRuns water;
	NativeGpuLevelRuns clipped;
	NativeGpuLevelRuns characterPreviews;
	NativeGpuLevelRuns splitInstances;
	// NativeGpu_AddMoverRange, by the instance's depth shift: 0, 2 (near), -2 (DRAW_HUGE)
	NativeGpuLevelRuns movers[3];
	// NativeGpu_AddWorldInstanceRange, by the instance's depth shift: 0, 2 (near), -2 (DRAW_HUGE)
	NativeGpuLevelRuns worldInstances[3];

	// Slack past the uploaded capacity takes the writes of a primitive that
	// does not fit; ParsePrimitive then drops it (see the budget header).
	GrVertex vertexBuffer[MAX_VERTEX_BUFFER_SIZE + NATIVE_GPU_MAX_PRIMITIVE_VERTICES];
	GPUDrawSplit splits[MAX_DRAW_SPLITS];
	int vertexIndex;
	int splitIndex;
	NativeGpuVertexOverflow vertexOverflow;
	NativeGpuSplitOverflow splitOverflow;
} NativeGpuState;

global_variable NativeGpuState s_gpu;

struct NativeGpuSnapshot
{
	u32 magic;
	u32 version;
	u32 size;
	DRAWENV drawEnv;
	DISPENV dispEnv;
	s32 gpuDisabledState;
	s32 psxDrawMaskSet;
	u16 vram[VRAM_WIDTH * VRAM_HEIGHT];
};

int NativeGpu_HasPendingSplits(void)
{
	return s_gpu.splitIndex > 0;
}

// The AP sideload slot. Unlike overrideTexture this is NOT a mode switch: it
// only supplies the texture that prims carrying AP_TPAGE_SIDELOAD_BIT sample,
// so it can be registered once and left alone. Nothing retail can opt in.
void NativeGpu_SetSideloadTexture(unsigned int texture, int width, int height)
{
	s_gpu.apSideloadTexture = (TextureID)texture;
	s_gpu.apSideloadWidth = width;
	s_gpu.apSideloadHeight = height;
}

void NativeGpu_SetRacerBankTexture(unsigned int texture)
{
	s_gpu.racerBankTexture = (TextureID)texture;
}

void NativeGpu_SetTrialLetterTexture(unsigned int texture, int width, int height)
{
	s_gpu.trialLetterTexture = (TextureID)texture;
	s_gpu.trialLetterWidth = width;
	s_gpu.trialLetterHeight = height;
}

void NativeGpu_SetTimeCrateTexture(unsigned int texture, int width, int height)
{
	s_gpu.timeCrateTexture = (TextureID)texture;
	s_gpu.timeCrateWidth = width;
	s_gpu.timeCrateHeight = height;
}

void NativeGpu_SetRelicTexture(unsigned page, unsigned int texture)
{
	if (page >= 1 && page <= AP_RELIC_TEXTURE_PAGES)
		s_gpu.relicTextures[page - 1] = (TextureID)texture;
}

void ClearSplits(void)
{
	s_gpu.currentSplitDebugText = NULL;
	s_gpu.vertexIndex = 0;
	s_gpu.splitIndex = 0;
	s_gpu.splits[0].texFormat = (TexFormat)0xFFFF;
	s_gpu.splits[0].psxTexturedSemiTrans = false;
	s_gpu.splits[0].psxTextureOutputSTP = false;
	s_gpu.splits[0].psxDrawMaskSet = false;
	s_gpu.splits[0].depthMode = NATIVE_DEPTH_OFF;
	s_gpu.splits[0].levelAdditiveDeferred = false;
	s_gpu.splits[0].splitInstance = false;
	s_gpu.framebufferFeedbackRunActive = false;
}

void NativeGpu_SetLevelPrimRange(int db, const void *start, const void *end)
{
	if ((db < 0) || (db > 1))
	{
		return;
	}

	s_gpu.levelPrimStart[db] = (const u8 *)start;
	s_gpu.levelPrimEnd[db] = (const u8 *)end;

	// The arena reset: this frame's primitive runs follow.
	if (start == NULL)
	{
		s_gpu.levelRunDb = db;
		s_gpu.water.count[db] = 0;
		s_gpu.clipped.count[db] = 0;
		s_gpu.characterPreviews.count[db] = 0;
		s_gpu.splitInstances.count[db] = 0;
		for (int i = 0; i < 3; i++)
		{
			s_gpu.movers[i].count[db] = 0;
			s_gpu.worldInstances[i].count[db] = 0;
		}
	}
}

void NativeGpu_SetLevelDepthTested(int depthTested)
{
	s_gpu.levelDepthTested = depthTested != 0;
}

// A run past NATIVE_GPU_MAX_LEVEL_RUNS (more than viewports allow) is not kept,
// and its primitives are drawn as if outside any run.
internal void NativeGpu_AddLevelRun(NativeGpuLevelRuns *runs, const void *start, const void *end)
{
	const int db = s_gpu.levelRunDb;
	int count = runs->count[db];

	if ((const u8 *)end <= (const u8 *)start)
	{
		return;
	}

	if ((count > 0) && (runs->end[db][count - 1] == (const u8 *)start))
	{
		runs->end[db][count - 1] = (const u8 *)end;
		return;
	}

	if (count >= NATIVE_GPU_MAX_LEVEL_RUNS)
	{
		return;
	}

	runs->start[db][count] = (const u8 *)start;
	runs->end[db][count] = (const u8 *)end;
	runs->count[db] = count + 1;
}

internal bool NativeGpu_InLevelRun(const NativeGpuLevelRuns *runs, const u8 *packet)
{
	for (int db = 0; db < 2; db++)
	{
		for (int i = 0; i < runs->count[db]; i++)
		{
			if ((packet >= runs->start[db][i]) && (packet < runs->end[db][i]))
			{
				return true;
			}
		}
	}

	return false;
}

void NativeGpu_AddLevelWaterRange(const void *start, const void *end)
{
	NativeGpu_AddLevelRun(&s_gpu.water, start, end);
}

void NativeGpu_AddLevelClippedRange(const void *start, const void *end)
{
	NativeGpu_AddLevelRun(&s_gpu.clipped, start, end);
}

void NativeGpu_AddCharacterPreviewRange(const void *start, const void *end)
{
	NativeGpu_AddLevelRun(&s_gpu.characterPreviews, start, end);
}

void NativeGpu_AddSplitInstanceRange(const void *start, const void *end)
{
	NativeGpu_AddLevelRun(&s_gpu.splitInstances, start, end);
}

internal int NativeGpu_MoverRunsOfShift(int depthShift)
{
	return (depthShift > 0) ? 1 : (depthShift < 0) ? 2 : 0;
}

void NativeGpu_AddMoverRange(const void *start, const void *end, int depthShift)
{
	NativeGpu_AddLevelRun(&s_gpu.movers[NativeGpu_MoverRunsOfShift(depthShift)], start, end);
}

void NativeGpu_AddWorldInstanceRange(const void *start, const void *end, int depthShift)
{
	NativeGpu_AddLevelRun(&s_gpu.worldInstances[NativeGpu_MoverRunsOfShift(depthShift)], start, end);
}

// What a mover primitive's depths are multiplied by to be the level's, or 0 when
// the packet is not a depth-tested level's mover's.
internal float NativeGpu_MoverDepthScale(const u8 *packet)
{
	static const float scale[3] = {1.0f, 0.25f, 4.0f};

	if (!s_gpu.levelDepthTested)
	{
		return 0.0f;
	}
	for (int i = 0; i < 3; i++)
	{
		if (NativeGpu_InLevelRun(&s_gpu.movers[i], packet))
		{
			return scale[i];
		}
	}
	return 0.0f;
}

// What a 3D world instance's depths are multiplied by to be in world units,
// or 0 when the packet is not a tracked world instance.
internal float NativeGpu_WorldInstanceDepthScale(const u8 *packet)
{
	static const float scale[3] = {1.0f, 0.25f, 4.0f};

	for (int i = 0; i < 3; i++)
	{
		if (NativeGpu_InLevelRun(&s_gpu.worldInstances[i], packet))
		{
			return scale[i];
		}
	}
	return 0.0f;
}

internal bool NativeGpu_IsLevelPrim(const u8 *packet)
{
	// A depth-tested level's movers test and write depth as its own polygons do
	if (NativeGpu_MoverDepthScale(packet) != 0.0f)
	{
		return true;
	}
	for (int i = 0; i < 2; i++)
	{
		if ((packet >= s_gpu.levelPrimStart[i]) && (packet < s_gpu.levelPrimEnd[i]))
		{
			return true;
		}
	}

	return false;
}

// With PGXP depth, opaque level texels test per pixel. The ordering table
// sorts whole blocks, so a distant face can otherwise paint over a nearer one.
// Water tests without writing. Other retail translucency keeps its blend order
// because some art depends on it (for example the cave walls in Adventure).
internal NativeDepthMode NativeGpu_PrimDepthMode(void)
{
	if ((!s_gpu.levelPrim && !s_gpu.worldInstancePrim && !s_gpu.characterPreviewPrim) || !NATIVE_PGXP_TEXTURES_ACTIVE() || NativeDev_NoLevelDepth())
	{
		return NATIVE_DEPTH_OFF;
	}

	if (s_gpu.levelWater)
	{
		return NATIVE_DEPTH_TEST;
	}

	return NATIVE_DEPTH_TEST_WRITE;
}

// A polygon without usable PGXP depth falls back to ordering-table order.
// Retail faces leave the known depth intact so later faces still test against it.
internal void NativeGpu_KeepDepthlessPolygonInOrder(void)
{
	GPUDrawSplit *curSplit = &s_gpu.splits[s_gpu.splitIndex];

	if ((curSplit->depthMode != NATIVE_DEPTH_TEST_WRITE) || (s_gpu.vertexBuffer[s_gpu.vertexIndex].w > 0.0f) ||
	    NativeGpuSplitBudget_IsFull(s_gpu.splitIndex, MAX_DRAW_SPLITS))
	{
		return;
	}

	curSplit->numVerts = s_gpu.vertexIndex - curSplit->startVertex;
	GPUDrawSplit *split = &s_gpu.splits[++s_gpu.splitIndex];
	*split = *curSplit;
	split->depthMode = (s_gpu.levelPrim && s_gpu.levelDepthTested) ? NATIVE_DEPTH_WRITE : NATIVE_DEPTH_OFF;
	split->levelDepthPrepass = false;
	split->levelAdditiveDeferred = false;
	split->startVertex = s_gpu.vertexIndex;
	split->numVerts = 0;
}

int NativeGpu_GetStateSize(void)
{
	return (int)sizeof(struct NativeGpuSnapshot);
}

int NativeGpu_CaptureState(void *dst, int dstSize)
{
	struct NativeGpuSnapshot *snapshot = (struct NativeGpuSnapshot *)dst;

	if ((dst == NULL) || (dstSize < (int)sizeof(*snapshot)))
	{
		return 0;
	}
	if (NativeRenderer_GetVRAMStateSize() != (int)sizeof(snapshot->vram))
	{
		return 0;
	}

	memset(snapshot, 0, sizeof(*snapshot));
	snapshot->magic = NATIVE_GPU_STATE_MAGIC;
	snapshot->version = NATIVE_GPU_STATE_VERSION;
	snapshot->size = sizeof(*snapshot);
	snapshot->drawEnv = activeDrawEnv;
	snapshot->dispEnv = activeDispEnv;
	snapshot->gpuDisabledState = g_GPUDisabledState;
	snapshot->psxDrawMaskSet = s_gpu.psxDrawMaskSet;

	return NativeRenderer_CaptureVRAMState(snapshot->vram, sizeof(snapshot->vram));
}

int NativeGpu_RestoreState(const void *src, int srcSize)
{
	const struct NativeGpuSnapshot *snapshot = (const struct NativeGpuSnapshot *)src;

	if ((src == NULL) || (srcSize < (int)sizeof(*snapshot)))
	{
		return 0;
	}
	if ((snapshot->magic != NATIVE_GPU_STATE_MAGIC) || (snapshot->version != NATIVE_GPU_STATE_VERSION) || (snapshot->size != sizeof(*snapshot)))
	{
		return 0;
	}
	if ((snapshot->gpuDisabledState < 0) || (snapshot->gpuDisabledState > 1) || (snapshot->psxDrawMaskSet < 0) || (snapshot->psxDrawMaskSet > 1))
	{
		return 0;
	}
	if (NativeRenderer_GetVRAMStateSize() != (int)sizeof(snapshot->vram))
	{
		return 0;
	}
	if (!NativeRenderer_RestoreVRAMState(snapshot->vram, sizeof(snapshot->vram)))
	{
		return 0;
	}

	activeDrawEnv = snapshot->drawEnv;
	activeDispEnv = snapshot->dispEnv;
	g_GPUDisabledState = snapshot->gpuDisabledState;
	s_gpu.psxDrawMaskSet = snapshot->psxDrawMaskSet;
	ClearSplits();
	return 1;
}

internal void DrawEnvDimensionsInt(int *width, int *height)
{
	if (activeDrawEnv.dfe)
	{
		*width = activeDispEnv.disp.w;
		*height = activeDispEnv.disp.h;
	}
	else
	{
		*width = activeDrawEnv.clip.w;
		*height = activeDrawEnv.clip.h;
	}
}

void DrawEnvOffset(float *ofsX, float *ofsY)
{
	if (activeDrawEnv.dfe)
	{
		int w, h;
		DrawEnvDimensionsInt(&w, &h);

		if (w <= 0)
		{
			w = 1;
		}

		// NOTE(aalhendi): Convert PS1 VRAM-page draw offsets into display-relative host-screen offsets.
		// CTR alternates draw pages at y=0 and y=0x128; using raw modulo VRAM offsets shifts every other native frame vertically.
		*ofsX = activeDrawEnv.ofs[0] - activeDispEnv.disp.x;
		*ofsY = activeDrawEnv.ofs[1] - activeDispEnv.disp.y;
	}
	else
	{
		*ofsX = activeDrawEnv.ofs[0] - activeDrawEnv.clip.x;
		*ofsY = activeDrawEnv.ofs[1] - activeDrawEnv.clip.y;
	}
}

void LineSwapSourceVerts(VERTTYPE **p0, VERTTYPE **p1, u8 **c0, u8 **c1)
{
	// swap line coordinates for left-to-right and up-to-bottom direction
	if (((*p0)[0] > (*p1)[0]) || ((*p0)[1] > (*p1)[1] && (*p0)[0] == (*p1)[0]))
	{
		VERTTYPE *tmp = *p0;
		*p0 = *p1;
		*p1 = tmp;

		u8 *tmpCol = *c0;
		*c0 = *c1;
		*c1 = tmpCol;
	}
}

void MakeLineArray(GrVertex *vertex, VERTTYPE *p0, VERTTYPE *p1)
{
	const VERTTYPE dx = p1[0] - p0[0];
	const VERTTYPE dy = p1[1] - p0[1];

	float ofsX, ofsY;
	DrawEnvOffset(&ofsX, &ofsY);

	memset(vertex, 0, sizeof(GrVertex) * 4);

	if (dx > abs((s16)dy))
	{ // horizontal
		vertex[0].x = p0[0] + ofsX;
		vertex[0].y = p0[1] + ofsY;

		vertex[1].x = p1[0] + ofsX + 1;
		vertex[1].y = p1[1] + ofsY;

		vertex[2].x = vertex[1].x;
		vertex[2].y = vertex[1].y + 1;

		vertex[3].x = vertex[0].x;
		vertex[3].y = vertex[0].y + 1;
	}
	else
	{ // vertical
		vertex[0].x = p0[0] + ofsX;
		vertex[0].y = p0[1] + ofsY;

		vertex[1].x = p1[0] + ofsX;
		vertex[1].y = p1[1] + ofsY + 1;

		vertex[2].x = vertex[1].x + 1;
		vertex[2].y = vertex[1].y;

		vertex[3].x = vertex[0].x + 1;
		vertex[3].y = vertex[0].y;
	} // TODO diagonal line alignment
}

// CTR_PGXP_DEBUG=1 tints polygons by how many vertices PGXP recovered:
// red = some, blue = none, untinted = all (green = all, but drawn at retail
// positions during the CTR_PGXP_DEBUG=2 comparison phase). See docs/PGXP.md.
static int s_pgxpDebug = -1;
static GrVertex *s_pgxpDebugVertex;
static int s_pgxpDebugState;

// CTR_PGXP_DEBUG=4: level geometry tinted by the overlay 226 bucket that
// emitted it (index into sDrawLevelOvr1PBuckets, 11 = near-plane clipped).
static const u8 s_pgxpBucketTint[12][3] = {
	{255, 80, 80}, {255, 80, 80},   // 4x4 (nearest)
	{255, 255, 0}, {255, 255, 0},   // dynamic
	{0, 255, 0}, {0, 255, 0},       // 4x2
	{0, 255, 255}, {0, 255, 255},   // 4x1 (low LOD)
	{160, 160, 255}, {160, 160, 255}, // water
	{255, 140, 0},                  // full dynamic
	{255, 255, 255},                // clipped
};

static void NativeGpu_PgxpDebugTint(GrVertex *vertex, int n)
{
	if (vertex != s_pgxpDebugVertex || s_pgxpDebugState == 0)
		return;
	for (int i = 0; i < n; i++)
	{
		if (s_pgxpDebugState >= 100)
		{
			const u8 *tint = s_pgxpBucketTint[s_pgxpDebugState - 100];
			vertex[i].r = tint[0];
			vertex[i].g = tint[1];
			vertex[i].b = tint[2];
			continue;
		}
		vertex[i].r = (s_pgxpDebugState == 1) ? 255 : 0;
		vertex[i].g = (s_pgxpDebugState == 3) ? 255 : 0;
		vertex[i].b = (s_pgxpDebugState == 2) ? 255 : 0;
	}
	s_pgxpDebugVertex = NULL;
}

static void NativeGpu_ApplyPgxp(GrVertex *vertex, VERTTYPE *const *points, int count, float ofsX, float ofsY)
{
	if (!NATIVE_PGXP_ACTIVE())
		return;
	if (s_pgxpDebug < 0)
	{
		const char *env = getenv("CTR_PGXP_DEBUG");
		s_pgxpDebug = (env != NULL) ? atoi(env) : 0;
	}
	// CTR_PGXP_DEBUG=2 also alternates with retail positions every 2.5 s
	// (lookups still run, so the tint stays), to compare both in one run.
	// CTR_PGXP_DEBUG=3 draws retail all the time (tint unchanged): a baseline
	// for tools/decrypted/find_holes.py.
	const int retailPhase = ((s_pgxpDebug == 2) && ((SDL_GetTicks() / 2500) & 1)) || (s_pgxpDebug == 3);
	float depth[4];
	int recovered = 0;
	int hit = 0;
	const int preciseGeometry = NATIVE_PGXP_GEOMETRY_ACTIVE() && !retailPhase;
	int perspective = NATIVE_PGXP_TEXTURES_ACTIVE() && !retailPhase;
	for (int i = 0; i < count; i++)
	{
		NativePgxpVertex precise;
		const u32 sxy = (u16)points[i][0] | ((u32)(u16)points[i][1] << 16);
		if (NativePgxp_Lookup(points[i], sxy, &precise))
		{
			if (preciseGeometry)
			{
				// Keep precise shared corners even on partially matched polygons.
				vertex[i].x = precise.x + ofsX;
				vertex[i].y = precise.y + ofsY;
			}
			depth[i] = precise.w;
			recovered++;
			hit |= 1 << i;
			perspective &= precise.w >= 64.0f && isfinite(precise.w);
		}
		else
		{
			perspective = 0;
		}
	}
	if (perspective && recovered == count)
	{
		for (int i = 0; i < count; i++)
			vertex[i].w = depth[i];
	}
	FILE *dump = NativeDev_DumpFile();
	if (dump != NULL)
	{
		// tag, count, then per vertex: retail x y, drawn x y (draw offset
		// removed), precise depth (-1 when the lookup missed), then the
		// stage or instance that drew it, if it was named
		fprintf(dump, "%d %d", NativeDev_PrimTag(points[0]), count);
		for (int i = 0; i < count; i++)
			fprintf(dump, " %d %d %.4f %.4f %.4f", points[i][0], points[i][1], vertex[i].x - ofsX, vertex[i].y - ofsY,
			        (hit & (1 << i)) ? depth[i] : -1.0f);
		const char *name = NativeDev_PrimName(points[0]);
		if (name != NULL)
			fprintf(dump, " @%s", name);
		fprintf(dump, "\n");
	}
	if (s_pgxpDebug)
	{
		s_pgxpDebugVertex = vertex;
		s_pgxpDebugState = (recovered == count) ? ((retailPhase && s_pgxpDebug == 2) ? 3 : 0) : (recovered > 0 ? 1 : 2);
		const int tag = (s_pgxpDebug == 4) ? NativeDev_PrimTag(points[0]) : -1;
		if (tag >= 0 && tag < 12)
			s_pgxpDebugState = 100 + tag;
	}
}

void MakeVertexTriangle(GrVertex *vertex, VERTTYPE *p0, VERTTYPE *p1, VERTTYPE *p2, bool textured)
{
	assert(p0);
	assert(p1);
	assert(p2);

	float ofsX, ofsY;
	DrawEnvOffset(&ofsX, &ofsY);

	memset(vertex, 0, sizeof(GrVertex) * 3);

	vertex[0].x = p0[0] + ofsX;
	vertex[0].y = p0[1] + ofsY;

	vertex[1].x = p1[0] + ofsX;
	vertex[1].y = p1[1] + ofsY;

	vertex[2].x = p2[0] + ofsX;
	vertex[2].y = p2[1] + ofsY;
	if (NATIVE_PGXP_GEOMETRY_ACTIVE() || ((textured || s_gpu.levelPrim || s_gpu.worldInstancePrim || s_gpu.characterPreviewPrim) && NATIVE_PGXP_TEXTURES_ACTIVE()))
	{
		VERTTYPE *points[3] = {p0, p1, p2};
		NativeGpu_ApplyPgxp(vertex, points, 3, ofsX, ofsY);
	}
}

void MakeVertexQuad(GrVertex *vertex, VERTTYPE *p0, VERTTYPE *p1, VERTTYPE *p2, VERTTYPE *p3, bool textured)
{
	assert(p0);
	assert(p1);
	assert(p2);
	assert(p3);

	float ofsX, ofsY;
	DrawEnvOffset(&ofsX, &ofsY);

	memset(vertex, 0, sizeof(GrVertex) * 4);

	vertex[0].x = p0[0] + ofsX;
	vertex[0].y = p0[1] + ofsY;

	vertex[1].x = p1[0] + ofsX;
	vertex[1].y = p1[1] + ofsY;

	vertex[2].x = p2[0] + ofsX;
	vertex[2].y = p2[1] + ofsY;

	vertex[3].x = p3[0] + ofsX;
	vertex[3].y = p3[1] + ofsY;
	if (NATIVE_PGXP_GEOMETRY_ACTIVE() || ((textured || s_gpu.levelPrim || s_gpu.worldInstancePrim || s_gpu.characterPreviewPrim) && NATIVE_PGXP_TEXTURES_ACTIVE()))
	{
		VERTTYPE *points[4] = {p0, p1, p2, p3};
		NativeGpu_ApplyPgxp(vertex, points, 4, ofsX, ofsY);
	}
}

void MakeVertexRect(GrVertex *vertex, VERTTYPE *p0, s16 w, s16 h)
{
	assert(p0);

	float ofsX, ofsY;
	DrawEnvOffset(&ofsX, &ofsY);

	memset(vertex, 0, sizeof(GrVertex) * 4);

	vertex[0].x = p0[0] + ofsX;
	vertex[0].y = p0[1] + ofsY;

	vertex[1].x = vertex[0].x;
	vertex[1].y = vertex[0].y + h;

	vertex[2].x = vertex[0].x + w;
	vertex[2].y = vertex[0].y + h;

	vertex[3].x = vertex[0].x + w;
	vertex[3].y = vertex[0].y;
}

// Store the polygon's texel bounds on every vertex (see GrVertex::uMin).
static void NativeGpu_SetUvLimits(GrVertex *vertex, int count)
{
	u8 uMin = vertex[0].u, vMin = vertex[0].v, uMax = vertex[0].u, vMax = vertex[0].v;
	for (int i = 1; i < count; i++)
	{
		if (vertex[i].u < uMin) uMin = vertex[i].u;
		if (vertex[i].u > uMax) uMax = vertex[i].u;
		if (vertex[i].v < vMin) vMin = vertex[i].v;
		if (vertex[i].v > vMax) vMax = vertex[i].v;
	}
	for (int i = 0; i < count; i++)
	{
		vertex[i].uMin = uMin;
		vertex[i].vMin = vMin;
		vertex[i].uMax = uMax;
		vertex[i].vMax = vMax;
	}
}

// CTR_DEV_DUMP_FRAME: a "T" line after a textured polygon's vertex line, with
// its texture page, CLUT and each vertex's UV.
static void NativeGpu_DumpTexcoords(const GrVertex *vertex, int count, s16 page, s16 clut)
{
	FILE *dump = NativeDev_DumpFile();
	if (dump == NULL)
		return;
	fprintf(dump, "T %04x %04x", (u16)page, (u16)clut);
	for (int i = 0; i < count; i++)
		fprintf(dump, " %d %d", vertex[i].u, vertex[i].v);
	fprintf(dump, "\n");
}

void MakeTexcoordQuad(GrVertex *vertex, u8 *uv0, u8 *uv1, u8 *uv2, u8 *uv3, s16 page, s16 clut, u8 dither)
{
	for (int i = 0; i < 4; ++i) vertex[i]._p0 = NativeSanityDecodeTag((u16)page);

	assert(uv0);
	assert(uv1);
	assert(uv2);
	assert(uv3);

	const u8 bright = 2;
	const short texPage = GetTPageBase(page);

	vertex[0].u = uv0[0];
	vertex[0].v = uv0[1];
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = texPage;
	vertex[0].clut = clut;

	vertex[1].u = uv1[0];
	vertex[1].v = uv1[1];
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = texPage;
	vertex[1].clut = clut;

	vertex[2].u = uv2[0];
	vertex[2].v = uv2[1];
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = texPage;
	vertex[2].clut = clut;

	vertex[3].u = uv3[0];
	vertex[3].v = uv3[1];
	vertex[3].bright = bright;
	vertex[3].dither = dither;
	vertex[3].page = texPage;
	vertex[3].clut = clut;

	// AP's RGBA sideload uses UVs as direct atlas texel coordinates. The native
	// shader also adds tcx/tcy * 0.5; those auxiliary fields are otherwise left
	// as stale vertex-buffer contents here, which magnifies/crops the AP art in
	// a run-dependent way. Retail texture paths retain their existing behavior.
	if ((((u16)page & AP_TPAGE_SIDELOAD_MASK) != 0) && (((u16)page & AP_TPAGE_SIDELOAD_MASK) != NATIVE_TPAGE_RACER_BANK))
	{
		int i;
		for (i = 0; i < 4; i++)
		{
			vertex[i].tcx = 0;
			vertex[i].tcy = 0;
		}
	}
	NativeGpu_SetUvLimits(vertex, 4);
	NativeGpu_DumpTexcoords(vertex, 4, page, clut);
	/*
	if (g_cfg_bilinearFiltering)
	{
	    vertex[0].tcx = -1;
	    vertex[0].tcy = -1;

	    vertex[1].tcx = -1;
	    vertex[1].tcy = -1;

	    vertex[2].tcx = -1;
	    vertex[2].tcy = -1;

	    vertex[3].tcx = -1;
	    vertex[3].tcy = -1;
	}*/
}

void MakeTexcoordTriangle(GrVertex *vertex, u8 *uv0, u8 *uv1, u8 *uv2, s16 page, s16 clut, u8 dither)
{
	for (int i = 0; i < 3; ++i) vertex[i]._p0 = NativeSanityDecodeTag((u16)page);

	assert(uv0);
	assert(uv1);
	assert(uv2);

	const u8 bright = 2;
	const short texPage = GetTPageBase(page);

	vertex[0].u = uv0[0];
	vertex[0].v = uv0[1];
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = texPage;
	vertex[0].clut = clut;

	vertex[1].u = uv1[0];
	vertex[1].v = uv1[1];
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = texPage;
	vertex[1].clut = clut;

	vertex[2].u = uv2[0];
	vertex[2].v = uv2[1];
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = texPage;
	vertex[2].clut = clut;

	// See MakeTexcoordQuad: sideload UVs must not inherit auxiliary offsets from
	// an earlier primitive that occupied these vertex-buffer slots.
	if ((((u16)page & AP_TPAGE_SIDELOAD_MASK) != 0) && (((u16)page & AP_TPAGE_SIDELOAD_MASK) != NATIVE_TPAGE_RACER_BANK))
	{
		int i;
		for (i = 0; i < 3; i++)
		{
			vertex[i].tcx = 0;
			vertex[i].tcy = 0;
		}
	}
	NativeGpu_SetUvLimits(vertex, 3);
	NativeGpu_DumpTexcoords(vertex, 3, page, clut);
	/*
	if (g_cfg_bilinearFiltering)
	{
	    vertex[0].tcx = -1;
	    vertex[0].tcy = -1;

	    vertex[1].tcx = -1;
	    vertex[1].tcy = -1;

	    vertex[2].tcx = -1;
	    vertex[2].tcy = -1;

	    vertex[3].tcx = -1;
	    vertex[3].tcy = -1;
	}*/
}

void MakeTexcoordRect(GrVertex *vertex, u8 *uv, s16 page, s16 clut, s16 w, s16 h)
{
	for (int i = 0; i < 4; ++i) vertex[i]._p0 = NativeSanityDecodeTag((u16)page);

	assert(uv);

	// sim overflow
	if ((int)uv[0] + w > 255)
	{
		w = 255 - uv[0];
	}
	if ((int)uv[1] + h > 255)
	{
		h = 255 - uv[1];
	}

	const u8 bright = 2;
	const u8 dither = 0;
	const short texPage = GetTPageBase(page);

	vertex[0].u = uv[0];
	vertex[0].v = uv[1];
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = texPage;
	vertex[0].clut = clut;

	vertex[1].u = uv[0];
	vertex[1].v = uv[1] + h;
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = texPage;
	vertex[1].clut = clut;

	vertex[2].u = uv[0] + w;
	vertex[2].v = uv[1] + h;
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = texPage;
	vertex[2].clut = clut;

	vertex[3].u = uv[0] + w;
	vertex[3].v = uv[1];
	vertex[3].bright = bright;
	vertex[3].dither = dither;
	vertex[3].page = texPage;
	vertex[3].clut = clut;

	if (g_cfg_bilinearFiltering)
	{
		vertex[0].tcx = -1;
		vertex[0].tcy = -1;

		vertex[1].tcx = -1;
		vertex[1].tcy = -1;

		vertex[2].tcx = -1;
		vertex[2].tcy = -1;

		vertex[3].tcx = -1;
		vertex[3].tcy = -1;
	}
}

void MakeTexcoordLineZero(GrVertex *vertex, u8 dither)
{
	for (int i = 0; i < 4; ++i) vertex[i]._p0 = 0;
	const u8 bright = 1;

	vertex[0].u = 0;
	vertex[0].v = 0;
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = 0;
	vertex[0].clut = 0;

	vertex[1].u = 0;
	vertex[1].v = 0;
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = 0;
	vertex[1].clut = 0;

	vertex[2].u = 0;
	vertex[2].v = 0;
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = 0;
	vertex[2].clut = 0;

	vertex[3].u = 0;
	vertex[3].v = 0;
	vertex[3].bright = bright;
	vertex[3].dither = dither;
	vertex[3].page = 0;
	vertex[3].clut = 0;
}

void MakeTexcoordTriangleZero(GrVertex *vertex, u8 dither)
{
	for (int i = 0; i < 3; ++i) vertex[i]._p0 = 0;

	const u8 bright = 1;

	vertex[0].u = 0;
	vertex[0].v = 0;
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = 0;
	vertex[0].clut = 0;

	vertex[1].u = 0;
	vertex[1].v = 0;
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = 0;
	vertex[1].clut = 0;

	vertex[2].u = 0;
	vertex[2].v = 0;
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = 0;
	vertex[2].clut = 0;
}

void MakeTexcoordQuadZero(GrVertex *vertex, u8 dither)
{
	for (int i = 0; i < 4; ++i) vertex[i]._p0 = 0;

	const u8 bright = 1;

	vertex[0].u = 0;
	vertex[0].v = 0;
	vertex[0].bright = bright;
	vertex[0].dither = dither;
	vertex[0].page = 0;
	vertex[0].clut = 0;

	vertex[1].u = 0;
	vertex[1].v = 0;
	vertex[1].bright = bright;
	vertex[1].dither = dither;
	vertex[1].page = 0;
	vertex[1].clut = 0;

	vertex[2].u = 0;
	vertex[2].v = 0;
	vertex[2].bright = bright;
	vertex[2].dither = dither;
	vertex[2].page = 0;
	vertex[2].clut = 0;

	vertex[3].u = 0;
	vertex[3].v = 0;
	vertex[3].bright = bright;
	vertex[3].dither = dither;
	vertex[3].page = 0;
	vertex[3].clut = 0;
}

// CTR_DEV_DUMP_FRAME: a "C" line after a polygon's vertex line (and its "T"
// line), with each vertex's colour as the GPU blends it (128 is the texture as is).
static void NativeGpu_DumpColours(const GrVertex *vertex, int count)
{
	FILE *dump = NativeDev_DumpFile();
	if (dump == NULL)
		return;
	fprintf(dump, "C");
	for (int i = 0; i < count; i++)
		fprintf(dump, " %d %d %d", vertex[i].r, vertex[i].g, vertex[i].b);
	fprintf(dump, "\n");
}

void MakeColourNoShade(GrVertex *vertex, int n)
{
	--n;
	while (n >= 0)
	{
		vertex[n].r = 128;
		vertex[n].g = 128;
		vertex[n].b = 128;
		vertex[n].a = 255;
		--n;
	}
}

void MakeColourLine(GrVertex *vertex, bool shadeTexOn, u8 *col0, u8 *col1)
{
	if (!shadeTexOn)
	{
		MakeColourNoShade(vertex, 4);
		return;
	}
	assert(col0);
	assert(col1);

	vertex[0].r = col0[0];
	vertex[0].g = col0[1];
	vertex[0].b = col0[2];
	vertex[0].a = 255;

	vertex[1].r = col1[0];
	vertex[1].g = col1[1];
	vertex[1].b = col1[2];
	vertex[1].a = 255;

	vertex[2].r = col1[0];
	vertex[2].g = col1[1];
	vertex[2].b = col1[2];
	vertex[2].a = 255;

	vertex[3].r = col0[0];
	vertex[3].g = col0[1];
	vertex[3].b = col0[2];
	vertex[3].a = 255;
}

void MakeColourTriangle(GrVertex *vertex, bool shadeTexOn, u8 *col0, u8 *col1, u8 *col2)
{
	if (!shadeTexOn)
	{
		MakeColourNoShade(vertex, 3);
		NativeGpu_DumpColours(vertex, 3);
		NativeGpu_PgxpDebugTint(vertex, 3);
		return;
	}

	assert(col0);
	assert(col1);
	assert(col2);

	vertex[0].r = col0[0];
	vertex[0].g = col0[1];
	vertex[0].b = col0[2];
	vertex[0].a = 255;

	vertex[1].r = col1[0];
	vertex[1].g = col1[1];
	vertex[1].b = col1[2];
	vertex[1].a = 255;

	vertex[2].r = col2[0];
	vertex[2].g = col2[1];
	vertex[2].b = col2[2];
	vertex[2].a = 255;
	NativeGpu_DumpColours(vertex, 3);
	NativeGpu_PgxpDebugTint(vertex, 3);
}

void MakeColourQuad(GrVertex *vertex, bool shadeTexOn, u8 *col0, u8 *col1, u8 *col2, u8 *col3)
{
	if (!shadeTexOn)
	{
		MakeColourNoShade(vertex, 4);
		NativeGpu_DumpColours(vertex, 4);
		NativeGpu_PgxpDebugTint(vertex, 4);
		return;
	}

	assert(col0);
	assert(col1);
	assert(col2);
	assert(col3);

	vertex[0].r = col0[0];
	vertex[0].g = col0[1];
	vertex[0].b = col0[2];
	vertex[0].a = 255;

	vertex[1].r = col1[0];
	vertex[1].g = col1[1];
	vertex[1].b = col1[2];
	vertex[1].a = 255;

	vertex[2].r = col2[0];
	vertex[2].g = col2[1];
	vertex[2].b = col2[2];
	vertex[2].a = 255;

	vertex[3].r = col3[0];
	vertex[3].g = col3[1];
	vertex[3].b = col3[2];
	vertex[3].a = 255;
	NativeGpu_DumpColours(vertex, 4);
	NativeGpu_PgxpDebugTint(vertex, 4);
}

void TriangulateQuad()
{
	/*
	Triangulate like this:

	v0--v1
	|  / |
	| /  |
	v2--v3

	NOTE: v2 swapped with v3 during primitive parsing but it not shown here
	*/

	s_gpu.vertexBuffer[s_gpu.vertexIndex + 4] = s_gpu.vertexBuffer[s_gpu.vertexIndex + 3];

	s_gpu.vertexBuffer[s_gpu.vertexIndex + 5] = s_gpu.vertexBuffer[s_gpu.vertexIndex + 2];
	s_gpu.vertexBuffer[s_gpu.vertexIndex + 2] = s_gpu.vertexBuffer[s_gpu.vertexIndex + 3];
	s_gpu.vertexBuffer[s_gpu.vertexIndex + 3] = s_gpu.vertexBuffer[s_gpu.vertexIndex + 1];
}

// The PS1 GPU does not draw a triangle whose bounding box is 1024 or more
// pixels wide or 512 or more tall (DuckStation and Mednafen agree). CTR relies
// on it: a model or level polygon reaching the camera plane projects into a
// huge triangle that the console silently skips. Tested on the retail integer
// positions the game wrote, like the hardware, whatever PGXP draws with.
// Widescreen squeezes every X position toward the centre (the projection and
// the HUD alike), so the width is tested as it would be at 4:3: the same
// triangles are skipped at every aspect ratio.
// The level's near-plane clipped faces are the exception: the game clipped
// them itself, so their projection is right however large, and the native
// view (widescreen, the far camera, a converted course's large faces) makes
// pieces wider than the PS1 drew; skipping them left the floor by the camera
// showing the clear colour. So are a converted course's movers: RenderBucket
// clips what crosses the near plane (RenderBucket_DrawNearClipped), so the
// rest projects right, and a big turning model near the camera (Bowser
// Castle's room) skipped showed the black pit under it.
internal bool NativeGpu_HardwareSkipsTriangle(const VERTTYPE *a, const VERTTYPE *b, const VERTTYPE *c)
{
	if (s_gpu.levelClipped)
	{
		return false;
	}

	int minX = a[0], maxX = a[0], minY = a[1], maxY = a[1];
	const VERTTYPE *rest[2] = {b, c};

	for (int i = 0; i < 2; i++)
	{
		if (rest[i][0] < minX) minX = rest[i][0];
		if (rest[i][0] > maxX) maxX = rest[i][0];
		if (rest[i][1] < minY) minY = rest[i][1];
		if (rest[i][1] > maxY) maxY = rest[i][1];
	}

	return (Widescreen_ScaleFrustumX(maxX - minX) >= 1024) || (maxY - minY >= 512);
}

// Commit a triangle written at the vertex cursor, unless the hardware skips it.
// A depth-tested level is a converted track, whose blocks meet along edges that
// round apart: a road's rim at a tile cut, a far block over a subdivided one.
// Seen against a bright sky such a join is a line of holes. Each opaque polygon
// grows by a fraction of a pixel (units of the 512-wide PS1 screen, about 0.9 of
// a pixel at 1080p), so neighbours overlap, and the depth test hides the overlap.
// Blended polygons must retain their coverage or the shared edge blends twice.
#define NATIVE_GPU_LEVEL_POLYGON_GROWTH 0.25f

internal void NativeGpu_GrowLevelPolygon(int vertices)
{
	if (!s_gpu.levelPrim || !s_gpu.levelDepthTested || s_gpu.levelWater ||
	    s_gpu.splits[s_gpu.splitIndex].levelBlended)
	{
		return;
	}

	GrVertex *v = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
	float centreX = 0.0f;
	float centreY = 0.0f;

	for (int i = 0; i < vertices; i++)
	{
		centreX += v[i].x;
		centreY += v[i].y;
	}
	centreX /= vertices;
	centreY /= vertices;

	for (int i = 0; i < vertices; i++)
	{
		const float dx = v[i].x - centreX;
		const float dy = v[i].y - centreY;
		const float length = sqrtf(dx * dx + dy * dy);

		if (length > 0.001f)
		{
			v[i].x += dx / length * NATIVE_GPU_LEVEL_POLYGON_GROWTH;
			v[i].y += dy / length * NATIVE_GPU_LEVEL_POLYGON_GROWTH;
		}
	}
}

internal void NativeGpu_CommitTriangle(const VERTTYPE *p0, const VERTTYPE *p1, const VERTTYPE *p2)
{
	NativeGpu_GrowLevelPolygon(3);
	NativeGpu_KeepDepthlessPolygonInOrder();
	if (!NativeGpu_HardwareSkipsTriangle(p0, p1, p2))
		s_gpu.vertexIndex += 3;
}

// Triangulate and commit a quad written at the vertex cursor by MakeVertexQuad.
// p0..p3 are the primitive's vertices in packet order; the hardware draws
// (p0, p1, p2) and (p1, p2, p3), and skips each one on its own.
internal void NativeGpu_CommitQuad(const VERTTYPE *p0, const VERTTYPE *p1, const VERTTYPE *p2, const VERTTYPE *p3)
{
	NativeGpu_GrowLevelPolygon(4);
	NativeGpu_KeepDepthlessPolygonInOrder();
	TriangulateQuad();

	const bool skipFirst = NativeGpu_HardwareSkipsTriangle(p0, p1, p2);
	const bool skipSecond = NativeGpu_HardwareSkipsTriangle(p1, p2, p3);
	GrVertex *v = &s_gpu.vertexBuffer[s_gpu.vertexIndex];

	if (skipFirst && !skipSecond)
	{
		v[0] = v[3];
		v[1] = v[4];
		v[2] = v[5];
	}
	s_gpu.vertexIndex += (skipFirst ? 0 : 3) + (skipSecond ? 0 : 3);
}

//------------------------------------------------------------------------------------------------------------------------

internal bool NativeGpu_RectOverlaps(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
	return (aw > 0) && (ah > 0) && (bw > 0) && (bh > 0) && (ax < bx + bw) && (bx < ax + aw) && (ay < by + bh) && (by < ay + ah);
}

internal bool NativeGpu_TPageOverlapsActiveDrawPage(int tpage)
{
	const int pageX = (tpage & 0xf) << 6;
	const int pageY = (tpage & 0x10) ? 0x100 : 0;
	const int pageW = 0x100;
	const int pageH = 0x100;

	if (!activeDrawEnv.dfe)
	{
		return false;
	}

	if (GetTPageFormat(tpage) != TF_16_BIT)
	{
		return false;
	}

	return NativeGpu_RectOverlaps(pageX, pageY, pageW, pageH, activeDrawEnv.clip.x, activeDrawEnv.clip.y, activeDrawEnv.clip.w, activeDrawEnv.clip.h);
}

internal void NativeGpu_PrepareFramebufferFeedback(int tpage)
{
	if (!NativeGpu_TPageOverlapsActiveDrawPage(tpage))
	{
		return;
	}

	if (s_gpu.framebufferFeedbackRunActive)
	{
		return;
	}

	// NOTE(aalhendi): PS1 can draw into VRAM and immediately texture from that
	// same draw page. Native batches primitives, so screen-feedback effects
	// like heat warp need an explicit barrier before their framebuffer-sampling
	// polygons consume the VRAM texture.
	if (NativeGpu_HasPendingSplits())
	{
		DrawAllSplits();
	}

	NativeRenderer_StoreFrameBuffer(activeDrawEnv.clip.x, activeDrawEnv.clip.y, activeDrawEnv.clip.w, activeDrawEnv.clip.h);
	s_gpu.framebufferFeedbackRunActive = true;
}

internal void DrawPendingSplits(bool earlyFlush);

// The split table is full in the middle of a batch: draw what is pending and
// continue in an empty table, the same flush DR_MOVE and fill packets do. GL
// runs the draws in submission order, so the result matches drawing the whole
// batch at its end, except that CPU VRAM writes parsed after this point are
// uploaded after the splits before it (which is the PS1 order). Parser state
// that ClearSplits resets but that belongs to the primitive stream, not the
// table, is carried over: the debug label and the framebuffer-feedback run.
// The run's stored framebuffer copy stays in the VRAM texture, so the next
// feedback primitive keeps sampling it instead of storing a new one.
internal void FlushFullSplitTable(void)
{
	const char *debugText = s_gpu.currentSplitDebugText;
	const bool feedbackRunActive = s_gpu.framebufferFeedbackRunActive;

	NativeGpuSplitBudget_NoteEarlyFlush(&s_gpu.splitOverflow, s_gpu.splitIndex);
	DrawPendingSplits(true);

	s_gpu.currentSplitDebugText = debugText;
	s_gpu.framebufferFeedbackRunActive = feedbackRunActive;
}

internal void AddSplit(bool semiTrans, bool textured, bool framebufferFeedback)
{
	int tpage = activeDrawEnv.tpage;

	if (framebufferFeedback)
	{
		NativeGpu_PrepareFramebufferFeedback(tpage);
	}
	else
	{
		s_gpu.framebufferFeedbackRunActive = false;
	}

	GPUDrawSplit *curSplit = &s_gpu.splits[s_gpu.splitIndex];

	// AP sideloaded texture, per-primitive. A prim opts in by setting
	// AP_TPAGE_SIDELOAD_BIT in its own tpage word, which reaches here because
	// the textured-poly handlers assign `activeDrawEnv.tpage = poly->tpage`
	// verbatim and RenderBucket copies `p->tpage = tex->tpage` unmasked.
	//
	// Bit 15 is chosen because every existing decoder reads below it: page X/Y
	// bits 0-4, blend 5-6, colour depth 7-8, dither 9. So retail prims are
	// unaffected and cannot accidentally carry the flag -- their tpage words are
	// fixed data on the disc and never set it.
	//
	// This scopes per PRIMITIVE rather than per display-list position, which
	// matters: a model's prims are spread across depth-sorted OT buckets, so
	// bracketing packets around a draw could not have scoped reliably.
	//
	// Both bits together tag the racer VRAM bank instead: a paletted texture in
	// a second VRAM, so only the texture changes, not the format or blending.
	const int nativeTag = tpage & AP_TPAGE_SIDELOAD_MASK;
	bool racerBank = textured && (nativeTag == NATIVE_TPAGE_RACER_BANK) && (s_gpu.racerBankTexture != 0);
	TextureID sideloadTexture = s_gpu.apSideloadTexture;
	int sideloadWidth = s_gpu.apSideloadWidth, sideloadHeight = s_gpu.apSideloadHeight;
	if (nativeTag == AP_TPAGE_TRIAL_LETTER_BIT)
	{
		sideloadTexture = s_gpu.trialLetterTexture;
		sideloadWidth = s_gpu.trialLetterWidth;
		sideloadHeight = s_gpu.trialLetterHeight;
	}
	else if ((tpage & AP_TPAGE_TIME_CRATE_BITS) == AP_TPAGE_TIME_CRATE_BITS && nativeTag == AP_TPAGE_SIDELOAD_BIT)
	{
		unsigned page = tpage & 0x1f;
		if (page >= 1 && page <= AP_RELIC_TEXTURE_PAGES)
		{
			sideloadTexture = s_gpu.relicTextures[page - 1];
			sideloadWidth = sideloadHeight = AP_RELIC_TEXTURE_SIZE;
		}
		else
		{
			sideloadTexture = s_gpu.timeCrateTexture;
			sideloadWidth = s_gpu.timeCrateWidth;
			sideloadHeight = s_gpu.timeCrateHeight;
		}
	}
	bool apSideload = textured && (nativeTag != 0) && (nativeTag != NATIVE_TPAGE_RACER_BANK) && sideloadTexture != 0;

	// A depth-tested level is a converted one. Its faces' blend bit (see
	// NativeGpu_PrimDepthMode) would cost each polygon a split of its own and a
	// second draw, so only a surface that blends keeps it: tools/tracks/lev_patch.py
	// gives the others blend mode 3.
	if (s_gpu.levelPrim && s_gpu.levelDepthTested && (((tpage >> 5) & 3) == 3))
	{
		semiTrans = false;
	}

	BlendMode blendMode = semiTrans ? GET_TPAGE_BLEND(tpage) : BM_NONE;
	TexFormat texFormat = GetTPageFormat(tpage);
	TextureID textureId = !textured ? NativeRenderer_GetWhiteTexture() : racerBank ? s_gpu.racerBankTexture : NativeRenderer_GetVRAMTexture();
	bool psxTexturedSemiTrans = semiTrans && textured && s_gpu.overrideTexture == 0 && !apSideload;
	// NOTE(aalhendi): PS1 framebuffer bit 15 follows sampled texture STP for
	// textured draws unless E6 forces it. Recursive screen-copy effects depend
	// on this bit surviving after the blended textured pass.
	bool psxTextureOutputSTP = textured && s_gpu.overrideTexture == 0 && !apSideload;

	if (textured && s_gpu.overrideTexture != 0)
	{
		// override texture format, zero tpage
		texFormat = TF_32_BIT_RGBA;
		textureId = s_gpu.overrideTexture;
		psxTexturedSemiTrans = false;
	}
	else if (apSideload)
	{
		texFormat = TF_32_BIT_RGBA;
		textureId = sideloadTexture;
		psxTexturedSemiTrans = false;
	}

	// A depth-tested level's translucent surface (Yoshi Falls' river) wrote depth
	// in block order: drawn before the bed under it, it hid the bed, and the
	// floor showed through and flickered as the camera moved. It tests without
	// writing, after the level's solid polygons (DrawPendingSplits).
	// Retail additive level geometry (such as Tiny Arena's neon sign) can also
	// sort before smaller opaque polygons behind it in the ordering table; defer
	// its additive pass to after the level's solid splits with a depth test so
	// nearer walls still occlude it while farther walls behind it cannot erase it.
	NativeDepthMode depthMode = NativeGpu_PrimDepthMode();
	const bool retailAdditive = s_gpu.levelPrim && !s_gpu.levelDepthTested && semiTrans && !s_gpu.levelWater &&
	                            (blendMode == BM_ADD) && (depthMode == NATIVE_DEPTH_TEST_WRITE) && activeDrawEnv.dfe;
	const bool levelBlended = (s_gpu.levelPrim && s_gpu.levelDepthTested && semiTrans && !s_gpu.levelWater) ||
	                          (retailAdditive && !psxTexturedSemiTrans);
	const bool levelAdditiveDeferred = retailAdditive && psxTexturedSemiTrans;
	if (levelBlended && (depthMode == NATIVE_DEPTH_TEST_WRITE))
	{
		depthMode = NATIVE_DEPTH_TEST;
	}
	else if (semiTrans && !psxTexturedSemiTrans && (depthMode == NATIVE_DEPTH_TEST_WRITE))
	{
		depthMode = s_gpu.worldInstancePrim ? NATIVE_DEPTH_TEST : NATIVE_DEPTH_OFF;
	}
	const bool levelDepthPrepass = (s_gpu.levelPrim || s_gpu.worldInstancePrim) && !s_gpu.levelDepthTested &&
	                               depthMode == NATIVE_DEPTH_TEST_WRITE && activeDrawEnv.dfe;

	// FIXME: compare drawing environment too?
	if (!psxTexturedSemiTrans && curSplit->blendMode == blendMode && curSplit->texFormat == texFormat && curSplit->textureId == textureId &&
	    curSplit->drawPrimMode == s_gpu.drawPrimMode && curSplit->psxTexturedSemiTrans == psxTexturedSemiTrans &&
	    curSplit->psxTextureOutputSTP == psxTextureOutputSTP && curSplit->psxDrawMaskSet == s_gpu.psxDrawMaskSet && curSplit->depthMode == depthMode && curSplit->levelBlended == levelBlended && curSplit->levelAdditiveDeferred == levelAdditiveDeferred && curSplit->level == s_gpu.levelPrim && curSplit->levelDepthPrepass == levelDepthPrepass && curSplit->worldInstance == s_gpu.worldInstancePrim &&
	    curSplit->splitInstance == s_gpu.splitInstancePrim &&
	    curSplit->drawenv.clip.x == activeDrawEnv.clip.x && curSplit->drawenv.clip.y == activeDrawEnv.clip.y &&
	    curSplit->drawenv.clip.w == activeDrawEnv.clip.w && curSplit->drawenv.clip.h == activeDrawEnv.clip.h && curSplit->drawenv.dfe == activeDrawEnv.dfe &&
	    curSplit->debugText == s_gpu.currentSplitDebugText)
	{
		return;
	}

	curSplit->numVerts = s_gpu.vertexIndex - curSplit->startVertex;

	if (NativeGpuSplitBudget_IsFull(s_gpu.splitIndex, MAX_DRAW_SPLITS))
	{
		FlushFullSplitTable();
	}

	GPUDrawSplit *split = &s_gpu.splits[++s_gpu.splitIndex];
	split->blendMode = blendMode;
	split->texFormat = texFormat;
	split->textureId = textureId;
	split->drawPrimMode = s_gpu.drawPrimMode;
	split->psxTexturedSemiTrans = psxTexturedSemiTrans;
	split->psxTextureOutputSTP = psxTextureOutputSTP;
	split->psxDrawMaskSet = s_gpu.psxDrawMaskSet;
	split->depthMode = depthMode;
	split->level = s_gpu.levelPrim;
	split->levelBlended = levelBlended && (depthMode == NATIVE_DEPTH_TEST);
	split->levelAdditiveDeferred = levelAdditiveDeferred;
	split->levelDepthPrepass = levelDepthPrepass;
	split->worldInstance = s_gpu.worldInstancePrim;
	split->splitInstance = s_gpu.splitInstancePrim;
	split->drawenv = activeDrawEnv;
	split->dispenv = activeDispEnv;
	split->debugText = s_gpu.currentSplitDebugText;

	if (apSideload)
	{
		split->drawenv.tw.w = sideloadWidth;
		split->drawenv.tw.h = sideloadHeight;
	}
	else
	{
		split->drawenv.tw.w = s_gpu.overrideTextureWidth;
		split->drawenv.tw.h = s_gpu.overrideTextureHeight;
	}

	split->startVertex = s_gpu.vertexIndex;
	split->numVerts = 0;
}

enum DrawSplitPass
{
	DRAW_SPLIT_NORMAL = 0,
	DRAW_SPLIT_DEPTH_ONLY = 1,
	DRAW_SPLIT_DEFERRED_BLEND = 2,
};

// Decide after CPU uploads and before changing render targets. Adjacent
// on-screen draws cannot change VRAM. Offscreen transitions and feedback
// copies retain their original ordering and cannot share this proof.
internal bool NativeGpu_OnlyOpaquePass(const GPUDrawSplit *split)
{
	if (!split->psxTexturedSemiTrans || !split->psxTextureOutputSTP || !split->drawenv.dfe ||
	    split->textureId != NativeRenderer_GetVRAMTexture() || split->drawenv.clip.w <= 0 ||
	    split->drawenv.clip.h <= 0 || (split->numVerts != 3 && split->numVerts != 6) ||
	    split->startVertex < 0 || split->startVertex > s_gpu.vertexIndex - split->numVerts)
		return false;

	const GrVertex *vertices = s_gpu.vertexBuffer + split->startVertex;
	for (int i = 1; i < split->numVerts; ++i)
		if (vertices[i].clut != vertices[0].clut)
			return false;
	return NativeRenderer_PaletteHasNoSTP(split->texFormat, vertices[0].clut);
}

internal bool NativeGpu_SameOpaqueState(const GPUDrawSplit *a, const GPUDrawSplit *b)
{
	return a->texFormat == b->texFormat && a->blendMode == b->blendMode &&
	       a->drawPrimMode == b->drawPrimMode && a->psxDrawMaskSet == b->psxDrawMaskSet &&
	       a->debugText == b->debugText && a->dispenv.isinter == b->dispenv.isinter &&
	       a->depthMode == b->depthMode && a->levelDepthPrepass == b->levelDepthPrepass &&
	       a->levelBlended == b->levelBlended && a->levelAdditiveDeferred == b->levelAdditiveDeferred &&
	       a->worldInstance == b->worldInstance && a->splitInstance == b->splitInstance &&
	       a->level == b->level &&
	       !memcmp(&a->drawenv.clip, &b->drawenv.clip, sizeof(a->drawenv.clip)) &&
	       !memcmp(&a->dispenv.disp, &b->dispenv.disp, sizeof(a->dispenv.disp));
}

static void DrawSplit(const GPUDrawSplit *split, enum DrawSplitPass pass, int numVerts, bool onlyOpaquePass)
{
	if (split->debugText)
	{
		NativeRenderer_PushDebugLabel(split->debugText);
	}

	const bool drawOnScreen = split->drawenv.dfe;
	if ((split->drawenv.clip.w <= 0) || (split->drawenv.clip.h <= 0))
	{
		// NOTE(aalhendi): VS/Battle end previews can shrink a losing viewport
		// into an empty retail draw area. Empty clips should consume no pixels,
		// and must not leak stale native offscreen/scissor state.
		NativeRenderer_SetupClipMode(&split->drawenv.clip, &split->dispenv, drawOnScreen);
		NativeRenderer_SetOffscreenState(&split->drawenv.clip, 0);
		if (split->debugText)
		{
			NativeRenderer_PopDebugLabel();
		}
		return;
	}

	NativeRenderer_SetStencilMode(split->drawPrimMode); // draw with mask 0x16

	NativeRenderer_SetTexture(split->textureId, split->texFormat);

	if (split->texFormat == TF_32_BIT_RGBA)
	{
		NativeRenderer_SetOverrideTextureSize(split->drawenv.tw.w, split->drawenv.tw.h);
	}

	NativeRenderer_SetPSXDrawMaskSet(split->psxDrawMaskSet);
	NativeRenderer_SetPSXTextureOutputSTP(split->psxTextureOutputSTP);

	NativeRenderer_SetupClipMode(&split->drawenv.clip, &split->dispenv, drawOnScreen);
	NativeRenderer_SetOffscreenState(&split->drawenv.clip, !drawOnScreen);
	NativeRenderer_SetProjection(&split->drawenv.clip, &split->dispenv, !drawOnScreen);

	const NativeDepthMode depth = (pass == DRAW_SPLIT_DEPTH_ONLY) ? NATIVE_DEPTH_ONLY :
	                              (pass == DRAW_SPLIT_DEFERRED_BLEND) ? NATIVE_DEPTH_TEST :
	                              split->levelDepthPrepass ? NATIVE_DEPTH_TEST : split->depthMode;
	NativeRenderer_SetDepthMode(depth);
	if (pass == DRAW_SPLIT_DEPTH_ONLY)
	{
		NativeRenderer_SetBlendMode(BM_NONE);
		NativeRenderer_SetPSXTextureSemiTransPass(split->psxTexturedSemiTrans ? 1 : 0);
		NativeRenderer_DrawTriangles(split->startVertex, split->numVerts / 3);
	}
	else if (pass == DRAW_SPLIT_DEFERRED_BLEND)
	{
		NativeRenderer_SetBlendMode(split->blendMode);
		NativeRenderer_SetPSXTextureSemiTransPass(2);
		NativeRenderer_DrawTriangles(split->startVertex, split->numVerts / 3);
		NativeRenderer_SetPSXTextureSemiTransPass(0);
	}
	else if (split->psxTexturedSemiTrans)
	{
		// NOTE(aalhendi): CTR native renderer divergence from upstream PsyCross.
		// PS1 textured ABE only blends texels whose sampled 16-bit color has STP
		// set; non-STP texels remain opaque. Native split state is per draw,
		// so draw this primitive-sized split twice with shader-side STP masks.
		NativeRenderer_SetBlendMode(BM_NONE);
		NativeRenderer_SetPSXTextureSemiTransPass(1);
		NativeRenderer_DrawTriangles(split->startVertex, numVerts / 3);

		if (!split->levelAdditiveDeferred)
		{
			if (!onlyOpaquePass)
			{
				// Retail textures can contain both opaque and blended texels in one
				// face. Only the opaque pass contributes to the depth buffer.
				if (split->depthMode == NATIVE_DEPTH_TEST_WRITE)
				{
					NativeRenderer_SetDepthMode(split->worldInstance ? NATIVE_DEPTH_TEST : NATIVE_DEPTH_OFF);
				}
				NativeRenderer_SetBlendMode(split->blendMode);
				NativeRenderer_SetPSXTextureSemiTransPass(2);
				NativeRenderer_DrawTriangles(split->startVertex, numVerts / 3);
			}
			else
			{
				// Leave exactly the same blend and uniform state for the next draw.
				NativeRenderer_SetBlendMode(split->blendMode);
			}
		}

		NativeRenderer_SetPSXTextureSemiTransPass(0);
	}
	else
	{
		NativeRenderer_SetBlendMode(split->blendMode);
		NativeRenderer_SetPSXTextureSemiTransPass(0);
		NativeRenderer_DrawTriangles(split->startVertex, numVerts / 3);
	}

	if (split->debugText)
	{
		NativeRenderer_PopDebugLabel();
	}
}

static void DrawDeferredLevelSplits(int start, int end)
{
	for (int i = start; i < end; i++)
	{
		const GPUDrawSplit *split = &s_gpu.splits[i];
		if (split->levelBlended)
			DrawSplit(split, DRAW_SPLIT_NORMAL, split->numVerts, false);
		else if (split->levelAdditiveDeferred)
			DrawSplit(split, DRAW_SPLIT_DEFERRED_BLEND, split->numVerts, false);
	}
}

internal void NativeGpu_DrawSplitTable(void)
{
	// A depth-tested level's translucent splits wait for its last level split
	// (AddSplit): the solid surfaces behind them are then in the depth buffer.
	int lastLevel = 0;
	for (int i = 1; i <= s_gpu.splitIndex; i++)
	{
		if (s_gpu.splits[i].level)
		{
			lastLevel = i;
		}
		// Compare retail colour against the nearest opaque depth, rather than
		// replacing it as the OT is painted. Near ties retain the authored
		// order of overlapping wall trim and pads, even across quads.
		if (s_gpu.splits[i].levelDepthPrepass)
			DrawSplit(&s_gpu.splits[i], DRAW_SPLIT_DEPTH_ONLY, s_gpu.splits[i].numVerts, false);
	}
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
	int firstDeferred = 1;
	for (int i = 1; i <= s_gpu.splitIndex; i++)
	{
		// Split and reflected models use the ordering table to composite with
		// the surface. Moving the ice's additive pass past an upright crate
		// would paint the ice across the crate's front.
		const GPUDrawSplit *split = &s_gpu.splits[i];
		if (split->splitInstance && i < lastLevel)
		{
			DrawDeferredLevelSplits(firstDeferred, i);
			firstDeferred = i + 1;
		}
		if (!split->levelBlended)
		{
			int count = split->numVerts;
			const bool onlyOpaquePass = NativeGpu_OnlyOpaquePass(split);
			if (onlyOpaquePass && i != lastLevel)
			{
				// Submit consecutive opaque-only splits in one draw call, stopping
				// before any split-instance or end-of-level deferred flush boundary.
				while (i < s_gpu.splitIndex && (lastLevel == 0 || i < lastLevel))
				{
					const GPUDrawSplit *next = &s_gpu.splits[i + 1];
					if (next->startVertex != split->startVertex + count ||
					    next->splitInstance || next->levelBlended ||
					    !NativeGpu_SameOpaqueState(split, next) || !NativeGpu_OnlyOpaquePass(next))
						break;
					count += next->numVerts;
					++i;
				}
			}
			DrawSplit(split, DRAW_SPLIT_NORMAL, count, onlyOpaquePass);
		}
		if (i == lastLevel)
			DrawDeferredLevelSplits(firstDeferred, i + 1);
	}
	// Draws outside the split table (VRAM copies, presentation) never test depth.
	NativeRenderer_SetDepthMode(NATIVE_DEPTH_OFF);
}

internal void SetPSXMaskState(u32 code)
{
	s_gpu.psxDrawMaskSet = (code & 1) != 0;
}

// An early flush draws a full split table in the middle of a batch.
internal void DrawPendingSplits(bool earlyFlush)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_DRAW_ALL_SPLITS);
	// CPU-originated LoadImage, MoveImage, and fill commands are GPU-visible
	// before the next draw batch, matching PS1 command ordering.
	NativeRenderer_UpdateVRAM();
#ifdef CTR_INTERNAL
	if (g_dbg_emulatorPaused)
	{
		for (int i = 0; i < 3; i++)
		{
			GrVertex *vert = &s_gpu.vertexBuffer[g_dbg_polygonSelected + i];
			vert->r = 255;
			vert->g = 0;
			vert->b = 0;

			NATIVE_GPU_LOG("%s\n", "==========================================");
			NATIVE_GPU_LOG("POLYGON: %d\n", g_dbg_polygonSelected);
			NATIVE_GPU_LOG("X: %.2f Y: %.2f W: %.2f\n", vert->x, vert->y, vert->w);
			NATIVE_GPU_LOG("U: %d V: %d\n", vert->u, vert->v);
			NATIVE_GPU_LOG("TP: %d CLT: %d\n", vert->page, vert->clut);

			NATIVE_GPU_LOG("%s\n", "==========================================");
		}

		Platform_PollHostEvents();
	}
#endif

	if (s_gpu.vertexOverflow.skippedPrimitives > 0)
	{
		NATIVE_GPU_ERROR("vertex buffer full (%u vertices): dropped %d primitives (%d vertices); this batch needed %d\n", MAX_VERTEX_BUFFER_SIZE,
		                 s_gpu.vertexOverflow.skippedPrimitives, s_gpu.vertexOverflow.skippedVertices,
		                 s_gpu.vertexIndex + s_gpu.vertexOverflow.skippedVertices);
		s_gpu.vertexOverflow.skippedPrimitives = 0;
		s_gpu.vertexOverflow.skippedVertices = 0;
	}

	NativeGpuSplitReport splitReport;
	if (!earlyFlush && NativeGpuSplitBudget_EndBatch(&s_gpu.splitOverflow, s_gpu.splitIndex, &splitReport))
	{
		NATIVE_GPU_ERROR("draw split table full (%d splits): %d batches drawn in parts since the last report, largest needed %d splits in %d parts\n",
		                 MAX_DRAW_SPLITS - 1, splitReport.batches, splitReport.peakSplits, splitReport.peakParts);
	}

	// next code ideally should be called before EndScene
	NativeRenderer_UpdateVertexBuffer(s_gpu.vertexBuffer, s_gpu.vertexIndex);

	NativeGpu_DrawSplitTable();

	ClearSplits();
	NativePerf_EndScope(NATIVE_PERF_BUCKET_DRAW_ALL_SPLITS);
}

void DrawAllSplits()
{
	DrawPendingSplits(false);
}

// forward declarations
int ParsePrimitive(P_TAG *polyTag);
int ParseTaglessPrimitive(u32 *command);

internal bool NativeGpu_IsValidOTLink(uintptr_t link)
{
	if (NativeGpuLinks_IsRegisteredHostPointer((const void *)link))
	{
		return (link & (sizeof(u32) - 1)) == 0;
	}

	return false;
}

internal u32 NativeGpu_ReadPacketWordForLog(uintptr_t packet, int wordIndex)
{
	const struct PlatformMempackArena *arena = Platform_GetMempackArena();
	const uintptr_t word = packet + (uintptr_t)wordIndex * sizeof(u32);
	const uintptr_t end = word + sizeof(u32);

	if ((NativeGpuLinks_IsRegisteredHostRange((const void *)word, sizeof(u32))) && ((word & (sizeof(u32) - 1)) == 0))
	{
		return *(const u32 *)word;
	}

	if ((word < (uintptr_t)arena->base) || (end > (uintptr_t)arena->endOfMemory) || ((word & (sizeof(u32) - 1)) != 0))
	{
		return 0xffffffffu;
	}

	return *(const u32 *)word;
}

internal void NativeGpu_FormatPointerRegion(char *dst, size_t dstSize, uintptr_t ptr)
{
	if ((sdata == NULL) || (sdata->gGT == NULL))
	{
		snprintf(dst, dstSize, "no-gGT");
		return;
	}

	struct GameTracker *gGT = sdata->gGT;

	for (int playerIndex = 0; playerIndex < 4; playerIndex++)
	{
		struct PushBuffer *pb = &gGT->pushBuffer[playerIndex];
		const uintptr_t start = (uintptr_t)pb->ptrOT;
		const uintptr_t end = (uintptr_t)pb->renderBucketOTRangeEnd;
		if ((start != 0) && (end != 0) && (ptr >= start) && (ptr <= end))
		{
			snprintf(dst, dstSize, "pb%d.ot+0x%zx", playerIndex, (size_t)(ptr - start));
			return;
		}
	}

	struct PushBuffer *uiPB = &gGT->pushBuffer_UI;
	const uintptr_t uiStart = (uintptr_t)uiPB->ptrOT;
	const uintptr_t uiEnd = (uintptr_t)uiPB->renderBucketOTRangeEnd;
	if ((uiStart != 0) && (uiEnd != 0) && (ptr >= uiStart) && (ptr <= uiEnd))
	{
		snprintf(dst, dstSize, "ui.ot+0x%zx", (size_t)(ptr - uiStart));
		return;
	}

	for (int dbIndex = 0; dbIndex < 2; dbIndex++)
	{
		struct DB *db = &gGT->db[dbIndex];
		const uintptr_t primStart = (uintptr_t)db->primMem.start;
		const uintptr_t primEnd = (uintptr_t)db->primMem.end;
		if ((primStart != 0) && (ptr >= primStart) && (ptr < primEnd))
		{
			snprintf(dst, dstSize, "db%d.prim+0x%zx", dbIndex, (size_t)(ptr - primStart));
			return;
		}

		const uintptr_t otStart = (uintptr_t)db->otMem.start;
		const uintptr_t otEnd = (uintptr_t)db->otMem.end;
		if ((otStart != 0) && (ptr >= otStart) && (ptr < otEnd))
		{
			snprintf(dst, dstSize, "db%d.ot+0x%zx", dbIndex, (size_t)(ptr - otStart));
			return;
		}
	}

	snprintf(dst, dstSize, "unknown");
}

void ParsePrimitivesLinkedList(u32 *p, int singlePrimitive)
{
	if (!p)
	{
		return;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_DRAW_OTAG_PARSE);

#ifdef CTR_NATIVE
	if (!singlePrimitive && !NativeGpuLinks_IsRegisteredHostPointer(p) && !isendprim(p))
	{
		char packetRegion[64];
		NativeGpu_FormatPointerRegion(packetRegion, sizeof(packetRegion), (uintptr_t)p);
		NATIVE_GPU_ERROR("unregistered linked DrawOTag packet: packet=%p region=%s addr=%06x len=%d code=%02x words=%08x %08x %08x %08x\n", (void *)p,
		                 packetRegion, getaddr(p), getlen(p), getcode(p), NativeGpu_ReadPacketWordForLog((uintptr_t)p, 0),
		                 NativeGpu_ReadPacketWordForLog((uintptr_t)p, 1), NativeGpu_ReadPacketWordForLog((uintptr_t)p, 2),
		                 NativeGpu_ReadPacketWordForLog((uintptr_t)p, 3));
		NativePerf_EndScope(NATIVE_PERF_BUCKET_DRAW_OTAG_PARSE);
		return;
	}
#endif

	// setup single primitive flag (needed for AddSplits)
	s_gpu.drawPrimMode = singlePrimitive;
	s_gpu.levelPrim = false;
	s_gpu.levelWater = false;
	s_gpu.splitInstancePrim = false;
	s_gpu.levelClipped = false;
	s_gpu.characterPreviewPrim = false;
	s_gpu.worldInstancePrim = false;

	if (singlePrimitive)
	{
		P_TAG *polyTag = (P_TAG *)p;
		ParsePrimitive(polyTag);

		GPUDrawSplit *lastSplit = &s_gpu.splits[s_gpu.splitIndex];
		lastSplit->numVerts = s_gpu.vertexIndex - lastSplit->startVertex;
	}
	else
	{
		// walk OT_TAG linked list
		u8 *basePacket = (u8 *)p;
		while (true)
		{
			const int tagLength = getlen(basePacket);
			if (tagLength > 0)
			{
				if (tagLength > 32)
				{
					char packetRegion[64];
					NativeGpu_FormatPointerRegion(packetRegion, sizeof(packetRegion), (uintptr_t)basePacket);
					NATIVE_GPU_ERROR("got invalid tag length %d, code %d packet=%p region=%s words=%08x %08x %08x %08x\n", tagLength,
					                 ((P_TAG *)basePacket)->code, (void *)basePacket, packetRegion, NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 0),
					                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 1), NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 2),
					                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 3));
					break;
				}

				u8 *currentPacket = basePacket;
				u8 *endPacket = basePacket + (tagLength + P_LEN) * sizeof(u32);
				int primLength = 0;
				s_gpu.levelPrim = NativeGpu_IsLevelPrim(basePacket);
				s_gpu.splitInstancePrim = !s_gpu.levelPrim && !s_gpu.levelDepthTested && NativeGpu_InLevelRun(&s_gpu.splitInstances, basePacket);
				s_gpu.characterPreviewPrim = NativeGpu_InLevelRun(&s_gpu.characterPreviews, basePacket);
				const float worldInstanceDepthScale = (!s_gpu.levelPrim && !s_gpu.characterPreviewPrim) ? NativeGpu_WorldInstanceDepthScale(basePacket) : 0.0f;
				s_gpu.worldInstancePrim = (worldInstanceDepthScale != 0.0f);
				s_gpu.levelWater = s_gpu.levelPrim && NativeGpu_InLevelRun(&s_gpu.water, basePacket);
				const float moverDepthScale = s_gpu.levelPrim ? NativeGpu_MoverDepthScale(basePacket) : 0.0f;
				const float instanceDepthScale = (moverDepthScale != 0.0f) ? moverDepthScale : worldInstanceDepthScale;
				s_gpu.levelClipped = s_gpu.levelPrim && ((moverDepthScale != 0.0f) || NativeGpu_InLevelRun(&s_gpu.clipped, basePacket));
				const int firstVertex = s_gpu.vertexIndex;
				if (currentPacket < endPacket)
				{
					primLength = ParsePrimitive((P_TAG *)currentPacket);
					currentPacket += (primLength + P_LEN) * sizeof(u32);
				}
				while (currentPacket < endPacket)
				{
					primLength = ParseTaglessPrimitive((u32 *)currentPacket);
					currentPacket += primLength * sizeof(u32);
				}

				// A near or huge instance's depths are scaled by RenderBucket_DepthShift.
				if ((instanceDepthScale != 0.0f) && (instanceDepthScale != 1.0f))
				{
					for (int v = firstVertex; v < s_gpu.vertexIndex; v++)
					{
						s_gpu.vertexBuffer[v].w *= instanceDepthScale;
					}
				}

				if (currentPacket != endPacket)
				{
					char packetRegion[64];
					NativeGpu_FormatPointerRegion(packetRegion, sizeof(packetRegion), (uintptr_t)basePacket);
					NATIVE_GPU_ERROR("did not output valid primitive or ptag length is not valid (diff=%d packet=%p region=%s words=%08x %08x %08x %08x)\n",
					                 (int)(endPacket - currentPacket), (void *)basePacket, packetRegion, NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 0),
					                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 1), NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 2),
					                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 3));
				}
			}

			GPUDrawSplit *lastSplit = &s_gpu.splits[s_gpu.splitIndex];
			lastSplit->numVerts = s_gpu.vertexIndex - lastSplit->startVertex;

			if (isendprim(basePacket))
			{
				break;
			}

			u8 *nextPacket = nextPrim(basePacket);
			if (!NativeGpu_IsValidOTLink((uintptr_t)nextPacket))
			{
				char packetRegion[64];
				char nextRegion[64];
				NativeGpu_FormatPointerRegion(packetRegion, sizeof(packetRegion), (uintptr_t)basePacket);
				NativeGpu_FormatPointerRegion(nextRegion, sizeof(nextRegion), (uintptr_t)nextPacket);
				NATIVE_GPU_ERROR("invalid OT link: packet=%p region=%s addr=%06x next=%p nextRegion=%s len=%d code=%02x words=%08x %08x %08x %08x\n",
				                 (void *)basePacket, packetRegion, getaddr(basePacket), (void *)nextPacket, nextRegion, getlen(basePacket), getcode(basePacket),
				                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 0), NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 1),
				                 NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 2), NativeGpu_ReadPacketWordForLog((uintptr_t)basePacket, 3));
				break;
			}

			basePacket = nextPacket;
		}
	}

	NativePerf_EndScope(NATIVE_PERF_BUCKET_DRAW_OTAG_PARSE);
}

internal inline int IsNull(POLY_FT3 *poly)
{
	return poly->x0 == -1 && poly->y0 == -1 && poly->x1 == -1 && poly->y1 == -1 && poly->x2 == -1 && poly->y2 == -1;
}

internal int ProcessFlatLines(P_TAG *polyTag)
{
	const bool shadeTexOn = true;
	const bool semiTrans = (polyTag->code & 2);
	const int primSubType = polyTag->code & 0x0C;

	switch (primSubType)
	{
	case 0x0:
	{
		LINE_F2 *poly = (LINE_F2 *)polyTag;

		AddSplit(semiTrans, false, false);

		VERTTYPE *p0 = &poly->x0;
		VERTTYPE *p1 = &poly->x1;
		u8 *c0 = &poly->r0;
		u8 *c1 = c0;

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		LineSwapSourceVerts(&p0, &p1, &c0, &c1);
		MakeLineArray(firstVertex, p0, p1);
		MakeTexcoordLineZero(firstVertex, 0);
		MakeColourLine(firstVertex, shadeTexOn, c0, c1);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 3;
	}
	case 0x8: // TODO (unused)
	{
		LINE_F3 *poly = (LINE_F3 *)polyTag;

		AddSplit(semiTrans, false, false);

		{
			VERTTYPE *p0 = &poly->x0;
			VERTTYPE *p1 = &poly->x1;
			u8 *c0 = &poly->r0;
			u8 *c1 = c0;

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			LineSwapSourceVerts(&p0, &p1, &c0, &c1);
			MakeLineArray(firstVertex, p0, p1);
			MakeTexcoordLineZero(firstVertex, 0);
			MakeColourLine(firstVertex, shadeTexOn, c0, c1);

			TriangulateQuad();

			s_gpu.vertexIndex += 6;
		}

		{
			VERTTYPE *p0 = &poly->x1;
			VERTTYPE *p1 = &poly->x2;
			u8 *c0 = &poly->r0;
			u8 *c1 = c0;

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			LineSwapSourceVerts(&p0, &p1, &c0, &c1);
			MakeLineArray(firstVertex, p0, p1);
			MakeTexcoordLineZero(firstVertex, 0);
			MakeColourLine(firstVertex, shadeTexOn, c0, c1);

			TriangulateQuad();

			s_gpu.vertexIndex += 6;
		}

		return 5;
	}
	case 0xc:
	{
		LINE_F4 *poly = (LINE_F4 *)polyTag;

		AddSplit(semiTrans, false, false);

		{
			VERTTYPE *p0 = &poly->x0;
			VERTTYPE *p1 = &poly->x1;
			u8 *c0 = &poly->r0;
			u8 *c1 = c0;

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			LineSwapSourceVerts(&p0, &p1, &c0, &c1);
			MakeLineArray(firstVertex, p0, p1);
			MakeTexcoordLineZero(firstVertex, 0);
			MakeColourLine(firstVertex, shadeTexOn, c0, c1);

			TriangulateQuad();

			s_gpu.vertexIndex += 6;
		}

		{
			VERTTYPE *p0 = &poly->x1;
			VERTTYPE *p1 = &poly->x2;
			u8 *c0 = &poly->r0;
			u8 *c1 = c0;

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			LineSwapSourceVerts(&p0, &p1, &c0, &c1);
			MakeLineArray(firstVertex, p0, p1);
			MakeTexcoordLineZero(firstVertex, 0);
			MakeColourLine(firstVertex, shadeTexOn, c0, c1);

			TriangulateQuad();

			s_gpu.vertexIndex += 6;
		}

		{
			VERTTYPE *p0 = &poly->x2;
			VERTTYPE *p1 = &poly->x3;
			u8 *c0 = &poly->r0;
			u8 *c1 = c0;

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			LineSwapSourceVerts(&p0, &p1, &c0, &c1);
			MakeLineArray(firstVertex, p0, p1);
			MakeTexcoordLineZero(firstVertex, 0);
			MakeColourLine(firstVertex, shadeTexOn, c0, c1);

			TriangulateQuad();

			s_gpu.vertexIndex += 6;
		}

		return 6;
	}
	}
	return 0;
}

internal int ProcessGouraudLines(P_TAG *polyTag)
{
	const bool shadeTexOn = true;
	const bool semiTrans = (polyTag->code & 2);
	const int primSubType = polyTag->code & 0x0C;

	switch (primSubType)
	{
	case 0x0:
	{
		LINE_G2 *poly = (LINE_G2 *)polyTag;

		AddSplit(semiTrans, false, false);

		VERTTYPE *p0 = &poly->x0;
		VERTTYPE *p1 = &poly->x1;
		u8 *c0 = &poly->r0;
		u8 *c1 = &poly->r1;

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		LineSwapSourceVerts(&p0, &p1, &c0, &c1);
		MakeLineArray(firstVertex, p0, p1);
		MakeTexcoordLineZero(firstVertex, 0);
		MakeColourLine(firstVertex, shadeTexOn, c0, c1);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 4;
	}
	case 0x8:
	{
		// TODO: LINE_G3
		return 7;
	}
	case 0xC:
	{
		// TODO: LINE_G4
		return 9;
	}
	}
	return 0;
}

internal int ProcessFlatPoly(P_TAG *polyTag)
{
	const bool shadeTexOn = (polyTag->code & 1) == 0;
	const bool semiTrans = (polyTag->code & 2);
	const int primSubType = polyTag->code & 0x0C;

	switch (primSubType)
	{
	case 0x0:
	{
		POLY_F3 *poly = (POLY_F3 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexTriangle(firstVertex, &poly->x0, &poly->x1, &poly->x2, false);
		MakeTexcoordTriangleZero(firstVertex, 0);
		MakeColourTriangle(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0);

		NativeGpu_CommitTriangle(&poly->x0, &poly->x1, &poly->x2);

		return 4;
	}
	case 0x4:
	{
		POLY_FT3 *poly = (POLY_FT3 *)polyTag;
		activeDrawEnv.tpage = poly->tpage;

		// It is an official hack from SCE devs to not use DR_TPAGE and instead use null polygon
		if (!IsNull(poly))
		{
			AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(poly->tpage));

			GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
			MakeVertexTriangle(firstVertex, &poly->x0, &poly->x1, &poly->x2, true);
			MakeTexcoordTriangle(firstVertex, &poly->u0, &poly->u1, &poly->u2, poly->tpage, poly->clut,
			                     GET_TPAGE_DITHER(activeDrawEnv.tpage) || activeDrawEnv.dtd);
			MakeColourTriangle(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0);

			NativeGpu_CommitTriangle(&poly->x0, &poly->x1, &poly->x2);
		}
		return 7;
	}
	case 0x8:
	{
		POLY_F4 *poly = (POLY_F4 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexQuad(firstVertex, &poly->x0, &poly->x1, &poly->x3, &poly->x2, false);
		MakeTexcoordQuadZero(firstVertex, 0);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		NativeGpu_CommitQuad(&poly->x0, &poly->x1, &poly->x2, &poly->x3);
		return 5;
	}
	case 0xC:
	{
		POLY_FT4 *poly = (POLY_FT4 *)polyTag;
		activeDrawEnv.tpage = poly->tpage;

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(poly->tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexQuad(firstVertex, &poly->x0, &poly->x1, &poly->x3, &poly->x2, true);
		MakeTexcoordQuad(firstVertex, &poly->u0, &poly->u1, &poly->u3, &poly->u2, poly->tpage, poly->clut,
		                 GET_TPAGE_DITHER(activeDrawEnv.tpage) || activeDrawEnv.dtd);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		NativeGpu_CommitQuad(&poly->x0, &poly->x1, &poly->x2, &poly->x3);

		return 9;
	}
	}
	return 0;
}

internal int ProcessGouraudPoly(P_TAG *polyTag)
{
	const bool shadeTexOn = true;
	const bool semiTrans = (polyTag->code & 2);
	const int primSubType = polyTag->code & 0x0C;

	switch (primSubType)
	{
	case 0x0:
	{
		POLY_G3 *poly = (POLY_G3 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexTriangle(firstVertex, &poly->x0, &poly->x1, &poly->x2, false);
		MakeTexcoordTriangleZero(firstVertex, 1);
		MakeColourTriangle(firstVertex, shadeTexOn, &poly->r0, &poly->r1, &poly->r2);

		NativeGpu_CommitTriangle(&poly->x0, &poly->x1, &poly->x2);

		return 6;
	}
	case 0x4:
	{
		POLY_GT3 *poly = (POLY_GT3 *)polyTag;
		activeDrawEnv.tpage = poly->tpage;

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(poly->tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexTriangle(firstVertex, &poly->x0, &poly->x1, &poly->x2, true);
		MakeTexcoordTriangle(firstVertex, &poly->u0, &poly->u1, &poly->u2, poly->tpage, poly->clut, GET_TPAGE_DITHER(activeDrawEnv.tpage) || activeDrawEnv.dtd);
		MakeColourTriangle(firstVertex, shadeTexOn, &poly->r0, &poly->r1, &poly->r2);

		NativeGpu_CommitTriangle(&poly->x0, &poly->x1, &poly->x2);

		return 9;
	}
	case 0x8:
	{
		POLY_G4 *poly = (POLY_G4 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexQuad(firstVertex, &poly->x0, &poly->x1, &poly->x3, &poly->x2, false);
		MakeTexcoordQuadZero(firstVertex, 1);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r1, &poly->r3, &poly->r2);

		NativeGpu_CommitQuad(&poly->x0, &poly->x1, &poly->x2, &poly->x3);

		return 8;
	}
	case 0xC:
	{
		POLY_GT4 *poly = (POLY_GT4 *)polyTag;
		activeDrawEnv.tpage = poly->tpage;

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(poly->tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexQuad(firstVertex, &poly->x0, &poly->x1, &poly->x3, &poly->x2, true);
		MakeTexcoordQuad(firstVertex, &poly->u0, &poly->u1, &poly->u3, &poly->u2, poly->tpage, poly->clut,
		                 GET_TPAGE_DITHER(activeDrawEnv.tpage) || activeDrawEnv.dtd);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r1, &poly->r3, &poly->r2);

		NativeGpu_CommitQuad(&poly->x0, &poly->x1, &poly->x2, &poly->x3);

		return 12;
	}
	}
	return 0;
}

internal int ProcessTileAndSprt(P_TAG *polyTag)
{
	// NOTE: TILE does not support switching shadeTex on real PSX
	const bool shadeTexOn = (polyTag->code & 1) == 0;
	const bool semiTrans = (polyTag->code & 2);

	switch (polyTag->code & 0xFD)
	{
	case 0x60:
	{
		TILE *poly = (TILE *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, poly->w, poly->h);
		MakeTexcoordQuadZero(firstVertex, 0);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 3;
	}
	case 0x64:
	{
		SPRT *poly = (SPRT *)polyTag;

		// Sprites carry no tpage of their own and read the persistent
		// activeDrawEnv one, which a preceding AP-owned poly may have left the
		// sideload bit in (the textured tri/quad handlers assign poly->tpage
		// verbatim, and only DR_TPAGE masks it back to 0x1FF). Nothing
		// sideloaded is ever drawn as a sprite, so strip it here rather than
		// let a sprite sample the AP atlas.
		activeDrawEnv.tpage = (u16)(NativeSanityClearTag(activeDrawEnv.tpage) & ~AP_TPAGE_SIDELOAD_MASK);

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(activeDrawEnv.tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, poly->w, poly->h);
		MakeTexcoordRect(firstVertex, &poly->u0, activeDrawEnv.tpage, poly->clut, poly->w, poly->h);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 4;
	}
	case 0x68:
	{
		TILE_1 *poly = (TILE_1 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, 1, 1);
		MakeTexcoordQuadZero(firstVertex, 0);
		MakeColourQuad(firstVertex, true, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 2;
	}
	case 0x70:
	{
		TILE_8 *poly = (TILE_8 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, 8, 8);
		MakeTexcoordQuadZero(firstVertex, 0);
		MakeColourQuad(firstVertex, true, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 2;
	}
	case 0x74:
	{
		SPRT_8 *poly = (SPRT_8 *)polyTag;

		activeDrawEnv.tpage = (u16)(NativeSanityClearTag(activeDrawEnv.tpage) & ~AP_TPAGE_SIDELOAD_MASK);  // see case 0x64

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(activeDrawEnv.tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, 8, 8);
		MakeTexcoordRect(firstVertex, &poly->u0, activeDrawEnv.tpage, poly->clut, 8, 8);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 3;
	}
	case 0x78:
	{
		TILE_16 *poly = (TILE_16 *)polyTag;

		AddSplit(semiTrans, false, false);

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, 16, 16);
		MakeTexcoordQuadZero(firstVertex, 0);
		MakeColourQuad(firstVertex, true, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 2;
	}
	case 0x7C:
	{
		SPRT_16 *poly = (SPRT_16 *)polyTag;

		activeDrawEnv.tpage = (u16)(NativeSanityClearTag(activeDrawEnv.tpage) & ~AP_TPAGE_SIDELOAD_MASK);  // see case 0x64

		AddSplit(semiTrans, true, NativeGpu_TPageOverlapsActiveDrawPage(activeDrawEnv.tpage));

		GrVertex *firstVertex = &s_gpu.vertexBuffer[s_gpu.vertexIndex];
		MakeVertexRect(firstVertex, &poly->x0, 16, 16);
		MakeTexcoordRect(firstVertex, &poly->u0, activeDrawEnv.tpage, poly->clut, 16, 16);
		MakeColourQuad(firstVertex, shadeTexOn, &poly->r0, &poly->r0, &poly->r0, &poly->r0);

		TriangulateQuad();

		s_gpu.vertexIndex += 6;

		return 3;
	}
	}
	return 0;
}

internal int ProcessDrawEnv(P_TAG *polyTag)
{
	const u32 *codePtr = (u32 *)&polyTag->pad0;
	int processedLongs = 0;
	bool fullDrawEnvPacket = false;
	for (int i = 0; i < polyTag->len; ++i)
	{
		const u32 code = codePtr[i];
		const int primType = code >> 24 & 0xF0;
		const int primSubType = code >> 24 & 0x0F;

		// NOTE(aalhendi): CTR can pack draw-env commands, tagless geometry,
		// and more draw-env commands into one OT entry. Stop at the first
		// non-E command so ParseTaglessPrimitive owns the geometry payload.
		if (primType != 0xE0)
		{
			return processedLongs;
		}

		switch (primSubType)
		{
		case 0x1:
		{
			// DR_TPAGE
			activeDrawEnv.tpage = (code & 0x1FF);
			activeDrawEnv.dtd = (code >> 9) & 1;
			// NOTE(aalhendi): Standalone DR_TPAGE packets use the same E1 word
			// for blend changes; only full DRAWENV packets retarget native
			// on-screen/offscreen rendering.
			if (fullDrawEnvPacket)
			{
				activeDrawEnv.dfe = (code >> 10) & 1;
			}
			break;
		}
		case 0x2:
		{
			// DR_TWIN
			activeDrawEnv.tw.w = (code & 0x1F);
			activeDrawEnv.tw.h = ((code >> 5) & 0x1F);
			activeDrawEnv.tw.x = ((code >> 10) & 0x1F);
			activeDrawEnv.tw.y = ((code >> 15) & 0x1F);
			break;
		}
		case 0x3:
		{
			// DR_AREA
			activeDrawEnv.clip.x = code & 1023;
			activeDrawEnv.clip.y = (code >> 10) & 1023;
			fullDrawEnvPacket = true;
			break;
		}
		case 0x4:
		{
			// DR_AREA (second part)
			activeDrawEnv.clip.w = code & 1023;
			activeDrawEnv.clip.h = (code >> 10) & 1023;

			activeDrawEnv.clip.w = activeDrawEnv.clip.w - activeDrawEnv.clip.x + 1;
			activeDrawEnv.clip.h = activeDrawEnv.clip.h - activeDrawEnv.clip.y + 1;
			fullDrawEnvPacket = true;
			break;
		}
		case 0x5:
		{
			// DR_OFFSET
			activeDrawEnv.ofs[0] = NativeGpu_SignExtend11(code);
			activeDrawEnv.ofs[1] = NativeGpu_SignExtend11(code >> 11);
			fullDrawEnvPacket = true;
			break;
		}
		case 0x6:
		{
			SetPSXMaskState(code);
			break;
		}
		case 0:
			// NOTE(aalhendi): ctr-native local divergence for CTR OTs. A zero
			// word can be terminal draw-env padding, or the tag word for the
			// next primitive packed into the same OT entry.
			// return processedLongs;
			if (i + 1 != polyTag->len)
			{
				return processedLongs;
			}
			break;
		}
		++processedLongs;
	}

	return processedLongs;
}

internal void ProcessDrawEnvCommand(u32 code)
{
	const int primSubType = code >> 24 & 0x0F;

	switch (primSubType)
	{
	case 0x1:
		activeDrawEnv.tpage = (code & 0x1FF);
		activeDrawEnv.dtd = (code >> 9) & 1;
		break;
	case 0x2:
		activeDrawEnv.tw.w = (code & 0x1F);
		activeDrawEnv.tw.h = ((code >> 5) & 0x1F);
		activeDrawEnv.tw.x = ((code >> 10) & 0x1F);
		activeDrawEnv.tw.y = ((code >> 15) & 0x1F);
		break;
	case 0x3:
		activeDrawEnv.clip.x = code & 1023;
		activeDrawEnv.clip.y = (code >> 10) & 1023;
		break;
	case 0x4:
		activeDrawEnv.clip.w = code & 1023;
		activeDrawEnv.clip.h = (code >> 10) & 1023;
		activeDrawEnv.clip.w = activeDrawEnv.clip.w - activeDrawEnv.clip.x + 1;
		activeDrawEnv.clip.h = activeDrawEnv.clip.h - activeDrawEnv.clip.y + 1;
		break;
	case 0x5:
		activeDrawEnv.ofs[0] = NativeGpu_SignExtend11(code);
		activeDrawEnv.ofs[1] = NativeGpu_SignExtend11(code >> 11);
		break;
	case 0x6:
		SetPSXMaskState(code);
		break;
	}
}

internal int ProcessPsyXPrims(P_TAG *polyTag)
{
	const int primSubType = polyTag->code & 0x0F;

	switch (primSubType)
	{
	case 0x01:
	{
		DR_PSYX_TEX *psytex = (DR_PSYX_TEX *)polyTag;
		s_gpu.overrideTexture = psytex->code[0] & 0xFFFFFF;
		s_gpu.overrideTextureWidth = psytex->code[1] & 0xFFF;
		s_gpu.overrideTextureHeight = psytex->code[1] >> 16 & 0xFFF;
		return 2;
	}
	case 0x02:
	{
		// [A] Psy-X custom debug marker packet
		DR_PSYX_DBGMARKER *psydbg = (DR_PSYX_DBGMARKER *)polyTag;
		s_gpu.currentSplitDebugText = psydbg->text;
		return 2;
	}
	}

	return 0;
}

// Processes primitive
// returns processed primitive primLength in longs
int ParsePrimitive(P_TAG *polyTag)
{
	const int primType = polyTag->code & 0xF0;
	const int primFirstVertex = s_gpu.vertexIndex;

	int primLength = 0;
	bool handledZeroLength = false;

	switch (primType)
	{
	case 0x00:
	{
		const int primSubType = polyTag->code & 0x0F;
		const u32 *codePtr = (u32 *)&polyTag->pad0;
		// NOTE(aalhendi): ctr-native local divergence. CTR RenderWeather can
		// emit a retail length-2 zero packet when weather is enabled but the
		// level has no fill-mode payload. The PSX consumes it by tag length;
		// the native parser must advance past it too.
		if (polyTag->len == 2 && codePtr[0] == 0 && codePtr[1] == 0)
		{
			primLength = 2;
		}
		else if (polyTag->len == 0 && *(u32 *)polyTag == 0)
		{
			// CTR ghost transparency packets include raw GPU NOP words between
			// draw-mode changes and triangle commands. They consume exactly one
			// command word; ParsePrimitivesLinkedList adds P_LEN to the return.
			handledZeroLength = true;
		}
		else if (primSubType == 0x0)
		{
			primLength = 3;
		}
		else if (primSubType == 0x1)
		{
			DR_MOVE *drmove = (DR_MOVE *)polyTag;
			const u32 rectPos = drmove->code[2];
			const u32 rectSize = drmove->code[4];

			const int y = drmove->code[3] >> 0x10 & 0xFFFF;
			const int x = drmove->code[3] & 0xFFFF;

			RECT16 rect;
			rect.x = (s16)(rectPos & 0xffff);
			rect.y = (s16)(rectPos >> 16);
			rect.w = (s16)(rectSize & 0xffff);
			rect.h = (s16)(rectSize >> 16);

			if (NativeGpu_HasPendingSplits())
			{
				DrawAllSplits();
			}
			MoveImage(&rect, x, y);
			primLength = 5;
		}
		else if (primSubType == 0x2)
		{
			// NOTE(aalhendi): ctr-native local divergence. CTR emits retail
			// FILL packets in OTs; the old PsyCross parser did not consume them, which caused
			// zero-length primitive spam.
			TILE *fill = (TILE *)polyTag;
			RECT16 rect;

			rect.x = fill->x0;
			rect.y = fill->y0;
			rect.w = fill->w;
			rect.h = fill->h;

			if (NativeGpu_HasPendingSplits())
			{
				DrawAllSplits();
			}
			ClearImage(&rect, fill->r0, fill->g0, fill->b0);
			primLength = 3;
		}
		break;
	}
	case 0x20:
		// Flat polygons
		primLength = ProcessFlatPoly(polyTag);
		break;
	case 0x30:
		// Gouraud shaded polygons
		primLength = ProcessGouraudPoly(polyTag);
		break;
	case 0x40:
		// Flat (single colour) Lines
		primLength = ProcessFlatLines(polyTag);
		break;
	case 0x50:
		// Gouraud lines
		primLength = ProcessGouraudLines(polyTag);
		break;
	case 0x60:
	case 0x70:
		// TILE and SPRT
		primLength = ProcessTileAndSprt(polyTag);
		break;
	case 0xA0:
		// DR_LOAD
		{
			DR_LOAD *drload = (DR_LOAD *)polyTag;
			const u32 rectPos = drload->code[1];
			const u32 rectSize = drload->code[2];

			RECT16 rect;
			rect.x = (s16)(rectPos & 0xffff);
			rect.y = (s16)(rectPos >> 16);
			rect.w = (s16)(rectSize & 0xffff);
			rect.h = (s16)(rectSize >> 16);

			LoadImage(&rect, (uint32_t *)drload->p);

			// TODO(aalhendi): Audit whether CTR ever appends additional GPU
			// commands after a DR_LOAD payload in the same packet.
		}
		primLength = getlen(polyTag);
		break;
	case 0xB0:
		// [A] Psy-X custom primitives
		primLength = ProcessPsyXPrims(polyTag);
		break;
	case 0xE0:
		// Draw Env setup
		primLength = ProcessDrawEnv(polyTag);
		break;
		// default:
		//	NATIVE_GPU_ERROR("got %0x primitive\n", primType);
	}

	// Keep the primitive's vertices only if all of them fit the uploaded
	// buffer; otherwise drop it whole (DrawAllSplits reports the drops).
	s_gpu.vertexIndex = NativeGpuVertexBudget_Commit(&s_gpu.vertexOverflow, primFirstVertex, s_gpu.vertexIndex, (int)MAX_VERTEX_BUFFER_SIZE);

	if (primLength == 0 && !handledZeroLength)
	{
		NATIVE_GPU_ERROR("Unhandled zero length %0x primitive\n", primType);
	}

	return primLength;
}

int ParseTaglessPrimitive(u32 *command)
{
	const u32 code = *command;
	const int primType = (code >> 24) & 0xF0;

	if (code == 0)
	{
		return 1;
	}

	if (primType == 0xE0)
	{
		ProcessDrawEnvCommand(code);
		return 1;
	}

	P_TAG *polyTag = (P_TAG *)(command - P_LEN);
	int primLength = ParsePrimitive(polyTag);

	if (primLength == 0)
	{
		NATIVE_GPU_ERROR("Unhandled tagless primitive %08x\n", code);
		return 1;
	}

	return primLength;
}
