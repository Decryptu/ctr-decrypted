#include <common.h>

#if defined(CTR_NATIVE)
static void UI_RenderFrame_DrawReplayControls(const char *status)
{
	char *line1 = (char *)"* PLAY/PAUSE   [ STEP";
	char *line2 = (char *)"L - SPEED + R";
	int width1 = DecalFont_GetLineWidth(line1, FONT_SMALL);
	int width2 = DecalFont_GetLineWidth(line2, FONT_SMALL);
	int panelWidth = ((width1 > width2) ? width1 : width2) + 0xc;
	int lineHeight = data.PlayerCommentBoxParams[FONT_SMALL];
	int textYOffset = data.PlayerCommentBoxParams[4 + FONT_SMALL];
	RECT panel;

	panel.x = (s16)(0x100 - (panelWidth >> 1));
	panel.y = 0xb7;
	panel.w = (s16)panelWidth;
	panel.h = (s16)(lineHeight * 2);

	DecalFont_DrawLine((char *)status, 0x100, 4, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
	DecalFont_DrawLine(line1, 0x100, panel.y + textYOffset, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	DecalFont_DrawLine(line2, 0x100, panel.y + lineHeight + textYOffset, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	RECTMENU_DrawInnerRect(&panel, 0, sdata->gGT->backBuffer->otMem.uiOT);
}
#endif

// To do: add a header

// CTR_NATIVE only adds an ST1 map-metadata null guard below.
void UI_RenderFrame_Racing()
{
	s16 sVar1;
	s16 sVar2;
	u8 bVar3;
	int partTimeVariable1;
	u32 *ptrColor;
	char *pbVar6;
	int i;
	struct PushBuffer *pb;
	u32 partTimeVariable5;
	struct Icon *iconPtr;
	u32 *primMemCurr;
	char *fmt;
	POLY_G4 *TurboCounterBar;
	s16 sVar17;
	struct Driver *playerStruct;
	struct UiElement2D *hudStructPtr;
	struct UIMap *levPtrMap;
	char cVar22;
	SVec2 wumpaModelPos;
	SVec2 letterCtrPos;
	char string[24];
	SVec2 turboCountPos;
	s16 local_30[2];
	struct Thread *playerThread;
	struct DB *backBuffer;
	struct Thread *turboThread;
	struct Turbo *turboThreadObject;
	int offset;
	u32 mapPosX;
	u32 mapPosY;

	offset = 0;

	struct GameTracker *gGT;
	gGT = sdata->gGT;

	int numPlyr = gGT->numPlyrCurrGame;
	int gameMode1 = gGT->gameMode1;

#if defined(CTR_NATIVE)
	{
		const char *replayControlStatus = NativeGhostInput_GetReplayControlStatus();
		if (replayControlStatus != NULL)
		{
			UI_RenderFrame_DrawReplayControls(replayControlStatus);
		}
	}
#endif

	// Get pointer to array of HUD structs
	hudStructPtr = (struct UiElement2D *)data.hudStructPtr[numPlyr - 1];

	levPtrMap = 0;

	// adding this here so the compiler doesn't complain
	wumpaModelPos.x = 0;
	wumpaModelPos.y = 0;
	turboCountPos.x = 0;
	turboCountPos.y = 0;

	UI_WeaponBG_AnimateShine();

	// if time on clock is zero
	if (gGT->elapsedEventTime == 0)
	{
		for (i = 0; i < 8; i++)
		{
			data.rankIconsTransitionTimer[i] = 0;

			pbVar6 = &sdata->kartSpawnOrderArray[i];

			data.rankIconsCurr[i] = (u16)*pbVar6;
			data.rankIconsDesired[i] = (u16)*pbVar6;
		}
	}

	// If not drawing intro-race cutscene
	if ((gameMode1 & START_OF_RACE) == 0)
	{
		if ((gGT->hudFlags & HUD_FLAG_RENDER_LESS) == 0)
		{
			// If you press Triangle
			if ((sdata->gGamepads->gamepad[0].buttonsTapped & 0x40000) != 0)
			{
				// if & 8, remove bit 8,
				// if !& 8, add bit 8,
				// toggle map and speedometer
				sdata->HudAndDebugFlags ^= 8;
#ifdef CTR_NATIVE
				g_config.hudSpeedometer = (sdata->HudAndDebugFlags & 8) != 0;
#endif
			}
		}
		else
		{
			gGT->hudFlags &= HUD_FLAG_CLEAR_RENDER_LESS_MASK;
		}
	}

	// numPlyrCurrGame is 0
	if ((numPlyr == '\0') &&

	    ((gGT->drivers[0]->actionsFlagSet & ACTION_BOT) != 0))
	{
		// force draw speedometer, and not map, why?
		sdata->HudAndDebugFlags = 8;
	}
#ifdef CTR_NATIVE
	// Native: the player's map/speedometer choice outlives the session and the
	// attract demo's override above (config.ini [State] hud_speedometer).
	else if (g_config.hudSpeedometer)
	{
		sdata->HudAndDebugFlags |= 8;
	}
	else
	{
		sdata->HudAndDebugFlags &= ~8;
	}
#endif

#ifdef CTR_NATIVE
	// NOTE(aalhendi): Native can load levels before ST1 map metadata is present.
	if ((PSX_GET(gGT->level1->ptrSpawnType1) != 0) && (PSX_GET(gGT->level1->ptrSpawnType1)->count != 0))
#else
	if (PSX_GET(gGT->level1->ptrSpawnType1)->count != 0)
#endif
	{
		levPtrMap = ST1_GETPOINTER(PSX_GET(gGT->level1->ptrSpawnType1), ST1_MAP);
	}

	// If you are not in Relic Race, and not in battle mode,
	// and not in time trial
	if ((gameMode1 & (RELIC_RACE | TIME_TRIAL | BATTLE_MODE)) == 0)
	{
		UI_DrawRankedDrivers();
	}

	// pointer to first Player thread
	playerThread = gGT->threadBuckets[PLAYER].thread;

	cVar22 = '\0';
	if (playerThread != 0)
	{
		// Loop through all player threads
		do
		{
			// pointer to player structure
			playerStruct = (struct Driver *)playerThread->object;
			// if player has not driven backwards very far,
			if ((playerStruct->distanceDrivenBackwards < 0x1f5)

			    ||

			    ((playerStruct->actionsFlagSet & ACTION_DRIVING_WRONG_WAY) == 0))
			{
			LAB_80053260:
				if ((gameMode1 & PAUSE_ALL) == 0)
				{
					// execute Jump meter and landing boost processes
					UI_JumpMeter_Update(playerStruct);
				}
			}

			// if racer has travelled
			// wrong way for too long
			else
			{
				if ((gameMode1 & PAUSE_ALL) == 0)
				{
					pb = &gGT->pushBuffer[playerStruct->driverID];

					// if "Time on clock" last 0xXX u8 is greater than 0x80 and less than 0xFF
					if ((gGT->elapsedEventTime & 0x80) != 0)
					{
						DecalFont_DrawLine(sdata->lngStrings[LNG_WRONG_WAY],

						                   // midpointX
						                   pb->rect.x + (pb->rect.w >> 1),

						                   // midpointY, 0x1e higher
						                   pb->rect.y + (pb->rect.h >> 1) - 0x1e,

						                   FONT_BIG, (JUSTIFY_CENTER | ORANGE));
					}

					// The text will not show if the last u8 is more than 0x00 and less than 0x7F.
					// This is what makes the text flicker, rather than drawing solid

					cVar22 = '\x01';
					goto LAB_80053260;
				}
			}

			if (
			    // numPlyrCurrGame is less than 2 (1P mode)
			    (numPlyr < 2) &&
			    // if want to draw speedometer
			    ((sdata->HudAndDebugFlags & 8) != 0))
			{
				UI_DrawSpeedNeedle(hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].x + offset, hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].y, playerStruct);
				UI_JumpMeter_Draw(hudStructPtr[UI_HUD_SLOT_JUMP_METER].x, hudStructPtr[UI_HUD_SLOT_JUMP_METER].y, playerStruct);
				UI_DrawSlideMeter(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x + offset, hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y, playerStruct);
				UI_DrawSpeedBG(hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].x, hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].y, playerStruct);
			}

			if ((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) == 0)
			{
				// If you're not in Battle Mode
				if ((gameMode1 & BATTLE_MODE) == 0)
				{
					// Draw powerslide meter
					UI_DrawSlideMeter(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x + offset, hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y, playerStruct);

#ifdef CTR_NATIVE
					if (g_config.driftRing)
					{
						UI_DrawDriftRing(playerStruct);
					}
					// Extras "Reserves Meter": 5px under the boost bar, 1P only. Sits
					// inside the not-finished / not-battle gate so it inherits the
					// boost bar's visibility (hidden after the finish line and in
					// battle).
					if (g_config.reservesMeter && numPlyr == 1)
					{
						UI_DrawReservesMeter(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x + offset, hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y + 5, playerStruct);
					}
#endif
#ifdef CTR_AP
					// AP HUD: a numeric speed readout left of the boost bar in an AP
					// session, its baseline on the bar's: the bar sits at the bottom of
					// the screen, so a readout under it was drawn off screen.
					if (ctr_cfg_active() && numPlyr == 1)
					{
						UI_DrawSpeedNum(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x + offset - 49,
						                hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y - data.font_charPixHeight[FONT_BIG] + 2, playerStruct);
					}
#endif
				}

				// If you are not in Time Trial or Relic Race
				if ((gameMode1 & (TIME_TRIAL | RELIC_RACE)) == 0)
				{
					UI_DrawNumWumpa(hudStructPtr[UI_HUD_SLOT_WUMPA_COUNT].x, hudStructPtr[UI_HUD_SLOT_WUMPA_COUNT].y, playerStruct);
				}
			}

			// If you're in a Relic Race
			if ((gameMode1 & RELIC_RACE) != 0)
			{
				UI_DrawNumTimebox(hudStructPtr[UI_HUD_SLOT_TIMEBOX].x, hudStructPtr[UI_HUD_SLOT_TIMEBOX].y, playerStruct);
			}

			// If game is not paused
			if ((gameMode1 & PAUSE_ALL) == 0)
			{
				if (playerStruct->PickupWumpaHUD.numCollected != 0)
				{
					wumpaModelPos.x = hudStructPtr[UI_HUD_SLOT_FRUIT_MODEL].x;
					wumpaModelPos.y = hudStructPtr[UI_HUD_SLOT_FRUIT_MODEL].y;

					// if cooldown between items is over
					if (playerStruct->PickupWumpaHUD.cooldown == 0)
					{
						// deduct from number of queued items to pick up
						playerStruct->PickupWumpaHUD.numCollected--;

						if (LOAD_IsOpen_RacingOrBattle() &&

						    // If you're not in Adventure Arena
						    ((gameMode1 & ADVENTURE_ARENA) == 0))
						{
							RB_Player_ModifyWumpa(playerStruct, 1);
						}


						// OtherFX_Play to get wumpa fruit
						OtherFX_Play(0x42, 1);

						// initial timer value
						partTimeVariable1 = FPS_DOUBLE(5);

						// if timer is already running, set new timer value
						if (playerStruct->PickupWumpaHUD.numCollected != 0)
						{
							goto LAB_80053498;
						}
					}
					else
					{
						UI_Lerp2D_HUD(CTR_VECTOR_DATA(&(wumpaModelPos)), (int)playerStruct->PickupWumpaHUD.startX, (int)playerStruct->PickupWumpaHUD.startY,
						              hudStructPtr[UI_HUD_SLOT_FRUIT_MODEL].x, hudStructPtr[UI_HUD_SLOT_FRUIT_MODEL].y, playerStruct->PickupWumpaHUD.cooldown,
						              FPS_DOUBLE(5));

						// subtract one from timer
						partTimeVariable1 = playerStruct->PickupWumpaHUD.cooldown - 1;

					LAB_80053498:

						// set timer value
						playerStruct->PickupWumpaHUD.cooldown = partTimeVariable1;
					}

					PsxIconPtr *iconPtrArray = ICONGROUP_GETICONS(gGT->iconGroup[0xB]);

					// "wumpaposter" icon group
					DecalHUD_DrawPolyFT4(PSX_GET(iconPtrArray[0]), (int)wumpaModelPos.x, (int)wumpaModelPos.y,

					                     // pointer to PrimMem struct
					                     &gGT->backBuffer->primMem,

					                     // pointer to OT memory
					                     gGT->pushBuffer_UI.ptrOT,

					                     0, hudStructPtr[UI_HUD_SLOT_WEAPON].scale);
				}

				if (playerStruct->PickupLetterHUD.cooldown != 0)
				{
					struct Instance *curr;
					letterCtrPos.x = hudStructPtr[UI_HUD_SLOT_TOKEN_OR_CTR].x;
					letterCtrPos.y = hudStructPtr[UI_HUD_SLOT_TOKEN_OR_CTR].y;

					// C-Letter
					if (playerStruct->PickupLetterHUD.modelID == STATIC_C)
					{
						curr = sdata->ptrHudC;
					}

					// T-letter
					else if (playerStruct->PickupLetterHUD.modelID == STATIC_T)
					{
						letterCtrPos.x += 0x1d;
						letterCtrPos.y -= 1;
						curr = sdata->ptrHudT;
					}

					// R-Letter
					else
					{
						letterCtrPos.x += 0x3a;
						curr = sdata->ptrHudR;
					}

					// make visible
					curr->flags &= ~HIDE_MODEL;

					// reduce frame counter
					playerStruct->PickupLetterHUD.cooldown--;

					// PickupLetterHUD.startX and PickupLetterHUD.startY are start position of animation

					// Interpolate from start pos to end pos
					UI_Lerp2D_HUD(CTR_VECTOR_DATA(&(letterCtrPos)), playerStruct->PickupLetterHUD.startX, playerStruct->PickupLetterHUD.startY,
					              (int)letterCtrPos.x, (int)letterCtrPos.y, (int)playerStruct->PickupLetterHUD.cooldown, FPS_DOUBLE(10));

					curr->matrix.t[0] = UI_ConvertX_2((int)letterCtrPos.x, 0x200);
					curr->matrix.t[1] = UI_ConvertY_2((int)letterCtrPos.y, 0x200);
					curr->matrix.t[2] = 0x200;
				}
			}

			// If you're not in a Relic Race
			if ((gameMode1 & RELIC_RACE) == 0)
			{
				if ((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) == 0)
				{
					// Draw weapon and number of wumpa fruit in HUD
					UI_Weapon_DrawSelf(hudStructPtr[UI_HUD_SLOT_WEAPON].x, hudStructPtr[UI_HUD_SLOT_WEAPON].y, hudStructPtr[UI_HUD_SLOT_WEAPON].scale,
					                   playerStruct);
				}
			}

			// if you are in relic mode
			else
			{
				// If you smashed a time crate, this variable is set to 10
				if (playerStruct->PickupTimeboxHUD.cooldown != 0)
				{
					// DAT_8008d530
					// -%ld

					// Make string with number of time crate
					// print "-x" where x is the amount of seconds
					int pickupColor = PERIWINKLE;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
					if (AP_RelicRuntimeActive())
						pickupColor = AP_RelicPickupLabel(string, sizeof string, gGT->timeCrateTypeSmashed);
					else
#endif
						sprintf(&string[0], &sdata->s_subtractLongInt[0], gGT->timeCrateTypeSmashed);

					// 4b4 and 4b6 are WindowStartPos(x,y) from PushBuffer, inside Driver
					UI_Lerp2D_HUD(CTR_VECTOR_DATA(&(wumpaModelPos)), playerStruct->PickupTimeboxHUD.startX, playerStruct->PickupTimeboxHUD.startY, 0x14, 8,
					              playerStruct->PickupTimeboxHUD.cooldown, FPS_DOUBLE(10));

					// Decrease remaining number of frames for this to be on screen
					playerStruct->PickupTimeboxHUD.cooldown--;

					// Put string on the screen
					// This happens for 10 frames
					DecalFont_DrawLine(&string[0], (int)wumpaModelPos.x, (int)wumpaModelPos.y, FONT_BIG, pickupColor);
				}
			}

			// === Naughty Dog Bug ===
			// This block will never execute in Life Limit,
			// even though original code has a block inside this IF
			// that checks for Life Limit

			// if you're in battle mode, while not paused
			// and you do not have a life limit
			if ((gameMode1 & (LIFE_LIMIT | BATTLE_MODE | PAUSE_ALL)) == BATTLE_MODE)
			{
				// If the animation for adding points is over
				if (playerStruct->BattleHUD.cooldown == 0)
				{
					// Delete the change that in score that was queued
					playerStruct->BattleHUD.scoreDelta = 0;
				}

				// if the animation is not done
				else
				{
					wumpaModelPos.x = hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].x + 0x20;
					wumpaModelPos.y = hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].y;

					partTimeVariable1 = playerStruct->BattleHUD.scoreDelta;

					if ((gameMode1 & LIFE_LIMIT) == 0)
					{
						if (partTimeVariable1 < 1)
						{
							fmt = &sdata->s_subtractInt[0];

							if (partTimeVariable1 < 0)
							{
								partTimeVariable1 = -partTimeVariable1;
							}
						}
						else
						{
							fmt = &sdata->s_additionLongInt[0];
						}
					}
					else
					{
						fmt = &sdata->s_subtractLongInt[0];
					}

					sprintf((char *)&string[0], fmt, partTimeVariable1);

					UI_Lerp2D_HUD(CTR_VECTOR_DATA(&(wumpaModelPos)), (int)playerStruct->BattleHUD.startX, (int)playerStruct->BattleHUD.startY,
					              (int)(hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].x + 0x20), (int)(hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].y + 8),
					              playerStruct->BattleHUD.cooldown, FPS_DOUBLE(5));

					// subtract one from the number of frames that the animation lasts
					playerStruct->BattleHUD.cooldown--;

					// print the string that shows the change in your score
					DecalFont_DrawLine((char *)&string[0], (int)wumpaModelPos.x, (int)wumpaModelPos.y, FONT_SMALL, RED);
				}
			}

			if ((gameMode1 & BATTLE_MODE) == 0)
			{
				if ((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) == 0)
				{
					UI_DrawLapCount(hudStructPtr[UI_HUD_SLOT_LAP_COUNT].x, hudStructPtr[UI_HUD_SLOT_LAP_COUNT].y,
					                (u32)hudStructPtr[UI_HUD_SLOT_LAP_COUNT].scale, playerStruct);
				}
			}
			else
			{
				// Draw how many points or lifes the player has
				UI_DrawBattleScores((int)hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].x, (int)hudStructPtr[UI_HUD_SLOT_BATTLE_SCORE].y, playerStruct);
			}

			if (((gameMode1 & (ARCADE_MODE | ADVENTURE_MODE)) != 0) && ((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) != 0))
			{
				AA_EndEvent_DisplayTime((u32)playerStruct->driverID, 0);
			}

			partTimeVariable5 = gameMode1;

			// If you are in Relic Race, and not in battle mode, and not in time trial
			if ((partTimeVariable5 & 0x4020020) == 0)
			{
				if (((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) == 0) || ((
				                                                                        // if numPlyrCurrGame is 2
				                                                                        numPlyr == '\x02' &&

				                                                                        // AND

				                                                                        // Not Arcade Mode (must be VS or Battle)
				                                                                        ((partTimeVariable5 & 0x400000) == 0))))
				{
					sVar17 = 0;
					partTimeVariable5 = 0;
				}
				else
				{
					// if numPlyrCurrGame is less than 3
					if (numPlyr < 3)
					{
						goto LAB_80053af4;
					}

					bVar3 = (FPS_HALF(gGT->timer) & 1) == 0;
					sVar17 = (u16)bVar3 << 2;
					partTimeVariable5 = ((u32)bVar3 << 0x12) >> 0x10;
				}

				sVar1 = hudStructPtr[UI_HUD_SLOT_RANK].x;
				sVar2 = hudStructPtr[UI_HUD_SLOT_RANK].y;
				UI_DrawPosSuffix(sVar1, sVar2, playerStruct, (s16)partTimeVariable5);

				if (numPlyr > 2)
				{
					// Get Color Data
					ptrColor = data.ptrColor[sVar17];

					// icon pointer, specifically for the big rank icons that start at 0x19
					iconPtr = gGT->ptrIcons[(int)playerStruct->driverRank + 0x19];

				LAB_80053aec:
					DecalHUD_DrawPolyGT4(
					    // icon pointer
					    iconPtr,

					    // position
					    (int)hudStructPtr[UI_HUD_SLOT_BIG1].x, (int)hudStructPtr[UI_HUD_SLOT_BIG1].y,

					    &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT,

					    // color data
					    ColorCode_Load(&ptrColor[0]), ColorCode_Load(&ptrColor[1]), ColorCode_Load(&ptrColor[2]), ColorCode_Load(&ptrColor[3]),

					    0, FP(1.0));
				}
			}

			// If you're in end-of-race and Battle
			else if ((partTimeVariable5 & 0x200020) == 0x200020)
			{
				partTimeVariable5 = (u32)((FPS_HALF(gGT->timer) & 1) == 0) << 2;

				// Draw the "st", "nd", "rd" suffix after "1st, 2nd, 3rd, etc"
				UI_DrawPosSuffix(hudStructPtr[UI_HUD_SLOT_RANK].x, hudStructPtr[UI_HUD_SLOT_RANK].y, playerStruct, (s16)partTimeVariable5);

				// Get Color Data
				ptrColor = data.ptrColor[partTimeVariable5];

				// pointer to icon
				// get rank icon of each battle team after battle is over
				// OH GOD THIS IS CONVOLUTED and probably wrong --Super
				iconPtr = gGT->ptrIcons[gGT->battleSetup.finishedRankOfEachTeam[playerStruct->BattleHUD.teamID] + 0x19];

				goto LAB_80053aec;
			}
		LAB_80053af4:

			// draw lock-on target for driver, if
			// a missile or warpball is chasing them
			UI_TrackerSelf(playerStruct);

			// If you're in Battle
			if ((gameMode1 & BATTLE_MODE) != 0)
			{
				// Draw arrows over the heads of other players (not AIs)
				UI_BattleDrawHeadArrows(playerStruct);
			}

			if ((playerStruct->numWumpas >= DRIVER_WUMPA_JUICED_COUNT) && ((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) == 0))
			{
				// draw shining background behind wumpa fruit
				UI_Weapon_DrawBG(hudStructPtr[UI_HUD_SLOT_RACING_WEAPON_BG].x, hudStructPtr[UI_HUD_SLOT_RACING_WEAPON_BG].y,
				                 hudStructPtr[UI_HUD_SLOT_RACING_WEAPON_BG].scale, playerStruct);

				// If your weapon is not "no weapon"
				if (playerStruct->heldItemID != HELD_ITEM_NONE)
				{
					// draw shining background behind weapon
					UI_Weapon_DrawBG(hudStructPtr[UI_HUD_SLOT_BATTLE_WEAPON_BG].x, hudStructPtr[UI_HUD_SLOT_BATTLE_WEAPON_BG].y,
					                 hudStructPtr[UI_HUD_SLOT_BATTLE_WEAPON_BG].scale, playerStruct);
				}
			}

			// go to next player
			// thread = thread->sibling
			playerThread = playerThread->siblingThread;

			hudStructPtr += UI_HUD_SLOT_COUNT;

		} while (playerThread != 0);
	}

	if (sdata->WrongWayDirection_bool != cVar22)
	{
		sdata->framesDrivingSameDirection = 0;
		sdata->WrongWayDirection_bool = cVar22;
	}

	sdata->framesDrivingSameDirection++;

	if (numPlyr == 1)
	{
		playerStruct = gGT->drivers[0];

		const int clockX = 0x14, clockY = 8;
		UI_DrawRaceClock(clockX, clockY, UI_RACE_CLOCK_SHOW_CURRENT_TIME, playerStruct);
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
		if ((gameMode1 & RELIC_RACE) && playerStruct &&
		    !(playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) &&
		    ctr_cfg_active() && !gGT->boolDemoMode &&
		    AP_RelicFreezeLabel(string, sizeof string, gGT->frozenTimeRemaining))
		{
			// Share TIME's label row. The next row holds the clock and crate counter.
			int labelWidth = DecalFont_GetLineWidthStrlen(sdata->lngStrings[0x12], -1, FONT_SMALL);
			DecalFont_DrawLine(string, clockX + labelWidth + 8, clockY, FONT_SMALL, PERIWINKLE);
		}
#endif

		turboThread = 0;
		turboThreadObject = 0;

		if ((gGT->gameMode2 & CHEAT_TURBOCOUNT) != 0)
		{
			// Get number of boosts
			sVar1 = playerStruct->numTurbos;

			// If number of boosts is not zero
			if (sVar1 != 0)
			{
				// Read pointer from address
				turboThread = gGT->threadBuckets[TURBO].thread;

				while (
				    // Pointer != nullptr
				    turboThread != 0 &&

				    // Adds 0x30 to turboThread pointer, gets value (new address) then adds 4.
				    // If   [something]   != pointer that holds boost counter
				    (turboThreadObject = (struct Turbo *)turboThread->object, turboThreadObject->driver != playerStruct))
				{
					turboThread = turboThread->siblingThread;
				}

				// Get number of boosts
				sVar1 = playerStruct->numTurbos;
			}

			// sdata->TurboDisplayPos_Only1P
			// Position of counter
			// 0 = offscreen
			// 1 = just barely on screen
			// ...
			// 10 = clearly on screen

			if (
			    // If number boosts is less than 3
			    (sVar1 < 3) ||

			    // If display counter is fully on screen
			    (9 < sdata->TurboDisplayPos_Only1P))
			{
				// If pointer == nullptr
				if (turboThread == 0)
				{
					goto LAB_80053c98;
				}
			LAB_80053cac:

				// Set sVar1 to current display counter position
				sVar1 = sdata->TurboDisplayPos_Only1P;
				if (
				    // If number boosts is less than 3
				    (playerStruct->numTurbos < 3) &&

				    // If turbo counter is on screen
				    (0 < sdata->TurboDisplayPos_Only1P))
				{
				LAB_80053cd4:

					// Animate counter to move off screen
					sVar1 = sdata->TurboDisplayPos_Only1P - 1;
				}
			}

			// If you have more than 3 boosts, and
			// display counter is not fully on screen
			else
			{
				// Animate counter to move onto screen
				sVar1 = sdata->TurboDisplayPos_Only1P + 1;

				// If pointer == nullptr
				if (turboThread == 0)
				{
				LAB_80053c98:
					// If counter is off screen
					if (sdata->TurboDisplayPos_Only1P < 1)
					{
						// set svar1 to display position
						goto LAB_80053cac;
					}

					// If counter is on screen
					// decrease boost counter,
					goto LAB_80053cd4;
				}
			}

			// Set display position value
			sdata->TurboDisplayPos_Only1P = sVar1;

			// If display counter is on screen (fully or not fully)
			if (sdata->TurboDisplayPos_Only1P != 0)
			{
				// Interpolate the turbo counter slide in from the right
				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(turboCountPos)), 0x2c8, 0x20, 500, 0x20, sdata->TurboDisplayPos_Only1P, 10);

				// The actual counter number will continue to
				// increase past 1000, but the on-screen text
				// will cap at 999

				// If you have less than 1000 boosts
				if (playerStruct->numTurbos < 1000)
				{
					// DAT_8008d54c
					// %d

					// build string for on-screen boost counter
					sprintf((char *)&string[0], &sdata->s_intSpace[0], playerStruct->numTurbos);
				}

				// If you have more than 1000 boosts
				else
				{
					// 8d544
					// "999" <-- ascii string, not 2-u8 value

					// Cap the on-screen counter at 999
					sprintf((char *)&string[0], &sdata->s_999[0]);
				}

				i = DecalFont_GetLineWidth(sdata->lngStrings[LNG_TURBOS], 1);

				// Draw the string
				DecalFont_DrawLine((char *)&string[0], (int)(((u32)turboCountPos.x - i) * 0x10000) >> 0x10, (int)turboCountPos.y, FONT_BIG,
				                   (JUSTIFY_RIGHT | ORANGE_RED));


				sprintf((char *)&string[0], &sdata->s_str[0], sdata->lngStrings[LNG_TURBOS]);

				// Draw the string
				DecalFont_DrawLine((char *)&string[0], (int)(s16)turboCountPos.x, (int)turboCountPos.y, FONT_BIG, (JUSTIFY_RIGHT | ORANGE));

				backBuffer = gGT->backBuffer;
				primMemCurr = backBuffer->primMem.cursor;
				TurboCounterBar = 0;

				if ((uintptr_t)primMemCurr <= (uintptr_t)backBuffer->primMem.guardEnd)
				{
					backBuffer->primMem.cursor = primMemCurr + 9;
					TurboCounterBar = (POLY_G4 *)primMemCurr;
				}

				if (TurboCounterBar == 0)
				{
					return;
				}

				CtrGpu_WriteColorCode(&TurboCounterBar->r0, 0x3800c8ff);
				CtrGpu_WriteColorCode(&TurboCounterBar->r1, 0x3800c8ff);
				CtrGpu_WriteColorCode(&TurboCounterBar->r2, 0x380000ff);
				CtrGpu_WriteColorCode(&TurboCounterBar->r3, 0x380000ff);
				TurboCounterBar->x0 = turboCountPos.x - 0xaa;
				TurboCounterBar->y0 = turboCountPos.y + 9;
				TurboCounterBar->x1 = turboCountPos.x + 0x32;
				TurboCounterBar->y1 = turboCountPos.y + 9;
				TurboCounterBar->x2 = turboCountPos.x - 0x96;
				TurboCounterBar->y2 = turboCountPos.y + 0x12;
				TurboCounterBar->x3 = turboCountPos.x + 0x32;
				TurboCounterBar->y3 = turboCountPos.y + 0x12;

				// pointer to OT memory
				primMemCurr = gGT->pushBuffer_UI.ptrOT;

				addPolyG4(primMemCurr, TurboCounterBar);
			}
		}
	}

	// if numPlyrCurrGame is not 1 (multiplayer)
	else
	{
		// if you have a time limit (battle)
		if ((gameMode1 & TIME_LIMIT) != 0)
		{
			// draw countdown clock
			UI_DrawLimitClock(0xd7, 0x68, 2);
		}
	}

	if (levPtrMap != 0)
	{
		if (((numPlyr == 1)

		     // if want to draw map, not speedometer
		     && (sdata->HudAndDebugFlags & 8) == 0) ||

		    (numPlyr == 3))
		{
			local_30[0] = 0;

			UI_Map_DrawDrivers(levPtrMap, gGT->threadBuckets[PLAYER].thread, local_30);
			UI_Map_DrawDrivers(levPtrMap, gGT->threadBuckets[ROBOT].thread, local_30);

			UI_Map_DrawGhosts(levPtrMap, gGT->threadBuckets[GHOST].thread);

			UI_Map_DrawTracking(levPtrMap, gGT->threadBuckets[TRACKING].thread);

			mapPosX = 500;
			mapPosY = 195;

			if (numPlyr == 3)
			{
				mapPosX -= 60;
				mapPosY += 10;
			}

#if defined(CTR_NATIVE) && defined(CTR_CUSTOM_TRACKS)
			// A4-64: a custom level whose minimap texture failed the load-time
			// check draws its checkpoint outline, or nothing, instead.
			if (UI_Map_CustomMode() != CTR_POLICY_MINIMAP_TEXTURE)
			{
				UI_Map_CustomDraw(levPtrMap, &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT);
			}
			else
#endif
			// Draw the map
			UI_Map_DrawMap(
			    // top half and bottom half
			    gGT->ptrIcons[3], gGT->ptrIcons[4],

			    // X and Y
			    mapPosX, mapPosY,

			    // Pointer to primary memory
			    &gGT->backBuffer->primMem,

			    // pointer to OT memory
			    gGT->pushBuffer_UI.ptrOT,

			    // color, in this case white
			    1);
		}
	}

	bVar3 = false;

	// loop counter
	i = 0;

	// if numPlyrCurrGame is not 0
	if (numPlyr != '\0')
	{
		// for(int i = 0; i < numPlyrCurrGame; i++)
		do
		{
			playerStruct = gGT->drivers[i];
			pb = &gGT->pushBuffer[playerStruct->driverID];

			if ((((playerStruct->actionsFlagSet & ACTION_RACE_FINISHED) != 0) && ((gameMode1 & (ARCADE_MODE | TIME_TRIAL)) == 0)) &&
			    ((
			        // cooldown is finished
			        gGT->timerEndOfRaceVS == 0 ||

			        // cooldown has not progressed far,
			        // so you still need to draw "Finished" and "Loser"
			        (0x96 < gGT->timerEndOfRaceVS))))
			{
				if (
				    // player structure + 0x482 is your rank in the race
				    // 0 = 1st place, 1 = 2nd place, 2 = 3rd place, etc

				    // Basically, out of all human players, if you did not come in last
				    ((int)playerStruct->driverRank < (int)numPlyr - 1) &&

				    // If you're not in Battle Mode
				    // (winner of battle wont use this function)
				    ((gameMode1 & BATTLE_MODE) == 0))
				{
					pbVar6 = sdata->lngStrings[LNG_FINISHED];
				}

				// If you came in last place, or you're in battle
				else
				{
					pbVar6 = sdata->lngStrings[LNG_LOSER];
				}

				DecalFont_DrawLine(pbVar6,
				                   pb->rect.x + (pb->rect.w >> 1),        // midpointX
				                   pb->rect.y + (pb->rect.h >> 1) - 0x1e, // midpointY
				                   FONT_BIG, (JUSTIFY_CENTER | ORANGE));

				if (
				    // If you press Cross or Start
				    ((sdata->gGamepads->gamepad[i].buttonsTapped & 0x1010) != 0) &&

				    // If you're in End-Of-Race menu
				    ((gameMode1 & END_OF_RACE) != 0))
				{
					// make "Finished" and "Loser" disappear, start
					// drawing the on-screen comments
					gGT->timerEndOfRaceVS = 0x96;
				}
			}

			// if item roll is not done
			if (playerStruct->itemRollTimer != 0)
			{
				bVar3 = true;
			}

			// increment the iteration counter
			i++;

			// for(int i = 0; i < numPlyrCurrGame; i++)
		} while (i < (int)numPlyr);
	}
	if ((
	        // If game is not paused
	        ((gameMode1 & PAUSE_ALL) == 0) &&

	        // item roll is done
	        (!bVar3)) &&

	    // If you're drawing Weapon Roulette (randomizing)
	    ((gameMode1 & ROLLING_ITEM) != 0))
	{
		// stop weapon shuffle sound
		OtherFX_Stop2(0x5d);

		// disable the randomizing effect in the HUD
		gGT->gameMode1 &= ~ROLLING_ITEM;
	}

