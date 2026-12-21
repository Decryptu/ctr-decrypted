#include <common.h>

#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_tracks.h>
#include <platform/native_draw_distance.h>
#include "../../ap/ap_instance_pool_logic.h"
#endif

#if defined(CTR_NATIVE)
#include "../../platform/native_spawn_pools.h"
#include <platform/native_memory.h>
#include <platform/native_psx_space.h>

// JitPool_Init with caller-owned storage instead of MEMPACK (issue #205).
static void MainInit_NativePoolAt(struct JitPool *AP, int maxItems, int itemSize, void *storage)
{
	memset(AP, 0, sizeof(struct JitPool));
	AP->maxItems = maxItems;
	AP->itemSize = itemSize;
	AP->poolSize = maxItems * itemSize;
	AP->ptrPoolData = storage;
	JitPool_Clear(AP);
}

// Issue #205: size the four pools every INSTANCE_BirthWithThread draws from
// (thread, instance, small and medium stack) with headroom over retail, in the
// native spawn-pool reserve rather than MEMPACK. Returns the render bucket
// sized for the enlarged instance pool, or NULL when the reserve cannot hold
// even the retail counts; the caller then takes the retail path unchanged.
static void *MainInit_NativeSpawnPools(struct GameTracker *gGT, const struct NativeSpawnPoolRequest *req)
{
	struct NativeSpawnPoolPlan plan;
	u8 *reserve = (u8 *)Platform_GetSpawnPoolReserve();

	if ((((uintptr_t)reserve & 3u) != 0u) || !NativeSpawnPools_Plan(req, &plan))
	{
#ifdef CTR_AP
		char apmsg[128];
		snprintf(apmsg, sizeof apmsg, "[AP POOL] native spawn pools do not fit the reserve (inst=%d size=%u); retail pools used\n",
		         req->retailInstances, (unsigned)req->instanceItemSize);
		AP_LogLine(apmsg);
#endif
		return NULL;
	}

	MainInit_NativePoolAt(&gGT->JitPools.thread, plan.threadItems, sizeof(struct Thread), reserve + plan.threadOffset);
	MainInit_NativePoolAt(&gGT->JitPools.instance, plan.instanceItems, (int)req->instanceItemSize, reserve + plan.instanceOffset);
	MainInit_NativePoolAt(&gGT->JitPools.smallStack, plan.smallItems, THREAD_SMALL_STACK_SIZE, reserve + plan.smallOffset);
	MainInit_NativePoolAt(&gGT->JitPools.mediumStack, plan.mediumItems, THREAD_MEDIUM_STACK_SIZE, reserve + plan.mediumOffset);

#ifdef CTR_AP
	{
		char apmsg[160];
		snprintf(apmsg, sizeof apmsg,
		         "[AP POOL] native spawn pools thread=%d inst=%d small=%d medium=%d (retail %d/%d/%d/%d) reserve=%u/%u\n",
		         plan.threadItems, plan.instanceItems, plan.smallItems, plan.mediumItems, req->retailThreads, req->retailInstances,
		         req->retailSmall, req->retailMedium, (unsigned)plan.totalBytes, (unsigned)req->reserveBytes);
		AP_LogLine(apmsg);
	}
#endif

	return reserve + plan.bucketOffset;
}
#endif

#ifdef CTR_NATIVE
// A level made with CrashTeamEditor (every custom track) carries VisMem lists
// for player 1 only; retail LEVs carry all four. Give each missing player its
// own lists, sized for this level, so split screen has somewhere to put that
// player's visibility and render lists. They are in PSX space, since the
// VisMem's list pointers are PSX addresses.
// One player's list k, zeroed and at least bytes long; kept across levels.
static void *MainInit_VisMemHostList(int player, int k, size_t bytes)
{
	static void *s_lists[4][3];
	static size_t s_sizes[4][3];

	if (s_sizes[player][k] < bytes)
	{
		void *grown = PsxSpace_Alloc(bytes);
		if (grown == NULL)
			return NULL;
		PsxSpace_Free(s_lists[player][k]);
		s_lists[player][k] = grown;
		s_sizes[player][k] = bytes;
	}
	memset(s_lists[player][k], 0, bytes);
	return s_lists[player][k];
}

static void MainInit_FillMissingVisMem(struct VisMem *visMem, const struct mesh_info *mesh, int numPlyr)
{
	if (mesh == NULL)
		return;

	const size_t leafBytes = ((size_t)((mesh->numBspNodes + 0x1f) >> 5) << 2) + 4;
	const size_t faceBytes = ((size_t)((mesh->numQuadBlock + 0x1f) >> 5) << 2) + 4;
	const size_t bspBytes = (size_t)mesh->numBspNodes * sizeof(struct VisMemBspListNode) + 4;

	for (int i = 1; i < numPlyr && i < 4; i++)
	{
		if (PSX_GET(visMem->visLeafList[i]) == NULL)
			PSX_SET(visMem->visLeafList[i], MainInit_VisMemHostList(i, 0, leafBytes));
		if (PSX_GET(visMem->visFaceList[i]) == NULL)
			PSX_SET(visMem->visFaceList[i], MainInit_VisMemHostList(i, 1, faceBytes));
		if (PSX_GET(visMem->bspList[i]) == NULL)
			PSX_SET(visMem->bspList[i], MainInit_VisMemHostList(i, 2, bspBytes));
	}
}

