#include <common.h>

#if defined(CTR_NATIVE) && defined(CTR_INTERNAL)
#include <platform/native_checkpoint.h>
#endif

#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_tracks.h>
#endif

#ifdef CTR_AP
#include "../../ap/ap_net.h" // ap_net_checked_count for the [AP HIT] roster line
#endif

#ifdef CTR_NATIVE
#include "LOAD_NativeBots.c"
#endif

void LOAD_RunPtrMap(char *origin, int *patchArr, int numPtrs)
{
	int *ptrCurrOffset = patchArr;
	int *ptrEndOffset = &patchArr[numPtrs];

	for (; ptrCurrOffset < ptrEndOffset; ptrCurrOffset++)
	{
		int offset = (*ptrCurrOffset >> 2) << 2;
		// A slot holds an offset into this file; adding the file's PSX address
		// makes it a PSX_PTR (include/ctr_psx_ptr.h).
		u32 *location = (u32 *)&origin[offset];
#ifdef CTR_NATIVE
		// A null slot stays null. No retail file lists one, but custom LEVs
		// list every pointer field, so an invisible quad's missing textures
		// would become the file's own header and draw as garbage walls.
		if (*location == 0)
			continue;
#endif
		*location = *location + PsxSpace_FromHost(origin);
	}
}

void LOAD_Robots2P(struct BigHeader *bigfile, int p1, int p2, void (*callback)(struct LoadQueueSlot *))
{
	int setIndex = 0;
	int setOffset;
	int racerIndex;
	s16 *characterIDs = GAME_CHARACTER_IDS;
	u8 *robotSetBase = GAME_2P_AI_SETS[0];
	// NOTE(aalhendi): Retail keeps the set pointer in t1 while scanning via a separate table offset.
	register u8(*robotSet)[LOAD_2P_AI_SET_RACER_COUNT] CTR_PSX_REGISTER("$9") = GAME_2P_AI_SETS;
	b32 boolFoundRepeat;
	setOffset = 0;

	// 8 sets, but only check 7 because the last is the Gem Cups pack (4 bosses).
	for (; setIndex < LOAD_2P_AI_SET_COUNT; robotSet++, setIndex++, setOffset += LOAD_2P_AI_SET_RACER_COUNT)
	{
		boolFoundRepeat = false;
		racerIndex = 0;
		do
		{
			// NOTE(aalhendi): The offset-first 32-bit address keeps retail's two-add order.
			u8 racerID = *(u8 *)((u32)(racerIndex + setOffset) + (uintptr_t)robotSetBase);
			if ((p1 == racerID) || (p2 == racerID))
			{
				boolFoundRepeat = true;
			}
			racerIndex++;
		} while ((racerIndex < LOAD_2P_AI_SET_RACER_COUNT) && !boolFoundRepeat);

		if (!boolFoundRepeat)
		{
			characterIDs[2] = (*robotSet)[0];
			characterIDs[3] = (*robotSet)[1];
			characterIDs[4] = (*robotSet)[2];
			characterIDs[5] = (*robotSet)[3];

			LOAD_AppendQueue(bigfile, LT_GETADDR, BI_2PARCADEPACK + setIndex, NULL, callback);
			return;
		}
	}
}

void LOAD_Robots1P(int characterID)
{
	int slotIndex = 1;
	int candidateID;
	s16 *slot;

	GAME_CHARACTER_IDS[0] = characterID;
	candidateID = 0;
	slot = &GAME_CHARACTER_IDS[1];

	// NOTE(aalhendi): Retail scans candidate IDs and advances the slot only for IDs kept.
	for (; candidateID < LOAD_CHARACTER_ID_COUNT; candidateID++)
	{
		if (slotIndex >= LOAD_CHARACTER_ID_COUNT)
		{
			break;
		}

		if (candidateID != characterID)
		{
			*slot++ = candidateID;
			slotIndex++;
		}
	}
}

static void (*const LOAD_DriverMPK_SetPointer)(struct LoadQueueSlot *) = LOAD_QUEUE_CALLBACK_SET_POINTER;

#ifdef CTR_AP
// Hit Character encounters (ticket 06). The engine ids whose HI models were
// sideloaded for this ordinary load, so stage 6 can refuse a required model that
// did not actually load before VehBirth ever dereferences it. Reset per load.
// The production roster array is sized by AP_HIT_FIELD_MAX; the field is P1 plus
// at most seven AI, so this pins the loader to the corrected bound.
CTR_STATIC_ASSERT(AP_HIT_FIELD_MAX == 7);
static ap_hit_extras_state s_hitExtras;

