#include <common.h>
#include "AH_UI.h"
#include <text_box.h>
#ifdef CTR_AP
#include "../../ap/ap_goal_line.h"
#endif

enum AHPauseIconGroupID
{
	AH_PAUSE_ICON_GROUP_HUD = 4,
	AH_PAUSE_ICON_GROUP_MISC = 5,
};

enum AHPauseHudIconID
{
	AH_PAUSE_HUD_ICON_BOSS_STAR = 0x37,
	AH_PAUSE_HUD_ICON_PAGE_ARROW = 0x38,
};

enum AHPauseLayout
{
	AH_PAUSE_UI_COORD_SCALE = 0x100,

	AH_PAUSE_TITLE_CENTER_X = 0x100,
	AH_PAUSE_TITLE_Y = 0xf,
	AH_PAUSE_TITLE_FRAME_PAD_W = 0x14,
	AH_PAUSE_TITLE_FRAME_MIN_TEXT_W = 0x20b,
	AH_PAUSE_TITLE_FRAME_W = 0x21e,

	AH_PAUSE_ARROW_Y = 0x16,
	AH_PAUSE_ARROW_LEFT_X_OFFSET = 0xec,
	AH_PAUSE_ARROW_RIGHT_X_OFFSET = 0x112,
	AH_PAUSE_ARROW_SCALE = 0x1000,
	AH_PAUSE_ARROW_LEFT_ROT_Y = 0x800,

	AH_PAUSE_HUB_TEXT_X = 0x50,
	AH_PAUSE_HUB_ICON_X = 0x15e,
	AH_PAUSE_HUB_FIRST_TEXT_X = 0x6e,
	AH_PAUSE_HUB_FIRST_ICON_X = 0x16d,
	AH_PAUSE_HUB_FIRST_ROW_BASE = 4,
	AH_PAUSE_LEVEL_SCAN_COUNT = 0x41,
	AH_PAUSE_FIRST_CRYSTAL_LEVEL = AH_PAUSE_RELIC_TRACK_COUNT,
	AH_PAUSE_HUB_REWARD_ICON_COUNT = 3,
	AH_PAUSE_ROW_STEP_Y = 0x10,
	AH_PAUSE_ROW_TEXT_Y = 0x26,
	AH_PAUSE_ROW_ICON_Y = 0x2f,
	AH_PAUSE_ROW_ICON_STEP_X = 0x1e,

	AH_PAUSE_BOSS_STAR_X_OFFSET = 0x18,
	AH_PAUSE_BOSS_STAR_Y_OFFSET = 0x2a,

	AH_PAUSE_GEM_PAGE_CENTER_INDEX = 2,
	AH_PAUSE_GEM_PAGE_ICON_SPACING_X = 60,
	AH_PAUSE_GEM_PAGE_Y_BASE = 0x6a,
	AH_PAUSE_GEM_PAGE_Y_ALT_SHIFT = 4,

	AH_PAUSE_TOKEN_TOTAL_CENTER_INDEX = 2,
	AH_PAUSE_TOKEN_TOTAL_X_BASE = 0xf0,
	AH_PAUSE_TOKEN_TOTAL_SPACING_X = 60,
	AH_PAUSE_TOKEN_TOTAL_ROW_Y_STEP = 0x28,
	AH_PAUSE_TOKEN_TOTAL_ICON_Y = 0x41,
	AH_PAUSE_TOKEN_TOTAL_NUMBER_X = 0x36,
	AH_PAUSE_TOKEN_TOTAL_NUMBER_Y = 0x3a,
	AH_PAUSE_TOKEN_TOTAL_X_GLYPH_X = 0x24,
	AH_PAUSE_TOKEN_TOTAL_X_GLYPH_Y = 0x3e,

	AH_PAUSE_RELIC_TOTAL_CENTER_INDEX = 1,
	AH_PAUSE_RELIC_TOTAL_X_BASE = 0xf6,
	AH_PAUSE_RELIC_TOTAL_SPACING_X = 90,
	AH_PAUSE_RELIC_TOTAL_Y = 0x49,
	AH_PAUSE_RELIC_TOTAL_NUMBER_X = 0x19,
	AH_PAUSE_RELIC_TOTAL_X_GLYPH_X = 10,
	AH_PAUSE_RELIC_TOTAL_X_GLYPH_Y = 0x4e,

	AH_PAUSE_TOTAL_TEXT_Y = 0x6e,

	AH_PAUSE_OUTER_RECT_CENTER_X = 0x10a,
	AH_PAUSE_OUTER_RECT_Y = 0x20,
	AH_PAUSE_OUTER_RECT_H = 2,
	AH_PAUSE_INNER_RECT_CENTER_X = 0x100,
	AH_PAUSE_INNER_RECT_Y = 10,
	AH_PAUSE_INNER_RECT_H = 0x82,
	AH_PAUSE_INNER_RECT_COLOR = WHITE,
	AH_PAUSE_INNER_RECT_OT_OFFSET = 3,

	AH_PAUSE_LOCKED_ALPHA = 0x1000,
	AH_PAUSE_TOKEN_TOTAL_SCALE = 0x1000,
	AH_PAUSE_NON_HUB_SCALE_SHIFT = 2,

