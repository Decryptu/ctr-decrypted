#include <common.h>
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
#include <platform/native_custom_tracks.h>
#endif

enum RelicRaceEndMenuConstants
{
	RR_RELIC_TIERS = 3,
	RR_SAPPHIRE_RELIC_INDEX = 0,
	RR_RACE_TIME_ONE_SECOND = 0x3c0,
	RR_RACE_TIME_TEN_SECONDS = 0x2580,
	RR_RACE_TIME_ONE_MINUTE = 0xe100,
	RR_RESULT_MAX_FRAMES = CTR_SECONDS_TO_FRAMES(30),
	RR_HIGH_SCORE_REVEAL_FRAME = CTR_SECONDS_TO_FRAMES(17),
	RR_MISSED_CRATE_SKIP_BASE = 21,
	RR_MISSED_CRATE_SKIP_PERFECT_WINDOW = 59,
	RR_MISSED_CRATE_SKIP_RELIC_WINDOW = 229,
	RR_PERFECT_SKIP_FRAME = 140,
	RR_RELIC_SKIP_FRAME = 370,
	RR_FLYOUT_START_FRAME = 491,
	RR_FLYOUT_FRAME_OFFSET = 490,
	RR_LERP_FRAMES = 0x14,
	RR_RELIC_AWARD_START_FRAME = 250,
	RR_RELIC_GROW_START_FRAME = 251,
	RR_PERFECT_START_FRAME = 80,
	RR_PERFECT_FLYOUT_OFFSET = 170,
	RR_COUNTDOWN_START_FRAME = 140,
	RR_COUNTDOWN_TICK_START_FRAME = 160,
	RR_COUNTDOWN_WINDOW_FRAMES = 110,
	RR_COUNTDOWN_STEP_FRAMES = 5,
	RR_HIGH_SCORE_BANNER_START_FRAME = 370,
	RR_HIGH_SCORE_BANNER_HOLD_FRAMES = CTR_SECONDS_TO_FRAMES(4),
	RR_AP_CEREMONY_WRAP_WIDTH = 0x1b0,
	RR_LOGICAL_SCREEN_WIDTH = 0x200,
	RR_TIMEBOX_SCALE = 0x300,
	RR_RELIC_FULL_SCALE = 0xc00,
	RR_RELIC_GROW_STEP = 0x80,
	RR_SCREEN_DEPTH = 0x100,
	RR_SAPPHIRE_RELIC_COLOR = 0x60a5ff0,
	RR_PLATINUM_RELIC_COLOR = INST_COLOR_PLATINUM_RELIC,
	RR_GOLD_RELIC_COLOR = INST_COLOR_GOLD_RELIC,
	RR_RELIC_AWARD_SFX = 0x67,
	RR_PERFECT_SFX = 0x65,
	RR_COUNTDOWN_TICK_SFX = 99,
	RR_CONFIRM_BUTTON_MASK = BTN_CROSS_one | BTN_CIRCLE,
	RR_MENU_READY_FLAG = 1,
	RR_SCORE_MODE_TIME_TRIAL = 0,
	RR_SCORE_MODE_RELIC_RACE = 1,
	RR_HIGH_SCORE_VISIBLE_ROWS = 5,
	RR_HIGH_SCORE_FIRST_VISIBLE_ENTRY = 1,
	RR_HIGH_SCORE_ROW_SPACING = 0x1a,
	RR_HIGH_SCORE_DRIVER_COLOR_OFFSET = 5,
	RR_HIGH_SCORE_FLASH_TIMER_BIT = 2,
	RR_HIGH_SCORE_ICON_SCALE = 0x1000,
};

// NOTE(aalhendi): Retail stores this writable one-character string before the
// overlay code.
global_variable s32 s_rankString223 CTR_PSX_MATCH_SECTION(".rodata") = 0x20;
global_variable const s32 s_timeCrateXString223 = 'x';
global_variable const char s_crateCountFormat223[12] = "%2.02d/%ld";
global_variable const char s_countdownStartFormat223[4] = "-10";
global_variable const char s_countdownFormat223[4] = "-%d";
global_variable Color s_highScoreIconColor223;

#ifndef RR_RELIC
#define RR_RELIC            (sdata->ptrRelic)
#define RR_TIMEBOX1         (sdata->ptrTimebox1)
#define RR_RELIC_TIMES      ((s32(*)[RR_RELIC_TIERS])data.RelicTime)
#define RR_RELIC_TIME_1MIN  (sdata->relicTime_1min)
#define RR_RELIC_TIME_10SEC (sdata->relicTime_10sec)
#define RR_RELIC_TIME_1SEC  (sdata->relicTime_1sec)
#define RR_RELIC_TIME_10MS  (sdata->relicTime_10ms)
#define RR_RELIC_TIME_1MS   (sdata->relicTime_1ms)
#endif

#ifndef RR_DRAW_POLY_GT4
#define RR_DRAW_POLY_GT4(icon, posX, posY, primMem, ot, color0, color1, color2, color3, transparency, scale) \
	RECTMENU_DrawPolyGT4((icon), (s16)(posX), (s32)(posY), (primMem), (ot), (color0), (color1), (color2), (color3), (s8)(transparency), (s16)(scale))
