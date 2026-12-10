#include <common.h>
#include <platform/native_psx_space.h>

#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_tracks.h>
#endif

#ifdef CTR_AP
#include "../../ap/ap_warppad_digits_logic.h"
#endif
#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
#include "../../ap/ap_pad_title_wrap.h"
#endif

#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
static int AH_WarpPad_TextWidth(const struct GameTracker *gGT, int center, int y, int width)
{
	// Leave room for arrows alongside the map texture. Below its bottom
	// edge and outline, the usual box clears the corner HUD.
	if (y > AH_MAP_BOTTOM + 4) return width;

	const struct Icon *top = gGT->ptrIcons[3];
	const struct Icon *bottom = gGT->ptrIcons[4];
	const int topWidth = top ? top->texLayout.u1 - top->texLayout.u0 : 0;
	const int bottomWidth = bottom ? bottom->texLayout.u1 - bottom->texLayout.u0 : 0;
	const int mapWidth = topWidth > bottomWidth ? topWidth : bottomWidth;
	const int clearWidth = 2 * (AH_MAP_RIGHT - mapWidth - 16 - center);
	return clearWidth < width ? clearWidth : width;
}

static int AH_WarpPad_TitleWidth(const char *text, int len, int font)
{
	return DecalFont_GetLineWidthStrlen((char *)text, len, font);
}

// A custom track or custom cup pad: its name comes from the room, not from the
// retail tables, and can be as long as a room title (CN1).
static int AH_WarpPad_CustomPadTitle(int levelID)
{
	if (!ap_content_plan_active())
		return 0;
	return ap_content_pad_custom_title(ap_content_plan_pad(levelID));
}

// CN1: the whole custom name at once. `bottomY` is where the single big line
// always stood; a long name wraps and grows upward from there, and the extra
// height (the rows above must lift by it) is returned.
static int AH_WarpPad_DrawCustomTitle(const char *name, int x, int bottomY, int width)
{
	ap_pad_title_layout layout;
	char line[ 644 ];
	const int bigH = data.font_charPixHeight[FONT_BIG];
	ap_pad_title_layout_for(name, width, FONT_BIG, FONT_SMALL, AH_WarpPad_TitleWidth, &layout);
	const int glyphH = data.font_charPixHeight[layout.font];
	const int pitch = ap_pad_title_pitch(glyphH);
	const int lastTop = bottomY + (bigH - glyphH);
	const int total = (int)strlen(name);
	for (int i = 0; i < layout.count; i++)
	{
		int len = layout.len[i];
		if (layout.overflow && i == layout.count - 1)
			len = total - layout.start[i]; // the box shows the rest with "..."
		if (len > (int)sizeof line - 1)
			len = (int)sizeof line - 1;
		memcpy(line, name + layout.start[i], (size_t)len);
		line[len] = 0;
		DecalFont_DrawLineBox(line, x, lastTop - (layout.count - 1 - i) * pitch, width, layout.font,
		                      JUSTIFY_CENTER | ORANGE, TEXT_ELLIPSIS, TEXT_SLOT_PAD_TITLE, NULL);
	}
	return ap_pad_title_extra_lift(&layout, glyphH, bigH);
}
#endif

#ifdef CTR_AP
// Content-plan manual rule text (#463), defined beside the other requirement
// display helpers below; the pad status line near the top of ThTick uses it.
// The second-stage rule's item text (#133 PR 3), beside the manual rule's.

// Pre-warp kart/camera snapshot. Captured the frame a warp begins and restored
// when an AP menu is cancelled, so the player is left exactly where they were
// before the pad grabbed them. Shared by the custom-track race menu and the Hit
// Character chooser (ticket 06).
static struct {
	struct Driver *driver;
	int positionY;
	SVec3 scale;
	int flags;
	s16 split, camera;
	s16 turnAngle, rotationY;
	// the warp animation sets 2 after 800 frames and the emitter then skips the
	// exhaust (A6-2 review)
	s8 revEngineState;
} apWarpSnapshot;

static void AH_WarpPad_WarpCapture(struct GameTracker *gGT)
{
	struct Driver *driver = gGT->drivers[0];
	apWarpSnapshot.driver = driver;
	apWarpSnapshot.positionY = driver->posCurr.y;
	apWarpSnapshot.turnAngle = driver->turnAngleCurr;
	apWarpSnapshot.rotationY = driver->rotCurr.y;
	apWarpSnapshot.revEngineState = driver->revEngineState;
	apWarpSnapshot.scale = driver->instSelf->scale;
	apWarpSnapshot.flags = driver->instSelf->flags & (REFLECTIVE | HIDE_MODEL);
	apWarpSnapshot.split = driver->instSelf->vertSplit;
	apWarpSnapshot.camera = gGT->cameraDC[driver->driverID].cameraMode;
}

static void AH_WarpPad_WarpRestore(struct GameTracker *gGT)
{
	struct Driver *driver = gGT->drivers[0];
	if (apWarpSnapshot.driver != driver) return;
	driver->posCurr.y = apWarpSnapshot.positionY;
	driver->turnAngleCurr = apWarpSnapshot.turnAngle;
	driver->rotCurr.y = apWarpSnapshot.rotationY;
	driver->revEngineState = apWarpSnapshot.revEngineState;
	driver->instSelf->scale = apWarpSnapshot.scale;
	driver->instSelf->flags = (driver->instSelf->flags & ~(REFLECTIVE | HIDE_MODEL)) |
	                         apWarpSnapshot.flags;
	driver->instSelf->vertSplit = apWarpSnapshot.split;
	gGT->cameraDC[driver->driverID].cameraMode = apWarpSnapshot.camera;
	// Backing out of a pad (A6-2): VehStuckProc_Warp_Init stopped the kart's
	// engine channel and only a level load (VehBirth_EngineAudio_AllPlayers)
	// allocates it again, so the engine stayed silent in the hub. Give it back,
	// but only when the warp init ran (kartState is still KS_WARP_PAD) and so
	// stopped it, never a second channel.
	if (driver->kartState == KS_WARP_PAD)
		EngineAudio_InitOnce((data.MetaDataCharacters[data.characterIDs[driver->driverID]].engineID * 4) + driver->driverID,
		                     HOWL_SFX_CENTER_NO_DISTORTION);
	apWarpSnapshot.driver = NULL;
}
#endif

#ifdef CTR_AP
// Decision 33: put the kart on a pad (tracker starts). Positions are the
// driver's 24.8 fixed point; the pad instance is in world units. Before the
// warp capture, which then remembers the pad height as the kart's own.
static void AH_WarpPad_PlaceKartOnPad(struct Driver *driver, struct Instance *driverInst, MATRIX *warppadMatrix)
{
	int padPos[3] = {warppadMatrix->t[0], warppadMatrix->t[1], warppadMatrix->t[2]};
	int kartPos[3], ground;
	AP_TLKartOnPad(padPos, driver->posCurr.y, driver->quadBlockHeight, kartPos, &ground);
	driver->posCurr.x = driver->posPrev.x = kartPos[0];
	driver->posCurr.y = driver->posPrev.y = kartPos[1];
	driver->posCurr.z = driver->posPrev.z = kartPos[2];
	driver->quadBlockHeight = ground;
	driverInst->matrix.t[0] = kartPos[0] >> 8;
	driverInst->matrix.t[1] = kartPos[1] >> 8;
	driverInst->matrix.t[2] = kartPos[2] >> 8;
}
#endif

#ifdef CTR_AP
// Entry fail-safe latch (2026-10-09). Holds the destination of the pad whose
// entry was last refused by WarpPad_RefuseEntry, so the released kart is not
// grabbed again the next frame while it still sits on the pad. Cleared once the
// kart leaves the pad's entry radius. Kept out of the snapshot block above,
// which tools/test-custom-race-picker.py compiles on its own.
static int apEntryRefusedDest = -1;
#endif

#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
// Race type menu of a plan pad (#208, one generator row 6). Rows come from
// AP_ContentMenuRows: the races the pad has open now, in the pad's order. A row
// with nothing left is grey but can still be chosen (a replay,
// RECTMENU_APSetReplayRows). The cursor starts on the first row with an open
// check. Rebuilt on every entry.
static int apRaceTypeChoice = -2;
static int apRaceTypeRowMode[AP_RS_COUNT];
static struct MenuRow apRaceTypeRows[AP_RS_COUNT + 1];
static void AH_WarpPad_RaceTypeMenuProc(struct RectMenu *menu)
{
	int row = menu->rowSelected;
	apRaceTypeChoice = (row < 0 || row >= AP_RS_COUNT) ? -1 : apRaceTypeRowMode[row];
	RECTMENU_Hide(menu);
}
static struct RectMenu apRaceTypeMenu = {
	.stringIndexTitle = LNG_CHOOSE_RACE_TYPE,
	.posX_curr = 0x100, .posY_curr = 0x6c,
	// No MENU_CANT_GO_BACK (alpha4, M09): Triangle backs out of the selector
	// after a wrong-pad entry. The cancel path is the menu proc's row -1, which
	// lands in the same kart-release as an empty menu (WarpPad_RefuseEntry,
	// covered by tools/test-custom-race-picker.py). The retail token/relic
	// menu in D232.c keeps the retail no-cancel behaviour.
	.state = 0x803, .rows = apRaceTypeRows,
	.funcPtr = AH_WarpPad_RaceTypeMenuProc, .drawStyle = 4
};
static void AH_WarpPad_RaceTypeRows(const ap_rs_rows *rows)
{
	static const s16 strings[AP_RS_COUNT] = {LNG_TROPHY_RACE, LNG_CTR_CHALLENGE_TITLE, LNG_RELIC_RACE};
	int i;
	for (i = 0; i < rows->count; i++)
	{
		apRaceTypeRows[i].stringIndex = strings[rows->mode[i]];
		apRaceTypeRows[i].rowOnPressUp = (char)(i ? i - 1 : 0);
		apRaceTypeRows[i].rowOnPressDown = (char)(i + 1 < rows->count ? i + 1 : i);
		apRaceTypeRows[i].rowOnPressLeft = (char)i;
		apRaceTypeRows[i].rowOnPressRight = (char)i;
		apRaceTypeRowMode[i] = rows->mode[i];
	}
	apRaceTypeRows[i].stringIndex = -1;
	apRaceTypeRows[i].rowOnPressUp = apRaceTypeRows[i].rowOnPressDown = 0;
	apRaceTypeRows[i].rowOnPressLeft = apRaceTypeRows[i].rowOnPressRight = 0;
	apRaceTypeMenu.rowSelected = (s16)rows->cursor;
	RECTMENU_APSetReplayRows(&apRaceTypeMenu, AP_RaceSelectorReplayMask(rows));
}
#endif

// NOTE(aalhendi): WarpPad level IDs come from "warppad#NN" instance names
// and use retail adventure numbering, not the native LevelID enum.
enum AdventureWarpPadID
{
	AH_WP_ID_SLIDE_COLISEUM = 16,
	AH_WP_ID_TURBO_TRACK = 17,
	AH_WP_ID_FIRST_BATTLE_TRACK = 18,
	AH_WP_ID_SKULL_ROCK = 21,
	AH_WP_ID_ROCKY_ROAD = 23,
	AH_WP_ID_FIRST_GEM_CUP = ADVENTURE_CUP_SYNTHETIC_LEVEL_ID_BASE,
};

enum
{
	AH_WP_GEM_CUP_COUNT = 5,
	AH_WP_BATTLE_TRACK_ID_SPAN = 7,
	AH_WP_RACER_SLOT_COUNT = 8,
	AH_WP_REWARD_INSTANCE_COUNT = 3,
	AH_WP_WISP_COUNT = 2,
	AH_WP_WARP_LOAD_FRAMES = 61,
	AH_WP_TROPHY_PORTAL_HOLD_FRAMES = 0x400,
	AH_WP_LONG_RANGE_NEAR_DIST_SQ = 0x144000,
	AH_WP_SHORT_RANGE_NEAR_DIST_SQ = 0x90000,
	AH_WP_WARP_TRIGGER_DIST_SQ = 0x8fff,
	AH_WP_REWARD_FADE_DIST_SQ = 0x900000,
	AH_WP_REWARD_SPACING_ANGLE = 0x555,
	AH_WP_SPAWN_FORWARD_OFFSET = 0x400,
	AH_WP_FLOATING_OBJECT_HEIGHT = 0x100,
	AH_WP_PRIZE_RING_RADIUS = 0xc0,
	AH_WP_PRIZE_TILT_Z = 0x155,
	AH_WP_RELIC_PRIZE_SCALE = 0x1800,
	AH_WP_STANDARD_ITEM_SCALE = 0x2000,
	AH_WP_TROPHY_PRIZE_SCALE = 0x2800,
	AH_WP_CLOSED_SINGLE_DIGIT_OFFSET = -0x80,
	AH_WP_CLOSED_SINGLE_ITEM_OFFSET = 0x80,
	AH_WP_CLOSED_ITEM_WITH_TENS_OFFSET = 0xc0,
	AH_WP_CLOSED_X_WITH_TENS_OFFSET = 0x40,
	AH_WP_CLOSED_TENS_OFFSET = -0x40,
	AH_WP_CLOSED_ONES_WITH_TENS_OFFSET = -0xa0,
	AH_WP_SPIN_PRIZE_STEP = 0x40,
	AH_WP_SPIN_PRIZE_REWARD_STEP = 0x80,
	AH_WP_SPIN_BEAM_STEP = 0x200,
	AH_WP_SPIN_WISP_STEP = 0x100,
	AH_WP_SPIN_REWARD_RING_STEP = 0x4,
	AH_WP_REWARD_PHASE_STEP = 0x20,
	AH_WP_WISP_RISE_RATE = 0x20,
	AH_WP_WISP_RISE_RATE_STEP = 0x10,
	AH_WP_WISP_FAR_MAX_HEIGHT = 0x600,
	AH_WP_WISP_NEAR_MAX_HEIGHT = 0x400,
	AH_WP_WISP_FIRST_FRAMES = 4,
	AH_WP_WISP_FADE_IN_STEP = 0x380,
	AH_WP_WISP_FADE_OUT_RANGE = 0xc00,
	AH_WP_OPEN_BEAM_ALPHA = 0xc00,
	AH_WP_OPEN_RING_ALPHA = 0x400,
	AH_WP_OPEN_RING_HEIGHT_STEP = 0x400,
	AH_WP_FULL_ALPHA = 0x1000,
	AH_WP_PURPLE_TOKEN_GROUP = 4,
	AH_WP_NAME_LEVEL_ID_OFFSET = 8,
	AH_WP_DIGIT_MODEL_FIRST_1_TO_8 = 0x38,
	AH_WP_DIGIT_MODEL_0 = 0x6d,
	AH_WP_DIGIT_MODEL_9 = 0x6e,
};

s16 *AH_WarpPad_GetSpawnPosRot(s16 *posData)
{
	struct Thread *t;
	struct Instance *inst;

	int exitedLevel = GAME_TRACKER->prevLEV;
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
	const struct CustomTrackRaceContext *returned = CustomTrack_PreviousStandaloneContext();
	char returnedPad[32] = {0};
	if (returned && returned->returnHub == GAME_TRACKER->levelID && returned->hostLevelID == exitedLevel)
		snprintf(returnedPad, sizeof returnedPad, "warppad#%d", returned->physicalPad);
#endif

	for (t = GAME_TRACKER->threadBuckets[WARPPAD].thread; t != NULL; t = t->siblingThread)
	{
		inst = t->inst;
		if (
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
		    returnedPad[0] ? (strcmp(inst->name, returnedPad) == 0) :
#endif
		    ((struct WarpPad *)t->object)->levelID == exitedLevel)
		{
			posData[0] = inst->matrix.t[0] + ((MATH_Cos(inst->instDef->rot.y) * AH_WP_SPAWN_FORWARD_OFFSET) >> 12);
			posData[1] = inst->matrix.t[1];
			posData[2] = inst->matrix.t[2] + ((MATH_Sin(inst->instDef->rot.y) * -AH_WP_SPAWN_FORWARD_OFFSET) >> 12);
			return &inst->instDef->rot.x;
		}
	}
	return NULL;
}

CTR_RETAIL_LAYOUT_ASSERT(sizeof(struct WarpPad) == 0x78);
CTR_RETAIL_LAYOUT_ASSERT(offsetof(struct WarpPad, lightDirGem) == 0x50);
CTR_RETAIL_LAYOUT_ASSERT(offsetof(struct WarpPad, digit10s) == 0x68);
CTR_RETAIL_LAYOUT_ASSERT(offsetof(struct WarpPad, levelID) == 0x6c);

// Build (or rebuild) a warp pad's child instances for its current state. Factored
// out of AH_WarpPad_LInB (the level-load birth) so the AP live-refresh path can
// reuse the exact birth logic. Forward-declared here because AH_WarpPad_ThTick (the
// re-birth caller, CTR_AP) is defined before it. Declared in both builds since
// AH_WarpPad_LInB calls it unconditionally.
static int AH_WarpPad_BuildInstances(struct Thread *t, int rebuilding);
#ifdef CTR_AP
static struct Instance *AH_WarpPad_ApFilterOf(struct Thread *t);
static void AH_WarpPad_ApRefreshCopies(struct GameTracker *gGT);
#endif

#ifdef CTR_AP
// ── AP live pad re-birth (Warp-Pad State Model v2) ──
// A warp pad's locked/open/done LOOK and load-gate instances are latched at birth;
// nothing re-derived them when the world changed while the player stood in the hub.
// So a pad gated on an item stayed shut until a hub reload, and a pad whose last
// location was checked kept its open glow/sound. These tables let AH_WarpPad_ThTick
// re-birth a pad the instant its AP_PadState changes. The WarpPad struct is size-
// locked (0x78 static assert), so the per-pad tag lives here, keyed by PHYSICAL pad
// LevelID (0..27, gem cups 100..104 -> all < 128).
//   s_padRebirthGen[phys]   = AP_StateGen value ThTick last evaluated for the pad
//   s_padRebirthState[phys] = AP_PadState the pad's instances were last BUILT for
static unsigned s_padRebirthGen[128];
static int      s_padRebirthState[128];
// The rebuild key is everything the birth branches on, not the pad state alone
// (A3-12, ap_pad_birth.h): a Locked pad floats its hub Key floor, then its
// stage 1 rule, at the same state 1. A2-45 added the replay entry of a Done
// pad (the Done beam); the key keeps it. Read by the birth, which records it,
// and by ThTick, which rebuilds on a difference, so the two cannot disagree.
static int AH_WarpPad_RebirthKey(int physLevelID, int destLevelID)
{
	int state = AP_PadState(physLevelID, destLevelID);
	int counts[15];
	int i;
	if (!ap_content_plan_active())
		return state;
	for (i = 0; i < 15; i++)
		counts[i] = AP_GateCount(i);
	return ap_pad_birth_key(ap_content_plan_pad(physLevelID), counts, state,
	                        AP_PadLook(physLevelID, destLevelID),
	                        AP_PadReplayable(physLevelID, destLevelID));
}

// The physical pad of a pad thread, from its instance name ("warppad#NN"), as
// AH_WarpPad_BuildInstances reads it. ThTick keys the rebuild tables by this,
// the index the birth wrote, instead of mapping the destination back.
static int AH_WarpPad_PhysOf(struct Thread *t)
{
	int i, levelID = 0;
	if (!t->inst)
		return -1;
	for (i = 8; t->inst->name[i] != 0; i++)
		levelID = levelID * 10 + t->inst->name[i] - '0';
	return levelID;
}

static void AH_WarpPad_RecordChildSlots(struct WarpPad *wp)
{
	wp->childSlots = 0;
	for (int i = 0; i < WPIS_NUM_INSTANCES; i++)
		if (wp->slots.inst[i] != NULL)
			wp->childSlots |= 1u << i;
}

// Compare against the taken list before dereferencing a cached child. A
// recycled slot can still have its old thread pointer while on the free list.
static int AH_WarpPad_LiveInstances(struct Thread *t, struct Instance **live, int hideRejected)
{
	static const char *const names[WPIS_NUM_INSTANCES] = {
		"reqObj", "x", "warpnum", "warpnum", "beam",
		"bottomRing", "bottomRing", "prize", "prize", "prize",
	};
	const struct WarpPad *wp = t->object;
	const struct JitPool *pool = &sdata->gGT->JitPools.instance;
	struct Instance *inst;
	unsigned slots = 0;
	int i, valid = 1, hasFilter = 0;

	for (i = 0; i < WPIS_NUM_INSTANCES; i++)
		live[i] = NULL;

	for (inst = (struct Instance *)pool->taken.first; inst != NULL; inst = inst->next)
	{
		int slot = -1;

		if (inst->thread != t || inst == t->inst)
			continue;
		if (strcmp(inst->name, "beamFilter") == 0)
		{
			hasFilter = 1;
			continue;
		}
		for (i = 0; i < WPIS_NUM_INSTANCES; i++)
		{
			if (wp->slots.inst[i] == inst)
			{
				if (slot >= 0)
				{
					slot = -1;
					break;
				}
				slot = i;
			}
		}
		if (slot == WPIS_CLOSED_1S || slot == WPIS_CLOSED_10S)
		{
			int digit = slot == WPIS_CLOSED_1S ? wp->digit1s : wp->digit10s;
			if (inst->model == NULL || inst->model->id != ap_warppad_digit_model(digit))
				slot = -1;
		}
		if (slot < 0 || strncmp(inst->name, names[slot], strlen(names[slot])) != 0)
		{
			valid = 0;
			if (hideRejected)
				inst->flags |= HIDE_MODEL;
		}
		else
		{
			live[slot] = inst;
			slots |= 1u << slot;
		}
	}

	for (i = 0; i < WPIS_NUM_INSTANCES; i++)
		if (wp->slots.inst[i] != live[i])
			return 0;
	return valid && slots == wp->childSlots && (!hasFilter || live[WPIS_OPEN_BEAM] != NULL);
}