static void MainInit_InitVisMemBspListNodes(struct VisMem *visMem, struct mesh_info *mesh)
{
	if (mesh == NULL || PSX_GET(mesh->bspRoot) == NULL)
	{
		return;
	}

	for (int playerIndex = 0; playerIndex < 4; playerIndex++)
	{
		struct VisMemBspListNode *bspList = PSX_GET(visMem->bspList[playerIndex]);

		if (bspList == NULL)
		{
			continue;
		}

		for (int bspIndex = 0; bspIndex < mesh->numBspNodes; bspIndex++)
		{
			// NOTE(aalhendi): Native 226 reads the retained BSP pointer; RenderLists only rewrites the link word.
			PSX_SET(bspList[bspIndex].next, NULL);
			PSX_SET(bspList[bspIndex].bsp, &PSX_GET(mesh->bspRoot)[bspIndex]);
		}
	}
}
#endif

void MainInit_VisMem(struct GameTracker *gGT)
{
	struct VisMem *visMem = PSX_GET(gGT->level1->visMem);
	gGT->visMem1 = visMem;

	if (visMem == NULL)
	{
		return;
	}

	for (int i = 0; i < gGT->numPlyrCurrGame; i++)
	{
		PSX_SET(visMem->visLeafSrc[i], NULL);
		PSX_SET(visMem->visFaceSrc[i], NULL);
		PSX_SET(visMem->visOVertSrc[i], NULL);
		PSX_SET(visMem->visSCVertSrc[i], NULL);
	}

#ifdef CTR_NATIVE
	MainInit_FillMissingVisMem(visMem, PSX_GET(gGT->level1->ptr_mesh_info), gGT->numPlyrCurrGame);
	MainInit_InitVisMemBspListNodes(visMem, PSX_GET(gGT->level1->ptr_mesh_info));
	MainFrame_BuildEverVisibleLeafs(PSX_GET(gGT->level1->ptr_mesh_info));
#endif
}

void MainInit_RainBuffer(struct GameTracker *gGT)
{
	u8 numPlyr = gGT->numPlyrCurrGame;

	if (numPlyr == 0)
	{
		return;
	}

	for (int i = 0; i < numPlyr; i++)
	{
		struct RainBuffer *dst = &gGT->rainBuffer[i];
		const u32 *srcWords = (const u32 *)(const void *)&gGT->level1->rainBuffer;
		u32 *dstWords = (u32 *)(void *)dst;

		for (int word = 0; word < (int)(sizeof(struct RainBuffer) / sizeof(u32)); word += 4)
		{
			dstWords[word + 0] = srcWords[word + 0];
			dstWords[word + 1] = srcWords[word + 1];
			dstWords[word + 2] = srcWords[word + 2];
			dstWords[word + 3] = srcWords[word + 3];
		}

		dst->numParticles_curr /= numPlyr;
		dst->numParticles_max = (s16)((u16)dst->numParticles_max / numPlyr);
	}
}

static int MainInit_GetPrimMemSize(struct GameTracker *gGT)
{
	int levelID;

	// adv garage
	if (gGT->levelID == ADVENTURE_GARAGE)
	{
		return 0x1b800;
	}

#ifdef CTR_AP
	// A4-60c: the hub behind name entry keeps the hub's adventure budget, not
	// the 0x17c00 of a menu level; its camera stays at driving height.
	if (AP_HubNameEntry_IsBackdropLevel(gGT->levelID))
	{
		return AP_HNE_PRIM_BYTES;
	}
#endif

	// main menu
	if ((gGT->gameMode1 & MAIN_MENU) != 0)
	{
		return 0x17c00;
	}

	levelID = gGT->levelID;

	switch (gGT->numPlyrCurrGame)
	{
	case 0:
		return 0x25800;

	case 1:
		if ((gGT->gameMode1 & ADVENTURE_ARENA) != 0)
		{
			return 0x1c000;
		}

		if ((u32)(levelID - INTRO_RACE_TODAY) < 9)
		{
			return 0x1e000;
		}

		if (levelID < GEM_STONE_VALLEY)
		{
			return data.primMem_SizePerLEV_1P[levelID] << 10;
		}

		return 0x17c00;

	case 2:
		if (levelID < GEM_STONE_VALLEY)
		{
			return data.primMem_SizePerLEV_2P[levelID] << 10;
		}

		return 0x1e000;

	case 3:
	case 4:
		if (levelID < GEM_STONE_VALLEY)
		{
			return data.primMem_SizePerLEV_4P[levelID] << 10;
		}

		return 0x25800;

	default:
		return 0;
	}
}

void MainInit_PrimMem(struct GameTracker *gGT)
{
	int size = MainInit_GetPrimMemSize(gGT);

	if (size == 0)
	{
		return;
	}

#if defined(CTR_NATIVE)
	// The PS1 carved both arenas out of its 2 MiB of RAM, sized per level for
	// what retail draws. Native draws more than that (increase_draw_distance,
	// custom tracks, the adventure hub already reached 93% of its budget), and
	// a frame that runs out drops the rest of its level geometry: the buckets
	// go far to near, so the floor under the camera is what disappears. The
	// arenas live in host memory instead, the same size for every level and
	// player count, and MEMPACK keeps its retail layout minus these bytes.
	(void)size;
	MainDB_PrimMemAt(&gGT->db[0].primMem, Platform_GetPrimArena(0), Platform_GetPrimArenaSize());
	MainDB_PrimMemAt(&gGT->db[1].primMem, Platform_GetPrimArena(1), Platform_GetPrimArenaSize());
#else
	MainDB_PrimMem(&gGT->db[0].primMem, size);
	MainDB_PrimMem(&gGT->db[1].primMem, size);
#endif
#if defined(CTR_NATIVE)
	// PGXP keeps one shadow slot per word of the two primitive arenas, so a
	// primitive's precise vertices are found by address without hashing. The
	// arenas are consecutive MEMPACK allocations; register their combined
	// span. Allocated even while PGXP is off so the option can switch live.
	{
		const uintptr_t start0 = (uintptr_t)gGT->db[0].primMem.start;
		const uintptr_t start1 = (uintptr_t)gGT->db[1].primMem.start;
		const uintptr_t end0 = (uintptr_t)gGT->db[0].primMem.end;
		const uintptr_t end1 = (uintptr_t)gGT->db[1].primMem.end;
		const uintptr_t start = start0 < start1 ? start0 : start1;
		const uintptr_t end = end0 > end1 ? end0 : end1;
		NativePgxp_SetPrimRegion((const void *)start, (size_t)(end - start));
	}
#endif
}