	AH_PAUSE_MODEL_ROT_X_WEIGHT = 0x10,
	AH_PAUSE_MODEL_ROT_Y_WEIGHT = 0x20,
	AH_PAUSE_MODEL_ROT_FRAME_WEIGHT = 0x40,
	AH_PAUSE_MODEL_ROT_MASK = 0xfff,

	AH_PAUSE_INSTANCE_DEPTH = 0x100,
	AH_PAUSE_PAGE_FLIP_FRAMES = 8,
	AH_PAUSE_PAGE_FLIP_SECOND_HALF = 5,
	AH_PAUSE_PAGE_FLIP_X_STEP = 0x80,
};

enum AHPauseColorSlot
{
	AH_PAUSE_ARROW_COLOR_PRIMARY = ORANGE,
	AH_PAUSE_ARROW_COLOR_SECONDARY = RED,
	AH_PAUSE_BOSS_STAR_LOCKED_COLOR = BLACK,
	AH_PAUSE_BOSS_STAR_UNLOCKED_COLOR = PERIWINKLE,
};

enum AHPauseInstanceFlags
{
	AH_PAUSE_INSTANCE_DYNAMIC_FLAGS = HIDE_MODEL | DRAW_TRANSPARENT | USE_SPECULAR_LIGHT | DRAW_BILLBOARD,
};

enum AHPauseMemberFlags
{
	AH_PAUSE_MEMBER_UNLOCKED = 1,
};

void AH_Pause_Destroy(void)
{
	s16 i;
	struct Thread *t;
	uintptr_t memberAddress;

	// global -> register
	struct PauseObject *ptrPauseObject = AH_PAUSE_OBJECT;

	// check register
	if (ptrPauseObject == 0)
	{
		return;
	}

	// NOTE(aalhendi): Both targets use 32-bit addresses. An integer cursor
	// preserves retail's reverse walk without forming a pointer before the array.
	memberAddress = (uintptr_t)&ptrPauseObject->members[AH_PAUSE_MEMBER_COUNT - 1];
	i = 0;
	do
	{
		INSTANCE_Death(((struct AHPauseMember *)memberAddress)->inst);
		memberAddress -= sizeof(struct AHPauseMember);
		i++;
	} while (i < AH_PAUSE_MEMBER_COUNT);

	// kill thread
	t = AH_PAUSE_OBJECT->t;
	AH_PAUSE_OBJECT = 0;
	t->flags |= THREAD_FLAG_DEAD;
}

#ifdef CTR_AP
// #56: a member may be NULL after a failed pool birth. Its placement writes go
// to a scratch vector so the page layout code needs no per-site guard.
static Vec3 *AH_Pause_MemberTranslation(struct Instance *inst)
{
	static Vec3 s_noInstanceTranslation;

	return (inst != NULL) ? (Vec3 *)inst->matrix.t : &s_noInstanceTranslation;
}
#define AH_PAUSE_MEMBER_TRANSLATION(inst) AH_Pause_MemberTranslation(inst)
#else
#define AH_PAUSE_MEMBER_TRANSLATION(inst) ((Vec3 *)(inst)->matrix.t)
#endif

