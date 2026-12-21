#include "VehCommon.h"
#ifdef CTR_NATIVE
#include <ctr_penta.h>
#endif
#ifdef CTR_AP
#include "../../ap/ap_firstkey_freeze.h"
#include "../../ap/ap_fasttravel.h"
#include "../../ap/ap_seedcfg.h"
#include "../../ap/ap_capability.h"
#endif
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
#include <platform/native_custom_tracks.h>
#endif

#ifdef CTR_AP
// The player's start line spot when a mode places it off the LEV's own grid:
// an offline track-fill race, or a standalone custom track's solo relic race.
static int VehBirth_StartlineOverride(const struct Driver *d, u8 preferred, struct SpawnPosRot *spawn)
{
	if (d->driverID != 0)
		return 0;
#ifdef CTR_CUSTOM_PACKAGES
	if (AP_TrackFillOfflineSpawn(preferred, spawn))
		return 1;
#endif
#ifdef CTR_CUSTOM_TRACKS
	if ((GAME_TRACKER->gameMode1 & RELIC_RACE) && CustomTrack_GetStandaloneSoloSpawn(GAME_TRACKER->levelID, preferred, spawn))
		return 1;
#endif
	(void)preferred;
	(void)spawn;
	return 0;
}
#endif

enum
{
	VEH_BIRTH_ADV_RETURN_LEVEL_COUNT = 0x14,
	VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET = 0x80,
	VEH_BIRTH_COLL_PROBE_TOP_Y_OFFSET = 0x100,
	VEH_BIRTH_DOOR_FORWARD_OFFSET = 800,
	VEH_BIRTH_DOOR_SIDE_OFFSET = 0x200,
	VEH_BIRTH_DOOR_Y_OFFSET = 0x17a,
	VEH_BIRTH_DOOR_EXIT_SPEED = 0xa00,
	VEH_BIRTH_DRIVER_INSTANCE_SCALE = 0xccc,
	VEH_BIRTH_CHEAT_WUMPA_COUNT = 99,
	VEH_BIRTH_CHEAT_ITEM_TURBO = HELD_ITEM_TURBO,
	VEH_BIRTH_CHEAT_ITEM_BOMB = HELD_ITEM_BOMB_1X,
	VEH_BIRTH_CHEAT_ITEM_MASK = HELD_ITEM_MASK,
	VEH_BIRTH_CHEAT_ITEM_COUNT = 9,
	VEH_BIRTH_CHEAT_DURATION = 0x2d00,
	VEH_BIRTH_META_PHYS_COUNT = len(data.metaPhys),
	VEH_BIRTH_WHEEL_SIZE = 0xccc,
	VEH_BIRTH_RESERVED_0x412_INITIAL = 0x600,
	VEH_BIRTH_STEERING_FRAMES_RESET = 10000,
	VEH_BIRTH_QUIP_NONE = -1,
	VEH_BIRTH_PLAYER_THREAD_FLAGS = SIZE_RELATIVE_POOL_BUCKET(DRIVER_NTSC_RETAIL_SIZE, NONE, LARGE, PLAYER),
};

typedef u32 VehBirthInstDefNameWord CTR_MAY_ALIAS;