#ifdef CTR_AP
	// AP item feed, in-race surface (issue #192). Self-gates on ctr_cfg_active(),
	// the feed toggle, 1P and not-paused. This pass runs once per frame for ALL
	// viewports (the per-player loop above is inside it) and is mutually exclusive
	// with the hub passes, so the feed still ticks exactly once per frame.
	AP_FeedDrawRace();

	// Community AI identity: each recorded lane's contributor is projected above
	// the bots driving that lane, so a field assembled from several people's
	// recordings shows several names. Self-gates on recorded-lap playback, a
	// non-empty sanitized name, 1P, unpaused and unfinished race, and a bot
	// close enough to read.
	AP_NavRec_DrawBotNames();

#if defined(CTR_NATIVE)
	AP_Boxes_DrawNumbers();
	AP_SanityDrawNumbers();
#endif

	// Box placement author mode (#182): one status line while the mode is on.
	// Self-gates on the "Box Author Mode" option, so this is a call and a
	// compare for everyone else. Drawn after the feed so the authoring
	// diagnostic stays legible on top of it.
	AP_Author_DrawHud();
#else
	// The authoring client without Archipelago: the same passes, minus the feed.
#ifdef CTR_AI_LAP_RECORDER
	AP_NavRec_DrawBotNames();
#endif
#ifdef CTR_BOX_AUTHORING
	AP_Author_DrawHud();