static int AH_WarpPad_RebuildHasRoom(struct Thread *t, int needed)
{
	const struct JitPool *pool = &sdata->gGT->JitPools.instance;
	struct Instance *inst;
	int available = pool->free.count;
	for (inst = (struct Instance *)pool->taken.first; inst != NULL && available < needed; inst = inst->next)
		if (inst->thread == t && inst != t->inst)
			available++;
	return available >= needed;
}

static int AH_WarpPad_TryRebuild(struct Thread *t)
{
	if (!AH_WarpPad_BuildInstances(t, 1))
		return 0;
	AH_WarpPad_RecordChildSlots(t->object);
	return 1;
}
#endif

void AH_WarpPad_AllWarppadNum()
{
	struct Thread *t = GAME_TRACKER->threadBuckets[WARPPAD].thread;

	for (; t != 0; t = t->siblingThread)
	{
		struct WarpPad *wp = t->object;

		// DCxDemo says:
		// 1 to 8 is taken from mpk i guess, 0, 9 and X are seprate models

#ifdef CTR_AP
		// A5-1: both digits pick their STATIC_BIG1 header by value, and never
		// past the loaded model's headers (ap_warppad_digits_logic.h). The
		// retail lines below read header `digit1s - 1` unchecked, which a pad
		// count of 20 or more pushed past the eight digit headers.
		{
			struct Instance *live[WPIS_NUM_INSTANCES];
			int d;

			if (wp->slots.inst[WPIS_CLOSED_1S] == NULL && wp->slots.inst[WPIS_CLOSED_10S] == NULL)
				continue;
			AH_WarpPad_LiveInstances(t, live, 0);

			for (d = 0; d < 2; d++)
			{
				struct Instance *inst = live[d == 0 ? WPIS_CLOSED_1S : WPIS_CLOSED_10S];
				int header;
				if (inst == NULL || inst->model == NULL || inst->model->id != AP_WARPPAD_DIGIT_MODEL_1TO8)
					continue;
				header = ap_warppad_digit_header(d == 0 ? wp->digit1s : wp->digit10s, inst->model->numHeaders);
				if (header < 0)
					continue;
				INST_GETIDPP(inst)->ptrCommandList = PSX_GET(PSX_GET(inst->model->headers)[header].ptrCommandList);
				INST_GETIDPP(inst)->ptrColorLayout = PSX_GET(PSX_GET(inst->model->headers)[header].ptrColors);
				INST_GETIDPP(inst)->ptrTexLayout = PSX_GET(PSX_GET(inst->model->headers)[header].ptrTexLayout);
				INST_GETIDPP(inst)->ptrCurrFrame = PSX_GET(PSX_GET(inst->model->headers)[header].ptrFrameData);
			}
		}
#else
		if ((wp->slots.inst[2] != 0) && (wp->digit1s != 0) && (wp->digit1s != 9))
		{
			INST_GETIDPP(wp->slots.inst[2])->ptrCommandList = PSX_GET(PSX_GET(wp->slots.inst[2]->model->headers)[wp->digit1s - 1].ptrCommandList);
			INST_GETIDPP(wp->slots.inst[2])->ptrColorLayout = PSX_GET(PSX_GET(wp->slots.inst[2]->model->headers)[wp->digit1s - 1].ptrColors);
			INST_GETIDPP(wp->slots.inst[2])->ptrTexLayout = PSX_GET(PSX_GET(wp->slots.inst[2]->model->headers)[wp->digit1s - 1].ptrTexLayout);
			INST_GETIDPP(wp->slots.inst[2])->ptrCurrFrame = PSX_GET(PSX_GET(wp->slots.inst[2]->model->headers)[wp->digit1s - 1].ptrFrameData);
		}

		if ((wp->slots.inst[3] != 0) && (wp->digit10s != 0))
		{
			INST_GETIDPP(wp->slots.inst[3])->ptrCommandList = PSX_GET(PSX_GET(wp->slots.inst[3]->model->headers)[0].ptrCommandList);
			INST_GETIDPP(wp->slots.inst[3])->ptrColorLayout = PSX_GET(PSX_GET(wp->slots.inst[3]->model->headers)[0].ptrColors);
			INST_GETIDPP(wp->slots.inst[3])->ptrTexLayout = PSX_GET(PSX_GET(wp->slots.inst[3]->model->headers)[0].ptrTexLayout);
			INST_GETIDPP(wp->slots.inst[3])->ptrCurrFrame = PSX_GET(PSX_GET(wp->slots.inst[3]->model->headers)[0].ptrFrameData);
		}
#endif
	}
}

void AH_WarpPad_MenuProc(struct RectMenu *menu)
{
	RECTMENU_Hide(menu);

	switch (menu->rowSelected)
	{
	case 0:
		GAME_TRACKER->gameMode2 |= TOKEN_RACE;
		break;
	case 1:
		GAME_TRACKER->gameMode1 |= RELIC_RACE;
		break;
	}
}

void AH_WarpPad_SpinRewards(struct Instance *prizeInst, struct WarpPad *warppadObj, s16 index, Vec3 position)
{
	s32 modelID;
	s32 thirds;
	s32 trig;

	ConvertRotToMatrix(&prizeInst->matrix, &warppadObj->spinRot_Prize);

	modelID = prizeInst->model->id;

	// #124: the AP marker takes the SHARED prize spin above, exactly like every
	// other reward on the pad. Do NOT special-case it here.
	//
	// A yaw billboard was tried and reverted (in game, 2026-08-06): it overrode
	// spinRot_Prize.y with gGT->pushBuffer[0].rot.y on the reasoning that
	// pushBuffer.rot is the same rotation matrix_Camera is built from, so copying
	// its yaw would put the marker's thin axis parallel to the camera's. It does
	// not. The follow camera is NOT a pure yaw -- CAM_FollowDriver_Normal writes
	// pb->rot.x = 0x800 - ratan2(...) (CAM.c:1526), a ~180 degree pitch term --
	// and ConvertRotToMatrix composes the Euler angles in an order where that term
	// sits between the two yaw rotations. A half-turn about X conjugates a Y
	// rotation into its negation, so the yaws do not cancel and the marker never
	// locks square to the camera; it just stops spinning and changes shape as you
	// drive. The ruled verdict was "the AP logo now doesnt do any rotation".
	//
	// If a real billboard is ever wanted, follow the engine's OWN pattern rather
	// than pb->rot: the locked-pad digit code a few hundred lines below faces the
	// camera with ratan2 over the camera and pad POSITIONS (:469), which needs no
	// assumption about Euler order at all.
	//
	// Edge-on is handled instead by the spin plus the per-vertex shading: the
	// plate is only edge-on for a fraction of each turn, the motion reads, and the
	// face term makes that fraction a DARK rim rather than the old white sliver.

	if (modelID != STATIC_TROPHY) // if not trophy (no lightDir on trophy)
	{
		if (modelID == STATIC_GEM) // gem
		{
			Vector_SpecLightSpin3D(prizeInst, &warppadObj->spinRot_Prize, &warppadObj->lightDirGem);
		}
		else
		{
			if (modelID == STATIC_RELIC) // relic
			{
				Vector_SpecLightSpin3D(prizeInst, &warppadObj->spinRot_Prize, &warppadObj->lightDirRelic);
			}
			else
			{
				if (modelID == STATIC_TOKEN) // token
				{
					Vector_SpecLightSpin3D(prizeInst, &warppadObj->spinRot_Prize, &warppadObj->lightDirToken);
#ifdef CTR_AP
				}
				else if (modelID == STATIC_KEY || modelID == STATIC_CRYSTAL)
				{
					// AP: a boss Key can occupy a reward glow slot (vanilla never
					// puts a key here, so this dispatch had no case for it and the
					// key's specular light stayed world-fixed while the model spun:
					// gold facing the light, BLACK facing away). Spin its light like
					// vanilla's requirement-icon key does — via the gem slot, which
					// vanilla itself uses for keys ("store in Gem array, intended by
					// ND") and which the AP birth path already seeds.
					//
					// #219's crystal is the same case. _ThTick gives it
					// USE_SPECULAR_LIGHT to match the crystal vanilla itself draws in
					// the menus (UI_Instance.c:85-90), and without a lightDir here that
					// specular would stay world-fixed while the model spun: purple
					// facing the light, near-black facing away, on a shard thin enough
					// to read as a dark bar. The gem slot is seeded on both AP birth
					// paths and all five D232 entries are identical, so it needs no new
					// seeding.
					Vector_SpecLightSpin3D(prizeInst, &warppadObj->spinRot_Prize, &warppadObj->lightDirGem);
#endif
				}
			}
		}
	}

	// initialized as AH_WP_REWARD_SPACING_ANGLE * index, but not const
	thirds = (s16)warppadObj->thirds[index];

	trig = MATH_Sin(thirds);
	trig = ((trig * 64) >> 0xc) + AH_WP_FLOATING_OBJECT_HEIGHT;
	prizeInst->matrix.t[1] = position.y + trig;

	// do not use original "thirds",
	// set new value without "+="
	thirds = AH_WP_REWARD_SPACING_ANGLE * index + warppadObj->spinRot_Rewards.y;

	trig = MATH_Sin(thirds);
	prizeInst->matrix.t[0] = position.x + (trig * 0xA0 >> 0xc);

	thirds = AH_WP_REWARD_SPACING_ANGLE * index + warppadObj->spinRot_Rewards.y;
	trig = MATH_Cos(thirds);
	prizeInst->matrix.t[2] = position.z + (trig * 0xA0 >> 0xc);
}

#ifdef CTR_NATIVE
// NOTE(aalhendi): Synthetic cup IDs probe beyond metaDataLEV. Read through
// the enclosing data image without indexing past the native array.
static inline s16 AH_WarpPad_Champion(s32 levelID)
{
	return (s16)CTR_ReadU16AlignedLE((const u8 *)&data + offsetof(struct Data, metaDataLEV) + levelID * sizeof(struct MetaDataLEV) +
	                                 offsetof(struct MetaDataLEV, characterID_Champion));
}
#else
#define AH_WarpPad_Champion(levelID) (AH_LEVEL_METADATA[(levelID)].characterID_Champion)
#endif

void AH_WarpPad_ThTick(struct Thread *t)
{
	struct Driver *driver;
	struct Instance *driverInst;
	s32 i;
	b16 boolOpen;

	struct WarpPad *warppadObj;
	struct Instance *warppadInst;
	PsxInstancePtr *visInstSrc;

	s32 modelID;
	s32 x, y, z, dist;
	s32 rangeLevel;
	u32 unsignedLevel;

	s16 angleCamToWarppad;

	s16 wispMaxHeight;
	s16 wispRiseRate;
	s32 rng1;
	s32 resetQuotient;
	s16 rng2;

	s16 rewardScale;
	s32 rewardScale2;

	s32 champID;
	s32 champSlot;
	s32 champLevel;
	struct GameTracker *gGT;
	s32 levelID;

	u8 randKartSpawn[AH_WP_RACER_SLOT_COUNT];
#ifdef CTR_AP
	// The validated child instances (AH_WarpPad_LiveInstances); every read of
	// the pad's slots below goes through this copy.
	struct Instance *live[WPIS_NUM_INSTANCES];
	__typeof__(((struct WarpPad *)0)->slots) apSlots;
#define WP_SLOTS apSlots
#else
#define WP_SLOTS warppadObj->slots
#endif
	rewardScale = 0x100;
	warppadObj = t->object;
	visInstSrc = GAME_TRACKER->cameraDC[0].visInstSrc;
	gGT = GAME_TRACKER;
	levelID = warppadObj->levelID;
	warppadInst = t->inst;
	driver = GAME_TRACKER->drivers[0];
	boolOpen = false;

#ifdef CTR_AP
	if (!AH_WarpPad_LiveInstances(t, live, 1))
	{
		if (live[WPIS_OPEN_BEAM] == NULL)
		{
			struct Instance *filter = AH_WarpPad_ApFilterOf(t);
			if (filter != NULL)
				filter->flags |= HIDE_MODEL;
		}
		if (!warppadObj->boolEnteredWarppad)
		{
			AH_WarpPad_TryRebuild(t);
			return;
		}
		// An active warp uses the remaining live visuals and keeps its
		// progress. Its pad was open when the warp started.
		live[WPIS_CLOSED_1S] = NULL;
	}
	memcpy(apSlots.inst, live, sizeof apSlots.inst);

	// AP live pad refresh: the locked/open/done look + gate instances are latched at
	// birth. When an AP event changes THIS pad's state while the player is in the hub
	// (a received gate item opens it; the last location checked makes it done),
	// AP_StateGen() bumps. Re-derive by tearing down and rebuilding via the exact
	// birth logic when the birth key changes. AP_PadState is recomputed only on
	// a generation change, and a rebuild waits until the pad is out of its warp.
	if (ctr_cfg_active() && warppadObj->boolEnteredWarppad == 0)
	{
		int rbPhys = AH_WarpPad_PhysOf(t);
		if (rbPhys >= 0 && rbPhys < 128)
		{
			unsigned rbGen = AP_PadRedrawGen();
			if (s_padRebirthGen[rbPhys] != rbGen)
			{
				int rbState = AH_WarpPad_RebirthKey(rbPhys, warppadObj->levelID);
				if (rbState != s_padRebirthState[rbPhys])
				{
					if (AH_WarpPad_TryRebuild(t))
						s_padRebirthGen[rbPhys] = rbGen;
					return; // retry next tick if the instance pool was full
				}
				s_padRebirthGen[rbPhys] = rbGen;
			}
		}
	}
#endif

#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Retail can read PS1 low RAM when the hub-swap frame
	// leaves this list null; native treats that as an empty visible-instance list.
	if (visInstSrc != NULL)
#endif
	{
		while (PSX_ADDR(visInstSrc[0]) != 0)
		{
			if (PSX_GET(visInstSrc[0]) == warppadInst)
			{
				boolOpen = true;
				break;
			}

			visInstSrc++;
		}
	}

	// make instances visible
	if (boolOpen)
	{
		if (WP_SLOTS.visuals.closed[0])
			WP_SLOTS.visuals.closed[0]->flags &= ~HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[1])
			WP_SLOTS.visuals.closed[1]->flags &= ~HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[2])
			WP_SLOTS.visuals.closed[2]->flags &= ~HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[3])
			WP_SLOTS.visuals.closed[3]->flags &= ~HIDE_MODEL;
		if (WP_SLOTS.visuals.beam)
			WP_SLOTS.visuals.beam->flags &= ~HIDE_MODEL;
		for (i = 0; i < 2; i++)
		{
			if (WP_SLOTS.visuals.rings[i] != 0)
			{
				WP_SLOTS.visuals.rings[i]->flags &= ~HIDE_MODEL;
			}
		}
		for (i = 0; i < 3; i++)
		{
			if (WP_SLOTS.visuals.prizes[i] != 0)
			{
				WP_SLOTS.visuals.prizes[i]->flags &= ~HIDE_MODEL;
			}
		}
	}

	// make instances invisible
	else
	{
		if (WP_SLOTS.visuals.closed[0])
			WP_SLOTS.visuals.closed[0]->flags |= HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[1])
			WP_SLOTS.visuals.closed[1]->flags |= HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[2])
			WP_SLOTS.visuals.closed[2]->flags |= HIDE_MODEL;
		if (WP_SLOTS.visuals.closed[3])
			WP_SLOTS.visuals.closed[3]->flags |= HIDE_MODEL;
		if (WP_SLOTS.visuals.beam)
			WP_SLOTS.visuals.beam->flags |= HIDE_MODEL;
		for (i = 0; i < 2; i++)
		{
			if (WP_SLOTS.visuals.rings[i] != 0)
			{
				WP_SLOTS.visuals.rings[i]->flags |= HIDE_MODEL;
			}
		}
		for (i = 0; i < 3; i++)
		{
			if (WP_SLOTS.visuals.prizes[i] != 0)
			{
				WP_SLOTS.visuals.prizes[i]->flags |= HIDE_MODEL;
			}
		}
	}

	warppadInst->flags |= HIDE_MODEL;

	driverInst = driver->instSelf;

	x = driverInst->matrix.t[0];
	x = (s32)((u32)warppadInst->matrix.t[0] - (u32)x);
	y = CTR_MipsSubLo(warppadInst->matrix.t[1], driverInst->matrix.t[1]);
	// NOTE(aalhendi): Keep the Z input separate from its displacement while
	// the three squared terms overlap in the register schedule.
	{
		s32 portalZ;
		register s32 playerZ CTR_PSX_REGISTER("$2");
		portalZ = warppadInst->matrix.t[2];
		playerZ = driverInst->matrix.t[2];
		z = (s32)((u32)portalZ - (u32)playerZ);
	}
	dist = (s32)((u32)CTR_MipsMulLo(x, x) + (u32)CTR_MipsMulLo(y, y) + (u32)CTR_MipsMulLo(z, z));
#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
	const int legacyCortex = ctr_cfg_active() && ctr_cfg.cortex_track.option && levelID == AP_CORTEX_DEST;
#endif

#ifdef CTR_AP
	// #375: a start from the in-game tracker arrives at this pad. The kart is
	// treated as standing on it, so everything below (the Done lock, a closed
	// pad, the racer lock, custom content, the race type menu, cup setup,
	// racer seating and the hub return) is this pad's own entry, unchanged.
	// Once the pad holds the kart the start is handed over.
	if (ctr_cfg_active() && AP_TrackerLaunchPadArrives(ctr_cfg_warp_phys(levelID), levelID))
	{
		if (warppadObj->boolEnteredWarppad)
			AP_TrackerLaunchTaken();
		else if (apEntryRefusedDest == levelID)
		{
			// Refused earlier and still on the pad: a new start is a new
			// entry. The kart is not moved again, and a refusal drops the start.
			apEntryRefusedDest = -1;
			dist = 0;
		}
		else
		{
			AH_WarpPad_PlaceKartOnPad(driver, driverInst, &warppadInst->matrix);
			dist = 0;
		}
	}
