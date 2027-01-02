#include <common.h>

// NOTE(aalhendi): Resident bindings name the same canonical native storage.
#ifndef SELECT_PROFILE_SPIN_RATE
#define SELECT_PROFILE_SPIN_RATE sdata->LoadSave_SpinRateY
#endif
#ifndef SELECT_PROFILE_LOAD_SAVE_META
#define SELECT_PROFILE_LOAD_SAVE_META data.MetaDataLoadSave
#endif
#ifndef SELECT_PROFILE_PADDED_FORMAT
#define SELECT_PROFILE_PADDED_FORMAT sdata->stringFormat1
#endif
#ifndef SELECT_PROFILE_INTEGER_FORMAT
#define SELECT_PROFILE_INTEGER_FORMAT sdata->stringFormat2
#endif
#ifndef SELECT_PROFILE_LOAD_SAVE_OBJECT
#define SELECT_PROFILE_LOAD_SAVE_OBJECT sdata->ptrLoadSaveObj
#endif
#ifndef SELECT_PROFILE_GREY_COLOR
#define SELECT_PROFILE_GREY_COLOR sdata->greyColor
#endif
#ifndef SELECT_PROFILE_GREEN_COLOR
#define SELECT_PROFILE_GREEN_COLOR sdata->greenColor
#endif
#ifndef SELECT_PROFILE_PERCENT_TEXT
#define SELECT_PROFILE_PERCENT_TEXT ((char *)&sdata->s_percent_sign)
#endif
#ifndef SELECT_PROFILE_HIGHLIGHT_NORMAL
#define SELECT_PROFILE_HIGHLIGHT_NORMAL sdata->menuRowHighlight_Normal
#endif
#ifndef SELECT_PROFILE_HIGHLIGHT_GREEN
#define SELECT_PROFILE_HIGHLIGHT_GREEN sdata->menuRowHighlight_Green
#endif
#ifndef SELECT_PROFILE_INSTANCE_NAME
#define SELECT_PROFILE_INSTANCE_NAME rdata.s_loadsave
#endif
#ifndef SELECT_PROFILE_MENU_GREEN_LOAD_SAVE
#define SELECT_PROFILE_MENU_GREEN_LOAD_SAVE data.menuGreenLoadSave
#endif
#ifndef SELECT_PROFILE_LOAD_SAVE_ICONS
#define SELECT_PROFILE_LOAD_SAVE_ICONS sdata->LoadSaveData
#endif
#ifndef SELECT_PROFILE_SPIN_OFFSET
#define SELECT_PROFILE_SPIN_OFFSET data.spinOffset_LoadSave
#endif
#ifndef SELECT_PROFILE_DESIRED_MENU
#define SELECT_PROFILE_DESIRED_MENU sdata->ptrDesiredMenu
#endif
#ifndef SELECT_PROFILE_MENU_ADVENTURE
#define SELECT_PROFILE_MENU_ADVENTURE data.menuFourAdvProfiles
#endif
#ifndef SELECT_PROFILE_RED_COLOR
#define SELECT_PROFILE_RED_COLOR sdata->redColor
#endif
#ifndef SELECT_PROFILE_GHOST_COLOR
#define SELECT_PROFILE_GHOST_COLOR sdata->ghostIconColor
#endif
#ifndef SELECT_PROFILE_MENU_GHOST
#define SELECT_PROFILE_MENU_GHOST data.menuGhostSelection
#endif
#ifndef SELECT_PROFILE_MENU_WARNING
#define SELECT_PROFILE_MENU_WARNING data.menuWarning2
#endif
#ifndef SELECT_PROFILE_MENU_OVERWRITE
#define SELECT_PROFILE_MENU_OVERWRITE data.menuOverwriteAdv
#endif
#ifndef SELECT_PROFILE_MODE
#define SELECT_PROFILE_MODE sdata->selectProfileState.mode
#endif
#ifndef SELECT_PROFILE_ACTION_ACTIVE
#define SELECT_PROFILE_ACTION_ACTIVE sdata->selectProfileState.actionActive
#endif
#ifndef SELECT_PROFILE_EXIT_TO_PREVIOUS
#define SELECT_PROFILE_EXIT_TO_PREVIOUS sdata->selectProfileState.exitToPrevious
#endif
#ifndef SELECT_PROFILE_ACTION_DONE
#define SELECT_PROFILE_ACTION_DONE sdata->selectProfileState.actionDone
#endif
#ifndef SELECT_PROFILE_OVERWRITE_PROMPT
#define SELECT_PROFILE_OVERWRITE_PROMPT sdata->selectProfileState.overwritePrompt
#endif
#ifndef SELECT_PROFILE_TIMEOUT_PROMPT
#define SELECT_PROFILE_TIMEOUT_PROMPT sdata->selectProfileState.timeoutPrompt
#endif
#ifndef SELECT_PROFILE_TIMER_SAVE_COMPLETE
#define SELECT_PROFILE_TIMER_SAVE_COMPLETE sdata->selectProfileState.timerSaveComplete
#endif
#ifndef SELECT_PROFILE_ACTION
#define SELECT_PROFILE_ACTION sdata->memcardAction
#endif
#ifndef SELECT_PROFILE_SCREEN_TEXT
#define SELECT_PROFILE_SCREEN_TEXT sdata->mcScreenText
#endif
#ifndef SELECT_PROFILE_BUTTON_TAP
#define SELECT_PROFILE_BUTTON_TAP sdata->buttonTapPerPlayer[0]
#endif
#ifndef SELECT_PROFILE_ROW_BACKUP
#define SELECT_PROFILE_ROW_BACKUP sdata->unk_8008d73C_relatedToRowHighlighted
#endif

#ifdef CTR_AP
#include "../ap/ap_charswap.h"
#include "../ap/ap_save_room.h"
#include "../ap/ap_slot_room_logic.h"
#include "../ap/ap_seedcfg.h"
#include "../ap/ap_solo.h"
#include "../ap/ap_net.h"
#include "../ap/ap_hub_name_entry.h"
#include "../ap/ap_adventure_entry.h"
#include <text_box.h>
#include <platform/native_menu.h>
#include <platform/native_memcard.h>
enum RoomGate {
	ROOM_GATE_IDLE, ROOM_GATE_NONE, ROOM_GATE_SLOT_ACTION, ROOM_GATE_CONNECTION_CHOICE,
	ROOM_GATE_DRAFT_EDIT, ROOM_GATE_REPLACE, ROOM_GATE_SAVE_RETRY, ROOM_GATE_RESTORE, ROOM_GATE_CONNECTING,
	ROOM_GATE_CHANGED, ROOM_GATE_FAILED, ROOM_GATE_STORAGE, ROOM_GATE_EDIT,
	ROOM_GATE_DELETE, ROOM_GATE_REMOVE_SEED, ROOM_GATE_COPY, ROOM_GATE_OVERWRITE_COPY
};
static enum RoomGate s_roomGate;
static int s_soloRoomLabelsRequested;
static APSaveRoom s_pickedRoom;
static APSaveRoom s_originalRoom, s_overwriteDraft;
static int s_usingOverwriteDraft, s_overwriteSaveRow = -1;
/* Native SLOTS file: 0x100-byte icon, then RefreshCard_QueueMainSave's 0x1680 bytes. */
static unsigned char s_overwriteBackup[0x100 + 0x1680];
static int s_roomRow, s_newAdventure, s_boundRow = -1, s_activeRoomRow = -1;
static int s_firstSaveRow = -1, s_pendingWriteRow = -1, s_pendingDelete, s_deleteFromLoad;
static int s_detachedHubRow = -1, s_restoringHub;
static APSaveRoom s_pendingBinding;
static char s_roomSeed[256], s_roomFingerprint[17];
static uint64_t s_waitForDataSince;

int SelectProfile_ActiveRoomRow(void) { return s_activeRoomRow; }

void SelectProfile_RoomProfileLabel(int row, char *out, int capacity)
{
	static struct AdvProgress profiles[4];
	static int lastFrame, cached;
	static enum NativeMemcardResult result;
	if (!out || capacity <= 0 || row < 0 || row >= 4) return;
	if (!cached || (unsigned)(sdata->frameCounter - lastFrame) >= 30)
	{
		lastFrame = sdata->frameCounter;
		cached = 1;
		result = NativeMemcard_ReadSaveData("bu00:BASCUS-94426-SLOTS", (unsigned char *)profiles,
			sizeof profiles, 0x100 + OFFSETOF(struct MemcardProfile, advProgress));
	}
	if (result == NATIVE_MEMCARD_NOT_FOUND || (result == NATIVE_MEMCARD_OK && profiles[row].characterID < 0))
		snprintf(out, capacity, "Empty");
	else if (result != NATIVE_MEMCARD_OK)
		snprintf(out, capacity, "Unavailable");
	else
	{
		unsigned char previous[sizeof sdata->gGT->currAdvProfile];
		memcpy(previous, &sdata->gGT->currAdvProfile, sizeof previous);
		GAMEPROG_AdvPercent(&profiles[row]);
		snprintf(out, capacity, "%.*s %d%%", (int)sizeof profiles[row].name, profiles[row].name,
			sdata->gGT->currAdvProfile.completionPercent);
		memcpy(&sdata->gGT->currAdvProfile, previous, sizeof previous);
	}
}

static void SelectProfile_LeaveRoom(void)
{
	AP_Net_LeaveSave();
	s_activeRoomRow = -1;
	s_overwriteSaveRow = -1;
}

static void SelectProfile_OpenAdventureRows(int row)
{
	// Play Solo and room links arrive here without the title's Adventure row.
	AP_AdventureEntry_Apply(sdata->gGT);
	s_newAdventure = 0;
	s_usingOverwriteDraft = 0;
	s_overwriteSaveRow = -1;
	s_detachedHubRow = -1;
	s_restoringHub = 0;
	s_firstSaveRow = -1;
	s_deleteFromLoad = 0;
	s_boundRow = row;
	s_roomGate = ROOM_GATE_IDLE;
	sdata->ptrDesiredMenu = &data.menuFourAdvProfiles;
	SelectProfile_ToggleMode(0x10);
	if (row >= 0) data.menuFourAdvProfiles.rowSelected = row;
}

void SelectProfile_OpenBound(int row)
{
	SelectProfile_OpenAdventureRows(row);
}

void SelectProfile_OpenTitleSlots(void)
{
	SelectProfile_OpenAdventureRows(-1);
}
// A profile belongs to the memory card, not necessarily the connected slot.
// Apply the same authoritative racer as a new Adventure before loading its
// models. The per-frame seat may already have consumed this server revision.
static void SelectProfile_ApplyApRacer(void)
{
	int racer = AP_CharSwap_GarageRacer();
	if (racer < 0)
		return;
	GAME_ADV_PROGRESS.characterID = (s16)racer;
	GAME_CHARACTER_IDS[0] = (s16)racer;
}
#endif

void SelectProfile_QueueLoadHub_MenuProc(struct RectMenu *menu)
{
	struct GameTracker *gGT = GAME_TRACKER;

	// NOTE(aalhendi): Retail stores 0x27 before LOAD_LevelFile records prevLEV.
	gGT->levelID = MAIN_MENU_LEVEL;

	GAME_CHARACTER_IDS[0] = GAME_ADV_PROGRESS.characterID;
#ifdef CTR_AP
	SelectProfile_ApplyApRacer();
#endif
	MainRaceTrack_RequestLoad(gGT->currLEV);
	RECTMENU_Hide(menu);
	return;
}


void SelectProfile_ThTick(struct Thread *t)
{
	struct SelectProfileLoadSaveObj *obj;
	struct SelectProfileLoadSaveIcon *icon;
	u16 i;

	obj = (struct SelectProfileLoadSaveObj *)t->object;
	icon = obj->icons;

	for (i = 0; i < 12; i++, icon++)
	{
		s16 index = (s16)i;
		s16 slot = index % 3;

		{
			s16 spinRate = SELECT_PROFILE_SPIN_RATE[slot];
#if CTR_NATIVE_60FPS
			// Half the step per frame at 60 FPS. Odd rates add the remainder
			// on alternate frames, so every two frames turn by the full rate.
			if (CTR_NATIVE_60FPS_ACTIVE)
			{
				spinRate = (s16)((spinRate / 2) + (((sdata->frameCounter & 1) != 0) ? (spinRate % 2) : 0));
			}
#endif
			icon->rot.y = (s16)(icon->rot.y + spinRate);
		}

#if defined(CTR_NATIVE)
		// NOTE(aalhendi): Menu-storage can keep this thread alive when the
		// load/save icon models were not published for the current level.
		if (icon->inst == NULL)
		{
			continue;
		}
#endif

		ConvertRotToMatrix(&icon->inst->matrix, &icon->rot);

		if (slot != 1)
		{
			SVec3 lightDir;

			lightDir.x = SELECT_PROFILE_LOAD_SAVE_META[index].vec3_specular_inverted.x;
			lightDir.y = SELECT_PROFILE_LOAD_SAVE_META[index].vec3_specular_inverted.y;
			lightDir.z = SELECT_PROFILE_LOAD_SAVE_META[index].vec3_specular_inverted.z;
			Vector_SpecLightSpin3D(icon->inst, &icon->rot, &lightDir);
		}
	}
}


// NOTE(aalhendi): Retail compares the signed halfword formatting flag with one.
void SelectProfile_PrintInteger(int value, int posX, int posY, b16 usePaddedFormat, int color)
{
	char text[64];
	u16 drawColor = color;

	if (usePaddedFormat == 1)
	{
		sprintf(text, SELECT_PROFILE_PADDED_FORMAT, value);
	}
	else
	{
		sprintf(text, SELECT_PROFILE_INTEGER_FORMAT, value);
	}

	DecalFont_DrawLine(text, posX, posY, FONT_BIG, (s16)drawColor);
}


int SelectProfile_UI_ConvertX(int screenX, int scale)
{
	int projectedX = (screenX - SELECT_PROFILE_UI_CENTER_X) * scale;
	if (projectedX < 0)
	{
		projectedX += 0xff;
	}
	return projectedX >> 8;
}


int SelectProfile_UI_ConvertY(int screenY, int scale)
{
	int projectedY = (screenY - SELECT_PROFILE_UI_CENTER_Y) * scale;
	if (projectedY < 0)
	{
		projectedY += 0xff;
	}
	return projectedY >> 8;
}


static __inline__ void SelectProfile_DrawAdvProfile_UpdateIcon(s16 index, int posX, int posY)
{
#if defined(CTR_NATIVE)
	// NOTE(aalhendi): The native menu thread may outlive unavailable icon models.
	if (SELECT_PROFILE_LOAD_SAVE_OBJECT->icons[index].inst == NULL)
	{
		return;
	}
#endif
	SELECT_PROFILE_LOAD_SAVE_OBJECT->icons[index].inst->matrix.t[0] =
	    SelectProfile_UI_ConvertX(posX, SELECT_PROFILE_UI_SCALE);
	SELECT_PROFILE_LOAD_SAVE_OBJECT->icons[index].inst->matrix.t[1] =
	    SelectProfile_UI_ConvertY(posY, SELECT_PROFILE_UI_SCALE);
	SELECT_PROFILE_LOAD_SAVE_OBJECT->icons[index].inst->matrix.t[2] = SELECT_PROFILE_UI_DEPTH;
	SELECT_PROFILE_LOAD_SAVE_OBJECT->icons[index].inst->flags &= ~HIDE_MODEL;
}