void AH_Pause_Draw(s32 pageID, s32 inputPosX)
{
	// NOTE(aalhendi): Keep the title/arrow working coordinate separate from the
	// saved short used by the sliding page and its reward instances.
	register s32 posX CTR_PSX_REGISTER("$18") = inputPosX;
	s16 i;
	struct AHPauseMember *member;
	s16 savedPosX = posX;
	struct AHPausePage *page = &AH_PAUSE_PAGES[(s16)pageID];
	s16 lngIndex = page->titleLng;
#ifdef CTR_AP
	int goalCount = 0;
#endif

	s32 titleX = posX + AH_PAUSE_TITLE_CENTER_X;
	if (page->titleLng < 0)
		lngIndex = AH_LEVEL_METADATA[page->hubID].name_LNG;
	DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[lngIndex], titleX, AH_PAUSE_TITLE_Y, FONT_BIG, JUSTIFY_CENTER | ORANGE);
	{
		s32 colorIndex = AH_PAUSE_ARROW_COLOR_PRIMARY;
		s16 titleWidth;
		s32 titleHalfWidth;
		if ((FPS_HALF(AH_FRAME_COUNTER) & 4) == 0)
			colorIndex = AH_PAUSE_ARROW_COLOR_SECONDARY;
		titleWidth = DecalFont_GetLineWidth(GAME_LANGUAGE_STRINGS[lngIndex], FONT_BIG);
		titleHalfWidth = titleWidth / 2;
		posX = (s16)posX;
		AH_DECALHUD_ARROW_2D(ICONGROUP_GETICON(GAME_TRACKER->iconGroup[AH_PAUSE_ICON_GROUP_HUD], AH_PAUSE_HUD_ICON_PAGE_ARROW),
		                     posX - titleHalfWidth + AH_PAUSE_ARROW_LEFT_X_OFFSET, AH_PAUSE_ARROW_Y, &GAME_TRACKER->backBuffer->primMem,
		                     GAME_TRACKER->pushBuffer_UI.ptrOT, ((Color *)AH_COLOR_POINTERS[colorIndex])[0], ((Color *)AH_COLOR_POINTERS[colorIndex])[1],
		                     ((Color *)AH_COLOR_POINTERS[colorIndex])[2], ((Color *)AH_COLOR_POINTERS[colorIndex])[3], 0, AH_PAUSE_ARROW_SCALE,
		                     AH_PAUSE_ARROW_LEFT_ROT_Y);
		AH_DECALHUD_ARROW_2D(ICONGROUP_GETICON(GAME_TRACKER->iconGroup[AH_PAUSE_ICON_GROUP_HUD], AH_PAUSE_HUD_ICON_PAGE_ARROW),
		                     titleHalfWidth + posX + AH_PAUSE_ARROW_RIGHT_X_OFFSET, AH_PAUSE_ARROW_Y, &GAME_TRACKER->backBuffer->primMem,
		                     GAME_TRACKER->pushBuffer_UI.ptrOT, ((Color *)AH_COLOR_POINTERS[colorIndex])[0], ((Color *)AH_COLOR_POINTERS[colorIndex])[1],
		                     ((Color *)AH_COLOR_POINTERS[colorIndex])[2], ((Color *)AH_COLOR_POINTERS[colorIndex])[3], 0, AH_PAUSE_ARROW_SCALE, 0);
	}
	member = AH_PAUSE_OBJECT->members;
	for (i = 0; i < AH_PAUSE_MEMBER_COUNT; i++, member++)
	{
		member->iconIndex = AH_PAUSE_ICON_NONE;
		member->unlockFlags &= ~AH_PAUSE_MEMBER_UNLOCKED;
	}
	member = AH_PAUSE_OBJECT->members;
	switch (page->type)
	{
	case AH_PAUSE_PAGE_HUB:
	{
		s16 hubID;
		s16 crystalID;
		s16 iconX;
		s16 textX;
		s16 rowY = 0;
		s16 trackID;
		crystalID = -1;
		hubID = page->hubID - GEM_STONE_VALLEY;
		iconX = AH_PAUSE_HUB_ICON_X;
		textX = AH_PAUSE_HUB_TEXT_X;
		if (hubID == 0)
		{
			iconX = AH_PAUSE_HUB_FIRST_ICON_X;
			rowY = AH_PAUSE_HUB_FIRST_ROW_BASE;
			textX = AH_PAUSE_HUB_FIRST_TEXT_X;
		}
		for (trackID = 0; trackID < AH_PAUSE_LEVEL_SCAN_COUNT; trackID++)
		{
			// A custom track on this pad shows its own name.
			const char *rowName = UI_TrackName(trackID);
			s32 plan = 0, planTrophy = 0, planRelic = 0, planToken = 0;
			if (AH_LEVEL_METADATA[trackID].hubID != hubID)
				continue;
			if (trackID >= AH_PAUSE_FIRST_CRYSTAL_LEVEL)
			{
				crystalID = trackID;
				continue;
			}
#ifdef CTR_AP
			// A content-plan room names the pad by what it leads to and shows
			// that pad's own checks (a custom track on Dingo Canyon's pad).
			plan = AP_PausePadRow(trackID, &rowName, &planTrophy, &planRelic, &planToken);
#endif
#define AH_PAUSE_ROW_HAS(bit, planValue) (plan ? (planValue) != 0 : CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, (bit)) != 0)
			// Set the row's rewards before positioning them through the UI helpers.
			if (hubID != 0)
			{
				member->iconIndex = AH_PAUSE_ICON_TROPHY;
				if (AH_PAUSE_ROW_HAS(trackID + ADV_REWARD_FIRST_TROPHY, planTrophy))
					member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
				member++;
			}
			if (AH_PAUSE_ROW_HAS(trackID + ADV_REWARD_FIRST_PLATINUM_RELIC, planRelic == 3))
			{
				member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
				member->iconIndex = AH_PAUSE_ICON_PLATINUM_RELIC;
			}
			else if (AH_PAUSE_ROW_HAS(trackID + ADV_REWARD_FIRST_GOLD_RELIC, planRelic == 2))
			{
				member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
				member->iconIndex = AH_PAUSE_ICON_GOLD_RELIC;
			}
			else
			{
				member->iconIndex = AH_PAUSE_ICON_SAPPHIRE_RELIC;
				if (AH_PAUSE_ROW_HAS(trackID + ADV_REWARD_FIRST_SAPPHIRE_RELIC, planRelic == 1))
					member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
			}
			member++;
			if (hubID != 0)
			{
				member->iconIndex = AH_PAUSE_ICON_FIRST_TOKEN + AH_LEVEL_METADATA[trackID].ctrTokenGroupID;
				if (AH_PAUSE_ROW_HAS(trackID + ADV_REWARD_FIRST_CTR_TOKEN, planToken))
					member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
				member++;
				for (i = 0; i < AH_PAUSE_HUB_REWARD_ICON_COUNT; i++)
				{
					Vec3 *translation = AH_PAUSE_MEMBER_TRANSLATION(member[i - AH_PAUSE_HUB_REWARD_ICON_COUNT].inst);
					translation->x = SelectProfile_UI_ConvertX(savedPosX + iconX + i * AH_PAUSE_ROW_ICON_STEP_X, AH_PAUSE_UI_COORD_SCALE);
					translation->y = SelectProfile_UI_ConvertY(rowY + AH_PAUSE_ROW_ICON_Y, AH_PAUSE_UI_COORD_SCALE);
				}
			}
			else
			{
				Vec3 *translation = AH_PAUSE_MEMBER_TRANSLATION(member[-1].inst);
				translation->x = SelectProfile_UI_ConvertX(savedPosX + iconX + AH_PAUSE_ROW_ICON_STEP_X, AH_PAUSE_UI_COORD_SCALE);
				translation->y = SelectProfile_UI_ConvertY(rowY + AH_PAUSE_ROW_ICON_Y, AH_PAUSE_UI_COORD_SCALE);
			}
			// A long name ends in an ellipsis before the reward icons.
			DecalFont_DrawLineBox(rowName, savedPosX + textX, rowY + AH_PAUSE_ROW_TEXT_Y, iconX - textX - 8, FONT_BIG, 0, TEXT_ELLIPSIS, 0, NULL);
			rowY += AH_PAUSE_ROW_STEP_Y;
#undef AH_PAUSE_ROW_HAS
		}
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[GAME_CHARACTER_METADATA[page->characterID_Boss].name_LNG_long], savedPosX + textX, rowY + AH_PAUSE_ROW_TEXT_Y,
		                   FONT_BIG, WHITE);
		if (hubID != 0)
		{
			Vec3 *translation;
			member->iconIndex = AH_PAUSE_ICON_BOSS_KEY;
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, AH_BOSS_REWARDS[hubID]))
				member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
			translation = AH_PAUSE_MEMBER_TRANSLATION(member->inst);
			translation->x = SelectProfile_UI_ConvertX(savedPosX + iconX + AH_PAUSE_ROW_ICON_STEP_X, AH_PAUSE_UI_COORD_SCALE);
			translation->y = SelectProfile_UI_ConvertY(rowY + AH_PAUSE_ROW_ICON_Y, AH_PAUSE_UI_COORD_SCALE);
			member++;
		}
		else
		{
			s16 colorIndex = AH_PAUSE_BOSS_STAR_LOCKED_COLOR;
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, AH_BOSS_REWARDS[0]))
				colorIndex = AH_PAUSE_BOSS_STAR_UNLOCKED_COLOR;
			AH_DECALHUD_DRAW_POLY_GT4(ICONGROUP_GETICON(GAME_TRACKER->iconGroup[AH_PAUSE_ICON_GROUP_MISC], AH_PAUSE_HUD_ICON_BOSS_STAR),
			                          savedPosX + iconX + AH_PAUSE_BOSS_STAR_X_OFFSET, rowY + AH_PAUSE_BOSS_STAR_Y_OFFSET, &GAME_TRACKER->backBuffer->primMem,
			                          GAME_TRACKER->pushBuffer_UI.ptrOT, ((Color *)AH_COLOR_POINTERS[colorIndex])[0],
			                          ((Color *)AH_COLOR_POINTERS[colorIndex])[1], ((Color *)AH_COLOR_POINTERS[colorIndex])[2],
			                          ((Color *)AH_COLOR_POINTERS[colorIndex])[3], 0, AH_PAUSE_ARROW_SCALE);
		}
		if (crystalID >= 0)
		{
			Vec3 *translation;
			s16 crystalRowY = rowY + AH_PAUSE_ROW_STEP_Y;
			// NOTE(aalhendi): Both draw calls retain this short row coordinate.
			CTR_PSX_KEEP_VALUE_RELAXED(crystalRowY);
			DecalFont_DrawLineBox(UI_TrackName(crystalID), savedPosX + textX, crystalRowY + AH_PAUSE_ROW_TEXT_Y, iconX - textX - 8, FONT_BIG, PERIWINKLE,
			                      TEXT_ELLIPSIS, 0, NULL);
			member->iconIndex = AH_PAUSE_ICON_FIRST_TOKEN + AH_LEVEL_METADATA[crystalID].ctrTokenGroupID;
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, hubID + ADV_REWARD_PURPLE_TOKEN_HUB_ID_BASE))
				member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
			translation = AH_PAUSE_MEMBER_TRANSLATION(member->inst);
			translation->x = SelectProfile_UI_ConvertX(savedPosX + iconX + AH_PAUSE_ROW_ICON_STEP_X, AH_PAUSE_UI_COORD_SCALE);
			translation->y = SelectProfile_UI_ConvertY(crystalRowY + AH_PAUSE_ROW_ICON_Y, AH_PAUSE_UI_COORD_SCALE);
			member++;
		}
		if (hubID == 0)
		{
			for (i = 0; i < AH_PAUSE_GEM_ICON_COUNT; i++, member++)
			{
				Vec3 *translation;
				member->iconIndex = AH_PAUSE_ICON_FIRST_GEM + i;
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_GEM))
					member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
				translation = AH_PAUSE_MEMBER_TRANSLATION(member->inst);
				translation->x = SelectProfile_UI_ConvertX(
				    savedPosX + AH_PAUSE_TITLE_CENTER_X + (i - AH_PAUSE_GEM_PAGE_CENTER_INDEX) * AH_PAUSE_GEM_PAGE_ICON_SPACING_X, AH_PAUSE_UI_COORD_SCALE);
				translation->y = SelectProfile_UI_ConvertY(((i & 1) << AH_PAUSE_GEM_PAGE_Y_ALT_SHIFT) | AH_PAUSE_GEM_PAGE_Y_BASE, AH_PAUSE_UI_COORD_SCALE);
			}
		}
		break;
	}
	case AH_PAUSE_PAGE_TOKEN_TOTALS:
	{
		s16 totals[AH_PAUSE_TOKEN_ICON_COUNT];
		for (i = 0; i < AH_PAUSE_TOKEN_ICON_COUNT; i++)
			totals[i] = 0;
#ifdef CTR_AP
		if (ctr_cfg_active())
		{
			// AP mode: the 5 token colours are INDEPENDENT received currencies,
			// but AP_ApplyItems fills them into one colour-blind pool by total
			// received count, so the vanilla bit scan below -- which groups
			// AdvProgress token bits by ctrTokenGroupID (i.e. by which track slot
			// holds a bit) -- reports the wrong per-colour split. Read the
			// decoupled AP per-colour counts instead. Same shape as the pause
			// RELICS fix below and the hub token counter, so hub HUD, pause
			// screen and gem-cup gates all read the same counters.
			for (i = 0; i < AH_PAUSE_TOKEN_ICON_COUNT; i++)
				totals[i] = (s16)AP_GateCountTokenColour(i);
		}
		else
#endif
		{
			for (i = 0; i < AH_PAUSE_CTR_TOKEN_TRACK_COUNT; i++)
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_CTR_TOKEN))
					totals[AH_LEVEL_METADATA[i].ctrTokenGroupID]++;
			for (i = 0; i < AH_PAUSE_PURPLE_TOKEN_COUNT; i++)
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_PURPLE_TOKEN))
					totals[AH_PAUSE_PURPLE_TOKEN_INDEX]++;
		}
		for (i = 0; i < AH_PAUSE_TOKEN_ICON_COUNT; i++, member++)
		{
			Vec3 *translation;
			s16 instPosX = savedPosX + AH_PAUSE_TOKEN_TOTAL_X_BASE + (i - AH_PAUSE_TOKEN_TOTAL_CENTER_INDEX) * AH_PAUSE_TOKEN_TOTAL_SPACING_X;
			s32 instPosY = (i & 1) * AH_PAUSE_TOKEN_TOTAL_ROW_Y_STEP;
			member->iconIndex = AH_PAUSE_ICON_FIRST_TOKEN + i;
			member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
			translation = AH_PAUSE_MEMBER_TRANSLATION(member->inst);
			translation->x = SelectProfile_UI_ConvertX(instPosX, AH_PAUSE_UI_COORD_SCALE);
			translation->y = SelectProfile_UI_ConvertY(instPosY + AH_PAUSE_TOKEN_TOTAL_ICON_Y, AH_PAUSE_UI_COORD_SCALE);
			SelectProfile_PrintInteger(totals[i], (s16)(instPosX + AH_PAUSE_TOKEN_TOTAL_NUMBER_X), instPosY + AH_PAUSE_TOKEN_TOTAL_NUMBER_Y, 0, 0);
			DecalFont_DrawLine(AH_PAUSE_X_GLYPH, instPosX + AH_PAUSE_TOKEN_TOTAL_X_GLYPH_X, instPosY + AH_PAUSE_TOKEN_TOTAL_X_GLYPH_Y, FONT_SMALL, 0);
		}
		break;
	}
	case AH_PAUSE_PAGE_RELIC_TOTALS:
	{
		s16 totals[AH_PAUSE_RELIC_ICON_COUNT];
		char totalString[100];
		for (i = 0; i < AH_PAUSE_RELIC_ICON_COUNT; i++)
			totals[i] = 0;
#ifdef CTR_AP
		if (ctr_cfg_active())
		{
			// AP mode: Sapphire/Gold/Platinum are three INDEPENDENT received
			// currencies, not one highest-tier-per-track slot. The vanilla scan
			// below counts each track once (its single highest tier), so a received
			// Sapphire reads as 0 when a Platinum shares that track's AdvProgress
			// slot (the AP_ApplyItems high-end-fill collision). Read the decoupled AP
			// per-tier counts so each tier's real received total shows. Keeps the
			// existing 3-up Sapphire/Gold/Platinum layout below.
			totals[0] = (s16)AP_GateCount(AP_IDX_SAPPHIRE);
			totals[1] = (s16)AP_GateCount(AP_IDX_GOLD);
			totals[2] = (s16)AP_GateCount(AP_IDX_PLATINUM);
		}
		else
#endif
		for (i = 0; i < AH_PAUSE_RELIC_TRACK_COUNT; i++)
		{
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_PLATINUM_RELIC))
				totals[2]++;
			else if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_GOLD_RELIC))
				totals[1]++;
			else if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i + ADV_REWARD_FIRST_SAPPHIRE_RELIC))
				totals[0]++;
		}
		s32 relicY = AH_PAUSE_RELIC_TOTAL_Y;
		s32 totalY = AH_PAUSE_TOTAL_TEXT_Y;