void VehBirth_TeleportSelf(struct Driver *d, u32 spawnFlag, int spawnPosY)
{
	SVec3 posTop;
	SVec3 posBottom;
	SVec3 warppadPos;
	struct Driver *driver = d;
	s16 *warppadRot = NULL;
	int spawnOutsideBoss = 0;
	struct InstDef *doorInst;
	struct ScratchpadStruct *sps;
	register struct GameTracker *initialTracker CTR_PSX_REGISTER("$4");
#ifdef CTR_AP
	/* A3-16 hub fast travel: the armed trip claims this spawn, ahead of the
	 * door, boss and pad rules (it was armed from an idle hub with no podium
	 * or door event in play). */
	SVec3 apTravelPos;
	s16 apTravelRot = 0;
	int apTravel = 0;
#endif

	initialTracker = GAME_TRACKER;
	doorInst = NULL;
	if (initialTracker->level1 == NULL)
	{
		return;
	}

	if (PSX_GET(initialTracker->level1->ptr_mesh_info) == NULL)
	{
		return;
	}

	sps = CTR_SCRATCHPAD_PTR(struct ScratchpadStruct, 0x108);
	sps->Union.QuadBlockColl.quadFlagsWanted = QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_COLLISION_SURFACE;
	sps->Union.QuadBlockColl.quadFlagsIgnored = 0;
	sps->Union.QuadBlockColl.searchFlags = 0;
	if (initialTracker->numPlyrCurrGame < 3)
	{
		sps->Union.QuadBlockColl.searchFlags = COLL_SEARCH_HIGH_LOD;
	}
	sps->ptr_mesh_info = PSX_GET(initialTracker->level1->ptr_mesh_info);

	initialTracker->gameMode2 &= ~VEH_FREEZE_DOOR;

	if ((spawnFlag & VEH_BIRTH_SPAWN_USE_LEVEL_POSITION) != 0)
	{
		if ((GAME_TRACKER->podiumRewardID == STATIC_KEY) &&
#ifdef CTR_AP
		    AP_FirstKeyFreezeShouldArm((int)GAME_TRACKER->currAdvProfile.numKeys, AP_GateCount(AP_IDX_KEY))
#else
		    (GAME_TRACKER->currAdvProfile.numKeys == 1)
#endif
		)
		{
			register int numInstances CTR_PSX_REGISTER("$3");
			register int instIndex CTR_PSX_REGISTER("$6");
			register int loopLimit CTR_PSX_REGISTER("$7");
			register u8 *nameCursor CTR_PSX_REGISTER("$4");
			register u8 *doorName CTR_PSX_REGISTER("$5");
			register u32 firstNameWord CTR_PSX_REGISTER("$8");
			register int doorModelID CTR_PSX_REGISTER("$9");

			// NOTE(aalhendi): Retail compares the fixed-width door name as four
			// words; the may-alias type keeps those loads valid in native C.
			numInstances = (int)GAME_TRACKER->level1->numInstances;
			doorInst = PSX_GET(GAME_TRACKER->level1->ptrInstDefs);
			if (numInstances > 0)
			{
				instIndex = 0;
				doorModelID = STATIC_DOOR;
				doorName = (u8 *)rdata.s_door5;
				firstNameWord = ((VehBirthInstDefNameWord *)rdata.s_door5)[0];
				loopLimit = numInstances;
				nameCursor = (u8 *)doorInst + 0xc;
			VehBirth_DoorLoop:
				if ((*(s16 *)(nameCursor + 0x30) == doorModelID) && (((VehBirthInstDefNameWord *)doorInst->name)[0] == firstNameWord) &&
				    (*(VehBirthInstDefNameWord *)(nameCursor - 8) == ((VehBirthInstDefNameWord *)doorName)[1]) &&
				    (*(VehBirthInstDefNameWord *)(nameCursor - 4) == ((VehBirthInstDefNameWord *)doorName)[2]) &&
				    (*(VehBirthInstDefNameWord *)nameCursor == ((VehBirthInstDefNameWord *)doorName)[3]))
				{
					goto VehBirth_DoorLoopDone;
				}

				nameCursor += sizeof(*doorInst);
				instIndex++;
				doorInst++;
				if (instIndex < loopLimit)
				{
					goto VehBirth_DoorLoop;
				}

			VehBirth_DoorLoopDone:
			{
				register int foundDoor CTR_PSX_REGISTER("$2") = instIndex < (int)GAME_TRACKER->level1->numInstances;

				if (foundDoor)
				{
					goto VehBirth_DoorFound;
				}
			}

				doorInst = NULL;
			}
			else
			{
				doorInst = NULL;
			}
		VehBirth_DoorFound:;
		}
		else if (GAME_TRACKER->podiumRewardID == STATIC_TROPHY)
		{
			register int rewardIndex CTR_PSX_REGISTER("$6");
			u32 *rewards;
			s16 *trackIDs;
			int trackOffset;

			spawnOutsideBoss = 1;
#ifdef CTR_AP
			// Issue #377. The retail test below reads the hub's Trophy bits and its
			// boss Key bit, which under AP mirror RECEIVED items (AP_ApplyItems), not
			// races won. Once enough Trophies arrive it stays true after every Trophy
			// win in the hub until a Key for it arrives, so the boss intro replayed
			// each time (the #111 class). Under AP: garage open under this seed's
			// rules, boss race not won, and once per hub per seed. Everything after
			// this (CS_Camera_BoolGotoBoss, CS_Podium.c) reads the spawn position, so
			// this is the one place the decision is made. Without slot_data the
			// retail rule stays, as for the Oxide scene (ap/ap_oxide_scene.c).
			if (ctr_cfg_active())
			{
				spawnOutsideBoss = AP_BossDoorSceneReady(GAME_TRACKER->levelID - N_SANITY_BEACH);
				goto VehBirth_TrophyRuleDone;
			}
#endif
			rewardIndex = 0;
			rewards = GAME_ADV_PROGRESS.rewards;
			trackIDs = data.advHubTrackIDs;
			trackOffset = (GAME_TRACKER->levelID - N_SANITY_BEACH) * 8;
			do
			{
				int reward = *(s16 *)((size_t)trackOffset + (size_t)trackIDs) + ADV_REWARD_FIRST_TROPHY;

				if (!CHECK_ADV_BIT(rewards, reward))
				{
					spawnOutsideBoss = 0;
					break;
				}

				rewardIndex++;
				trackOffset += sizeof(s16);
			} while (rewardIndex < 4);

			{
				register int hasAllTrophies CTR_PSX_REGISTER("$2") = spawnOutsideBoss;

				if (hasAllTrophies && CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, GAME_TRACKER->levelID - N_SANITY_BEACH + ADV_REWARD_FIRST_BOSS_KEY))
				{
					spawnOutsideBoss = 0;
				}
			}
#ifdef CTR_AP
		VehBirth_TrophyRuleDone:;
#endif
		}

		if ((GAME_TRACKER->gameMode2 & SPAWN_AT_BOSS) != 0)
		{
			spawnOutsideBoss = 1;
		}

#ifdef CTR_AP
		/* A3-16 hub fast travel: claimed after the door and boss-scene rules
		 * above win their spawn, so a first-Key door freeze or a pending boss
		 * intro keeps its retail entry and the trip ends with the normal
		 * spawn instead of skipping the scene. */
		if (ctr_cfg_active() && d == GAME_TRACKER->drivers[0])
		{
			if (doorInst == NULL && !spawnOutsideBoss)
			{
				apTravel = AP_FastTravelSpawnAt(GAME_TRACKER->level1, (int)GAME_TRACKER->levelID, &apTravelPos, &apTravelRot);
			}
			else
			{
				AP_FastTravelSpawnYield((int)GAME_TRACKER->levelID);
			}
		}
#endif

		if (doorInst != NULL)
		{
			int trig;

			GAME_TRACKER->gameMode2 |= VEH_FREEZE_DOOR;
#ifdef CTR_AP
			// Diagnostics only (#269, 2026-08-23 bundle inspection). The test
			// above reads the COSMETIC numKeys rebuilt from reward bits, which a
			// first boss win sets locally (game/222.c) before AP_ApplyItems can
			// reconcile it, so it can read 1 with zero RECEIVED Keys. Log both
			// counts at the moment the freeze arms so a bundle can show which
			// path armed it. AH_Door's #51 release logs the matching release.
			{
				char msg[160];
				snprintf(msg, sizeof msg,
				         "[AP DOOR] armed first-key door freeze: podiumRewardID=%d profile_keys=%d received_keys=%d lvl=%d prev=%d\n",
				         (int)GAME_TRACKER->podiumRewardID, (int)GAME_TRACKER->currAdvProfile.numKeys, AP_GateCount(AP_IDX_KEY),
				         (int)GAME_TRACKER->levelID, (int)GAME_TRACKER->prevLEV);
				AP_LogLine(msg);
			}
#endif
			trig = MATH_Cos(doorInst->rot.y);
			posBottom.x = doorInst->pos.x + (trig * VEH_BIRTH_DOOR_FORWARD_OFFSET >> FRACTIONAL_BITS) +
			              (MATH_Cos(doorInst->rot.y + ANG_HALF_PI) * VEH_BIRTH_DOOR_SIDE_OFFSET >> FRACTIONAL_BITS);
			posBottom.y = doorInst->pos.y + VEH_BIRTH_DOOR_Y_OFFSET;
			trig = MATH_Sin(doorInst->rot.y);
			posBottom.z = doorInst->pos.z + (trig * VEH_BIRTH_DOOR_FORWARD_OFFSET >> FRACTIONAL_BITS) +
			              (MATH_Sin(doorInst->rot.y + ANG_HALF_PI) * VEH_BIRTH_DOOR_SIDE_OFFSET >> FRACTIONAL_BITS);
		}
		else
		{
			register int shouldSpawnOutside CTR_PSX_REGISTER("$2") = spawnOutsideBoss;

			if (shouldSpawnOutside)
			{
				posBottom.x = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[1].pos.x;
				posBottom.y = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[1].pos.y + VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET;
				posBottom.z = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[1].pos.z;
				goto VehBirth_PositionReady;
			}

#ifdef CTR_AP
			if (apTravel)
			{
				posBottom = apTravelPos;
				goto VehBirth_PositionReady;
			}
#endif

			if ((GAME_TRACKER->gameMode1 & ADVENTURE_ARENA) != 0)
			{
				if (GAME_TRACKER->podiumRewardID != NOFUNC)
				{
					posBottom.x = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[0].pos.x;
					posBottom.y = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[0].pos.y + VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET;
					posBottom.z = PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[0].pos.z;
					goto VehBirth_PositionReady;
				}

				{
					int prevLEV = GAME_TRACKER->prevLEV;

					// NOTE(aalhendi): Keep these as separate tests. GCC 2.8 emits the
					// same branch ladder and delay-slot constants as retail.
					if (prevLEV == MAIN_MENU_LEVEL)
					{
						goto VehBirth_StartlinePosition;
					}
					if (prevLEV == ADVENTURE_GARAGE)
					{
						goto VehBirth_StartlinePosition;
					}
					if (prevLEV == -1)
					{
						goto VehBirth_StartlinePosition;
					}
					if (prevLEV == SCRAPBOOK)
					{
						goto VehBirth_StartlinePosition;
					}
					if ((u32)(prevLEV - CREDITS_CRASH) < VEH_BIRTH_ADV_RETURN_LEVEL_COUNT)
					{
						goto VehBirth_StartlinePosition;
					}

					warppadRot = AH_WarpPad_GetSpawnPosRot(CTR_VECTOR_DATA(&(warppadPos)));
#ifdef CTR_AP
					// AH_WarpPad_GetSpawnPosRot returns NULL when no pad in this hub
					// matches gGT->prevLEV, and it does NOT write posData on that
					// path, so warppadPos would stay uninitialised stack. The
					// rotation branch already guards on warppadRot == NULL; the
					// position branch does not. Unreachable in retail -- you never
					// load a hub from itself -- but the hub character swap
					// (ap_charswap.c) re-requests the CURRENT hub, which makes
					// prevLEV == levelID and hits it every time.
					if (warppadRot == NULL)
					{
						goto VehBirth_StartlinePosition;
					}
#endif
					posBottom.x = warppadPos.x;
					posBottom.y = warppadPos.y + VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET;
					posBottom.z = warppadPos.z;
					goto VehBirth_PositionReady;
				}
			}

		VehBirth_StartlinePosition:
		{
			register u8 *spawnOrder CTR_PSX_REGISTER("$3");
			register u32 driverID CTR_PSX_REGISTER("$2");
			register struct GameTracker *tracker CTR_PSX_REGISTER("$4");
			register u32 spawnIndex CTR_PSX_REGISTER("$5");

			spawnOrder = (u8 *)VEH_KART_SPAWN_ORDER;
			driverID = driver->driverID;
			tracker = GAME_TRACKER;
			spawnIndex = spawnOrder[driverID];
			CTR_PSX_KEEP_VALUE(spawnIndex);

			driver->actionsFlagSet |= ACTION_BEHIND_START_LINE;
#ifdef CTR_NATIVE
			if (PSX_GET(tracker->level1->ptr_restart_points) == NULL)
			{
				// NOTE(aalhendi): Retail does an unguarded low-address read here;
				// native cannot dereference PS1 null-space for levels without a restart table.
				driver->distanceToFinish_checkpoint = CTR_LOW_MEMORY_DIST_TO_FINISH << 3;
			}
			else
#endif
			{
				driver->distanceToFinish_checkpoint = PSX_GET(tracker->level1->ptr_restart_points)[0].distToFinish << 3;
			}
			posBottom.x = tracker->level1->DriverSpawn[spawnIndex].pos.x;
			posBottom.y = tracker->level1->DriverSpawn[spawnIndex].pos.y + VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET;
			posBottom.z = tracker->level1->DriverSpawn[spawnIndex].pos.z;
#ifdef CTR_AP
			{
				struct SpawnPosRot spawn;
				if (VehBirth_StartlineOverride(driver, (u8)spawnIndex, &spawn))
				{
					posBottom.x = spawn.pos.x;
					posBottom.y = spawn.pos.y + VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET;
					posBottom.z = spawn.pos.z;
				}
			}
#endif
		}
		}
	}
	else
	{
		posBottom.x = (s16)CTR_MipsSra(driver->posCurr.x, FRACTIONAL_BITS_8);
		posBottom.y = (s16)CTR_MipsAddLo(CTR_MipsSra(driver->posCurr.y, FRACTIONAL_BITS_8), VEH_BIRTH_DRIVER_BOTTOM_Y_OFFSET);
		posBottom.z = (s16)CTR_MipsSra(driver->posCurr.z, FRACTIONAL_BITS_8);
	}