void SelectProfile_DrawAdvProfile(struct AdvProgress *adv, int posX, int posY, s16 isHighlighted, s16 slotIndex, s16 menuFlag)
{
	s16 x = posX;
	s16 y = posY;
	Color iconColor;
	RECT profileRect;
	int numberColor;
	int emptyColor;
	int nameColor;
	int percentColor;

	if ((menuFlag & SELECT_PROFILE_DRAW_STYLE_GREEN) != 0)
	{
		numberColor = LIGHT_GREEN;
		emptyColor = FOREST_GREEN;
		nameColor = LIGHT_GREEN;
		percentColor = LIGHT_GREEN;
	}
	else
	{
		numberColor = ORANGE;
		emptyColor = RED;
		nameColor = PERIWINKLE;
		percentColor = WHITE;
	}

	slotIndex *= 3;
	GAMEPROG_AdvPercent(adv);

	if (adv->characterID >= 0)
	{
		int profileTextColor;
		if (menuFlag & SELECT_PROFILE_DRAW_STYLE_GREEN)
			iconColor = ColorCode_Load(&SELECT_PROFILE_GREEN_COLOR);
		else
			iconColor = ColorCode_Load(&SELECT_PROFILE_GREY_COLOR);

		RECTMENU_DrawPolyGT4(GAME_TRACKER->ptrIcons[GAME_CHARACTER_METADATA[adv->characterID].iconID], x + 10, y + 6, &GAME_TRACKER->backBuffer->primMem,
		                     GAME_TRACKER->pushBuffer_UI.ptrOT, iconColor, iconColor, iconColor, iconColor, 1, 0x1000);
		DecalFont_DrawLine(adv->name, x + 0x6c, y + 0x29, FONT_BIG, JUSTIFY_CENTER | nameColor);
		profileTextColor = numberColor | JUSTIFY_RIGHT;
		SelectProfile_PrintInteger(GAME_TRACKER->currAdvProfile.completionPercent, (s16)(x + 0x6a), (s16)(y + 0x17), 0, profileTextColor);
		SelectProfile_PrintInteger(GAME_TRACKER->currAdvProfile.numTrophies, (s16)(x + 0x6a), (s16)(y + 5), 0, profileTextColor);
		SelectProfile_PrintInteger(GAME_TRACKER->currAdvProfile.numKeys, (s16)(x + 0xb5), (s16)(y + 5), 0, profileTextColor);
		SelectProfile_PrintInteger(GAME_TRACKER->currAdvProfile.numRelics, (s16)(x + 0xb5), (s16)(y + 0x17), 0, profileTextColor);
		DecalFont_DrawLine(SELECT_PROFILE_PERCENT_TEXT, x + 0x70, y + 0x17, FONT_BIG, percentColor);

		SelectProfile_DrawAdvProfile_UpdateIcon(slotIndex, x + 0xc3, y + 0x1f);
		slotIndex++;
		SelectProfile_DrawAdvProfile_UpdateIcon(slotIndex, x + 0x78, y + 0xd);
		slotIndex++;
		SelectProfile_DrawAdvProfile_UpdateIcon(slotIndex, x + 0xc3, y + 0xd);
	}
	else
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_EMPTY], x + 0x6c, y + 0x17, FONT_BIG, JUSTIFY_CENTER | emptyColor);
	}

	profileRect.x = x;
	profileRect.y = y;
	profileRect.w = 0xdc;
	profileRect.h = 0x3d;

	if (isHighlighted != 0)
	{
		RECT highlightRect;
		Color *highlightColor = &SELECT_PROFILE_HIGHLIGHT_NORMAL;
		if (menuFlag & SELECT_PROFILE_DRAW_STYLE_GREEN)
			highlightColor = &SELECT_PROFILE_HIGHLIGHT_GREEN;

		highlightRect.x = x + 6;
		highlightRect.y = y + 4;
		highlightRect.w = 0xd0;
		highlightRect.h = 0x35;
		CTR_Box_DrawClearBox(&highlightRect, highlightColor, 1, &GAME_TRACKER->backBuffer->otMem.uiOT[3], &GAME_TRACKER->backBuffer->primMem);
	}
	RECTMENU_DrawInnerRect(&profileRect, (s16)menuFlag, &GAME_TRACKER->backBuffer->otMem.uiOT[3]);
}


void SelectProfile_GetTrackID()
{
	SELECT_PROFILE_MENU_GREEN_LOAD_SAVE.rowSelected = 1;
	GAME_ADV_PROGRESS.HubLevYouSavedOn = GAME_TRACKER->levelID;
}


#ifdef CTR_NATIVE
// NOTE(aalhendi): Retail stores these debug names in EXE RDATA; native does not
// expose the full retail RDATA struct.
static char s_SelectProfileThreadName[] = "LoadSave";
static char s_SelectProfileInstName[] = "loadsave";
#endif

// NOTE(aalhendi): Retail callers pass the draw style as a signed halfword.
void SelectProfile_Init(s16 flags)
{
	struct SelectProfileLoadSaveObj *setupObj;
	struct SelectProfileLoadSaveIcon *icon;
	__typeof__(SELECT_PROFILE_LOAD_SAVE_META[0]) *meta;
	__typeof__(SELECT_PROFILE_LOAD_SAVE_META[0]) *metaBase;
	s16 *spinOffset;
	s32 firstPlayer;
	struct Thread *t;
	u16 i;

	if (SELECT_PROFILE_LOAD_SAVE_OBJECT == 0)
	{
		struct SelectProfileLoadSaveObj *obj;
#ifdef CTR_NATIVE
		char *threadName = &s_SelectProfileThreadName[0];
#else
		char *threadName = rdata.s_LoadSave;
#endif

		t = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct SelectProfileLoadSaveObj), NONE, SMALL, OTHER), SelectProfile_ThTick, threadName,
		                         NULL);
		// NOTE(aalhendi): Native low-RAM audit candidate only. Retail writes
		// through this allocation result before its later null check; keep
		// unpatched until a valid menu repro proves the allocation can fail.
		obj = (struct SelectProfileLoadSaveObj *)t->object;
		SELECT_PROFILE_LOAD_SAVE_OBJECT = obj;
		obj->icons = &SELECT_PROFILE_LOAD_SAVE_ICONS[0];
		memset(obj->icons, 0, sizeof(SELECT_PROFILE_LOAD_SAVE_ICONS));

		obj = SELECT_PROFILE_LOAD_SAVE_OBJECT;
		obj->thread = t;
		if (obj == NULL)
		{
			return;
		}
	}

	// NOTE(aalhendi): Keep the fixed table bases distinct from the advancing
	// metadata pointer and retain the retail player-loop setup lifetimes.
	meta = SELECT_PROFILE_LOAD_SAVE_META;
	i = 0;
	firstPlayer = 1;
	CTR_PSX_OBSERVE_VALUE(firstPlayer);
	metaBase = meta;
	CTR_PSX_OBSERVE_VALUE(metaBase);
	setupObj = SELECT_PROFILE_LOAD_SAVE_OBJECT;
	spinOffset = SELECT_PROFILE_SPIN_OFFSET;
	icon = setupObj->icons;
	for (; i < 12; i++, icon++, meta++)
	{
		struct Instance *inst;
		s16 slot;
		CTR_PSX_OBSERVE_VALUE(spinOffset);


		if (icon->inst == NULL)
		{
			struct Model *model = GAME_TRACKER->modelPtr[meta->modelID];

			if (model != NULL)
			{
#ifdef CTR_NATIVE
				char *instName = &s_SelectProfileInstName[0];
#else
				char *instName = SELECT_PROFILE_INSTANCE_NAME;
#endif

				inst = INSTANCE_Birth3D(model, instName, SELECT_PROFILE_LOAD_SAVE_OBJECT->thread);
				icon->inst = inst;

				if (inst != NULL)
				{
					struct InstDrawPerPlayer *idpp;
					u16 player;

					slot = (s16)i % 3;

					inst->flags |= HIDE_MODEL | SCREENSPACE_INSTANCE;
					if (slot != firstPlayer)
					{
						inst->flags |= USE_SPECULAR_LIGHT;
					}

					idpp = INST_GETIDPP(inst);
					idpp[0].pushBuffer = &GAME_TRACKER->pushBuffer_UI;
					player = 1;
					if (firstPlayer < GAME_TRACKER->numPlyrCurrGame)
					{
						do
						{
							struct Instance *playerInst;
							CTR_PSX_ADD_POINTER_OFFSET(playerInst, inst, (s16)player * sizeof(struct InstDrawPerPlayer));
							INST_GETIDPP(playerInst)->pushBuffer = NULL;
							player++;
						} while ((s16)player < GAME_TRACKER->numPlyrCurrGame);
					}

					if ((flags & SELECT_PROFILE_DRAW_STYLE_GREEN) != 0)
					{
						inst->colorRGBA = (((u8)meta->r >> 1) << 0x14) | ((u8)meta->g << 0xc) | (((u8)meta->b >> 1) << 4);
					}
					else
					{
						inst->colorRGBA = ((u8)meta->r << 0x14) | ((u8)meta->g << 0xc) | ((u8)meta->b << 4);
					}
					inst->scale.x = inst->scale.y = inst->scale.z = metaBase[(s16)i].scale;

					icon->rot.x = icon->rot.y = 0;
					icon->rot.z = spinOffset[(s16)((s16)i % 3)];

					{
						// NOTE(aalhendi): Keep the identity value inside the icon loop.
						u32 unit = 0x1000;
						CTR_PSX_KEEP_VALUE(unit);
						CTR_WriteU32AlignedLE(&inst->matrix.m[0][0], unit);
						CTR_WriteU32AlignedLE(&inst->matrix.m[0][2], 0);
						CTR_WriteU32AlignedLE(&inst->matrix.m[1][1], unit);
						CTR_WriteU32AlignedLE(&inst->matrix.m[2][0], 0);
						inst->matrix.m[2][2] = unit;
					}
				}
			}
		}

		if (icon->inst != NULL)
		{
			icon->inst->flags |= HIDE_MODEL;
		}
	}
}


void SelectProfile_Destroy(void)
{
#ifdef CTR_AP
	s_soloRoomLabelsRequested = 0;
#endif
	if (SELECT_PROFILE_LOAD_SAVE_OBJECT != 0)
	{
		struct SelectProfileLoadSaveIcon *icon = SELECT_PROFILE_LOAD_SAVE_OBJECT->icons;
		struct SelectProfileLoadSaveObj *obj;
		u16 i;

		for (i = 0; i < 12; i++, icon++)
		{
			if (icon->inst != NULL)
			{
				INSTANCE_Death(icon->inst);
#if defined(CTR_NATIVE)
				icon->inst = NULL;
#endif
			}
		}

		obj = SELECT_PROFILE_LOAD_SAVE_OBJECT;
#if defined(CTR_NATIVE)
		obj->thread->funcThTick = NULL;
#endif
		obj->thread->flags |= THREAD_FLAG_DEAD;
		SELECT_PROFILE_LOAD_SAVE_OBJECT = 0;
	}
}


void SelectProfile_AdvPickMode_MenuProc(struct RectMenu *menu)
{
	struct RectMenu *savedMenu = menu;
	s16 state = savedMenu->funcState;
	if (state == RECTMENU_FUNC_STATE_INPUT)
	{
		s16 row = menu->rowSelected;

#ifdef CTR_AP
		// #249: WUMPA SHOP (first row) opens the shop page; the rows below it
		// map back to their retail rows.
		row = (s16)AP_WumpaShopGreenMenuRow(menu, row);
		if (row == AP_WSHOP_GREEN_HANDLED)
			return;
#endif

		switch (row)
		{
		case 0:
		case 1:
		case 2:
#ifdef CTR_AP
			// The retail row, not rowSelected: with the shop row first they differ.
			SelectProfile_ToggleMode((s16)((u16)row | SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE));
#else
			SelectProfile_ToggleMode((s16)((u16)menu->rowSelected | SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE));
#endif
			SELECT_PROFILE_DESIRED_MENU = &SELECT_PROFILE_MENU_ADVENTURE;
			break;
		case -1:
		case 3:
			RECTMENU_Hide(savedMenu);
			SelectProfile_Destroy();
			break;
		}
	}
	else
	{
		SelectProfile_Init((s16)savedMenu->drawStyle);
		SelectProfile_DrawAdvProfile(&GAME_ADV_PROGRESS, 0x92, 0x32, 0, 0, SELECT_PROFILE_DRAW_STYLE_GREEN);
	}
}


void SelectProfile_DrawGhostProfile(struct GhostProfile *profile, int posX, int posY, u32 isHighlighted, int unused, s16 menuFlag, s16 isLoading,
                                    s16 isUnavailable)
{
	// NOTE(aalhendi): Retail consumes signed halfword UI coordinates.
	s16 x = (s16)posX;
	s16 y = (s16)posY;
	s16 highlighted = (s16)isHighlighted;
	RECT profileRect;
	RECT innerRect;

	(void)unused;

	profileRect.x = x;
	profileRect.y = y;
	profileRect.w = 0xc8;
	profileRect.h = 0x29;

	innerRect.x = x + 6;
	innerRect.y = y + 3;
	innerRect.w = 0xbc;
	innerRect.h = 0x23;

	if (isUnavailable != 0)
	{
#ifdef CTR_NATIVE
		// NOTE(aalhendi): Native needs a real Color object for packed palette bytes.
		Color redColorStorage;
		const Color *redColor = &redColorStorage;
#else
		const Color *redColor = (const Color *)&SELECT_PROFILE_RED_COLOR;
#endif

		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_NOT_AVAILABLE], x + 0x64, y + 0x11, FONT_SMALL, JUSTIFY_CENTER | SILVER);
#ifdef CTR_NATIVE
		redColorStorage = ColorCode_Load(&SELECT_PROFILE_RED_COLOR);
#endif
		CTR_Box_DrawClearBox(&innerRect, redColor, ADD_DECAL, GAME_TRACKER->backBuffer->otMem.uiOT, &GAME_TRACKER->backBuffer->primMem);
	}

	if (profile != NULL)
	{
#if defined(CTR_NATIVE)
		int modernRow = unused;
		if ((profile >= &GAME_MEMCARD_STATE.ghostProfile_memcard[0]) &&
		    (profile < &GAME_MEMCARD_STATE.ghostProfile_memcard[SELECT_PROFILE_GHOST_SLOT_COUNT]))
		{
			modernRow = (int)(profile - &GAME_MEMCARD_STATE.ghostProfile_memcard[0]);
		}
		b32 modern = RefreshCard_IsGhostProfileModern(modernRow);
		DecalFont_DrawLine((char *)(modern ? "MODERN" : "LEGACY"), x + 0x64, y + 0x1e, FONT_SMALL,
		                   JUSTIFY_CENTER | (modern ? LIGHT_GREEN : SILVER));
#else
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[GAME_LEVEL_METADATA[profile->trackID].name_LNG], x + 0x64, y + 0x1e, FONT_SMALL, JUSTIFY_CENTER | LIGHT_GREEN);
#endif
		DecalFont_DrawLine(RECTMENU_DrawTime(profile->trackTime), x + 0x78, y + 10, FONT_BIG, JUSTIFY_CENTER | PERIWINKLE);
		RECTMENU_DrawPolyGT4(GAME_TRACKER->ptrIcons[GAME_CHARACTER_METADATA[profile->characterID].iconID], x + 8, y + 5, &GAME_TRACKER->backBuffer->primMem,
		                     GAME_TRACKER->pushBuffer_UI.ptrOT, ColorCode_Load(&SELECT_PROFILE_GHOST_COLOR), ColorCode_Load(&SELECT_PROFILE_GHOST_COLOR),
		                     ColorCode_Load(&SELECT_PROFILE_GHOST_COLOR), ColorCode_Load(&SELECT_PROFILE_GHOST_COLOR), TRANS_50_DECAL, 0x1000);
	}
	else
	{
		DecalFont_DrawLine((isLoading != 0) ? GAME_LANGUAGE_STRINGS[0x6c] : GAME_LANGUAGE_STRINGS[0xb5], x + 0x64, y + 0x11, FONT_SMALL,
		                   (isLoading != 0) ? JUSTIFY_CENTER | PERIWINKLE : JUSTIFY_CENTER | RED);
	}

	if (highlighted != 0)
	{
		Color *highlight = &SELECT_PROFILE_HIGHLIGHT_NORMAL;
		if ((menuFlag & SELECT_PROFILE_DRAW_STYLE_GREEN) != 0)
			highlight = &SELECT_PROFILE_HIGHLIGHT_GREEN;
		CTR_Box_DrawClearBox(&innerRect, highlight, TRANS_50_DECAL, GAME_TRACKER->backBuffer->otMem.uiOT, &GAME_TRACKER->backBuffer->primMem);
	}

	RECTMENU_DrawInnerRect(&profileRect, (s16)menuFlag, GAME_TRACKER->backBuffer->otMem.uiOT);
}