#endif

	rangeLevel = warppadObj->levelID;
	unsignedLevel = (u16)warppadObj->levelID;
	// if near a portal
	if (
#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
	    (legacyCortex && dist < AH_WP_LONG_RANGE_NEAR_DIST_SQ) ||
#endif
	    // Trophy tracks (-16)
	    ((rangeLevel < AH_WP_ID_SLIDE_COLISEUM) && (dist < AH_WP_LONG_RANGE_NEAR_DIST_SQ)) ||

	    // Slide Col + Turbo Track (-16)
	    (((unsignedLevel - AH_WP_ID_SLIDE_COLISEUM) < 2) && (dist < AH_WP_SHORT_RANGE_NEAR_DIST_SQ)) ||

	    // Battle tracks (-18)
	    (((unsignedLevel - AH_WP_ID_FIRST_BATTLE_TRACK) < AH_WP_BATTLE_TRACK_ID_SPAN) && (dist < AH_WP_LONG_RANGE_NEAR_DIST_SQ)) ||

	    // Gem cups
	    (((unsignedLevel - AH_WP_ID_FIRST_GEM_CUP) < AH_WP_GEM_CUP_COUNT) && (dist < AH_WP_SHORT_RANGE_NEAR_DIST_SQ)))
	{
		// if you are near a new warppad, or if you already were
		// determined as near the same warppad in the last frame,
		// then use this warppad as the "closest". Otherwise the
		// game could run this for two warppads right next to each other
		if ((AH_WARP_NEAREST_ID == -1) || (AH_WARP_NEAREST_ID == warppadObj->levelID))
		{
			// saved as nearest warppad
			AH_WARP_NEAREST_ID = warppadObj->levelID;
#ifdef CTR_AP
			// The hub character picker owns the screen (alpha4: the pad title,
			// racer line and portrait drew through the picker; the counters
			// already stand down for it, UI_RenderFrame.c).
			if (!AP_CharSwap_HubHudHidden())
#endif
			{
				struct PushBuffer *pushBuffer = &GAME_TRACKER->pushBuffer[0];
#ifdef CTR_AP
				// AP draws the name below, with the lines under it (A4-59).
				const char *apTitle = NULL;
#define AH_WP_TITLE(text) (apTitle = (const char *)(text))
#else
#define AH_WP_TITLE(text)                                                                                                  \
	DecalFont_DrawLine((char *)(text), pushBuffer->rect.x + (pushBuffer->rect.w >> 1), pushBuffer->rect.y + pushBuffer->rect.h - 30, \
	                   FONT_BIG, JUSTIFY_CENTER | ORANGE)
#endif
#if defined(CTR_AP) && defined(CTR_CUSTOM_PACKAGES)
				if (legacyCortex)
					AH_WP_TITLE("CORTEX VORTEX");
				else
#endif
#ifdef CTR_AP
				// A content-plan pad is titled by its plan entry; the retail
				// destination's name and hints do not describe what it races.
				if (ap_content_plan_active())
				{
					if (AH_HINT_STATE == 0)
						AH_WP_TITLE(UI_TrackName(warppadObj->levelID));
				}
				else
#endif
				if (warppadObj->levelID >= AH_WP_ID_FIRST_GEM_CUP)
				{
					s16 titleCup = warppadObj->levelID - AH_WP_ID_FIRST_GEM_CUP;
					char *cupName = GAME_LANGUAGE_STRINGS[AH_WARP_CUPS[titleCup].lngIndex_CupName];
#ifdef CTR_CUSTOM_TRACKS
					// A displaced cup does not race the tracks this pad's retail name
					// promises, so the name is the one thing on the pad that is
					// simply false. The cup index here is the PAD's own, not
					// gGT->cup.cupID: standing at a pad is the moment before cupID is
					// written, and that field is never reset, so it still holds
					// whichever cup was entered last.
					{
						const char *ctName = CustomTrack_CupDisplayName(titleCup, 1);

						if (ctName != NULL)
							cupName = (char *)ctName;
					}
#endif
					if (AH_HINT_STATE == 0)
						AH_WP_TITLE(cupName);
					if (!(GAME_ADV_PROGRESS.rewards[ADV_REWARD_HINT_GEM_CUPS_CHALLENGE / 32] & MEMCARD_BIT_MASK(ADV_REWARD_HINT_GEM_CUPS_CHALLENGE)) &&
					    WP_SLOTS.inst[WPIS_CLOSED_1S])
						MainFrame_RequestMaskHint(ADV_MASK_HINT_ID_GEM_CUPS_CHALLENGE, 0);
				}
				else
				{
					if (AH_HINT_STATE == 0)
						AH_WP_TITLE(GAME_LANGUAGE_STRINGS[AH_LEVEL_METADATA[warppadObj->levelID].name_LNG]);
					if (warppadObj->levelID == AH_WP_ID_SLIDE_COLISEUM)
					{
						if (!(GAME_ADV_PROGRESS.rewards[ADV_REWARD_HINT_MUST_GET_10_RELICS / 32] & MEMCARD_BIT_MASK(ADV_REWARD_HINT_MUST_GET_10_RELICS)) &&
#ifdef CTR_AP
						    // AP: the retail hint says "10 relics". Only true while the
						    // pad keeps its retail gate; a seed that emits its own
						    // requirement (randomized, or a lowered vanilla gate) shows
						    // the real count on the pad instead.
						    (ctr_cfg_slide_coliseum_req() == 0) &&
#endif
						    WP_SLOTS.inst[WPIS_CLOSED_1S])
							MainFrame_RequestMaskHint(ADV_MASK_HINT_ID_MUST_GET_10_RELICS, 0);
					}
					else if ((u16)(warppadObj->levelID - AH_WP_ID_TURBO_TRACK) >= 8)
					{
						if (!(GAME_ADV_PROGRESS.rewards[ADV_REWARD_HINT_NEED_MORE_TROPHIES / 32] & MEMCARD_BIT_MASK(ADV_REWARD_HINT_NEED_MORE_TROPHIES)) &&
						    WP_SLOTS.inst[WPIS_CLOSED_1S] &&
#ifdef CTR_AP
						    WP_SLOTS.inst[WPIS_CLOSED_ITEM] != NULL && WP_SLOTS.inst[WPIS_CLOSED_ITEM]->model != NULL &&
#endif
						    WP_SLOTS.inst[WPIS_CLOSED_ITEM]->model->id != STATIC_KEY)
							MainFrame_RequestMaskHint(ADV_MASK_HINT_ID_NEED_MORE_TROPHIES, 0);
					}
				}
#undef AH_WP_TITLE

#ifdef CTR_AP
				{
					s32 apLevelID = warppadObj->levelID;
					// The lines under the name (A4-59): the stage 2 line first, then
					// AP BOXES LEFT. With both, the name and everything above it move
					// up one small line, as the garage panel moves its title; with one
					// line or none the layout is the old one.
					int apBoxesLeft = 0;
					char apStage2Line[64];
					int apStage2 = AP_PadStage2Line(apLevelID, apStage2Line, (int)sizeof apStage2Line);
					// A trophy-complete pad can deliberately stay raceable while this
					// destination still owns unchecked AP boxes (#232). Without an
					// explanation that looks like a pad which failed to advance. Show the
					// exact server-truth count below the title only in that transitional
					// state; before the trophy it is ordinary race content, and at zero
					// the line disappears as the pad advances normally.
					if (ap_content_plan_active())
						apBoxesLeft = AP_ContentBoxesLine(ap_content_plan_pad(apLevelID));
					// A6-25: a pad whose track is not installed keeps its grey look,
					// but standing on it says so and where to go. Entering still does
					// nothing. Such a pad reads Done in AP_PadState, so its stage 2
					// line is always AP_S2LINE_NONE. The message takes both small-line
					// slots; a stale AP BOXES LEFT count (files removed after the
					// trophy) yields to it.
					int apContentMissing = 0;
#ifdef CTR_CUSTOM_TRACKS
					if (ap_content_plan_active())
					{
						int apMissingPhys = ctr_cfg_warp_phys(apLevelID);
						const ctr_content_pad *apMissingPad = ap_content_plan_pad(apMissingPhys);
						apContentMissing = apMissingPad && apMissingPad->occupied && !AP_ContentPadReady(apMissingPhys);
					}
#endif
					int apLift = ap_pad_title_block_lift(apContentMissing ? 2 : (apStage2 != AP_S2LINE_NONE) + (apBoxesLeft > 0),
					                                     data.font_charPixHeight[FONT_SMALL]);
					int apPadFeedY = 120;
					const RECT *padView = &pushBuffer->rect;
					const int padX = padView->x + padView->w / 2;
					const int padBottom = padView->y + padView->h;
					const int requirementY = padBottom - 15 - apLift;
					int requirementWidth = padView->w - 160;
#ifdef CTR_CUSTOM_PACKAGES
					const char *credit = UI_TrackCredit(ap_content_plan_active() ? ctr_cfg_warp_phys(apLevelID) : apLevelID);
					// CN1: rows above the name lift by the height a wrapped custom name adds.
					int apTitleExtra = 0;
					if (apTitle != NULL && (credit || AH_WarpPad_CustomPadTitle(apLevelID)))
					{
						const int titleY = padBottom - apLift - 30 - (credit ? 11 : 0);
						const int titleWidth = AH_WarpPad_TextWidth(gGT, padX, titleY, requirementWidth);
						if (credit)
						{
							const int creditY = padBottom - apLift - 23;
							const int creditWidth = AH_WarpPad_TextWidth(gGT, padX, creditY, requirementWidth);
							requirementWidth = AH_WarpPad_TextWidth(gGT, padX, requirementY, requirementWidth);
							apTitleExtra = AH_WarpPad_DrawCustomTitle(apTitle, padX, titleY, titleWidth);
							UI_DrawTrackCredit(credit, padX, creditY, creditWidth, TEXT_MARQUEE);
						}
						else
						{
							apTitleExtra = AH_WarpPad_DrawCustomTitle(apTitle, padX, titleY, titleWidth);
						}
						if (apTitleExtra > 0)
						{
							// the name block's top; a feed line must not climb into it
							const int clearY = titleY - apTitleExtra - data.font_charPixHeight[FONT_SMALL] - 4;
							if (clearY < apPadFeedY) apPadFeedY = clearY;
						}
					}
					else
#endif
					if (apTitle != NULL)
						DecalFont_DrawLine((char *)apTitle, padX, padBottom - 30 - apLift, FONT_BIG, JUSTIFY_CENTER | ORANGE);

					// Pad Approach Hints (#124, ruling of 2026-07-20): the name is on
					// screen, so the pad hints its open checks (off by default).
					if (AH_HINT_STATE == 0)
						AP_PadApproachHints(apLevelID);

					// A4-59: what stage 2 asks for, in the A4-10 pad colours: green
					// met, red not met, grey when its races have nothing left. A long
					// line scrolls in the shared A4-44 box instead of running off.
					if (apContentMissing)
					{
						// A6-25: two lines in the unmet red, using the stage 2
						// and boxes rows. The pad stays closed until installed.
						DecalFont_DrawLineBox("TRACK NOT INSTALLED", padX, requirementY, requirementWidth, FONT_SMALL,
						                      JUSTIFY_CENTER | RED, TEXT_MARQUEE, TEXT_SLOT_PAD, NULL);
						DecalFont_DrawLineBox("OPTIONS > MODS", padX, padBottom - 15, padView->w - 160, FONT_SMALL,
						                      JUSTIFY_CENTER | RED, TEXT_MARQUEE, TEXT_SLOT_PAD_INSTALL, NULL);
					}
					else if (apStage2 != AP_S2LINE_NONE)
					{
						DecalFont_DrawLineBox(apStage2Line, padX, requirementY, requirementWidth, FONT_SMALL,
						                      JUSTIFY_CENTER | (apStage2 == AP_S2LINE_MET ? LIGHT_GREEN
						                                        : apStage2 == AP_S2LINE_DONE ? GRAY : RED),
						                      TEXT_MARQUEE, TEXT_SLOT_PAD, NULL);
					}

					if (apBoxesLeft > 0 && !apContentMissing)
					{
						char apBoxLine[32];
						snprintf(apBoxLine, sizeof apBoxLine, "AP BOXES LEFT: %d", apBoxesLeft);
						DecalFont_DrawLine(apBoxLine, padX, padBottom - 15, FONT_SMALL, (JUSTIFY_CENTER | ORANGE));
					}

					// Racer lock (#237). The pad's ITEM requirement already has a
					// display: the 3D digit and reward models floating in front of
					// the pad. A character lock had none, so a racer-locked pad was
					// indistinguishable from an open one until you drove in and were
					// refused. Draw the demanded racer here.
					//
					// ADDITIVE, never a replacement: this sits in the HUD layer while
					// the item requirement stays in world space, so a pad that wants
					// both a racer AND items shows both at once, which is exactly the
					// case that was previously unreadable.
					//
					// Keyed by PHYSICAL pad, because that is what carries the lock --
					// the same conversion every other requirement here uses.
					{
						int apLockPhys = ctr_cfg_warp_phys(apLevelID);
						int apLockRacer = ctr_cfg_racer_lock(apLockPhys);
						// With two lines under the name (A4-59) the racer line and
						// portrait move up with the name by apLift.

						if (apLockRacer >= 0)
						{
							int racerLift = apLift;
#ifdef CTR_CUSTOM_PACKAGES
							if (credit) racerLift += 11;
							racerLift += apTitleExtra;
#endif
							char apRacerLine[32];
							int apHave = AP_CharacterUnlocked(apLockRacer);
							short apCx = (short)padX;
							// The icon anchors at its TOP-LEFT and is up to ~32 high,
							// so its bottom lands near y + 32. The RACER text below
							// sits at h-45; h-82 keeps a clear gap. h-62 planted the
							// icon straight through the text (Deck field check,
							// 2026-08-17).
							short apCy = (short)(padBottom - 82 - racerLift);

#ifdef CTR_CUSTOM_PACKAGES
							if (credit || apTitleExtra > 0)
							{
								const int clearY = apCy - data.font_charPixHeight[FONT_SMALL] - 4;
								if (clearY < apPadFeedY) apPadFeedY = clearY;
							}
#endif
							// The credited pad uses the portrait's own width to
							// align it with the text.
							int centerPortrait = 0;
#ifdef CTR_CUSTOM_PACKAGES
							centerPortrait = credit != NULL;
#endif
							AP_CharSwap_DrawPortraitAt(apLockRacer, apCx, apCy, !apHave, centerPortrait);

							if (!apHave)
							{
								// The engine's own short name (name_LNG_short) mismatches
								// the AP log/feed spelling for several racers -- e.g.
								// PENGUIN vs PENTA, KOMODO.J vs JOE (#362). Prefer the
								// same alias the rest of the AP UI already uses; fall back
								// to the engine name only for a racer id it cannot place.
								const char *apRacerName = AP_ItemAliasRacerShortName(apLockRacer);
								if (apRacerName == NULL)
									apRacerName = GAME_LANGUAGE_STRINGS[data.MetaDataCharacters[apLockRacer].name_LNG_short];
								snprintf(apRacerLine, sizeof apRacerLine, "REQUIRES %s", apRacerName);
							}

							const char *racerLine = apHave ? "RACER READY" : apRacerLine;
							const int racerY = padBottom - 45 - racerLift;
#ifdef CTR_CUSTOM_PACKAGES
							if (credit)
							{
								const int racerWidth = AH_WarpPad_TextWidth(gGT, padX, racerY, padView->w - 160);
								DecalFont_DrawLineBox(racerLine, apCx, racerY, racerWidth, FONT_SMALL,
								                      JUSTIFY_CENTER | ORANGE, TEXT_MARQUEE, TEXT_SLOT_PAD_RACER, NULL);
							}
							else
#endif
							DecalFont_DrawLine((char *)racerLine, apCx, racerY, FONT_SMALL, (JUSTIFY_CENTER | ORANGE));
						}
					}
					AP_FeedHubPadTitle(apPadFeedY);
				}
#endif
			}
		}
	}

	// not near portal
	else
	{
		AH_WARP_NEAREST_ID = -1;
	}

	// if warppad is locked
	if (WP_SLOTS.inst[WPIS_CLOSED_1S] != 0)
	{
		struct Instance *closedItemInst;
#ifdef CTR_AP
		// An incomplete lock display must still block entry.
		if (WP_SLOTS.inst[WPIS_CLOSED_ITEM] == NULL || WP_SLOTS.inst[WPIS_CLOSED_ITEM]->model == NULL ||
		    (WP_SLOTS.inst[WPIS_CLOSED_10S] != NULL && WP_SLOTS.inst[WPIS_CLOSED_X] == NULL))
			return;
#endif
		angleCamToWarppad = ratan2(warppadInst->matrix.t[0] - GAME_TRACKER->pushBuffer[0].pos.x, warppadInst->matrix.t[2] - GAME_TRACKER->pushBuffer[0].pos.z);

		angleCamToWarppad = -angleCamToWarppad;


		if (WP_SLOTS.inst[WPIS_CLOSED_10S] != 0)
		{
			WP_SLOTS.inst[WPIS_CLOSED_ITEM]->matrix.t[0] =
			    warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_ITEM_WITH_TENS_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_ITEM]->matrix.t[2] =
			    warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_ITEM_WITH_TENS_OFFSET >> 0xC);

			WP_SLOTS.inst[WPIS_CLOSED_X]->matrix.t[0] =
			    warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_X_WITH_TENS_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_X]->matrix.t[2] =
			    warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_X_WITH_TENS_OFFSET >> 0xC);

			WP_SLOTS.inst[WPIS_CLOSED_10S]->matrix.t[0] = warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_TENS_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_10S]->matrix.t[2] = warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_TENS_OFFSET >> 0xC);

			WP_SLOTS.inst[WPIS_CLOSED_1S]->matrix.t[0] =
			    warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_ONES_WITH_TENS_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_1S]->matrix.t[2] =
			    warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_ONES_WITH_TENS_OFFSET >> 0xC);
		}
		else
		{
			WP_SLOTS.inst[WPIS_CLOSED_1S]->matrix.t[0] =
			    warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_SINGLE_DIGIT_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_1S]->matrix.t[2] =
			    warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_SINGLE_DIGIT_OFFSET >> 0xC);

			WP_SLOTS.inst[WPIS_CLOSED_ITEM]->matrix.t[0] =
			    warppadInst->matrix.t[0] + (MATH_Cos(angleCamToWarppad) * AH_WP_CLOSED_SINGLE_ITEM_OFFSET >> 0xC);
			WP_SLOTS.inst[WPIS_CLOSED_ITEM]->matrix.t[2] =
			    warppadInst->matrix.t[2] + (MATH_Sin(angleCamToWarppad) * AH_WP_CLOSED_SINGLE_ITEM_OFFSET >> 0xC);
		}

		warppadObj->spinRot_Prize.x = 0;
		warppadObj->spinRot_Prize.z = 0;

		warppadObj->spinRot_Prize.y += FPS_HALF(AH_WP_SPIN_PRIZE_STEP);

		ConvertRotToMatrix(&WP_SLOTS.inst[WPIS_CLOSED_ITEM]->matrix, &warppadObj->spinRot_Prize);
		closedItemInst = WP_SLOTS.inst[WPIS_CLOSED_ITEM];
		if (closedItemInst->model->id == STATIC_GEM)
		{
			s16 colorIndex = ((u32)GAME_TRACKER->timer / FPS_DOUBLE(60)) % 5;
#ifdef CTR_AP
			// AP: the gem icon here advertises this pad's gem REQUIREMENT. The
			// vanilla 5-colour cycle is right for a genuine AnyGem req (type 8),
			// but a specific-colour req (type 5) must pin ITS one colour -- the
			// cycle made a "1x Blue Gem" gate read as "any 1 gem" (live confusion,
			// 2026-07-15 playtest). Mirrors the relic-tier pin below; LInB recorded
			// the shown requirement's gem colour keyed by the physical pad.
			if (ctr_cfg_active())
			{
				int apReqGemC = AP_WarpReqGemColour(ctr_cfg_warp_phys(warppadObj->levelID));
				if (apReqGemC >= 0)
					colorIndex = apReqGemC; // specific colour -> fixed; negative keeps the cycle
			}
#endif
			closedItemInst->colorRGBA =
			    ((u32)AH_WARP_CUPS[colorIndex].color[0] << 20) | ((u32)AH_WARP_CUPS[colorIndex].color[1] << 12) | ((u32)AH_WARP_CUPS[colorIndex].color[2] << 4);
		}
		modelID = WP_SLOTS.inst[WPIS_CLOSED_ITEM]->model->id;
		if (modelID == STATIC_TROPHY)
			return;
		if (modelID == STATIC_KEY)
			Vector_SpecLightSpin3D(WP_SLOTS.inst[WPIS_CLOSED_ITEM], &warppadObj->spinRot_Prize, &warppadObj->lightDirGem);
		else if (modelID == STATIC_RELIC)
		{
#ifdef CTR_AP
			// AP: the relic icon here advertises this pad's relic REQUIREMENT. An
			// AnyRelic req (type 7) is met by ANY tier, but the icon is a single
			// Sapphire-blue relic reading as "sapphires only" -- so cycle the tint
			// through the 3 tiers every 2s (sapphire -> gold -> platinum) so it reads
			// as "any relic tier" (mirrors the gem-requirement colour cycle below).
			// A specific-tier req (schema-4 type 4) instead pins THAT tier's tint so
			// it stops lying about which tier is needed. LInB resolved which pad/stage
			// requirement is shown and recorded its tier keyed by the physical pad;
			// re-derive the physical pad from this destination-keyed thread and read it
			// back (negative = cycle). Tints match AP_WarpPadRewardTint's per-tier values.
			if (ctr_cfg_active())
			{
				static const u32 s_relicTierTint[3] = {0x020a5ff0, 0x0ffc6290, 0x0ebebf50};
				int relicTintTier = AP_WarpReqRelicTint(ctr_cfg_warp_phys(warppadObj->levelID));
				if (relicTintTier >= 0)
					closedItemInst->colorRGBA = s_relicTierTint[relicTintTier]; // specific tier -> fixed
				else
					closedItemInst->colorRGBA = s_relicTierTint[(GAME_TRACKER->timer / FPS_DOUBLE(0x3C)) % 3]; // AnyRelic -> cycle
			}
#endif
			Vector_SpecLightSpin3D(WP_SLOTS.inst[WPIS_CLOSED_ITEM], &warppadObj->spinRot_Prize, &warppadObj->lightDirRelic);
		}
		else if (modelID == STATIC_TOKEN)
		{
#ifdef CTR_AP
			// AP: the token icon here advertises this pad's token REQUIREMENT. The
			// closed-icon birth clamps non-cup pads to Red, so a specific-colour
			// token gate read as "1x Red Token" whatever its real colour (live
			// report 2026-07-16, issue #19: a 1x Purple gate shown red). Pin the
			// requirement's OWN colour (record >= 0); AnyToken (-1) cycles all 5
			// like AnyGem so it reads as "any token"; -2 (no resolved token req,
			// e.g. the vanilla cup rule) leaves the birth colour untouched.
			// Mirrors the gem-requirement pin above.
			if (ctr_cfg_active())
			{
				int apReqTokC = AP_WarpReqTokenColour(ctr_cfg_warp_phys(warppadObj->levelID));
				if (apReqTokC >= -1)
				{
					s16 colorIndex = (apReqTokC >= 0) ? apReqTokC : (s16)(((u32)GAME_TRACKER->timer / (u32)FPS_DOUBLE(60)) % 5);
					closedItemInst->colorRGBA = ((u32)AH_WARP_CUPS[colorIndex].color[0] << 20) | ((u32)AH_WARP_CUPS[colorIndex].color[1] << 12) |
					                            ((u32)AH_WARP_CUPS[colorIndex].color[2] << 4);
				}
			}
#endif
			Vector_SpecLightSpin3D(WP_SLOTS.inst[WPIS_CLOSED_ITEM], &warppadObj->spinRot_Prize, &warppadObj->lightDirToken);
		}
		else if (modelID == STATIC_GEM)
			Vector_SpecLightSpin3D(WP_SLOTS.inst[WPIS_CLOSED_ITEM], &warppadObj->spinRot_Prize, &warppadObj->lightDirGem);
		return;
	}

	// === Assume Unlocked ===