// #169 tier 2: the drawn boss opponent sideloaded into driverModelExtras[1]
// for this load, or -1. Reset with the Hit extras on every load entry.
static int s_bossExtra = -1;

// The chaos Final Challenge seats five rivals, and any of them may be missing
// from the player's pack. The three extra slots are the engine's; these two sit
// beside them and VehBirth_GetModelByName searches both. Medium models, the LOD
// the pack's own karts race at: five hi models would be the largest load the
// game has seen.
#define LOAD_CHAOS_SIDE_SLOTS (AP_ROSTER_CHAOS_RIVALS - 3)
static DriverModelExtraSlot s_chaosSideSlots[LOAD_CHAOS_SIDE_SLOTS];
static int s_chaosSideIDs[LOAD_CHAOS_SIDE_SLOTS];
static int s_chaosSideCount;

struct Model *LOAD_ChaosSideModel(int i)
{
	return i >= 0 && i < s_chaosSideCount ? s_chaosSideSlots[i].model : NULL;
}

void LOAD_HitEncounterResetExtras(void)
{
	int i;

	AP_HitExtrasResetPure(&s_hitExtras);
	s_chaosSideCount = 0;
	for (i = 0; i < LOAD_CHAOS_SIDE_SLOTS; i++)
		s_chaosSideSlots[i].fileBase = NULL;
	s_bossExtra = -1;
}

// Stage 6, the side slots' half of the retail fileBase to model step.
void LOAD_ChaosConvertSideSlots(void)
{
	int i;

	for (i = 0; i < s_chaosSideCount; i++)
	{
		if (s_chaosSideSlots[i].fileBase == NULL)
		{
			char msg[160];
			snprintf(msg, sizeof msg, "Chaos rival model for character %d failed to load.", s_chaosSideIDs[i]);
			Platform_Fatal("CTR Native - Chaos Final", msg);
		}
		s_chaosSideSlots[i].model = (struct Model *)((u8 *)s_chaosSideSlots[i].fileBase + 4);
	}
}

static int LOAD_RosterInStock(int id, int player)
{
	return AP_HitInStockPure(id, player);
}

// Seat the chaos field over the stock ids LOAD_Robots1P just wrote and queue
// the models the player's pack does not carry.
static void LOAD_ChaosQueueField(struct BigHeader *bigfile)
{
	int lineup[AP_ROSTER_CHAOS_RIVALS];
	int seated[AP_ROSTER_CHAOS_RIVALS];
	int extras[AP_ROSTER_CHAOS_RIVALS];
	int player = (int)data.characterIDs[0];
	int count, k, standIn;
	char line[160];

	if (!AP_ChaosFinalLineup(lineup))
		return;
	// Never a mirror kart of the player: a rival who is the player's racer
	// gives the seat to a stand-in from the player's pack.
	standIn = AP_RosterChaosSeat(lineup, player, LOAD_RosterInStock, seated);
	for (k = 0; k < AP_ROSTER_CHAOS_RIVALS; k++)
		data.characterIDs[1 + k] = (s16)seated[k];
	count = AP_RosterChaosExtras(seated, player, LOAD_RosterInStock, extras, AP_ROSTER_CHAOS_RIVALS);
	if (!AP_HitQueueFitsPure((int)sdata->queueLength, count + 1, 8))
		Platform_Fatal("CTR Native - Chaos Final", "Chaos rival models do not fit the load queue.");
	for (k = 0; k < count; k++)
	{
		DriverModelExtraSlot *slot = k < 3 ? &data.driverModelExtras[k] : &s_chaosSideSlots[k - 3];
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELMED + extras[k], &slot->fileBase,
		                 LOAD_DriverMPK_SetPointer);
		if (k >= 3)
			s_chaosSideIDs[s_chaosSideCount++] = extras[k];
	}
	AP_HitExtrasRecordPure(&s_hitExtras, extras, count);
	snprintf(line, sizeof line, "[AP CHAOS] field %d,%d,%d,%d,%d player=%d extras=%d stand_in=%d\n", seated[0],
	         seated[1], seated[2], seated[3], seated[4], player, count, standIn);
	AP_LogLine(line);
}