void SelectProfile_MuteCursors(void)
{
	SELECT_PROFILE_MENU_ADVENTURE.state |= MUTE_SOUND_OF_MOVING_CURSOR;
	SELECT_PROFILE_MENU_GHOST.state |= MUTE_SOUND_OF_MOVING_CURSOR;
	SELECT_PROFILE_MENU_WARNING.state |= MUTE_SOUND_OF_MOVING_CURSOR;
}

void SelectProfile_UnMuteCursors(void)
{
	SELECT_PROFILE_MENU_ADVENTURE.state &= ~MUTE_SOUND_OF_MOVING_CURSOR;
	SELECT_PROFILE_MENU_GHOST.state &= ~MUTE_SOUND_OF_MOVING_CURSOR;
	SELECT_PROFILE_MENU_WARNING.state &= ~MUTE_SOUND_OF_MOVING_CURSOR;
}


static __inline__ s16 *SelectProfile_Mode(void)
{
	return &SELECT_PROFILE_MODE;
}

static __inline__ s16 *SelectProfile_TimerSaveComplete(void)
{
	return &SELECT_PROFILE_TIMER_SAVE_COMPLETE;
}

void SelectProfile_ToggleMode(u32 mode)
{
	struct RectMenu *advMenu;
	register s32 styleMask CTR_PSX_REGISTER("$4");

	SELECT_PROFILE_ACTION = mode & SELECT_PROFILE_ACTION_MASK;

	// High nibble selects the profile screen, low nibble selects the action.
	*SelectProfile_Mode() = mode & SELECT_PROFILE_SCREEN_MASK;
#if defined(CTR_NATIVE)
	if (*SelectProfile_Mode() == SELECT_PROFILE_SCREEN_GHOST)
	{
		u16 trackID = (u16)(((mode & SELECT_PROFILE_ACTION_MASK) == SELECT_PROFILE_ACTION_SAVE) ? GAME_TRACKER->levelID : GAME_TRACKER->currLEV);
		RefreshCard_ActivateGhostProfilesForLEV(trackID);
	}
#endif
	SELECT_PROFILE_EXIT_TO_PREVIOUS = 0;
	SELECT_PROFILE_ACTION_DONE = 0;
	SELECT_PROFILE_OVERWRITE_PROMPT = 0;
	SELECT_PROFILE_TIMEOUT_PROMPT = 0;
	*SelectProfile_TimerSaveComplete() = 0;

	SelectProfile_UnMuteCursors();

	// NOTE(aalhendi): Keep the menu base before the shared full-width mask.
	advMenu = &SELECT_PROFILE_MENU_ADVENTURE;
	CTR_PSX_OBSERVE_VALUE(advMenu);
	styleMask = ~SELECT_PROFILE_DRAW_STYLE_GREEN;
	CTR_PSX_KEEP_VALUE_RELAXED(styleMask);
	advMenu->drawStyle &= styleMask;
	SELECT_PROFILE_MENU_OVERWRITE.drawStyle &= styleMask;
	if (*SelectProfile_Mode() == SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE)
	{
		advMenu->drawStyle |= SELECT_PROFILE_DRAW_STYLE_GREEN;
		SELECT_PROFILE_MENU_OVERWRITE.drawStyle |= SELECT_PROFILE_DRAW_STYLE_GREEN;
	}

	SelectProfile_Init((s16)advMenu->drawStyle);

	advMenu->rowSelected = SELECT_PROFILE_ROW_BACKUP;
	SELECT_PROFILE_ACTION_ACTIVE = 0;
}


u32 SelectProfile_InputLogic(struct RectMenu *menu, s16 numRows, u32 confirmFlags)
{
	u32 handled = 0;

	// D-Pad, Cross, Square, Triangle, Circle
	if ((SELECT_PROFILE_BUTTON_TAP & SELECT_PROFILE_INPUT_NAV_CONFIRM) == 0)
	{
		return 0;
	}

	if ((confirmFlags & 1) == 0)
	{
		u16 oldRow = menu->rowSelected;

		if ((SELECT_PROFILE_BUTTON_TAP & BTN_UP) != 0)
		{
			menu->rowSelected = oldRow - 2;
		}
		else
		{
			if ((SELECT_PROFILE_BUTTON_TAP & BTN_DOWN) != 0)
			{
				menu->rowSelected = oldRow + 2;
			}
			else
			{
				if ((SELECT_PROFILE_BUTTON_TAP & (BTN_LEFT | BTN_RIGHT)) != 0)
				{
					menu->rowSelected = oldRow ^ 1;
				}
			}
		}

		if (menu->rowSelected < 0)
		{
			menu->rowSelected = 0;
		}

		if (numRows <= menu->rowSelected)
		{
			menu->rowSelected = numRows - 1;
		}

		if (menu->rowSelected != (s16)oldRow)
		{
			OtherFX_Play(0, 1);
		}

		if (((SELECT_PROFILE_BUTTON_TAP & (BTN_CROSS_one | BTN_CIRCLE)) != 0) && ((numRows != 0) || (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)))
		{
			OtherFX_Play(1, 1);

			if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_UNFORMATTED)
			{
				menu->rowSelected = 0;
			}
			handled = 1;
		}
		else
		{
			if ((SELECT_PROFILE_BUTTON_TAP & (BTN_TRIANGLE | BTN_SQUARE_one)) != 0)
			{
				OtherFX_Play(2, 1);
				handled = 1;
				menu->rowSelected = -1;
			}
		}
	}
	else
	{
		if ((SELECT_PROFILE_BUTTON_TAP & (BTN_TRIANGLE | BTN_SQUARE_one)) != 0)
		{
			OtherFX_Play(2, 1);
			handled = 1;
			menu->rowSelected = -1;
		}

		if (((confirmFlags & 2) != 0) && ((SELECT_PROFILE_BUTTON_TAP & (BTN_CROSS_one | BTN_CIRCLE)) != 0))
		{
			OtherFX_Play(1, 1);
			handled = 1;
		}
	}

	RECTMENU_ClearInput();
	return handled;
}


extern struct RectMenu menu224;
extern struct RectMenu menu224NoSave;

#ifndef SELECT_PROFILE_MEMCARD_BUFFER
#define SELECT_PROFILE_MEMCARD_BUFFER sdata->ptrToMemcardBuffer2
#endif
#ifndef SELECT_PROFILE_MESSAGE_RECT_BYTES
#define SELECT_PROFILE_MESSAGE_RECT_BYTES sdata->unk_BeforeTokenMenu
#endif
#ifndef SELECT_PROFILE_GHOST_TAPE
#define SELECT_PROFILE_GHOST_TAPE sdata->ptrGhostTapePlaying
#endif
#ifndef SELECT_PROFILE_FREE_BYTES
#define SELECT_PROFILE_FREE_BYTES sdata->memoryCard_SizeRemaining
#endif
#ifndef SELECT_PROFILE_SAVE_CUP
#define SELECT_PROFILE_SAVE_CUP sdata->boolSaveCupProgress
#endif
#ifndef SELECT_PROFILE_UNK_8008D928
#define SELECT_PROFILE_UNK_8008D928 sdata->unk_memcardRelated_8008d928
#endif
#ifndef SELECT_PROFILE_DATA_OUTDATED
#define SELECT_PROFILE_DATA_OUTDATED sdata->boolMemcardDataOutdated
#endif
#ifndef SELECT_PROFILE_UNK_8008D95C
#define SELECT_PROFILE_UNK_8008D95C sdata->unk8008d95c
#endif
#ifndef SELECT_PROFILE_UNK_8008D964
#define SELECT_PROFILE_UNK_8008D964 sdata->unk8008d964
#endif
#ifndef SELECT_PROFILE_ADV_INDEX
#define SELECT_PROFILE_ADV_INDEX sdata->advProfileIndex
#endif
#ifndef SELECT_PROFILE_FRAME_COUNTER
#define SELECT_PROFILE_FRAME_COUNTER sdata->frameCounter
#endif
#ifndef SELECT_PROFILE_ERROR_FLAG
#define SELECT_PROFILE_ERROR_FLAG sdata->boolError
#endif
#ifndef SELECT_PROFILE_FONT_HEIGHT
#define SELECT_PROFILE_FONT_HEIGHT data.font_charPixHeight
#endif
#ifndef SELECT_PROFILE_MESSAGE_SCREENS
#define SELECT_PROFILE_MESSAGE_SCREENS data.messageScreens
#endif
#ifndef SELECT_PROFILE_GHOST_TEXT
#define SELECT_PROFILE_GHOST_TEXT data.lngIndex_LoadSave
#endif
#ifndef SELECT_PROFILE_ADV_TEXT
#define SELECT_PROFILE_ADV_TEXT data.lngStringsSaveLoadDelete
#endif
#ifndef SELECT_PROFILE_MENU_SUBMIT_NAME
#define SELECT_PROFILE_MENU_SUBMIT_NAME data.menuSubmitName
#endif
#ifndef SELECT_PROFILE_MENU_QUEUE_LOAD_HUB
#define SELECT_PROFILE_MENU_QUEUE_LOAD_HUB data.menuQueueLoadHub
#endif
#ifndef SELECT_PROFILE_MENU_OVERWRITE_GHOST
#define SELECT_PROFILE_MENU_OVERWRITE_GHOST data.menuOverwriteGhost
#endif
#ifndef SELECT_PROFILE_MENU_SAVE_GAME
#define SELECT_PROFILE_MENU_SAVE_GAME data.menuSaveGame
#endif

static __inline__ s16 *SelectProfile_AllProfiles_Mode(void)
{
	return &SELECT_PROFILE_MODE;
}

static __inline__ s16 *SelectProfile_AllProfiles_ActionActive(void)
{
	return &SELECT_PROFILE_ACTION_ACTIVE;
}

static __inline__ s16 *SelectProfile_AllProfiles_ExitToPrevious(void)
{
	return &SELECT_PROFILE_EXIT_TO_PREVIOUS;
}

static __inline__ s16 *SelectProfile_AllProfiles_ActionDone(void)
{
	return &SELECT_PROFILE_ACTION_DONE;
}

static __inline__ s16 *SelectProfile_AllProfiles_OverwritePrompt(void)
{
	return &SELECT_PROFILE_OVERWRITE_PROMPT;
}

static __inline__ s16 *SelectProfile_AllProfiles_TimeoutPrompt(void)
{
	return &SELECT_PROFILE_TIMEOUT_PROMPT;
}

static __inline__ s16 *SelectProfile_AllProfiles_TimerSaveComplete(void)
{
	return &SELECT_PROFILE_TIMER_SAVE_COMPLETE;
}

static __inline__ struct MemcardProfile *SelectProfile_MemcardProfile(void)
{
	return (struct MemcardProfile *)SELECT_PROFILE_MEMCARD_BUFFER;
}


static __inline__ int SelectProfile_AdvProfileOccupied(int slot)
{
	return SelectProfile_MemcardProfile()->advProgress[slot].characterID >= 0;
}

static __inline__ void SelectProfile_CopyGameProgressToCard(void)
{
	RaceConfig_SaveGameOptions();
	GAMEPROG_SaveCupProgress();
	GAMEPROG_SyncGameAndCard(&SelectProfile_MemcardProfile()->gameSave.progress, &GAME_SAVE.progress);
	SelectProfile_MemcardProfile()->gameSave = GAME_SAVE;
}

static __inline__ void SelectProfile_LoadAdvSlot(int slot)
{
	GAMEPROG_SyncGameAndCard(&SelectProfile_MemcardProfile()->gameSave.progress, &GAME_SAVE.progress);
	memcpy(&GAME_ADV_PROGRESS, &SelectProfile_MemcardProfile()->advProgress[slot], sizeof(GAME_ADV_PROGRESS));
	GAME_CHARACTER_IDS[0] = GAME_ADV_PROGRESS.characterID;
#ifdef CTR_AP
	SelectProfile_ApplyApRacer();
#endif
	// Fork addition: a profile that beat Oxide before he was playable unlocks
	// him too (the bit is set on the win since, game/222.c).
	if (CHECK_ADV_BIT(GAME_ADV_PROGRESS.rewards, ADV_REWARD_BEAT_OXIDE_FIRST))
	{
		UNLOCK_ADV_BIT(GAME_SAVE.progress.unlocks, GAME_UNLOCK_BIT_OXIDE);
	}
	memcpy(GAME_TRACKER->prevNameEntered, GAME_ADV_PROGRESS.name, sizeof(GAME_TRACKER->prevNameEntered));
#if defined(CTR_NATIVE)
	NativeRecompAch_OnSaveLoaded();
#endif
}

static __inline__ void SelectProfile_LoadAdvProfile(struct RectMenu *menu)
{
	SelectProfile_LoadAdvSlot(menu->rowSelected);
}

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
// The Adventure save path with room bindings: an overwrite commits only when the
// card still holds what the prompt showed, and the slot's room binding is
// written by SelectProfile_RoomCardWritten once the card write succeeded.
static void SelectProfile_SaveAdvSlot(int slot)
{
	struct MemcardProfile *memcard = SelectProfile_MemcardProfile();

	if (s_overwriteSaveRow >= 0)
	{
		const int offset = 0x100 + OFFSETOF(struct MemcardProfile, advProgress) + slot * sizeof(struct AdvProgress);
		char fingerprint[17];
		if (slot != s_overwriteSaveRow || !AP_SaveRoom_CanCommitBinding(slot, &s_overwriteDraft) ||
		    NativeMemcard_ReadSaveData("bu00:BASCUS-94426-SLOTS", s_overwriteBackup, sizeof s_overwriteBackup, 0) != NATIVE_MEMCARD_OK)
		{
			s_roomGate = ROOM_GATE_SAVE_RETRY;
			return;
		}
		AP_SaveRoom_Fingerprint(s_overwriteBackup + offset, sizeof(struct AdvProgress), fingerprint);
		if (strcmp(fingerprint, s_roomFingerprint) ||
		    memcmp(s_overwriteBackup + 0x100 + OFFSETOF(struct MemcardProfile, advProgress), memcard->advProgress, sizeof memcard->advProgress))
		{
			s_roomGate = ROOM_GATE_SAVE_RETRY;
			return;
		}
	}
	SELECT_PROFILE_ROW_BACKUP = slot;
	SelectProfile_CopyGameProgressToCard();
	memcard->advProgress[slot] = GAME_ADV_PROGRESS;
	if (sdata->memcardSlot == 0 && s_activeRoomRow >= 0)
	{
		s_pendingDelete = 0;
		if (s_overwriteSaveRow == slot)
			s_pendingBinding = s_overwriteDraft;
		if (s_overwriteSaveRow == slot || AP_SaveRoom_Read(s_activeRoomRow, &s_pendingBinding))
		{
			s_pendingWriteRow = slot;
			// Only the successful card-write callback publishes this binding.
			s_pendingBinding.startAtBeach = 0;
			AP_SaveRoom_Fingerprint(&memcard->advProgress[slot], sizeof GAME_ADV_PROGRESS, s_pendingBinding.fingerprint);
		}
	}
	MEMCARD_SetIcon(0);
	RefreshCard_StartMemcardAction(3);
	SELECT_PROFILE_UNK_8008D928 = 1;
	*SelectProfile_AllProfiles_ActionActive() = 1;
}
#endif