#ifdef CTR_AP
		// The goal readout takes up to four lines under the totals: lift the
		// relic row and the Total line to make room for it.
		AP_GoalLines goals;
		goalCount = AP_GoalAdvertLines(goals);
		if (goalCount)
		{
			relicY -= 9;
			totalY = 92;
		}
#endif
		for (i = 0; i < AH_PAUSE_RELIC_ICON_COUNT; i++, member++)
		{
			Vec3 *translation;
			s16 instPosX = savedPosX + AH_PAUSE_RELIC_TOTAL_X_BASE + (i - AH_PAUSE_RELIC_TOTAL_CENTER_INDEX) * AH_PAUSE_RELIC_TOTAL_SPACING_X;
			member->iconIndex = AH_PAUSE_ICON_SAPPHIRE_RELIC + i;
			member->unlockFlags |= AH_PAUSE_MEMBER_UNLOCKED;
			translation = AH_PAUSE_MEMBER_TRANSLATION(member->inst);
			translation->x = SelectProfile_UI_ConvertX(instPosX, AH_PAUSE_UI_COORD_SCALE);
			translation->y = SelectProfile_UI_ConvertY(relicY, AH_PAUSE_UI_COORD_SCALE);
			SelectProfile_PrintInteger(totals[i], (s16)(instPosX + AH_PAUSE_RELIC_TOTAL_NUMBER_X), relicY, 0, 0);
			DecalFont_DrawLine(AH_PAUSE_X_GLYPH, instPosX + AH_PAUSE_RELIC_TOTAL_X_GLYPH_X, relicY + (AH_PAUSE_RELIC_TOTAL_X_GLYPH_Y - AH_PAUSE_RELIC_TOTAL_Y), FONT_SMALL, 0);
		}
		sprintf(totalString, AH_PAUSE_TOTAL_FORMAT, GAME_LANGUAGE_STRINGS[LNG_TOTAL], totals[0] + totals[1] + totals[2]);
		DecalFont_DrawLine(totalString, savedPosX + AH_PAUSE_TITLE_CENTER_X, totalY, FONT_BIG, JUSTIFY_CENTER | ORANGE);

