#include <common.h>
#if defined(CTR_NATIVE)
#include "../../platform/native_clip_scratch.h"
#endif

int MainDB_GetClipSize(u32 levelID, int numPlyrCurrGame)
{
	// NOTE(aalhendi): Keep the shared result in v0 so GCC retains the retail return join.
	register s32 clipSize CTR_PSX_REGISTER("$2");

	switch (levelID)
	{
	case ADVENTURE_GARAGE:
		return 24000;
	case MAIN_MENU_LEVEL:
		return 16;
	case SEWER_SPEEDWAY:
		return 6000;
	case MYSTERY_CAVES:
		return 2500;
	case PAPU_PYRAMID:
	case POLAR_PASS:
		clipSize = 2500;
		if (numPlyrCurrGame < 3)
		{
			clipSize = 3000;
		}
		break;
	default:
		clipSize = 3000;
		break;
	}
	CTR_PSX_KEEP_VALUE_RELAXED(clipSize);
	return clipSize;
}

// The per-player clip-record entry count the game actually allocates and
// bounds its writers with. Retail's table above stays as retail computes it;
// native gives each player an even share of the whole process-owned buffer,
// which always covers the scaled table (see platform/native_clip_scratch.h).
// Allocation (MainInit_JitPoolsNew), the checkpoint rebind and the writers'
// end test must all ask here, never the retail table directly, or the slices
// and the end test disagree.
int MainDB_GetClipEntries(u32 levelID, int numPlyrCurrGame)
{
#if defined(CTR_NATIVE)
	(void)levelID;
	return (int)NativeClipScratch_PlayerEntries((u32)numPlyrCurrGame);
#else
	return MainDB_GetClipSize(levelID, numPlyrCurrGame);
#endif
}

void MainDB_PrimMem(struct PrimMem *primMem, u32 sizeInput)
{
	// NOTE(aalhendi): Retail keeps the requested and aligned size in s0 across allocation.
	register u32 size CTR_PSX_REGISTER("$16") = sizeInput;
	u8 *allocation;
	u8 *end;

	allocation = MEMPACK_AllocMem(size, sdata_static.s_PrimMem);
	primMem->capacityBytes = size;
	// Capacity keeps the request; the usable end is rounded down to a word.
	size = (size >> 2) << 2;
	primMem->allocationStart = allocation;
	primMem->cursor = allocation;
	primMem->start = allocation;
	end = allocation + size;
	primMem->end = end;
	primMem->guardEnd = end - 0x100;
}

#if defined(CTR_NATIVE)
// MainDB_PrimMem over a buffer the caller owns instead of a MEMPACK allocation.
void MainDB_PrimMemAt(struct PrimMem *primMem, void *buffer, u32 size)
{
	u8 *end = (u8 *)buffer + ((size >> 2) << 2);

	primMem->capacityBytes = size;
	primMem->allocationStart = buffer;
	primMem->cursor = buffer;
	primMem->start = buffer;
	primMem->end = end;
	primMem->guardEnd = end - 0x100;
}
#endif

void MainDB_OTMem(struct OTMem *otMem, u32 sizeInput)
{
	// NOTE(aalhendi): Retail keeps the requested and aligned size in s0 across allocation.
	register u32 size CTR_PSX_REGISTER("$16") = sizeInput;
	u8 *allocation;
	u8 *end;

	allocation = MEMPACK_AllocMem(size, sdata_static.s_OTMem);
	otMem->capacityBytes = size;
	// Capacity keeps the request; the usable end is rounded down to a word.
	size = (size >> 2) << 2;
	otMem->cursor = (u32 *)allocation;
	otMem->start = (u32 *)allocation;
	end = allocation + size;
	otMem->end = (u32 *)end;
}

#if defined(CTR_NATIVE)
// MainDB_OTMem over a buffer the caller owns instead of a MEMPACK allocation.
void MainDB_OTMemAt(struct OTMem *otMem, void *buffer, u32 size)
{
	otMem->capacityBytes = size;
	otMem->cursor = (u32 *)buffer;
	otMem->start = (u32 *)buffer;
	otMem->end = (u32 *)((u8 *)buffer + ((size >> 2) << 2));
}
#endif