static __inline__ void SelectProfile_SaveAdvProfile(struct RectMenu *menu)
{
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	SelectProfile_SaveAdvSlot(menu->rowSelected);
	return;
#endif
	register u16 selectedRow CTR_PSX_REGISTER("$2") = menu->rowSelected;
	CTR_PSX_KEEP_VALUE(selectedRow);
	CTR_PSX_STORE_HALF(SELECT_PROFILE_ROW_BACKUP, selectedRow);
	RaceConfig_SaveGameOptions();
	GAMEPROG_SaveCupProgress();
	GAMEPROG_SyncGameAndCard(&SelectProfile_MemcardProfile()->gameSave.progress, &GAME_SAVE.progress);
	memcpy(&SelectProfile_MemcardProfile()->advProgress[menu->rowSelected], &GAME_ADV_PROGRESS, sizeof(GAME_ADV_PROGRESS));
	memcpy(&SelectProfile_MemcardProfile()->gameSave, &GAME_SAVE, sizeof(GAME_SAVE));
	MEMCARD_SetIcon(0);
	RefreshCard_StartMemcardAction(3);
	SELECT_PROFILE_UNK_8008D928 = 1;
	*SelectProfile_AllProfiles_ActionActive() = 1;
}

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
static int SelectProfile_RestoreOverwrite(void)
{
	if (NativeMemcard_WriteSaveData("bu00:BASCUS-94426-SLOTS", s_overwriteBackup, 0x100,
	                               s_overwriteBackup + 0x100, 0x1680) != NATIVE_MEMCARD_OK) return 0;
	memcpy(sdata->ptrToMemcardBuffer2, s_overwriteBackup + 0x100, 0x1680);
	return 1;
}

/* RefreshCard calls this only for the actual native card write, before it
   reports the result to the menu. A failed card write leaves bindings alone. */
void SelectProfile_RoomCardWritten(int ok)
{
	int row = s_pendingWriteRow;
	s_pendingWriteRow = -1;
	if (row < 0) return;
	APSaveRoom empty = {0};
	int committingOverwrite = !s_pendingDelete && row == s_overwriteSaveRow;
	if (!ok && !committingOverwrite) return;
	int written = committingOverwrite ? ok && AP_SaveRoom_CommitBinding(row, &s_pendingBinding) :
		AP_SaveRoom_Write(row, s_pendingDelete ? &empty : &s_pendingBinding);
	if (!written)
	{
		s_roomGate = ROOM_GATE_STORAGE;
		if (committingOverwrite)
			s_roomGate = SelectProfile_RestoreOverwrite() ? ROOM_GATE_SAVE_RETRY : ROOM_GATE_RESTORE;
		return;
	}
	if (!s_pendingDelete)
	{
		s_activeRoomRow = row;
		if (committingOverwrite) s_overwriteSaveRow = -1;
	}
	else
	{
		if (row == s_activeRoomRow) SelectProfile_LeaveRoom();
		if (s_pendingBinding.kind == AP_SAVE_ROOM_SOLO && AP_SaveRoom_CountSolo(s_pendingBinding.roomId) == 0)
			s_roomGate = ROOM_GATE_REMOVE_SEED;
	}
}

static void SelectProfile_DeleteRoomRow(void)
{
	if (!AP_SaveRoom_Read(s_roomRow, &s_pendingBinding))
	{
		s_roomGate = ROOM_GATE_STORAGE;
		return;
	}
	s_pendingDelete = 1;
	s_pendingWriteRow = s_roomRow;
	s_roomGate = ROOM_GATE_IDLE;
	GAMEPROG_NewProfile_InsideAdv(&SelectProfile_MemcardProfile()->advProgress[s_roomRow]);
	MEMCARD_SetIcon(0);
	RefreshCard_StartMemcardAction(3);
	SELECT_PROFILE_UNK_8008D928 = 1;
	*SelectProfile_AllProfiles_ActionActive() = 1;
}

static void SelectProfile_BeginRoom(int row)
{
	if (*SelectProfile_AllProfiles_Mode() == 0x20 && s_activeRoomRow >= 0)
		s_detachedHubRow = s_activeRoomRow;
	s_roomRow = row;
	s_roomSeed[0] = 0;
	s_waitForDataSince = 0;
	SelectProfile_LeaveRoom();
	if (s_usingOverwriteDraft)
		s_pickedRoom = s_overwriteDraft;
	else if (!AP_SaveRoom_Read(row, &s_pickedRoom))
	{
		s_roomGate = ROOM_GATE_STORAGE;
		return;
	}
	const struct AdvProgress *profile = &SelectProfile_MemcardProfile()->advProgress[row];
	AP_SaveRoom_Fingerprint(profile, sizeof *profile, s_roomFingerprint);
	switch (s_pickedRoom.kind)
	{
	case AP_SAVE_ROOM_NONE:
		s_roomGate = ROOM_GATE_NONE;
		return;
	case AP_SAVE_ROOM_SOLO:
		if (!AP_Solo_SessionStartPlayer(s_pickedRoom.roomId, s_pickedRoom.player))
		{
			s_roomGate = ROOM_GATE_FAILED;
			return;
		}
		break;
	case AP_SAVE_ROOM_HOSTED:
		if (!s_pickedRoom.server[0] || !s_pickedRoom.player[0])
		{
			s_roomGate = ROOM_GATE_FAILED;
			return;
		}
		AP_Net_Reconnect(s_pickedRoom.server, s_pickedRoom.player, s_pickedRoom.password);
		break;
	}
	s_roomGate = ROOM_GATE_CONNECTING;
}

void SelectProfile_ReconnectActive(int row)
{
	if (row < 0 || row != s_activeRoomRow) return;
	s_newAdventure = 0;
	s_boundRow = -1;
	SelectProfile_ToggleMode(0x20);
	data.menuFourAdvProfiles.rowSelected = row;
	sdata->ptrDesiredMenu = &data.menuFourAdvProfiles;
	s_restoringHub = 1;
	SelectProfile_BeginRoom(row);
}

static void SelectProfile_ApplyRoom(struct RectMenu *menu)
{
	if (s_pickedRoom.kind != AP_SAVE_ROOM_NONE)
	{
		s_pickedRoom.startAtBeach = AP_SlotStartAtBeach(s_pickedRoom.startAtBeach,
		    s_pickedRoom.seed, s_roomSeed, s_newAdventure);
		snprintf(s_pickedRoom.seed, sizeof s_pickedRoom.seed, "%s", s_roomSeed);
		if (!s_newAdventure)
			snprintf(s_pickedRoom.fingerprint, sizeof s_pickedRoom.fingerprint, "%s", s_roomFingerprint);
		if (!s_usingOverwriteDraft && !AP_SaveRoom_Write(s_roomRow, &s_pickedRoom))
		{
			SelectProfile_LeaveRoom();
			s_roomGate = ROOM_GATE_STORAGE;
			return;
		}
	}
	s_roomGate = ROOM_GATE_IDLE;
	s_activeRoomRow = s_roomRow;
	s_detachedHubRow = -1;
	menu->rowSelected = s_roomRow;
	sdata->unk_8008d73C_relatedToRowHighlighted = s_roomRow;
	if (s_restoringHub)
	{
		// Return to the in-memory hub after cancelling a different row.
		// Its unsaved progress was never replaced with either card profile.
		s_restoringHub = 0;
		*SelectProfile_AllProfiles_ActionActive() = 1;
		*SelectProfile_AllProfiles_ExitToPrevious() = 1;
		sdata->boolError = 1;
		return;
	}
	if (s_newAdventure)
	{
		if (s_usingOverwriteDraft)
		{
			s_overwriteDraft = s_pickedRoom;
			s_overwriteSaveRow = s_roomRow;
			s_usingOverwriteDraft = 0;
		}
		s_newAdventure = 0;
		SelectProfile_InitAndDestroy();
		RefreshCard_StopMemcardAction();
		MM_Title_KillThread();
		GAMEPROG_NewProfile_InsideAdv(&sdata->advProgress);
		sdata->advProfileIndex = s_roomRow;
		s_firstSaveRow = s_roomRow;
		sdata->mainMenuState = MAIN_MENU_ADVENTURE;
		MainRaceTrack_RequestLoad((s16)AP_HubNameEntry_NewAdventureLevel());
		return;
	}
	SelectProfile_LoadAdvSlot(s_roomRow);
	if (s_pickedRoom.startAtBeach)
		sdata->advProgress.HubLevYouSavedOn = N_SANITY_BEACH;
	*SelectProfile_AllProfiles_ActionActive() = 1;
	*SelectProfile_AllProfiles_ActionDone() = 1;
	sdata->boolError = 1;
}

void SelectProfile_OverwriteDraftResult(const APSaveRoom *room)
{
	if (s_roomGate != ROOM_GATE_DRAFT_EDIT) return;
	if (room) s_overwriteDraft = *room;
	s_roomGate = room ? ROOM_GATE_REPLACE : ROOM_GATE_CONNECTION_CHOICE;
}

static void SelectProfile_DrawOverwriteIdentity(const APSaveRoom *room)
{
	char player[96], detail[384] = "";
	if (room->kind == AP_SAVE_ROOM_NONE)
		snprintf(player, sizeof player, "Play offline");
	else
		snprintf(player, sizeof player, "%s: %s", room->kind == AP_SAVE_ROOM_SOLO ? "Solo" : "Online", room->player);
	if (room->kind == AP_SAVE_ROOM_HOSTED && AP_SaveRoom_ShowAddress())
		snprintf(detail, sizeof detail, "%s", room->server);
	if (room->kind == AP_SAVE_ROOM_SOLO && !AP_Solo_CachedRoomLabel(room->roomId, room->player, detail, sizeof detail))
		snprintf(detail, sizeof detail, "%s", room->seed[0] ? room->seed : room->roomId);
	unsigned int *ot = sdata->gGT->backBuffer->otMem.uiOT;
	DecalFont_DrawLineBox(player, 256, 99, 464, FONT_SMALL, JUSTIFY_CENTER | WHITE, TEXT_MARQUEE, TEXT_SLOT_CONNECTION, ot);
	if (detail[0])
		DecalFont_DrawLineBox(detail, 256, 113, 464, FONT_SMALL, JUSTIFY_CENTER | WHITE, TEXT_MARQUEE, TEXT_SLOT_SOLO_VALUE, ot);
}

/* Poll the same per-room sync barrier used for door history. That barrier
   includes the first inventory replay, empty item queue, and storage reply. */