void MainInit_JitPoolsReset(struct GameTracker *gGT)
{
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
	AP_RelicRuntimeReset();
#endif
	JitPool_Clear(&gGT->JitPools.thread);
	JitPool_Clear(&gGT->JitPools.instance);
#if defined(CTR_AP) || defined(CTR_BOX_AUTHORING)
	// AP spawn entries retain pointers into the instance pool. A same-map
	// restart clears that pool without calling MainInit_JitPoolsNew, so those
	// pointers must be invalidated at the clear boundary itself.
	AP_Spawn_OnPoolReset();
#endif
	JitPool_Clear(&gGT->JitPools.smallStack);
	JitPool_Clear(&gGT->JitPools.mediumStack);
	JitPool_Clear(&gGT->JitPools.largeStack);
	JitPool_Clear(&gGT->JitPools.particle);
	JitPool_Clear(&gGT->JitPools.oscillator);
	JitPool_Clear(&gGT->JitPools.rain);
}

void MainInit_OTMem(struct GameTracker *gGT)
{
	int size;
	u32 gameMode = gGT->gameMode1;

#ifdef CTR_AP
	// A4-60c: the hub behind name entry gets the hub's ordering table.
	if (AP_HubNameEntry_IsBackdropLevel(gGT->levelID))
	{
		size = AP_HNE_OT_BYTES;
		goto EndFunc;
	}
#endif

	if ((gameMode & MAIN_MENU) != 0)
	{
		size = 0x1800;
		goto EndFunc;
	}

	if ((gameMode & ADVENTURE_ARENA) != 0)
	{
		size = 0x2c00;
		goto EndFunc;
	}

	if ((gameMode & BATTLE_MODE) != 0)
	{
		size = 0x8000;
		goto EndFunc;
	}

	// 1P/2P mode
	if (gGT->numPlyrCurrGame < 3)
	{
		size = 0x2000;
		goto EndFunc;
	}

	// 3P/4P mode
	size = 0x3000;

EndFunc:

#if defined(CTR_NATIVE)
	// Host memory, one size for every mode (Platform_GetOTArena): a converted
	// track's large moving models fill retail's table, and what does not fit
	// is not drawn. MEMPACK keeps its retail layout minus these bytes.
	(void)size;
	MainDB_OTMemAt(&gGT->db[0].otMem, Platform_GetOTArena(0), Platform_GetOTArenaSize());
	MainDB_OTMemAt(&gGT->db[1].otMem, Platform_GetOTArena(1), Platform_GetOTArenaSize());
#else
	MainDB_OTMem(&gGT->db[0].otMem, size);
	MainDB_OTMem(&gGT->db[1].otMem, size);
#endif

	// 0x1000 per player, plus 0x18 for linking
	size = ((gGT->numPlyrCurrGame) << 0xC) | 0x18;
	gGT->otSwapchainDB[0] = MEMPACK_AllocMem(size, NULL); // "ot1"
	gGT->otSwapchainDB[1] = MEMPACK_AllocMem(size, NULL); // "ot2"
}