// Stage 6: a sideloaded boss opponent whose model did not load is a load
// failure with its name, never a NULL into VehBirth.
void LOAD_BossOpponentValidateExtra(void)
{
	if (s_bossExtra >= 0 && GAME_DRIVER_MODEL_EXTRAS[1].model == NULL)
	{
		char msg[160];
		snprintf(msg, sizeof msg, "Boss opponent model for character %d failed to load.", s_bossExtra);
		Platform_Fatal("CTR Native - Boss Opponent", msg);
	}
}

// Called from LOAD_TenStages stage 6, after fileBase->model conversion and
// before any birth. A required extra whose model is still NULL is an
// unrecoverable load failure: name it and terminate cleanly rather than let
// VehBirth_GetModelByName return NULL into a blind dereference.
void LOAD_HitEncounterValidateExtras(void)
{
	const void *models[3];
	int missing;
	int i;

	for (i = 0; i < 3; i++)
		models[i] = GAME_DRIVER_MODEL_EXTRAS[i].model;

	missing = AP_HitExtrasFirstMissingPure(&s_hitExtras, models);
	if (missing >= 0)
	{
		char msg[160];
		snprintf(msg, sizeof msg,
		         "Required driver model for character %d failed to load.",
		         s_hitExtras.ids[missing]);
		Platform_Fatal("CTR Native - Hit Character", msg);
	}
}
#endif

#ifdef CTR_AP
// "[a,b,c]" into buf, bounded.
static void LOAD_HitFormatIds(char *buf, int cap, const int *ids, int n)
{
	int used = 0;
	int k;
	used += snprintf(buf + used, cap - used, "[");
	for (k = 0; k < n && used < cap - 1; k++)
		used += snprintf(buf + used, cap - used, k ? ",%d" : "%d", ids[k]);
	if (used < cap - 1)
		snprintf(buf + used, cap - used, "]");
}

// One [AP HIT] roster line per Hit race load (ruling 6, 2026-09-14): what was
// seated, whether it was a fresh draw or a retry, and the inputs the draw saw.
static void LOAD_HitLogRoster(int level, int isCup, int player, int fresh,
                              const int *seated, int n, const int *extras, int nExtras)
{
	unsigned char eligible[CTR_CFG_HIT_CHARACTER_COUNT];
	unsigned char unchecked[CTR_CFG_HIT_CHARACTER_COUNT];
	int elig[CTR_CFG_HIT_CHARACTER_COUNT], unhit[CTR_CFG_HIT_CHARACTER_COUNT];
	int nElig = 0, nUnhit = 0, k;
	int cur[3] = {-1, -1, -1};
	unsigned draws = 0;
	char sElig[64], sUnhit[80], sSeat[48], sExtra[24], line[400];

	AP_HitEncounterGather(eligible, unchecked);
	for (k = 0; k < CTR_CFG_HIT_CHARACTER_COUNT; k++)
	{
		if (k >= 8 && eligible[k])
			elig[nElig++] = k;
		if (k != player && eligible[k] && unchecked[k])
			unhit[nUnhit++] = k;
	}
	AP_HitEncounterDrawState(isCup ? 100 + level : level, cur, &draws);
	LOAD_HitFormatIds(sElig, sizeof sElig, elig, nElig);
	LOAD_HitFormatIds(sUnhit, sizeof sUnhit, unhit, nUnhit);
	LOAD_HitFormatIds(sSeat, sizeof sSeat, seated, n);
	LOAD_HitFormatIds(sExtra, sizeof sExtra, extras, nExtras);
	snprintf(line, sizeof line,
	         "[AP HIT] roster lvl=%d cup=%d player=%d apply=1 draw=%s n=%u checked=%d "
	         "eligible=%s unhit=%s seated=%s extras=%s cur=%d,%d,%d\n",
	         isCup ? 100 + level : level, isCup, player, fresh ? "fresh" : "reuse", draws,
	         ap_net_checked_count(), sElig, sUnhit, sSeat, sExtra, cur[0], cur[1], cur[2]);
	AP_LogLine(line);
}
#endif