VehBirth_PositionReady:
	posTop.x = posBottom.x;
	posTop.y = (s16)CTR_MipsSubLo((u16)posBottom.y, VEH_BIRTH_COLL_PROBE_TOP_Y_OFFSET);
	posTop.z = posBottom.z;

	COLL_SearchBSP_CallbackQUADBLK(&posTop, &posBottom, sps, 0);

	if (sps->boolDidTouchQuadblock != 0)
	{
		driver->AxisAngle3_normalVec.x = sps->hit.plane.normal.x;
		driver->AxisAngle3_normalVec.y = sps->hit.plane.normal.y;
		driver->AxisAngle3_normalVec.z = sps->hit.plane.normal.z;
		driver->lastValid = sps->hit.ptrQuadblock;
	}
	else
	{
		driver->AxisAngle3_normalVec.x = 0;
		driver->AxisAngle3_normalVec.y = FP_ONE;
		driver->AxisAngle3_normalVec.z = 0;
	}

	{
		register u32 normalX CTR_PSX_REGISTER("$2") = (u16)driver->AxisAngle3_normalVec.x;
		register u32 normalY CTR_PSX_REGISTER("$3") = (u16)driver->AxisAngle3_normalVec.y;
		register u32 normalZ CTR_PSX_REGISTER("$4") = (u16)driver->AxisAngle3_normalVec.z;

		driver->AxisAngle1_normalVec.x = normalX;
		driver->AxisAngle2_normalVec.x = normalX;
		driver->AxisAngle1_normalVec.y = normalY;
		driver->AxisAngle2_normalVec.y = normalY;
		driver->AxisAngle1_normalVec.z = normalZ;
		driver->AxisAngle2_normalVec.z = normalZ;
	}

	{
		register int normalIndex CTR_PSX_REGISTER("$6") = 0;
		register struct Driver *normalDriver CTR_PSX_REGISTER("$5") = driver;

		do
		{
			normalDriver->AxisAngle4_normalVec.x = driver->AxisAngle2_normalVec.x;
			normalDriver->AxisAngle4_normalVec.y = driver->AxisAngle2_normalVec.y;
			normalDriver->AxisAngle4_normalVec.z = driver->AxisAngle2_normalVec.z;
			normalIndex++;
			normalDriver = (struct Driver *)((u8 *)normalDriver + sizeof(SVec3Slot));
		} while (normalIndex < 1);
	}

	driver->posCurr.x = CTR_MipsSll(sps->Union.QuadBlockColl.hitPos.x, FRACTIONAL_BITS_8);
	driver->posCurr.y = CTR_MipsSll(CTR_MipsAddLo(sps->Union.QuadBlockColl.hitPos.y, spawnPosY), FRACTIONAL_BITS_8);
	driver->posCurr.z = CTR_MipsSll(sps->Union.QuadBlockColl.hitPos.z, FRACTIONAL_BITS_8);
	driver->posPrev.y = driver->posCurr.y;
	driver->posPrev.x = driver->posCurr.x;
	driver->posPrev.z = driver->posCurr.z;
	driver->quadBlockHeight = CTR_MipsSll(sps->Union.QuadBlockColl.hitPos.y, FRACTIONAL_BITS_8);

	if ((spawnFlag & VEH_BIRTH_SPAWN_USE_LEVEL_POSITION) != 0)
	{
#ifdef CTR_AP
		/* A3-16: the fast-travel landing faces its save screen. */
		if (apTravel)
		{
			d->rotCurr.y = apTravelRot;
		}
		else
#endif
		if (doorInst != NULL)
		{
			driver->rotCurr.y = ANG_MODULO_TWO_PI(doorInst->rot.y + ANG_PI);
			GAME_TRACKER->gameMode2 &= ~GAME_MODE2_SPAWN_CLEAR_MASK;
		}
		else
		{
			register int shouldSpawnOutside CTR_PSX_REGISTER("$2") = spawnOutsideBoss;

			if (shouldSpawnOutside)
			{
				register struct GameTracker *bossTracker CTR_PSX_REGISTER("$4");
				register u32 rotY CTR_PSX_REGISTER("$5");
				register u32 updatedRotY CTR_PSX_REGISTER("$2");

				bossTracker = GAME_TRACKER;
				updatedRotY = (u16)PSX_GET(PSX_GET(bossTracker->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[1].rot.y;
				updatedRotY += ANG_HALF_PI;
				rotY = ANG_MODULO_TWO_PI(updatedRotY);

				driver->rotCurr.y = rotY;
				if ((bossTracker->gameMode2 & SPAWN_AT_BOSS) != 0)
				{
					if (bossTracker->levelID == CITADEL_CITY)
					{
						updatedRotY = rotY + ANG_HALF_PI;
						goto VehBirth_UpdateBossRotation;
					}

#ifdef CTR_AP
					// #169: arriving from Pinstripe's race means his garage's
					// venue, which boss track shuffle may have moved.
					if ((bossTracker->levelID == GEM_STONE_VALLEY) && (bossTracker->bossID == 3) &&
					    (bossTracker->prevLEV == AP_BossGarageVenue(3)))
#else
					if ((bossTracker->levelID == GEM_STONE_VALLEY) && (bossTracker->prevLEV == HOT_AIR_SKYWAY))
#endif
					{
						// NOTE(aalhendi): Make the redundant retail store observable so
						// GCC can schedule it into the following jump's delay slot.
						CTR_PSX_FORGET_VALUE(rotY);
						driver->rotCurr.y = rotY;
						goto VehBirth_BossRotationReady;
					}

					CTR_PSX_RELOAD(driver->rotCurr.y);
					updatedRotY = (u16)driver->rotCurr.y + ANG_PI;

				VehBirth_UpdateBossRotation:
					driver->rotCurr.y = ANG_MODULO_TWO_PI(updatedRotY);
				}

			VehBirth_BossRotationReady:
				GAME_TRACKER->gameMode2 &= ~GAME_MODE2_SPAWN_CLEAR_MASK;
				goto VehBirth_RotationReady;
			}

			if ((GAME_TRACKER->gameMode1 & ADVENTURE_ARENA) != 0)
			{
				if (GAME_TRACKER->podiumRewardID != NOFUNC)
				{
					driver->rotCurr.y = ANG_MODULO_TWO_PI(PSX_GET(PSX_GET(GAME_TRACKER->level1->ptrSpawnType2_PosRot)[1].coords.posRot)[0].rot.y);
					goto VehBirth_RotationReady;
				}

				if ((GAME_TRACKER->prevLEV != MAIN_MENU_LEVEL) && (GAME_TRACKER->prevLEV != -1) && (warppadRot != NULL))
				{
					driver->rotCurr.x = warppadRot[0];
					driver->rotCurr.y = warppadRot[1];
					driver->rotCurr.z = warppadRot[2];
					driver->rotCurr.y = ANG_MODULO_TWO_PI(driver->rotCurr.y + ANG_HALF_PI);
					goto VehBirth_RotationReady;
				}
			}

			{
				u8 spawnIndex = VEH_KART_SPAWN_ORDER[driver->driverID];

				driver->rotCurr.x = GAME_TRACKER->level1->DriverSpawn[spawnIndex].rot.x;
				driver->rotCurr.y = GAME_TRACKER->level1->DriverSpawn[spawnIndex].rot.y;
				driver->rotCurr.z = GAME_TRACKER->level1->DriverSpawn[spawnIndex].rot.z;
#ifdef CTR_AP
				{
					struct SpawnPosRot spawn;
					if (VehBirth_StartlineOverride(driver, spawnIndex, &spawn))
					{
						driver->rotCurr.x = spawn.rot.x;
						driver->rotCurr.y = spawn.rot.y;
						driver->rotCurr.z = spawn.rot.z;
					}
				}
#endif
				driver->rotCurr.y = ANG_MODULO_TWO_PI(driver->rotCurr.y + ANG_HALF_PI);
			}
		}
	}

VehBirth_RotationReady:
	driver->speed = 0;
	driver->speedApprox = 0;
	driver->jumpHeightCurr = 0;
	driver->jumpHeightPrev = 0;
	driver->forwardAccelImpulse = 0;
	driver->angle = driver->rotCurr.y;
	driver->rotPrev.x = driver->rotCurr.x;
	driver->rotPrev.y = driver->rotCurr.y;
	driver->rotPrev.z = driver->rotCurr.z;

	if ((doorInst != NULL) && ((spawnFlag & VEH_BIRTH_SPAWN_USE_LEVEL_POSITION) != 0))
	{
		driver->speed = VEH_BIRTH_DOOR_EXIT_SPEED;
	}

	// set animation to zero
	driver->instSelf->animIndex = 0;

	driver->instSelf->animFrame = VehFrameInst_GetStartFrame(0, VehFrameInst_GetNumAnimFrames(driver->instSelf, 0));

	// Set Scale (x, y, z)
	driver->instSelf->scale.x = VEH_BIRTH_DRIVER_INSTANCE_SCALE;
	driver->instSelf->scale.y = VEH_BIRTH_DRIVER_INSTANCE_SCALE;
	driver->instSelf->scale.z = VEH_BIRTH_DRIVER_INSTANCE_SCALE;

	driver->matrixArray = BAKED_GTE_MATRIX_NONE;
	driver->matrixIndex = 0;
	driver->jump_LandingBoost = 0;
	driver->jumpMeter = 0;
	driver->jumpMeterTimer = 0;
	driver->turnAngleCurr = 0;
	driver->turnAngleLerpVel = 0;
	driver->turnAnglePrev = 0;
	driver->rotCurr.w = 0;
	driver->rotPrev.w = 0;
	driver->pendingDamageType = 0;
	driver->jumpSquishStretch = 0;
	driver->underDriver = 0;
	driver->distanceDrivenBackwards = 0;
	driver->clockReceive = 0;
	driver->revEngineState = 0;
	driver->actionsFlagSet &= ~(ACTION_AIRBORNE | ACTION_HIGH_JUMP);

	if ((spawnFlag & VEH_BIRTH_SPAWN_INIT_RACE_STATE) == 0)
	{
		return;
	}
	CTR_PSX_KEEP_VALUE(spawnFlag);

	if (driver->instSelf->thread->modelIndex == DYNAMIC_PLAYER)
	{
#if defined(CTR_NATIVE)
		for (int funcIndex = DRIVER_FUNC_COUNT - 1; funcIndex >= 0; funcIndex--)
			driver->funcPtrs[funcIndex] = NULL;
#else
		register int funcIndex CTR_PSX_REGISTER("$6");
		register u8 *funcCursor CTR_PSX_REGISTER("$2");

		// NOTE(aalhendi): Retail carries a base at Driver+0x30 and clears
		// the function table through a +0x54 displacement.
		funcIndex = DRIVER_FUNC_COUNT - 1;
		funcCursor = (u8 *)driver + 0x30;
		do
		{
			*(DriverFunc *)(funcCursor + 0x54) = NULL;
			funcIndex--;
			funcCursor -= sizeof(DriverFunc);
		} while (funcIndex >= 0);
#endif

		CAM_StartOfRace(&GAME_TRACKER->cameraDC[driver->driverID]);

		driver->instSelf->thread->funcThTick = ((GAME_TRACKER->gameMode1 & (GAME_CUTSCENE | MAIN_MENU)) == 0) ? NULL : VehBirth_NullThread;

		// set OnInit function
		if ((GAME_TRACKER->gameMode1 & ADVENTURE_ARENA) != 0)
		{
			driver->funcPtrs[DRIVER_FUNC_INIT] = VehPhysProc_Driving_Init;
		}
		else
		{
			driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_RevEngine_Init;
		}
	}

	driver->lapIndex = 0;
	driver->numWumpas = 0;
	driver->lapTime = 0;
	driver->distanceToFinish_curr = 0;

	driver->actionsFlagSet &= ~(ACTION_RACE_FINISHED | ACTION_BOT);

	if ((GAME_TRACKER->gameMode2 & CHEAT_WUMPA) != 0)
	{
		driver->numWumpas = VEH_BIRTH_CHEAT_WUMPA_COUNT;
	}

	driver->heldItemID = HELD_ITEM_NONE;
	driver->numHeldItems = 0;
	driver->PickupLetterHUD.numCollected = 0;

	if ((GAME_TRACKER->gameMode2 & CHEAT_MASK) != 0)
	{
		driver->heldItemID = VEH_BIRTH_CHEAT_ITEM_MASK;
		driver->numHeldItems = VEH_BIRTH_CHEAT_ITEM_COUNT;
	}
	else if ((GAME_TRACKER->gameMode2 & CHEAT_TURBO) != 0)
	{
		driver->heldItemID = VEH_BIRTH_CHEAT_ITEM_TURBO;
		driver->numHeldItems = VEH_BIRTH_CHEAT_ITEM_COUNT;
	}
	else if ((GAME_TRACKER->gameMode2 & CHEAT_BOMBS) != 0)
	{
		driver->heldItemID = VEH_BIRTH_CHEAT_ITEM_BOMB;
		driver->numHeldItems = VEH_BIRTH_CHEAT_ITEM_COUNT;
	}

	driver->BattleHUD.numLives = GAME_TRACKER->battleSetup.lifeLimit;

	if (
	    // If Permanent Invisibility Cheat is Enabled
	    ((GAME_TRACKER->gameMode2 & CHEAT_INVISIBLE) != 0) &&

	    // only make players invisible, not AIs
	    (driver->driverID < GAME_TRACKER->numPlyrCurrGame))
	{
		driver->instSelf->flags &= ~(DRAW_TRANSPARENT | GHOST_DRAW_TRANSPARENT);

		driver->instSelf->flags |= GHOST_DRAW_TRANSPARENT;

		driver->invisibleTimer = VEH_BIRTH_CHEAT_DURATION;
	}

	if ((GAME_TRACKER->gameMode2 & CHEAT_ENGINE) != 0)
	{
		driver->superEngineTimer = VEH_BIRTH_CHEAT_DURATION;
	}
}


void VehBirth_TeleportAll(struct GameTracker *gGT, u32 spawnFlags)
{
	struct Driver *d;
	s16 i;

	// NOTE(aalhendi): Retail ignores this parameter and reloads gGT from globals.
	(void)gGT;

	for (i = 0; i < (int)len(GAME_TRACKER->drivers); i++)
	{
		d = GAME_TRACKER->drivers[i];

		if (d == NULL)
		{
			continue;
		}

		if (d->instSelf->thread->modelIndex == DYNAMIC_ROBOT_CAR)
		{
			BOTS_GotoStartingLine(d);
		}

		else
		{
			VehBirth_TeleportSelf(d, spawnFlags | VEH_BIRTH_SPAWN_USE_LEVEL_POSITION, 0);
		}
	}
}

enum
{
	VEH_EXTRA_DRIVER_MODEL_COUNT = 3,
};

typedef u32 VehBirthModelNameWord CTR_MAY_ALIAS;
typedef u16 VehBirthHalfword CTR_MAY_ALIAS;
typedef u32 VehBirthWord CTR_MAY_ALIAS;

#define VEH_BIRTH_MODEL_NAME_EQUALS(model, search)                                                          \
	((((const VehBirthModelNameWord *)(model)->name)[0] == ((const VehBirthModelNameWord *)(search))[0]) && \
	 (((const VehBirthModelNameWord *)(model)->name)[1] == ((const VehBirthModelNameWord *)(search))[1]) && \
	 (((const VehBirthModelNameWord *)(model)->name)[2] == ((const VehBirthModelNameWord *)(search))[2]) && \
	 (((const VehBirthModelNameWord *)(model)->name)[3] == ((const VehBirthModelNameWord *)(search))[3]))

#ifdef CTR_AP
struct Model *LOAD_ChaosSideModel(int i);
struct Model *AP_LooksModelFor(const char *searchName, struct Model *found);
static struct Model *VehBirth_FindModelByName(char *searchName);

// Character looks: every driver birth (player, AI, hub, race, 2P to 4P,
// ghosts) resolves its model here, so a racer's chosen look replaces the found
// model in one place. Podium, cutscenes and character select load their own
// files and keep the original model.
struct Model *VehBirth_GetModelByName(char *searchName)
{
	return AP_LooksModelFor(searchName, VehBirth_FindModelByName(searchName));
}

// The retail lookup keeps its retail name outside AP; one textual definition
// keeps the resident-namespace match tool's one-definition rule.
#define VEH_BIRTH_MODEL_LOOKUP static struct Model *VehBirth_FindModelByName
#else
#define VEH_BIRTH_MODEL_LOOKUP struct Model *VehBirth_GetModelByName
#endif
VEH_BIRTH_MODEL_LOOKUP(char *searchName)
{
	int i;
	register struct Model *m CTR_PSX_REGISTER("$6");
	register PsxModelPtr *loadedModels CTR_PSX_REGISTER("$2");
	struct Model *extraModel;
	PsxModelPtr *models;

	m = NULL;
	i = (s32)(size_t)m;
	// array to character models loaded,
	// maximum of 4, used in VS mode
	for (; i < VEH_EXTRA_DRIVER_MODEL_COUNT; i++)
	{
		extraModel = GAME_DRIVER_MODEL_EXTRAS[i].model;

		if ((extraModel != NULL) && VEH_BIRTH_MODEL_NAME_EQUALS(extraModel, searchName))
		{
			// character found, return pointer
			return extraModel;
		}
	}

#ifdef CTR_AP
	// The chaos Final Challenge's two extra rivals beyond the three slots.
	for (i = 0; (m = LOAD_ChaosSideModel(i)) != NULL; i++)
	{
		if (VEH_BIRTH_MODEL_NAME_EQUALS(m, searchName))
		{
			return m;
		}
	}
	m = NULL;
#endif

	loadedModels = GAME_PLAYER_OBJECT_LIST;

	if (loadedModels != NULL)
	{
		models = loadedModels;
		m = PSX_GET(models[0]);
		if (m != NULL)
		{
			do
			{
				if (VEH_BIRTH_MODEL_NAME_EQUALS(m, searchName))
				{
					goto FoundModel;
				}

				models++;
				m = PSX_GET(models[0]);
			} while (m != NULL);
		}
	}

FoundModel:
	return m;
}

#undef VEH_BIRTH_MODEL_NAME_EQUALS

void VehBirth_SetConsts(struct Driver *driver)
{
	register struct MetaPhys *metaPhysBase CTR_PSX_REGISTER("$8");
	register struct MetaPhys *metaPhys CTR_PSX_REGISTER("$5");
	register u32 metaPhysPage CTR_PSX_REGISTER("$2");
	register u32 metaPhysByteOffset CTR_PSX_REGISTER("$6");
	register u32 i CTR_PSX_REGISTER("$7");
	struct MetaDataCHAR *characterMetadata;
	register s16 *characterIDs;
#ifdef CTR_NATIVE
	int roomStats = 0;
#ifdef CTR_AP
	roomStats = ctr_cfg_active() && AP_CapabilityRoomStatsRace();
#endif
	const int palPenta = Penta_UsePalStats(g_config.pentaStats,
	    GAME_CHARACTER_IDS[driver->driverID] == PENTA_PENGUIN,
	    NativeRacers_Driver(driver->driverID), roomStats);
	CTR_STATIC_ASSERT(PENTA_PAL_ACCEL_ROW == ACCEL_CLASS_STAT);
	CTR_STATIC_ASSERT(PENTA_PAL_SPEED_ROW == SPEED_CLASS_STAT);
	CTR_STATIC_ASSERT(PENTA_PAL_ACCEL_SPEED_ROW == ACCEL_SPEED_CLASS_STAT);
#endif

	i = 0;
	characterMetadata = GAME_CHARACTER_METADATA;
	characterIDs = GAME_CHARACTER_IDS;
	VEH_LOAD_META_PHYS_BASE(metaPhysBase, metaPhysPage);
	metaPhys = metaPhysBase;
	metaPhysByteOffset = i;
	for (; i < VEH_BIRTH_META_PHYS_COUNT; metaPhys++, i++, metaPhysByteOffset += sizeof(*metaPhys))
	{
		u32 engineValueOffset;
		int driverFieldOffset;
		u8 *metaPhysValue;
		u8 *driverField;
#ifdef CTR_NATIVE
		if (palPenta && (i == PENTA_PAL_ACCEL_ROW || i == PENTA_PAL_SPEED_ROW || i == PENTA_PAL_ACCEL_SPEED_ROW))
		{
			*(VehBirthHalfword *)DRIVER_META_PHYS_FIELD(driver, metaPhys->offset) = (s16)Penta_PhysValue(1, i, 0);
			continue;
		}
#endif

		switch ((u32)metaPhys->size)
		{
		case 1:
			driverFieldOffset = metaPhys->offset;
			engineValueOffset = VEH_BIRTH_ENGINE_ID(characterMetadata, characterIDs, driver) * sizeof(s32);
			engineValueOffset += metaPhysByteOffset;
			metaPhysValue = (u8 *)((size_t)engineValueOffset + (size_t)metaPhysBase);
			driverField = DRIVER_META_PHYS_FIELD(driver, driverFieldOffset);
			driverField[0] = metaPhysValue[offsetof(struct MetaPhys, value)];
			break;

		case 2:
			driverFieldOffset = metaPhys->offset;
			engineValueOffset = VEH_BIRTH_ENGINE_ID(characterMetadata, characterIDs, driver) * sizeof(s32);
			engineValueOffset += metaPhysByteOffset;
			metaPhysValue = (u8 *)((size_t)engineValueOffset + (size_t)metaPhysBase);
			driverField = DRIVER_META_PHYS_FIELD(driver, driverFieldOffset);
			*(VehBirthHalfword *)driverField = *(VehBirthHalfword *)(metaPhysValue + offsetof(struct MetaPhys, value));
			break;

		case 4:
			driverFieldOffset = metaPhys->offset;
			engineValueOffset = VEH_BIRTH_ENGINE_ID(characterMetadata, characterIDs, driver) * sizeof(s32);
			engineValueOffset += metaPhysByteOffset;
			metaPhysValue = (u8 *)((size_t)engineValueOffset + (size_t)metaPhysBase);
			driverField = DRIVER_META_PHYS_FIELD(driver, driverFieldOffset);
			*(VehBirthWord *)driverField = *(VehBirthWord *)(metaPhysValue + offsetof(struct MetaPhys, value));
			break;
		}
	}

#ifdef CTR_AP
	// AP stat package, applied AFTER the vanilla loop over the same struct
	// Driver offsets. Deliberately a post-pass and not a widened metaPhys table:
	// value[] is indexed by engineID, which is also the engine-audio index
	// (HOWL_Engine.c, VehBirth_SetConsts), so widening the class enum would
	// change engine sound per character. No vanilla data layout is touched and
	// the call is a no-op unless an AP package is active.
	AP_CharSwap_ApplyStatPackage(driver);
#endif
#ifdef CTR_NATIVE
	SpeedClass_ApplyConsts(driver);
#endif
}

void VehBirth_EngineAudio_AllPlayers(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	struct Thread *th;
	struct Driver *d;
#ifndef CTR_NATIVE
	register u32 driverID CTR_PSX_REGISTER("$3");
	register int engine CTR_PSX_REGISTER("$4");
#endif

	for (th = gGT->threadBuckets[PLAYER].thread; th != 0; th = th->siblingThread)
	{
		d = th->object;
#ifdef CTR_NATIVE
		EngineAudio_InitOnce(EngineAudio_PlayerSoundID(d), HOWL_SFX_CENTER_NO_DISTORTION);
#else
		driverID = d->driverID;
		engine = GAME_CHARACTER_METADATA[GAME_CHARACTER_IDS[driverID]].engineID;
		CTR_PSX_MEMORY_BARRIER();
		engine = (engine * 4) + driverID;

		EngineAudio_InitOnce((u16)engine, HOWL_SFX_CENTER_NO_DISTORTION);
#endif
	}
}

void VehBirth_NullThread(struct Thread *t)
{
	(void)t;
}

void VehBirth_TireSprites(struct Thread *t)
{
	struct Driver *d = t->object;
	struct IconGroup *tireAnim = GAME_TRACKER->iconGroup[0];
	struct GameTracker *battleGameTracker;
	int battleTeamID;
	int battleLifeLimit;
	int driverID = d->driverID;

	PsxIconPtr *tire = ICONGROUP_GETICONS(tireAnim);
	d->wheelSprites = tire;

	d->wheelSize = VEH_BIRTH_WHEEL_SIZE;

	if (
	    // if character ID is oxide
	    (GAME_CHARACTER_IDS[driverID] == NITROS_OXIDE) && (GAME_TRACKER->levelID != MAIN_MENU_LEVEL))
	{
		d->wheelSize = 0;
	}
#if defined(CTR_NATIVE)
	// A custom racer's own wheel setting wins over its template's.
	if ((GAME_TRACKER->levelID != MAIN_MENU_LEVEL) && (NativeRacers_Driver(driverID) >= 0))
	{
		d->wheelSize = NativeRacers_Wheels(NativeRacers_Driver(driverID)) ? VEH_BIRTH_WHEEL_SIZE : 0;
	}
#endif

	d->tireColor = DRIVER_TIRE_COLOR_DEFAULT;
	d->tireColorCycleTimer = DRIVER_TIRE_COLOR_TIMER_INITIAL;
	d->heldItemID = HELD_ITEM_NONE;

	d->engineSoundMode = ENGINE_SOUND_DYNAMIC;

	d->AxisAngle1_normalVec.y = FP_ONE;
	d->AxisAngle2_normalVec.y = FP_ONE;
	d->reserved_0x412 = VEH_BIRTH_RESERVED_0x412_INITIAL;
	d->numFramesSpentSteering = VEH_BIRTH_STEERING_FRAMES_RESET;

	d->terrainMeta1 = VehAfterColl_GetTerrain(TERRAIN_NONE);

	battleGameTracker = GAME_TRACKER;
	battleTeamID = d->driverID;
	battleLifeLimit = battleGameTracker->battleLifeLimit;
	d->BattleHUD.teamID = battleTeamID;
	d->quip1 = VEH_BIRTH_QUIP_NONE;
	d->quip3 = VEH_BIRTH_QUIP_NONE;
	d->BattleHUD.numLives = battleLifeLimit;
}

void VehBirth_NonGhost(struct Thread *t, int index)
{
	register int playerIndex CTR_PSX_REGISTER("$19") = index;
	struct Driver *d;
	struct MetaDataCHAR *characterMetadata;
	int collisionValue;
	int id;
	size_t characterMetadataAddress;
	struct Model *m;
	struct Instance *inst;
	struct Instance *wakeInst;

	// model index = DYNAMIC_PLAYER,
	// AI will override this right after
	// the end of the function
	collisionValue = DYNAMIC_PLAYER;
	CTR_PSX_KEEP_VALUE(playerIndex);
	CTR_PSX_KEEP_VALUE(collisionValue);
	t->modelIndex = (s16)collisionValue;

	collisionValue = THREAD_DRIVER_HIT_RADIUS;
	t->driverHitRadius = (s16)collisionValue;
	collisionValue = THREAD_DRIVER_HIT_RADIUS_SQUARED;
	t->driverHitRadiusSquared = collisionValue;
	collisionValue = THREAD_DRIVER_HIT_RADIUS;
	t->driverCollisionReserved_0x3e = (s16)collisionValue;
	t->driverCollisionReserved_0x3c = 0;
	t->driverCollisionReserved_0x40 = 0;

	d = t->object;
	characterMetadata = GAME_CHARACTER_METADATA;

	if ((GAME_TRACKER->gameMode1 & MAIN_MENU) != 0)
	{
		id = GAME_CHARACTER_IDS[0];
	}
	else
	{
		register s16 *characterIDs CTR_PSX_REGISTER("$2");
		register s16 *characterID CTR_PSX_REGISTER("$3");

		characterIDs = GAME_CHARACTER_IDS;
		characterID = &characterIDs[playerIndex];
		id = *characterID;
	}

	characterMetadataAddress = (size_t)characterMetadata + ((size_t)id * sizeof(*characterMetadata));
	m = VehBirth_GetModelByName(((struct MetaDataCHAR *)characterMetadataAddress)->name_Debug);
#if defined(CTR_NATIVE)
	// A custom racer drives its own model (docs/CUSTOM_RACERS.md).
	if ((GAME_TRACKER->gameMode1 & MAIN_MENU) == 0)
	{
		struct Model *botModel = NativeRacers_BotModel(playerIndex);
		if (botModel != NULL)
			m = botModel;
		struct Model *racerModel = NativeRacers_RaceModel(NativeRacers_Driver(playerIndex));
		if (racerModel != NULL)
			m = racerModel;
	}
#endif

	inst = INSTANCE_Birth3D(m, m->name, t);

	t->inst = inst;

	// Wake
	m = GAME_TRACKER->modelPtr[STATIC_WAKE];
	if (m != 0)
	{
		wakeInst = INSTANCE_Birth3D(m, m->name, 0);
		d->wakeInst = wakeInst;

		if (wakeInst != 0)
		{
			wakeInst->flags |= HIDE_MODEL | ANIM_LOOP;
		}
	}

	inst = t->inst;
	if (playerIndex < GAME_TRACKER->numPlyrCurrGame)
	{
		inst->flags |= OWNER_PUSHBUFFER_GATE;
	}

	d->driverID = playerIndex;
	d->instSelf = inst;

	VehBirth_TireSprites(t);
#ifdef CTR_NATIVE
	// NOTE(aalhendi): Retail leaves terrainMeta2 unset until COLL_FIXED;
	// native cannot dereference the PS1 low-memory null-space before then.
	// Supply the words retail reads there instead: the BIOS leaves its exception
	// jump in low memory, so speedMultiplier is 0x03400008 until first ground
	// contact, which changes the launch.
	local_persist struct Terrain lowMemoryTerrain = {.flags = 0x275a0c80, .speedMultiplier = 0x03400008};
	d->terrainMeta2 = &lowMemoryTerrain;
#endif
	VehBirth_SetConsts(d);

	// if you are in cutscene or in main menu
	if ((GAME_TRACKER->gameMode1 & GAME_MODE_MENU_OR_CUTSCENE_MASK) != 0)
	{
		// dont update, make invisible
		t->funcThTick = VehBirth_NullThread;
		inst->flags |= HIDE_MODEL;
	}
}

struct Driver *VehBirth_Player(int index)
{
	register struct Thread *t CTR_PSX_REGISTER("$16");
	register struct Driver *d CTR_PSX_REGISTER("$17");
	int teamID;

	t = PROC_BirthWithObject(VEH_BIRTH_PLAYER_THREAD_FLAGS, 0, VEH_PLAYER_THREAD_NAME, 0);
	d = t->object;
	memset(d, 0, DRIVER_NTSC_RETAIL_SIZE);

	VehBirth_NonGhost(t, index);

	teamID = (s8)GAME_TRACKER->battleSetup.teamOfEachPlayer[index];
	d->funcPtrs[DRIVER_FUNC_INIT] = VehPhysProc_Driving_Init;
	d->BattleHUD.teamID = teamID;

	return d;
}