#endif
#endif
}

void UI_RenderFrame_AdvHub(void)
{
	struct UiElement2D *hudStructPtr;
	struct GameTracker *gGT;

	gGT = sdata->gGT;
	hudStructPtr = data.hudStructPtr[gGT->numPlyrCurrGame - 1];

#ifdef CTR_AP
	// The relic / key / trophy counters hide while the character picker owns the
	// screen, through the same question the hub's other HUD site asks
	// (game/232/AH_Map.c). This pass and that one are mutually exclusive per
	// frame, so both have to carry the test or the counters come back on
	// whichever of the two the frame happens to take.
	if (!AP_CharSwap_HubHudHidden())
#endif
	{
		UI_DrawNumRelic(hudStructPtr[UI_HUD_SLOT_RELIC].x + 0x10, hudStructPtr[UI_HUD_SLOT_RELIC].y - 10, gGT->drivers[0]);
		UI_DrawNumKey(hudStructPtr[UI_HUD_SLOT_KEY].x + 0x10, hudStructPtr[UI_HUD_SLOT_KEY].y - 10, gGT->drivers[0]);
		UI_DrawNumTrophy(hudStructPtr[UI_HUD_SLOT_TROPHY].x + 0x10, hudStructPtr[UI_HUD_SLOT_TROPHY].y - 10, gGT->drivers[0]);
#ifdef CTR_AP
		// #249: Wumpa balance and banked total below the counters.
		AP_WumpaDrawHub();
#endif
	}

#ifdef CTR_AP
	// AP hub item-received feed (bottom-left). Self-gates on ctr_cfg_active() +
	// the hub_feed toggle; this pass is the adventure hub. The in-race surface is
	// a separate call (AP_FeedDrawRace, issue #192) and never runs in the same frame.
	AP_FeedDrawHub();
	// Newer-schema warning (issue #8): top-left RED banner, self-gates on
	// ctr_cfg.schema_newer. No-op unless the seed is from a newer apworld.
	AP_DrawSchemaWarning();
	// Seed-verify warning: RED banner when a SOLO seed's goal is provably
	// unreachable from the current state (ap_verify.c). Self-gates.
	AP_DrawVerifyWarning();
#ifdef CTR_CUSTOM_TRACKS
	AP_DrawCustomContentWarning();
#endif
	// Hub character picker (spike, #54/R7). Self-gates; the other half of the
	// pair is in AH_Map.c and the two passes are mutually exclusive per frame.
	AP_CharPicker_Draw();
#endif
}