#ifdef CTR_AP
		// The composed-goal readout rides the relics page (the pause page table
		// is a fixed overlay layout), one small line per goal; a line too wide
		// for the frame scrolls.
		for (i = 0; i < goalCount; ++i)
		{
			const s32 centerX = savedPosX + AH_PAUSE_TITLE_CENTER_X;
			const s32 width = 448;
			s32 y = 109 + i * 9;
			if (DecalFont_GetLineWidth(goals[i], FONT_SMALL) <= width)
				DecalFont_DrawLine(goals[i], centerX, y, FONT_SMALL, JUSTIFY_CENTER | WHITE);
			else
				DecalFont_DrawLineBox(goals[i], centerX - width / 2, y, width, FONT_SMALL, WHITE, TEXT_MARQUEE, TEXT_SLOT_GOAL + i,
				                      GAME_TRACKER->backBuffer->otMem.uiOT);
		}
#endif
		break;
	}
	}
	{
		s32 width = DecalFont_GetLineWidth(GAME_LANGUAGE_STRINGS[lngIndex], FONT_BIG);
		s32 halfWidth;
		RECT r;
		if ((s16)width < AH_PAUSE_TITLE_FRAME_MIN_TEXT_W)
			width = AH_PAUSE_TITLE_FRAME_W;
		else
			width += AH_PAUSE_TITLE_FRAME_PAD_W;
		halfWidth = (s16)width / 2;
		r.x = AH_PAUSE_OUTER_RECT_CENTER_X - halfWidth;
		r.y = AH_PAUSE_OUTER_RECT_Y;
		r.w = width - AH_PAUSE_TITLE_FRAME_PAD_W;
		r.h = AH_PAUSE_OUTER_RECT_H;
		AH_DrawMenuEdge(&r, GAME_TRACKER->backBuffer->otMem.uiOT);
		r.x = AH_PAUSE_INNER_RECT_CENTER_X - halfWidth;
		r.y = AH_PAUSE_INNER_RECT_Y;
		r.w = width;
		r.h = AH_PAUSE_INNER_RECT_H;
#ifdef CTR_AP
		if (goalCount == AP_GOAL_MAX_LINES)
			r.h += 6;
#endif
		RECTMENU_DrawInnerRect(&r, AH_PAUSE_INNER_RECT_COLOR, &GAME_TRACKER->backBuffer->otMem.uiOT[AH_PAUSE_INNER_RECT_OT_OFFSET]);
	}
	member = AH_PAUSE_OBJECT->members;
	for (i = 0; i < AH_PAUSE_MEMBER_COUNT; i++, member++)
	{
		s16 index = member->iconIndex;
		struct Instance *inst = member->inst;
#ifdef CTR_AP
		// #56: member may be NULL after a failed pool birth; skip its render
		// setup entirely (both branches and the rot update deref inst)
		if (inst == NULL)
		{
			continue;
		}
#endif
		if (index >= 0)
		{
			struct AHPauseInstance *info = &AH_PAUSE_ICONS[index];
			s16 scale;
			register s32 lockedAlpha CTR_PSX_REGISTER("$2");
			inst->flags &= ~AH_PAUSE_INSTANCE_DYNAMIC_FLAGS;
			inst->flags |= info->instFlags;
			if (member->unlockFlags & AH_PAUSE_MEMBER_UNLOCKED)
			{
				inst->alphaScale = 0;
				inst->colorRGBA = INST_PackColorRGB(((u8 *)&info->color)[0], ((u8 *)&info->color)[1], ((u8 *)&info->color)[2]);
			}
			else
			{
				// NOTE(aalhendi): The locked path rereads the flags and reuses the
				// branch's temporary for alpha; do not fold it into the earlier mask.
				lockedAlpha = AH_PAUSE_LOCKED_ALPHA;
				CTR_PSX_DEPEND_MEMORY(&inst->flags, lockedAlpha);
				inst->flags &= ~AH_PAUSE_INSTANCE_DYNAMIC_FLAGS;
				inst->colorRGBA = 0;
				inst->alphaScale = lockedAlpha;
			}
			if (page->type != AH_PAUSE_PAGE_TOKEN_TOTALS)
			{
				if (page->type == AH_PAUSE_PAGE_HUB)
					scale = info->scale;
				else
					scale = info->scale * (1 << AH_PAUSE_NON_HUB_SCALE_SHIFT);
			}
			else
				scale = AH_PAUSE_TOKEN_TOTAL_SCALE;
			inst->scale.z = scale;
			inst->scale.y = scale;
			inst->scale.x = scale;
			inst->model = GAME_TRACKER->modelPtr[info->modelID];
			ConvertRotToMatrix(&inst->matrix, &member->rot);
			if ((inst->flags & (DRAW_BILLBOARD | DRAW_TRANSPARENT | USE_SPECULAR_LIGHT)) == USE_SPECULAR_LIGHT)
			{
				SVec3 direction;
				// Lighting receives a snapshot, not the mutable icon-table entry.
				direction.x = info->lightDir.x;
				direction.y = info->lightDir.y;
				direction.z = info->lightDir.z;
				Vector_SpecLightSpin2D(inst, &member->rot, &direction);
			}
			else
				inst->colorRGBA = 0;
		}
		else
			inst->flags |= HIDE_MODEL;
		// NOTE(aalhendi): Retail stores the wrapping 16-bit angle, not a 12-bit mask.
		member->rot.y = (u32)member->inst->matrix.t[0] * AH_PAUSE_MODEL_ROT_X_WEIGHT + (u32)member->inst->matrix.t[1] * AH_PAUSE_MODEL_ROT_Y_WEIGHT +
		                (s16)AH_FRAME_COUNTER * FPS_HALF(AH_PAUSE_MODEL_ROT_FRAME_WEIGHT);
	}
}