#define RR_DRAW_CLEAR_BOX CTR_Box_DrawClearBox
#endif

#if defined(CTR_NATIVE)
// NOTE(aalhendi): Native uses the shared s16 declaration; retail preserves
// overlay 223's wider caller-side x argument through its private ABI binding.
#define RR_DRAW_LINE_WIDE_X DecalFont_DrawLine
#endif

#ifdef CTR_AP
// AP: gate on merged OWNERSHIP, not raw adventure rewards -- AP_ApplyItems
// high-end-fills received relic bits (real checks) and skips a removed slot's
// bit entirely (issue #171/#28 R1 local-grant), so AP_RelicRewardOwnedByBit
// reads server truth for a real location and the raw bit for a removed one,
// either way without a just-beaten tier being skipped and never
// sending/granting (same AP_ApplyItems-collision class as the trophy fix in
// 222.c).
#define RR_RELIC_OWNED(rewards, bit) (ctr_cfg_active() ? AP_RelicRewardOwnedByBit(bit) : (CHECK_ADV_BIT((rewards), (bit)) != 0))
// AP: relic (time trial) location check. The vanilla presentation still fires
// for both a real AP check and a local grant; AP_NotifyAdvReward itself no-ops
// the network send for a removed slot (issue #171/#28 R1).
#define RR_RELIC_NOTIFY(bit) AP_NotifyAdvReward(bit)
#else
#define RR_RELIC_OWNED(rewards, bit) CHECK_ADV_BIT((rewards), (bit))
#define RR_RELIC_NOTIFY(bit)
#endif