void UI_RenderFrame_CrystChall(void)
{
	struct GameTracker *gGT = sdata->gGT;
	struct Driver *player;
	struct UiElement2D *hudStructPtr;
	struct Instance *hudCrystal;
	int iVar5;
	SVec2 crystalPos;

	player = gGT->drivers[0];
	hudStructPtr = data.hudStructPtr[0];
	hudCrystal = sdata->ptrHudCrystal;

	// If game is not paused
	if ((gGT->gameMode1 & PAUSE_ALL) == 0)
	{
		// execute Jump meter and landing boost processes
		UI_JumpMeter_Update(player);
	}

	UI_DrawSpeedNeedle(hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].x, hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].y, player);

	UI_JumpMeter_Draw(hudStructPtr[UI_HUD_SLOT_JUMP_METER].x, hudStructPtr[UI_HUD_SLOT_JUMP_METER].y, player);

	UI_DrawSlideMeter(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x, hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y, player);

#ifdef CTR_NATIVE
	if (g_config.driftRing)
	{
		UI_DrawDriftRing(player);
	}
	// Extras "Reserves Meter" in crystal arenas too (the ModSDK demo build
	// hooked this render path as well). CrystChall is always 1P.
	if (g_config.reservesMeter)
	{
		UI_DrawReservesMeter(hudStructPtr[UI_HUD_SLOT_SLIDE_METER].x, hudStructPtr[UI_HUD_SLOT_SLIDE_METER].y + 5, player);
	}