// NOTE(aalhendi): Retail queues fixed LOD slots and pack files in branch-local calls.
void *LOAD_DriverMPK(struct BigHeader *bigfile, int levelLOD, void (*callback)(struct LoadQueueSlot *))
{
	int gameMode1;
	struct GameTracker *gGT;

#ifdef CTR_NATIVE
	LOAD_NativeBotsReset();
#endif

#ifdef CTR_AP
	// Every load entry clears the previous load's Hit-encounter extras, not just
	// the ordinary branch. A hub/menu/boss load that skips the branch below must
	// not leave stale required-model ids for stage 6 to validate (ticket 06).
	LOAD_HitEncounterResetExtras();
	// Pool draw: latch whether the previous driver load was an ordinary Hit
	// race, so a restart/retry reuses its field and any other load in between
	// makes the next race draw fresh.
	AP_HitLoadBegin();
#endif

	// 3P/4P
	if ((u32)(levelLOD - LOAD_LEVEL_LOD_3P) < LOAD_LEVEL_LOD_3P4P_COUNT)
	{
#if defined(CTR_NATIVE)
		// disable_split_screen_lod (config.ini, see platform/native_config.c): load
		// the hi-res character model in 3-4P split screen instead of the low LOD.
		int racerModel = g_config.disableSplitScreenLod ? BI_RACERMODELHI : BI_RACERMODELLOW;
#else
		int racerModel = BI_RACERMODELLOW;
#endif

		// low lod CTR models
		LOAD_AppendQueue(bigfile, LT_GETADDR, racerModel + GAME_CHARACTER_IDS[0], &GAME_DRIVER_MODEL_EXTRAS[0].fileBase, LOAD_DriverMPK_SetPointer);
		LOAD_AppendQueue(bigfile, LT_GETADDR, racerModel + GAME_CHARACTER_IDS[1], &GAME_DRIVER_MODEL_EXTRAS[1].fileBase, LOAD_DriverMPK_SetPointer);
		LOAD_AppendQueue(bigfile, LT_GETADDR, racerModel + GAME_CHARACTER_IDS[2], &GAME_DRIVER_MODEL_EXTRAS[2].fileBase, LOAD_DriverMPK_SetPointer);

		// load 4P MPK of fourth player
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_4PARCADEPACK + GAME_CHARACTER_IDS[3], NULL, callback);
		return sdata->ptrMPK;
	}

	if (levelLOD == LOAD_LEVEL_LOD_1P)
	{
		gGT = GAME_TRACKER;
		gameMode1 = gGT->gameMode1;
		if ((gameMode1 & (TIME_TRIAL | MAIN_MENU)) == TIME_TRIAL)
		{
			goto CheckHighAndPack;
		}

		if (
		    // adv/cutscene mpk when we just need text from MPK
		    ((gameMode1 & (GAME_CUTSCENE | ADVENTURE_ARENA)) != 0) ||

		    // credits
		    ((gGT->gameMode2 & CREDITS) != 0) ||

		    // adventure character select
		    (gGT->levelID == ADVENTURE_GARAGE)
#ifdef CTR_AP
		    // A4-60c: the hub behind name entry loads the garage's pack, the
		    // racer's adventure pack (the one the hub itself loads later)
		    || AP_HubNameEntry_IsBackdropLevel(gGT->levelID)
#endif
		    )
		{
			LOAD_AppendQueue(bigfile, LT_GETADDR, BI_ADVENTUREPACK + GAME_CHARACTER_IDS[0], NULL, callback);
			return sdata->ptrMPK;
		}

#ifdef CTR_AP
		// The chaos Final Challenge is a boss race with a full race's load: the
		// player's arcade pack and the extras, below.
		if ((gameMode1 & ADVENTURE_BOSS) != 0 && !AP_ChaosFinalNow())
#else
		if ((gameMode1 & ADVENTURE_BOSS) != 0)
#endif
		{
			goto LoadHighAndPack;
		}

		if (
		    // If you are in Adventure cup
		    ((gameMode1 & ADVENTURE_CUP) != 0) &&

		    // purple gem cup
		    (gGT->cup.cupID == 4)

#ifdef CTR_AP
		    // Ticket 11: with the Hit feature enabled the Purple cup takes the
		    // player arcade-pack + extra-model path (four AI seats) instead of
		    // the stock four-boss pack/ID override. Feature off keeps retail.
		    // Same predicate as the cup draw below.
		    && !(AP_HitEncounterFieldAll() || AP_BossGauntletCupNow())
#endif

#ifdef CTR_CUSTOM_TRACKS
		    // ... unless this load IS the event race. A displaced cup keeps
		    // cupID 4 because the Gem hangs off that identity, which is the only
		    // reason it would otherwise inherit the four-boss field below. Falling
		    // through to the ordinary 1P arcade branch instead swaps the boss pack
		    // for the player's own arcade pack, and that pack is what makes a
		    // shuffled field possible at all -- see decision 11.
		    //
		    // Same predicate as the subfile override and the arena sizing, so the
		    // roster a race gets, the arena it is given and the bytes it is served
		    // can never disagree about which race this is. All three facts it
		    // reads are committed before the ten-stage loader is armed, and this
		    // function is called from stage 6.
		    && !CustomTrack_ServingLoad((int)gGT->levelID, 1, gGT->cup.cupID)
#endif
		)
		{
			// high lod model
			LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELHI + GAME_CHARACTER_IDS[0], &GAME_DRIVER_MODEL_EXTRAS[0].fileBase, LOAD_DriverMPK_SetPointer);

			// pack of four AIs with bosses
			LOAD_AppendQueue(bigfile, LT_GETADDR, BI_2PARCADEPACK + LOAD_PURPLE_GEM_CUP_AI_SET_INDEX, NULL, callback);

			GAME_CHARACTER_IDS[1] = RIPPER_ROO;
			GAME_CHARACTER_IDS[2] = PAPU_PAPU;
			GAME_CHARACTER_IDS[3] = KOMODO_JOE;
			GAME_CHARACTER_IDS[4] = PINSTRIPE;

			return sdata->ptrMPK;
		}

		// NOTE(aalhendi): Retail rereads the tracker slot before deciding whether to choose AI drivers.
		if ((GAME_TRACKER_RELOAD()->gameMode1 & (TIME_TRIAL | MAIN_MENU)) != MAIN_MENU)
		{
			LOAD_Robots1P(GAME_CHARACTER_IDS[0]);

#ifdef CTR_CUSTOM_TRACKS
			// The event race, and only it, races a shuffled field. This PERMUTES
			// what LOAD_Robots1P just wrote rather than choosing from the roster,
			// which is what makes it safe without checking anything: an AI's model
			// is resolved by name against the single pack queued below
			// (VehBirth_GetModelByName), so an id outside that pack is a
			// null-pointer crash, not a wrong model. Every permutation of
			// LOAD_Robots1P's seven ids is still seven distinct ids, still none of
			// them the player's, still all of them in that pack.
			//
			// Placed after the LOAD_Robots1P call rather than inside it because
			// AH_WarpPad.c calls that function every hub frame for the grid order,
			// and a shuffle there would be overwritten by this load anyway.
			if (CustomTrack_ServingLoad((int)gGT->levelID, (gameMode1 & ADVENTURE_CUP) != 0, gGT->cup.cupID))
			{
				int rosterIDs[CTR_CT_ROBOT_SLOTS];
				int i;
				int rosterDraws[CTR_CT_ROBOT_SLOTS - 1];

				for (i = 0; i < CTR_CT_ROBOT_SLOTS; i++)
					rosterIDs[i] = GAME_CHARACTER_IDS[CTR_CT_ROBOT_FIRST_SLOT + i];

				// The adventure stream, which is what AH_WarpPad.c's grid shuffle
				// already draws from, so this consumes an RNG the race path is
				// already known to perturb rather than introducing a new one.
				for (i = 0; i < CTR_CT_ROBOT_SLOTS - 1; i++)
					rosterDraws[i] = RngDeadCoed(&sdata->advRng);

				CustomTrackPolicy_PermuteRoster(rosterIDs, CTR_CT_ROBOT_SLOTS, rosterDraws);

				for (i = 0; i < CTR_CT_ROBOT_SLOTS; i++)
					GAME_CHARACTER_IDS[CTR_CT_ROBOT_FIRST_SLOT + i] = (s16)rosterIDs[i];

				CustomTrack_Log("[CustomTracks] event race field: %d %d %d %d (of %d candidates)\n",
				                (int)GAME_CHARACTER_IDS[1], (int)GAME_CHARACTER_IDS[2], (int)GAME_CHARACTER_IDS[3],
				                (int)GAME_CHARACTER_IDS[4], CTR_CT_ROBOT_SLOTS);
			}
#endif

#ifdef CTR_AP
			// Hit Character encounters (pool draw, block schema 2): replace the
			// stock default field with a draw from the defaults plus unlocked
			// guests. Ordinary Adventure races (0..17) draw fresh per race (a
			// restart/retry reuses the field), and a track's CTR Challenge is one
			// of them: it is the same driver load as its Trophy Race, only with
			// the gameMode2 TOKEN_RACE bit set, so it seats the same field from
			// the same destination key; an Adventure Gem Cup uses its
			// FROZEN snapshot (drawn once at the pad entry, reused across every
			// leg and same-session retry). Custom-served loads apply like a
			// retail race (#133 PR 5b content plans, PR 5c legacy rooms; the
			// event-race permute above is overwritten): a standalone custom or
			// Cortex Vortex race draws from its host's order (6 or 13), and a
			// content-plan cup draws its frozen field once, at its first leg,
			// from its own order (200 + name index) whatever track that leg is,
			// then seats it in every leg, custom legs included. A legacy custom
			// track that took the Purple cup over is a one-race cup: its field
			// is drawn at the pad entry from that cup's order. The player's
			// arcade pack is built around the stock set LOAD_Robots1P just wrote,
			// so any selected opponent outside it needs a BI_RACERMODELHI extra;
			// the load path and queue are the same on a custom-served load.
			{
				int isCup = (gameMode1 & ADVENTURE_CUP) != 0;
				int customServed = 0;
				int contentCupDest = -1;
				int eventFieldSize = 0;
				int hitCupDest;
				int hitApply = 0;
				int aiSeats = 7;
				int chaosFinal = AP_ChaosFinalNow();

#ifdef CTR_CUSTOM_TRACKS
				customServed = CustomTrack_ServingLoad((int)gGT->levelID, isCup,
				                                       gGT->cup.cupID);
				if (isCup)
					contentCupDest = AP_ContentCupHitDestination();
				// A legacy custom track that took a cup over grids its own
				// field (MainInit, Purple cup only); a content-plan cup leg
				// races on engine cup 0 with eight karts.
				if (isCup && customServed && contentCupDest < 0)
					eventFieldSize = CustomTrack_EventFieldSize((int)gGT->levelID, 1, gGT->cup.cupID);
#endif
				hitCupDest = AP_HitCupDestinationPure((int)gGT->cup.cupID, contentCupDest);
				if (chaosFinal)
				{
					LOAD_ChaosQueueField(bigfile);
				}
				else if (isCup && (AP_HitEncounterFieldAll() || AP_BossGauntletCupNow()))
				{
					// A gauntlet alone draws its Purple Gem Cup legs only; every
					// other cup keeps the retail field (fixes 2026-11-02).
					// Gem Cup: four AI in the retail Purple cup, seven otherwise,
					// and the measured field of a legacy custom event race,
					// matching MainInit's field count.
					aiSeats = AP_HitCupSeatsPure((int)gGT->cup.cupID, eventFieldSize);
					hitApply = 1;
				}
				else if (
				         AP_HitEncounterShouldApply(
				             (gameMode1 & ADVENTURE_MODE) != 0, (int)gGT->levelID,
				             isCup, IS_BOSS_RACE(gameMode1),
				             (gameMode1 & ARCADE_MODE) != 0,
				             (gameMode1 & RELIC_RACE) != 0,
				             (gGT->gameMode2 & TOKEN_RACE) != 0,
				             (gameMode1 & CRYSTAL_CHALLENGE) != 0,
				             (int)gGT->numPlyrNextGame))
				{
					aiSeats = 7;
					hitApply = 1;
				}

				if (hitApply)
				{
					int hitRoster[AP_HIT_FIELD_MAX];
					int hitExtras[3];
					int hitCount, hitNeed, k;
					int hitFresh = 1;

					if (isCup)
						hitCount = AP_HitCupSnapshotFieldAt(hitCupDest, (int)gGT->cup.cupID,
						                                    (int)gGT->cup.trackIndex,
						                                    (int)GAME_CHARACTER_IDS[0],
						                                    aiSeats, hitRoster);
					else
						hitCount = AP_HitRaceField((int)gGT->levelID,
						                           (int)GAME_CHARACTER_IDS[0],
						                           aiSeats, hitRoster, &hitFresh);
					// The gauntlet's drawn racer sits in this leg's field. Only
					// the seated copy changes: the cup's frozen roster stays,
					// and each leg loads its own models.
					if (isCup)
						AP_RosterSeatAttacker(hitRoster, hitCount, AP_BossGauntletLoadAttacker(),
						                      (int)GAME_CHARACTER_IDS[0], 3, LOAD_RosterInStock);
					for (k = 0; k < hitCount; k++)
						GAME_CHARACTER_IDS[1 + k] = (s16)hitRoster[k];
					// An ordinary race is filled by AP_HitRaceField (A4-81) and a
					// cup by its snapshot draw (A4-81b), so a short count here is
					// only a safety net (MainInit_Drivers reads it).
					AP_HitFieldSeated(hitCount, aiSeats);

					hitNeed = AP_HitEncounterExtras(hitRoster, hitCount,
					                                (int)GAME_CHARACTER_IDS[0],
					                                hitExtras, 3);
					LOAD_HitLogRoster(isCup ? hitCupDest - 100 : (int)gGT->levelID, isCup,
					                  (int)GAME_CHARACTER_IDS[0], hitFresh, hitRoster,
					                  hitCount, hitExtras, hitNeed > 3 ? 3 : hitNeed);
					if (hitNeed > 3)
						Platform_Fatal("CTR Native - Hit Character",
						               "Hit encounter needs more driver models than the loader can sideload.");
					// The pack is queued after the extras; LOAD_AppendQueue drops
					// silently past its eight slots, so refuse up front rather
					// than race with a missing opponent model.
					if (!AP_HitQueueFitsPure((int)sdata->queueLength, hitNeed + 1, 8))
						Platform_Fatal("CTR Native - Hit Character",
						               "Hit encounter driver models do not fit the load queue.");
					for (k = 0; k < hitNeed; k++)
					{
						LOAD_AppendQueue(bigfile, LT_GETADDR,
						                 BI_RACERMODELHI + hitExtras[k],
						                 &GAME_DRIVER_MODEL_EXTRAS[k].fileBase,
						                 LOAD_DriverMPK_SetPointer);
					}
					AP_HitExtrasRecordPure(&s_hitExtras, hitExtras, hitNeed);
				}
				else if (!chaosFinal && AP_HitEncounterEnabled())
				{
					char hitLine[200];
					snprintf(hitLine, sizeof hitLine,
					         "[AP HIT] roster lvl=%d apply=0 adv=%d cup=%d boss=%d arcade=%d "
					         "relic=%d token=%d crystal=%d players=%d custom=%d\n",
					         (int)gGT->levelID, (gameMode1 & ADVENTURE_MODE) != 0, isCup,
					         IS_BOSS_RACE(gameMode1) != 0, (gameMode1 & ARCADE_MODE) != 0,
					         (gameMode1 & RELIC_RACE) != 0,
					         (gGT->gameMode2 & TOKEN_RACE) != 0,
					         (gameMode1 & CRYSTAL_CHALLENGE) != 0,
					         (int)gGT->numPlyrNextGame, customServed);
					AP_LogLine(hitLine);
				}
			}
#endif
		}

		// arcade mpk
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_1PARCADEPACK + GAME_CHARACTER_IDS[0], NULL, callback);
#ifdef CTR_NATIVE
		if (LOAD_NativeBotsEnabled())
			LOAD_NativeBots(bigfile, 1, 8);