static int SelectProfile_RoomFrame(struct RectMenu *menu)
{
	if (s_roomGate == ROOM_GATE_IDLE) return 0;
	// The grid reveals these persistent screenspace models as each row draws.
	// A room prompt takes over before DrawAll can hide them for the next frame.
	struct SelectProfileLoadSaveObj *obj = (struct SelectProfileLoadSaveObj *)sdata->ptrLoadSaveObj;
	if (obj)
	{
		for (int i = 0; i < 12; ++i)
		{
			struct Instance *inst = obj->icons[i].inst;
			if (inst) inst->flags |= HIDE_MODEL;
		}
	}
	unsigned tap = sdata->buttonTapPerPlayer[0];
	int confirm = (tap & BTN_CROSS_one) != 0;
	const char *prompt = "", *options = "@: Back";
	const char *backRow = NULL;
	int promptY = 0x50;
	char message[256];
	if ((tap & (BTN_CIRCLE | BTN_TRIANGLE)) && s_roomGate != ROOM_GATE_RESTORE)
	{
		if (s_roomGate == ROOM_GATE_SAVE_RETRY)
		{
			s_firstSaveRow = s_overwriteSaveRow;
			SelectProfile_InitAndDestroy();
			RefreshCard_StopMemcardAction();
			sdata->ptrDesiredMenu = &data.menuSubmitName;
			SubmitName_RestoreName(0);
		}
		if (s_roomGate == ROOM_GATE_CONNECTING || s_roomGate == ROOM_GATE_CHANGED ||
		    s_roomGate == ROOM_GATE_FAILED) SelectProfile_LeaveRoom();
		if (s_roomGate == ROOM_GATE_REPLACE || s_usingOverwriteDraft)
			s_roomGate = ROOM_GATE_CONNECTION_CHOICE;
		else if (s_roomGate == ROOM_GATE_CONNECTION_CHOICE)
			s_roomGate = ROOM_GATE_SLOT_ACTION;
		else
			s_roomGate = ROOM_GATE_IDLE;
		s_usingOverwriteDraft = 0;
		s_newAdventure = 0;
		s_restoringHub = 0;
		if (s_deleteFromLoad && s_pendingWriteRow < 0 && !*SelectProfile_AllProfiles_ActionActive())
			s_deleteFromLoad = 0;
		RECTMENU_ClearInput();
		return 1;
	}
	switch (s_roomGate)
	{
	case ROOM_GATE_DELETE:
		snprintf(message, sizeof message, "Delete Slot %d (%.*s)?", s_roomRow + 1,
			(int)sizeof sdata->advProgress.name, SelectProfile_MemcardProfile()->advProgress[s_roomRow].name);
		prompt = message;
		options = "*: Delete save   @: Keep";
		if (confirm) SelectProfile_DeleteRoomRow();
		break;
	case ROOM_GATE_REMOVE_SEED:
		prompt = "Last linked save deleted. Delete the local seed and server progress too?";
		options = "*: Delete files   @: Keep files";
		if (confirm)
			s_roomGate = AP_Solo_RoomDelete(s_pendingBinding.roomId) ? ROOM_GATE_IDLE : ROOM_GATE_STORAGE;
		break;
	case ROOM_GATE_SLOT_ACTION:
		snprintf(message, sizeof message, "Slot %d (%.*s)", s_roomRow + 1,
			(int)sizeof sdata->advProgress.name, SelectProfile_MemcardProfile()->advProgress[s_roomRow].name);
		prompt = message;
		options = "*: Continue   [: Overwrite";
		backRow = "@: Back";
		if (confirm) SelectProfile_BeginRoom(s_roomRow);
		else if (tap & BTN_SQUARE_one)
			s_roomGate = AP_SaveRoom_Read(s_roomRow, &s_originalRoom) ? ROOM_GATE_CONNECTION_CHOICE : ROOM_GATE_STORAGE;
		break;
	case ROOM_GATE_CONNECTION_CHOICE:
		snprintf(message, sizeof message, "Choose a connection for Slot %d", s_roomRow + 1);
		prompt = message;
		promptY = 0x40;
		SelectProfile_DrawOverwriteIdentity(&s_originalRoom);
		options = s_originalRoom.kind == AP_SAVE_ROOM_NONE ? "*: Play offline   [: Set up" : "*: Use current   [: Set up";
		backRow = "@: Back";
		if (confirm)
		{
			s_overwriteDraft = s_originalRoom;
			s_roomGate = ROOM_GATE_REPLACE;
		}
		else if (tap & BTN_SQUARE_one)
		{
			s_roomGate = ROOM_GATE_DRAFT_EDIT;
			APSaveRoom empty = {0};
			MM_ConfigOpenSaveRoomDraft(s_roomRow, menu, &empty);
		}
		break;
	case ROOM_GATE_DRAFT_EDIT: return 1;
	case ROOM_GATE_SAVE_RETRY:
		prompt = "Could not save this Adventure and connection.";
		options = "*: Retry   @: Back";
		if (confirm)
		{
			s_roomGate = ROOM_GATE_IDLE;
			SelectProfile_SaveAdvSlot(s_overwriteSaveRow);
		}
		break;
	case ROOM_GATE_RESTORE:
		prompt = "Could not restore the previous save.";
		options = "*: Retry restore";
		if (confirm && SelectProfile_RestoreOverwrite()) s_roomGate = ROOM_GATE_SAVE_RETRY;
		break;
	case ROOM_GATE_REPLACE:
		snprintf(message, sizeof message, "Overwrite Slot %d (%.*s)?", s_roomRow + 1,
			(int)sizeof sdata->advProgress.name, SelectProfile_MemcardProfile()->advProgress[s_roomRow].name);
		prompt = message;
		promptY = 0x40;
		SelectProfile_DrawOverwriteIdentity(&s_overwriteDraft);
		options = "*: Overwrite   @: Back";
		if (confirm)
		{
			s_newAdventure = 1;
			s_usingOverwriteDraft = 1;
			SelectProfile_BeginRoom(s_roomRow);
			if (s_roomGate == ROOM_GATE_NONE) SelectProfile_ApplyRoom(menu);
		}
		break;
	case ROOM_GATE_COPY:
	case ROOM_GATE_OVERWRITE_COPY:
		snprintf(message, sizeof message, s_roomGate == ROOM_GATE_COPY ?
			"Copy this save to Slot %d? It will use the same room." : "Replace the existing Adventure in Slot %d?", s_roomRow + 1);
		prompt = message;
		options = "*: Confirm   @: Back";
		if (confirm)
		{
			if (s_roomGate == ROOM_GATE_COPY && SelectProfile_AdvProfileOccupied(s_roomRow))
				s_roomGate = ROOM_GATE_OVERWRITE_COPY;
			else
			{
				s_roomGate = ROOM_GATE_IDLE;
				SelectProfile_SaveAdvSlot(s_roomRow);
				*SelectProfile_AllProfiles_TimerSaveComplete() = FPS_DOUBLE(0x3c);
			}
		}
		break;
	case ROOM_GATE_EDIT:
		SelectProfile_BeginRoom(s_roomRow);
		return 1;
	case ROOM_GATE_NONE:
		prompt = "This save has no room.";
		options = "*: Set up   [: Play offline";
		backRow = "@: Back";
		if (confirm)
		{
			s_roomGate = ROOM_GATE_EDIT;
			MM_ConfigOpenSaveRoom(s_roomRow, menu);
		}
		else if (tap & BTN_SQUARE_one) SelectProfile_ApplyRoom(menu);
		break;
	case ROOM_GATE_CONNECTING:
	{
		prompt = s_pickedRoom.kind == AP_SAVE_ROOM_SOLO ? "Starting your local seed..." : "Connecting...";
		int status = ap_net_status(), racer;
		if (status == AP_NET_STATUS_CONNECTED && !s_waitForDataSince) s_waitForDataSince = SDL_GetTicks();
		int failed = status == AP_NET_STATUS_ERROR || status == AP_NET_STATUS_UNREACHABLE ||
			status == AP_NET_STATUS_RETRY_STOPPED || (s_waitForDataSince && SDL_GetTicks() - s_waitForDataSince > 30000) ||
			(s_pickedRoom.kind == AP_SAVE_ROOM_SOLO && AP_Solo_SessionState() == AP_SOLO_SESSION_FAILED);
		int synchronized = ap_net_doors_ready() && (!ctr_cfg.character_phase_present || ap_net_character_known(&racer));
		ap_net_seed_name(s_roomSeed, sizeof s_roomSeed);
		switch (AP_SlotRoomSyncDecision(failed, synchronized, s_roomSeed, s_pickedRoom.seed,
		        s_newAdventure, s_roomFingerprint, s_pickedRoom.fingerprint))
		{
		case AP_SLOT_WAIT: break;
		case AP_SLOT_FAILED: s_roomGate = ROOM_GATE_FAILED; break;
		case AP_SLOT_CONFIRM: s_roomGate = ROOM_GATE_CHANGED; break;
		case AP_SLOT_APPLY: SelectProfile_ApplyRoom(menu); break;
		}
		break;
	}
	case ROOM_GATE_CHANGED:
		prompt = strcmp(s_pickedRoom.seed, s_roomSeed) && s_pickedRoom.seed[0]
		             ? "The room seed changed. Use this save here?"
		             : "This save changed outside the game. Load it here?";
		options = "*: Load   @: Back";
		if (confirm) SelectProfile_ApplyRoom(menu);
		break;
	case ROOM_GATE_FAILED:
		if (s_pickedRoom.kind == AP_SAVE_ROOM_SOLO)
			snprintf(message, sizeof message, "%s", AP_Solo_SessionError());
		else
			snprintf(message, sizeof message, "Can't reach %s. %.96s", AP_SaveRoom_ShowAddress() ? s_pickedRoom.server : "server",
				!s_pickedRoom.server[0] || !s_pickedRoom.player[0] ? "Server and player name are required." :
				ap_net_status() == AP_NET_STATUS_ERROR ? ap_net_last_error() : "No answer.");
		prompt = message[0] ? message : "Could not open this room.";
		options = "*: Retry   [: Edit";
		backRow = "@: Back";
		if (confirm) SelectProfile_BeginRoom(s_roomRow);
		else if (tap & BTN_SQUARE_one)
		{
			if (s_usingOverwriteDraft)
			{
				SelectProfile_LeaveRoom();
				s_usingOverwriteDraft = s_newAdventure = 0;
				s_roomGate = ROOM_GATE_DRAFT_EDIT;
				MM_ConfigOpenSaveRoomDraft(s_roomRow, menu, &s_overwriteDraft);
			}
			else
			{
				s_roomGate = ROOM_GATE_EDIT;
				MM_ConfigOpenSaveRoom(s_roomRow, menu);
			}
		}
		break;
	case ROOM_GATE_STORAGE:
		prompt = "Could not read or save these room settings.";
		break;
	case ROOM_GATE_IDLE: break;
	}
	DecalFont_DrawMultiLine((char *)prompt, 0x100, promptY, 0x1d0, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
	DecalFont_DrawLine(NativeMenu_Labels(options), 0x100, 0x85, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	if (backRow)
		DecalFont_DrawLine(NativeMenu_Labels(backRow), 0x100, 0x95, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	return 1;
}
#endif

static __inline__ void SelectProfile_StartGhostSave(struct RectMenu *menu)
{
	struct GameTracker *gGT = GAME_TRACKER;
	struct Driver *driver = gGT->drivers[0];
	int time = SELECT_PROFILE_DEFAULT_GHOST_TIME;

	if (driver != NULL)
	{
		time = driver->timeElapsedInRace;
	}

	RefreshCard_GhostEncodeProfile(menu->rowSelected, GAME_CHARACTER_IDS[0], gGT->levelID, time, gGT->prevNameEntered);

	GAME_MEMCARD_STATE.ghostProfile_indexSave = menu->rowSelected;
	GAME_MEMCARD_STATE.ghostProfile_rowSelect = (menu->rowSelected < GAME_MEMCARD_STATE.numGhostProfilesSaved) ? menu->rowSelected : -1;

	MEMCARD_SetIcon(1);
	RefreshCard_StartMemcardAction(6);
	*SelectProfile_AllProfiles_ActionActive() = 1;
	GAME_TRACKER->gameModeEnd |= PLAYER_GHOST_BEAT;
}

#if defined(CTR_NATIVE)
// NOTE(aalhendi): Native bounds signed unpublished counts before indexing Ghost slots.
static __inline__ u16 SelectProfile_ClampNativeGhostCount(u16 count)
{
	if ((s16)count < 0)
		count = 0;
	if (count > SELECT_PROFILE_GHOST_SLOT_COUNT)
		count = SELECT_PROFILE_GHOST_SLOT_COUNT;
	return count;
}
#endif

static __inline__ u16 SelectProfile_GhostRowCount(u16 *savedCount, b16 *canChooseEmptySlot)
{
	u16 count = GAME_MEMCARD_STATE.numGhostProfilesSaved;
#if defined(CTR_NATIVE)
	count = SelectProfile_ClampNativeGhostCount(count);
#endif
	*savedCount = count;
	if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)
	{
		*canChooseEmptySlot = SELECT_PROFILE_FREE_BYTES >= SELECT_PROFILE_GHOST_SAVE_BYTES;
		count += *canChooseEmptySlot;
		if ((s16)count > SELECT_PROFILE_GHOST_SLOT_COUNT)
		{
			count = SELECT_PROFILE_GHOST_SLOT_COUNT;
			*canChooseEmptySlot = false;
		}
	}
	else
	{
#if defined(CTR_NATIVE)
		if (gNativeGhostReplayMode != 0)
		{
			*canChooseEmptySlot = false;
		}
		else
		{
			*canChooseEmptySlot = true;
			count++;
		}
#else
		*canChooseEmptySlot = true;
		count++;
#endif
	}
	return count;
}

static __inline__ void SelectProfile_ClampRow(struct RectMenu *menu, s16 rowCount)
{
	if (menu->rowSelected < 0)
	{
		menu->rowSelected = 0;
	}

#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Empty native menus keep row zero instead of selecting -1.
	if ((rowCount > 0) && (menu->rowSelected >= rowCount))
#else
	if (menu->rowSelected >= rowCount)
#endif
	{
		menu->rowSelected = rowCount - 1;
	}
}

static __inline__ s16 SelectProfile_DisableAdvInputFlags(void)
{
	u16 flags = 0;
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	// A card without the SLOTS file still lists four empty Adventure rows.
	if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD && sdata->memcardSlot == 0 &&
	    SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_NODATA)
		return 0;
#endif

	if (((u16)SELECT_PROFILE_SCREEN_TEXT < MC_SCREEN_FORMATTING) ||
	    (((u32)SELECT_PROFILE_FREE_BYTES < SELECT_PROFILE_ADV_SAVE_BYTES) && (SELECT_PROFILE_UNK_8008D928 == 0) &&
	     (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)))
	{
		flags = 1;
	}

	if ((u16)SELECT_PROFILE_SCREEN_TEXT < MC_SCREEN_FORMATTING)
	{
		flags |= 2;
	}

	return flags;
}

static __inline__ void SelectProfile_DrawGhostRows(struct RectMenu *menu, u32 rowCount, u16 savedCount, b16 canChooseEmptySlot, u16 color)
{
	register u32 index CTR_PSX_REGISTER("$18") = 0;
	s16 subtitleVisible;
	register s16 lineGap CTR_PSX_REGISTER("$21");
	register s16 yBase CTR_PSX_REGISTER("$19");
	register s16 subtitleY CTR_PSX_REGISTER("$16");
	register s16 titleEndY CTR_PSX_REGISTER("$19");
	register s32 titleFont CTR_PSX_REGISTER("$22");
	register s32 titleColor CTR_PSX_REGISTER("$17");
	register const s16 *text CTR_PSX_REGISTER("$23");
	s16 font;
	u16 rowsWithEmpty = (u16)rowCount;
	u16 row;
	register struct GhostProfile *profile CTR_PSX_REGISTER("$16");

	// NOTE(aalhendi): Retail tests the Adventure subtitle, then draws the Ghost subtitle.
	{
		u32 subtitlePage;
		const s16 *subtitleTable;
		CTR_PSX_LOAD_SYMBOL_PAGE(subtitlePage, "data+21480");
		CTR_PSX_ADD_SYMBOL_LOW(subtitleTable, subtitlePage, "data+21480", SELECT_PROFILE_ADV_TEXT);
		subtitleVisible = strlen(GAME_LANGUAGE_STRINGS[subtitleTable[(SELECT_PROFILE_ACTION * 2) + 1]]) != 0;
	}
	if ((s16)rowsWithEmpty >= 7)
	{
		font = FONT_SMALL;
		yBase = subtitleVisible ? 0xc : 0x12;
		lineGap = 8;
	}
	else
	{
		font = FONT_BIG;
		yBase = 0x12;
		lineGap = 0x10;
		if (SELECT_PROFILE_ACTION != SELECT_PROFILE_ACTION_SAVE)
		{
			DecalFont_DrawMultiLine(GAME_LANGUAGE_STRINGS[LNG_INSERT_ANY_MEMORY_CARD_WITH_GHOST_DATA_IN], 0x100, 0xbe, 0x1ce, FONT_SMALL,
			                        JUSTIFY_CENTER | color);
		}
	}

	CTR_PSX_KEEP_VALUE_RELAXED(yBase);
	CTR_PSX_KEEP_VALUE_RELAXED(lineGap);
	{
		register s32 firstTitleX CTR_PSX_REGISTER("$5") = 0x100;
		register s32 firstTitleY CTR_PSX_REGISTER("$6") = (s16)yBase;
		CTR_PSX_OBSERVE_VALUE(firstTitleX);
		CTR_PSX_OBSERVE_VALUE(firstTitleY);
		{
			register s32 retainedFont CTR_PSX_REGISTER("$16") = font;
			CTR_PSX_OBSERVE_VALUE(retainedFont);
		}
		titleFont = font;
		{
			register s16 callFont CTR_PSX_REGISTER("$7") = titleFont;
			{
				register u32 titlePage CTR_PSX_REGISTER("$3");
				CTR_PSX_LOAD_SYMBOL_PAGE(titlePage, "data+21364");
				CTR_PSX_ADD_SYMBOL_LOW(text, titlePage, "data+21364", SELECT_PROFILE_GHOST_TEXT);
			}
			titleColor = JUSTIFY_CENTER | color;
			subtitleY = yBase + lineGap;
			DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[text[SELECT_PROFILE_ACTION * 2]], firstTitleX, firstTitleY, callFont, titleColor);
		}
	}
	titleEndY = subtitleY;
	if (subtitleVisible != 0)
	{
		{
			register s32 secondX CTR_PSX_REGISTER("$5") = 0x100;
			register s32 secondY CTR_PSX_REGISTER("$6") = (s16)subtitleY;
			CTR_PSX_OBSERVE_VALUE(secondY);
			{
				register s16 secondFont CTR_PSX_REGISTER("$7") = titleFont;
				titleEndY = lineGap + subtitleY;
				DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[(text + (SELECT_PROFILE_ACTION * 2))[1]], secondX, secondY, secondFont, titleColor);
			}
		}
	}

	{
		register u32 profilePage CTR_PSX_REGISTER("$2");
		CTR_PSX_LOAD_SYMBOL_PAGE(profilePage, "sdata_static+56052");
		CTR_PSX_ADD_SYMBOL_LOW(profile, profilePage, "sdata_static+56052", &GAME_MEMCARD_STATE.ghostProfile_memcard[0]);
	}
	rowsWithEmpty =
	    (u16)CTR_PSX_PAGE_LVALUE(s16, profile, offsetof(struct MemcardState, numGhostProfilesSaved) - offsetof(struct MemcardState, ghostProfile_memcard),
	                             GAME_MEMCARD_STATE.numGhostProfilesSaved) +
	    canChooseEmptySlot;
	row = 0;
	if ((s16)rowsWithEmpty > 0)
	{
		u32 shiftedCount = rowCount << 16;
		register s32 visibleCount CTR_PSX_REGISTER("$22") = (s32)shiftedCount >> 16;
		register s32 finalPairedRow CTR_PSX_REGISTER("$23") = visibleCount - 1;
		register b32 useLargeRows CTR_PSX_REGISTER("$21") = visibleCount < 7;
		CTR_PSX_OBSERVE_VALUE(shiftedCount);
		do
		{
			register int x CTR_PSX_REGISTER("$5");
			register int xResult CTR_PSX_REGISTER("$2");
			int y;
			register u32 shiftedIndex CTR_PSX_REGISTER("$3") = index << 16;
			CTR_PSX_OBSERVE_VALUE(shiftedIndex);
			{
				register u32 loopCount CTR_PSX_REGISTER("$2") = (u32)savedCount << 16;
				CTR_PSX_OBSERVE_VALUE(shiftedIndex);
				CTR_PSX_KEEP_VALUE(loopCount);
				if (shiftedIndex == loopCount)
				{
					profile = NULL;
				}
			}
			{
				register s32 signedIndex CTR_PSX_REGISTER("$4") = (s32)shiftedIndex >> 16;
				if ((signedIndex < finalPairedRow) || ((index & 1) != 0))
				{
					xResult = ((index & 1) * 0xd4) + 0x2e;
				}
				else
				{
					xResult = 0x98;
				}
				CTR_PSX_OBSERVE_VALUE(signedIndex);
			}
			x = xResult;
			y = (s16)(titleEndY + 6 + (((s16)index / 2) * (useLargeRows ? 0x2f : 0x2b)));

			SelectProfile_DrawGhostProfile(profile, x, y, (s16)index == menu->rowSelected, (s16)index, ((s16)menu->drawStyle | (useLargeRows ? 0 : 0x40)),
			                               SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD,
			                               ((profile != NULL) && (profile->trackID != GAME_TRACKER->currLEV) &&
			                                (SELECT_PROFILE_ACTION != SELECT_PROFILE_ACTION_SAVE))
#if defined(CTR_NATIVE)
			                                   || ((gNativeGhostReplayMode != 0) && (profile != NULL) && !RefreshCard_IsGhostProfileModern((int)index))
#endif
			);
			if ((s16)index++ == (s16)rowCount)
			{
				break;
			}
#if defined(CTR_NATIVE)
			// NOTE(aalhendi): Advancing an empty native row must not form a pointer from NULL.
			if (profile != NULL)
#endif
			{
				profile++;
			}
			row++;
		} while ((s16)row < (s16)rowsWithEmpty);
	}
}