#endif
#ifdef CTR_AP
	// AP item feed, in-race surface (issue #192) -- a crystal challenge is a race
	// context for the feed's purposes. It sits HERE rather than at the end of the
	// function because the tail returns early on pause / item roll / roulette, and
	// the feed must tick on every drawn frame of the challenge, not only on the
	// frames that reach the bottom. Self-gating (1P, unpaused) lives in the hook.
	AP_FeedDrawRace();
#endif

	UI_DrawSpeedBG(hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].x, hudStructPtr[UI_HUD_SLOT_SPEEDOMETER].y, player);

	UI_DrawNumCrystal(hudStructPtr[UI_HUD_SLOT_CRYSTAL].x + 0x10, hudStructPtr[UI_HUD_SLOT_CRYSTAL].y - 0x10, player);

	// Draw weapon and number of wumpa fruit in HUD
	UI_Weapon_DrawSelf(hudStructPtr[UI_HUD_SLOT_WEAPON].x, hudStructPtr[UI_HUD_SLOT_WEAPON].y, hudStructPtr[UI_HUD_SLOT_WEAPON].scale, player);

	DecalFont_DrawLine(sdata->lngStrings[LNG_TIME], 0x14, 8, FONT_SMALL, ORANGE);

	// "TIME" and the actual time are printed at the same
	// X-coordinate, so we know 0x14 is the X, which only
	// leaves the next parameter as the only possible value for
	// the Y-coordinate.

	// draw countdown clock
	UI_DrawLimitClock(0x14, 0x10, 1);


	// If game is paused
	if ((gGT->gameMode1 & PAUSE_ALL) != 0)
	{
		return;
	}

	if ((player->PickupWumpaHUD.numCollected) == 0)
	{
#if defined(CTR_NATIVE)
		// NOTE(aalhendi): Menu-storage can enter crystal HUD flow without
		// a published crystal HUD model.
		if (hudCrystal == NULL)
		{
			goto LAB_800545e8;
		}
#endif

		// make invisible
		hudCrystal->flags |= HIDE_MODEL;
		goto LAB_800545e8;
	}
	crystalPos.x = hudStructPtr[UI_HUD_SLOT_CRYSTAL].x;
	crystalPos.y = hudStructPtr[UI_HUD_SLOT_CRYSTAL].y;

	// make visible