void AH_Pause_Update(void)
{
	s32 tap;
	s32 pageID;
	s32 posX;

#ifdef CTR_AP
	if (ctr_cfg_active())
		DecalFont_DrawLine("[ MAP TRACKER", 18, 220, FONT_SMALL, WHITE);
#endif

	if (AH_PAUSE_OBJECT == 0)
	{
		struct Thread *t;
		struct PauseObject *ptrPauseObject;

		AH_PAUSE_TIMER = 0;
		GAME_TRACKER->advPausePage = AH_PAUSE_CURRENT_PAGE = GAME_TRACKER->levelID - GEM_STONE_VALLEY;

		// 0 = size
		// 0 = no relation to param4
		// 0x300 = SmallStackPool
		// 0xd = "other" thread bucket
		t = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(0, NONE, SMALL, OTHER), 0, AH_PAUSE_THREAD_NAME, 0);

		ptrPauseObject = &AH_PAUSE_STORAGE;
		AH_PAUSE_OBJECT = ptrPauseObject;
		ptrPauseObject->t = t;

#ifdef CTR_AP
		{
			// #56: report the standing instance count at pause open, before the
			// 14 gem births below. This is the high-water measurement that sizes
			// the enlarged pool against real hubs (the pause tips the pool over
			// exactly when this count is within 14 of maxItems).
			// t= is the frame timer the [AP PERF] / [AP ITEM] / [AP HUB] lines
			// stamp, so a pause open can be lined up against a stall in the log.
			struct GameTracker *gGT = GAME_TRACKER;
			char apmsg[128];
			snprintf(apmsg, sizeof apmsg, "[AP POOL] pause open lvl=%d instpool=%d/%d before +14 t=%u\n",
			         gGT->levelID, gGT->JitPools.instance.taken.count,
			         gGT->JitPools.instance.maxItems, (unsigned)gGT->timer);
			AP_LogLine(apmsg);
		}
#endif

		{
			s16 i;
			struct AHPauseMember *member = ptrPauseObject->members;
			for (i = 0; i < AH_PAUSE_MEMBER_COUNT; i++, member++)
			{
				struct InstDrawPerPlayer *idpp;
				struct Instance *inst = INSTANCE_Birth3D(GAME_TRACKER->modelPtr[STATIC_GEM], AH_PAUSE_INSTANCE_NAME, t);

				member->inst = inst;

#ifdef CTR_AP
				// #56 defense-in-depth: if the pool is ever exhausted despite the
				// enlarged cap, keep the NULL member (Birth3D already logged the
				// alarm) and skip its setup. AH_Pause_Draw skips NULL members and
				// AH_Pause_Destroy's INSTANCE_Death path is NULL-tolerant
				// (LIST_RemoveMember / LIST_AddFront both no-op on a NULL item),
				// so a missing gem icon degrades cosmetically instead of crashing.
				if (inst == NULL)
				{
					member->rot.x = member->rot.y = member->rot.z = 0;
					member->iconIndex = AH_PAUSE_ICON_NONE;
					continue;
				}
#endif

				inst->flags |= (USE_SPECULAR_LIGHT | SCREENSPACE_INSTANCE | HIDE_MODEL);

				idpp = INST_GETIDPP(inst);

				idpp[0].pushBuffer = &GAME_TRACKER->pushBuffer_UI;
				{
					s16 j;
					for (j = 1; j < GAME_TRACKER->numPlyrCurrGame; j++)
					{
						u32 offset = j * sizeof(struct InstDrawPerPlayer);
						((struct InstDrawPerPlayer *)((uintptr_t)inst + offset + sizeof(struct Instance)))->pushBuffer = 0;
					}
				}

				member->rot.x = member->rot.y = member->rot.z = 0;
				member->iconIndex = AH_PAUSE_ICON_NONE;

				CTR_MatrixSetRotIdentity(&inst->matrix);
				inst->matrix.t[2] = AH_PAUSE_INSTANCE_DEPTH;
			}
		}
	}

	tap = AH_PAUSE_BUTTON_TAP;

	if ((tap & (BTN_RIGHT | BTN_LEFT)) != 0)
	{
		if ((tap & BTN_LEFT) != 0)
		{
			AH_PAUSE_DIRECTION = -1;
			GAME_TRACKER->advPausePage += -1;

			if (GAME_TRACKER->advPausePage < 0)
			{
				GAME_TRACKER->advPausePage = AH_PAUSE_MENU_PAGE_COUNT - 1;
			}
		}

		// Right input
		else
		{
			if (!(tap & BTN_RIGHT))
			{
				goto noInput;
			}
			AH_PAUSE_DIRECTION = 1;
			GAME_TRACKER->advPausePage += 1;

			if ((u16)GAME_TRACKER->advPausePage >= AH_PAUSE_MENU_PAGE_COUNT)
			{
				GAME_TRACKER->advPausePage = 0;
			}
		}

		OtherFX_Play(0, 1);
	}