void RR_EndEvent_UnlockAward(void)
{
	s32 timeDeduct;

#ifdef CTR_AP
#ifdef CTR_CUSTOM_TRACKS
	if (AP_TrackFillFailed(sdata->gGT) || AP_RelicRuntimeFailed())
		return;
#endif
	// #49: the Relic Race perfect check reads the same crate counters as the
	// ten-second bonus below, before any tier or Cortex Vortex handling, so it
	// pays whatever relic (or none) the time reaches. It applies the #286
	// forced-loss guard itself (AP_RESULT_PRODUCER_RELIC_PERFECT).
	AP_NotifyRelicPerfect();
	// #286: a forced-loss relic attempt grants no local relic flag, no relic
	// presentation and no AP relic check.
	if (AP_RaceAttempt_ProducerBlocked(AP_RESULT_PRODUCER_RELIC_UNLOCK))
		return;
#endif

	{
		struct GameTracker *gGT;
		struct Driver *driver;
		u32 *rewards;
		s32 rewardBit;
		s32 raceTime;

		gGT = GAME_TRACKER;
		driver = gGT->drivers[0];
		timeDeduct = 0;

		if (driver->numTimeCrates == gGT->timeCratesInLEV)
		{
			timeDeduct = RR_RACE_TIME_TEN_SECONDS;
		}
		raceTime = driver->timeElapsedInRace - timeDeduct;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
		if (AP_RelicRuntimeActive() && raceTime < 0)
			raceTime = 0;
#endif

#ifdef CTR_AP_RELIC_CALIBRATION
	AP_CalibrationEnd(1, raceTime);
#endif
#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
	if (AP_TrackFillOfflineTarget(0) > 0)
	{
		const int tier = AP_TrackFillOfflineTier(driver->timeElapsedInRace - timeDeduct);
		gGT->fillRelicTier = tier;
		if (tier >= 0)
		{
			gGT->podiumRewardID = STATIC_RELIC;
			gGT->gameModeEnd |= NEW_RELIC;
			const int relicTime = AP_TrackFillOfflineTarget(tier);
			sdata->relicTime_1min = relicTime / RR_RACE_TIME_ONE_MINUTE;
			sdata->relicTime_10sec = (relicTime / RR_RACE_TIME_TEN_SECONDS) % 6;
			sdata->relicTime_1sec = (relicTime / RR_RACE_TIME_ONE_SECOND) % 10;
			sdata->relicTime_10ms = (relicTime / (RR_RACE_TIME_ONE_SECOND / 10)) % 10;
			sdata->relicTime_1ms = ((relicTime * 100) / RR_RACE_TIME_ONE_SECOND) % 10;
		}
		return;
	}
#endif

#ifdef CTR_AP
#ifdef CTR_CUSTOM_TRACKS
		// Content-plan Relic Race (#133 PR 3): the pad's own tier codes against
		// the track's own targets (a custom package's, or the retail track's).
		// The checks below would award the engine host's retail relic bits.
		if (AP_StandaloneRaceActive())
		{
			AP_NotifyStandaloneRelic(driver->timeElapsedInRace - timeDeduct);
			return;
		}
#endif
		// Cortex Vortex pad track (schema 15): package-owned targets and direct
		// relic codes. The checks below would compare against Oxide Station's
		// retail times and award Oxide Station's relic bits for LevelID 13.
		if (AP_CortexTrackActive())
		{
			AP_CortexTrackRelicAward(driver->timeElapsedInRace - timeDeduct);
			return;
		}
#endif

		if (driver->timeElapsedInRace - timeDeduct <= RR_RELIC_TIMES[gGT->levelID][RR_SAPPHIRE_RELIC_INDEX])
		{
			rewards = GAME_ADV_PROGRESS.rewards;
			rewardBit = gGT->levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC;
			if (!RR_RELIC_OWNED(rewards, rewardBit))
			{
				UNLOCK_ADV_BIT(rewards, rewardBit);
				RR_RELIC_NOTIFY(rewardBit);
				gGT->podiumRewardID = STATIC_RELIC;
				gGT->gameModeEnd |= NEW_RELIC;

				if (gGT->levelID == TURBO_TRACK)
				{
					GAME_PROGRESS.unlocks[0] |= GAME_UNLOCK_TURBO_TRACK_MASK;
				}
			}
		}
	}

	{
		struct GameTracker *gGT;
		struct Driver *driver;
		u32 *rewards;
		s32 rewardBit;

		gGT = GAME_TRACKER;
		driver = gGT->drivers[0];
		if (driver->timeElapsedInRace - timeDeduct <= RR_RELIC_TIMES[gGT->levelID][1])
		{
			rewards = GAME_ADV_PROGRESS.rewards;
			rewardBit = gGT->levelID + ADV_REWARD_FIRST_GOLD_RELIC;
			if (!RR_RELIC_OWNED(rewards, rewardBit))
			{
				UNLOCK_ADV_BIT(rewards, rewardBit);
				RR_RELIC_NOTIFY(rewardBit);
				gGT->podiumRewardID = STATIC_RELIC;
				gGT->gameModeEnd |= NEW_RELIC;

				RR_RELIC_TIME_1MIN = RR_RELIC_TIMES[gGT->levelID][1] / RR_RACE_TIME_ONE_MINUTE;
				RR_RELIC_TIME_10SEC = (RR_RELIC_TIMES[gGT->levelID][1] / RR_RACE_TIME_TEN_SECONDS) % 6;
				RR_RELIC_TIME_1SEC = (RR_RELIC_TIMES[gGT->levelID][1] / RR_RACE_TIME_ONE_SECOND) % 10;
				RR_RELIC_TIME_10MS = (RR_RELIC_TIMES[gGT->levelID][1] / (RR_RACE_TIME_ONE_SECOND / 10)) % 10;
				RR_RELIC_TIME_1MS = ((RR_RELIC_TIMES[gGT->levelID][1] * 100) / RR_RACE_TIME_ONE_SECOND) % 10;
			}
		}
	}

	{
		struct GameTracker *gGT;
		struct Driver *driver;
		u32 *rewards;
		s32 rewardBit;

		gGT = GAME_TRACKER;
		driver = gGT->drivers[0];
		if (driver->timeElapsedInRace - timeDeduct <= RR_RELIC_TIMES[gGT->levelID][2])
		{
			rewards = GAME_ADV_PROGRESS.rewards;
			rewardBit = gGT->levelID + ADV_REWARD_FIRST_PLATINUM_RELIC;
			if (!RR_RELIC_OWNED(rewards, rewardBit))
			{
				UNLOCK_ADV_BIT(rewards, rewardBit);
				RR_RELIC_NOTIFY(rewardBit);
				gGT->podiumRewardID = STATIC_RELIC;
				gGT->gameModeEnd |= NEW_RELIC;

				RR_RELIC_TIME_1MIN = RR_RELIC_TIMES[gGT->levelID][2] / RR_RACE_TIME_ONE_MINUTE;
				RR_RELIC_TIME_10SEC = (RR_RELIC_TIMES[gGT->levelID][2] / RR_RACE_TIME_TEN_SECONDS) % 6;
				RR_RELIC_TIME_1SEC = (RR_RELIC_TIMES[gGT->levelID][2] / RR_RACE_TIME_ONE_SECOND) % 10;
				RR_RELIC_TIME_10MS = (RR_RELIC_TIMES[gGT->levelID][2] / (RR_RACE_TIME_ONE_SECOND / 10)) % 10;
				RR_RELIC_TIME_1MS = ((RR_RELIC_TIMES[gGT->levelID][2] * 100) / RR_RACE_TIME_ONE_SECOND) % 10;
			}
		}
	}
}