#ifdef CTR_AP
	// DONE (Warp-Pad State Model v2, state 5): hard-locked, always. Every check at
	// this pad's destination is done, so entry is blocked purely as UX (design #1)
	// -- it can never gate progression. Bail before the entire warp/load/glow path
	// below; the pad shows only its gray X (born in LInB) and never warps. A done
	// pad has CLOSED_1S == 0, so it fell through the locked-render path above to
	// reach here. Keyed off AP_PadState so it also hard-locks a pad that BECOMES
	// done live (its look updates on the next re-birth; the gate is honest now).
	// One generator row 6: a Done plan pad whose entry is still met opens for a
	// replay, its menu rows grey (ruled 2026-10-28).
	if (ctr_cfg_active() &&
	    AP_PadState(ctr_cfg_warp_phys(warppadObj->levelID), warppadObj->levelID) == 5 &&
	    !AP_PadReplayable(ctr_cfg_warp_phys(warppadObj->levelID), warppadObj->levelID))
	{
		return;
	}

	if (apEntryRefusedDest == warppadObj->levelID && warppadObj->boolEnteredWarppad == 0)
	{
		if (dist > AH_WP_WARP_TRIGGER_DIST_SQ)
			apEntryRefusedDest = -1; // left the pad: entry re-arms
		else
			goto WarpPad_AnimateOpen;
	}
#endif

	if ((dist > AH_WP_WARP_TRIGGER_DIST_SQ) && (warppadObj->boolEnteredWarppad == 0))
	{
		goto WarpPad_AnimateOpen;
	}

	// NOTE(aalhendi): This setup repeats every close/warping frame before the
	// transition/load gate.
	LOAD_Robots1P(GAME_CHARACTER_IDS[0]);

	// Track speed champion.
#ifdef CTR_AP
	// Destination 110 races on host level 13; there is no row 110.
	champLevel = warppadObj->levelID;
	// A content-plan pad has its retail track's champion, or none (-1).
	if (ap_content_plan_active())
	{
		const ctr_content_pad *pad = ap_content_plan_pad(warppadObj->levelID);
		champLevel = (pad && pad->retail_id >= 0) ? pad->retail_id : -1;
	}
	champID = (champLevel >= 0) ? AH_WarpPad_Champion(champLevel) : -1;
#else
	champLevel = warppadObj->levelID;
	champID = AH_WarpPad_Champion(champLevel);
#endif

	// If Speed Champion is on the track (Crash-Pura)
	// and is not the same characterID as this driver
#ifdef CTR_AP
	if ((champID >= 0 && champID < AH_WP_RACER_SLOT_COUNT) && (champID != GAME_CHARACTER_IDS[driver->driverID]))
#else
	if ((champID < AH_WP_RACER_SLOT_COUNT) && (champID != GAME_CHARACTER_IDS[driver->driverID]))
#endif
	{
		champSlot = 0;
		// set everyone to spawn in order
		for (i = 1; i < AH_WP_RACER_SLOT_COUNT; i++)
		{
			if (AH_WarpPad_Champion(champLevel) == GAME_CHARACTER_IDS[i])
			{
				champSlot = i;
				AH_KART_SPAWN_ORDER[i] = 0;
			}

			else if (i == 7)
			{
				AH_KART_SPAWN_ORDER[AH_WP_RACER_SLOT_COUNT - 1] = champSlot;
			}

			else
			{
				AH_KART_SPAWN_ORDER[i] = i;
			}
		}
	}

	// Speed Champion is invalid
	else
	{
		i = 1;
		do
		{
			randKartSpawn[i] = i;
			i++;
		} while (i < AH_WP_RACER_SLOT_COUNT);

		for (i = 0; i < AH_WP_RACER_SLOT_COUNT - 1; i++)
		{
			rng1 = RngDeadCoed(&AH_ADVENTURE_RNG);

			rng2 = (rng1 & 0xfff) % (AH_WP_RACER_SLOT_COUNT - 1 - i) + 1;
			AH_KART_SPAWN_ORDER[(s32)randKartSpawn[rng2]] = (u8)i;

			while (rng2 < AH_WP_RACER_SLOT_COUNT - 1)
			{
				randKartSpawn[rng2] = randKartSpawn[rng2 + 1];
				rng2++;
			}
		}
	}

	// spawn P1 in the back
	AH_KART_SPAWN_ORDER[0] = 7;

	// if flag is on-screen, loading has already been finalized
	if (RaceFlag_IsTransitioning())
	{
		goto WarpPad_AnimateOpen;
	}


	levelID = warppadObj->levelID;

#ifdef CTR_AP
	// AP Phase 2 STRETCH: under warp-pad DESTINATION shuffle, warppadObj->levelID
	// is the REMAPPED track this pad LOADS, but the per-pad unlock REQUIREMENT was
	// keyed by the PHYSICAL pad LevelID (the apworld keys warp_pad_unlock by
	// physical pad). Recover the physical pad id for the unlock-requirement gate
	// below while keeping local `levelID` (= destination) for the actual track
	// load. ctr_cfg_warp_phys is identity-safe: returns its input unchanged when
	// slot_data is inactive or the map is identity, so this is a no-op pre-shuffle.
	int physLevelID = ctr_cfg_warp_phys(levelID);

#ifdef CTR_CUSTOM_TRACKS
	if (ap_content_plan_active())
	{
		const ctr_content_pad *pad = ap_content_plan_pad(physLevelID);
		int host, mode = AP_CONTENT_MODE_TROPHY;
		if (!pad || !pad->occupied || !AP_ContentPadReady(physLevelID) ||
		    !AP_ContentPadOpen(pad)) goto WarpPad_AnimateOpen;
		// Closed again after the first race, stage 2 not met (one generator
		// row 6). The pad is born closed; this is the backstop for the stale
		// frames before its re-birth. Inert, never a capture.
		if (!warppadObj->boolEnteredWarppad && AP_PadState(physLevelID, levelID) == 3 &&
		    !AP_PadReplayable(physLevelID, levelID))
			goto WarpPad_AnimateOpen;
		if (!warppadObj->boolEnteredWarppad) AH_WarpPad_WarpCapture(gGT);
		warppadObj->boolEnteredWarppad = 1;
		if (warppadObj->framesWarping < 0x400) warppadObj->framesWarping++;
		driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;
		if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES)) goto WarpPad_AnimateOpen;
		if (!pad->crystal && !pad->cup)
		{
			// The race type menu (#208, `race_type_selector`).
			if (warppadObj->framesWarping == FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
			{
				ap_rs_rows apRsRows;
				int apRsMode;
				int apTlMode = AP_TrackerLaunchTakeMode(physLevelID, levelID);
				AP_ContentMenuRows(pad, &apRsRows);
				// The Options row over the seed's value, read now (decision 15).
				apRsMode = AP_RaceSelectorDecide(&apRsRows, AP_RaceTypeSelectorSetting());
				// #375: a tracker start already chose its row from the same
				// gates; it answers this menu if the pad still offers that
				// row, else the pad releases the kart.
				if (apTlMode == -2)
					apRsMode = AP_RS_NO_ROUTE; // the gate closed during the warp
				else if (apTlMode >= 0)
				{
					apRsMode = AP_TLModeOffered(apRsRows.mode, apRsRows.count, apTlMode) ? apTlMode : AP_RS_NO_ROUTE;
					if (apRsMode < 0)
						AP_LogLine("[AP TRACKER] start dropped (mode not offered by the pad)\n");
				}
				AP_ContentLogMenu(pad, &apRsRows, apRsMode);
				if (apRsMode == AP_RS_OPEN_MENU)
				{
					AH_WarpPad_RaceTypeRows(&apRsRows);
					apRaceTypeChoice = -2;
					RECTMENU_Show(&apRaceTypeMenu);
				}
				else
					apRaceTypeChoice = apRsMode < 0 ? -1 : apRsMode;
			}
			if (apRaceTypeChoice == -2)
				goto WarpPad_TrophyAnimateOnly;
			mode = apRaceTypeChoice;
			RECTMENU_APSetReplayRows(0, 0);
			// Cancel, or no row at all: release the kart and do not grab it
			// again until it leaves the pad, so the menu does not reopen at once.
			if (mode < 0)
			{
				apRaceTypeChoice = -2;
				goto WarpPad_RefuseEntry;
			}
			// Decision 16: Aku Aku's first-time CTR Challenge and Relic Race
			// hints, as the retail token/relic menu shows them. The choice stays
			// latched while he speaks; MainFrame_RequestMaskHint returns at once
			// when the Skip Mask Hints option is on.
			if (mode == AP_RS_CTR || mode == AP_RS_RELIC)
			{
				int apHint = mode == AP_RS_CTR ? ADV_MASK_HINT_ID_CTR_TOKEN_CHALLENGE
				                               : ADV_MASK_HINT_ID_RELIC_CHALLENGE;
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_FIRST_HINT + apHint) == 0)
					MainFrame_RequestMaskHint(apHint, 1);
				if ((AH_MaskHint_boolCanSpawn() & 0xffff) == 0)
					goto WarpPad_TrophyAnimateOnly;
			}
			apRaceTypeChoice = -2;
		}
		else if (!pad->crystal)
			mode = pad->modes[0];
		host = AP_ContentPreparePad(physLevelID, mode);
		if (host < 0)
		{
			warppadObj->boolEnteredWarppad = 0; warppadObj->framesWarping = 0;
			AH_WarpPad_WarpRestore(gGT);
			driver->funcPtrs[DRIVER_FUNC_INIT] = VehPhysProc_Driving_Init;
			goto WarpPad_AnimateOpen;
		}
		gGT->gameMode1 &= ~(ADVENTURE_CUP | ADVENTURE_BOSS | RELIC_RACE | CRYSTAL_CHALLENGE | ARCADE_MODE);
		gGT->gameMode2 &= ~(TOKEN_RACE | CUP_ANY_KIND);
		GAME_ADD_CONFIG_0 &= ~(ADVENTURE_CUP | ADVENTURE_BOSS | RELIC_RACE | CRYSTAL_CHALLENGE | ARCADE_MODE);
		GAME_REMOVE_CONFIG_0 |= ADVENTURE_CUP | ADVENTURE_BOSS | RELIC_RACE | CRYSTAL_CHALLENGE | ARCADE_MODE;
		sdata->Loading.OnBegin.AddBitsConfig8 &= ~(TOKEN_RACE | CUP_ANY_KIND | SPAWN_AT_BOSS);
		sdata->Loading.OnBegin.RemBitsConfig8 |= TOKEN_RACE | CUP_ANY_KIND | SPAWN_AT_BOSS;
		if (pad->crystal)
		{
			gGT->gameMode1 |= CRYSTAL_CHALLENGE;
			GAME_ADD_CONFIG_0 |= CRYSTAL_CHALLENGE;
			GAME_REMOVE_CONFIG_0 &= ~CRYSTAL_CHALLENGE;
			gGT->originalEventTime = pad->time_limit_ticks;
		}
		else if (mode == AP_CONTENT_MODE_CTR)
		{
			gGT->gameMode2 |= TOKEN_RACE;
			sdata->Loading.OnBegin.AddBitsConfig8 |= TOKEN_RACE;
			sdata->Loading.OnBegin.RemBitsConfig8 &= ~TOKEN_RACE;
		}
		else if (mode == AP_CONTENT_MODE_RELIC)
		{
			gGT->gameMode1 |= RELIC_RACE;
			GAME_ADD_CONFIG_0 |= RELIC_RACE;
			GAME_REMOVE_CONFIG_0 &= ~RELIC_RACE;
		}
		gGT->numLaps = (char)ap_content_mode_laps(pad, mode);
		// A content-plan cup (#133 PR 5) runs on the Adventure Cup machinery:
		// engine cup 0 (never the Purple Cup's boss field), its legs and laps
		// from the plan through the cup race context, its Win paid on points
		// (UI_CupStandings.c, AP_ContentCupFinish).
		if (pad->cup)
		{
			GAME_ADD_CONFIG_0 |= ADVENTURE_CUP;
			GAME_REMOVE_CONFIG_0 &= ~ADVENTURE_CUP;
			gGT->cup.cupID = 0;
			gGT->cup.trackIndex = 0;
			for (i = 0; i < 8; i++)
				gGT->cup.points[i] = 0;
			AP_HitCupSnapshotBegin(gGT->cup.cupID);
			AP_CupEnterFromHub(gGT->levelID);
			AP_ContentCupEnter();
			gGT->numLaps = (char)pad->legs[0].laps;
		}
		levelID = host;
		goto WarpPad_RequestLoad;
	}
#endif

#endif


	// gem cups
	if (levelID >= AH_WP_ID_FIRST_GEM_CUP)
	{
		warppadObj->boolEnteredWarppad = 1;
		warppadObj->framesWarping++;
		driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;
		if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
		{
			goto WarpPad_AnimateOpen;
		}

		GAME_ADD_CONFIG_0 |= ADVENTURE_CUP;

		gGT->cup.cupID = levelID - AH_WP_ID_FIRST_GEM_CUP;
		gGT->cup.trackIndex = 0;
		for (i = 0; i < AH_WP_RACER_SLOT_COUNT; i++)
		{
			gGT->cup.points[i] = 0;
		}

#ifdef CTR_CUSTOM_TRACKS
		// Baby T Park event destination (ruled 2026-08-28). When the loader is
		// armed and the feature is on, this cup's destination stops being four
		// retail legs and becomes ONE race on the custom track: 7 laps, AI on
		// (MainInit_Drivers still spawns the cup's bots because ADVENTURE_CUP
		// stays set), and the Purple Gem awarded through the cup's own award
		// path in UI_CupStandings.
		//
		// ADVENTURE_CUP is deliberately left SET. Clearing it to get plain-race
		// behaviour would route the results screen to the trophy branch in
		// game/222.c, which awards ADV_REWARD_FIRST_TROPHY for the levelID -- the
		// wrong progress bit, the wrong AP location and a trophy on the podium.
		// The gem only exists on the cup path, so the cup path is what we keep;
		// the single race is expressed purely as "this cup has one leg", which
		// is the fork in UI_CupStandings.c reading this same predicate.
		//
		// numLaps is written after the AP one-lap block above so the event's
		// ruled lap count wins over the one_lap_cups QoL option on a seed that
		// has both. gGT->numLaps is a char and the policy refuses anything
		// outside 1..7, so this cannot truncate.
		if (CustomTrack_CupRaceRedirectActive(gGT->cup.cupID, (gGT->gameMode2 & CUP_ANY_KIND) == 0))
		{
			gGT->numLaps = (char)CustomTrack_CupRaceLaps(gGT->cup.cupID, 1);
			levelID = CustomTrack_CupRaceLevelID(gGT->cup.cupID, 1);
			goto WarpPad_RequestLoad;
		}
#endif

		levelID = AH_WARP_CUP_TRACKS[4 * gGT->cup.cupID];
		goto WarpPad_RequestLoad;
	}

	// Slide Col or Turbo Track
	if (((u16)(levelID - AH_WP_ID_SLIDE_COLISEUM)) < 2)
	{
		warppadObj->boolEnteredWarppad = 1;
		warppadObj->framesWarping++;
		driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;
		if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
		{
			goto WarpPad_AnimateOpen;
		}

			GAME_ADD_CONFIG_0 |= RELIC_RACE;
		goto WarpPad_RequestLoad;
	}

	// Battle Tracks
	if ((((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2) || (levelID == AH_WP_ID_SKULL_ROCK) || (levelID == AH_WP_ID_ROCKY_ROAD))
	{
		warppadObj->boolEnteredWarppad = 1;
		warppadObj->framesWarping++;
		driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;
		if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
		{
			goto WarpPad_AnimateOpen;
		}

		GAME_ADD_CONFIG_0 |= CRYSTAL_CHALLENGE;

		// Dont have hint "collect every crystal"
		if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_HINT_COLLECT_EVERY_CRYSTAL) == 0)
		{
			MainFrame_RequestMaskHint(ADV_MASK_HINT_ID_COLLECT_EVERY_CRYSTAL, 1);
		}

		// if can't spawn aku cause he's already here,
		// quit function, wait till he's done to start race
		i = AH_MaskHint_boolCanSpawn();
		if ((i & 0xffff) == 0)
		{
			goto WarpPad_AnimateOpen;
		}

		gGT->originalEventTime = AH_WARP_BATTLE_TIMES[levelID - AH_WP_ID_FIRST_BATTLE_TRACK];
		goto WarpPad_RequestLoad;
	}

	if (levelID < AH_WP_ID_SLIDE_COLISEUM)
	{
		if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_TROPHY) != 0)
		{
			// Token/relic selection is unlocked by the hub's key requirement.
			if (gGT->currAdvProfile.numKeys >= AH_HUB_REQUIRED_KEYS[AH_LEVEL_METADATA[levelID].hubID])
			{

				if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
				{
					goto WarpPad_TrophyAnimateOnly;
				}

				int apHitHandled = 0;

				// if never opened
				if (!apHitHandled && AH_WARP_MENU_OPENED == 0)
				{
					if ((gGT->gameMode1 & ADVENTURE_ARENA) != 0)
					{
						{
							AH_WARP_MENU.rowSelected = (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_CTR_TOKEN) != 0);

							RECTMENU_Show(&AH_WARP_MENU);
						}

						// now opened
						AH_WARP_MENU_OPENED = 1;
					}
				}

				// if opened, but not closed yet
				if ((RECTMENU_BoolHidden(&AH_WARP_MENU) & 0xffff) == 0)
				{
					goto WarpPad_TrophyAnimateOnly;
				}

				// Relic Hint
				i = ADV_MASK_HINT_ID_RELIC_CHALLENGE;

				// CTR Token Hint
				if ((gGT->gameMode2 & TOKEN_RACE) != 0)
				{
					i = ADV_MASK_HINT_ID_CTR_TOKEN_CHALLENGE;
				}

				// if hint is locked
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_FIRST_HINT + i) == 0)
				{
					MainFrame_RequestMaskHint(i, 1);
				}

				// if can't spawn aku cause he's already here,
				// quit function, wait till he's done to start race
				i = AH_MaskHint_boolCanSpawn();
				if ((i & 0xffff) == 0)
				{
					goto WarpPad_TrophyAnimateOnly;
				}

				// reset for future gameplay
				AH_WARP_MENU_OPENED = 0;
				warppadObj->boolEnteredWarppad = 0;

				// Rem Adventure Arena
				GAME_REMOVE_CONFIG_0 |= ADVENTURE_ARENA;

				MainRaceTrack_RequestLoad(levelID);
				goto WarpPad_TrophyAnimateOnly;
			}
		}
	}

	if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_TROPHY) != 0)
	{
		i = AH_LEVEL_METADATA[levelID].hubID + ADV_REWARD_BOSS_KEY_HUB_ID_BASE;

		if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i) == 0)
		{
			goto WarpPad_AnimateOpen;
		}
	}

	warppadObj->boolEnteredWarppad = 1;
	warppadObj->framesWarping++;
	driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;
	if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_WARP_LOAD_FRAMES))
	{
		goto WarpPad_AnimateOpen;
	}

WarpPad_RequestLoad:

	// Rem Adventure Arena
	GAME_REMOVE_CONFIG_0 |= ADVENTURE_ARENA;

#ifdef CTR_AP
	// Racer lock enforcement: seat the demanded racer before the load reads
	// characterIDs[0], so the destination (trophy race, relic/trial, crystal
	// challenge or cup) births the racer the lock names. Keyed by PHYSICAL
	// pad, the same key the unlock gate uses (and the racer-lock portrait
	// display, PR #262, once both land). The hub-return restore
	// lives in AP_OnFrame's levelID-transition watcher (ap_hooks.c), the same
	// home as the one-lap-cup restore.
	AP_RacerLock_ForceForWarp(physLevelID);
#endif

	MainRaceTrack_RequestLoad(levelID);
	goto WarpPad_AnimateOpen;

#ifdef CTR_AP
	// Entry fail-safe (2026-10-09). An open pad whose entry route found nothing
	// to load must not keep the kart in the warp: AnimateOpen alone leaves
	// boolEnteredWarppad set and the warp init installed, so the same decision
	// repeats every frame and the kart spins in the beam forever. Undo the warp
	// the way the Hit chooser cancel does, then latch the pad until the kart
	// leaves it so the release is not undone the next frame.
WarpPad_RefuseEntry:
	AP_TrackerLaunchDrop(AP_TL_DROP_REFUSED); // #375: no-op without a tracker start
	RECTMENU_Hide(&AH_WARP_MENU);
	AH_WARP_MENU_OPENED = 0;
	warppadObj->boolEnteredWarppad = 0;
	warppadObj->framesWarping = 0;
	AH_WarpPad_WarpRestore(gGT);
	driver->funcPtrs[DRIVER_FUNC_INIT] = VehPhysProc_Driving_Init;
	apEntryRefusedDest = warppadObj->levelID;
	AP_PadLogEntryRefused(ctr_cfg_warp_phys(warppadObj->levelID), warppadObj->levelID);
	goto WarpPad_AnimateOpen;
#endif