#if defined(CTR_NATIVE)
	if (hudCrystal != NULL)
	{
#endif
		hudCrystal->flags &= ~HIDE_MODEL;
	}

	// if cooldown between grabbing items is over,
	// which also means item has moved to the hud icon
	if ((player->PickupWumpaHUD.cooldown) == 0)
	{
		// add one to your crystal count
		player->numCrystals++;

		// deduct from number of queued items to pick up
		player->PickupWumpaHUD.numCollected--;

		// if you have enough crystals to win the race
		if (gGT->numCrystalsInLEV <= player->numCrystals)
		{
			player->funcPtrs[DRIVER_FUNC_INIT] = VehPhysProc_FreezeEndEvent_Init;

			player->actionsFlagSet |= ACTION_RACE_FINISHED;

			MainGameEnd_Initialize();
		}

		OtherFX_Play(0x42, 1);

		if (player->PickupWumpaHUD.numCollected != 0)
		{
			player->PickupWumpaHUD.cooldown = FPS_DOUBLE(5);
		}
	}

	// if cooldown is not done
	else
	{
		// interpolate position over course of 5 frames
		UI_Lerp2D_HUD(CTR_VECTOR_DATA(&(crystalPos)), (int)player->PickupWumpaHUD.startX, (int)player->PickupWumpaHUD.startY,
		              (int)hudStructPtr[UI_HUD_SLOT_CRYSTAL].x, (int)hudStructPtr[UI_HUD_SLOT_CRYSTAL].y, player->PickupWumpaHUD.cooldown, FPS_DOUBLE(5));

		// reduce cooldown between getting each wumpa (or crystal)
		player->PickupWumpaHUD.cooldown--;
	}

	// ======= This is UI_ConvertX_2 and Y_2, but inlined =======

	// posX
	iVar5 = (crystalPos.x + -0x100) * hudStructPtr[UI_HUD_SLOT_CRYSTAL].z;
	if (iVar5 < 0)
	{
		iVar5 = iVar5 + 0xff;
	}