// same in TT and RR, but not the same in Main Menu
void RR_EndEvent_DrawHighScore(s16 startX, s32 startY, s16 scoreMode)
{
	// This is different from High Score in Main Menu because Main Menu
	// does not show the rank icons '1', '2', '3', '4', '5'
	char *timeString;
	s16 timeColor;
	u32 timeColorSource;
	SVec2 pos;
	RECT box;
	s16 startXCopy;
	char flashMask;
	s16 scoreModeCopy;
	s16 startYCopy;
	s16 timeboxXSource;
	struct Driver *driver;
	s32 rowIndex;
	struct HighScoreEntry *scoreEntries;
	u16 iconX;
	s32 iconYBase;
	struct HighScoreEntry *scoreEntry;
	register s32 timeboxYBase CTR_PSX_REGISTER("$22");
	s32 timeboxX;
	u32 rowOffsetY;
	s32 rowOffsetYCopy;
	s32 scoreEntryOffset;
	char *rankString;
	s32 currentY;
	s32 highlightY;
	s16 nameColor;

#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
	// A content-plan custom track keeps no scores, and the table below would
	// be its engine host's saved best times.
	if (CustomTrack_KeepsNoScores(GAME_TRACKER->levelID) || AP_RelicRuntimeActive()
#ifdef CTR_CUSTOM_PACKAGES
	    || AP_TrackFillOfflineTarget(0) > 0
#endif
	)
	{
		return;
	}
#endif

	{
		register s32 iconYBaseSource CTR_PSX_REGISTER("$17");

		iconX = startX - 0x52;
		iconYBaseSource = startY + 0x11;
		timeboxYBase = iconYBaseSource;
		startYCopy = (s16)startY;
		rowOffsetY = 0;
		driver = GAME_TRACKER->drivers[0];
		timeboxXSource = (s16)(startX - 0x1f);
		// NOTE(aalhendi): Removing this otherwise dead retail temporary changes
		// GCC 2.8.1's register allocation.
		startXCopy = startX;
		(void)startXCopy;
		scoreModeCopy = scoreMode;

		// 12 entries per track, 6 for Time Trial and 6 for Relic Race
		scoreEntries = GAME_PROGRESS.highScoreTracks[GAME_TRACKER->levelID].scoreEntry[scoreModeCopy];

		// NOTE(aalhendi): Retail passes identical start and end points.
		UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), startX, startYCopy, startX, startYCopy, GAME_FRAMES_SINCE_RACE_ENDED, FPS_DOUBLE(RR_LERP_FRAMES));

		rowIndex = 0;
		scoreEntryOffset = sizeof(struct HighScoreEntry);
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_BEST_TIMES], pos.x, pos.y, FONT_BIG, JUSTIFY_CENTER | ORANGE);

		iconYBase = (s16)iconYBaseSource;
		timeboxX = timeboxXSource;
	}
	// NOTE(aalhendi): This lifetime boundary preserves retail's spill order.
	rankString = (char *)&s_rankString223;

	// Draw the icon, name, and time for the five best scores in the selected mode.
	for (; rowIndex < RR_HIGH_SCORE_VISIBLE_ROWS; scoreEntryOffset += sizeof(struct HighScoreEntry), rowIndex++, rowOffsetY += RR_HIGH_SCORE_ROW_SPACING)
	{
		scoreEntry = (struct HighScoreEntry *)((u8 *)scoreEntries + scoreEntryOffset);
		rowOffsetYCopy = (u16)rowOffsetY;
		flashMask = RR_HIGH_SCORE_FLASH_TIMER_BIT << 1;

		// If this loop index is a new high score
		if ((s8)GAME_TRACKER->newHighScoreIndex == rowIndex)
		{
			// make name color flash every odd frame
			nameColor = (FPS_HALF(GAME_TRACKER->timer) & RR_HIGH_SCORE_FLASH_TIMER_BIT) ? WHITE : scoreEntry->characterID + RR_HIGH_SCORE_DRIVER_COLOR_OFFSET;

			// flash color of time
			timeColorSource = (FPS_HALF(GAME_TRACKER->timer) << 1) & flashMask;
			timeColor = timeColorSource;
		}
		else
		{
			timeColor = 0;
			nameColor = scoreEntry->characterID + RR_HIGH_SCORE_DRIVER_COLOR_OFFSET;
		}

		// Make a rank on the high score list ('1', '2', '3', '4', '5')
		// by taking the binary value of the rank (0, 1, 2, 3, 4),
		// and adding the ascii value of '1'
		currentY = timeboxYBase + rowOffsetYCopy;
		*rankString = (char)rowIndex + '1';

		// Draw String for Rank ('1', '2', '3', '4', '5')
		DecalFont_DrawLine(rankString, iconX + 0x20, currentY - 1, FONT_SMALL, WHITE);

		// Draw Character Icon
		RR_DRAW_POLY_GT4(GAME_TRACKER->ptrIcons[GAME_CHARACTER_METADATA[(s16)scoreEntry->characterID].iconID], iconX, iconYBase + (s16)rowOffsetYCopy,
		                 &GAME_TRACKER->backBuffer->primMem, GAME_TRACKER->pushBuffer_UI.ptrOT,
		                 // color of each corner
		                 s_highScoreIconColor223, s_highScoreIconColor223, s_highScoreIconColor223, s_highScoreIconColor223, 1, RR_HIGH_SCORE_ICON_SCALE);

		// Draw Name
		RR_DRAW_LINE_WIDE_X(scoreEntry->name, timeboxX, currentY, FONT_CREDITS, nameColor);

		// Draw time
		RR_DRAW_LINE_WIDE_X(RECTMENU_DrawTime(scoreEntry->time), timeboxX, currentY + 0x11, FONT_SMALL, timeColor);

		// If this loop index is a new high score
		if ((s8)GAME_TRACKER->newHighScoreIndex == rowIndex)
		{
			box.x = iconX - 4;
			highlightY = rowOffsetYCopy - 1;
			box.y = timeboxYBase + highlightY;
			box.w = 0xab;
			box.h = 0x1a;

			// Draw a rectangle to highlight your time on the "Best Times" list
			RR_DRAW_CLEAR_BOX(&box, &GAME_MENU_HIGHLIGHT, TRANS_50_DECAL, GAME_TRACKER->pushBuffer_UI.ptrOT, &GAME_TRACKER->backBuffer->primMem);
		}
	}

	if (scoreModeCopy == RR_SCORE_MODE_TIME_TRIAL)
	{
		// Change the way text flickers
		timeColor = JUSTIFY_CENTER | ORANGE;

		// If you got a new best lap
		if (((GAME_TRACKER->gameModeEnd & NEW_BEST_LAP) != 0) && ((FPS_HALF(GAME_TRACKER->timer) & RR_HIGH_SCORE_FLASH_TIMER_BIT) != 0))
		{
			timeColor = JUSTIFY_CENTER | WHITE;
		}

		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_BEST_LAP], startX, timeboxYBase + 0x84, FONT_BIG, JUSTIFY_CENTER | ORANGE);

		// make a string for best lap
		timeString = RECTMENU_DrawTime(scoreEntries[0].time);
		DecalFont_DrawLine(timeString, startX, timeboxYBase + 0x95, FONT_SMALL, timeColor);
	}
	else
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_YOUR_TIME], startX, timeboxYBase + 0x84, FONT_BIG, JUSTIFY_CENTER | ORANGE);

		// make a string for your current track time
		timeString = RECTMENU_DrawTime(driver->timeElapsedInRace);

		// color
		timeColor = JUSTIFY_CENTER | ORANGE;
		DecalFont_DrawLine(timeString, startX, timeboxYBase + 0x95, FONT_SMALL, timeColor);
	}

	box.x = pos.x - 0x60;
	box.y = pos.y - 4;
	box.w = 0xc0;
	box.h = 0xb4;

	// Draw 2D Menu rectangle background
	RECTMENU_DrawInnerRect(&box, 4, GAME_TRACKER->backBuffer->otMem.uiOT);
}