WarpPad_TrophyAnimateOnly:

	if (warppadObj->framesWarping < FPS_DOUBLE(AH_WP_TROPHY_PORTAL_HOLD_FRAMES))
	{
		warppadObj->framesWarping++;
	}

	warppadObj->boolEnteredWarppad = 1;

	driver->funcPtrs[DRIVER_FUNC_INIT] = VehStuckProc_Warp_Init;

WarpPad_AnimateOpen:

	if ((WP_SLOTS.inst[WPIS_OPEN_BEAM] != 0) &&
	    ((!CTR_NATIVE_60FPS_ACTIVE && ((GAME_TRACKER->timer & 1) != 0)) || (CTR_NATIVE_60FPS_ACTIVE && ((GAME_TRACKER->timer & 3) == 3))))
	{
		s32 beamRng;
		warppadObj->spinRot_Beam.x = 0;
		// Randomized beam rotation advances only on odd frames.
		beamRng = MixRNG_Scramble();
		warppadObj->spinRot_Beam.z = 0;
		warppadObj->spinRot_Beam.y += ((beamRng >> 3) % 6 + 1) * AH_WP_SPIN_BEAM_STEP;

		ConvertRotToMatrix(&WP_SLOTS.inst[WPIS_OPEN_BEAM]->matrix, &warppadObj->spinRot_Beam);
#ifdef CTR_AP
		// the state beam's subtractive copy turns with it (ap_pad_colour.h)
		{
			struct Instance *apFilter = AH_WarpPad_ApFilterOf(t);
			struct Instance *apBeam = WP_SLOTS.inst[WPIS_OPEN_BEAM];
			// after a savestate restore the copies may be stale
			if (apBeam->model != GAME_TRACKER->modelPtr[STATIC_BEAM] || apFilter != 0)
				AH_WarpPad_ApRefreshCopies(GAME_TRACKER);
			if (apFilter != 0)
			{
				apFilter->flags &= ~HIDE_MODEL;
				ConvertRotToMatrix(&apFilter->matrix, &warppadObj->spinRot_Beam);
			}
		}
#endif
	}

	i = 0;


	for (; i < AH_WP_WISP_COUNT; i++)
	{
		wispRiseRate = FPS_HALF(i * AH_WP_WISP_RISE_RATE_STEP + AH_WP_WISP_RISE_RATE);

		if (WP_SLOTS.visuals.rings[i] != 0)
		{
			wispMaxHeight = AH_WP_WISP_FAR_MAX_HEIGHT;

			// if close to this warppad
			if (AH_WARP_NEAREST_ID != -1)
			{
				wispMaxHeight = AH_WP_WISP_NEAR_MAX_HEIGHT;
			}

			warppadObj->spinRot_Wisp[i].x = 0;
			warppadObj->spinRot_Wisp[i].z = 0;

			warppadObj->spinRot_Wisp[i].y += FPS_HALF(AH_WP_SPIN_WISP_STEP);

			ConvertRotToMatrix(&WP_SLOTS.visuals.rings[i]->matrix,
			                   (SVec3 *)&warppadObj->spinRot_Wisp[i]);

			// if height hasn't reached max height
			if (WP_SLOTS.visuals.rings[i]->matrix.t[1] < (warppadInst->matrix.t[1] + wispMaxHeight))
			{
				WP_SLOTS.visuals.rings[i]->matrix.t[1] += wispRiseRate;

				// if height hasn't reached 4x RiseRate,
				// first 4 frames of rising
				if (WP_SLOTS.visuals.rings[i]->matrix.t[1] < (warppadInst->matrix.t[1] + wispRiseRate * FPS_DOUBLE(AH_WP_WISP_FIRST_FRAMES)))
				{
					// reduce transparency
					WP_SLOTS.visuals.rings[i]->alphaScale -= FPS_HALF(AH_WP_WISP_FADE_IN_STEP);
				}

				// after first 4 frames
				else
				{
					// add transparency as the wisp spirals upward (~0x60  per frame)
					WP_SLOTS.visuals.rings[i]->alphaScale += AH_WP_WISP_FADE_OUT_RANGE / (wispMaxHeight / wispRiseRate);
				}
			}

			// eached max height
			else
			{
				// reset height
				WP_SLOTS.visuals.rings[i]->matrix.t[1] = warppadInst->matrix.t[1];

				// full transparency
				WP_SLOTS.visuals.rings[i]->alphaScale = AH_WP_FULL_ALPHA;

				rng1 = MixRNG_Scramble() >> 3;

				resetQuotient = rng1;
				if (rng1 < 0)
				{
					resetQuotient = rng1 + 0xfff;
				}

				warppadObj->spinRot_Wisp[i].y = rng1 + (resetQuotient >> 0xc) * -AH_WP_FULL_ALPHA;
			}
		}
	}

	warppadObj->spinRot_Prize.y += FPS_HALF(AH_WP_SPIN_PRIZE_REWARD_STEP);


	if (dist > AH_WP_REWARD_FADE_DIST_SQ)
	{
		s32 fadeDistance = dist - AH_WP_REWARD_FADE_DIST_SQ;
		if (fadeDistance > AH_WP_REWARD_FADE_DIST_SQ)
			fadeDistance = AH_WP_REWARD_FADE_DIST_SQ;
		rewardScale = (CTR_MipsMulLo(AH_WP_REWARD_FADE_DIST_SQ - fadeDistance, 256)) / AH_WP_REWARD_FADE_DIST_SQ;
	}