void MainInit_JitPoolsNew(struct GameTracker *gGT)
{
	u32 gameMode = gGT->gameMode1;
	int poolScale = 0x800;
	if ((gameMode & ADVENTURE_ARENA) == 0)
	{
		poolScale = 0x1000;
		if ((gameMode & MAIN_MENU) != 0)
		{
			poolScale = 0x400;
		}
	}

	int renderBucketSize = 0x800;
	if ((gameMode & ADVENTURE_ARENA) == 0)
	{
		renderBucketSize = 0x1000;
		if ((gameMode & MAIN_MENU) != 0)
		{
			renderBucketSize = 0x400;
			if (gGT->levelID == ADVENTURE_GARAGE)
			{
				renderBucketSize = 0x800;
			}
#ifdef CTR_AP
			// A4-60c: the hub behind name entry, like the garage and the hub.
			if (AP_HubNameEntry_IsBackdropLevel(gGT->levelID))
			{
				renderBucketSize = 0x800;
			}
#endif
		}
	}

	MEMPACK_PushState();

	// Issue #205: the thread, instance and small/medium stack pools are
	// initialized together below, in retail's order, once the instance
	// capacity is known. Native places them outside MEMPACK with headroom
	// (platform/native_spawn_pools.h), so the MEMPACK cost notes below apply
	// only to the retail path and to native's fallback when the reserve
	// cannot hold a load.
	int instanceCapacity = renderBucketSize >> 5;
	int instanceItemSize = sizeof(struct Instance) + (sizeof(struct InstDrawPerPlayer) * gGT->numPlyrCurrGame);
#ifdef CTR_AP
	// #56: the AP build births standing warp-pad advert instances vanilla never
	// had (always-3 prize slots per open pad, AH_WarpPad_BuildInstances), so a
	// pad-heavy hub sits close to the vanilla cap (renderBucketSize >> 5 = 128
	// in a hub) and the pause menu's +14 gem births tips it over. Enlarge by a
	// flat +48 over the vanilla per-mode budget: 3 advert slots x up to 10 open
	// pads (24-30) plus the pause menu's +14, with margin. Cost at hub itemSize
	// (252 B single-player): ~12 KB of MEMPACK.
	// NOT a flat 256 total: the native MEMPACK arena is the retail-pressure
	// 0x144e10 window (native_memory.c), not 2 MB, and a flat 256 (+32-56 KB
	// depending on mode) starved the Adventure-entry (levelID 40) load into
	// MEMPACK exhaustion, which spun silently forever — the 0.1.4 RC
	// level-40 freeze. If +48 ever falls short the failure is now benign:
	// Birth3D/Birth2D return NULL, consumers skip the icon, and the
	// [AP POOL] log names the caller (crash path removed by the #56 guards).
	// Nothing indexes this pool by a fixed count; it is walked as a linked
	// free/taken list, so enlargement is iteration-safe.
	// Hub-only: pads and pause gems are the ONLY AP instance extras, and both
	// exist only in adventure hubs. Everywhere else (races, arenas, garage,
	// menus) the vanilla budget was already enough for a full AP release cycle
	// (v0.1.3), and those loads are the tight ones — measured after the RC fix:
	// garage (lvl 40) load keeps ~10 KB with +48 vs ~22 KB without, a race
	// (lvl 9) ~6 KB vs ~18 KB, while a hub keeps ~979 KB either way. Measured
	// hub pause high-water with every pad open: 48 standing + 14 pause gems =
	// 62 vs the vanilla cap of 64 — the #56 crash margin was 2 instances.
	{
		int apInstExtra = 0;
		if ((gGT->levelID >= GEM_STONE_VALLEY) && (gGT->levelID <= CITADEL_CITY))
		{
			apInstExtra = 48;
		}
		// Three world letters plus their three HUD instances on the two trial
		// tracks. No retail pool budget changes outside these destinations.
		if ((gGT->levelID == SLIDE_COLISEUM || gGT->levelID == TURBO_TRACK) &&
		    (gGT->gameMode2 & TOKEN_RACE))
			apInstExtra = 6;
		if (AP_ContentCrystalPad() &&
		    (gGT->levelID == PARKING_LOT || gGT->levelID == THE_NORTH_BOWL || gGT->levelID == LAB_BASEMENT))
			apInstExtra += 20;
		instanceCapacity = (renderBucketSize >> 5) + apInstExtra;
#ifdef CTR_CUSTOM_TRACKS
		int customServing =
#ifdef CTR_CUSTOM_PACKAGES
		    MainRaceTrack_OfflineCustomLoad() ||
#endif
		    CustomTrack_ServingLoad((int)gGT->levelID,
		    (gameMode & ADVENTURE_CUP) != 0, gGT->cup.cupID) ||
		    CustomTrack_OxideFinalServing((int)gGT->levelID, gGT->bossID,
		                                (gameMode & ADVENTURE_BOSS) != 0) ||
		    CustomTrack_GarageVenueServing((int)gGT->levelID, gGT->bossID,
		                                   (gameMode & ADVENTURE_BOSS) != 0) >= 0 ||
		    CustomTrack_CortexTrackServing((int)gGT->levelID,
		                                   (gameMode & ADVENTURE_BOSS) != 0);
		if (gGT->level1 != NULL)
			instanceCapacity = AP_InstancePoolCapacity(instanceCapacity, customServing,
			                                           gGT->level1->numInstances);
#endif
	}
#elif defined(CTR_CUSTOM_PACKAGES)
	// The authoring client without Archipelago: the retail budget, plus the
	// custom-track reservation the AP build makes above. An offline package
	// load is the only way this build serves custom bytes.
	if (gGT->level1 != NULL)
		instanceCapacity = AP_InstancePoolCapacity(instanceCapacity, MainRaceTrack_OfflineCustomLoad(),
		                                           gGT->level1->numInstances);
#endif

#if defined(CTR_NATIVE)
	void *nativeBucket;
	{
		struct NativeSpawnPoolRequest req;
		req.reserveBytes = (uint32_t)Platform_GetSpawnPoolReserveSize();
		req.retailThreads = (renderBucketSize * 3) >> 7;
		req.retailInstances = instanceCapacity;
		req.retailInstanceBudget = renderBucketSize >> 5;
		req.retailSmall = (poolScale * 0x19) >> 10;
		req.retailMedium = poolScale >> 7;
		req.instanceItemSize = (uint32_t)instanceItemSize;
		req.threadItemSize = sizeof(struct Thread);
		req.smallItemSize = THREAD_SMALL_STACK_SIZE;
		req.mediumItemSize = THREAD_MEDIUM_STACK_SIZE;
		req.bucketEntrySize = 2 * sizeof(struct Instance *);
		req.alignment = sizeof(void *);
		req.numPlayers = gGT->numPlyrCurrGame;
		req.retailBucketBytes = (uint32_t)renderBucketSize;
		nativeBucket = MainInit_NativeSpawnPools(gGT, &req);
	}
	if (nativeBucket == NULL)
#endif
	{
		JitPool_Init(&gGT->JitPools.thread, (renderBucketSize * 3) >> 7, sizeof(struct Thread), rdata.s_ThreadPool);
		JitPool_Init(&gGT->JitPools.instance, instanceCapacity, instanceItemSize, rdata.s_InstancePool);
		JitPool_Init(&gGT->JitPools.smallStack, (poolScale * 0x19) >> 10, THREAD_SMALL_STACK_SIZE, rdata.s_SmallStackPool);
		JitPool_Init(&gGT->JitPools.mediumStack, poolScale >> 7, THREAD_MEDIUM_STACK_SIZE, rdata.s_MediumStackPool);
	}

	int numDriver = poolScale >> 9;
	if ((gameMode & MAIN_MENU) != 0)
	{
		numDriver = 4;
	}
	JitPool_Init(&gGT->JitPools.largeStack, numDriver, THREAD_LARGE_STACK_SIZE, rdata.s_LargeStackPool);

	int numParticle = poolScale >> 5;
	JitPool_Init(&gGT->JitPools.particle, numParticle, sizeof(struct Particle), rdata.s_ParticlePool);
	JitPool_Init(&gGT->JitPools.oscillator, numParticle, sizeof(struct ParticleOscillator), rdata.s_OscillatorPool);
	JitPool_Init(&gGT->JitPools.rain, poolScale >> 9, sizeof(struct RainLocal), rdata.s_RainPool);

#ifndef CTR_NATIVE
	gGT->ptrRenderBucketInstance = MEMPACK_AllocMem(renderBucketSize, NULL);
#else
	// The bucket for the retail instance pool: retail's largest, 0x1000 bytes
	// of two-pointer entries, in pointers. Issue #205: the enlarged pool
	// brings its own.
	{
		static struct Instance *s_renderBucket[0x1000 / sizeof(u32)];
		gGT->ptrRenderBucketInstance = s_renderBucket;
	}
	if (nativeBucket != NULL)
		gGT->ptrRenderBucketInstance = nativeBucket;
#endif

	for (int i = 0; i < 3; i++)
	{
		struct JitPool *pool = (struct JitPool *)((char *)&gGT->JitPools.smallStack + (sizeof(struct JitPool) * i));
		for (struct Item *item = pool->free.first; item != NULL; item = item->next)
		{
			*(void **)(item + 1) = item + 1;
		}
	}

	for (int i = 0; i < gGT->numPlyrCurrGame; i++)
	{
		int clipEntries = MainDB_GetClipEntries(gGT->levelID, gGT->numPlyrCurrGame);
#if defined(CTR_NATIVE)
		// Clip records are per-frame render scratch, not gameplay state, and
		// retail's MEMPACK_AllocMem(entries << 2) is the largest single
		// allocation a level load makes. Taking it out of the pack is what
		// stops a heavier racer package from deciding whether the load fits:
		// the arena headroom a level keeps stopped varying with the request
		// this loop used to make. Each player gets its whole share of the
		// buffer, not the retail entry count. See platform/native_clip_scratch.h.
		data.PtrClipBuffer[i] = NativeClipScratch_Player((u32)i, (u32)clipEntries, (u32)gGT->numPlyrCurrGame);
#else
		data.PtrClipBuffer[i] = MEMPACK_AllocMem(clipEntries << 2, NULL);
#endif
	}

#ifdef CTR_AP
	{
		// Headroom telemetry (0.1.4 level-40 freeze follow-up): how much MEMPACK
		// each level-load keeps after the per-level pools + clip buffers. Reads
		// alongside the [AP MEMPACK] exhaustion report and the [AP POOL] pause
		// high-water line to size the instance pool against real hubs.
		// t= as on the sibling [AP POOL] / [AP PERF] lines: same frame timer.
		char apmsg[128];
		snprintf(apmsg, sizeof apmsg, "[AP POOL] jitpools lvl=%d inst=%d free=%d t=%u\n",
#ifdef CTR_CUSTOM_PACKAGES
		         MainRaceTrack_IdentityLevelID(), gGT->JitPools.instance.maxItems, MEMPACK_GetFreeBytes(),
#else
		         gGT->levelID, gGT->JitPools.instance.maxItems, MEMPACK_GetFreeBytes(),
#endif
		         (unsigned)gGT->timer);
		AP_LogLine(apmsg);
	}
#endif
}