#endif
		return sdata->ptrMPK;
	}

// NOTE(aalhendi): Time trial rechecks the high-LOD condition; boss races enter its body directly.
CheckHighAndPack:
	if ((levelLOD == LOAD_LEVEL_LOD_RELIC) || ((GAME_TRACKER->gameMode1 & TIME_TRIAL) != 0))
	{
	LoadHighAndPack:
		// Do NOT switch the order to optimize Relic,
		// if HI+IDs[1] and PACK+IDs[0] is loaded,
		// then mask-grab breaks for all characters
		// on Hot Air Skyway (except Crash Bandicoot)

		// Load Player 1 [0]
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELHI + GAME_CHARACTER_IDS[0], &GAME_DRIVER_MODEL_EXTRAS[0].fileBase, LOAD_DriverMPK_SetPointer);

		// Load boss or ghost [1]
#ifdef CTR_AP
		// #169 tier 2: a garage boss race against a drawn racer keeps the
		// garage boss's own time-trial pack, which carries everything that
		// race has always needed, and adds the racer's hi model as one
		// extra (slot 1; slot 0 is the player), queued before the pack.
		// VehBirth resolves the AI by name and searches the extras first. A
		// racer who is the player's own character needs no extra: slot 0 has
		// that model.
		if ((GAME_TRACKER->gameMode1 & ADVENTURE_BOSS) != 0)
		{
			int bossExtra;
			int bossPack = AP_BossRaceOpponentModels((int)GAME_CHARACTER_IDS[0], &bossExtra);
			// J03 (decision 7): N. Oxide's garage against a drawn racer
			// keeps Oxide's own pack and adds the racer's hi model, the
			// same way.
			if (bossPack < 0 && (GAME_TRACKER->bossID == 4 || GAME_TRACKER->bossID == 5) &&
			    (GAME_TRACKER->gameMode1 & ADVENTURE_CUP) == 0)
			{
				int finalOpponent = AP_BossFinalGarageOpponent();
				if (finalOpponent >= 0)
					bossPack = AP_BossOpponentModels(AP_BOSS_OXIDE_CHARACTER, finalOpponent,
					                                 (int)GAME_CHARACTER_IDS[0], &bossExtra);
			}
			if (bossPack >= 0)
			{
				if (bossExtra >= 0)
				{
					if (!AP_HitQueueFitsPure((int)sdata->queueLength, 2, 8))
						Platform_Fatal("CTR Native - Boss Opponent",
						               "Boss opponent model does not fit the load queue.");
					LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELHI + bossExtra,
					                 &GAME_DRIVER_MODEL_EXTRAS[1].fileBase, LOAD_DriverMPK_SetPointer);
					s_bossExtra = bossExtra;
				}
				LOAD_AppendQueue(bigfile, LT_GETADDR, BI_TIMETRIALPACK + bossPack, NULL, callback);
				return sdata->ptrMPK;
			}
		}