#ifdef CTR_AP
	// ── AP GLOW PASS (checked-state driven, decoupled from modelIndex) ──
	// Each frame, decide WHICH AP reward each of the 3 prize slots advertises,
	// purely from the DESTINATION's still-UNCHECKED locations on the server. This is
	// the SOLE authority for AP-glow content: it reads neither modelIndex nor
	// CHECK_ADV_BIT.
	//
	// Dispatch on the pad's DESTINATION, not its physical class: `levelID` here is
	// warppadObj->levelID, which LInB set to ctr_cfg_warp_dest(physical). ONE helper,
	// AP_PadUncollectedBits, enumerates the still-unchecked AP reward locations for
	// ANY destination category -- race 0..15 (up to 5 tiers, cycled 3 at a time),
	// trial 16/17 (up to 3 relic Time-Trial tiers, plus the Trophy and CTR
	// Challenge pseudo-bits the glow enumerator adds, #343), arena 18/19/21/23 (1 crystal),
	// cup 100..104 (1 gem). LInB now births 3 prize slots for EVERY one of these pad
	// classes, so the instances exist regardless of what the destination hosts: a
	// trial/arena/cup pad hosting a race fills all 3; an identity arena/cup fills
	// slot 0 and hides slots 1/2. A destination outside every AP category keeps
	// apUncN = -1 -> vanilla glow untouched.
	//   - n uncollected, n>3 : cycle a 3-wide window every 2s (0x3C frames) so the
	//                          slots rotate through every uncollected reward.
	//   - n in 1..3          : slot i shows uncollected[i]; extra slots hidden.
	//   - n == 0             : all three slots hidden (everything checked).
	// The slot LAYOUT itself is AP_PadGlowSlots' call (issue #59): the rules just
	// above are its one_pile mode, the default and the only mode a seed without
	// ctr_options.warp_pad_item_display can ask for. by_reward_type instead pins
	// one reward type per slot (trophy + rungs / relics / token-gem-crystal) and
	// rotates within the type on the same 2s tick. Either way this pass yields the
	// same thing -- one bit per slot, or -1 -- so everything below is untouched.
	// A slot turned off here is force-hidden (HIDE_MODEL) AND skipped by the spin
	// loop below, so a hidden slot neither renders nor mis-scales.
	// Display enumerator buffer (AP_PAD_DISPLAY_BITS_MAX, ap_hooks.h). Worst case
	// is a CUP destination: 1 gem + per leg track 5 podium rungs, 15 item boxes
	// and 1 Wumpa (4 * 21) = 85; a race or trial destination is at most 32. Since
	// 2026-09-30 the pad lists EVERY open location behind it, boxes, letters and
	// Wumpa included, so the buffer is sized by a static assert in ap_hooks.c
	// rather than by hand. Rungs joined the glow cycle 2026-07-15; cup-pad leg
	// aggregation landed with the #9 5-rung rework.
	int apUncBits[AP_PAD_DISPLAY_BITS_MAX];
	int apUncN = -1;     // -1 = "not an AP glow destination" -> leave vanilla glow alone
	int apSlotBit[3] = {-1, -1, -1}; // per-slot advertised bit, or -1 = hide slot
	int apNeutral = 0;   // #459: slot 0 shows the neutral AP marker, the rest hide
	if (ap_content_plan_active() &&
	    ((levelID >= 0 && levelID < AH_WP_ID_SLIDE_COLISEUM) ||       // race 0..15
	    (levelID == AH_WP_ID_SLIDE_COLISEUM) || (levelID == AH_WP_ID_TURBO_TRACK) || // trial 16/17
	    (((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2) || (levelID == AH_WP_ID_SKULL_ROCK) || (levelID == AH_WP_ID_ROCKY_ROAD) || // arena
	    (((u16)(levelID - AH_WP_ID_FIRST_GEM_CUP)) < 5) ||                 // cup 100..104
	    (levelID == AP_CORTEX_DEST)))                             // Cortex Vortex 110
	{
		apUncN = AP_PadUncollectedDisplayBits(warppadObj->levelID, apUncBits,
		                                   (int)(sizeof apUncBits / sizeof apUncBits[0]));
		// Spoiler Items (#459): until Warp Pad Preview arrives, the real rewards
		// are held back. A pad with any open location left shows one neutral
		// Archipelago marker in slot 0; a finished pad shows nothing (#459
		// ruling, 2026-10-28). Only the draw is gated: AP_PadState, the counters and the
		// entry gate are untouched.
		apNeutral = AP_Spoiler_PadNeutralMarker(AP_SpoilerPadPreviewShown(), apUncN,
		                                        AP_WarpPadNeutralMarkerReady());
		apUncN = AP_Spoiler_PadDisplayCount(AP_SpoilerPadPreviewShown(), apUncN);
		if (apUncN > 0)
			AP_PadGlowSlots(apUncBits, apUncN, (int)(gGT->timer / FPS_DOUBLE(0x3C)), apSlotBit);
		// apUncN == 0 -> all apSlotBit stay -1 (hide everything: all checked).
	}
#endif

	for (i = 0; i < AH_WP_REWARD_INSTANCE_COUNT; i++)
	{
		warppadObj->spinRot_Prize.z = AH_WP_PRIZE_TILT_Z;

		if (WP_SLOTS.visuals.prizes[i] != 0)
		{
			s32 prizeModel;
#ifdef CTR_AP
			// Apply the AP slot decision before spinning/scaling this instance.
			if (apUncN >= 0)
			{
				struct Instance *apPrize = WP_SLOTS.visuals.prizes[i];
				if (apSlotBit[i] < 0 && !(apNeutral && i == 0 && AP_WarpPadShowNeutralMarker(apPrize)))
				{
					// Nothing to advertise in this slot -> force-hide and skip the
					// spin/scale entirely so it neither renders nor mutates.
					apPrize->flags |= HIDE_MODEL;
					warppadObj->thirds[i] += FPS_HALF(AH_WP_REWARD_PHASE_STEP);
					warppadObj->spinRot_Rewards.y += FPS_HALF(AH_WP_SPIN_REWARD_RING_STEP);
					continue;
				}

				// Swap this slot to the advertised reward's model + tint (the neutral
				// marker above has no bit and skips this). Model-
				// pointer reassignment is a native pattern; SpinRewards/scale below
				// read the new model->id. Unscouted / unresolved / no marker model ->
				// AP_WarpPadRewardModel returns -1; we keep the existing model then.
				if (apSlotBit[i] >= 0)
				{
					int apModel = AP_WarpPadRewardModel(apSlotBit[i]);
					// #212: another CTR player's OG reward keeps its own model and is
					// made TRANSLUCENT instead. Resolved from the SAME scout as the
					// model above, so model and treatment cannot disagree about a slot.
					int apGhost = AP_WarpPadRewardGhost(apSlotBit[i]);
					int apTint;
					// #222: captured before the swap so the animation transition at the
					// end of this block can tell an entry into the fruit (reset) from a
					// swap away from it (clear).
					int apOldModelID = (apPrize->model != 0) ? apPrize->model->id : -1;
					if (apModel >= 0 && gGT->modelPtr[apModel] != 0)
						apPrize->model = gGT->modelPtr[apModel];

					// Re-derive colour + flags from the (possibly reassigned) model id.
					// The 3 slots are BORN as trophy/relic/token placeholders
					// (s_warpPadRewardModelIDs): the relic slot pre-tinted blue, the
					// token slot pre-tinted its group colour, the trophy slot untinted
					// (colorRGBA 0). When _ThTick swaps a slot to a different reward
					// model, that stale placeholder colour would BLEED -- e.g. a trophy
					// landing in the relic slot renders BLUE. Reset colour per FINAL
					// model so OWN items always show their natural colour; only an
					// Archipelago-logo MARKER is recoloured, by AP classification or by
					// the seed's one uniform surprise colour (#212).
					// Flags reset per FINAL model: clear DRAW_TRANSPARENT,
					// USE_SPECULAR_LIGHT and GHOST_DRAW_TRANSPARENT up front so each case
					// re-adds only what its model needs. STATIC_TROPHY (the default case)
					// must render WITHOUT specular -- vanilla trophies are unlit and
					// SpinRewards deliberately skips the light-spin for STATIC_TROPHY (no
					// lightDir). Without this clear, a slot BORN as the relic/token
					// placeholder (specular set at birth) or one that just cycled through
					// a relic/token/gem/key keeps USE_SPECULAR_LIGHT when it becomes a
					// trophy -> a specular trophy whose light is never spun renders solid
					// BLACK (the specular sibling of the black-key bug).
					// GHOST_DRAW_TRANSPARENT (0x60000) carries a bit the other two do NOT
					// (0x40000), and the prim/setup writer is chosen from flag bits 16-18
					// as one 3-bit index (RenderBucket_QueueExecute.c:783). Leaving that
					// bit set would strand a slot on the ghost writer for the rest of its
					// life once it had shown one peer reward, so it clears with the rest.
					apPrize->flags &= ~(DRAW_TRANSPARENT | USE_SPECULAR_LIGHT | GHOST_DRAW_TRANSPARENT);
					// alphaScale is reset for the same reason as the flags: only
					// the untextured AP marker (#124) uses it, and a slot that
					// cycles off the marker onto a trophy would otherwise keep a
					// non-zero alpha and get its colours lerped toward the
					// trophy's colorRGBA of 0 -- i.e. a BLACK trophy, the same
					// bug family as the black key and the specular trophy above.
					// 0 is what INSTANCE_Birth gives these instances (INSTANCE.c:40),
					// so this restores the born value rather than inventing one.
					apPrize->alphaScale = 0;
					switch (apPrize->model->id)
					{
					case STATIC_RELIC:
						apPrize->colorRGBA = 0x20a5ff0; // vanilla relic blue
						apTint = AP_WarpPadRewardTint(apSlotBit[i]);
						if (apTint)
							apPrize->colorRGBA = apTint; // own relic TIER tint (sapph/gold/plat)
						apPrize->flags |= USE_SPECULAR_LIGHT;
						break;
					case STATIC_TOKEN:
					{
						// Token model needs colour modulation to read as a token. Colour
						// it by the SCOUTED item's colour: item shuffle can place a
						// different-colour token than the destination's vanilla token
						// group (e.g. a Blue CTR Token at the Yellow Gem Cup location),
						// and the glow must advertise the real reward. Fall back to the
						// destination track's token group only when the scout is
						// unavailable (unscouted placeholder / not an own token), which
						// is the born placeholder colour and the prior behaviour.
						int tg = AP_WarpPadRewardTokenColour(apSlotBit[i]);
						if (tg < 0)
							tg = warppadObj->levelID == AP_CORTEX_DEST
							         ? AH_LEVEL_METADATA[13].ctrTokenGroupID
							         : AH_LEVEL_METADATA[warppadObj->levelID].ctrTokenGroupID;
						apPrize->colorRGBA =
						    ((u32)AH_WARP_CUPS[tg].color[0] << 0x14) |
						    ((u32)AH_WARP_CUPS[tg].color[1] << 0xc) |
						    ((u32)AH_WARP_CUPS[tg].color[2] << 0x4);
						apPrize->flags |= (DRAW_TRANSPARENT | USE_SPECULAR_LIGHT);
						break;
					}
					case STATIC_GEM:
						// A GEM now reaches this case only when the scouted item really is a
						// gem-cup gem (mine, or a CTR peer's -- the peer's is ghosted below).
						// The white-gem stand-in for foreign and filler items is retired
						// (#212), so AP_WarpPadRewardTint no longer returns white here.
						// OWN gem -> its gem COLOUR via AH_WARP_CUPS: the gem model has no
						// useful unmodulated colour -- at colorRGBA 0 it renders near-black
						// (the specular sibling of the black-key bug; seen live 2026-07-15,
						// an own Purple Gem reading as a "black gem"). Vanilla always
						// modulates gems (CS_Podium tints by AH_WARP_CUPS[cup].color) --
						// mirror that here keyed by the SCOUTED gem's colour.
						apTint = AP_WarpPadRewardTint(apSlotBit[i]);
						if (apTint == 0)
						{
							int apGemC = AP_WarpPadRewardGemColour(apSlotBit[i]);
							if (apGemC >= 0)
								apTint = ((u32)AH_WARP_CUPS[apGemC].color[0] << 0x14) |
								         ((u32)AH_WARP_CUPS[apGemC].color[1] << 0xc) |
								         ((u32)AH_WARP_CUPS[apGemC].color[2] << 0x4);
						}
						apPrize->colorRGBA = apTint;
						apPrize->flags |= USE_SPECULAR_LIGHT;
						break;
					case STATIC_AP:
						// The Archipelago-logo marker: since #212 this is EVERY non-OG
						// item, mine or anyone's, tinted by AP classification -- or by the
						// seed's single uniform colour when it asks for AP item types to
						// stay a surprise (ctr_options.ap_item_type_colors = 0).
						//
						// This model is untextured, so it MUST stay on the plain
						// prim writer: the writers selected by DRAW_TRANSPARENT and
						// USE_SPECULAR_LIGHT both bail out on a null texture and
						// draw nothing at all (RenderBucket_QueueExecute.c:2924,
						// :3063). The clear above already leaves both off; do not
						// re-add them here.
						//
						// Untextured prims also do not get the multiplicative tint
						// the gem/key/relic path uses. Their colour comes from the
						// model's own colour table, lerped toward colorRGBA by
						// alphaScale (:2817-2830), which is zero on a freshly born
						// instance -- so without this the marker would render in
						// flat greys and carry no classification at all. The
						// marker's colours are deliberately neutral so the lerp
						// reads as a clean class tint; short of full strength it
						// keeps a little of the logo's own shading.
						apPrize->colorRGBA = AP_WarpPadRewardTint(apSlotBit[i]);
						apPrize->alphaScale = AP_MARKER_TINT_STRENGTH;
						break;
					case STATIC_KEY:
						// Own boss Key. The key model has NO useful unmodulated colour --
						// at colorRGBA 0 it renders solid BLACK (unlike the trophy, whose
						// texture shows through untinted). Vanilla always modulates it:
						// the hub-door open sequence draws it gold with specular
						// (AH_Door.c: 0xdca6000 + USE_SPECULAR_LIGHT). Mirror that here so
						// the glow key reads as the golden boss key, not a black blob.
						apPrize->colorRGBA = 0xdca6000; // vanilla golden key
						apPrize->flags |= USE_SPECULAR_LIGHT;
						break;
					case STATIC_CRYSTAL:
						// Matrix rule 3: a CTR progression item with no vanilla model of
						// its own -> the purple crystal. A peer's is ghosted below, which
						// forces colorRGBA back to 0 there, exactly like the peer base-game
						// rewards.
						//
						// The model reaching this case is always the HARVESTED retail
						// crystal (ap_retail_crystal.c) on a pad, because a hub carries no
						// crystal of its own -- and it is textured, so the specular writer
						// has a texture to work with and the treatment matches the crystal
						// vanilla draws in the menus (UI_Instance.c:85-90, same colour and
						// same specular). The resolver only ever names this model once one
						// is actually parked, so an unavailable crystal arrives here as an
						// Archipelago marker instead and never as a silently-failed swap.
						apPrize->colorRGBA = AP_WarpPadRewardTint(apSlotBit[i]);
						apPrize->flags |= USE_SPECULAR_LIGHT;
						break;
					default:
						// STATIC_TROPHY / any other own reward -> natural, untinted
						// colour (colorRGBA 0 = the INSTANCE_Birth3D default the trophy
						// placeholder already uses -> shows the model's own texture).
						apPrize->colorRGBA = 0;
						break;
					}

					// ── #212: another CTR PLAYER's OG reward -> the same model, GHOSTED ──
					// The recipe is the time-trial ghost's, unchanged (GhostReplay.c:83-86):
					// alphaScale 0xa00 + GHOST_DRAW_TRANSPARENT. That flag combination picks
					// the ghost prim writer, which emits a semi-transparent mask triangle in
					// front of the model and depth-cues the model itself toward the far
					// colour by alphaScale -- so a peer's Sapphire Relic stays a Sapphire
					// Relic and simply is not solid.
					//
					// colorRGBA MUST be 0 here, and that is a correctness constraint, not a
					// look: the ghost writer takes its mask colour from a scratchpad word
					// (RenderBucket_QueueExecute.c:3290) that the matching setup callback
					// only refreshes on the colorRGBA == 0 branch (:5103-5122). A TINTED
					// ghost would therefore emit a mask packet whose colour word -- command
					// byte included -- is whatever the scratchpad happened to hold. So the
					// per-model colour resolved above is dropped on this path; the ghost's
					// own fade supplies the colour instead. This is why the tint helper
					// already answers 0 for a ghosted slot: the two must agree.
					//
					// Consequence to check in game (the test host): models that carry no useful
					// unmodulated colour of their own -- key, gem -- ghost DARK. If that
					// reads badly, the pre-analysed fallback is the pad token's translucency
					// path (DRAW_TRANSPARENT | USE_SPECULAR_LIGHT), which keeps colorRGBA but
					// leaves the amount of translucency up to the model's own texture bits.
					if (apGhost)
					{
						apPrize->colorRGBA = 0;
						apPrize->alphaScale = AP_PAD_GHOST_ALPHA;
						apPrize->flags &= ~(DRAW_TRANSPARENT | USE_SPECULAR_LIGHT);
						apPrize->flags |= GHOST_DRAW_TRANSPARENT;
					}

					// #222: reset the fruit animation only on the transition INTO the
					// fruit, and clear the fruit animation bits on the way out so a
					// later placeholder does not inherit a half-driven spin. This runs
					// on the transition only; a per-tick reset would freeze the fruit
					// on frame zero.
					if (AP_WumpaShouldResetAnim(apOldModelID, apPrize->model->id))
						AP_WumpaApplyFruitAnim(&apPrize->animIndex, &apPrize->animFrame, &apPrize->vertSplit,
						                       &apPrize->flags);
					else if (AP_WumpaShouldClearAnim(apOldModelID, apPrize->model->id))
						AP_WumpaClearFruitAnim(&apPrize->flags);
				}
			}
#endif
			// NOTE(aalhendi): Position is a by-value vector, split between
			// the last argument register and the stack on MIPS.
			AH_WarpPad_SpinRewards(WP_SLOTS.visuals.prizes[i], warppadObj, i, *(const Vec3 *)warppadInst->matrix.t);

			prizeModel = WP_SLOTS.visuals.prizes[i]->model->id;

			rewardScale2 = AH_WP_STANDARD_ITEM_SCALE;
			if (prizeModel != STATIC_TOKEN)
			{
				rewardScale2 = AH_WP_TROPHY_PRIZE_SCALE;
				if (prizeModel == STATIC_RELIC)
					rewardScale2 = AH_WP_RELIC_PRIZE_SCALE;
#ifdef CTR_AP
				// #219: the crystal is much taller per unit of instance scale than
				// anything vanilla puts on a pad, so the trophy default above would
				// draw it roughly two and a half times the height of its neighbours.
				//
				// Derived, not picked. Every one of these models fills the same
				// 0..255 vertex cube on every axis, so a model's rendered height is
				// just header scale.y times the instance scale. Measured out of the
				// retail pack: crystal 3137, relic 2040, trophy 1169. The vanilla pad
				// rewards land between 8.4M (token) and 12.5M (relic) on that
				// product; 0x1000 puts the crystal at 12.8M, inside the same family
				// and within a few percent of the relic it sits beside.
				//
				// Still owed an in-game look: the arithmetic fixes the gross
				// mismatch, it does not prove the result reads well.
				else if (prizeModel == STATIC_CRYSTAL)
					rewardScale2 = 0x1000;
#endif
			}
			rewardScale2 = (rewardScale2 * rewardScale) >> 8;
			WP_SLOTS.visuals.prizes[i]->scale.x = rewardScale2;
			WP_SLOTS.visuals.prizes[i]->scale.y = rewardScale2;
			WP_SLOTS.visuals.prizes[i]->scale.z = rewardScale2;
			if (rewardScale == 0)
				WP_SLOTS.visuals.prizes[i]->flags |= HIDE_MODEL;
			else
				WP_SLOTS.visuals.prizes[i]->flags &= ~HIDE_MODEL;
		}

		warppadObj->thirds[i] += FPS_HALF(AH_WP_REWARD_PHASE_STEP);
		warppadObj->spinRot_Rewards.y += FPS_HALF(AH_WP_SPIN_REWARD_RING_STEP);
	}

#ifndef CTR_AP
	if (WP_SLOTS.inst[WPIS_CLOSED_1S] != 0)
	{
		INSTANCE_Death(WP_SLOTS.inst[WPIS_CLOSED_1S]);
		INSTANCE_Death(WP_SLOTS.inst[WPIS_CLOSED_10S]);
		INSTANCE_Death(WP_SLOTS.inst[WPIS_CLOSED_X]);
		INSTANCE_Death(WP_SLOTS.inst[WPIS_CLOSED_ITEM]);
	}
#endif
#undef WP_SLOTS
}

void AH_WarpPad_ThDestroy(struct Thread *t)
{
#ifdef CTR_AP
	struct WarpPad *wp = t->object;
	struct Instance *inst = (struct Instance *)sdata->gGT->JitPools.instance.taken.first;

	// This also frees the beam filter and any child whose cached slot was lost.
	// Keep the level instance that owns the pad thread.
	while (inst != NULL)
	{
		struct Instance *next = inst->next;
		if (inst->thread == t && inst != t->inst)
			INSTANCE_Death(inst);
		inst = next;
	}
	memset(wp->slots.inst, 0, sizeof(wp->slots.inst));
	wp->childSlots = 0;
#else
	struct WarpPad *warppadObj = t->object;

	// array of instances in warppad object
	struct Instance **instArr = &warppadObj->slots.inst[0];

	if (instArr[WPIS_CLOSED_1S] != 0)
	{
		INSTANCE_Death(instArr[WPIS_CLOSED_1S]);
		instArr[WPIS_CLOSED_1S] = 0;
	}

	if (instArr[WPIS_CLOSED_10S] != 0)
	{
		INSTANCE_Death(instArr[WPIS_CLOSED_10S]);
		instArr[WPIS_CLOSED_10S] = 0;
	}

	if (instArr[WPIS_CLOSED_X] != 0)
	{
		INSTANCE_Death(instArr[WPIS_CLOSED_X]);
		instArr[WPIS_CLOSED_X] = 0;
	}

	if (instArr[WPIS_CLOSED_ITEM] != 0)
	{
		INSTANCE_Death(instArr[WPIS_CLOSED_ITEM]);
		instArr[WPIS_CLOSED_ITEM] = 0;
	}

	if (instArr[WPIS_OPEN_BEAM] != 0)
	{
		INSTANCE_Death(instArr[WPIS_OPEN_BEAM]);
		instArr[WPIS_OPEN_BEAM] = 0;
	}

	{
		int i;
		for (i = 0; i < WPIS_OPEN_PRIZE1 - WPIS_OPEN_RING1; i++)
		{
			if (instArr[WPIS_OPEN_RING1 + i] != 0)
			{
				INSTANCE_Death(instArr[WPIS_OPEN_RING1 + i]);
				instArr[WPIS_OPEN_RING1 + i] = 0;
			}
		}
	}

	{
		int i;
		for (i = 0; i < WPIS_NUM_INSTANCES - WPIS_OPEN_PRIZE1; i++)
		{
			if (instArr[WPIS_OPEN_PRIZE1 + i] != 0)
			{
				INSTANCE_Death(instArr[WPIS_OPEN_PRIZE1 + i]);
				instArr[WPIS_OPEN_PRIZE1 + i] = 0;
			}
		}
	}
#endif
}

static const s16 s_warpPadRewardModelIDs[3] = {STATIC_TROPHY, STATIC_RELIC, STATIC_TOKEN};

#ifdef CTR_AP
// Resolve a per-seed unlock requirement (ctr_req) into the LInB display/gate
// triple (model id + owned count + needed count), colour-aware. Mirrors the
// inline switch the trophy pads / gem cups use; factored out for the trial pads
// (Slide Coliseum / Turbo Track), which the open two-stage rework randomizes.
static void AP_ReqToUnlock(const ctr_req *r, int *modelID, int *numOwned, int *numNeeded)
{
	switch (r->type)
	{
	case 1: *modelID = STATIC_TROPHY; *numOwned = AP_GateCount(AP_IDX_TROPHY); break;
	case 2: *modelID = STATIC_KEY;    *numOwned = AP_GateCount(AP_IDX_KEY);    break;
	case 3:
		*modelID = STATIC_TOKEN;
		*numOwned = (r->colour >= 0) ? AP_GateCountTokenColour(r->colour) : AP_GateCount(AP_IDX_TOKEN_RED);
		break;
	case 4: *modelID = STATIC_RELIC;  *numOwned = AP_GateCountRelicTier(r->colour); break; // tier by colour
	case 5: *modelID = STATIC_GEM;    *numOwned = (r->colour >= 0) ? AP_GateCountGemColour(r->colour) : 0; break;
	// any-of aggregates (colour -1): show the type's model + the summed owned count
	// so the displayed X/N matches the gate eval (AP_BossReqMet types 6/7/8).
	case 6: *modelID = STATIC_TOKEN;  *numOwned = AP_GateCountTokenSum(); break; // AnyToken
	case 7: *modelID = STATIC_RELIC;  *numOwned = AP_GateCountRelicSum(); break; // AnyRelic
	case 8: *modelID = STATIC_GEM;    *numOwned = AP_GateCountGemSum();   break; // AnyGem
	default: *modelID = STATIC_TROPHY; *numOwned = AP_GateCount(AP_IDX_TROPHY); break;
	}
	*numNeeded = r->count;
}

// Content-plan manual stage-1 rule (#463): the pad's resolved item mask as the
// legacy ctr_req the display helpers already understand (a single item is a
// concrete type/colour, several are the Any family). Display only: the gate is
// AP_ContentPadOpen, which sums exactly the masked items.
static void AP_ContentMaskToReq(unsigned mask, int count, ctr_req *r)
{
	int i, first = -1, bits = 0;
	for (i = 0; i < 15; i++)
		if (mask & (1u << i))
		{
			bits++;
			if (first < 0) first = i;
		}
	r->count = count;
	r->colour = -1;
	if (first == 0) r->type = 1;
	else if (first == 14) r->type = 2;
	else if (first <= 3) { r->type = bits == 1 ? 4 : 7; r->colour = bits == 1 ? first - 1 : -1; }
	else if (first <= 8) { r->type = bits == 1 ? 3 : 6; r->colour = bits == 1 ? first - 4 : -1; }
	else { r->type = bits == 1 ? 5 : 8; r->colour = bits == 1 ? first - 9 : -1; }
}


#endif

// Engine entry point: level-load birth. Births the pad thread, then builds its
// child instances for the current state. The instance-building body lives in
// AH_WarpPad_BuildInstances so the AP live-refresh path can reuse it (see
// AH_WarpPad_ThTick).
#ifdef CTR_AP
// Shaped state beam (ap_pad_colour.h): copies of the retail beam and wisp
// models whose colour tables carry the state hue, and a subtractive copy of
// the beam (the filter). Green, red and grey have separate copy slots,
// shared by every pad with that colour. Rebuilt from the loaded
// retail model at every birth (a hub load may move it). The colour count is
// the first word of the command list, as RenderBucket reads it; the texture
// count is the highest texture index in the command list (its low 9 bits,
// 0 = untextured). Any model that does not fit keeps the retail model, and a
// filter that does not fit is left out.
enum { AP_BEAM_USE_BEAM, AP_BEAM_USE_WISP, AP_BEAM_USE_FILTER, AP_BEAM_USES };
#define AP_BEAM_PALETTES 3
#define AP_BEAM_COPIES (AP_BEAM_USES * AP_BEAM_PALETTES)
#define AP_BEAM_HUE_HEADERS 2
#define AP_BEAM_HUE_COLOURS 32
#define AP_BEAM_HUE_TEXTURES 48
// Free instances the filter leaves for the prizes born after it.
#define AP_BEAM_FILTER_POOL_RESERVE 3
// The copies are models, disc-format data whose pointers are PSX addresses
// (include/ctr_psx_ptr.h), so they and what they point at live in PSX space.
struct ApBeamStore
{
	struct Model model[AP_BEAM_COPIES];
	struct ModelHeader headers[AP_BEAM_COPIES][AP_BEAM_HUE_HEADERS];
	u32 colours[AP_BEAM_COPIES][AP_BEAM_HUE_HEADERS][AP_BEAM_HUE_COLOURS];
	// Both filters copy the same retail layouts with the same blend, so they
	// share one subtractive table.
	PsxTextureLayoutPtr filterTexPtrs[AP_BEAM_HUE_HEADERS][AP_BEAM_HUE_TEXTURES];
	struct TextureLayout filterTex[AP_BEAM_HUE_HEADERS][AP_BEAM_HUE_TEXTURES];
};
static struct ApBeamStore *s_apBeam;

static struct ApBeamStore *AH_WarpPad_ApBeamStore(void)
{
	if (s_apBeam == 0)
		s_apBeam = PsxSpace_Alloc(sizeof(*s_apBeam));
	return s_apBeam;
}
// What each copy was built from. A savestate restore puts back the instance
// pool, so a restored instance can point at a copy built later from another
// hub's model (or never built, in a new process); AH_WarpPad_ApRefreshCopies
// rebuilds any copy whose source no longer matches the loaded model.
static uintptr_t s_apBeamHueSource[AP_BEAM_COPIES][3];

// Copy slot by progress colour. Different lifecycle states may share a hue.
static int AH_WarpPad_ApCopySlot(int use, int look)
{
	int palette = look == AP_PAD_LOOK_DONE ? 2 :
	              (look == AP_PAD_LOOK_OPEN || look == AP_PAD_LOOK_STAGE2_OPEN) ? 0 : 1;
	return use * AP_BEAM_PALETTES + palette;
}

// The copy in `slot` of `retail` with every colour at `rgb`; with `subtract`,
// its texture layouts draw subtractive. 0 if it does not fit.
static struct Model *AH_WarpPad_ApHueModel(struct Model *retail, u32 rgb, int slot, int subtract)
{
	int h, i;

	if (rgb == 0 || retail == 0 || PSX_GET(retail->headers) == 0 ||
	    retail->numHeaders < 1 || retail->numHeaders > AP_BEAM_HUE_HEADERS || AH_WarpPad_ApBeamStore() == 0)
		return 0;
	for (h = 0; h < retail->numHeaders; h++)
	{
		const struct ModelHeader *mh = &PSX_GET(retail->headers)[h];
		const u32 *cmd = (const u32 *)PSX_GET(mh->ptrCommandList);
		u32 count;
		if (PSX_GET(mh->ptrColors) == 0 || cmd == 0)
			return 0;
		count = cmd[0];
		if (count > AP_BEAM_HUE_COLOURS)
			return 0;
		s_apBeam->headers[slot][h] = *mh;
		for (i = 0; i < (int)count; i++)
			s_apBeam->colours[slot][h][i] = AP_PadBeamHueWord(PSX_GET(mh->ptrColors)[i], rgb);
		PSX_SET(s_apBeam->headers[slot][h].ptrColors, s_apBeam->colours[slot][h]);
		if (subtract)
		{
			int textures = 0;
			if (PSX_GET(mh->ptrTexLayout) == 0)
				return 0;
			for (i = 1; cmd[i] != 0xffffffffu; i++)
				if ((cmd[i] >> 16) != 0 && (int)(cmd[i] & 0x1ffu) > textures) // not a colour-only command
					textures = (int)(cmd[i] & 0x1ffu);
			if (textures > AP_BEAM_HUE_TEXTURES)
				return 0;
			for (i = 0; i < textures; i++)
			{
				PSX_SET(s_apBeam->filterTexPtrs[h][i], 0);
				if (PSX_GET(PSX_GET(mh->ptrTexLayout)[i]) == 0)
					continue;
				s_apBeam->filterTex[h][i] = *PSX_GET(PSX_GET(mh->ptrTexLayout)[i]);
				s_apBeam->filterTex[h][i].tpage = AP_PadTpageBlend(s_apBeam->filterTex[h][i].tpage, 2);
				PSX_SET(s_apBeam->filterTexPtrs[h][i], &s_apBeam->filterTex[h][i]);
			}
			PSX_SET(s_apBeam->headers[slot][h].ptrTexLayout, s_apBeam->filterTexPtrs[h]);
		}
	}
	s_apBeam->model[slot] = *retail;
	PSX_SET(s_apBeam->model[slot].headers, s_apBeam->headers[slot]);
	s_apBeamHueSource[slot][0] = (uintptr_t)retail;
	s_apBeamHueSource[slot][1] = (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrCommandList);
	s_apBeamHueSource[slot][2] = (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrColors);
	return &s_apBeam->model[slot];
}

// Rebuild every copy that no longer matches the loaded retail model. Called
// each frame by a pad with a state beam; cheap when nothing changed.
static void AH_WarpPad_ApRefreshCopies(struct GameTracker *gGT)
{
	int slot;
	for (slot = 0; slot < AP_BEAM_COPIES; slot++)
	{
		int use = slot / AP_BEAM_PALETTES;
		int palette = slot % AP_BEAM_PALETTES;
		int look = palette == 2 ? AP_PAD_LOOK_DONE : palette == 1 ? AP_PAD_LOOK_CLOSED : AP_PAD_LOOK_OPEN;
		struct Model *retail = gGT->modelPtr[use == AP_BEAM_USE_WISP ? STATIC_BOTTOMRING : STATIC_BEAM];
		u32 rgb = use == AP_BEAM_USE_FILTER ? AP_PadLookBeamFilter(look)
		        : use == AP_BEAM_USE_WISP   ? AP_PadLookWispHue(look)
		                                    : AP_PadLookBeamHue(look);
		if (retail == 0 || PSX_GET(retail->headers) == 0)
			continue;
		if (s_apBeamHueSource[slot][0] == (uintptr_t)retail &&
		    s_apBeamHueSource[slot][1] == (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrCommandList) &&
		    s_apBeamHueSource[slot][2] == (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrColors))
			continue;
		if ((AH_WarpPad_ApHueModel(retail, rgb, slot, use == AP_BEAM_USE_FILTER) == 0) && (s_apBeam != 0))
		{
			// does not fit: an instance still using the copy draws nothing
			s_apBeam->model[slot].numHeaders = 0;
			s_apBeamHueSource[slot][0] = (uintptr_t)retail;
			s_apBeamHueSource[slot][1] = (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrCommandList);
			s_apBeamHueSource[slot][2] = (uintptr_t)PSX_GET(PSX_GET(retail->headers)[0].ptrColors);
		}
	}
}

static struct Model *AH_WarpPad_ApBeamModel(struct Model *retail, int look)
{
	struct Model *m = AH_WarpPad_ApHueModel(retail, AP_PadLookBeamHue(look),
	                                        AH_WarpPad_ApCopySlot(AP_BEAM_USE_BEAM, look), 0);
	return m ? m : retail;
}

static struct Model *AH_WarpPad_ApWispModel(struct Model *retail, int look)
{
	struct Model *m = AH_WarpPad_ApHueModel(retail, AP_PadLookWispHue(look),
	                                        AH_WarpPad_ApCopySlot(AP_BEAM_USE_WISP, look), 0);
	return m ? m : retail;
}

// The pad's subtractive beam copy, or 0. struct WarpPad keeps its retail size
// (0x78), so the copy is found by its thread and name among the live
// instances instead of a slot of its own. Nothing outside the instance pool
// remembers it, so a savestate restore, which puts the pool back, cannot leave
// a stale pointer behind.
static struct Instance *AH_WarpPad_ApFilterOf(struct Thread *t)
{
	struct Instance *it;
	for (it = (struct Instance *)sdata->gGT->JitPools.instance.taken.first; it != 0; it = it->next)
		if (it->thread == t && strncmp(it->name, "beamFilter", sizeof(it->name)) == 0)
			return it;
	return 0;
}
#endif

void AH_WarpPad_LInB(struct Instance *inst)
{
	struct Thread *t;

	if (inst->thread != NULL)
	{
		return;
	}

	t = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct WarpPad), NONE, MEDIUM, WARPPAD),

	                         AH_WarpPad_ThTick, // behavior
	                         "warppad",         // debug name
	                         0                  // thread relative
	);

	if (t == 0)
	{
		return;
	}
	inst->thread = t;
	t->inst = inst;

	t->funcThDestroy = AH_WarpPad_ThDestroy;

	AH_WarpPad_BuildInstances(t, 0);
#ifdef CTR_AP
	AH_WarpPad_RecordChildSlots(t->object);
#endif
}

// Check capacity before touching the old pad so a deferred refresh can retry.
static int AH_WarpPad_BeginBirth(struct Thread *t, int levelID, int rebuilding, int needed)
{
	struct WarpPad *wp = t->object;
#ifdef CTR_AP
	if (rebuilding)
	{
		if (!AH_WarpPad_RebuildHasRoom(t, needed))
			return 0;
		AH_WarpPad_ThDestroy(t);
	}
	if (levelID >= 0 && levelID < 128)
		s_padRebirthState[levelID] = ctr_cfg_active() ? AH_WarpPad_RebirthKey(levelID, levelID) : 0;
#else
	(void)rebuilding;
	(void)needed;
#endif
	// locked; the level's red triangle (DCxDemo's LEV viewer) is hidden
	t->modelIndex = AH_WP_VISUAL_LOCKED;
	t->inst->flags |= HIDE_MODEL;
	wp->levelID = levelID;
	wp->boolEnteredWarppad = 0;
	wp->framesWarping = 0;
	memset(wp->slots.inst, 0, sizeof(wp->slots.inst));
	return 1;
}