void MainInit_Drivers(struct GameTracker *gGT)
{
	u8 numPlyrCurrGame = gGT->numPlyrCurrGame;
	u8 numDrivers;
	int gameMode = gGT->gameMode1;

#ifdef CTR_NATIVE
	UI_LapTime_Reset();
#endif

	for (int i = 0; i < 8; i++)
	{
		gGT->drivers[i] = NULL;
	}

	gGT->numBotsNextGame = 0;

	if ((gameMode & (GAME_CUTSCENE | ADVENTURE_ARENA | MAIN_MENU)) == 0)
	{
		BOTS_Adv_AdjustDifficulty();
	}

#if defined(CTR_NATIVE)
	if (gNativeGhostReplayMode == 0)
	{
		GhostReplay_Init1();
	}
	else
	{
		sdata->boolCanSaveGhost = 0;
		sdata->boolGhostsDrawing = 0;
		sdata->boolReplayHumanGhost = 0;
		sdata->ptrGhostTape[0] = NULL;
		sdata->ptrGhostTape[1] = NULL;
		sdata->GhostRecording.ptrGhost = NULL;
	}
#else
	GhostReplay_Init1();
#endif

	if (LOAD_IsOpen_RacingOrBattle())
	{
		RB_MinePool_Init();
	}

	// Spawn all players,
	// This MUST be in reverse order,
	// because of threadBucket linked list order
	for (int i = numPlyrCurrGame - 1; i >= 0; i--)
	{
		gGT->drivers[i] = VehBirth_Player(i);
	}

	// spawn all AIs
	if ((
	        // exclude cutscene, relic, Time Trial,
	        // Adventure Hub, Main Menu, Battle
	        ((gameMode & 0x2c122020) == 0) &&

	        // numPlyrCurrGame requires AIs
	        (numPlyrCurrGame < 3)) &&
	    (
	        // in Arcade or Adventure
	        (gameMode & (ARCADE_MODE | ADVENTURE_MODE)) != 0))
	{
		// If you're in Boss Mode
		// 0x80000000
		if (gameMode < 0)
		{
			numDrivers = numPlyrCurrGame + 1;
#ifdef CTR_AP
			if (AP_ChaosFinalNow())
			{
				numDrivers = numPlyrCurrGame + AP_ROSTER_CHAOS_RIVALS;
			}
#endif
		}

		// Purple Gem Cup
		else if (

		    // If you are in Adventure cup
		    ((gameMode & ADVENTURE_CUP) != 0) &&

		    // purple gem cup
		    (gGT->cup.cupID == 4))
		{
			numDrivers = numPlyrCurrGame + 4;

#ifdef CTR_CUSTOM_TRACKS
			// A displaced cup races the whole field the track can seat, not the
			// four the boss lineup assumed. The size follows the descriptor's
			// measured spawn count rather than being a constant, because
			// struct Level::DriverSpawn has no count for the engine to check a
			// larger field against. Same serve predicate as the roster and the
			// bytes, so the karts seated and the models loaded for them cannot
			// disagree.
			numDrivers = CustomTrackPolicy_DriverCount(
			    numDrivers, numPlyrCurrGame,
			    CustomTrack_EventFieldSize((int)gGT->levelID, 1, gGT->cup.cupID));
#endif
		}

		else if (numPlyrCurrGame == 1)
		{
			numDrivers = 8;
		}

		else // if (numPlyrCurrGame == 2)
		{
			numDrivers = 6;
		}

#ifdef CTR_AP
		// The roster swap: a field that could not fill without a racer held
		// behind its garage races with fewer karts (ruled 2026-10-30,
		// dispatcher 2026-11-02). Set by this race's load, else -1.
		if (gameMode >= 0 && AP_HitFieldShortSeats() >= 0 && numPlyrCurrGame + AP_HitFieldShortSeats() < numDrivers)
		{
			numDrivers = numPlyrCurrGame + AP_HitFieldShortSeats();
		}
#endif

		// Spawn AIs
		for (int i = numPlyrCurrGame; i < numDrivers; i++)
		{
			// spawn an AI at this character index
			BOTS_Driver_Init(i);
		}

#ifdef CTR_AP
		// [AP HIT] birth line (ruling 6, 2026-09-14): the model each AI was
		// actually born with, and the sideloaded extras, so a log can tell a
		// seated-but-invisible guest from one that was never seated.
		if (AP_HitEncounterEnabled() && numPlyrCurrGame == 1 &&
		    numDrivers > numPlyrCurrGame && (gameMode & ADVENTURE_MODE) != 0)
		{
			char line[400];
			int used = snprintf(line, sizeof line, "[AP HIT] birth lvl=%d ai=[",
			                    (int)gGT->levelID);
			int k;
			for (k = numPlyrCurrGame; k < numDrivers && used < (int)sizeof line - 48; k++)
			{
				struct Driver *d = gGT->drivers[k];
				const char *name = "?";
				if (d != NULL && d->instSelf != NULL && d->instSelf->model != NULL)
					name = d->instSelf->model->name;
				used += snprintf(line + used, sizeof line - used, "%s%d:%d %.16s",
				                 k > numPlyrCurrGame ? "," : "", k,
				                 (int)data.characterIDs[k], name);
			}
			used += snprintf(line + used, sizeof line - used, "] extras=[");
			for (k = 0; k < 3 && used < (int)sizeof line - 24; k++)
			{
				struct Model *m = data.driverModelExtras[k].model;
				if (m != NULL)
					used += snprintf(line + used, sizeof line - used, "%s%.16s",
					                 used > 0 && line[used - 1] != '[' ? "," : "", m->name);
			}
			if (used < (int)sizeof line - 2)
				snprintf(line + used, sizeof line - used, "]\n");
			AP_LogLine(line);
		}
#endif
	}

	// If number of AIs is not zero
	if (gGT->numBotsNextGame != 0)
	{
		// Init AI engine sounds
		EngineAudio_InitOnce(0x10, HOWL_SFX_CENTER_NO_DISTORTION);
		EngineAudio_InitOnce(0x11, HOWL_SFX_CENTER_NO_DISTORTION);
	}

	// if this is main menu
	if ((gameMode & MAIN_MENU) != 0)
	{
		// fill up 4 players
		for (int i = numPlyrCurrGame; i < 4; i++)
		{
			gGT->drivers[i] = VehBirth_Player(i);
		}
	}

	// if you're in time trial, not main menu, not cutscene.
	// basically, if you're in time trial gameplay
	if ((gameMode & GAME_MODE_TIME_TRIAL_GAMEPLAY_MASK) == TIME_TRIAL)
	{
#if defined(CTR_NATIVE)
		if (gNativeGhostReplayMode == 0)
		{
			GhostReplay_Init2();

			GhostTape_Start();

			struct Model **humanPlyrDriverModel = &gGT->threadBuckets[PLAYER].thread->inst->model;

			// that's characterIDs[1] from the MPK
			// humanGhost = *humanPlyrDriverModel,

			// then replace with intended P1 model, unless P1 is a custom racer,
			// which VehBirth_NonGhost already gave its own model
			if (NativeRacers_Driver(0) < 0)
			{
				*humanPlyrDriverModel = data.driverModelExtras[0].model;
#ifdef CTR_AP
				// Character looks (JL2): the intended P1 model goes through the same
				// look choice VehBirth_GetModelByName makes, keeping its timing source.
				*humanPlyrDriverModel = AP_LooksModelFor(data.MetaDataCharacters[data.characterIDs[0]].name_Debug,
				                                         *humanPlyrDriverModel);
#endif
			}
		}
		else
		{
			GhostTape_StartReplayCapture();
		}
#else
		GhostReplay_Init2();

		GhostTape_Start();
#endif
	}
}