void RR_EndEvent_DrawMenu(void)
{
	RECT box;
	SVec2 pos;
	s32 rewardBit;

	register s16 textColor CTR_PSX_REGISTER("$19");
	char crateCountText[16];
	char countdownText[24];

	struct Driver *driver = GAME_TRACKER->drivers[0];

	// change color
	textColor = (FPS_HALF(GAME_TRACKER->timer) & 1) ? (JUSTIFY_CENTER | ORANGE) : (JUSTIFY_CENTER | WHITE);

	rewardBit = GAME_TRACKER->levelID + ADV_REWARD_FIRST_PLATINUM_RELIC;

	// check if platinum is unlocked, set platinum color
	if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, rewardBit))
	{
		RR_RELIC->colorRGBA = RR_PLATINUM_RELIC_COLOR;
	}

	// check if gold is unlocked, set gold color
	else if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, GAME_TRACKER->levelID + ADV_REWARD_FIRST_GOLD_RELIC))
	{
		RR_RELIC->colorRGBA = RR_GOLD_RELIC_COLOR;
	}

#ifdef CTR_AP
	// AP: the bits above are AP_ApplyItems' received-item view, not the run just
	// finished, so they mis-colour the ceremony relic. Drive the colour from the
	// true just-won tier instead; tier 0 keeps the model's base sapphire colour.
	int fillRelic = 0;
#ifdef CTR_CUSTOM_TRACKS
	// A track-fill race awards its own relic: colour it even off a session.
	fillRelic = AP_TrackFillRaceActive(GAME_TRACKER);
#endif
	if (ctr_cfg_active() || fillRelic)
	{
		int apRelicTier = AP_CeremonyRelicTier();
		if (apRelicTier == 2)
			RR_RELIC->colorRGBA = RR_PLATINUM_RELIC_COLOR;
		else if (apRelicTier == 1)
			RR_RELIC->colorRGBA = RR_GOLD_RELIC_COLOR;
		else if (fillRelic)
			RR_RELIC->colorRGBA = RR_SAPPHIRE_RELIC_COLOR;
	}
#endif

	{
		s32 framesSinceRaceEnded;
		struct Instance *timebox1;

		timebox1 = RR_TIMEBOX1;
		framesSinceRaceEnded = GAME_FRAMES_SINCE_RACE_ENDED;

		if (timebox1 != NULL)
		{
			timebox1->scale.z = RR_TIMEBOX_SCALE;
			timebox1->scale.y = RR_TIMEBOX_SCALE;
			timebox1->scale.x = RR_TIMEBOX_SCALE;
		}

		if (framesSinceRaceEnded < FPS_DOUBLE(RR_RESULT_MAX_FRAMES))
		{
			GAME_FRAMES_SINCE_RACE_ENDED = framesSinceRaceEnded + 1;
		}
	}

#ifdef CTR_AP
	// Skip Podium Ceremonies also skips the results of a relic race that earned
	// a new relic (AP_RelicResultsSkipWanted). No name is entered, so no best
	// time is written: clear the pending entry exactly as the name-entry Cancel
	// does (MainFrame.c), then leave through Exit to Map once. The results stay
	// undrawn until the hub load takes over.
	if (AP_RelicResultsSkipWanted())
	{
		if (sdata->Loading.stage == LOAD_IDLE)
		{
			GAME_TRACKER->newHighScoreIndex = -1;
			GAME_TRACKER->gameModeEnd &= ~(NEW_BEST_LAP | NEW_HIGH_SCORE);
			GAME_FRAMES_SINCE_RACE_ENDED = 0;
			sdata->numIconsEOR = 1;
			UI_RaceEnd_ExitToMap();
		}
		return;
	}