noInput:
	// page is flipping
	if (AH_PAUSE_TIMER > 0)
	{
		AH_PAUSE_TIMER--;
	}
	// page is not flipping, flip desired
	else if (GAME_TRACKER->advPausePage != AH_PAUSE_CURRENT_PAGE)
	{
		AH_PAUSE_PREVIOUS_PAGE = AH_PAUSE_CURRENT_PAGE;

		AH_PAUSE_TIMER = FPS_DOUBLE(AH_PAUSE_PAGE_FLIP_FRAMES);

		AH_PAUSE_CURRENT_PAGE = GAME_TRACKER->advPausePage;
		AH_PAUSE_FLIP_DIRECTION = AH_PAUSE_DIRECTION;
	}


	pageID = AH_PAUSE_TIMER;
	// At 60 FPS the flip takes twice the frames at half the step per frame.
	if (pageID >= FPS_DOUBLE(AH_PAUSE_PAGE_FLIP_SECOND_HALF))
	{
		s32 remaining = FPS_DOUBLE(AH_PAUSE_PAGE_FLIP_FRAMES) - pageID;
		posX = remaining * CTR_MipsSll(AH_PAUSE_DIRECTION, FPS_LEFTSHIFT(7));
		// NOTE(aalhendi): Keep the page read after the slide product without
		// forcing an early read of the MIPS multiply result.
		CTR_PSX_OBSERVE_MEMORY(AH_PAUSE_PREVIOUS_PAGE);
		pageID = AH_PAUSE_PREVIOUS_PAGE;
	}
	else
	{
		// NOTE(aalhendi): Retain the signed divide and its input lifetime.
		// Combining this into timer * -128 changes the retail instruction sequence.
		s32 shifted = CTR_MipsSll(pageID, FPS_LEFTSHIFT(9));

		register s32 offset CTR_PSX_REGISTER("$5") = -shifted;
		CTR_PSX_ORDER_VALUES(offset, shifted);
		pageID = AH_PAUSE_CURRENT_PAGE;
		posX = (offset / 4) * AH_PAUSE_DIRECTION;
	}

	AH_Pause_Draw(pageID, (s16)posX);
}