static __inline__ void SelectProfile_DrawAdvWarning(void)
{
	if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE) && (SELECT_PROFILE_DATA_OUTDATED != 0))
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_DATA_ON_MEMORY_CARD_IS_OUT_OF_DATE], 0x100, 0xc3, FONT_SMALL, JUSTIFY_CENTER | RED);
	}
}

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
static void SelectProfile_DrawSelectedRoom(struct RectMenu *menu)
{
	int row = menu->rowSelected;
	if (row < 0 || row >= AP_SAVE_ROOM_COUNT) return;
	APSaveRoom room;
	char slot[16], online[96], detail[384] = "";
	const char *heading = "No room";
	if (!AP_SaveRoom_Read(row, &room)) heading = "Room settings unavailable";
	else if (room.kind == AP_SAVE_ROOM_HOSTED)
	{
		snprintf(online, sizeof online, "Online: %s", room.player);
		heading = room.player[0] ? online : "Hosted room";
		if (AP_SaveRoom_ShowAddress()) snprintf(detail, sizeof detail, "%s", room.server);
	}
	else if (room.kind == AP_SAVE_ROOM_SOLO)
	{
		heading = room.player;
		if (!s_soloRoomLabelsRequested && AP_Solo_SessionState() != AP_SOLO_SESSION_STOPPING &&
		    AP_Solo_JobState() != AP_SOLO_JOB_RUNNING)
		{
			s_soloRoomLabelsRequested = AP_Solo_ListStart();
		}
		if (!AP_Solo_CachedRoomLabel(room.roomId, room.player, detail, sizeof detail))
			snprintf(detail, sizeof detail, "Solo: %s", room.seed[0] ? room.seed : room.roomId);
	}
	snprintf(slot, sizeof slot, "Slot %d", row + 1);
	RECT panel = {0x1a, 0xb9, 0x1c6, 0x20};
	uint32_t *ot = sdata->gGT->backBuffer->otMem.uiOT;
	int y = panel.y + (detail[0] ? 4 : 10);
	DecalFont_DrawLineOT(slot, panel.x + 8, y, FONT_SMALL, ORANGE, ot);
	const int x = panel.x + 0x70, width = panel.w - 0x70 - 8;
	DecalFont_DrawLineBox(heading, x, y, width, FONT_SMALL, WHITE, TEXT_MARQUEE, TEXT_SLOT_CONNECTION, ot);
	if (detail[0])
		DecalFont_DrawLineBox(detail, x, y + 13, width, FONT_SMALL, WHITE, TEXT_MARQUEE, TEXT_SLOT_SOLO_VALUE, ot);
	RECTMENU_DrawInnerRect(&panel, menu->drawStyle, &ot[3]);
}
#endif

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
// The Adventure rows on the native card: lifted 10 px for the room panel under
// them, and four empty rows when the card has no SLOTS file yet.
static void SelectProfile_DrawAdvRowsRoom(struct RectMenu *menu, u16 color)
{
	char *heading = GAME_LANGUAGE_STRINGS[data.lngStringsSaveLoadDelete[SELECT_PROFILE_ACTION * 2]];
	int subtitleVisible = strlen(GAME_LANGUAGE_STRINGS[data.lngStringsSaveLoadDelete[(SELECT_PROFILE_ACTION * 2) + 1]]) != 0;
	struct MemcardProfile *memcard = SelectProfile_MemcardProfile();
	static struct AdvProgress empty = {.characterID = -1};
	const int shift = 10;
	if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD && SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD)
	{
		heading = "Choose an Adventure save";
		subtitleVisible = 0;
	}

	DecalFont_DrawLine(heading, 0x100, (subtitleVisible ? 0x12 : 0x1a) - shift, FONT_BIG, JUSTIFY_CENTER | color);
	if (subtitleVisible)
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[data.lngStringsSaveLoadDelete[(SELECT_PROFILE_ACTION * 2) + 1]], 0x100, 0x22 - shift, FONT_BIG,
		                   JUSTIFY_CENTER | color);

	for (int i = 0; i < 4; i++)
	{
		struct AdvProgress *profile = &memcard->advProgress[i];
		if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD && SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_NODATA)
			profile = &empty;
		SelectProfile_DrawAdvProfile(profile, ((i & 1) * 0xea) + 0x1a, ((i >> 1) * 0x43) + 0x3c - shift, i == menu->rowSelected, i, menu->drawStyle);
	}

	if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE) && (SELECT_PROFILE_DATA_OUTDATED != 0))
		SelectProfile_DrawAdvWarning();
	else
		SelectProfile_DrawSelectedRoom(menu);
}
#endif

static __inline__ void SelectProfile_DrawAdvRows(struct RectMenu *menu, u16 color)
{
	u16 i;
	register s16 *textTable CTR_PSX_REGISTER("$18");
	register u32 textPage CTR_PSX_REGISTER("$3");
	int textOffset;
	register int subtitleGap CTR_PSX_REGISTER("$16");
	register int titleColor CTR_PSX_REGISTER("$17");
	int titleLength;
	register int titleX CTR_PSX_REGISTER("$5");

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	if (sdata->memcardSlot == 0)
	{
		SelectProfile_DrawAdvRowsRoom(menu, color);
		return;
	}
#endif
	CTR_PSX_LOAD_SYMBOL_PAGE(textPage, "data+21480");
	textOffset = SELECT_PROFILE_ACTION * 2;
	CTR_PSX_ADD_SYMBOL_LOW(textTable, textPage, "data+21480", SELECT_PROFILE_ADV_TEXT);
	titleLength = strlen(GAME_LANGUAGE_STRINGS[textTable[textOffset + 1]]);
	titleX = 0x100;
	CTR_PSX_OBSERVE_VALUE(titleX);
	subtitleGap = (titleLength == 0) << 3;
	CTR_PSX_OBSERVE_VALUE(titleLength);
	titleColor = JUSTIFY_CENTER | color;

	DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[textTable[SELECT_PROFILE_ACTION * 2]], 0x100, subtitleGap | 0x12, FONT_BIG, titleColor);
	if (subtitleGap == 0)
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[textTable[(SELECT_PROFILE_ACTION * 2) + 1]], 0x100, 0x22, FONT_BIG, titleColor);
	}

	for (i = 0; (s16)i < 4; i++)
	{
		s16 index = (s16)i;
		SelectProfile_DrawAdvProfile(&SelectProfile_MemcardProfile()->advProgress[index], (s16)(((i & 1) * 0xea) + 0x1a), (s16)(((index / 2) * 0x43) + 0x3c),
		                             index == menu->rowSelected, index, (s16)menu->drawStyle);
	}

	CTR_PSX_OBSERVE_VALUE(subtitleGap);
#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Native draws this warning only on the regular Adventure list.
	SelectProfile_DrawAdvWarning();
#endif
}


static __inline__ void SelectProfile_DrawOverwriteAdv(struct RectMenu *menu)
{
	s16 width = 0;
	struct RectMenu *overwriteMenu = &SELECT_PROFILE_MENU_OVERWRITE;

	RECTMENU_GetWidth(overwriteMenu, &width, 1);
	RECTMENU_DrawSelf(overwriteMenu, 0, 0, width);
	SelectProfile_DrawAdvProfile(&SelectProfile_MemcardProfile()->advProgress[menu->rowSelected], 0x92, 0x3c, 0, menu->rowSelected, (s16)menu->drawStyle);
}

static __inline__ void SelectProfile_DrawOverwriteGhost(struct RectMenu *menu)
{
	s16 width = 0;
	struct RectMenu *overwriteMenu = &SELECT_PROFILE_MENU_OVERWRITE_GHOST;

	RECTMENU_GetWidth(overwriteMenu, &width, 1);
	RECTMENU_DrawSelf(overwriteMenu, 0, 0, width);
	SelectProfile_DrawGhostProfile(&GAME_MEMCARD_STATE.ghostProfile_memcard[GAME_MEMCARD_STATE.ghostProfile_rowSelect], 0x9c, 0x3c, 0, 0, (s16)menu->drawStyle,
	                               0, 0);
}


static __inline__ void SelectProfile_StartLoadGhost(struct RectMenu *menu, s16 rowCount)
{
#if defined(CTR_NATIVE)
	if (gNativeGhostReplayMode != 0)
	{
		if ((menu->rowSelected < 0) || (menu->rowSelected >= GAME_MEMCARD_STATE.numGhostProfilesSaved) ||
		    !RefreshCard_IsGhostProfileModern(menu->rowSelected))
		{
			OtherFX_Play(5, 1);
			return;
		}

		struct GhostProfile *profile = &GAME_MEMCARD_STATE.ghostProfile_memcard[menu->rowSelected];
		if (!NativeGhostInput_SelectGhost(profile->profile_name, (u16)profile->trackID, (u16)profile->characterID))
		{
			OtherFX_Play(5, 1);
			return;
		}

		GAME_MEMCARD_STATE.ghostProfile_indexLoad = menu->rowSelected;
		GAME_CHARACTER_IDS[0] = profile->characterID;
		*SelectProfile_AllProfiles_ActionActive() = 1;
		*SelectProfile_AllProfiles_ActionDone() = 1;
		SELECT_PROFILE_ERROR_FLAG = 1;
		return;
	}
#endif
	if (menu->rowSelected >= rowCount - 1)
	{
		*SelectProfile_AllProfiles_ActionActive() = 1;
		*SelectProfile_AllProfiles_ActionDone() = 1;
#if defined(CTR_NATIVE)
		// NOTE(aalhendi): Native menu-only loads may have no Ghost tape to clear.
		if (SELECT_PROFILE_GHOST_TAPE != NULL)
#endif
		{
			memset(SELECT_PROFILE_GHOST_TAPE, 0, 0x28);
		}

#if defined(CTR_NATIVE)
		// NOTE(aalhendi): Complete native menu-only operations without a card callback.
		SELECT_PROFILE_ERROR_FLAG = 1;
#endif
		return;
	}

	// NOTE(aalhendi): Retail uses currLEV here; levelID is not updated to the
	// selected Time Trial track until the queued load starts.
	if (GAME_MEMCARD_STATE.ghostProfile_memcard[menu->rowSelected].trackID == GAME_TRACKER->currLEV)
	{
		GAME_MEMCARD_STATE.ghostProfile_indexLoad = menu->rowSelected;
		RefreshCard_StartMemcardAction(5);
		*SelectProfile_AllProfiles_ActionActive() = 1;
		return;
	}

	OtherFX_Play(5, 1);
}


static __inline__ void SelectProfile_DrawMemcardMessage(u16 screen, u16 color, struct RectMenu *menu)
{
	s32 *descriptor;
	u16 firstString;
	s32 multiLine;
	u16 i;
#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Native message drawing only indexes the ten canonical screens.
	if (screen >= 10)
	{
		return;
	}
#endif
	descriptor = &SELECT_PROFILE_MESSAGE_SCREENS[(s16)screen];
	CTR_PSX_LOAD_UNSIGNED_HALF(firstString, descriptor, 0, (u16)*descriptor);
	if (((s16)screen == MC_SCREEN_ERROR_NODATA) && (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_SLOT_SELECTED))
	{
		CTR_PSX_LOAD_IMMEDIATE(firstString, -1);
	}
	if ((SELECT_PROFILE_ACTION_ACTIVE != 0) && (SELECT_PROFILE_UNK_8008D964 != 0))
	{
		CTR_PSX_LOAD_IMMEDIATE(firstString, -1);
	}
	if (((s16)firstString < 0) || (SELECT_PROFILE_ACTION_DONE != 0))
	{
		return;
	}
	if (((s16)firstString == 0x10f) && (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE))
	{
		firstString = 0x106;
	}
	if ((SELECT_PROFILE_MODE != SELECT_PROFILE_SCREEN_GHOST) && ((s16)screen == MC_SCREEN_ERROR_NODATA) && (SELECT_PROFILE_DATA_OUTDATED != 0))
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_DATA_ON_MEMORY_CARD_IS_OUT_OF_DATE], 0x100, 0xc3, FONT_SMALL, ((s16)JUSTIFY_CENTER) | RED);
	}
	if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_DELETE) && ((s16)firstString == 0xea))
	{
		firstString = 0xfc;
	}
	CTR_PSX_LOAD_SIGNED_HALF(multiLine, descriptor, 2, CTR_PSX_PAGE_LVALUE(s16, descriptor, 2, (s16)((u32)*descriptor >> 16)));
	if (multiLine == 0)
	{
		DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[(s16)firstString], 0x108, 0x12, FONT_BIG, ((s16)JUSTIFY_CENTER) | color);
	}
	else
	{
		s32 firstStringIndex;
		u32 firstStringBits = (u32)firstString << 16;
		register const s16 *fontHeights CTR_PSX_REGISTER("$22");
		s32 normalLineFlags;
		u32 fontPage;
		CTR_PSX_ZERO_VALUE_AFTER(i, firstStringBits, descriptor);
		CTR_PSX_ORDER_VALUES(i, descriptor);
		firstStringIndex = CTR_MipsSra(firstStringBits, 16);
		CTR_PSX_LOAD_SYMBOL_PAGE(fontPage, "data+6600");
		CTR_PSX_ADD_SYMBOL_LOW(fontHeights, fontPage, "data+6600", SELECT_PROFILE_FONT_HEIGHT);
		normalLineFlags = (s16)(JUSTIFY_CENTER | color);
		do
		{
			s32 lineIndex = (s16)i;
			char *line = GAME_LANGUAGE_STRINGS[firstStringIndex + lineIndex];
			if (strlen(line) != 0)
			{
				s32 fontOffset = sizeof(s16) * FONT_BIG;
				const s16 *fontHeight;
				s32 scaledY;
				s32 signedY;
				s32 defaultY;
				s32 fontLineIndex;
				s32 fontType;
				if (lineIndex != 0)
				{
					fontOffset = sizeof(s16) * FONT_SMALL;
				}
				CTR_PSX_ADD_POINTER_OFFSET_OFFSET_FIRST(fontHeight, fontHeights, fontOffset);
				scaledY = lineIndex * (*fontHeight + 2);
				CTR_PSX_KEEP_VALUE_RELAXED(scaledY);
				defaultY = scaledY + 0x26;

				if (lineIndex > 0)
				{
					scaledY += 0x2e;
					CTR_PSX_KEEP_VALUE_RELAXED(scaledY);
					signedY = (s16)scaledY;
				}
				else
				{
					signedY = (s16)defaultY;
				}

				CTR_PSX_OBSERVE_VALUE(signedY);
				CTR_PSX_KEEP_VALUE_RELAXED(i);
				fontLineIndex = (s16)i;
				fontType = FONT_BIG;
				if (fontLineIndex != 0)
				{
					CTR_PSX_KEEP_VALUE_RELAXED(fontLineIndex);
					fontType = FONT_SMALL;
				}
				if ((fontLineIndex != 0) || ((FPS_HALF((u16)SELECT_PROFILE_FRAME_COUNTER) & 4) != 0))
				{
					DecalFont_DrawLine(line, 0x100, signedY, fontType, normalLineFlags);
				}
				else
				{
					DecalFont_DrawLine(line, 0x100, signedY, fontType, (s16)(JUSTIFY_CENTER | RED));
				}
			}
		} while (i++, (s16)i < 9);
	}