#endif

	if (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_HIGH_SCORE_REVEAL_FRAME))
	{
		GAME_TRACKER->gameModeEnd |= DRAW_HIGH_SCORES;
	}

	// if race ended 59-80 frames ago and not all crates were collected
	if (((u32)(GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_MISSED_CRATE_SKIP_BASE)) < FPS_DOUBLE(RR_MISSED_CRATE_SKIP_PERFECT_WINDOW)) &&
	    (GAME_TRACKER->drivers[0]->numTimeCrates != GAME_TRACKER->timeCratesInLEV))
	{
		// advance timer to 140 frames, since we can skip the amount of time
		// that would have been taken to draw "PERFECT" text
		GAME_FRAMES_SINCE_RACE_ENDED = FPS_DOUBLE(RR_PERFECT_SKIP_FRAME);
	}

	// if race ended 229-250 frames ago, no relic was won, and not all crates were collected
	if (((u32)(GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_MISSED_CRATE_SKIP_BASE)) < FPS_DOUBLE(RR_MISSED_CRATE_SKIP_RELIC_WINDOW)) &&
	    ((GAME_TRACKER->gameModeEnd & NEW_RELIC) == 0) && (GAME_TRACKER->drivers[0]->numTimeCrates != GAME_TRACKER->timeCratesInLEV))
	{
		// advance timer to 370 frames, since we can skip the amount of time
		// that would have been taken to draw the animation
		// to deduct 10 seconds from the relic timer
		GAME_FRAMES_SINCE_RACE_ENDED = FPS_DOUBLE(RR_RELIC_SKIP_FRAME);
	}


	// Draw Race Clock,
	// Reset local frame counter
	{
		s32 elapsedFrames;

		elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;
		if (elapsedFrames >= FPS_DOUBLE(RR_FLYOUT_START_FRAME))
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x32, 0x100, -0x32, elapsedFrames - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
		}
		else
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), -0x96, 0x32, 0x100, 0x32, elapsedFrames, FPS_DOUBLE(RR_LERP_FRAMES));
		}

		UI_DrawRaceClock(pos.x, pos.y - 8, UI_RACE_CLOCK_SHOW_RESULTS, driver);
	}


	// Draw Relic,
	// Reset local frame counter
	{
		if ((GAME_TRACKER->gameModeEnd & NEW_RELIC) != 0)
		{
			if (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_FLYOUT_START_FRAME))
			{
				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), (s16)UI_ConvertX_2(0x100, RR_SCREEN_DEPTH), (s16)UI_ConvertY_2(0xa2, RR_SCREEN_DEPTH),
				                 (s16)UI_ConvertX_2(-0x64, RR_SCREEN_DEPTH), (s16)UI_ConvertY_2(0xa2, RR_SCREEN_DEPTH),
				                 GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
			}
			else
			{
				if (GAME_FRAMES_SINCE_RACE_ENDED < FPS_DOUBLE(RR_RELIC_GROW_START_FRAME))
				{
					goto draw_relic_done;
				}

				// on exactly the 251st frame after race ends
				if (GAME_FRAMES_SINCE_RACE_ENDED == FPS_DOUBLE(RR_RELIC_GROW_START_FRAME))
				{
					// play sound of unlocking relic
					OtherFX_Play(RR_RELIC_AWARD_SFX, 1);
				}

				if (RR_RELIC->scale.x < RR_RELIC_FULL_SCALE)
				{
					RR_RELIC->scale.x += FPS_HALF(RR_RELIC_GROW_STEP);
					RR_RELIC->scale.y += FPS_HALF(RR_RELIC_GROW_STEP);
					RR_RELIC->scale.z += FPS_HALF(RR_RELIC_GROW_STEP);
				}

				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), (s16)UI_ConvertX_2(0x100, RR_SCREEN_DEPTH), (s16)UI_ConvertY_2(0xa2, RR_SCREEN_DEPTH),
				                 (s16)UI_ConvertX_2(0x100, RR_SCREEN_DEPTH), (s16)UI_ConvertY_2(0xa2, RR_SCREEN_DEPTH),
				                 GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_RELIC_AWARD_START_FRAME), FPS_DOUBLE(RR_LERP_FRAMES));
			}
		}
	}