#if defined(CTR_NATIVE)
	if (hudCrystal != NULL)
#endif
	{
		hudCrystal->matrix.t[0] = iVar5 >> 8;

		// posY
		iVar5 = (crystalPos.y + -0x6c) * hudStructPtr[UI_HUD_SLOT_CRYSTAL].z;
		if (iVar5 < 0)
		{
			iVar5 = iVar5 + 0xff;
		}
		hudCrystal->matrix.t[1] = iVar5 >> 8;

		// posZ
		hudCrystal->matrix.t[2] = hudStructPtr[UI_HUD_SLOT_CRYSTAL].z;
	}

LAB_800545e8:

	// quit if game is paused, or item is
	// rolling, or not drawing roulette
	if ((gGT->gameMode1 & PAUSE_ALL) != 0)
	{
		return;
	}
	if (player->itemRollTimer != 0)
	{
		return;
	}
	if ((gGT->gameMode1 & ROLLING_ITEM) == 0)
	{
		return;
	}

	// if not paused, item stopped rolling, and
	// weapon roulette sound is playing, then
	// stop the sound and remove flag
	OtherFX_Stop2(0x5d);
	gGT->gameMode1 &= ~(ROLLING_ITEM);

	return;
}

void UI_RenderFrame_Wumpa3D_2P3P4P(struct GameTracker *gGT)
{
	RECT viewport2P;
	RECT viewport3P4P;
	RECT *viewport;
	struct PushBuffer *wumpaPushBuffer;

	viewport2P = GAME_WUMPA_HUD_VIEWPORTS[0];
	viewport3P4P = GAME_WUMPA_HUD_VIEWPORTS[1];

	viewport = &viewport2P;
	if (gGT->numPlyrCurrGame >= 3)
	{
		viewport = &viewport3P4P;
	}

	// NOTE(aalhendi): Retail reads the gp slot populated by UI_INSTANCE_InitAll
	// with ptrPushBufferUI, not the adjacent ptrFruitDisp instance slot.
	wumpaPushBuffer = sdata->ptrPushBufferUI;
#ifdef CTR_NATIVE
	// Native draws a separate fruit model at each player's HUD coordinates.
	if (wumpaPushBuffer == NULL) return;
#endif


	if (wumpaPushBuffer != NULL)
	{
		u32 *textureStart = wumpaPushBuffer->ptrOT;
		u32 *textureEnd = wumpaPushBuffer->renderBucketOTRangeEnd;
		b32 shouldCycleTexture = (textureStart != NULL) && (textureEnd != NULL);

#ifdef CTR_NATIVE
		shouldCycleTexture = shouldCycleTexture && CtrGpu_IsCurrentOTRange(gGT->backBuffer, textureStart, textureEnd);
#endif

		PushBuffer_SetDrawEnv_DecalMP(textureEnd, gGT->backBuffer, viewport, viewport->x + (viewport->w >> 1) - 0x100, viewport->y + (viewport->h >> 1) - 0x6c,
		                              0, 0, 0, 0, 1);

		if (shouldCycleTexture)
		{
			CTR_CycleTex_2p3p4pWumpaHUD((u32 *)&gGT->pushBuffer[0].ptrOT[0x3ff], textureStart, (int)(textureEnd - textureStart) + 1);
		}
	}

	if (gGT->numPlyrCurrGame < 2)
	{
		return;
	}

	struct UiElement2D *hud = data.hudStructPtr[gGT->numPlyrCurrGame - 1];

	for (int playerIndex = 0; playerIndex < gGT->numPlyrCurrGame; playerIndex++, hud += UI_HUD_SLOT_COUNT)
	{
		struct Driver *driver = gGT->drivers[playerIndex];

		if ((driver->actionsFlagSet & ACTION_RACE_FINISHED) != 0)
		{
			continue;
		}

		if ((gGT->gameMode1 & END_OF_RACE) != 0)
		{
			continue;
		}

		s16 posX = hud[UI_HUD_SLOT_FRUIT_MODEL].x + wumpaPushBuffer->rect.x - (viewport->w >> 1);
		s16 posY = hud[UI_HUD_SLOT_FRUIT_MODEL].y + wumpaPushBuffer->rect.y - (viewport->h >> 1);

		POLY_FT4 *prim = (POLY_FT4 *)gGT->backBuffer->primMem.cursor;
		u8 u0 = (u8)(viewport->x & 0x3f);
		u8 v0 = (u8)viewport->y;
		u8 u1 = u0 + (u8)viewport->w;
		u8 v1 = v0 + (u8)viewport->h;

		prim->tag = 0x09000000;
		CtrGpu_WriteColorCode(&prim->r0, 0x2c808080);

		CtrGpu_WritePackedXY(&prim->x0, (u16)posX | ((u32)(u16)posY << 16));
		CtrGpu_WritePackedXY(&prim->x1, (u16)(posX + viewport->w) | ((u32)(u16)posY << 16));
		CtrGpu_WritePackedXY(&prim->x2, (u16)posX | ((u32)(u16)(posY + viewport->h) << 16));
		CtrGpu_WritePackedXY(&prim->x3, (u16)(posX + viewport->w) | ((u32)(u16)(posY + viewport->h) << 16));

		CtrGpu_WritePackedUV(&prim->u0, (u16)u0 | ((u16)v0 << 8));
		CtrGpu_WritePackedUV(&prim->u1, (u16)u1 | ((u16)v0 << 8));
		CtrGpu_WritePackedUV(&prim->u2, (u16)u0 | ((u16)v1 << 8));
		CtrGpu_WritePackedUV(&prim->u3, (u16)u1 | ((u16)v1 << 8));

		u16 tpage = (u16)getTPage(TEXPAGE_COLOR_15BIT, TRANS_50, (u32)viewport->x, (u32)viewport->y);
		prim->tpage = tpage;

		if (driver->numWumpas >= DRIVER_WUMPA_JUICED_COUNT)
		{
			u8 shineColor = (u8)sdata->wumpaShineResult;
			prim->r0 = shineColor;
			prim->g0 = shineColor;
			prim->b0 = shineColor;
		}

		gGT->backBuffer->primMem.cursor = prim + 1;
		AddPrim(gGT->pushBuffer_UI.ptrOT, prim);
	}
}