// Build the children for the current gate state with the existing birth logic.
static int AH_WarpPad_BuildInstances(struct Thread *t, int rebuilding)
{
	int i;
	int levelID;
	struct WarpPad *warppadObj;

	struct GameTracker *gGT;

	int unlockItem_numOwned;
	int unlockItem_numNeeded;
	int unlockItem_modelID;
#ifdef CTR_AP
	// Tint tier for a relic CLOSED-req icon: 0/1/2 = fixed Sapphire/Gold/Platinum,
	// <0 = cycle (AnyRelic). Set alongside each resolved requirement below and
	// recorded per physical pad at the icon birth so the destination-keyed ThTick
	// can pin the tint without re-running this stage/pad selection.
	int reqRelicTint = -1;
	// Same idiom for a gem CLOSED-req icon: 0..4 = fixed R,G,B,Y,P colour pin
	// (specific-colour type 5), <0 = cycle (AnyGem / non-gem requirement).
	int reqGemColour = -1;
	// Token CLOSED-req icon colour: 0..4 = fixed R,G,B,Y,P pin (specific-colour
	// type 3), -1 = cycle (AnyToken type 6), -2 = no resolved token requirement
	// (leave the birth colour alone). Unlike gems, -2 must be distinct from the
	// cycle: a vanilla cup pad's token icon is a FIXED cup colour, so "no AP
	// opinion" cannot default to cycling. See AP_ReqTokenColour / issue #19.
	int reqTokenColour = -2;
#endif
	int rewardModelID;
	int rewardAngle;
	int tokenGroupID;

	struct Instance *newInst;
	struct Instance *inst = t->inst;

	gGT = GAME_TRACKER;

	// 0 - locked
	// 1 - open for trophy
	// 2 - unlocked all
	// 3 - open for relic/token
	// 4 - purple token or SlideCol/TurboTrack
	// AH_WarpPad_BeginBirth resets the pad to locked before each look births.
	warppadObj = t->object;

	// each warppad has a name "warppad#xxx"
	// "warppad#0" is dingo canyon, level ID 0
	// "warppad#16" is slide col, level ID 16
	// "warppad#102" is gem cup 2
	// "warppad#104" is gem cup 4
	// etc

	levelID = 0;
	for (i = 8; inst->name[i] != 0; i++)
	{
		levelID = levelID * 10 + inst->name[i] - '0';
	}

	unlockItem_modelID = 0;
	unlockItem_numOwned = 0;
	unlockItem_numNeeded = -1;

#ifdef CTR_AP
	// DONE (Warp-Pad State Model v2, state 5): every destination location for this
	// pad is checked. Render a CLOSED look distinct from Locked/Re-locked -- the
	// gray X ALONE: no requirement item, no digits, no beam/rings/prize glow. Born
	// with CLOSED_1S / CLOSED_ITEM left NULL so AH_WarpPad_ThTick's Done guard keeps
	// the pad inert (it never enters the locked-render path -- which would deref
	// CLOSED_ITEM -- nor the warp path). Hard-locked, always: a done pad has nothing
	// left, so blocking entry is pure UX and cannot gate progression (design #1).
	// levelID = physical pad; warppadObj->levelID = destination (location key).
	// One generator row 6: a replayable Done plan pad wears the same grey X
	// (Rulebook, Closed and Done pads); AH_WarpPad_ThTick still takes the kart.
	if (ctr_cfg_active() && AP_PadState(levelID, levelID) == 5)
	{
		int doneBeam = AP_PadDoneBeam(AP_PadLook(levelID, levelID), AP_PadReplayable(levelID, levelID)) &&
		               gGT->modelPtr[STATIC_BEAM] != NULL;
		if (!AH_WarpPad_BeginBirth(t, levelID, rebuilding, 1 + doneBeam))
			return 0;
		warppadObj->digit1s = 0;
		warppadObj->digit10s = 0;

		// WPIS_CLOSED_X -- the only instance a done pad births.
		newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_BIGX], "x", t);

		// copy matrix (identity rotation, mirrors the vanilla X birth below)
		CTR_MatrixSetRotIdentity(&newInst->matrix);
		newInst->matrix.t[0] = inst->matrix.t[0];
		newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
		newInst->matrix.t[2] = inst->matrix.t[2];

		newInst->scale.x = 0x2000;
		newInst->scale.y = 0x2000;
		newInst->scale.z = 0x2000;

		// gray tint (packed (R<<0x14)|(G<<0xc)|(B<<0x4), 0x80 grey) so the done pad
		// reads distinct from an active red/gold marker. If STATIC_BIGX ignores the
		// vertex colour the X still stands ALONE (no item/digits), which is the
		// primary distinction.
		newInst->colorRGBA = 0x08080800;

		// always face camera
		PSX_GET(newInst->model->headers)[0].flags |= 1;

		warppadObj->slots.inst[WPIS_CLOSED_X] = newInst;

		// Replay availability is unchanged. Alpha4 makes this beam grey,
		// matching the Done map dot and tracker, with no item glow or wisps.
		if (doneBeam)
		{
			struct Model *doneModel = AH_WarpPad_ApBeamModel(gGT->modelPtr[STATIC_BEAM], AP_PAD_LOOK_DONE);
			newInst = INSTANCE_Birth3D(doneModel, "beam", t);

			// the pool can be full after the X: no beam then, never a crash
			if (newInst != 0)
			{
				CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
				newInst->matrix.t[0] = inst->matrix.t[0];
				newInst->matrix.t[1] = inst->matrix.t[1];
				newInst->matrix.t[2] = inst->matrix.t[2];

				newInst->alphaScale = (s16)AP_PadLookBeamAlpha(AP_PAD_LOOK_DONE);

				warppadObj->slots.inst[WPIS_OPEN_BEAM] = newInst;
			}
		}
		return 1;
	}
#endif

#ifdef CTR_AP
	if (ap_content_plan_active())
	{
		const ctr_content_pad *pad = ap_content_plan_pad(levelID);
		unlockItem_modelID = STATIC_KEY;
		unlockItem_numOwned = AP_GateCount(AP_IDX_KEY);
		unlockItem_numNeeded = pad ? pad->keys : 2147483647;
		// Which requirement the pad floats: the floor, its rule or its stage 2.
		// The rebuild key reads the same choice (ap_pad_birth.h, A3-12).
		int apGateLayer = ap_pad_gate_layer(pad, unlockItem_numOwned, AP_PadState(levelID, levelID));
		// Manual rule (#463): once the hub Key floor is met, the pad advertises
		// its own rule with the owned count, the same answer AP_ContentPadOpen
		// gives the load gate.
		if (apGateLayer == AP_PAD_GATE_RULE)
		{
			ctr_req rule;
			AP_ContentMaskToReq(pad->rule_mask, pad->rule_count, &rule);
			AP_ReqToUnlock(&rule, &unlockItem_modelID, &unlockItem_numOwned, &unlockItem_numNeeded);
			unlockItem_numOwned = AP_ContentPadRuleOwned(pad);
			unlockItem_numNeeded = pad->rule_count;
			reqRelicTint = AP_ReqRelicTintTier(&rule);
			reqGemColour = AP_ReqGemColour(&rule);
			reqTokenColour = AP_ReqTokenColour(&rule);
		}
		// One generator row 6: closed again after the first race, the pad
		// floats its stage 2 requirement, as a retail pad does.
		if (apGateLayer == AP_PAD_GATE_STAGE2)
		{
			ctr_req rule;
			AP_ContentMaskToReq(pad->stage2_mask, pad->stage2_count, &rule);
			AP_ReqToUnlock(&rule, &unlockItem_modelID, &unlockItem_numOwned, &unlockItem_numNeeded);
			unlockItem_numOwned = AP_ContentStage2Owned(pad);
			unlockItem_numNeeded = pad->stage2_count;
			reqRelicTint = AP_ReqRelicTintTier(&rule);
			reqGemColour = AP_ReqGemColour(&rule);
			reqTokenColour = AP_ReqTokenColour(&rule);
		}
		goto ContentPad_BuildGate;
	}
#endif

	// Trophy Track
	if (levelID < AH_WP_ID_SLIDE_COLISEUM)
	{
		// optimization idea:
		// instead of AH_LEVEL_METADATA[levelID].hubID
		// can we just do gGT->levelID-0x19?

		// if trophy owned
		if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_TROPHY) != 0)
		{
			{
			GetKeysRequirement:

				// keys needed to unlock track again
				unlockItem_modelID = STATIC_KEY;
				unlockItem_numOwned = gGT->currAdvProfile.numKeys;
				unlockItem_numNeeded = AH_HUB_REQUIRED_KEYS[AH_LEVEL_METADATA[levelID].hubID];
			}
		}

		// if trophy not owned
		else
		{
			{
				// number trophies needed to open
				unlockItem_modelID = STATIC_TROPHY;
				unlockItem_numOwned = gGT->currAdvProfile.numTrophies;
				unlockItem_numNeeded = AH_LEVEL_METADATA[levelID].numTrophiesToOpen;
			}
		}
	}

	// Slide Col
	else if (levelID == AH_WP_ID_SLIDE_COLISEUM)
	{
		{
			// number relics needed to open
			unlockItem_modelID = STATIC_RELIC;
			unlockItem_numNeeded = 10;
			unlockItem_numOwned = gGT->currAdvProfile.numRelics;
		}
	}

	// Turbo Track
	else if (levelID == AH_WP_ID_TURBO_TRACK)
	{
		{
			// number gems needed to open
			unlockItem_modelID = STATIC_GEM;
			unlockItem_numNeeded = 5;

			// count number of gems owned
			unlockItem_numOwned = 0;
			for (i = 0; i < 5; i++)
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_FIRST_GEM + i) != 0)
					unlockItem_numOwned++;
		}
	}

	// battle maps
	else if ((((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2) || (levelID == AH_WP_ID_SKULL_ROCK) || (levelID == AH_WP_ID_ROCKY_ROAD))
	{
			goto GetKeysRequirement;
	}

	// gem cups
	else if (((u16)(levelID - AH_WP_ID_FIRST_GEM_CUP)) < 5)
	{
		// number tokens needed to open
		unlockItem_modelID = STATIC_TOKEN;
		unlockItem_numNeeded = 4;

		// NOTE(aalhendi): The five color counts follow total. Read through the
		// owning struct's bytes instead of indexing past its scalar red member.
		const u8 *arrTokenCount = (const u8 *)&gGT->currAdvProfile.numCtrTokens;
		unlockItem_numOwned = (s32)CTR_ReadU32AlignedLE(arrTokenCount + sizeof(s32) + (s16)(levelID - AH_WP_ID_FIRST_GEM_CUP) * sizeof(s32));
	}

#ifdef CTR_AP
ContentPad_BuildGate:
#endif
	// if unlocked
	if (unlockItem_numOwned >= unlockItem_numNeeded
#ifdef CTR_AP
	    || AP_PadReplayable(levelID, levelID)
#endif
	   )
	{
		int needed = 0;
#ifdef CTR_AP
		int trial = levelID == AH_WP_ID_SLIDE_COLISEUM || levelID == AH_WP_ID_TURBO_TRACK;
		int battle = ((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2 || levelID == AH_WP_ID_SKULL_ROCK ||
		             levelID == AH_WP_ID_ROCKY_ROAD;
		int cup = ((u16)(levelID - AH_WP_ID_FIRST_GEM_CUP)) < 5;
		int allPrizes = ctr_cfg_active() && (trial || battle || cup);
		int prizes = battle || cup ||
		             (trial && !CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC));
		if (levelID < AH_WP_ID_SLIDE_COLISEUM || allPrizes)
			prizes = 3;
		// The optional filter already leaves room for the prize births.
		needed = (gGT->modelPtr[STATIC_BEAM] != NULL) +
		         2 * (gGT->modelPtr[STATIC_BOTTOMRING] != NULL) + prizes;
#endif
		if (!AH_WarpPad_BeginBirth(t, levelID, rebuilding, needed))
			return 0;
		warppadObj->digit1s = 0;
		t->modelIndex = AH_WP_VISUAL_TROPHY_OPEN;

		// if beam model exists
		if (gGT->modelPtr[STATIC_BEAM] != 0)
		{
			struct Model *beamModel = gGT->modelPtr[STATIC_BEAM];
#ifdef CTR_AP
			int apBeamLook = ctr_cfg_active() ? AP_PadLook(levelID, warppadObj->levelID) : AP_PAD_LOOK_NONE;
			beamModel = AH_WarpPad_ApBeamModel(beamModel, apBeamLook);
#endif
			newInst = INSTANCE_Birth3D(beamModel, "beam", t);

			// copy matrix
			CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
			newInst->matrix.t[0] = inst->matrix.t[0];
			newInst->matrix.t[1] = inst->matrix.t[1];
			newInst->matrix.t[2] = inst->matrix.t[2];

			newInst->alphaScale = 0xc00;

#ifdef CTR_AP
			// Alpha4 pad colours: every existing beam wears its
			// state hue in the retail beam's shape (ap_pad_colour.h). A pad is
			// rebuilt when its state changes, so the model chosen above follows
			// the state. Vanilla keeps the retail model.
			if (beamModel != gGT->modelPtr[STATIC_BEAM])
				newInst->alphaScale = (s16)AP_PadLookBeamAlpha(apBeamLook);

#endif

			warppadObj->slots.inst[WPIS_OPEN_BEAM] = newInst;
		}

		// if spiral ring exists
		if (gGT->modelPtr[STATIC_BOTTOMRING] != 0)
		{
			struct Model *wispModel = gGT->modelPtr[STATIC_BOTTOMRING];
#ifdef CTR_AP
			// the wisps take the beam hue: they are the bright bands and
			// sparkles of the beam (ap_pad_colour.h)
			if (ctr_cfg_active())
				wispModel = AH_WarpPad_ApWispModel(wispModel, AP_PadLook(levelID, warppadObj->levelID));
#endif
			for (i = 0; i < 2; i++)
			{
				newInst = INSTANCE_Birth3D(wispModel, "bottomRing", t);

				// copy matrix
				CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
				newInst->matrix.t[0] = inst->matrix.t[0];
				newInst->matrix.t[1] = inst->matrix.t[1] + i * 0x400;
				newInst->matrix.t[2] = inst->matrix.t[2];

				newInst->alphaScale = 0x400;

				warppadObj->slots.inst[WPIS_OPEN_RING1 + i] = newInst;
			}
		}

#ifdef CTR_AP
		// the state beam's subtractive copy: same place and turn as the beam,
		// it takes out of what is behind the column the channels the state
		// hue lacks, so the hue reads true over the blue sky (ap_pad_colour.h).
		// Born only while the pool keeps room for the up to three prizes born
		// below, whose births are not null-checked, so a full instance pool
		// drops only this copy.
		if (warppadObj->slots.inst[WPIS_OPEN_BEAM] != 0 && ctr_cfg_active() &&
		    gGT->JitPools.instance.free.count > AP_BEAM_FILTER_POOL_RESERVE)
		{
			int apFilterLook = AP_PadLook(levelID, warppadObj->levelID);
			struct Model *filterModel = AH_WarpPad_ApHueModel(gGT->modelPtr[STATIC_BEAM],
			                                                  AP_PadLookBeamFilter(apFilterLook),
			                                                  AH_WarpPad_ApCopySlot(AP_BEAM_USE_FILTER, apFilterLook), 1);
			if (filterModel != 0 && AH_WarpPad_ApFilterOf(t) == 0)
			{
				struct Instance *f = INSTANCE_Birth3D(filterModel, "beamFilter", t);
				if (f != 0)
				{
					f->matrix = warppadObj->slots.inst[WPIS_OPEN_BEAM]->matrix;
					f->alphaScale = AP_PAD_BEAM_FILTER_ALPHA;
				}
			}
		}
#endif

		for (i = 0; i < 3; i++)
		{
			warppadObj->thirds[i] = 0x555 * i;
		}

		warppadObj->spinRot_Prize.x = 0;
		warppadObj->spinRot_Prize.y = 0;
		warppadObj->spinRot_Prize.z = 0;

		warppadObj->spinRot_Beam.x = 0;
		warppadObj->spinRot_Beam.y = 0;
		warppadObj->spinRot_Beam.z = 0;

		for (i = 0; i < 2; i++)
		{
			warppadObj->spinRot_Wisp[i].x = 0;
			warppadObj->spinRot_Wisp[i].y = 0;
			warppadObj->spinRot_Wisp[i].z = 0;
		}

#ifdef CTR_AP
		// ── AP UNIFORM 3-SLOT GLOW BIRTH for NON-RACE pad classes ──
		// A physical TRIAL / ARENA / CUP pad, when OPEN under an active seed, births
		// all three prize slots (WPIS_OPEN_PRIZE1..3) exactly like a race pad does
		// below -- so ThTick's DESTINATION-driven glow pass always has three drivable
		// instances no matter what the pad hosts. Previously these classes birthed at
		// most ONE slot (the trial/arena/cup branches further down), so a trial pad
		// hosting a race showed no glow (the dest-driven pass wanted 3 slots, found
		// <=1). ThTick overwrites each slot's model + colour every frame from the
		// destination's uncollected AP locations and hides unused slots (apSlotBit < 0
		// -> HIDE_MODEL + skip), so the placeholder model/tint chosen here is
		// immaterial; only slot existence, the seeded light dirs, and the index-based
		// spin positions (recomputed by AH_WarpPad_SpinRewards each frame, NOT the
		// birth matrix) are load-bearing -- an identity arena/cup thus keeps its exact
		// single-slot look (slot 0 at index 0, slots 1/2 hidden).
		//
		// Gated on ctr_cfg_active(): with no slot_data there is no destination shuffle
		// and no AP glow, so trial/arena/cup fall through to their unchanged vanilla
		// per-class births below. modelIndex is set to 4 -- the value those classes
		// already take when open -- so the map (AH_Map.c) is unchanged (its colour is
		// AP_PadState-driven under slot_data regardless; modelIndex 4 avoids the
		// trophy hub-arrow that modelIndex 1 would add). Races keep using their own
		// proven branch below untouched. This also grants IDENTITY trials their
		// Time-Trial relic glow for the first time (backlog: trial-pad reward GLOW).
		if (allPrizes)
		{
			// metaDataLEV is valid for track/trial/arena LevelIDs but NOT cup pads
			// (100..104); a cup destination shows a gem (lightDirGem), never a token,
			// so group 0 is a safe placeholder there. For race/trial/arena this equals
			// the physical pad's own token group, matching the race birth below.
			int apTokGroup = (levelID >= 0 && levelID < AH_WP_ID_FIRST_GEM_CUP)
			                     ? AH_LEVEL_METADATA[levelID].ctrTokenGroupID
			                     : 0;
			t->modelIndex = AH_WP_VISUAL_COLOR_CYCLE_OPEN;
			warppadObj->lightDirRelic = AH_WARP_LIGHT_RELIC[0];
			warppadObj->lightDirToken = AH_WARP_LIGHT_TOKEN[apTokGroup];
			warppadObj->lightDirGem = AH_WARP_LIGHT_GEM[0];

			rewardAngle = 0;
			for (i = 0; i < 3; i++)
			{
				rewardModelID = s_warpPadRewardModelIDs[i];
				newInst = INSTANCE_Birth3D(gGT->modelPtr[rewardModelID], "prize1", t);
				warppadObj->slots.inst[WPIS_OPEN_PRIZE1 + i] = newInst;

				// copy matrix (birth placeholder pose; SpinRewards recomputes it live)
				CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
				newInst->matrix.t[0] = inst->matrix.t[0] + ((MATH_Sin(rewardAngle) * 0xc0) >> 0xc);
				newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
				newInst->matrix.t[2] = inst->matrix.t[2] + ((MATH_Cos(rewardAngle) * 0xc0) >> 0xc);

				if (rewardModelID == STATIC_RELIC)
				{
					newInst->colorRGBA = INST_COLOR_SAPPHIRE_RELIC;
					newInst->flags |= USE_SPECULAR_LIGHT;
					newInst->scale.x = 0x1800;
					newInst->scale.y = 0x1800;
					newInst->scale.z = 0x1800;
				}
				else if (rewardModelID == STATIC_TOKEN)
				{
					newInst->colorRGBA = ((u32)AH_WARP_CUPS[apTokGroup].color[0] << 0x14) |
					                     ((u32)AH_WARP_CUPS[apTokGroup].color[1] << 0xc) |
					                     ((u32)AH_WARP_CUPS[apTokGroup].color[2] << 0x4);
					newInst->flags |= (DRAW_TRANSPARENT | USE_SPECULAR_LIGHT);
					newInst->scale.x = 0x2000;
					newInst->scale.y = 0x2000;
					newInst->scale.z = 0x2000;
				}
				else
				{
					newInst->scale.x = 0x2800;
					newInst->scale.y = 0x2800;
					newInst->scale.z = 0x2800;
				}

				rewardAngle += 0x555;
			}

			return 1;
		}
#endif

		if (levelID < AH_WP_ID_SLIDE_COLISEUM)
		{
			// unlocked all
			t->modelIndex = AH_WP_VISUAL_COMPLETE;

			// if trophy not owned
#ifdef CTR_AP
			// AP GLOW REDESIGN: under CTR_AP a race track's warp pad ALWAYS births
			// all three prize slots (WPIS_OPEN_PRIZE1..3), regardless of the vanilla
			// trophy bit. AH_WarpPad_ThTick then drives WHICH reward each slot shows
			// (and hides/cycles them) purely off AP checked-state -- see the AP glow
			// pass in _ThTick. We force the 3-slot path here because that is the only
			// branch that creates three drivable instances; the modelIndex 2/3 paths
			// below (which key off CHECK_ADV_BIT, cleared every frame by AP_ApplyItems)
			// would otherwise leave us 0 or 1 slot. The models/tints born here are
			// vanilla placeholders; _ThTick overwrites model + colorRGBA every frame.
			// lightDirRelic/Token are seeded once so a slot that _ThTick turns into a
			// relic/token gets correct specular spin (SpinRewards reads them by model).
			if (levelID < AH_WP_ID_SLIDE_COLISEUM)
#else
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_TROPHY) == 0)
#endif
			{
				// open for trophy
				t->modelIndex = AH_WP_VISUAL_TROPHY_OPEN;

#ifdef CTR_AP
				warppadObj->lightDirRelic = AH_WARP_LIGHT_RELIC[0];
				warppadObj->lightDirToken =
				    AH_WARP_LIGHT_TOKEN[AH_LEVEL_METADATA[levelID].ctrTokenGroupID];
				// Seed the gem light dir too: _ThTick can turn a slot into STATIC_GEM
				// (own gem-cup gem, or a white-gem FOREIGN marker), and SpinRewards
				// reads lightDirGem for specular spin on gem models. All 5 D232 table
				// entries are identical, so [0] is the universal value.
				warppadObj->lightDirGem = AH_WARP_LIGHT_GEM[0];
#endif

				rewardAngle = 0;
				for (i = 0; i < 3; i++)
				{
					rewardModelID = s_warpPadRewardModelIDs[i];
					newInst = INSTANCE_Birth3D(gGT->modelPtr[rewardModelID], "prize1", t);
					warppadObj->slots.inst[WPIS_OPEN_PRIZE1 + i] = newInst;

					// copy matrix
					CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
					newInst->matrix.t[0] = inst->matrix.t[0] + ((MATH_Sin(rewardAngle) * 0xc0) >> 0xc);
					newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
					newInst->matrix.t[2] = inst->matrix.t[2] + ((MATH_Cos(rewardAngle) * 0xc0) >> 0xc);

					if (rewardModelID == STATIC_RELIC)
					{
						newInst->colorRGBA = INST_COLOR_SAPPHIRE_RELIC;
						newInst->flags |= USE_SPECULAR_LIGHT;
						newInst->scale.x = 0x1800;
						newInst->scale.y = 0x1800;
						newInst->scale.z = 0x1800;
					}

					else if (rewardModelID == STATIC_TOKEN)
					{
						tokenGroupID = AH_LEVEL_METADATA[levelID].ctrTokenGroupID;

						// token color
						newInst->colorRGBA = ((u32)AH_WARP_CUPS[tokenGroupID].color[0] << 0x14) | ((u32)AH_WARP_CUPS[tokenGroupID].color[1] << 0xc) |
						                     ((u32)AH_WARP_CUPS[tokenGroupID].color[2] << 0x4);

						newInst->flags |= (DRAW_TRANSPARENT | USE_SPECULAR_LIGHT);

						warppadObj->lightDirToken = AH_WARP_LIGHT_TOKEN[tokenGroupID];

						newInst->scale.x = 0x2000;
						newInst->scale.y = 0x2000;
						newInst->scale.z = 0x2000;
					}

					else
					{
						newInst->scale.x = 0x2800;
						newInst->scale.y = 0x2800;
						newInst->scale.z = 0x2800;
					}

					rewardAngle += 0x555;
				}

				return 1;
			}

			// if relic not owned
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC) == 0)
			{
				// open for relic/token
				t->modelIndex = AH_WP_VISUAL_RELIC_TOKEN_OPEN;

				rewardModelID = STATIC_RELIC;
#ifdef CTR_AP
				{
					// Reward glow: the AP item at this track's (DEST) sapphire
					// relic location.
					int apModel = AP_WarpPadRewardModel(warppadObj->levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC);
					if (apModel >= 0)
						rewardModelID = apModel;
				}
#endif
				newInst = INSTANCE_Birth3D(gGT->modelPtr[rewardModelID], "prize2", t);

				// relic blue
				newInst->colorRGBA = INST_COLOR_SAPPHIRE_RELIC;
#ifdef CTR_AP
				{
					// Tint the relic-time-trial glow by the scouted relic TIER
					// (sapphire/gold/platinum) rather than always-blue.
					int tint = AP_WarpPadRewardTint(warppadObj->levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC);
					if (tint)
						newInst->colorRGBA = tint;
				}
#endif

				newInst->flags |= USE_SPECULAR_LIGHT;

				warppadObj->lightDirRelic = AH_WARP_LIGHT_RELIC[0];

				// copy matrix
				CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
				newInst->matrix.t[0] = inst->matrix.t[0];
				newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
				newInst->matrix.t[2] = inst->matrix.t[2];

				newInst->scale.x = 0x1800;
				newInst->scale.y = 0x1800;
				newInst->scale.z = 0x1800;

				warppadObj->slots.inst[WPIS_OPEN_PRIZE1] = newInst;
			}

			// if token owned
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_CTR_TOKEN) != 0)
			{
				return 1;
			}

			tokenGroupID = AH_LEVEL_METADATA[levelID].ctrTokenGroupID;

			// open for relic/token
			t->modelIndex = AH_WP_VISUAL_RELIC_TOKEN_OPEN;

			rewardModelID = STATIC_TOKEN;