draw_relic_done:
{
	s32 elapsedFrames;
	b16 beforeFlyout;

	RR_RELIC->matrix.t[0] = pos.x;
	elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;
	beforeFlyout = elapsedFrames < FPS_DOUBLE(RR_FLYOUT_START_FRAME);
	RR_RELIC->matrix.t[1] = pos.y;

	if (!beforeFlyout)
	{
		UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x20, 0x100, -0x44, elapsedFrames - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
	}
	else
	{
		UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x28a, 0x20, 0x100, 0x20, elapsedFrames, FPS_DOUBLE(RR_LERP_FRAMES));
	}
}

	// Draw Time Crates
	// Reset local frame counter
	{
		s32 elapsedFrames;

		elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;

		if (elapsedFrames >= FPS_DOUBLE(RR_FLYOUT_START_FRAME))
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 200, 0x79, 0x264, 0x79, elapsedFrames - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
		}
		else
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 200, 0x79, 200, 0x79, elapsedFrames, FPS_DOUBLE(RR_LERP_FRAMES));
		}

		if (RR_TIMEBOX1 != NULL)
		{
			RR_TIMEBOX1->matrix.t[0] = UI_ConvertX_2(pos.x, RR_SCREEN_DEPTH);
			RR_TIMEBOX1->matrix.t[1] = UI_ConvertY_2(pos.y, RR_SCREEN_DEPTH);
		}

		DecalFont_DrawLine((char *)&s_timeCrateXString223, pos.x + 0x14, pos.y - 10, 2, 0);
		sprintf(crateCountText, s_crateCountFormat223, driver->numTimeCrates, CTR_PRINTF_PSX_LONG(GAME_TRACKER->timeCratesInLEV));
		DecalFont_DrawLine(crateCountText, pos.x + 0x21, pos.y - 0xe, 1, 0);
	}


	// if collected all time boxes in level
	if (GAME_TRACKER->drivers[0]->numTimeCrates == GAME_TRACKER->timeCratesInLEV)
	{
		sprintf(countdownText, s_countdownStartFormat223);

		{
			s32 elapsedFrames;

			elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;

			if (elapsedFrames >= FPS_DOUBLE(RR_PERFECT_FLYOUT_OFFSET) + FPS_DOUBLE(RR_PERFECT_START_FRAME))
			{
				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x8a, 0x296, 0x8a, elapsedFrames - (FPS_DOUBLE(RR_PERFECT_FLYOUT_OFFSET) + FPS_DOUBLE(RR_PERFECT_START_FRAME)),
				                 FPS_DOUBLE(RR_LERP_FRAMES));
				goto draw_perfect;
			}

			if (elapsedFrames >= FPS_DOUBLE(RR_PERFECT_START_FRAME))
			{
				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), -0x96, 0x8a, 0x100, 0x8a, elapsedFrames - FPS_DOUBLE(RR_PERFECT_START_FRAME), FPS_DOUBLE(RR_LERP_FRAMES));

				if (GAME_FRAMES_SINCE_RACE_ENDED == FPS_DOUBLE(RR_PERFECT_START_FRAME))
				{
					OtherFX_Play(RR_PERFECT_SFX, 1);
				}

			draw_perfect:
				DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_PERFECT], pos.x, pos.y, FONT_BIG, textColor);
			}
		}

		{
			s32 elapsedFrames;

			elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;

			if (elapsedFrames >= FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET))
			{
				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x199, 0x32, 0x199, -0x32, elapsedFrames - FPS_DOUBLE(RR_COUNTDOWN_START_FRAME), FPS_DOUBLE(RR_LERP_FRAMES));
			}
			else
			{
				s32 countdownDelta;
				s16 minusSeconds;

				if ((u32)(elapsedFrames - FPS_DOUBLE(RR_COUNTDOWN_START_FRAME)) >= FPS_DOUBLE(RR_COUNTDOWN_WINDOW_FRAMES))
				{
					goto skip_countdown;
				}

				if (elapsedFrames >= FPS_DOUBLE(RR_COUNTDOWN_TICK_START_FRAME))
				{
					countdownDelta = FPS_DOUBLE(RR_COUNTDOWN_TICK_START_FRAME) - elapsedFrames;
					minusSeconds = 10 + countdownDelta / FPS_DOUBLE(RR_COUNTDOWN_STEP_FRAMES);

					if (minusSeconds < 0)
					{
						minusSeconds = 0;
					}
					else if ((minusSeconds != 10) && (countdownDelta == (countdownDelta / FPS_DOUBLE(RR_COUNTDOWN_STEP_FRAMES)) * FPS_DOUBLE(RR_COUNTDOWN_STEP_FRAMES)))
					{
						GAME_TRACKER->drivers[0]->timeElapsedInRace -= RR_RACE_TIME_ONE_SECOND;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
						if (AP_RelicRuntimeActive() && GAME_TRACKER->drivers[0]->timeElapsedInRace < 0)
							GAME_TRACKER->drivers[0]->timeElapsedInRace = 0;
#endif
						OtherFX_Play(RR_COUNTDOWN_TICK_SFX, 1);
					}

					sprintf(countdownText, s_countdownFormat223, minusSeconds);
				}

				UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x296, 0x2a, 0x199, 0x2a, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_COUNTDOWN_START_FRAME), FPS_DOUBLE(RR_LERP_FRAMES));
			}

			DecalFont_DrawLine(countdownText, pos.x, pos.y, FONT_BIG, textColor);
		}
	}