void MainInit_FinalizeInit(struct GameTracker *gGT)
{
	int i;
	int numPlyr;
	struct Driver *d;
	struct Level *lev1;
	struct Instance *inst;

	// === Naughty Dog Bug ===
	// Quitting a race while heldItem is warpball,
	// never resets this flag, and then the game
	// can not give warpball again until you reboot
	gGT->gameMode1 &= ~(WARPBALL_HELD);

	// enable collisions with all temporary walls
	// (adv hub doors, tiger temple teeth, etc)
	sdata->doorAccessFlags = 0;

	// add a bookmark
	MEMPACK_PushState();

	gGT->pushBuffer[0].distanceToScreen_PREV = 0x100;
	gGT->pushBuffer[0].distanceToScreen_CURR = 0x100;

	memset(gGT->threadBuckets, 0, sizeof(gGT->threadBuckets));
	gGT->threadBuckets[STATIC].boolCantPause = 1;
	gGT->threadBuckets[WARPPAD].boolCantPause = 1;
	gGT->threadBuckets[CAMERA].boolCantPause = 1;
	gGT->threadBuckets[HUD].boolCantPause = 1;

	// particles
	gGT->particleList_ordinary = NULL;
	gGT->particleList_heatWarp = NULL;
	gGT->numParticles = 0;

	// deadc0ed, FUN_8006c684
	// RNG stuff
	gGT->deadcoed_struct.state0 = 0x30215400;
	gGT->deadcoed_struct.state1 = 0x493583fe;

	for (i = 0; i < 12; i++)
	{
		gGT->DecalMP[i].inst = NULL;
		gGT->DecalMP[i].timer = 1000;

		gGT->DecalMP[i].pb.ptrOT = NULL;
		gGT->DecalMP[i].pb.renderBucketOTRangeEnd = NULL;
	}

	MainInit_JitPoolsReset(gGT);

	lev1 = gGT->level1;

#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Native menu LEVs may publish no restart table.
	if (PSX_GET(lev1->ptr_restart_points) != NULL)
#endif
	// 0x1d7c
	{
		gGT->trackLength_x_numLaps_x_8 = PSX_GET(lev1->ptr_restart_points)[0].distToFinish * gGT->numLaps * 8;
	}

	MainInit_Drivers(gGT);

	// assume 1P fov
	numPlyr = 1;

	// if you are not in main menu
	if ((gGT->gameMode1 & MAIN_MENU) == 0)
	{
		numPlyr = gGT->numPlyrCurrGame;
	}

	// Initialize four PushBuffer, 4 main screens
	PushBuffer_Init(&gGT->pushBuffer[0], 0, numPlyr);
	PushBuffer_Init(&gGT->pushBuffer[1], 1, numPlyr);
	PushBuffer_Init(&gGT->pushBuffer[2], 2, numPlyr);
	PushBuffer_Init(&gGT->pushBuffer[3], 3, numPlyr);

	struct PushBuffer *pb;

	pb = &gGT->pushBuffer_UI;
	PushBuffer_Init(pb, 0, 1);

	pb->rot.x = 0x800;
	PushBuffer_SetPsyqGeom(pb);
	PushBuffer_SetMatrixVP(pb);

	if ((gGT->hudFlags & HUD_FLAG_INIT_UI_INSTANCES) != 0)
	{
#ifdef CTR_AP
		AP_TrialLetters_Register(gGT);
#ifdef CTR_CUSTOM_TRACKS
		AP_TrackFillRegister(gGT);
		AP_RelicRuntimeRegisterHud(gGT);
#endif
#endif
		UI_INSTANCE_InitAll();
	}

	gGT->unk1cac[4] = 2;

	for (i = 0; i < 8; i++)
	{
		// get pointer to player structure of each driver
		d = gGT->drivers[i];

		// if pointer is not nullptr
		if (d == NULL)
		{
			continue;
		}

		inst = d->instSelf;
		if (inst != 0)
		{
			inst->scale = (SVec3){0xccc, 0xccc, 0xccc};
		}

		if (i < gGT->numPlyrCurrGame)
		{
			CAM_Init(&gGT->cameraDC[i], i, d, &gGT->pushBuffer[i]);

			// freeze camera of P1, only in main menu
			if (((gGT->gameMode1 & MAIN_MENU) == 0) || (i < 1))
			{
				// remove frozen camera flag
				gGT->cameraDC[i].flags &= ~CAMERA_FLAG_FROZEN;
			}
			else
			{
				gGT->cameraDC[i].flags |= CAMERA_FLAG_FROZEN;
			}
		}
	}

	if (gGT->levelID == MAIN_MENU_LEVEL)
	{
		// 30 seconds
		gGT->demoCountdownTimer = 900;
	}

	// copy InstDef to InstancePool
	INSTANCE_LevInitAll(PSX_GET(lev1->ptrInstDefs), lev1->numInstances);
#ifdef CTR_AP
	AP_TrialLetters_Spawn(gGT);
	AP_ArcadeCrystals_Spawn(gGT);
#ifdef CTR_CUSTOM_TRACKS
	AP_TrackFillSpawn(gGT);
	AP_TrackFillWeaponSpawn(gGT);
	AP_RelicRuntimeStart(gGT);
#endif
#endif

	// Debug_ToggleNormalSpawn == normal spawn
	if (gGT->Debug_ToggleNormalSpawn != 0)
	{
		MainGameStart_Initialize(gGT, 1);
#if defined(CTR_NATIVE)
		if (gNativeGhostReplayMode != 0)
		{
			NativeGhostInput_BeginPlayback();
		}
#endif
#ifdef CTR_AP
		// #286 attempt boundary: clear the forced-loss latch only when this newly
		// loaded level is an eligible racing level. Hub, menu, cutscene and battle
		// loads reach this call too but leave the latch set.
		AP_RaceAttempt_OnLevelStart(gGT);
		AP_CupSweepOnLevelStart(gGT);
#ifdef CTR_CUSTOM_TRACKS
		AP_ContentCupOnLevelStart(); // #133 PR 5: content-plan cup sweep record
#endif
#endif

		if (gGT->boolDemoMode != 0)
		{
			for (i = 0; i < gGT->numPlyrCurrGame; i++)
			{
				BOTS_Driver_Convert(gGT->drivers[i]);
			}
		}
	}

	// execute all camera thread update functions
	ThTick_RunBucket(gGT->threadBuckets[CAMERA].thread);

// dont write unused variables
#if 0
    // lev -> clearColor rgb
    sdata->LevClearColorRGB[0] = (u32)(char *)(lev1->clearColorRGBA)[0];
    sdata->LevClearColorRGB[1] = (u32)(char *)(lev1->clearColorRGBA)[1];
    sdata->LevClearColorRGB[2] = (u32)(char *)(lev1->clearColorRGBA)[2];
#endif

	// Used in Coco Park, encoded as Blue
	u32 clearColor = lev1->clearColorRGBA;
#ifdef CTR_NATIVE
	// Parking Lot's sky mesh has an open top, whose rim is RGB(4,59,255).
	// Its black clear colour exposes that opening when the camera looks up.
	// Match the rim without changing the disc data or a custom track borrowing
	// this level slot.
	if (gGT->levelID == PARKING_LOT
#ifdef CTR_CUSTOM_TRACKS
	    && !CustomTrack_ServingLoad(gGT->levelID, (gGT->gameMode1 & ADVENTURE_CUP) != 0, gGT->cup.cupID)
#endif
#ifdef CTR_CUSTOM_PACKAGES
	    && !MainRaceTrack_OfflineCustomLoad()
#endif
	)
		clearColor = 0x00ff3b04;
#endif
	*(int *)&gGT->db[0].drawEnv.isbg = clearColor << 8;
	*(int *)&gGT->db[1].drawEnv.isbg = clearColor << 8;

	if ((gGT->numPlyrCurrGame == 1) && (lev1->clearColor[0].enable != 0) && (lev1->clearColor[1].enable != 0))
	{
		// set isbg of both DBs to false
		gGT->db[0].drawEnv.isbg = 0;
		gGT->db[1].drawEnv.isbg = 0;
	}
	else
	{
		// set isbg of both DBs to true
		gGT->db[0].drawEnv.isbg = 1;
		gGT->db[1].drawEnv.isbg = 1;
	}

	if (lev1 != NULL)
	{
		if (PSX_GET(lev1->ptr_mesh_info) != NULL)
		{
			LevInstDef_UnPack(PSX_GET(lev1->ptr_mesh_info));
		}
	}

	MainInit_VisMem(gGT);

	MainInit_RainBuffer(gGT);

#ifdef CTR_NATIVE
	// Extras "Cyan Super Turbo Pads": after the level's own allocations.
	LevSuperTurboPads_Mark(gGT);
#endif

	// animates water, 1P mode
	AnimateWater1P(gGT->timer, lev1->numWaterVertices, PSX_GET(lev1->ptr_water), PSX_GET(lev1->ptr_tex_waterEnvMap), PSX_GET(lev1->visOVertSrc));

	gGT->pushBuffer_UI.fadeFromBlack_desiredResult = 0x1000;
	gGT->pushBuffer_UI.fade_step = 0x200;

	numPlyr = gGT->numPlyrCurrGame;

	// stars
	gGT->stars.numStars = (s16)(lev1->stars.numStars / numPlyr);
	gGT->stars.spread = lev1->stars.spread;
	gGT->stars.seed = lev1->stars.seed;
	gGT->stars.distance = lev1->stars.distance;

	// confetti
	gGT->confetti.numParticles_currWord = 0;
	gGT->confetti.numParticles_max = 0;
	gGT->confetti.vanishRate = 0;
	gGT->confetti.velY = -10;

	for (i = 0; i < 4; i++)
	{
		gGT->winnerIndex[i] = 0;
	}

#if 0
    BOTS_EmptyFunc();
#endif

	if ((gGT->gameMode1 & GAME_CUTSCENE) != 0)
	{
		// freecam mode
		gGT->cameraDC[0].cameraMode = CAMERA_MODE_FREECAM;

		// disable all HUD flags
		gGT->hudFlags = 0;

		CS_Cutscene_Start();
	}

	if ((gGT->gameMode1 & ADVENTURE_ARENA) != 0)
	{
		// 0
		if (gGT->podiumRewardID != NOFUNC)
		{
			CS_Podium_FullScene_Init();
		}
	}

	PickupBots_Init();
}

