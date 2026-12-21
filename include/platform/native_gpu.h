/*
 * Derived from REDRIVER2/PsyCross MIT source:
 * externals/PsyCross/src/gpu/PsyX_GPU.h
 * See THIRD_PARTY_NOTICES.md for copyright and license details.
 */

#ifndef NATIVE_GPU_H
#define NATIVE_GPU_H

#include <macros.h>
#include <psx/libgte.h>
#include <psx/libgpu.h>

extern DISPENV activeDispEnv;
extern DRAWENV activeDrawEnv;
extern int g_GPUDisabledState;

int NativeGpu_HasPendingSplits(void);

// AP sideloaded texture. Register once; an individual primitive opts in by
// setting AP_TPAGE_SIDELOAD_BIT in its own tpage word, so the scope is
// per-primitive and retail draws are untouched.
//
// Bit 15 is free FOR THE PRIMITIVES THAT CAN CARRY IT. Every decoder a flagged
// primitive reaches reads below it (page 0-4, blend 5-6, depth 7-8, dither 9),
// and DR_TPAGE masks to 0x1ff. It is NOT true that nothing in the codebase
// looks above bit 9: DrawLevelOvr1P_IsPlausibleTextureLayout tests
// `(tpage & 0xfe00) == 0` and would reject a flagged word. That check only ever
// sees level quad-block TextureLayouts, which are never AP-owned, so it cannot
// see this flag -- but do not widen where the flag is set without re-checking
// it. Retail primitives cannot set the bit at all: their tpage words come from
// fixed disc data or from code-synthesized values that top out at bit 11.
//
// Sprites are the one path that reads a tpage they do not own -- the persistent
// activeDrawEnv one -- so the SPRT handlers strip this bit before use.
#define AP_TPAGE_SIDELOAD_BIT 0x8000
// Independent retail-letter atlas (#203). Both flags are AP-owned model
// layouts only, never level quadblocks or sprite draw environments.
#define AP_TPAGE_TRIAL_LETTER_BIT 0x4000
#define AP_TPAGE_SIDELOAD_MASK (AP_TPAGE_SIDELOAD_BIT | AP_TPAGE_TRIAL_LETTER_BIT)
// The track-fill time crate atlas (NativeGpu_SetTimeCrateTexture): the
// sideload bit plus code 15 of the sanity field (bits 10-13), a code
// NativeSanityDecodeTag never yields, since both high bits together already
// mean the racer bank. Set on AP-owned model layouts only (ap/ap_track_fill.c).
#define AP_TPAGE_TIME_CRATE_FIELD 0x3c00
#define AP_TPAGE_TIME_CRATE_BITS (AP_TPAGE_SIDELOAD_BIT | AP_TPAGE_TIME_CRATE_FIELD)
// The low page bits are unused by sideloaded RGBA samplers. Time-crate
// page zero remains the ordinary track-fill atlas.
#define AP_RELIC_TEXTURE_PAGES 2
#define AP_RELIC_TEXTURE_SIZE 256
void NativeGpu_SetRelicTexture(unsigned page, unsigned int texture);
// Both bits: the racer VRAM bank (NativeGpu_SetRacerBankTexture), a second
// VRAM of the same format that the custom racers' portraits live in. The
// primitive keeps its page, palette and colour depth; only the texture it
// samples changes. Set on racer icons only (platform/native_racers.c).
#define NATIVE_TPAGE_RACER_BANK (AP_TPAGE_SIDELOAD_BIT | AP_TPAGE_TRIAL_LETTER_BIT)

// Level depth. DrawLevelOvr1P..4P write all of the level's primitives in one
// run of the frame's primitive arena; the frame code reports that run here
// (db is the double-buffer index, NULL/NULL clears it, and the water runs,
// when the arena resets). With PGXP depth, solid texels test and write depth,
// and water tests that depth without writing (NativeRenderer_SetDepthMode).
void NativeGpu_SetLevelPrimRange(int db, const void *start, const void *end);

// The water buckets report the runs of primitives they wrote, in the frame
// whose level range was cleared last.
void NativeGpu_AddLevelWaterRange(const void *start, const void *end);

// The near-plane clip records' consumer reports the runs of primitives it
// wrote, the same way: the GPU draws them however large (NativeGpu_HardwareSkipsTriangle).
void NativeGpu_AddLevelClippedRange(const void *start, const void *end);
void NativeGpu_AddCharacterPreviewRange(const void *start, const void *end);

// Split-line and reflected models composite in ordering-table order.
void NativeGpu_AddSplitInstanceRange(const void *start, const void *end);

// RenderBucket_Execute reports the runs of primitives a 3D world instance drew
// (excluding UI/screenspace, split-line, reflective and character-preview models).
// On PGXP TEXTURES/FULL they join the level depth pass using their world-scaled
// depth (depthShift from RenderBucket_DepthShift), so models behind walls are
// occluded and models in front of walls are not overwritten by OT bias.
void NativeGpu_AddWorldInstanceRange(const void *start, const void *end, int depthShift);

// RenderBucket_Execute reports the runs of primitives a converted track's mover
// drew (game/ConvertedTrack/Mover.c). In a depth-tested level they test and write
// depth as the level's own polygons do, so a cog, the column through it and the
// road over a wheel hide each other where they are, not by ordering table order.
// depthShift: how far the instance's units are shifted left of the world's
// (RenderBucket_DepthShift), which its PGXP depths carry.
void NativeGpu_AddMoverRange(const void *start, const void *end, int depthShift);

// A level whose configFlags carry LEVEL_CONFIG_DEPTH_TESTED was made for a
// depth buffer (a converted Mario Kart DS course: fences, billboards and signs
// a few units in front of the walls they hang on). Movers join the level depth
// pass, and translucent surfaces test depth after the solid geometry.
// Retail levels never set the bit.
#define LEVEL_CONFIG_DEPTH_TESTED 0x80000000u
void NativeGpu_SetLevelDepthTested(int depthTested);

void NativeGpu_SetSideloadTexture(unsigned int texture, int width, int height);
void NativeGpu_SetTrialLetterTexture(unsigned int texture, int width, int height);
void NativeGpu_SetTimeCrateTexture(unsigned int texture, int width, int height);
void NativeGpu_SetRacerBankTexture(unsigned int texture);
void ClearSplits(void);
void DrawAllSplits(void);
void ParsePrimitivesLinkedList(u32 *p, int singlePrimitive);
int NativeGpu_GetStateSize(void);
int NativeGpu_CaptureState(void *dst, int dstSize);
int NativeGpu_RestoreState(const void *src, int srcSize);

#endif