skip_countdown:

	// Draw RELIC AWARDED
	{
		s32 relicAwardedEndX = 0x296;
#ifdef CTR_AP
		if (ctr_cfg_active())
			relicAwardedEndX = AP_CeremonyOffscreenX(RR_LOGICAL_SCREEN_WIDTH, RR_AP_CEREMONY_WRAP_WIDTH);
#endif
	if (((GAME_TRACKER->gameModeEnd & (NEW_RELIC | NEW_HIGH_SCORE)) == NEW_RELIC) && (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET)))
	{
		UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x50, relicAwardedEndX, 0x50, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
		goto draw_relic_awarded;
	}
	else
	{
		if (((GAME_TRACKER->gameModeEnd & (NEW_RELIC | NEW_HIGH_SCORE)) == (NEW_RELIC | NEW_HIGH_SCORE)) &&
		    (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_HIGH_SCORE_BANNER_START_FRAME)))
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x50, relicAwardedEndX, 0x50, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_HIGH_SCORE_BANNER_START_FRAME),
			                 FPS_DOUBLE(RR_LERP_FRAMES));
			goto draw_relic_awarded;
		}

		if (((GAME_TRACKER->gameModeEnd & NEW_RELIC) != 0) && (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_RELIC_AWARD_START_FRAME)))
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), -0x96, 0x50, 0x100, 0x50, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_RELIC_AWARD_START_FRAME), FPS_DOUBLE(RR_LERP_FRAMES));
			goto draw_relic_awarded;
		}
	}

	}
	goto skip_relic_awarded;

draw_relic_awarded:
#ifdef CTR_AP
	// AP: replace the fixed "RELIC AWARDED" banner with what this run actually
	// sent (the beaten relic tiers, cycled). primaryBit -1 = ledger only; the
	// tiers were recorded at the finish by RR_EndEvent_UnlockAward. Falls back
	// to the vanilla banner when AP is inactive or nothing is scouted.
	if (!AP_CeremonyDrawTimed(
	        pos.x, pos.y, -1, 1,
	        // 30 FPS frames: the cycle windows below are retail constants
	        FPS_HALF(GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_RELIC_AWARD_START_FRAME)),
	        ((GAME_TRACKER->gameModeEnd & NEW_HIGH_SCORE) != 0)
	            ? RR_HIGH_SCORE_BANNER_START_FRAME - RR_RELIC_AWARD_START_FRAME
	            : RR_FLYOUT_FRAME_OFFSET - RR_RELIC_AWARD_START_FRAME))
#endif
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_RELIC_AWARDED], pos.x, pos.y, FONT_BIG, textColor);

skip_relic_awarded:

	// Draw NEW HIGH SCORE
	if ((GAME_TRACKER->gameModeEnd & NEW_HIGH_SCORE) != 0)
	{
		if (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET))
		{
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), 0x100, 0x50, 0x296, 0x50, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
		}
		else
		{
			if (GAME_FRAMES_SINCE_RACE_ENDED < FPS_DOUBLE(RR_HIGH_SCORE_BANNER_START_FRAME))
			{
				goto skip_new_high_score;
			}

			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), -0x96, 0x50, 0x100, 0x50, GAME_FRAMES_SINCE_RACE_ENDED - FPS_DOUBLE(RR_HIGH_SCORE_BANNER_START_FRAME),
			                 FPS_DOUBLE(RR_LERP_FRAMES));
			goto draw_new_high_score;
		}

	draw_new_high_score:
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_NEW_HIGH_SCORE], pos.x, pos.y, FONT_BIG, textColor);
		// NOTE(aalhendi): Preserve retail's text-color register lifetime across
		// the control-flow join below.
		CTR_PSX_KEEP_VALUE(textColor);
	}

skip_new_high_score:

	// copy to local frame counter
	{
		s32 elapsedFrames;

		elapsedFrames = GAME_FRAMES_SINCE_RACE_ENDED;

		pos.x = 0;
		pos.y = 0xc;

		// if race ended more than 490 frames ago
		if (elapsedFrames >= FPS_DOUBLE(RR_FLYOUT_START_FRAME))
		{
			// Interpolate, vertical fly-out
			UI_Lerp2D_Linear(CTR_VECTOR_DATA(&(pos)), -0xa, 0xc, -0xa, -0x58, elapsedFrames - FPS_DOUBLE(RR_FLYOUT_FRAME_OFFSET), FPS_DOUBLE(RR_LERP_FRAMES));
		}
	}

	// This is actually a RECT on the stack
	box.x = -0xa;
	box.y = pos.y;
	box.w = 0x214;
	box.h = 0x3b;

	// Draw 2D Menu rectangle background
	RECTMENU_DrawInnerRect(&box, 0, GAME_TRACKER->backBuffer->otMem.uiOT);


	if ( // If you have not pressed X to continue
	    ((GAME_MENU_READY & RR_MENU_READY_FLAG) == 0) &&

	    (GAME_FRAMES_SINCE_RACE_ENDED >= FPS_DOUBLE(RR_HIGH_SCORE_REVEAL_FRAME)) &&

	    ((GAME_TRACKER->gameModeEnd & NEW_HIGH_SCORE) == 0))
	{
		RR_EndEvent_DrawHighScore(0x100, 10, RR_SCORE_MODE_RELIC_RACE);

		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_PRESS_TO_CONTINUE], 0x100, 0xbe, FONT_BIG, JUSTIFY_CENTER | ORANGE);

		if ((GAME_ANY_PLAYER_TAP & RR_CONFIRM_BUTTON_MASK) != 0)
		{
			RECTMENU_ClearInput();
			RECTMENU_Show(&data.menuRetryExit);

			// record that you have pressed X to continue
			GAME_MENU_READY |= RR_MENU_READY_FLAG;
		}
	}
}
// NOTE(aalhendi): Retail places this initialized color after the overlay code.
global_variable Color s_highScoreIconColor223 = COLOR_CODE_PACKED_INIT(0x808080);