int MainInit_StringToLevID(char *str)
{
	for (int levelID = 0; levelID < 0x41; levelID++)
	{
		char *debugName = data.metaDataLEV[levelID].name_Debug;

		if (strncmp(debugName, str, strlen(debugName)) == 0)
		{
			return levelID;
		}
	}

	return 0;
}

void MainInit_VRAMClear()
{
	DRAWENV drawEnv;

	struct
	{
		int a;
		s16 b1, b2, c, d, e, f;
	} commands;

	SetDefDrawEnv(&drawEnv, 0, 0, 0x400, 0x200);
	drawEnv.dfe = '\x01';
	PutDrawEnv(&drawEnv);

	commands.a = 0x3ffffff;
	commands.b1 = 0;
	commands.b2 = 0x200;
	commands.c = 0;
	commands.d = 0;
	commands.e = 0x3ff;
	commands.f = 0x1ff;
	DrawOTag(&commands);

	commands.d = 0x1ff;
	commands.f = 1;
	DrawOTag(&commands);
}

// Native wraps the VRAM page moves in a platform frame for presentation.
void MainInit_VRAMDisplay()
{
	RECT r;
	DR_MOVE move;

	s16 x[2];
	s16 y[2];

	x[0] = 0;
	x[1] = 0x100;

	y[0] = 0;
	y[1] = 0x128;

	for (int i = 0; i < 2; i++)
	{
		for (int j = 0; j < 2; j++)
		{
			r.x = x[i] + 0x200;
			r.y = 0x10c;
			r.w = 0x100;
			r.h = 0xd8;

			SetDrawMove(&move, &r, x[i], y[j]);

			move.tag |= 0xffffff;

			DrawOTag(&move);
			DrawSync(0);
		}
	}

#ifdef CTR_NATIVE
	Platform_PresentVRAMDisplay();
#endif
}