#endif
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_TIMETRIALPACK + GAME_CHARACTER_IDS[1], NULL, callback);
		return sdata->ptrMPK;
	}

	// 2P and other standard LODs
	else
	{
		// med models
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELMED + GAME_CHARACTER_IDS[0], &GAME_DRIVER_MODEL_EXTRAS[0].fileBase, LOAD_DriverMPK_SetPointer);
		LOAD_AppendQueue(bigfile, LT_GETADDR, BI_RACERMODELMED + GAME_CHARACTER_IDS[1], &GAME_DRIVER_MODEL_EXTRAS[1].fileBase, LOAD_DriverMPK_SetPointer);

		LOAD_Robots2P(bigfile, GAME_CHARACTER_IDS[0], GAME_CHARACTER_IDS[1], callback);
#ifdef CTR_NATIVE
		if (LOAD_NativeBotsEnabled())
			LOAD_NativeBots(bigfile, 2, 6);
#endif
		return sdata->ptrMPK;
	}
}

#include "LOAD_LangFile.c"

// NOTE(aalhendi): Variable-stride group bases come last to preserve retail's return scheduling.
int LOAD_GetBigfileIndex(u32 levelID, int lod, int fileIndexInGroup)
{
	if (levelID < NITRO_COURT)
	{
		return BI_ARCADETRACKS + levelID * LOAD_TRACK_FILES_PER_LOD_GROUP + GAME_LEVEL_BIG_LOD_INDEX[lod - 1] + fileIndexInGroup;
	}

	if ((u32)(levelID - NITRO_COURT) < LOAD_BATTLE_TRACK_COUNT)
	{
		return (levelID - NITRO_COURT) * LOAD_TRACK_FILES_PER_LOD_GROUP + GAME_LEVEL_BIG_LOD_INDEX[lod - 1] + fileIndexInGroup + BI_BATTLETRACKS;
	}

	if ((u32)(levelID - INTRO_RACE_TODAY) < LOAD_INTRO_CUTSCENE_COUNT)
	{
		return (levelID - INTRO_RACE_TODAY) * LOAD_CUTSCENE_FILES_PER_LEVEL + fileIndexInGroup + BI_CUTSCENES_INTRO;
	}

	if ((u32)(levelID - OXIDE_ENDING) < LOAD_OUTRO_CUTSCENE_COUNT)
	{
		return (levelID - OXIDE_ENDING) * LOAD_OUTRO_FILES_PER_LEVEL + fileIndexInGroup + BI_CUTSCENES_OUTRO;
	}

	if (levelID == ADVENTURE_GARAGE)
	{
		return BI_MAINMENUFILE + LOAD_MAIN_MENU_GARAGE_FILE_OFFSET + fileIndexInGroup;
	}

	if (levelID == NAUGHTY_DOG_CRATE)
	{
		return BI_NDBOX + fileIndexInGroup;
	}

	if ((u32)(levelID - CREDITS_CRASH) < LOAD_CREDIT_LEVEL_COUNT)
	{
		return (levelID - CREDITS_CRASH) * LOAD_CUTSCENE_FILES_PER_LEVEL + fileIndexInGroup + BI_CREDITS;
	}

	if (levelID == MAIN_MENU_LEVEL)
	{
		return BI_MAINMENUFILE + fileIndexInGroup;
	}

	if (levelID == SCRAPBOOK)
	{
		return BI_SCRAPBOOK + fileIndexInGroup;
	}

	return (levelID - GEM_STONE_VALLEY) * LOAD_CUTSCENE_FILES_PER_LEVEL + fileIndexInGroup + BI_ADVENTUREHUB;
}