#if defined(CTR_NATIVE)
	{
		// NOTE(aalhendi): Native loads the canonical byte rectangle through a real RECT.
		RECT rect;
		memcpy(&rect, SELECT_PROFILE_MESSAGE_RECT_BYTES, sizeof(rect));
		RECTMENU_DrawInnerRect(&rect, (s16)menu->drawStyle, GAME_TRACKER->backBuffer->otMem.uiOT);
	}
#else
	{
		u32 *uiOT = GAME_TRACKER->backBuffer->otMem.uiOT;
		s32 drawStyle = (s16)menu->drawStyle;
		RECT *rect;
		CTR_PSX_OBSERVE_VALUE(uiOT);
		rect = (RECT *)SELECT_PROFILE_MESSAGE_RECT_BYTES;
		CTR_PSX_OBSERVE_VALUE(rect);
		RECTMENU_DrawInnerRect(rect, drawStyle, uiOT);
	}
#endif
}


static __inline__ void SelectProfile_DrawAll(struct RectMenu *menu, u32 rowCount, u16 savedGhostCount, b16 canChooseEmptySlot, u16 color, b16 doSave)
{
	s16 screenOverride = (u16)SELECT_PROFILE_SCREEN_TEXT;
	int canDrawProfiles = (*SelectProfile_AllProfiles_ActionActive() == 0) && (SELECT_PROFILE_UNK_8008D95C != 0) &&
	                      ((SELECT_PROFILE_UNK_8008D928 != 0) || (screenOverride == MC_SCREEN_NULL));
	register int profileEligibility CTR_PSX_REGISTER("$2");
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD && sdata->memcardSlot == 0 && screenOverride == MC_SCREEN_ERROR_NODATA)
		canDrawProfiles = true;
#endif

	if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD) && (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST) &&
	    ((screenOverride == MC_SCREEN_ERROR_NODATA) || (screenOverride == MC_SCREEN_WARNING_NOCARD)) && ((s16)rowCount != 0))
	{
		canDrawProfiles = true;
	}

	if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)
	{
		if ((screenOverride == MC_SCREEN_NULL) || (screenOverride == MC_SCREEN_ERROR_NODATA))
		{
			canDrawProfiles = false;

			if (doSave)
			{
				screenOverride = MC_SCREEN_SAVING;
			}
			else if ((SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST))
			{
				canDrawProfiles = true;
				if ((SELECT_PROFILE_FREE_BYTES < SELECT_PROFILE_GHOST_SAVE_BYTES) && (savedGhostCount == 0))
				{
					canDrawProfiles = false;
					screenOverride = MC_SCREEN_ERROR_FULL;
				}
			}
			else
			{
				canDrawProfiles = true;
				if (((u32)SELECT_PROFILE_FREE_BYTES < SELECT_PROFILE_ADV_SAVE_BYTES) && (SELECT_PROFILE_UNK_8008D928 == 0))
				{
					screenOverride = MC_SCREEN_ERROR_FULL;
					canDrawProfiles = false;
				}
			}
		}
	}

	if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE) && (screenOverride == MC_SCREEN_ERROR_TIMEOUT) &&
	    (*SelectProfile_AllProfiles_TimeoutPrompt() != 0))
	{
		canDrawProfiles = true;
	}

	SelectProfile_Init(menu->drawStyle);
	// NOTE(aalhendi): Retail consumes eligibility in v0 after initialization.
	profileEligibility = canDrawProfiles;

	if (profileEligibility && (*SelectProfile_AllProfiles_ActionActive() == 0))
	{
		if (SELECT_PROFILE_MODE != SELECT_PROFILE_SCREEN_GHOST)
		{
			if (*SelectProfile_AllProfiles_OverwritePrompt() != 0)
			{
				SelectProfile_DrawOverwriteAdv(menu);
			}
			else
			{
				SelectProfile_DrawAdvRows(menu, color);
			}
#if !defined(CTR_NATIVE)
			// NOTE(aalhendi): Retail also draws the warning after the Adventure overwrite prompt.
			SelectProfile_DrawAdvWarning();
#endif
		}
		else
		{
			if (*SelectProfile_AllProfiles_OverwritePrompt() != 0)
			{
				SelectProfile_DrawOverwriteGhost(menu);
			}
			else
			{
				SelectProfile_DrawGhostRows(menu, rowCount, savedGhostCount, canChooseEmptySlot, color);
			}
		}
	}
	else
	{
		*SelectProfile_AllProfiles_OverwritePrompt() = 0;

		if ((*SelectProfile_AllProfiles_ActionActive() != 0) && (SELECT_PROFILE_UNK_8008D964 != 0) && (*SelectProfile_AllProfiles_ExitToPrevious() == 0) &&
		    (*SelectProfile_AllProfiles_ActionDone() == 0) && (*SelectProfile_AllProfiles_TimerSaveComplete() != 0))
		{
			DecalFont_DrawLine(GAME_LANGUAGE_STRINGS[LNG_SAVE_COMPLETED], 0x108, 0x64, FONT_BIG,
			                   ((FPS_HALF((u16)SELECT_PROFILE_FRAME_COUNTER) & 4) == 0) ? (s16)(JUSTIFY_CENTER | ORANGE) : (s16)(JUSTIFY_CENTER | WHITE));
		}
		else
		{
			SelectProfile_DrawMemcardMessage(screenOverride, color, menu);
		}
	}
}


static __inline__ void SelectProfile_Finalize(struct RectMenu *menu)
{
	switch (*SelectProfile_AllProfiles_Mode())
	{
	case SELECT_PROFILE_SCREEN_ADV_NEW:
		if (*SelectProfile_AllProfiles_ExitToPrevious() != 0)
		{
			SELECT_PROFILE_DESIRED_MENU = &SELECT_PROFILE_MENU_SUBMIT_NAME;
			SubmitName_RestoreName(0);
			return;
		}

		SELECT_PROFILE_ADV_INDEX = menu->rowSelected;
		GAME_TRACKER->currLEV = N_SANITY_BEACH;
		Garage_Leave();
		SELECT_PROFILE_DESIRED_MENU = QueueLoadTrack_GetMenuPtr();
		return;

	case SELECT_PROFILE_SCREEN_ADV_LOAD:
		if (*SelectProfile_AllProfiles_ExitToPrevious() != 0)
		{
			MM_JumpTo_Title_Returning();
#if !defined(CTR_AP) || defined(CTR_AP_AUTHORING)
			{
				struct RectMenu *advMenu = MM_AdvNewLoad_GetMenuPtr();
				advMenu->state &= ~ONLY_DRAW_TITLE;
			}
#endif
			return;
		}
		else
		{
			struct GameTracker *gGT = GAME_TRACKER;
			struct GameTracker *nameTracker = gGT;
			s32 hub;
			struct GameTracker *hubTracker;
			CTR_PSX_KEEP_VALUE_RELAXED(nameTracker);

			SELECT_PROFILE_ADV_INDEX = menu->rowSelected;
			CTR_PSX_OBSERVE_MEMORY(SELECT_PROFILE_ADV_INDEX);
			// NOTE(aalhendi): The canonical profile and tracker name buffers do not overlap.
			memcpy(gGT->prevNameEntered, GAME_ADV_PROGRESS.name, sizeof(gGT->prevNameEntered));
			memcpy(nameTracker->currNameEntered, GAME_ADV_PROGRESS.name, sizeof(nameTracker->currNameEntered));
			hubTracker = GAME_TRACKER;
			hub = N_SANITY_BEACH;
			if (GAME_ADV_PROGRESS.HubLevYouSavedOn != 0)
			{
				hub = GAME_ADV_PROGRESS.HubLevYouSavedOn;
			}
			hubTracker->currLEV = hub;
		}
		SELECT_PROFILE_DESIRED_MENU = QueueLoadTrack_GetMenuPtr();
		return;

	case SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE:
		if (*SelectProfile_AllProfiles_ExitToPrevious() == 0)
		{
			SELECT_PROFILE_ADV_INDEX = menu->rowSelected;
			if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD)
			{
				GAMEPROG_AdvPercent(&GAME_ADV_PROGRESS);
				SELECT_PROFILE_DESIRED_MENU = &SELECT_PROFILE_MENU_QUEUE_LOAD_HUB;
				GAME_TRACKER->currLEV = GAME_ADV_PROGRESS.HubLevYouSavedOn;
#ifdef CTR_AP
				SELECT_PROFILE_MENU_GREEN_LOAD_SAVE.rowSelected = AP_WumpaShopGreenExitRow(&SELECT_PROFILE_MENU_GREEN_LOAD_SAVE);
#else
				SELECT_PROFILE_MENU_GREEN_LOAD_SAVE.rowSelected = 3;
#endif
				return;
			}
		}
		SELECT_PROFILE_DESIRED_MENU = &SELECT_PROFILE_MENU_GREEN_LOAD_SAVE;
#ifdef CTR_AP
		SELECT_PROFILE_MENU_GREEN_LOAD_SAVE.rowSelected = AP_WumpaShopGreenExitRow(&SELECT_PROFILE_MENU_GREEN_LOAD_SAVE);
#else
		SELECT_PROFILE_MENU_GREEN_LOAD_SAVE.rowSelected = 3;
#endif
		return;

	case SELECT_PROFILE_SCREEN_GHOST:
		SelectProfile_Destroy();
		if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)
		{
			SELECT_PROFILE_DESIRED_MENU = (*SelectProfile_AllProfiles_ExitToPrevious() != 0) ? &menu224 : &menu224NoSave;
			return;
		}
		if (*SelectProfile_AllProfiles_ExitToPrevious() != 0)
		{
#if defined(CTR_NATIVE)
			if (gNativeGhostReplayMode != 0)
			{
				NativeGhostInput_ClearSelection();
			}
#endif
			GhostTape_Destroy();
			SELECT_PROFILE_DESIRED_MENU = MM_TrackSelect_GetMenuPtr();
			MM_TrackSelect_Init();
			return;
		}
#if defined(CTR_NATIVE)
		// NOTE(aalhendi): Native can finish an empty-ghost selection without a tape.
		if (SELECT_PROFILE_GHOST_TAPE != NULL)
#endif
		{
			GAME_CHARACTER_IDS[1] = SELECT_PROFILE_GHOST_TAPE->characterID;
		}
		SELECT_PROFILE_DESIRED_MENU = QueueLoadTrack_GetMenuPtr();
		return;

	case SELECT_PROFILE_SCREEN_SLOT_SELECTED:
		SelectProfile_Destroy();
		if (SELECT_PROFILE_SAVE_CUP != 0)
		{
			if (*SelectProfile_AllProfiles_ExitToPrevious() != 0)
			{
				SELECT_PROFILE_DESIRED_MENU = &SELECT_PROFILE_MENU_SAVE_GAME;
				return;
			}
			RECTMENU_Hide(menu);
			return;
		}
		else
		{
			GAME_TRACKER->gameModeEnd &= ~(NEW_NAME | NEW_HIGH_SCORE);
		}
		RECTMENU_Hide(menu);
		return;

	default:
		return;
	}
}


#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
static void SelectProfile_SelectRoomRow(int mode, int row)
{
	int occupied = sdata->mcScreenText != MC_SCREEN_ERROR_NODATA && SelectProfile_AdvProfileOccupied(row);
	int direct = s_boundRow >= 0;
	s_boundRow = -1;
	s_newAdventure = mode == 0x10 && !occupied;
	if (mode == 0x10 && occupied && !direct)
	{
		s_roomRow = row;
		s_roomGate = ROOM_GATE_SLOT_ACTION;
	}
	else if (s_newAdventure || occupied)
		SelectProfile_BeginRoom(row);
	else
		OtherFX_Play(5, 1);
}
#endif

void SelectProfile_AllProfiles_MenuProc(struct RectMenu *menu)
{
	u16 color = ((menu->drawStyle & SELECT_PROFILE_DRAW_STYLE_GREEN) != 0) ? LIGHT_GREEN : ORANGE;
	u16 savedGhostCount = GAME_MEMCARD_STATE.numGhostProfilesSaved;
	b16 canChooseEmptySlot = false;
	u32 rowCount = 0;

	b16 doSave = false;
#if defined(CTR_NATIVE)
	// NOTE(aalhendi): Native keeps the initial Ghost count across overwrite prompt processing.
	if (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST)
		rowCount = SelectProfile_GhostRowCount(&savedGhostCount, &canChooseEmptySlot);
#endif

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
	if (SelectProfile_RoomFrame(menu))
		return;
	if (s_deleteFromLoad && s_pendingWriteRow < 0 && SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_NULL && *SelectProfile_AllProfiles_ActionActive())
	{
		s_deleteFromLoad = 0;
		SelectProfile_OpenTitleSlots();
		return;
	}
	// A new Adventure saves straight into the row its name entry came from.
	if (s_firstSaveRow >= 0 && *SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_NEW && SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE &&
	    (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_NULL || SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_NODATA))
	{
		menu->rowSelected = s_firstSaveRow;
		s_firstSaveRow = -1;
		doSave = true;
		goto draw_and_finish;
	}
	// Square on an occupied Adventure row deletes it (with its room binding).
	if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD && !sdata->memcardSlot && s_boundRow < 0 &&
	    SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_NULL && !*SelectProfile_AllProfiles_ActionActive() && (SELECT_PROFILE_BUTTON_TAP & BTN_SQUARE_one) &&
	    menu->rowSelected >= 0 && SelectProfile_AdvProfileOccupied(menu->rowSelected))
	{
		s_roomRow = menu->rowSelected;
		s_deleteFromLoad = 1;
		s_roomGate = ROOM_GATE_DELETE;
		return;
	}
	// A room link or Play Solo names the row to open.
	if (s_boundRow >= 0 && (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_NULL || SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_NODATA))
	{
		menu->rowSelected = s_boundRow;
		SelectProfile_SelectRoomRow(*SelectProfile_AllProfiles_Mode(), s_boundRow);
		return;
	}