#ifdef CTR_AP
			{
				// Reward glow: the AP item at this track's (DEST) token location.
				int apModel = AP_WarpPadRewardModel(warppadObj->levelID + ADV_REWARD_FIRST_CTR_TOKEN);
				if (apModel >= 0)
					rewardModelID = apModel;
			}
#endif
			newInst = INSTANCE_Birth3D(gGT->modelPtr[rewardModelID], "prize2", t);

			// token color
			newInst->colorRGBA = ((u32)AH_WARP_CUPS[tokenGroupID].color[0] << 0x14) | ((u32)AH_WARP_CUPS[tokenGroupID].color[1] << 0xc) |
			                     ((u32)AH_WARP_CUPS[tokenGroupID].color[2] << 0x4);

			newInst->flags |= (DRAW_TRANSPARENT | USE_SPECULAR_LIGHT);

			warppadObj->lightDirToken = AH_WARP_LIGHT_TOKEN[tokenGroupID];

			// copy matrix
			CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
			newInst->matrix.t[0] = inst->matrix.t[0];
			newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
			newInst->matrix.t[2] = inst->matrix.t[2];

			newInst->scale.x = 0x2000;
			newInst->scale.y = 0x2000;
			newInst->scale.z = 0x2000;

			warppadObj->slots.inst[WPIS_OPEN_PRIZE2] = newInst;

			return 1;

		SlideColTurboTrack:

			// if relic not owned
			if (levelID < AH_WP_ID_FIRST_BATTLE_TRACK)
			{
				if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, levelID + ADV_REWARD_FIRST_SAPPHIRE_RELIC) == 0)
				{
					// SlideCol/TurboTrack
					if (levelID >= AH_WP_ID_SLIDE_COLISEUM)
					{
						t->modelIndex = AH_WP_VISUAL_COLOR_CYCLE_OPEN;
					}
					// open for token/relic
					else if (t->modelIndex != 1)
					{
						t->modelIndex = AH_WP_VISUAL_RELIC_TOKEN_OPEN;
					}

					newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_RELIC], "prize2", t);

					// relic blue
					newInst->colorRGBA = INST_COLOR_SAPPHIRE_RELIC;

					newInst->flags |= USE_SPECULAR_LIGHT;

					warppadObj->lightDirRelic = AH_WARP_LIGHT_RELIC[0];

					newInst->scale.x = 0x1800;
					newInst->scale.y = 0x1800;
					newInst->scale.z = 0x1800;

					warppadObj->slots.inst[WPIS_OPEN_PRIZE1] = newInst;
				}
			}

			for (i = 0; i < 3; i++)
			{
				newInst = warppadObj->slots.inst[WPIS_OPEN_PRIZE1 + i];

				if (newInst == 0)
				{
					continue;
				}

				// copy matrix
				CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
				newInst->matrix.t[0] = inst->matrix.t[0];
				newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
				newInst->matrix.t[2] = inst->matrix.t[2];
			}
		}

		// slide col, turbo track
		else if (levelID < AH_WP_ID_FIRST_BATTLE_TRACK)
		{
			// already unlocked
			t->modelIndex = AH_WP_VISUAL_COMPLETE;

			goto SlideColTurboTrack;
		}

		// battle tracks
		else if ((((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2) || (levelID == AH_WP_ID_SKULL_ROCK) || (levelID == AH_WP_ID_ROCKY_ROAD))
		{
			i = AH_WARP_BATTLE_OFFSETS[levelID - AH_WP_ID_FIRST_BATTLE_TRACK] + ADV_REWARD_FIRST_PURPLE_TOKEN;

			// already unlocked
			t->modelIndex = AH_WP_VISUAL_COMPLETE;

#ifdef CTR_AP
			// AP GLOW: ALWAYS birth the battle-arena prize slot so AH_WarpPad_ThTick's
			// glow pass can drive its model + hide-on-collect off AP checked-state.
			// Mirrors the trophy always-birth (~1413); do NOT gate on the cosmetic
			// crystal bit -- AP_ApplyItems clears it every frame, which left the pad
			// showing a stale vanilla CTR coin that never hid on collect (image-124).
			if ((((u16)(levelID - AH_WP_ID_FIRST_BATTLE_TRACK)) < 2) || (levelID == AH_WP_ID_SKULL_ROCK) || (levelID == AH_WP_ID_ROCKY_ROAD))
#else
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i) == 0)
#endif
			{
				// rainbow
				t->modelIndex = AH_WP_VISUAL_COLOR_CYCLE_OPEN;

				newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_TOKEN], "prize2", t);

				newInst->flags |= USE_SPECULAR_LIGHT;

				tokenGroupID = 4;

				// token color
				newInst->colorRGBA = ((u32)AH_WARP_CUPS[tokenGroupID].color[0] << 0x14) | ((u32)AH_WARP_CUPS[tokenGroupID].color[1] << 0xc) |
				                     ((u32)AH_WARP_CUPS[tokenGroupID].color[2] << 0x4);

				warppadObj->lightDirToken = AH_WARP_LIGHT_TOKEN[tokenGroupID];

				newInst->scale.x = 0x2000;
				newInst->scale.y = 0x2000;
				newInst->scale.z = 0x2000;

				warppadObj->slots.inst[WPIS_OPEN_PRIZE1] = newInst;

				// for matrix copy
				goto SlideColTurboTrack;
			}
		}

		// gem cups
		else if (((u16)(levelID - AH_WP_ID_FIRST_GEM_CUP)) < 5)
		{
			// bit index of gem
			i = (levelID - AH_WP_ID_FIRST_GEM_CUP) + ADV_REWARD_FIRST_GEM;

#ifndef CTR_AP
			// if gem is already unlocked, quit
			if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, i) != 0)
			{
				// beaten
				t->modelIndex = AH_WP_VISUAL_COMPLETE;

				return 1;
			}
#else
			// AP GLOW: ALWAYS birth the gem-cup prize slot (do NOT early-return on the
			// cosmetic gem bit, which AP_ApplyItems clears every frame) so ThTick's
			// glow pass can drive its model + hide-on-collect off AP checked-state.
			// Mirrors the trophy / battle-arena always-birth.
#endif

			// rainbow color
			t->modelIndex = AH_WP_VISUAL_COLOR_CYCLE_OPEN;

			newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_GEM], "prize2", t);

			newInst->flags |= USE_SPECULAR_LIGHT;

			i = levelID - AH_WP_ID_FIRST_GEM_CUP;

			// token color
			newInst->colorRGBA = ((u32)AH_WARP_CUPS[i].color[0] << 0x14) | ((u32)AH_WARP_CUPS[i].color[1] << 0xc) | ((u32)AH_WARP_CUPS[i].color[2] << 0x4);

			warppadObj->slots.inst[WPIS_OPEN_PRIZE1] = newInst;

			// store in Gem array
			warppadObj->lightDirGem = AH_WARP_LIGHT_GEM[i];

			newInst->scale.x = 0x2000;
			newInst->scale.y = 0x2000;
			newInst->scale.z = 0x2000;

			// for matrix copy
			goto SlideColTurboTrack;
		}

		return 1;
	}

	// === if locked ===

	if (!AH_WarpPad_BeginBirth(t, levelID, rebuilding, 3 + (unlockItem_numNeeded >= 10)))
		return 0;

#ifdef CTR_AP
	// A5-1: a seed can ask for 20 or more; split into two real digits, capped
	// at 99 for display only (ap_warppad_digits_logic.h).
	ap_warppad_split_digits(unlockItem_numNeeded, &warppadObj->digit10s, &warppadObj->digit1s);
#else
	if (unlockItem_numNeeded < 10)
	{
		warppadObj->digit10s = 0;
		warppadObj->digit1s = unlockItem_numNeeded;
	}

	else
	{
		warppadObj->digit10s = 1;
		warppadObj->digit1s = unlockItem_numNeeded - 10;
	}
#endif

	// ====== Item ========

	// WPIS_CLOSED_ITEM
	newInst = INSTANCE_Birth3D(gGT->modelPtr[unlockItem_modelID], "reqObj", t);

#ifdef CTR_AP
	// Record which gem colour the destination-keyed ThTick should pin for this
	// pad's closed-req gem hologram (reqGemColour was set alongside the resolved
	// requirement above; -1 for a non-gem/AnyGem requirement = keep the cycle).
	// Recorded for EVERY closed pad -- ThTick only reads it when the icon model
	// IS a gem, so a -1 record is never consumed wrongly. Keyed by the PHYSICAL
	// pad (levelID stays physical throughout LInB), mirroring the relic record
	// in the STATIC_RELIC branch below.
	if (ctr_cfg_active())
	{
		AP_SetWarpReqGemColour(levelID, reqGemColour);
		// Token sibling (issue #19): same record/consume contract; -2 = no
		// resolved token requirement -> ThTick leaves the birth colour alone
		// (the vanilla cup-colour icon must NOT cycle).
		AP_SetWarpReqTokenColour(levelID, reqTokenColour);
	}
#endif

	// copy matrix
	CTR_MatrixCopyRot(&newInst->matrix, &inst->matrix);
	newInst->matrix.t[0] = inst->matrix.t[0];
	newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
	newInst->matrix.t[2] = inst->matrix.t[2];

	newInst->scale.x = 0x2000;
	newInst->scale.y = 0x2000;
	newInst->scale.z = 0x2000;

	// no specular for trophy
	if (unlockItem_modelID != STATIC_TROPHY)
	{
		newInst->flags |= USE_SPECULAR_LIGHT;

		// relic
		if (unlockItem_modelID == STATIC_RELIC)
		{
			// Relic blue color
			newInst->colorRGBA = INST_COLOR_SAPPHIRE_RELIC;

			warppadObj->lightDirRelic = AH_WARP_LIGHT_RELIC[0];

#ifdef CTR_AP
			// Record which tier tint the destination-keyed ThTick should pin for
			// this pad's relic requirement (reqRelicTint was set alongside the
			// resolved requirement above). Keyed by the PHYSICAL pad (levelID stays
			// physical throughout LInB), the pad the requirement belongs to.
			if (ctr_cfg_active())
				AP_SetWarpReqRelicTint(levelID, reqRelicTint);
#endif
		}

		// Key
		else if (unlockItem_modelID == STATIC_KEY)
		{
			// Key color
			newInst->colorRGBA = INST_COLOR_KEY;

			// store in Gem array (intended by ND, not a bug)
			warppadObj->lightDirGem = AH_WARP_LIGHT_GEM[0];
		}

		// Gem
		else if (unlockItem_modelID == STATIC_GEM)
		{
			newInst->colorRGBA = ((u32)AH_WARP_CUPS[0].color[0] << 0x14) | ((u32)AH_WARP_CUPS[0].color[1] << 0xc) | ((u32)AH_WARP_CUPS[0].color[2] << 0x4);

			// store in Gem array
			warppadObj->lightDirGem = AH_WARP_LIGHT_GEM[0];
		}

		// assume token
		else
		{
			i = levelID - AH_WP_ID_FIRST_GEM_CUP;

#ifdef CTR_AP
			// Cosmetic-index fix: `i` is the cup colour ONLY for gem-cup pads
			// (levelID 100..104 -> 0..4). Under AP randomization a NON-cup pad
			// (race/trial/arena, levelID < 100) can carry a Token requirement,
			// making i negative -> AH_WARP_CUPS[i] / AH_WARP_LIGHT_TOKEN[i] read
			// out of bounds (garbage tint / possible bad light dir). Clamp to a
			// valid colour slot; the closed-req token tint is purely cosmetic.
			if (i < 0 || i > 4)
				i = 0;

			// Issue #19: the clamp made every non-cup token REQUIREMENT read as
			// Red (a 1x Purple gate shown as a red token, live report). A resolved
			// specific-colour token req (type 3) births in ITS colour; AnyToken
			// (-1) keeps the clamp start and ThTick cycles it; -2 (no resolved
			// token req, e.g. the vanilla cup rule) keeps the cup-index colour.
			if (ctr_cfg_active() && reqTokenColour >= 0)
				i = reqTokenColour;
#endif

			// token color
			newInst->colorRGBA = ((u32)AH_WARP_CUPS[i].color[0] << 0x14) | ((u32)AH_WARP_CUPS[i].color[1] << 0xc) | ((u32)AH_WARP_CUPS[i].color[2] << 0x4);

			warppadObj->lightDirToken = AH_WARP_LIGHT_TOKEN[i];
		}
	}

	warppadObj->slots.inst[WPIS_CLOSED_ITEM] = newInst;

	// ====== "X" ========

	// WPIS_CLOSED_X
	newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_BIGX], "x", t);

	// copy matrix
	CTR_MatrixSetRotIdentity(&newInst->matrix);
	newInst->matrix.t[0] = inst->matrix.t[0];
	newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
	newInst->matrix.t[2] = inst->matrix.t[2];

	newInst->scale.x = 0x2000;
	newInst->scale.y = 0x2000;
	newInst->scale.z = 0x2000;

	// always face camera
	PSX_GET(newInst->model->headers)[0].flags |= 1;

	warppadObj->slots.inst[WPIS_CLOSED_X] = newInst;

	// ====== "10s" ========

	if (warppadObj->digit10s != 0)
	{
		// WPIS_CLOSED_10S
#ifdef CTR_AP
		// A5-1: the tens digit can be 1 to 9, not only 1.
		newInst = INSTANCE_Birth3D(gGT->modelPtr[ap_warppad_digit_model(warppadObj->digit10s)], "warpnum", t);
#else
		newInst = INSTANCE_Birth3D(gGT->modelPtr[STATIC_BIG1], "warpnum", t);
#endif

		// copy matrix
		CTR_MatrixSetRotIdentity(&newInst->matrix);
		newInst->matrix.t[0] = inst->matrix.t[0];
		newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
		newInst->matrix.t[2] = inst->matrix.t[2];

		newInst->scale.x = 0x2000;
		newInst->scale.y = 0x2000;
		newInst->scale.z = 0x2000;

		// always face camera
		for (i = 0; i < newInst->model->numHeaders; i++)
		{
			PSX_GET(newInst->model->headers)[i].flags |= 1;
		}

		warppadObj->slots.inst[WPIS_CLOSED_10S] = newInst;
	}

	// ====== "1s" ========

	// STATIC_BIG (1-8)
#ifdef CTR_AP
	i = ap_warppad_digit_model(warppadObj->digit1s);
#else
	i = 0x38;
	if (warppadObj->digit1s == 0)
	{
		i = 0x6d; // '0'
	}
	if (warppadObj->digit1s == 9)
	{
		i = 0x6e; // '9'
	}
#endif

	// WPIS_CLOSED_1S
	newInst = INSTANCE_Birth3D(gGT->modelPtr[i], "warpnum", t);

	// copy matrix
	CTR_MatrixSetRotIdentity(&newInst->matrix);
	newInst->matrix.t[0] = inst->matrix.t[0];
	newInst->matrix.t[1] = inst->matrix.t[1] + 0x100;
	newInst->matrix.t[2] = inst->matrix.t[2];

	newInst->scale.x = 0x2000;
	newInst->scale.y = 0x2000;
	newInst->scale.z = 0x2000;

	// always face camera
	for (i = 0; i < newInst->model->numHeaders; i++)
	{
		PSX_GET(newInst->model->headers)[i].flags |= 1;
	}

	warppadObj->slots.inst[WPIS_CLOSED_1S] = newInst;
	return 1;
}