#endif

	if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_NOCARD)
	{
		*SelectProfile_AllProfiles_OverwritePrompt() = 0;
	}

	if ((u16)SELECT_PROFILE_SCREEN_TEXT < MC_SCREEN_FORMATTING)
	{
		*SelectProfile_AllProfiles_ActionActive() = 0;
	}

	SelectProfile_UnMuteCursors();
	if ((*SelectProfile_AllProfiles_ExitToPrevious() != 0) || (*SelectProfile_AllProfiles_ActionDone() != 0) ||
	    (*SelectProfile_AllProfiles_ActionActive() != 0))
	{
		SelectProfile_MuteCursors();
	}

	if (*SelectProfile_AllProfiles_OverwritePrompt() != 0)
	{
		u32 tap = SELECT_PROFILE_BUTTON_TAP;
		if ((tap & SELECT_PROFILE_INPUT_NAV_CONFIRM) != 0)
		{
			if ((tap & BTN_UP) != 0)
			{
				if (SELECT_PROFILE_MENU_OVERWRITE.rowSelected > 0)
				{
					OtherFX_Play(0, 1);
					SELECT_PROFILE_MENU_OVERWRITE.rowSelected--;
				}
			}
			else if ((tap & BTN_DOWN) != 0)
			{
				if (SELECT_PROFILE_MENU_OVERWRITE.rowSelected < 1)
				{
					OtherFX_Play(0, 1);
					SELECT_PROFILE_MENU_OVERWRITE.rowSelected++;
				}
			}
			else if ((tap & (BTN_CROSS_one | BTN_CIRCLE | BTN_TRIANGLE | BTN_SQUARE_one)) != 0)
			{
				if ((tap & (BTN_CROSS_one | BTN_CIRCLE)) != 0)
				{
					OtherFX_Play(1, 1);
					if (SELECT_PROFILE_MENU_OVERWRITE.rowSelected == 0)
						doSave = true;
				}
				else
					OtherFX_Play(2, 1);
				*SelectProfile_AllProfiles_OverwritePrompt() = 0;
			}
			RECTMENU_ClearInput();
			SELECT_PROFILE_MENU_OVERWRITE_GHOST.rowSelected = SELECT_PROFILE_MENU_OVERWRITE.rowSelected;
		}
		goto draw_and_finish;
	}

	if ((SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST))
	{
		if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)
		{
			canChooseEmptySlot = SELECT_PROFILE_FREE_BYTES >= SELECT_PROFILE_GHOST_SAVE_BYTES;
			savedGhostCount = GAME_MEMCARD_STATE.numGhostProfilesSaved;
#if defined(CTR_NATIVE)
			savedGhostCount = SelectProfile_ClampNativeGhostCount(savedGhostCount);
#endif
			{
				register u32 expandedCount CTR_PSX_REGISTER("$2") = savedGhostCount + canChooseEmptySlot;
				CTR_PSX_KEEP_VALUE_RELAXED(expandedCount);
				rowCount = expandedCount;
				CTR_PSX_SHIFT_LEFT_IN_PLACE(expandedCount, 16);
				CTR_PSX_SHIFT_RIGHT_ARITHMETIC_IN_PLACE(expandedCount, 16);
				if ((s32)expandedCount > SELECT_PROFILE_GHOST_SLOT_COUNT)
				{
					rowCount = SELECT_PROFILE_GHOST_SLOT_COUNT;
					canChooseEmptySlot = false;
				}
			}
		}
		else
		{
#if defined(CTR_NATIVE)
			savedGhostCount = SelectProfile_ClampNativeGhostCount(savedGhostCount);
			if (gNativeGhostReplayMode != 0)
			{
				canChooseEmptySlot = false;
				rowCount = savedGhostCount;
			}
			else
			{
				canChooseEmptySlot = true;
				rowCount = savedGhostCount + 1;
			}
#else
			canChooseEmptySlot = true;
			rowCount = savedGhostCount + 1;
#endif
		}
		SelectProfile_ClampRow(menu, (s16)rowCount);
	}

	if (*SelectProfile_AllProfiles_ActionActive() == 0)
	{
		s16 handled = false;
		if ((SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST) && (*SelectProfile_AllProfiles_OverwritePrompt() == 0))
		{
			handled = SelectProfile_InputLogic(menu, (s16)rowCount, 0);
		}
		else if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_SLOT_SELECTED)
		{
			if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_NOCARD)
			{
				if ((SELECT_PROFILE_BUTTON_TAP & (BTN_CROSS_one | BTN_CIRCLE)) != 0)
				{
					OtherFX_Play(1, 1);
					if (SELECT_PROFILE_SAVE_CUP == 0)
					{
						MainGameEnd_SoloRaceSaveHighScore();
					}
					RECTMENU_ClearInput();
					*SelectProfile_AllProfiles_ActionActive() = 1;
					*SelectProfile_AllProfiles_ExitToPrevious() = 1;

#if defined(CTR_NATIVE)
					// NOTE(aalhendi): Complete native menu-only operations without a card callback.
					SELECT_PROFILE_ERROR_FLAG = 1;
#endif
				}
			}
			else if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_UNFORMATTED)
			{
				if ((SELECT_PROFILE_BUTTON_TAP & BTN_CIRCLE) != 0)
				{
					RECTMENU_ClearInput();
					OtherFX_Play(1, 1);
					RefreshCard_StartMemcardAction(7);
				}
			}
			else if ((((u32)SELECT_PROFILE_FREE_BYTES >= SELECT_PROFILE_ADV_SAVE_BYTES) || (SELECT_PROFILE_UNK_8008D928 != 0) ||
			          (SELECT_PROFILE_ACTION != SELECT_PROFILE_ACTION_SAVE)) &&
			         ((SELECT_PROFILE_UNK_8008D95C != 0) || (SELECT_PROFILE_UNK_8008D928 != 0)))
			{
				if (SELECT_PROFILE_SAVE_CUP == 0)
				{
					MainGameEnd_SoloRaceSaveHighScore();
				}

				SelectProfile_CopyGameProgressToCard();
				MEMCARD_SetIcon(0);
				RefreshCard_StartMemcardAction(3);
				SELECT_PROFILE_UNK_8008D928 = 1;
				*SelectProfile_AllProfiles_ActionActive() = 1;
			}
		}
		else
		{
			handled = SelectProfile_InputLogic(menu, 4, SelectProfile_DisableAdvInputFlags());
		}

		if (handled != 0)
		{
			{
				s16 proceed = true;

				if (menu->rowSelected == -1)
				{
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
					// Back from another row while a hub runs: return to that hub.
					if (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE && s_detachedHubRow >= 0)
					{
						menu->rowSelected = s_detachedHubRow;
						s_restoringHub = 1;
						SelectProfile_BeginRoom(s_detachedHubRow);
						goto draw_and_finish;
					}
#endif
					*SelectProfile_AllProfiles_ActionActive() = 1;
					*SelectProfile_AllProfiles_ExitToPrevious() = 1;

#if defined(CTR_NATIVE)
					// NOTE(aalhendi): Complete native menu-only operations without a card callback.
					SELECT_PROFILE_ERROR_FLAG = 1;
#endif
					goto draw_and_finish;
				}

				if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_NOCARD)
				{
					proceed = false;

					if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE)
					{
						*SelectProfile_AllProfiles_ActionActive() = 1;
						*SelectProfile_AllProfiles_ActionDone() = 1;

#if defined(CTR_NATIVE)
						// NOTE(aalhendi): Complete native menu-only operations without a card callback.
						SELECT_PROFILE_ERROR_FLAG = 1;
#endif
					}
					else if ((SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD) && (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST))
					{
						proceed = true;
					}
				}

				if ((SELECT_PROFILE_MODE != SELECT_PROFILE_SCREEN_GHOST) && (SELECT_PROFILE_SCREEN_TEXT != MC_SCREEN_WARNING_UNFORMATTED) &&
				    ((u32)SELECT_PROFILE_FREE_BYTES < SELECT_PROFILE_ADV_SAVE_BYTES) && (SELECT_PROFILE_UNK_8008D928 == 0) &&
				    (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_SAVE))
				{
					proceed = false;
				}

				if (!proceed)
				{
					goto draw_and_finish;
				}

				if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_WARNING_UNFORMATTED)
				{
					RefreshCard_StartMemcardAction(7);
					goto draw_and_finish;
				}

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
				// Loading an Adventure on the native card goes through its room.
				if (SELECT_PROFILE_ACTION == SELECT_PROFILE_ACTION_LOAD &&
				    (*SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_ADV_LOAD ||
				     *SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE) &&
				    sdata->memcardSlot == 0 && (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_NULL || SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_NODATA))
				{
					SelectProfile_SelectRoomRow(*SelectProfile_AllProfiles_Mode(), menu->rowSelected);
					goto draw_and_finish;
				}
#endif
				if ((SELECT_PROFILE_UNK_8008D95C == 0) && (SELECT_PROFILE_UNK_8008D928 == 0))
				{
					goto draw_and_finish;
				}

				switch (SELECT_PROFILE_ACTION)
				{
				case SELECT_PROFILE_ACTION_LOAD:

					if (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST)
					{
						SelectProfile_StartLoadGhost(menu, (s16)rowCount);
					}
					else if (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_TIMEOUT)
					{
						*SelectProfile_AllProfiles_ActionActive() = 1;
						*SelectProfile_AllProfiles_ExitToPrevious() = 1;
					}
					else if (SelectProfile_AdvProfileOccupied(menu->rowSelected))
					{
						register u16 selectedRow CTR_PSX_REGISTER("$3");
						SelectProfile_LoadAdvProfile(menu);
						selectedRow = menu->rowSelected;
						CTR_PSX_KEEP_VALUE(selectedRow);
						*SelectProfile_AllProfiles_ActionActive() = 1;
						*SelectProfile_AllProfiles_ActionDone() = 1;
						CTR_PSX_STORE_HALF(SELECT_PROFILE_ROW_BACKUP, selectedRow);

#if defined(CTR_NATIVE)
						// NOTE(aalhendi): Complete native menu-only operations without a card callback.
						SELECT_PROFILE_ERROR_FLAG = 1;
#endif
					}
					else
					{
						OtherFX_Play(5, 1);
					}

					break;
				case SELECT_PROFILE_ACTION_SAVE:

					if (SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST)
					{
						if (menu->rowSelected < GAME_MEMCARD_STATE.numGhostProfilesSaved)
						{
							GAME_MEMCARD_STATE.ghostProfile_rowSelect = menu->rowSelected;
							SELECT_PROFILE_MENU_OVERWRITE.rowSelected = 1;
							*SelectProfile_AllProfiles_OverwritePrompt() = 1;
							SELECT_PROFILE_MENU_OVERWRITE_GHOST.rowSelected = 1;
							goto draw_and_finish;
						}
					}
					else
					{
						if ((*SelectProfile_AllProfiles_TimeoutPrompt() == 0) && (SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_TIMEOUT))
						{
							*SelectProfile_AllProfiles_TimeoutPrompt() = 1;
							goto draw_and_finish;
						}

#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
						// Saving a running room's Adventure to another row copies it there.
						if (!sdata->memcardSlot && *SelectProfile_AllProfiles_Mode() == SELECT_PROFILE_SCREEN_GREEN_LOAD_SAVE && s_activeRoomRow >= 0 &&
						    menu->rowSelected != s_activeRoomRow)
						{
							s_roomRow = menu->rowSelected;
							s_roomGate = ROOM_GATE_COPY;
							goto draw_and_finish;
						}
#endif
						if (!SelectProfile_AdvProfileOccupied(menu->rowSelected))
							goto save_selected_profile;
						if (menu->rowSelected != SELECT_PROFILE_ADV_INDEX)
							goto prompt_for_overwrite;
					}

				save_selected_profile:
					doSave = true;
					goto draw_and_finish;

				prompt_for_overwrite:
					SELECT_PROFILE_MENU_OVERWRITE.rowSelected = 1;
					SELECT_PROFILE_MENU_OVERWRITE_GHOST.rowSelected = 1;
					*SelectProfile_AllProfiles_OverwritePrompt() = 1;
					goto draw_and_finish;

					break;
				case SELECT_PROFILE_ACTION_DELETE:
					if ((SELECT_PROFILE_MODE != SELECT_PROFILE_SCREEN_GHOST) && SelectProfile_AdvProfileOccupied(menu->rowSelected))
					{
#if defined(CTR_AP) && !defined(CTR_AP_AUTHORING)
						// A save bound to a room: the delete prompt also offers the seed.
						if (!sdata->memcardSlot)
						{
							s_roomRow = menu->rowSelected;
							s_deleteFromLoad = 0;
							s_roomGate = ROOM_GATE_DELETE;
							goto draw_and_finish;
						}
#endif
						GAMEPROG_NewProfile_InsideAdv(&SelectProfile_MemcardProfile()->advProgress[menu->rowSelected]);
						MEMCARD_SetIcon(0);
						RefreshCard_StartMemcardAction(3);
						SELECT_PROFILE_UNK_8008D928 = 1;
						*SelectProfile_AllProfiles_ActionActive() = 1;
					}
					break;
				}

				goto draw_and_finish;
			}
		}
	}

draw_and_finish:
	if ((SELECT_PROFILE_SCREEN_TEXT == MC_SCREEN_ERROR_TIMEOUT) && (*SelectProfile_AllProfiles_ExitToPrevious() == 0) &&
	    (*SelectProfile_AllProfiles_ActionDone() == 0))
	{
		*SelectProfile_AllProfiles_ActionActive() = 0;
		*SelectProfile_AllProfiles_OverwritePrompt() = 0;
	}

	if (doSave != 0)
	{
		*SelectProfile_AllProfiles_TimeoutPrompt() = 0;
		if ((SELECT_PROFILE_MODE == SELECT_PROFILE_SCREEN_GHOST))
		{
			SelectProfile_StartGhostSave(menu);
		}
		else
		{
			SelectProfile_SaveAdvProfile(menu);
		}

		*SelectProfile_AllProfiles_TimerSaveComplete() = FPS_DOUBLE(0x3c);
	}

	if (menu->funcState == RECTMENU_FUNC_STATE_UPDATE)
	{
		SelectProfile_DrawAll(menu, rowCount, savedGhostCount, canChooseEmptySlot, color, doSave);
	}

	if (*SelectProfile_AllProfiles_ActionActive() == 0)
	{
		return;
	}
	if (SELECT_PROFILE_ERROR_FLAG == 0)
	{
		return;
	}
	if ((SELECT_PROFILE_UNK_8008D964 == 0) && (*SelectProfile_AllProfiles_ExitToPrevious() == 0) && (*SelectProfile_AllProfiles_ActionDone() == 0))
	{
		return;
	}
	if ((*SelectProfile_AllProfiles_ActionActive() != 0) && (SELECT_PROFILE_UNK_8008D964 != 0) && (*SelectProfile_AllProfiles_ExitToPrevious() == 0) &&
	    (*SelectProfile_AllProfiles_ActionDone() == 0) && (*SelectProfile_AllProfiles_TimerSaveComplete() != 0))
	{
		(*SelectProfile_AllProfiles_TimerSaveComplete())--;
		return;
	}
	SelectProfile_InitAndDestroy();
	RefreshCard_StopMemcardAction();
	SelectProfile_Finalize(menu);
}


void SelectProfile_InitAndDestroy(void)
{
	SelectProfile_Init((s16)SELECT_PROFILE_MENU_ADVENTURE.drawStyle);
	SelectProfile_Destroy();
}
